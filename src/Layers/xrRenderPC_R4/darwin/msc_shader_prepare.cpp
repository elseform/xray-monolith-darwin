#include "msc_shader_dxbc.h"

#include <chrono>
#include <filesystem>

std::unique_ptr<xr_msc_shader::Stage> xr_msc_shader::prepare(const char* name, bool vertex, const char* entry,
    std::span<const char> source, std::span<const Macro> defines, ReadInclude read_include,
    const char* cache_directory, std::span<const uint8_t> dxbc, std::string& error)
{
    Signature signature;
    if (!reflect_dxbc(dxbc.data(), dxbc.size(), signature))
    {
        error = "DXBC reflection failed";
        return {};
    }
    return compile(name, vertex, entry, source, defines, read_include, cache_directory, signature, error);
}

size_t xr_msc_shader::prune(const char* cache_directory, int days)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    const auto cutoff = fs::file_time_type::clock::now() - std::chrono::hours(24 * days);
    size_t deleted = 0;
    for (fs::directory_iterator it(cache_directory, ec), end; !ec && it != end; it.increment(ec))
    {
        std::error_code entry_ec;
        if (!it->is_regular_file(entry_ec) || it->last_write_time(entry_ec) >= cutoff || entry_ec)
            continue;
        if (fs::remove(it->path(), entry_ec))
            ++deleted;
    }
    return deleted;
}
