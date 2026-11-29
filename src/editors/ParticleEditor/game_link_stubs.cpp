#include "stdafx.h"
#include "../../../xrGame/xr_level_controller.h"

class CUIStatic;

class CUICursor : public pureRender, public pureScreenResolutionChanged
{
	bool bVisible;
	Fvector2 vPos;
	Fvector2 vPrevPos;
	bool m_b_use_win_cursor;
	CUIStatic* m_static;

public:
	CUICursor();
	virtual ~CUICursor();
	virtual void OnRender();
	Fvector2 GetCursorPositionDelta();
	Fvector2 GetCursorPosition();
	void SetUICursorPosition(Fvector2 pos);
	void UpdateCursorPosition(int _dx, int _dy);
	virtual void OnScreenResolutionChanged();
	bool IsVisible() { return bVisible; }
	void Show() { bVisible = true; }
	void Hide() { bVisible = false; }
};

CUICursor& GetUICursor();

// Referenced by engine objects. The game library defines the real copies;
// ParticleEditor does not link that library.
// Set by the game's player HUD; SkeletonMotions reads it.
bool force_hands_bone_parts = false;

LPCSTR get_modded_exes_name()
{
	return "Particle Editor";
}

xr_string get_modded_exes_version_string()
{
	return "0";
}

EGameActions get_binded_action(int)
{
	return kNOTBINDED;
}

void updateCurrentScope()
{
}

void capture_log_game_context()
{
}

int g_ai_unlimited_ammo = 1;
float g_dispersion_base = 1.f;
float g_dispersion_factor = 1.f;
u32 g_crosshair_color = 0xffffffff;
shared_str current_player_hud_sect;

CUICursor::CUICursor()
	: bVisible(false), m_b_use_win_cursor(false), m_static(nullptr)
{
	vPos.set(0.f, 0.f);
	vPrevPos.set(0.f, 0.f);
}

CUICursor::~CUICursor()
{
}

void CUICursor::OnRender()
{
}

void CUICursor::OnScreenResolutionChanged()
{
}

Fvector2 CUICursor::GetCursorPositionDelta()
{
	return Fvector2().set(0.f, 0.f);
}

Fvector2 CUICursor::GetCursorPosition()
{
	return vPos;
}

void CUICursor::SetUICursorPosition(Fvector2 pos)
{
	vPos = pos;
}

void CUICursor::UpdateCursorPosition(int, int)
{
}

CUICursor& GetUICursor()
{
	static CUICursor cursor;
	return cursor;
}
