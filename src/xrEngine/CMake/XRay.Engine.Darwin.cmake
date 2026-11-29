# Native macOS build of the non-render engine core.
# NDEBUG keeps stdafx.h from enabling INGAME_EDITOR, whose editor headers are not in the tree.
# Apple ld rescans static archives; let CMake deduplicate transitive engine links.
if(POLICY CMP0156)
  cmake_policy(SET CMP0156 NEW)
endif()
set(XRAY_DXMT_ROOT "" CACHE PATH "DXMT checkout supplying native Direct3D/Windows headers")
if(NOT XRAY_DXMT_ROOT)
  message(FATAL_ERROR "Set XRAY_DXMT_ROOT to the DXMT checkout (include/native/directx).")
endif()

file(GLOB XRAY_ENGINE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
# The AppKit window layer (xr_window_platform_darwin.mm) and the Win32-named wrappers over it.
list(APPEND XRAY_ENGINE_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/darwin/xr_window_platform_compat.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/xr_window_platform_darwin.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/xr_function_keys.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/xr_startup_progress.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/xr_key_map_darwin.cpp"
  # Native input (native port) and keyboard-layout text services (native port, native port).
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/xr_input_darwin.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/xr_text_darwin.cpp"
  # Replacements for Windows-only integrations (OpenAutomate, ReShade, RenderDoc).
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/xrSASH_darwin.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/integrations_darwin.cpp"
  # native port Lua profile capture.
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/xr_luaprofile.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/xr_luaprofile_darwin.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/xr_memory.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/tntQAVI_darwin.cpp")
# Excluded until the native input/renderer layer (Milestone 4) replaces them:
#   DirectInput/XInput input: Xr_input, xr_input_xinput (darwin/xr_input_darwin.cpp is the native CInput)
#   Win32 console window and OpenAutomate: Text_Console, Text_Console_WndProc, xrSASH
#     (xrSASH_darwin.cpp supplies the no-op interface)
#   Windows-only integrations: renderdoc_integration (integrations_darwin.cpp supplies
#     no-op ReShade and RenderDoc entry points), tntQAVI (VFW AVI playback; tntQAVI_darwin.cpp is the stand-in)
#   Not engine sources: stdafx
set(XRAY_ENGINE_DARWIN_EXCLUDES
  stdafx
  Xr_input xr_input_xinput
  Text_Console Text_Console_WndProc xrSASH
  renderdoc_integration tntQAVI)
list(JOIN XRAY_ENGINE_DARWIN_EXCLUDES "|" XRAY_ENGINE_DARWIN_EXCLUDE_REGEX)
list(FILTER XRAY_ENGINE_SOURCES EXCLUDE REGEX "/(${XRAY_ENGINE_DARWIN_EXCLUDE_REGEX})\\.cpp$")

# The AppKit layer is Objective-C++ compiled with ARC.
set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/darwin/xr_window_platform_darwin.mm" PROPERTIES
  COMPILE_OPTIONS "-fobjc-arc")

add_library(XRay.Engine STATIC ${XRAY_ENGINE_SOURCES})
# Theora video textures (the main-menu background) decode through libtheora (Homebrew: theora, libogg).
find_package(PkgConfig REQUIRED)
pkg_check_modules(NATIVE_THEORA REQUIRED IMPORTED_TARGET theoradec ogg)
target_link_libraries(XRay.Engine PUBLIC PkgConfig::NATIVE_THEORA)
# The engine links the DX11 renderer statically; R1 to R3 are not built (decision D3).
set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/EngineAPI.cpp" PROPERTIES COMPILE_DEFINITIONS STATIC_RENDERER_R4)
target_compile_definitions(XRay.Engine PUBLIC NDEBUG ENGINE_BUILD ENGINE_API= ECORE_API= DLL_API= LUABIND_NO_ERROR_CHECKING)
# The DirectPlay stand-in must win over sdk/include/dplay (x_ray.cpp reaches it through
# NET_AuthCheck.h); XRay.Game already lists the same directory first.
target_include_directories(XRay.Engine PUBLIC
  "${CMAKE_SOURCE_DIR}/src/xrNetServer/darwin"
  "${CMAKE_CURRENT_SOURCE_DIR}"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/shim"
  "${CMAKE_SOURCE_DIR}/src/Include"
  "${CMAKE_SOURCE_DIR}/src/3rd party"
  "${CMAKE_SOURCE_DIR}/src/3rd party/imgui"
  "${CMAKE_SOURCE_DIR}/sdk/include"
  "${CMAKE_SOURCE_DIR}/src/xrGame"
  "${CMAKE_SOURCE_DIR}/src/Layers/xrAPI"
  "${CMAKE_SOURCE_DIR}/src/Layers/xrRender"
  "${XRAY_DXMT_ROOT}/include/native/directx"
  "${XRAY_DXMT_ROOT}/src/winemetal")
target_link_libraries(XRay.Engine PUBLIC
  XRay.Core XRay.Collision XRay.XMLParser XRay.Particles XRay.Sound XRay.Physics luabind LuaJIT imgui giflib crypto
  "-framework Cocoa" "-framework Carbon" "-framework Metal" "-framework QuartzCore" "-framework IOKit"
  "-framework UniformTypeIdentifiers")

# Device-dependent math (hud_to_world, world_to_hud, ...) is part of the engine/game builds.
# Core math headers use Device inside templates before engine headers declare it.
target_compile_options(XRay.Engine PRIVATE -UXRAY_NO_DEVICE_MATH -fdelayed-template-parsing)

# The game executable. main() is kept out of libXRay.Engine so the link harness can
# link the archives with its own main. Not part of the default build: build it
# explicitly with `ninja Anomaly.DXMT`.
add_subdirectory(darwin/launcher)
set(XRAY_LAUNCHER_COMPONENTS
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_mod_session_service.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_launcher_coordinator.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_settings_store.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_runtime_configuration.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_settings_snapshot.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_installation_service.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_engine_data.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_installation_setup_controller.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_save_catalog.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_launcher_scan_cache.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_support_report.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_fomod_model.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_about_page_controller.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_debug_page_controller.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_display_page_controller.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_input_page_controller.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_installation_page_controller.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_modlist_page_controller.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_play_page_controller.mm"
)
set_source_files_properties(${XRAY_LAUNCHER_COMPONENTS} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")

add_executable(Anomaly.DXMT EXCLUDE_FROM_ALL
  ${XRAY_LAUNCHER_COMPONENTS}
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/main_darwin.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_bundle_launch.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_mod_installer.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_app_settings.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/xr_shader_cache.mm"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/xr_shader_defines.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/xr_shader_adapter.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/xr_shader_compiler.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin/xr_imgui_darwin.cpp")
set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_mod_installer.mm"
                            "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_bundle_launch.mm"
                            "${CMAKE_CURRENT_SOURCE_DIR}/darwin/xr_startup_progress.mm"
                            "${CMAKE_CURRENT_SOURCE_DIR}/darwin/launcher/xr_app_settings.mm"
                            "${CMAKE_CURRENT_SOURCE_DIR}/darwin/xr_shader_cache.mm" PROPERTIES
  COMPILE_OPTIONS "-fobjc-arc")
target_link_libraries(Anomaly.DXMT PRIVATE XRay.Game XRay.Engine XRay.NetServer XRay.CPUPipe lua_extensions XRay.Render.R4 XRay.Vkd3dShader XRay.ModManagement
  "-framework CoreServices")
# The R4 target requires the real vkd3d compiler for playable builds.
# The Direct3D 11 implementation is DXMT's native dylibs (cmake -DXRAY_DXMT_NATIVE_BUILD_DIR=<meson build>).
if(XRAY_DXMT_NATIVE_BUILD_DIR)
  target_link_libraries(Anomaly.DXMT PRIVATE
    "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/d3d11/d3d11.dylib"
    "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/dxgi/dxgi.dylib"
    "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/nativemetal/winemetal.dylib")
  set_target_properties(Anomaly.DXMT PROPERTIES BUILD_RPATH
    "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/d3d11;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/dxgi;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/nativemetal;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/airconv;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/nvapi")
endif()

add_custom_command(TARGET Anomaly.DXMT POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_SOURCE_DIR}/src/xrSound/alsoft_darwin.conf"
    "$<TARGET_FILE_DIR:Anomaly.DXMT>/alsoft_darwin.conf"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_SOURCE_DIR}/src/xrSound/alsoft_darwin.conf"
    "$<TARGET_FILE_DIR:Anomaly.DXMT>/alsoft.conf"
  COMMENT "Bundling OpenAL Soft Darwin configuration beside Anomaly.DXMT"
)

# Standalone application bundle (native port): cmake -DXRAY_DXMT_STAGE_DIR=<meson install --destdir root>
# then `ninja Anomaly.app`. Not part of the default build.
if(XRAY_DXMT_STAGE_DIR)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_custom_target(Anomaly.app
    COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/darwin/bundle/package_app.py"
      --exe "$<TARGET_FILE:Anomaly.DXMT>"
      --dxmt-stage "${XRAY_DXMT_STAGE_DIR}"
      --plist "${CMAKE_CURRENT_SOURCE_DIR}/darwin/bundle/Info.plist.in"
      --alsoft-conf "${CMAKE_SOURCE_DIR}/src/xrSound/alsoft_darwin.conf"
      --icon "${CMAKE_SOURCE_DIR}/src/Anomaly.icon"
      --out "${CMAKE_BINARY_DIR}/bundle/Anomaly.app"
      --name AnomalyDXMT
    DEPENDS Anomaly.DXMT
    COMMENT "Assembling Anomaly.app"
    VERBATIM)
endif()

# Captured raw mouse motion.
target_link_libraries(XRay.Engine PUBLIC "-framework GameController")

# Independent lifetime for temporary keyboard-mode ownership; only system dependencies.
add_executable(FunctionKeyHelper EXCLUDE_FROM_ALL darwin/xr_function_key_helper.cpp)
target_link_libraries(FunctionKeyHelper PRIVATE "-framework IOKit" "-framework CoreFoundation")
add_dependencies(Anomaly.DXMT FunctionKeyHelper)
target_link_libraries(XRay.Engine PUBLIC "-framework ApplicationServices")
