// The four NVAPI calls the renderer makes (HWCaps.cpp, multi-GPU detection). On Windows
// they come from the static nvapi.lib, which resolves each function through
// nvapi_QueryInterface in nvapi64.dll. Natively the same lookup runs against the DXMT
// fork's nvapi library when it is loaded (nvapi64.dylib); without it every call reports
// NVAPI_LIBRARY_NOT_FOUND and the renderer logs "NVAPI is missing" and assumes one GPU.
#include "xrPlatform_Darwin.h"
#include <nvapi.h>
#include <dlfcn.h>
#include <cstdint>

namespace
{
typedef void* (*QueryInterface)(NvU32 id);

enum : NvU32
{
	kInitialize = 0x0150e828,
	kEnumLogicalGPUs = 0x48b3ea59,
	kEnumPhysicalGPUs = 0xe5ac921f,
	kGetPhysicalGPUsFromLogicalGPU = 0xaea3fa32,
};

void* Resolve(NvU32 id)
{
	static QueryInterface query = nullptr;
	static bool tried = false;
	if (!query && !tried)
	{
		tried = true;
		void* library = dlopen("nvapi64.dylib", RTLD_NOW | RTLD_LOCAL);
		if (!library)
			library = RTLD_DEFAULT;
		query = (QueryInterface)dlsym(library, "nvapi_QueryInterface");
	}
	return query ? query(id) : nullptr;
}
}

extern "C"
{
NvAPI_Status __cdecl NvAPI_Initialize()
{
	auto f = (NvAPI_Status(__cdecl*)())Resolve(kInitialize);
	return f ? f() : NVAPI_LIBRARY_NOT_FOUND;
}

NvAPI_Status __cdecl NvAPI_EnumLogicalGPUs(NvLogicalGpuHandle nvGPUHandle[NVAPI_MAX_LOGICAL_GPUS], NvU32* pGpuCount)
{
	auto f = (NvAPI_Status(__cdecl*)(NvLogicalGpuHandle*, NvU32*))Resolve(kEnumLogicalGPUs);
	return f ? f(nvGPUHandle, pGpuCount) : NVAPI_LIBRARY_NOT_FOUND;
}

NvAPI_Status __cdecl NvAPI_EnumPhysicalGPUs(NvPhysicalGpuHandle nvGPUHandle[NVAPI_MAX_PHYSICAL_GPUS], NvU32* pGpuCount)
{
	auto f = (NvAPI_Status(__cdecl*)(NvPhysicalGpuHandle*, NvU32*))Resolve(kEnumPhysicalGPUs);
	return f ? f(nvGPUHandle, pGpuCount) : NVAPI_LIBRARY_NOT_FOUND;
}

NvAPI_Status __cdecl NvAPI_GetPhysicalGPUsFromLogicalGPU(NvLogicalGpuHandle hLogicalGPU,
	NvPhysicalGpuHandle hPhysicalGPU[NVAPI_MAX_PHYSICAL_GPUS], NvU32* pGpuCount)
{
	auto f = (NvAPI_Status(__cdecl*)(NvLogicalGpuHandle, NvPhysicalGpuHandle*, NvU32*))Resolve(kGetPhysicalGPUsFromLogicalGPU);
	return f ? f(hLogicalGPU, hPhysicalGPU, pGpuCount) : NVAPI_NO_IMPLEMENTATION;
}
}
