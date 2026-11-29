#pragma once
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#if defined(__APPLE__)
// DXMT's native headers implement __uuidof through this template but the
// imported d3d11shader.h has no specialization. IID_PPV_ARGS uses T&, so both
// forms are needed. Keep this adapter local to the provider's include surface.
template<> constexpr GUID __uuidof_helper<ID3D11ShaderReflection>()
{
    return {0x8d536ca1,0x0cca,0x4956,{0xa8,0x37,0x78,0x69,0x63,0x75,0x55,0x84}};
}
template<> constexpr GUID __uuidof_helper<ID3D11ShaderReflection&>()
{
    return __uuidof_helper<ID3D11ShaderReflection>();
}
#endif

// native port deliberately implements only the reflection methods used by R4:
// IUnknown, shader GetDesc/GetConstantBufferByIndex/GetResourceBindingDesc,
// buffer GetDesc/GetVariableByIndex, variable GetDesc/GetType, type GetDesc.
// All other virtual methods abort with their names. Child objects and strings
// live until the owning reflection's last Release. Type names are interned
// process-wide: dx10ConstantBuffer hashes and compares the descriptor bytes.
// Shader GetDesc supplies RDEF metadata and input count; instruction statistics,
// output/patch counts and other fields outside the R4 surface are zero.
// Container validation is stricter than d3dcompiler: checksum, exact length,
// non-overlapping chunks, unique RDEF/input signature and bounded references.
namespace xray::dxbc
{
// Thread-local diagnostic, overwritten by the next provider call on this thread.
const char* LastError() noexcept;
// CPU inspection of ISGN/ISG1 without expanding the COM reflection surface.
// Names in this result are owned strings, not pointers into the input blob.
struct InputParameter
{
    std::string name;
    UINT index = 0, systemValue = 0, componentType = 0, reg = 0;
    UINT mask = 0, readWriteMask = 0, stream = 0, minPrecision = 0;
};
HRESULT ReadInputSignature(const void* data, size_t size,
    std::vector<InputParameter>& result) noexcept;
HRESULT ReadOutputSignature(const void* data, size_t size,
    std::vector<InputParameter>& result) noexcept;
// DXBC's modified MD5, over bytes after the first 20 bytes. Exposed to build
// synthetic containers in tests; not a cryptographic authenticity check.
std::array<uint32_t, 4> Checksum(const void* data, size_t size) noexcept;
}
