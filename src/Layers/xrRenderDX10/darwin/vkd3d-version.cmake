# Generate the native compiler's source revision without causing needless rebuilds.
execute_process(
  COMMAND git -C "${VKD3D_SOURCE_DIR}" describe --always --dirty --abbrev=8
  OUTPUT_VARIABLE revision
  OUTPUT_STRIP_TRAILING_WHITESPACE
  ERROR_QUIET
  RESULT_VARIABLE git_result)
if(NOT git_result EQUAL 0 OR revision STREQUAL "")
  set(revision "unknown")
endif()
# Git reference names can contain characters that need escaping in a C string.
string(REPLACE "\\" "\\\\" revision "${revision}")
string(REPLACE "\"" "\\\"" revision "${revision}")
set(contents "#define VKD3D_VCS_ID \" (${revision})\"\n")
set(existing "")
if(EXISTS "${VKD3D_VERSION_HEADER}")
  file(READ "${VKD3D_VERSION_HEADER}" existing)
endif()
if(NOT contents STREQUAL existing)
  file(WRITE "${VKD3D_VERSION_HEADER}" "${contents}")
endif()
