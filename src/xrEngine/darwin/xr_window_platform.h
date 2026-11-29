#pragma once
// macOS: the platform seam between the engine and the native window/input
// layer. native port codes against this contract; native port implements it on AppKit.
//
// Two groups:
//  * the xr_* functions, the native contract (window, event pump, cursor,
//    monitors, launch hook);
//  * Win32-named functions the engine still calls (cursor, client-rectangle,
//    keyboard-layout and locale queries). They are thin wrappers over the same
//    layer and are removed as their callers move to the xr_* calls.
// xr_window_platform_stub.cpp defines every function with an aborting body that
// names the missing call, so an integrated link succeeds and fails loudly at run
// time instead of running with silent stubs. native port replaces the stub file.
// Functions run on the main thread unless explicitly documented otherwise.
#include <cstdint>
#include <cstddef>
#include <string>

// Opaque window handle; the Win32-shaped code keeps passing it as HWND.
// Monitors are addressed by index into the list xr_monitor_get() reports.
typedef void* xr_window_t;

enum xr_window_mode
{
    xr_window_mode_windowed = 0, // titled, closable, not resizable
    xr_window_mode_borderless = 1, // covers the whole screen, no native full screen
    xr_window_mode_fullscreen = 2, // native macOS full screen (Game Mode)
    xr_window_mode_editor = 3, // titled, resizable, no aspect lock; metal view fills the content view
};

struct xr_input_event;

struct xr_window_desc
{
    const char* title;
    xr_window_mode mode;
    int monitor; // index; -1 means the primary screen
    int render_width; // image size in pixels (16:9 or 16:10); 0 means choose from the monitor
    int render_height;
};

struct xr_monitor_info
{
    char name[128];
    int x, y; // origin in screen pixels
    int width, height; // native pixel size
    float refresh_hz; // maximum frames per second the screen reports
    float backing_scale; // pixels per point
    int safe_top; // pixels of the top edge unusable (notch), 0 when none
    bool primary;
};

// Callbacks run from xr_pump_events() on the main thread. Any may be null.
struct xr_window_callbacks
{
    void (*on_activate)(bool active, bool minimized); // key-window or app activation
    void (*on_close)(); // window close requested
    void (*on_text)(uint32_t character); // translated character (CP1251 or Unicode as the caller expects)
    void (*on_input_language_changed)(); // text input source changed
    void (*on_display_change)(); // screens or their arrangement changed
    void (*on_resize)(int pixel_width, int pixel_height, float backing_scale); // settled size
    void (*on_input)(const xr_input_event* event); // copy of each queued input event; game leaves null
};

// Application life cycle: xr_platform_init() creates the NSApplication before the
// engine starts, xr_platform_shutdown() tears it down after it returns.
void xr_platform_init(int argc, char** argv);
void xr_platform_shutdown();
bool xr_platform_ready();

xr_window_t xr_window_create(const xr_window_desc* desc);
void xr_window_destroy(xr_window_t window);
void xr_window_set_callbacks(const xr_window_callbacks* callbacks);
void xr_window_set_mode(xr_window_t window, xr_window_mode mode, int monitor);
// Size of the rendered image in pixels; the window keeps covering its screen in the borderless and full-screen modes.
void xr_window_set_render_size(xr_window_t window, int width, int height);
// Top-left of the window in the current screen's backing pixels (Win32-style origin).
void xr_window_set_origin(xr_window_t window, int x, int y);
void xr_window_get_origin(xr_window_t window, int* x, int* y);
bool xr_window_is_minimized(xr_window_t window);
// Client rectangle of the rendered image in pixels, origin at (0, 0).
void xr_window_get_client_size(xr_window_t window, int* width, int* height);
float xr_window_get_backing_scale(xr_window_t window);
// Request that the application and window become frontmost (SetForegroundWindow).
void xr_window_request_foreground(xr_window_t window);
// NSView* the renderer's swap chain attaches to (the HWND of CreateSwapChainForHwnd).
// Thread-safe startup token: a prepared frame from the current geometry can reveal
// the game and close the separate splash. Readiness is delivered on the main thread.
std::uint64_t xr_window_startup_frame_token();
void xr_window_startup_frame_ready(std::uint64_t token);

void* xr_window_get_view(xr_window_t window);
void xr_window_set_title(xr_window_t window, const char* title);

// True when this process was started with Metal GPU capture support (MTL_CAPTURE_ENABLED=1).
bool xr_metal_capture_available();
// Asks DXMT to capture the next frame; `message` says what happened or why it cannot.
bool xr_capture_frame_request(std::string& message);

// Drain the AppKit event queue and deliver queued events. The full pump also
// runs the activation and input paths; the light pump (level loading) drains
// the queue and only records activate, close and display-change flags.
// Calls from loading workers return immediately, leaving all AppKit work to
// the main thread; they never wait for main-thread dispatch.
void xr_pump_events();
void xr_pump_events_light();

// Cursor: one virtual cursor in image pixel coordinates, clamped to the image.
void xr_cursor_show(bool visible);
void xr_cursor_confine(bool confined);
void xr_cursor_get(int* x, int* y);
void xr_cursor_set(int x, int y);
// Hardware pointer in the content view, top-left origin, backing pixels (ImGui DisplaySize).
void xr_pointer_get(int* x, int* y);

// Quit request (PostQuitMessage): xr_pump_events() keeps running until it is set.
void xr_request_quit();
bool xr_quit_requested();

int xr_monitor_count();
bool xr_monitor_get(int index, xr_monitor_info* info);

// Process-exit launch hook (g_sLaunchOnExit_app): run once at shutdown.
void xr_launch_on_exit(const char* path, const char* params, const char* working_dir);

typedef void* HKL;
typedef uint32_t LCID;
typedef void* HMONITOR_T;

#define HKL_NEXT 1
#define MB_PRECOMPOSED 0x00000001
#define SORT_DEFAULT 0
#define LOCALE_RETURN_NUMBER 0x20000000
#define LOCALE_IDEFAULTANSICODEPAGE 0x00001004
#define MONITOR_DEFAULTTOPRIMARY 0x00000001
#define MAKELCID(lgid, srtid) ((uint32_t)((((uint32_t)((uint16_t)(srtid))) << 16) | ((uint32_t)((uint16_t)(lgid)))))
#ifndef HIWORD
#define HIWORD(l) ((uint16_t)((((uintptr_t)(l)) >> 16) & 0xffff))
#endif

#define WA_INACTIVE 0
#define WA_ACTIVE 1
#ifndef LOWORD
#define LOWORD(l) ((uint16_t)(((uintptr_t)(l)) & 0xffff))
#endif
#define MAKEWPARAM(lo, hi) ((uintptr_t)(((uint16_t)(lo)) | (((uintptr_t)(uint16_t)(hi)) << 16)))

#define SM_CXSCREEN 0
#define SM_CYSCREEN 1
#define SM_CXFULLSCREEN 16
#define SM_CYFULLSCREEN 17
#define SM_SWAPBUTTON 23
int GetSystemMetrics(int index);
#define SW_SHOW 5
HINSTANCE ShellExecute(HWND hwnd, const char* verb, const char* file, const char* params, const char* dir, int show);
short GetKeyState(int virtual_key);
int ShowCursor(BOOL show);
void PostQuitMessage(int exit_code);
int IsIconic(HWND hwnd);
HWND SetActiveWindow(HWND hwnd);
int GetCursorPos(POINT* point);
int SetCursorPos(int x, int y);
int ScreenToClient(HWND hwnd, POINT* point);
int ClientToScreen(HWND hwnd, POINT* point);
int GetClientRect(HWND hwnd, RECT* rect);
int MapWindowPoints(HWND from, HWND to, POINT* points, unsigned count);
int ClipCursor(const RECT* rect);
HMONITOR MonitorFromPoint(POINT point, DWORD flags);
HKL GetKeyboardLayout(DWORD thread);
HKL ActivateKeyboardLayout(HKL layout, unsigned flags);
int GetLocaleInfoA(LCID locale, DWORD type, char* data, int size);
