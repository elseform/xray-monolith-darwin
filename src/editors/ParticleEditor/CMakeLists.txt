file(GLOB PARTICLE_EDITOR_SOURCES CONFIGURE_DEPENDS
    "*.cpp"
    "*.h"
)

add_executable(ParticleEditor EXCLUDE_FROM_ALL ${PARTICLE_EDITOR_SOURCES})

set_target_properties(ParticleEditor PROPERTIES
    FOLDER "Editors/Apps"
)

target_compile_definitions(ParticleEditor PRIVATE _PARTICLE_EDITOR)

# Darwin windows.h shims must beat DXMT. Same options as xrECore.
target_include_directories(ParticleEditor BEFORE PRIVATE
    "${CMAKE_SOURCE_DIR}/src/Layers/xrRenderDX10/darwin/shim"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_compile_options(ParticleEditor PRIVATE
    -UXRAY_NO_DEVICE_MATH
    -fdelayed-template-parsing
    -ferror-limit=0
    -include${CMAKE_SOURCE_DIR}/src/xrPlatform_Darwin.h
)

target_link_libraries(ParticleEditor PRIVATE xrECore XRay.Particles)

xray_add_editor_app(ParticleEditor "Particle Editor")
