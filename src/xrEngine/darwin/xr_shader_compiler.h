#pragma once

#include "xr_shader_defines.h"
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace xr_shader_compiler {

// Requires the resolved Core/VFS. Sets an installation/profile/source/define
// identity for recording and replay, or disables the optional cache on failure.
void set_pipeline_profile(const std::string& ltx_path = "", const std::string& axr_path = "");
void prepare_metal_pipelines(const std::string& ltx_path,
    const std::string& axr_path, const std::string& mo2_instance, const std::string& mo2_profile);

struct CompileDiagnostic {
    std::string shader_name;
    std::string stage;       // "ps", "vs", "gs", "hs", "ds", "cs"
    std::string target_file; // Relative cache target path
    std::string source_path; // Source file path
    std::string mod_owner;   // Identified owning mod or "base game"
    bool success = false;
    std::string message;     // Compiler diagnostic or error text
};

struct CompileResult {
    size_t total_shaders = 0;
    size_t compiled_count = 0;
    size_t up_to_date_count = 0;
    size_t failed_count = 0;
    double elapsed_seconds = 0.0;
    std::vector<CompileDiagnostic> failures;
    std::vector<CompileDiagnostic> warnings;
    // Native Metal libraries. A failure leaves that shader on DXMT.
    size_t msc_total = 0;
    size_t msc_compiled = 0;
    size_t msc_up_to_date = 0;
    size_t msc_failed = 0;
    // Entries unused for 30 days, deleted before the native pass.
    size_t msc_pruned = 0;
    std::vector<CompileDiagnostic> msc_failures;
};

enum class ShaderProgress { cache_checked, game_shaders, native_shaders };
using ProgressCallback = std::function<void(ShaderProgress phase, size_t completed,
    size_t total, const std::string& current_shader)>;

// Compiles and pre-warms all active shaders across base game and enabled mods.
CompileResult compile_all_shaders(
    const std::string& game_root,
    const std::string& ltx_path,
    const std::string& axr_path = "",
    const std::string& mo2_instance = "",
    const std::string& mo2_profile = "",
    ProgressCallback progress = nullptr
);

struct ExportResult {
    size_t total_files = 0;
    size_t base_count = 0;
    size_t engine_count = 0;
    size_t mod_count = 0;
    double elapsed_seconds = 0.0;
    std::string destination_path;
    std::string error;
    std::map<std::string, size_t> files_by_owner;
};

using ExportProgressCallback = std::function<void(size_t completed, size_t total, const std::string& current_file)>;

// Unpacks base shaders, overlays Darwin engine gamedata shaders, and overlays winning MO2 mod shaders.
ExportResult export_resolved_shaders(
    const std::string& game_root,
    const std::string& destination_dir = "",
    const std::string& mo2_instance = "",
    const std::string& mo2_profile = "",
    ExportProgressCallback progress = nullptr
);

} // namespace xr_shader_compiler
