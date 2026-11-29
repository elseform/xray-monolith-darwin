add_library(xrSE_Factory STATIC EXCLUDE_FROM_ALL native_factory.cpp)
target_link_libraries(xrSE_Factory PUBLIC xrECore XRay.Game)
target_compile_options(xrSE_Factory PRIVATE -UXRAY_NO_DEVICE_MATH
    -fdelayed-template-parsing -include${CMAKE_SOURCE_DIR}/src/xrPlatform_Darwin.h)

target_compile_definitions(xrSE_Factory PRIVATE XRGAME_EXPORTS)
