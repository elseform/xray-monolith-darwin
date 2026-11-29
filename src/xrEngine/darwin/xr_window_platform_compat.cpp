// Win32-named calls the engine still makes, expressed over the xr_* contract in
// xr_window_platform.h. They are kept so the device, console and ImGui code does
// not change; callers move to the xr_* functions over time.
//
// Coordinates: the platform layer owns one virtual cursor in image pixels, so
// screen and client coordinates are the same space and the conversions are the
// identity. A monitor handle is the 1-based index into the xr_monitor_* list.
#include "xrPlatform_Darwin.h"
#include "xr_window_platform.h"
#include "xr_text_darwin.h"
#include <spawn.h>
#include <cstring>
#include <string>
#include <unistd.h>

extern char** environ;

int ShowCursor(BOOL show)
{
    xr_cursor_show(show != FALSE);
    return show ? 0 : -1;
}

void PostQuitMessage(int) { xr_request_quit(); }

int IsIconic(HWND hwnd) { return xr_window_is_minimized(hwnd) ? 1 : 0; }

HWND SetActiveWindow(HWND hwnd)
{
    xr_window_request_foreground(hwnd);
    return hwnd;
}

int GetCursorPos(POINT* point)
{
    int x = 0, y = 0;
    xr_cursor_get(&x, &y);
    point->x = x;
    point->y = y;
    return 1;
}

int SetCursorPos(int x, int y)
{
    xr_cursor_set(x, y);
    return 1;
}

int ScreenToClient(HWND, POINT*) { return 1; }
int ClientToScreen(HWND, POINT*) { return 1; }
int MapWindowPoints(HWND, HWND, POINT*, unsigned) { return 0; }

int GetClientRect(HWND hwnd, RECT* rect)
{
    int w = 0, h = 0;
    xr_window_get_client_size(hwnd, &w, &h);
    rect->left = 0;
    rect->top = 0;
    rect->right = w;
    rect->bottom = h;
    return 1;
}

int ClipCursor(const RECT* rect)
{
    xr_cursor_confine(rect != nullptr);
    return 1;
}

HMONITOR MonitorFromPoint(POINT point, DWORD)
{
    int primary = 0;
    for (int i = 0, n = xr_monitor_count(); i < n; ++i)
    {
        xr_monitor_info info;
        if (!xr_monitor_get(i, &info))
            continue;
        if (info.primary)
            primary = i;
        if (point.x >= info.x && point.x < info.x + info.width && point.y >= info.y && point.y < info.y + info.height)
            return (HMONITOR)(uintptr_t)(i + 1);
    }
    return (HMONITOR)(uintptr_t)(primary + 1);
}

int GetSystemMetrics(int index)
{
    xr_monitor_info info;
    for (int i = 0, n = xr_monitor_count(); i < n; ++i)
        if (xr_monitor_get(i, &info) && info.primary)
            return (index == SM_CXSCREEN || index == SM_CXFULLSCREEN) ? info.width
                : (index == SM_CYSCREEN || index == SM_CYFULLSCREEN) ? info.height : 0;
    return 0;
}

// Run an external program once at shutdown (g_sLaunchOnExit_app). The Windows
// engine passes an application name and a command line; here the pair is run
// through the shell so quoting in the parameters keeps its meaning.
void xr_launch_on_exit(const char* path, const char* params, const char* working_dir)
{
    std::string command = std::string("'") + path + "' " + (params ? params : "");

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    if (working_dir && working_dir[0])
        posix_spawn_file_actions_addchdir(&actions, working_dir);

    char* const argv[] = {(char*)"/bin/sh", (char*)"-c", (char*)command.c_str(), nullptr};
    pid_t pid = 0;
    posix_spawn(&pid, "/bin/sh", &actions, nullptr, argv, environ);
    posix_spawn_file_actions_destroy(&actions);
}

// ---- keyboard layout, locale and shell (native port) ----------------------------------------------

// A layout handle packs the LANGID into both halves, like a Windows HKL does for
// layouts without a separate device handle; callers only read HIWORD (the language).
HKL GetKeyboardLayout(DWORD)
{
    const uintptr_t langid = xr_text_keyboard_langid();
    return (HKL)((langid << 16) | langid);
}

HKL ActivateKeyboardLayout(HKL layout, unsigned)
{
    HKL previous = GetKeyboardLayout(0);
    if ((uintptr_t)layout == HKL_NEXT)
        xr_text_next_layout();
    return previous;
}

// Only the query the engine makes: the default ANSI code page of a locale as a number.
int GetLocaleInfoA(LCID locale, DWORD type, char* data, int size)
{
    const DWORD wanted = LOCALE_RETURN_NUMBER | LOCALE_IDEFAULTANSICODEPAGE;
    if (type != wanted || !data || size < (int)sizeof(DWORD))
        return 0;
    const DWORD code_page = xr_text_langid_codepage(locale & 0xFFFF);
    memcpy(data, &code_page, sizeof(code_page));
    return (int)sizeof(code_page);
}

// Toggle keys report their state in bit 0, like the Windows call. Num Lock does not
// exist on Mac keyboards and reads as off, which line_edit_control treats as "scroll".
short GetKeyState(int virtual_key)
{
    if (virtual_key == VK_CAPITAL)
        return xr_text_caps_lock_on() ? 1 : 0;
    return 0;
}

// The only live caller opens a web page through "cmd.exe /C start <url>"; the URL (or
// any other target) is handed to the system opener.
HINSTANCE ShellExecute(HWND, const char*, const char* file, const char* params, const char*, int)
{
    std::string target;
    if (params && strstr(params, "http"))
    {
        target = strstr(params, "http");
        target = target.substr(0, target.find_first_of(" \t\r\n"));
    }
    else if (file && file[0] && strcmp(file, "cmd.exe") != 0)
    {
        target = file;
    }
    if (target.empty())
        return (HINSTANCE)(uintptr_t)2; // file not found, as ShellExecute reports

    char* const argv[] = {(char*)"/usr/bin/open", (char*)target.c_str(), nullptr};
    pid_t pid = 0;
    if (posix_spawn(&pid, "/usr/bin/open", nullptr, nullptr, argv, environ) != 0)
        return (HINSTANCE)(uintptr_t)31; // SE_ERR_NOASSOC
    return (HINSTANCE)(uintptr_t)33; // any value above 32 is success
}
