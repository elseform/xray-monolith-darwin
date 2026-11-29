#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>

inline std::optional<std::string> xr_prepare_shader_source(
    std::string_view name, bool pixel, std::span<const char> source)
{
    if (pixel && name == "ssfx_ao")
    {
        // In SSS23 the inner loop tests j but advances i. DXIL validation
        // rejects the resulting loop, and the shader indexes the sample array by i.
        constexpr std::string_view broken = "for (int j = 1; j <= 2; i++)";
        const std::string_view text(source.data(), source.size());
        if (const auto pos = text.find(broken); pos != std::string_view::npos)
        {
            std::string prepared(text);
            prepared.replace(pos, broken.size(), "for (int j = 1; j <= 2; j++)");
            return prepared;
        }
    }
    return std::nullopt;
}
