#include "stdafx.h"
#include "../../../Include/xrAPI/xrAPI.h"
#include "../../../xrGame/xr_level_controller.h"
#include "../../../xrEngine/darwin/xr_frame_generation.h"
#include "../../../xrEngine/darwin/xr_scene_scaler.h"

// EngineAPI.cpp is built with STATIC_RENDERER_R4, so the editor must provide
// the renderer entry points. The editor device installs its own factory.
BOOL DllMainXrRenderR4(HANDLE, DWORD, LPVOID)
{
	return TRUE;
}

extern "C" bool SupportsDX11Rendering()
{
	return true;
}

void xr_install_app_menu_items()
{
}

xr_token* vid_mode_token = nullptr;
IUIRender* UIRender = nullptr;

void fix_texture_name(LPSTR fn)
{
	LPSTR ext = strext(fn);
	if (ext && (0 == stricmp(ext, ".tga") || 0 == stricmp(ext, ".dds") ||
		0 == stricmp(ext, ".bmp") || 0 == stricmp(ext, ".ogm")))
		*ext = 0;
}

BOOL bIsRaindropCollision = FALSE;
BOOL bIsSndOnRoof = FALSE;

BOOL r_wallmarks_static = TRUE;
BOOL r_wallmarks_dynamic = TRUE;
float r_wallmarks_ssa_k = 0.5f;


IDebugRender* DRender = nullptr;
XrFrameGenerationState g_xr_frame_generation;
bool xr_frame_generation_supported() { return false; }

template<> void FactoryPtr<IUIShader>::CreateObject()
{
 m_pObject = RenderFactory->CreateUIShader();
}
template<> void FactoryPtr<IUIShader>::DestroyObject()
{
 RenderFactory->DestroyUIShader(m_pObject);
 m_pObject = nullptr;
}
