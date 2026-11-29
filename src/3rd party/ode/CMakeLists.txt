# Build the engine's modified ODE sources, not a system ODE with a different ABI.
add_library(ode STATIC)
file(GLOB ODE_SOURCES CONFIGURE_DEPENDS ode/src/*.cpp ode/src/*.c)
target_sources(ode PRIVATE ${ODE_SOURCES}
  contrib/msvc7/ode_default/de_padf_integration.cpp)
target_include_directories(ode PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(ode PUBLIC dSINGLE)
if(APPLE)
  option(XRAY_ODE_ASSERTIONS "Enable native ODE assertions (upstream disables them)" OFF)
  if(NOT XRAY_ODE_ASSERTIONS)
    target_compile_definitions(ode PRIVATE dNODEBUG)
  endif()
endif()
set_target_properties(ode PROPERTIES ARCHIVE_OUTPUT_DIRECTORY ${COMPILE_OUTPUT_DIR})
