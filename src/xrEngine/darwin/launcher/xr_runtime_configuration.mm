#import <Cocoa/Cocoa.h>

#include "../../../xrCore/darwin/mo2_import.h"
#include "mo2_profile_document.h"
#include "mod_update.h"
#include "../../../xrCore/darwin/mod_runtime.h"
#include "xr_app_settings.h"
#include "xr_save_metadata.h"
#include "xr_mod_installer.h"
#include "../xr_shader_cache.h"
#include "../xr_startup_progress.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fcntl.h>
#include <memory>
#include <set>

#include <cstdio>
#include "../../../xrCore/DarwinEnv.h"
#include <cstdlib>
#include <map>
#include <spawn.h>
#include <string>
#include <unistd.h>
#include <vector>

extern char** environ;

#include "xr_launcher_services.h"
static NSMutableDictionary<NSString*, NSString*>* g_sources; // key -> stage that first provided it

// The environment this process was started with, captured before the saved settings or the
// defaults were applied. LaunchServices hands the caller's environment to an application started with
// open(1), and the real environment outranks saved settings, so a relaunch that passed on the applied
// values would freeze every setting at the value its first process had.
static std::vector<std::string> g_startup_environment;
static bool g_startup_environment_captured = false;

// Apply these before AppKit can create a Metal device for the launcher.
static bool ignore_preferences = false;
static NSMutableDictionary* g_applied_environment;
static NSMutableDictionary<NSString*, NSString*>* g_launcher_baseline_env;
static NSMutableDictionary<NSString*, NSString*>* g_launcher_baseline_sources;
static NSMutableDictionary* g_launcher_baseline_applied;

NSDictionary<NSString*, NSString*>* RuntimeConfiguration::inherited_values()
{
    NSMutableDictionary* original = [NSMutableDictionary new];
    for (const std::string& entry : g_startup_environment)
    {
        const auto eq = entry.find('=');
        if (eq != std::string::npos) original[@(entry.substr(0, eq).c_str())] = @(entry.substr(eq + 1).c_str());
    }
    NSMutableDictionary* result = [NSMutableDictionary new];
    for (char** entry = environ; entry && *entry; ++entry)
    {
        NSString* text = @(*entry); NSRange eq = [text rangeOfString:@"="];
        if (eq.location != NSNotFound) result[[text substringToIndex:eq.location]] = [text substringFromIndex:eq.location + 1];
    }
    for (NSString* key in g_applied_environment)
    {
        if ([g_sources[key] isEqual:@"environment"]) continue;
        id current = result[key] ?: NSNull.null;
        if ([current isEqual:g_applied_environment[key]]) result[key] = original[key];
    }
    return result;
}

NSDictionary<NSString*, NSDictionary*>* RuntimeConfiguration::snapshot(NSDictionary* values, NSString* advanced)
{
    return resolve_snapshot(values ?: SettingsStore::saved_values(), advanced ?: SettingsStore::saved_advanced(),
        inherited_values(), ignore_preferences);
}

NSString* RuntimeConfiguration::sourceForKey(NSString* key)
{
    return snapshot()[key][@"source"];
}

void show_message(NSString* title, NSString* text)
{
    NSAlert* alert = [NSAlert new];
    alert.messageText = title;
    alert.informativeText = text;
    [alert runModal];
}

// Metal consumes these variables at process startup. Mark the ones supplied by
// the launcher so the new process can resolve their source from preferences.
NSArray<NSString*>* relaunch_metal_environment()
{
    NSMutableArray<NSString*>* environment = [NSMutableArray new];
    NSDictionary* resolved = RuntimeConfiguration::snapshot();
    NSMutableArray* preferenceKeys = [NSMutableArray new];
    for (NSString* key in RuntimeConfiguration::metal_start_keys())
    {
        NSDictionary* entry = resolved[key];
        if (![entry[@"present"] boolValue]) continue;
        [environment addObject:[NSString stringWithFormat:@"%@=%@", key, entry[@"value"]]];
        if (![entry[@"source"] isEqual:@"environment"]) [preferenceKeys addObject:key];
    }
    [environment addObject:[@"DARWIN_LAUNCHER_METAL_PREFERENCES="
        stringByAppendingString:[preferenceKeys componentsJoinedByString:@","]]];
    return environment;
}

int spawn_with_startup_environment(const char* executable, char* const arguments[])
{
    std::vector<char*> startup_environment;
    for (std::string& entry : g_startup_environment)
    {
        // A previous restart's explicit Metal values must not survive a new Default selection.
        const std::string key = entry.substr(0, entry.find('='));
        if ([RuntimeConfiguration::metal_start_keys() containsObject:@(key.c_str())] || key == "DARWIN_LAUNCHER_METAL_PREFERENCES")
            continue;
        startup_environment.push_back(entry.data());
    }
    startup_environment.push_back(nullptr);
    pid_t pid = 0;
    return posix_spawn(&pid, executable, nullptr, nullptr, arguments,
        g_startup_environment_captured ? startup_environment.data() : environ);
}

// Starts the bundle again once this process has exited, then asks the engine to quit through its
// normal shutdown (applicationShouldTerminate).
void relaunch_application()
{
    if (!InstallationService::running_as_bundle())
    {
        show_message(@"Restart required", @"Quit and start the game again to apply the change.");
        return;
    }
    std::string metal_environment;
    const auto shellQuote = [](NSString* text) {
        NSString* escaped = [text stringByReplacingOccurrencesOfString:@"'" withString:@"'\"'\"'"];
        return std::string("'") + escaped.UTF8String + "'";
    };
    for (NSString* variable in relaunch_metal_environment())
        metal_environment += " --env " + shellQuote(variable);
    std::string command = "while kill -0 " + std::to_string(getpid()) +
        " 2>/dev/null; do sleep 0.3; done; exec /usr/bin/open -n" + metal_environment + " \"$0\"";
    std::string bundle_path = NSBundle.mainBundle.bundlePath.fileSystemRepresentation;
    // Contract tests set this and assert the command. Production launches leave it unset,
    // so they still spawn open(1) and terminate.
    if (const char* record = getenv("DARWIN_RELAUNCH_RECORD"))
    {
        FILE* file = std::fopen(record, "w");
        if (file)
        {
            std::fprintf(file, "%s\n%s\n", command.c_str(), bundle_path.c_str());
            std::fclose(file);
        }
        return;
    }
    char* arguments[] = {const_cast<char*>("sh"), const_cast<char*>("-c"), command.data(),
                         bundle_path.data(), nullptr};
    if (spawn_with_startup_environment("/bin/sh", arguments) != 0)
    {
        show_message(@"Relaunch failed", @"Quit and start the game again to apply the change.");
        return;
    }
    [NSApp terminate:nil];
}

NSString* RuntimeConfiguration::effective_report()
{
    NSMutableString* text = [NSMutableString new];
    NSDictionary* resolved = snapshot();
    for (NSDictionary* setting in known_settings())
    {
        NSDictionary* entry = resolved[setting[@"key"]];
        [text appendFormat:@"%@\n    %@   [%@; %@]\n", setting[@"title"],
            [entry[@"present"] boolValue] ? entry[@"value"] : @"(default)", entry[@"source"],
            [entry[@"editable"] boolValue] ? @"editable" : @"locked"];
    }
    return text;
}
void xr_settings_note_stage(const char* stage)
{
    if (!g_sources)
        g_sources = [NSMutableDictionary new];
    if (!g_startup_environment_captured)
    {
        for (char** entry = environ; entry && *entry; ++entry)
            g_startup_environment.emplace_back(*entry);
        g_startup_environment_captured = true;

    }
    for (NSDictionary* setting in RuntimeConfiguration::known_settings())
    {
        NSString* key = setting[@"key"];
        if (!g_sources[key] && darwin_env::get(key.UTF8String))
            g_sources[key] = [NSString stringWithUTF8String:stage];
    }
}

void xr_settings_prepare_metal_preferences()
{
    @autoreleasepool
    {
        xr_settings_note_stage("environment");
        ignore_preferences = (NSEvent.modifierFlags & NSEventModifierFlagShift) != 0;
        NSDictionary* resolved = RuntimeConfiguration::snapshot();
        for (NSString* key in RuntimeConfiguration::metal_start_keys())
        {
            NSDictionary* entry = resolved[key];
            if ([entry[@"present"] boolValue])
            {
                setenv(key.UTF8String, [entry[@"value"] UTF8String], 1);
                g_sources[key] = entry[@"source"];
                if (!g_applied_environment) g_applied_environment = [NSMutableDictionary new];
                g_applied_environment[key] = entry[@"value"];
            }
        }
        g_launcher_baseline_env = [NSMutableDictionary new];
        for (char** entry = environ; entry && *entry; ++entry)
        {
            NSString* text = @(*entry);
            NSRange eq = [text rangeOfString:@"="];
            if (eq.location != NSNotFound)
                g_launcher_baseline_env[[text substringToIndex:eq.location]] = [text substringFromIndex:eq.location + 1];
        }
        g_launcher_baseline_sources = [g_sources mutableCopy];
        g_launcher_baseline_applied = [g_applied_environment mutableCopy];
    }
}

void xr_settings_restore_launcher_environment()
{
    @autoreleasepool
    {
        if (!g_launcher_baseline_env) return;
        NSMutableArray<NSString*>* toUnset = [NSMutableArray new];
        for (char** entry = environ; entry && *entry; ++entry)
        {
            NSString* text = @(*entry);
            NSRange eq = [text rangeOfString:@"="];
            if (eq.location == NSNotFound) continue;
            NSString* key = [text substringToIndex:eq.location];
            if (!g_launcher_baseline_env[key]) [toUnset addObject:key];
        }
        for (NSString* key in toUnset) unsetenv(key.UTF8String);
        for (NSString* key in g_launcher_baseline_env)
            setenv(key.UTF8String, g_launcher_baseline_env[key].UTF8String, 1);
        g_sources = [g_launcher_baseline_sources mutableCopy] ?: [NSMutableDictionary new];
        g_applied_environment = [g_launcher_baseline_applied mutableCopy] ?: [NSMutableDictionary new];
    }
}

std::string xr_saved_settings_text()
{
    @autoreleasepool
    {
        if (ignore_preferences) return {};
        NSMutableString* text = [NSMutableString new];
        NSDictionary<NSString*, NSString*>* values = SettingsStore::saved_values();
        for (NSDictionary* setting in RuntimeConfiguration::known_settings())
        {
            NSString* value = values[setting[@"key"]];
            if ([value isKindOfClass:NSString.class] && value.length)
                [text appendFormat:@"%@=%@\n", setting[@"key"], value];
        }
        [text appendString:SettingsStore::saved_advanced()];
        return text.UTF8String ? text.UTF8String : "";
    }
}


void xr_settings_apply_snapshot()
{
    @autoreleasepool
    {
        NSDictionary* resolved = RuntimeConfiguration::snapshot();
        for (NSString* key in resolved)
        {
            NSDictionary* entry = resolved[key];
            if (![entry[@"managed"] boolValue]) continue;
            g_sources[key] = entry[@"source"];
            // Launch actions are explicit requests from the current launcher session.
            if (([key isEqual:@"DARWIN_LOAD_SAVE"] || [key isEqual:@"DARWIN_START_TEST_MAP"]) && getenv(key.UTF8String)) continue;
            if ([entry[@"present"] boolValue]) setenv(key.UTF8String, [entry[@"value"] UTF8String], 1);
            else unsetenv(key.UTF8String);
            if (!g_applied_environment) g_applied_environment = [NSMutableDictionary new];
            g_applied_environment[key] = [entry[@"present"] boolValue] ? entry[@"value"] : NSNull.null;
        }
    }
}
