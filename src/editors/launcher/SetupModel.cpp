#include "SetupModel.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <string_view>

// The engine builds with -fno-char8_t; project.json only needs plain strings.
#define JSON_HAS_FILESYSTEM 0
#define JSON_HAS_EXPERIMENTAL_FILESYSTEM 0
#include "../../../sdk/include/json/json.hpp"

namespace {

namespace fs = std::filesystem;

std::string fold(std::string value) {
    for (char& c : value) {
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    }
    std::replace(value.begin(), value.end(), '\\', '/');
    while (!value.empty() && value.back() == '/')
        value.pop_back();
    return value;
}

// Inclusive when allow_equal is set. Comparison is ASCII-case-insensitive, matching
// the editor's output-mod check on the default case-insensitive volume.
bool inside_path(const std::string& path, const std::string& root, bool allow_equal) {
    const std::string folded_path = fold(path);
    const std::string folded_root = fold(root);
    if (folded_root.empty())
        return false;
    if (folded_path == folded_root)
        return allow_equal;
    const std::string prefix = folded_root + "/";
    return folded_path.compare(0, prefix.size(), prefix) == 0;
}

std::string canonical_path(const fs::path& path, std::error_code& ec) {
    ec.clear();
    const fs::path result = fs::weakly_canonical(path, ec);
    if (ec)
        return {};
    return result.generic_string();
}

void trim(std::string& text) {
    size_t start = 0;
    while (start < text.size() && (text[start] == ' ' || text[start] == '\t' || text[start] == '\r' || text[start] == '\n'))
        ++start;
    size_t end = text.size();
    while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r' || text[end - 1] == '\n'))
        --end;
    text = text.substr(start, end - start);
}

std::string lower_copy(std::string_view value) {
    std::string result(value);
    for (char& c : result)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return result;
}

std::string unwrap_value(std::string value) {
    trim(value);
    const std::string_view prefix = "@ByteArray(";
    if (value.size() >= prefix.size() + 1 && value.compare(0, prefix.size(), prefix) == 0 && value.back() == ')') {
        value = value.substr(prefix.size(), value.size() - prefix.size() - 1);
        trim(value);
    }
    if (value.size() >= 2 && ((value.front() == '"' && value.back() == '"') || (value.front() == '\'' && value.back() == '\''))) {
        value = value.substr(1, value.size() - 2);
        trim(value);
    }
    return value;
}

std::string expand_variables(std::string value, const std::string& base_dir) {
    value = unwrap_value(std::move(value));
    for (char& c : value) {
        if (c == '\\')
            c = '/';
    }
    const std::string base_var = "%BASE_DIR%";
    const std::string current_var = "%CURRENT_DIR%";
    for (const std::string& variable : {base_var, current_var}) {
        size_t pos = 0;
        while ((pos = value.find(variable, pos)) != std::string::npos) {
            value.replace(pos, variable.size(), base_dir);
            pos += base_dir.size();
        }
    }
    return value;
}

std::string resolve_ini_path(const std::string& raw, const std::string& base_dir, const std::string& fallback) {
    if (raw.empty()) {
        if (fallback.empty())
            return base_dir;
        return (fs::path(base_dir) / fallback).lexically_normal().generic_string();
    }
    fs::path path(expand_variables(raw, base_dir));
    if (path.is_relative())
        path = fs::path(base_dir) / path;
    return path.lexically_normal().generic_string();
}

struct Mo2Layout {
    bool ok = false;
    std::string error;
    std::string instance;
    std::string mods;
    std::string profiles_dir;
    std::string overwrite;
    std::string ini_profile;
    std::vector<std::string> profiles;
};

Mo2Layout read_mo2(const std::string& instance) {
    Mo2Layout layout;
    std::error_code ec;
    if (instance.empty() || !fs::is_directory(instance, ec)) {
        layout.error = "The mods folder is not available.";
        return layout;
    }
    const std::string root = canonical_path(instance, ec);
    if (ec || root.empty()) {
        layout.error = "The mods folder is not available.";
        return layout;
    }
    const fs::path ini_path = fs::path(root) / "ModOrganizer.ini";
    if (!fs::is_regular_file(ini_path, ec)) {
        layout.error = "ModOrganizer.ini was not found in this folder.";
        return layout;
    }
    std::ifstream ini(ini_path, std::ios::binary);
    if (!ini) {
        layout.error = "Could not read ModOrganizer.ini.";
        return layout;
    }

    std::string selected;
    std::string base_dir;
    std::string mods_dir;
    std::string profiles_dir;
    std::string overwrite_dir;
    std::string line;
    bool first = true;
    while (std::getline(ini, line)) {
        if (first) {
            if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
                static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF)
                line.erase(0, 3);
            first = false;
        }
        trim(line);
        if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '[')
            continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        std::string key = line.substr(0, eq);
        std::string value = line.substr(eq + 1);
        trim(key);
        trim(value);
        const std::string folded = lower_copy(key);
        if (folded == "selected_profile")
            selected = unwrap_value(value);
        else if (folded == "base_directory")
            base_dir = value;
        else if (folded == "mod_directory" || folded == "mods_directory")
            mods_dir = value;
        else if (folded == "profiles_directory" || folded == "profile_directory")
            profiles_dir = value;
        else if (folded == "overwrite_directory")
            overwrite_dir = value;
    }

    const std::string base = resolve_ini_path(base_dir, root, "");
    layout.instance = root;
    layout.ini_profile = selected;
    layout.mods = canonical_path(resolve_ini_path(mods_dir, base, "mods"), ec);
    if (ec || layout.mods.empty() || !fs::is_directory(layout.mods, ec)) {
        layout.error = "ModOrganizer.ini does not point at a mods directory.";
        return layout;
    }
    layout.profiles_dir = canonical_path(resolve_ini_path(profiles_dir, base, "profiles"), ec);
    if (ec || layout.profiles_dir.empty() || !fs::is_directory(layout.profiles_dir, ec)) {
        layout.error = "ModOrganizer.ini does not point at a profiles directory.";
        return layout;
    }
    layout.overwrite = resolve_ini_path(overwrite_dir, base, "overwrite");
    std::error_code overwrite_ec;
    const std::string overwrite = canonical_path(layout.overwrite, overwrite_ec);
    if (!overwrite_ec && !overwrite.empty())
        layout.overwrite = overwrite;

    for (fs::directory_iterator it(layout.profiles_dir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code entry_ec;
        const std::string name = it->path().filename().string();
        if (name.empty() || name == "." || name == ".." || name.rfind(".native-profile-", 0) == 0)
            continue;
        if (!it->is_directory(entry_ec))
            continue;
        if (!fs::is_regular_file(it->path() / "modlist.txt", entry_ec))
            continue;
        layout.profiles.push_back(name);
    }
    if (ec) {
        layout.error = "Could not read the profiles directory.";
        return layout;
    }
    std::sort(layout.profiles.begin(), layout.profiles.end());
    layout.ok = true;
    return layout;
}

Mo2Layout discover_layout(const std::string& output) {
    fs::path cursor(output);
    for (int depth = 0; depth < 12 && !cursor.empty() && cursor != cursor.root_path(); ++depth) {
        std::error_code ec;
        if (fs::is_regular_file(cursor / "ModOrganizer.ini", ec))
            return read_mo2(cursor.string());
        cursor = cursor.parent_path();
    }
    return {};
}

std::vector<std::string> mod_roots(const Mo2Layout& layout) {
    std::vector<std::string> roots;
    if (!layout.ok)
        return roots;
    std::error_code ec;
    for (fs::directory_iterator it(layout.mods, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code entry_ec;
        const std::string name = it->path().filename().string();
        if (name.empty() || name[0] == '.')
            continue;
        if (!it->is_directory(entry_ec))
            continue;
        const std::string root = canonical_path(it->path(), entry_ec);
        if (!entry_ec && !root.empty())
            roots.push_back(root);
    }
    return roots;
}

bool nested_in_mod(const std::string& output, const std::vector<std::string>& roots) {
    for (const std::string& root : roots) {
        if (inside_path(output, root, false))
            return true;
    }
    fs::path parent = fs::path(output).parent_path();
    while (!parent.empty() && parent != parent.root_path()) {
        std::error_code ec;
        if (fs::is_regular_file(parent / "meta.ini", ec))
            return true;
        parent = parent.parent_path();
    }
    return false;
}

std::string check_output(const std::string& output_folder, const std::string& anomaly, const std::string& project) {
    std::error_code ec;
    if (!fs::is_directory(output_folder, ec))
        return "The output mod folder is not available.";
    const std::string output = canonical_path(output_folder, ec);
    if (ec || output.empty())
        return "The output mod folder is not available.";
    const std::string leaf = fold(fs::path(output).filename().string());
    if (leaf == "gamedata")
        return "Choose the mod folder for the output. Compiled files go in its gamedata directory.";
    if (!leaf.empty() && leaf[0] == '.')
        return "Choose a mod folder for the output.";
    if (fold(output) == fold(project))
        return "The output mod cannot be the project folder.";
    if (!anomaly.empty() && (inside_path(output, anomaly, true) || inside_path(anomaly, output, true)))
        return "The output mod must sit outside the Anomaly folder.";
    const Mo2Layout layout = discover_layout(output);
    if (layout.ok) {
        if (inside_path(output, layout.overwrite, true))
            return "The output mod cannot be inside Overwrite.";
        if (fold(output) == fold(layout.instance) || fold(output) == fold(layout.mods))
            return "The output mod cannot be the mods folder.";
        if (inside_path(output, layout.profiles_dir, true))
            return "The output mod cannot be a profile folder.";
    }
    // A path nested in a mod is refused; the mod directory itself is a valid output.
    if (nested_in_mod(output, mod_roots(layout)))
        return "The output mod cannot be inside another mod.";
    return {};
}

std::string check_project(const std::string& folder, const std::string& anomaly, EditorProject& project) {
    std::error_code ec;
    if (!fs::is_directory(folder, ec))
        return "The project folder is not available.";
    const std::string root = canonical_path(folder, ec);
    if (ec || root.empty())
        return "The project folder is not available.";
    if (!anomaly.empty() && (inside_path(root, anomaly, true) || inside_path(anomaly, root, true)))
        return "Keep the project outside the Anomaly folder.";
    const Mo2Layout layout = discover_layout(root);
    if (layout.ok && (inside_path(root, layout.mods, true) || inside_path(root, layout.overwrite, true) ||
                      inside_path(root, layout.profiles_dir, true)))
        return "Keep the project outside MO2's folders. The game would index its sources.";
    std::string error;
    if (!load_project(root, false, project, error))
        return error;
    if (const std::string output = check_output(project.output, anomaly, root); !output.empty())
        return output;
    for (const EditorSource& source : project.sources) {
        if (!source.enabled)
            continue;
        if (!fs::is_directory(source.path, ec))
            return "Source folder is not available: " + source.path;
        const std::string path = canonical_path(source.path, ec);
        if (!anomaly.empty() && inside_path(path, anomaly, true))
            return "The Anomaly folder is already the base. Remove this source: " + source.path;
        if (fold(path) == fold(root) || fold(path) == fold(canonical_path(project.output, ec)))
            return "The project and its output mod cannot be sources.";
    }
    return {};
}

} // namespace

bool load_project(const std::string& folder, bool create, EditorProject& project, std::string& error) {
    project = {};
    error.clear();
    std::error_code ec;
    const fs::path root = fs::weakly_canonical(folder, ec);
    if (ec || !fs::is_directory(root, ec)) {
        error = "The project folder is not available.";
        return false;
    }
    project.root = root.generic_string();
    const fs::path file = root / "project.json";
    if (!fs::exists(file, ec)) {
        if (!create) {
            error = "This folder has no project.json.";
            return false;
        }
        project.output = (root / "output").generic_string();
        fs::create_directories(project.output, ec);
        return save_project(project, error);
    }
    try {
        std::ifstream in(file, std::ios::binary);
        const nlohmann::json json = nlohmann::json::parse(in);
        const std::string output = json.value("output", std::string("output"));
        fs::path output_path(output);
        if (output_path.is_relative())
            output_path = root / output_path;
        project.output = output_path.lexically_normal().generic_string();
        if (create)
            fs::create_directories(project.output, ec);
        for (const auto& item : json.value("sources", nlohmann::json::array())) {
            EditorSource source;
            source.path = item.at("path").get<std::string>();
            source.enabled = item.value("enabled", true);
            project.sources.push_back(std::move(source));
        }
    } catch (const std::exception& ex) {
        error = std::string("project.json could not be read: ") + ex.what();
        return false;
    }
    return true;
}

bool save_project(const EditorProject& project, std::string& error) {
    error.clear();
    nlohmann::json json;
    json["version"] = 1;
    const fs::path output(project.output);
    json["output"] = inside_path(project.output, project.root, false)
        ? output.lexically_relative(project.root).generic_string() : project.output;
    json["sources"] = nlohmann::json::array();
    for (const EditorSource& source : project.sources)
        json["sources"].push_back({{"path", source.path}, {"enabled", source.enabled}});
    const fs::path file = fs::path(project.root) / "project.json";
    const fs::path temp = fs::path(project.root) / "project.json.tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out << json.dump(2) << '\n';
        if (!out) {
            error = "Could not write project.json.";
            return false;
        }
    }
    std::error_code ec;
    fs::rename(temp, file, ec);
    if (ec) {
        error = "Could not write project.json.";
        return false;
    }
    return true;
}

std::vector<std::string> project_layers(const EditorProject& project) {
    std::vector<std::string> layers{project.root};
    for (auto it = project.sources.rbegin(); it != project.sources.rend(); ++it)
        if (it->enabled)
            layers.push_back(it->path);
    return layers;
}

SetupReport evaluate_setup(const EditorSetup& setup) {
    SetupReport report;
    std::error_code ec;
    std::string anomaly;
    if (!setup.anomaly.empty()) {
        if (!fs::is_directory(setup.anomaly, ec)) {
            report.anomaly_detail = "The Anomaly folder is not available.";
        } else {
            anomaly = canonical_path(setup.anomaly, ec);
            if (ec || anomaly.empty())
                report.anomaly_detail = "The Anomaly folder is not available.";
            else if (!fs::is_regular_file(fs::path(anomaly) / "fsgame.ltx", ec))
                report.anomaly_detail = "This folder has no fsgame.ltx.";
            else
                report.anomaly_ok = true;
        }
    }
    if (!setup.project.empty()) {
        report.project_detail = check_project(setup.project, anomaly, report.project);
        report.project_ok = report.project_detail.empty();
    }
    return report;
}
