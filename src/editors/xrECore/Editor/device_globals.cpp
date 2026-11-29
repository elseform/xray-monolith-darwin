#include "stdafx.h"
#include "device.h"

CEditorRenderDevice* EDevice = nullptr;
CCustomPreferences* EPrefs = nullptr;
CGameMtlLibrary* PGMLib = nullptr;
IRender_interface* Render = nullptr;
dxRenderFactory* RenderFactory = nullptr;
bool g_bIsEditor = false;
