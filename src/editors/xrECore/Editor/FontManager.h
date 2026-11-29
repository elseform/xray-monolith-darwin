#pragma once

#include "../../../xrEngine/GameFont.h"

class ECORE_API CEditorFontManager : public pureDeviceReset
{
public:
	CGameFont* pFontDI = nullptr;
	CGameFont* pFontMedium = nullptr;
	CGameFont* pFontSystem = nullptr;
	CGameFont* pFontSystem16 = nullptr;
	CGameFont* pFontStat = nullptr;

	xr_map<shared_str, CGameFont*> Fonts;

	CEditorFontManager();
	~CEditorFontManager();

	void InitializeFonts();
	void Render();
	virtual void OnDeviceReset();

	CGameFont* GetFont(const shared_str& name, u32 flags = 0);
};

extern ECORE_API CEditorFontManager* g_FontManager;
