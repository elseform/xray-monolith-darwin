// Stand-in for CAviPlayerCustom (tntQAVI.cpp plays AVI through Video for Windows,
// which the native port drops together with Theora video). Load always fails.
#include "stdafx.h"
#include "tntQAVI.h"

CAviPlayerCustom::CAviPlayerCustom() : m_dwWidth(0), m_dwHeight(0) {}
CAviPlayerCustom::~CAviPlayerCustom() {}

VOID CAviPlayerCustom::GetSize(DWORD* dwWidth, DWORD* dwHeight)
{
	*dwWidth = m_dwWidth;
	*dwHeight = m_dwHeight;
}

BOOL CAviPlayerCustom::Load(char*) { return FALSE; }
BOOL CAviPlayerCustom::GetFrame(BYTE**) { return FALSE; }
INT CAviPlayerCustom::SetSpeed(INT) { return 0; }
