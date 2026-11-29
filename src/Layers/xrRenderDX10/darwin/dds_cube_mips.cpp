// native port: D3DX-style completion of short cube mip chains. Atmospherics samples sky and
// environment cubes at explicit blurred mips; without the generated levels those reads
// clamp to the sharp top level. BC levels are generated once and cached by file content.
// BC7 decodes with bcdec and re-encodes with bc7enc (src/3rd party/bc7, MIT).
#include "dds_loader.h"
#define BCDEC_STATIC
#define BCDEC_IMPLEMENTATION
#include "../../../3rd party/bc7/bcdec.h"
#include "../../../3rd party/bc7/bc7enc.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <new>
#include <string>
#include <thread>

namespace xray::dds
{
namespace
{
constexpr uint32_t kCacheVersion = 2; // bump when the filter or encoder changes

std::mutex cacheMutex;
std::string cacheDirectory;

UINT Levels(UINT w, UINT h) { UINT n = 0; for (UINT v = std::max(w, h); v; v >>= 1) ++n; return n; }

struct Rgba { uint8_t v[4]; };

// Rounded 2x2 box, edge texels repeated for odd sizes (D3DX matches within 1/255).
std::vector<Rgba> Box(const std::vector<Rgba>& above, UINT w, UINT h, UINT nw, UINT nh)
{
    std::vector<Rgba> out(size_t(nw) * nh);
    for (UINT y = 0; y < nh; ++y)
        for (UINT x = 0; x < nw; ++x)
        {
            const UINT x0 = std::min(2 * x, w - 1), x1 = std::min(2 * x + 1, w - 1);
            const UINT y0 = std::min(2 * y, h - 1), y1 = std::min(2 * y + 1, h - 1);
            for (int c = 0; c < 4; ++c)
                out[size_t(y) * nw + x].v[c] = uint8_t((above[size_t(y0) * w + x0].v[c] + above[size_t(y0) * w + x1].v[c] +
                    above[size_t(y1) * w + x0].v[c] + above[size_t(y1) * w + x1].v[c] + 2) / 4);
        }
    return out;
}

void Expand565(uint16_t c, int out[3])
{
    const int r = c >> 11, g = (c >> 5) & 63, b = c & 31;
    out[0] = r << 3 | r >> 2; out[1] = g << 2 | g >> 4; out[2] = b << 3 | b >> 2;
}
uint16_t Quantize565(const int c[3])
{
    const int r = std::clamp((c[0] * 31 + 127) / 255, 0, 31), g = std::clamp((c[1] * 63 + 127) / 255, 0, 63),
        b = std::clamp((c[2] * 31 + 127) / 255, 0, 31);
    return uint16_t(r << 11 | g << 5 | b);
}

void DecodeColour(const uint8_t* b, bool fourColour, Rgba out[16])
{
    const uint16_t c0 = uint16_t(b[0] | b[1] << 8), c1 = uint16_t(b[2] | b[3] << 8);
    int e[4][4];
    Expand565(c0, e[0]); Expand565(c1, e[1]);
    e[0][3] = e[1][3] = 255;
    const bool four = fourColour || c0 > c1;
    for (int i = 0; i < 3; ++i)
    {
        e[2][i] = four ? (2 * e[0][i] + e[1][i] + 1) / 3 : (e[0][i] + e[1][i] + 1) / 2;
        e[3][i] = four ? (e[0][i] + 2 * e[1][i] + 1) / 3 : 0;
    }
    e[2][3] = 255; e[3][3] = four ? 255 : 0;
    const uint32_t bits = uint32_t(b[4]) | uint32_t(b[5]) << 8 | uint32_t(b[6]) << 16 | uint32_t(b[7]) << 24;
    for (int t = 0; t < 16; ++t)
        for (int c = 0; c < 4; ++c) out[t].v[c] = uint8_t(e[(bits >> (2 * t)) & 3][c]);
}
void DecodeAlpha(const uint8_t* b, Rgba out[16])
{
    int a[8] = {b[0], b[1]};
    if (b[0] > b[1]) for (int i = 2; i < 8; ++i) a[i] = ((8 - i) * b[0] + (i - 1) * b[1] + 3) / 7;
    else { for (int i = 2; i < 6; ++i) a[i] = ((6 - i) * b[0] + (i - 1) * b[1] + 2) / 5; a[6] = 0; a[7] = 255; }
    uint64_t bits = 0;
    for (int i = 0; i < 6; ++i) bits |= uint64_t(b[2 + i]) << (8 * i);
    for (int t = 0; t < 16; ++t) out[t].v[3] = uint8_t(a[(bits >> (3 * t)) & 7]);
}

// Range-fit colour block: endpoints from the per-channel bounds, nearest palette index.
// Always four-colour (c0 > c1); a flat block uses index 0 only.
void EncodeColour(const Rgba px[16], uint8_t* b)
{
    int lo[3] = {255, 255, 255}, hi[3] = {0, 0, 0};
    for (int t = 0; t < 16; ++t)
        for (int c = 0; c < 3; ++c) { lo[c] = std::min(lo[c], int(px[t].v[c])); hi[c] = std::max(hi[c], int(px[t].v[c])); }
    uint16_t c0 = Quantize565(hi), c1 = Quantize565(lo);
    if (c0 < c1) std::swap(c0, c1);
    uint32_t bits = 0;
    if (c0 != c1)
    {
        int e[4][3];
        Expand565(c0, e[0]); Expand565(c1, e[1]);
        for (int i = 0; i < 3; ++i) { e[2][i] = (2 * e[0][i] + e[1][i] + 1) / 3; e[3][i] = (e[0][i] + 2 * e[1][i] + 1) / 3; }
        for (int t = 0; t < 16; ++t)
        {
            int best = 0, bestError = 1 << 30;
            for (int k = 0; k < 4; ++k)
            {
                int error = 0;
                for (int c = 0; c < 3; ++c) { const int d = int(px[t].v[c]) - e[k][c]; error += d * d; }
                if (error < bestError) { bestError = error; best = k; }
            }
            bits |= uint32_t(best) << (2 * t);
        }
    }
    b[0] = uint8_t(c0); b[1] = uint8_t(c0 >> 8); b[2] = uint8_t(c1); b[3] = uint8_t(c1 >> 8);
    b[4] = uint8_t(bits); b[5] = uint8_t(bits >> 8); b[6] = uint8_t(bits >> 16); b[7] = uint8_t(bits >> 24);
}
void EncodeAlpha(const Rgba px[16], uint8_t* b)
{
    int lo = 255, hi = 0;
    for (int t = 0; t < 16; ++t) { lo = std::min(lo, int(px[t].v[3])); hi = std::max(hi, int(px[t].v[3])); }
    b[0] = uint8_t(hi); b[1] = uint8_t(lo);
    uint64_t bits = 0;
    if (hi != lo)
    {
        int a[8] = {hi, lo};
        for (int i = 2; i < 8; ++i) a[i] = ((8 - i) * hi + (i - 1) * lo + 3) / 7;
        for (int t = 0; t < 16; ++t)
        {
            int best = 0;
            for (int k = 1; k < 8; ++k)
                if (std::abs(a[k] - px[t].v[3]) < std::abs(a[best] - px[t].v[3])) best = k;
            bits |= uint64_t(best) << (3 * t);
        }
    }
    for (int i = 0; i < 6; ++i) b[2 + i] = uint8_t(bits >> (8 * i));
}
void EncodeExplicitAlpha(const Rgba px[16], uint8_t* b)
{
    for (int t = 0; t < 16; t += 2)
        b[t / 2] = uint8_t(((px[t].v[3] * 15 + 127) / 255) | ((px[t + 1].v[3] * 15 + 127) / 255) << 4);
}

enum class Kind { Bc1, Bc2, Bc3, Bc7 };
UINT BlockBytes(Kind k) { return k == Kind::Bc1 ? 8 : 16; }

void DecodeBlock(Kind kind, const uint8_t* b, Rgba block[16])
{
    if (kind == Kind::Bc7) { bcdec_bc7(b, block, 16); return; }
    DecodeColour(kind == Kind::Bc1 ? b : b + 8, kind != Kind::Bc1, block);
    if (kind == Kind::Bc2)
        for (int t = 0; t < 16; ++t) { const int a = (b[t / 2] >> (4 * (t & 1))) & 15; block[t].v[3] = uint8_t(a * 17); }
    if (kind == Kind::Bc3) DecodeAlpha(b, block);
}

// bc7enc modes 1 and 6 (mode 6 for any alpha), linear weights: the cubes hold radiance and
// irradiance, not perceptual colour. Uber level 1 is a small cost on the generated levels.
const bc7enc_compress_block_params& Bc7Params()
{
    static const bc7enc_compress_block_params params = [] {
        bc7enc_compress_block_init();
        bc7enc_compress_block_params p;
        bc7enc_compress_block_params_init(&p);
        bc7enc_compress_block_params_init_linear_weights(&p);
        p.m_uber_level = 1;
        return p;
    }();
    return params;
}

std::vector<Rgba> Decode(Kind kind, const D3D11_SUBRESOURCE_DATA& sub, UINT w, UINT h)
{
    std::vector<Rgba> out(size_t(w) * h);
    const UINT bw = (w + 3) / 4, bh = (h + 3) / 4;
    for (UINT by = 0; by < bh; ++by)
        for (UINT bx = 0; bx < bw; ++bx)
        {
            const auto* b = static_cast<const uint8_t*>(sub.pSysMem) + size_t(by) * sub.SysMemPitch + size_t(bx) * BlockBytes(kind);
            Rgba block[16];
            DecodeBlock(kind, b, block);
            for (int t = 0; t < 16; ++t)
            {
                const UINT x = bx * 4 + t % 4, y = by * 4 + t / 4;
                if (x < w && y < h) out[size_t(y) * w + x] = block[t];
            }
        }
    return out;
}
// Decode fused with the first Box for even sizes: every 2x2 group lies inside one block, so
// the result equals Box(Decode(...)) without the full-size intermediate.
std::vector<Rgba> DecodeHalf(Kind kind, const D3D11_SUBRESOURCE_DATA& sub, UINT w, UINT h)
{
    const UINT nw = w / 2, nh = h / 2;
    std::vector<Rgba> out(size_t(nw) * nh);
    const UINT bw = (w + 3) / 4, bh = (h + 3) / 4;
    for (UINT by = 0; by < bh; ++by)
        for (UINT bx = 0; bx < bw; ++bx)
        {
            const auto* b = static_cast<const uint8_t*>(sub.pSysMem) + size_t(by) * sub.SysMemPitch + size_t(bx) * BlockBytes(kind);
            Rgba block[16];
            DecodeBlock(kind, b, block);
            for (UINT q = 0; q < 4; ++q)
            {
                const UINT x = bx * 2 + q % 2, y = by * 2 + q / 2;
                if (x >= nw || y >= nh) continue;
                const int t = int(q / 2) * 8 + int(q % 2) * 2;
                for (int c = 0; c < 4; ++c)
                    out[size_t(y) * nw + x].v[c] = uint8_t((block[t].v[c] + block[t + 1].v[c] + block[t + 4].v[c] + block[t + 5].v[c] + 2) / 4);
            }
        }
    return out;
}
void Encode(Kind kind, const std::vector<Rgba>& px, UINT w, UINT h, uint8_t* out)
{
    const UINT bw = (w + 3) / 4, bh = (h + 3) / 4;
    for (UINT by = 0; by < bh; ++by)
        for (UINT bx = 0; bx < bw; ++bx)
        {
            Rgba block[16];
            for (int t = 0; t < 16; ++t)
                block[t] = px[size_t(std::min(by * 4 + t / 4, h - 1)) * w + std::min(bx * 4 + t % 4, w - 1)];
            uint8_t* b = out + (size_t(by) * bw + bx) * BlockBytes(kind);
            if (kind == Kind::Bc7) { bc7enc_compress_block(b, block, &Bc7Params()); continue; }
            if (kind == Kind::Bc1) { EncodeColour(block, b); continue; }
            if (kind == Kind::Bc2) EncodeExplicitAlpha(block, b); else EncodeAlpha(block, b);
            EncodeColour(block, b + 8);
        }
}

uint64_t ContentHash(const void* bytes, size_t size)
{
    // 64-bit multiply-mix over words; collisions only cost a wrong cached mip, size is also keyed.
    const auto* p = static_cast<const uint8_t*>(bytes);
    uint64_t h = 0x9e3779b97f4a7c15ull ^ size;
    size_t i = 0;
    for (; i + 8 <= size; i += 8)
    {
        uint64_t w; std::memcpy(&w, p + i, 8);
        h = (h ^ (w * 0xbf58476d1ce4e5b9ull)) * 0x94d049bb133111ebull;
        h ^= h >> 31;
    }
    for (; i < size; ++i) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}

std::string CachePath(uint64_t hash, size_t size, const Image& image)
{
    std::lock_guard<std::mutex> lock(cacheMutex);
    if (cacheDirectory.empty()) return {};
    char name[96];
    std::snprintf(name, sizeof name, "%016llx-%zx-%u-%u.mips", (unsigned long long)hash, size,
        image.source.mipLevels - image.selected.mipLevels, kCacheVersion);
    return cacheDirectory + "/" + name;
}
}

void SetMipCacheDirectory(const char* path) noexcept
{
    try
    {
        std::lock_guard<std::mutex> lock(cacheMutex);
        cacheDirectory = path ? path : "";
#ifndef _WIN32
        std::replace(cacheDirectory.begin(), cacheDirectory.end(), '\\', '/');
#endif
        if (!cacheDirectory.empty())
        {
            std::error_code error;
            std::filesystem::create_directories(cacheDirectory, error);
            if (error) cacheDirectory.clear();
        }
    }
    catch (...) {}
}

HRESULT CompleteCubeChain(Image& image, const void* bytes, size_t size) noexcept
{
    auto& sel = image.selected;
    if (!(sel.miscFlags & D3D11_RESOURCE_MISC_TEXTURECUBE) || sel.dimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D)
        return S_OK;
    const UINT full = Levels(sel.width, sel.height), stored = sel.mipLevels;
    if (stored >= full || image.subresources.size() != size_t(sel.arraySize) * stored) return S_OK;
    const DXGI_FORMAT f = sel.format;
    const bool pixels = f == DXGI_FORMAT_B8G8R8A8_UNORM || f == DXGI_FORMAT_B8G8R8X8_UNORM || f == DXGI_FORMAT_R8G8B8A8_UNORM;
    Kind kind;
    if (f == DXGI_FORMAT_BC1_UNORM || f == DXGI_FORMAT_BC1_UNORM_SRGB) kind = Kind::Bc1;
    else if (f == DXGI_FORMAT_BC2_UNORM || f == DXGI_FORMAT_BC2_UNORM_SRGB) kind = Kind::Bc2;
    else if (f == DXGI_FORMAT_BC3_UNORM || f == DXGI_FORMAT_BC3_UNORM_SRGB) kind = Kind::Bc3;
    else if (f == DXGI_FORMAT_BC7_UNORM || f == DXGI_FORMAT_BC7_UNORM_SRGB) kind = Kind::Bc7;
    else if (!pixels) return S_OK;
    try
    {
        const UINT lastW = std::max(1u, sel.width >> (stored - 1)), lastH = std::max(1u, sel.height >> (stored - 1));
        // Generated levels of every face, face-major, in their stored layout.
        size_t generatedBytes = 0;
        std::vector<size_t> levelBytes;
        for (UINT mip = stored, w = lastW, h = lastH; mip < full; ++mip)
        {
            w = std::max(1u, w / 2); h = std::max(1u, h / 2);
            levelBytes.push_back(pixels ? size_t(w) * h * 4 : size_t((w + 3) / 4) * ((h + 3) / 4) * BlockBytes(kind));
            generatedBytes += levelBytes.back();
        }
        auto& storage = image.converted.emplace_back(generatedBytes * sel.arraySize);
        const std::string cache = pixels ? std::string() : CachePath(ContentHash(bytes, size), size, image);
        bool cached = false;
        if (!cache.empty())
            if (FILE* in = std::fopen(cache.c_str(), "rb"))
            {
                cached = std::fread(storage.data(), 1, storage.size(), in) == storage.size() && std::fgetc(in) == EOF;
                std::fclose(in);
            }
        auto generateFace = [&](UINT face)
        {
            const auto& last = image.subresources[size_t(face) * stored + stored - 1];
            std::vector<Rgba> level;
            UINT w = lastW, h = lastH;
            const bool fused = !pixels && w % 2 == 0 && h % 2 == 0;
            if (fused) { level = DecodeHalf(kind, last, w, h); w /= 2; h /= 2; }
            else if (pixels)
            {
                level.resize(size_t(lastW) * lastH);
                for (UINT y = 0; y < lastH; ++y)
                    std::memcpy(&level[size_t(y) * lastW], static_cast<const uint8_t*>(last.pSysMem) + size_t(y) * last.SysMemPitch, size_t(lastW) * 4);
            }
            else level = Decode(kind, last, lastW, lastH);
            uint8_t* out = storage.data() + generatedBytes * face;
            for (size_t i = 0; i < levelBytes.size(); ++i)
            {
                if (!(fused && i == 0))
                {
                    const UINT nw = std::max(1u, w / 2), nh = std::max(1u, h / 2);
                    level = Box(level, w, h, nw, nh);
                    w = nw; h = nh;
                }
                if (pixels) std::memcpy(out, level.data(), levelBytes[i]); else Encode(kind, level, w, h, out);
                out += levelBytes[i];
            }
        };
        if (!cached)
        {
            // Faces are independent; large cubes are generated in parallel (one hitch, not six).
            std::atomic<bool> failed{false};
            std::vector<std::thread> workers;
            UINT next = 1; // first face not handed to a worker
            if (size_t(lastW) * lastH >= 256 * 256)
                try
                {
                    workers.reserve(sel.arraySize - 1);
                    for (; next < sel.arraySize; ++next)
                        workers.emplace_back([&, face = next] { try { generateFace(face); } catch (...) { failed = true; } });
                }
                catch (...) {} // could not start a thread: the caller generates the rest
            try
            {
                generateFace(0);
                for (UINT face = next; face < sel.arraySize; ++face) generateFace(face);
            }
            catch (...) { failed = true; }
            for (auto& worker : workers) worker.join();
            if (failed) return E_OUTOFMEMORY;
        }
        if (!cached && !cache.empty())
        {
            // Write-then-rename keeps concurrent loaders from reading a partial file.
            static std::atomic<unsigned> serial{0};
            const std::string temp = cache + ".tmp" + std::to_string(serial++);
            if (FILE* out = std::fopen(temp.c_str(), "wb"))
            {
                const bool written = std::fwrite(storage.data(), 1, storage.size(), out) == storage.size();
                if (std::fclose(out) == 0 && written) std::rename(temp.c_str(), cache.c_str());
                else std::remove(temp.c_str());
            }
        }
        std::vector<D3D11_SUBRESOURCE_DATA> chain;
        chain.reserve(size_t(sel.arraySize) * full);
        for (UINT face = 0; face < sel.arraySize; ++face)
        {
            for (UINT mip = 0; mip < stored; ++mip) chain.push_back(image.subresources[size_t(face) * stored + mip]);
            const uint8_t* data = storage.data() + generatedBytes * face;
            UINT w = lastW, h = lastH;
            for (size_t i = 0; i < levelBytes.size(); ++i)
            {
                w = std::max(1u, w / 2); h = std::max(1u, h / 2);
                const UINT pitch = pixels ? w * 4 : ((w + 3) / 4) * BlockBytes(kind);
                chain.push_back({data, pitch, UINT(levelBytes[i])});
                data += levelBytes[i];
            }
        }
        image.subresources = std::move(chain);
        sel.mipLevels = full;
        return S_OK;
    }
    catch (const std::bad_alloc&) { return E_OUTOFMEMORY; }
    catch (...) { return E_FAIL; }
}
}
