# Native macOS build of the CPU pipe with ARM64 NEON vector skinning.
add_library(XRay.CPUPipe STATIC
  xrCPU_Pipe.cpp
  xrSkin2W.cpp
  xrSkin_NEON.cpp
  ttapi_darwin.cpp)
target_link_libraries(XRay.CPUPipe PUBLIC XRay.Engine)
target_compile_options(XRay.CPUPipe PRIVATE -UXRAY_NO_DEVICE_MATH -fdelayed-template-parsing -ferror-limit=0)
