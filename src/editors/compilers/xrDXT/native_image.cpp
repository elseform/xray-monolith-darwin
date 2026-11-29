#include "StdAfx.h"
#include "../../../Layers/xrRenderDX10/darwin/dds_loader.h"
#include "../../../Layers/xrRenderDX10/darwin/image_encode.h"
#include <squish.h>
#define BCDEC_STATIC
#define BCDEC_IMPLEMENTATION
#include "../../../3rd party/bc7/bcdec.h"
#include <stdexcept>
#include <limits>

namespace {
bool decode_tga(const std::vector<u8>& bytes, u32& width, u32& height, std::vector<u8>& rgba)
{
    if (bytes.size() < 18 || bytes[1] != 0) return false;
    const u8 type = bytes[2], bits = bytes[16], descriptor = bytes[17];
    const bool grey = type == 3 || type == 11;
    const bool rle = type == 10 || type == 11;
    if ((!grey && type != 2 && type != 10) || (grey ? bits != 8 : bits != 24 && bits != 32)) return false;
    width = u32(bytes[12]) | u32(bytes[13]) << 8;
    height = u32(bytes[14]) | u32(bytes[15]) << 8;
    if (!width || !height || width > 16384 || height > 16384) return false;
    const size_t count = size_t(width) * height, pixel_bytes = bits / 8;
    rgba.resize(count * 4);
    size_t cursor = 18 + bytes[0], written = 0;
    while (written < count) {
        size_t run = 1;
        bool repeat = false;
        if (rle) {
            if (cursor >= bytes.size()) return false;
            const u8 packet = bytes[cursor++];
            run = (packet & 127) + 1;
            repeat = packet & 128;
        }
        if (run > count - written || cursor > bytes.size() ||
            (repeat ? pixel_bytes : run * pixel_bytes) > bytes.size() - cursor) return false;
        for (size_t i = 0; i < run; ++i) {
            const auto* pixel = bytes.data() + cursor + (repeat ? 0 : i * pixel_bytes);
            size_t x = written % width, y = written / width;
            if (!(descriptor & 32)) y = height - 1 - y;
            if (descriptor & 16) x = width - 1 - x;
            auto* dest = rgba.data() + (y * width + x) * 4;
            dest[0] = grey ? pixel[0] : pixel[2];
            dest[1] = grey ? pixel[0] : pixel[1];
            dest[2] = pixel[0]; dest[3] = bits == 32 ? pixel[3] : 255;
            ++written;
        }
        cursor += repeat ? pixel_bytes : run * pixel_bytes;
    }
    return true;
}
}

void Surface_Init() {}
u32* Surface_Load(char* name, u32& width, u32& height)
{
    width = height = 0;
    string_path file;
    IReader* reader = nullptr;
    for (const char* extension : {".dds", ".tga", ".png", ".bmp", ".jpg"}) {
        xr_sprintf(file, "%s%s", name, extension);
        reader = FS.r_open("$game_textures$", file);
        if (reader) break;
    }
    if (!reader) return nullptr;
    std::vector<u8> bytes(reader->length());
    reader->r(bytes.data(), u32(bytes.size()));
    FS.r_close(reader);
    std::vector<u8> rgba;
    if (bytes.size() >= 4 && std::memcmp(bytes.data(), "DDS ", 4) == 0) {
        xray::dds::Image image;
        if (FAILED(xray::dds::Parse(bytes.data(), bytes.size(), image)) ||
            image.selected.dimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D || image.subresources.empty()) return nullptr;
        width = image.selected.width;
        height = image.selected.height;
        if (uint64_t(width) * height > std::numeric_limits<size_t>::max() / 4) return nullptr;
        rgba.resize(size_t(width) * height * 4);
        const auto& mip = image.subresources[0];
        const auto format = image.selected.format;
        const bool bc1 = format == DXGI_FORMAT_BC1_UNORM || format == DXGI_FORMAT_BC1_UNORM_SRGB;
        const bool bc2 = format == DXGI_FORMAT_BC2_UNORM || format == DXGI_FORMAT_BC2_UNORM_SRGB;
        const bool bc3 = format == DXGI_FORMAT_BC3_UNORM || format == DXGI_FORMAT_BC3_UNORM_SRGB;
        const bool bc7 = format == DXGI_FORMAT_BC7_UNORM || format == DXGI_FORMAT_BC7_UNORM_SRGB;
        if (bc1 || bc2 || bc3 || bc7) {
            for (u32 y = 0; y < height; y += 4) for (u32 x = 0; x < width; x += 4) {
                u8 block[64];
                const auto* source = static_cast<const u8*>(mip.pSysMem) + (y / 4) * mip.SysMemPitch + (x / 4) * (bc1 ? 8 : 16);
                if (bc1) bcdec_bc1(source, block, 16);
                else if (bc2) bcdec_bc2(source, block, 16);
                else if (bc3) bcdec_bc3(source, block, 16);
                else bcdec_bc7(source, block, 16);
                for (u32 by = 0; by < 4 && y + by < height; ++by)
                    for (u32 bx = 0; bx < 4 && x + bx < width; ++bx)
                        memcpy(rgba.data() + (size_t(y + by) * width + x + bx) * 4, block + (by * 4 + bx) * 4, 4);
            }
        } else {
            const bool bgra = format == DXGI_FORMAT_B8G8R8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
            const bool bgrx = format == DXGI_FORMAT_B8G8R8X8_UNORM || format == DXGI_FORMAT_B8G8R8X8_UNORM_SRGB;
            if (!bgra && !bgrx && format != DXGI_FORMAT_R8G8B8A8_UNORM && format != DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) return nullptr;
            for (u32 y = 0; y < height; ++y) for (u32 x = 0; x < width; ++x) {
                const auto* source = static_cast<const u8*>(mip.pSysMem) + y * mip.SysMemPitch + x * 4;
                auto* dest = rgba.data() + (size_t(y) * width + x) * 4;
                dest[0] = source[bgra || bgrx ? 2 : 0]; dest[1] = source[1]; dest[2] = source[bgra || bgrx ? 0 : 2]; dest[3] = bgrx ? 255 : source[3];
            }
        }
    } else {
        xray::image::DecodedImage image;
        if (xray::image::Decode(bytes.data(), bytes.size(), image)) {
            width = image.width; height = image.height; rgba = std::move(image.rgba);
        } else if (!decode_tga(bytes, width, height, rgba)) return nullptr;
    }
    auto* pixels = xr_alloc<u32>(size_t(width) * height);
    // Upstream Surface_Load returns bottom-up BGRA; compiler callers Vflip it.
    for (u32 y = 0; y < height; ++y) for (u32 x = 0; x < width; ++x) {
        const auto* pixel = rgba.data() + (size_t(y) * width + x) * 4;
        pixels[size_t(height - 1 - y) * width + x] = color_rgba(pixel[0], pixel[1], pixel[2], pixel[3]);
    }
    return pixels;
}

int CompilerDXT::Compress(const char* file, u8* source, u8*, u32 width, u32 height, u32 pitch, STextureParams* params, u32)
{
    if (!file || !source || !width || !height || uint64_t(width) * 4 > pitch || !params)
        throw std::runtime_error("Invalid compiler lightmap");
    const bool rgba = params->fmt == STextureParams::tfRGBA;
    if (!rgba && params->fmt != STextureParams::tfDXT5)
        throw std::runtime_error("Compiler lightmaps require RGBA or DXT5");
    std::vector<u8> pixels(size_t(width) * height * 4);
    for (u32 y = 0; y < height; ++y) for (u32 x = 0; x < width; ++x) {
        const auto* src = source + size_t(y) * pitch + x * 4;
        auto* dst = pixels.data() + (size_t(y) * width + x) * 4;
        dst[0] = src[0]; dst[1] = src[1]; dst[2] = src[2]; dst[3] = src[3];
    }
    // Legacy DDS header, one stored mip, BGRA8 or BC3/DXT5.
    u32 header[32]{};
    header[0] = 0x20534444; header[1] = 124;
    header[2] = 0x1007 | (rgba ? 0x8 : 0x80000);
    header[3] = height; header[4] = width;
    const size_t payload_size = rgba ? pixels.size() : size_t((width + 3) / 4) * ((height + 3) / 4) * 16;
    if (payload_size > UINT32_MAX) throw std::runtime_error("Compiler lightmap exceeds DDS size limit");
    header[5] = rgba ? width * 4 : u32(payload_size);
    header[19] = 32; header[20] = rgba ? 0x41 : 4;
    header[21] = rgba ? 0 : 0x35545844;
    header[22] = rgba ? 32 : 0;
    header[23] = rgba ? 0x00ff0000 : 0; header[24] = rgba ? 0x0000ff00 : 0;
    header[25] = rgba ? 0x000000ff : 0; header[26] = rgba ? 0xff000000 : 0;
    header[27] = 0x1000;
    std::vector<u8> compressed;
    if (!rgba) {
        compressed.resize(payload_size);
        // The engine's NVTT Squish fork takes BGRA. Pad partial blocks here;
        // its legacy CompressImage assumes dimensions divisible by four.
        size_t offset = 0;
        for (u32 y = 0; y < height; y += 4) for (u32 x = 0; x < width; x += 4) {
            u8 block[64];
            for (u32 by = 0; by < 4; ++by) for (u32 bx = 0; bx < 4; ++bx) {
                const u32 sx = std::min(x + bx, width - 1), sy = std::min(y + by, height - 1);
                memcpy(block + (by * 4 + bx) * 4, pixels.data() + (size_t(sy) * width + sx) * 4, 4);
            }
            squish::Compress(block, compressed.data() + offset, squish::kDxt5 | squish::kColourClusterFit);
            offset += 16;
        }
    }
    IWriter* writer = FS.w_open(file);
    if (!writer) throw std::runtime_error("Cannot write compiler lightmap");
    writer->w(header, sizeof(header));
    writer->w(rgba ? pixels.data() : compressed.data(), u32(payload_size));
    FS.w_close(writer);
    return 1;
}
