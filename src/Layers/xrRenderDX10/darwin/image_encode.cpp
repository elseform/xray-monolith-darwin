// JPEG / PNG / BMP encoding and decoding through ImageIO. Kept apart from the Direct3D code: the
// CoreFoundation headers and the Windows-type headers do not share a translation unit.
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>
#include <cstdint>
#include <vector>

#include "image_encode.h"

namespace xray::image
{
bool Encode(Container container, const uint8_t* rgba, uint32_t width, uint32_t height, std::vector<uint8_t>& out)
{
    if (!rgba || !width || !height)
        return false;

    CFStringRef type = container == Container::Jpeg ? CFSTR("public.jpeg")
        : container == Container::Png               ? CFSTR("public.png")
                                                    : CFSTR("com.microsoft.bmp");

    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CFDataRef pixels = CFDataCreate(kCFAllocatorDefault, rgba, (CFIndex)width * height * 4);
    CGDataProviderRef provider = CGDataProviderCreateWithCFData(pixels);
    CGImageRef image = CGImageCreate(width, height, 8, 32, (size_t)width * 4, space,
        static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipLast) | kCGBitmapByteOrderDefault, provider, nullptr, false, kCGRenderingIntentDefault);

    bool ok = false;
    if (image)
    {
        CFMutableDataRef data = CFDataCreateMutable(kCFAllocatorDefault, 0);
        CGImageDestinationRef destination = CGImageDestinationCreateWithData(data, type, 1, nullptr);
        if (destination)
        {
            CGImageDestinationAddImage(destination, image, nullptr);
            if (CGImageDestinationFinalize(destination))
            {
                const uint8_t* bytes = CFDataGetBytePtr(data);
                out.assign(bytes, bytes + CFDataGetLength(data));
                ok = true;
            }
            CFRelease(destination);
        }
        CFRelease(data);
        CGImageRelease(image);
    }
    CGDataProviderRelease(provider);
    CFRelease(pixels);
    CGColorSpaceRelease(space);
    return ok;
}

bool Decode(const void* bytes, size_t size, DecodedImage& out)
{
    if (!bytes || !size)
        return false;

    CFDataRef data = CFDataCreateWithBytesNoCopy(kCFAllocatorDefault, static_cast<const UInt8*>(bytes), (CFIndex)size, kCFAllocatorNull);
    if (!data)
        return false;

    CGImageSourceRef source = CGImageSourceCreateWithData(data, nullptr);
    CFRelease(data);
    if (!source)
        return false;

    const CFStringRef type = CGImageSourceGetType(source);
    Container container;
    if (type && CFEqual(type, CFSTR("public.png")))
        container = Container::Png;
    else if (type && CFEqual(type, CFSTR("public.jpeg")))
        container = Container::Jpeg;
    else if (type && CFEqual(type, CFSTR("com.microsoft.bmp")))
        container = Container::Bmp;
    else
    {
        CFRelease(source);
        return false;
    }

    CGImageRef image = CGImageSourceCreateImageAtIndex(source, 0, nullptr);
    CFRelease(source);
    if (!image)
        return false;

    const size_t width = CGImageGetWidth(image);
    const size_t height = CGImageGetHeight(image);
    if (!width || !height || width > 16384 || height > 16384)
    {
        CGImageRelease(image);
        return false;
    }

    out.container = container;
    out.width = (uint32_t)width;
    out.height = (uint32_t)height;
    out.rgba.resize(width * height * 4);

    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(out.rgba.data(), width, height, 8, width * 4, space,
        static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedLast) | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(space);

    if (ctx)
    {
        CGContextDrawImage(ctx, CGRectMake(0, 0, (CGFloat)width, (CGFloat)height), image);
        CGContextRelease(ctx);
    }
    CGImageRelease(image);
    if (!ctx)
        return false;

    // CoreGraphics draws premultiplied pixels; D3DX texture data uses straight alpha.
    for (size_t i = 0; i < out.rgba.size(); i += 4)
    {
        const unsigned alpha = out.rgba[i + 3];
        if (alpha && alpha < 255)
            for (size_t channel = 0; channel < 3; ++channel)
            {
                const unsigned value = (out.rgba[i + channel] * 255u + alpha / 2) / alpha;
                out.rgba[i + channel] = static_cast<uint8_t>(value > 255 ? 255 : value);
            }
    }
    return true;
}
}
