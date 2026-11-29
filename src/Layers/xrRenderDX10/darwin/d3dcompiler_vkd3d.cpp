// D3DCompile and D3DDisassemble over libvkd3d-shader (vkd3d.cmake): HLSL to DXBC (SM4/SM5)
// with the engine's macros and its ID3DInclude handler. The Microsoft compiler remains
// the better source of shaders (offline precompile, native port); this is the runtime provider
// for cache misses. vkd3d is not byte-for-byte equivalent to fxc, see the native port findings.
#include "xrPlatform_Darwin.h"
#include <d3dcompiler.h>
extern "C"
{
#include <vkd3d_shader.h>
}
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace
{
class MemoryBlob final : public ID3DBlob
{
public:
	explicit MemoryBlob(const void* data, size_t size) : m_data((const char*)data, (const char*)data + size) {}

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override
	{
		if (!object)
			return E_POINTER;
		if (riid == __uuidof(IUnknown) || riid == __uuidof(ID3DBlob))
		{
			*object = static_cast<ID3DBlob*>(this);
			AddRef();
			return S_OK;
		}
		*object = nullptr;
		return E_NOINTERFACE;
	}
	ULONG STDMETHODCALLTYPE AddRef() override { return ++m_refs; }
	ULONG STDMETHODCALLTYPE Release() override
	{
		const ULONG refs = --m_refs;
		if (!refs)
			delete this;
		return refs;
	}
	LPVOID STDMETHODCALLTYPE GetBufferPointer() override { return m_data.data(); }
	SIZE_T STDMETHODCALLTYPE GetBufferSize() override { return m_data.size(); }

private:
	std::vector<char> m_data;
	std::atomic<ULONG> m_refs{1};
};

struct IncludeContext
{
	ID3DInclude* include;
};

int OpenInclude(const char* filename, bool local, const char* parent_data, void* context, vkd3d_shader_code* out)
{
	IncludeContext* ctx = (IncludeContext*)context;
	if (!ctx->include)
		return VKD3D_ERROR;
	LPCVOID data = nullptr;
	UINT bytes = 0;
	if (FAILED(ctx->include->Open(local ? D3D_INCLUDE_LOCAL : D3D_INCLUDE_SYSTEM, filename, parent_data, &data, &bytes)))
		return VKD3D_ERROR;
	out->code = data;
	out->size = bytes;
	return VKD3D_OK;
}

void CloseInclude(const vkd3d_shader_code* code, void* context)
{
	IncludeContext* ctx = (IncludeContext*)context;
	if (ctx->include)
		ctx->include->Close(code->code);
}
}

extern "C"
{
HRESULT WINAPI D3DCompile(LPCVOID source, SIZE_T source_size, LPCSTR source_name, const D3D_SHADER_MACRO* defines, ID3DInclude* include,
	LPCSTR entry, LPCSTR target, UINT flags1, UINT, ID3DBlob** code, ID3DBlob** errors)
{
	if (code)
		*code = nullptr;
	if (errors)
		*errors = nullptr;
	if (!source || !target || !code)
		return E_INVALIDARG;

	std::vector<vkd3d_shader_macro> macros;
	for (; defines && defines->Name; ++defines)
		macros.push_back({defines->Name, defines->Definition ? defines->Definition : ""});

	IncludeContext include_context = {include == D3D_COMPILE_STANDARD_FILE_INCLUDE ? nullptr : include};
	vkd3d_shader_preprocess_info preprocess = {};
	preprocess.type = VKD3D_SHADER_STRUCTURE_TYPE_PREPROCESS_INFO;
	preprocess.macros = macros.data();
	preprocess.macro_count = (unsigned)macros.size();
	if (include_context.include)
	{
		preprocess.pfn_open_include = OpenInclude;
		preprocess.pfn_close_include = CloseInclude;
		preprocess.include_context = &include_context;
	}

	vkd3d_shader_hlsl_source_info hlsl = {};
	hlsl.type = VKD3D_SHADER_STRUCTURE_TYPE_HLSL_SOURCE_INFO;
	hlsl.next = &preprocess;
	hlsl.entry_point = entry && entry[0] ? entry : "main";
	hlsl.profile = target;

	std::vector<vkd3d_shader_compile_option> options;
	options.push_back({VKD3D_SHADER_COMPILE_OPTION_API_VERSION, VKD3D_SHADER_API_VERSION_2_1});
	// The same leniency as fxc: const globals, half globals. fxc maps the legacy semantic names
	// (POSITION to SV_Position, COLORn to SV_Targetn, ...) only under
	// D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY; the engine does not pass it. Mapping
	// unconditionally turns every POSITIONn user varying (the 3DSS scope shaders' w_P and
	// v_P) into an extra SV_Position, which collapses the geometry (native port).
	unsigned backcompat = VKD3D_SHADER_COMPILE_OPTION_CONST_GLOBAL_UNIFORMS |
		VKD3D_SHADER_COMPILE_OPTION_BACKCOMPAT_ALLOW_HALF_GLOBALS;
	if (flags1 & D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY)
		backcompat |= VKD3D_SHADER_COMPILE_OPTION_BACKCOMPAT_MAP_SEMANTIC_NAMES;
	options.push_back({VKD3D_SHADER_COMPILE_OPTION_BACKWARD_COMPATIBILITY, backcompat});
	if (flags1 & D3DCOMPILE_PACK_MATRIX_ROW_MAJOR)
		options.push_back({VKD3D_SHADER_COMPILE_OPTION_PACK_MATRIX_ORDER, VKD3D_SHADER_COMPILE_OPTION_PACK_MATRIX_ROW_MAJOR});
	else if (flags1 & D3DCOMPILE_PACK_MATRIX_COLUMN_MAJOR)
		options.push_back({VKD3D_SHADER_COMPILE_OPTION_PACK_MATRIX_ORDER, VKD3D_SHADER_COMPILE_OPTION_PACK_MATRIX_COLUMN_MAJOR});
	options.push_back({VKD3D_SHADER_COMPILE_OPTION_STRIP_DEBUG, 1});

	vkd3d_shader_compile_info info = {};
	info.type = VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO;
	info.next = &hlsl;
	info.source.code = source;
	info.source.size = source_size;
	info.source_type = VKD3D_SHADER_SOURCE_HLSL;
	info.target_type = VKD3D_SHADER_TARGET_DXBC_TPF;
	info.options = options.data();
	info.option_count = (unsigned)options.size();
	info.log_level = VKD3D_SHADER_LOG_WARNING;
	info.source_name = source_name && source_name[0] ? source_name : nullptr;

	vkd3d_shader_code output = {};
	char* messages = nullptr;
    const char* diagnostic_name = info.source_name ? info.source_name : "<memory>";
    fprintf(stderr, "* [shader] compiling '%s' (%s), %zu source bytes\n",
        diagnostic_name, target, static_cast<size_t>(source_size));
    fflush(stderr);
    const auto compile_start = std::chrono::steady_clock::now();
    const int result = vkd3d_shader_compile(&info, &output, &messages);
    const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - compile_start).count();
    fprintf(stderr, "* [shader] %s '%s' (%s) in %.3f s: result=%d, %zu DXBC bytes\n",
        result == VKD3D_OK ? "compiled" : "failed", diagnostic_name, target, elapsed, result, output.size);
    fflush(stderr);

	if (messages && errors && messages[0])
		*errors = new MemoryBlob(messages, strlen(messages) + 1);
	if (messages)
		vkd3d_shader_free_messages(messages);

	if (result != VKD3D_OK)
		return E_FAIL;

	*code = new MemoryBlob(output.code, output.size);
	vkd3d_shader_free_shader_code(&output);
	return S_OK;
}

HRESULT WINAPI D3DDisassemble(LPCVOID data, SIZE_T size, UINT, LPCSTR comments, ID3DBlob** disassembly)
{
	if (disassembly)
		*disassembly = nullptr;
	if (!data || !disassembly)
		return E_INVALIDARG;

	vkd3d_shader_compile_option option = {VKD3D_SHADER_COMPILE_OPTION_API_VERSION, VKD3D_SHADER_API_VERSION_2_1};
	vkd3d_shader_compile_info info = {};
	info.type = VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO;
	info.source.code = data;
	info.source.size = size;
	info.source_type = VKD3D_SHADER_SOURCE_DXBC_TPF;
	info.target_type = VKD3D_SHADER_TARGET_D3D_ASM;
	info.options = &option;
	info.option_count = 1;
	info.log_level = VKD3D_SHADER_LOG_NONE;

	vkd3d_shader_code output = {};
	char* messages = nullptr;
	const int result = vkd3d_shader_compile(&info, &output, &messages);
	if (messages)
		vkd3d_shader_free_messages(messages);
	if (result != VKD3D_OK)
		return E_FAIL;

	std::string text((const char*)output.code, output.size);
	if (comments && comments[0])
		text = std::string("// ") + comments + "\n" + text;
	vkd3d_shader_free_shader_code(&output);
	*disassembly = new MemoryBlob(text.c_str(), text.size() + 1);
	return S_OK;
}
}
