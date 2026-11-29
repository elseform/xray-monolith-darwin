add_module(XRay.XMLParser
  TYPE STATIC
  
  INCLUDES
  ${CMAKE_CURRENT_SOURCE_DIR}

  DEFINES
  XRXMLPARSER_EXPORTS

  LINKS
  XRay.Core.Defines
  
  XRay.Core.Includes
  
  SOURCES
  xrXMLParser.cpp
  xrXMLParser.h
)

if(APPLE)
  target_sources(XRay.XMLParser PRIVATE tinyxml.cpp tinyxmlerror.cpp tinyxmlparser.cpp)
endif()
