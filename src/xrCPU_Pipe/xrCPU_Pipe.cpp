#include "stdafx.h"
#pragma hdrstop

//BOOL WINAPI DllMain( HINSTANCE hinstDLL , DWORD fdwReason , LPVOID lpvReserved )
BOOL DllMainIgnore2(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved)
{
	return TRUE;
}

extern xrSkin1W xrSkin1W_x86;
extern xrSkin2W xrSkin2W_x86;
extern xrSkin3W xrSkin3W_x86;
extern xrSkin4W xrSkin4W_x86;

#ifdef __APPLE__
extern xrSkin1W xrSkin1W_NEON;
extern xrSkin2W xrSkin2W_NEON;
extern xrSkin3W xrSkin3W_NEON;
extern xrSkin4W xrSkin4W_NEON;
#endif

extern xrSkin1W xrSkin1W_SSE;
extern xrSkin2W xrSkin2W_SSE;
extern xrSkin3W xrSkin3W_SSE;
extern xrSkin4W xrSkin4W_SSE;

#ifndef __APPLE__
extern xrSkin4W xrSkin4W_thread;
#endif

xrSkin4W* skin4W_func = NULL;

#ifndef __APPLE__
extern xrPLC_calc3 PLC_calc3_x86;
extern xrPLC_calc3 PLC_calc3_SSE;
#endif


extern "C" {
//__declspec(dllexport)
void __cdecl xrBind_PSGP(xrDispatchTable* T, _processor_info* ID)
{
#ifdef __APPLE__
	T->skin1W = xrSkin1W_NEON;
	T->skin2W = xrSkin2W_NEON;
	T->skin3W = xrSkin3W_NEON;
	T->skin4W = xrSkin4W_NEON;
	skin4W_func = xrSkin4W_NEON;
	// PLC_calc3 serves only the R1 renderer's light shadows, which the native build does not include.
	T->PLC_calc3 = NULL;
#else
	// generic
	T->skin1W = xrSkin1W_x86;
	T->skin2W = xrSkin2W_x86;
	T->skin3W = xrSkin3W_x86;
	T->skin4W = xrSkin4W_x86;
	skin4W_func = xrSkin4W_x86;
	T->PLC_calc3 = PLC_calc3_x86;
#endif

#if 0
		// SSE
		if ( ID->feature & _CPU_FEATURE_SSE) {
			T->skin1W	= xrSkin1W_SSE;
			T->skin2W	= xrSkin2W_SSE;
			T->skin3W	= xrSkin3W_SSE;
			T->skin4W	= xrSkin4W_SSE;
			skin4W_func = xrSkin4W_SSE;
			T->PLC_calc3 = PLC_calc3_SSE;
		}
#endif

#ifndef __APPLE__
	// Init helper threads
	ttapi_Init(ID);

	if (ttapi_GetWorkersCount() > 1)
	{
		// We can use threading
		T->skin4W = xrSkin4W_thread;
	}
#endif
}
};
