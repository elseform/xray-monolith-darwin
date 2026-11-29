#include "texture_export.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace xray::dds
{
namespace
{
enum class Layout
{
    Rgba8,
    Bgra8,
    Rgb10A2,
    Rgba16F,
    Bc1,
    Unsupported,
};

Layout LayoutOf(DXGI_FORMAT format)
{
    switch (format)
    {
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        return Layout::Rgba8;
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8X8_UNORM:
    case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
        return Layout::Bgra8;
    case DXGI_FORMAT_R10G10B10A2_UNORM:
        return Layout::Rgb10A2;
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
        return Layout::Rgba16F;
    case DXGI_FORMAT_BC1_UNORM:
    case DXGI_FORMAT_BC1_UNORM_SRGB:
        return Layout::Bc1;
    default:
        return Layout::Unsupported;
    }
}

float HalfToFloat(uint16_t h)
{
    const uint32_t sign = (h & 0x8000u) << 16;
    uint32_t exponent = (h >> 10) & 0x1Fu;
    uint32_t mantissa = h & 0x3FFu;
    uint32_t bits;
    if (exponent == 0)
    {
        if (mantissa == 0)
            bits = sign;
        else
        {
            exponent = 127 - 15 + 1;
            while (!(mantissa & 0x400u))
            {
                mantissa <<= 1;
                --exponent;
            }
            bits = sign | (exponent << 23) | ((mantissa & 0x3FFu) << 13);
        }
    }
    else if (exponent == 31)
        bits = sign | 0x7F800000u | (mantissa << 13);
    else
        bits = sign | ((exponent + 127 - 15) << 23) | (mantissa << 13);
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

uint8_t ToByte(float v)
{
    return (uint8_t)std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f);
}

// One pixel of a mapped row as opaque-or-not RGBA8.
void UnpackRow(Layout layout, const uint8_t* row, UINT width, uint8_t* rgba)
{
    for (UINT x = 0; x < width; ++x, rgba += 4)
    {
        switch (layout)
        {
        case Layout::Rgba8:
            std::memcpy(rgba, row + x * 4, 4);
            break;
        case Layout::Bgra8:
            rgba[0] = row[x * 4 + 2];
            rgba[1] = row[x * 4 + 1];
            rgba[2] = row[x * 4 + 0];
            rgba[3] = row[x * 4 + 3];
            break;
        case Layout::Rgb10A2:
        {
            uint32_t v;
            std::memcpy(&v, row + x * 4, 4);
            rgba[0] = (uint8_t)(((v >> 0) & 0x3FFu) * 255 / 1023);
            rgba[1] = (uint8_t)(((v >> 10) & 0x3FFu) * 255 / 1023);
            rgba[2] = (uint8_t)(((v >> 20) & 0x3FFu) * 255 / 1023);
            rgba[3] = (uint8_t)(((v >> 30) & 3u) * 85);
            break;
        }
        case Layout::Rgba16F:
        {
            uint16_t h[4];
            std::memcpy(h, row + x * 8, 8);
            for (int c = 0; c < 4; ++c)
                rgba[c] = ToByte(HalfToFloat(h[c]));
            break;
        }
        default:
            break;
        }
    }
}

// Reads mip 0 of a single-sample 2D texture as tightly packed RGBA8.
HRESULT ReadRgba8(ID3D11DeviceContext* context, ID3D11Texture2D* texture, std::vector<uint8_t>& rgba, UINT& width, UINT& height)
{
    D3D11_TEXTURE2D_DESC desc;
    texture->GetDesc(&desc);
    const Layout layout = LayoutOf(desc.Format);
    if (layout == Layout::Unsupported || layout == Layout::Bc1)
        return E_NOTIMPL;
    if (desc.SampleDesc.Count != 1)
        return E_NOTIMPL;

    ID3D11Device* device = nullptr;
    texture->GetDevice(&device);
    if (!device)
        return E_FAIL;
    D3D11_TEXTURE2D_DESC staging_desc = desc;
    staging_desc.MipLevels = 1;
    staging_desc.ArraySize = 1;
    staging_desc.Usage = D3D11_USAGE_STAGING;
    staging_desc.BindFlags = 0;
    staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    staging_desc.MiscFlags = 0;
    ID3D11Texture2D* staging = nullptr;
    HRESULT hr = device->CreateTexture2D(&staging_desc, nullptr, &staging);
    device->Release();
    if (FAILED(hr))
        return hr;

    context->CopySubresourceRegion(staging, 0, 0, 0, 0, texture, 0, nullptr);
    D3D11_MAPPED_SUBRESOURCE mapped;
    hr = context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped);
    if (SUCCEEDED(hr))
    {
        width = desc.Width;
        height = desc.Height;
        rgba.resize((size_t)width * height * 4);
        for (UINT y = 0; y < height; ++y)
            UnpackRow(layout, (const uint8_t*)mapped.pData + (size_t)y * mapped.RowPitch, width, &rgba[(size_t)y * width * 4]);
        context->Unmap(staging, 0);
    }
    staging->Release();
    return hr;
}

// Area-averaged resize of RGBA8 (premultiplication is not needed: alpha is averaged alongside).
std::vector<uint8_t> Resize(const std::vector<uint8_t>& src, UINT sw, UINT sh, UINT dw, UINT dh)
{
    std::vector<uint8_t> dst((size_t)dw * dh * 4);
    for (UINT y = 0; y < dh; ++y)
    {
        const double y0 = (double)y * sh / dh, y1 = (double)(y + 1) * sh / dh;
        for (UINT x = 0; x < dw; ++x)
        {
            const double x0 = (double)x * sw / dw, x1 = (double)(x + 1) * sw / dw;
            double sum[4] = {0, 0, 0, 0}, weight = 0;
            for (UINT sy = (UINT)y0; sy < sh && sy < y1; ++sy)
            {
                const double wy = std::min<double>(sy + 1, y1) - std::max<double>(sy, y0);
                for (UINT sx = (UINT)x0; sx < sw && sx < x1; ++sx)
                {
                    const double w = wy * (std::min<double>(sx + 1, x1) - std::max<double>(sx, x0));
                    const uint8_t* p = &src[((size_t)sy * sw + sx) * 4];
                    for (int c = 0; c < 4; ++c)
                        sum[c] += p[c] * w;
                    weight += w;
                }
            }
            uint8_t* out = &dst[((size_t)y * dw + x) * 4];
            for (int c = 0; c < 4; ++c)
                out[c] = weight > 0 ? (uint8_t)std::lround(sum[c] / weight) : 0;
        }
    }
    return dst;
}

uint16_t Pack565(const uint8_t* rgb)
{
    return (uint16_t)(((rgb[0] >> 3) << 11) | ((rgb[1] >> 2) << 5) | (rgb[2] >> 3));
}

void Unpack565(uint16_t c, int rgb[3])
{
    const int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    rgb[0] = (r << 3) | (r >> 2);
    rgb[1] = (g << 2) | (g >> 4);
    rgb[2] = (b << 3) | (b >> 2);
}

// Bounding-box endpoint fit; adequate for thumbnails.
void EncodeBc1Block(const uint8_t block[16][4], uint8_t out[8])
{
    uint8_t lo[3] = {255, 255, 255}, hi[3] = {0, 0, 0};
    for (int i = 0; i < 16; ++i)
        for (int c = 0; c < 3; ++c)
        {
            lo[c] = std::min(lo[c], block[i][c]);
            hi[c] = std::max(hi[c], block[i][c]);
        }
    // Inset the box a little: endpoints at the extremes over-expand the interior colors.
    uint8_t a[3], b[3];
    for (int c = 0; c < 3; ++c)
    {
        const int inset = (hi[c] - lo[c]) / 16;
        a[c] = (uint8_t)(hi[c] - inset);
        b[c] = (uint8_t)(lo[c] + inset);
    }
    uint16_t c0 = Pack565(a), c1 = Pack565(b);
    if (c0 < c1)
        std::swap(c0, c1);
    uint32_t indices = 0;
    if (c0 != c1)
    {
        int p[4][3];
        Unpack565(c0, p[0]);
        Unpack565(c1, p[1]);
        for (int c = 0; c < 3; ++c)
        {
            p[2][c] = (2 * p[0][c] + p[1][c]) / 3;
            p[3][c] = (p[0][c] + 2 * p[1][c]) / 3;
        }
        for (int i = 0; i < 16; ++i)
        {
            int best = 0, best_d = 1 << 30;
            for (int k = 0; k < 4; ++k)
            {
                int d = 0;
                for (int c = 0; c < 3; ++c)
                    d += (block[i][c] - p[k][c]) * (block[i][c] - p[k][c]);
                if (d < best_d)
                {
                    best_d = d;
                    best = k;
                }
            }
            indices |= (uint32_t)best << (2 * i);
        }
    }
    out[0] = (uint8_t)c0;
    out[1] = (uint8_t)(c0 >> 8);
    out[2] = (uint8_t)c1;
    out[3] = (uint8_t)(c1 >> 8);
    std::memcpy(out + 4, &indices, 4);
}

// Encodes RGBA8 pixels for one destination mip; returns the row pitch of the result.
UINT EncodePixels(Layout layout, const std::vector<uint8_t>& rgba, UINT width, UINT height, std::vector<uint8_t>& out)
{
    if (layout == Layout::Bc1)
    {
        const UINT bx = (width + 3) / 4, by = (height + 3) / 4;
        out.assign((size_t)bx * by * 8, 0);
        for (UINT y = 0; y < by; ++y)
            for (UINT x = 0; x < bx; ++x)
            {
                uint8_t block[16][4];
                for (UINT py = 0; py < 4; ++py)
                    for (UINT px = 0; px < 4; ++px)
                    {
                        // Clamp so partial edge blocks repeat the border pixels.
                        const UINT sx = std::min(x * 4 + px, width - 1), sy = std::min(y * 4 + py, height - 1);
                        std::memcpy(block[py * 4 + px], &rgba[((size_t)sy * width + sx) * 4], 4);
                    }
                EncodeBc1Block(block, &out[((size_t)y * bx + x) * 8]);
            }
        return bx * 8;
    }
    out.resize((size_t)width * height * 4);
    for (size_t i = 0; i < (size_t)width * height; ++i)
    {
        const uint8_t* s = &rgba[i * 4];
        uint8_t* d = &out[i * 4];
        if (layout == Layout::Bgra8)
        {
            d[0] = s[2];
            d[1] = s[1];
            d[2] = s[0];
        }
        else
        {
            d[0] = s[0];
            d[1] = s[1];
            d[2] = s[2];
        }
        d[3] = s[3];
    }
    return width * 4;
}

void PutU32(std::vector<uint8_t>& out, uint32_t v)
{
    for (int i = 0; i < 4; ++i)
        out.push_back((uint8_t)(v >> (8 * i)));
}

struct RawMip
{
    UINT width, height, pitch;
    std::vector<uint8_t> data; // pitch * rows, tightly packed
};

UINT BlockBytes(DXGI_FORMAT format)
{
    switch (format)
    {
    case DXGI_FORMAT_BC1_UNORM:
    case DXGI_FORMAT_BC1_UNORM_SRGB:
    case DXGI_FORMAT_BC4_UNORM:
        return 8;
    case DXGI_FORMAT_BC2_UNORM:
    case DXGI_FORMAT_BC3_UNORM:
    case DXGI_FORMAT_BC5_UNORM:
    case DXGI_FORMAT_BC7_UNORM:
        return 16;
    default:
        return 0;
    }
}

UINT PixelBytes(DXGI_FORMAT format)
{
    switch (format)
    {
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8X8_UNORM:
    case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
    case DXGI_FORMAT_R10G10B10A2_UNORM:
        return 4;
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
        return 8;
    default:
        return 0;
    }
}

HRESULT ReadRaw(ID3D11DeviceContext* context, ID3D11Texture2D* texture, const D3D11_TEXTURE2D_DESC& desc, std::vector<RawMip>& mips)
{
    const UINT block = BlockBytes(desc.Format), pixel = PixelBytes(desc.Format);
    if (!block && !pixel)
        return E_NOTIMPL;
    ID3D11Device* device = nullptr;
    texture->GetDevice(&device);
    if (!device)
        return E_FAIL;
    D3D11_TEXTURE2D_DESC staging_desc = desc;
    staging_desc.ArraySize = 1;
    staging_desc.Usage = D3D11_USAGE_STAGING;
    staging_desc.BindFlags = 0;
    staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    staging_desc.MiscFlags = 0;
    ID3D11Texture2D* staging = nullptr;
    HRESULT hr = device->CreateTexture2D(&staging_desc, nullptr, &staging);
    device->Release();
    if (FAILED(hr))
        return hr;
    context->CopyResource(staging, texture);
    for (UINT m = 0; m < desc.MipLevels && SUCCEEDED(hr); ++m)
    {
        D3D11_MAPPED_SUBRESOURCE mapped;
        hr = context->Map(staging, m, D3D11_MAP_READ, 0, &mapped);
        if (FAILED(hr))
            break;
        RawMip mip;
        mip.width = std::max(1u, desc.Width >> m);
        mip.height = std::max(1u, desc.Height >> m);
        const UINT rows = block ? (mip.height + 3) / 4 : mip.height;
        mip.pitch = block ? ((mip.width + 3) / 4) * block : mip.width * pixel;
        mip.data.resize((size_t)mip.pitch * rows);
        for (UINT r = 0; r < rows; ++r)
            std::memcpy(&mip.data[(size_t)r * mip.pitch], (const uint8_t*)mapped.pData + (size_t)r * mapped.RowPitch, mip.pitch);
        context->Unmap(staging, m);
        mips.push_back(std::move(mip));
    }
    staging->Release();
    return hr;
}

constexpr uint32_t kFourCC(char a, char b, char c, char d)
{
    return (uint32_t)(uint8_t)a | ((uint32_t)(uint8_t)b << 8) | ((uint32_t)(uint8_t)c << 16) | ((uint32_t)(uint8_t)d << 24);
}

HRESULT EncodeDds(ID3D11DeviceContext* context, ID3D11Texture2D* texture, std::vector<uint8_t>& out)
{
    D3D11_TEXTURE2D_DESC desc;
    texture->GetDesc(&desc);
    if (desc.SampleDesc.Count != 1)
        return E_NOTIMPL;
    std::vector<RawMip> mips;
    HRESULT hr = ReadRaw(context, texture, desc, mips);
    if (FAILED(hr))
        return hr;

    // Legacy pixel format where one exists, otherwise a DX10 extension header.
    uint32_t pf_flags = 0, fourcc = 0, bits = 0, rmask = 0, gmask = 0, bmask = 0, amask = 0;
    bool dx10 = false;
    switch (desc.Format)
    {
    case DXGI_FORMAT_BC1_UNORM:
        pf_flags = 4, fourcc = kFourCC('D', 'X', 'T', '1');
        break;
    case DXGI_FORMAT_BC2_UNORM:
        pf_flags = 4, fourcc = kFourCC('D', 'X', 'T', '3');
        break;
    case DXGI_FORMAT_BC3_UNORM:
        pf_flags = 4, fourcc = kFourCC('D', 'X', 'T', '5');
        break;
    case DXGI_FORMAT_R8G8B8A8_UNORM:
        pf_flags = 0x41, bits = 32, rmask = 0x000000FF, gmask = 0x0000FF00, bmask = 0x00FF0000, amask = 0xFF000000;
        break;
    case DXGI_FORMAT_B8G8R8A8_UNORM:
        pf_flags = 0x41, bits = 32, rmask = 0x00FF0000, gmask = 0x0000FF00, bmask = 0x000000FF, amask = 0xFF000000;
        break;
    case DXGI_FORMAT_B8G8R8X8_UNORM:
        pf_flags = 0x40, bits = 32, rmask = 0x00FF0000, gmask = 0x0000FF00, bmask = 0x000000FF;
        break;
    default:
        pf_flags = 4, fourcc = kFourCC('D', 'X', '1', '0'), dx10 = true;
        break;
    }

    const bool compressed = BlockBytes(desc.Format) != 0;
    out.clear();
    PutU32(out, 0x20534444); // "DDS "
    PutU32(out, 124);
    PutU32(out, 0x1007 | (mips.size() > 1 ? 0x20000 : 0) | (compressed ? 0x80000 : 0x8)); // caps, height, width, pixelformat, [mipcount], linearsize|pitch
    PutU32(out, desc.Height);
    PutU32(out, desc.Width);
    PutU32(out, compressed ? (uint32_t)mips[0].data.size() : mips[0].pitch);
    PutU32(out, 0);
    PutU32(out, (uint32_t)mips.size());
    for (int i = 0; i < 11; ++i)
        PutU32(out, 0);
    PutU32(out, 32);
    PutU32(out, pf_flags);
    PutU32(out, fourcc);
    PutU32(out, bits);
    PutU32(out, rmask);
    PutU32(out, gmask);
    PutU32(out, bmask);
    PutU32(out, amask);
    PutU32(out, 0x1000 | (mips.size() > 1 ? 0x400008 : 0)); // caps: texture [, complex | mipmap]
    PutU32(out, 0);
    PutU32(out, 0);
    PutU32(out, 0);
    PutU32(out, 0);
    if (dx10)
    {
        PutU32(out, desc.Format);
        PutU32(out, 3); // TEXTURE2D
        PutU32(out, 0);
        PutU32(out, 1);
        PutU32(out, 0);
    }
    for (const RawMip& mip : mips)
        out.insert(out.end(), mip.data.begin(), mip.data.end());
    return S_OK;
}
} // namespace

HRESULT Resample(ID3D11DeviceContext* context, ID3D11Resource* source, ID3D11Resource* destination) noexcept
{
    ID3D11Texture2D *src = nullptr, *dst = nullptr;
    HRESULT hr = E_INVALIDARG;
    if (context && source && destination && SUCCEEDED(source->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&src)) &&
        SUCCEEDED(destination->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&dst)))
    {
        D3D11_TEXTURE2D_DESC dst_desc;
        dst->GetDesc(&dst_desc);
        const Layout layout = LayoutOf(dst_desc.Format);
        if (layout == Layout::Rgba8 || layout == Layout::Bgra8 || layout == Layout::Bc1)
        {
            std::vector<uint8_t> level;
            UINT sw = 0, sh = 0;
            hr = ReadRgba8(context, src, level, sw, sh);
            if (SUCCEEDED(hr))
            {
                UINT w = sw, h = sh;
                std::vector<uint8_t> current = std::move(level);
                for (UINT m = 0; m < dst_desc.MipLevels; ++m)
                {
                    const UINT mw = std::max(1u, dst_desc.Width >> m), mh = std::max(1u, dst_desc.Height >> m);
                    // Each level is resized from the previous one; mip 0 from the source image.
                    if (mw != w || mh != h)
                        current = Resize(current, w, h, mw, mh);
                    w = mw;
                    h = mh;
                    std::vector<uint8_t> encoded;
                    const UINT pitch = EncodePixels(layout, current, w, h, encoded);
                    context->UpdateSubresource(dst, m, nullptr, encoded.data(), pitch, 0);
                }
            }
        }
        else
            hr = E_NOTIMPL;
    }
    if (src)
        src->Release();
    if (dst)
        dst->Release();
    return hr;
}

HRESULT Encode(ID3D11DeviceContext* context, ID3D11Resource* texture, FileFormat format, std::vector<uint8_t>& out) noexcept
{
    ID3D11Texture2D* tex = nullptr;
    if (!context || !texture || FAILED(texture->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&tex)))
        return E_INVALIDARG;
    HRESULT hr;
    if (format == FileFormat::Dds)
        hr = EncodeDds(context, tex, out);
    else
    {
        std::vector<uint8_t> rgba;
        UINT w = 0, h = 0;
        hr = ReadRgba8(context, tex, rgba, w, h);
        if (SUCCEEDED(hr))
        {
            const image::Container container = format == FileFormat::Jpg ? image::Container::Jpeg
                : format == FileFormat::Png                              ? image::Container::Png
                                                                         : image::Container::Bmp;
            hr = image::Encode(container, rgba.data(), w, h, out) ? S_OK : E_FAIL;
        }
    }
    tex->Release();
    return hr;
}
}
