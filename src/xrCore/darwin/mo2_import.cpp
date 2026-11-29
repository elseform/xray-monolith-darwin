#include "mo2_import.h"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <string_view>

namespace xr_mod {
namespace {
namespace fs = std::filesystem;
void trim_line_endings(std::string& s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n')) {
        s.pop_back();
    }
}

void trim(std::string& s) {
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r' || s[end - 1] == '\n')) {
        --end;
    }
    s = s.substr(start, end - start);
}

void strip_utf8_bom(std::string& s) {
    if (s.size() >= 3 &&
        static_cast<unsigned char>(s[0]) == 0xEF &&
        static_cast<unsigned char>(s[1]) == 0xBB &&
        static_cast<unsigned char>(s[2]) == 0xBF) {
        s.erase(0, 3);
    }
}

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
    return true;
}
std::string to_lower(std::string_view value) {
    std::string result(value);
    for (char& c : result) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return result;
}
std::string unwrap_qt_value(std::string val) {
    trim(val);
    const std::string_view prefix = "@ByteArray(";
    if (val.size() >= prefix.size() + 1 &&
        val.compare(0, prefix.size(), prefix) == 0 &&
        val.back() == ')') {
        val = val.substr(prefix.size(), val.size() - prefix.size() - 1);
        trim(val);
    }
    if (val.size() >= 2 && ((val.front() == '"' && val.back() == '"') ||
                           (val.front() == '\'' && val.back() == '\''))) {
        val = val.substr(1, val.size() - 2);
        trim(val);
    }
    return val;
}

std::string expand_variables(std::string val, const std::string& base_dir) {
    val = unwrap_qt_value(val);
    for (char& c : val) {
        if (c == '\\') c = '/';
    }
    const std::string kBaseDirVar = "%BASE_DIR%";
    size_t pos = 0;
    while ((pos = val.find(kBaseDirVar, pos)) != std::string::npos) {
        val.replace(pos, kBaseDirVar.size(), base_dir);
        pos += base_dir.size();
    }
    const std::string kCurrentDirVar = "%CURRENT_DIR%";
    pos = 0;
    while ((pos = val.find(kCurrentDirVar, pos)) != std::string::npos) {
        val.replace(pos, kCurrentDirVar.size(), base_dir);
        pos += base_dir.size();
    }
    return val;
}

std::string resolve_ini_path(const std::string& raw_val, const std::string& base_dir, const std::string& default_rel) {
    if (raw_val.empty()) {
        if (default_rel.empty()) return base_dir;
        return (fs::path(base_dir) / default_rel).lexically_normal().string();
    }
    std::string expanded = expand_variables(raw_val, base_dir);
    fs::path p(expanded);
    if (p.is_relative()) {
        p = fs::path(base_dir) / p;
    }
    return p.lexically_normal().string();
}

}

bool read_mo2_installation(const std::string& instance, MO2Installation& result, std::string& error) {
    result = {}; error.clear();
    std::error_code ec;
    if (instance.empty() || !fs::is_directory(instance, ec)) { error = "Mod library directory does not exist"; return false; }
    const fs::path inst_path = fs::absolute(instance).lexically_normal();
    fs::path ini_path = inst_path / "ModOrganizer.ini";
    const auto ini_status = fs::symlink_status(ini_path, ec);
    if (ec == std::errc::no_such_file_or_directory) ec.clear();
    const bool has_ini = ini_status.type() != fs::file_type::not_found;
    if (ec) { error = "Cannot inspect mod library: " + ec.message(); return false; }

    result.instance = inst_path.string();
    result.organizer_ini = has_ini;
    if (!has_ini) {
        result.mods_directory = (inst_path / "mods").string();
        result.profiles_directory = (inst_path / "profiles").string();
        result.overwrite_directory = (inst_path / "overwrite").string();
        result.download_directory = (inst_path / "downloads").string();
        for (const auto& path : {result.mods_directory, result.profiles_directory,
                                result.overwrite_directory, result.download_directory}) {
            ec.clear();
            if (!fs::is_directory(path, ec)) {
                error = "Native mod library directory is missing or unusable: " + path;
                return false;
            }
        }
    }

    std::ifstream ini_file;
    if (has_ini) {
        ini_file.open(ini_path, std::ios::binary);
        if (!ini_file.is_open()) {
            error = "Failed to open ModOrganizer.ini: " + ini_path.string();
            return false;
        }
    }

    std::string ini_selected_profile;
    std::string ini_base_dir;
    std::string ini_mod_dir;
    std::string ini_profiles_dir;
    std::string ini_overwrite_dir;
    std::string ini_download_dir;
    std::string ini_game_path;

    std::string line;
    bool first_line = true;
    while (has_ini && std::getline(ini_file, line)) {
        if (first_line) {
            strip_utf8_bom(line);
            first_line = false;
        }
        trim_line_endings(line);
        trim(line);
        if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '[') {
            continue;
        }

        size_t eq_pos = line.find('=');
        if (eq_pos == std::string::npos) {
            continue;
        }

        std::string key = line.substr(0, eq_pos);
        std::string val = line.substr(eq_pos + 1);
        trim(key);
        trim(val);

        std::string lkey = to_lower(key);
        if (lkey == "selected_profile") {
            ini_selected_profile = unwrap_qt_value(val);
        } else if (lkey == "base_directory") {
            ini_base_dir = val;
        } else if (lkey == "mod_directory" || lkey == "mods_directory") {
            ini_mod_dir = val;
        } else if (lkey == "profiles_directory" || lkey == "profile_directory") {
            ini_profiles_dir = val;
        } else if (lkey == "overwrite_directory") {
            ini_overwrite_dir = val;
        } else if (lkey == "download_directory" || lkey == "downloads_directory") {
            ini_download_dir = val;
        } else if (lkey == "gamepath") {
            ini_game_path = unwrap_qt_value(val);
        }
    }
    if (has_ini) {
        ini_file.close();
        const std::string base = resolve_ini_path(ini_base_dir, instance, "");
        result.selected_profile = ini_selected_profile;
        result.mods_directory = resolve_ini_path(ini_mod_dir, base, "mods");
        result.profiles_directory = resolve_ini_path(ini_profiles_dir, base, "profiles");
        result.overwrite_directory = resolve_ini_path(ini_overwrite_dir, base, "overwrite");
        result.download_directory = resolve_ini_path(ini_download_dir, base, "downloads");
    }
    // Qt escapes backslashes in ini values; Wine maps drive Z: to the host root.
    std::string game;
    for (size_t i = 0; i < ini_game_path.size(); ++i) {
        const char c = ini_game_path[i];
        if (c == '\\' && i + 1 < ini_game_path.size() && ini_game_path[i + 1] == '\\') ++i;
        game += c == '\\' ? '/' : c;
    }
    if (has_ini && game.size() >= 3 && (game[0] == 'Z' || game[0] == 'z') && game[1] == ':' && game[2] == '/')
        result.game_directory = fs::path(game.substr(2)).lexically_normal().string();
    fs::directory_iterator iter(result.profiles_directory, ec);
    for (const fs::directory_iterator end; !ec && iter != end; iter.increment(ec)) {
        std::error_code entry_error;
        if (iter->path().filename().string().rfind(".native-profile-", 0) != 0 &&
            iter->is_directory(entry_error) && fs::is_regular_file(iter->path() / "modlist.txt", entry_error))
            result.profiles.push_back(iter->path().filename().string());
    }
    std::sort(result.profiles.begin(), result.profiles.end());
    return true;
}

bool read_mo2_modlist(const MO2Installation& installation, const std::string& profile, ModList& result, std::string& error, bool validate_directories) {
    result.entries.clear(); error.clear();
    std::error_code ec;
    const std::string effective_profile = profile.empty() ? installation.selected_profile : profile;
    if (effective_profile.empty()) { error = "No mod profile selected"; return false; }
    if (effective_profile == "." || effective_profile == ".." || effective_profile.find_first_of("/\\:") != std::string::npos) {
        error = "Invalid MO2 profile name: " + effective_profile; return false;
    }
    const fs::path modlist_path = fs::path(installation.profiles_directory) / effective_profile / "modlist.txt";
    std::ifstream input(modlist_path, std::ios::binary);
    if (!input) { error = "Cannot read modlist.txt for profile: " + effective_profile; return false; }
    std::string line; bool first_line = true;
    while (std::getline(input, line)) {
        if (first_line) { strip_utf8_bom(line); first_line = false; }
        trim_line_endings(line); trim(line);
        if (line.empty() || (line[0] != '+' && line[0] != '-')) continue;
        const bool enabled = line[0] == '+';
        std::string name = line.substr(1); trim(name);
        if (name.empty() || iequals(name, ".native-mod-backups")) continue;
        const std::string_view suffix = "_separator";
        if (name.size() >= suffix.size() && iequals(std::string_view(name).substr(name.size()-suffix.size()), suffix)) continue;
        if (name == "." || name == ".." || name.find_first_of("/\\:") != std::string::npos || fs::path(name).is_absolute()) {
            if (enabled) { error = "Path traversal detected in enabled mod: " + name; return false; }
            continue;
        }
        const fs::path directory = fs::path(installation.mods_directory) / name;
        const bool available = fs::is_directory(directory, ec);
        if (validate_directories && enabled && !available) { error = "Missing enabled mod directory: " + directory.string(); return false; }
        result.entries.push_back({name, directory.lexically_normal().string(), enabled, available, 0});
    }
    std::reverse(result.entries.begin(), result.entries.end());
    unsigned priority = 0;
    for (auto& entry : result.entries) {
        if (entry.enabled) entry.priority = ++priority;
    }
    return true;
}
}
