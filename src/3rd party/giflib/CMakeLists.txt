# Native macOS build of giflib. The Windows build uses giflib.vcxproj.
add_library(giflib STATIC
  dgif_lib.c
  egif_lib.c
  gif_err.c
  gif_font.c
  gif_hash.c
  gifalloc.c
  openbsd-reallocarray.c)
target_include_directories(giflib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
