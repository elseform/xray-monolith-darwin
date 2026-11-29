# Native X-Ray archive writer shipped with this repository.
# Refresh cached defaults from before the move, preserving custom paths.
if(XRAY_PACKER STREQUAL "${PROJECT_SOURCE_DIR}/packer/native/tools/pack-gamedata.py")
  unset(XRAY_PACKER CACHE)
endif()
if(XRAY_PACKER_LTX STREQUAL "${PROJECT_SOURCE_DIR}/packer/build_patch.ltx")
  unset(XRAY_PACKER_LTX CACHE)
endif()

set(
  XRAY_PACKER "${CMAKE_CURRENT_SOURCE_DIR}/native/tools/pack-gamedata.py"
  CACHE FILEPATH
  "Path to the native X-Ray archive packer"
)

set(
  XRAY_PACKER_LTX ${CMAKE_CURRENT_SOURCE_DIR}/build_patch.ltx
  CACHE FILEPATH
  "Packer settings: archive header, excluded extensions and folders"
)
