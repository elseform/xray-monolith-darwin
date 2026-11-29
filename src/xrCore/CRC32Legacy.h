#pragma once

#include <cstdint>

namespace xr_crc
{
// Historical Windows SSE4.2 result, including its missing final XOR and
// complemented seed at every call. Only persisted compatibility uses this.
inline std::uint32_t legacy_sse42(const void* data, std::uint32_t size,
    std::uint32_t seed = 0) noexcept
{
    auto crc = ~seed;
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    while (size--)
    {
        crc ^= *bytes++;
        for (unsigned bit = 0; bit != 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1) ? 0x82f63b78u : 0u);
    }
    return crc;
}
}
