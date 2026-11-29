add_module(XRay.Collision
  TYPE STATIC

  INCLUDES
  ${CMAKE_CURRENT_SOURCE_DIR}

  DEFINES
  [[ENGINE_API=]]
  XRCDB_EXPORTS

  LINKS
  XRay.Core.Defines
  XRay.Core.Includes
  XRay.Includes

  PRECOMPILES
  #[["xrCore.h"]]
  #alloc.h
  #[["opcode.h"]]
  
  SOURCES
  #cl_raypick.cpp
  Frustum.cpp
  xrCDB.cpp
  xrCDB_box.cpp
  xrCDB_Collector.cpp
  xrCDB_frustum.cpp
  xrCDB_ray.cpp

  Frustum.h
  xrCDB.h
)


set_source_files_properties(
  ISpatial_q_frustum.cpp
  ISpatial_q_ray.cpp
  ISpatial_verify.cpp
  OPC_OBBCollider.cpp
  OPC_TreeCollider.cpp
  PROPERTIES
  SKIP_UNITY_BUILD_INCLUSION true
)

file(GLOB OPCODE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/OPC_*.cpp")
target_sources(XRay.Collision PRIVATE ${OPCODE_SOURCES} Opcode.cpp)
include(XRay.Collision.Engine)
