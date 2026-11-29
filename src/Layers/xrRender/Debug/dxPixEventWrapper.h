#ifndef	dxPixEventWrapper_included
#define	dxPixEventWrapper_included
#pragma once

#ifdef	DEBUG

#define XR_PIX_WIDEN2(s) L##s
#define XR_PIX_WIDEN(x) XR_PIX_WIDEN2(#x)
#define PIX_EVENT(Name)	dxPixEventWrapper	pixEvent##Name(XR_PIX_WIDEN(Name))

class dxPixEventWrapper
{
public:
	dxPixEventWrapper(LPCWSTR wszName) { D3DPERF_BeginEvent( D3DCOLOR_RGBA(127,0,0,255), wszName );}
	~dxPixEventWrapper() {D3DPERF_EndEvent();}
};
#else	//	DEBUG

#define PIX_EVENT(Name)	{;}

#endif	//	DEBUG

#endif	//	dxPixEventWrapper_included
