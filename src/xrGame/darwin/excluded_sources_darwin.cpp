// Inactive stand-ins for sources the native build leaves out, because they depend on
// Windows-only facilities (mailslot IPC, Win32 events and thread affinity, DirectDraw
// and CxImage). Each is a multiplayer, anti-cheat or debugger feature that single
// player never starts; the definitions exist so the classes the game code refers to
// link. Calling one does nothing, or logs that the feature is unavailable.
#include "stdafx.h"
#include "configs_dumper.h"
#include "configs_common.h"
#include "screenshot_manager.h"
#include "script_debugger.h"

// ---- mp_anticheat::configs_dumper (configs_dumper.cpp) ---------------------------------
namespace mp_anticheat
{
	char const* cd_info_secion = "config_dump_info";
	char const* cd_player_name_key = "player_name";
	char const* cd_player_digest_key = "player_digest";
	char const* cd_digital_sign_key = "digital_sign";
	char const* cd_creation_date = "creation_date";

	// The private signing key stays out of the native build with the dumper itself.
	dump_signer::dump_signer() :
		xr_dsa_signer(p_number, q_number, g_number)
	{
	}

	dump_signer::~dump_signer()
	{
	}

	void dump_signer::feel_private_dsa_key()
	{
	}

	configs_dumper::configs_dumper() :
		m_buffer_for_compress(NULL),
		m_buffer_for_compress_size(0),
		m_buffer_for_compress_capacity(0),
		m_state(ds_not_active),
		m_make_start_event(NULL),
		m_make_done_event(NULL)
	{
	}

	configs_dumper::~configs_dumper()
	{
	}

	void configs_dumper::shedule_Update(u32)
	{
	}

	void configs_dumper::dump_config(complete_callback_t)
	{
		Msg("! config dump is not available in the native build");
	}
} // namespace mp_anticheat

// ---- screenshot_manager (screenshot_manager.cpp) ---------------------------------------
screenshot_manager::screenshot_manager() :
	m_state(0),
	m_buffer_for_compress(NULL),
	m_buffer_for_compress_capacity(0),
	m_jpeg_buffer(NULL),
	m_jpeg_buffer_capacity(0),
	m_make_start_event(NULL),
	m_make_done_event(NULL)
{
}

screenshot_manager::~screenshot_manager()
{
}

void screenshot_manager::shedule_Update(u32)
{
}

void screenshot_manager::make_screenshot(complete_callback_t)
{
	Msg("! server screenshots are not available in the native build");
}

void screenshot_manager::set_draw_downloads(bool)
{
}

// ---- CScriptDebugger (script_debugger.cpp, Win32 mailslot IDE link) ----------------------
void CScriptDebugger::AddLocalVariable(const Variable&)
{
}

void CScriptDebugger::ClearLocalVariables()
{
}

void CScriptDebugger::ClearGlobalVariables()
{
}

void CScriptDebugger::ErrorBreak(const char*, int)
{
}

void CScriptDebugger::LineHook(const char*, int)
{
}

void CScriptDebugger::FunctionHook(const char*, int, BOOL)
{
}

void CScriptDebugger::Write(const char*)
{
}

void CScriptDebugger::ClearStackTrace()
{
}

void CScriptDebugger::AddStackTrace(const char*, const char*, int)
{
}

void CScriptDebugger::ClearThreads()
{
}

void CScriptDebugger::AddThread(SScriptThread&)
{
}

LRESULT CScriptDebugger::_SendMessage(UINT, WPARAM, LPARAM)
{
	return 0;
}

int CScriptDebugger::GetStackTraceLevel()
{
	return 0;
}
