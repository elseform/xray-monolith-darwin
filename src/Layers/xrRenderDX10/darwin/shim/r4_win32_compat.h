#pragma once
// Small Windows names the renderer sources use that neither the engine's Darwin
// platform shim nor DXMT's headers provide. Force-included for the R4 target only.
#include <stdint.h>
#include <time.h>
#ifndef LF_FACESIZE
#define LF_FACESIZE 32
#endif
#ifndef WINAPI_INLINE
#define WINAPI_INLINE
#endif
#ifdef __cplusplus
typedef uint16_t* LPWORD;
// __time32_t and _time32 come from xrPlatform_Darwin.h.
#endif
#ifdef __cplusplus
// d3dx10core.h declares ID3DX10Font::GetTextMetrics with the GDI text metrics.
typedef struct tagTEXTMETRICA
{
	int32_t tmHeight, tmAscent, tmDescent, tmInternalLeading, tmExternalLeading, tmAveCharWidth,
	    tmMaxCharWidth, tmWeight, tmOverhang, tmDigitizedAspectX, tmDigitizedAspectY;
	char tmFirstChar, tmLastChar, tmDefaultChar, tmBreakChar;
	uint8_t tmItalic, tmUnderlined, tmStruckOut, tmPitchAndFamily, tmCharSet;
} TEXTMETRICA;
typedef struct tagTEXTMETRICW
{
	int32_t tmHeight, tmAscent, tmDescent, tmInternalLeading, tmExternalLeading, tmAveCharWidth,
	    tmMaxCharWidth, tmWeight, tmOverhang, tmDigitizedAspectX, tmDigitizedAspectY;
	wchar_t tmFirstChar, tmLastChar, tmDefaultChar, tmBreakChar;
	uint8_t tmItalic, tmUnderlined, tmStruckOut, tmPitchAndFamily, tmCharSet;
} TEXTMETRICW;
#endif
