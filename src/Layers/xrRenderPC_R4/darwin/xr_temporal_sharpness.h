#pragma once
#include <cmath>
#include <cstdio>

// Shared by the console and its native contract check. Reject malformed/nonfinite
// input before quantizing, so a config cannot poison the sharpening shader.
inline bool xr_temporal_parse_sharpness(const char* text, float& value)
{
    float parsed;
    char trailing;
    if (std::sscanf(text, "%f %c", &parsed, &trailing) != 1 ||
        !std::isfinite(parsed) || parsed < 0.f || parsed > 2.f)
        return false;
    value = std::round(parsed * 10.f) * 0.1f;
    return true;
}
