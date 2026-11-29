set(squish_dir "${CMAKE_SOURCE_DIR}/src/3rd party/NVTT/src/nvtt/squish")
file(GLOB squish_sources "${squish_dir}/*.cpp")
add_library(xrDXT STATIC EXCLUDE_FROM_ALL native_image.cpp
    API/xrImage_Resampler.cpp ${squish_sources})
xray_compiler_target(xrDXT)
target_include_directories(xrDXT PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${squish_dir})
target_compile_definitions(xrDXT PRIVATE SQUISH_USE_SSE=0 SQUISH_USE_ALTIVEC=0)
target_link_libraries(xrDXT PUBLIC XRay.DdsLoader XRay.TextureExport)

add_library(CompilerTextureParams STATIC EXCLUDE_FROM_ALL ETextureParams.cpp)
xray_compiler_target(CompilerTextureParams)
target_include_directories(CompilerTextureParams PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
