# Native macOS build of xrNetServer. DirectPlay and Winsock are compiled out
# (XR_NET_NO_DIRECTPLAY, defined in stdafx.h); single player uses the in-process
# direct-connect path.
add_library(XRay.NetServer STATIC
  ip_filter.cpp
  NET_AuthCheck.cpp
  NET_Client.cpp
  NET_Common.cpp
  NET_Compressor.cpp
  NET_Log.cpp
  NET_Server.cpp)
target_include_directories(XRay.NetServer PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}"
  "${CMAKE_CURRENT_SOURCE_DIR}/darwin"
  PRIVATE
  "${CMAKE_SOURCE_DIR}/src/xrEngine/darwin/shim"
  "${CMAKE_SOURCE_DIR}/src/Include"
  "${CMAKE_SOURCE_DIR}/src/3rd party"
  "${CMAKE_SOURCE_DIR}/src/3rd party/DXERR"
  "${CMAKE_SOURCE_DIR}/sdk/include"
  "${XRAY_DXMT_ROOT}/include/native/directx")
target_link_libraries(XRay.NetServer PUBLIC XRay.Core)
target_compile_options(XRay.NetServer PRIVATE -fdelayed-template-parsing)
