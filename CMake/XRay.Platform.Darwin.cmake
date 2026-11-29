# XRay.Platform.Darwin.cmake
include_guard()

message(STATUS "        Platform: Darwin (macOS Apple Silicon)")

set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Target Apple Silicon" FORCE)
set(CMAKE_OSX_DEPLOYMENT_TARGET "26.0" CACHE STRING "Minimum macOS version" FORCE)

add_compile_definitions(
    MAC_OS_X_VERSION_MIN_REQUIRED=260000
    __APPLE__
    _DARWIN_C_SOURCE
)

link_libraries("-framework Foundation" "-framework CoreFoundation" "-framework AppKit")
