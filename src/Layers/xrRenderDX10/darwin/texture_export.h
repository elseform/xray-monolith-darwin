#pragma once
#include <d3d11.h>
#include <cstdint>
#include <vector>
#include "image_encode.h"

// Screenshot-side replacements for D3DX11LoadTextureFromTexture and D3DX11SaveTextureToMemory.
// Textures are read back through staging copies and processed on the CPU, which is enough for
// the renderer's uses: back-buffer screenshots and small save-game / map thumbnails.
namespace xray::dds
{
enum class FileFormat
{
    Dds,
    Jpg,
    Png,
    Bmp,
};

// Area-averaged resize of mip 0 of a 2D texture into every mip of dst (box-filtered chain).
// Source formats: 8-bit RGBA/BGRA/BGRX (UNORM or sRGB), R10G10B10A2, R16G16B16A16_FLOAT.
// Destination formats: the same 8-bit formats and BC1.
HRESULT Resample(ID3D11DeviceContext* context, ID3D11Resource* source, ID3D11Resource* destination) noexcept;

// Encodes a 2D texture. DDS keeps the stored format and mip chain (legacy header where
// one exists); the image formats write mip 0 as opaque 8-bit RGB.
HRESULT Encode(ID3D11DeviceContext* context, ID3D11Resource* texture, FileFormat format, std::vector<uint8_t>& out) noexcept;
}
