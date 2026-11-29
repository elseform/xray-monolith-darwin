# Native macOS build of Dear ImGui (core, draw, tables, widgets, demo, and the
# engine's imgui_custom). The DX9/DX10/DX11 backends belong to the renderer and
# are not built here. The Windows build uses imgui.vcxproj.
add_library(imgui STATIC
  imgui.cpp
  imgui_custom.cpp
  imgui_demo.cpp
  imgui_draw.cpp
  imgui_tables.cpp
  imgui_widgets.cpp)
target_include_directories(imgui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
