# Native macOS build of xrGame. The source lists come from the XRay.Game*.cmake
# module files; their LINKS entries are not used here.
file(GLOB XRAY_GAME_CMAKE_FILES "${CMAKE_CURRENT_SOURCE_DIR}/CMake/XRay.Game*.cmake")
list(FILTER XRAY_GAME_CMAKE_FILES EXCLUDE REGEX "Darwin\\.cmake$")

set(XRAY_GAME_SOURCES)
foreach(file IN LISTS XRAY_GAME_CMAKE_FILES)
  file(STRINGS "${file}" lines)
  foreach(line IN LISTS lines)
    string(STRIP "${line}" line)
    if(line MATCHES "^[^#].*\\.(cpp|c)$" AND NOT line MATCHES " ")
      list(APPEND XRAY_GAME_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/${line}")
    endif()
  endforeach()
endforeach()
list(REMOVE_DUPLICATES XRAY_GAME_SOURCES)
# xrPhysics (linked into the same executable) already builds PHNetState.cpp; the Windows
# build has it in both DLLs.
list(FILTER XRAY_GAME_SOURCES EXCLUDE REGEX "/PHNetState\\.cpp$")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${XRAY_GAME_CMAKE_FILES})

# Sources the Visual Studio project compiles but the CMake module lists omit
# (found by comparing xrGame.vcxproj against the module files; sources the
# project marks ExcludedFromBuild, such as DynamicHeightMap and ai_rat_fsm, stay out; UIDebugFonts is DEBUG-only because CGameFont::m_font_name exists only then).
list(APPEND XRAY_GAME_SOURCES
  "${CMAKE_CURRENT_SOURCE_DIR}/CarDrone.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/CarNew.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/UI3dStatic.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/ik/Dof7control.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/ik/math3d.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/ik/mathTrig.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/ik/aint.cxx"
  "${CMAKE_CURRENT_SOURCE_DIR}/ik/eqn.cxx"
  "${CMAKE_CURRENT_SOURCE_DIR}/ik/eulersolver.cxx"
  "${CMAKE_CURRENT_SOURCE_DIR}/ik/jtlimits.cxx"
  "${CMAKE_CURRENT_SOURCE_DIR}/ik/limb.cxx"
  # Part of the xrParticles project on Windows; it needs engine and game headers, so on
  # Darwin it builds with the game (through a wrapper) rather than in the standalone particle library.
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/ParticlesAsyncManager_game.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/excluded_sources_darwin.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/luaprofile_game_darwin.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/capture_context_game_darwin.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/WeaponStatMgunBarrel.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/WeaponStatMgunMisc.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/map_manager_script.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/player_hud_legs.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/searchlight_script.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/searchlight_struct.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/shader_bus_script.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/game_graph_builder.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/script_monster_enemy_info_script.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/script_monster_home_info_script.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/spawn_overlays.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/spawn_packs.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/spawn_templates.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/state_arguments_functions.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/ui/UITabControl_scroll.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/ui/UITabScrollArrows.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/xr_dsa_signer.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/xr_dsa_verifyer.cpp")
list(REMOVE_DUPLICATES XRAY_GAME_SOURCES)

# Sources the native build leaves out because they need Windows-only facilities:
# the registry, Win32 events and thread affinity (configs_dumper), DirectDraw and CxImage
# (screenshot_manager), and the mailslot link to the Lua debugger IDE (script_debugger).
# darwin/excluded_sources_darwin.cpp supplies inactive stand-ins for the last three.
# The rest of the multiplayer, GameSpy and capture-the-artefact sources build as on Windows.
set(XRAY_GAME_DARWIN_EXCLUDES
  RegistryFuncs
  configs_dumper screenshot_manager
  script_debugger)
list(JOIN XRAY_GAME_DARWIN_EXCLUDES "|" XRAY_GAME_DARWIN_EXCLUDE_REGEX)
list(FILTER XRAY_GAME_SOURCES EXCLUDE REGEX "/(${XRAY_GAME_DARWIN_EXCLUDE_REGEX})\\.cpp$")

add_library(XRay.Game STATIC ${XRAY_GAME_SOURCES})
target_compile_definitions(XRay.Game PRIVATE
  GP_EMAIL_LEN=128 GP_NICK_LEN=32 GP_UNIQUENICK_LEN=32 GP_PASSWORD_LEN=32 XRGAME_EXPORTS)
target_include_directories(XRay.Game PRIVATE
  "${CMAKE_SOURCE_DIR}/src/xrNetServer/darwin"
  "${CMAKE_CURRENT_SOURCE_DIR}"
  "${CMAKE_SOURCE_DIR}/src/xrServerEntities"
  "${CMAKE_SOURCE_DIR}/src/xrNetServer"
  "${CMAKE_SOURCE_DIR}/src/xrCPU_Pipe"
  # Some sources include "../../script_game_object.h", which MSVC resolves
  # through a two-level-deep include directory.
  "${CMAKE_CURRENT_SOURCE_DIR}/ai/monsters")
target_link_libraries(XRay.Game PUBLIC XRay.Engine XRay.NetServer)

# The AI/graph templates rely on MSVC's lenient template name lookup (members of
# dependent bases found unqualified, bodies bound at instantiation).
target_compile_options(XRay.Game PRIVATE -fdelayed-template-parsing -ferror-limit=0 -w)

# Device-dependent math (hud_to_world, world_to_hud, ...) is part of the engine/game builds.
target_compile_options(XRay.Game PRIVATE -UXRAY_NO_DEVICE_MATH)
