#ifndef __XR_MATH_H__
#define __XR_MATH_H__

#include "cpuid.h"

namespace FPU
{
	XRCORE_API void m24(void);
	XRCORE_API void m24r(void);
	XRCORE_API void m53(void);
	XRCORE_API void m53r(void);
	XRCORE_API void m64(void);
	XRCORE_API void m64r(void);
};

namespace CPU
{
	XRCORE_API extern u64 clk_per_second;
	XRCORE_API extern u64 clk_per_milisec;
	XRCORE_API extern u64 clk_per_microsec;
	XRCORE_API extern u64 clk_overhead;
	XRCORE_API extern float clk_to_seconds;
	XRCORE_API extern float clk_to_milisec;
	XRCORE_API extern float clk_to_microsec;

	XRCORE_API extern u64 qpc_freq;
	XRCORE_API extern u64 qpc_overhead;
	XRCORE_API extern u32 qpc_counter;

	XRCORE_API extern _processor_info ID;
	XRCORE_API extern u64 QPC();

#ifdef M_VISUAL
#if defined(_M_AMD64) || defined(__x86_64__) || defined(__aarch64__) || defined(_M_ARM64)
	IC u64 GetCLK(void)
	{
		return __rdtsc();
	}
#else
#pragma warning(push)
#pragma warning(disable:4035)
IC u64 GetCLK(void)
{
    _asm _emit 0x0F;
    _asm _emit 0x31;
}
#pragma warning(pop)
#endif
#endif

#ifdef M_BORLAND
XRCORE_API u64 __fastcall GetCLK (void);
#endif
};

extern XRCORE_API void _initialize_cpu();
extern XRCORE_API void _initialize_cpu_thread();

// threading
typedef void xr_thread_t(void*);
#ifndef __APPLE__
typedef xr_thread_t thread_t;
#endif
extern XRCORE_API void thread_name(const char* name);
extern XRCORE_API void thread_spawn(
	xr_thread_t* entry,
	const char* name,
	unsigned stack,
	void* arglist
);

// Returns a waitable thread handle (_beginthreadex on Windows, completion state
// on Darwin). The caller must CloseHandle() it; closing does not stop the thread.
extern XRCORE_API HANDLE thread_spawn_ex(
    xr_thread_t* entry,
    const char* name,
    unsigned stack,
    void* arglist
);

#endif //__XR_MATH_H__
