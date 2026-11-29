#pragma once
// DARWIN_* environment names of the native macOS runtime (native port). They replace the ANOMALY_
// prefix on the same suffixes; the old names stay accepted as inputs and the new names are the only
// ones written. Header-only and free of engine dependencies so tests and the launcher share it.
//
//   Lookup  get("DARWIN_X")      the new name, else the old name.
//   Sources apply_entries()      one source's KEY=VALUE entries: within the source the new name wins,
//                                regardless of line order; across sources a key already set under
//                                either name is not replaced, so an old-name environment override
//                                still outranks a new-name preference.
//   Start   normalize_environment() copies a remaining old-name value to the new name, so readers
//                                that look only at the new name see every source.
//   Saved   migrate_text()/migrate_values() rewrite old names to new in launcher text and dictionaries.
//
// DXMT_*, MTL_* and the application preference domain are not touched by this prefix change.

#include <cstdlib>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace darwin_env
{
inline const std::vector<std::string>& suffixes()
{
    static const std::vector<std::string> list = {
        "FRAMETIME_LOG", "FRAMETIME_WARMUP_S", "FRAMETIME_SECONDS", "FRAMETIME_CHECKPOINT_S",
        "APPDATA_RUNNER_PATHS", "PORTABLE_SAVES", "FLAGS", "FATAL_ALERT", "LOAD_SAVE", "METAL_ENV_RELAUNCH"};
    return list;
}

inline bool has_prefix(const std::string& key, const char* prefix, std::string* rest)
{
    const std::string p = prefix;
    if (key.compare(0, p.size(), p) != 0)
        return false;
    *rest = key.substr(p.size());
    for (const std::string& s : suffixes())
        if (s == *rest)
            return true;
    return false;
}

// The new name for either spelling of a known key; any other key is returned unchanged.
inline std::string canonical(const std::string& key)
{
    std::string rest;
    if (has_prefix(key, "ANOMALY_", &rest) || has_prefix(key, "DARWIN_", &rest))
        return "DARWIN_" + rest;
    return key;
}

// The old name for either spelling of a known key; empty for any other key.
inline std::string legacy(const std::string& key)
{
    std::string rest;
    if (has_prefix(key, "ANOMALY_", &rest) || has_prefix(key, "DARWIN_", &rest))
        return "ANOMALY_" + rest;
    return {};
}

inline bool is_legacy(const std::string& key)
{
    std::string rest;
    return has_prefix(key, "ANOMALY_", &rest);
}

// Value of a known key under either name (new name first); nullptr when neither is set.
inline const char* get(const char* key)
{
    const std::string c = canonical(key);
    if (const char* v = std::getenv(c.c_str()))
        return v;
    const std::string l = legacy(key);
    return l.empty() ? nullptr : std::getenv(l.c_str());
}

inline bool is_set(const std::string& key)
{
    return get(key.c_str()) != nullptr;
}

// Apple launcher environment mutation lives in darwin/DarwinEnvMutation.h.

// Retired per-area switches are migrated to one diagnostic setting. An
// explicit DARWIN_DEBUG value wins; otherwise any enabled old switch enables it.
inline const std::vector<std::string>& retired_debug_keys()
{
    static const std::vector<std::string> keys = {
        "DARWIN_DEBUG_FS", "DARWIN_DEBUG_STARTUP", "DARWIN_DEBUG_RENDER",
        "DARWIN_DEBUG_PHYSICS", "DARWIN_DEBUG_AI", "XRAY_PH_OWNER_TRACE"};
    return keys;
}

inline bool retired_debug_key(const std::string& key)
{
    for (const auto& retired : retired_debug_keys())
        if (key == retired) return true;
    return false;
}

// KEY=VALUE text with old names rewritten to new. A line shadowed by a new-name line of the same
// text is dropped, whatever the order. Comments, blank lines and other keys are kept as written.
inline std::string migrate_text(const std::string& text)
{
    auto key_of = [](const std::string& line, size_t* eq) -> std::string {
        size_t begin = line.find_first_not_of(" \t");
        if (begin == std::string::npos || line[begin] == '#')
            return {};
        if (line.compare(begin, 7, "export ") == 0)
            begin += 7;
        *eq = line.find('=', begin);
        if (*eq == std::string::npos)
            return {};
        std::string key = line.substr(begin, *eq - begin);
        while (!key.empty() && (key.back() == ' ' || key.back() == '\t'))
            key.pop_back();
        while (!key.empty() && (key.front() == ' ' || key.front() == '\t'))
            key.erase(key.begin());
        return key;
    };
    std::vector<std::string> lines;
    size_t begin = 0;
    while (begin <= text.size())
    {
        size_t end = text.find('\n', begin);
        if (end == std::string::npos)
            end = text.size();
        lines.push_back(text.substr(begin, end - begin));
        begin = end + 1;
    }
    std::vector<std::string> new_names;
    for (const std::string& line : lines)
    {
        size_t eq = 0;
        const std::string key = key_of(line, &eq);
        if (!key.empty() && !is_legacy(key))
            new_names.push_back(key);
    }
    bool had_debug_area = false, debug_enabled = false, explicit_debug = false;
    for (const std::string& line : lines)
    {
        size_t eq = 0;
        const std::string key = key_of(line, &eq);
        explicit_debug = explicit_debug || key == "DARWIN_DEBUG";
        if (retired_debug_key(key))
        {
            std::string value;
            std::istringstream(line.substr(eq + 1)) >> value;
            had_debug_area = true;
            debug_enabled = debug_enabled || value == "1";
        }
    }
    std::string out;
    bool first = true;
    for (const std::string& line : lines)
    {
        size_t eq = 0;
        const std::string key = key_of(line, &eq);
        if (retired_debug_key(key))
            continue;
        std::string emit = line;
        if (!key.empty() && is_legacy(key))
        {
            const std::string c = canonical(key);
            bool shadowed = false;
            for (const std::string& n : new_names)
                shadowed = shadowed || n == c;
            if (shadowed)
                continue;
            const size_t at = line.find(key);
            emit = line.substr(0, at) + c + line.substr(at + key.size());
        }
        if (!first)
            out += '\n';
        out += emit;
        first = false;
    }
    if (had_debug_area && !explicit_debug)
    {
        if (!first && !out.empty() && out.back() != '\n') out += '\n';
        out += debug_enabled ? "DARWIN_DEBUG=1" : "DARWIN_DEBUG=0";
    }
    return out;
}

// Dictionary form of the same migration: an old key is renamed unless the new key is present.
inline std::map<std::string, std::string> migrate_values(const std::map<std::string, std::string>& values)
{
    std::map<std::string, std::string> out;
    for (const auto& kv : values)
        if (!is_legacy(kv.first))
            out[kv.first] = kv.second;
    for (const auto& kv : values)
        if (is_legacy(kv.first))
            out.emplace(canonical(kv.first), kv.second);
    bool had_debug_area = false, debug_enabled = false;
    for (const auto& key : retired_debug_keys())
    {
        const auto found = out.find(key);
        if (found == out.end()) continue;
        had_debug_area = true;
        debug_enabled = debug_enabled || found->second == "1";
        out.erase(found);
    }
    if (had_debug_area && !out.count("DARWIN_DEBUG"))
        out["DARWIN_DEBUG"] = debug_enabled ? "1" : "0";
    return out;
}

// One startup flag controls automatic native diagnostics. Explicit commands
// remain available regardless of this flag. Changing it requires a restart.
inline bool debug()
{
    const char* value = std::getenv("DARWIN_DEBUG");
    return value && std::string(value) == "1";
}

} // namespace darwin_env
