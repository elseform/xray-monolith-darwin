#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
#include "xr_startup_progress.h"
#include "xr_startup_coordinator.h"
#include "../../xrCore/DarwinEnv.h"
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>
#include <memory>
#include <exception>
#include <unistd.h>

@interface XRStartupButtonTarget : NSObject
{
@public
    std::function<void()> action;
    NSString* pendingTitle;
    void (^beforeAction)(void);
}
- (void)trigger:(NSButton*)sender;
@end

@implementation XRStartupButtonTarget
- (void)trigger:(NSButton*)sender
{
    sender.enabled = NO;
    if (pendingTitle) sender.title = pendingTitle;
    if (beforeAction) beforeAction();
    if (action) action();
}
@end

namespace {
NSWindow* startup_window;
NSProgressIndicator* startup_spinner;
NSTextField* startup_stage;
NSTextField* startup_detail;
NSButton* startup_skip;
NSButton* startup_abort;
XRStartupButtonTarget* skip_target;
XRStartupButtonTarget* abort_target;
NSString* diagnostic_directory;
NSString* diagnostic_path;

NSString* diagnosticLog()
{
    if (!diagnostic_path)
    {
        NSString* directory = diagnostic_directory ?: [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Logs/AnomalyDXMT"];
        if (![NSFileManager.defaultManager createDirectoryAtPath:directory withIntermediateDirectories:YES attributes:nil error:nil]) return nil;
        diagnostic_path = [directory stringByAppendingPathComponent:[NSString stringWithFormat:@"startup-%@-%d.log", NSUUID.UUID.UUIDString, getpid()]];
        if (![NSFileManager.defaultManager createFileAtPath:diagnostic_path contents:nil attributes:nil]) diagnostic_path = nil;
    }
    return diagnostic_path;
}

bool launcher_accepted;
void (*log_sink)(const char*);
std::vector<std::string> early_trace;

void disable_controls(NSView* view)
{
    if ([view isKindOfClass:NSControl.class])
        [(NSControl*)view setEnabled:NO];
    for (NSView* child in view.subviews)
        disable_controls(child);
}
}

void StartupCoordinator::setLogSink(void (*sink)(const char*))
{
    std::vector<std::string> backlog;
    @synchronized(NSProcessInfo.processInfo)
    {
        log_sink = sink;
        if (sink) backlog.swap(early_trace);
    }
    if (sink) for (const auto& line : backlog) sink(line.c_str());
}

namespace
{
// The startup failure log keeps every line; stderr and the game log get diagnostics only when asked.
void write_trace(const char* stage, bool show)
{
    const double seconds = std::chrono::duration<double>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    char prefix[128];
    std::snprintf(prefix, sizeof(prefix), "[darwin-startup %.3f] ", seconds);
    const std::string line = std::string(prefix) + (stage ? stage : "");
    if (show)
        std::fprintf(stderr, "%s\n", line.c_str());
    void (*sink)(const char*) = nullptr;
    @synchronized(NSProcessInfo.processInfo)
    {
        NSString* path = diagnosticLog();
        NSFileHandle* file = path ? [NSFileHandle fileHandleForWritingAtPath:path] : nil;
        if (file)
        {
            if ([file seekToEndReturningOffset:nullptr error:nil])
                [file writeData:[[@(line.c_str()) stringByAppendingString:@"\n"] dataUsingEncoding:NSUTF8StringEncoding] error:nil];
            [file closeAndReturnError:nil];
        }
        if (show)
            sink = log_sink;
        if (show && !log_sink && early_trace.size() < 64) early_trace.push_back(line);
    }
    if (sink) sink(line.c_str());
}
}

void StartupCoordinator::trace(const char* stage)
{
    static const bool show = darwin_env::debug();
    write_trace(stage, show);
}

void StartupCoordinator::note(const char* stage) { write_trace(stage, true); }
bool StartupCoordinator::runLauncherWindow(NSWindow* window)
{
    launcher_accepted = false;
    [window makeKeyAndOrderFront:nil];
    [NSApp run];
    return launcher_accepted;
}

void StartupCoordinator::stopLauncher(bool play)
{
    StartupCoordinator::trace(play ? "launcher accepted" : "launcher cancelled");
    launcher_accepted = play;
    [NSApp stop:nil];
    // stop: does not wake an idle event loop when invoked from a dispatched block.
    [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined
        location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0
        context:nil subtype:0 data1:0 data2:0] atStart:YES];
}

void StartupCoordinator::showProgress(NSWindow* window)
{
    NSCAssert(!startup_window, @"Only one startup window may be owned");
    startup_window = window;
    disable_controls(window.contentView);
    [window makeFirstResponder:nil];
    // Keep native window behavior while letting the splash cover the title bar.
    window.styleMask = NSWindowStyleMaskTitled | NSWindowStyleMaskFullSizeContentView;
    window.titleVisibility = NSWindowTitleHidden;
    window.titlebarAppearsTransparent = YES;
    window.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
    for (NSNumber* button in @[@(NSWindowCloseButton), @(NSWindowMiniaturizeButton), @(NSWindowZoomButton)])
        [window standardWindowButton:(NSWindowButton)button.integerValue].hidden = YES;
    NSString* artworkPath = [NSBundle.mainBundle pathForResource:@"splash" ofType:@"png"];
    NSImage* artwork = artworkPath ? [[NSImage alloc] initWithContentsOfFile:artworkPath] : nil;
    NSSize size = NSMakeSize(640, 360); // missing-image fallback
    if (artwork.valid && artwork.size.width > 0 && artwork.size.height > 0)
    {
        const CGFloat scale = MIN(640 / artwork.size.width, 360 / artwork.size.height);
        size = NSMakeSize(artwork.size.width * scale, artwork.size.height * scale);
    }
    else
        artwork = nil;
    // Release the launcher layout; the artwork determines the compact surface.
    window.contentView = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, size.width, size.height)];
    window.contentMinSize = size;
    window.contentMaxSize = size;
    [window setContentSize:size];
    [window center];
    NSView* overlay = [[NSView alloc] initWithFrame:window.contentView.bounds];
    overlay.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    overlay.wantsLayer = YES;
    overlay.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    // Keep an opaque background if the bundled artwork cannot be decoded.
    overlay.layer.backgroundColor = NSColor.blackColor.CGColor;
    [overlay setAccessibilityLabel:@"Starting game"];
    [window.contentView addSubview:overlay];
    if (artwork)
    {
        NSImageView* image = [[NSImageView alloc] initWithFrame:overlay.bounds];
        image.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        image.image = artwork;
        image.imageScaling = NSImageScaleProportionallyUpOrDown;
        [image setAccessibilityElement:NO];
        [overlay addSubview:image];
    }
    // One translucent panel keeps progress readable without a black text strip.
    NSVisualEffectView* status = [NSVisualEffectView new];
    status.material = NSVisualEffectMaterialHUDWindow;
    status.blendingMode = NSVisualEffectBlendingModeWithinWindow;
    status.state = NSVisualEffectStateActive;
    status.wantsLayer = YES;
    status.layer.cornerRadius = 12;
    status.layer.masksToBounds = YES;
    status.translatesAutoresizingMaskIntoConstraints = NO;
    [overlay addSubview:status];
    [NSLayoutConstraint activateConstraints:@[
        [status.leadingAnchor constraintEqualToAnchor:overlay.leadingAnchor constant:14],
        [status.trailingAnchor constraintEqualToAnchor:overlay.trailingAnchor constant:-14],
        [status.bottomAnchor constraintEqualToAnchor:overlay.bottomAnchor constant:-14],
    ]];
    startup_stage = [NSTextField labelWithString:@"Starting Anomaly"];
    startup_stage.font = [NSFont systemFontOfSize:15 weight:NSFontWeightSemibold];
    startup_stage.textColor = NSColor.labelColor;
    startup_stage.lineBreakMode = NSLineBreakByTruncatingTail;
    startup_stage.translatesAutoresizingMaskIntoConstraints = NO;
    startup_detail = [NSTextField labelWithString:@""];
    startup_detail.font = [NSFont systemFontOfSize:13];
    startup_detail.textColor = NSColor.secondaryLabelColor;
    startup_detail.lineBreakMode = NSLineBreakByTruncatingMiddle;
    startup_detail.translatesAutoresizingMaskIntoConstraints = NO;
    [status addSubview:startup_stage];
    [status addSubview:startup_detail];
    [NSLayoutConstraint activateConstraints:@[
        [startup_stage.leadingAnchor constraintEqualToAnchor:status.leadingAnchor constant:14],
        [startup_stage.trailingAnchor constraintEqualToAnchor:status.trailingAnchor constant:-14],
        [startup_stage.topAnchor constraintEqualToAnchor:status.topAnchor constant:12],
        [startup_detail.leadingAnchor constraintEqualToAnchor:startup_stage.leadingAnchor],
        [startup_detail.trailingAnchor constraintEqualToAnchor:startup_stage.trailingAnchor],
        [startup_detail.topAnchor constraintEqualToAnchor:startup_stage.bottomAnchor constant:3],
    ]];
    startup_spinner = [NSProgressIndicator new];
    startup_spinner.style = NSProgressIndicatorStyleBar;
    startup_spinner.controlSize = NSControlSizeSmall;
    startup_spinner.indeterminate = YES;
    startup_spinner.minValue = 0;
    startup_spinner.maxValue = 1;
    [startup_spinner setAccessibilityLabel:@"Startup progress"];
    skip_target = [XRStartupButtonTarget new];
    skip_target->pendingTitle = @"Skipping…";
    startup_skip = [NSButton buttonWithTitle:@"Skip" target:skip_target action:@selector(trigger:)];
    startup_skip.accessibilityIdentifier = @"skipStartupTask";
    startup_skip.accessibilityLabel = @"Skip the current preparation stage for this launch";
    startup_skip.toolTip = @"Skip the current preparation stage for this launch.";
    startup_skip.controlSize = NSControlSizeRegular;
    startup_skip.bezelStyle = NSBezelStyleRounded;
    startup_skip.hidden = YES;
    abort_target = [XRStartupButtonTarget new];
    abort_target->pendingTitle = @"Aborting…";
    abort_target->beforeAction = ^{
        if (startup_skip) startup_skip.enabled = NO;
    };
    startup_abort = [NSButton buttonWithTitle:@"Abort" target:abort_target action:@selector(trigger:)];
    startup_abort.accessibilityIdentifier = @"abortStartupTask";
    startup_abort.accessibilityLabel = @"Abort launch";
    startup_abort.toolTip = @"Cancel launch and return to the launcher.";
    startup_abort.controlSize = NSControlSizeRegular;
    startup_abort.bezelStyle = NSBezelStyleRounded;
    startup_abort.hidden = YES;
    NSStackView* progress = [NSStackView stackViewWithViews:@[startup_spinner, startup_skip, startup_abort]];
    progress.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    progress.alignment = NSLayoutAttributeCenterY;
    progress.spacing = 12;
    progress.detachesHiddenViews = YES;
    progress.translatesAutoresizingMaskIntoConstraints = NO;
    [startup_spinner setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    [startup_skip setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    [startup_abort setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    [status addSubview:progress];
    [NSLayoutConstraint activateConstraints:@[
        [progress.leadingAnchor constraintEqualToAnchor:status.leadingAnchor constant:14],
        [progress.trailingAnchor constraintEqualToAnchor:status.trailingAnchor constant:-14],
        [progress.topAnchor constraintEqualToAnchor:startup_detail.bottomAnchor constant:8],
        [progress.bottomAnchor constraintEqualToAnchor:status.bottomAnchor constant:-12],
    ]];
    [startup_spinner startAnimation:nil];
    [window displayIfNeeded];
}

xr_startup::Result StartupCoordinator::runTask(const std::string& stage,
    const std::function<xr_startup::Result()>& work, const std::function<void()>& skip,
    const std::function<void()>& abort)
{
    NSCAssert(NSThread.isMainThread, @"Startup UI must run on the main thread");
    @autoreleasepool
    {
        trace(stage.c_str());
        if (!progressPending())
        {
            NSWindow* window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 640, 360)
                styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
            window.title = @"Anomaly";
            window.releasedWhenClosed = NO;
            [window center];
            showProgress(window);
        }
        NSWindow* window = startup_window;
        startup_stage.stringValue = @(stage.c_str());
        startup_detail.stringValue = @"";
        startup_spinner.indeterminate = YES;
        [startup_spinner startAnimation:nil];
        startup_skip.hidden = !skip;
        startup_skip.enabled = YES;
        startup_skip.title = @"Skip";
        skip_target->action = skip;
        startup_abort.hidden = !abort;
        startup_abort.enabled = YES;
        startup_abort.title = @"Abort";
        abort_target->action = abort;
        [window makeKeyAndOrderFront:nil];
        struct Completion { bool finished = false; xr_startup::Result result; };
        const auto completion = std::make_shared<Completion>();
        const auto task = work;
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
            @autoreleasepool
            {
                xr_startup::Result result;
                try { result = task(); }
                catch (const std::exception& error) { result = xr_startup::Result::failure(stage, error.what(), "Repair the reported files, then retry."); }
                catch (...) { result = xr_startup::Result::failure(stage, "Unexpected preparation failure.", "Show the startup log, then retry or choose another installation."); }
                if (result.stage.empty()) result.stage = stage;
                dispatch_async(dispatch_get_main_queue(), ^{
                    // Publish the result and completion together on the main queue.
                    completion->result = result;
                    completion->finished = true;
                    if (NSApp.modalWindow == window) [NSApp stopModalWithCode:NSModalResponseOK];
                });
            }
        });
        // A foreign stopModal must not let a borrowed callback outlive its caller.
        while (!completion->finished) [NSApp runModalForWindow:window];
        skip_target->action = {};
        abort_target->action = {};
        startup_skip.hidden = YES;
        startup_abort.hidden = YES;
        // Keep the last stage's result visible while handing off to the engine.
        // The next task clears it when that task actually starts.
        startup_spinner.indeterminate = YES;
        [startup_spinner startAnimation:nil];
        xr_startup::Result result = completion->result;
        if (result.ready()) trace((stage + ": complete").c_str());
        else if (result.status == xr_startup::Status::aborted) trace((stage + ": aborted").c_str());
        else note(result.detail.c_str());
        if (!result.ready())
        {
            result.log_path = diagnosticLog().fileSystemRepresentation ?: "";
            closeProgress();
        }
        return result;
    }
}

void StartupCoordinator::setProgress(const std::string& detail, size_t completed, size_t total,
    const char* stage)
{
    NSCAssert(NSThread.isMainThread, @"Startup progress must update on the main queue");
    if (!startup_window || (!startup_skip.hidden && !startup_skip.enabled) ||
        (!startup_abort.hidden && !startup_abort.enabled)) return;
    if (stage) startup_stage.stringValue = @(stage);
    NSString* message = @(detail.c_str()) ?: @"";
    if (!total)
        startup_detail.stringValue = message;
    else if (detail.empty())
        startup_detail.stringValue = [NSString stringWithFormat:@"%zu / %zu", completed, total];
    else
        startup_detail.stringValue = [NSString stringWithFormat:@"%zu / %zu · %@", completed, total, message];
    startup_spinner.indeterminate = total == 0;
    if (total) {
        [startup_spinner stopAnimation:nil];
        startup_spinner.doubleValue = MIN(1.0, double(completed) / double(total));
    } else [startup_spinner startAnimation:nil];
}

void StartupCoordinator::beginGame()
{
    NSCAssert(NSThread.isMainThread, @"Startup handoff must run on the main thread");
    if (!startup_window) return;
    startup_skip.hidden = YES;
    startup_abort.hidden = YES;
    startup_stage.stringValue = @"Starting Anomaly";
    startup_detail.stringValue = @"";
    trace("Starting Anomaly");
    // Engine initialization takes over the main thread before AppKit can display
    // another frame of the splash through the event loop.
    [startup_window displayIfNeeded];
    [CATransaction flush];
}

bool StartupCoordinator::runWork(const std::function<bool()>& work)
{
    const bool ready = runTask("Loading mods", [&] {
        return work() ? xr_startup::Result{} : xr_startup::Result::failure("Loading mods", "Mod preparation failed.", "Repair the MO2 profile, then retry.");
    }).ready();
    if (ready) beginGame();
    return ready;
}

void StartupCoordinator::setDiagnosticDirectory(const std::string& directory)
{
    NSCAssert(NSThread.isMainThread, @"Diagnostic location is configured before startup work");
    diagnostic_directory = @(directory.c_str()); diagnostic_path = nil;
}

xr_startup::Action StartupCoordinator::recover(const xr_startup::Result& failure,
    const std::function<xr_startup::Action(const xr_startup::Result&)>& prompt,
    const std::function<bool(const std::string&)>& openLog)
{
    NSCAssert(NSThread.isMainThread, @"Startup recovery must run on the main thread");
    xr_startup::Result result = failure;
    trace((result.stage + ": " + result.detail + " " + result.repair).c_str());
    if (result.log_path.empty()) result.log_path = diagnosticLog().fileSystemRepresentation ?: "";
    closeProgress();
    for (;;)
    {
        xr_startup::Action action;
        if (prompt) action = prompt(result);
        else
        {
            NSAlert* alert = [NSAlert new];
            alert.messageText = [NSString stringWithFormat:@"Could not finish %@", @(result.stage.c_str())];
            alert.informativeText = [NSString stringWithFormat:@"%@\n\n%@", @(result.detail.c_str()), @(result.repair.c_str())];
            for (NSString* title in @[@"Retry", @"Pick installation", @"Show log", @"Quit"]) [alert addButtonWithTitle:title];
            NSInteger response = [alert runModal] - NSAlertFirstButtonReturn;
            action = response == 0 ? xr_startup::Action::retry : response == 1 ? xr_startup::Action::choose_installation :
                response == 2 ? xr_startup::Action::show_log : xr_startup::Action::quit;
        }
        if (action != xr_startup::Action::show_log) return action;
        const bool opened = openLog ? openLog(result.log_path) : !result.log_path.empty() &&
            [NSWorkspace.sharedWorkspace openURL:[NSURL fileURLWithPath:@(result.log_path.c_str())]];
        if (!opened) result.repair += " The log could not be opened. Check access to ~/Library/Logs/AnomalyDXMT, then retry.";
    }
}

bool StartupCoordinator::progressPending()
{
    return startup_window != nil;
}

void StartupCoordinator::closeProgress()
{
    [startup_spinner stopAnimation:nil];
    startup_spinner = nil;
    startup_stage = nil;
    startup_detail = nil;
    startup_skip = nil;
    startup_abort = nil;
    if (skip_target) skip_target->action = {};
    if (abort_target) { abort_target->action = {}; abort_target->beforeAction = nil; }
    skip_target = nil;
    abort_target = nil;
    // Closing must release the view tree as well as remove the window from screen.
    startup_window.delegate = nil;
    [startup_window orderOut:nil];
    startup_window.contentView = nil;
    [startup_window close];
    startup_window = nil;
}

void xr_startup_set_log_sink(void (*sink)(const char*)) { StartupCoordinator::setLogSink(sink); }
void xr_startup_trace(const char* stage) { StartupCoordinator::trace(stage); }
void xr_startup_note(const char* stage) { StartupCoordinator::note(stage); }
bool xr_run_launcher_window(NSWindow* window) { return StartupCoordinator::runLauncherWindow(window); }
void xr_stop_launcher(bool play) { StartupCoordinator::stopLauncher(play); }
void xr_show_startup_progress(NSWindow* window) { StartupCoordinator::showProgress(window); }
bool xr_run_startup_work(const std::function<bool()>& work) { return StartupCoordinator::runWork(work); }
bool xr_startup_progress_pending() { return StartupCoordinator::progressPending(); }
void xr_close_startup_progress() { StartupCoordinator::closeProgress(); }
