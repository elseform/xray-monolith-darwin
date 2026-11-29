// Native CInput (native port). Replaces Xr_input.cpp (DirectInput) on macOS: it keeps the
// CInput interface and the callbacks that IInputReceiver consumers see, but takes
// its events from the queue the AppKit window layer fills (xr_input_queue_darwin.h)
// instead of DirectInput buffers. The key and button state arrays, the capture
// stack, the press/hold/release sequence per frame and the "mouse stopped" timer
// follow Xr_input.cpp.
//
// Dropped: DirectInput devices and acquisition, XInput (never used by the shipping
// engine), the Alt+F4 and Alt+Tab handling (quit is Cmd+Q through the window
// layer), the DIK_PAUSE one-frame filter (no Pause key on Mac keyboards).
#include "stdafx.h"
#pragma hdrstop

#include "xr_input.h"
#include "IInputReceiver.h"
#include "xr_window_platform.h"
#include "xr_input_queue_darwin.h"
#include "xr_key_map_darwin.h"
#include "xr_text_darwin.h"
#include <vector>

CInput* pInput = NULL;
IInputReceiver dummyController;

ENGINE_API float psMouseSens = 1.f;
ENGINE_API float psMouseSensScale = 1.f;
ENGINE_API float psMouseSensVerticalK = 1.f;
ENGINE_API Flags32 psMouseInvert = {FALSE};

// demonized: configurable buffer sizes for mouse and kb. Kept for the console
// commands; the event queue is unbounded.
int MOUSEBUFFERSIZE = 1024;
int KEYBOARDBUFFERSIZE = 128;

BOOL b_altF4 = FALSE;

#define MOUSE_1 (0xED + 100)
#define MOUSE_8 (0xED + 107)

namespace
{
bool g_exclusive = false;
bool g_have_keyboard = false;
bool g_have_mouse = false;

// The platform queue is shared; each update function drains it into these
// vectors and then processes only its own device.
std::vector<xr_input_event> g_key_events;
std::vector<xr_input_event> g_mouse_events;
}

#define XR_WHEEL_NOTCH 120 // DirectInput reports one wheel notch as 120

static void on_error_dialog(bool before)
{
	if (!pInput || !g_exclusive)
		return;
	if (before)
		pInput->unacquire();
	else
		pInput->acquire(true);
}

// Move the platform queue into the per-device vectors.
static void drain_platform_queue(bool& focus_lost)
{
	xr_input_event event;
	while (xr_input_poll(&event))
	{
		switch (event.type)
		{
		case xr_input_key_down:
		case xr_input_key_up:
			g_key_events.push_back(event);
			break;
		case xr_input_focus_lost:
			focus_lost = true;
			g_key_events.clear();
			g_mouse_events.clear();
			break;
		default:
			g_mouse_events.push_back(event);
			break;
		}
	}
}

CInput::CInput(BOOL bExclusive, int deviceForInit)
{
	g_exclusive = !!bExclusive;

	Log("Starting INPUT device...");

	pDI = NULL;
	pMouse = NULL;
	pKeyboard = NULL;

	mouse_property.mouse_dt = 25;

	ZeroMemory(mouseState, sizeof(mouseState));
	ZeroMemory(KBState, sizeof(KBState));
	ZeroMemory(timeStamp, sizeof(timeStamp));
	ZeroMemory(timeSave, sizeof(timeStamp));
	ZeroMemory(offs, sizeof(offs));

	// Dummy pack: the bottom of the capture stack must exist before any event is delivered.
	iCapture(&dummyController);

	g_have_keyboard = !!(deviceForInit & keyboard_device_key);
	g_have_mouse = !!(deviceForInit & mouse_device_key);
	xr_input_clear();

	Debug.set_on_dialog(&on_error_dialog);

#ifdef ENGINE_BUILD
	Device.seqAppActivate.Add(this);
	Device.seqAppDeactivate.Add(this, REG_PRIORITY_HIGH);
	Device.seqFrame.Add(this, REG_PRIORITY_HIGH);
#endif
}

CInput::~CInput(void)
{
#ifdef ENGINE_BUILD
	Device.seqFrame.Remove(this);
	Device.seqAppDeactivate.Remove(this);
	Device.seqAppActivate.Remove(this);
#endif
	g_have_keyboard = g_have_mouse = false;
	g_key_events.clear();
	g_mouse_events.clear();
}

// There are no devices to acquire; the cursor capture follows activation in the window layer.
void CInput::SetAllAcquire(BOOL) {}
void CInput::SetMouseAcquire(BOOL) {}
void CInput::SetKBDAcquire(BOOL) {}

void CInput::KeyUpdate()
{
	bool focus_lost = false;
	drain_platform_queue(focus_lost);
	if (focus_lost)
		ZeroMemory(KBState, sizeof(KBState));

	std::vector<xr_input_event> events;
	events.swap(g_key_events);

	for (const xr_input_event& e : events)
		if (e.code >= 0 && e.code < COUNT_KB_BUTTONS)
			KBState[e.code] = (e.type == xr_input_key_down);

	if (Device.dwPrecacheFrame == 0)
	{
		for (const xr_input_event& e : events)
		{
			if (e.code < 0 || e.code >= COUNT_KB_BUTTONS)
				continue;
			if (e.type == xr_input_key_down)
				cbStack.back()->IR_OnKeyboardPress(e.code);
			else
				cbStack.back()->IR_OnKeyboardRelease(e.code);
		}

		for (u32 i = 0; i < COUNT_KB_BUTTONS; i++)
			if (KBState[i])
				cbStack.back()->IR_OnKeyboardHold(i);
	}
}

void CInput::resetMouseState()
{
	for (int i = 0; i < COUNT_MOUSE_BUTTONS; i++)
		mouseState[i] = 0;
}

bool CInput::get_dik_name(int dik, LPSTR dest_str, int dest_sz)
{
	const char* name = xr_dik_name(dik);
	if (!name || !name[0] || dest_sz <= 0)
		return false;
	strncpy(dest_str, name, dest_sz - 1);
	dest_str[dest_sz - 1] = 0;
	return true;
}

bool CInput::dik_to_text(int dik, bool shift, bool caps, bool ctrl, bool alt, bool altgr, LPSTR dest, int dest_sz)
{
	if (!dest || dest_sz <= 1)
		return false;
	dest[0] = 0;
	// kVK_ANSI_A is virtual key 0, so test for a mapping rather than a nonzero vk.
	if (!xr_dik_has_vk(dik))
		return false;
	const unsigned vk = xr_dik_to_vk(dik);
	return xr_text_translate_cp1251(vk, shift, caps, ctrl, altgr, dest, dest_sz);
}

BOOL CInput::iGetAsyncKeyState(int dik)
{
	if (dik < COUNT_KB_BUTTONS)
		return !!KBState[dik];
	else if (dik >= MOUSE_1 && dik <= MOUSE_8)
		return iGetAsyncBtnState(dik - MOUSE_1);
	else
		return FALSE; //unknown key ???
}

BOOL CInput::iGetAsyncBtnState(int btn)
{
	if ((btn == 0 || btn == 1) && !!GetSystemMetrics(SM_SWAPBUTTON))
		btn = btn == 0 ? 1 : 0;
	return !!mouseState[btn];
}

void CInput::MouseUpdate()
{
	bool focus_lost = false;
	drain_platform_queue(focus_lost);
	if (focus_lost)
		resetMouseState();

	std::vector<xr_input_event> events;
	events.swap(g_mouse_events);

	if (Device.dwPrecacheFrame)
		return;

	BOOL mouse_prev[COUNT_MOUSE_BUTTONS];
	for (int i = 0; i < COUNT_MOUSE_BUTTONS; i++)
		mouse_prev[i] = mouseState[i];

	const bool bSwitched = !!GetSystemMetrics(SM_SWAPBUTTON);
	auto logical_button = [bSwitched](int b) { return (b == 0 || b == 1) && bSwitched ? 1 - b : b; };

	offs[0] = offs[1] = offs[2] = 0;
	for (const xr_input_event& e : events)
	{
		switch (e.type)
		{
		case xr_input_mouse_move:
			offs[0] += e.dx;
			offs[1] += e.dy;
			if (e.dx)
				timeStamp[0] = dwCurTime;
			if (e.dy)
				timeStamp[1] = dwCurTime;
			break;
		case xr_input_mouse_wheel:
			offs[2] += e.code * XR_WHEEL_NOTCH;
			timeStamp[2] = dwCurTime;
			break;
		case xr_input_mouse_down:
			if (e.code >= 0 && e.code < COUNT_MOUSE_BUTTONS)
			{
				mouseState[e.code] = TRUE;
				cbStack.back()->IR_OnMousePress(logical_button(e.code));
			}
			break;
		case xr_input_mouse_up:
			if (e.code >= 0 && e.code < COUNT_MOUSE_BUTTONS)
			{
				mouseState[e.code] = FALSE;
				cbStack.back()->IR_OnMouseRelease(logical_button(e.code));
			}
			break;
		default:
			break;
		}
	}

	for (int i = 0; i < COUNT_MOUSE_BUTTONS; i++)
		if (mouseState[i] && mouse_prev[i])
			cbStack.back()->IR_OnMouseHold(logical_button(i));

	if (!events.empty())
	{
		if (offs[0] || offs[1])
			cbStack.back()->IR_OnMouseMove(offs[0], offs[1]);
		if (offs[2])
			cbStack.back()->IR_OnMouseWheel(offs[2]);
	}
	else
	{
		if (timeStamp[1] && ((dwCurTime - timeStamp[1]) >= mouse_property.mouse_dt))
			cbStack.back()->IR_OnMouseStop(DIMOFS_Y, timeStamp[1] = 0);
		if (timeStamp[0] && ((dwCurTime - timeStamp[0]) >= mouse_property.mouse_dt))
			cbStack.back()->IR_OnMouseStop(DIMOFS_X, timeStamp[0] = 0);
	}
}

//-------------------------------------------------------
void CInput::iCapture(IInputReceiver* p)
{
	VERIFY(p);
	if (g_have_mouse) MouseUpdate();
	if (g_have_keyboard) KeyUpdate();

	// change focus
	if (!cbStack.empty())
		cbStack.back()->IR_OnDeactivate();
	cbStack.push_back(p);
	cbStack.back()->IR_OnActivate();

	// prepare for _new_ controller
	ZeroMemory(timeStamp, sizeof(timeStamp));
	ZeroMemory(timeSave, sizeof(timeStamp));
	ZeroMemory(offs, sizeof(offs));
}

void CInput::iRelease(IInputReceiver* p)
{
	if (p == cbStack.back())
	{
		cbStack.back()->IR_OnDeactivate();
		cbStack.pop_back();
		IInputReceiver* ir = cbStack.back();
		ir->IR_OnActivate();
	}
	else
	{
		// we are not topmost receiver, so remove the nearest one
		u32 cnt = cbStack.size();
		for (; cnt > 0; --cnt)
			if (cbStack[cnt - 1] == p)
			{
				xr_vector<IInputReceiver*>::iterator it = cbStack.begin();
				std::advance(it, cnt - 1);
				cbStack.erase(it);
				break;
			}
	}
}

void CInput::OnAppActivate(void)
{
	if (CurrentIR())
		CurrentIR()->IR_OnActivate();

	xr_input_clear();
	g_key_events.clear();
	g_mouse_events.clear();
	ZeroMemory(mouseState, sizeof(mouseState));
	ZeroMemory(KBState, sizeof(KBState));
	ZeroMemory(timeStamp, sizeof(timeStamp));
	ZeroMemory(timeSave, sizeof(timeStamp));
	ZeroMemory(offs, sizeof(offs));
}

void CInput::OnAppDeactivate(void)
{
	if (CurrentIR())
		CurrentIR()->IR_OnDeactivate();

	xr_input_clear();
	g_key_events.clear();
	g_mouse_events.clear();
	ZeroMemory(mouseState, sizeof(mouseState));
	ZeroMemory(KBState, sizeof(KBState));
	ZeroMemory(timeStamp, sizeof(timeStamp));
	ZeroMemory(timeSave, sizeof(timeStamp));
	ZeroMemory(offs, sizeof(offs));
}

void CInput::DeactivateSoft()
{
	if (CurrentIR())
		CurrentIR()->IR_OnDeactivate();

	ZeroMemory(mouseState, sizeof(mouseState));
	ZeroMemory(KBState, sizeof(KBState));
	ZeroMemory(timeStamp, sizeof(timeStamp));
	ZeroMemory(timeSave, sizeof(timeStamp));
	ZeroMemory(offs, sizeof(offs));
}

void CInput::OnFrame(void)
{
	PROF_EVENT("CInput::OnFrame");
	RDEVICE.Statistic->Input.Begin();
	dwCurTime = RDEVICE.TimerAsync_MMT();
	if (g_have_keyboard) KeyUpdate();
	if (g_have_mouse) MouseUpdate();
	RDEVICE.Statistic->Input.End();
}

IInputReceiver* CInput::CurrentIR()
{
	if (cbStack.size())
		return cbStack.back();
	else
		return NULL;
}

// "Unacquire" gives the cursor back (error dialogs); "acquire" takes it again. The
// engine always draws its own cursor, so the hardware one is hidden and confined
// whenever the game has the input; the cooperative level (exclusive or not) only
// decides whether the console restores the cursor position.
void CInput::unacquire()
{
	xr_cursor_confine(false);
	xr_cursor_show(true);
}

void CInput::acquire(const bool&)
{
	xr_cursor_show(false);
	xr_cursor_confine(true);
}

void CInput::exclusive_mode(const bool& exclusive)
{
	g_exclusive = exclusive;
	unacquire();
	acquire(exclusive);
}

bool CInput::get_exclusive_mode()
{
	return g_exclusive;
}

// Force feedback is not implemented on the shipping engine either.
void CInput::feedback(u16, u16, float)
{
}
