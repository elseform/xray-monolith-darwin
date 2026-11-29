#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace xray::image
{
enum class Container
{
    Jpeg,
    Png,
    Bmp,
};

// rgba: tightly packed w*h*4 bytes; alpha is ignored (opaque output).
bool Encode(Container container, const uint8_t* rgba, uint32_t width, uint32_t height, std::vector<uint8_t>& out);

struct DecodedImage
{
    Container container = Container::Png;
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgba; // Straight-alpha RGBA (w * h * 4 bytes)
};

bool Decode(const void* bytes, size_t size, DecodedImage& out);
}
