#pragma once
// Apple launcher mutations are deliberately separate from portable shared consumers.
#if !defined(__APPLE__)
#error "DarwinEnvMutation.h is for the Apple launcher only"
#endif

#include "../../xrCore/DarwinEnv.h"

namespace darwin_env
{
using Entry = std::pair<std::string, std::string>;

// Applies one source's entries: legacy entries shadowed by a canonical entry of the same source
// are dropped; a key already set (under either name) in the environment is kept. New names are
// written. Other keys follow the first-source-wins rule of the runtime environment.
inline void apply_entries(const std::vector<Entry>& entries)
{
    std::vector<std::string> present;
    for (const Entry& e : entries)
        present.push_back(canonical(e.first));
    for (const Entry& e : entries)
    {
        const std::string c = canonical(e.first);
        if (is_legacy(e.first))
        {
            bool shadowed = false;
            for (const Entry& other : entries)
                shadowed = shadowed || other.first == c;
            if (shadowed)
                continue;
        }
        if (is_set(c))
            continue;
        setenv(c.c_str(), e.second.c_str(), 0);
    }
}

// Mirrors an old-name value into the new name when only the old name is set.
inline void normalize_environment()
{
    bool had_debug_area = false, debug_enabled = false;
    for (const auto& key : retired_debug_keys())
    {
        if (const char* value = std::getenv(key.c_str()))
        {
            had_debug_area = true;
            debug_enabled = debug_enabled || std::string(value) == "1";
        }
        unsetenv(key.c_str());
    }
    if (had_debug_area && !std::getenv("DARWIN_DEBUG"))
        setenv("DARWIN_DEBUG", debug_enabled ? "1" : "0", 0);
    for (const std::string& s : suffixes())
    {
        const std::string c = "DARWIN_" + s;
        const std::string l = "ANOMALY_" + s;
        if (!std::getenv(c.c_str()))
            if (const char* v = std::getenv(l.c_str()))
                setenv(c.c_str(), v, 0);
    }
}

} // namespace darwin_env
