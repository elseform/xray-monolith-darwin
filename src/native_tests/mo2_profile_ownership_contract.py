#!/usr/bin/env python3
"""Exercise MO2 explicit profile ownership, migration, external INI isolation,
profile switching, disappearing profile handling, and Anomaly-only mode."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile

here = Path(__file__).resolve().parent
root = here.parent
darwin = root / "xrEngine" / "darwin"
launcher = darwin / "launcher"

test_source = r'''
#import <Cocoa/Cocoa.h>
#include "mo2_import.h"
#include "mo2_profile_document.h"
#include "xr_launcher_services.h"
#include "xr_launcher_internal.h"
static bool fail_setting_sync;
static Boolean fixture_sync(CFStringRef domain) {
    if (fail_setting_sync) { fail_setting_sync = false; return false; }
    return CFPreferencesAppSynchronize(domain);
}
#define CFPreferencesAppSynchronize fixture_sync
#include "xr_settings_store.mm"
#undef CFPreferencesAppSynchronize
#include "xr_settings_snapshot.mm"
#include "xr_runtime_configuration.mm"
#include "xr_launcher_coordinator.mm"
#include "xr_modlist_page_controller.mm"
#include "xr_installation_page_controller.mm"
#include "xr_installation_service.mm"
#include "xr_mod_session_service.mm"
#include "xr_save_catalog.mm"
#include "xr_support_report.mm"
#include "xr_about_page_controller.mm"
#include "xr_debug_page_controller.mm"
#include "xr_display_page_controller.mm"
#include "xr_input_page_controller.mm"
#include "xr_play_page_controller.mm"
#include <cassert>
#include <iostream>

__attribute__((weak)) void xr_install_app_menu_items() {}

#import <objc/runtime.h>

#define CHECK(x) do { if (!(x)) { std::cerr << "CHECK FAILED at " << __LINE__ << ": " << #x << std::endl; std::exit(1); } } while(0)

void xr_show_startup_progress(NSWindow*) {}
bool xr_run_launcher_window(NSWindow*) { return true; }
void xr_stop_launcher(bool) {}
void xr_startup_trace(char const*) {}
bool xr_shader_cache_restart(NSArray<NSDictionary*>*, NSString* __autoreleasing*) { return true; }
NSArray<NSDictionary*>* xr_shader_cache_locations(NSString*, NSString* __autoreleasing*) { return @[]; }
namespace xr_shader_compiler {
CompileResult compile_all_shaders(const std::string&, const std::string&, const std::string&, const std::string&, const std::string&, ProgressCallback) { return {}; }
ExportResult export_resolved_shaders(const std::string&, const std::string&, const std::string&, const std::string&, ExportProgressCallback) { return {}; }
}
extern "C" int lzo1x_decompress_safe(const unsigned char*, unsigned long, unsigned char*, unsigned long*, void*) { return 0; }

bool EngineDataService::prepare(NSString*, NSString*) { return true; }
NSString* EngineDataService::issue(NSString*, NSString*) { return nil; }
NSDictionary* xr_installation_work(NSString*, NSDictionary* (^work)(void (^report)(NSString*))) { return work(^(NSString*) {}); }

int main() {
    @autoreleasepool {
        Method m = class_getInstanceMethod(NSAlert.class, @selector(runModal));
        method_setImplementation(m, imp_implementationWithBlock(^NSInteger(NSAlert* self){
            return NSAlertFirstButtonReturn;
        }));
        [NSApplication sharedApplication];
        NSString* tmp = [NSTemporaryDirectory() stringByAppendingPathComponent:[NSString stringWithFormat:@"mo2_task1_%d", getpid()]];
        [NSFileManager.defaultManager createDirectoryAtPath:tmp withIntermediateDirectories:YES attributes:nil error:nil];
        NSString* game = [tmp stringByAppendingPathComponent:@"Anomaly"];
        NSString* mo2 = [tmp stringByAppendingPathComponent:@"MO2"];
        NSString* secondMO2 = [tmp stringByAppendingPathComponent:@"MO2_Second"];
        [NSFileManager.defaultManager createDirectoryAtPath:game withIntermediateDirectories:YES attributes:nil error:nil];
        [NSFileManager.defaultManager createDirectoryAtPath:[game stringByAppendingPathComponent:@"gamedata"] withIntermediateDirectories:YES attributes:nil error:nil];
        [NSFileManager.defaultManager createDirectoryAtPath:[game stringByAppendingPathComponent:@"appdata"] withIntermediateDirectories:YES attributes:nil error:nil];
        for (NSString* rel in @[@"db/files.db0", @"db/shaders.db0", @"db/configs/configs.db0", @"db/configs/scripts.db0"]) {
            [NSFileManager.defaultManager createDirectoryAtPath:[[game stringByAppendingPathComponent:rel] stringByDeletingLastPathComponent] withIntermediateDirectories:YES attributes:nil error:nil];
            [@"dummy" writeToFile:[game stringByAppendingPathComponent:rel] atomically:YES encoding:NSUTF8StringEncoding error:nil];
        }
        NSString* fsgameContent = [NSString stringWithFormat:
            @"$fs_root$ = %@\n"
            @"$app_data_root$ = true | false | $fs_root$ | appdata/\n"
            @"$game_data$ = true | false | $fs_root$ | gamedata/\n"
            @"$arch_dir_resource$ = true | false | $fs_root$ | db/mods/\n", game];
        [fsgameContent writeToFile:[game stringByAppendingPathComponent:@"fsgame.ltx"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
        [NSFileManager.defaultManager changeCurrentDirectoryPath:game];

        // Create first MO2 structure
        [NSFileManager.defaultManager createDirectoryAtPath:[mo2 stringByAppendingPathComponent:@"profiles/Default"] withIntermediateDirectories:YES attributes:nil error:nil];
        [NSFileManager.defaultManager createDirectoryAtPath:[mo2 stringByAppendingPathComponent:@"profiles/Other"] withIntermediateDirectories:YES attributes:nil error:nil];
        [NSFileManager.defaultManager createDirectoryAtPath:[mo2 stringByAppendingPathComponent:@"mods"] withIntermediateDirectories:YES attributes:nil error:nil];
        [NSFileManager.defaultManager createDirectoryAtPath:[mo2 stringByAppendingPathComponent:@"overwrite"] withIntermediateDirectories:YES attributes:nil error:nil];
        [@"+ModA\n" writeToFile:[mo2 stringByAppendingPathComponent:@"profiles/Default/modlist.txt"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
        [@"+ModB\n" writeToFile:[mo2 stringByAppendingPathComponent:@"profiles/Other/modlist.txt"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
        NSString* iniContent = [NSString stringWithFormat:@"[General]\nselected_profile=Default\ngamePath=Z:%@\n", game];
        [iniContent writeToFile:[mo2 stringByAppendingPathComponent:@"ModOrganizer.ini"] atomically:YES encoding:NSUTF8StringEncoding error:nil];

        // Create second MO2 structure
        [NSFileManager.defaultManager createDirectoryAtPath:[secondMO2 stringByAppendingPathComponent:@"profiles/Profile2"] withIntermediateDirectories:YES attributes:nil error:nil];
        [NSFileManager.defaultManager createDirectoryAtPath:[secondMO2 stringByAppendingPathComponent:@"mods"] withIntermediateDirectories:YES attributes:nil error:nil];
        [NSFileManager.defaultManager createDirectoryAtPath:[secondMO2 stringByAppendingPathComponent:@"overwrite"] withIntermediateDirectories:YES attributes:nil error:nil];
        [@"+ModC\n" writeToFile:[secondMO2 stringByAppendingPathComponent:@"profiles/Profile2/modlist.txt"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
        NSString* ini2 = [NSString stringWithFormat:@"[General]\nselected_profile=Profile2\ngamePath=Z:%@\n", game];
        [ini2 writeToFile:[secondMO2 stringByAppendingPathComponent:@"ModOrganizer.ini"] atomically:YES encoding:NSUTF8StringEncoding error:nil];

        // 1. Migration: Blank selection in saved settings migrates to named profile once and persists
        NSDictionary* initial = @{@"DARWIN_MO2_INSTANCE": mo2};
        SettingsStore::store_settings(initial, @"");
        CHECK([SettingsStore::saved_values()[@"DARWIN_MO2_PROFILE"] length] == 0);

        LauncherCoordinator* launcher = [LauncherCoordinator new];
        [launcher build];
        [launcher loadControls];

        CHECK([[launcher valueOfControl:launcher.controls[@"DARWIN_MO2_PROFILE"]] isEqual:@"Default"]);
        CHECK([SettingsStore::saved_values()[@"DARWIN_MO2_PROFILE"] isEqual:@"Default"]);
        // Follow MO2 entry must not exist in popup
        NSPopUpButton* profilePopup = (NSPopUpButton*)launcher.controls[@"DARWIN_MO2_PROFILE"];
        for (NSMenuItem* item in profilePopup.itemArray) {
            CHECK(![item.title containsString:@"Follow MO2"]);
        }
        std::cout << "1. Migration check passed" << std::endl;

        // 2. External INI Change: external tool changes ModOrganizer.ini to selected_profile=Other
        NSString* updatedIni = [NSString stringWithFormat:@"[General]\nselected_profile=Other\ngamePath=Z:%@\n", game];
        [updatedIni writeToFile:[mo2 stringByAppendingPathComponent:@"ModOrganizer.ini"] atomically:YES encoding:NSUTF8StringEncoding error:nil];

        // Restart launcher
        LauncherCoordinator* restarted = [LauncherCoordinator new];
        [restarted build];
        [restarted loadControls];

        // Launcher must keep Default; must NOT silently follow MO2 INI!
        CHECK([[restarted valueOfControl:restarted.controls[@"DARWIN_MO2_PROFILE"]] isEqual:@"Default"]);
        CHECK([SettingsStore::saved_values()[@"DARWIN_MO2_PROFILE"] isEqual:@"Default"]);
        std::cout << "2. External INI change isolation check passed" << std::endl;

        // 3. Profile Switching: Selecting another profile saves it immediately without changing MO2 INI
        profilePopup = (NSPopUpButton*)restarted.controls[@"DARWIN_MO2_PROFILE"];
        [restarted applyValue:@"Other" toControl:profilePopup];
        [restarted modProfileChanged:profilePopup];

        CHECK([SettingsStore::saved_values()[@"DARWIN_MO2_PROFILE"] isEqual:@"Other"]);
        NSString* readIni = [NSString stringWithContentsOfFile:[mo2 stringByAppendingPathComponent:@"ModOrganizer.ini"] encoding:NSUTF8StringEncoding error:nil];
        CHECK([readIni isEqual:updatedIni]);
        std::cout << "3. Profile switching and INI non-mutation check passed" << std::endl;

        // 4. Choosing a different MO2 directory: sets instance and resolves explicit profile
        CHECK([restarted selectModsDirectory:secondMO2]);
        CHECK([SettingsStore::saved_values()[@"DARWIN_MO2_INSTANCE"] isEqual:secondMO2]);
        CHECK([SettingsStore::saved_values()[@"DARWIN_MO2_PROFILE"] isEqual:@"Profile2"]);
        std::cout << "4. MO2 directory switch with explicit profile persistence passed" << std::endl;

        // Switch back to first MO2
        CHECK([restarted selectModsDirectory:mo2]);
        CHECK([SettingsStore::saved_values()[@"DARWIN_MO2_PROFILE"] isEqual:@"Other"]);

        // 5. Removed / Disappearing Profile: Selected profile disappears externally
        [NSFileManager.defaultManager removeItemAtPath:[mo2 stringByAppendingPathComponent:@"profiles/Other"] error:nil];
        LauncherCoordinator* missingLauncher = [LauncherCoordinator new];
        [missingLauncher build];
        [missingLauncher loadControls];

        // Launcher must keep Other selected as missing and report error; must NOT silently switch to Default!
        CHECK([[missingLauncher valueOfControl:missingLauncher.controls[@"DARWIN_MO2_PROFILE"]] isEqual:@"Other"]);
        CHECK(missingLauncher.modsError.length > 0);
        std::cout << "5. Removed profile no-silent-switch check passed" << std::endl;

        // 6. Empty Profiles Directory: MO2 directory with no profiles
        NSString* emptyMO2 = [tmp stringByAppendingPathComponent:@"MO2_Empty"];
        [NSFileManager.defaultManager createDirectoryAtPath:emptyMO2 withIntermediateDirectories:YES attributes:nil error:nil];
        [NSFileManager.defaultManager createDirectoryAtPath:[emptyMO2 stringByAppendingPathComponent:@"profiles"] withIntermediateDirectories:YES attributes:nil error:nil];
        [NSFileManager.defaultManager createDirectoryAtPath:[emptyMO2 stringByAppendingPathComponent:@"mods"] withIntermediateDirectories:YES attributes:nil error:nil];
        [NSFileManager.defaultManager createDirectoryAtPath:[emptyMO2 stringByAppendingPathComponent:@"overwrite"] withIntermediateDirectories:YES attributes:nil error:nil];
        [@"[General]\ngamePath=Z:/\n" writeToFile:[emptyMO2 stringByAppendingPathComponent:@"ModOrganizer.ini"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
        LauncherCoordinator* emptyLauncher = [LauncherCoordinator new];
        [emptyLauncher build];
        emptyLauncher.draftSettings = [@{@"DARWIN_MO2_INSTANCE": emptyMO2} mutableCopy];
        [emptyLauncher reloadModsWithProfile:@""];
        CHECK(emptyLauncher.modsError.length > 0);
        NSPopUpButton* emptyPopup = (NSPopUpButton*)emptyLauncher.controls[@"DARWIN_MO2_PROFILE"];
        CHECK([emptyPopup.selectedItem.title isEqual:@"No profiles available"]);
        std::cout << "6. Empty profiles directory handling check passed" << std::endl;

        // 7. Anomaly-Only Startup: no MO2 instance
        SettingsStore::store_settings(@{@"DARWIN_MO2_INSTANCE": @"", @"DARWIN_MO2_PROFILE": @""}, @"");
        LauncherCoordinator* anomalyLauncher = [LauncherCoordinator new];
        [anomalyLauncher build];
        [anomalyLauncher loadControls];
        CHECK([[anomalyLauncher valueOfControl:anomalyLauncher.controls[@"DARWIN_MO2_PROFILE"]] isEqual:@""]);
        NSPopUpButton* anomalyPopup = (NSPopUpButton*)anomalyLauncher.controls[@"DARWIN_MO2_PROFILE"];
        CHECK([anomalyPopup.selectedItem.title isEqual:@"Anomaly only"]);
        CHECK(anomalyLauncher.modsError.length == 0);
        CHECK([anomalyLauncher persist]);
        std::cout << "7. Anomaly-only startup check passed" << std::endl;

        // 8. Inherited override: DARWIN_MO2_PROFILE environment variable locks control
        setenv("DARWIN_MO2_PROFILE", "Default", 1);
        LauncherCoordinator* lockedLauncher = [LauncherCoordinator new];
        [lockedLauncher build];
        [lockedLauncher loadControls];
        CHECK(lockedLauncher.modsProfileLocked);
        NSPopUpButton* lockedPopup = (NSPopUpButton*)lockedLauncher.controls[@"DARWIN_MO2_PROFILE"];
        CHECK(!lockedPopup.enabled);
        CHECK([[lockedLauncher valueOfControl:lockedPopup] isEqual:@"Default"]);
        unsetenv("DARWIN_MO2_PROFILE");
        std::cout << "8. Inherited override locking check passed" << std::endl;

        // 9. A failed migration cannot claim ownership or open a follow-MO2 session.
        [iniContent writeToFile:[mo2 stringByAppendingPathComponent:@"ModOrganizer.ini"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
        SettingsStore::store_settings(@{@"DARWIN_MO2_INSTANCE": mo2}, @"");
        fail_setting_sync = true;
        LauncherCoordinator* failed = [LauncherCoordinator new];
        [failed build]; [failed loadControls];
        CHECK(!SettingsStore::saved_values()[@"DARWIN_MO2_PROFILE"]);
        CHECK(![failed.draftSettings[@"DARWIN_MO2_PROFILE"] length]);
        CHECK(failed.modsError.length && failed.modSession->document.path().empty());
        CHECK(![[failed valueOfControl:failed.controls[@"DARWIN_MO2_PROFILE"]] length]);
        [failed loadControls];
        CHECK([SettingsStore::saved_values()[@"DARWIN_MO2_PROFILE"] isEqual:@"Default"]);
        std::cout << "9. Failed migration rollback and retry passed" << std::endl;

        // Cleanup
        [NSFileManager.defaultManager removeItemAtPath:tmp error:nil];
        std::puts("All MO2 profile explicit ownership contract checks passed successfully");
    }
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix="mo2-profile-contract-") as directory:
    fixture = Path(directory) / "fixture.mm"
    fixture.write_text(test_source)
    binary = Path(directory) / "contract_runner"
    sdk = subprocess.check_output(["xcrun", "--show-sdk-path"], text=True).strip()
    compile_cmd = [
        "/usr/bin/c++", "-std=c++17", "-fobjc-arc", "-framework", "Cocoa", "-framework", "CoreServices", "-framework", "QuartzCore",
        "-I", str(root / "xrCore"), "-I", str(root / "xrCore/darwin"), "-I", str(root / "xrEngine"), "-I", str(darwin), "-I", str(launcher),
        "-I", str(root / "3rd party/libarchive"), "-I", sdk + "/usr/include/libxml2",
        str(fixture),
        str(root / "xrCore/darwin" / "mo2_import.cpp"),
        str(root / "xrCore/darwin" / "mod_overlay.cpp"),
        str(launcher / "mo2_profile_document.cpp"),
        str(launcher / "mod_install.cpp"),
        str(launcher / "mod_update.cpp"),
        str(launcher / "xr_mod_installer.mm"),
        str(launcher / "xr_launcher_scan_cache.mm"),
        str(launcher / "xr_fomod_model.mm"),
        "-larchive", "-lxml2",
        "-o", str(binary)
    ]
    subprocess.check_call(compile_cmd)
    env = os.environ.copy()
    env["DARWIN_PREFERENCE_DOMAIN"] = f"com.elseform.test.task1.{os.getpid()}"
    for key in ("MTL_HUD_ENABLED", "MTL_CAPTURE_ENABLED", "MTL_DEBUG_LAYER", "MTL_SHADER_VALIDATION",
                "DARWIN_MO2_INSTANCE", "DARWIN_MO2_PROFILE"):
        env.pop(key, None)
    try:
        result = subprocess.run([str(binary)], env=env, capture_output=True, text=True)
        print(result.stdout, end="")
        if result.returncode:
            print(result.stderr, file=sys.stderr)
        sys.exit(result.returncode)
    finally:
        # The parent also cleans up when the native runner fails or crashes.
        cleanup = subprocess.run(
            ["/usr/bin/defaults", "delete", env["DARWIN_PREFERENCE_DOMAIN"]],
            capture_output=True, text=True,
        )
        if cleanup.returncode and "not found" not in cleanup.stderr:
            raise RuntimeError(f"preference domain cleanup failed: {cleanup.stderr.strip()}")
