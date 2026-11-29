# X-Ray Darwin Native Editor Suite
message(STATUS "X-Ray Darwin Native Editors enabled")

add_compile_definitions(XR_EDITOR_NEW _EDITOR)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/XRayEditorBundle.cmake")

add_subdirectory("xrEUI")
add_subdirectory("xrEProps")
add_subdirectory("xrECore")
add_subdirectory("launcher")
add_subdirectory("ParticleEditor")
add_subdirectory("LevelEditor")
add_subdirectory("compilers")
# Register editor application targets above this line.
xray_finish_editor_apps()
