#pragma once
// Shadow map size for a Darwin start. A -smapNNNN token in DARWIN_FLAGS wins (the largest one,
// as in R4's option parsing); otherwise the launcher's DARWIN_SMAP_SIZE; otherwise 2048.
// The game and the startup shader compile read the same environment, so both use one size.

#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>

namespace xr_smap_size
{
inline bool valid(unsigned size)
{
    return size == 1536 || size == 2048 || size == 2560 || size == 3072 || size == 4096;
}

// Largest valid -smapNNNN token in a flags string; 0 when there is none.
inline unsigned from_flags(const char* flags)
{
    unsigned best = 0;
    std::istringstream tokens(flags ? flags : "");
    for (std::string token; tokens >> token;)
    {
        if (token.compare(0, 5, "-smap") != 0 || token.size() != 9) continue;
        const unsigned size = unsigned(std::strtoul(token.c_str() + 5, nullptr, 10));
        if (valid(size) && size > best) best = size;
    }
    return best;
}

inline unsigned from_setting()
{
    const char* value = std::getenv("DARWIN_SMAP_SIZE");
    const unsigned size = value ? unsigned(std::strtoul(value, nullptr, 10)) : 0;
    return valid(size) ? size : 0;
}

inline unsigned effective()
{
    if (const unsigned size = from_flags(std::getenv("DARWIN_FLAGS"))) return size;
    if (const unsigned size = from_setting()) return size;
    return 2048;
}
} // namespace xr_smap_size
