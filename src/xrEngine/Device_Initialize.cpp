#include "stdafx.h"
#ifdef __APPLE__
#include "xr_window_platform.h"
#endif
#include "resource.h"
#include "dedicated_server_only.h"

#ifdef INGAME_EDITOR
# include "../include/editor/ide.hpp"
# include "engine_impl.hpp"
#endif // #ifdef INGAME_EDITOR

#ifdef __APPLE__
extern void xr_device_install_window_callbacks();
#else
extern LRESULT CALLBACK WndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
#endif

#ifdef INGAME_EDITOR
void CRenderDevice::initialize_editor()
{
    m_editor_module = LoadLibrary("editor.dll");
    if (!m_editor_module)
    {
        Msg("! cannot load library \"editor.dll\"");
        return;
    }

    m_editor_initialize = (initialize_function_ptr)GetProcAddress(m_editor_module, "initialize");
    VERIFY(m_editor_initialize);

    m_editor_finalize = (finalize_function_ptr)GetProcAddress(m_editor_module, "finalize");
    VERIFY(m_editor_finalize);

    m_engine = xr_new<engine_impl>();
    m_editor_initialize(m_editor, m_engine);
    VERIFY(m_editor);

    m_hWnd = m_editor->view_handle();
    VERIFY(m_hWnd != INVALID_HANDLE_VALUE);
}
#endif // #ifdef INGAME_EDITOR

PROTECT_API void CRenderDevice::Initialize()
{
	Log("Initializing Engine...");
	TimerGlobal.Start();
	TimerMM.Start();

#ifdef INGAME_EDITOR
    if (Core.ParamsData.test(ECoreParams::editor))
        initialize_editor();
#endif // #ifdef INGAME_EDITOR

	// Unless a substitute hWnd has been specified, create a window to render into
#ifdef __APPLE__
	if (m_hWnd == NULL)
	{
		xr_device_install_window_callbacks();
		xr_window_desc desc = {};
		desc.title = "S.T.A.L.K.E.R.: Anomaly";
		desc.mode = xr_window_mode_windowed;
		desc.monitor = -1;
		desc.render_width = 640;
		desc.render_height = 480;
		m_hWnd = xr_window_create(&desc);
		R_ASSERT(m_hWnd);
	}

	// Save window properties (the window has no frame style or bounds of its own to read back)
	m_dwWindowStyle = 0;
	{
		int w = 0, h = 0;
		xr_window_get_client_size(m_hWnd, &w, &h);
		m_rcWindowBounds.left = 0;
		m_rcWindowBounds.top = 0;
		m_rcWindowBounds.right = w;
		m_rcWindowBounds.bottom = h;
		m_rcWindowClient = m_rcWindowBounds;
	}
#else
	if (m_hWnd == NULL)
	{
		const char* wndclass = "_XRAY_1.5";

		// Register the windows class
		HINSTANCE hInstance = (HINSTANCE)GetModuleHandle(0);
		WNDCLASS wndClass = {
			0, WndProc, 0, 0, hInstance,
			LoadIcon(hInstance, MAKEINTRESOURCE(IDI_ICON1)),
			LoadCursor(NULL, IDC_ARROW),
			(HBRUSH)GetStockObject(BLACK_BRUSH),
			NULL, wndclass
		};
		RegisterClass(&wndClass);

		// Set the window's initial style
		m_dwWindowStyle = WS_BORDER | WS_DLGFRAME;

		// Set the window's initial width
		RECT rc;
		SetRect(&rc, 0, 0, 640, 480);
		AdjustWindowRect(&rc, m_dwWindowStyle, FALSE);

		// Create the render window
		m_hWnd = CreateWindowEx(WS_EX_TOPMOST,
		                        wndclass, "S.T.A.L.K.E.R.: Anomaly", m_dwWindowStyle,
		                        /*rc.left, rc.top, */CW_USEDEFAULT, CW_USEDEFAULT,
		                        (rc.right - rc.left), (rc.bottom - rc.top), 0L,
		                        0, hInstance, 0L);
	}

	// Save window properties
	m_dwWindowStyle = GetWindowLong(m_hWnd, GWL_STYLE);
	GetWindowRect(m_hWnd, &m_rcWindowBounds);
	GetClientRect(m_hWnd, &m_rcWindowClient);
#endif

	/*
	if (strstr(lpCmdLine,"-gpu_sw")!=NULL) HW.Caps.bForceGPU_SW = TRUE;
	else HW.Caps.bForceGPU_SW = FALSE;
	if (strstr(lpCmdLine,"-gpu_nopure")!=NULL) HW.Caps.bForceGPU_NonPure = TRUE;
	else HW.Caps.bForceGPU_NonPure = FALSE;
	if (strstr(lpCmdLine,"-gpu_ref")!=NULL) HW.Caps.bForceGPU_REF = TRUE;
	else HW.Caps.bForceGPU_REF = FALSE;
	*/

	Device.seqAppStart.Add(&m_imgui);
	Device.seqAppEnd.Add(&m_imgui);
}
