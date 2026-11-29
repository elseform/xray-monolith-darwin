set(XRCORE_STATIC On CACHE BOOL "Build XRay.Core as a static library")

if(XRCORE_STATIC)
  set(XRCORE_TYPE STATIC)
else()
  set(XRCORE_TYPE SHARED)
endif()

add_module(XRay.Core
  TYPE ${XRCORE_TYPE}

  INCLUDES
  ${CMAKE_CURRENT_SOURCE_DIR}
  "${CMAKE_SOURCE_DIR}/src/3rd party"

  DEFINES
  PURE_ALLOC
  PORTABLE_BUGSLAYERUTIL

  LINKS
  XRay.Includes

  PRECOMPILES
  #xrCore.h

  SOURCES
  xrCore.cpp
  xrCore.h

  FTimer.cpp
  FTimer.h

  ShaderSourceCRC.cpp
  ShaderSourceCRC.h
  
  ChooseTypes.H
  client_id.h


  resource.h
  xrCore.rc
)


target_compile_definitions(XRay.Core
  PRIVATE
  _STLP_DESIGNATED_DLL=1
  _STLP_USE_DECLSPEC=1
  XRCORE_EXPORTS
  MODULE_NAME="xrCore.dll"
)

target_compile_definitions(XRay.Core.Defines
  INTERFACE
  _STLP_USE_DECLSPEC=1
  xr_pure_interface=__interface
)

if(XRCORE_STATIC)
  target_compile_definitions(XRay.Core.Defines
    INTERFACE
    XRCORE_STATIC
    [[XRCORE_API=]]
  )
else()
  target_compile_definitions(XRay.Core
    PRIVATE
    XRCORE_API=__declspec\(dllexport\)
  )
  target_compile_definitions(XRay.Core.Defines
    INTERFACE
    XRCORE_API=__declspec\(dllimport\)
  )
endif()

set_source_files_properties(
  lzo_compressor.cpp
  rt_lzo1x_1.cpp
  rt_lzo1x_9x.cpp
  rt_lzo1x_d1.cpp
  rt_lzo1x_d2.cpp
  rt_lzo1x_d3.cpp
  rt_lzo_init.cpp
  xrCore.cpp
  blackbox/TLHELPProcessInfo.cpp
  Xr_ini.cpp
  PROPERTIES
  SKIP_UNITY_BUILD_INCLUSION true
)

include(XRay.Core.Compression.LZ)
include(XRay.Core.Compression.LZO)
include(XRay.Core.Compression.PPMD)
include(XRay.Core.Compression.RT)
#include(XRay.Core.Crypto)
include(XRay.Core.Debug)
include(XRay.Core.FS)
include(XRay.Core.IntrusivePointer)
include(XRay.Core.Math)
include(XRay.Core.Memory.Manager)
include(XRay.Core.Memory.Monitor)
include(XRay.Core.Memory.Shared)
include(XRay.Core.OS)
include(XRay.Core.Profiling)
include(XRay.Core.Threading)

if(APPLE)
  set(XRAY_TBB_PREFIX "" CACHE PATH "Pinned macOS 26 oneTBB installation")
  if(NOT XRAY_TBB_PREFIX)
    message(FATAL_ERROR "Build oneTBB with src/xrCore/darwin/build_tbb.sh and set XRAY_TBB_PREFIX, or use build-darwin.py")
  endif()
  # Override stale Homebrew discovery in existing build directories. Headers and
  # dylib must come from the same pinned, deployment-compatible installation.
  set(TBB_DIR "${XRAY_TBB_PREFIX}/lib/cmake/TBB" CACHE PATH "Pinned oneTBB CMake package" FORCE)
  find_package(TBB 2023.2.0 EXACT CONFIG REQUIRED PATHS "${TBB_DIR}" NO_DEFAULT_PATH)
  target_sources(XRay.Core PRIVATE DateTime.cpp xrParams.cpp
    darwin/mod_overlay.cpp darwin/mod_runtime.cpp darwin/mo2_import.cpp)
  target_link_libraries(XRay.Core PUBLIC TBB::tbb)
  target_link_libraries(XRay.Core.Includes INTERFACE TBB::tbb)
  # Same GPL version 2 sources upstream compiles into xrCore. They belong in
  # this archive: the Compression.LZO static library is not on the app link line.
  target_sources(XRay.Core PRIVATE
    rt_lzo_init.cpp
    rt_lzo1x_1.cpp
    rt_lzo1x_9x.cpp
    rt_lzo1x_d1.cpp
    rt_lzo1x_d2.cpp
    rt_lzo1x_d3.cpp
  )
endif()
