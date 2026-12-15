#include "xr_shader_defines.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

namespace ShaderBus {
__attribute__((weak)) int version() {
    return 7;
}
}

namespace xr_shader_defines {

namespace {

std::string trim(const std::string& str) {
    auto start = str.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    auto end = str.find_last_not_of(" \t\r\n");
    return str.substr(start, end - start + 1);
}

std::vector<float> parse_vector(const std::string& str) {
    std::vector<float> out;
    std::string s = str;
    for (char& c : s) {
        if (c == '(' || c == ')' || c == ',') c = ' ';
    }
    std::istringstream stream(s);
    float val;
    while (stream >> val) {
        out.push_back(val);
    }
    return out;
}

std::map<std::string, std::string> parse_ltx_text(std::string_view text) {
    std::map<std::string, std::string> entries;
    std::istringstream file{std::string(text)};

    std::string line;
    while (std::getline(file, line)) {
        line = trim(line);
        if (line.empty() || line[0] == ';' || (line.size() >= 2 && line[0] == '/' && line[1] == '/'))
            continue;

        // Either space-delimited or '='-delimited
        size_t sep = line.find_first_of(" =");
        if (sep == std::string::npos) continue;

        std::string key = trim(line.substr(0, sep));
        std::string val = trim(line.substr(sep + 1));
        if (!val.empty() && val[0] == '=') val = trim(val.substr(1));

        entries[key] = val;
    }
    return entries;
}

int clamp_int(int v, int low, int high) {
    return std::max(low, std::min(high, v));
}

// Mirrors the r3_minmax_sm autodetect resolution in r4.cpp; USE_MINMAX_SM is
// defined whenever the resolved mode is not off. Needs vendor_id to be set.
bool minmax_sm_enabled(const RenderSettings& s) {
    switch (s.minmax_sm_mode) {
    case 0: return false;
    case 1:
    case 2: return true;
    default: break;
    }
    if (s.vendor_id == 0x1002) return s.sun_quality >= 3 || s.sun_shafts_quality >= 2;
    if (s.vendor_id == 0x10de) return s.sun_shafts_quality >= 2;
    if (s.vendor_id == 0x106b) return true;
    return false;
}

} // namespace

RenderSettings load_settings(const std::string& ltx_path, const std::string& axr_path) {
    const auto read = [](const std::string& path) {
        std::ifstream file(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), {});
    };
    return load_settings_from_text(read(ltx_path), axr_path.empty() ? std::string{} : read(axr_path));
}

RenderSettings load_settings_from_text(std::string_view ltx_text, std::string_view axr_text) {
    RenderSettings s;

    // Determine shader bus version
    try {
        s.shader_bus_version = ShaderBus::version();
    } catch (...) {
        s.shader_bus_version = 7;
    }

    auto ltx = parse_ltx_text(ltx_text);
    auto get_str = [&](const std::string& key, const std::string& def) -> std::string {
        auto it = ltx.find(key);
        return it != ltx.end() ? it->second : def;
    };
    auto get_bool = [&](const std::string& key, bool def) -> bool {
        auto it = ltx.find(key);
        if (it == ltx.end()) return def;
        std::string v = it->second;
        return v == "on" || v == "1" || v == "true";
    };

    s.mblur = get_bool("r2_mblur_enabled", false);
    s.ssao_blur_on = get_bool("r2_ssao_blur", false);
    s.ssao_hdao = get_bool("r2_ssao_hdao", false);
    s.ssao_hbao = get_bool("r2_ssao_hbao", false);
    s.ssao_half_data = get_bool("r2_ssao_half_data", false);
    s.soft_water = get_bool("r2_soft_water", true);
    s.soft_particles = get_bool("r2_soft_particles", false);
    s.dof_enable = get_bool("r2_dof_enable", true);
    s.steep_parallax = get_bool("r2_steep_parallax", true);
    s.water_reflections = get_bool("r2_water_reflections", true);
    s.sm_4_1 = get_bool("r3_use_dx10_1", true);
    std::string minmax_sm = get_str("r3_minmax_sm", "autodetect");
    if (minmax_sm == "off") s.minmax_sm_mode = 0;
    else if (minmax_sm == "on") s.minmax_sm_mode = 1;
    else if (minmax_sm == "auto") s.minmax_sm_mode = 2;
    else s.minmax_sm_mode = 3;

    std::string sunshafts_mode = get_str("r2_sunshafts_mode", "combined");
    if (sunshafts_mode == "off") s.sun_shafts_mode = 0;
    else if (sunshafts_mode == "volumetric") s.sun_shafts_mode = 1;
    else if (sunshafts_mode == "screen_space") s.sun_shafts_mode = 2;
    else s.sun_shafts_mode = 3;

    std::string sunshafts_quality = get_str("r2_sunshafts_quality", "st_opt_high");
    if (sunshafts_quality == "st_opt_low") s.sun_shafts_quality = 1;
    else if (sunshafts_quality == "st_opt_medium") s.sun_shafts_quality = 2;
    else s.sun_shafts_quality = 3;

    std::string ssao = get_str("r2_ssao", "st_opt_off");
    if (ssao == "st_opt_low") s.ssao_quality = 1;
    else if (ssao == "st_opt_medium") s.ssao_quality = 2;
    else if (ssao == "st_opt_high") s.ssao_quality = 3;
    else if (ssao == "st_opt_ultra") s.ssao_quality = 4;
    else s.ssao_quality = 0;

    std::string sun = get_str("r2_sun_quality", "st_opt_medium");
    if (sun == "st_opt_low") s.sun_quality = 0;
    else if (sun == "st_opt_medium") s.sun_quality = 1;
    else if (sun == "st_opt_high") s.sun_quality = 2;
    else if (sun == "st_opt_ultra") s.sun_quality = 3;
    else if (sun == "st_opt_extreme") s.sun_quality = 4;
    else s.sun_quality = 1;

    std::string smaa = get_str("r2_smaa", "off");
    if (smaa == "low") s.smaa_quality = 1;
    else if (smaa == "medium") s.smaa_quality = 2;
    else if (smaa == "high") s.smaa_quality = 3;
    else if (smaa == "ultra") s.smaa_quality = 4;
    else s.smaa_quality = 0;

    // SSFX vectors
    auto rain = parse_vector(get_str("ssfx_rain_1", "(2.0, 0.06, 1.0, 2.0)"));
    if (rain.size() >= 4 && rain[3] > 0.0f) s.ssfx_rain_quality = static_cast<int>(rain[3]);
    else s.ssfx_rain_quality = 0;

    auto grass = parse_vector(get_str("ssfx_grass_interactive", "(1.0, 6.0, 2000.0, 1.0)"));
    if (grass.size() >= 2 && grass[1] > 0.0f) s.ssfx_int_grass = static_cast<int>(grass[1]);
    else s.ssfx_int_grass = 0;

    auto water = parse_vector(get_str("ssfx_water_quality", "(1.0, 2.0, 0.0)"));
    if (!water.empty()) s.ssfx_water_quality = clamp_int(static_cast<int>(water[0]), 0, 4);
    if (water.size() >= 2) s.ssfx_water_parallax = clamp_int(static_cast<int>(water[1]), 0, 3);

    auto sss = parse_vector(get_str("ssfx_sss_quality", "(12.0, 4.0, 1.0, 1.0)"));
    if (!sss.empty()) s.ssfx_sss_dir_quality = clamp_int(static_cast<int>(sss[0]), 1, 24);
    if (sss.size() >= 2) s.ssfx_sss_omni_quality = clamp_int(static_cast<int>(sss[1]), 1, 12);

    s.ssfx_ssr_quality = clamp_int(std::atoi(get_str("ssfx_ssr_quality", "0").c_str()), 0, 5);
    s.ssfx_il_quality = clamp_int(std::atoi(get_str("ssfx_il_quality", "32").c_str()), 0, 64);
    s.ssfx_ao_quality = clamp_int(std::atoi(get_str("ssfx_ao_quality", "4").c_str()), 2, 8);
    s.ssfx_pom_refine = clamp_int(std::atoi(get_str("ssfx_pom_refine", "0").c_str()), 0, 1);
    s.ssfx_terrain_pom_refine = clamp_int(std::atoi(get_str("ssfx_terrain_pom_refine", "0").c_str()), 0, 1);

    // Apply MCM overrides from axr_options.ltx if provided
    if (!axr_text.empty()) {
        auto axr = parse_ltx_text(axr_text);
        for (const auto& [k, v] : axr) {
            if (k == "ssfx_module/ao/quality_mcm")
                s.ssfx_ao_quality = clamp_int(std::atoi(v.c_str()), 2, 8);
            else if (k == "ssfx_module/il/quality_mcm")
                s.ssfx_il_quality = clamp_int(std::atoi(v.c_str()), 0, 64);
            else if (k == "ssfx_module/ssr/quality_mcm")
                s.ssfx_ssr_quality = clamp_int(std::atoi(v.c_str()), 0, 5);
            else if (k == "ssfx_module/parallax/refine_mcm")
                s.ssfx_pom_refine = (v == "1" || v == "true") ? 1 : 0;
            else if (k == "ssfx_module/terrain/pom_refine_mcm")
                s.ssfx_terrain_pom_refine = (v == "1" || v == "true") ? 1 : 0;
            else if (k == "ssfx_module/sss/quality_dir_mcm")
                s.ssfx_sss_dir_quality = clamp_int(std::atoi(v.c_str()), 1, 24);
            else if (k == "ssfx_module/sss/quality_point_mcm")
                s.ssfx_sss_omni_quality = clamp_int(std::atoi(v.c_str()), 1, 12);
            else if (k == "ssfx_module/rain/quality_mcm")
                s.ssfx_rain_quality = std::atoi(v.c_str());
            else if (k == "ssfx_module/inter_grass/max_entities_mcm")
                s.ssfx_int_grass = std::atoi(v.c_str());
        }
    }

    return s;
}

std::string compute_cache_key(const RenderSettings& s, SkinningMode skin) {
    char sh_name[256] = "";
    char buf[32];

    // 1. SMAP size (4 digits)
    std::snprintf(buf, sizeof(buf), "%04u", s.smap_size);
    std::strcat(sh_name, buf);

    // 2. Leading flags (14 chars)
    size_t len = std::strlen(sh_name);
    sh_name[len++] = '0' + char(s.fp16_filter);
    sh_name[len++] = '0' + char(s.fp16_blend);
    sh_name[len++] = '0' + char(s.hw_smap);
    sh_name[len++] = '0' + char(s.hw_smap_pcf);
    sh_name[len++] = '0' + char(s.hw_smap_fetch4);
    sh_name[len++] = '0' + char(s.sjitter);
    sh_name[len++] = '0' + char(s.use_branching);
    sh_name[len++] = '0' + char(s.use_vtf);
    sh_name[len++] = '0' + char(s.tshadows);
    sh_name[len++] = '0' + char(s.mblur);
    sh_name[len++] = '0' + char(s.sunfilter);
    sh_name[len++] = '0' + char(s.sunstatic);
    sh_name[len++] = '0' + char(s.forceskinw);
    sh_name[len++] = '0' + char(s.ssao_blur_on);

    // 3. SSAO / HDAO / HBAO (3 chars)
    if (s.ssao_hdao) {
        sh_name[len++] = '1';
        sh_name[len++] = '0';
        sh_name[len++] = '0';
    } else {
        sh_name[len++] = '0';
        sh_name[len++] = '0' + char(s.ssao_hbao);
        sh_name[len++] = '0' + char(s.ssao_half_data);
    }

    // 4. MSAA sample marker (1 char)
    sh_name[len++] = '0';

    // 5. Skinning (6 chars)
    sh_name[len++] = '0' + char(skin == SkinNone);
    sh_name[len++] = '0' + char(skin == Skin0);
    sh_name[len++] = '0' + char(skin == Skin1);
    sh_name[len++] = '0' + char(skin == Skin2);
    sh_name[len++] = '0' + char(skin == Skin3);
    sh_name[len++] = '0' + char(skin == Skin4);

    // 6. Advanced PP (9 chars)
    sh_name[len++] = '0' + char(s.advancedpp && s.soft_water);
    sh_name[len++] = '0' + char(s.advancedpp && s.soft_particles);
    sh_name[len++] = '0' + char(s.advancedpp && s.dof_enable);
    sh_name[len++] = '0' + char(s.advancedpp && s.sun_shafts_mode ? s.sun_shafts_quality : 0);
    sh_name[len++] = '0' + char(s.advancedpp && s.ssao_quality ? s.ssao_quality : 0);
    sh_name[len++] = '0' + char(s.advancedpp && s.sun_quality ? s.sun_quality : 0);
    sh_name[len++] = '0' + char(s.advancedpp && s.steep_parallax);
    sh_name[len++] = '0' + char(s.water_reflections);
    sh_name[len++] = '0' + char(s.smaa_quality);

    // 7. Feature level / SM (3 chars)
    sh_name[len++] = '0' + char(s.sm_4_1);
    sh_name[len++] = '0' + char(s.sm_5);
    sh_name[len++] = '0' + char(minmax_sm_enabled(s));
    sh_name[len] = '\0';

    // 8. SSFX values (concatenated strings)
    if (s.ssfx_rain_quality > 0) {
        std::snprintf(buf, sizeof(buf), "%d", s.ssfx_rain_quality);
        std::strcat(sh_name, buf);
    } else {
        std::strcat(sh_name, "0");
    }

    if (s.ssfx_int_grass > 0) {
        std::snprintf(buf, sizeof(buf), "%d", s.ssfx_int_grass);
        std::strcat(sh_name, buf);
    } else {
        std::strcat(sh_name, "0");
    }

    std::snprintf(buf, sizeof(buf), "%d", s.ssfx_ssr_quality);
    std::strcat(sh_name, buf);

    std::snprintf(buf, sizeof(buf), "%d", s.ssfx_water_quality);
    std::strcat(sh_name, buf);

    std::snprintf(buf, sizeof(buf), "%d", s.ssfx_water_parallax);
    std::strcat(sh_name, buf);

    std::snprintf(buf, sizeof(buf), "%d", s.ssfx_il_quality);
    std::strcat(sh_name, buf);

    std::snprintf(buf, sizeof(buf), "%d", s.ssfx_ao_quality);
    std::strcat(sh_name, buf);

    std::snprintf(buf, sizeof(buf), "%d", s.ssfx_pom_refine);
    std::strcat(sh_name, buf);

    std::snprintf(buf, sizeof(buf), "%d", s.ssfx_terrain_pom_refine);
    std::strcat(sh_name, buf);

    std::snprintf(buf, sizeof(buf), "%d", s.ssfx_sss_dir_quality);
    std::strcat(sh_name, buf);

    std::snprintf(buf, sizeof(buf), "%d", s.ssfx_sss_omni_quality);
    std::strcat(sh_name, buf);

    // 9. SSFX MODEXE (1 char)
    std::strcat(sh_name, s.ssfx_modexe ? "1" : "0");

    // 10. MSAA block (6 chars)
    if (s.dx10_msaa) {
        std::strcat(sh_name, "1");
        std::snprintf(buf, sizeof(buf), "%d", s.msaa_samples);
        std::strcat(sh_name, buf);
        std::snprintf(buf, sizeof(buf), "%d", s.msaa_opt);
        std::strcat(sh_name, buf);
        if (s.msaa_alphatest == 1) std::strcat(sh_name, "100");
        else if (s.msaa_alphatest == 2) std::strcat(sh_name, "010");
        else if (s.msaa_alphatest == 3) std::strcat(sh_name, "001");
        else std::strcat(sh_name, "000");
    } else {
        std::strcat(sh_name, "000000");
    }

    // 11. SHADER_BUS version
    std::snprintf(buf, sizeof(buf), "%d", s.shader_bus_version);
    std::strcat(sh_name, buf);

    // Runtime vendor macros change DXBC, even when every saved setting is equal.
    std::strcat(sh_name, s.vendor_id == 0x1002 ? "1" : s.vendor_id == 0x10de ? "2" : "0");

    // USE_DX11, always on. Matches the key character in r4.cpp.
    std::strcat(sh_name, "1");

    return sh_name;
}

std::vector<ShaderMacro> build_defines(const RenderSettings& s, SkinningMode skin) {
    std::vector<ShaderMacro> defs;
    auto add = [&](const char* name, const std::string& val = "1") {
        defs.push_back({name, val});
    };

    if (s.vendor_id == 0x1002) add("INT_RENDER_AMD");
    if (s.vendor_id == 0x10de) add("INT_RENDER_NVIDIA");

    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04u", s.smap_size);
    add("SMAP_size", buf);

    if (s.fp16_filter) add("FP16_FILTER");
    if (s.fp16_blend) add("FP16_BLEND");
    if (s.hw_smap) add("USE_HWSMAP");
    if (s.hw_smap_pcf) add("USE_HWSMAP_PCF");
    if (s.hw_smap_fetch4) add("USE_FETCH4");
    if (s.sjitter) add("USE_SJITTER");
    if (s.use_branching) add("USE_BRANCHING");
    if (s.use_vtf) add("USE_VTF");
    if (s.tshadows) add("USE_TSHADOWS");
    if (s.mblur) add("USE_MBLUR");
    if (s.sunfilter) add("USE_SUNFILTER");
    if (s.sunstatic) add("USE_R2_STATIC_SUN");
    if (s.forceskinw) add("SKIN_COLOR");
    if (s.ssao_blur_on) add("USE_SSAO_BLUR");

    if (s.ssao_hdao) {
        add("HDAO");
    } else if (s.ssao_hbao) {
        add("SSAO_OPT_DATA", s.ssao_half_data ? "2" : "1");
        if (s.hbao_vectorized) add("VECTORIZED_CODE");
        add("USE_HBAO");
    }

    if (s.dx10_msaa) add("ISAMPLE", "0");

    if (skin == SkinNone) add("SKIN_NONE");
    else if (skin == Skin0) add("SKIN_0");
    else if (skin == Skin1) add("SKIN_1");
    else if (skin == Skin2) add("SKIN_2");
    else if (skin == Skin3) add("SKIN_3");
    else if (skin == Skin4) add("SKIN_4");

    if (s.advancedpp && s.soft_water) add("USE_SOFT_WATER");
    if (s.advancedpp && s.soft_particles) add("USE_SOFT_PARTICLES");
    if (s.advancedpp && s.dof_enable) add("USE_DOF");

    if (s.advancedpp && s.sun_shafts_mode && s.sun_shafts_quality) {
        std::snprintf(buf, sizeof(buf), "%d", s.sun_shafts_quality);
        add("SUN_SHAFTS_QUALITY", buf);
    }
    if (s.advancedpp && s.ssao_quality) {
        std::snprintf(buf, sizeof(buf), "%d", s.ssao_quality);
        add("SSAO_QUALITY", buf);
    }
    if (s.advancedpp && s.sun_quality) {
        std::snprintf(buf, sizeof(buf), "%d", s.sun_quality);
        add("SUN_QUALITY", buf);
    }
    if (s.advancedpp && s.steep_parallax) add("ALLOW_STEEPPARALLAX");
    if (s.water_reflections) add("USE_REFLECTIONS");
    if (s.smaa_quality) {
        std::snprintf(buf, sizeof(buf), "%d", s.smaa_quality);
        add("SMAA_QUALITY", buf);
    }

    if (s.sm_4_1) add("SM_4_1");
    if (s.sm_5) add("SM_5");
    if (minmax_sm_enabled(s)) add("USE_MINMAX_SM");

    if (s.ssfx_rain_quality > 0) {
        std::snprintf(buf, sizeof(buf), "%d", s.ssfx_rain_quality);
        add("SSFX_RAIN_QUALITY", buf);
    }
    if (s.ssfx_int_grass > 0) {
        std::snprintf(buf, sizeof(buf), "%d", s.ssfx_int_grass);
        add("SSFX_INT_GRASS", buf);
    }

    std::snprintf(buf, sizeof(buf), "%d", s.ssfx_ssr_quality);
    add("SSFX_SSR_QUALITY", buf);

    std::snprintf(buf, sizeof(buf), "%d", s.ssfx_water_quality);
    add("SSFX_WATER_QUALITY", buf);

    std::snprintf(buf, sizeof(buf), "%d", s.ssfx_water_parallax);
    add("SSFX_WATER_PARALLAX", buf);

    std::snprintf(buf, sizeof(buf), "%d", s.ssfx_il_quality);
    add("SSFX_IL_QUALITY", buf);

    std::snprintf(buf, sizeof(buf), "%d", s.ssfx_ao_quality);
    add("SSFX_AO_QUALITY", buf);

    std::snprintf(buf, sizeof(buf), "%d", s.ssfx_pom_refine);
    add("SSFX_POM_REFINE", buf);

    std::snprintf(buf, sizeof(buf), "%d", s.ssfx_terrain_pom_refine);
    add("SSFX_TERRA_POM_REFINE", buf);

    std::snprintf(buf, sizeof(buf), "%d", s.ssfx_sss_dir_quality);
    add("SSFX_SSS_DIR_QUALITY", buf);

    std::snprintf(buf, sizeof(buf), "%d", s.ssfx_sss_omni_quality);
    add("SSFX_SSS_OMNI_QUALITY", buf);

    if (s.ssfx_modexe) add("SSFX_MODEXE");

    if (s.dx10_msaa) {
        add("USE_MSAA");
        std::snprintf(buf, sizeof(buf), "%d", s.msaa_samples);
        add("MSAA_SAMPLES", buf);
        if (s.msaa_opt) add("MSAA_OPTIMIZATION");
        if (s.msaa_alphatest == 1) add("MSAA_ALPHATEST_DX10_0_ATOC");
        else if (s.msaa_alphatest == 2) add("MSAA_ALPHATEST_DX10_1_ATOC");
        else if (s.msaa_alphatest == 3) add("MSAA_ALPHATEST_DX10_1");
    }

    std::snprintf(buf, sizeof(buf), "%d", s.shader_bus_version);
    add("SHADER_BUS", buf);

    // SSS24 detail shaders choose the instanced vertex layout under USE_DX11 (see r4.cpp).
    add("USE_DX11", "1");

    return defs;
}

} // namespace xr_shader_defines
