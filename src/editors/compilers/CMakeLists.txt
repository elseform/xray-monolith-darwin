# iX-Ray r1.3.6 offline compilers. No network/distributed worker targets.
get_target_property(editor_includes xrECore INCLUDE_DIRECTORIES)
function(xray_compiler_target target)
    target_include_directories(${target} BEFORE PRIVATE
        ${CMAKE_CURRENT_FUNCTION_LIST_DIR}
        ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/xrForms
        ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/NvMender2003
        ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/ETools
        ${editor_includes}
        ${CMAKE_SOURCE_DIR}/src/xrGame
        ${CMAKE_SOURCE_DIR}/src/xrServerEntities)
    target_compile_definitions(${target} PRIVATE ECORE_API= XR_EPROPS_API=)
    target_compile_options(${target} PRIVATE -UXRAY_NO_DEVICE_MATH -U_EDITOR
        -fdelayed-template-parsing -ferror-limit=20
        -include${CMAKE_SOURCE_DIR}/src/xrPlatform_Darwin.h
        -include${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/darwin/shim/r4_sal.h
        -include${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/darwin/shim/r4_win32_compat.h)
    target_link_libraries(${target} PUBLIC XRay.Core XRay.Collision)
endfunction()
add_subdirectory(xrDXT)
add_subdirectory(xrSE_Factory)
add_library(CompilerRuntime STATIC EXCLUDE_FROM_ALL
    native/log.cpp native/config.cpp xrForms/xrThread.cpp)
xray_compiler_target(CompilerRuntime)
# oneTBB releases global controls after its dynamic allocator handles. Keep the
# matching allocator loaded through normal process teardown.
find_package(TBB 2023.2.0 EXACT CONFIG REQUIRED PATHS "${XRAY_TBB_PREFIX}/lib/cmake/TBB" NO_DEFAULT_PATH)
target_link_libraries(CompilerRuntime PUBLIC TBB::tbbmalloc)
add_subdirectory(xrLC_Light)
add_subdirectory(xrLC)
add_subdirectory(xrAI)
