# Native macOS build of luabind against LuaJIT 2.1. The Windows build uses
# luabind.vcxproj / Externals/luabind.
cmake_policy(SET CMP0167 NEW)
find_package(Boost REQUIRED)

add_library(luabind STATIC
  luabind/src/class.cpp
  luabind/src/class_info.cpp
  luabind/src/class_registry.cpp
  luabind/src/class_rep.cpp
  luabind/src/create_class.cpp
  luabind/src/error.cpp
  luabind/src/fault_guard.cpp
  luabind/src/find_best_match.cpp
  luabind/src/function.cpp
  luabind/src/implicit_cast.cpp
  luabind/src/link_compatibility.cpp
  luabind/src/object.cpp
  luabind/src/object_rep.cpp
  luabind/src/open.cpp
  luabind/src/pcall.cpp
  luabind/src/ref.cpp
  luabind/src/scope.cpp
  luabind/src/stack_content_by_name.cpp
  luabind/src/weak_ref.cpp
  luabind/src/wrapper_base.cpp)
# The engine runs luabind without C++ exceptions on every platform (xrPlatform.h).
target_compile_definitions(luabind PRIVATE LUABIND_BUILDING PUBLIC LUABIND_NO_EXCEPTIONS)
target_include_directories(luabind
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/.." "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/sdk/include"
  PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/luabind/src")
target_link_libraries(luabind PUBLIC LuaJIT Boost::headers)
