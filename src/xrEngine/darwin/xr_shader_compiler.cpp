#include "stdafx.h"
#include "xr_shader_compiler.h"
#include "xr_shader_defines.h"
#include "xr_shader_source.h"
#include "user_config_seed.h"
#include "xr_smap_size.h"

#include "../../xrCore/xrCore.h"
#include "../../xrCore/ShaderSourceCRC.h"
#include "../../xrCore/darwin/mod_runtime.h"
#include "../../Layers/xrRenderPC_R4/darwin/msc_shader.h"

extern "C" uint32_t xr_shader_adapter_vendor();
extern "C" void xr_prepare_metal_pipelines();

extern "C" {
#include <vkd3d_shader.h>
}

#include <algorithm>
#include <CommonCrypto/CommonDigest.h>
#include <stdexcept>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace xr_shader_compiler {

namespace {

// Files from stock Anomaly that have no main entry point or are known dead/broken in vanilla.
const std::set<std::string> KNOWN_BROKEN = {
    "r3/deffer_tree_s_bump_d.vs",
    "r3/particle_distort_hard.ps",
    "r3/accum_volumetric_sun_normal .ps",
    "r3/scope_color_write.ps",
    "r3/fluid_obststaticbox.ps",
    "r3/fluid_draw_texture.ps",
    // Non-instanced grass. SSS24 and Atmospherics read v_detail.misc, which their
    // common_iostructs.h removes under USE_DX11. R4 draws grass with the instanced
    // deffer_detail_s/w shaders, so the game does not load these files.
    "r3/deffer_grass.vs",
    "r3/deffer_grass_lod.vs"
};

const std::set<std::string> INCLUDE_ONLY = {
    "r3/gather.ps",
    "r3/ssao.ps",
    "r3/ssao_blur.ps",
    "r3/ssao_hbao.ps",
    "r3/ssao_hdao.ps",
    "r3/ssao_hdao_new.ps",
    "r3/ssdo.ps"
};

struct CompileTask {
    std::string logical_path;   // e.g. "r3/accum_sun.ps"
    std::string shader_name;    // e.g. "accum_sun" or "deffer_base_bump_1"
    std::string extension;      // e.g. "ps", "vs"
    std::string profile;        // e.g. "ps_5_0", "vs_5_0"
    xr_shader_defines::SkinningMode skin_mode;
    std::string cache_key;
    fs::path target_file;
    uint32_t source_crc = 0;
    std::vector<char> source_code;
    std::string mod_owner;
};

std::mutex g_fs_mutex;

struct ThreadIncludeContext {
    std::map<const void*, IReader*> open_readers;
};

int OpenIncludeCallback(const char* filename, bool local, const char* parent_data, void* context, vkd3d_shader_code* out) {
    auto* ctx = static_cast<ThreadIncludeContext*>(context);

    // Normalize slashes to backslashes for X-Ray VFS
    std::string norm = filename ? filename : "";
    for (char& c : norm) if (c == '/') c = '\\';

    // Try r3\ tree first, then root
    std::string path_r3 = "r3\\" + norm;

    IReader* reader = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_fs_mutex);
        reader = FS.r_open("$game_shaders$", path_r3.c_str());
        if (!reader) {
            reader = FS.r_open("$game_shaders$", norm.c_str());
        }
    }

    if (!reader) {
        return VKD3D_ERROR;
    }

    out->code = reader->pointer();
    out->size = reader->length();
    ctx->open_readers[out->code] = reader;
    return VKD3D_OK;
}

void CloseIncludeCallback(const struct vkd3d_shader_code* code, void* context) {
    auto* ctx = static_cast<ThreadIncludeContext*>(context);
    auto it = ctx->open_readers.find(code->code);
    if (it != ctx->open_readers.end()) {
        std::lock_guard<std::mutex> lock(g_fs_mutex);
        IReader* reader = it->second;
        FS.r_close(reader);
        ctx->open_readers.erase(it);
    }
}

std::string deduce_mod_owner(const std::string& logical_path, const std::string& game_root) {
    string_path full;
    {
        std::lock_guard<std::mutex> lock(g_fs_mutex);
        FS.update_path(full, "$game_shaders$", logical_path.c_str());
    }
    std::string physical;
    {
        std::lock_guard<std::mutex> lock(g_fs_mutex);
        physical = xr_mod_read_path(full);
    }
    if (physical.empty()) {
        physical = full;
    }

    // Check if path contains "/mods/<ModName>/"
    auto pos = physical.find("/mods/");
    if (pos != std::string::npos) {
        auto start = pos + 6;
        auto end = physical.find('/', start);
        if (end != std::string::npos) {
            return physical.substr(start, end - start);
        }
    }

    if (physical.find("/overwrite/") != std::string::npos)
        return "MO2 overwrite";

    std::error_code ec;
    if (fs::is_regular_file(physical, ec))
        return "loose gamedata";

    return "base game";
}

// Same lookup as R4's shader includer: the shader folder first, then the root.
bool read_msc_include(const char* name, std::vector<char>& output) {
    std::string norm = name;
    for (char& c : norm) if (c == '/') c = '\\';
    std::lock_guard<std::mutex> lock(g_fs_mutex);
    IReader* reader = FS.r_open("$game_shaders$", ("r3\\" + norm).c_str());
    if (!reader) reader = FS.r_open("$game_shaders$", norm.c_str());
    if (!reader) return false;
    const char* data = static_cast<const char*>(reader->pointer());
    output.assign(data, data + reader->length());
    FS.r_close(reader);
    return true;
}

// A vertex shader is skinned when it or anything it includes reads SKIN_*,
// as deffer_model_bump-hq.vs does through deffer_model_bump.vs.
bool check_uses_skinning(const char* data, size_t size, std::set<std::string>& visited) {
    if (!data || size == 0) return false;
    std::string_view sv(data, size);
    if (sv.find("SKIN_") != std::string_view::npos) return true;
    for (size_t pos = sv.find("#include"); pos != std::string_view::npos; pos = sv.find("#include", pos + 8)) {
        const size_t open = sv.find('"', pos);
        const size_t line_end = sv.find('\n', pos);
        if (open == std::string_view::npos || open > line_end) continue;
        const size_t close = sv.find('"', open + 1);
        if (close == std::string_view::npos || close > line_end) continue;
        std::string name(sv.substr(open + 1, close - open - 1));
        if (!visited.insert(name).second) continue;
        std::vector<char> included;
        if (read_msc_include(name.c_str(), included) &&
            check_uses_skinning(included.data(), included.size(), visited))
            return true;
    }
    return false;
}

bool is_cache_up_to_date(const fs::path& path, uint32_t source_crc) {
    std::error_code ec;
    if (!fs::exists(path, ec)) return false;

    auto size = fs::file_size(path, ec);
    if (size < 8) return false;

    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return false;

    uint32_t saved_source_crc = 0;
    uint32_t saved_dxbc_crc = 0;
    in.read(reinterpret_cast<char*>(&saved_source_crc), 4);
    in.read(reinterpret_cast<char*>(&saved_dxbc_crc), 4);
    if (!in || saved_source_crc != source_crc) return false;

    size_t payload_size = size - 8;
    std::vector<char> buffer(payload_size);
    in.read(buffer.data(), payload_size);
    if (!in) return false;

    uint32_t real_crc = crc32(buffer.data(), static_cast<u32>(payload_size));
    return real_crc == saved_dxbc_crc;
}

} // namespace

namespace {
// Precompile only needs MO2 selection for LocatorAPI; leave the launcher process
// environment unchanged so Modlist does not treat the values as sticky overrides.
struct Mo2EnvGuard {
    struct Slot {
        const char* key = nullptr;
        std::optional<std::string> previous;
        bool touched = false;
    } slots[2];
    void set(size_t index, const char* key, const std::string& value)
    {
        if (value.empty()) return;
        Slot& slot = slots[index];
        slot.key = key;
        if (const char* current = getenv(key)) slot.previous = current;
        setenv(key, value.c_str(), 1);
        slot.touched = true;
    }
    ~Mo2EnvGuard()
    {
        for (Slot& slot : slots) {
            if (!slot.touched || !slot.key) continue;
            if (slot.previous) setenv(slot.key, slot.previous->c_str(), 1);
            else unsetenv(slot.key);
        }
    }
};
} // namespace

namespace {
std::string read_settings(const char* path, bool required)
{
    std::lock_guard lock(g_fs_mutex);
    const auto logical = xr_native_path(path).s;
    const auto provider = xr_mod_read_path(logical.c_str());
    // The locator index does not include every loose settings file (notably
    // appdata/darwin-user.ltx). Resolve MO2 first, then read an existing loose
    // provider directly; retain the locator for files stored in game archives.
    std::error_code ec;
    if (fs::is_regular_file(provider, ec)) {
        std::ifstream input(provider, std::ios::binary);
        if (!input.is_open()) throw std::runtime_error("Cannot read shader settings: " + provider);
        std::string text(std::istreambuf_iterator<char>(input), {});
        if (input.bad()) throw std::runtime_error("Cannot read shader settings: " + provider);
        Msg("Shader settings: %s", provider.c_str());
        return text;
    }
    const auto close = [](IReader* reader) { FS.r_close(reader); };
    std::unique_ptr<IReader, decltype(close)> reader(FS.r_open(path), close);
    if (!reader) {
        if (required) throw std::runtime_error("Cannot read shader settings: " + logical);
        Msg("Shader settings: no MCM options at %s; using saved renderer settings", logical.c_str());
        return {};
    }
    Msg("Shader settings: %s", provider.c_str());
    return {static_cast<const char*>(reader->pointer()), reader->length()};
}

xr_shader_defines::RenderSettings load_render_settings(const std::string& ltx_path, const std::string& axr_path)
{
    string_path default_ltx, default_axr;
    FS.update_path(default_ltx, "$app_data_root$", "darwin-user.ltx");
    FS.update_path(default_axr, "$game_config$", "axr_options.ltx");
    const char* selected = getenv("DARWIN_PIPELINE_USER_LTX");
    const auto ltx = read_settings(ltx_path.empty() ?
        (selected && *selected ? selected : default_ltx) : ltx_path.c_str(), true);
    const auto axr = read_settings(axr_path.empty() ? default_axr : axr_path.c_str(), !axr_path.empty());
    auto settings = xr_shader_defines::load_settings_from_text(ltx, axr);
    settings.smap_size = xr_smap_size::effective(); // R4 takes it from -smapNNNN, not from settings files
    return settings;
}
} // namespace

void set_pipeline_profile(const std::string& ltx_path, const std::string& axr_path)
{
    unsetenv("DXMT_PIPELINE_PROFILE");
    try {
        if (!xr_FS || !FS.m_Flags.test(CLocatorAPI::flReady)) return;
        CC_SHA256_CTX hash; CC_SHA256_Init(&hash);
        auto add = [&](std::string_view value) {
            // Length-prefix strings to distinguish paths, sources and macro pairs.
            uint64_t size = value.size(); unsigned char length[8];
            for (unsigned i = 0; i < 8; ++i) length[i] = size >> (8 * i);
            CC_SHA256_Update(&hash, length, sizeof(length));
            CC_SHA256_Update(&hash, value.data(), CC_LONG(value.size()));
        };
        add("dxmt-profile-v3"); add(std::to_string(DARWIN_SHADER_COMPILER_REVISION));
        add(fs::canonical(fs::current_path()).string());
        add(xr_mod_overlay().instance()); add(xr_mod_overlay().profile());
        // Hash effective compiler inputs, never runtime/session settings-file bytes.
        // Individual recorded pipelines carry their own complete state descriptors.
        auto settings = load_render_settings(ltx_path, axr_path);
        settings.vendor_id = xr_shader_adapter_vendor();
        for (auto skin : {xr_shader_defines::SkinNone, xr_shader_defines::Skin0, xr_shader_defines::Skin1,
                xr_shader_defines::Skin2, xr_shader_defines::Skin3, xr_shader_defines::Skin4}) {
            add(xr_shader_defines::compute_cache_key(settings, skin));
            for (auto& macro : xr_shader_defines::build_defines(settings, skin)) { add(macro.name); add(macro.definition); }
        }
        std::vector<std::string> paths;
        auto folder = FS.file_list_open("$game_shaders$", FS_ListFiles);
        if (!folder) throw std::runtime_error("shader sources unavailable");
        for (auto path : *folder) paths.emplace_back(path);
        FS.file_list_close(folder);
        std::sort(paths.begin(), paths.end());
        if (paths.empty()) throw std::runtime_error("shader sources empty");
        for (auto& path : paths) {
            IReader* source = FS.r_open("$game_shaders$", path.c_str());
            if (!source) throw std::runtime_error("cannot read resolved shader: " + path);
            add(path);
            const std::string_view bytes(static_cast<const char*>(source->pointer()), source->length());
            std::string normalized = path;
            std::replace(normalized.begin(), normalized.end(), '\\', '/');
            const fs::path file(normalized);
            const auto prepared = xr_prepare_shader_source(file.stem().string(), file.extension() == ".ps",
                {bytes.data(), bytes.size()});
            add(prepared ? std::string_view(*prepared) : bytes);
            FS.r_close(source);
        }
        unsigned char digest[CC_SHA256_DIGEST_LENGTH]; CC_SHA256_Final(digest, &hash);
        const char hex[] = "0123456789abcdef"; std::string identity;
        for (auto byte : digest) { identity += hex[byte >> 4]; identity += hex[byte & 15]; }
        if (setenv("DXMT_PIPELINE_PROFILE", identity.c_str(), 1) == 0)
            Msg("DXMT pipeline profile: %s", identity.c_str());
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Pipeline recording/preparation unavailable: %s\n", e.what());
    }
}

void prepare_metal_pipelines(const std::string& ltx_path,
    const std::string& axr_path, const std::string& mo2_instance, const std::string& mo2_profile)
{
    Mo2EnvGuard mo2_env;
    mo2_env.set(0, "DARWIN_MO2_INSTANCE", mo2_instance);
    mo2_env.set(1, "DARWIN_MO2_PROFILE", mo2_profile);
    if (!xr_FS || !FS.m_Flags.test(CLocatorAPI::flReady)) {
        // The headless entry point has entered the game directory. Match the
        // game's default relative fsgame path so the VFS gets the same root.
        Core._initialize("xray", nullptr, TRUE, "fsgame.ltx");
    }
    set_pipeline_profile(ltx_path, axr_path);
    if (!getenv("DXMT_PIPELINE_PROFILE")) return;
    xr_prepare_metal_pipelines();
}

CompileResult compile_all_shaders(
    const std::string& game_root,
    const std::string& ltx_path,
    const std::string& axr_path,
    const std::string& mo2_instance,
    const std::string& mo2_profile,
    ProgressCallback progress
) {
    auto start_time = std::chrono::steady_clock::now();
    CompileResult result;

    // 1. Filesystem & Environment Setup
    Mo2EnvGuard mo2_env;
    mo2_env.set(0, "DARWIN_MO2_INSTANCE", mo2_instance);
    mo2_env.set(1, "DARWIN_MO2_PROFILE", mo2_profile);

    if (!xr_FS || !FS.m_Flags.test(CLocatorAPI::flReady)) {
        std::string fsgame = (fs::path(game_root) / "fsgame.ltx").string();
        Core._initialize("xray", nullptr, TRUE, fsgame.c_str());
    } else if (!mo2_instance.empty()) {
        std::string prep_error;
        xr_mod_initialize_from_mo2(game_root, prep_error);
    }

    // 2. Load render settings and precompute defines
    std::string active_ltx = ltx_path;
    if (active_ltx.empty()) {
        string_path default_ltx;
        FS.update_path(default_ltx, "$app_data_root$", "darwin-user.ltx");
        fs::path appdata = fs::path(xr_native_path(default_ltx).s).parent_path();
        std::error_code ec;
        xr_config::seed_native_config(appdata, ec);
    }
    xr_shader_defines::RenderSettings settings;
    try {
        settings = load_render_settings(active_ltx, axr_path);
    } catch (const std::exception& error) {
        CompileDiagnostic diagnostic;
        diagnostic.shader_name = "render settings";
        diagnostic.stage = "settings";
        diagnostic.message = error.what();
        result.failures.push_back(std::move(diagnostic));
        result.failed_count = 1;
        result.elapsed_seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start_time).count();
        return result;
    }
    // Read through DXGI so configured vendor overrides match the runtime path.
    // An unavailable adapter uses the generic key; it cannot masquerade as an
    // AMD/NVIDIA cache entry when the renderer later selects a vendor macro.
    settings.vendor_id = xr_shader_adapter_vendor();
    std::map<xr_shader_defines::SkinningMode, std::string> cache_keys;
    std::map<xr_shader_defines::SkinningMode, std::vector<xr_shader_defines::ShaderMacro>> macro_sets;

    auto all_skins = {
        xr_shader_defines::SkinNone,
        xr_shader_defines::Skin0,
        xr_shader_defines::Skin1,
        xr_shader_defines::Skin2,
        xr_shader_defines::Skin3,
        xr_shader_defines::Skin4
    };
    for (auto mode : all_skins) {
        cache_keys[mode] = xr_shader_defines::compute_cache_key(settings, mode);
        macro_sets[mode] = xr_shader_defines::build_defines(settings, mode);
    }

    fs::path appdata_cache = fs::path(game_root) / "appdata/shaders_cache/darwin/r4";

    // 3. Enumerate active shader files under $game_shaders$
    string_path ssfx_test;
    bool has_ssfx = false;
    {
        std::lock_guard<std::mutex> lock(g_fs_mutex);
        has_ssfx = (FS.exist(ssfx_test, "$game_shaders$", "r3\\screenspace_common.h") != nullptr);
    }

    xr_vector<char*>* folder = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_fs_mutex);
        folder = FS.file_list_open("$game_shaders$", FS_ListFiles);
    }

    std::vector<CompileTask> tasks;
    if (folder) {
        for (u32 it = 0; it < folder->size(); ++it) {
            std::string vfs_path = (*folder)[it];
            std::string path = vfs_path;
            for (char& c : path) if (c == '\\') c = '/';

            // We only compile DX11 (r3/) shaders
            if (path.rfind("r3/", 0) != 0) continue;
            if (KNOWN_BROKEN.count(path) || INCLUDE_ONLY.count(path)) continue;
            if (!has_ssfx && (path == "r3/ssfx_ao.ps" || path == "r3/ssfx_ao_blur.ps")) continue;

            fs::path p(path);
            std::string ext = p.extension().string();
            if (!ext.empty() && ext[0] == '.') ext = ext.substr(1);

            std::string profile;
            if (ext == "ps") profile = "ps_5_0";
            else if (ext == "vs") profile = "vs_5_0";
            else if (ext == "gs") profile = "gs_5_0";
            else if (ext == "hs") profile = "hs_5_0";
            else if (ext == "ds") profile = "ds_5_0";
            else if (ext == "cs") profile = "cs_5_0";
            else continue;

            // Base shader name without "r3/" prefix and extension
            std::string rel_name = path.substr(3);
            auto dot = rel_name.rfind('.');
            if (dot != std::string::npos) rel_name = rel_name.substr(0, dot);

            // Read source code to compute CRC and check skinning
            IReader* reader = nullptr;
            {
                std::lock_guard<std::mutex> lock(g_fs_mutex);
                reader = FS.r_open("$game_shaders$", vfs_path.c_str());
            }
            if (!reader || reader->length() == 0) {
                if (reader) {
                    std::lock_guard<std::mutex> lock(g_fs_mutex);
                    FS.r_close(reader);
                }
                continue;
            }

        std::vector<char> src_bytes(reader->length());
        std::memcpy(src_bytes.data(), reader->pointer(), reader->length());
        if (const auto prepared = xr_prepare_shader_source(rel_name, ext == "ps", src_bytes))
            src_bytes.assign(prepared->begin(), prepared->end());

        uint32_t src_crc = 0;
        {
            std::lock_guard<std::mutex> lock(g_fs_mutex);
            src_crc = getShaderSourceCrc32(src_bytes.data(), static_cast<u32>(src_bytes.size()), "r3\\");
        }

        std::set<std::string> visited_includes;
        bool uses_skin = (ext == "vs") && check_uses_skinning(src_bytes.data(), src_bytes.size(), visited_includes);

        {
            std::lock_guard<std::mutex> lock(g_fs_mutex);
            FS.r_close(reader);
        }

        std::string mod_owner = deduce_mod_owner(path, game_root);

        if (ext == "vs" && uses_skin) {
            // Unskinned / world variant
            {
                auto mode = xr_shader_defines::SkinNone;
                std::string folder = rel_name + "." + ext;
                fs::path target = appdata_cache / folder / cache_keys[mode];
                tasks.push_back({
                    path, rel_name, ext, profile, mode, cache_keys[mode], target, src_crc, src_bytes, mod_owner
                });
            }
            // Generates 5 skinning tasks
            for (int s = 0; s <= 4; ++s) {
                auto mode = static_cast<xr_shader_defines::SkinningMode>(s);
                std::string out_name = (s == 0) ? rel_name : (rel_name + "_" + std::to_string(s));
                std::string folder = out_name + "." + ext;
                fs::path target = appdata_cache / folder / cache_keys[mode];

                tasks.push_back({
                    path, out_name, ext, profile, mode, cache_keys[mode], target, src_crc, src_bytes, mod_owner
                });
            }
        } else {
            auto mode = xr_shader_defines::SkinNone;
            std::string folder = rel_name + "." + ext;
            fs::path target = appdata_cache / folder / cache_keys[mode];

            tasks.push_back({
                path, rel_name, ext, profile, mode, cache_keys[mode], target, src_crc, src_bytes, mod_owner
            });
        }
    }
    std::lock_guard<std::mutex> lock(g_fs_mutex);
    FS.file_list_close(folder);
}

    result.total_shaders = tasks.size();

    auto sync_ps_skin_keys = [&](const CompileTask& task) {
        if (task.extension != "ps") return;
        fs::path parent_dir = task.target_file.parent_path();
        for (int s = 0; s <= 4; ++s) {
            auto s_mode = static_cast<xr_shader_defines::SkinningMode>(s);
            const std::string& skin_key = cache_keys[s_mode];
            if (skin_key != task.cache_key) {
                fs::path s_target = parent_dir / skin_key;
                if (!is_cache_up_to_date(s_target, task.source_crc)) {
                    std::error_code ec;
                    fs::copy_file(task.target_file, s_target, fs::copy_options::overwrite_existing, ec);
                }
            }
        }
    };

    // 4. Filter already up-to-date tasks
    std::vector<CompileTask> pending;
    for (const auto& task : tasks) {
        if (is_cache_up_to_date(task.target_file, task.source_crc)) {
            result.up_to_date_count++;
            sync_ps_skin_keys(task);
        } else {
            pending.push_back(task);
        }
    }
    if (progress)
        progress(ShaderProgress::cache_checked, result.up_to_date_count, tasks.size(), {});

    // 5. Parallel compile pending tasks
    if (!pending.empty()) {
        std::mutex results_mutex;
        std::atomic<size_t> next_index{0};
        size_t completed = 0;
        const size_t total_pending = pending.size();
        if (progress)
            progress(ShaderProgress::game_shaders, 0, total_pending, {});

        unsigned int thread_count = std::max(1u, std::min<unsigned int>(std::thread::hardware_concurrency(), 16u));
        std::vector<std::thread> workers;
        workers.reserve(thread_count);

        for (unsigned int t = 0; t < thread_count; ++t) {
            workers.emplace_back([&]() {
                while (true) {
                    size_t index = next_index.fetch_add(1, std::memory_order_relaxed);
                    if (index >= total_pending) break;

                    const auto& task = pending[index];
                    ThreadIncludeContext include_ctx;

                    // Prepare vkd3d macros
                    const auto& def_list = macro_sets[task.skin_mode];
                    std::vector<vkd3d_shader_macro> macros;
                    macros.reserve(def_list.size());
                    for (const auto& m : def_list) {
                        macros.push_back({m.name.c_str(), m.definition.c_str()});
                    }

                    vkd3d_shader_preprocess_info preprocess = {};
                    preprocess.type = VKD3D_SHADER_STRUCTURE_TYPE_PREPROCESS_INFO;
                    preprocess.macros = macros.data();
                    preprocess.macro_count = static_cast<unsigned>(macros.size());
                    preprocess.pfn_open_include = OpenIncludeCallback;
                    preprocess.pfn_close_include = CloseIncludeCallback;
                    preprocess.include_context = &include_ctx;

                    vkd3d_shader_hlsl_source_info hlsl = {};
                    hlsl.type = VKD3D_SHADER_STRUCTURE_TYPE_HLSL_SOURCE_INFO;
                    hlsl.next = &preprocess;
                    hlsl.entry_point = "main";
                    hlsl.profile = task.profile.c_str();

                    const vkd3d_shader_compile_option options[] = {
                        {VKD3D_SHADER_COMPILE_OPTION_API_VERSION, VKD3D_SHADER_API_VERSION_2_1},
                        {VKD3D_SHADER_COMPILE_OPTION_BACKWARD_COMPATIBILITY,
                            VKD3D_SHADER_COMPILE_OPTION_CONST_GLOBAL_UNIFORMS |
                            VKD3D_SHADER_COMPILE_OPTION_BACKCOMPAT_ALLOW_HALF_GLOBALS},
                        {VKD3D_SHADER_COMPILE_OPTION_PACK_MATRIX_ORDER, VKD3D_SHADER_COMPILE_OPTION_PACK_MATRIX_ROW_MAJOR},
                        {VKD3D_SHADER_COMPILE_OPTION_STRIP_DEBUG, 1},
                        {VKD3D_SHADER_COMPILE_OPTION_WARN_IMPLICIT_TRUNCATION, 0},
                    };

                    vkd3d_shader_compile_info info = {};
                    info.type = VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO;
                    info.next = &hlsl;
                    info.source.code = task.source_code.data();
                    info.source.size = task.source_code.size();
                    info.source_type = VKD3D_SHADER_SOURCE_HLSL;
                    info.target_type = VKD3D_SHADER_TARGET_DXBC_TPF;
                    info.options = options;
                    info.option_count = sizeof(options) / sizeof(options[0]);
                    info.log_level = VKD3D_SHADER_LOG_WARNING;
                    info.source_name = task.logical_path.c_str();

                    vkd3d_shader_code code = {};
                    char* messages = nullptr;
                    int ret = vkd3d_shader_compile(&info, &code, &messages);

                    std::string msg = messages ? messages : "";
                    if (messages) vkd3d_shader_free_messages(messages);

                    if (ret == VKD3D_OK) {
                        uint32_t dxbc_crc = crc32(code.code, static_cast<u32>(code.size));

                        // Write output file: [source_crc][dxbc_crc][DXBC...]
                        std::error_code ec;
                        fs::create_directories(task.target_file.parent_path(), ec);

                        std::ofstream out(task.target_file, std::ios::binary | std::ios::trunc);
                        if (out.is_open()) {
                            out.write(reinterpret_cast<const char*>(&task.source_crc), 4);
                            out.write(reinterpret_cast<const char*>(&dxbc_crc), 4);
                            out.write(static_cast<const char*>(code.code), code.size);
                            out.close();

                            sync_ps_skin_keys(task);

                            std::lock_guard<std::mutex> lock(results_mutex);
                            result.compiled_count++;
                            if (!msg.empty()) {
                                result.warnings.push_back({
                                    task.shader_name, task.extension, task.target_file.string(),
                                    task.logical_path, task.mod_owner, true, msg
                                });
                            }
                        } else {
                            std::lock_guard<std::mutex> lock(results_mutex);
                            result.failed_count++;
                            result.failures.push_back({
                                task.shader_name, task.extension, task.target_file.string(),
                                task.logical_path, task.mod_owner, false, "Failed to write output cache file"
                            });
                        }
                        vkd3d_shader_free_shader_code(&code);
                    } else {
                        std::lock_guard<std::mutex> lock(results_mutex);
                        result.failed_count++;
                        result.failures.push_back({
                            task.shader_name, task.extension, task.target_file.string(),
                            task.logical_path, task.mod_owner, false, msg.empty() ? "vkd3d compilation failed" : msg
                        });
                    }

                    std::lock_guard lock(results_mutex);
                    const size_t done = ++completed;
                    if (progress && (done % 10 == 0 || done == total_pending))
                        progress(ShaderProgress::game_shaders, done, total_pending, task.shader_name);
                }
            });
        }

        for (auto& w : workers) {
            w.join();
        }
    }

    // 6. Native Metal libraries for every vertex and pixel shader, built from
    // the DXBC above as R4 shader creation builds them. Pixel shaders get one
    // pass: the cache key follows the preprocessed source, so skinning modes
    // that preprocess the same share its entry.
    std::vector<const CompileTask*> msc_tasks;
    for (const auto& task : tasks)
        if (task.extension == "vs" || (task.extension == "ps" && task.skin_mode == xr_shader_defines::SkinNone))
            msc_tasks.push_back(&task);
    result.msc_total = msc_tasks.size();
    if (!msc_tasks.empty()) {
        const std::string msc_cache = (appdata_cache / ".native-metal").string();
        result.msc_pruned = xr_msc_shader::prune(msc_cache.c_str(), 30);
        std::mutex results_mutex;
        std::atomic<size_t> next_index{0};
        size_t completed = 0;
        if (progress)
            progress(ShaderProgress::native_shaders, 0, msc_tasks.size(), {});
        unsigned int thread_count = std::max(1u, std::min<unsigned int>(std::thread::hardware_concurrency(), 16u));
        std::vector<std::thread> workers;
        for (unsigned int t = 0; t < thread_count; ++t) {
            workers.emplace_back([&]() {
                for (;;) {
                    size_t index = next_index.fetch_add(1, std::memory_order_relaxed);
                    if (index >= msc_tasks.size()) break;
                    const CompileTask& task = *msc_tasks[index];
                    std::string error;
                    std::unique_ptr<xr_msc_shader::Stage> stage;
                    std::ifstream in(task.target_file, std::ios::binary);
                    std::vector<char> file((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                    if (file.size() <= 8 || !is_cache_up_to_date(task.target_file, task.source_crc)) {
                        error = "DXBC did not compile";
                    } else {
                        std::vector<xr_msc_shader::Macro> macros;
                        for (const auto& m : macro_sets[task.skin_mode])
                            macros.push_back({m.name.c_str(), m.definition.c_str()});
                        stage = xr_msc_shader::prepare(task.shader_name.c_str(), task.extension == "vs", "main",
                            task.source_code, macros, read_msc_include, msc_cache.c_str(),
                            {reinterpret_cast<const uint8_t*>(file.data()) + 8, file.size() - 8}, error);
                    }
                    {
                        std::lock_guard<std::mutex> lock(results_mutex);
                        if (!stage) {
                            result.msc_failed++;
                            result.msc_failures.push_back({task.shader_name, task.extension, task.target_file.string(),
                                task.logical_path, task.mod_owner, false, error});
                        } else if (stage->built) {
                            result.msc_compiled++;
                        } else {
                            result.msc_up_to_date++;
                        }
                        const size_t done = ++completed;
                        if (progress && (done % 10 == 0 || done == msc_tasks.size()))
                            progress(ShaderProgress::native_shaders, done, msc_tasks.size(), task.shader_name);
                    }
                }
            });
        }
        for (auto& w : workers) w.join();
    }

    auto end_time = std::chrono::steady_clock::now();
    result.elapsed_seconds = std::chrono::duration<double>(end_time - start_time).count();

    return result;
}

ExportResult export_resolved_shaders(
    const std::string& game_root,
    const std::string& destination_dir,
    const std::string& mo2_instance,
    const std::string& mo2_profile,
    ExportProgressCallback progress
) {
    auto start_time = std::chrono::steady_clock::now();
    ExportResult result;

    Mo2EnvGuard mo2_env;
    mo2_env.set(0, "DARWIN_MO2_INSTANCE", mo2_instance);
    mo2_env.set(1, "DARWIN_MO2_PROFILE", mo2_profile);

    if (!xr_FS || !FS.m_Flags.test(CLocatorAPI::flReady)) {
        std::string fsgame = (fs::path(game_root) / "fsgame.ltx").string();
        Core._initialize("xray", nullptr, TRUE, fsgame.c_str());
    } else if (!mo2_instance.empty()) {
        std::string prep_error;
        xr_mod_initialize_from_mo2(game_root, prep_error);
    }

    fs::path dest = destination_dir.empty()
        ? (fs::path(game_root) / "appdata" / "resolved_shaders")
        : fs::path(destination_dir);
    result.destination_path = dest.string();

    std::error_code ec;
    fs::create_directories(dest / "shaders", ec);
    if (ec) {
        result.error = "Failed to create destination directory: " + ec.message();
        return result;
    }

    fs::path darwin_shaders_dir;
    if (const char* env = std::getenv("DARWIN_ENGINE_GAMEDATA")) {
        fs::path p(env);
        if (fs::is_directory(p)) darwin_shaders_dir = p;
        else if (fs::is_directory(p / "shaders")) darwin_shaders_dir = p / "shaders";
    }

    if (darwin_shaders_dir.empty()) {
        try {
            fs::path from_game = fs::path(game_root) / "gamedata" / "shaders";
            if (fs::is_directory(from_game)) darwin_shaders_dir = from_game;
        } catch (...) {}
    }

    std::set<std::string> all_files;

    xr_vector<char*>* folder = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_fs_mutex);
        folder = FS.file_list_open("$game_shaders$", FS_ListFiles);
    }
    if (folder) {
        for (u32 i = 0; i < folder->size(); ++i) {
            std::string p = (*folder)[i];
            for (char& c : p) if (c == '\\') c = '/';
            all_files.insert(p);
        }
        std::lock_guard<std::mutex> lock(g_fs_mutex);
        FS.file_list_close(folder);
    }

    if (!darwin_shaders_dir.empty() && fs::is_directory(darwin_shaders_dir)) {
        for (const auto& entry : fs::recursive_directory_iterator(darwin_shaders_dir, ec)) {
            if (entry.is_regular_file()) {
                std::string rel = fs::relative(entry.path(), darwin_shaders_dir).string();
                for (char& c : rel) if (c == '\\') c = '/';
                all_files.insert(rel);
            }
        }
    }

    struct FileRecord {
        std::string rel_path;
        std::string owner;
        size_t size = 0;
    };
    std::vector<FileRecord> manifest_records;
    manifest_records.reserve(all_files.size());

    size_t processed = 0;
    const size_t total_pending = all_files.size();

    for (const auto& rel : all_files) {
        if (progress && (++processed % 20 == 0 || processed == total_pending)) {
            progress(processed, total_pending, rel);
        }

        std::string norm_fs = rel;
        for (char& c : norm_fs) if (c == '/') c = '\\';

        std::string owner = deduce_mod_owner(rel, game_root);
        bool from_mod = (owner != "base game" && owner != "loose gamedata");

        std::vector<char> content;
        std::string final_owner;

        if (from_mod) {
            final_owner = owner;
            result.mod_count++;
            IReader* r = nullptr;
            {
                std::lock_guard<std::mutex> lock(g_fs_mutex);
                r = FS.r_open("$game_shaders$", norm_fs.c_str());
            }
            if (r) {
                content.assign(static_cast<const char*>(r->pointer()), static_cast<const char*>(r->pointer()) + r->length());
                std::lock_guard<std::mutex> lock(g_fs_mutex);
                FS.r_close(r);
            }
        } else if (!darwin_shaders_dir.empty() && fs::is_regular_file(darwin_shaders_dir / rel)) {
            final_owner = "darwin engine";
            result.engine_count++;
            std::ifstream in(darwin_shaders_dir / rel, std::ios::binary);
            if (in) {
                in.seekg(0, std::ios::end);
                size_t sz = in.tellg();
                in.seekg(0, std::ios::beg);
                content.resize(sz);
                in.read(content.data(), sz);
            }
        } else {
            final_owner = "base game";
            result.base_count++;
            IReader* r = nullptr;
            {
                std::lock_guard<std::mutex> lock(g_fs_mutex);
                r = FS.r_open("$game_shaders$", norm_fs.c_str());
            }
            if (r) {
                content.assign(static_cast<const char*>(r->pointer()), static_cast<const char*>(r->pointer()) + r->length());
                std::lock_guard<std::mutex> lock(g_fs_mutex);
                FS.r_close(r);
            }
        }

        if (content.empty()) {
            continue;
        }

        const fs::path shader_file(rel);
        if (const auto prepared = xr_prepare_shader_source(shader_file.stem().string(),
                shader_file.extension() == ".ps", content))
            content.assign(prepared->begin(), prepared->end());

        fs::path target_file = dest / "shaders" / rel;
        fs::create_directories(target_file.parent_path(), ec);
        std::ofstream out(target_file, std::ios::binary);
        if (out) {
            out.write(content.data(), content.size());
            out.close();
        }

        result.total_files++;
        result.files_by_owner[final_owner]++;
        manifest_records.push_back({rel, final_owner, content.size()});
    }

    // Write manifest.txt
    std::ofstream manifest_txt(dest / "manifest.txt");
    if (manifest_txt) {
        manifest_txt << "# Effective Shaders Resolution Manifest\n";
        manifest_txt << "# Total files: " << result.total_files << "\n";
        manifest_txt << "# Base game: " << result.base_count << "\n";
        manifest_txt << "# Darwin engine: " << result.engine_count << "\n";
        manifest_txt << "# Active mods: " << result.mod_count << "\n\n";
        manifest_txt << "## Summary by Provider:\n";
        for (const auto& [prov, cnt] : result.files_by_owner) {
            manifest_txt << "  " << prov << ": " << cnt << " files\n";
        }
        manifest_txt << "\n## Resolved Files:\n";
        for (const auto& entry : manifest_records) {
            manifest_txt << entry.rel_path << "  [" << entry.owner << "]  (" << entry.size << " bytes)\n";
        }
    }

    // Write manifest.json
    std::ofstream manifest_json(dest / "manifest.json");
    if (manifest_json) {
        manifest_json << "{\n";
        manifest_json << "  \"total_files\": " << result.total_files << ",\n";
        manifest_json << "  \"base_count\": " << result.base_count << ",\n";
        manifest_json << "  \"engine_count\": " << result.engine_count << ",\n";
        manifest_json << "  \"mod_count\": " << result.mod_count << ",\n";
        manifest_json << "  \"by_owner\": {\n";
        size_t prov_idx = 0;
        for (auto it = result.files_by_owner.begin(); it != result.files_by_owner.end(); ++it, ++prov_idx) {
            manifest_json << "    \"" << it->first << "\": " << it->second
                          << (prov_idx + 1 < result.files_by_owner.size() ? ",\n" : "\n");
        }
        manifest_json << "  },\n";
        manifest_json << "  \"files\": {\n";
        for (size_t i = 0; i < manifest_records.size(); ++i) {
            const auto& e = manifest_records[i];
            manifest_json << "    \"" << e.rel_path << "\": {\"owner\": \"" << e.owner
                          << "\", \"size\": " << e.size << "}"
                          << (i + 1 < manifest_records.size() ? ",\n" : "\n");
        }
        manifest_json << "  }\n";
        manifest_json << "}\n";
    }

    auto end_time = std::chrono::steady_clock::now();
    result.elapsed_seconds = std::chrono::duration<double>(end_time - start_time).count();

    return result;
}

} // namespace xr_shader_compiler

extern "C" void xr_set_pipeline_profile() { xr_shader_compiler::set_pipeline_profile(); }
