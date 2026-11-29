#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <vector>

namespace frame_interpolation_test {

struct Frame {
    unsigned width, height;
    std::vector<unsigned char> color, ui, composited;
    std::vector<float> depth, motion;
};

namespace detail {

inline unsigned char channel(float value) {
    return static_cast<unsigned char>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
}

inline void setPixel(std::vector<unsigned char>& image, std::size_t pixel,
                     unsigned char r, unsigned char g, unsigned char b, unsigned char a) {
    const std::size_t offset = pixel * 4;
    image[offset + 0] = r;
    image[offset + 1] = g;
    image[offset + 2] = b;
    image[offset + 3] = a;
}

} // namespace detail

// Produces a CPU-only test frame. Motion is current-pixel -> previous-pixel,
// in pixel units for a scale of 1; RGB color is opaque RGBA8. The UI plane is
// premultiplied RGBA8 with transparent pixels outside the overlay.
inline Frame makeFrame(float step, unsigned width = 256, unsigned height = 144) {
    if (width < 72 || height < 88 || !std::isfinite(step))
        throw std::invalid_argument("frame_interpolation_test::makeFrame requires finite step, width >= 72, height >= 88");

    const std::size_t w = width;
    const std::size_t h = height;
    if (w > std::numeric_limits<std::size_t>::max() / h ||
        w * h > std::numeric_limits<std::size_t>::max() / 4 ||
        w * h > std::numeric_limits<std::size_t>::max() / 2)
        throw std::invalid_argument("frame_interpolation_test::makeFrame dimensions are too large");

    const std::size_t pixels = w * h;
    Frame frame{width, height,
                std::vector<unsigned char>(pixels * 4),
                std::vector<unsigned char>(pixels * 4, 0),
                std::vector<unsigned char>(pixels * 4),
                std::vector<float>(pixels, 0.9f),
                std::vector<float>(pixels * 2, 0.0f)};

    // Static high-frequency color pattern makes interpolation and alignment
    // errors visible while remaining identical in every generated frame.
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width; ++x) {
            const unsigned char r = static_cast<unsigned char>(32 + ((x * 13 + y * 3) % 160));
            const unsigned char g = static_cast<unsigned char>(24 + ((x * 5 + y * 11) % 176));
            const unsigned char b = static_cast<unsigned char>(40 + (((x ^ y) * 7) % 160));
            detail::setPixel(frame.color, static_cast<std::size_t>(y) * w + x, r, g, b, 255);
        }
    }

    const double displacement = 10.0 * static_cast<double>(step);
    if (!std::isfinite(displacement) ||
        displacement < static_cast<double>(std::numeric_limits<long>::min()) + 32.0 ||
        displacement > static_cast<double>(std::numeric_limits<long>::max()) - 42.0)
        throw std::invalid_argument("frame_interpolation_test::makeFrame step is outside the supported range");
    const long rectangle_x = 32 + std::lround(displacement);
    const long rectangle_y = 56;
    constexpr unsigned rectangle_size = 32;
    if (rectangle_x < 0 || rectangle_y < 0 ||
        rectangle_x + rectangle_size > static_cast<long>(width) ||
        rectangle_y + rectangle_size > static_cast<long>(height))
        throw std::invalid_argument("frame_interpolation_test::makeFrame step moves the rectangle outside the frame");

    for (unsigned dy = 0; dy < rectangle_size; ++dy) {
        for (unsigned dx = 0; dx < rectangle_size; ++dx) {
            const unsigned x = static_cast<unsigned>(rectangle_x) + dx;
            const unsigned y = static_cast<unsigned>(rectangle_y) + dy;
            const std::size_t pixel = static_cast<std::size_t>(y) * w + x;
            const unsigned char r = ((dx / 4 + dy / 4) & 1) ? 245 : 28;
            const unsigned char g = ((dx / 8) & 1) ? 72 : 220;
            const unsigned char b = ((dy / 8) & 1) ? 236 : 48;
            detail::setPixel(frame.color, pixel, r, g, b, 255);
            frame.depth[pixel] = 0.4f;
            frame.motion[pixel * 2 + 0] = -10.0f;
            frame.motion[pixel * 2 + 1] = 0.0f;
        }
    }

    // A static opaque, high-contrast UI panel over the world at top-left.
    for (unsigned y = 8; y < 24; ++y) {
        for (unsigned x = 8; x < 72; ++x) {
            const std::size_t pixel = static_cast<std::size_t>(y) * w + x;
            const bool stripe = ((x / 4 + y / 4) & 1) != 0;
            const unsigned char r = stripe ? 255 : 8;
            const unsigned char g = stripe ? 224 : 24;
            const unsigned char b = stripe ? 16 : 248;
            detail::setPixel(frame.ui, pixel, r, g, b, 255);
        }
    }

    // Alpha composite premultiplied UI over opaque scene color.
    for (std::size_t pixel = 0; pixel < pixels; ++pixel) {
        const std::size_t offset = pixel * 4;
        const float alpha = frame.ui[offset + 3] / 255.0f;
        for (std::size_t c = 0; c < 3; ++c) {
            const float foreground = frame.ui[offset + c] / 255.0f;
            const float background = frame.color[offset + c] / 255.0f;
            frame.composited[offset + c] = detail::channel(foreground + background * (1.0f - alpha));
        }
        frame.composited[offset + 3] = 255;
    }

    return frame;
}

} // namespace frame_interpolation_test

namespace frame_interpolation_test {

enum class MotionCase { Horizontal, Vertical, Diagonal };

inline Frame makeCaseFrame(MotionCase which, float step, unsigned width = 256, unsigned height = 144) {
    if (which == MotionCase::Horizontal)
        return makeFrame(step, width, height);
    if (which != MotionCase::Vertical && which != MotionCase::Diagonal)
        throw std::invalid_argument("unknown motion case");
    if (!std::isfinite(step) || width < 72 || height < 88)
        throw std::invalid_argument("invalid frame dimensions or step");
    const double x = 32.0 + (which == MotionCase::Diagonal ? std::round(10.0 * step) : 0.0);
    const double y = 56.0 + std::round(4.0 * step);
    if (x < 0 || y < 0 || x + 32.0 > width || y + 32.0 > height)
        throw std::invalid_argument("rectangle outside frame");
    const unsigned rx = static_cast<unsigned>(x), ry = static_cast<unsigned>(y);
    Frame frame = makeFrame(0, width, height);
    for (unsigned dy = 0; dy < 32; ++dy) {
        for (unsigned dx = 0; dx < 32; ++dx) {
            const unsigned px = 32 + dx, py = 56 + dy;
            const std::size_t p = static_cast<std::size_t>(py) * width + px;
            detail::setPixel(frame.color, p,
                static_cast<unsigned char>(32 + ((px * 13 + py * 3) % 160)),
                static_cast<unsigned char>(24 + ((px * 5 + py * 11) % 176)),
                static_cast<unsigned char>(40 + (((px ^ py) * 7) % 160)), 255);
            frame.depth[p] = 0.9f;
            frame.motion[p * 2] = frame.motion[p * 2 + 1] = 0.0f;
        }
    }
    for (unsigned dy = 0; dy < 32; ++dy) {
        for (unsigned dx = 0; dx < 32; ++dx) {
            const std::size_t p = static_cast<std::size_t>(ry + dy) * width + rx + dx;
            detail::setPixel(frame.color, p, ((dx / 4 + dy / 4) & 1) ? 245 : 28,
                             ((dx / 8) & 1) ? 72 : 220, ((dy / 8) & 1) ? 236 : 48, 255);
            frame.depth[p] = 0.4f;
            frame.motion[p * 2] = which == MotionCase::Diagonal ? -10.0f : 0.0f;
            frame.motion[p * 2 + 1] = -4.0f;
        }
    }
    for (std::size_t p = 0; p < frame.depth.size(); ++p) {
        const std::size_t o = p * 4;
        const float alpha = frame.ui[o + 3] / 255.0f;
        for (std::size_t c = 0; c < 3; ++c)
            frame.composited[o + c] = detail::channel(frame.ui[o + c] / 255.0f + frame.color[o + c] / 255.0f * (1.0f - alpha));
        frame.composited[o + 3] = 255;
    }
    return frame;
}

} // namespace frame_interpolation_test
