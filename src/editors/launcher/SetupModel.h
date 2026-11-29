#pragma once

#include <string>
#include <vector>

// Paths are filesystem representations.
struct EditorSetup {
    std::string anomaly;
    std::string project;
};

struct EditorSource {
    std::string path;
    bool enabled = true;
};

// <project>/project.json. Sources keep list order: lower in the list wins.
struct EditorProject {
    std::string root;
    std::string output;
    std::vector<EditorSource> sources;
};

struct SetupReport {
    bool anomaly_ok = false;
    bool project_ok = false;
    std::string anomaly_detail;
    std::string project_detail;
    EditorProject project;

    bool ready() const { return anomaly_ok && project_ok; }
};

// Reads <folder>/project.json. With create set, a folder without one gets a
// new empty project whose output mod is <folder>/output.
bool load_project(const std::string& folder, bool create, EditorProject& project, std::string& error);
bool save_project(const EditorProject& project, std::string& error);
// Read layers above the base install, highest priority first: the project
// folder, then enabled sources from the bottom of the list up.
std::vector<std::string> project_layers(const EditorProject& project);

SetupReport evaluate_setup(const EditorSetup& setup);
