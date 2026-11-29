#pragma once
#include <cctype>
#include <set>
#include <string>
#include <vector>

namespace xr_launcher {
struct FlagDefinition { const char* flag; const char* label; const char* help; };
inline const std::vector<FlagDefinition>& flag_catalog()
{
    static const std::vector<FlagDefinition> flags = {
        {"-devtools", "devtools", "Enables console/script developer tools. Leave off for ordinary play."},
        {"-dbg", "dbg", "Enables engine/script debug paths, can add logging and overhead."},
        {"-dbgact", "Actor diagnostics", "Enables planner diagnostics and debug paths. Can add logging and overhead."},
        {"-dbgbullet", "Ballistics diagnostics", "Enables outfit/helmet bullet diagnostics and debug paths. Can add logging and overhead."},
    };
    return flags;
}
struct FlagSelection { std::set<std::string> enabled; std::string legacy; };
// Preserve original spelling/quotes for every legacy token and its operands.
// Match the startup parser's operand and terminal-command boundaries.
inline FlagSelection parse_flags(const std::string& text)
{
    FlagSelection result;
    bool operand = false, tail = false;
    for (size_t pos = 0; pos < text.size();)
    {
        while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos]))) ++pos;
        if (pos == text.size()) break;
        const size_t begin = pos;
        std::string value;
        char quote = 0;
        for (; pos < text.size(); ++pos)
        {
            char c = text[pos];
            if (quote) { if (c == quote) quote = 0; else value += c; }
            else if (c == '\'' || c == '"') quote = c;
            else if (std::isspace(static_cast<unsigned char>(c))) break;
            else value += c;
        }
        const size_t first = value.find_first_not_of('-');
        const std::string name = first == std::string::npos ? "" : value.substr(first);
        const size_t equal = name.find('=');
        const std::string key = name.substr(0, equal);
        bool recognized = false;
        if (!tail && !operand && !quote && equal == std::string::npos)
            for (const auto& def : flag_catalog())
                if (key == def.flag + 1) { result.enabled.insert(def.flag); recognized = true; break; }
        if (!recognized)
        {
            if (!result.legacy.empty()) result.legacy += ' ';
            result.legacy += text.substr(begin, pos - begin);
        }
        if (tail) continue;
        if (operand) { operand = false; continue; }
        if (value == "--" || key == "start" || key == "load" || key == "$") tail = true;
        operand = equal == std::string::npos && (key == "ltx" || key == "fsltx" ||
            key == "overlaypath" || key == "vid_monitor" || key == "batch_benchmark" ||
            key == "openautomate" || key == "demomode" || key == "svcfg");
    }
    return result;
}
} // namespace xr_launcher
