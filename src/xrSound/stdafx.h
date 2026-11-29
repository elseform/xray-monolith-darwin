// stdafx.h : include file for standard system include files,
// or project specific include files that are used frequently, but
// are changed infrequently
//
#ifndef stdafxH
#define stdafxH
#pragma once

#include "../xrCore/xrCore.h"

#ifndef __APPLE__
// mmsystem.h
#define MMNOSOUND
#define MMNOMIDI
#define MMNOAUX
#define MMNOMIXER
#define MMNOJOY
#include <mmsystem.h>

// mmreg.h
#define NOMMIDS
#define NONEWRIFF
#define NOJPEGDIB
#define NONEWIC
#define NOBITMAP
#include <mmreg.h>
#else
// PCM metadata consumed by the Vorbis decoder and OpenAL buffers.
struct WAVEFORMATEX
{
    WORD wFormatTag;
    WORD nChannels;
    DWORD nSamplesPerSec;
    DWORD nAvgBytesPerSec;
    WORD nBlockAlign;
    WORD wBitsPerSample;
    WORD cbSize;
};
#define WAVE_FORMAT_PCM 1
#endif

#include <vorbis/codec.h>
#include <vorbis/vorbisfile.h>

#include "../xrCDB/xrCDB.h"
#include "Sound.h"

#define ENGINE_API

#include "../xrCore/xr_resource.h"

#include "../xrCore/profiler.h"

#ifdef _EDITOR
# 	include "ETools.h"
#endif

#endif
