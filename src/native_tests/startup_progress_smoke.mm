#import <Cocoa/Cocoa.h>
#include "../xrEngine/darwin/xr_startup_progress.h"
#include "../xrEngine/darwin/xr_startup_coordinator.h"
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <atomic>
#include <chrono>
#include <thread>
#include <cstdio>
#include <cmath>

@interface XRMenuProbe : NSObject
- (void)probe:(id)sender;
@end
@implementation XRMenuProbe
- (void)probe:(id)sender {}
@end

@interface XRStartupDisplayProbe : NSWindow
@property(nonatomic) NSUInteger displayPasses;
@end
@implementation XRStartupDisplayProbe
- (void)displayIfNeeded
{
    ++_displayPasses;
    [super displayIfNeeded];
}
@end

int main(int argc, char** argv)
{
    @autoreleasepool
    {
        [NSApplication sharedApplication];
        char temporary[] = "/tmp/anomaly-startup.XXXXXX";
        const char* diagnostic = mkdtemp(temporary);
        if (!diagnostic) return 21;
        StartupCoordinator::setDiagnosticDirectory(diagnostic);
        XRStartupDisplayProbe* window = [[XRStartupDisplayProbe alloc] initWithContentRect:NSMakeRect(0, 0, 900, 620)
            styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable
            backing:NSBackingStoreBuffered defer:NO];
        window.releasedWhenClosed = NO;
        NSButton* play = [NSButton buttonWithTitle:@"Play" target:nil action:nil];
        [window.contentView addSubview:play];
        XRMenuProbe* probe = [XRMenuProbe new];
        NSMenu* bar = [NSMenu new];
        NSMenuItem* app = [NSMenuItem new];
        [bar addItem:app];
        app.submenu = [NSMenu new];
        NSMenuItem* settings = [app.submenu addItemWithTitle:@"Settings" action:@selector(probe:) keyEquivalent:@","];
        settings.target = probe;
        NSApp.mainMenu = bar;
        __block BOOL menu_enabled = NO;
        dispatch_async(dispatch_get_main_queue(), ^{
            [app.submenu update];
            menu_enabled = settings.enabled && NSApp.modalWindow == nil;
            xr_stop_launcher(true);
        });
        if (!xr_run_launcher_window(window) || !menu_enabled) return 7;
        dispatch_async(dispatch_get_main_queue(), ^{ xr_stop_launcher(false); });
        if (xr_run_launcher_window(window)) return 8;
        xr_show_startup_progress(window);
        if (play.enabled || (window.styleMask & NSWindowStyleMaskClosable)) return 1;
        if (window.contentView.subviews.count != 1) return 2;
        NSView* overlay = window.contentView.subviews.lastObject;
        if (![overlay.accessibilityLabel isEqualToString:@"Starting game"]) return 3;
        if (window.titleVisibility != NSWindowTitleHidden || !window.titlebarAppearsTransparent ||
            !(window.styleMask & NSWindowStyleMaskFullSizeContentView)) return 9;
        NSString* path = [NSBundle.mainBundle pathForResource:@"splash" ofType:@"png"];
        NSImage* supplied = path ? [[NSImage alloc] initWithContentsOfFile:path] : nil;
        const bool hasArtwork = supplied.valid && supplied.size.width > 0 && supplied.size.height > 0;
        const NSSize surface = window.contentView.bounds.size;
        if (hasArtwork)
        {
            if (surface.width > 640 || surface.height > 360 ||
                fabs(surface.width / surface.height - supplied.size.width / supplied.size.height) > 0.001)
                return 10;
        }
        else if (!NSEqualSizes(surface, NSMakeSize(640, 360))) return 10;
        if (overlay.subviews.count != (hasArtwork ? 2 : 1) ||
            ![overlay.subviews.lastObject isKindOfClass:NSVisualEffectView.class]) return 11;
        if (hasArtwork)
        {
            NSImageView* image = (NSImageView*)overlay.subviews.firstObject;
            if (![image isKindOfClass:NSImageView.class] || !image.image.valid ||
                image.imageScaling != NSImageScaleProportionallyUpOrDown ||
                !NSEqualRects(image.frame, overlay.bounds)) return 13;
        }
        [window.contentView layoutSubtreeIfNeeded];
        NSVisualEffectView* status = (NSVisualEffectView*)overlay.subviews.lastObject;
        NSStackView* row = (NSStackView*)status.subviews.lastObject;
        NSProgressIndicator* indicator = (NSProgressIndicator*)row.arrangedSubviews.firstObject;
        NSButton* skip = nil;
        NSButton* abort = nil;
        for (NSView* view in row.arrangedSubviews)
            if ([view isKindOfClass:NSButton.class])
            {
                NSButton* button = (NSButton*)view;
                if ([button.accessibilityIdentifier isEqualToString:@"skipStartupTask"]) skip = button;
                if ([button.accessibilityIdentifier isEqualToString:@"abortStartupTask"]) abort = button;
            }
        if (![indicator isKindOfClass:NSProgressIndicator.class] ||
            indicator.style != NSProgressIndicatorStyleBar || !skip || !abort || !skip.hidden || !abort.hidden ||
            ![skip.title isEqualToString:@"Skip"] ||
            status.material != NSVisualEffectMaterialHUDWindow || status.layer.cornerRadius != 12 ||
            fabs(NSMinY(status.frame) - 14) > 0.5 ||
            fabs(NSMinX(status.frame) - 14) > 0.5 ||
            fabs(NSMaxX(overlay.bounds) - NSMaxX(status.frame) - 14) > 0.5) return 12;
        StartupCoordinator::setProgress("deffer_base_bump", 40, 100);
        if (indicator.indeterminate || fabs(indicator.doubleValue - 0.4) > 0.001) return 30;
        StartupCoordinator::setProgress("No saved pipelines found", 0, 0, "Checking saved graphics pipelines");
        const NSUInteger before_handoff = window.displayPasses;
        StartupCoordinator::beginGame();
        NSTextField* stage = (NSTextField*)status.subviews[0];
        NSTextField* detail = (NSTextField*)status.subviews[1];
        if (window.displayPasses <= before_handoff || ![stage.stringValue isEqualToString:@"Starting Anomaly"] ||
            detail.stringValue.length) return 32;
        std::atomic<bool> main_serviced{false}, off_main{false};
        auto* serviced = &main_serviced;
        const bool result = xr_run_startup_work([&] {
            off_main = !NSThread.isMainThread;
            dispatch_async(dispatch_get_main_queue(), ^{ *serviced = true; });
            // Work must not block the main queue; bounded to avoid hanging a failing test.
            for (int i = 0; i < 100 && !main_serviced; ++i)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            return main_serviced.load();
        });
        if (!result || !off_main || !window.visible || !xr_startup_progress_pending()) return 4;
        std::atomic<bool> drained{false};
        auto interrupted = StartupCoordinator::runTask("Interrupted modal", [&] {
            dispatch_async(dispatch_get_main_queue(), ^{ [NSApp stopModalWithCode:NSModalResponseCancel]; });
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
            drained = true;
            return xr_startup::Result{};
        });
        if (!interrupted.ready() || !drained) return 27;
        std::atomic<bool> skipRequested{false}, skipDrained{false};
        auto skipped = StartupCoordinator::runTask("Compiling shaders", [&] {
            dispatch_async(dispatch_get_main_queue(), ^{
                if (skip.hidden || !skip.enabled || ![skip.title isEqualToString:@"Skip"]) std::abort();
                StartupCoordinator::setProgress("test shader", 3, 10);
                if (indicator.indeterminate || fabs(indicator.doubleValue - 0.3) > 0.001) std::abort();
                [window.contentView layoutSubtreeIfNeeded];
                if (argc > 1)
                {
                    NSView* content = window.contentView;
                    NSBitmapImageRep* image = [content bitmapImageRepForCachingDisplayInRect:content.bounds];
                    [content cacheDisplayInRect:content.bounds toBitmapImageRep:image];
                    if (![[image representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
                        writeToFile:@(argv[1]) atomically:YES]) std::abort();
                }
                [skip performClick:nil];
            });
            for (int i = 0; i < 100 && !skipRequested; ++i)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            if (!skipRequested) return xr_startup::Result::failure("Compiling shaders", "Skip was not delivered");
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            skipDrained = true;
            return xr_startup::Result{};
        }, [&] { skipRequested = true; });
        if (!skipped.ready() || !skipDrained || !skip.hidden || !indicator.indeterminate) return 31;
        const NSRect splashFrame = window.frame;
        // Game preparation must never take the artwork out of this window.
        if (overlay.window != window || !NSEqualRects(window.frame, splashFrame)) return 14;
        std::atomic<bool> abortRequested{false}, abortDrained{false};
        auto aborted = StartupCoordinator::runTask("Loading mods", [&] {
            dispatch_async(dispatch_get_main_queue(), ^{
                if (abort.hidden || !abort.enabled) std::abort();
                [abort performClick:nil];
            });
            for (int i = 0; i < 100 && !abortRequested; ++i)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            if (!abortRequested) return xr_startup::Result::failure("Loading mods", "Abort was not delivered");
            abortDrained = true;
            return xr_startup::Result{xr_startup::Status::aborted, "Loading mods", {}, {}, {}};
        }, {}, [&] { abortRequested = true; });
        if (aborted.status != xr_startup::Status::aborted || !abortDrained || xr_startup_progress_pending()) return 33;
        xr_close_startup_progress();
        if (window.visible || window.contentView || xr_startup_progress_pending()) return 16;
        if (overlay.window) return 15;
        xr_close_startup_progress(); // cleanup is idempotent
        // Failure also exits the modal session; a subsequent attempt can succeed.
        if (xr_run_startup_work([] { return false; })) return 5;
        if (xr_startup_progress_pending()) return 17;
        if (!xr_run_startup_work([] { return true; })) return 6;
        if (!xr_startup_progress_pending()) return 18;
        xr_close_startup_progress();
        __weak NSWindow* releasedWindow;
        __weak NSView* releasedView;
        @autoreleasepool
        {
            NSWindow* temporary = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 640, 360)
                styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
            temporary.releasedWhenClosed = NO;
            xr_show_startup_progress(temporary);
            releasedWindow = temporary;
            releasedView = temporary.contentView;
            xr_close_startup_progress();
        }
        if (releasedWindow || releasedView) return 20;
        auto failed = StartupCoordinator::runTask("Reading profile", []() -> xr_startup::Result {
            throw std::runtime_error("fixture profile missing");
        });
        if (failed.ready() || failed.stage != "Reading profile" || failed.detail != "fixture profile missing" ||
            !std::filesystem::is_regular_file(failed.log_path) || xr_startup_progress_pending()) return 22;
        int prompts = 0, opened = 0;
        auto action = StartupCoordinator::recover(failed, [&](const xr_startup::Result& result) {
            if (result.detail != failed.detail || result.stage != failed.stage) std::abort();
            return ++prompts == 1 ? xr_startup::Action::show_log : xr_startup::Action::retry;
        }, [&](const std::string& path) { ++opened; return path == failed.log_path; });
        if (action != xr_startup::Action::retry || prompts != 2 || opened != 1) return 23;
        int failedPrompts = 0;
        auto logFailure = StartupCoordinator::recover(failed, [&](const xr_startup::Result& result) {
            if (++failedPrompts == 1) return xr_startup::Action::show_log;
            if (result.repair.find("log could not be opened") == std::string::npos) std::abort();
            return xr_startup::Action::quit;
        }, [](const std::string&) { return false; });
        if (logFailure != xr_startup::Action::quit || failedPrompts != 2) return 28;
        const std::string longError(2048, 'x');
        auto detailed = StartupCoordinator::runTask("Detailed failure", [&] {
            return xr_startup::Result::failure("Detailed failure", longError);
        });
        std::ifstream log(detailed.log_path);
        const std::string contents(std::istreambuf_iterator<char>(log), {});
        if (contents.find(longError) == std::string::npos) return 29;
        int installs = 0, launches = 0, preparations = 0, recoveries = 0;
        auto recovered = xr_startup::prepare([&](bool choose) {
            ++installs; if ((installs == 2) != choose) std::abort(); return xr_startup::Result{};
        }, [&] { ++launches; return true; }, [&] {
            return ++preparations < 3 ? failed : xr_startup::Result{};
        }, [&](const xr_startup::Result&) {
            return ++recoveries == 1 ? xr_startup::Action::retry : xr_startup::Action::choose_installation;
        });
        if (!recovered.ready() || installs != 2 || launches != 2 || preparations != 3) return 24;
        int abortLaunches = 0, abortProviders = 0;
        auto returnedToLauncher = xr_startup::prepare([](bool) { return xr_startup::Result{}; },
            [&] { ++abortLaunches; return true; }, [&] {
                return ++abortProviders == 1
                    ? xr_startup::Result{xr_startup::Status::aborted, "Loading mods", {}, {}, {}}
                    : xr_startup::Result{};
            }, [](const xr_startup::Result&) { std::abort(); return xr_startup::Action::quit; });
        if (!returnedToLauncher.ready() || abortLaunches != 2 || abortProviders != 2) return 34;
        auto cancelled = xr_startup::prepare([](bool) { return xr_startup::Result{xr_startup::Status::cancelled, {}, {}, {}, {}}; },
            [] { std::abort(); return false; }, [] { std::abort(); return xr_startup::Result{}; },
            [](const xr_startup::Result&) { std::abort(); return xr_startup::Action::quit; });
        if (cancelled.status != xr_startup::Status::cancelled) return 25;
        auto quit = xr_startup::prepare([&](bool) { return failed; }, [] { return true; }, [] { return xr_startup::Result{}; },
            [](const xr_startup::Result&) { return xr_startup::Action::quit; });
        if (quit.status != xr_startup::Status::failed || quit.detail != failed.detail) return 26;
        std::filesystem::remove_all(diagnostic);
        puts("PASS: blocked startup window, responsive main queue, worker success/failure, separate compact splash and close/release cleanup");
    }
}
