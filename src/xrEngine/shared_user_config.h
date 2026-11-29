#pragma once
#include <set>
#include <sstream>
#include <string>

namespace xr_config {
inline constexpr const char* default_filename =
#ifdef __APPLE__
    "darwin-user.ltx";
#else
    "user.ltx";
#endif

inline std::string key(const std::string& line)
{
    std::istringstream stream(line);
    std::string command;
    stream >> command;
    if (command.empty() || command[0] == ';' || command[0] == '#'
        || command.compare(0, 2, "//") == 0) return {};
    return command;
}
// Keep unknown commands, but replace every occurrence of commands serialized by
// this engine. Generated binding lists are ordered command streams, not scalars.
inline std::string merge(const std::string& original, const std::string& generated)
{
    std::set<std::string> commands;
    // These lists can be empty after unbinding: never resurrect their old rows.
    commands.insert("bind");
    commands.insert("bind_sec");
    commands.insert("bind_console");
#ifdef __APPLE__
    // The legacy commands accept old configs but have no serialized state.
    commands.insert("d_scene_resolution");
    commands.insert("d_scene_spatialscale");
#endif
    std::string result;
    std::istringstream fresh(generated);
    std::string line;
    while (std::getline(fresh, line))
    {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        auto command = key(line);
        if (!command.empty()) commands.insert(command);
        result += line + "\r\n";
    }
    std::istringstream old(original);
    while (std::getline(old, line))
    {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        auto command = key(line);
        if (!line.empty() && (command.empty() || !commands.count(command)))
            result += line + "\r\n";
    }
    return result;
}
}
