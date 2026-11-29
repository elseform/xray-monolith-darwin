#include "xr_launcher_services.h"
#include "../../../xrCore/DarwinEnv.h"

NSArray<NSArray<NSString*>*>* RuntimeConfiguration::tristate()
{
    return @[ @[ @"Default", @"" ], @[ @"On", @"1" ], @[ @"Off", @"0" ] ];
}

NSArray<NSDictionary*>* RuntimeConfiguration::known_settings()
{
    return @[
        @{@"key": @"DARWIN_COMPILE_SHADERS", @"default": @"1", @"title": @"Compile shaders before launch", @"switch": @YES,
          @"help": @"Checks the selected profile and graphics settings, then compiles missing or outdated shaders on the splash screen. Cached shaders are reused. You can skip compilation for one launch."},
        @{@"key": @"DXMT_DXGI_FORCESDR", @"title": @"Force SDR", @"choices": RuntimeConfiguration::tristate()},
        @{@"key": @"DXMT_NANTOZERO", @"default": @"0", @"title": @"Sample NaN as zero", @"choices": RuntimeConfiguration::tristate()},
        @{@"key": @"DXMT_TEXTURE_UPLOAD", @"default": @"shared", @"title": @"Texture uploads",
          @"choices": @[@[@"Shared", @"shared"], @[@"Private", @"private"]],
          @"help": @"Chooses storage for eligible texture uploads. Changing this saves and restarts the launcher."},
        @{@"key": @"DXMT_UNCOMPRESSED_TO_PRIVATE", @"default": @"1", @"title": @"Uncompressed textures to Private", @"switch": @YES,
          @"help": @"With Shared uploads, keeps only BC-compressed textures shared. Uncompressed textures use Private storage, which the GPU can compress losslessly. On by default. Changing this saves and restarts the launcher."},
        @{@"key": @"MTL_HUD_ENABLED", @"default": @"0", @"title": @"Metal HUD", @"switch": @YES,
          @"help": @"Shows the Metal performance overlay in game. Changing this saves and restarts the launcher."},
        @{@"key": @"MTL_CAPTURE_ENABLED", @"default": @"0", @"title": @"Metal capture", @"switch": @YES,
          @"help": @"Allows Xcode Metal frame capture in game. Changing this saves and restarts the launcher."},
        @{@"key": @"DARWIN_DEBUG", @"default": @"0", @"title": @"Darwin diagnostics", @"switch": @YES,
          @"help": @"Enables detailed file system, startup, rendering, physics and AI diagnostics, including physics lifetime checks. Adds overhead and slows loading. Errors, summaries and diagnostic commands remain available when off. Changing this saves and restarts the launcher."},
        @{@"key": @"DARWIN_RAW_MOUSE", @"default": @"1", @"title": @"Mouse input",
          @"help": @"AppKit uses desktop pointer motion. GCMouse uses raw physical mouse motion while captured, including menus, and falls back to AppKit when unavailable. Changes apply on the next game start; restart a running game. Sensitivity may differ.",
          @"choices": @[@[@"AppKit", @"0"], @[@"GCMouse", @"1"]]},
        @{@"key": @"DARWIN_FUNCTION_KEYS", @"title": @"Use media keys as F-row keys", @"switch": @YES,
          @"help": @"Temporarily changes keyboard mode only while the game window is focused. Restores desktop mode when you switch away or quit. Accessibility permission is needed to suspend macOS shortcuts (including Spotlight) while playing; accessibility shortcuts stay available. Without permission, system shortcuts may intercept F keys. Applies on the next game start. Physical Apple F-row keyboards only; Touch Bar and third-party keyboard support are unverified."},
        @{@"key": @"DARWIN_SMAP_SIZE", @"default": @"2048", @"title": @"Shadow map size",
          @"choices": @[@[@"1536", @"1536"], @[@"2048 (default)", @"2048"], @[@"2560", @"2560"], @[@"3072", @"3072"], @[@"4096", @"4096"]],
          @"help": @"Resolution of the sun shadow map. Larger is sharper and slower, and uses more GPU memory. A -smap startup flag overrides it. After a change, the next start compiles the shadow shaders again."},
        @{@"key": @"DARWIN_FLAGS", @"title": @"Startup flags"},
        @{@"key": @"DARWIN_MO2_INSTANCE", @"title": @"MO2 directory"},
        @{@"key": @"DARWIN_MO2_PROFILE", @"title": @"MO2 profile"},
    ];
}

NSArray<NSString*>* RuntimeConfiguration::metal_start_keys()
{
    // Upload mode is cached by DXMT's first device probe, before the game starts.
    return @[ @"MTL_HUD_ENABLED", @"MTL_CAPTURE_ENABLED", @"MTL_DEBUG_LAYER", @"MTL_SHADER_VALIDATION", @"DXMT_TEXTURE_UPLOAD",
             @"DXMT_UNCOMPRESSED_TO_PRIVATE" ];
}


// The value of one KEY=VALUE line of saved settings text; empty when the key is absent.
NSString* RuntimeConfiguration::env_text_value(NSString* text, NSString* key, bool* present)
{
    if (present) *present = false;
    for (NSString* raw in [text componentsSeparatedByString:@"\n"])
    {
        NSString* line = [raw stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        if ([line hasPrefix:@"#"])
            continue;
        if ([line hasPrefix:@"export "])
            line = [line substringFromIndex:7];
        NSRange eq = [line rangeOfString:@"="];
        if (eq.location == NSNotFound ||
            ![[[line substringToIndex:eq.location] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet] isEqualToString:key])
            continue;
        if (present) *present = true;
        NSString* value = [line substringFromIndex:eq.location + 1];
        value = [value stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        if ([value hasPrefix:@"\""] || [value hasPrefix:@"'"])
        {
            NSString* quote = [value substringToIndex:1];
            NSRange close = [value rangeOfString:quote options:0 range:NSMakeRange(1, value.length-1)];
            if (close.location != NSNotFound)
                return [value substringWithRange:NSMakeRange(1, close.location-1)];
        }
        NSRange comment = [value rangeOfString:@"[ \t]//" options:NSRegularExpressionSearch];
        if (comment.location != NSNotFound)
            value = [value substringToIndex:comment.location];
        return [value stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
    }
    return @"";
}


NSDictionary<NSString*, NSDictionary*>* RuntimeConfiguration::resolve_snapshot(NSDictionary* values,
    NSString* advanced, NSDictionary* inherited, bool ignorePreferences)
{
    NSMutableDictionary* environment = [NSMutableDictionary new];
    std::map<std::string, std::string> raw;
    for (NSString* key in inherited) raw[key.UTF8String] = [inherited[key] UTF8String];
    for (const auto& entry : darwin_env::migrate_values(raw)) environment[@(entry.first.c_str())] = @(entry.second.c_str());
    NSString* injected = environment[@"DARWIN_LAUNCHER_METAL_PREFERENCES"];
    for (NSString* key in [injected componentsSeparatedByString:@","])
        if ([metal_start_keys() containsObject:key]) [environment removeObjectForKey:key];
    [environment removeObjectForKey:@"DARWIN_LAUNCHER_METAL_PREFERENCES"];
    NSMutableDictionary* lines = [NSMutableDictionary new];
    NSString* migrated = @(darwin_env::migrate_text((advanced ?: @"").UTF8String).c_str());
    for (NSString* rawLine in [migrated componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet])
    {
        NSString* line = [rawLine stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        if ([line hasPrefix:@"#"]) continue;
        if ([line hasPrefix:@"export "]) line = [line substringFromIndex:7];
        NSRange eq = [line rangeOfString:@"="];
        if (eq.location == NSNotFound || eq.location == 0) continue;
        NSString* key = [[line substringToIndex:eq.location] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        if (!lines[key]) lines[key] = env_text_value(migrated, key);
    }
    NSMutableSet* managed = [NSMutableSet setWithArray:values.allKeys];
    [managed addObjectsFromArray:lines.allKeys];
    for (NSDictionary* definition in known_settings()) [managed addObject:definition[@"key"]];
    NSMutableSet* keys = [managed mutableCopy];
    [keys addObjectsFromArray:environment.allKeys];
    NSMutableDictionary* defaults = [NSMutableDictionary new];
    for (NSDictionary* definition in known_settings())
        if (definition[@"default"]) defaults[definition[@"key"]] = definition[@"default"];
    NSMutableDictionary* result = [NSMutableDictionary new];
    for (NSString* key in keys)
    {
        // Overrides outrank the launcher controls: the process environment first, then the
        // Debug page's environmental overrides, then the saved control, then the default.
        // An overridden control is locked and shows where its value comes from.
        const bool metalControl = [key isEqual:@"MTL_HUD_ENABLED"] || [key isEqual:@"MTL_CAPTURE_ENABLED"];
        const bool hasSaved = [values[key] isKindOfClass:NSString.class] && [values[key] length];
        NSString* value = environment[key];
        NSString* source = value ? @"environment" : ignorePreferences ? @"safe mode" : @"default";
        if (!value && !ignorePreferences && lines[key]) { value = lines[key]; source = @"advanced overrides"; }
        // Safe mode skips saved settings, but the Metal diagnostics stay usable.
        else if (!value && hasSaved && (!ignorePreferences || metalControl)) { value = values[key]; source = @"saved setting"; }
        if (!value && defaults[key]) value = defaults[key];
        result[key] = @{@"value": [value copy] ?: @"", @"source": source, @"present": @(value != nil),
            @"editable": @([source isEqual:@"default"] || [source isEqual:@"saved setting"] || (metalControl && [source isEqual:@"safe mode"])),
            @"managed": @([managed containsObject:key])};
    }
    return [result copy];
}
