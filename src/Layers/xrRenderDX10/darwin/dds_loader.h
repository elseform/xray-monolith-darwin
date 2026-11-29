#pragma once
#include <d3d11.h>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace xray::dds
{
struct ImageInfo
{
    UINT width = 0, height = 0, depth = 1, arraySize = 1, mipLevels = 1;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    D3D11_RESOURCE_DIMENSION dimension = D3D11_RESOURCE_DIMENSION_TEXTURE2D;
    UINT miscFlags = 0;
};
// Move-only: subresources may point into converted storage. The source DDS must
// also remain alive until CreateTexture returns. Conversions follow D3DX11: BGR24/RGB24
// -> BGRA8 and RGBX8 -> RGBA8 (opaque alpha); L8 -> RGBA8 (L, L, L, 1), A8L8 (DDPF_LUMINANCE
// or DDPF_RGB layout) -> RGBA8 (L, L, L, A), L16 -> RGBA16 (L, L, L, 1). Short cube chains
// in 8-bit four-channel storage are completed with 2x2 box mips, as D3DX does; BC cubes keep
// their stored chain. DXT2/4 retain stored premultiplied bytes. BGRX retains unused X;
// BC/sRGB and packed bump channels retain their exact storage and format.
// DX10 headers also accept R11G11B10_FLOAT, R9G9B9E5, R8_SNORM and R16_SNORM. Typeless
// formats and X-channel 16-bit layouts (X1R5G5B5, X4R4G4B4) are rejected, not guessed. Numeric FourCC 81 is accepted as
// RGBA16F per the project's observed D3DX contract (alongside standard 113). DDSCAPS2_VOLUME with depth <= 1
// is treated as a 2D texture.
struct Image
{
    ImageInfo source, selected;
    std::vector<D3D11_SUBRESOURCE_DATA> subresources;
    std::vector<std::vector<uint8_t>> converted;
    Image() = default;
    Image(Image&&) = default;
    Image& operator=(Image&&) = default;
    Image(const Image&) = delete;
    Image& operator=(const Image&) = delete;
};
// Strict structural validation, including payload. Missing DDS flags/caps are
// tolerated. skip clamps to the last stored mip, matching engine Reduce.
HRESULT Parse(const void* bytes, size_t size, Image& result, UINT skip = 0,
    const char** errorReason = nullptr) noexcept;
// Parse's validation without building subresources or converting pixels: source
// metadata only, for image-info queries.
HRESULT Inspect(const void* bytes, size_t size, ImageInfo& source, const char** errorReason = nullptr) noexcept;
// Completes a short cube chain as D3DX does: stored mips are kept and each missing level
// is a rounded 2x2 box filter of the one above. 8-bit four-channel storage is filtered
// directly; BC1-BC3 and BC7 decode the last stored level and re-encode the new levels
// (range-fit encoder; bc7enc for BC7), cached by file content under SetMipCacheDirectory
// when one is set. Other
// formats and complete chains are unchanged. `bytes` is the DDS the image was parsed from.
HRESULT CompleteCubeChain(Image& image, const void* bytes, size_t size) noexcept;
// Directory for generated BC cube mips; empty disables the cache. Created on demand.
void SetMipCacheDirectory(const char* path) noexcept;
// Creates the selected mip chain. Unlike D3DX11, keeps BC top levels that are not whole
// blocks at their stored size: D3DX stretches such images to the rounded size and
// re-encodes them, so the image still spans the texture either way.
HRESULT CreateTexture(ID3D11Device* device, const Image& image,
    ID3D11Resource** texture, bool staging = false) noexcept;
HRESULT LoadTexture(ID3D11Device* device, const void* bytes, size_t size,
    ID3D11Resource** texture, UINT skip = 0, bool staging = false,
    ImageInfo* sourceInfo = nullptr, const char** errorReason = nullptr) noexcept;
// Nearest-neighbor mip generation for uncompressed pixels. Source storage
// must cover rowPitch * height bytes and must not alias result storage.
HRESULT PointMip(const void* source, UINT width, UINT height, UINT rowPitch,
    UINT pixelBytes, std::vector<uint8_t>& result) noexcept;
// R4 noise path: reads mip 0 through a staging copy and uploads point-filtered
// lower mips. Supports R8G8B8A8_SNORM and other byte-addressable typed formats.
HRESULT FilterPoint(ID3D11DeviceContext* context, ID3D11Texture2D* texture) noexcept;
}
