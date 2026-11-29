#include "stdafx.h"
#include "XRayEditor.h"

XRayEditor::XRayEditor()
{
	// CApplication already registers this receiver.
}

XRayEditor::~XRayEditor()
{
}

void XRayEditor::Level_Scan()
{
}

int XRayEditor::Level_ID(LPCSTR name, LPCSTR ver, bool bSet)
{
	return 0;
}

void XRayEditor::Level_Set(u32 ID)
{
}

void XRayEditor::LoadAllArchives()
{
}

CInifile* XRayEditor::GetArchiveHeader(LPCSTR name, LPCSTR ver)
{
	return nullptr;
}

void XRayEditor::LoadBegin()
{
}

void XRayEditor::LoadEnd()
{
}

void XRayEditor::LoadTitleInt(LPCSTR str1, LPCSTR str2, LPCSTR str3)
{
}

void XRayEditor::LoadStage()
{
}

void XRayEditor::LoadSwitch()
{
}

void XRayEditor::LoadDraw()
{
}

void XRayEditor::OnEvent(EVENT E, u64 P1, u64 P2)
{
	// Game start and disconnect events are outside the editor session.
}

void _BCL XRayEditor::OnFrame()
{
	Engine.Event.OnFrame();
}

void XRayEditor::load_draw_internal()
{
}

void XRayEditor::DestroyLoadingScreen()
{
}
