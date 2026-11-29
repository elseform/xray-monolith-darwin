# Registers Darwin editor executables for build-editor.py.
# The launcher is the app executable. Each editor tool is a helper in the same
# bundle. Helpers link DXMT; the launcher does not. Signed output is assembled
# outside this tree, under builds/darwin/editors. Icons are not part of the bundle.

function(xray_register_editor_target target role title bundle_id)
  set_target_properties("${target}" PROPERTIES
    EXCLUDE_FROM_ALL TRUE
    XRAY_EDITOR_BUNDLE_ID "${bundle_id}"
    XRAY_EDITOR_ROLE "${role}"
    XRAY_EDITOR_TITLE "${title}")
  set_property(GLOBAL APPEND PROPERTY XRAY_EDITOR_APP_TARGETS "${target}")
endfunction()

function(xray_add_editor_launcher target)
  if(NOT TARGET "${target}")
    message(FATAL_ERROR "xray_add_editor_launcher called for unknown target '${target}'")
  endif()
  xray_register_editor_target("${target}" "launcher" "Anomaly Editors" "com.elseform.xray.${target}")
endfunction()

function(xray_add_editor_app target)
  if(NOT TARGET "${target}")
    message(FATAL_ERROR "xray_add_editor_app called for unknown target '${target}'")
  endif()
  if(NOT XRAY_DXMT_NATIVE_BUILD_DIR)
    message(FATAL_ERROR "Set XRAY_DXMT_NATIVE_BUILD_DIR before adding editor app ${target}")
  endif()

  target_link_libraries("${target}" PRIVATE
    "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/d3d11/d3d11.dylib"
    "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/dxgi/dxgi.dylib"
    "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/nativemetal/winemetal.dylib")
  set_target_properties("${target}" PROPERTIES BUILD_RPATH
    "${XRAY_DXMT_NATIVE_BUILD_DIR}/src/d3d11;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/dxgi;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/nativemetal;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/airconv;${XRAY_DXMT_NATIVE_BUILD_DIR}/src/nvapi")

  if(ARGC GREATER 1)
    set(title "${ARGV1}")
  else()
    set(title "${target}")
  endif()
  xray_register_editor_target("${target}" "helper" "${title}" "com.elseform.xray.${target}")
endfunction()

# Call once, after every editor executable has been registered.
function(xray_finish_editor_apps)
  get_property(apps GLOBAL PROPERTY XRAY_EDITOR_APP_TARGETS)
  set(lines "")
  foreach(app IN LISTS apps)
    get_target_property(bundle_id "${app}" XRAY_EDITOR_BUNDLE_ID)
    get_target_property(role "${app}" XRAY_EDITOR_ROLE)
    get_target_property(title "${app}" XRAY_EDITOR_TITLE)
    if(role STREQUAL "NOTFOUND" OR title STREQUAL "NOTFOUND" OR bundle_id STREQUAL "NOTFOUND")
      message(FATAL_ERROR "Editor target ${app} is missing its bundle description")
    endif()
    string(APPEND lines "${app}\t${bundle_id}\t$<TARGET_FILE:${app}>\t${role}\t${title}\n")
  endforeach()
  file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/editor-apps.txt" CONTENT "${lines}")
endfunction()
