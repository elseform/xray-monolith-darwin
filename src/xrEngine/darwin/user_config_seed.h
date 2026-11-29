#pragma once

#include "darwin_default_settings.h"

#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace xr_config {
// First whitespace-delimited token of a config line: the console command name.
inline std::string config_line_command(const std::string& line)
{
    const auto begin = line.find_first_not_of(" \t");
    if (begin == std::string::npos)
        return {};
    const auto end = line.find_first_of(" \t\r", begin);
    return line.substr(begin, end == std::string::npos ? std::string::npos : end - begin);
}

// Replace each Darwin default's command in `source` and append the defaults the
// source lacks. Lines that are not defaults, including binds, stay unchanged.
inline std::string merge_darwin_defaults(const std::string& source)
{
    std::unordered_map<std::string, std::string> defaults;
    std::vector<std::string> order;
    {
        std::istringstream stream(darwin_default_settings);
        for (std::string line; std::getline(stream, line);)
        {
            const auto command = config_line_command(line);
            if (command.empty() || defaults.count(command))
                continue;
            defaults.emplace(command, line);
            order.push_back(command);
        }
    }

    std::string merged;
    std::unordered_set<std::string> written;
    std::istringstream stream(source);
    for (std::string line; std::getline(stream, line);)
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const auto command = config_line_command(line);
        const auto found = defaults.find(command);
        if (found == defaults.end())
            merged += line + "\n";
        else if (written.insert(command).second)
            merged += found->second + "\n";
    }
    for (const auto& command : order)
        if (!written.count(command))
            merged += defaults[command] + "\n";
    return merged;
}

// Seed native settings once: the installation's user.ltx with the Darwin defaults
// merged in, or the defaults alone when there is no user.ltx. Never replace a
// native config, even if another process creates it.
inline bool seed_native_config(const std::filesystem::path& appdata, std::error_code& error)
{
    error.clear();
    std::string appdata_str = appdata.string();
    while (!appdata_str.empty() && (appdata_str.back() == '\\' || appdata_str.back() == '/'))
        appdata_str.pop_back();
    const std::filesystem::path clean_appdata(appdata_str);

    const auto destination = clean_appdata / "darwin-user.ltx";
    if (std::filesystem::exists(destination, error) || error)
        return false;
    if (!std::filesystem::is_directory(clean_appdata, error) || error)
        return false;

    std::string source;
    const auto user = clean_appdata / "user.ltx";
    if (std::filesystem::exists(user, error) && !error)
    {
        std::ifstream in(user, std::ios::binary);
        std::ostringstream content;
        if (!in || !(content << in.rdbuf()))
        {
            error = std::make_error_code(std::errc::io_error);
            return false;
        }
        source = content.str();
    }
    else if (error)
        return false;

    // Exclusive create: a config another process wrote first is kept.
    FILE* out = std::fopen(destination.c_str(), "wx");
    if (!out)
    {
        if (errno != EEXIST)
            error = std::error_code(errno, std::generic_category());
        return false;
    }
    const auto merged = merge_darwin_defaults(source);
    const bool written = std::fwrite(merged.data(), 1, merged.size(), out) == merged.size();
    if (std::fclose(out) != 0 || !written)
    {
        error = std::make_error_code(std::errc::io_error);
        std::error_code ignored;
        std::filesystem::remove(destination, ignored);
        return false;
    }
    return true;
}
}
