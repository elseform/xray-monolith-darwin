// stdafx.h : include file for standard system include files,
//  or project specific include files that are used frequently, but
//      are changed infrequently
//
// Third generation by Oles.

#pragma once

#ifdef __APPLE__
#ifndef ENGINE_API
#define ENGINE_API
#endif
#ifndef DLL_API
#define DLL_API
#endif
#include "../xrCore/xrCore.h"
#include "../xrCore/profiler.h"
#else
#include "../xrEngine/stdafx.h"
#endif
#include "psystem.h"
#ifndef __APPLE__
#include "../xrServerEntities/smart_cast.h"
#endif
