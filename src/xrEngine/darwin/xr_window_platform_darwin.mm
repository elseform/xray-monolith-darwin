// AppKit implementation of the platform seam (xr_window_platform.h), native port.
//
// One NSWindow holds a black container view; inside it a layer-backed
// CAMetalLayer view of exactly the active render size is centred, so any screen
// shape gets black bars and the renderer's swap chain attaches to the inner view
// (xr_window_get_view). The engine loop polls AppKit from xr_pump_events() on the
// main thread; key, mouse and wheel events go to the queue in
// xr_input_queue_darwin.h, activation, close, text and display changes go to the
// registered callbacks.
//
// Not covered here: the Win32-named locale/keyboard-layout functions (native port), the
// text layer for CP1251 (native port) and the CInput consumer (native port).
#import <Cocoa/Cocoa.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <Metal/Metal.h>
#import <GameController/GameController.h>
#import <QuartzCore/CAMetalLayer.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <algorithm>
#include <cmath>

// The Win32 shim typedefs BOOL as int32_t and defines interface; keep both apart from Objective-C.
#define BOOL XRWinBOOL
#include "xrPlatform_Darwin.h"
#include "xr_window_platform.h"
#undef BOOL
#undef interface // the shim defines it as struct, which breaks @interface
#include "xr_input_queue_darwin.h"
#include "xr_key_map_darwin.h"
#include "xr_function_keys.h"
#include "launcher/xr_app_settings.h"

#include "xr_startup_progress.h"
#include "xr_startup_transition.h"
#include "xr_display_modes.h"
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>
#include <fcntl.h>
#include <cmath>
#include <cstdio>
#include <deque>
#include <mutex>
#include <limits>
#include <dlfcn.h>
#include "winemetal_host.h"

// ---------------------------------------------------------------- state

namespace
{
const NSUInteger kStyleWindowed = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable;
const NSUInteger kStyleEditor = kStyleWindowed | NSWindowStyleMaskResizable;

// Device-dependent modifier bits (IOKit/hidsystem/IOLLEvent.h NX_DEVICE*), as in key_dump.mm.
const NSUInteger kLCtl = 0x0001, kLShift = 0x0002, kRShift = 0x0004,
    kLCmd = 0x0008, kRCmd = 0x0010, kLAlt = 0x0020, kRAlt = 0x0040, kRCtl = 0x2000;

xr_window_callbacks g_callbacks = {};
std::deque<xr_input_event> g_queue;
// Level load captures input on a TBB worker while loading pumps still edit the queue.
static std::mutex g_queue_lock;
bool g_quit = false;
bool g_light_pump = false;
// Events recorded during a light pump, delivered at the next full pump.
bool g_pending_activate = false, g_pending_active = false, g_pending_minimized = false;
bool g_pending_close = false, g_pending_display = false;

int g_render_w = 0, g_render_h = 0;
xr_window_mode g_mode = xr_window_mode_windowed;
bool g_in_fullscreen = false;
bool g_fullscreen_pending = false; // toggleFullScreen: issued, notification not received yet
bool g_fullscreen_deferred = false; // startup entry waits for the full event loop
bool g_startup_transition_pending = false;
bool g_servicing_startup_transition = false;
std::atomic<bool> g_observe_startup_frames{false};
std::atomic<unsigned long long> g_startup_generation{0};
bool g_startup_frame_ready = false;
bool g_startup = true; // ends at the first full pump for this window
bool g_foreground_pending = false; // explicit foreground request awaiting activation/transition
int g_monitor = -1;
bool g_key = false; // the window is key
bool g_minimized = false;

// Virtual cursor in image pixels.
int g_cursor_x = 0, g_cursor_y = 0;
bool g_cursor_visible = true;
bool g_cursor_confined = false;
bool g_cursor_hidden_now = false;
bool g_cursor_associated = true;
// A failed anchor or association is retried on every full pump; reported once.
bool g_capture_retry = false;

float g_wheel_accum = 0.f;
NSUInteger g_modifier_state = 0; // device-dependent modifier bits currently down
bool g_keys_down[256] = {};

IOPMAssertionID g_sleep_assertion = 0;
}

@interface XRWindow : NSWindow
@end
@interface XRMetalView : NSView
@end
@interface XRContainerView : NSView
- (void)layoutImage;
- (void)mouseButton:(NSEvent*)e down:(BOOL)down;
- (void)mouseMotion:(NSEvent*)e;
@end
@class XRDelegate;
static XRWindow* g_window = nil;

// Function-row mode follows actual game-window focus, independent of cached flags.
static bool game_window_focused()
{
    return g_window && g_window.isKeyWindow && NSApp.isActive && !g_window.isMiniaturized;
}

static XRContainerView* g_container = nil;
static XRMetalView* g_metal_view = nil;
static XRDelegate* g_delegate = nil;

static void push_event(xr_input_event_type type, int code = 0, int dx = 0, int dy = 0)
{
    xr_input_event ev{type, code, dx, dy};
    {
        std::lock_guard<std::mutex> lock(g_queue_lock);
        g_queue.push_back(ev);
    }
    if (g_callbacks.on_input)
        g_callbacks.on_input(&ev);
}

bool xr_input_poll(xr_input_event* event)
{
    std::lock_guard<std::mutex> lock(g_queue_lock);
    if (g_queue.empty())
        return false;
    *event = g_queue.front();
    g_queue.pop_front();
    return true;
}

void xr_input_clear()
{
    std::lock_guard<std::mutex> lock(g_queue_lock);
    g_queue.clear();
}

// ---------------------------------------------------------------- helpers

static NSScreen* screen_for_index(int index)
{
    NSArray<NSScreen*>* screens = NSScreen.screens;
    if (index >= 0 && index < (int)screens.count)
        return screens[index];
    return screens.count ? screens[0] : NSScreen.mainScreen;
}

static NSScreen* current_screen()
{
    if (g_window && g_window.screen)
        return g_window.screen;
    return screen_for_index(g_monitor);
}

static float screen_scale(NSScreen* screen) { return screen ? (float)screen.backingScaleFactor : 1.f; }

static void native_pixel_size(NSScreen* screen, int* w, int* h)
{
    const float scale = screen_scale(screen);
    *w = (int)lround(screen.frame.size.width * scale);
    *h = (int)lround(screen.frame.size.height * scale);
    NSNumber* number = screen.deviceDescription[@"NSScreenNumber"];
    if (number)
    {
        CGDisplayModeRef mode = CGDisplayCopyDisplayMode((CGDirectDisplayID)number.unsignedIntValue);
        if (mode)
        {
            // The panel's real pixel grid, not the scaled "looks like" size.
            *w = (int)CGDisplayModeGetPixelWidth(mode);
            *h = (int)CGDisplayModeGetPixelHeight(mode);
            CGDisplayModeRelease(mode);
        }
    }
}

// Largest supported (16:9 or 16:10) size that fits the usable (below-notch) pixel grid.
static void default_render_size(NSScreen* screen, int* w, int* h)
{
    int nw = 0, nh = 0;
    native_pixel_size(screen, &nw, &nh);
    unsigned safe_top = 0;
    if (screen)
    {
        if (@available(macOS 12.0, *))
            safe_top = (unsigned)std::max(0L, lround(screen.safeAreaInsets.top * screen_scale(screen)));
    }
    unsigned usable_w = 0, usable_h = 0, fit_w = 0, fit_h = 0;
    xr_darwin_usable_size(nw > 0 ? (unsigned)nw : 0u, nh > 0 ? (unsigned)nh : 0u, safe_top, usable_w, usable_h);
    xr_darwin_fit_supported_aspect(usable_w, usable_h, fit_w, fit_h);
    *w = (int)fit_w;
    *h = (int)fit_h;
}

// ---------------------------------------------------------------- DXMT host state

// DXMT's native wsi layer reads the window, screens and activation state from a block
// in winemetal.dylib (winemetal_host.h). The library may not be loaded (the platform
// layer also runs without DXMT), so the entry points are looked up lazily.
namespace
{
struct HostApi
{
    void (*begin)() = nullptr;
    WMTHostWsiState* (*state)() = nullptr;
    void (*end)() = nullptr;
    void (*foreground)(bool) = nullptr;
    void (*minimized)(bool) = nullptr;
    bool resolved = false;
} g_host;
}

static bool host_api_resolve()
{
    if (g_host.resolved)
        return true;
    g_host.begin = (void (*)())dlsym(RTLD_DEFAULT, "WMTHostWsiBeginUpdate");
    g_host.state = (WMTHostWsiState * (*)()) dlsym(RTLD_DEFAULT, "WMTHostWsiMutableState");
    g_host.end = (void (*)())dlsym(RTLD_DEFAULT, "WMTHostWsiEndUpdate");
    g_host.foreground = (void (*)(bool))dlsym(RTLD_DEFAULT, "WMTHostWsiSetForeground");
    g_host.minimized = (void (*)(bool))dlsym(RTLD_DEFAULT, "WMTHostWsiSetMinimized");
    g_host.resolved = g_host.begin && g_host.state && g_host.end && g_host.foreground && g_host.minimized;
    return g_host.resolved;
}

static void publish_host_state()
{
    if (!host_api_resolve())
        return;

    g_host.begin();
    WMTHostWsiState* state = g_host.state();
    state->version = WMT_HOST_WSI_VERSION;

    NSArray<NSScreen*>* screens = NSScreen.screens;
    int count = (int)screens.count;
    if (count > WMT_HOST_MAX_MONITORS)
        count = WMT_HOST_MAX_MONITORS;
    state->monitor_count = count;
    for (int i = 0; i < count; ++i)
    {
        xr_monitor_info info;
        xr_monitor_get(i, &info);
        WMTHostMonitor& m = state->monitors[i];
        snprintf(m.name, sizeof(m.name), "%s", info.name);
        m.x = info.x;
        m.y = info.y;
        m.width = info.width;
        m.height = info.height;
        m.refresh_hz = info.refresh_hz;
        m.backing_scale = info.backing_scale;
        m.primary = info.primary ? 1 : 0;
    }

    WMTHostWindow& w = state->window;
    w.view = g_metal_view ? (__bridge void*)g_metal_view : nullptr;
    w.width = g_render_w;
    w.height = g_render_h;
    w.backing_scale = g_window ? (float)g_window.backingScaleFactor : 1.f;
    w.monitor_index = 0;
    if (g_window && g_window.screen)
    {
        NSUInteger at = [screens indexOfObject:g_window.screen];
        if (at != NSNotFound && (int)at < count)
            w.monitor_index = (int32_t)at;
    }
    g_host.end();
    g_host.foreground(g_key);
    g_host.minimized(g_minimized);
}

// Raw callbacks run on a serial device queue. Only this accumulator crosses threads;
// AppKit state, virtual cursor and the engine event queue remain main-thread owned.
namespace
{
struct RawMotion
{
    std::mutex mutex;
    unsigned long long generation = 0;
    bool enabled = false;
    double x = 0, y = 0;

    unsigned long long reset(bool active)
    {
        std::lock_guard<std::mutex> lock(mutex);
        enabled = active;
        x = y = 0;
        return ++generation;
    }
    void add(unsigned long long token, double dx, double dy)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!enabled || token != generation || !std::isfinite(dx) || !std::isfinite(dy)) return;
        // One raw unit becomes one engine motion unit. GCMouse Y points up;
        // the engine's DirectInput-style Y points down. Never apply backing scale.
        const double limit = std::numeric_limits<int>::max() / 4;
        x = std::clamp(x + dx, -limit, limit);
        y = std::clamp(y - dy, -limit, limit);
    }
    void drain(int& dx, int& dy)
    {
        std::lock_guard<std::mutex> lock(mutex);
        dx = (int)x; dy = (int)y;
        x -= dx; y -= dy;
    }
} g_raw_motion;
NSMutableArray<GCMouse*>* g_mice;
NSMutableArray* g_mouse_observers;
dispatch_queue_t g_mouse_queue;
bool g_raw_requested = false;
unsigned long long g_mouse_lifecycle = 0;
int g_motion_state = -1;
double g_motion_rest_x = 0, g_motion_rest_y = 0;
bool g_backend_reported = false;
}

static void discard_motion()
{
    g_motion_rest_x = g_motion_rest_y = 0;
    std::lock_guard<std::mutex> lock(g_queue_lock);
    g_queue.erase(std::remove_if(g_queue.begin(), g_queue.end(),
        [](const xr_input_event& e) { return e.type == xr_input_mouse_move; }), g_queue.end());
}

// 0 inactive, 1 ordinary pointer, 2 captured AppKit, 3 captured raw, 4 loading.
static int motion_source()
{
    if (!g_window || !g_key || g_minimized) return 0;
    if (g_light_pump) return 4;
    if (!g_cursor_confined) return 1;
    return g_raw_requested && g_mice.count ? 3 : 2;
}

static void refresh_motion_source(bool force = false)
{
    const int state = motion_source();
    if (force || state != g_motion_state)
    {
        g_motion_state = state;
        discard_motion();
        const auto token = g_raw_motion.reset(state == 3);
        for (GCMouse* mouse in g_mice)
        {
            mouse.mouseInput.mouseMovedHandler = state == 3 ? ^(GCMouseInput*, float dx, float dy) {
                g_raw_motion.add(token, dx, dy);
            } : (GCMouseMoved)nil;
        }
    }
}

static void attach_mouse(GCMouse* mouse)
{
    if (!mouse.mouseInput || [g_mice containsObject:mouse]) return;
    mouse.handlerQueue = g_mouse_queue;
    [g_mice addObject:mouse];
    refresh_motion_source(true);
}

static void detach_mouse(GCMouse* mouse)
{
    mouse.mouseInput.mouseMovedHandler = nil;
    [g_mice removeObjectIdenticalTo:mouse];
    refresh_motion_source(true);
}

static void start_raw_mouse()
{
    const char* value = getenv("DARWIN_RAW_MOUSE");
    g_raw_requested = value && !strcmp(value, "1");
    g_mice = [NSMutableArray new];
    g_mouse_observers = [NSMutableArray new];
    g_mouse_queue = dispatch_queue_create("com.elseform.AnomalyDXMT.mouse", DISPATCH_QUEUE_SERIAL);
    const auto lifecycle = ++g_mouse_lifecycle;
    if (g_raw_requested)
    {
        NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
        [g_mouse_observers addObject:[center addObserverForName:GCMouseDidConnectNotification object:nil
            queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification* note) { if (lifecycle == g_mouse_lifecycle) attach_mouse(note.object); }]];
        [g_mouse_observers addObject:[center addObserverForName:GCMouseDidDisconnectNotification object:nil
            queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification* note) { if (lifecycle == g_mouse_lifecycle) detach_mouse(note.object); }]];
        for (GCMouse* mouse in GCMouse.mice) attach_mouse(mouse);
    }
    refresh_motion_source(true);
    if (!g_backend_reported)
    {
        g_backend_reported = true;
        char report[192];
        snprintf(report, sizeof(report), "[input] startup mouse backend: %s; raw requested=%s; devices=%lu; AppKit fallback available",
            g_raw_requested && g_mice.count ? "GCMouse" : "AppKit", g_raw_requested ? "on" : "off", (unsigned long)g_mice.count);
        xr_startup_trace(report);
    }
}

static void stop_raw_mouse()
{
    ++g_mouse_lifecycle;
    for (id observer in g_mouse_observers) [NSNotificationCenter.defaultCenter removeObserver:observer];
    [g_mouse_observers removeAllObjects];
    g_raw_motion.reset(false);
    for (GCMouse* mouse in g_mice) mouse.mouseInput.mouseMovedHandler = nil;
    [g_mice removeAllObjects];
    // Old callbacks contain only a generation token; they cannot touch a window.
    g_motion_state = -1;
    discard_motion();
}

static void clamp_cursor();

static void deliver_motion(int dx, int dy)
{
    if (!dx && !dy) return;
    g_cursor_x += dx;
    g_cursor_y += dy;
    clamp_cursor();
    push_event(xr_input_mouse_move, 0, dx, dy);
}

// ---------------------------------------------------------------- cursor

static void clamp_cursor()
{
    if (g_cursor_x < 0) g_cursor_x = 0;
    if (g_cursor_y < 0) g_cursor_y = 0;
    if (g_cursor_x > g_render_w) g_cursor_x = g_render_w;
    if (g_cursor_y > g_render_h) g_cursor_y = g_render_h;
}

// Detaching freezes the system pointer at its current desktop location. After
// switching apps that location may belong to another window, which keeps AppKit
// clicks/wheel (and device delivery) outside the game even though it has keyboard
// focus. Anchor inside the render view each time capture is acquired.
static CGError anchor_hardware_cursor()
{
    NSView* view = g_metal_view ?: g_container;
    if (!g_window || !view || NSIsEmptyRect(view.bounds)) return kCGErrorInvalidOperation;
    const NSPoint local = NSMakePoint(NSMidX(view.bounds), NSMidY(view.bounds));
    const NSPoint desktop = [g_window convertPointToScreen:[view convertPoint:local toView:nil]];
    // AppKit uses bottom-left desktop points; Quartz uses top-left main-display
    // points. Neither coordinate is a render pixel or a Retina backing pixel.
    NSScreen* primary = NSScreen.screens.firstObject;
    if (!primary) return kCGErrorInvalidOperation;
    return CGWarpMouseCursorPosition(CGPointMake(desktop.x, NSMaxY(primary.frame) - desktop.y));
}

// The hardware cursor is hidden and detached from motion while the game window
// has focus and either the engine hid the cursor or confined it; otherwise it is
// restored, so the cursor never stays hidden over another window.
static void update_hardware_cursor(bool force_anchor = false)
{
    refresh_motion_source();
    const bool focused = g_key && !g_minimized;
    const bool want_hidden = focused && (!g_cursor_visible || g_cursor_confined);
    const bool want_associated = !(focused && g_cursor_confined);

    if (want_hidden != g_cursor_hidden_now)
    {
        if (want_hidden)
            CGDisplayHideCursor(kCGNullDirectDisplay);
        else
            CGDisplayShowCursor(kCGNullDirectDisplay);
        g_cursor_hidden_now = want_hidden;
    }
    if (!force_anchor && want_associated == g_cursor_associated)
    {
        g_capture_retry = false;
        return;
    }
    if (!want_associated)
    {
        const CGError warp = anchor_hardware_cursor();
        if (warp != kCGErrorSuccess)
        {
            if (!g_capture_retry)
            {
                char report[128];
                snprintf(report, sizeof(report), "[input] cursor anchor failed (%d); capture retried each frame", (int)warp);
                xr_startup_note(report);
            }
            g_capture_retry = true;
            return;
        }
    }
    const CGError result = CGAssociateMouseAndMouseCursorPosition(want_associated);
    if (result == kCGErrorSuccess)
    {
        g_cursor_associated = want_associated;
        if (g_capture_retry)
            xr_startup_note("[input] cursor capture state recovered");
        g_capture_retry = false;
        return;
    }
    if (!g_capture_retry)
    {
        char report[128];
        snprintf(report, sizeof(report), "[input] cursor association failed (%d); retried each frame", (int)result);
        xr_startup_note(report);
    }
    g_capture_retry = true;
}

// ---------------------------------------------------------------- callbacks

static void deliver_activate(bool active, bool minimized)
{
    if (g_light_pump)
    {
        g_pending_activate = true;
        g_pending_active = active;
        g_pending_minimized = minimized;
        return;
    }
    if (g_callbacks.on_activate)
        g_callbacks.on_activate(active, minimized);
}

static void deliver_close()
{
    if (g_light_pump)
    {
        g_pending_close = true;
        return;
    }
    if (g_callbacks.on_close)
        g_callbacks.on_close();
}

static void deliver_display_change()
{
    if (g_light_pump)
    {
        g_pending_display = true;
        return;
    }
    if (g_callbacks.on_display_change)
        g_callbacks.on_display_change();
}

static void deliver_resize()
{
    publish_host_state();
    if (g_callbacks.on_resize && g_render_w > 0)
        g_callbacks.on_resize(g_render_w, g_render_h, screen_scale(current_screen()));
}

static void release_input_state()
{
    for (int vk = 0; vk < 256; ++vk)
        g_keys_down[vk] = false;
    g_modifier_state = 0;
    g_wheel_accum = 0.f;
    push_event(xr_input_focus_lost);
}

// ---------------------------------------------------------------- views

static void finish_startup_handoff();
static void invalidate_startup_frame()
{
    g_startup_frame_ready = false;
    ++g_startup_generation;
}

@implementation XRMetalView
- (CALayer*)makeBackingLayer
{
    CAMetalLayer* layer = [CAMetalLayer layer];
    layer.device = MTLCreateSystemDefaultDevice();
    layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    layer.framebufferOnly = YES;
    layer.opaque = YES;
    layer.backgroundColor = CGColorGetConstantColor(kCGColorBlack);
    return layer;
}
- (BOOL)wantsUpdateLayer { return YES; }
- (BOOL)acceptsFirstResponder { return NO; }
- (NSView*)hitTest:(NSPoint)point { return nil; } // input goes to the container
@end

@implementation XRContainerView
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)isOpaque { return YES; }
- (BOOL)wantsUpdateLayer { return YES; }
- (void)updateLayer { self.layer.backgroundColor = CGColorGetConstantColor(kCGColorBlack); }
- (BOOL)acceptsFirstMouse:(NSEvent*)e { return YES; }

// Command keys are bindable game input. While this view owns keyboard focus,
// deliver their combinations before AppKit can consume menu accelerators.
// System-owned shortcuts such as Cmd+Tab still stay with macOS.
- (BOOL)performKeyEquivalent:(NSEvent*)e
{
    if (e.type == NSEventTypeKeyDown && self.window.firstResponder == self &&
        (e.modifierFlags & NSEventModifierFlagCommand) && xr_vk_to_dik(e.keyCode))
    {
        [self keyDown:e];
        return YES;
    }
    return NO;
}

- (void)layout
{
    [super layout];
    [self layoutImage];
}

// Centre the render-size view in the container; bars are the black container.
// Editor mode fills the content view and reports that pixel size as the image.
- (void)layoutImage
{
    if (!g_metal_view)
        return;
    const CGFloat scale = self.window ? self.window.backingScaleFactor : 1.0;
    CAMetalLayer* layer = (CAMetalLayer*)g_metal_view.layer;
    if (g_mode == xr_window_mode_editor)
    {
        g_metal_view.frame = self.bounds;
        const int pw = (int)lround(self.bounds.size.width * scale);
        const int ph = (int)lround(self.bounds.size.height * scale);
        if (pw > 0 && ph > 0)
        {
            g_render_w = pw;
            g_render_h = ph;
        }
        layer.contentsScale = scale;
        layer.drawableSize = CGSizeMake(g_render_w, g_render_h);
        return;
    }
    if (g_render_w <= 0)
        return;
    const CGFloat pw = g_render_w / scale, ph = g_render_h / scale;
    NSRect bounds = self.bounds;
    NSRect frame = NSMakeRect(std::floor((bounds.size.width - pw) * 0.5), std::floor((bounds.size.height - ph) * 0.5), pw, ph);
    g_metal_view.frame = frame;
    layer.contentsScale = scale;
    layer.drawableSize = CGSizeMake(g_render_w, g_render_h);
}

- (void)keyDown:(NSEvent*)e
{
    if (e.isARepeat)
        return;
    const unsigned vk = e.keyCode;
    const int dik = xr_vk_to_dik(vk);
    if (dik && vk < 256 && !g_keys_down[vk])
    {
        g_keys_down[vk] = true;
        push_event(xr_input_key_down, dik);
    }
    if (g_light_pump || !g_callbacks.on_text)
        return;
    if (e.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl))
        return;
    NSString* chars = e.characters;
    for (NSUInteger i = 0; i < chars.length; ++i)
    {
        const unichar c = [chars characterAtIndex:i];
        if (c < 0x20 || c == 0x7F || (c >= 0xF700 && c <= 0xF8FF))
            continue; // control characters and AppKit function-key codes
        g_callbacks.on_text(c);
    }
}

- (void)keyUp:(NSEvent*)e
{
    const unsigned vk = e.keyCode;
    const int dik = xr_vk_to_dik(vk);
    if (dik && vk < 256 && g_keys_down[vk])
    {
        g_keys_down[vk] = false;
        push_event(xr_input_key_up, dik);
    }
}

- (void)flagsChanged:(NSEvent*)e
{
    if (e.keyCode == 0x39)
    {
        // macOS reports Caps Lock only when its lock state toggles, never as press and release; send a tap.
        if (const int dik = xr_vk_to_dik(e.keyCode))
        {
            push_event(xr_input_key_down, dik);
            push_event(xr_input_key_up, dik);
        }
        return;
    }
    NSUInteger mask = 0;
    switch (e.keyCode)
    {
    case 0x3B: mask = kLCtl; break;
    case 0x3E: mask = kRCtl; break;
    case 0x38: mask = kLShift; break;
    case 0x3C: mask = kRShift; break;
    case 0x3A: mask = kLAlt; break;
    case 0x3D: mask = kRAlt; break;
    case 0x37: mask = kLCmd; break;
    case 0x36: mask = kRCmd; break;
    default: return; // Fn is not a game key
    }
    const int dik = xr_vk_to_dik(e.keyCode);
    const bool down = (e.modifierFlags & mask) != 0;
    const bool was_down = (g_modifier_state & mask) != 0;
    if (down == was_down || !dik)
        return;
    g_modifier_state = down ? (g_modifier_state | mask) : (g_modifier_state & ~mask);
    push_event(down ? xr_input_key_down : xr_input_key_up, dik);
}

- (void)mouseButton:(NSEvent*)e down:(BOOL)down
{
    int button = (int)e.buttonNumber; // 0 left, 1 right, 2 middle, 3 and up: other buttons
    if (button > 7)
        return;
    push_event(down ? xr_input_mouse_down : xr_input_mouse_up, button);
}

- (void)mouseMotion:(NSEvent*)e
{
    refresh_motion_source();
    if (g_motion_state == 0 || g_motion_state == 3 || g_motion_state == 4) return;
    // Legacy conversion, including fractional carry and display backing scale.
    const double scale = self.window ? self.window.backingScaleFactor : 1.0;
    g_motion_rest_x += e.deltaX * scale;
    g_motion_rest_y += e.deltaY * scale;
    const int dx = (int)g_motion_rest_x, dy = (int)g_motion_rest_y;
    g_motion_rest_x -= dx;
    g_motion_rest_y -= dy;
    deliver_motion(dx, dy);
}

- (void)mouseDown:(NSEvent*)e { [self mouseButton:e down:YES]; }
- (void)mouseUp:(NSEvent*)e { [self mouseButton:e down:NO]; }
- (void)rightMouseDown:(NSEvent*)e { [self mouseButton:e down:YES]; }
- (void)rightMouseUp:(NSEvent*)e { [self mouseButton:e down:NO]; }
- (void)otherMouseDown:(NSEvent*)e { [self mouseButton:e down:YES]; }
- (void)otherMouseUp:(NSEvent*)e { [self mouseButton:e down:NO]; }
- (void)mouseMoved:(NSEvent*)e { [self mouseMotion:e]; }
- (void)mouseDragged:(NSEvent*)e { [self mouseMotion:e]; }
- (void)rightMouseDragged:(NSEvent*)e { [self mouseMotion:e]; }
- (void)otherMouseDragged:(NSEvent*)e { [self mouseMotion:e]; }

- (void)scrollWheel:(NSEvent*)e
{
    // Notched wheels report whole steps; trackpads report continuous deltas, so
    // accumulate those and emit one notch per 10 units.
    if (e.hasPreciseScrollingDeltas)
    {
        g_wheel_accum += (float)e.scrollingDeltaY * 0.1f;
        while (g_wheel_accum >= 1.f)
        {
            push_event(xr_input_mouse_wheel, 1);
            g_wheel_accum -= 1.f;
        }
        while (g_wheel_accum <= -1.f)
        {
            push_event(xr_input_mouse_wheel, -1);
            g_wheel_accum += 1.f;
        }
    }
    else if (e.scrollingDeltaY != 0)
    {
        // A fast spin arrives as one event spanning several notches.
        const int dir = e.scrollingDeltaY > 0 ? 1 : -1;
        for (long n = std::max(1L, lround(fabs(e.scrollingDeltaY))); n > 0; --n)
            push_event(xr_input_mouse_wheel, dir);
    }
}
@end

// ---------------------------------------------------------------- window

@implementation XRWindow
- (BOOL)canBecomeKeyWindow { return YES; }
- (BOOL)canBecomeMainWindow { return YES; }
- (void)sendEvent:(NSEvent*)e
{
    // Match the game's Command-key press routing with direct releases, rather
    // than leaving Command-modified key-up delivery to AppKit menu handling.
    if (e.type == NSEventTypeKeyUp && (e.modifierFlags & NSEventModifierFlagCommand))
    {
        if ([self.firstResponder isKindOfClass:XRContainerView.class])
        {
            [self.firstResponder keyUp:e];
            return;
        }
        if (g_container)
        {
            [g_container keyUp:e];
            return;
        }
    }
    // When cursor is confined by the game, route mouse button, motion and wheel
    // directly to the container view so they are never dropped by AppKit hit-testing
    // when the system cursor is offscreen or detached outside view bounds.
    if (g_cursor_confined && g_container)
    {
        if (!self.isKeyWindow)
            [self makeKeyAndOrderFront:nil];
        if (self.firstResponder != g_container)
            [self makeFirstResponder:g_container];
        switch (e.type)
        {
        case NSEventTypeLeftMouseDown:
        case NSEventTypeLeftMouseUp:
        case NSEventTypeRightMouseDown:
        case NSEventTypeRightMouseUp:
        case NSEventTypeOtherMouseDown:
        case NSEventTypeOtherMouseUp:
            [g_container mouseButton:e down:(e.type == NSEventTypeLeftMouseDown ||
                                             e.type == NSEventTypeRightMouseDown ||
                                             e.type == NSEventTypeOtherMouseDown)];
            return;
        case NSEventTypeMouseMoved:
        case NSEventTypeLeftMouseDragged:
        case NSEventTypeRightMouseDragged:
        case NSEventTypeOtherMouseDragged:
            [g_container mouseMotion:e];
            return;
        case NSEventTypeScrollWheel:
            [g_container scrollWheel:e];
            return;
        default:
            break;
        }
    }
    [super sendEvent:e];
}
@end

static void apply_non_fullscreen_mode();
static void apply_editor_mode();
static void log_window_handoff(const char* stage)
{
    char line[512];
    std::snprintf(line, sizeof(line), "%s app_active=%d key=%d fullscreen=%d transition=%d deferred=%d",
        stage, NSApp.isActive, g_window ? g_window.isKeyWindow : false,
        g_in_fullscreen, g_fullscreen_pending, g_fullscreen_deferred);
    xr_startup_trace(line);
}

static void settle_startup_transition();

static void finish_startup_handoff()
{
    if (!g_observe_startup_frames.load() || !g_startup_frame_ready || !NSApp.isActive)
        return;
    const bool enter_fullscreen = g_fullscreen_deferred && g_mode == xr_window_mode_fullscreen;
    g_observe_startup_frames = false;
    invalidate_startup_frame();
    if (g_mode == xr_window_mode_borderless)
        NSApp.presentationOptions = NSApplicationPresentationHideDock | NSApplicationPresentationHideMenuBar;
    [g_window makeKeyAndOrderFront:nil];
    [g_window makeFirstResponder:g_container];
    xr_close_startup_progress();
    log_window_handoff("game revealed after prepared frame; splash closed");
    // AppKit makes the window visible during native fullscreen entry. Enter only
    // after it contains an engine image; never carry the splash through that entry.
    if (enter_fullscreen)
    {
        g_startup_transition_pending = true;
        g_startup = false;
        g_fullscreen_deferred = false;
        xr_window_set_mode((__bridge xr_window_t)g_window, xr_window_mode_fullscreen, g_monitor);
    }
}

static void finish_foreground_request()
{
    if (!g_foreground_pending || !g_window || !NSApp.isActive || g_observe_startup_frames.load() ||
        g_fullscreen_deferred || g_fullscreen_pending)
        return;
    g_foreground_pending = false;
    [g_window makeKeyAndOrderFront:nil];
    [g_window makeFirstResponder:g_container];
    log_window_handoff("foreground completed");
}

@interface XRDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate>
- (void)toggleFullScreenAction:(id)sender;
- (void)inputSourceChanged:(NSNotification*)n;
@end

@implementation XRDelegate
- (void)applicationDidBecomeActive:(NSNotification*)n
{
    finish_startup_handoff();
    finish_foreground_request();
    if (g_window)
    {
        if (!g_window.isKeyWindow)
            [g_window makeKeyAndOrderFront:nil];
        if (g_container && g_window.firstResponder != g_container)
            [g_window makeFirstResponder:g_container];
    }
    if (g_raw_requested)
    {
        for (GCMouse* mouse in GCMouse.mice)
            attach_mouse(mouse);
    }
    if (g_window && !g_window.isMiniaturized)
    {
        g_key = true;
        g_minimized = false;
        refresh_motion_source();
        publish_host_state();
        update_hardware_cursor(true);
        deliver_activate(true, false);
    }
    xr_function_keys_focus(game_window_focused());
}

- (void)applicationDidResignActive:(NSNotification*)n
{
    xr_function_keys_focus(false);
    // A user switching away cancels the request; fullscreen completion must not
    // bring the game back over the application they chose.
    if (g_foreground_pending)
        log_window_handoff("foreground cancelled on app deactivation");
    g_foreground_pending = false;
    if (g_key)
    {
        g_key = false;
        publish_host_state();
        update_hardware_cursor();
        release_input_state();
        deliver_activate(false, false);
    }
}

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication*)sender
{
    if (!g_window)
        return NSTerminateNow;
    // Application-menu and Dock quit go through the engine's own shutdown ("KERNEL:quit").
    deliver_close();
    return NSTerminateCancel;
}

- (BOOL)validateMenuItem:(NSMenuItem*)item
{
    if (item.action == @selector(toggleFullScreenAction:))
        return g_window != nil;
    return YES;
}

- (void)applicationDidChangeScreenParameters:(NSNotification*)n { publish_host_state(); deliver_display_change(); }

- (BOOL)windowShouldClose:(NSWindow*)sender
{
    deliver_close();
    return NO;
}

- (void)windowDidBecomeKey:(NSNotification*)n
{
    g_key = true;
    g_minimized = false;
    xr_function_keys_focus(game_window_focused());
    if (g_raw_requested)
    {
        for (GCMouse* mouse in GCMouse.mice)
            attach_mouse(mouse);
    }
    refresh_motion_source();
    publish_host_state();
    update_hardware_cursor(true);
    deliver_activate(true, false);
}

- (void)windowDidResignKey:(NSNotification*)n
{
    g_key = false;
    xr_function_keys_focus(false);
    publish_host_state();
    update_hardware_cursor();
    release_input_state();
    deliver_activate(false, false);
}

- (void)windowDidMiniaturize:(NSNotification*)n
{
    g_minimized = true;
    xr_function_keys_focus(false);
    update_hardware_cursor();
    publish_host_state();
    deliver_activate(false, true);
}

- (void)windowDidDeminiaturize:(NSNotification*)n
{
    g_minimized = false;
    xr_function_keys_focus(game_window_focused());
    update_hardware_cursor();
    publish_host_state();
    deliver_activate(true, false);
}

- (void)windowDidChangeScreen:(NSNotification*)n { publish_host_state(); deliver_display_change(); }

- (void)windowDidChangeBackingProperties:(NSNotification*)n
{
    [g_container layoutImage];
    deliver_resize();
}

- (void)windowDidResize:(NSNotification*)n
{
    [g_container layoutImage];
    deliver_resize();
}

- (NSApplicationPresentationOptions)window:(NSWindow*)w willUseFullScreenPresentationOptions:(NSApplicationPresentationOptions)proposed
{
    return NSApplicationPresentationFullScreen | NSApplicationPresentationHideDock | NSApplicationPresentationAutoHideMenuBar | NSApplicationPresentationDisableCursorLocationAssistance;
}

- (void)windowDidEnterFullScreen:(NSNotification*)n
{
    g_in_fullscreen = true;
    g_fullscreen_pending = false;
    g_startup_transition_pending = false;
    g_mode = xr_window_mode_fullscreen;
    log_window_handoff("fullscreen entered");
    [g_container layoutImage];
    deliver_resize();
    if (g_observe_startup_frames.load()) invalidate_startup_frame();
    finish_foreground_request();
}

- (void)windowDidExitFullScreen:(NSNotification*)n
{
    g_startup_transition_pending = false;
    g_in_fullscreen = false;
    g_fullscreen_pending = false;
    if (g_mode == xr_window_mode_fullscreen)
        g_mode = xr_window_mode_windowed; // the user left full screen with the menu or the green button
    apply_non_fullscreen_mode();
    finish_foreground_request();
}

- (void)windowDidFailToEnterFullScreen:(NSWindow*)w
{
    log_window_handoff("fullscreen entry failed; retaining windowed fallback");
    g_startup_transition_pending = false;
    g_fullscreen_pending = false;
    g_mode = xr_window_mode_windowed;
    apply_non_fullscreen_mode();
    finish_foreground_request();
}

- (void)toggleFullScreenAction:(id)sender
{
    xr_window_set_mode((__bridge xr_window_t)g_window, g_in_fullscreen || g_mode == xr_window_mode_fullscreen ? xr_window_mode_windowed : xr_window_mode_fullscreen, g_monitor);
}

- (void)showAbout:(id)sender
{
    [NSApp orderFrontStandardAboutPanel:nil];
}

- (void)inputSourceChanged:(NSNotification*)n
{
    if (g_callbacks.on_input_language_changed && !g_light_pump)
        g_callbacks.on_input_language_changed();
}
@end

// Size and place the window for the windowed or borderless mode. Safe to call at
// any time outside native full screen.
static void apply_non_fullscreen_mode()
{
    if (!g_window)
        return;
    NSScreen* screen = screen_for_index(g_monitor);
    const CGFloat scale = screen_scale(screen);

    if (g_mode == xr_window_mode_borderless)
    {
        g_window.styleMask = NSWindowStyleMaskBorderless;
        g_window.collectionBehavior = NSWindowCollectionBehaviorFullScreenPrimary;
        NSRect frame = screen.frame;
        if (@available(macOS 12.0, *))
        {
            // A notched display keeps the camera housing out of the picture.
            const CGFloat top = screen.safeAreaInsets.top;
            frame.size.height -= top;
        }
        if (!g_observe_startup_frames.load())
            NSApp.presentationOptions = NSApplicationPresentationHideDock | NSApplicationPresentationHideMenuBar;
        g_window.level = NSNormalWindowLevel;
        [g_window setFrame:frame display:YES];
    }
    else if (g_mode == xr_window_mode_editor)
    {
        apply_editor_mode();
        return;
    }
    else
    {
        NSApp.presentationOptions = NSApplicationPresentationDefault;
        g_window.styleMask = kStyleWindowed;
        g_window.collectionBehavior = NSWindowCollectionBehaviorFullScreenPrimary;
        g_window.level = NSNormalWindowLevel;
        [g_window setContentSize:NSMakeSize(g_render_w / scale, g_render_h / scale)];
        [g_window center];
    }
    g_window.backgroundColor = NSColor.blackColor;
    [g_container layoutImage];
    if (!g_observe_startup_frames.load())
        [g_window makeKeyAndOrderFront:nil];
    [g_window makeFirstResponder:g_container];
    [g_window displayIfNeeded];
    deliver_resize();
    if (g_observe_startup_frames.load()) invalidate_startup_frame();
}

static void apply_editor_mode()
{
    if (!g_window)
        return;
    NSScreen* screen = screen_for_index(g_monitor);
    const CGFloat scale = screen_scale(screen);
    NSApp.presentationOptions = NSApplicationPresentationDefault;
    g_window.styleMask = kStyleEditor;
    g_window.collectionBehavior = NSWindowCollectionBehaviorFullScreenNone;
    g_window.level = NSNormalWindowLevel;
    g_window.backgroundColor = NSColor.blackColor;
    if (g_render_w > 0 && g_render_h > 0)
        [g_window setContentSize:NSMakeSize(g_render_w / scale, g_render_h / scale)];
    [g_window center];
    [g_container layoutImage];
    if (!g_observe_startup_frames.load())
        [g_window makeKeyAndOrderFront:nil];
    [g_window makeFirstResponder:g_container];
    [g_window displayIfNeeded];
    deliver_resize();
}

// ---------------------------------------------------------------- seam: life cycle

// Pasteboard bridge for xrCore os_clipboard (console and UI edit boxes). Game text is CP1251.
extern "C" void (*xr_darwin_clipboard_write)(const char* text);
extern "C" size_t (*xr_darwin_clipboard_read)(char* buffer, size_t size);

static void xr_pasteboard_write(const char* text)
{
    @autoreleasepool
    {
        NSString* s = [[NSString alloc] initWithBytes:text length:strlen(text) encoding:NSWindowsCP1251StringEncoding];
        NSPasteboard* pb = NSPasteboard.generalPasteboard;
        [pb clearContents];
        [pb setString:s ?: @"" forType:NSPasteboardTypeString];
    }
}

static size_t xr_pasteboard_read(char* buffer, size_t size)
{
    @autoreleasepool
    {
        NSString* s = [NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
        NSData* d = [s dataUsingEncoding:NSWindowsCP1251StringEncoding allowLossyConversion:YES];
        const size_t length = d.length;
        if (buffer && size)
        {
            const size_t n = std::min(length, size - 1);
            memcpy(buffer, d.bytes, n);
            buffer[n] = 0;
        }
        return length;
    }
}

// File dialogs for xrCore EFS_Utils. Paths handed in are engine '\\' paths.
extern "C" bool (*xr_darwin_get_open_name)(const char* initial_dir, const char* title, const char* def_ext, char* buffer, int buffer_size, bool multi);
extern "C" int (*xr_darwin_message_box)(const char* text, int style, int buttons);
extern "C" bool (*xr_darwin_get_save_name)(const char* initial_dir, const char* title, const char* def_ext, char* buffer, int buffer_size);

static std::string xr_panel_one_ext(std::string item)
{
    while (!item.empty() && item.front() == ' ')
        item.erase(item.begin());
    while (!item.empty() && item.back() == ' ')
        item.pop_back();
    if (item.rfind("*.", 0) == 0)
        item.erase(0, 2);
    else if (!item.empty() && item[0] == '.')
        item.erase(0, 1);
    if (item.empty() || item == "*" || item == "*.*")
        return {};
    return item;
}

static NSArray<UTType*>* xr_panel_types(const char* def_ext)
{
    if (!def_ext || !def_ext[0] || strcmp(def_ext, "*.*") == 0 || strcmp(def_ext, "*") == 0)
        return nil;
    NSMutableArray<UTType*>* types = [NSMutableArray array];
    const char* cursor = def_ext;
    while (*cursor)
    {
        while (*cursor == ';')
            ++cursor;
        const char* start = cursor;
        while (*cursor && *cursor != ';')
            ++cursor;
        std::string ext = xr_panel_one_ext(std::string(start, cursor));
        if (ext.empty())
            continue;
        NSString* name = [NSString stringWithUTF8String:ext.c_str()];
        UTType* type = [UTType typeWithFilenameExtension:name];
        if (type)
            [types addObject:type];
    }
    return types.count ? types : nil;
}

static NSURL* xr_panel_directory(const char* engine_path)
{
    if (!engine_path || !engine_path[0])
        return nil;
    xr_native_path native(engine_path);
    NSString* path = [NSString stringWithUTF8String:native.c_str()];
    if (!path.length)
        return nil;
    NSString* probe = path;
    NSString* kind = [[NSFileManager defaultManager] attributesOfItemAtPath:probe error:nil].fileType;
    if (![kind isEqualToString:NSFileTypeDirectory])
        probe = path.stringByDeletingLastPathComponent;
    kind = [[NSFileManager defaultManager] attributesOfItemAtPath:probe error:nil].fileType;
    if (![kind isEqualToString:NSFileTypeDirectory])
        return nil;
    return [NSURL fileURLWithPath:probe isDirectory:YES];
}

static bool xr_store_paths(char* buffer, int buffer_size, NSArray<NSURL*>* urls)
{
    if (!buffer || buffer_size <= 1 || urls.count == 0)
        return false;
    std::string joined;
    for (NSURL* url in urls)
    {
        const char* utf = url.path.fileSystemRepresentation;
        if (!utf || !utf[0])
            return false;
        if (!joined.empty())
            joined.push_back(',');
        joined.append(utf);
    }
    if (static_cast<int>(joined.size()) >= buffer_size)
        return false;
    memcpy(buffer, joined.c_str(), joined.size() + 1);
    return true;
}

// Button bits match the editors' TMsgDlgButtons: Yes, No, Cancel, OK, Skip.
static int xr_first_button(int buttons)
{
    for (int bit = 0; bit < 5; ++bit)
        if (buttons & (1 << bit))
            return 1 << bit;
    return 0;
}

static int xr_message_box(const char* text, int style, int buttons)
{
    if (![NSThread isMainThread])
    {
        // A worker must not wait for the main thread, which may be waiting
        // for it. Show the message and take the first button.
        NSString* copy = [NSString stringWithUTF8String:text ? text : ""];
        dispatch_async(dispatch_get_main_queue(), ^{
            xr_message_box(copy.UTF8String, style, 1 << 3);
        });
        return xr_first_button(buttons);
    }
    if (!NSApp)
        return xr_first_button(buttons);
    @autoreleasepool
    {
        [NSApp activateIgnoringOtherApps:YES];
        NSAlert* alert = [NSAlert new];
        alert.messageText = [NSString stringWithUTF8String:text ? text : ""];
        alert.alertStyle = style == 2 ? NSAlertStyleCritical : style == 1 ? NSAlertStyleWarning : NSAlertStyleInformational;
        static const char* names[] = {"Yes", "No", "Cancel", "OK", "Skip"};
        int order[5];
        int count = 0;
        for (int bit = 0; bit < 5; ++bit)
            if (buttons & (1 << bit))
            {
                [alert addButtonWithTitle:[NSString stringWithUTF8String:names[bit]]];
                order[count++] = 1 << bit;
            }
        if (count == 0)
        {
            [alert addButtonWithTitle:@"OK"];
            order[count++] = 1 << 3;
        }
        const NSModalResponse response = [alert runModal];
        const int index = static_cast<int>(response - NSAlertFirstButtonReturn);
        return index >= 0 && index < count ? order[index] : order[0];
    }
}

static bool xr_panel_open(const char* initial_dir, const char* title, const char* def_ext, char* buffer, int buffer_size, bool multi)
{
    if (![NSThread isMainThread])
    {
        __block bool opened = false;
        dispatch_sync(dispatch_get_main_queue(), ^{
            opened = xr_panel_open(initial_dir, title, def_ext, buffer, buffer_size, multi);
        });
        return opened;
    }
    if (!NSApp)
        return false;
    @autoreleasepool
    {
        [NSApp activateIgnoringOtherApps:YES];
        NSOpenPanel* panel = [NSOpenPanel openPanel];
        panel.canChooseFiles = YES;
        panel.canChooseDirectories = NO;
        panel.allowsMultipleSelection = multi;
        if (title && title[0])
            panel.title = [NSString stringWithUTF8String:title];
        NSArray<UTType*>* types = xr_panel_types(def_ext);
        if (types)
            panel.allowedContentTypes = types;
        NSURL* directory = xr_panel_directory(buffer && buffer[0] ? buffer : initial_dir);
        if (!directory)
            directory = xr_panel_directory(initial_dir);
        if (directory)
            panel.directoryURL = directory;
        if ([panel runModal] != NSModalResponseOK)
            return false;
        return xr_store_paths(buffer, buffer_size, panel.URLs);
    }
}

static bool xr_panel_save(const char* initial_dir, const char* title, const char* def_ext, char* buffer, int buffer_size)
{
    if (![NSThread isMainThread])
    {
        __block bool saved = false;
        dispatch_sync(dispatch_get_main_queue(), ^{
            saved = xr_panel_save(initial_dir, title, def_ext, buffer, buffer_size);
        });
        return saved;
    }
    if (!NSApp)
        return false;
    @autoreleasepool
    {
        [NSApp activateIgnoringOtherApps:YES];
        NSSavePanel* panel = [NSSavePanel savePanel];
        panel.canCreateDirectories = YES;
        if (title && title[0])
            panel.title = [NSString stringWithUTF8String:title];
        NSArray<UTType*>* types = xr_panel_types(def_ext);
        if (types)
            panel.allowedContentTypes = types;
        if (buffer && buffer[0])
        {
            xr_native_path native(buffer);
            NSString* existing = [NSString stringWithUTF8String:native.c_str()];
            if (existing.lastPathComponent.length)
                panel.nameFieldStringValue = existing.lastPathComponent;
        }
        NSURL* directory = xr_panel_directory(buffer && buffer[0] ? buffer : initial_dir);
        if (!directory)
            directory = xr_panel_directory(initial_dir);
        if (directory)
            panel.directoryURL = directory;
        if ([panel runModal] != NSModalResponseOK)
            return false;
        return xr_store_paths(buffer, buffer_size, @[ panel.URL ]);
    }
}

bool xr_platform_ready()
{
    return NSApp != nil && g_delegate != nil;
}

void xr_platform_init(int, char**)
{
    @autoreleasepool
    {
        if (xr_platform_ready())
            return;
        NSApplication* app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        g_delegate = [XRDelegate new];
        app.delegate = g_delegate;

        NSMenu* bar = [NSMenu new];
        NSMenuItem* appItem = [NSMenuItem new];
        [bar addItem:appItem];
        NSMenu* appMenu = [NSMenu new];
        appItem.submenu = appMenu;
        app.mainMenu = bar;
        xr_install_app_menu_items();
        xr_darwin_clipboard_write = xr_pasteboard_write;
        xr_darwin_clipboard_read = xr_pasteboard_read;
        xr_darwin_get_open_name = xr_panel_open;
        xr_darwin_get_save_name = xr_panel_save;
        xr_darwin_message_box = xr_message_box;

        [[NSDistributedNotificationCenter defaultCenter] addObserver:g_delegate selector:@selector(inputSourceChanged:) name:@"com.apple.Carbon.TISNotifySelectedKeyboardInputSourceChanged" object:nil];

        [app finishLaunching];
        [app activateIgnoringOtherApps:YES];

        // Presentation deadlines (frame generation timers, display callbacks) must not be coalesced or
        // napped while the player is not generating input events. Held for the life of the process.
        static id s_activity = [[NSProcessInfo processInfo]
            beginActivityWithOptions:(NSActivityUserInitiated | NSActivityLatencyCritical | NSActivityIdleDisplaySleepDisabled)
                              reason:@"Realtime rendering"];
        (void)s_activity;
    }
}

void xr_platform_shutdown()
{
    xr_function_keys_shutdown();
    xr_startup_set_log_sink(nullptr);
    @autoreleasepool
    {
        xr_close_startup_progress();
        if (g_window)
            xr_window_destroy((__bridge xr_window_t)g_window);
        if (g_delegate)
            [[NSDistributedNotificationCenter defaultCenter] removeObserver:g_delegate];
    }
}

// ---------------------------------------------------------------- seam: window

xr_window_t xr_window_create(const xr_window_desc* desc)
{
    @autoreleasepool
    {
        if (g_window)
            return (__bridge xr_window_t)g_window;

        g_startup = true;
        invalidate_startup_frame();
        g_observe_startup_frames = xr_startup_progress_pending();
        g_monitor = desc->monitor;
        g_mode = desc->mode;
        NSScreen* screen = screen_for_index(g_monitor);
        if (desc->render_width > 0 && desc->render_height > 0)
        {
            g_render_w = desc->render_width;
            g_render_h = desc->render_height;
        }
        else
        {
            default_render_size(screen, &g_render_w, &g_render_h);
        }
        g_cursor_x = g_render_w / 2;
        g_cursor_y = g_render_h / 2;

        g_window = [[XRWindow alloc] initWithContentRect:NSMakeRect(0, 0, 640, 360) styleMask:kStyleWindowed backing:NSBackingStoreBuffered defer:NO screen:screen];
        g_window.releasedWhenClosed = NO;
        g_window.title = [NSString stringWithUTF8String:desc->title ? desc->title : ""];
        g_window.delegate = g_delegate;
        g_window.acceptsMouseMovedEvents = YES;
        start_raw_mouse();
        if (desc->mode != xr_window_mode_editor)
            g_window.contentAspectRatio = NSMakeSize(16, 9);
        g_window.collectionBehavior = desc->mode == xr_window_mode_editor
            ? NSWindowCollectionBehaviorFullScreenNone
            : NSWindowCollectionBehaviorFullScreenPrimary;

        g_container = [[XRContainerView alloc] initWithFrame:NSMakeRect(0, 0, 640, 360)];
        g_container.wantsLayer = YES;
        g_container.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        g_metal_view = [[XRMetalView alloc] initWithFrame:NSMakeRect(0, 0, 640, 360)];
        g_metal_view.wantsLayer = YES;
        [g_container addSubview:g_metal_view];
        g_window.contentView = g_container;

        IOPMAssertionCreateWithName(kIOPMAssertPreventUserIdleDisplaySleep, kIOPMAssertionLevelOn, CFSTR("S.T.A.L.K.E.R. Anomaly is running"), &g_sleep_assertion);

        xr_window_mode mode = g_mode;
        g_mode = xr_window_mode_windowed;
        xr_window_t handle = (__bridge xr_window_t)g_window;
        if (mode == xr_window_mode_fullscreen)
        {
            apply_non_fullscreen_mode();
            xr_window_set_mode(handle, mode, g_monitor);
        }
        else
        {
            g_mode = mode;
            if (mode == xr_window_mode_editor)
                apply_editor_mode();
            else
                apply_non_fullscreen_mode();
        }
        return handle;
    }
}

void xr_window_destroy(xr_window_t)
{
    @autoreleasepool
    {
        if (!g_window)
            return;
        stop_raw_mouse();
        if (g_sleep_assertion)
        {
            IOPMAssertionRelease(g_sleep_assertion);
            g_sleep_assertion = 0;
        }
        g_observe_startup_frames = false;
        invalidate_startup_frame();
        xr_close_startup_progress();
        g_key = false;
        xr_function_keys_focus(false);
        g_foreground_pending = false;
        g_startup_transition_pending = false;
        g_fullscreen_deferred = false;
        g_fullscreen_pending = false;
        update_hardware_cursor();
        if (g_in_fullscreen)
        {
            g_in_fullscreen = false;
            NSApp.presentationOptions = NSApplicationPresentationDefault;
        }
        g_window.delegate = nil;
        [g_window orderOut:nil];
        [g_window close];
        g_window = nil;
        g_container = nil;
        g_metal_view = nil;
        g_render_w = g_render_h = 0;
        publish_host_state();
    }
}

void xr_window_set_callbacks(const xr_window_callbacks* callbacks)
{
    g_callbacks = callbacks ? *callbacks : xr_window_callbacks();
}

void xr_window_set_mode(xr_window_t, xr_window_mode mode, int monitor)
{
    @autoreleasepool
    {
        if (!g_window)
            return;
        g_monitor = monitor;
        if (mode == xr_window_mode_fullscreen)
        {
            g_mode = mode;
            if (!g_in_fullscreen && !g_fullscreen_pending)
            {
                // Startup continues with shader/Lua work before the engine's
                // event loop. Starting an AppKit animation here strands its
                // temporary windows until that work ends.
                if (g_startup || g_observe_startup_frames.load())
                {
                    g_fullscreen_deferred = true;
                    log_window_handoff("fullscreen deferred until full event pump");
                }
                else
                {
                    g_fullscreen_pending = true;
                    g_window.styleMask = kStyleWindowed | NSWindowStyleMaskResizable;
                    log_window_handoff("fullscreen transition requested");
                    [g_window toggleFullScreen:nil];
                }
            }
            return;
        }
        g_fullscreen_deferred = false;
        g_mode = mode;
        if (g_in_fullscreen && !g_fullscreen_pending)
        {
            g_fullscreen_pending = true;
            [g_window toggleFullScreen:nil]; // windowDidExitFullScreen: applies the mode
            return;
        }
        if (!g_fullscreen_pending)
            apply_non_fullscreen_mode();
    }
}

void xr_window_set_render_size(xr_window_t, int width, int height)
{
    @autoreleasepool
    {
        if (!g_window || width <= 0 || height <= 0)
            return;
        g_render_w = width;
        g_render_h = height;
        g_cursor_x = g_render_w / 2;
        g_cursor_y = g_render_h / 2;
        if (!g_in_fullscreen && !g_fullscreen_pending &&
            (g_mode == xr_window_mode_windowed ||
             (g_observe_startup_frames.load() && g_mode == xr_window_mode_fullscreen)))
        {
            NSScreen* screen = g_observe_startup_frames.load() ? screen_for_index(g_monitor) : current_screen();
            const CGFloat scale = screen_scale(screen);
            [g_window setContentSize:NSMakeSize(width / scale, height / scale)];
            if (g_observe_startup_frames.load())
            {
                const NSRect area = screen.visibleFrame;
                [g_window setFrameOrigin:NSMakePoint(NSMidX(area) - NSWidth(g_window.frame) / 2,
                    NSMidY(area) - NSHeight(g_window.frame) / 2)];
            }
        }
        [g_container layoutImage];
        deliver_resize();
        if (g_observe_startup_frames.load()) invalidate_startup_frame();
    }
}

void xr_window_set_origin(xr_window_t, int x, int y)
{
    @autoreleasepool
    {
        if (!g_window)
            return;
        NSScreen* screen = current_screen();
        const CGFloat scale = screen_scale(screen);
        const NSRect vis = screen.visibleFrame;
        const NSRect frame = g_window.frame;
        [g_window setFrameOrigin:NSMakePoint(vis.origin.x + x / scale,
            vis.origin.y + vis.size.height - frame.size.height - y / scale)];
    }
}

void xr_window_get_origin(xr_window_t, int* x, int* y)
{
    *x = 0;
    *y = 0;
    @autoreleasepool
    {
        if (!g_window)
            return;
        NSScreen* screen = current_screen();
        const CGFloat scale = screen_scale(screen);
        const NSRect vis = screen.visibleFrame;
        const NSRect frame = g_window.frame;
        *x = (int)lround((frame.origin.x - vis.origin.x) * scale);
        *y = (int)lround((vis.origin.y + vis.size.height - frame.origin.y - frame.size.height) * scale);
    }
}

bool xr_window_is_minimized(xr_window_t) { return g_minimized; }

void xr_window_get_client_size(xr_window_t, int* width, int* height)
{
    *width = g_render_w;
    *height = g_render_h;
}

float xr_window_get_backing_scale(xr_window_t)
{
    return g_window ? (float)g_window.backingScaleFactor : screen_scale(screen_for_index(g_monitor));
}

void xr_window_request_foreground(xr_window_t)
{
    @autoreleasepool
    {
        if (g_observe_startup_frames.load() && !NSApp.isActive)
        {
            log_window_handoff("startup foreground skipped while app inactive");
            return;
        }
        g_foreground_pending = true;
        log_window_handoff("foreground requested");
        [NSApp activate];
        if (g_window)
        {
            finish_foreground_request();
        }
    }
}

std::uint64_t xr_window_startup_frame_token()
{
    return g_observe_startup_frames.load() ? g_startup_generation.load() : 0;
}

void xr_window_startup_frame_ready(std::uint64_t token)
{
    if (!token) return;
    void (^ready)() = ^{
        if (!g_observe_startup_frames.load() || token != g_startup_generation.load()) return;
        log_window_handoff("current-geometry presentation GPU fence complete");
        g_startup_frame_ready = true;
        finish_startup_handoff();
        settle_startup_transition();
    };
    if (NSThread.isMainThread) ready();
    else dispatch_async(dispatch_get_main_queue(), ready);
}

void* xr_window_get_view(xr_window_t) { return (__bridge void*)g_metal_view; }

void xr_window_set_title(xr_window_t window, const char* title)
{
    NSWindow* nativeWindow = (__bridge NSWindow*)window;
    if (nativeWindow && title)
        nativeWindow.title = [NSString stringWithUTF8String:title] ?: @"";
}


// ---------------------------------------------------------------- seam: events

static void pump(bool light)
{
    // Level loading can present and poll its startup GPU fence on a TBB
    // worker. Only the main thread may drain AppKit events or mutate window
    // state. Do not dispatch_sync: the main thread may be waiting for that
    // loading task; frame readiness already dispatches asynchronously.
    if (!NSThread.isMainThread)
        return;
    @autoreleasepool
    {
        g_light_pump = light;
        refresh_motion_source();
        for (;;)
        {
            NSEvent* event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate distantPast] inMode:NSDefaultRunLoopMode dequeue:YES];
            if (!event)
                break;
            // AppKit's -[NSApplication sendEvent:] swallows Command-modified key-up
            // events before -[NSWindow sendEvent:] can dispatch them to the view.
            if (event.type == NSEventTypeKeyUp && (event.modifierFlags & NSEventModifierFlagCommand) &&
                g_window && g_window.isKeyWindow)
            {
                [g_window sendEvent:event];
                continue;
            }
            const NSEventType type = event.type;
            const bool is_mouse = (type == NSEventTypeMouseMoved ||
                type == NSEventTypeLeftMouseDown || type == NSEventTypeLeftMouseUp ||
                type == NSEventTypeRightMouseDown || type == NSEventTypeRightMouseUp ||
                type == NSEventTypeOtherMouseDown || type == NSEventTypeOtherMouseUp ||
                type == NSEventTypeLeftMouseDragged || type == NSEventTypeRightMouseDragged ||
                type == NSEventTypeOtherMouseDragged || type == NSEventTypeScrollWheel);
            if (is_mouse && g_window && NSApp.isActive &&
                !g_window.isMiniaturized && g_cursor_confined && event.window != g_window)
            {
                [g_window sendEvent:event];
                continue;
            }
            [NSApp sendEvent:event];
        }
        [NSApp updateWindows];
        g_light_pump = false;
        refresh_motion_source();
        if (!light && g_motion_state == 3)
        {
            int dx = 0, dy = 0;
            g_raw_motion.drain(dx, dy);
            deliver_motion(dx, dy);
        }
        if (!g_host.resolved && host_api_resolve())
            publish_host_state(); // DXMT was loaded after the window was created

        if (!light)
        {
            if (g_capture_retry)
                update_hardware_cursor();
            xr_function_keys_update();
            g_startup = false;
            if (g_fullscreen_deferred && g_window && !g_observe_startup_frames.load() && NSApp.isActive)
            {
                g_fullscreen_deferred = false;
                g_fullscreen_pending = true;
                g_window.styleMask = kStyleWindowed | NSWindowStyleMaskResizable;
                log_window_handoff("fullscreen transition started");
                [g_window toggleFullScreen:nil];
            }
            finish_startup_handoff();
            settle_startup_transition();
            finish_foreground_request();
            if (g_pending_activate)
            {
                g_pending_activate = false;
                if (g_callbacks.on_activate)
                    g_callbacks.on_activate(g_pending_active, g_pending_minimized);
            }
            if (g_pending_display)
            {
                g_pending_display = false;
                if (g_callbacks.on_display_change)
                    g_callbacks.on_display_change();
            }
            if (g_pending_close)
            {
                g_pending_close = false;
                if (g_callbacks.on_close)
                    g_callbacks.on_close();
            }
        }
    }
}

static void settle_startup_transition()
{
    if (!g_startup_transition_pending || g_servicing_startup_transition || !NSApp.isActive)
        return;
    g_servicing_startup_transition = true;
    log_window_handoff("servicing fullscreen entry before loading resumes");
    const bool completed = xr_wait_startup_transition(
        [] { return g_startup_transition_pending; },
        [] { return g_window && NSApp.isActive && !g_pending_close && !g_quit; },
        [] { pump(true); });
    if (!completed && g_window && NSApp.isActive && !g_pending_close && !g_quit)
    {
        // Do not block loading indefinitely if AppKit never sends a completion.
        // Keep the requested native mode/transition; a late notification still settles it.
        g_startup_transition_pending = false;
        log_window_handoff("fullscreen entry wait timed out after 8 seconds; loading resumes");
    }
    else if (!completed)
        log_window_handoff("fullscreen entry wait suspended on deactivation or close");
    else
        log_window_handoff("fullscreen entry settled; loading may resume");
    g_servicing_startup_transition = false;
}

void xr_pump_events() { pump(false); }
void xr_pump_events_light() { pump(true); }

// ---------------------------------------------------------------- seam: cursor

void xr_cursor_show(bool visible)
{
    g_cursor_visible = visible;
    update_hardware_cursor();
}

void xr_cursor_confine(bool confined)
{
    g_cursor_confined = confined;
    update_hardware_cursor();
}

void xr_cursor_get(int* x, int* y)
{
    *x = g_cursor_x;
    *y = g_cursor_y;
}

void xr_cursor_set(int x, int y)
{
    g_cursor_x = x;
    g_cursor_y = y;
    clamp_cursor();
}

void xr_pointer_get(int* x, int* y)
{
    *x = 0;
    *y = 0;
    @autoreleasepool
    {
        if (!g_window || !g_container)
            return;
        const NSPoint loc = [g_window mouseLocationOutsideOfEventStream];
        const NSPoint inView = [g_container convertPoint:loc fromView:nil];
        const CGFloat scale = g_window.backingScaleFactor;
        *x = (int)lround(inView.x * scale);
        *y = (int)lround((g_container.bounds.size.height - inView.y) * scale);
    }
}

void xr_request_quit() { g_quit = true; }
bool xr_quit_requested() { return g_quit; }

// ---------------------------------------------------------------- seam: monitors

int xr_monitor_count()
{
    @autoreleasepool
    {
        return (int)NSScreen.screens.count;
    }
}

bool xr_monitor_get(int index, xr_monitor_info* info)
{
    @autoreleasepool
    {
        NSArray<NSScreen*>* screens = NSScreen.screens;
        if (index < 0 || index >= (int)screens.count)
            return false;
        NSScreen* screen = screens[index];
        NSScreen* primary = screens[0];
        const float scale = screen_scale(screen);
        memset(info, 0, sizeof(*info));
        snprintf(info->name, sizeof(info->name), "%s", screen.localizedName.UTF8String);
        // Cocoa's origin is the bottom-left of the primary screen; report a top-left origin in pixels.
        info->x = (int)lround(screen.frame.origin.x * scale);
        info->y = (int)lround((primary.frame.size.height - NSMaxY(screen.frame)) * scale);
        native_pixel_size(screen, &info->width, &info->height);
        info->refresh_hz = (float)screen.maximumFramesPerSecond;
        info->backing_scale = scale;
        info->safe_top = (int)lround(screen.safeAreaInsets.top * scale);
        info->primary = (index == 0);
        return true;
    }
}

// True when this process can write a .gputrace: MTL_CAPTURE_ENABLED=1 was in the environment when the
// process started, which loads Apple's capture support. Setting it later has no effect.
bool xr_metal_capture_available()
{
    @autoreleasepool
    {
        return [MTLCaptureManager.sharedCaptureManager supportsDestination:MTLCaptureDestinationGPUTraceDocument];
    }
}

// Asks DXMT to capture its next frame (F11 menu after its countdown, d_capture_frame at once). DXMT
// consumes DXMT_CAPTURE_TRIGGER_FILE; the executable sets it and DXMT_CAPTURE_EXECUTABLE when
// MTL_CAPTURE_ENABLED=1. The message says what happened or why nothing can be captured.
bool xr_capture_frame_request(std::string& message)
{
    const char* enabled = std::getenv("MTL_CAPTURE_ENABLED");
    const char* trigger = std::getenv("DXMT_CAPTURE_TRIGGER_FILE");
    const char* executable = std::getenv("DXMT_CAPTURE_EXECUTABLE");
    if (!enabled || std::strcmp(enabled, "1") || !trigger || !*trigger || !executable || !*executable)
    {
        message = "Metal capture is off. Turn it on in the launcher's Debug page; the launcher restarts automatically.";
        return false;
    }
    if (!xr_metal_capture_available())
    {
        message = "Metal capture is on, but this session started without capture support. Change Metal capture off then on "
                  "in the launcher to restart with capture support.";
        return false;
    }
    const int fd = ::open(trigger, O_CREAT | O_WRONLY, 0600);
    if (fd < 0)
    {
        message = std::string("Cannot create the capture request file ") + trigger;
        return false;
    }
    ::close(fd);
    message = "Capturing the next frame; the .gputrace is written to the installation folder.";
    return true;
}
