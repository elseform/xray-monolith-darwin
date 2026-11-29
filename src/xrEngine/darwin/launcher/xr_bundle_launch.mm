#import <Cocoa/Cocoa.h>

#include "xr_bundle_launch.h"
#include "../xr_startup_coordinator.h"
#include "xr_launcher_services.h"

std::string xr_pick_fsgame(const std::string& previous);
#include "../../../xrCore/DarwinEnv.h"
#include "../../../xrCore/darwin/mo2_import.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include <unistd.h>

namespace
{
const CFStringRef preference_key = CFSTR("FsgamePath");
// Set by the Pick installation menu item: ask once more, and keep the old choice if cancelled.
const CFStringRef reselect_key = CFSTR("ReselectInstallation");
std::vector<std::string> arguments;
std::vector<char*> argument_pointers;

}

xr_startup::Result xr_bundle_launch::prepare_result(int& argc, char**& argv, const char* preference_domain, Picker picker, const char* manifest_path, bool choose)
{
    for (int i = 1; i < argc; ++i)
        if (!choose && std::strcmp(argv[i], "-fsltx") == 0)
            return {};

    @autoreleasepool
    {
        NSString* domain = [NSString stringWithUTF8String:preference_domain];
        id stored = CFBridgingRelease(CFPreferencesCopyAppValue(preference_key, (__bridge CFStringRef)domain));
        NSString* path = [stored isKindOfClass:NSString.class] ? stored : nil;
        id oldSettings = CFBridgingRelease(CFPreferencesCopyAppValue(CFSTR("RuntimeSettings"), (__bridge CFStringRef)domain));
        id oldAdvanced = CFBridgingRelease(CFPreferencesCopyAppValue(CFSTR("RuntimeAdvanced"), (__bridge CFStringRef)domain));
        id oldReselect = CFBridgingRelease(CFPreferencesCopyAppValue(reselect_key, (__bridge CFStringRef)domain));
        const auto restore = [&] {
            CFPreferencesSetAppValue(preference_key, (__bridge CFPropertyListRef)stored, (__bridge CFStringRef)domain);
            CFPreferencesSetAppValue(CFSTR("RuntimeSettings"), (__bridge CFPropertyListRef)oldSettings, (__bridge CFStringRef)domain);
            CFPreferencesSetAppValue(CFSTR("RuntimeAdvanced"), (__bridge CFPropertyListRef)oldAdvanced, (__bridge CFStringRef)domain);
            CFPreferencesSetAppValue(reselect_key, (__bridge CFPropertyListRef)oldReselect, (__bridge CFStringRef)domain);
            CFPreferencesAppSynchronize((__bridge CFStringRef)domain);
        };
        // Holding Option at launch, or the Pick installation menu item, asks again.
        const bool reselect = choose || (NSEvent.modifierFlags & NSEventModifierFlagOption) ||
            CFPreferencesGetAppBooleanValue(reselect_key, (__bridge CFStringRef)domain, nullptr);
        NSString* manifest = manifest_path ? @(manifest_path) : nil;
        NSDictionary* failures = reselect ? nil : InstallationService::preflight(path, @"", @"", manifest);
        bool ranPicker = false;
        if (reselect || failures.count)
        {
            ranPicker = true;
            const std::string selected = picker(path ? path.fileSystemRepresentation : "");
            if (selected.empty())
            {
                // Cancelling a re-selection keeps the installation that was already chosen.
                if (!reselect || !InstallationService::valid_fsgame(path))
                    return {xr_startup::Status::cancelled, "Installation selection", {}, {}, {}};
            }
            else
            {
                path = [NSString stringWithUTF8String:selected.c_str()];
                if (!InstallationService::valid_fsgame(path))
                {
                    restore();
                    return xr_startup::Result::failure("Installation selection", "The chosen fsgame.ltx is missing or unreadable.", "Choose a complete Anomaly installation.");
                }
            }
        }

        if (ranPicker)
            failures = InstallationService::preflight(path, @"", @"", manifest);
        if (failures.count)
        {
            restore();
            std::fprintf(stderr, "runtime: %s\n", InstallationService::preflight_message(failures).UTF8String);
            return xr_startup::Result::failure("Installation preflight", InstallationService::preflight_message(failures).UTF8String);
        }
        NSString* oldDirectory = NSFileManager.defaultManager.currentDirectoryPath;
        if (chdir(path.stringByDeletingLastPathComponent.fileSystemRepresentation) != 0)
        {
            restore();
            std::fprintf(stderr, "runtime: cannot enter selected game folder; restore read/search permissions or choose another installation\n");
            return xr_startup::Result::failure("Installation access", "Cannot enter the selected game folder.", "Restore read/search permissions or choose another installation.");
        }
        CFPreferencesSetAppValue(reselect_key, nullptr, (__bridge CFStringRef)domain);
        CFPreferencesSetAppValue(preference_key, (__bridge CFStringRef)path, (__bridge CFStringRef)domain);
        if (!CFPreferencesAppSynchronize((__bridge CFStringRef)domain))
        {
            restore();
            chdir(oldDirectory.fileSystemRepresentation);
            std::fprintf(stderr, "runtime: cannot save fsgame.ltx selection; check preferences-folder permissions and retry\n");
            return xr_startup::Result::failure("Saving installation", "Could not save the installation selection. The previous selection was kept.", "Check preferences-folder permissions, then retry.");
        }

        // The engine's legacy command-line reader splits on spaces. After chdir,
        // the exact selected file is reachable through its space-free basename.
        std::vector<std::string> prepared;
        for (int i = 0; i < argc; ++i)
        {
            if (choose && std::strcmp(argv[i], "-fsltx") == 0) { if (i + 1 < argc) ++i; continue; }
            prepared.emplace_back(argv[i]);
        }
        prepared.emplace_back("-fsltx");
        prepared.emplace_back("fsgame.ltx");
        arguments = std::move(prepared);
        argument_pointers.clear();
        for (std::string& argument : arguments)
            argument_pointers.push_back(argument.data());
        argument_pointers.push_back(nullptr);
        argc = static_cast<int>(arguments.size());
        argv = argument_pointers.data();
        return {};
    }
}

xr_startup::Result StartupCoordinator::prepareBundleLaunchResult(int& argc, char**& argv, bool choose)
{
    @autoreleasepool
    {
        NSBundle* bundle = NSBundle.mainBundle;
        if (![bundle.bundleURL.pathExtension isEqualToString:@"app"] || !bundle.bundleIdentifier)
            return {};
        // Finder launches have no console: let fatal errors show an alert (see xrDebugNew.cpp).
        if (!darwin_env::is_set("DARWIN_FATAL_ALERT"))
            setenv("DARWIN_FATAL_ALERT", "1", 0);
        return xr_bundle_launch::prepare_result(argc, argv, bundle.bundleIdentifier.UTF8String, xr_pick_fsgame, nullptr, choose);
    }
}

bool xr_prepare_bundle_launch(int& argc, char**& argv)
{
    return StartupCoordinator::prepareBundleLaunch(argc, argv);
}


bool xr_bundle_launch::prepare(int& argc, char**& argv, const char* domain, Picker picker, const char* manifest)
{ return prepare_result(argc, argv, domain, picker, manifest).ready(); }
bool StartupCoordinator::prepareBundleLaunch(int& argc, char**& argv)
{ return prepareBundleLaunchResult(argc, argv).ready(); }
xr_startup::Result xr_prepare_bundle_launch_result(int& argc, char**& argv, bool choose)
{ return StartupCoordinator::prepareBundleLaunchResult(argc, argv, choose); }
