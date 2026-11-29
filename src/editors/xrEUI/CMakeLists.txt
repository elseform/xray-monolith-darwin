# xrEUI - Dear ImGui UI and Widget Layer for X-Ray Editors
add_library(xrEUI STATIC
    EditorWnd.cpp
    EditorWnd.h
    IconsFontAwesome6.h
    ImGui.HyperLink.cpp
    ImGuizmo.cpp
    ImGuizmo.h
    ImNodeEditor/imnodes.cpp
    ImNodeEditor/imnodes.h
    ImNodeEditor/imnodes_internal.h
    Imgui_pie.cpp
    Imgui_pie.h
    Windows/Help.cpp
    Windows/Help.h
    XrUIManager.cpp
    XrUIManager.h
    font/fa.h
    imgui_EditorEx.h
    imgui_IconMenuItem.cpp
    imgui_IconMenuItem.h
    imgui_user.cpp
    imgui_user.h
    spectrum.cpp
    spectrum.h
    stdafx.h
    xrUITheme.cpp
    xrUITheme.h
)

set_target_properties(xrEUI PROPERTIES
    OUTPUT_NAME "XRay.Editor.UI"
    FOLDER "Editors/Core"
)

target_include_directories(xrEUI PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/font"
    "${CMAKE_CURRENT_SOURCE_DIR}/ImNodeEditor"
    "${CMAKE_CURRENT_SOURCE_DIR}/../Public"
    "${CMAKE_SOURCE_DIR}/src/3rd party"
    "${CMAKE_SOURCE_DIR}/src/3rd party/imgui"
    "${CMAKE_SOURCE_DIR}/sdk/include"
)

target_compile_definitions(xrEUI PUBLIC
    XR_EDITOR_NEW
)

target_link_libraries(xrEUI PUBLIC
    XRay.Core
    XRay.Engine
    imgui
)
