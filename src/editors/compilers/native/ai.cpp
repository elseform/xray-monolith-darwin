#include "../xrAI/StdAfx.h"
#include "../xrAI/compiler.h"
#include "../xrAI/game_graph_builder.h"
#include "../../../xrServerEntities/xrServer_Objects_ALife.h"
#include "../xrAI/factory_api.h"
#include "../xrForms/CompilersUI.h"
#include "../xrSE_Factory/native_factory.h"
#include <stdexcept>
void xrCompiler(LPCSTR, bool, bool, LPCSTR);
SEFactory_Create* create_entity = compiler_create_entity;
SEFactory_Destroy* destroy_entity = compiler_destroy_entity;
const char* compiler_name() { return "xrAI"; }
void compiler_run(const char* level, bool draft)
{
    string_path directory, file;
    FS.update_path(file, "$compiler_level$", "build.aimap");
    if (!FS.exist(file)) throw std::runtime_error("No build.aimap. Export an AI map with Level Editor Compile > Make > Make All first.");
    FS.update_path(file, "$compiler_level$", "level.spawn");
    if (!FS.exist(file)) throw std::runtime_error("No level.spawn. Export graph points with Level Editor Compile > Make > Make All first.");
    FS.update_path(file, "$compiler_level$", "build.prj");
    if (!FS.exist(file)) throw std::runtime_error("No build.prj. Export the level before running xrAI.");
    if (!draft) {
        FS.update_path(file, "$compiler_level$", "build.cform");
        if (!FS.exist(file)) throw std::runtime_error("No build.cform. Run xrLC before running xrAI.");
    }
    FS.update_path(directory, "$compiler_level$", "");
    xrCompiler(directory, draft, false, "level.ai");
    compiler_factory_initialize();
    string_path graph, cross;
    xr_sprintf(graph, "%slevel.graph", directory);
    xr_sprintf(cross, "%slevel.gct.raw", directory);
    CGameGraphBuilder builder;
    builder.build_graph(graph, cross, directory, level);
}
