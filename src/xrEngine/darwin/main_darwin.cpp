// Process entry point of the native Anomaly.DXMT executable. It lives outside
// libXRay.Engine so the link harness (which has its own main) can link the engine
// archives. The engine proper starts in xr_native_main (x_ray.cpp); the platform
// layer brackets it with xr_platform_init / xr_platform_shutdown.
#include "xrPlatform_Darwin.h"
#include "xr_window_platform.h"
#include "launcher/xr_bundle_launch.h"
#include "launcher/xr_app_settings.h"
#include "xr_shader_cache.h"
#include "xr_shader_compiler.h"
#include "user_config_seed.h"
#include "xr_imgui_darwin.h"
#include "xr_save_load_request.h"
#include "launcher/xr_support_report.h"
#include "../../xrCore/darwin/mod_runtime.h"
#include "DarwinEnvMutation.h"
#include "xr_smap_size.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <cstring>
#include <string>
#include <vector>
#include <mach-o/dyld.h>
#include <unistd.h>

extern int xr_native_main(int argc, char** argv);

// A bundle started through LaunchServices has no shell environment and "/" as its working
// directory, but DXMT, Metal and OpenAL Soft are configured through environment variables
// and a ./dxmt.conf. Reproduce what a run from the game folder provides:
//  - when -fsltx names an absolute file, the game folder becomes the working directory;
//  - saved app preferences are exported before DXMT loads; inherited environment values win.
// Friendly keys are translated:
//  DXMT_D3D11_DISPLAY_SYNC  auto|on|off   -> DXMT_CONFIG d3d11.displaySync=auto|true|false
//  DXMT_DXGI_FORCESDR       1|0           -> DXMT_CONFIG dxgi.forceSDR
//  DXMT_NANTOZERO           1|0           -> DXMT_CONFIG d3d11.sampleNaNToZero
//  The DARWIN_* names below replace ANOMALY_* (same suffix); the old names are still accepted.
//  DARWIN_FLAGS            "-dbg ..."    -> engine arguments placed before the real arguments

// Runtime files and saves share appdata; native shader cache has its own namespace.
// Any other KEY (DXMT_*, MTL_*, ALSOFT_*, a raw DXMT_CONFIG, ...) is exported unchanged. A raw
// DXMT_CONFIG is appended after the translated options, so it wins on conflict.
namespace
{
std::string lower(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// Returns 1 or 0, or -1 when the text is not a boolean.
int parse_bool(const std::string& text)
{
    const std::string v = lower(text);
    if (v == "1" || v == "true" || v == "on" || v == "yes")
        return 1;
    if (v == "0" || v == "false" || v == "off" || v == "no")
        return 0;
    return -1;
}

std::string env_value(const char* key)
{
    const char* v = std::getenv(key);
    return v ? v : "";
}

void append_bool_option(std::string& config, const char* env_key, const char* option)
{
    const std::string text = env_value(env_key);
    if (text.empty())
        return;
    const int value = parse_bool(text);
    if (value < 0)
    {
        std::fprintf(stderr, "runtime: %s='%s' is not 1/0/on/off, ignored\n", env_key, text.c_str());
        return;
    }
    config += std::string(option) + "=" + (value ? "True" : "False") + ";";
}

void translate_dxmt_options()
{
    std::string config;
    const std::string sync = lower(env_value("DXMT_D3D11_DISPLAY_SYNC"));
    if (!sync.empty())
    {
        if (sync == "auto")
            config += "d3d11.displaySync=auto;";
        else if (parse_bool(sync) == 1)
            config += "d3d11.displaySync=true;";
        else if (parse_bool(sync) == 0)
            config += "d3d11.displaySync=false;";
        else
            std::fprintf(stderr, "runtime: DXMT_D3D11_DISPLAY_SYNC='%s' is not auto/on/off, ignored\n",
                         sync.c_str());
    }
    append_bool_option(config, "DXMT_NANTOZERO", "d3d11.sampleNaNToZero");
    append_bool_option(config, "DXMT_DXGI_FORCESDR", "dxgi.forceSDR");
    if (config.empty())
        return;
    config += env_value("DXMT_CONFIG");
    setenv("DXMT_CONFIG", config.c_str(), 1);
}

// DXMT's whole-frame MetalFX swapchain scaler stays off: the engine scales the scene itself and
// draws the UI at output size.
void disable_swapchain_scaler()
{
    setenv("DXMT_METALFX_SPATIAL_SWAPCHAIN", "0", 1);
}

// Native diagnostics turn on DXMT's upload stats and pipeline archive
// checks. Explicit DXMT values win. DXMT_GPU_DIAGNOSTICS stays opt-in because
// MTLCommandBufferErrorOptionEncoderExecutionStatus corrupts MetalFX temporal
// scaling during camera motion on macOS 26.
void default_render_debug_environment()
{
    if (!darwin_env::debug())
        return;
    for (const char* key : {"DXMT_TEXTURE_UPLOAD_STATS", "DXMT_PIPELINE_ARCHIVE_VERIFY"})
        setenv(key, "1", 0);
}

// Metal capture needs DXMT_CAPTURE_EXECUTABLE (the executable's file name) and
// DXMT_CAPTURE_TRIGGER_FILE besides MTL_CAPTURE_ENABLED. With capture on, default both so that the
// F11 menu's "Capture next frame" works without further settings; explicit values win. A request
// file left over from an earlier run is removed, because DXMT would capture the first frame.
void default_capture_environment()
{
    if (env_value("MTL_CAPTURE_ENABLED") != "1")
        return;
    if (env_value("DXMT_CAPTURE_EXECUTABLE").empty())
    {
        uint32_t size = 0;
        _NSGetExecutablePath(nullptr, &size);
        std::vector<char> path(size + 1, '\0');
        if (size && _NSGetExecutablePath(path.data(), &size) == 0)
        {
            const std::string full = path.data();
            const size_t slash = full.rfind('/');
            setenv("DXMT_CAPTURE_EXECUTABLE", (slash == std::string::npos ? full : full.substr(slash + 1)).c_str(), 0);
        }
    }
    if (env_value("DXMT_CAPTURE_TRIGGER_FILE").empty())
    {
        const char* tmp = std::getenv("TMPDIR");
        std::string dir = tmp && *tmp ? tmp : "/tmp";
        if (dir.back() != '/')
            dir += '/';
        setenv("DXMT_CAPTURE_TRIGGER_FILE", (dir + "anomaly-capture-request-" + std::to_string(getuid())).c_str(), 0);
    }
    const std::string trigger = env_value("DXMT_CAPTURE_TRIGGER_FILE");
    if (!trigger.empty())
        unlink(trigger.c_str());
}

// Splits DARWIN_FLAGS on whitespace; single or double quotes group a token.
std::vector<std::string> split_flags(const std::string& flags, size_t* command_start = nullptr)
{
    std::vector<std::string> tokens;
    std::string current;
    char quote = 0;
    bool active = false;
    for (const char c : flags)
    {
        if (quote)
        {
            if (c == quote)
                quote = 0;
            else
                current += c;
        }
        else if (c == '\'' || c == '"')
        {
            quote = c;
            active = true;
        }
        else if (c == ' ' || c == '\t')
        {
            if (active || !current.empty())
                tokens.push_back(current);
            current.clear();
            active = false;
        }
        else
            current += c;
    }
    if (active || !current.empty())
        tokens.push_back(current);
    // The launcher accepts bare, single-dash and double-dash option names.
    // Preserve operands and the console-command tail instead of treating them as flags.
    // A bare word is an option only when the engine reads that name (ECoreParams and
    // direct Core.Params checks; the launcher contract keeps this list complete), so
    // values of other options pass through unchanged.
    static const std::set<std::string> known = {
        "$", "60hz", "_g", "actor", "auto_load_arch", "batch_benchmark", "break_on_assert", "bug",
        "build", "clear_cs_constants", "dbg", "dbgact", "dbgbullet", "dbgdev", "debug_ge",
        "demomode", "depth16", "designer", "devtools", "disasm", "dump_traffic", "dxdebug",
        "dxgi-dbg", "dxgi-old", "ebuild", "editor", "fsltx", "game_designer", "gloss",
        "gpu_nopure", "gpu_ref", "gpu_sw", "ignore_save_incompatibility", "keep_lua", "launcher",
        "ldbg", "load", "ltx", "lua_studio", "mem_debug", "memo", "mt_cdb", "nes_texture_storing",
        "netsim", "no_bump_mode1", "no_bump_mode2", "no_center_screen", "no_dialog_header",
        "no_occq", "nocolormap", "nodf24", "nodistort", "nointro", "nojit", "nolog", "nonvs",
        "noprefetch", "noramtex", "noshadows", "nosound", "openautomate", "overlaypath",
        "perfhud_hack", "prefetch_sounds", "psp", "pure_alloc", "r2", "r2a", "r4", "r4_dev",
        "r4xx", "rdoc_cmdlists", "rdoc_refall", "renderdoc", "savescreenshots", "sjitter", "skinw",
        "skiplogo", "slowdown", "slowdown2x", "smap1536", "smap2048", "smap2560", "smap3072",
        "smap4096", "sound_constant_speed", "ss_tga", "start", "sunfilter", "svcfg", "tsh", "tune",
        "use_callstack", "vid_monitor", "volumetric1", "volumetric2", "volumetric4", "x86",
        "xclsx"
    };
    if (command_start) *command_start = tokens.size();
    bool operand = false;
    for (size_t i = 0; i < tokens.size(); ++i)
    {
        std::string& token = tokens[i];
        if (operand) { operand = false; continue; }
        if (token == "--") { if (command_start) *command_start = i; break; }
        const size_t first = token.find_first_not_of('-');
        if (first == std::string::npos) continue;
        const std::string name = token.substr(first);
        const size_t equal = name.find('=');
        const std::string key = name.substr(0, equal);
        if (name == "$") { if (command_start) *command_start = i; token = "-$"; break; }
        bool option = !key.empty();
        for (const unsigned char c : key)
            option = option && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '-');
        if (!option) continue; // paths, quoted text and structured values
        if (first == 0 && !known.count(key)) continue; // values and unknown bare words
        // These two legacy enum spellings specifically consume a double dash.
        token = (key == "dxgi-old" || key == "dxgi-dbg" ? "--" : "-") + name;
        if (key == "start" || key == "load") { if (command_start) *command_start = i; break; }
        operand = equal == std::string::npos && (key == "ltx" || key == "fsltx" ||
            key == "overlaypath" || key == "vid_monitor" || key == "batch_benchmark" ||
            key == "openautomate" || key == "demomode" || key == "svcfg");
    }
    return tokens;
}

std::vector<std::string> g_arguments;
std::vector<char*> g_argv;

// Loads the runtime environment and returns the argument vector with DARWIN_FLAGS
// inserted directly after the program name: the engine runs everything after -start as
// one console command, so extra flags must precede the real arguments.
void apply_runtime_environment(int& argc, char**& argv)
{
    std::string game_dir;
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (std::strcmp(argv[i], "-fsltx") != 0)
            continue;
        const std::string fsltx = argv[i + 1];
        if (!fsltx.empty() && fsltx[0] == '/')
        {
            const size_t slash = fsltx.rfind('/');
            game_dir = slash == 0 ? "/" : fsltx.substr(0, slash);
            if (chdir(game_dir.c_str()) != 0)
                std::fprintf(stderr, "runtime: cannot enter game folder '%s'\n", game_dir.c_str());
        }
        break;
    }

    // Inherited environment values win; saved preferences only fill unset keys.
    xr_settings_note_stage("environment");
    xr_settings_apply_snapshot();
    xr_settings_note_stage("preferences");
    darwin_env::normalize_environment(); // old-name values become visible under the new names
    if (darwin_env::get("DARWIN_APPDATA_RUNNER_PATHS"))
        std::fprintf(stderr, "runtime: DARWIN_APPDATA_RUNNER_PATHS is obsolete; all runtime data uses shared appdata.\n");
    translate_dxmt_options();
    disable_swapchain_scaler();
    default_render_debug_environment();
    default_capture_environment();

    g_arguments.clear(); g_argv.clear();
    const std::string flag_text = env_value("DARWIN_FLAGS");
    size_t command_start = 0;
    std::vector<std::string> flags = split_flags(flag_text, &command_start);
    const bool test_map = env_value("DARWIN_START_TEST_MAP") == "1";
    // Compatibility environment inputs feed the same structured request as the UI.
    // Explicit console startup arguments retain precedence.
    const std::string save = env_value("DARWIN_LOAD_SAVE");
    bool has_start = false;
    for (int i = 1; i < argc; ++i)
        has_start = has_start || (std::strcmp(argv[i], "-start") == 0 || std::strcmp(argv[i], "-load") == 0);
    for (const auto& flag : flags) has_start = has_start || flag == "-start" || flag == "-load";
    // The launcher's shadow map size becomes R4's -smapNNNN unless a startup flag already names one.
    bool has_smap = xr_smap_size::from_flags(flag_text.c_str()) != 0;
    for (int i = 1; i < argc; ++i) has_smap = has_smap || std::strncmp(argv[i], "-smap", 5) == 0;
    const unsigned smap = xr_smap_size::from_setting();
    // Inject launcher options before a terminal console command.
    if (test_map && !has_start)
    {
        flags.insert(flags.begin() + command_start, "-devtools");
        ++command_start;
    }
    if (!has_smap && smap && smap != 2048)
        flags.insert(flags.begin() + command_start, "-smap" + std::to_string(smap));
    if (test_map && has_start) unsetenv("DARWIN_START_TEST_MAP");
    if (test_map || has_start) xr_save::startup_load.reset();
    else if (!xr_save::startup_load && !save.empty() && !xr_save::queue_startup_load(save))
        std::fprintf(stderr, "runtime: cannot load save: %s\n", xr_save::load_name_issue(save).c_str());
    if (flags.empty() && !test_map)
        return;
    g_arguments.push_back(argv[0]);
    g_arguments.insert(g_arguments.end(), flags.begin(), flags.end());
    for (int i = 1; i < argc; ++i)
        g_arguments.push_back(argv[i]);
    if (test_map && !has_start)
    {
        g_arguments.push_back("-start");
        g_arguments.push_back("server(all/single/alife/new) client(localhost)");
    }
    for (std::string& s : g_arguments)
        g_argv.push_back(s.data());
    g_argv.push_back(nullptr);
    argc = static_cast<int>(g_arguments.size());
    argv = g_argv.data();
}
int run_headless_shader_compiler(int argc, char** argv)
{
    bool requested = false;
    bool metal_requested = false;
    bool export_requested = false;
    std::string export_destination;
    std::string game_root;
    std::string user_ltx;
    std::string axr_ltx;
    std::string mo2_instance;
    std::string mo2_profile;

    for (int i = 1; i < argc; ++i)
    {
        std::string_view arg(argv[i]);
        if (arg == "--precompile-shaders" || arg == "--validate-shaders")
        {
            requested = true;
        }
        else if (arg == "--prepare-metal-pipelines") metal_requested = true;
        else if (arg == "--export-shaders" || arg == "-export-shaders")
        {
            export_requested = true;
            if (i + 1 < argc && argv[i + 1][0] != '-')
            {
                export_destination = argv[++i];
            }
        }
        else if ((arg == "--game-root" || arg == "-game-root") && i + 1 < argc)
        {
            game_root = argv[++i];
        }
        else if ((arg == "--fsltx" || arg == "-fsltx") && i + 1 < argc)
        {
            std::string fsltx = argv[++i];
            if (game_root.empty())
            {
                size_t slash = fsltx.rfind('/');
                game_root = (slash == std::string::npos) ? "." : (slash == 0 ? "/" : fsltx.substr(0, slash));
            }
        }
        else if ((arg == "--user-ltx" || arg == "-user-ltx" || arg == "--ltx" || arg == "-ltx") && i + 1 < argc)
        {
            user_ltx = argv[++i];
        }
        else if ((arg == "--axr-ltx" || arg == "-axr-ltx") && i + 1 < argc)
        {
            axr_ltx = argv[++i];
        }
        else if ((arg == "--mo2-instance" || arg == "-mo2-instance") && i + 1 < argc)
        {
            mo2_instance = argv[++i];
        }
        else if ((arg == "--mo2-profile" || arg == "-mo2-profile") && i + 1 < argc)
        {
            mo2_profile = argv[++i];
        }
    }

    if (!requested && !export_requested && !metal_requested) return -1;

    if (game_root.empty())
    {
        char cwd[PATH_MAX];
        if (getcwd(cwd, sizeof(cwd))) game_root = cwd;
        else game_root = ".";
    }
    if (chdir(game_root.c_str()) != 0)
    {
        std::fprintf(stderr, "shader-compiler: cannot enter game root '%s'\n", game_root.c_str());
        if (metal_requested) return 1;
    }

    if (mo2_instance.empty())
    {
        const char* env_inst = std::getenv("DARWIN_MO2_INSTANCE");
        if (env_inst && *env_inst) mo2_instance = env_inst;
    }
    if (mo2_profile.empty())
    {
        const char* env_prof = std::getenv("DARWIN_MO2_PROFILE");
        if (env_prof && *env_prof) mo2_profile = env_prof;
    }

    if (export_requested)
    {
        std::printf("==> Exporting Resolved Shaders\n");
        std::printf("    Game root:   %s\n", game_root.c_str());
        if (!mo2_instance.empty())
        {
            std::printf("    MO2:         %s (profile: %s)\n", mo2_instance.c_str(), mo2_profile.empty() ? "default" : mo2_profile.c_str());
        }
        std::fflush(stdout);

        auto result = xr_shader_compiler::export_resolved_shaders(
            game_root,
            export_destination,
            mo2_instance,
            mo2_profile,
            [](size_t completed, size_t total, const std::string& current) {
                std::printf("\r[%zu/%zu] Resolving %s...", completed, total, current.c_str());
                std::fflush(stdout);
            }
        );

        std::printf("\r\033[K");
        std::printf("==> Export finished in %.2fs\n", result.elapsed_seconds);
        std::printf("    Total shaders:   %zu\n", result.total_files);
        std::printf("    Base game:       %zu\n", result.base_count);
        std::printf("    Darwin engine:   %zu\n", result.engine_count);
        std::printf("    Active mods:     %zu\n", result.mod_count);
        std::printf("    Destination:     %s\n", result.destination_path.c_str());
        if (!result.error.empty())
        {
            std::fprintf(stderr, "    [ERROR] %s\n", result.error.c_str());
            return 1;
        }
        return 0;
    }

    if (metal_requested && !requested) {
        xr_shader_compiler::prepare_metal_pipelines(user_ltx, axr_ltx, mo2_instance, mo2_profile);
        return 0;
    }

    std::printf("==> Offline Shader Compiler & Validator\n");
    std::printf("    Game root:   %s\n", game_root.c_str());
    if (!mo2_instance.empty())
    {
        std::printf("    MO2:         %s (profile: %s)\n", mo2_instance.c_str(), mo2_profile.empty() ? "default" : mo2_profile.c_str());
    }
    std::fflush(stdout);

    auto result = xr_shader_compiler::compile_all_shaders(
        game_root,
        user_ltx,
        axr_ltx,
        mo2_instance,
        mo2_profile,
        [](xr_shader_compiler::ShaderProgress phase, size_t completed, size_t total, const std::string& current) {
            using xr_shader_compiler::ShaderProgress;
            if (phase == ShaderProgress::cache_checked)
                std::printf("[Shader cache] %zu ready to reuse\n", completed);
            else
                std::printf("\r[%s %zu/%zu] %s", phase == ShaderProgress::game_shaders
                    ? "Game shaders" : "Native Metal shaders", completed, total, current.c_str());
            std::fflush(stdout);
        }
    );

    std::printf("\r\033[K");
    std::printf("==> Finished in %.2fs\n", result.elapsed_seconds);
    std::printf("    Total shaders: %zu\n", result.total_shaders);
    std::printf("    Up to date:    %zu\n", result.up_to_date_count);
    std::printf("    Compiled:      %zu\n", result.compiled_count);
    std::printf("    Failed:        %zu\n", result.failed_count);
    std::printf("    Warnings:      %zu\n", result.warnings.size());
    std::printf("    Native:        %zu reused, %zu compiled, %zu on DXMT, %zu unused entries deleted\n",
                result.msc_up_to_date, result.msc_compiled, result.msc_failed, result.msc_pruned);
    for (const auto& f : result.msc_failures)
        std::printf("  [NATIVE] %s (%s): %s\n", f.shader_name.c_str(), f.stage.c_str(), f.message.c_str());
    std::fflush(stdout);

    if (!result.failures.empty())
    {
        std::fprintf(stderr, "\n==> Compilation Failures (%zu):\n", result.failures.size());
        for (const auto& f : result.failures)
        {
            std::fprintf(stderr, "  [ERROR] %s (%s) from [%s]:\n%s\n\n",
                         f.shader_name.c_str(), f.stage.c_str(), f.mod_owner.c_str(), f.message.c_str());
        }
        return 1;
    }

    if (!result.warnings.empty())
    {
        std::printf("\n==> Compilation Warnings (%zu):\n", result.warnings.size());
        for (const auto& w : result.warnings)
        {
            std::printf("  [WARN] %s (%s) from [%s]:\n%s\n\n",
                        w.shader_name.c_str(), w.stage.c_str(), w.mod_owner.c_str(), w.message.c_str());
        }
    }

    if (metal_requested)
        xr_shader_compiler::prepare_metal_pipelines(user_ltx, axr_ltx, mo2_instance, mo2_profile);
    return 0;
}
} // namespace

int main(int argc, char** argv)
{
    int cacheHelper = xr_shader_cache::startup(argc, argv);
    if (cacheHelper >= 0) return cacheHelper;
    int compilerCli = run_headless_shader_compiler(argc, argv);
    if (compilerCli >= 0)
    {
        // The compiler closes its cache files before returning. Skip static
        // destructors: oneTBB's exit-time teardown jumps into an already
        // unloaded image here and turns a finished run into SIGSEGV (139).
        std::fflush(nullptr);
        std::_Exit(compilerCli);
    }
    xr_settings_prepare_metal_preferences();
    xr_platform_init(argc, argv);
    xr_install_app_menu_items();
    xr_imgui_install_darwin_menu();
    std::vector<std::string> original;
    for (int i = 0; i < argc; ++i) original.emplace_back(argv[i]);
    std::vector<char*> originalPointers;
    std::vector<std::string> postInstallArgs;
    std::vector<char*> postInstallPointers;
    bool runtimeApplied = false;
    auto resetLaunchState = [&] {
        if (!runtimeApplied) return;
        xr_settings_restore_launcher_environment();
        xr_save::startup_load.reset();
        xr_mod_reset_prepared();
        runtimeApplied = false;
    };
    const xr_startup::Result prepared = xr_startup::prepare([&](bool choose) {
        resetLaunchState();
        originalPointers.clear();
        for (std::string& argument : original) originalPointers.push_back(argument.data());
        originalPointers.push_back(nullptr);
        argc = static_cast<int>(original.size()); argv = originalPointers.data();
        const xr_startup::Result result = xr_prepare_bundle_launch_result(argc, argv, choose);
        if (result.ready())
        {
            postInstallArgs.clear();
            for (int i = 0; i < argc; ++i) postInstallArgs.emplace_back(argv[i]);
            postInstallPointers.clear();
            for (std::string& argument : postInstallArgs) postInstallPointers.push_back(argument.data());
            postInstallPointers.push_back(nullptr);
        }
        return result;
    }, [&] {
        resetLaunchState();
        postInstallPointers.clear();
        for (std::string& argument : postInstallArgs) postInstallPointers.push_back(argument.data());
        postInstallPointers.push_back(nullptr);
        argc = static_cast<int>(postInstallArgs.size()); argv = postInstallPointers.data();
        xr_shader_cache::installation(argc, argv);
        return xr_show_launcher();
    }, [&] {
        if (!runtimeApplied) { apply_runtime_environment(argc, argv); runtimeApplied = true; }
        return xr_prepare_game_startup(argc, argv);
    }, xr_recover_startup);
    if (!prepared.ready())
    {
        xr_platform_shutdown();
        return prepared.status == xr_startup::Status::cancelled ? 0 : 1;
    }
    xr_support::begin_session();
    const int result = xr_native_main(argc, argv);
    xr_support::end_session();
    xr_platform_shutdown();
    return result;
}
