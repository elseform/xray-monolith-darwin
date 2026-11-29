# Regression binaries are not part of Anomaly.DXMT. Build the named target, then
# ctest -R <name>. XRay.DdsLoader, XRay.TextureExport and XRay.DxbcReflection are
# production libraries used by the renderer; they stay on the default build.

set_source_files_properties("${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/xr_startup_progress.mm"
  PROPERTIES COMPILE_OPTIONS "-fobjc-arc")

add_executable(XRay.StartupProgressSmoke EXCLUDE_FROM_ALL startup_progress_smoke.mm
  "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/xr_startup_progress.mm")
target_compile_options(XRay.StartupProgressSmoke PRIVATE -fobjc-arc)
target_link_libraries(XRay.StartupProgressSmoke PRIVATE "-framework Cocoa" "-framework QuartzCore")
add_test(NAME startup-progress COMMAND XRay.StartupProgressSmoke)
set_tests_properties(startup-progress PROPERTIES TIMEOUT 15)

# Portable DDS parsing and D3D11 resource creation. No GPU library is required
# for CPU tests; device methods are dispatched through the supplied COM object.
add_library(XRay.DdsLoader STATIC
  "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/darwin/dds_loader.cpp"
  "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/darwin/dds_cube_mips.cpp"
  "${CMAKE_SOURCE_DIR}/src/3rd party/bc7/bc7enc.c")
target_include_directories(XRay.DdsLoader PUBLIC
  "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/darwin"
  "${XRAY_DXMT_ROOT}/include/native/directx"
  "${XRAY_DXMT_ROOT}/include/native/windows")
target_compile_options(XRay.DdsLoader PUBLIC -fms-extensions)
# Screenshot and thumbnail helpers behind the D3DX11 replacements: CPU resize, BC1 and DDS encoding,
# JPEG/PNG/BMP through ImageIO.
add_library(XRay.TextureExport STATIC
  "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/darwin/texture_export.cpp"
  "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/darwin/image_encode.cpp")
target_include_directories(XRay.TextureExport PUBLIC
  "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/darwin"
  "${XRAY_DXMT_ROOT}/include/native/directx"
  "${XRAY_DXMT_ROOT}/include/native/windows")
target_compile_options(XRay.TextureExport PUBLIC -fms-extensions)
target_link_libraries(XRay.TextureExport PUBLIC "-framework ImageIO" "-framework CoreGraphics" "-framework CoreFoundation")
add_executable(XRay.DdsLoaderSmoke EXCLUDE_FROM_ALL dds_loader_smoke.cpp)
target_link_libraries(XRay.DdsLoaderSmoke PRIVATE XRay.DdsLoader XRay.TextureExport)
add_test(NAME ddsloader COMMAND XRay.DdsLoaderSmoke)
find_package(Python3 COMPONENTS Interpreter REQUIRED)

# Portable DXBC reflection, independent of every engine library and GPU.
# Suspend inherited application frameworks only while creating these targets.
get_directory_property(_wp5f_saved_libraries LINK_LIBRARIES)
set_property(DIRECTORY PROPERTY LINK_LIBRARIES "")
add_library(XRay.DxbcReflection STATIC
  "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/darwin/dxbc_reflection.cpp")
set_target_properties(XRay.DxbcReflection PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_include_directories(XRay.DxbcReflection PUBLIC
  "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/darwin"
  "${XRAY_DXMT_ROOT}/include/native/directx"
  "${XRAY_DXMT_ROOT}/include/native/windows")
target_compile_options(XRay.DxbcReflection PUBLIC -fms-extensions)
add_executable(XRay.DxbcReflectionSmoke EXCLUDE_FROM_ALL dxbc_reflection_smoke.cpp)
set_target_properties(XRay.DxbcReflectionSmoke PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_link_libraries(XRay.DxbcReflectionSmoke PRIVATE XRay.DxbcReflection)
add_test(NAME dxbc-reflection COMMAND XRay.DxbcReflectionSmoke)
set_property(DIRECTORY PROPERTY LINK_LIBRARIES "${_wp5f_saved_libraries}")
unset(_wp5f_saved_libraries)

# Header-only MSC interpolant linking. No DXC, MSC, or GPU.
add_executable(XRay.MscShaderLinkSmoke EXCLUDE_FROM_ALL msc_shader_link_smoke.cpp)
set_target_properties(XRay.MscShaderLinkSmoke PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)
target_include_directories(XRay.MscShaderLinkSmoke PRIVATE
  "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderPC_R4/darwin")
set_property(TARGET XRay.MscShaderLinkSmoke PROPERTY LINK_LIBRARIES "")
add_test(NAME msc-shader-link COMMAND XRay.MscShaderLinkSmoke)

# Full-stack link harness. Not part of the default build; build it with
# `ninja -C build XRay.FullLinkHarness`. -all_load pulls every archive member so
# no unresolved symbol hides behind dead stripping.
add_executable(XRay.FullLinkHarness EXCLUDE_FROM_ALL link_harness.cpp)
target_link_libraries(XRay.FullLinkHarness PRIVATE XRay.Game XRay.Engine XRay.NetServer XRay.CPUPipe lua_extensions XRay.Render.R4)
target_link_options(XRay.FullLinkHarness PRIVATE -Wl,-all_load)
if(NOT TARGET XRay.Vkd3dShader)
  # Named harness: this is the only target allowed to link the D3DCompile stub.
  target_sources(XRay.FullLinkHarness PRIVATE "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/darwin/d3dcompiler_stub.cpp")
  set_source_files_properties("${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/darwin/d3dcompiler_stub.cpp" PROPERTIES
    INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/src;${XRAY_DXMT_ROOT}/include/native/directx;${XRAY_DXMT_ROOT}/include/native/windows"
    COMPILE_OPTIONS "-fms-extensions")
endif()
# D3D11CreateDevice and CreateDXGIFactory2 come from DXMT; link its native dylibs when a build is given.
if(XRAY_DXMT_NATIVE_BUILD_DIR)
  target_link_libraries(XRay.FullLinkHarness PRIVATE
    "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/d3d11/d3d11.dylib"
    "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/dxgi/dxgi.dylib"
    "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/nativemetal/winemetal.dylib")
  set_target_properties(XRay.FullLinkHarness PROPERTIES BUILD_RPATH
    "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/d3d11;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/dxgi;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/nativemetal;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/airconv")
endif()

# Interactive key dump for confirming the table on real keyboards.
# Not built by default: ninja -C build XRay.KeyDump, then run
# build/src/native_tests/XRay.KeyDump from a terminal and press keys.
add_executable(XRay.KeyDump EXCLUDE_FROM_ALL key_dump.mm
  "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/xr_key_map_darwin.cpp")
target_link_libraries(XRay.KeyDump PRIVATE "-framework Cocoa")

# AppKit window + CAMetalLayer clear, logs callbacks and input.
# Not built by default: ninja -C build XRay.WindowDump, then run
# build/src/native_tests/XRay.WindowDump [--auto] from a terminal.
add_executable(XRay.WindowDump EXCLUDE_FROM_ALL window_dump.mm
  "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/xr_startup_progress.mm"
  "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/xr_window_platform_darwin.mm"
  "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/xr_function_keys.mm"
  "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/xr_key_map_darwin.cpp")
set_source_files_properties(window_dump.mm "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/xr_window_platform_darwin.mm" PROPERTIES
  COMPILE_OPTIONS "-fobjc-arc")
target_include_directories(XRay.WindowDump PRIVATE
  "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin" "${XRAY_DXMT_ROOT}/src/winemetal")
target_link_libraries(XRay.WindowDump PRIVATE "-framework Cocoa" "-framework Metal" "-framework QuartzCore" "-framework IOKit" "-framework GameController" "-framework Carbon" "-framework ApplicationServices")

# AppKit window + native DXMT (D3D11, DXGI) clearing and presenting.
# Needs a native DXMT build: cmake -DXRAY_DXMT_NATIVE_BUILD_DIR=<meson build dir>. Not
# built by default: ninja -C build XRay.DxmtGate.
if(XRAY_DXMT_NATIVE_BUILD_DIR)
  # The D3D half sees only DXMT's Windows headers (the engine shim defines the same types).
  add_library(XRay.DxmtGateD3D STATIC EXCLUDE_FROM_ALL dxmt_gate_d3d.cpp)
  target_compile_options(XRay.DxmtGateD3D PRIVATE -fms-extensions)
  target_include_directories(XRay.DxmtGateD3D SYSTEM PRIVATE
    "${XRAY_DXMT_ROOT}/include/native/directx" "${XRAY_DXMT_ROOT}/include/native/windows")
  add_executable(XRay.DxmtGate EXCLUDE_FROM_ALL dxmt_gate_main.mm
    "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/xr_startup_progress.mm"
    "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/xr_window_platform_darwin.mm"
    "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/xr_function_keys.mm"
    "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/xr_key_map_darwin.cpp")
  set_source_files_properties(dxmt_gate_main.mm "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/xr_window_platform_darwin.mm" PROPERTIES
    COMPILE_OPTIONS "-fobjc-arc")
  target_include_directories(XRay.DxmtGate PRIVATE
    "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin" "${XRAY_DXMT_ROOT}/src/winemetal")
  target_link_libraries(XRay.DxmtGate PRIVATE XRay.DxmtGateD3D
    "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/d3d11/d3d11.dylib"
    "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/dxgi/dxgi.dylib"
    "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/nativemetal/winemetal.dylib"
    "-framework Cocoa" "-framework Metal" "-framework QuartzCore" "-framework IOKit" "-framework GameController" "-framework Carbon" "-framework ApplicationServices")
  add_executable(XRay.StartupHandoffSmoke EXCLUDE_FROM_ALL startup_handoff_smoke.mm
    "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/xr_window_platform_darwin.mm"
    "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/xr_function_keys.mm"
    "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/xr_startup_progress.mm"
    "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/xr_key_map_darwin.cpp")
  target_compile_options(XRay.StartupHandoffSmoke PRIVATE -fobjc-arc)
  target_include_directories(XRay.StartupHandoffSmoke PRIVATE
    "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin" "${XRAY_DXMT_ROOT}/src/winemetal")
  target_link_libraries(XRay.StartupHandoffSmoke PRIVATE
    "-framework Cocoa" "-framework Metal" "-framework QuartzCore" "-framework IOKit" "-framework GameController" "-framework Carbon" "-framework ApplicationServices")
  add_test(NAME startup-handoff COMMAND XRay.StartupHandoffSmoke)
  set_tests_properties(startup-handoff PROPERTIES TIMEOUT 45)
  add_test(NAME startup-worker-pump COMMAND XRay.StartupHandoffSmoke --worker-pump-only)
  set_tests_properties(startup-worker-pump PROPERTIES TIMEOUT 10)

  target_link_libraries(XRay.StartupHandoffSmoke PRIVATE XRay.DxmtGateD3D
    "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/d3d11/d3d11.dylib"
    "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/dxgi/dxgi.dylib"
    "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/nativemetal/winemetal.dylib")
  set_target_properties(XRay.StartupHandoffSmoke PROPERTIES BUILD_RPATH
    "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/d3d11;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/dxgi;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/nativemetal;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/airconv")
  set_target_properties(XRay.DxmtGate PROPERTIES BUILD_RPATH
    "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/d3d11;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/dxgi;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/nativemetal;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/airconv")
  # DDS loader -> DXMT -> Metal storage readback and texel fetch. Needs a GPU;
  # build XRay.DdsGpuSample explicitly.
  if(TARGET XRay.Vkd3dShader)
    add_executable(XRay.TemporalCompositionSmoke EXCLUDE_FROM_ALL temporal_composition_smoke.cpp)
    target_compile_options(XRay.TemporalCompositionSmoke PRIVATE -fms-extensions)
    target_compile_definitions(XRay.TemporalCompositionSmoke PRIVATE
      TEMPORAL_SHADER_DIR="${CMAKE_SOURCE_DIR}/gamedata/shaders/r3")
    target_include_directories(XRay.TemporalCompositionSmoke PRIVATE
      "${XRAY_DXMT_ROOT}/include/native/directx" "${XRAY_DXMT_ROOT}/include/native/windows"
      "${XRAY_VKD3D_ROOT}/include")
    target_link_libraries(XRay.TemporalCompositionSmoke PRIVATE XRay.Vkd3dShader
      "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/d3d11/d3d11.dylib"
      "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/dxgi/dxgi.dylib"
      "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/nativemetal/winemetal.dylib")
    set_target_properties(XRay.TemporalCompositionSmoke PROPERTIES BUILD_RPATH
      "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/d3d11;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/dxgi;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/nativemetal;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/airconv")
    add_executable(XRay.TemporalGpuSample EXCLUDE_FROM_ALL temporal_dxmt_sample.cpp)
    target_compile_options(XRay.TemporalGpuSample PRIVATE -fms-extensions)
    target_include_directories(XRay.TemporalGpuSample PRIVATE
      "${XRAY_DXMT_ROOT}/include/native/directx" "${XRAY_DXMT_ROOT}/include/native/windows")
    target_link_libraries(XRay.TemporalGpuSample PRIVATE
      "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/d3d11/d3d11.dylib"
      "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/dxgi/dxgi.dylib"
      "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/nativemetal/winemetal.dylib")
    set_target_properties(XRay.TemporalGpuSample PROPERTIES BUILD_RPATH
      "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/d3d11;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/dxgi;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/nativemetal;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/airconv")
    add_executable(XRay.FrameInterpolationGpuSample EXCLUDE_FROM_ALL frame_interpolation_dxmt_sample.cpp)
    target_compile_options(XRay.FrameInterpolationGpuSample PRIVATE -fms-extensions)
    target_include_directories(XRay.FrameInterpolationGpuSample PRIVATE
      "${XRAY_DXMT_ROOT}/include/native/directx" "${XRAY_DXMT_ROOT}/include/native/windows")
    target_link_libraries(XRay.FrameInterpolationGpuSample PRIVATE
      "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/d3d11/d3d11.dylib"
      "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/dxgi/dxgi.dylib"
      "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/nativemetal/winemetal.dylib")
    set_target_properties(XRay.FrameInterpolationGpuSample PROPERTIES BUILD_RPATH
      "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/d3d11;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/dxgi;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/nativemetal")
    add_executable(XRay.DdsGpuSample EXCLUDE_FROM_ALL dds_gpu_sample.cpp)
    target_compile_options(XRay.DdsGpuSample PRIVATE -fms-extensions)
    target_include_directories(XRay.DdsGpuSample PRIVATE "${XRAY_VKD3D_ROOT}/include")
    target_link_libraries(XRay.DdsGpuSample PRIVATE XRay.DdsLoader XRay.Vkd3dShader
      "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/d3d11/d3d11.dylib"
      "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/dxgi/dxgi.dylib"
      "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/nativemetal/winemetal.dylib")
    set_target_properties(XRay.DdsGpuSample PROPERTIES BUILD_RPATH
      "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/d3d11;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/dxgi;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/nativemetal;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/airconv")
  endif()
endif()

if(TARGET XRay.Vkd3dShader)
  add_executable(XRay.ShaderBusShaderSmoke EXCLUDE_FROM_ALL shader_bus_shader_smoke.cpp)
  target_link_libraries(XRay.ShaderBusShaderSmoke PRIVATE XRay.DxbcReflection XRay.Vkd3dShader)
  target_include_directories(XRay.ShaderBusShaderSmoke PRIVATE "${XRAY_VKD3D_ROOT}/include")
  add_test(NAME shader-bus-shader COMMAND XRay.ShaderBusShaderSmoke
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/shader_bus_contract.ps")
  add_test(NAME shader-bus-vertex-shader COMMAND XRay.ShaderBusShaderSmoke
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/shader_bus_contract.vs")
endif()

# Pure declaration/allocation validation; no GPU or game process.
add_executable(XRay.TemporalFramePlanSmoke EXCLUDE_FROM_ALL temporal_frame_plan_smoke.cpp
  "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderPC_R4/darwin/temporal_frame_plan.cpp")
set_property(TARGET XRay.TemporalFramePlanSmoke PROPERTY LINK_LIBRARIES "")
add_test(NAME temporal-frame-plan COMMAND XRay.TemporalFramePlanSmoke)

add_executable(XRay.SceneResolutionSmoke EXCLUDE_FROM_ALL scene_resolution_smoke.cpp)
target_include_directories(XRay.SceneResolutionSmoke PRIVATE
  $<TARGET_PROPERTY:XRay.Render.R4,INCLUDE_DIRECTORIES>
  $<TARGET_PROPERTY:XRay.Engine,INCLUDE_DIRECTORIES>)
# Pure parsing and arithmetic: do not inherit the application runtime or TBB
# shutdown hooks in a process that never initializes the engine.
set_property(TARGET XRay.SceneResolutionSmoke PROPERTY LINK_LIBRARIES "")
add_test(NAME scene-resolution COMMAND XRay.SceneResolutionSmoke)

add_executable(XRay.ModOverlaySmoke EXCLUDE_FROM_ALL mod_overlay_smoke.cpp
  "${CMAKE_SOURCE_DIR}/src/xrCore/darwin/mod_overlay.cpp"
  "${CMAKE_SOURCE_DIR}/src/xrCore/darwin/mo2_import.cpp")
add_test(NAME mo2-profile COMMAND XRay.ModOverlaySmoke)

add_executable(XRay.MO2ImportSmoke EXCLUDE_FROM_ALL mo2_import_smoke.cpp
  "${CMAKE_SOURCE_DIR}/src/xrCore/darwin/mo2_import.cpp"
  "${CMAKE_SOURCE_DIR}/src/xrCore/darwin/mod_overlay.cpp")
add_test(NAME mo2-import COMMAND XRay.MO2ImportSmoke)
# launcher_mods_contract.py stays a manual AppKit pass. It rebuilds the launcher
# from source, so it is not part of the ordinary test run.
add_test(NAME settings-persistence-contract COMMAND "${Python3_EXECUTABLE}"
  "${CMAKE_CURRENT_SOURCE_DIR}/settings_persistence_contract.py")
set_tests_properties(settings-persistence-contract PROPERTIES TIMEOUT 60)

add_executable(XRay.ModVfsSmoke EXCLUDE_FROM_ALL mod_vfs_smoke.cpp)
target_compile_definitions(XRay.ModVfsSmoke PRIVATE XRCORE_STATIC)
target_include_directories(XRay.ModVfsSmoke PRIVATE "${CMAKE_SOURCE_DIR}/src/3rd party/luajit-2.1/src")
target_link_libraries(XRay.ModVfsSmoke PRIVATE XRay.Core LuaJIT lua_extensions)
add_test(NAME mo2-vfs COMMAND XRay.ModVfsSmoke)
set_tests_properties(mo2-vfs PROPERTIES TIMEOUT 60)

add_executable(XRay.ModManagementSmoke EXCLUDE_FROM_ALL mod_management_smoke.cpp
  "${CMAKE_SOURCE_DIR}/src/xrCore/darwin/mo2_import.cpp"
  "${CMAKE_SOURCE_DIR}/src/xrCore/darwin/mod_overlay.cpp"
  mod_management_lzo.cpp)
target_include_directories(XRay.ModManagementSmoke PRIVATE
  "${CMAKE_SOURCE_DIR}/src/xrCore" "${CMAKE_SOURCE_DIR}/src/xrCore/darwin"
  "${CMAKE_SOURCE_DIR}/src/3rd party/libarchive")
target_link_libraries(XRay.ModManagementSmoke PRIVATE XRay.ModManagement)
add_test(NAME mod-management COMMAND XRay.ModManagementSmoke)
set_tests_properties(mod-management PROPERTIES TIMEOUT 30)
add_executable(XRay.FomodInstallerSmoke EXCLUDE_FROM_ALL fomod_installer_smoke.mm
  "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/launcher/xr_mod_installer.mm"
  "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/launcher/xr_fomod_model.mm")
target_compile_options(XRay.FomodInstallerSmoke PRIVATE -fobjc-arc)
target_link_libraries(XRay.FomodInstallerSmoke PRIVATE XRay.ModManagement "-framework Cocoa")
add_test(NAME fomod-installer COMMAND XRay.FomodInstallerSmoke)
set_tests_properties(fomod-installer PROPERTIES TIMEOUT 30)

add_executable(XRay.RayBoxSmoke EXCLUDE_FROM_ALL ray_box_smoke.cpp)
target_include_directories(XRay.RayBoxSmoke PRIVATE "${CMAKE_SOURCE_DIR}/src/xrCDB" "${CMAKE_SOURCE_DIR}/src/3rd party")
target_link_libraries(XRay.RayBoxSmoke PRIVATE XRay.Core XRay.Collision)
add_test(NAME ray-box COMMAND XRay.RayBoxSmoke)

add_executable(XRay.SimdSmoke EXCLUDE_FROM_ALL simd_smoke.cpp)
target_include_directories(XRay.SimdSmoke PRIVATE "${CMAKE_SOURCE_DIR}/src/xrCDB" "${CMAKE_SOURCE_DIR}/src/3rd party")
target_link_libraries(XRay.SimdSmoke PRIVATE XRay.Core)
add_test(NAME simd-smoke COMMAND XRay.SimdSmoke)

add_executable(XRay.FunctionKeysSmoke EXCLUDE_FROM_ALL function_keys_smoke.cpp)
target_compile_options(XRay.FunctionKeysSmoke PRIVATE -UNDEBUG)
add_test(NAME function-keys COMMAND XRay.FunctionKeysSmoke)
set_tests_properties(function-keys PROPERTIES TIMEOUT 45)

add_executable(XRay.ModScanProbe EXCLUDE_FROM_ALL mod_scan_probe.cpp
  "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/launcher/xr_launcher_scan_cache.mm")
target_compile_definitions(XRay.ModScanProbe PRIVATE XRCORE_STATIC)
set_source_files_properties("${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/launcher/xr_launcher_scan_cache.mm"
  PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_link_libraries(XRay.ModScanProbe PRIVATE XRay.Core XRay.ModManagement "-framework CoreServices")

add_executable(XRay.EngineDataSmoke EXCLUDE_FROM_ALL engine_data_smoke.mm
  "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/launcher/xr_engine_data.mm"
  "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/launcher/xr_installation_service.mm"
  "${CMAKE_SOURCE_DIR}/src/xrCore/darwin/mo2_import.cpp")
target_compile_options(XRay.EngineDataSmoke PRIVATE -fobjc-arc)
target_link_libraries(XRay.EngineDataSmoke PRIVATE "-framework Cocoa")
add_test(NAME engine-data COMMAND XRay.EngineDataSmoke)
set_tests_properties(engine-data PROPERTIES TIMEOUT 45)

# Single diagnostic switch and migration of retired per-area settings.
add_executable(XRay.DarwinDebugSmoke EXCLUDE_FROM_ALL darwin_debug_smoke.cpp)
target_compile_features(XRay.DarwinDebugSmoke PRIVATE cxx_std_20)
add_test(NAME darwin-debug COMMAND XRay.DarwinDebugSmoke)
