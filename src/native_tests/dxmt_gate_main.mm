// native port gate, AppKit half: opens the platform layer's window (which publishes its state
// to DXMT), hands the NSView to the D3D half, and runs windowed -> native full screen
// -> windowed -> borderless -> windowed while presenting a slowly changing colour.
//
//   ninja -C build XRay.DxmtGate && build/src/native_tests/XRay.DxmtGate [--seconds N]
// Metal validation: MTL_DEBUG_LAYER=1 MTL_SHADER_VALIDATION=1 build/.../XRay.DxmtGate
#import <Cocoa/Cocoa.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <cmath>
#define BOOL XRWinBOOL
#include "xrPlatform_Darwin.h"
#include "xr_window_platform.h"
#undef BOOL
#undef interface

extern "C" {
bool gate_d3d_init(void* view, int width, int height);
void gate_d3d_frame(float r, float g, float b);
void gate_d3d_shutdown();
bool gate_d3d_center_pixel(unsigned char rgb[3]);
}

static xr_window_t g_win;
static int g_frames;
static CFAbsoluteTime g_t0;

static void run_for(double seconds)
{
	const double end = CFAbsoluteTimeGetCurrent() + seconds;
	while (!xr_quit_requested() && CFAbsoluteTimeGetCurrent() < end)
	{
		xr_pump_events();
		const float t = (float)(CFAbsoluteTimeGetCurrent() - g_t0);
		gate_d3d_frame(0.05f, 0.10f + 0.10f * sinf(t * 1.5f), 0.20f + 0.10f * cosf(t));
		++g_frames;
	}
}

// Centre pixel of the render target as the GPU wrote it just before the last present.
static void capture(const char* label, const char*)
{
	unsigned char rgb[3];
	if (gate_d3d_center_pixel(rgb))
		printf("[%s] render target centre rgb=(%d,%d,%d)\n", label, rgb[0], rgb[1], rgb[2]);
	else
		printf("[%s] render target readback failed\n", label);
}

static const char* g_capture_dir;

static void state(const char* label)
{
	int w, h;
	xr_window_get_client_size(g_win, &w, &h);
	NSWindow* win = [((__bridge NSView*)xr_window_get_view(g_win)) window];
	printf("[%s] image=%dx%d window=%.0fx%.0f fullscreen=%d key=%d frames=%d\n", label, w, h, win.frame.size.width,
		win.frame.size.height, (win.styleMask & NSWindowStyleMaskFullScreen) ? 1 : 0, win.isKeyWindow ? 1 : 0, g_frames);
	fflush(stdout);
	if (g_capture_dir)
		capture(label, g_capture_dir);
}

int main(int argc, char** argv)
{
	@autoreleasepool
	{
		double seconds = 2.0;
		for (int i = 1; i + 1 < argc; ++i)
		{
			if (!strcmp(argv[i], "--seconds"))
				seconds = atof(argv[i + 1]);
			if (!strcmp(argv[i], "--capture"))
				g_capture_dir = argv[i + 1];
		}

		xr_platform_init(argc, argv);
		xr_window_desc desc = {"XRay.DxmtGate", xr_window_mode_windowed, -1, 1280, 720};
		g_win = xr_window_create(&desc);
		if (!gate_d3d_init(xr_window_get_view(g_win), 1280, 720))
		{
			printf("GATE FAILED: D3D init\n");
			xr_platform_shutdown();
			return 1;
		}
		g_t0 = CFAbsoluteTimeGetCurrent();
		run_for(seconds);
		state("windowed");
		xr_window_set_mode(g_win, xr_window_mode_fullscreen, -1);
		run_for(seconds + 2.0);
		state("fullscreen");
		xr_window_set_mode(g_win, xr_window_mode_windowed, -1);
		run_for(seconds + 2.0);
		state("windowed again");
		xr_window_set_mode(g_win, xr_window_mode_borderless, -1);
		run_for(seconds);
		state("borderless");
		xr_window_set_mode(g_win, xr_window_mode_windowed, -1);
		run_for(seconds);
		state("windowed final");
		const double elapsed = CFAbsoluteTimeGetCurrent() - g_t0;
		printf("presented %d frames in %.1f s (%.1f fps)\n", g_frames, elapsed, g_frames / elapsed);
		gate_d3d_shutdown();
		xr_platform_shutdown();
		printf("GATE OK\n");
	}
	return 0;
}
