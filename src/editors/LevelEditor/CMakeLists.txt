file(GLOB_RECURSE LEVEL_EDITOR_SOURCES CONFIGURE_DEPENDS
    "*.cpp"
    "*.h"
)

# Graph/spawn compilation is supplied with the native compiler pipeline.
list(FILTER LEVEL_EDITOR_SOURCES EXCLUDE REGEX "/AI/.*\\.cpp$")

list(FILTER LEVEL_EDITOR_SOURCES EXCLUDE REGEX "cl_raypick\\.cpp$")

# Monolith’s read-only XML parser cannot save the upstream dialog editor’s edits.
list(FILTER LEVEL_EDITOR_SOURCES EXCLUDE REGEX "/Nodes/UIDialogsView\\.cpp$")

add_executable(LevelEditor EXCLUDE_FROM_ALL ${LEVEL_EDITOR_SOURCES}
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/DetailManager.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/DetailManager_CACHE.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/DetailManager_Decompress.cpp"
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRender/DetailManager_soft.cpp"
)

target_precompile_headers(LevelEditor PRIVATE "stdafx.h")

set_target_properties(LevelEditor PROPERTIES
    FOLDER "Editors/Apps"
)

# Match the virtual interfaces in the linked game server-entity factory.
target_compile_definitions(LevelEditor PRIVATE _LEVEL_EDITOR XRGAME_EXPORTS)

# Darwin windows.h shims must beat DXMT. Same options as xrECore.
target_include_directories(LevelEditor BEFORE PRIVATE
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/darwin/shim"
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/Geometry"
    "${CMAKE_CURRENT_SOURCE_DIR}/Editor/Scene"
    "${CMAKE_CURRENT_SOURCE_DIR}/Editor/Tools"
    "${CMAKE_CURRENT_SOURCE_DIR}/Editor/Entry/StaticObject"
    "${CMAKE_SOURCE_DIR}/src/xrGame"
    "${CMAKE_SOURCE_DIR}/src/xrServerEntities"
)

target_compile_options(LevelEditor PRIVATE
    -UXRAY_NO_DEVICE_MATH
    -fdelayed-template-parsing
    -ferror-limit=0
    -include${CMAKE_SOURCE_DIR}/src/xrPlatform_Darwin.h
)

target_link_libraries(LevelEditor PRIVATE xrECore XRay.Game)

xray_add_editor_app(LevelEditor "Level Editor")
