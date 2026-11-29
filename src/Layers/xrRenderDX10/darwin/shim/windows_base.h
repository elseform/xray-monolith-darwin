#pragma once
// DXMT's windows_base.h and the engine's Darwin platform shim (xrPlatform_Darwin.h)
// both define POINT, RECT, LARGE_INTEGER, INT_PTR and UINT_PTR. The engine's
// definitions win (they are already in every engine translation unit and have the
// same layout); DXMT's copies are renamed out of the way while its header is read.
#define POINT XR_DXMT_POINT
#define LPPOINT XR_DXMT_LPPOINT
#define RECT XR_DXMT_RECT
#define LARGE_INTEGER XR_DXMT_LARGE_INTEGER
#define INT_PTR XR_DXMT_INT_PTR
#define UINT_PTR XR_DXMT_UINT_PTR
#include_next <windows_base.h>
#undef POINT
#undef LPPOINT
#undef RECT
#undef LARGE_INTEGER
#undef INT_PTR
#undef UINT_PTR
