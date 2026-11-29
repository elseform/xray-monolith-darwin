#include "msc_shader.h"

#ifdef XRAY_DARWIN_MSC_SHADER_TOOLS
#include "msc_shader_link.h"
#include "msc_shader_signature.h"

#import <Foundation/Foundation.h>
#include <CommonCrypto/CommonDigest.h>
#include <dlfcn.h>
#include <sys/time.h>

#include <dxc/dxcapi.h>
#define interface struct
#include <d3d12shader.h>
#undef interface
#include <metal_irconverter/metal_irconverter.h>

#include <atomic>
#include <cstring>
#include <filesystem>
#include <limits>
#include <stdexcept>

namespace
{
using namespace xr_msc_shader;

std::string hex_digest(const unsigned char* bytes)
{
    static constexpr char hex[] = "0123456789abcdef";
    std::string result;
    for (unsigned i = 0; i < CC_SHA256_DIGEST_LENGTH; ++i)
    {
        result += hex[bytes[i] >> 4];
        result += hex[bytes[i] & 15];
    }
    return result;
}

std::string library_path(const char* variable, const char* name)
{
    NSString* frameworks = NSBundle.mainBundle.privateFrameworksPath;
    NSString* bundled = [frameworks stringByAppendingPathComponent:@(name)];
    if (bundled && [NSFileManager.defaultManager fileExistsAtPath:bundled])
        return bundled.fileSystemRepresentation;
    const char* path = std::getenv(variable);
    if (path && *path)
        return path;
    return std::string("/usr/local/lib/") + name;
}

struct Library
{
    explicit Library(const std::string& path)
    {
        if (!std::filesystem::path(path).is_absolute())
            throw std::runtime_error("native shader library path must be absolute");
        NSData* bytes = [NSData dataWithContentsOfFile:@(path.c_str()) options:NSDataReadingMappedIfSafe error:nil];
        if (!bytes || bytes.length > std::numeric_limits<CC_LONG>::max())
            throw std::runtime_error(std::string("missing shader library ") + path);
        unsigned char hash[CC_SHA256_DIGEST_LENGTH];
        digest = hex_digest(CC_SHA256(bytes.bytes, static_cast<CC_LONG>(bytes.length), hash));
        handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!handle)
            throw std::runtime_error(dlerror());
    }
    ~Library() { dlclose(handle); }

    template<class T>
    T symbol(const char* name) const
    {
        void* address = dlsym(handle, name);
        if (!address)
            throw std::runtime_error(std::string("missing shader library symbol ") + name);
        return reinterpret_cast<T>(address);
    }

    void* handle;
    std::string digest;
};

struct Tools
{
    Library dxc{library_path("DARWIN_DXC_LIBRARY", "libdxcompiler.dylib")};
    Library metal{library_path("DARWIN_METAL_CONVERTER_LIBRARY", "libmetalirconverter.dylib")};
    DxcCreateInstanceProc create_dxc = dxc.symbol<DxcCreateInstanceProc>("DxcCreateInstance");

#define MSC_FUNCTION(name) decltype(&::name) name = metal.symbol<decltype(&::name)>(#name)
    MSC_FUNCTION(IRCompilerCreate);
    MSC_FUNCTION(IRCompilerDestroy);
    MSC_FUNCTION(IRCompilerSetStageInGenerationMode);
    MSC_FUNCTION(IRCompilerSetCompatibilityFlags);
    MSC_FUNCTION(IRCompilerSetEntryPointName);
    MSC_FUNCTION(IRCompilerSetMinimumGPUFamily);
    MSC_FUNCTION(IRCompilerSetMinimumDeploymentTarget);
    MSC_FUNCTION(IRObjectCreateFromDXIL);
    MSC_FUNCTION(IRObjectDestroy);
    MSC_FUNCTION(IRCompilerAllocCompileAndLink);
    MSC_FUNCTION(IRErrorGetCode);
    MSC_FUNCTION(IRErrorDestroy);
    MSC_FUNCTION(IRMetalLibBinaryCreate);
    MSC_FUNCTION(IRMetalLibBinaryDestroy);
    MSC_FUNCTION(IRObjectGetMetalLibBinary);
    MSC_FUNCTION(IRMetalLibGetBytecodeSize);
    MSC_FUNCTION(IRMetalLibGetBytecode);
    MSC_FUNCTION(IRShaderReflectionCreate);
    MSC_FUNCTION(IRShaderReflectionDestroy);
    MSC_FUNCTION(IRObjectGetReflection);
    MSC_FUNCTION(IRShaderReflectionGetResourceCount);
    MSC_FUNCTION(IRShaderReflectionGetResourceLocations);
    MSC_FUNCTION(IRShaderReflectionCopyVertexInfo);
    MSC_FUNCTION(IRShaderReflectionReleaseVertexInfo);
    MSC_FUNCTION(IRShaderReflectionCopyFragmentInfo);
    MSC_FUNCTION(IRShaderReflectionReleaseFragmentInfo);
    MSC_FUNCTION(IRShaderReflectionCopyJSONString);
    MSC_FUNCTION(IRShaderReflectionReleaseString);
    MSC_FUNCTION(IRShaderReflectionCreateFromJSON);
#undef MSC_FUNCTION
};

template<class T, class Free>
auto owning(T* object, Free free)
{
    return std::unique_ptr<T, Free>(object, free);
}

class Includes final : public IDxcIncludeHandler
{
public:
    Includes(IDxcUtils& utils, ReadInclude read) : utils_(utils), read_(read) {}

    HRESULT QueryInterface(REFIID iid, void** out) override
    {
        if (!out)
            return E_POINTER;
        *out = nullptr;
        if (iid != __uuidof(IUnknown) && iid != __uuidof(IDxcIncludeHandler))
            return E_NOINTERFACE;
        *out = this;
        AddRef();
        return S_OK;
    }
    ULONG AddRef() override { return ++refs_; }
    ULONG Release() override
    {
        ULONG remaining = --refs_;
        if (!remaining)
            delete this;
        return remaining;
    }
    HRESULT LoadSource(LPCWSTR filename, IDxcBlob** out) override
    try
    {
        *out = nullptr;
        std::string path;
        for (; *filename; ++filename)
        {
            if (*filename > 127)
                return E_FAIL;
            path += static_cast<char>(*filename);
        }
        for (char& c : path)
            if (c == '\\')
                c = '/';
        const auto normalized = std::filesystem::path(path).lexically_normal();
        if (normalized.is_absolute() || normalized.empty() || *normalized.begin() == "..")
            return E_FAIL;
        std::vector<char> contents;
        if (!read_(normalized.c_str(), contents) || contents.size() > std::numeric_limits<UINT32>::max())
            return E_FAIL;
        CComPtr<IDxcBlobEncoding> blob;
        const auto hr = utils_.CreateBlob(contents.data(), static_cast<UINT32>(contents.size()), DXC_CP_ACP, &blob);
        if (SUCCEEDED(hr))
            *out = blob.Detach();
        return hr;
    }
    catch (...)
    {
        return E_FAIL;
    }

private:
    IDxcUtils& utils_;
    ReadInclude read_;
    std::atomic<ULONG> refs_{1};
};

std::wstring wide_argument(std::string_view value)
{
    return {value.begin(), value.end()};
}

CComPtr<IDxcBlob> run_dxc(IDxcCompiler3& compiler, const DxcBuffer& input,
    const std::vector<std::wstring>& options, IDxcIncludeHandler* includes, DXC_OUT_KIND output)
{
    std::vector<LPCWSTR> args;
    for (const auto& option : options)
        args.push_back(option.c_str());
    CComPtr<IDxcResult> result;
    if (FAILED(compiler.Compile(&input, args.data(), static_cast<UINT32>(args.size()), includes, IID_PPV_ARGS(&result))))
        throw std::runtime_error("DXC invocation failed");
    HRESULT status = E_FAIL;
    if (FAILED(result->GetStatus(&status)) || FAILED(status))
    {
        CComPtr<IDxcBlobUtf8> message;
        result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&message), nullptr);
        throw std::runtime_error(message ? std::string(message->GetStringPointer(), message->GetStringLength()) : "DXC compilation failed");
    }
    CComPtr<IDxcBlob> blob;
    const auto hr = output == DXC_OUT_NONE ? result->GetResult(&blob) : result->GetOutput(output, IID_PPV_ARGS(&blob), nullptr);
    if (FAILED(hr) || !blob || !blob->GetBufferSize())
        throw std::runtime_error("DXC produced no shader");
    return blob;
}

// fxc takes any constant expression in [unroll(n)]; DXC parses only a
// literal there. A loop with a constant bound unrolls fully either way, so a
// non-literal count becomes a plain [unroll]. A wrong guess fails to compile.
bool relax_unroll(std::string& text)
{
    bool changed = false;
    for (size_t at = text.find("[unroll"); at != std::string::npos; at = text.find("[unroll", at + 1))
    {
        size_t open = at + 7;
        while (open < text.size() && (text[open] == ' ' || text[open] == '\t'))
            ++open;
        if (open >= text.size() || text[open] != '(')
            continue;
        size_t close = open;
        for (int depth = 0; close < text.size(); ++close)
        {
            depth += text[close] == '(' ? 1 : text[close] == ')' ? -1 : 0;
            if (!depth)
                break;
        }
        if (close >= text.size())
            continue;
        std::string_view count(text.data() + open + 1, close - open - 1);
        while (!count.empty() && std::isspace(static_cast<unsigned char>(count.front())))
            count.remove_prefix(1);
        while (!count.empty() && std::isspace(static_cast<unsigned char>(count.back())))
            count.remove_suffix(1);
        if (!count.empty() && std::all_of(count.begin(), count.end(), [](char c) { return c >= '0' && c <= '9'; }))
            continue;
        text.erase(at + 7, close + 1 - (at + 7));
        changed = true;
    }
    return changed;
}

// Output elements of a DXIL shader with the components it never writes.
std::vector<Element> dxil_outputs(IDxcUtils& utils, NSData* dxil)
{
    const DxcBuffer data{dxil.bytes, dxil.length, DXC_CP_ACP};
    CComPtr<ID3D12ShaderReflection> reflection;
    D3D12_SHADER_DESC desc{};
    if (FAILED(utils.CreateReflection(&data, IID_PPV_ARGS(&reflection))) || !reflection || FAILED(reflection->GetDesc(&desc)))
        throw std::runtime_error("DXIL reflection unavailable");
    std::vector<Element> outputs;
    for (UINT i = 0; i < desc.OutputParameters; ++i)
    {
        D3D12_SIGNATURE_PARAMETER_DESC p{};
        if (FAILED(reflection->GetOutputParameterDesc(i, &p)) || !p.SemanticName)
            throw std::runtime_error("DXIL output signature unavailable");
        // On an output, ReadWriteMask holds the components never written.
        outputs.push_back({p.SemanticName, p.SemanticIndex, p.Register, p.Mask, unsigned(p.SystemValueType),
            unsigned(p.ComponentType), unsigned(p.ReadWriteMask & p.Mask)});
    }
    return outputs;
}

Signature without_inputs(Signature signature)
{
    std::erase_if(signature.declarations, [](const std::string& item) { return item.starts_with("input/"); });
    return signature;
}

// DXC drops a constant buffer the shader never reads; fxc and vkd3d keep it.
Signature without_unused_buffers(Signature dxbc, const Signature& native)
{
    auto buffer_name = [](const std::string& item, const char* prefix) {
        const size_t start = std::strlen(prefix);
        return item.substr(start, item.find('/', start) - start);
    };
    std::vector<std::string> kept;
    for (const auto& item : native.declarations)
        if (item.starts_with("buffer/"))
            kept.push_back(buffer_name(item, "buffer/"));
    auto unused = [&](const std::string& name) { return std::find(kept.begin(), kept.end(), name) == kept.end(); };
    std::vector<std::string> dropped;
    for (const auto& item : dxbc.declarations)
        if (item.starts_with("buffer/") && unused(buffer_name(item, "buffer/")))
            dropped.push_back(buffer_name(item, "buffer/"));
    std::erase_if(dxbc.declarations, [&](const std::string& item) {
        if (item.starts_with("buffer/"))
            return unused(buffer_name(item, "buffer/"));
        // The buffer's binding: resource/<name>/<D3D_SIT_CBUFFER = 0>/...
        return item.starts_with("resource/") && item.find("/0/", 9) == 9 + buffer_name(item, "resource/").size() &&
            std::find(dropped.begin(), dropped.end(), buffer_name(item, "resource/")) != dropped.end();
    });
    return dxbc;
}

void check_signature(IDxcUtils& utils, NSData* dxil, const Signature& expected, bool generated_entry)
{
    // A generated entry declares its inputs to match the vertex shader, not
    // fxc; resources, constant buffers and outputs must still match.
    const DxcBuffer data{dxil.bytes, dxil.length, DXC_CP_ACP};
    CComPtr<ID3D12ShaderReflection> reflection;
    if (FAILED(utils.CreateReflection(&data, IID_PPV_ARGS(&reflection))) || !reflection)
        throw std::runtime_error("DXIL reflection unavailable");
    Signature native;
    if (!reflect<D3D12_SHADER_DESC, D3D12_SHADER_INPUT_BIND_DESC, D3D12_SHADER_BUFFER_DESC,
            D3D12_SHADER_VARIABLE_DESC, D3D12_SIGNATURE_PARAMETER_DESC>(*reflection, native))
        throw std::runtime_error("DXIL shader declarations unavailable");
    std::sort(native.declarations.begin(), native.declarations.end());
    Signature dxbc = without_unused_buffers(expected, native);
    if (generated_entry)
    {
        dxbc = without_inputs(std::move(dxbc));
        native = without_inputs(std::move(native));
    }
    if (native != dxbc)
    {
        const auto [a, b] = std::mismatch(dxbc.declarations.begin(), dxbc.declarations.end(),
            native.declarations.begin(), native.declarations.end());
        throw std::runtime_error("DXIL and DXBC declarations differ (" +
            (a == dxbc.declarations.end() ? "<none>" : *a) + " vs " +
            (b == native.declarations.end() ? "<none>" : *b) + ")");
    }
}

// fxc marks a declared target the shader never writes, and D3D11 leaves that
// target alone. The vkd3d DXBC loses the mark; DXIL keeps it.
unsigned written_targets(IDxcUtils& utils, NSData* dxil)
{
    const DxcBuffer data{dxil.bytes, dxil.length, DXC_CP_ACP};
    CComPtr<ID3D12ShaderReflection> reflection;
    D3D12_SHADER_DESC desc{};
    if (FAILED(utils.CreateReflection(&data, IID_PPV_ARGS(&reflection))) || !reflection || FAILED(reflection->GetDesc(&desc)))
        throw std::runtime_error("DXIL reflection unavailable");
    unsigned outputs = 0;
    for (UINT i = 0; i < desc.OutputParameters; ++i)
    {
        D3D12_SIGNATURE_PARAMETER_DESC p{};
        if (FAILED(reflection->GetOutputParameterDesc(i, &p)))
            throw std::runtime_error("DXIL output signature unavailable");
        if (p.SystemValueType == D3D_NAME_TARGET && p.SemanticIndex < 8 && (p.Mask & ~p.ReadWriteMask & 0xf))
            outputs |= 1u << p.SemanticIndex;
    }
    return outputs;
}

void read_layout(const Tools& tools, const IRShaderReflection& reflection, bool vertex, Stage& stage)
{
    auto count = tools.IRShaderReflectionGetResourceCount(&reflection);
    if (count > 158)
        throw std::runtime_error("too many native shader bindings");
    std::vector<IRResourceLocation> resources(count);
    if (count)
        tools.IRShaderReflectionGetResourceLocations(&reflection, resources.data());
    for (const auto& item : resources)
    {
        if (item.space || item.sizeBytes != 24 || item.topLevelOffset >= 158 * 24 || item.topLevelOffset % 24)
            throw std::runtime_error("unsupported native argument layout");
        BindingType type;
        switch (item.resourceType)
        {
        case IRResourceTypeCBV: type = BindingType::ConstantBuffer; break;
        case IRResourceTypeSRV: type = BindingType::Texture; break;
        case IRResourceTypeSampler: type = BindingType::Sampler; break;
        default: throw std::runtime_error("unsupported native resource type");
        }
        stage.bindings.push_back({type, item.slot, item.topLevelOffset});
        stage.table_size = std::max(stage.table_size, item.topLevelOffset + 24);
    }
    if (vertex)
    {
        IRVersionedVSInfo info{};
        if (!tools.IRShaderReflectionCopyVertexInfo(&reflection, IRReflectionVersion_1_0, &info))
            throw std::runtime_error("native vertex reflection unavailable");
        const auto release = owning(&info, tools.IRShaderReflectionReleaseVertexInfo);
        const auto& vs = info.info_1_0;
        if (vs.num_vertex_inputs == 0 || vs.num_vertex_inputs > 16)
            throw std::runtime_error("unsupported native vertex inputs");
        stage.draw_params = vs.needs_draw_params;
        for (size_t i = 0; i < vs.num_vertex_inputs; ++i)
        {
            const auto& input = vs.vertex_inputs[i];
            if (!input.name || input.attributeIndex >= 20)
                throw std::runtime_error("invalid native vertex attribute");
            std::string semantic = input.name;
            for (char& ch : semantic)
                if (ch >= 'A' && ch <= 'Z')
                    ch += 'a' - 'A';
            stage.attributes.push_back({std::move(semantic), 11u + input.attributeIndex});
        }
    }
    else
    {
        IRVersionedFSInfo info{};
        if (!tools.IRShaderReflectionCopyFragmentInfo(&reflection, IRReflectionVersion_1_0, &info))
            throw std::runtime_error("native fragment reflection unavailable");
        const auto release = owning(&info, tools.IRShaderReflectionReleaseFragmentInfo);
        if (info.info_1_0.num_render_targets < 1 || info.info_1_0.num_render_targets > 4 || info.info_1_0.rt_index_int)
            throw std::runtime_error("unsupported native fragment outputs");
    }
}

NSDictionary* convert(const Tools& tools, NSData* dxil, bool vertex, const char* entry)
{
    const auto compiler = owning(tools.IRCompilerCreate(), tools.IRCompilerDestroy);
    const auto input = owning(tools.IRObjectCreateFromDXIL(static_cast<const uint8_t*>(dxil.bytes), dxil.length,
        IRBytecodeOwnershipNone), tools.IRObjectDestroy);
    if (!compiler || !input)
        throw std::runtime_error("Metal Shader Converter could not open DXIL");
    tools.IRCompilerSetStageInGenerationMode(compiler.get(), IRStageInCodeGenerationModeUseMetalVertexFetch);
    // D3D11 adds the sampler's MipLODBias to every sample, explicit LOD included.
    // Metal samplers have no bias, so the shader reads it from the descriptor entry.
    tools.IRCompilerSetCompatibilityFlags(compiler.get(), IRCompatibilityFlagSamplerLODBias);
    // DXMT looks the function up as "main"; a generated entry has its own name.
    tools.IRCompilerSetEntryPointName(compiler.get(), "main");
    // The app's floor: Apple silicon (M1) on macOS 26. Without it the converter
    // targets its oldest GPU and OS.
    tools.IRCompilerSetMinimumGPUFamily(compiler.get(), IRGPUFamilyApple7);
    tools.IRCompilerSetMinimumDeploymentTarget(compiler.get(), IROperatingSystem_macOS, "26.0.0");
    IRError* failure = nullptr;
    const auto result = owning(tools.IRCompilerAllocCompileAndLink(compiler.get(), entry, input.get(), &failure),
        tools.IRObjectDestroy);
    const auto error = owning(failure, tools.IRErrorDestroy);
    if (!result || error)
        throw std::runtime_error("Metal Shader Converter failed with code " +
            std::to_string(error ? tools.IRErrorGetCode(error.get()) : 0));

    const auto reflection = owning(tools.IRShaderReflectionCreate(), tools.IRShaderReflectionDestroy);
    const auto library = owning(tools.IRMetalLibBinaryCreate(), tools.IRMetalLibBinaryDestroy);
    const auto stage = vertex ? IRShaderStageVertex : IRShaderStageFragment;
    if (!reflection || !library || !tools.IRObjectGetReflection(result.get(), stage, reflection.get()) ||
        !tools.IRObjectGetMetalLibBinary(result.get(), stage, library.get()))
        throw std::runtime_error("Metal Shader Converter returned no library or reflection");
    const auto json = owning(tools.IRShaderReflectionCopyJSONString(reflection.get()), tools.IRShaderReflectionReleaseString);
    NSMutableData* bytes = [NSMutableData dataWithLength:tools.IRMetalLibGetBytecodeSize(library.get())];
    if (!json || !bytes.length)
        throw std::runtime_error("Metal Shader Converter returned an empty shader");
    tools.IRMetalLibGetBytecode(library.get(), static_cast<uint8_t*>(bytes.mutableBytes));
    return @{@"dxil": dxil, @"metallib": bytes, @"reflection": @(json.get())};
}

struct Compiler
{
    explicit Compiler(const Tools& tools)
    {
        if (FAILED(tools.create_dxc(CLSID_DxcUtils, IID_PPV_ARGS(&utils))) ||
            FAILED(tools.create_dxc(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))))
            throw std::runtime_error("DXC interfaces unavailable");
    }
    CComPtr<IDxcUtils> utils;
    CComPtr<IDxcCompiler3> compiler;
};

const Tools& tools()
{
    static const Tools instance;
    return instance;
}

std::vector<std::wstring> dxc_args(const std::string& name, bool vertex, const std::string& entry)
{
    return {wide_argument(name), L"-T", vertex ? L"vs_6_0" : L"ps_6_0", L"-E", wide_argument(entry),
        L"-HV", L"2016", L"-Zpr", L"-flegacy-macro-expansion", L"-flegacy-resource-reservation"};
}

std::unique_ptr<Stage> read_stage(Compiler& dxc, NSDictionary* record, bool vertex, const std::string& key)
{
    NSData* library = record[@"metallib"];
    if (library.length < 4 || std::memcmp(library.bytes, "MTLB", 4))
        throw std::runtime_error("invalid native Metal library");
    NSString* json = record[@"reflection"];
    const auto reflection = owning(tools().IRShaderReflectionCreateFromJSON(json.UTF8String),
        tools().IRShaderReflectionDestroy);
    if (!reflection)
        throw std::runtime_error("native shader layout unavailable");
    auto stage = std::make_unique<Stage>();
    stage->key = key;
    read_layout(tools(), *reflection, vertex, *stage);
    if (!vertex)
        stage->outputs = written_targets(*dxc.utils, record[@"dxil"]);
    const auto* bytes = static_cast<const uint8_t*>(library.bytes);
    stage->library.assign(bytes, bytes + library.length);
    if ([record[@"warning"] isKindOfClass:NSString.class])
        stage->warning = [record[@"warning"] UTF8String];
    return stage;
}

bool valid_record(NSDictionary* record)
{
    return [record[@"dxil"] isKindOfClass:NSData.class] && [record[@"metallib"] isKindOfClass:NSData.class] &&
        [record[@"reflection"] isKindOfClass:NSString.class];
}

NSDictionary* build(Compiler& dxc, const std::string& hlsl, const std::vector<std::wstring>& args, bool vertex,
    const std::string& entry, const Signature& dxbc, bool generated_entry)
{
    const DxcBuffer input{hlsl.data(), hlsl.size(), DXC_CP_ACP};
    const auto dxil = run_dxc(*dxc.compiler, input, args, nullptr, DXC_OUT_OBJECT);
    NSData* data = [NSData dataWithBytes:dxil->GetBufferPointer() length:dxil->GetBufferSize()];
    check_signature(*dxc.utils, data, dxbc, generated_entry);
    NSMutableDictionary* record = [convert(tools(), data, vertex, entry.c_str()) mutableCopy];
    if (generated_entry)
        record[@"generated"] = @YES;
    return record;
}

// Compiles `hlsl` plus an entry that reads the pixel inputs from `sources`.
NSDictionary* build_linked(Compiler& dxc, const std::string& hlsl, const std::string& name, const std::string& entry,
    const Signature& dxbc, const std::vector<Element>& sources)
{
    auto args = dxc_args(name, false, entry);
    args.emplace_back(L"-ast-dump");
    const DxcBuffer input{hlsl.data(), hlsl.size(), DXC_CP_ACP};
    const auto ast = run_dxc(*dxc.compiler, input, args, nullptr, DXC_OUT_NONE);
    std::string wrapper, error;
    if (!link_entry({static_cast<const char*>(ast->GetBufferPointer()), ast->GetBufferSize()}, entry, dxbc.inputs,
            sources, wrapper, error))
        throw std::runtime_error("pixel inputs cannot be linked: " + error);
    std::string text = hlsl;
    while (!text.empty() && text.back() == '\0')
        text.pop_back();
    return build(dxc, text + wrapper, dxc_args(name, false, "xr_link_main"), false, "xr_link_main", dxbc, true);
}

// A vertex output the shader never writes is undefined in DXC's code and
// zero in the translated draw. Rebuild through an entry that zeroes it.
NSDictionary* with_zeroed_outputs(Compiler& dxc, NSDictionary* plain, const std::string& hlsl, const std::string& name,
    const std::string& entry, const Signature& dxbc, std::string& warning, bool generated_entry = false)
{
    const auto outputs = dxil_outputs(*dxc.utils, plain[@"dxil"]);
    if (std::none_of(outputs.begin(), outputs.end(), [](const Element& e) { return e.unwritten; }))
        return plain;
    try
    {
        auto args = dxc_args(name, true, entry);
        args.emplace_back(L"-ast-dump");
        const DxcBuffer input{hlsl.data(), hlsl.size(), DXC_CP_ACP};
        const auto ast = run_dxc(*dxc.compiler, input, args, nullptr, DXC_OUT_NONE);
        std::string wrapper, error;
        if (!zero_entry({static_cast<const char*>(ast->GetBufferPointer()), ast->GetBufferSize()}, entry, outputs,
                wrapper, error))
            throw std::runtime_error(error);
        std::string text = hlsl;
        while (!text.empty() && text.back() == '\0')
            text.pop_back();
        return build(dxc, text + wrapper, dxc_args(name, true, "xr_zero_main"), true, "xr_zero_main", dxbc,
            generated_entry);
    }
    catch (const std::runtime_error& ex)
    {
        warning = std::string("unwritten outputs stay undefined: ") + ex.what();
        return plain;
    }
}

NSDictionary* build_linked_vertex(Compiler& dxc, const std::string& hlsl, const std::string& name,
    const std::string& entry, const Signature& dxbc, const std::vector<std::string>& available_semantics,
    std::string& warning)
{
    auto args = dxc_args(name, true, entry);
    args.emplace_back(L"-ast-dump");
    const DxcBuffer input{hlsl.data(), hlsl.size(), DXC_CP_ACP};
    const auto ast = run_dxc(*dxc.compiler, input, args, nullptr, DXC_OUT_NONE);
    std::string wrapper, error;
    if (!link_vertex_entry({static_cast<const char*>(ast->GetBufferPointer()), ast->GetBufferSize()}, entry,
            available_semantics, wrapper, error))
        throw std::runtime_error("vertex inputs cannot be linked: " + error);
    std::string text = hlsl;
    while (!text.empty() && text.back() == '\0')
        text.pop_back();
    const std::string linked_source = text + wrapper;
    NSDictionary* generated = build(dxc, linked_source, dxc_args(name, true, "xr_vlink_main"), true,
        "xr_vlink_main", dxbc, true);
    generated = with_zeroed_outputs(dxc, generated, linked_source, name, "xr_vlink_main", dxbc, warning, true);
    if (!warning.empty())
    {
        NSMutableDictionary* record = [generated mutableCopy];
        record[@"warning"] = @(warning.c_str());
        generated = record;
    }
    return generated;
}

// Startup prunes entries by file time, so every use counts as a write.
void touch(const std::filesystem::path& path)
{
    utimes(path.c_str(), nullptr);
}

void store(NSDictionary* record, const std::filesystem::path& path)
{
    std::error_code ignored;
    std::filesystem::create_directories(path.parent_path(), ignored);
    [record writeToFile:@(path.c_str()) atomically:YES];
}
}

std::unique_ptr<xr_msc_shader::Stage> xr_msc_shader::compile(const char* name, bool vertex, const char* entry,
    std::span<const char> source, std::span<const Macro> defines, ReadInclude read_include,
    const char* cache_directory, const Signature& dxbc, std::string& error)
{
    @autoreleasepool
    {
        try
        {
            Compiler dxc(tools());
            CComPtr<IDxcIncludeHandler> includes;
            includes.Attach(new Includes(*dxc.utils, read_include));
            const DxcBuffer input{source.data(), source.size(), DXC_CP_ACP};
            // DXC sees one source name for every shader. R4 and the startup
            // step spell shader names differently, and a missing shader is
            // compiled from its stub under its own name; neither may change the key.
            const char* const source_name = "shader";
            const auto args = dxc_args(source_name, vertex, entry);
            // DXC preprocesses the actual VFS source, including nested and
            // macro-dependent includes. The same preprocessed bytes feed DXIL.
            auto preprocess_args = args;
            for (const auto& macro : defines)
                preprocess_args.push_back(wide_argument(std::string("-D") + macro.name + "=" + (macro.value ? macro.value : "1")));
            preprocess_args.emplace_back(L"-P");
            const auto preprocessed = run_dxc(*dxc.compiler, input, preprocess_args, includes, DXC_OUT_HLSL);
            std::string hlsl(static_cast<const char*>(preprocessed->GetBufferPointer()), preprocessed->GetBufferSize());
            relax_unroll(hlsl);
            CC_SHA256_CTX hash;
            CC_SHA256_Init(&hash);
            auto add = [&](std::string_view value) {
                const uint64_t size = value.size();
                CC_SHA256_Update(&hash, &size, sizeof(size));
                CC_SHA256_Update(&hash, value.data(), static_cast<CC_LONG>(size));
            };
            // The preprocessed source already reflects the defines and includes,
            // so shaders that preprocess the same share an entry.
            add("native-shader-v6");
            add(tools().dxc.digest);
            add(tools().metal.digest);
            for (const auto& arg : args)
                add({reinterpret_cast<const char*>(arg.data()), arg.size() * sizeof(wchar_t)});
            add(hlsl);
            unsigned char digest[CC_SHA256_DIGEST_LENGTH];
            CC_SHA256_Final(digest, &hash);

            const auto key = hex_digest(digest);
            const std::filesystem::path cache(cache_directory);
            const auto path = cache / (key + ".plist");
            auto finish = [&](std::unique_ptr<Stage> stage) {
                stage->name = source_name;
                stage->entry = entry;
                stage->cache = cache_directory;
                stage->signature = dxbc;
                // A linked vertex or pixel variant starts from this preprocessed source.
                const auto source_path = cache / (key + ".hlsl.lzfse");
                NSString* file = @(source_path.c_str());
                if ([NSFileManager.defaultManager fileExistsAtPath:file])
                    touch(source_path);
                else
                {
                    NSData* text = [NSData dataWithBytes:hlsl.data() length:hlsl.size()];
                    [[text compressedDataUsingAlgorithm:NSDataCompressionAlgorithmLZFSE error:nil]
                        writeToFile:file atomically:YES];
                }
                return stage;
            };

            NSDictionary* cached = [NSDictionary dictionaryWithContentsOfFile:@(path.c_str())];
            if (valid_record(cached))
            {
                try
                {
                    check_signature(*dxc.utils, cached[@"dxil"], dxbc, [cached[@"generated"] boolValue]);
                    auto stage = read_stage(dxc, cached, vertex, key);
                    touch(path);
                    return finish(std::move(stage));
                }
                catch (const std::runtime_error&)
                {
                    // Rebuild a rejected entry once. Publish only after the replacement passes validation.
                }
            }

            NSDictionary* generated = nil;
            std::string warning;
            try
            {
                generated = build(dxc, hlsl, args, vertex, entry, dxbc, false);
                if (vertex)
                    generated = with_zeroed_outputs(dxc, generated, hlsl, source_name, entry, dxbc, warning);
                if (!warning.empty())
                {
                    NSMutableDictionary* record = [generated mutableCopy];
                    record[@"warning"] = @(warning.c_str());
                    generated = record;
                }
            }
            catch (const std::runtime_error& plain)
            {
                // fxc accepts an input semantic declared twice; DXC does not.
                // An entry that takes each input once compiles where the
                // shader's own entry cannot.
                if (vertex)
                    throw;
                try
                {
                    generated = build_linked(dxc, hlsl, source_name, entry, dxbc, dxbc.inputs);
                }
                catch (const std::runtime_error& linked)
                {
                    throw std::runtime_error(std::string(plain.what()) + "; generated entry: " + linked.what());
                }
            }
            auto stage = read_stage(dxc, generated, vertex, key);
            stage->built = true;
            store(generated, path);
            return finish(std::move(stage));
        }
        catch (const std::exception& ex)
        {
            error = ex.what();
            return {};
        }
    }
}

std::unique_ptr<xr_msc_shader::Stage> xr_msc_shader::link(const Stage& vertex, const Stage& pixel, std::string& error)
{
    @autoreleasepool
    {
        try
        {
            Compiler dxc(tools());
            CC_SHA256_CTX hash;
            CC_SHA256_Init(&hash);
            auto add = [&](std::string_view value) {
                const uint64_t size = value.size();
                CC_SHA256_Update(&hash, &size, sizeof(size));
                CC_SHA256_Update(&hash, value.data(), static_cast<CC_LONG>(size));
            };
            auto add_elements = [&](const std::vector<Element>& elements) {
                add(std::to_string(elements.size()));
                for (const auto& e : elements)
                    add(e.name + "/" + std::to_string(e.index) + "/" + std::to_string(e.reg) + "/" +
                        std::to_string(e.mask) + "/" + std::to_string(e.system) + "/" + std::to_string(e.component));
            };
            add("native-link-v3");
            add(pixel.key);
            add_elements(pixel.signature.inputs);
            add_elements(vertex.signature.outputs);
            unsigned char digest[CC_SHA256_DIGEST_LENGTH];
            CC_SHA256_Final(digest, &hash);
            const auto key = hex_digest(digest);
            const std::filesystem::path cache(pixel.cache);
            const auto path = cache / (key + ".plist");

            NSDictionary* cached = [NSDictionary dictionaryWithContentsOfFile:@(path.c_str())];
            if (valid_record(cached))
            {
                try
                {
                    check_signature(*dxc.utils, cached[@"dxil"], pixel.signature, true);
                    auto stage = read_stage(dxc, cached, false, key);
                    touch(path);
                    return stage;
                }
                catch (const std::runtime_error&)
                {
                }
            }
            const auto source_path = cache / (pixel.key + ".hlsl.lzfse");
            NSData* compressed = [NSData dataWithContentsOfFile:@(source_path.c_str())];
            NSData* text = [compressed decompressedDataUsingAlgorithm:NSDataCompressionAlgorithmLZFSE error:nil];
            if (!text.length)
                throw std::runtime_error("preprocessed pixel source unavailable");
            touch(source_path);
            const std::string hlsl(static_cast<const char*>(text.bytes), text.length);
            NSDictionary* generated = build_linked(dxc, hlsl, pixel.name, pixel.entry, pixel.signature,
                vertex.signature.outputs);
            auto stage = read_stage(dxc, generated, false, key);
            store(generated, path);
            return stage;
        }
        catch (const std::exception& ex)
        {
            error = ex.what();
            return {};
        }
    }
}

std::unique_ptr<xr_msc_shader::Stage> xr_msc_shader::link_vertex(const Stage& vertex,
    std::span<const std::string> available_semantics, std::string& error)
{
    @autoreleasepool
    {
        try
        {
            Compiler dxc(tools());
            std::vector<std::string> normalized;
            normalized.reserve(available_semantics.size());
            for (const auto& s : available_semantics)
                normalized.push_back(link_detail::canonical_semantic(s));
            std::sort(normalized.begin(), normalized.end());
            normalized.erase(std::unique(normalized.begin(), normalized.end()), normalized.end());

            CC_SHA256_CTX hash;
            CC_SHA256_Init(&hash);
            auto add = [&](std::string_view value) {
                const uint64_t size = value.size();
                CC_SHA256_Update(&hash, &size, sizeof(size));
                CC_SHA256_Update(&hash, value.data(), static_cast<CC_LONG>(size));
            };
            add("native-vlink-v1");
            add(vertex.key);
            add(std::to_string(normalized.size()));
            for (const auto& semantic : normalized)
                add(semantic);
            unsigned char digest[CC_SHA256_DIGEST_LENGTH];
            CC_SHA256_Final(digest, &hash);
            const auto key = hex_digest(digest);
            const std::filesystem::path cache(vertex.cache);
            const auto path = cache / (key + ".plist");

            NSDictionary* cached = [NSDictionary dictionaryWithContentsOfFile:@(path.c_str())];
            if (valid_record(cached))
            {
                try
                {
                    check_signature(*dxc.utils, cached[@"dxil"], vertex.signature, true);
                    auto stage = read_stage(dxc, cached, true, key);
                    touch(path);
                    return stage;
                }
                catch (const std::runtime_error&)
                {
                }
            }
            const auto source_path = cache / (vertex.key + ".hlsl.lzfse");
            NSData* compressed = [NSData dataWithContentsOfFile:@(source_path.c_str())];
            NSData* text = [compressed decompressedDataUsingAlgorithm:NSDataCompressionAlgorithmLZFSE error:nil];
            if (!text.length)
                throw std::runtime_error("preprocessed vertex source unavailable");
            touch(source_path);
            const std::string hlsl(static_cast<const char*>(text.bytes), text.length);
            std::string warning;
            NSDictionary* generated = build_linked_vertex(dxc, hlsl, vertex.name.empty() ? "shader" : vertex.name,
                vertex.entry, vertex.signature, normalized, warning);
            auto stage = read_stage(dxc, generated, true, key);
            stage->built = true;
            store(generated, path);
            return stage;
        }
        catch (const std::exception& ex)
        {
            error = ex.what();
            return {};
        }
    }
}
#else
std::unique_ptr<xr_msc_shader::Stage> xr_msc_shader::compile(const char*, bool, const char*,
    std::span<const char>, std::span<const Macro>, ReadInclude, const char*, const Signature&, std::string& error)
{
    error = "native shader tool headers were unavailable at build time";
    return {};
}

std::unique_ptr<xr_msc_shader::Stage> xr_msc_shader::link(const Stage&, const Stage&, std::string& error)
{
    error = "native shader tool headers were unavailable at build time";
    return {};
}

std::unique_ptr<xr_msc_shader::Stage> xr_msc_shader::link_vertex(const Stage&, std::span<const std::string>,
    std::string& error)
{
    error = "native shader tool headers were unavailable at build time";
    return {};
}
#endif
