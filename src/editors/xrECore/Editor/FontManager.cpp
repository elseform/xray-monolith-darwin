#include "stdafx.h"
#include "FontManager.h"

ECORE_API CEditorFontManager* g_FontManager = nullptr;

CEditorFontManager::CEditorFontManager()
{
	g_FontManager = this;
	if (EDevice)
		EDevice->seqDeviceReset.Add(this, REG_PRIORITY_HIGH);
}

CEditorFontManager::~CEditorFontManager()
{
	if (EDevice)
		EDevice->seqDeviceReset.Remove(this);

	for (auto& fontPair : Fonts)
		xr_delete(fontPair.second);
	Fonts.clear();
	if (g_FontManager == this)
		g_FontManager = nullptr;
}

void CEditorFontManager::InitializeFonts()
{
	pFontDI = GetFont("hud_font_di");
	pFontMedium = GetFont("hud_font_medium");
	pFontSystem = GetFont("ui_font_letterica18_russian");
	pFontSystem16 = GetFont("ui_font_letterica16_russian");
	pFontStat = GetFont("stat_font");
}

void CEditorFontManager::Render()
{
	for (const auto& [FontName, Font] : Fonts)
	{
		if (Font)
			Font->OnRender();
	}
}

CGameFont* CEditorFontManager::GetFont(const shared_str& name, u32 flags)
{
	auto FontIter = Fonts.find(name);
	if (FontIter == Fonts.end())
	{
		CGameFont* NewFont = new CGameFont(name.c_str(), flags);
		Fonts[name] = NewFont;
		return NewFont;
	}
	return FontIter->second;
}

void CEditorFontManager::OnDeviceReset()
{
	InitializeFonts();
}
