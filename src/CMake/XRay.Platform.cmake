set(XRPLATFORM_H xrPlatform.h)

# Single source of truth for global definitions
add_module(XRay.Platform
  INCLUDES
  ${CMAKE_CURRENT_SOURCE_DIR}

  LINKS
  XRay.Includes

  SOURCES
  ${XRPLATFORM_H}
)

# Link to all subsequent libraries, i.e. XRay.*
# Externals will need to link XRay.Platform manually
link_libraries(XRay.Platform)