# Native macOS build of the R4 (Direct3D 11) renderer.
# Excluded from the default build: ninja -C build XRay.Render.R4
# Sources come from xrRender_R4.vcxproj (R4Sources.cmake).
include(${CMAKE_CURRENT_LIST_DIR}/R4Sources.cmake)
set(XRAY_D3D_COMPAT_DIR "${CMAKE_CURRENT_LIST_DIR}/../../xrRenderDX10/darwin")

set(XRAY_R4_ABS)
foreach(src IN LISTS XRAY_R4_SOURCES)
  list(APPEND XRAY_R4_ABS "${CMAKE_CURRENT_LIST_DIR}/../../${src}")
endforeach()
# The two xrEngine scripts are already part of XRay.Engine.
list(FILTER XRAY_R4_ABS EXCLUDE REGEX "/xrEngine/ai_script_lua_(debug|extension)\\.cpp$")

add_library(XRay.Render.R4 STATIC EXCLUDE_FROM_ALL ${XRAY_R4_ABS}
  "${XRAY_D3D_COMPAT_DIR}/d3dx_compat.cpp" "${XRAY_D3D_COMPAT_DIR}/d3dx_math_compat.cpp"
  "${XRAY_D3D_COMPAT_DIR}/d3dx11_compat.cpp" "${CMAKE_CURRENT_LIST_DIR}/nvapi_native.cpp"
  "${CMAKE_CURRENT_LIST_DIR}/msc_shader_prepare.cpp")

# DXC's non-Windows COM ABI is separate from the D3D11 shim used by R4.
add_library(XRay.MSCShaderTools STATIC EXCLUDE_FROM_ALL msc_shader.mm)
target_compile_features(XRay.MSCShaderTools PRIVATE cxx_std_20)
set_target_properties(XRay.MSCShaderTools PROPERTIES OBJCXX_STANDARD 20 OBJCXX_STANDARD_REQUIRED YES)
target_compile_options(XRay.MSCShaderTools PRIVATE -fobjc-arc -Wno-deprecated-declarations)
target_link_libraries(XRay.MSCShaderTools PUBLIC "-framework Foundation")
find_path(XRAY_DXC_INCLUDE_DIR dxc/dxcapi.h HINTS ENV XRAY_DXC_INCLUDE_DIR)
find_path(XRAY_DXIL_REFLECTION_INCLUDE_DIR d3d12shader.h HINTS ENV XRAY_DXIL_REFLECTION_INCLUDE_DIR PATH_SUFFIXES directx)
find_path(XRAY_METAL_CONVERTER_INCLUDE_DIR metal_irconverter/metal_irconverter.h HINTS ENV XRAY_METAL_CONVERTER_INCLUDE_DIR)
if(XRAY_DXC_INCLUDE_DIR AND XRAY_DXIL_REFLECTION_INCLUDE_DIR AND XRAY_METAL_CONVERTER_INCLUDE_DIR)
  get_filename_component(XRAY_DIRECTX_INCLUDE_ROOT "${XRAY_DXIL_REFLECTION_INCLUDE_DIR}" DIRECTORY)
  target_compile_definitions(XRay.MSCShaderTools PRIVATE XRAY_DARWIN_MSC_SHADER_TOOLS=1)
  target_include_directories(XRay.MSCShaderTools SYSTEM PRIVATE
    "${XRAY_DXC_INCLUDE_DIR}" "${XRAY_DXIL_REFLECTION_INCLUDE_DIR}"
    "${XRAY_DIRECTX_INCLUDE_ROOT}/wsl/stubs" "${XRAY_METAL_CONVERTER_INCLUDE_DIR}")
endif()
target_link_libraries(XRay.Render.R4 PUBLIC XRay.MSCShaderTools)
# Playable builds compile D3DCompile over libvkd3d-shader into this library.
# Without XRAY_VKD3D_ROOT the symbol stays unresolved. Anomaly.DXMT then fails in
# shader_compiler_required.cpp. Only XRay.FullLinkHarness may link the E_NOTIMPL stub.
# Anomaly.DXMT is defined before this directory, so the playable refusal lives here.
if(TARGET XRay.Vkd3dShader)
  target_sources(XRay.Render.R4 PRIVATE "${XRAY_D3D_COMPAT_DIR}/d3dcompiler_vkd3d.cpp")
  target_link_libraries(XRay.Render.R4 PUBLIC XRay.Vkd3dShader)
  target_include_directories(XRay.Render.R4 PRIVATE "${XRAY_VKD3D_ROOT}/include")
elseif(TARGET Anomaly.DXMT)
  target_sources(Anomaly.DXMT PRIVATE "${CMAKE_CURRENT_LIST_DIR}/shader_compiler_required.cpp")
endif()
target_compile_definitions(XRay.Render.R4 PRIVATE
  NDEBUG ENGINE_BUILD ENGINE_API= ECORE_API= DLL_API= LUABIND_NO_ERROR_CHECKING
  RENDER=4 R_R1=1 R_R2=2 R_R3=3 R_R4=4 STATIC_RENDERER_R4 USE_DX11 XRRENDER_R4_EXPORTS)
target_include_directories(XRay.Render.R4 BEFORE PRIVATE
  "${XRAY_D3D_COMPAT_DIR}/shim"
  "${CMAKE_BINARY_DIR}/src/Layers/xrRenderDX10/darwin/shim"
  "${CMAKE_CURRENT_LIST_DIR}/.."
  "${CMAKE_CURRENT_LIST_DIR}/../../xrRender"
  "${CMAKE_CURRENT_LIST_DIR}/../../xrRenderDX10"
  "${CMAKE_CURRENT_LIST_DIR}/../../xrAPI"
  "${CMAKE_SOURCE_DIR}/src/xrEngine"
  "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin"
  "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/shim"
  "${CMAKE_SOURCE_DIR}/src/Include"
  "${CMAKE_SOURCE_DIR}/src/3rd party"
  "${CMAKE_SOURCE_DIR}/src/3rd party/imgui"
  "${CMAKE_SOURCE_DIR}/src/xrParticles"
  "${CMAKE_SOURCE_DIR}/src/xrPhysics"
  "${CMAKE_SOURCE_DIR}/src/xrCDB"
  "${CMAKE_SOURCE_DIR}/src/xrSound"
  "${CMAKE_SOURCE_DIR}/src/xrServerEntities"
  "${CMAKE_SOURCE_DIR}/src/xrGame"
  "${CMAKE_SOURCE_DIR}/sdk/include"
  "${CMAKE_SOURCE_DIR}/sdk/include/nvapi"
  "${XRAY_DXMT_ROOT}/include/native/directx"
  "${XRAY_DXMT_ROOT}/include/native/windows"
  "${CMAKE_SOURCE_DIR}/sdk/include/dxsdk")
target_link_libraries(XRay.Render.R4 PUBLIC XRay.Engine XRay.DdsLoader XRay.TextureExport XRay.DxbcReflection)
target_include_directories(XRay.Render.R4 PRIVATE "${XRAY_D3D_COMPAT_DIR}")
# The ImGui backend includes no engine header, so it gets the Win32 type shim by force.
set_source_files_properties("${CMAKE_SOURCE_DIR}/src/3rd party/imgui/backends/imgui_impl_dx11.cpp" PROPERTIES
  COMPILE_OPTIONS "-include;${CMAKE_SOURCE_DIR}/src/xrPlatform_Darwin.h")
target_compile_options(XRay.Render.R4 PRIVATE -UXRAY_NO_DEVICE_MATH -fdelayed-template-parsing
  -ferror-limit=0 -w -include${XRAY_D3D_COMPAT_DIR}/shim/r4_sal.h
  -include${XRAY_D3D_COMPAT_DIR}/shim/r4_win32_compat.h)
