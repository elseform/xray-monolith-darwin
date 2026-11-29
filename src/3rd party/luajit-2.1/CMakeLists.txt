# Native macOS ARM64 build of upstream LuaJIT v2.1 (GC64, ARM64 JIT).
# Vendored from https://github.com/LuaJIT/LuaJIT at commit
# c6ffc141a8762b41703f9287d63d93622a13dd8f (see VENDOR.md). The Windows build
# keeps using ../luajit-2.
#
# LuaJIT's makefile builds in-tree, so the sources are copied into the build
# directory and built there, keeping the source tree clean.
set(LUAJIT_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
# The build path must not contain spaces (the makefile does not quote it).
set(LUAJIT_BUILD_DIR "${CMAKE_BINARY_DIR}/luajit-2.1")
set(LUAJIT_LIB "${LUAJIT_BUILD_DIR}/src/libluajit.a")

file(GLOB_RECURSE LUAJIT_SOURCES CONFIGURE_DEPENDS
  "${LUAJIT_SRC_DIR}/src/*" "${LUAJIT_SRC_DIR}/dynasm/*" "${LUAJIT_SRC_DIR}/.relver")

list(APPEND LUAJIT_SOURCES "${CMAKE_SOURCE_DIR}/src/xr_save_path.h")

add_custom_command(
  OUTPUT "${LUAJIT_LIB}"
  COMMAND ${CMAKE_COMMAND} -E rm -rf "${LUAJIT_BUILD_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${LUAJIT_SRC_DIR}" "${LUAJIT_BUILD_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_SOURCE_DIR}/src/xr_save_path.h" "${LUAJIT_BUILD_DIR}/src/xr_save_path.h"
  COMMAND ${CMAKE_COMMAND} -E env "MACOSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}"
          make -C "${LUAJIT_BUILD_DIR}/src" -j8 BUILDMODE=static
          "CC=${CMAKE_C_COMPILER}" "HOST_CC=${CMAKE_C_COMPILER}"
          "TARGET_FLAGS=-arch arm64"
          "XCFLAGS=-DLUAJIT_ENABLE_LUA52COMPAT -DLUAJIT_SECURITY_PRNG=0"
  DEPENDS ${LUAJIT_SOURCES} "${CMAKE_CURRENT_LIST_FILE}"
  COMMENT "Building LuaJIT 2.1 (ARM64, GC64)"
  VERBATIM)

add_custom_target(XRay.LuaJIT.Build DEPENDS "${LUAJIT_LIB}")

# Headers are generated into the build copy (luajit.h).
file(MAKE_DIRECTORY "${LUAJIT_BUILD_DIR}/src")
add_library(LuaJIT STATIC IMPORTED GLOBAL)
set_target_properties(LuaJIT PROPERTIES
  IMPORTED_LOCATION "${LUAJIT_LIB}"
  INTERFACE_INCLUDE_DIRECTORIES "${LUAJIT_BUILD_DIR}/src")
add_dependencies(LuaJIT XRay.LuaJIT.Build)
