# Mod installation and profile editing belong to the launcher. The game and
# editors get the runtime overlay through XRay.Core.
# Use macOS's libarchive, with public API headers absent from recent SDKs.
execute_process(COMMAND xcrun --show-sdk-path OUTPUT_VARIABLE MOD_ARCHIVE_SDK
                OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
find_library(MOD_ARCHIVE_SYSTEM NAMES archive PATHS "${MOD_ARCHIVE_SDK}/usr/lib" NO_DEFAULT_PATH REQUIRED)
find_library(MOD_XML_SYSTEM NAMES xml2 PATHS "${MOD_ARCHIVE_SDK}/usr/lib" NO_DEFAULT_PATH REQUIRED)
add_library(XRay.ModManagement STATIC EXCLUDE_FROM_ALL
  mo2_profile_document.cpp mod_install.cpp mod_update.cpp xr_launcher_lzo.cpp xr_launcher_lzhuf.cpp)
target_include_directories(XRay.ModManagement PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
  PRIVATE "${CMAKE_SOURCE_DIR}/src/3rd party/libarchive" "${MOD_ARCHIVE_SDK}/usr/include/libxml2")
target_link_libraries(XRay.ModManagement PUBLIC "${MOD_ARCHIVE_SYSTEM}" "${MOD_XML_SYSTEM}")
