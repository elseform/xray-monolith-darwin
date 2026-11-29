#pragma once
// d3d11.h and the other DirectX headers include <windows.h>. On Darwin the engine's
// own windows.h shim is empty (the types come from xrPlatform_Darwin.h), so this
// stand-in pulls in DXMT's Windows base types (LUID, GUID macros) through the
// conflict-renaming windows_base.h next to it, plus the COM base interface that
// the Direct3D headers derive from.
#include <windows_base.h>
#include <unknwn.h>
