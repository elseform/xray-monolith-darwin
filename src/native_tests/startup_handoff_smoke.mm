// Production AppKit/DXMT handoff with disposable windows; no game or installed data.
#import <Cocoa/Cocoa.h>
#define BOOL XRWinBOOL
#include "xrPlatform_Darwin.h"
#include "xr_window_platform.h"
#undef BOOL
#undef interface
#include "xr_startup_progress.h"
#include "xr_startup_coordinator.h"
#include "xr_startup_transition.h"
#include <cstdio>
#include <cstring>
#include <thread>
#include <chrono>

// This window/device handoff fixture does not instantiate launcher menu actions.
void xr_install_app_menu_items() {}

extern "C" {
bool gate_d3d_init(void* view, int width, int height);
void gate_d3d_frame(float r, float g, float b);
void gate_d3d_shutdown();
bool gate_d3d_startup_wait(std::uint64_t token, bool (*service)());
}

static bool service()
{
    xr_pump_events_light();
    return true;
}

static void pump(bool light, double seconds)
{
    const double end = CFAbsoluteTimeGetCurrent() + seconds;
    while (CFAbsoluteTimeGetCurrent() < end)
    {
        if (light) xr_pump_events_light(); else xr_pump_events();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

static int fail(int code, int line)
{
    std::fprintf(stderr, "handoff fixture exit %d at line %d\n", code, line);
    return code;
}

static bool fullscreen_entered;
static void trace(const char* line)
{
    if (std::strstr(line, "fullscreen entered")) fullscreen_entered = true;
}

int main(int argc, char** argv)
{
    @autoreleasepool
    {
        // The same bounded platform-service loop must handle completion, a
        // suspended/closing application and a missing AppKit notification.
        int services = 0;
        if (!xr_wait_startup_transition([&] { return services < 3; }, [] { return true; },
            [&] { ++services; }) || services != 3) return fail(22, __LINE__);
        if (xr_wait_startup_transition([] { return true; }, [] { return false; },
            [&] { ++services; }) || services != 3) return fail(23, __LINE__);
        if (xr_wait_startup_transition([] { return true; }, [] { return true; },
            [&] { ++services; }, std::chrono::milliseconds(0)) || services != 3)
            return fail(24, __LINE__);
        xr_startup_set_log_sink(trace);
        NSString* logDirectory = [NSTemporaryDirectory() stringByAppendingPathComponent:
            [@"XRay.StartupHandoffSmoke-" stringByAppendingString:NSUUID.UUID.UUIDString]];
        NSError* logError = nil;
        if (![[NSFileManager defaultManager] createDirectoryAtPath:logDirectory
            withIntermediateDirectories:YES attributes:nil error:&logError])
        {
            std::fprintf(stderr, "Cannot create fixture log directory: %s\n", logError.localizedDescription.UTF8String);
            return 20;
        }
        StartupCoordinator::setDiagnosticDirectory(logDirectory.fileSystemRepresentation);
        if (setenv("DXMT_LOG_PATH", logDirectory.fileSystemRepresentation, 1) != 0)
            return fail(21, __LINE__);
        std::fprintf(stderr, "DXMT fixture logs: %s\n", logDirectory.fileSystemRepresentation);
        xr_platform_init(argc, argv);
        // A loading worker must leave AppKit events for the main thread, even
        // while that thread is blocked waiting for the worker to finish.
        NSEvent* sentinel = [NSEvent otherEventWithType:NSEventTypeApplicationDefined
            location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0
            context:nil subtype:123 data1:0 data2:0];
        [NSApp postEvent:sentinel atStart:YES];
        bool worker_exception = false;
        std::thread worker([&] {
            @autoreleasepool
            {
                @try
                {
                    xr_pump_events_light();
                    xr_pump_events();
                }
                @catch (NSException* exception)
                {
                    std::fprintf(stderr, "Worker AppKit exception: %s\n", exception.reason.UTF8String);
                    worker_exception = true;
                }
            }
        });
        worker.join();
        if (worker_exception) return fail(29, __LINE__);
        NSEvent* pending = [NSApp nextEventMatchingMask:NSEventMaskApplicationDefined
            untilDate:[NSDate distantPast] inMode:NSDefaultRunLoopMode dequeue:YES];
        if (!pending || pending.subtype != sentinel.subtype)
        {
            std::fprintf(stderr, "Expected application event subtype %d, got %s\n",
                sentinel.subtype, pending.description.UTF8String);
            return fail(30, __LINE__);
        }
        printf("PASS: worker pumps return without AppKit access or waiting for the main thread; main retains queued event\n");
        if (argc == 2 && std::strcmp(argv[1], "--worker-pump-only") == 0)
        {
            xr_platform_shutdown();
            return 0;
        }
        pump(false, 0.1);
        for (int scenario = 0; scenario < 4; ++scenario)
        {
            const int mode = scenario < 3 ? scenario : xr_window_mode_fullscreen;
            const bool deferred_activation = scenario == 3;
            fullscreen_entered = false;
            NSWindow* splash = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 640, 360)
                styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
            splash.releasedWhenClosed = NO;
            xr_show_startup_progress(splash);
            if (!xr_run_startup_work([] { return true; })) return fail(1, __LINE__);
            [NSApp activateIgnoringOtherApps:YES];
            pump(true, 0.1);
            const NSRect splashFrame = splash.frame;
            NSView* artwork = splash.contentView;
            // Match production: window initialization precedes final renderer setup.
            xr_window_desc desc = {"Startup handoff fixture", xr_window_mode_windowed, -1, 640, 480};
            xr_window_t handle = xr_window_create(&desc);
            NSView* metal = (__bridge NSView*)xr_window_get_view(handle);
            NSWindow* game = metal.window;
            if (game.visible || !splash.visible || game.contentView.subviews.count != 1)
                return fail(2, __LINE__);
            xr_window_request_foreground(handle);
            pump(false, 0.05);
            if (game.visible || !xr_startup_progress_pending()) return fail(3, __LINE__);
            const auto stale = xr_window_startup_frame_token();
            xr_window_set_mode(handle, (xr_window_mode)mode, -1);
            xr_window_set_render_size(handle, 1280, 720);
            xr_window_startup_frame_ready(stale);
            pump(false, 0.1);
            if (game.visible || !xr_startup_progress_pending() ||
                !NSEqualRects(splash.frame, splashFrame) || artwork.window != splash)
                return fail(4, __LINE__);
            if (game.styleMask & NSWindowStyleMaskFullScreen) return fail(5, __LINE__);
            if (mode != xr_window_mode_borderless &&
                !NSEqualSizes(game.contentView.bounds.size,
                    NSMakeSize(1280 / game.backingScaleFactor, 720 / game.backingScaleFactor)))
                return fail(15, __LINE__); // never reveal the temporary 640 x 480 geometry
            if (!gate_d3d_init((__bridge void*)metal, 1280, 720)) return fail(6, __LINE__);
            if (deferred_activation)
            {
                [NSApp hide:nil];
                pump(true, 0.1);
                if (NSApp.isActive) return fail(7, __LINE__);
                xr_window_request_foreground(handle);
                if (NSApp.isActive || game.visible) return fail(8, __LINE__);
            }
            const auto token = xr_window_startup_frame_token();
            // Exactly one presentation. Handoff must not need a later render frame.
            gate_d3d_frame(0.03, 0.12, 0.06);
            if (!gate_d3d_startup_wait(token, service)) return fail(9, __LINE__);
            if (!deferred_activation)
            {
                // Closing the preceding borderless window can deactivate this
                // disposable application while DXMT prepares its first frame.
                // Establish the active-scenario precondition after that work.
                [NSApp activateIgnoringOtherApps:YES];
                const double activation_deadline = CFAbsoluteTimeGetCurrent() + 2;
                while (!NSApp.isActive && CFAbsoluteTimeGetCurrent() < activation_deadline)
                    pump(true, 0.01);
                if (!NSApp.isActive) return fail(28, __LINE__);
            }
            xr_window_startup_frame_ready(token);
            if (mode == xr_window_mode_fullscreen && !deferred_activation)
            {
                // Production immediately resumes synchronous save loading here.
                // No fixture-only event pump may complete the transition first.
                if (!fullscreen_entered || !(game.styleMask & NSWindowStyleMaskFullScreen) ||
                    xr_startup_progress_pending()) return fail(25, __LINE__);
                const NSRect settled = game.frame;
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
                if (!NSEqualRects(settled, game.frame)) return fail(26, __LINE__);
            }
            if (deferred_activation)
            {
                pump(false, 0.1);
                if (NSApp.isActive || game.visible || !xr_startup_progress_pending())
                    return fail(10, __LINE__);
                [NSApp unhide:nil];
                [NSApp activateIgnoringOtherApps:YES];
            }
            const double deadline = CFAbsoluteTimeGetCurrent() + 8;
            while (CFAbsoluteTimeGetCurrent() < deadline)
            {
                xr_pump_events();
                if (!xr_startup_progress_pending() &&
                    (mode != xr_window_mode_fullscreen || (game.styleMask & NSWindowStyleMaskFullScreen))) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            if (xr_startup_progress_pending() || splash.visible || splash.contentView || artwork.window)
                return fail(11, __LINE__);
            if (!game.visible || game.contentView.subviews.count != 1) return fail(12, __LINE__);
            if (mode == xr_window_mode_fullscreen && !(game.styleMask & NSWindowStyleMaskFullScreen))
                return fail(13, __LINE__);
            if (mode == xr_window_mode_fullscreen && !fullscreen_entered) return fail(27, __LINE__);
            printf("PASS: mode=%d deferred_activation=%d hidden preparation, stable splash, stale rejection, single-frame handoff, settled mode before loading and UI cleanup\n", mode, deferred_activation);
            gate_d3d_shutdown();
            xr_window_destroy(handle);
            pump(false, 0.1);
        }
        xr_platform_shutdown();
        if (xr_startup_progress_pending()) return fail(14, __LINE__);
    }
    return 0;
}
