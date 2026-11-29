// native port gate tool: opens the AppKit window of the platform layer
// (xr_window_platform_darwin.mm), clears the CAMetalLayer to black every frame
// and logs every callback and queued input event.
//
//   ninja -C build XRay.WindowDump && build/src/native_tests/XRay.WindowDump
//   ... --auto   runs windowed -> full screen -> windowed -> borderless -> windowed
//                by itself and exits (log only, no input needed)
//   ... --startup-auto   checks deferred fullscreen entry and final focus
// Interactive keys: F full screen, B borderless, W windowed, Esc or Cmd+Q quit.
#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <cstdio>
#include <cstring>
// The Win32 shim typedefs BOOL as int32_t and defines interface; keep both apart from Objective-C.
#define BOOL XRWinBOOL
#include "xrPlatform_Darwin.h"
#include "xr_window_platform.h"
#undef BOOL
#undef interface // the shim defines it as struct, which breaks @interface
#include "xr_input_queue_darwin.h"
#include "dinput.h"

static xr_window_t g_win;
static id<MTLCommandQueue> g_queue;
static int g_frames;
static bool g_active;

static void on_activate(bool active, bool minimized) { g_active = active && !minimized; printf("callback activate active=%d minimized=%d\n", active, minimized); }
static void on_close() { printf("callback close\n"); xr_request_quit(); }
static void on_text(uint32_t c) { printf("callback text U+%04X\n", c); }
static void on_lang() { printf("callback input language changed\n"); }
static void on_display() { printf("callback display change\n"); }
static void on_resize(int w, int h, float s) { printf("callback resize %dx%d scale=%.1f\n", w, h, s); }

static void clear_black()
{
	CAMetalLayer* layer = (CAMetalLayer*)((__bridge NSView*)xr_window_get_view(g_win)).layer;
	id<CAMetalDrawable> drawable = [layer nextDrawable];
	if (!drawable)
		return;
	MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
	pass.colorAttachments[0].texture = drawable.texture;
	pass.colorAttachments[0].loadAction = MTLLoadActionClear;
	pass.colorAttachments[0].storeAction = MTLStoreActionStore;
	pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
	id<MTLCommandBuffer> cb = [g_queue commandBuffer];
	[[cb renderCommandEncoderWithDescriptor:pass] endEncoding];
	[cb presentDrawable:drawable];
	[cb commit];
	++g_frames;
}

static void frame()
{
	xr_pump_events();
	xr_input_event e;
	while (xr_input_poll(&e))
	{
		printf("input type=%d code=%d dx=%d dy=%d\n", e.type, e.code, e.dx, e.dy);
		if (e.type == xr_input_key_down)
		{
			if (e.code == DIK_ESCAPE) xr_request_quit();
			if (e.code == DIK_F) xr_window_set_mode(g_win, xr_window_mode_fullscreen, -1);
			if (e.code == DIK_B) xr_window_set_mode(g_win, xr_window_mode_borderless, -1);
			if (e.code == DIK_W) xr_window_set_mode(g_win, xr_window_mode_windowed, -1);
		}
	}
	clear_black();
	usleep(8000);
}

static void run_for(double seconds)
{
	const double end = CFAbsoluteTimeGetCurrent() + seconds;
	while (!xr_quit_requested() && CFAbsoluteTimeGetCurrent() < end)
		frame();
}

static void state(const char* label)
{
	int w, h, cx, cy;
	xr_window_get_client_size(g_win, &w, &h);
	xr_cursor_get(&cx, &cy);
	NSWindow* win = [((__bridge NSView*)xr_window_get_view(g_win)) window];
	CAMetalLayer* layer = (CAMetalLayer*)((__bridge NSView*)xr_window_get_view(g_win)).layer;
	NSRect f = win.frame;
	printf("[%s] client=%dx%d cursor=%d,%d window=%.0fx%.0f at %.0f,%.0f fullscreen=%d key=%d drawable=%.0fx%.0f frames=%d\n",
		label, w, h, cx, cy, f.size.width, f.size.height, f.origin.x, f.origin.y,
		(win.styleMask & NSWindowStyleMaskFullScreen) ? 1 : 0, win.isKeyWindow ? 1 : 0,
		layer.drawableSize.width, layer.drawableSize.height, g_frames);
	fflush(stdout);
}

int main(int argc, char** argv)
{
	@autoreleasepool
	{
		bool automatic = argc > 1 && !strcmp(argv[1], "--auto");
		bool startup = argc > 1 && !strcmp(argv[1], "--startup-auto");
		xr_platform_init(argc, argv);
		for (int i = 0, n = xr_monitor_count(); i < n; ++i)
		{
			xr_monitor_info m;
			xr_monitor_get(i, &m);
			printf("monitor %d \"%s\" %dx%d at %d,%d scale=%.1f hz=%.0f safe_top=%d primary=%d\n", i, m.name, m.width, m.height, m.x, m.y, m.backing_scale, m.refresh_hz, m.safe_top, m.primary);
		}
		xr_window_callbacks cb = {on_activate, on_close, on_text, on_lang, on_display, on_resize};
		xr_window_set_callbacks(&cb);
		xr_window_desc desc = {"XRay.WindowDump", xr_window_mode_windowed, -1, 1280, 720};
		if (startup)
		{
			desc.render_width = 640;
			desc.render_height = 480;
		}
		g_win = xr_window_create(&desc);
		g_queue = [MTLCreateSystemDefaultDevice() newCommandQueue];
		if (startup)
		{
			// Match engine startup: request fullscreen before blocking initialization,
			// then request foreground before the first full event pump.
			NSWindow* win = [((__bridge NSView*)xr_window_get_view(g_win)) window];
			xr_window_set_mode(g_win, xr_window_mode_fullscreen, -1);
			xr_window_set_mode(g_win, xr_window_mode_windowed, -1);
			xr_pump_events_light();
			bool cancelled = !(win.styleMask & NSWindowStyleMaskFullScreen);
			printf("startup queued entry cancelled=%d\n", cancelled);
			xr_window_set_mode(g_win, xr_window_mode_fullscreen, -1);
			xr_window_set_render_size(g_win, 1280, 720);
			bool visible = win.isVisible;
			bool deferred = !(win.styleMask & NSWindowStyleMaskFullScreen);
			xr_pump_events_light();
			deferred = deferred && !(win.styleMask & NSWindowStyleMaskFullScreen);
			visible = visible && win.isVisible;
			printf("startup game window visible=%d\n", visible);
			printf("startup entry deferred before full pump=%d\n", deferred);
			usleep(2000000);
			xr_window_request_foreground(g_win);
			run_for(5.0);
			state("startup fullscreen");
			bool ok = cancelled && deferred && visible && win.isVisible && NSApp.isActive && win.isKeyWindow && g_active &&
				(win.styleMask & NSWindowStyleMaskFullScreen);
			for (NSWindow* other in NSApp.windows)
			{
				printf("startup window class=%s visible=%d key=%d size=%.0fx%.0f\n",
					NSStringFromClass(other.class).UTF8String, other.isVisible, other.isKeyWindow,
					other.frame.size.width, other.frame.size.height);
				// AppKit keeps its fullscreen toolbar window visible normally.
				if (other != win && other.isVisible &&
					![NSStringFromClass(other.class) isEqualToString:@"NSToolbarFullScreenWindow"])
					ok = false;
			}
			xr_window_set_mode(g_win, xr_window_mode_windowed, -1);
			run_for(3.0);
			xr_window_set_mode(g_win, xr_window_mode_fullscreen, -1);
			bool immediate = (win.styleMask & NSWindowStyleMaskFullScreen) != 0;
			printf("runtime fullscreen entry immediate=%d\n", immediate);
			run_for(3.0);
			ok = ok && immediate && win.isKeyWindow &&
				(win.styleMask & NSWindowStyleMaskFullScreen);
			xr_window_set_mode(g_win, xr_window_mode_windowed, -1);
			run_for(3.0);
			ok = ok && !(win.styleMask & NSWindowStyleMaskFullScreen);
			xr_platform_shutdown();
			printf("STARTUP %s\n", ok ? "OK" : "FAILED");
			return ok ? 0 : 1;
		}
		xr_cursor_show(false);
		xr_cursor_confine(true);
		run_for(1.0);
		state("windowed");
		if (automatic)
		{
			xr_window_set_mode(g_win, xr_window_mode_fullscreen, -1);
			run_for(3.0);
			state("fullscreen");
			xr_window_set_mode(g_win, xr_window_mode_windowed, -1);
			run_for(3.0);
			state("windowed again");
			xr_window_set_mode(g_win, xr_window_mode_borderless, -1);
			run_for(1.5);
			state("borderless");
			xr_window_set_mode(g_win, xr_window_mode_windowed, -1);
			run_for(1.5);
			state("windowed final");
		}
		else
		{
			while (!xr_quit_requested())
				frame();
		}
		xr_cursor_confine(false);
		xr_cursor_show(true);
		xr_platform_shutdown();
	}
	return 0;
}
