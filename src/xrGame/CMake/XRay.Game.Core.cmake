add_module(XRay.Game.Core
  TYPE STATIC

  LINKS
  CxImage
  dxsdk
  FastDynamicCast
  IKAN
  luabind
  LuaJIT
  LZO
  ode
  TinyXML

  XRay.Core.Defines
  XRay.Game.Defines
  XRay.Engine.Defines
  XRay.Render.Common.Defines

  XRay.Includes
  XRay.Collision.Includes
  XRay.Core.Includes
  XRay.Core.Crypto.Includes
  XRay.CPUPipe.Includes
  XRay.Engine.Includes
  XRay.Game.Includes
  XRay.NetServer.Includes
  XRay.Particles.Includes
  XRay.Physics.Includes
  XRay.Render.API.Includes
  XRay.Render.Common.Includes
  XRay.ServerEntities.Includes
  XRay.Sound.Includes

  XRay.Game.Precompiles

  SOURCES
  ../xrServerEntities/pch_script.cpp
  ../xrServerEntities/pch_script.h
)


include(XRay.Game.Core.Client)
include(XRay.Game.Core.Common)
include(XRay.Game.Core.Server)
