// native port: end-to-end DDS sampling through the native loader, DXMT and Metal. Each texture is
// loaded with xray::dds, every subresource is copied to staging and compared byte for byte
// with the loader payload, then a compute shader fetches texels (Load, no filtering) and the
// results are compared with an independent CPU decode. Built-in synthetic cases carry
// expected values from their generator; DDS paths given as arguments use the CPU decoder
// on the loader payload. One JSON line per texture; exit 1 if any check fails.
// The same source builds on Windows (Windows comparison workflow) against WARP, Microsoft's
// reference rasterizer; --d3dx there loads through Microsoft's D3DX11 with the engine's
// load info instead, giving the D3DX descriptor and storage to compare. --lod N applies the
// engine's top-mip reduction; --dump DIR writes the fetched texels for cross-platform diffs.
#include <windows.h>
#include <d3d11.h>
#include "dds_loader.h"
#define BCDEC_STATIC
#define BCDEC_IMPLEMENTATION
#include "../3rd party/bc7/bcdec.h"
#ifdef _WIN32
#include <d3dcompiler.h>
#include <D3DX11tex.h>
#else
#include <vkd3d_shader.h>
#endif
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

namespace
{
struct F4 { float v[4]; };
ID3D11Device* device;
ID3D11DeviceContext* context;
ID3D11ComputeShader* shader;
ID3D11ComputeShader* volumeShader; // same fetch over Texture3D: slice is the depth index
ID3D11Buffer* constants;
bool integerPalette; // reference variant: 8-bit endpoint expansion and rounded integer palette
struct Options { UINT lod = 0; bool d3dx = false; std::string dump, mipCache; } options;

uint32_t Hash(uint32_t a, uint32_t b = 0, uint32_t c = 0, uint32_t d = 0)
{
    uint32_t h = a * 0x9e3779b1u ^ b * 0x85ebca77u ^ c * 0xc2b2ae3du ^ d * 0x27d4eb2fu;
    h ^= h >> 15; h *= 0x2c1b3c6du; h ^= h >> 12; h *= 0x297a2d39u; h ^= h >> 15;
    return h;
}
float Unorm(uint32_t v, int bits) { return float(v) / float((1u << bits) - 1); }
float Snorm(int v, int bits) { return std::max(-1.0f, float(v) / float((1 << (bits - 1)) - 1)); }
float Srgb(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }
float Half(uint16_t h)
{
    const uint32_t s = h >> 15, e = (h >> 10) & 31, m = h & 1023;
    float v = e == 0 ? std::ldexp(float(m), -24) : e == 31 ? (m ? NAN : INFINITY) : std::ldexp(float(m | 1024), int(e) - 25);
    return s ? -v : v;
}
float Small(uint32_t bits, int mantissa) // unsigned 5-bit-exponent float (R11G11B10)
{
    const uint32_t e = bits >> mantissa, m = bits & ((1u << mantissa) - 1);
    if (e == 31) return m ? NAN : INFINITY;
    return e == 0 ? std::ldexp(float(m), -14 - mantissa) : std::ldexp(float(m | (1u << mantissa)), int(e) - 15 - mantissa);
}
uint16_t Rd16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
uint32_t Rd32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
float Rf32(const uint8_t* p) { float f; std::memcpy(&f, p, 4); return f; }

void Rgb565(uint16_t c, float out[3])
{ out[0] = Unorm(c >> 11, 5); out[1] = Unorm((c >> 5) & 63, 6); out[2] = Unorm(c & 31, 5); }
void ColourBlock(const uint8_t* b, int x, int y, bool fourColour, F4& out)
{
    const uint16_t c0 = Rd16(b), c1 = Rd16(b + 2);
    float e0[3], e1[3]; Rgb565(c0, e0); Rgb565(c1, e1);
    const int index = (Rd32(b + 4) >> (2 * (y * 4 + x))) & 3;
    out.v[3] = 1;
    if (integerPalette)
    {
        const int a[3] = {(c0 >> 11) << 3 | (c0 >> 13), ((c0 >> 5) & 63) << 2 | ((c0 >> 9) & 3), (c0 & 31) << 3 | ((c0 >> 2) & 7)};
        const int c[3] = {(c1 >> 11) << 3 | (c1 >> 13), ((c1 >> 5) & 63) << 2 | ((c1 >> 9) & 3), (c1 & 31) << 3 | ((c1 >> 2) & 7)};
        for (int i = 0; i < 3; ++i)
        {
            int v = index == 0 ? a[i] : index == 1 ? c[i] :
                (fourColour || c0 > c1) ? (index == 2 ? (2 * a[i] + c[i] + 1) / 3 : (a[i] + 2 * c[i] + 1) / 3) :
                (index == 2 ? (a[i] + c[i] + 1) / 2 : 0);
            out.v[i] = v / 255.0f;
        }
        if (!fourColour && c0 <= c1 && index == 3) out.v[3] = 0;
        return;
    }
    for (int i = 0; i < 3; ++i)
    {
        if (index == 0) out.v[i] = e0[i];
        else if (index == 1) out.v[i] = e1[i];
        else if (fourColour || c0 > c1) out.v[i] = index == 2 ? (2 * e0[i] + e1[i]) / 3 : (e0[i] + 2 * e1[i]) / 3;
        else out.v[i] = index == 2 ? (e0[i] + e1[i]) / 2 : 0;
    }
    if (!fourColour && c0 <= c1 && index == 3) out.v[3] = 0;
}
float AlphaBlock(const uint8_t* b, int x, int y, bool sign)
{
    const float a0 = sign ? Snorm(int8_t(b[0]), 8) : Unorm(b[0], 8);
    const float a1 = sign ? Snorm(int8_t(b[1]), 8) : Unorm(b[1], 8);
    uint64_t bits = 0;
    for (int i = 0; i < 6; ++i) bits |= uint64_t(b[2 + i]) << (8 * i);
    const int index = int(bits >> (3 * (y * 4 + x))) & 7;
    if (index == 0) return a0;
    if (index == 1) return a1;
    if (integerPalette)
    {
        const int i0 = sign ? int8_t(b[0]) : b[0], i1 = sign ? int8_t(b[1]) : b[1];
        const float scale = sign ? 127.0f : 255.0f;
        auto q = [&](float v) { return std::max(-1.0f, std::round(v) / scale); };
        if (i0 > i1) return q(((8 - index) * i0 + (index - 1) * i1) / 7.0f);
        if (index == 6) return sign ? -1.0f : 0.0f;
        if (index == 7) return 1.0f;
        return q(((6 - index) * i0 + (index - 1) * i1) / 5.0f);
    }
    if ((sign ? int8_t(b[0]) > int8_t(b[1]) : b[0] > b[1])) return ((8 - index) * a0 + (index - 1) * a1) / 7;
    if (index == 6) return sign ? -1.0f : 0.0f;
    if (index == 7) return 1.0f;
    return ((6 - index) * a0 + (index - 1) * a1) / 5;
}

bool Block(DXGI_FORMAT f, UINT& bytes)
{
    switch (f)
    {
    case DXGI_FORMAT_BC1_UNORM: case DXGI_FORMAT_BC1_UNORM_SRGB: case DXGI_FORMAT_BC4_UNORM: case DXGI_FORMAT_BC4_SNORM:
        bytes = 8; return true;
    case DXGI_FORMAT_BC2_UNORM: case DXGI_FORMAT_BC2_UNORM_SRGB: case DXGI_FORMAT_BC3_UNORM: case DXGI_FORMAT_BC3_UNORM_SRGB:
    case DXGI_FORMAT_BC5_UNORM: case DXGI_FORMAT_BC5_SNORM: case DXGI_FORMAT_BC6H_UF16: case DXGI_FORMAT_BC6H_SF16:
    case DXGI_FORMAT_BC7_UNORM: case DXGI_FORMAT_BC7_UNORM_SRGB:
        bytes = 16; return true;
    default: return false;
    }
}
bool Srgb(DXGI_FORMAT f)
{
    return f == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || f == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB || f == DXGI_FORMAT_B8G8R8X8_UNORM_SRGB ||
        f == DXGI_FORMAT_BC1_UNORM_SRGB || f == DXGI_FORMAT_BC2_UNORM_SRGB || f == DXGI_FORMAT_BC3_UNORM_SRGB || f == DXGI_FORMAT_BC7_UNORM_SRGB;
}

// Independent reference decode of one texel to the D3D11 shader view (missing channels
// read 0, missing alpha 1, X channels 1). False: no reference decoder for this format.
bool Decode(DXGI_FORMAT f, const uint8_t* data, UINT pitch, UINT x, UINT y, F4& o)
{
    o = {{0, 0, 0, 1}};
    UINT bb = 0;
    if (Block(f, bb))
    {
        const uint8_t* b = data + size_t(y / 4) * pitch + size_t(x / 4) * bb;
        const int bx = x % 4, by = y % 4;
        switch (f)
        {
        case DXGI_FORMAT_BC1_UNORM: case DXGI_FORMAT_BC1_UNORM_SRGB: ColourBlock(b, bx, by, false, o); break;
        case DXGI_FORMAT_BC2_UNORM: case DXGI_FORMAT_BC2_UNORM_SRGB:
            ColourBlock(b + 8, bx, by, true, o);
            o.v[3] = Unorm((Rd16(b + 2 * by) >> (4 * bx)) & 15, 4); break;
        case DXGI_FORMAT_BC3_UNORM: case DXGI_FORMAT_BC3_UNORM_SRGB:
            ColourBlock(b + 8, bx, by, true, o); o.v[3] = AlphaBlock(b, bx, by, false); break;
        case DXGI_FORMAT_BC4_UNORM: case DXGI_FORMAT_BC4_SNORM:
            o.v[0] = AlphaBlock(b, bx, by, f == DXGI_FORMAT_BC4_SNORM); break;
        case DXGI_FORMAT_BC5_UNORM: case DXGI_FORMAT_BC5_SNORM:
            o.v[0] = AlphaBlock(b, bx, by, f == DXGI_FORMAT_BC5_SNORM);
            o.v[1] = AlphaBlock(b + 8, bx, by, f == DXGI_FORMAT_BC5_SNORM); break;
        case DXGI_FORMAT_BC7_UNORM: case DXGI_FORMAT_BC7_UNORM_SRGB:
        {
            uint8_t px[64];
            bcdec_bc7(b, px, 16);
            for (int c = 0; c < 4; ++c) o.v[c] = Unorm(px[(by * 4 + bx) * 4 + c], 8);
            break;
        }
        default: return false; // BC6H: storage only
        }
    }
    else
    {
        auto at = [&](UINT bytes) { return data + size_t(y) * pitch + size_t(x) * bytes; };
        const uint8_t* p;
        switch (f)
        {
        case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
            p = at(4); for (int i = 0; i < 4; ++i) o.v[i] = Unorm(p[i], 8); break;
        case DXGI_FORMAT_R8G8B8A8_SNORM:
            p = at(4); for (int i = 0; i < 4; ++i) o.v[i] = Snorm(int8_t(p[i]), 8); break;
        case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8X8_UNORM: case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
            p = at(4); o.v[0] = Unorm(p[2], 8); o.v[1] = Unorm(p[1], 8); o.v[2] = Unorm(p[0], 8);
            o.v[3] = (f == DXGI_FORMAT_B8G8R8X8_UNORM || f == DXGI_FORMAT_B8G8R8X8_UNORM_SRGB) ? 1 : Unorm(p[3], 8); break;
        case DXGI_FORMAT_R10G10B10A2_UNORM:
        { const uint32_t v = Rd32(at(4)); for (int i = 0; i < 3; ++i) o.v[i] = Unorm((v >> (10 * i)) & 1023, 10); o.v[3] = Unorm(v >> 30, 2); break; }
        case DXGI_FORMAT_R11G11B10_FLOAT:
        { const uint32_t v = Rd32(at(4)); o.v[0] = Small(v & 2047, 6); o.v[1] = Small((v >> 11) & 2047, 6); o.v[2] = Small(v >> 22, 5); break; }
        case DXGI_FORMAT_R9G9B9E5_SHAREDEXP:
        { const uint32_t v = Rd32(at(4)); const int e = int(v >> 27) - 24; for (int i = 0; i < 3; ++i) o.v[i] = std::ldexp(float((v >> (9 * i)) & 511), e); break; }
        case DXGI_FORMAT_B5G6R5_UNORM:
        { const uint16_t v = Rd16(at(2)); float c[3]; Rgb565(v, c); o.v[0] = c[0]; o.v[1] = c[1]; o.v[2] = c[2]; break; }
        case DXGI_FORMAT_B5G5R5A1_UNORM:
        { const uint16_t v = Rd16(at(2)); o.v[0] = Unorm((v >> 10) & 31, 5); o.v[1] = Unorm((v >> 5) & 31, 5); o.v[2] = Unorm(v & 31, 5); o.v[3] = float(v >> 15); break; }
        case DXGI_FORMAT_B4G4R4A4_UNORM:
        { const uint16_t v = Rd16(at(2)); o.v[0] = Unorm((v >> 8) & 15, 4); o.v[1] = Unorm((v >> 4) & 15, 4); o.v[2] = Unorm(v & 15, 4); o.v[3] = Unorm(v >> 12, 4); break; }
        case DXGI_FORMAT_R8G8_UNORM: p = at(2); o.v[0] = Unorm(p[0], 8); o.v[1] = Unorm(p[1], 8); break;
        case DXGI_FORMAT_R8G8_SNORM: p = at(2); o.v[0] = Snorm(int8_t(p[0]), 8); o.v[1] = Snorm(int8_t(p[1]), 8); break;
        case DXGI_FORMAT_R8_UNORM: o.v[0] = Unorm(*at(1), 8); break;
        case DXGI_FORMAT_R8_SNORM: o.v[0] = Snorm(int8_t(*at(1)), 8); break;
        case DXGI_FORMAT_A8_UNORM: o.v[3] = Unorm(*at(1), 8); break;
        case DXGI_FORMAT_R16_UNORM: o.v[0] = Unorm(Rd16(at(2)), 16); break;
        case DXGI_FORMAT_R16_SNORM: o.v[0] = Snorm(int16_t(Rd16(at(2))), 16); break;
        case DXGI_FORMAT_R16_FLOAT: o.v[0] = Half(Rd16(at(2))); break;
        case DXGI_FORMAT_R16G16_UNORM: p = at(4); o.v[0] = Unorm(Rd16(p), 16); o.v[1] = Unorm(Rd16(p + 2), 16); break;
        case DXGI_FORMAT_R16G16_SNORM: p = at(4); o.v[0] = Snorm(int16_t(Rd16(p)), 16); o.v[1] = Snorm(int16_t(Rd16(p + 2)), 16); break;
        case DXGI_FORMAT_R16G16_FLOAT: p = at(4); o.v[0] = Half(Rd16(p)); o.v[1] = Half(Rd16(p + 2)); break;
        case DXGI_FORMAT_R16G16B16A16_UNORM: p = at(8); for (int i = 0; i < 4; ++i) o.v[i] = Unorm(Rd16(p + 2 * i), 16); break;
        case DXGI_FORMAT_R16G16B16A16_SNORM: p = at(8); for (int i = 0; i < 4; ++i) o.v[i] = Snorm(int16_t(Rd16(p + 2 * i)), 16); break;
        case DXGI_FORMAT_R16G16B16A16_FLOAT: p = at(8); for (int i = 0; i < 4; ++i) o.v[i] = Half(Rd16(p + 2 * i)); break;
        case DXGI_FORMAT_R32_FLOAT: o.v[0] = Rf32(at(4)); break;
        case DXGI_FORMAT_R32G32_FLOAT: p = at(8); o.v[0] = Rf32(p); o.v[1] = Rf32(p + 4); break;
        case DXGI_FORMAT_R32G32B32A32_FLOAT: p = at(16); for (int i = 0; i < 4; ++i) o.v[i] = Rf32(p + 4 * i); break;
        default: return false;
        }
    }
    if (Srgb(f)) for (int i = 0; i < 3; ++i) o.v[i] = Srgb(o.v[i]);
    return true;
}

// Tolerance per format family. Conversion to float is exact for UNORM/SNORM/float storage;
// sRGB allows conversion rounding. BC palettes allow three quantization steps (1/255, or
// 1/127 for SNORM) against the exact float palette, compared in sRGB-encoded space for sRGB
// formats. Metal matched neither the exact nor an 8-bit integer palette: BC3 alpha follows
// 6-bit weights ((a0 * (64 - w) + a1 * w + 32) >> 6), up to ~2.4 steps from /7 (native port).
float Tolerance(DXGI_FORMAT f)
{
    UINT bb;
    if (Block(f, bb)) return (f == DXGI_FORMAT_BC4_SNORM || f == DXGI_FORMAT_BC5_SNORM) ? 3.0f / 127.0f : 3.0f / 255.0f;
    if (Srgb(f)) return 1e-3f;
    return 1e-5f;
}
float Encode(float c) { return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1 / 2.4f) - 0.055f; }

struct Expected { UINT width, height; std::vector<F4> texels; };
struct Result { std::string name, format, error; bool storage = true, sample = true, decoded = true;
    size_t texels = 0; float maxError = 0, maxIntegerError = -1, parseMs = 0, inspectMs = 0, loadMs = 0; UINT subresources = 0;
    std::string loader = "native", desc, nativeDesc; uint64_t digest = 1469598103934665603ull; };
void Digest(Result& r, const void* data, size_t size)
{ for (size_t i = 0; i < size; ++i) { r.digest ^= static_cast<const uint8_t*>(data)[i]; r.digest *= 1099511628211ull; } }
std::string Describe(UINT w, UINT h, UINT d, UINT mips, UINT array, DXGI_FORMAT f, UINT misc)
{ char t[96]; std::snprintf(t, sizeof t, "%ux%ux%u m%u a%u f%u%s", w, h, d, mips, array, unsigned(f), misc & D3D11_RESOURCE_MISC_TEXTURECUBE ? " cube" : ""); return t; }

const char* kShader = R"(
Texture2DArray<float4> source : register(t0);
RWStructuredBuffer<float4> result : register(u0);
cbuffer Params : register(b0) { uint mip, slice, columns, rows, stride, pad0, pad1, pad2; };
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= columns || id.y >= rows) return;
    result[id.y * columns + id.x] = source.Load(int4(id.x * stride, id.y * stride, slice, mip));
}
)";

bool CompileShader(const std::string& source, ID3D11ComputeShader** out)
{
#ifdef _WIN32
    ID3DBlob* code = nullptr; ID3DBlob* messages = nullptr;
    const HRESULT compiled = D3DCompile(source.data(), source.size(), "fetch", nullptr, nullptr, "main", "cs_5_0", 0, 0, &code, &messages);
    if (messages) { std::fputs(static_cast<const char*>(messages->GetBufferPointer()), stderr); messages->Release(); }
    if (FAILED(compiled)) return false;
    const HRESULT hr = device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, out);
    code->Release();
    return SUCCEEDED(hr);
#else
    vkd3d_shader_hlsl_source_info hlsl{};
    hlsl.type = VKD3D_SHADER_STRUCTURE_TYPE_HLSL_SOURCE_INFO;
    hlsl.entry_point = "main";
    hlsl.profile = "cs_5_0";
    const vkd3d_shader_compile_option compileOptions[] = {{VKD3D_SHADER_COMPILE_OPTION_API_VERSION, VKD3D_SHADER_API_VERSION_2_1}};
    vkd3d_shader_compile_info info{};
    info.type = VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO;
    info.next = &hlsl;
    info.source = {source.data(), source.size()};
    info.source_type = VKD3D_SHADER_SOURCE_HLSL;
    info.target_type = VKD3D_SHADER_TARGET_DXBC_TPF;
    info.options = compileOptions;
    info.option_count = 1;
    info.log_level = VKD3D_SHADER_LOG_WARNING;
    vkd3d_shader_code code{};
    char* messages = nullptr;
    const int result = vkd3d_shader_compile(&info, &code, &messages);
    if (messages) { std::fputs(messages, stderr); vkd3d_shader_free_messages(messages); }
    if (result != VKD3D_OK) return false;
    const HRESULT hr = device->CreateComputeShader(code.code, code.size, nullptr, out);
    vkd3d_shader_free_shader_code(&code);
    return SUCCEEDED(hr);
#endif
}

template<class T> struct Ref { T* p = nullptr; ~Ref() { if (p) p->Release(); } T** operator&() { return &p; } T* operator->() { return p; } };

Result* digestTarget;
// Byte-exact staging readback of one subresource against the loader payload.
bool Storage(ID3D11Texture2D* staging, DXGI_FORMAT format, UINT index, UINT height,
    const D3D11_SUBRESOURCE_DATA& sub, std::string& error)
{
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(staging, index, D3D11_MAP_READ, 0, &mapped))) { error = "staging map"; return false; }
    UINT bb = 0;
    const UINT rows = Block(format, bb) ? (height + 3) / 4 : height;
    bool same = true;
    for (UINT y = 0; y < rows; ++y)
    {
        const auto* row = static_cast<const uint8_t*>(mapped.pData) + size_t(y) * mapped.RowPitch;
        Digest(*digestTarget, row, sub.SysMemPitch);
        same = same && !std::memcmp(row, static_cast<const uint8_t*>(sub.pSysMem) + size_t(y) * sub.SysMemPitch, sub.SysMemPitch);
    }
    context->Unmap(staging, index);
    if (!same) error = "readback differs from payload";
    return same;
}

std::vector<F4> Fetch(ID3D11ComputeShader* program, ID3D11ShaderResourceView* view, UINT mip, UINT slice, UINT columns, UINT rows, UINT stride)
{
    const UINT count = columns * rows;
    D3D11_BUFFER_DESC bd{count * 16, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0,
        D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16};
    Ref<ID3D11Buffer> buffer, readback;
    Ref<ID3D11UnorderedAccessView> uav;
    if (FAILED(device->CreateBuffer(&bd, nullptr, &buffer))) return {};
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};
    ud.Format = DXGI_FORMAT_UNKNOWN; ud.ViewDimension = D3D11_UAV_DIMENSION_BUFFER; ud.Buffer.NumElements = count;
    if (FAILED(device->CreateUnorderedAccessView(buffer.p, &ud, &uav))) return {};
    const UINT params[8] = {mip, slice, columns, rows, stride};
    context->UpdateSubresource(constants, 0, nullptr, params, 0, 0);
    context->CSSetShader(program, nullptr, 0);
    context->CSSetShaderResources(0, 1, &view);
    context->CSSetUnorderedAccessViews(0, 1, &uav.p, nullptr);
    context->CSSetConstantBuffers(0, 1, &constants);
    context->Dispatch((columns + 7) / 8, (rows + 7) / 8, 1);
    ID3D11UnorderedAccessView* none = nullptr; ID3D11ShaderResourceView* noView = nullptr;
    context->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
    context->CSSetShaderResources(0, 1, &noView);
    D3D11_BUFFER_DESC rd{count * 16, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 16};
    if (FAILED(device->CreateBuffer(&rd, nullptr, &readback))) return {};
    context->CopyResource(readback.p, buffer.p);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(readback.p, 0, D3D11_MAP_READ, 0, &mapped))) return {};
    std::vector<F4> out(count);
    std::memcpy(out.data(), mapped.pData, count * 16);
    context->Unmap(readback.p, 0);
    return out;
}

// Volumes: per mip, each depth slice is compared and fetched; expected values come from
// the CPU decoder on the loader payload.
Result CheckVolume(Result& r, const xray::dds::Image& image)
{
    Ref<ID3D11Resource> resource;
    if (FAILED(xray::dds::CreateTexture(device, image, &resource))) { r.error = "create failed"; r.storage = r.sample = false; return r; }
    Ref<ID3D11Texture3D> texture;
    resource->QueryInterface(__uuidof(ID3D11Texture3D), reinterpret_cast<void**>(&texture));
    D3D11_TEXTURE3D_DESC desc{}; texture->GetDesc(&desc);
    D3D11_SHADER_RESOURCE_VIEW_DESC vd{};
    vd.Format = desc.Format; vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE3D; vd.Texture3D.MipLevels = desc.MipLevels;
    Ref<ID3D11ShaderResourceView> view;
    if (FAILED(device->CreateShaderResourceView(texture.p, &vd, &view))) { r.error = "view failed"; r.sample = false; return r; }
    D3D11_TEXTURE3D_DESC sd = desc;
    sd.Usage = D3D11_USAGE_STAGING; sd.BindFlags = 0; sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Ref<ID3D11Texture3D> staging;
    if (FAILED(device->CreateTexture3D(&sd, nullptr, &staging))) { r.error = "staging create"; r.storage = false; return r; }
    context->CopyResource(staging.p, texture.p);
    const float tolerance = Tolerance(desc.Format);
    UINT bb = 0;
    const bool block = Block(desc.Format, bb);
    for (UINT mip = 0; mip < desc.MipLevels; ++mip)
    {
        const auto& sub = image.subresources[mip];
        const UINT w = std::max(1u, desc.Width >> mip), h = std::max(1u, desc.Height >> mip), d = std::max(1u, desc.Depth >> mip);
        const UINT rows = block ? (h + 3) / 4 : h;
        ++r.subresources;
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(staging.p, mip, D3D11_MAP_READ, 0, &mapped))) { r.storage = false; r.error = "staging map"; continue; }
        for (UINT z = 0; z < d && r.storage; ++z)
            for (UINT y = 0; y < rows && r.storage; ++y)
                if (std::memcmp(static_cast<const uint8_t*>(mapped.pData) + size_t(z) * mapped.DepthPitch + size_t(y) * mapped.RowPitch,
                        static_cast<const uint8_t*>(sub.pSysMem) + size_t(z) * sub.SysMemSlicePitch + size_t(y) * sub.SysMemPitch, sub.SysMemPitch))
                { r.storage = false; r.error = "readback differs from payload at mip " + std::to_string(mip); }
        context->Unmap(staging.p, mip);
        for (UINT z = 0; z < d; ++z)
        {
            auto got = Fetch(volumeShader, view.p, mip, z, w, h, 1);
            if (got.size() != size_t(w) * h) { r.sample = false; r.error = "fetch failed"; continue; }
            const auto* slice = static_cast<const uint8_t*>(sub.pSysMem) + size_t(z) * sub.SysMemSlicePitch;
            for (UINT y = 0; y < h; ++y)
                for (UINT x = 0; x < w; ++x)
                {
                    F4 want;
                    if (!Decode(desc.Format, slice, sub.SysMemPitch, x, y, want)) { r.decoded = false; return r; }
                    const F4& g = got[size_t(y) * w + x];
                    for (int c = 0; c < 4; ++c)
                    {
                        const float e = std::fabs(want.v[c] - g.v[c]);
                        r.maxError = std::max(r.maxError, e);
                        if (!(e <= tolerance) && r.sample)
                        {
                            r.sample = false;
                            char text[160];
                            std::snprintf(text, sizeof text, "mip %u z %u texel %u,%u ch %d got %g want %g", mip, z, x, y, c, g.v[c], want.v[c]);
                            r.error = text;
                        }
                    }
                    ++r.texels;
                }
        }
    }
    return r;
}

void Dump(const Result& r, const std::vector<F4>& texels)
{
    if (options.dump.empty()) return;
    std::string file = r.name;
    for (char& c : file) if (c == '/' || c == '\\' || c == ':' || c == ' ') c = '_';
    if (FILE* out = std::fopen((options.dump + "/" + file + ".f32").c_str(), "ab"))
    { std::fwrite(texels.data(), sizeof(F4), texels.size(), out); std::fclose(out); }
}

const char* d3dxStep = "create"; // which D3DX11 call failed
#ifdef _WIN32
// Microsoft's loader with CRender::texture_load's load info: 2D textures get FirstMipLevel,
// the reduced size and the unreduced source mip count; cubemaps keep D3DX defaults.
HRESULT LoadD3DX(const std::vector<uint8_t>& bytes, ID3D11Resource** out)
{
    D3DX11_IMAGE_INFO info{};
    HRESULT hr = D3DX11GetImageInfoFromMemory(bytes.data(), bytes.size(), nullptr, &info, nullptr);
    if (FAILED(hr)) { d3dxStep = "image info"; return hr; }
    d3dxStep = "create";
    D3DX11_IMAGE_LOAD_INFO load;
    load.Usage = D3D11_USAGE_IMMUTABLE; load.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    load.pSrcInfo = &info;
    if (!(info.MiscFlags & D3D11_RESOURCE_MISC_TEXTURECUBE))
    {
        load.FirstMipLevel = options.lod; load.MipLevels = info.MipLevels;
        load.Width = info.Width; load.Height = info.Height;
        for (UINT l = info.MipLevels, skip = options.lod; l > 1 && skip; --l, --skip) { load.Width /= 2; load.Height /= 2; }
    }
    return D3DX11CreateTextureFromMemory(device, bytes.data(), bytes.size(), &load, nullptr, out, nullptr);
}
#endif

// Expected values per subresource; empty means decode the loader payload on the CPU.
Result Check(const std::string& name, const std::vector<uint8_t>& bytes, const std::vector<Expected>& expected)
{
    Result r; r.name = name; digestTarget = &r;
    xray::dds::Image image;
    const char* reason = nullptr;
    const auto start = std::chrono::steady_clock::now();
    if (FAILED(xray::dds::Parse(bytes.data(), bytes.size(), image, options.lod, &reason)) ||
        FAILED(xray::dds::CompleteCubeChain(image, bytes.data(), bytes.size())))
    { r.error = std::string("parse: ") + (reason ? reason : "?"); r.storage = r.sample = false; return r; }
    r.parseMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
    xray::dds::ImageInfo inspected;
    const auto inspect = std::chrono::steady_clock::now();
    if (FAILED(xray::dds::Inspect(bytes.data(), bytes.size(), inspected)) || inspected.format != image.source.format || inspected.mipLevels != image.source.mipLevels)
    { r.error = "inspect differs from parse"; r.storage = false; }
    r.inspectMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - inspect).count();
    const auto& info = image.selected;
    r.format = std::to_string(info.format);
    r.nativeDesc = Describe(info.width, info.height, info.depth, info.mipLevels, info.arraySize, info.format, info.miscFlags);
    if (info.dimension == D3D11_RESOURCE_DIMENSION_TEXTURE3D)
    {
        if (options.d3dx) { r.error = "volume: D3DX comparison not implemented"; r.decoded = false; return r; }
        r.desc = r.nativeDesc; return CheckVolume(r, image);
    }
    if (info.dimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D) { r.error = "skipped dimension"; r.decoded = false; return r; }
    Ref<ID3D11Resource> resource;
    HRESULT hr;
    // load_ms: the whole load as the engine sees it (native: parse, cube completion and
    // creation; D3DX11: its single call). Cube mips are uncached unless --mip-cache is set.
    const auto load = std::chrono::steady_clock::now();
#ifdef _WIN32
    if (options.d3dx) { r.loader = "d3dx"; hr = LoadD3DX(bytes, &resource); }
    else
#endif
    hr = xray::dds::CreateTexture(device, image, &resource);
    context->Flush();
    r.loadMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - load).count() + (options.d3dx ? 0 : r.parseMs);
    if (FAILED(hr)) { char t[48]; std::snprintf(t, sizeof t, "%s failed 0x%08x", options.d3dx ? d3dxStep : "create", unsigned(hr)); r.error = t; r.storage = r.sample = false; return r; }
    Ref<ID3D11Texture2D> texture;
    if (FAILED(resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&texture))))
    { r.error = "not a 2D resource"; r.storage = r.sample = false; return r; }
    D3D11_TEXTURE2D_DESC desc{}; texture->GetDesc(&desc);
    r.desc = Describe(desc.Width, desc.Height, 1, desc.MipLevels, desc.ArraySize, desc.Format, desc.MiscFlags);
    // A D3DX texture laid out differently from the native one is still fetched and dumped
    // (all its mips) so its shader-visible values can be diffed against the native dump.
    const bool same = desc.Width == info.width && desc.Height == info.height && desc.ArraySize == info.arraySize &&
        desc.Format == info.format && desc.MipLevels == info.mipLevels;
    if (!same && !options.d3dx) { r.storage = r.sample = false; r.error = "descriptor differs"; return r; }
    if (!same) { r.storage = r.sample = false; r.error = "descriptor differs from native loader"; }
    D3D11_SHADER_RESOURCE_VIEW_DESC vd{};
    vd.Format = desc.Format; vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
    vd.Texture2DArray.MipLevels = desc.MipLevels; vd.Texture2DArray.ArraySize = desc.ArraySize;
    Ref<ID3D11ShaderResourceView> view;
    if (FAILED(device->CreateShaderResourceView(texture.p, &vd, &view))) { r.error = "view failed"; r.sample = false; return r; }
    D3D11_TEXTURE2D_DESC sd = desc;
    sd.Usage = D3D11_USAGE_STAGING; sd.BindFlags = 0; sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    sd.MiscFlags &= D3D11_RESOURCE_MISC_TEXTURECUBE;
    Ref<ID3D11Texture2D> staging;
    if (FAILED(device->CreateTexture2D(&sd, nullptr, &staging))) { r.error = "staging create"; r.storage = false; return r; }
    context->CopyResource(staging.p, texture.p);
    const float tolerance = Tolerance(desc.Format);
    const UINT mips = same ? desc.MipLevels : std::min(desc.MipLevels, 16u);
    // Mips the loader generated (short cube chains) have no generator values: CPU-decode them.
    const UINT stored = std::min(image.source.mipLevels, info.mipLevels);
    const UINT skipped = image.source.mipLevels - stored;
    std::vector<F4> dumped;
    for (UINT slice = 0; slice < desc.ArraySize; ++slice)
        for (UINT mip = 0; mip < mips; ++mip)
        {
            const UINT index = slice * desc.MipLevels + mip;
            const UINT w = std::max(1u, desc.Width >> mip), h = std::max(1u, desc.Height >> mip);
            ++r.subresources;
            const UINT stride0 = std::max(1u, UINT(std::ceil(std::sqrt(double(w) * h / 65536.0))));
            if (!same)
            {
                auto got = Fetch(shader, view.p, mip, slice, (w + stride0 - 1) / stride0, (h + stride0 - 1) / stride0, stride0);
                dumped.insert(dumped.end(), got.begin(), got.end());
                continue;
            }
            const auto& sub = image.subresources[slice * info.mipLevels + mip];
            std::string error;
            if (!Storage(staging.p, desc.Format, index, h, sub, error) && r.storage) { r.storage = false; r.error = error + " at sub " + std::to_string(index); }
            const UINT stride = std::max(1u, UINT(std::ceil(std::sqrt(double(w) * h / 65536.0))));
            const UINT columns = (w + stride - 1) / stride, rows = (h + stride - 1) / stride;
            auto got = Fetch(shader, view.p, mip, slice, columns, rows, stride);
            if (got.size() != size_t(columns) * rows) { r.sample = false; r.error = "fetch failed"; continue; }
            dumped.insert(dumped.end(), got.begin(), got.end());
            UINT blockBytes;
            const bool block = Block(desc.Format, blockBytes);
            for (UINT y = 0; y < rows; ++y)
                for (UINT x = 0; x < columns; ++x)
                {
                    F4 want;
                    if (!expected.empty() && mip < stored)
                    {
                        const auto& e = expected[slice * image.source.mipLevels + mip + skipped];
                        want = e.texels[size_t(y * stride) * e.width + x * stride];
                    }
                    else if (!Decode(desc.Format, static_cast<const uint8_t*>(sub.pSysMem), sub.SysMemPitch, x * stride, y * stride, want))
                    { r.decoded = false; x = columns; y = rows; break; }
                    const F4& g = got[size_t(y) * columns + x];
                    if (block)
                    {
                        F4 alt; integerPalette = true;
                        if (Decode(desc.Format, static_cast<const uint8_t*>(sub.pSysMem), sub.SysMemPitch, x * stride, y * stride, alt))
                            for (int c = 0; c < 4; ++c) r.maxIntegerError = std::max(r.maxIntegerError, std::fabs(alt.v[c] - g.v[c]));
                        integerPalette = false;
                    }
                    for (int c = 0; c < 4; ++c)
                    {
                        const bool encoded = c < 3 && Srgb(desc.Format) && block;
                        const float a = encoded ? Encode(want.v[c]) : want.v[c], b = encoded ? Encode(g.v[c]) : g.v[c];
                        const float d = (std::isnan(a) && std::isnan(b)) ? 0 : std::fabs(a - b);
                        if (!(d <= r.maxError)) r.maxError = std::isnan(d) ? INFINITY : d;
                        if (!(d <= tolerance) && r.sample)
                        {
                            r.sample = false;
                            char text[160];
                            std::snprintf(text, sizeof text, "sub %u texel %u,%u ch %d got %g want %g", index, x * stride, y * stride, c, g.v[c], want.v[c]);
                            r.error = text;
                        }
                    }
                    ++r.texels;
                }
        }
    Dump(r, dumped);
    return r;
}

// ------------------------------------------------------------------ synthetic cases
void Put(std::vector<uint8_t>& b, size_t o, uint32_t v) { for (int i = 0; i < 4; ++i) b[o + i] = uint8_t(v >> (8 * i)); }
uint32_t CC(const char* s) { return uint32_t(s[0]) | uint32_t(s[1]) << 8 | uint32_t(s[2]) << 16 | uint32_t(s[3]) << 24; }
struct Builder
{
    std::vector<uint8_t> bytes = std::vector<uint8_t>(128);
    std::vector<Expected> expected;
    Builder(UINT w, UINT h, UINT mips)
    { Put(bytes, 0, CC("DDS ")); Put(bytes, 4, 124); Put(bytes, 8, 0x1007 | 0x20000); Put(bytes, 12, h); Put(bytes, 16, w);
      Put(bytes, 28, mips); Put(bytes, 76, 32); Put(bytes, 108, 0x1000 | (mips > 1 ? 0x400008 : 0)); }
    void FourCC(const char* cc) { Put(bytes, 80, 4); Put(bytes, 84, CC(cc)); }
    void Masks(UINT flags, UINT bits, UINT r, UINT g, UINT b, UINT a)
    { Put(bytes, 80, flags); Put(bytes, 88, bits); Put(bytes, 92, r); Put(bytes, 96, g); Put(bytes, 100, b); Put(bytes, 104, a); }
    void Dx10(DXGI_FORMAT f, UINT misc = 0, UINT array = 1)
    { FourCC("DX10"); bytes.resize(148); Put(bytes, 128, f); Put(bytes, 132, 3); Put(bytes, 136, misc); Put(bytes, 140, array); }
    void Cube() { Put(bytes, 108, 0x1008 | 0x400000); Put(bytes, 112, 0xfe00); }
};
using Texel = std::function<F4(UINT x, UINT y, UINT mip, UINT face, std::vector<uint8_t>& out)>;
// Uncompressed: per texel, `texel` appends its bytes and returns the expected sample.
Builder Pixels(UINT w, UINT h, UINT mips, UINT faces, UINT padTo, const std::function<void(Builder&)>& header, const Texel& texel)
{
    Builder b(w, h, mips); header(b);
    for (UINT face = 0; face < faces; ++face)
        for (UINT mip = 0; mip < mips; ++mip)
        {
            const UINT mw = std::max(1u, w >> mip), mh = std::max(1u, h >> mip);
            Expected e{mw, mh, {}};
            for (UINT y = 0; y < mh; ++y)
            {
                const size_t start = b.bytes.size();
                for (UINT x = 0; x < mw; ++x) e.texels.push_back(texel(x, y, mip, face, b.bytes));
                while ((b.bytes.size() - start) % padTo) b.bytes.push_back(0xcd);
            }
            b.expected.push_back(std::move(e));
        }
    return b;
}
// Block compressed: random blocks with forced mode coverage; expected via the reference decoder.
Builder Blocks(UINT w, UINT h, UINT mips, const std::function<void(Builder&)>& header, DXGI_FORMAT f, UINT seed, UINT faces = 1)
{
    Builder b(w, h, mips); header(b);
    UINT bb = 0; Block(f, bb);
    for (UINT index = 0; index < faces * mips; ++index)
    {
        const UINT mip = index % mips, face = index / mips;
        const UINT mw = std::max(1u, w >> mip), mh = std::max(1u, h >> mip), bw = (mw + 3) / 4, bh = (mh + 3) / 4;
        std::vector<uint8_t> level(size_t(bw) * bh * bb);
        for (size_t i = 0; i < level.size(); ++i) level[i] = uint8_t(Hash(seed + 97 * face, mip, UINT(i)));
        for (size_t k = 0; k < size_t(bw) * bh; ++k)
        {
            uint8_t* blk = level.data() + k * bb;
            const bool swap = k & 1; // alternate endpoint order: covers both BC1/BC3/BC4 modes
            auto order16 = [&](uint8_t* p) { uint16_t a = Rd16(p), c = Rd16(p + 2); if ((a > c) == swap) { p[0] = uint8_t(c); p[1] = uint8_t(c >> 8); p[2] = uint8_t(a); p[3] = uint8_t(a >> 8); } };
            auto order8 = [&](uint8_t* p) { if ((p[0] > p[1]) == swap) std::swap(p[0], p[1]); };
            if (f == DXGI_FORMAT_BC1_UNORM || f == DXGI_FORMAT_BC1_UNORM_SRGB) order16(blk);
            if (f == DXGI_FORMAT_BC3_UNORM || f == DXGI_FORMAT_BC4_UNORM || f == DXGI_FORMAT_BC5_UNORM) order8(blk);
            if (f == DXGI_FORMAT_BC7_UNORM || f == DXGI_FORMAT_BC7_UNORM_SRGB) // cycle all eight modes
            { const UINT m = UINT(k % 8); blk[0] = uint8_t((blk[0] & ~((2u << m) - 1)) | (1u << m)); }
        }
        Expected e{mw, mh, {}};
        for (UINT y = 0; y < mh; ++y) for (UINT x = 0; x < mw; ++x)
        { F4 t; Decode(f, level.data(), bw * bb, x, y, t); e.texels.push_back(t); }
        b.bytes.insert(b.bytes.end(), level.begin(), level.end());
        b.expected.push_back(std::move(e));
    }
    return b;
}
uint8_t V(UINT x, UINT y, UINT mip, UINT face, UINT channel) { return uint8_t(Hash(x, y, mip * 8 + face, channel)); }

std::vector<std::pair<std::string, Builder>> Synthetic()
{
    std::vector<std::pair<std::string, Builder>> cases;
    auto add = [&](const char* name, Builder b) { cases.emplace_back(name, std::move(b)); };
    auto rgba = [](Builder& b) { b.Masks(0x41, 32, 0xff, 0xff00, 0xff0000, 0xff000000); };
    add("rgba8-odd-13x7", Pixels(13, 7, 4, 1, 1, rgba, [](UINT x, UINT y, UINT m, UINT f, std::vector<uint8_t>& o) {
        F4 e; for (UINT c = 0; c < 4; ++c) { o.push_back(V(x, y, m, f, c)); e.v[c] = Unorm(V(x, y, m, f, c), 8); } return e; }));
    add("bgra8", Pixels(8, 4, 3, 1, 1, [](Builder& b) { b.Masks(0x41, 32, 0xff0000, 0xff00, 0xff, 0xff000000); },
        [](UINT x, UINT y, UINT m, UINT f, std::vector<uint8_t>& o) {
        uint8_t c[4]; for (UINT i = 0; i < 4; ++i) c[i] = V(x, y, m, f, i);
        o.insert(o.end(), {c[2], c[1], c[0], c[3]}); return F4{{Unorm(c[0], 8), Unorm(c[1], 8), Unorm(c[2], 8), Unorm(c[3], 8)}}; }));
    add("bgrx8-opaque", Pixels(8, 4, 1, 1, 1, [](Builder& b) { b.Masks(0x40, 32, 0xff0000, 0xff00, 0xff, 0); },
        [](UINT x, UINT y, UINT m, UINT f, std::vector<uint8_t>& o) {
        uint8_t c[3]; for (UINT i = 0; i < 3; ++i) c[i] = V(x, y, m, f, i);
        o.insert(o.end(), {c[2], c[1], c[0], 0x13}); return F4{{Unorm(c[0], 8), Unorm(c[1], 8), Unorm(c[2], 8), 1}}; }));
    add("rgbx8-converted", Pixels(6, 5, 3, 1, 1, [](Builder& b) { b.Masks(0x40, 32, 0xff, 0xff00, 0xff0000, 0); },
        [](UINT x, UINT y, UINT m, UINT f, std::vector<uint8_t>& o) {
        uint8_t c[3]; for (UINT i = 0; i < 3; ++i) c[i] = V(x, y, m, f, i);
        o.insert(o.end(), {c[0], c[1], c[2], 0x77}); return F4{{Unorm(c[0], 8), Unorm(c[1], 8), Unorm(c[2], 8), 1}}; }));
    {
        // BGR24 with DWORD-padded rows declared by pitch: width 5 -> 15 bytes, pitch 16.
        auto header = [](Builder& b) { b.Masks(0x40, 24, 0xff0000, 0xff00, 0xff, 0); Put(b.bytes, 8, 0x100f); Put(b.bytes, 20, 16); };
        add("bgr24-padded", Pixels(5, 3, 1, 1, 4, header, [](UINT x, UINT y, UINT m, UINT f, std::vector<uint8_t>& o) {
            uint8_t c[3]; for (UINT i = 0; i < 3; ++i) c[i] = V(x, y, m, f, i);
            o.insert(o.end(), {c[2], c[1], c[0]}); return F4{{Unorm(c[0], 8), Unorm(c[1], 8), Unorm(c[2], 8), 1}}; }));
        add("rgb24", Pixels(4, 4, 3, 1, 1, [](Builder& b) { b.Masks(0x40, 24, 0xff, 0xff00, 0xff0000, 0); },
            [](UINT x, UINT y, UINT m, UINT f, std::vector<uint8_t>& o) {
            uint8_t c[3]; for (UINT i = 0; i < 3; ++i) c[i] = V(x, y, m, f, i);
            o.insert(o.end(), {c[0], c[1], c[2]}); return F4{{Unorm(c[0], 8), Unorm(c[1], 8), Unorm(c[2], 8), 1}}; }));
    }
    add("l8", Pixels(8, 8, 4, 1, 1, [](Builder& b) { b.Masks(0x20000, 8, 0xff, 0, 0, 0); },
        [](UINT x, UINT y, UINT m, UINT f, std::vector<uint8_t>& o) { uint8_t l = V(x, y, m, f, 0); o.push_back(l); return F4{{Unorm(l, 8), Unorm(l, 8), Unorm(l, 8), 1}}; }));
    add("l16", Pixels(4, 4, 1, 1, 1, [](Builder& b) { b.Masks(0x20000, 16, 0xffff, 0, 0, 0); },
        [](UINT x, UINT y, UINT m, UINT f, std::vector<uint8_t>& o) { uint16_t l = uint16_t(Hash(x, y, m)); o.push_back(uint8_t(l)); o.push_back(uint8_t(l >> 8)); return F4{{Unorm(l, 16), Unorm(l, 16), Unorm(l, 16), 1}}; }));
    add("a8l8", Pixels(4, 4, 1, 1, 1, [](Builder& b) { b.Masks(0x20001, 16, 0xff, 0, 0, 0xff00); },
        [](UINT x, UINT y, UINT m, UINT f, std::vector<uint8_t>& o) { uint8_t l = V(x, y, m, f, 0), a = V(x, y, m, f, 3); o.push_back(l); o.push_back(a); return F4{{Unorm(l, 8), Unorm(l, 8), Unorm(l, 8), Unorm(a, 8)}}; }));
    add("a8", Pixels(4, 4, 1, 1, 1, [](Builder& b) { b.Masks(0x2, 8, 0, 0, 0, 0xff); },
        [](UINT x, UINT y, UINT m, UINT f, std::vector<uint8_t>& o) { uint8_t a = V(x, y, m, f, 3); o.push_back(a); return F4{{0, 0, 0, Unorm(a, 8)}}; }));
    add("r5g6b5", Pixels(4, 4, 1, 1, 1, [](Builder& b) { b.Masks(0x40, 16, 0xf800, 0x7e0, 0x1f, 0); },
        [](UINT x, UINT y, UINT m, UINT f, std::vector<uint8_t>& o) { uint16_t v = uint16_t(Hash(x, y)); o.push_back(uint8_t(v)); o.push_back(uint8_t(v >> 8));
            return F4{{Unorm(v >> 11, 5), Unorm((v >> 5) & 63, 6), Unorm(v & 31, 5), 1}}; }));
    add("rgba8-srgb", Pixels(8, 8, 4, 1, 1, [](Builder& b) { b.Dx10(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB); },
        [](UINT x, UINT y, UINT m, UINT f, std::vector<uint8_t>& o) {
        F4 e; for (UINT c = 0; c < 4; ++c) { o.push_back(V(x, y, m, f, c)); e.v[c] = c < 3 ? Srgb(Unorm(V(x, y, m, f, c), 8)) : Unorm(V(x, y, m, f, c), 8); } return e; }));
    add("rgba8-snorm", Pixels(4, 4, 3, 1, 1, [](Builder& b) { b.Dx10(DXGI_FORMAT_R8G8B8A8_SNORM); },
        [](UINT x, UINT y, UINT m, UINT f, std::vector<uint8_t>& o) {
        F4 e; for (UINT c = 0; c < 4; ++c) { uint8_t v = x == 0 && c == 0 ? 0x80 : V(x, y, m, f, c); o.push_back(v); e.v[c] = Snorm(int8_t(v), 8); } return e; }));
    add("rgba16f-fourcc113", Pixels(4, 4, 1, 1, 1, [](Builder& b) { b.FourCC("q\0\0\0"); Put(b.bytes, 84, 113); },
        [](UINT x, UINT y, UINT m, UINT f, std::vector<uint8_t>& o) {
        F4 e; for (UINT c = 0; c < 4; ++c) { uint16_t h = uint16_t(Hash(x, y, c) & 0x7bff); o.push_back(uint8_t(h)); o.push_back(uint8_t(h >> 8)); e.v[c] = Half(h); } return e; }));
    add("r32f-fourcc114", Pixels(4, 4, 1, 1, 1, [](Builder& b) { Put(b.bytes, 80, 4); Put(b.bytes, 84, 114); },
        [](UINT x, UINT y, UINT m, UINT f, std::vector<uint8_t>& o) {
        float v = float(int(Hash(x, y) % 20001) - 10000) / 77.0f; uint8_t raw[4]; std::memcpy(raw, &v, 4); o.insert(o.end(), raw, raw + 4); return F4{{v, 0, 0, 1}}; }));
    add("bgra8-cube-3mips", Pixels(8, 8, 3, 6, 1, [](Builder& b) { b.Masks(0x41, 32, 0xff0000, 0xff00, 0xff, 0xff000000); b.Cube(); },
        [](UINT x, UINT y, UINT m, UINT f, std::vector<uint8_t>& o) {
        uint8_t c[4]; for (UINT i = 0; i < 4; ++i) c[i] = V(x, y, m, f, i);
        o.insert(o.end(), {c[2], c[1], c[0], c[3]}); return F4{{Unorm(c[0], 8), Unorm(c[1], 8), Unorm(c[2], 8), Unorm(c[3], 8)}}; }));
    auto cubeTexel = [](UINT x, UINT y, UINT m, UINT f, std::vector<uint8_t>& o) {
        uint8_t c[4]; for (UINT i = 0; i < 4; ++i) c[i] = V(x, y, m, f, i);
        o.insert(o.end(), {c[2], c[1], c[0], c[3]}); return F4{{Unorm(c[0], 8), Unorm(c[1], 8), Unorm(c[2], 8), Unorm(c[3], 8)}}; };
    auto bgraCube = [](Builder& b) { b.Masks(0x41, 32, 0xff0000, 0xff00, 0xff, 0xff000000); b.Cube(); };
    add("bgra8-cube-partial-2of4", Pixels(8, 8, 2, 6, 1, bgraCube, cubeTexel));
    add("bgra8-cube-no-mips", Pixels(8, 8, 1, 6, 1, bgraCube, cubeTexel));
    add("bgra8-partial-3of6", Pixels(32, 16, 3, 1, 1, [](Builder& b) { b.Masks(0x41, 32, 0xff0000, 0xff00, 0xff, 0xff000000); }, cubeTexel));
    auto fourcc = [](const char* cc) { return [cc](Builder& b) { b.FourCC(cc); }; };
    add("dxt1-both-modes", Blocks(16, 16, 5, fourcc("DXT1"), DXGI_FORMAT_BC1_UNORM, 1));
    add("dxt1-6x6", Blocks(6, 6, 3, fourcc("DXT1"), DXGI_FORMAT_BC1_UNORM, 2));
    add("dxt2-premultiplied", Blocks(8, 8, 4, fourcc("DXT2"), DXGI_FORMAT_BC2_UNORM, 3));
    add("dxt3", Blocks(8, 8, 4, fourcc("DXT3"), DXGI_FORMAT_BC2_UNORM, 4));
    add("dxt5-both-modes", Blocks(16, 8, 5, fourcc("DXT5"), DXGI_FORMAT_BC3_UNORM, 5));
    add("dxt5-partial-2of4", Blocks(8, 8, 2, fourcc("DXT5"), DXGI_FORMAT_BC3_UNORM, 6));
    add("ati1-bc4", Blocks(8, 8, 4, fourcc("ATI1"), DXGI_FORMAT_BC4_UNORM, 7));
    add("ati2-bc5", Blocks(8, 8, 4, fourcc("ATI2"), DXGI_FORMAT_BC5_UNORM, 8));
    add("bc5s", Blocks(8, 8, 4, fourcc("BC5S"), DXGI_FORMAT_BC5_SNORM, 9));
    // Short BC cube chains: the loader re-encodes the missing levels; generated mips are
    // checked against the CPU decode of the loader payload (D3DX values via --d3dx dumps).
    add("dxt1-cube-no-mips", Blocks(16, 16, 1, [](Builder& b) { b.FourCC("DXT1"); b.Cube(); }, DXGI_FORMAT_BC1_UNORM, 12, 6));
    add("dxt5-cube-partial-2of5", Blocks(16, 16, 2, [](Builder& b) { b.FourCC("DXT5"); b.Cube(); }, DXGI_FORMAT_BC3_UNORM, 13, 6));
    auto bc7Cube = [](Builder& b) { b.Dx10(DXGI_FORMAT_BC7_UNORM, D3D11_RESOURCE_MISC_TEXTURECUBE); b.Cube(); };
    add("bc7-cube-no-mips", Blocks(16, 16, 1, bc7Cube, DXGI_FORMAT_BC7_UNORM, 14, 6));
    add("bc7-cube-partial", Blocks(16, 16, 2, bc7Cube, DXGI_FORMAT_BC7_UNORM, 15, 6));
    add("bc1-srgb-dx10", Blocks(8, 8, 4, [](Builder& b) { b.Dx10(DXGI_FORMAT_BC1_UNORM_SRGB); }, DXGI_FORMAT_BC1_UNORM_SRGB, 10));
    {
        // Volumes (expectations from the CPU decoder): RGBA8 5x3x3 with 2 mips, DXT1 8x8x4 with 3 mips.
        Builder rgbaVolume(5, 3, 2); rgbaVolume.Masks(0x41, 32, 0xff, 0xff00, 0xff0000, 0xff000000);
        Put(rgbaVolume.bytes, 24, 3); Put(rgbaVolume.bytes, 112, 0x200000);
        for (UINT i = 0; i < 5 * 3 * 3 * 4 + 2 * 1 * 1 * 4; ++i) rgbaVolume.bytes.push_back(uint8_t(Hash(i, 31)));
        cases.emplace_back("rgba8-volume", std::move(rgbaVolume));
        Builder bcVolume(8, 8, 3); bcVolume.FourCC("DXT1"); Put(bcVolume.bytes, 24, 4); Put(bcVolume.bytes, 112, 0x200000);
        for (UINT i = 0; i < 4 * 32 + 2 * 8 + 8; ++i) bcVolume.bytes.push_back(uint8_t(Hash(i, 47)));
        cases.emplace_back("dxt1-volume", std::move(bcVolume));
    }
    add("bc3-srgb-dx10", Blocks(8, 8, 4, [](Builder& b) { b.Dx10(DXGI_FORMAT_BC3_UNORM_SRGB); }, DXGI_FORMAT_BC3_UNORM_SRGB, 11));
    return cases;
}

std::string Json(const std::string& s)
{
    std::string out;
    for (char c : s) { if (c == '"' || c == '\\') out += '\\'; out += (unsigned char)c < 32 ? ' ' : c; }
    return out;
}
void Print(const Result& r)
{
    std::printf("{\"name\":\"%s\",\"format\":\"%s\",\"subresources\":%u,\"storage\":%s,\"sample\":%s,\"decoded\":%s,"
        "\"texels\":%zu,\"max_error\":%.9g,\"max_integer_error\":%.9g,\"loader\":\"%s\",\"lod\":%u,\"desc\":\"%s\","
        "\"native_desc\":\"%s\",\"digest\":\"%016llx\",\"parse_ms\":%.3f,\"inspect_ms\":%.3f,\"load_ms\":%.3f,\"error\":\"%s\"}\n", Json(r.name).c_str(), r.format.c_str(), r.subresources,
        r.storage ? "true" : "false", r.sample ? "true" : "false", r.decoded ? "true" : "false",
        r.texels, r.maxError, r.maxIntegerError, r.loader.c_str(), options.lod, r.desc.c_str(), r.nativeDesc.c_str(),
        (unsigned long long)r.digest, r.parseMs, r.inspectMs, r.loadMs, Json(r.error).c_str());
}
}

int main(int argc, char** argv)
{
    std::vector<std::string> files;
    bool synthetic = argc < 2;
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--synthetic") synthetic = true;
        else if (arg == "--d3dx") options.d3dx = true;
        else if (arg == "--lod" && i + 1 < argc) options.lod = UINT(std::atoi(argv[++i]));
        else if (arg == "--dump" && i + 1 < argc) options.dump = argv[++i];
        else if (arg == "--mip-cache" && i + 1 < argc) options.mipCache = argv[++i];
        else files.push_back(arg);
    }
    if (!options.mipCache.empty()) xray::dds::SetMipCacheDirectory(options.mipCache.c_str());
#ifdef _WIN32
    const D3D_DRIVER_TYPE driver = D3D_DRIVER_TYPE_WARP;
#else
    const D3D_DRIVER_TYPE driver = D3D_DRIVER_TYPE_HARDWARE;
    if (options.d3dx) { std::fprintf(stderr, "--d3dx needs Microsoft's D3DX11 (Windows)\n"); return 2; }
#endif
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0};
    D3D_FEATURE_LEVEL level{};
    if (FAILED(D3D11CreateDevice(nullptr, driver, nullptr, 0, levels, 1, D3D11_SDK_VERSION, &device, &level, &context)))
    { std::fprintf(stderr, "D3D11CreateDevice failed\n"); return 2; }
    std::string volume = kShader;
    volume.replace(volume.find("Texture2DArray<float4>"), 22, "Texture3D<float4>");
    D3D11_BUFFER_DESC cb{32, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
    if (!CompileShader(kShader, &shader) || !CompileShader(volume, &volumeShader) || FAILED(device->CreateBuffer(&cb, nullptr, &constants)))
    { std::fprintf(stderr, "compute shader setup failed\n"); return 2; }
    // D3DX runs report differences from the native loader; they are findings, not failures.
    bool ok = true;
    auto run = [&](const std::string& name, const std::vector<uint8_t>& bytes, const std::vector<Expected>& expected) {
        auto r = Check(name, bytes, expected);
        ok &= options.d3dx || (r.storage && r.sample && (r.decoded || expected.empty()));
        Print(r);
        context->Flush();
    };
    if (synthetic)
        for (auto& [name, b] : Synthetic()) run("synthetic/" + name, b.bytes, b.expected);
    for (const auto& path : files)
    {
        std::ifstream file(path, std::ios::binary);
        run(path, std::vector<uint8_t>((std::istreambuf_iterator<char>(file)), {}), {});
    }
    shader->Release(); volumeShader->Release(); constants->Release(); context->Release(); device->Release();
    return ok ? 0 : 1;
}
