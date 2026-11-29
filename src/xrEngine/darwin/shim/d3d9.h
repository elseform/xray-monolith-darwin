#pragma once
// macOS: the engine core only needs the Direct3D 9 value types and caps
// structures, not the COM interfaces, so avoid DXMT's COM/Windows base headers.
#include <cstdint>
#include <cstring>

// The Darwin platform shim (xrPlatform_Darwin.h) supplies the rest.
#ifndef XR_DARWIN_D3D9_BASE_TYPES
#define XR_DARWIN_D3D9_BASE_TYPES
typedef int INT;
typedef int32_t WINBOOL;
typedef uint64_t UINT64;
typedef struct _GUID {
	uint32_t Data1;
	uint16_t Data2;
	uint16_t Data3;
	uint8_t Data4[8];
} GUID;
#endif

#include <d3d9types.h>

// Minimal COM base so reference-count helpers compile; DXMT supplies the real
// interface once the renderer is integrated.
#ifndef XR_DARWIN_IUNKNOWN
#define XR_DARWIN_IUNKNOWN
struct IUnknown
{
	virtual long QueryInterface(const GUID&, void**) = 0;
	virtual unsigned long AddRef() = 0;
	virtual unsigned long Release() = 0;
};
#endif
