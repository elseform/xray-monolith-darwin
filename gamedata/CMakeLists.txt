# Packs gamedata/ into 00_modded_exes_gamedata.db0 with the bundled native packer.
# Build the Gamedata target explicitly; it is not part of the default build.
#   cmake -S . -B <dir>
#   cmake --build <dir> --target Gamedata
find_package(Python3 COMPONENTS Interpreter)

get_filename_component(XRAY_GAMEDATA_DIR ${CMAKE_SOURCE_DIR}/gamedata ABSOLUTE)

set(
  XRAY_GAMEDATA_BINARY_NAME 00_modded_exes_gamedata.db0
  CACHE STRING "X-Ray Gamedata DB Binary Name"
)
set(
  XRAY_GAMEDATA_BINARY_DB
  ${CMAKE_CURRENT_BINARY_DIR}/${XRAY_GAMEDATA_BINARY_NAME}
)

if(XRAY_PACKER AND Python3_Interpreter_FOUND)
  file(GLOB_RECURSE XRAY_GAMEDATA_SOURCES CONFIGURE_DEPENDS ${XRAY_GAMEDATA_DIR}/*)

  add_custom_command(
    OUTPUT ${XRAY_GAMEDATA_BINARY_DB}
    COMMAND ${Python3_EXECUTABLE} ${XRAY_PACKER}
      ${XRAY_GAMEDATA_DIR}
      --ltx ${XRAY_PACKER_LTX}
      --mode strong
      --windows-text
      --max-volume-mb 1024
      --out ${XRAY_GAMEDATA_BINARY_DB}
    DEPENDS ${XRAY_GAMEDATA_SOURCES} ${XRAY_PACKER} ${XRAY_PACKER_LTX}
    COMMENT "Packing gamedata into ${XRAY_GAMEDATA_BINARY_NAME}"
    VERBATIM
  )
  add_custom_target(Gamedata DEPENDS ${XRAY_GAMEDATA_BINARY_DB})
else()
  message(STATUS "Gamedata: set XRAY_PACKER to pack-gamedata.py to enable the Gamedata target")
  add_custom_target(Gamedata)
endif()
