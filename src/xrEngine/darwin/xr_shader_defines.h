#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace xr_shader_defines {

struct ShaderMacro {
    std::string name;
    std::string definition;
};

// Skinning mode: -1 = SKIN_NONE (static mesh), 0..4 = SKIN_0..SKIN_4.
enum SkinningMode : int {
    SkinNone = -1,
    Skin0 = 0,
    Skin1 = 1,
    Skin2 = 2,
    Skin3 = 3,
    Skin4 = 4
};

struct RenderSettings {
    uint32_t vendor_id = 0; // DXGI adapter ID; only AMD/NVIDIA select vendor macros.
    uint32_t smap_size = 2048;
    bool fp16_filter = true;
    bool fp16_blend = true;
    bool hw_smap = true;
    bool hw_smap_pcf = true;
    bool hw_smap_fetch4 = false;
    bool sjitter = false;
    bool use_branching = true; // raster_major >= 3
    bool use_vtf = true;       // geometry.bVTF
    bool tshadows = false;
    bool mblur = false;
    bool sunfilter = false;
    bool sunstatic = false;
    bool forceskinw = false;
    bool ssao_blur_on = false;

    // SSAO / HDAO / HBAO
    bool ssao_hdao = false;
    bool ssao_hbao = false;
    bool ssao_half_data = false;
    bool hbao_vectorized = false;

    // MSAA (forced off on Darwin per native port)
    bool dx10_msaa = false;
    int msaa_samples = 0;
    int msaa_opt = 0;
    int msaa_alphatest = 0;

    // Advanced PP
    bool advancedpp = true;
    bool soft_water = true;
    bool soft_particles = false;
    bool dof_enable = true;
    int sun_shafts_mode = 3;       // 0=off, 1=volumetric, 2=screen_space, 3=combined
    int sun_shafts_quality = 2;    // 1=low, 2=medium, 3=high
    int ssao_quality = 0;          // 0=off, 1=low, 2=medium, 3=high, 4=ultra
    int sun_quality = 1;           // 0=low, 1=medium, 2=high, 3=ultra, 4=extreme
    bool steep_parallax = true;
    bool water_reflections = true;
    int smaa_quality = 0;          // 0=off, 1=low, 2=medium, 3=high, 4=ultra

    // SM flags
    bool sm_4_1 = true;
    bool sm_5 = true;
    int minmax_sm_mode = 3;        // r3_minmax_sm: 0=off, 1=on, 2=auto, 3=autodetect (engine default)

    // SSFX parameters
    int ssfx_rain_quality = 2;     // from ssfx_rain_1.w
    int ssfx_int_grass = 8;        // from ssfx_grass_interactive.y
    int ssfx_ssr_quality = 0;      // 0..5
    int ssfx_water_quality = 1;    // 0..4
    int ssfx_water_parallax = 2;   // 0..3
    int ssfx_il_quality = 32;      // 0..64
    int ssfx_ao_quality = 8;       // 2..8
    int ssfx_pom_refine = 0;       // 0..1
    int ssfx_terrain_pom_refine = 1;// 0..1
    int ssfx_sss_dir_quality = 12; // 1..24
    int ssfx_sss_omni_quality = 4; // 1..12

    bool ssfx_modexe = true;
    int shader_bus_version = 7;
};

// Loads settings from darwin-user.ltx / user.ltx, applying axr_options.ltx MCM overrides if present.
RenderSettings load_settings(const std::string& ltx_path, const std::string& axr_path = "");

// Same parser for settings already read through the engine's resolved filesystem.
RenderSettings load_settings_from_text(std::string_view ltx, std::string_view axr = {});

// Computes the native cache key matching r4.cpp sh_name, including vendor macros.
std::string compute_cache_key(const RenderSettings& settings, SkinningMode skin);

// Generates the compiler macros passed into D3DCompile / vkd3d matching r4.cpp.
std::vector<ShaderMacro> build_defines(const RenderSettings& settings, SkinningMode skin);

} // namespace xr_shader_defines
