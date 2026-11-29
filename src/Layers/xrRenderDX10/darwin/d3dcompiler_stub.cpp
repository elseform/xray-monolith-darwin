// E_NOTIMPL D3DCompile for the named link harness only (XRay.FullLinkHarness) when
// vkd3d is not configured. Playable targets compile d3dcompiler_vkd3d.cpp instead
// and do not link this file. A cache miss logs and fails rather than emitting a shader.
#include "xrPlatform_Darwin.h"
#include <d3dcompiler.h>
#include <cstdio>

extern "C"
{
HRESULT WINAPI D3DCompile(LPCVOID, SIZE_T, LPCSTR source_name, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR entry, LPCSTR target,
	UINT, UINT, ID3DBlob** code, ID3DBlob** errors)
{
	fprintf(stderr, "native D3DCompile: no shader compiler is available (%s %s, entry %s); precompile the shader cache\n",
		source_name ? source_name : "<memory>", target ? target : "?", entry ? entry : "?");
	if (code)
		*code = nullptr;
	if (errors)
		*errors = nullptr;
	return E_NOTIMPL;
}

HRESULT WINAPI D3DDisassemble(LPCVOID, SIZE_T, UINT, LPCSTR, ID3DBlob** disassembly)
{
	if (disassembly)
		*disassembly = nullptr;
	return E_NOTIMPL;
}
}
