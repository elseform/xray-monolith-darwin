#include "../xrLC/StdAfx.h"
#include "../xrLC/Build.h"
#include "../xrLC_Light/xrLC_GlobalData.h"
#include "../xrForms/CompilersUI.h"
#include <stdexcept>

CBuild* pBuild = nullptr;
u32 version = 0;
const char* compiler_name() { return "xrLC"; }
void compiler_run(const char* level, bool draft)
{
    string_path project, directory;
    FS.update_path(project, "$compiler_level$", "build.prj");
    IReader* reader = FS.r_open(project);
    if (!reader) throw std::runtime_error("No build.prj. Use Level Editor Compile > Make > Make All first.");
    b_params params{};
    if (reader->find_chunk(EB_Version) != sizeof(version) ||
        (version = reader->r_u32()) != XRCL_CURRENT_VERSION ||
        reader->find_chunk(EB_Parameters) != sizeof(params)) {
        FS.r_close(reader);
        throw std::runtime_error("Unsupported or truncated build.prj");
    }
    reader->r(&params, sizeof(params));
    if (draft) params.m_quality = ebqDraft;
    create_global_data();
    lc_global_data()->b_nosun_set(false);
    lc_global_data()->SetSkipInvalid(false);
    lc_global_data()->SetSkipTesselate(false);
    lc_global_data()->SetLmapRGBA(false);
    lc_global_data()->SetSkipSubdivide(false);
    lc_global_data()->SetSkipTHM(false);
    lc_global_data()->SetIsIntelUse(false);
    lc_global_data()->SetSkipWeld(false);
    lc_global_data()->SetLmapsSize(gCompilerMode.LC_sizeLmaps);
    lc_global_data()->SetLevelName(level);
    g_build_options.b_radiosity = false;
    g_build_options.b_noise = true;
    g_using_smooth_groups = true;
    try {
        pBuild = new CBuild();
        pBuild->Load(params, *reader);
        FS.r_close(reader);
        lc_global_data()->SetOverrideSettings(false);
        FS.update_path(directory, "$compiler_level$", "");
        pBuild->Run(directory);
        xr_delete(pBuild);
    } catch (...) {
        if (reader) FS.r_close(reader);
        if (pBuild) xr_delete(pBuild); else destroy_global_data();
        throw;
    }
}
