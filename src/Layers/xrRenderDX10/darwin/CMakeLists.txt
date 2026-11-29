# Direct3D compatibility shared by the Darwin renderer, editors and compilers.
include("${CMAKE_CURRENT_LIST_DIR}/vkd3d.cmake")

# Route the renderer and compilers to the Direct3D headers supplied by DXMT.
set(XRAY_D3D_COMPAT_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
configure_file(shim/d3d9.h.in shim/d3d9.h @ONLY)
configure_file(shim/d3dx9.h.in shim/d3dx9.h @ONLY)
