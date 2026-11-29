set(
  USE_CCACHE On
  CACHE BOOL
  "Use CCache to accelerate partial rebuilds."
)

if(USE_CCACHE)
  set(CCACHE_NAMESPACE anomaly)
  set(CCACHE_SLOPPINESS pch_defines,time_macros,include_file_ctime,include_file_mtime)

  find_program(CCACHE_PROGRAM ccache)
  if(CCACHE_PROGRAM)
    message(STATUS "       CCache: ${CCACHE_PROGRAM}")
    set(CCACHE_ENGINE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
    set(CCACHE_LAUNCHER
      "${CCACHE_PROGRAM}"
      "namespace=${CCACHE_NAMESPACE}"
      "sloppiness=${CCACHE_SLOPPINESS}"
      "base_dir=${CCACHE_ENGINE_ROOT}"
      "hash_dir=false"
    )
    set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_LAUNCHER}")
    set(CMAKE_C_COMPILER_LAUNCHER "${CCACHE_LAUNCHER}")
    set(CMAKE_OBJC_COMPILER_LAUNCHER "${CCACHE_LAUNCHER}")
    set(CMAKE_OBJCXX_COMPILER_LAUNCHER "${CCACHE_LAUNCHER}")
    add_compile_options(
      "$<$<COMPILE_LANGUAGE:C,CXX,OBJCXX>:-fdebug-prefix-map=${CCACHE_ENGINE_ROOT}=.>"
    )
  else()
    message(STATUS "       CCache: Not Found")
  endif()
else()
  message(STATUS "       CCache: Off")
endif()
