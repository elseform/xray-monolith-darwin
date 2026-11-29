set(sources compiler.cpp compiler_load.cpp compiler_save.cpp compiler_cover.cpp
    cl_collector.cpp level_graph.cpp level_graph_vertex.cpp
    game_graph_builder.cpp xrCrossTable.cpp verify_level_graph.cpp)
add_library(xrAI_build STATIC EXCLUDE_FROM_ALL ${sources})
xray_compiler_target(xrAI_build)
target_link_libraries(xrAI_build PRIVATE LuaJIT luabind)
target_include_directories(xrAI_build BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_precompile_headers(xrAI_build PRIVATE StdAfx.h)
target_compile_definitions(xrAI_build PRIVATE XRGAME_EXPORTS AI_COMPILER
    CLevelGraph=CompilerLevelGraph CGameGraph=CompilerGameGraph
    CGameLevelCrossTable=CompilerGameLevelCrossTable CGameGraphBuilder=CompilerGameGraphBuilder LEVEL_GRAPH_NAME=COMPILER_LEVEL_GRAPH_NAME)


add_executable(xrAI EXCLUDE_FROM_ALL ../native/main.cpp ../native/ai.cpp ../../launcher/SetupModel.cpp)
xray_compiler_target(xrAI)
target_link_libraries(xrAI PRIVATE xrAI_build CompilerRuntime xrDXT xrSE_Factory)
xray_register_editor_target(xrAI "compiler" "xrAI" "com.elseform.xray.xrAI")
target_compile_definitions(xrAI PRIVATE XRGAME_EXPORTS AI_COMPILER CLevelGraph=CompilerLevelGraph CGameGraph=CompilerGameGraph CGameLevelCrossTable=CompilerGameLevelCrossTable CGameGraphBuilder=CompilerGameGraphBuilder LEVEL_GRAPH_NAME=COMPILER_LEVEL_GRAPH_NAME)
target_link_libraries(xrAI PRIVATE LuaJIT luabind)

target_include_directories(xrAI BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_compile_definitions(xrAI PRIVATE COMPILER_GAME_FACTORY)
