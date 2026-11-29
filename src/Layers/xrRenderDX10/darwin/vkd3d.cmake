# libvkd3d-shader (HLSL to DXBC) built natively from an upstream vkd3d checkout, as the
# runtime D3DCompile provider: cmake -DXRAY_VKD3D_ROOT=<checkout of gitlab.winehq.org/wine/vkd3d>.
# Needs Homebrew bison 3.x and flex (the system
# bison is 2.3) and an explicitly selected Wine widl tool (an x86_64 binary; it runs
# under Rosetta) to turn the vkd3d_*.idl files into headers. The SPIR-V and DXIL
# backends are stubbed: only DXBC output is used.
if(NOT XRAY_VKD3D_ROOT)
  return()
endif()

find_program(XRAY_BISON NAMES bison HINTS /opt/homebrew/opt/bison/bin NO_DEFAULT_PATH)
if(NOT XRAY_BISON)
  find_program(XRAY_BISON NAMES bison)
endif()
find_program(XRAY_FLEX NAMES flex HINTS /opt/homebrew/opt/flex/bin)
find_program(XRAY_WIDL NAMES widl DOC "IDL compiler used to generate vkd3d headers")
if(NOT XRAY_BISON OR NOT XRAY_FLEX OR NOT EXISTS "${XRAY_WIDL}")
  message(FATAL_ERROR "XRAY_VKD3D_ROOT is set but bison, flex or widl is missing. Set XRAY_WIDL explicitly.")
  return()
endif()

# The compiler is only trusted from the `dev`, `rc` or `release` branches
# (pow() expansion, vectorizer cast fix, target-specific register reservations).
# Refuse another branch or a dirty tree unless XRAY_VKD3D_ALLOW_ANY_BRANCH is set
# (compiler work from a feature branch), and always print the commit so the build
# log records what was compiled.
find_program(XRAY_GIT git)
if(XRAY_GIT)
  execute_process(COMMAND "${XRAY_GIT}" -C "${XRAY_VKD3D_ROOT}" rev-parse --abbrev-ref HEAD
    OUTPUT_VARIABLE V3D_BRANCH OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  execute_process(COMMAND "${XRAY_GIT}" -C "${XRAY_VKD3D_ROOT}" rev-parse --short=8 HEAD
    OUTPUT_VARIABLE V3D_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  execute_process(COMMAND "${XRAY_GIT}" -C "${XRAY_VKD3D_ROOT}" status --porcelain --untracked-files=no
    OUTPUT_VARIABLE V3D_DIRTY OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  message(STATUS "vkd3d: branch ${V3D_BRANCH} commit ${V3D_COMMIT}")
  if(NOT XRAY_VKD3D_ALLOW_ANY_BRANCH)
    if(NOT V3D_BRANCH STREQUAL "dev" AND NOT V3D_BRANCH STREQUAL "rc" AND NOT V3D_BRANCH STREQUAL "release" AND NOT V3D_BRANCH STREQUAL "rc-samrevert")
      message(FATAL_ERROR "XRAY_VKD3D_ROOT is on branch '${V3D_BRANCH}', expected 'dev', 'rc', 'rc-samrevert' or 'release' (vanilla vkd3d gives NaN for pow(x, 2)). Check out one of those branches or pass -DXRAY_VKD3D_ALLOW_ANY_BRANCH=ON.")
    endif()
    if(V3D_DIRTY)
      message(FATAL_ERROR "XRAY_VKD3D_ROOT has uncommitted changes to tracked files; commit them or pass -DXRAY_VKD3D_ALLOW_ANY_BRANCH=ON.")
    endif()
  endif()
else()
  message(WARNING "git not found; the vkd3d branch and commit are not checked or recorded")
endif()

set(V3D "${XRAY_VKD3D_ROOT}")
set(V3D_GEN "${CMAKE_CURRENT_BINARY_DIR}/vkd3d-gen")
file(MAKE_DIRECTORY "${V3D_GEN}/include" "${V3D_GEN}/shader")

# Interface headers (vkd3d_d3dcommon.h and friends) from the IDL files.
set(V3D_IDL d3d10shader d3d10_1shader d3d11shader d3d12 d3d12sdklayers d3d12shader d3dcommon
  d3dx9shader dxgi dxgi1_2 dxgi1_3 dxgi1_4 dxgibase dxgiformat dxgitype)
set(V3D_IDL_HEADERS)
foreach(name IN LISTS V3D_IDL)
  add_custom_command(OUTPUT "${V3D_GEN}/include/vkd3d_${name}.h"
    COMMAND "${XRAY_WIDL}" -I "${V3D}/include" -h -o "${V3D_GEN}/include/vkd3d_${name}.h" "${V3D}/include/vkd3d_${name}.idl"
    DEPENDS "${V3D}/include/vkd3d_${name}.idl" VERBATIM)
  list(APPEND V3D_IDL_HEADERS "${V3D_GEN}/include/vkd3d_${name}.h")
endforeach()

# Scanner and parser sources.
foreach(name hlsl preproc)
  add_custom_command(OUTPUT "${V3D_GEN}/shader/${name}.yy.c"
    COMMAND "${XRAY_FLEX}" -o "${V3D_GEN}/shader/${name}.yy.c" "${V3D}/libs/vkd3d-shader/${name}.l"
    DEPENDS "${V3D}/libs/vkd3d-shader/${name}.l" VERBATIM)
  add_custom_command(OUTPUT "${V3D_GEN}/shader/${name}.tab.c" "${V3D_GEN}/shader/${name}.tab.h"
    COMMAND "${XRAY_BISON}" -d -o "${V3D_GEN}/shader/${name}.tab.c" "${V3D}/libs/vkd3d-shader/${name}.y"
    DEPENDS "${V3D}/libs/vkd3d-shader/${name}.y" VERBATIM)
endforeach()

# What configure.ac would detect on macOS arm64 with Apple clang.
file(WRITE "${V3D_GEN}/config.h.in" "#define PACKAGE_VERSION \"2.1\"
#define PACKAGE_NAME \"vkd3d\"
#define PACKAGE_STRING \"vkd3d 2.1\"
#define HAVE_PTHREAD_H 1
#define HAVE_SYNC_ADD_AND_FETCH 1
#define HAVE_SYNC_BOOL_COMPARE_AND_SWAP 1
#define HAVE_BUILTIN_ADD_OVERFLOW 1
#define HAVE_BUILTIN_CLZ 1
#define HAVE_BUILTIN_CTZ 1
#define HAVE_BUILTIN_POPCOUNT 1
#define HAVE_XLOCALE_H 1
#define HAVE_STRTOF_L 1
#define HAVE_PTHREAD_THREADID_NP 1
")
# configure_file rewrites only on content change, so reconfiguring keeps vkd3d up to date.
configure_file("${V3D_GEN}/config.h.in" "${V3D_GEN}/config.h" COPYONLY)
# Refresh source provenance at build time, including commits made after configure.
# The helper preserves the header timestamp when the revision is unchanged.
add_custom_target(XRay.Vkd3dVersion
  COMMAND "${CMAKE_COMMAND}" "-DVKD3D_SOURCE_DIR=${V3D}"
    "-DVKD3D_VERSION_HEADER=${V3D_GEN}/vkd3d_version.h"
    -P "${CMAKE_CURRENT_LIST_DIR}/vkd3d-version.cmake"
  BYPRODUCTS "${V3D_GEN}/vkd3d_version.h"
  VERBATIM)
file(WRITE "${V3D_GEN}/backend_stubs.c.in" "#include \"vkd3d_shader_private.h\"
int spirv_compile(struct vsir_program *program, uint64_t config_flags, const struct vkd3d_shader_compile_info *compile_info, struct vkd3d_shader_code *out, struct vkd3d_shader_message_context *message_context) { return VKD3D_ERROR_NOT_IMPLEMENTED; }
int dxil_parse(const struct vkd3d_shader_compile_info *compile_info, uint64_t config_flags, struct vkd3d_shader_message_context *message_context, struct vsir_program *program) { return VKD3D_ERROR_NOT_IMPLEMENTED; }
")
configure_file("${V3D_GEN}/backend_stubs.c.in" "${V3D_GEN}/backend_stubs.c" COPYONLY)

add_library(XRay.Vkd3dShader STATIC
  "${V3D}/libs/vkd3d-common/blob.c" "${V3D}/libs/vkd3d-common/debug.c" "${V3D}/libs/vkd3d-common/error.c"
  "${V3D}/libs/vkd3d-common/memory.c" "${V3D}/libs/vkd3d-common/string.c"
  "${V3D}/libs/vkd3d-shader/checksum.c" "${V3D}/libs/vkd3d-shader/d3d_asm.c" "${V3D}/libs/vkd3d-shader/d3dbc.c"
  "${V3D}/libs/vkd3d-shader/dxbc.c" "${V3D}/libs/vkd3d-shader/fx.c" "${V3D}/libs/vkd3d-shader/glsl.c"
  "${V3D}/libs/vkd3d-shader/hlsl.c" "${V3D}/libs/vkd3d-shader/hlsl_codegen.c" "${V3D}/libs/vkd3d-shader/hlsl_constant_ops.c"
  "${V3D}/libs/vkd3d-shader/ir.c" "${V3D}/libs/vkd3d-shader/msl.c" "${V3D}/libs/vkd3d-shader/tpf.c"
  "${V3D}/libs/vkd3d-shader/vkd3d_shader_main.c"
  "${V3D_GEN}/shader/hlsl.yy.c" "${V3D_GEN}/shader/hlsl.tab.c" "${V3D_GEN}/shader/preproc.yy.c" "${V3D_GEN}/shader/preproc.tab.c"
  "${V3D_GEN}/backend_stubs.c" ${V3D_IDL_HEADERS})
add_dependencies(XRay.Vkd3dShader XRay.Vkd3dVersion)
set_target_properties(XRay.Vkd3dShader PROPERTIES C_STANDARD 11 POSITION_INDEPENDENT_CODE ON)
target_compile_definitions(XRay.Vkd3dShader PRIVATE LIBVKD3D_SHADER_SOURCE VKD3D_DEBUG_ENV=VKD3D_SHADER_DEBUG HAVE_CONFIG_H)
target_compile_options(XRay.Vkd3dShader PRIVATE -w)
target_include_directories(XRay.Vkd3dShader PRIVATE
  "${V3D_GEN}" "${V3D_GEN}/include" "${V3D_GEN}/shader" "${V3D}/include" "${V3D}/include/private"
  "${V3D}/libs/vkd3d-shader")
# Generated headers must exist before any consumer compiles.
target_include_directories(XRay.Vkd3dShader INTERFACE "${V3D}/include")
