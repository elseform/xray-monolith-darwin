#pragma once

#include <CoreFoundation/CoreFoundation.h>
#include <optional>
#include <string>
#include <utility>

namespace xr_save {
struct LoadRequest { std::string name, engine_name; };

// Main-thread handoff from the launcher to engine initialization. The request owns
// its UTF-8 display name and CP1251 engine name and survives preparation retries;
// dispatch consumes it once. The existing filesystem boundary converts CP1251 to UTF-8.
inline std::optional<LoadRequest> startup_load;

inline std::optional<std::string> engine_load_name(const std::string& name)
{
    CFStringRef text = CFStringCreateWithBytes(kCFAllocatorDefault,
        reinterpret_cast<const UInt8*>(name.data()), name.size(), kCFStringEncodingUTF8, false);
    if (!text) return std::nullopt;
    const CFRange range = CFRangeMake(0, CFStringGetLength(text));
    CFIndex bytes = 0;
    const CFIndex converted = CFStringGetBytes(text, range, kCFStringEncodingWindowsCyrillic,
        0, false, nullptr, 0, &bytes);
    std::optional<std::string> result;
    if (converted == range.length)
    {
        result = std::string(bytes, '\0');
        CFStringGetBytes(text, range, kCFStringEncodingWindowsCyrillic, 0, false,
            reinterpret_cast<UInt8*>(result->data()), bytes, nullptr);
    }
    CFRelease(text);
    return result;
}

inline std::string load_name_issue(const std::string& name)
{
    if (name.empty() || name == "." || name == "..")
        return "The save has no usable name. Rename it before loading.";
    if (name.front() == ' ' || name.back() == ' ')
        return "The save name begins or ends with a space. Rename it before loading.";
    for (unsigned char c : name)
        if (c < 32 || c == 127 || c == '/' || c == '\\')
            return "The save name contains a path separator or control character. Rename it before loading.";
    const auto encoded = engine_load_name(name);
    if (!encoded)
        return "The save name contains letters or symbols the game cannot use. Rename it using English or Cyrillic letters before loading.";
    // CALifeSimulator appends /single/alife in a string256 buffer.
    if (encoded->size() + sizeof("/single/alife") > 256)
        return "The save name is too long for the engine. Shorten it before loading.";
    return {};
}

inline bool queue_startup_load(std::string name)
{
    if (!load_name_issue(name).empty()) return false;
    auto encoded = engine_load_name(name);
    startup_load = LoadRequest{std::move(name), std::move(*encoded)};
    return true;
}

template<typename Start> bool dispatch_startup_load(Start&& start)
{
    auto request = std::exchange(startup_load, std::nullopt);
    if (!request) return false;
    // These are the existing engine event's two owned options, never console text.
    start(request->engine_name + "/single/alife/load", "localhost");
    return true;
}
} // namespace xr_save
