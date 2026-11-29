#include "dxbc_reflection.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>

namespace
{
thread_local char error[256] = {};
[[noreturn]] void invalid(const char* message) { throw std::runtime_error(message); }
[[noreturn]] void unsupported(const char* method)
{
    std::fprintf(stderr, "DXBC reflection: unsupported call %s\n", method);
    std::abort();
}
void diagnostic(const char* message) noexcept
{
    std::snprintf(error, sizeof(error), "%s", message);
    std::fprintf(stderr, "DXBC reflection: %s\n", error);
}
uint32_t word(const uint8_t* p) noexcept
{
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
        (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
void put(uint8_t* p, uint32_t v) noexcept
{
    for (unsigned i = 0; i != 4; ++i) p[i] = uint8_t(v >> (8 * i));
}
constexpr uint32_t tag(char a, char b, char c, char d)
{
    return uint32_t(a) | (uint32_t(b) << 8) | (uint32_t(c) << 16) | (uint32_t(d) << 24);
}
constexpr auto RDEF = tag('R','D','E','F');
constexpr auto ISGN = tag('I','S','G','N');
constexpr auto ISG1 = tag('I','S','G','1');
constexpr auto OSGN = tag('O','S','G','N');
constexpr auto OSG5 = tag('O','S','G','5');
constexpr auto OSG1 = tag('O','S','G','1');
struct View
{
    const uint8_t* bytes; size_t size;
    void range(size_t offset, size_t length) const
    {
        if (offset > size || length > size - offset) invalid("offset or size outside chunk/container");
    }
    uint32_t u32(size_t offset) const { range(offset, 4); return word(bytes + offset); }
    unsigned u16(size_t offset) const { range(offset, 2); return bytes[offset] | (unsigned(bytes[offset+1]) << 8); }
    void table(size_t offset, size_t count, size_t stride) const
    {
        if (count > size / stride) invalid("record count exceeds chunk size");
        range(offset, count * stride);
    }
    std::string string(size_t offset) const
    {
        range(offset, 1);
        auto end = static_cast<const uint8_t*>(std::memchr(bytes + offset, 0, size - offset));
        if (!end) invalid("unterminated string in chunk");
        return {reinterpret_cast<const char*>(bytes + offset), size_t(end - bytes - offset)};
    }
};
struct Chunk { uint32_t kind; View data; size_t offset; };
std::vector<Chunk> container(const void* data, size_t size)
{
    if (!data) invalid("null DXBC data");
    View v{static_cast<const uint8_t*>(data), size};
    v.range(0, 32);
    if (v.u32(0) != tag('D','X','B','C')) invalid("bad DXBC magic");
    if (v.u32(20) != 1) invalid("unsupported DXBC container version");
    if (v.u32(24) != size) invalid("DXBC length does not match supplied size");
    size_t count = v.u32(28);
    v.table(32, count, 4);
    std::vector<Chunk> chunks;
    for (size_t i = 0; i < count; ++i)
    {
        size_t offset = v.u32(32 + i*4);
        if (offset < 32 + count*4 || offset % 4) invalid("invalid chunk offset");
        v.range(offset, 8);
        size_t length = v.u32(offset+4);
        v.range(offset+8, length);
        chunks.push_back({v.u32(offset), {v.bytes+offset+8, length}, offset});
    }
    auto ordered = chunks;
    std::sort(ordered.begin(), ordered.end(), [](const Chunk& a, const Chunk& b) { return a.offset < b.offset; });
    size_t end = 32 + count*4;
    for (const auto& c : ordered)
    {
        if (c.offset < end) invalid("overlapping DXBC chunks");
        end = c.offset + 8 + c.data.size;
    }
    auto sum = xray::dxbc::Checksum(data, size);
    for (size_t i = 0; i < 4; ++i)
        if (sum[i] != v.u32(4+i*4)) invalid("DXBC checksum mismatch");
    bool rdef = false, signature = false;
    for (const auto& c : chunks)
    {
        if (c.kind == RDEF) { if (rdef) invalid("duplicate RDEF chunk"); rdef = true; }
        if (c.kind == ISGN || c.kind == ISG1)
        { if (signature) invalid("duplicate input signature chunk"); signature = true; }
    }
    return chunks;
}
std::vector<xray::dxbc::InputParameter> signature(const Chunk& c)
{
    auto v = c.data;
    v.range(0, 8);
    const bool precision = c.kind == ISG1 || c.kind == OSG1;
    const bool stream = precision || c.kind == OSG5;
    size_t count = v.u32(0), start = v.u32(4), stride = 24 + (stream ? 4 : 0) + (precision ? 4 : 0);
    if (start < 8 || start % 4) invalid("invalid signature table offset");
    v.table(start, count, stride);
    std::vector<xray::dxbc::InputParameter> result;
    for (size_t i = 0; i < count; ++i)
    {
        size_t p = start + i*stride;
        xray::dxbc::InputParameter s;
        if (stream) { s.stream = v.u32(p); p += 4; }
        s.name = v.string(v.u32(p));
        s.index = v.u32(p+4); s.systemValue = v.u32(p+8);
        s.componentType = v.u32(p+12); s.reg = v.u32(p+16);
        s.mask = v.bytes[p+20]; s.readWriteMask = v.bytes[p+21];
        if (precision) s.minPrecision = v.u32(p+24);
        if ((s.mask | s.readWriteMask) & ~15u) invalid("invalid signature component mask");
        result.push_back(std::move(s));
    }
    return result;
}
const char* intern(const std::string& name)
{
    static std::mutex lock;
    static std::set<std::string> names;
    std::lock_guard<std::mutex> guard(lock);
    return names.insert(name).first->c_str();
}
bool same(REFIID a, const GUID& b) { return !std::memcmp(&a, &b, sizeof(GUID)); }
// Local constants avoid a dependency on a GUID-definition library.
constexpr GUID reflectionIID{0x8d536ca1,0x0cca,0x4956,{0xa8,0x37,0x78,0x69,0x63,0x75,0x55,0x84}};
constexpr GUID unknownIID{0,0,0,{0xc0,0,0,0,0,0,0,0x46}};
constexpr GUID blobIID{0x8ba5fb08,0x5195,0x40e2,{0xac,0x58,0x0d,0x98,0x9c,0x3a,0x01,0x02}};
struct Type final : ID3D11ShaderReflectionType
{
    D3D11_SHADER_TYPE_DESC desc{};
    HRESULT STDMETHODCALLTYPE GetDesc(D3D11_SHADER_TYPE_DESC* out) override
    {
        if (!out) return E_INVALIDARG;
        std::memset(out, 0, sizeof(*out));
        out->Class = desc.Class; out->Type = desc.Type;
        out->Rows = desc.Rows; out->Columns = desc.Columns;
        out->Elements = desc.Elements; out->Members = desc.Members;
        out->Offset = desc.Offset; out->Name = desc.Name;
        return S_OK;
    }
    struct ID3D11ShaderReflectionType * STDMETHODCALLTYPE GetMemberTypeByIndex(UINT index) override { unsupported("ID3D11ShaderReflectionType::GetMemberTypeByIndex"); }
    struct ID3D11ShaderReflectionType * STDMETHODCALLTYPE GetMemberTypeByName(const char *name) override { unsupported("ID3D11ShaderReflectionType::GetMemberTypeByName"); }
    const char * STDMETHODCALLTYPE GetMemberTypeName(UINT index) override { unsupported("ID3D11ShaderReflectionType::GetMemberTypeName"); }
    HRESULT STDMETHODCALLTYPE IsEqual(struct ID3D11ShaderReflectionType *type) override { unsupported("ID3D11ShaderReflectionType::IsEqual"); }
    struct ID3D11ShaderReflectionType * STDMETHODCALLTYPE GetSubType() override { unsupported("ID3D11ShaderReflectionType::GetSubType"); }
    struct ID3D11ShaderReflectionType * STDMETHODCALLTYPE GetBaseClass() override { unsupported("ID3D11ShaderReflectionType::GetBaseClass"); }
    UINT STDMETHODCALLTYPE GetNumInterfaces() override { unsupported("ID3D11ShaderReflectionType::GetNumInterfaces"); }
    struct ID3D11ShaderReflectionType * STDMETHODCALLTYPE GetInterfaceByIndex(UINT index) override { unsupported("ID3D11ShaderReflectionType::GetInterfaceByIndex"); }
    HRESULT STDMETHODCALLTYPE IsOfType(struct ID3D11ShaderReflectionType *type) override { unsupported("ID3D11ShaderReflectionType::IsOfType"); }
    HRESULT STDMETHODCALLTYPE ImplementsInterface(ID3D11ShaderReflectionType *base) override { unsupported("ID3D11ShaderReflectionType::ImplementsInterface"); }
};
struct Variable final : ID3D11ShaderReflectionVariable
{
    std::string name;
    std::vector<uint8_t> defaults;
    D3D11_SHADER_VARIABLE_DESC desc{};
    Type type;
    HRESULT STDMETHODCALLTYPE GetDesc(D3D11_SHADER_VARIABLE_DESC* out) override
    {
        if (!out) return E_INVALIDARG;
        *out = desc; out->Name = name.c_str();
        out->DefaultValue = defaults.empty() ? nullptr : defaults.data();
        return S_OK;
    }
    ID3D11ShaderReflectionType* STDMETHODCALLTYPE GetType() override { return &type; }
    struct ID3D11ShaderReflectionConstantBuffer * STDMETHODCALLTYPE GetBuffer() override { unsupported("ID3D11ShaderReflectionVariable::GetBuffer"); }
    UINT STDMETHODCALLTYPE GetInterfaceSlot(UINT index) override { unsupported("ID3D11ShaderReflectionVariable::GetInterfaceSlot"); }
};
struct Buffer final : ID3D11ShaderReflectionConstantBuffer
{
    std::string name;
    D3D11_SHADER_BUFFER_DESC desc{};
    std::vector<std::unique_ptr<Variable>> variables;
    HRESULT STDMETHODCALLTYPE GetDesc(D3D11_SHADER_BUFFER_DESC* out) override
    { if (!out) return E_INVALIDARG; *out = desc; out->Name = name.c_str(); return S_OK; }
    ID3D11ShaderReflectionVariable* STDMETHODCALLTYPE GetVariableByIndex(UINT i) override
    {
        if (i >= variables.size()) { diagnostic("variable index out of range"); return nullptr; }
        return variables[i].get();
    }
    struct ID3D11ShaderReflectionVariable * STDMETHODCALLTYPE GetVariableByName(const char *name) override { unsupported("ID3D11ShaderReflectionConstantBuffer::GetVariableByName"); }
};
struct Resource { std::string name; D3D11_SHADER_INPUT_BIND_DESC desc{}; };
struct Reflection final : ID3D11ShaderReflection
{
    std::atomic<ULONG> refs{1};
    std::string creator;
    D3D11_SHADER_DESC desc{};
    std::vector<std::unique_ptr<Buffer>> buffers;
    std::vector<Resource> resources;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override
    {
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        if (!same(iid, reflectionIID) && !same(iid, unknownIID))
        { diagnostic("unsupported reflection IID"); return E_NOINTERFACE; }
        *out = static_cast<ID3D11ShaderReflection*>(this); AddRef(); return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override
    { ULONG n = --refs; if (!n) delete this; return n; }
    HRESULT STDMETHODCALLTYPE GetDesc(D3D11_SHADER_DESC* out) override
    { if (!out) return E_INVALIDARG; *out = desc; out->Creator = creator.c_str(); return S_OK; }
    ID3D11ShaderReflectionConstantBuffer* STDMETHODCALLTYPE GetConstantBufferByIndex(UINT i) override
    {
        if (i >= buffers.size()) { diagnostic("constant buffer index out of range"); return nullptr; }
        return buffers[i].get();
    }
    HRESULT STDMETHODCALLTYPE GetResourceBindingDesc(UINT i, D3D11_SHADER_INPUT_BIND_DESC* out) override
    {
        if (!out || i >= resources.size()) { diagnostic("invalid resource descriptor request"); return E_INVALIDARG; }
        *out = resources[i].desc; out->Name = resources[i].name.c_str(); return S_OK;
    }
    struct ID3D11ShaderReflectionConstantBuffer * STDMETHODCALLTYPE GetConstantBufferByName(const char *name) override { unsupported("ID3D11ShaderReflection::GetConstantBufferByName"); }
    HRESULT STDMETHODCALLTYPE GetInputParameterDesc(UINT index, D3D11_SIGNATURE_PARAMETER_DESC *desc) override { unsupported("ID3D11ShaderReflection::GetInputParameterDesc"); }
    HRESULT STDMETHODCALLTYPE GetOutputParameterDesc(UINT index, D3D11_SIGNATURE_PARAMETER_DESC *desc) override { unsupported("ID3D11ShaderReflection::GetOutputParameterDesc"); }
    HRESULT STDMETHODCALLTYPE GetPatchConstantParameterDesc(UINT index, D3D11_SIGNATURE_PARAMETER_DESC *desc) override { unsupported("ID3D11ShaderReflection::GetPatchConstantParameterDesc"); }
    struct ID3D11ShaderReflectionVariable * STDMETHODCALLTYPE GetVariableByName(const char *name) override { unsupported("ID3D11ShaderReflection::GetVariableByName"); }
    HRESULT STDMETHODCALLTYPE GetResourceBindingDescByName(const char *name, D3D11_SHADER_INPUT_BIND_DESC *desc) override { unsupported("ID3D11ShaderReflection::GetResourceBindingDescByName"); }
    UINT STDMETHODCALLTYPE GetMovInstructionCount() override { unsupported("ID3D11ShaderReflection::GetMovInstructionCount"); }
    UINT STDMETHODCALLTYPE GetMovcInstructionCount() override { unsupported("ID3D11ShaderReflection::GetMovcInstructionCount"); }
    UINT STDMETHODCALLTYPE GetConversionInstructionCount() override { unsupported("ID3D11ShaderReflection::GetConversionInstructionCount"); }
    UINT STDMETHODCALLTYPE GetBitwiseInstructionCount() override { unsupported("ID3D11ShaderReflection::GetBitwiseInstructionCount"); }
    D3D_PRIMITIVE STDMETHODCALLTYPE GetGSInputPrimitive() override { unsupported("ID3D11ShaderReflection::GetGSInputPrimitive"); }
    WINBOOL STDMETHODCALLTYPE IsSampleFrequencyShader() override { unsupported("ID3D11ShaderReflection::IsSampleFrequencyShader"); }
    UINT STDMETHODCALLTYPE GetNumInterfaceSlots() override { unsupported("ID3D11ShaderReflection::GetNumInterfaceSlots"); }
    HRESULT STDMETHODCALLTYPE GetMinFeatureLevel(enum D3D_FEATURE_LEVEL *level) override { unsupported("ID3D11ShaderReflection::GetMinFeatureLevel"); }
    UINT STDMETHODCALLTYPE GetThreadGroupSize(UINT *sizex, UINT *sizey, UINT *sizez) override { unsupported("ID3D11ShaderReflection::GetThreadGroupSize"); }
    UINT64 STDMETHODCALLTYPE GetRequiresFlags() override { unsupported("ID3D11ShaderReflection::GetRequiresFlags"); }
};
struct Blob final : ID3DBlob
{
    std::atomic<ULONG> refs{1};
    std::vector<uint8_t> bytes;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override
    {
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        if (!same(iid, blobIID) && !same(iid, unknownIID))
        { diagnostic("unsupported blob IID"); return E_NOINTERFACE; }
        *out = static_cast<ID3DBlob*>(this); AddRef(); return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG n = --refs; if (!n) delete this; return n; }
    void* STDMETHODCALLTYPE GetBufferPointer() override { return bytes.data(); }
    SIZE_T STDMETHODCALLTYPE GetBufferSize() override { return bytes.size(); }
};
void validateType(View v, size_t offset, bool sm5, std::set<size_t>& active,
    std::set<size_t>& validated, unsigned depth)
{
    if (depth > 64 || active.count(offset)) invalid("cyclic or excessively nested type");
    if (validated.count(offset)) return;
    active.insert(offset);
    v.range(offset, sm5 ? 36 : 16);
    size_t members = v.u16(offset+10), memberOffset = v.u32(offset+12);
    v.table(memberOffset, members, 12);
    for (size_t i = 0; i < members; ++i)
    {
        size_t p = memberOffset + i*12;
        v.string(v.u32(p));
        validateType(v, v.u32(p+4), sm5, active, validated, depth+1);
    }
    if (sm5)
    {
        // SM5 has subtype/base/interface metadata preceding the name.
        for (size_t p : {offset+16, offset+20})
            if (v.u32(p)) validateType(v, v.u32(p), sm5, active, validated, depth+1);
        size_t interfaces = v.u32(offset+24), list = v.u32(offset+28);
        v.table(list, interfaces, 4);
        for (size_t i = 0; i < interfaces; ++i)
            validateType(v, v.u32(list+i*4), sm5, active, validated, depth+1);
        if (v.u32(offset+32)) v.string(v.u32(offset+32));
    }
    active.erase(offset);
    validated.insert(offset);
}
std::unique_ptr<Reflection> reflect(const std::vector<Chunk>& chunks)
{
    auto r = std::make_unique<Reflection>();
    const Chunk* definition = nullptr;
    for (const auto& c : chunks)
    {
        if (c.kind == RDEF) definition = &c;
        if (c.kind == ISGN || c.kind == ISG1) r->desc.InputParameters = UINT(signature(c).size());
    }
    if (!definition) invalid("missing RDEF chunk (stripped reflection unsupported)");
    View v = definition->data; v.range(0, 28);
    unsigned version = v.u32(16) & 0xffff, major = version >> 8, minor = version & 255;
    if ((major != 4 && major != 5) || minor > (major == 4 ? 1u : 0u))
        invalid("unsupported RDEF shader model (only SM4.0/4.1/5.0)");
    bool sm5 = major == 5;
    if (sm5)
    {
        v.range(0, 60);
        if (v.u32(28) != tag('R','D','1','1') || v.u32(32) != 60 ||
            v.u32(36) != 24 || v.u32(40) != 32 || v.u32(44) != 40 ||
            v.u32(48) != 36 || v.u32(52) != 12)
            invalid("unsupported RD11 record layout");
    }
    r->creator = v.string(v.u32(24)); r->desc.Flags = v.u32(20);
    // RDEF target high word encodes stage as ASCII for PS/VS and numeric for others.
    unsigned stage = v.u32(16) >> 16;
    if (stage == 0xffff) stage = 0; else if (stage == 0xfffe) stage = 1;
    else if (stage == 0x4753) stage = 2; else if (stage == 0x4853) stage = 3;
    else if (stage == 0x4453) stage = 4; else if (stage == 0x4353) stage = 5;
    else invalid("unsupported RDEF shader stage");
    r->desc.Version = (stage << 16) | (major << 4) | minor;
    size_t ncb = v.u32(0), cb = v.u32(4), nr = v.u32(8), res = v.u32(12);
    v.table(cb, ncb, 24); v.table(res, nr, 32);
    for (size_t i = 0; i < nr; ++i)
    {
        size_t p = res+i*32; Resource binding;
        binding.name = v.string(v.u32(p));
        auto& d = binding.desc;
        d.Type = D3D_SHADER_INPUT_TYPE(v.u32(p+4));
        d.ReturnType = D3D_RESOURCE_RETURN_TYPE(v.u32(p+8));
        d.Dimension = D3D_SRV_DIMENSION(v.u32(p+12));
        d.NumSamples = v.u32(p+16); d.BindPoint = v.u32(p+20);
        d.BindCount = v.u32(p+24); d.uFlags = v.u32(p+28);
        r->resources.push_back(std::move(binding));
    }
    std::set<size_t> validatedTypes;
    for (size_t i = 0; i < ncb; ++i)
    {
        size_t p = cb+i*24;
        auto b = std::make_unique<Buffer>();
        b->name = v.string(v.u32(p)); b->desc.Variables = v.u32(p+4);
        size_t vars = v.u32(p+8), stride = sm5 ? 40 : 24;
        b->desc.Size = v.u32(p+12); b->desc.uFlags = v.u32(p+16);
        b->desc.Type = D3D_CBUFFER_TYPE(v.u32(p+20));
        v.table(vars, b->desc.Variables, stride);
        for (size_t j = 0; j < b->desc.Variables; ++j)
        {
            size_t q = vars+j*stride;
            auto var = std::make_unique<Variable>();
            var->name = v.string(v.u32(q)); auto& d = var->desc;
            d.StartOffset = v.u32(q+4); d.Size = v.u32(q+8); d.uFlags = v.u32(q+12);
            if (d.StartOffset > b->desc.Size || d.Size > b->desc.Size-d.StartOffset)
                invalid("variable exceeds constant buffer size");
            size_t t = v.u32(q+16); std::set<size_t> active;
            validateType(v, t, sm5, active, validatedTypes, 0);
            auto& td = var->type.desc;
            td.Class = D3D_SHADER_VARIABLE_CLASS(v.u16(t));
            td.Type = D3D_SHADER_VARIABLE_TYPE(v.u16(t+2));
            td.Rows = v.u16(t+4); td.Columns = v.u16(t+6);
            td.Elements = v.u16(t+8); td.Members = v.u16(t+10);
            if (sm5 && v.u32(t+32)) td.Name = intern(v.string(v.u32(t+32)));
            size_t defaults = v.u32(q+20);
            if (defaults)
            {
                v.range(defaults, d.Size);
                var->defaults.assign(v.bytes+defaults, v.bytes+defaults+d.Size);
            }
            d.StartTexture = d.StartSampler = UINT(-1);
            if (sm5)
            {
                d.StartTexture = v.u32(q+24); d.TextureSize = v.u32(q+28);
                d.StartSampler = v.u32(q+32); d.SamplerSize = v.u32(q+36);
            }
            b->variables.push_back(std::move(var));
        }
        r->buffers.push_back(std::move(b));
    }
    r->desc.ConstantBuffers = UINT(r->buffers.size()); r->desc.BoundResources = UINT(r->resources.size());
    return r;
}
template<class F> HRESULT checked(F&& f) noexcept
{
    error[0] = 0;
    try { f(); return S_OK; }
    catch (const std::bad_alloc&) { diagnostic("out of memory"); return E_OUTOFMEMORY; }
    catch (const std::exception& e) { diagnostic(e.what()); return E_INVALIDARG; }
    catch (...) { diagnostic("unexpected reflection failure"); return E_FAIL; }
}
} // namespace

namespace xray::dxbc
{
const char* LastError() noexcept { return error; }
HRESULT ReadInputSignature(const void* data, size_t size, std::vector<InputParameter>& result) noexcept
{
    result.clear();
    return checked([&] {
        auto chunks = container(data, size);
        for (const auto& c : chunks)
            if (c.kind == ISGN || c.kind == ISG1) { result = signature(c); return; }
        invalid("missing input signature chunk");
    });
}
HRESULT ReadOutputSignature(const void* data, size_t size, std::vector<InputParameter>& result) noexcept
{
    result.clear();
    return checked([&] {
        const auto chunks = container(data, size);
        const Chunk* output = nullptr;
        for (const auto& c : chunks)
            if (c.kind == OSGN || c.kind == OSG5 || c.kind == OSG1)
            {
                if (output) invalid("duplicate output signature chunk");
                output = &c;
            }
        if (!output) invalid("missing output signature chunk");
        result = signature(*output);
    });
}
std::array<uint32_t, 4> Checksum(const void* data, size_t size) noexcept
{
    std::array<uint32_t, 4> state{0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
    if (!data || size < 20) return {};
    const auto* p = static_cast<const uint8_t*>(data) + 20;
    size -= 20;
    // Standard MD5 compression with DXBC's nonstandard final block layout.
    // The two length words bracket the final block instead of ending it.
    constexpr uint32_t constants[64] = {
        0xd76aa478u, 0xe8c7b756u, 0x242070dbu, 0xc1bdceeeu, 0xf57c0fafu, 0x4787c62au, 0xa8304613u, 0xfd469501u,
        0x698098d8u, 0x8b44f7afu, 0xffff5bb1u, 0x895cd7beu, 0x6b901122u, 0xfd987193u, 0xa679438eu, 0x49b40821u,
        0xf61e2562u, 0xc040b340u, 0x265e5a51u, 0xe9b6c7aau, 0xd62f105du, 0x2441453u, 0xd8a1e681u, 0xe7d3fbc8u,
        0x21e1cde6u, 0xc33707d6u, 0xf4d50d87u, 0x455a14edu, 0xa9e3e905u, 0xfcefa3f8u, 0x676f02d9u, 0x8d2a4c8au,
        0xfffa3942u, 0x8771f681u, 0x6d9d6122u, 0xfde5380cu, 0xa4beea44u, 0x4bdecfa9u, 0xf6bb4b60u, 0xbebfbc70u,
        0x289b7ec6u, 0xeaa127fau, 0xd4ef3085u, 0x4881d05u, 0xd9d4d039u, 0xe6db99e5u, 0x1fa27cf8u, 0xc4ac5665u,
        0xf4292244u, 0x432aff97u, 0xab9423a7u, 0xfc93a039u, 0x655b59c3u, 0x8f0ccc92u, 0xffeff47du, 0x85845dd1u,
        0x6fa87e4fu, 0xfe2ce6e0u, 0xa3014314u, 0x4e0811a1u, 0xf7537e82u, 0xbd3af235u, 0x2ad7d2bbu, 0xeb86d391u
    };
    constexpr unsigned shifts[16] = {7,12,17,22,5,9,14,20,4,11,16,23,6,10,15,21};
    auto block = [&](const uint8_t* bytes) {
        auto a = state[0], b = state[1], c = state[2], d = state[3];
        for (unsigned i = 0; i < 64; ++i)
        {
            uint32_t f; unsigned g;
            if (i < 16) { f = (b & c) | (~b & d); g = i; }
            else if (i < 32) { f = (d & b) | (~d & c); g = (5*i+1)%16; }
            else if (i < 48) { f = b ^ c ^ d; g = (3*i+5)%16; }
            else { f = c ^ (b | ~d); g = (7*i)%16; }
            uint32_t x = a + f + constants[i] + word(bytes+4*g);
            unsigned s = shifts[(i/16)*4+i%4];
            a = d; d = c; c = b; b += (x << s) | (x >> (32-s));
        }
        state[0] += a; state[1] += b; state[2] += c; state[3] += d;
    };
    size_t full = size / 64 * 64, rem = size % 64;
    for (size_t i = 0; i < full; i += 64) block(p+i);
    uint8_t tail[64]{};
    uint32_t bits = uint32_t(size)*8;
    if (rem >= 56)
    {
        std::memcpy(tail, p+full, rem); tail[rem] = 0x80; block(tail);
        std::memset(tail, 0, sizeof(tail)); put(tail, bits);
    }
    else
    {
        put(tail, bits); std::memcpy(tail+4, p+full, rem); tail[4+rem] = 0x80;
    }
    put(tail+60, (bits >> 2) | 1); block(tail);
    return state;
}
} // namespace xray::dxbc

extern "C" HRESULT WINAPI D3DReflect(const void* data, SIZE_T size, REFIID iid, void** out)
{
    if (!out) { diagnostic("null reflection output"); return E_INVALIDARG; }
    *out = nullptr;
    if (!same(iid, reflectionIID)) { diagnostic("unsupported D3DReflect IID"); return E_NOINTERFACE; }
    return checked([&] { auto r = reflect(container(data, size)); *out = r.release(); });
}
extern "C" HRESULT WINAPI D3DGetInputSignatureBlob(const void* data, SIZE_T size, ID3DBlob** out)
{
    if (!out) { diagnostic("null signature output"); return E_INVALIDARG; }
    *out = nullptr;
    return checked([&] {
        auto chunks = container(data, size);
        for (const auto& c : chunks)
        {
            if (c.kind != ISGN && c.kind != ISG1) continue;
            signature(c); // Validate internal references before returning a blob.
            auto b = std::make_unique<Blob>();
            // D3DGetInputSignatureBlob returns a standalone DXBC container,
            // not the raw ISGN payload. DXMT's input-layout reader needs it.
            if (c.data.size > UINT32_MAX - 44u) invalid("signature blob too large");
            b->bytes.resize(44+c.data.size);
            auto* p = b->bytes.data();
            put(p, tag('D','X','B','C')); put(p+20, 1); put(p+24, UINT(b->bytes.size()));
            put(p+28, 1); put(p+32, 36); put(p+36, c.kind); put(p+40, UINT(c.data.size));
            std::memcpy(p+44, c.data.bytes, c.data.size);
            auto sum = xray::dxbc::Checksum(p, b->bytes.size());
            for (size_t i = 0; i < 4; ++i) put(p+4+i*4, sum[i]);
            *out = b.release(); return;
        }
        invalid("missing input signature chunk");
    });
}
