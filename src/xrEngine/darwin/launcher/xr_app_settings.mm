#include "xr_launcher_internal.h"
#include "../xr_startup_coordinator.h"
#include "../user_config_seed.h"
#include <atomic>
#include <cstdio>
#include <string_view>

extern char** environ;

bool xr_show_launcher()
{
    @autoreleasepool
    {
        if (!InstallationService::running_as_bundle())
            return true;

        // Control held, or an unattended benchmark run (native port), skips the launcher window.
        if ((NSEvent.modifierFlags & NSEventModifierFlagControl) || getenv("DARWIN_BENCHMARK") || getenv("DARWIN_BENCHMARK_PLAN"))
            return true;
        LauncherCoordinator* controller = [LauncherCoordinator new];
        return [controller runLauncher];
    }
}

// ---------------------------------------------------------------- menu

@interface XRAppMenuTarget : NSObject
@end

@implementation XRAppMenuTarget

- (void)showAbout:(id)sender
{
    NSString* path = [NSBundle.mainBundle pathForResource:@"BUILD-MANIFEST" ofType:@"json"];
    NSData* data = path ? [NSData dataWithContentsOfFile:path] : nil;
    NSDictionary* manifest = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
    const bool haveManifest = [manifest isKindOfClass:NSDictionary.class];
    NSDictionary* engine = haveManifest && [manifest[@"engine"] isKindOfClass:NSDictionary.class] ? manifest[@"engine"] : @{};
    NSDictionary* meta = haveManifest && [manifest[@"meta"] isKindOfClass:NSDictionary.class] ? manifest[@"meta"] : @{};
    NSString* (^text)(id) = ^NSString*(id value) {
        return [value isKindOfClass:NSString.class] && [value length] ? value : @"unknown";
    };
    NSString* (^build)(id, id) = ^NSString*(id branch, id commit) {
        NSString* hash = text(commit);
        return [NSString stringWithFormat:@"%@ · %@", text(branch), hash.length > 9 ? [hash substringToIndex:9] : hash];
    };
    NSString* engineBuild = build(engine[@"branch"], engine[@"commit"]);
    if ([engine[@"uncommitted_changes"] boolValue])
        engineBuild = [engineBuild stringByAppendingString:@" (uncommitted changes)"];

    NSAlert* alert = [NSAlert new];
    alert.messageText = @"About Anomaly";
    if (haveManifest) {
        alert.informativeText = [NSString stringWithFormat:
            @"Engine: %@\nVersion: %@ (%@)\nDXMT: %@\nvkd3d: %@\nBuilt: %@",
            engineBuild, text(engine[@"short_version"]), text(engine[@"build_version"]),
            build(meta[@"dxmt_branch"], meta[@"dxmt_commit"]),
            build(meta[@"vkd3d_branch"], meta[@"vkd3d_commit"]),
            text(meta[@"built_at"])];
    } else {
        alert.informativeText = @"Anomaly for macOS\n\nBuild information is not available (no BUILD-MANIFEST.json).";
    }
    [alert addButtonWithTitle:@"OK"];
    [alert runModal];
}

- (void)chooseInstallation:(id)sender
{
    NSAlert* alert = [NSAlert new];
    alert.messageText = @"Choose another installation";
    alert.informativeText = @"The app restarts and opens installation setup. Choose an Anomaly folder and optionally a mod library. Cancelling keeps the current installation.";
    [alert addButtonWithTitle:@"Relaunch now"];
    [alert addButtonWithTitle:@"Cancel"];
    if ([alert runModal] == NSAlertFirstButtonReturn)
    {
        SettingsStore::set_preference(kReselectKey, @YES);
        CFPreferencesAppSynchronize(kDomain);
        relaunch_application();
    }
}

- (void)openLicenses:(id)sender
{
    NSMutableArray<NSURL*>* urls = [NSMutableArray new];
    for (NSString* name in @[@"licenses", @"NOTICE"])
    {
        NSString* path = [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:name];
        if ([NSFileManager.defaultManager fileExistsAtPath:path])
            [urls addObject:[NSURL fileURLWithPath:path]];
    }
    if (urls.count)
        [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:urls];
    else
        show_message(@"Licenses", @"Bundled notices and licenses are missing from this app. Use a complete packaged build.");
}

- (void)quitApp:(id)sender
{
    [NSApp terminate:nil];
}

@end

void xr_install_app_menu_items()
{
    @autoreleasepool
    {
        NSMenu* main = NSApp.mainMenu;
        if (!main)
        {
            main = [[NSMenu alloc] initWithTitle:@"Main"];
            NSMenuItem* appItem = [[NSMenuItem alloc] initWithTitle:@"Anomaly" action:nil keyEquivalent:@""];
            appItem.submenu = [[NSMenu alloc] initWithTitle:@"Anomaly"];
            [main addItem:appItem];
            NSApp.mainMenu = main;
        }
        NSMenu* appMenu = NSApp.mainMenu.itemArray.firstObject.submenu;
        if (!appMenu)
            return;
        [appMenu removeAllItems];
        static XRAppMenuTarget* target = [XRAppMenuTarget new];
        [appMenu addItemWithTitle:@"About Anomaly" action:@selector(showAbout:) keyEquivalent:@""].target = target;
        [appMenu addItem:[NSMenuItem separatorItem]];
        [appMenu addItemWithTitle:@"Pick installation" action:@selector(chooseInstallation:) keyEquivalent:@""].target = target;
        [appMenu addItemWithTitle:@"Licenses" action:@selector(openLicenses:) keyEquivalent:@""].target = target;
        [appMenu addItem:[NSMenuItem separatorItem]];
        NSMenuItem* quitItem = [appMenu addItemWithTitle:@"Quit Anomaly" action:@selector(quitApp:) keyEquivalent:@"q"];
        quitItem.target = target;
    }
}


namespace {
void show_startup_progress(std::string detail, size_t completed = 0, size_t total = 0,
    const char* stage = nullptr)
{
    dispatch_async(dispatch_get_main_queue(), ^{
        StartupCoordinator::setProgress(detail, completed, total, stage);
    });
}

xr_startup::Result compile_startup_shaders(NSString* root, NSString* userLtx, bool metal = false)
{
    // The CLI owns its engine globals. Do not initialize Core in the launcher,
    // or let a skipped compiler continue writing caches after game startup.
    NSTask* process = [NSTask new];
    process.executableURL = NSBundle.mainBundle.executableURL;
    process.currentDirectoryURL = [NSURL fileURLWithPath:root isDirectory:YES];
    process.arguments = metal
        ? @[@"--prepare-metal-pipelines", @"--game-root", root, @"--user-ltx", userLtx]
        : @[@"--precompile-shaders", @"--game-root", root, @"--user-ltx", userLtx];
    NSMutableDictionary* environment = [NSMutableDictionary new];
    // Read the live environment after apply_runtime_environment, including the
    // selected profile, overrides and DXMT adapter settings.
    for (char** entry = environ; entry && *entry; ++entry) {
        NSString* line = @(*entry);
        NSRange equal = [line rangeOfString:@"="];
        if (equal.location != NSNotFound)
            environment[[line substringToIndex:equal.location]] = [line substringFromIndex:equal.location + 1];
    }
    process.environment = environment;
    process.standardInput = NSFileHandle.fileHandleWithNullDevice;
    NSPipe* output = [NSPipe pipe];
    process.standardOutput = output;
    process.standardError = output;
    const auto skipped = std::make_shared<std::atomic_bool>(false);
    const auto aborted = std::make_shared<std::atomic_bool>(false);
    std::string diagnostics;
    const std::string stage = metal ? "Checking saved graphics pipelines" : "Checking cached shaders";
    const auto result = StartupCoordinator::runTask(stage, [&, process, output, skipped, aborted] {
        NSError* error = nil;
        @synchronized(process) {
            if (aborted->load()) return xr_startup::Result{xr_startup::Status::aborted, stage, {}, {}, {}};
            if (skipped->load()) return xr_startup::Result{};
            if (![process launchAndReturnError:&error])
                return xr_startup::Result::failure(stage, error.localizedDescription.UTF8String);
        }
        [output.fileHandleForWriting closeFile];
        std::string pending;
        size_t cachedShaders = 0, compiledShaders = 0, cachedNative = 0, compiledNative = 0;
        auto line = [&](const std::string& text) {
            if (text.empty() || text == "\033[K") return;
            StartupCoordinator::trace(text.c_str());
            diagnostics += text + "\n";
            if (diagnostics.size() > 32768)
                diagnostics.erase(0, diagnostics.find('\n', diagnostics.size() - 32768) + 1);
            size_t completed = 0, total = 0;
            int name = 0;
            if (metal) {
                unsigned done = 0, count = 0, failed = 0, unsupported = 0;
                if (std::sscanf(text.c_str(), "[DXMT pipelines %u/%u] failed %u, unsupported %u",
                                &done, &count, &failed, &unsupported) == 4)
                    show_startup_progress(failed || unsupported ? "Pipelines processed" : "Pipelines prepared",
                        done, count, "Preparing graphics pipelines");
                else if (text == "[DXMT pipelines] No saved recordings for this profile")
                    show_startup_progress("No saved pipelines found");
                else if (text.starts_with("[DXMT pipelines] Preparation unavailable") ||
                         text.starts_with("[DXMT pipelines] Device unavailable") ||
                         text == "[DXMT pipelines] No preparation result reported")
                    show_startup_progress("Graphics pipelines will be prepared during gameplay.");
                return;
            }

            std::sscanf(text.c_str(), " Up to date: %zu", &cachedShaders);
            std::sscanf(text.c_str(), " Compiled: %zu", &compiledShaders);
            std::sscanf(text.c_str(), " Native: %zu reused, %zu compiled", &cachedNative, &compiledNative);
            size_t reusable = 0;
            if (std::sscanf(text.c_str(), "[Shader cache] %zu ready to reuse", &reusable) == 1)
                show_startup_progress(std::to_string(reusable) + " shaders ready to reuse");
            else if (std::sscanf(text.c_str(), "[Game shaders %zu/%zu] %n", &completed, &total, &name) == 2 && name > 0)
                show_startup_progress(text.substr(name), completed, total, "Compiling game shaders");
            else if (std::sscanf(text.c_str(), "[Native Metal shaders %zu/%zu] %n", &completed, &total, &name) == 2 && name > 0)
                show_startup_progress(text.substr(name), completed, total, "Preparing native Metal shaders");
        };
        @try {
            for (;;) {
                NSData* data = output.fileHandleForReading.availableData;
                if (!data.length) break;
                pending.append(static_cast<const char*>(data.bytes), data.length);
                size_t end = 0;
                while ((end = pending.find_first_of("\r\n")) != std::string::npos) {
                    line(pending.substr(0, end));
                    pending.erase(0, end + 1);
                }
            }
            line(pending);
        } @catch (NSException* exception) {
            diagnostics += exception.reason.UTF8String ?: "Cannot read compiler output";
            if (process.running) [process terminate];
            if (aborted->load())
                return xr_startup::Result{xr_startup::Status::aborted, stage, {}, {}, {}};
            return xr_startup::Result::failure(stage, "The preparation output could not be read. You can continue launching.");
        } @finally {
            [output.fileHandleForReading closeFile];
            [process waitUntilExit];
        }
        if (aborted->load()) {
            const std::string detail = metal ? "DXMT pipeline preparation aborted" : "Shader preparation aborted";
            StartupCoordinator::note(detail.c_str());
            return xr_startup::Result{xr_startup::Status::aborted, stage, {}, {}, {}};
        }
        if (skipped->load()) {
            const std::string detail = metal ? "DXMT pipeline preparation skipped; preparing during gameplay instead" :
                "Shader preparation skipped; compiling during gameplay instead";
            StartupCoordinator::note(detail.c_str());
            dispatch_async(dispatch_get_main_queue(), ^{ StartupCoordinator::setProgress(detail); });
            return xr_startup::Result{};
        }
        if (process.terminationReason != NSTaskTerminationReasonExit || process.terminationStatus != 0)
            return xr_startup::Result::failure(stage, metal ? "DXMT pipeline preparation could not finish." :
                "Some shaders could not be compiled. You can continue and let the game compile shaders as needed.");
        if (!metal) {
            const std::string detail = "Shader cache ready: " + std::to_string(cachedShaders) +
                " reused, " + std::to_string(compiledShaders) + " compiled. Native Metal shaders: " +
                std::to_string(cachedNative) + " reused, " + std::to_string(compiledNative) + " compiled";
            StartupCoordinator::trace(detail.c_str());
            dispatch_async(dispatch_get_main_queue(), ^{ StartupCoordinator::setProgress(detail); });
        }
        return xr_startup::Result{};
    }, [process, skipped] {
        @synchronized(process) {
            skipped->store(true);
            if (process.running) [process terminate];
        }
    }, [process, aborted] {
        @synchronized(process) {
            aborted->store(true);
            if (process.running) [process terminate];
        }
    });
    if (result.status == xr_startup::Status::aborted)
        return result;
    if (metal) {
        if (!result.ready()) StartupCoordinator::note("DXMT pipeline preparation failed; preparing during gameplay instead");
        return {};
    }
    if (result.ready()) {
        // On by default; DARWIN_PREPARE_METAL_PIPELINES=0 opts out.
        const char* enabled = getenv("DARWIN_PREPARE_METAL_PIPELINES");
        if (!skipped->load() && !(enabled && std::string_view(enabled) == "0"))
            return compile_startup_shaders(root, userLtx, true);
        return result;
    }

    // Optional preflight errors do not force the installation recovery loop.
    for (;;) {
        NSAlert* alert = [NSAlert new];
        alert.alertStyle = NSAlertStyleWarning;
        alert.messageText = @"Shader compilation could not finish";
        alert.informativeText = @(result.detail.c_str());
        if (!diagnostics.empty()) {
            NSTextView* details = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, 520, 200)];
            details.string = @(diagnostics.c_str()) ?: @"See the startup log for compiler output.";
            details.editable = NO;
            details.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
            NSScrollView* scroll = [[NSScrollView alloc] initWithFrame:details.frame];
            scroll.documentView = details;
            scroll.hasVerticalScroller = YES;
            alert.accessoryView = scroll;
        }
        [alert addButtonWithTitle:@"Continue launching"];
        [alert addButtonWithTitle:@"Show log"];
        [alert addButtonWithTitle:@"Quit"];
        const NSInteger choice = [alert runModal];
        if (choice == NSAlertFirstButtonReturn)
            return StartupCoordinator::runTask("Starting Anomaly", [] { return xr_startup::Result{}; });
        if (choice == NSAlertThirdButtonReturn)
            return {xr_startup::Status::cancelled, "Compiling shaders", {}, {}, {}};
        if (![NSWorkspace.sharedWorkspace openURL:[NSURL fileURLWithPath:@(result.log_path.c_str())]])
            show_message(@"Startup log", @"The startup log could not be opened.");
    }
}
}

xr_startup::Result xr_prepare_game_startup(int argc, char** argv)
{
    if (!InstallationService::running_as_bundle()) return {};
    std::error_code ec;
    std::filesystem::path appdata = InstallationService::runner_appdata_path(@"").fileSystemRepresentation;
    xr_config::seed_native_config(appdata, ec);
    NSString* root = InstallationService::working_directory();
    const std::string gameRoot = root.fileSystemRepresentation;
    const auto aborted = std::make_shared<std::atomic_bool>(false);
    const auto prepared = StartupCoordinator::runTask("Loading mods", [gameRoot, aborted] {
        show_startup_progress("Reading mod profile…");
        std::string error;
        if (!xr_mod_prepare_for_launch(gameRoot, error, [](std::string_view name, size_t completed, size_t total) {
            show_startup_progress(total ? std::string(name) : "Resolving file priority…", completed, total);
        }, aborted.get())) {
            if (aborted->load())
                return xr_startup::Result{xr_startup::Status::aborted, "Loading mods", {}, {}, {}};
            return xr_startup::Result::failure("Loading mods", error, "Repair the MO2 profile or choose another installation, then retry.");
        }
        if (aborted->load())
            return xr_startup::Result{xr_startup::Status::aborted, "Loading mods", {}, {}, {}};
        show_startup_progress("");
        return xr_startup::Result{};
    }, {}, [aborted] { aborted->store(true); });
    if (!prepared.ready()) {
        if (prepared.status == xr_startup::Status::aborted) xr_mod_reset_prepared();
        return prepared;
    }
    NSString* userLtx = InstallationService::runner_appdata_path(@"darwin-user.ltx");
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::string_view(argv[i]) == "-ltx") {
            NSString* name = [@(argv[i + 1]).stringByDeletingPathExtension stringByAppendingPathExtension:@"ltx"];
            userLtx = InstallationService::runner_appdata_path(name);
            if (![NSFileManager.defaultManager fileExistsAtPath:userLtx])
                userLtx = name.isAbsolutePath ? name : [root stringByAppendingPathComponent:name];
            break;
        }
    }
    setenv("DARWIN_PIPELINE_USER_LTX", userLtx.fileSystemRepresentation, 1);
    // Benchmarks control their own cache conditions; do not warm them implicitly.
    const auto result = !getenv("DARWIN_BENCHMARK") && !getenv("DARWIN_BENCHMARK_PLAN") &&
        [RuntimeConfiguration::snapshot()[@"DARWIN_COMPILE_SHADERS"][@"value"] isEqual:@"1"]
        ? compile_startup_shaders(root, userLtx) : prepared;
    if (result.status == xr_startup::Status::aborted) xr_mod_reset_prepared();
    if (result.ready()) StartupCoordinator::beginGame();
    return result;
}
xr_startup::Action xr_recover_startup(const xr_startup::Result& result)
{ return StartupCoordinator::recover(result); }
