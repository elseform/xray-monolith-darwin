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
// The application's stable preference domain; the same value as the bundle identifier, so loose
// executables read and write the same settings as the bundle. DARWIN_PREFERENCE_DOMAIN selects a
// disposable domain for contract tests. Production launches leave it unset.
static CFStringRef make_preference_domain()
{
    const char* override = getenv("DARWIN_PREFERENCE_DOMAIN");
    if (override && override[0])
        return CFStringCreateWithCString(kCFAllocatorDefault, override, kCFStringEncodingUTF8);
    return CFSTR("com.elseform.AnomalyDXMT");
}
CFStringRef const kDomain = make_preference_domain();
static NSString* const kSettingsKey = @"RuntimeSettings";
static NSString* const kAdvancedKey = @"RuntimeAdvanced";
NSString* const kReselectKey = @"ReselectInstallation";

id SettingsStore::copy_preference(NSString* key)
{
    return CFBridgingRelease(CFPreferencesCopyAppValue((__bridge CFStringRef)key, kDomain));
}

void SettingsStore::set_preference(NSString* key, id value)
{
    CFPreferencesSetAppValue((__bridge CFStringRef)key, (__bridge CFPropertyListRef)value, kDomain);
}

// Saved values and advanced text are migrated in memory on every read, so a dictionary or text saved by
// an older build under ANOMALY_* names is seen, shown and written back under the DARWIN_* names only.
NSDictionary<NSString*, NSString*>* SettingsStore::saved_values()
{
    id stored = SettingsStore::copy_preference(kSettingsKey);
    if (![stored isKindOfClass:NSDictionary.class])
        return @{};
    std::map<std::string, std::string> values;
    for (id key in (NSDictionary*)stored)
    {
        id value = ((NSDictionary*)stored)[key];
        if ([key isKindOfClass:NSString.class] && [value isKindOfClass:NSString.class])
            values[[key UTF8String]] = [value UTF8String];
    }
    NSMutableDictionary<NSString*, NSString*>* migrated = [NSMutableDictionary new];
    for (const auto& entry : darwin_env::migrate_values(values))
        migrated[@(entry.first.c_str())] = @(entry.second.c_str());
    return migrated;
}

NSString* SettingsStore::saved_advanced()
{
    id stored = SettingsStore::copy_preference(kAdvancedKey);
    if (![stored isKindOfClass:NSString.class])
        return @"";
    return @(darwin_env::migrate_text([stored UTF8String]).c_str());
}

// Shared by the Settings window and the in-game Darwin menu. Returns an error text, or an empty
// string when the values were stored.
NSString* SettingsStore::store_settings(NSDictionary<NSString*, NSString*>* values, NSString* advanced_text)
{
    NSString* advanced = [advanced_text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    for (NSString* line in [advanced componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet])
    {
        NSString* trimmed = [line stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        if (trimmed.length && ![trimmed hasPrefix:@"#"] && [trimmed rangeOfString:@"="].location == NSNotFound)
            return [NSString stringWithFormat:@"This line is not KEY=VALUE:\n%@", trimmed];
    }
    id previousValues = copy_preference(kSettingsKey);
    id previousAdvanced = copy_preference(kAdvancedKey);
    SettingsStore::set_preference(kSettingsKey, values.count ? values : nil);
    SettingsStore::set_preference(kAdvancedKey, advanced.length ? advanced : nil);
    if (!CFPreferencesAppSynchronize(kDomain))
    {
        // A failed synchronization still changes the process's preference cache.
        // Restore it before callers refresh controls or retry a migration.
        set_preference(kSettingsKey, previousValues);
        set_preference(kAdvancedKey, previousAdvanced);
        CFPreferencesAppSynchronize(kDomain);
        return @"The settings could not be saved.";
    }
    return @"";
}
