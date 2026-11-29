#include "stdafx.h"
#ifdef __APPLE__
#include "xr_window_platform.h"
#include "darwin/xr_startup_progress.h"
#endif
#include "MonitorList.h"

#ifdef __APPLE__
// Platform events arrive through the xr_window_callbacks table instead of a
// window procedure; the handlers below keep the behaviour of the WM_* cases.
static void xr_on_activate(bool active, bool minimized)
{
	Device.OnWM_Activate(MAKEWPARAM(active ? WA_ACTIVE : WA_INACTIVE, minimized ? 1 : 0), 0);
}

static void xr_on_close()
{
	Engine.Event.Defer("KERNEL:disconnect");
	Engine.Event.Defer("KERNEL:quit");
}

static void xr_on_text(uint32_t character)
{
	Device.imgui().InputChar(character);
}

static void xr_on_input_language_changed()
{
	Device.imgui().UpdateInputLang();
}

static void xr_on_display_change()
{
	InterlockedExchange(&g_monitor_list_dirty, 1);
}

static void xr_on_resize(int, int, float)
{
}

void xr_device_install_window_callbacks()
{
    xr_startup_set_log_sink([](const char* line) { Msg("%s", line); });
	static const xr_window_callbacks callbacks = {
		xr_on_activate, xr_on_close, xr_on_text, xr_on_input_language_changed, xr_on_display_change, xr_on_resize
	};
	xr_window_set_callbacks(&callbacks);
}
#else
bool CRenderDevice::on_message(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, LRESULT& result)
{
	switch (uMsg)
	{
	case WM_SYSKEYDOWN:
		{
			return true;
		}
	case WM_ACTIVATE:
		{
#ifdef INGAME_EDITOR
        if (editor())
        {
            Device.b_is_Active = TRUE;
            break;
        }
#endif // #ifdef INGAME_EDITOR
			OnWM_Activate(wParam, lParam);
			return (false);
		}
	case WM_SETCURSOR:
		{
#ifdef INGAME_EDITOR
        if (editor())
            break;
#endif // #ifdef INGAME_EDITOR

			result = 1;
			return (true);
		}
	case WM_SYSCOMMAND:
		{
#ifdef INGAME_EDITOR
        if (editor())
            break;
#endif // #ifdef INGAME_EDITOR

			// Prevent moving/sizing and power loss in fullscreen mode
			switch (wParam)
			{
			case SC_MOVE:
			case SC_SIZE:
			case SC_MAXIMIZE:
			case SC_MONITORPOWER:
				result = 1;
				return (true);
			}
			return (false);
		}
	case WM_CLOSE:
		{
			Engine.Event.Defer("KERNEL:disconnect");
			Engine.Event.Defer("KERNEL:quit");								 
#ifdef INGAME_EDITOR
        if (editor())
            break;
#endif // #ifdef INGAME_EDITOR

			result = 0;
			return (true);
		}
	case WM_HOTKEY: // prevent 'ding' sounds caused by Alt+key combinations
	case WM_SYSCHAR:
		result = 0;
		return true;

	case WM_CHAR:
		Device.imgui().InputChar(wParam);
		return false;

	case WM_INPUTLANGCHANGE:
		Device.imgui().UpdateInputLang();
		return false;

	case WM_DISPLAYCHANGE:
		InterlockedExchange(&g_monitor_list_dirty, 1);
		return false;
	}

	return (false);
}

//-----------------------------------------------------------------------------
// Name: WndProc()
// Desc: Static msg handler which passes messages to the application class.
//-----------------------------------------------------------------------------
LRESULT CALLBACK WndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	LRESULT result;
	if (Device.on_message(hWnd, uMsg, wParam, lParam, result))
		return (result);

	return (DefWindowProc(hWnd, uMsg, wParam, lParam));
}
#endif // __APPLE__
