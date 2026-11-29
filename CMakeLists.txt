# Use minimum VS-supported CMake for broad IDE compatibility
cmake_minimum_required(VERSION 3.20)

message(STATUS "CMake")
message(STATUS "      Version: ${CMAKE_VERSION}")
message(STATUS "    Generator: ${CMAKE_GENERATOR}")

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/CMake)

# Configure CCache
include(XRay.CCache)

# Configure IWYU
include(XRay.IWYU)

include(Today)

include(XRay.Git)

# Define project
project(
  Anomaly
  VERSION ${TODAY_DOTS}
  DESCRIPTION "X-Ray Monolith Edition for S.T.A.L.K.E.R. Anomaly"
  LANGUAGES CXX C
)
if(NOT APPLE)
  message(FATAL_ERROR "The CMake build targets macOS only; Windows builds use src/engine-vs2022.sln")
endif()
# The native AppKit layer and the macOS test tools are Objective-C++.
enable_language(OBJCXX)

message(STATUS)
message(STATUS "S.T.A.L.K.E.R. Anomaly")
message(STATUS "      Version: ${TODAY_DOTS}")

# Glob top-level CMake directory into Build target for developer convenience
add_custom_target(Build)
file(GLOB_RECURSE SOURCES_GAMEDATA CMake/*)
target_sources(Build PRIVATE ${SOURCES_GAMEDATA})

# Hand off to our XRay entrypoint
include(XRay.CMake)

# Gamedata archive packing (explicit Gamedata target; not part of the default build)
add_subdirectory(tools/packer)
add_subdirectory(gamedata)

include(CTest)
option(XRAY_BUILD_EDITORS "Build Darwin native editor suite" OFF)

# Setup engine sources
add_subdirectory(src)
