#include "../../../xrCore/xrCore.h"
#include "../../../xrCore/darwin/mod_runtime.h"
#include "../../launcher/SetupModel.h"
#include <filesystem>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <stdexcept>
#include <charconv>
#include <thread>

void compiler_run(const char* level, bool draft);
const char* compiler_name();
void compiler_set_threads(unsigned count);
#ifndef COMPILER_GAME_FACTORY
LPCSTR build_date = __DATE__;
u32 build_id = 0;
LPCSTR get_modded_exes_name() { return compiler_name(); }
xr_string get_modded_exes_version_string() { return "1"; }
#endif
static void log_line(const char* line) { std::fprintf(stderr, "%s\n", line); }

int main(int argc, char** argv)
{
    namespace fs = std::filesystem;
    std::string level, project;
    bool draft = false;
    bool initialized = false;
    unsigned threads = std::max(1u, std::thread::hardware_concurrency());
    try {
        for (int i = 1; i < argc; ++i) {
            const std::string option = argv[i];
            if (option == "--help" || option == "-h") {
                std::printf("%s --level NAME --project PATH [--threads N] [--draft]\nRun from the Anomaly folder. Reads the project's Make Build output; writes only its output mod.\n", compiler_name());
                return 0;
            }
            if (option == "--draft") { draft = true; continue; }
            if (i + 1 >= argc) throw std::runtime_error("Missing option value: " + option);
            const std::string value = argv[++i];
            if (option == "--level") level = value;
            else if (option == "--project") project = value;
            else if (option == "--threads") {
                const auto parsed = std::from_chars(value.data(), value.data() + value.size(), threads);
                if (parsed.ec != std::errc() || parsed.ptr != value.data() + value.size() || threads < 1 || threads > 256)
                    throw std::runtime_error("--threads must be between 1 and 256");
            } else throw std::runtime_error("Unknown option: " + option);
        }
        if (level.empty() || level == "." || level == ".." || level.find_first_of("/\\:") != std::string::npos)
            throw std::runtime_error("--level needs one level directory name");
        if (project.empty()) throw std::runtime_error("--project is required");
        if (!fs::is_regular_file("fsgame.ltx")) throw std::runtime_error("Run from the Anomaly folder containing fsgame.ltx");
        EditorSetup setup;
        setup.anomaly = fs::current_path().string();
        setup.project = project;
        const auto report = evaluate_setup(setup);
        if (!report.ready()) throw std::runtime_error(report.anomaly_detail.empty() ? report.project_detail : report.anomaly_detail);
        unsetenv("DARWIN_MO2_INSTANCE");
        unsetenv("DARWIN_MO2_PROFILE");
        std::string error;
        if (!xr_editor_set_project(setup.anomaly.c_str(), report.project.root.c_str(), report.project.output.c_str(),
                project_layers(report.project), error)) throw std::runtime_error(error);
        xr_set_command_line(argc, argv);
        Debug._initialize(false);
        Core._initialize(compiler_name(), log_line, TRUE, "fsgame.ltx");
        initialized = true;
        const auto level_dir = fs::path(xr_editor_output_root()) / "gamedata" / "levels" / level;
        if (!fs::is_directory(level_dir))
            throw std::runtime_error("Export the level with Level Editor’s Compile > Make > Make All first.");
        // Register the selected mod's actual files for this process. The game VFS
        // can resolve a known logical path to the mod, but its initial scan need
        // not include files exported into an inactive mod.
        const std::string directory = level_dir.string() + "/";
        FS.append_path("$compiler_level$", directory.c_str(), nullptr, FALSE);
        compiler_set_threads(threads);
        compiler_run(level.c_str(), draft);
        xrLogger::FlushLogForExit();
        // oneTBB and compiler globals retain engine allocations until process exit.
        // Do not destroy xrMemory while those owners still exist.
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s: %s\n", compiler_name(), error.what());
    } catch (...) { std::fprintf(stderr, "%s: compilation failed\n", compiler_name()); }
    if (initialized) xrLogger::FlushLogForExit();
    return 1;
}
