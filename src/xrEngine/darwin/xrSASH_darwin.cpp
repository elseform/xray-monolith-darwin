// OpenAutomate benchmarking (xrSASH.cpp) drives a Windows-only DLL and is not part of
// the native build. The engine still reports frames and benchmark state to g_SASH,
// so this keeps the interface with every call a no-op and the instance never running.
#include "stdafx.h"
#include "xrSash.h"

xrSASH g_SASH;

xrSASH::xrSASH()
    : m_bInited(false), m_bOpenAutomate(false), m_bRunning(false), m_bBenchmarkRunning(false),
      m_bReinitEngine(false), m_bExecutingConsoleCommand(false)
{
    m_strBenchCfgName[0] = 0;
}

xrSASH::~xrSASH() {}

bool xrSASH::Init(const char*) { return false; }
void xrSASH::MainLoop() {}
void xrSASH::StartBenchmark() {}
void xrSASH::DisplayFrame(float) {}
void xrSASH::EndBenchmark() {}
void xrSASH::OnConsoleInvalidSyntax(bool, const char*, ...) {}
