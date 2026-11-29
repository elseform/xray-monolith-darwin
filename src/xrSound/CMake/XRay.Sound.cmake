set(EDITOR_BUILD Off)

add_module(XRay.Sound
  TYPE STATIC
  
  INCLUDES
  ${CMAKE_CURRENT_SOURCE_DIR}

  DEFINES
  # mmsystem.h
  MMNOSOUND
  MMNOMIDI
  MMNOAUX
  MMNOMIXER
  MMNOJOY

  # mmreg.h
  NOMMIDS
  NONEWRIFFF
  NOJPEGDIB
  NONEWIC
  NOBITMAP

  XRSOUND_EXPORTS

  LINKS
  XRay.Core.Defines
  XRay.Core.Includes
  XRay.Collision.Includes

  PRECOMPILES
  #[["xrCore.h"]]
  #[["xrCDB.h"]]

  #[["mmsystem.h"]]
  #[["mmreg.h"]]

  #[["vorbis/codec.h"]]
  #[["vorbis/vorbisfile.h"]]

  #sound.h
  #resource.h

  SOURCES
  OpenALDeviceList.cpp
  sound.cpp

  cl_intersect.h
  OpenALDeviceList.h
  Sound.h
  SoundRender.h

  NotificationClient.h

)

if(EDITOR_BUILD)
  target_precompile_headers(XRay.Sound
    PRIVATE
    ETools.h
  )
endif()


include(XRay.Sound.Cache)
include(XRay.Sound.Core)
include(XRay.Sound.Emitter)
include(XRay.Sound.Environment)
include(XRay.Sound.Source)
include(XRay.Sound.Target)

if(APPLE)
  find_package(PkgConfig REQUIRED)
  # OpenAL Soft provides EFX; the system framework does not provide this API.
  # build.sh passes a pinned OpenAL Soft built for the app's macOS deployment target;
  # Homebrew's bottle targets the host OS and would raise the bundled dylib's minos.
  if(XRAY_OPENAL_SOFT_PREFIX)
    list(PREPEND CMAKE_PREFIX_PATH "${XRAY_OPENAL_SOFT_PREFIX}")
    set(ENV{PKG_CONFIG_PATH} "${XRAY_OPENAL_SOFT_PREFIX}/lib/pkgconfig:$ENV{PKG_CONFIG_PATH}")
    # Drop results cached from a previously selected prefix.
    get_cmake_property(_native_openal_vars CACHE_VARIABLES)
    foreach(_var ${_native_openal_vars})
      if(_var MATCHES "^(pkgcfg_lib_)?NATIVE_OPENAL_")
        unset(${_var} CACHE)
      endif()
    endforeach()
  else()
    execute_process(COMMAND brew --prefix openal-soft
      OUTPUT_VARIABLE OPENAL_SOFT_PREFIX OUTPUT_STRIP_TRAILING_WHITESPACE
      RESULT_VARIABLE OPENAL_SOFT_RESULT)
    if(OPENAL_SOFT_RESULT EQUAL 0)
      list(PREPEND CMAKE_PREFIX_PATH "${OPENAL_SOFT_PREFIX}")
    endif()
  endif()
  pkg_check_modules(NATIVE_OPENAL REQUIRED IMPORTED_TARGET openal)
  pkg_check_modules(NATIVE_VORBIS REQUIRED IMPORTED_TARGET vorbisfile)
  target_link_libraries(XRay.Sound PUBLIC PkgConfig::NATIVE_OPENAL PkgConfig::NATIVE_VORBIS
    "-framework CoreAudio")
  target_sources(XRay.Sound PRIVATE NotificationClient_Darwin.cpp)
endif()
