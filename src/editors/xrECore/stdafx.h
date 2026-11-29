//----------------------------------------------------
// file: stdafx.h
//----------------------------------------------------
#pragma once

#ifndef ECORE_API
#define ECORE_API
#endif
#ifndef ENGINE_API
#define ENGINE_API
#endif
#ifndef DLL_API
#define DLL_API
#endif

#define smart_cast dynamic_cast

#ifndef O_SEQUENTIAL
#define O_SEQUENTIAL 0
#endif

#define R_R1    1
#define R_R2    2
#define R_R3    3
#define R_R4    4
#define RENDER  R_R1
#define REDITOR 1

#define PropertyGP(a,b)
#define THROW			FATAL("THROW");
#define THROW2(a)		R_ASSERT(a);
#define clMsg 			Msg
#ifndef MTL_EXPORT_API
#define MTL_EXPORT_API ECORE_API
#endif

#include "../../xrCore/xrCore.h"
#include "../../xrEngine/EventAPI.h"
#include "../../xrEngine/Engine.h"
#include "../../xrEngine/perlin.h"
#include <d3d11.h>
#include <d3d11_1.h>
#include <d3d11_4.h>
#include <dxgi1_4.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <d3d9types.h>
#include "../../Layers/xrRenderDX10/darwin/d3dx_compat.h"
#include "../../Layers/xrRenderDX10/DXCommonTypes.h"
#include "../../Layers/xrRender/xrD3DDefs.h"
struct IDirect3DStateBlock9;
#include "../../Include/xrAPI/xrAPI.h"
#include "../../xrEngine/defines.h"
#include "../../xrEngine/Fmesh.h"
#include "../../xrEngine/Properties.h"
#include "../../xrCDB/xrCDB.h"
#include "../../xrCDB/xrXRC.h"
#include "../../xrSound/Sound.h"
#include "../../xrParticles/psystem.h"
#include "../../xrPhysics/xrPhysics.h"
#include "../../xrCore/log.h"

class PropValue;
class PropItem;
using PropItemVec = xr_vector<PropItem*>;
using PropItemIt = PropItemVec::iterator;

class ListItem;
using ListItemsVec = xr_vector<ListItem*>;

using AnsiString = xr_string;
using AStringVec = xr_vector<AnsiString>;
using AStringIt = AStringVec::iterator;
using LPAStringVec = xr_vector<AnsiString*>;
using LPAStringIt = LPAStringVec::iterator;

#include "../../xrEngine/_d3d_extensions.h"
#include "../xrEUI/stdafx.h"
inline ImTextureID EditorImTexture(const void* p)
{
	return (ImTextureID)(uintptr_t)p;
}
#include "../xrEProps/stdafx.h"
#include "../Public/xrEProps.h"

#include "Editor/ELog.h"
#include "Editor/DXTUtils.h"
#include "Editor/ETools.h"

struct str_pred
{
	IC bool operator()(LPCSTR x, LPCSTR y) const { return strcmp(x, y) < 0; }
};
struct astr_pred
{
	IC bool operator()(const xr_string& x, const xr_string& y) const { return x < y; }
};

#include "../../Layers/xrRender/FVF.h"
namespace FVF
{
	inline u32 ComputeVertexSize(u32 fvf) { return D3DXGetFVFVertexSize(fvf); }
}
#include "../../Layers/xrRender/ETextureParams.h"
#include "../../xrEngine/GameFont.h"
#include "Editor/device.h"
#ifndef DEV
#define DEV EDevice->Resources
#endif
#ifndef CopyMemory
#define CopyMemory memcpy
#endif
#include "Editor/FontManager.h"
#include "Editor/render.h"
extern ENGINE_API CInifile* pGameIni;

using FLvertexVec = xr_vector<FVF::L>;
using FLvertexIt = FLvertexVec::iterator;
using FTLvertexVec = xr_vector<FVF::TL>;
using FTLvertexIt = FTLvertexVec::iterator;
using FLITvertexVec = xr_vector<FVF::LIT>;
using FLITvertexIt = FLITvertexVec::iterator;
using RStrVec = xr_vector<shared_str>;
using RStrVecIt = RStrVec::iterator;

#include "Editor/EditorPreferences.h"

#ifdef _LEVEL_EDITOR
#include "../../xrCore/net_utils.h"
#endif

#define INI_NAME(buf) 		{FS.update_path(buf,"$app_data_root$",EFS.ChangeFileExt(UI->EditorName(),".ini").c_str());}
#define JSON_NAME(buf) 		{FS.update_path(buf,"$app_data_root$",EFS.ChangeFileExt(UI->EditorName(),".json").c_str());}
#define DEFINE_INI(storage)	{string_path buf; INI_NAME(buf); storage->IniFileName=buf;}
#define NONE_CAPTION "<none>"
#define MULTIPLESEL_CAPTION "<multiple selection>"

#define _server_root_		"$server_root$"
#define _server_data_root_	"$server_data_root$"
#define _local_root_		"$local_root$"
#define _import_			"$import$"
#define _sounds_			"$sounds$"
#define _textures_			"$textures$"
#define _objects_			"$objects$"
#define _maps_				"$maps$"
#define _groups_			"$groups$"
#define _temp_				"$temp$"
#define _omotion_			"$omotion$"
#define _omotions_			"$omotions$"
#define _smotion_			"$smotion$"
#define _detail_objects_	"$detail_objects$"

#define		TEX_POINT_ATT	"internal\\internal_light_attpoint"
#define		TEX_SPOT_ATT	"internal\\internal_light_attclip"

#include "../../Layers/xrRender/ResourceManager.h"
#include "../../Layers/xrRender/blenders/Blender_Recorder.h"
#include "../../Layers/xrRender/blenders/Blender.h"
#include "../../Layers/xrRender/blenders/Blender_CLSID.h"
#include "Editor/ImageManager.h"

inline xr_string ChangeFileExt(const char* name, const char* e)
{
	string_path path;
	xr_strcpy(path, name);
	if (strrchr(path, '.'))
		strrchr(path, '.')[0] = 0;
	xr_string str;
	str.append(path);
	str.append(e);
	return str;
}

inline xr_string ChangeFileExt(const xr_string& name, const char* e)
{
	return ChangeFileExt(name.c_str(), e);
}

inline u32 TColor(u32 r)
{
	return r;
}

