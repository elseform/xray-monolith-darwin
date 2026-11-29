#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

// OGSR font contracts, adapted for legacy Anomaly sizing and bounded decoding.
namespace font_support
{
enum class Encoding { automatic, cp1251, utf8 };

inline unsigned decode(std::uint16_t* text, std::uint16_t* positions, unsigned capacity,
    const char* source, Encoding encoding, bool multibyte)
{
    if (text && capacity) text[0] = 0;
    if (positions && capacity) positions[0] = 0;
    if (!source) return 0;
    const auto* bytes = reinterpret_cast<const unsigned char*>(source);
    // Automatic mode retains the legacy whole-string byte fallback.
    bool raw = !multibyte || encoding == Encoding::cp1251;
    if (!raw)
    {
        for (unsigned i = 0; bytes[i];)
        {
            unsigned b = bytes[i++];
            if (b < 0x80) continue;
            unsigned extra = (b >= 0xc2 && b <= 0xdf) ? 1 : (b >= 0xe0 && b <= 0xef) ? 2 : 0;
            if (!extra) { raw = true; break; }
            bool valid = true;
            for (unsigned j = 0; j < extra; ++j)
            {
                const unsigned next = bytes[i];
                if (next < 0x80 || next > 0xbf ||
                    (j == 0 && ((b == 0xe0 && next < 0xa0) || (b == 0xed && next >= 0xa0))))
                { valid = false; break; }
                ++i;
            }
            if (!valid) { raw = true; break; }
        }
    }
    unsigned count = 0, offset = 0;
    while (bytes[offset])
    {
        // Output includes a length prefix and trailing NUL. Positions include the end offset.
        if ((text || positions) && (capacity < 2 || count + 2 >= capacity)) break;
        const unsigned start = offset;
        unsigned code = bytes[offset++];
        if (!raw && code >= 0x80)
        {
            const unsigned extra = code < 0xe0 ? 1 : 2;
            code &= extra == 1 ? 0x1f : 0x0f;
            for (unsigned j = 0; j < extra; ++j) code = (code << 6) | (bytes[offset++] & 0x3f);
        }
        if (positions) positions[count] = static_cast<std::uint16_t>(start);
        ++count;
        if (text) text[count] = static_cast<std::uint16_t>(code);
        if (count == 0xfffd) break;
    }
    if (positions && capacity) positions[count] = static_cast<std::uint16_t>(offset);
    if (text && capacity >= 2)
    {
        text[0] = static_cast<std::uint16_t>(count);
        text[count + 1] = 0;
    }
    return count;
}

inline float width_scale(float height, float atlas_height, bool independent, float local, float global)
{
    return (atlas_height > 0.f ? height / atlas_height : 1.f) * (independent ? 1.f : local * global);
}
inline float height_scale(bool independent, float local, float global)
{
    return independent ? 1.f : local * global;
}
inline bool shadow_color(std::uint32_t color, std::uint32_t& shadow)
{
    const unsigned r = (color >> 16) & 255, g = (color >> 8) & 255, b = color & 255;
    if (0.299f * r + 0.587f * g + 0.114f * b < 40.f) return false;
    shadow = (std::min(color >> 24, 220u) << 24) | 0x141414;
    return true;
}

struct Layout { float x, y, bottom; };
inline Layout layout(float x, float y, float height, float height_scale, float width,
    unsigned alignment, float screen_x, float screen_y, bool shadow, bool dx11)
{
    Layout result{std::floor(x) + (shadow ? 2.f : 0.f), std::floor(y) + (shadow ? 2.f : 0.f), 0.f};
    if (alignment == 2) result.x -= std::floor(width * .5f) * screen_x;
    else if (alignment == 1) result.x -= std::floor(width) * screen_x;
    result.bottom = result.y + height * height_scale * screen_y;
    if (dx11) { result.x -= .5f; result.y -= .5f; result.bottom -= .5f; }
    return result;
}

template<class Table>
void remap_cp1251(Table& table)
{
    for (unsigned i = 0; i < 64; ++i) table[0xc0 + i] = table[0x410 + i];
    constexpr unsigned pairs[][2] = {
        {0xa8,0x401}, {0xb8,0x451}, {0xb9,0x2116}, {0x97,0x2014},
        {0xa5,0x490}, {0xb4,0x491}, {0xaa,0x404}, {0xba,0x454},
        {0xb2,0x406}, {0xb3,0x456}, {0xaf,0x407}, {0xbf,0x457}
    };
    for (const auto& pair : pairs) table[pair[0]] = table[pair[1]];
}

template<class Fonts>
auto find_font(const Fonts& fonts, const char* section) -> typename Fonts::value_type
{
    for (auto* font : fonts)
        if (!std::strcmp(font->m_font_name.c_str(), section)) return font;
    return nullptr;
}
} // namespace font_support
