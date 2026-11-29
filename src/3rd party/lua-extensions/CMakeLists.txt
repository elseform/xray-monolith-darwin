# Native macOS build of the Lua extension libraries the scripts open
# (lfs, marshal, luasocket, the LuaPanda debugger hook, additional string/bit/math
# libs). Mirrors lua_extensions.vcxproj; luasocket uses its POSIX backend
# (usocket.c) instead of wsocket.c.
add_library(lua_extensions STATIC
  base.cpp
  lfs.c
  lmarshal.c
  luapanda.cpp
  script_additional_libs.cpp
  luasocket/auxiliar.c
  luasocket/buffer.c
  luasocket/compat.c
  luasocket/except.c
  luasocket/inet.c
  luasocket/io.c
  luasocket/luasocket.c
  luasocket/mime.c
  luasocket/options.c
  luasocket/select.c
  luasocket/tcp.c
  luasocket/timeout.c
  luasocket/udp.c
  luasocket/usocket.c)
target_include_directories(lua_extensions PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(lua_extensions PUBLIC LuaJIT XRay.Core)
# LuaJIT 2.1 spells the registration struct luaL_Reg; the 2.0 sources use luaL_reg.
target_compile_definitions(lua_extensions PRIVATE luaL_reg=luaL_Reg)
target_compile_options(lua_extensions PRIVATE -w -ferror-limit=0)
