// Real SettingsStore, snapshot resolution and relaunch command, on a disposable
// preference domain. Does not start the game or write the production domain.
#import <Cocoa/Cocoa.h>
#include "../xrEngine/darwin/launcher/xr_app_settings.h"
#include "../xrEngine/darwin/launcher/xr_launcher_services.h"
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <spawn.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern char** environ;
namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(condition) do { if (!(condition)) { std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #condition); ++failures; } } while (0)

static void clear_domain()
{
    for (NSString* key in @[@"RuntimeSettings", @"RuntimeAdvanced"])
        SettingsStore::set_preference(key, nil);
    CHECK(CFPreferencesAppSynchronize(kDomain));
}

static int run_child(const std::string& program, const std::vector<std::string>& args)
{
    std::vector<char*> argv;
    argv.push_back(const_cast<char*>(program.c_str()));
    for (const std::string& arg : args)
        argv.push_back(const_cast<char*>(arg.c_str()));
    argv.push_back(nullptr);
    pid_t pid = 0;
    if (posix_spawn(&pid, program.c_str(), nullptr, nullptr, argv.data(), environ) != 0)
        return 1;
    int status = 1;
    if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status))
        return 1;
    return WEXITSTATUS(status);
}

static bool domain_ok()
{
    const char* domain = getenv("DARWIN_PREFERENCE_DOMAIN");
    if (!domain || !domain[0] || std::strcmp(domain, "com.elseform.AnomalyDXMT") == 0)
    {
        std::fputs("refusing the production preference domain\n", stderr);
        return false;
    }
    return [(__bridge NSString*)kDomain isEqual:@(domain)];
}

int main(int argc, char** argv)
{
    @autoreleasepool
    {
        if (!domain_ok())
            return 1;
        for (NSString* key in RuntimeConfiguration::metal_start_keys())
            unsetenv(key.UTF8String);
        unsetenv("DARWIN_LAUNCHER_METAL_PREFERENCES");
        const std::string mode = argc > 1 ? argv[1] : "parent";
        auto uploadDefault = RuntimeConfiguration::resolve_snapshot(@{}, @"", @{})[@"DXMT_TEXTURE_UPLOAD"];
        CHECK([uploadDefault[@"value"] isEqual:@"shared"]);
        CHECK([uploadDefault[@"editable"] boolValue]);
        auto uploadSaved = RuntimeConfiguration::resolve_snapshot(@{@"DXMT_TEXTURE_UPLOAD": @"private"}, @"", @{})[@"DXMT_TEXTURE_UPLOAD"];
        CHECK([uploadSaved[@"value"] isEqual:@"private"]);
        CHECK([uploadSaved[@"source"] isEqual:@"saved setting"]);
        auto uploadInherited = RuntimeConfiguration::resolve_snapshot(@{@"DXMT_TEXTURE_UPLOAD": @"shared"}, @"", @{@"DXMT_TEXTURE_UPLOAD": @"private"})[@"DXMT_TEXTURE_UPLOAD"];
        CHECK([uploadInherited[@"value"] isEqual:@"private"]);
        CHECK(![uploadInherited[@"editable"] boolValue]);
        if (mode == "write")
        {
            clear_domain();
            CHECK([SettingsStore::store_settings(@{@"MTL_HUD_ENABLED": @"1"}, @"") isEqual:@""]);
            NSString* rejected = SettingsStore::store_settings(@{@"MTL_HUD_ENABLED": @"0"}, @"NOT_A_PAIR");
            CHECK(rejected.length > 0);
            CHECK([SettingsStore::saved_values()[@"MTL_HUD_ENABLED"] isEqual:@"1"]);
            SettingsStore::set_preference(@"RuntimeSettings", @{@"ANOMALY_FLAGS": @"-dbg", @"MTL_HUD_ENABLED": @"1", @"DXMT_TEXTURE_UPLOAD": @"private"});
            CHECK(CFPreferencesAppSynchronize(kDomain));
            CHECK([SettingsStore::saved_values()[@"DARWIN_FLAGS"] isEqual:@"-dbg"]);
            CHECK(!SettingsStore::saved_values()[@"ANOMALY_FLAGS"]);
            return failures ? 1 : 0;
        }
        if (mode == "read")
        {
            NSDictionary* values = SettingsStore::saved_values();
            CHECK([values[@"MTL_HUD_ENABLED"] isEqual:@"1"]);
            CHECK([values[@"DARWIN_FLAGS"] isEqual:@"-dbg"]);
            auto saved = RuntimeConfiguration::resolve_snapshot(values, SettingsStore::saved_advanced(), @{});
            CHECK([saved[@"DXMT_TEXTURE_UPLOAD"][@"value"] isEqual:@"private"]);
            CHECK([saved[@"MTL_HUD_ENABLED"][@"source"] isEqual:@"saved setting"]);
            CHECK([saved[@"MTL_HUD_ENABLED"][@"value"] isEqual:@"1"]);
            CHECK([saved[@"MTL_HUD_ENABLED"][@"editable"] boolValue]);
            auto inherited = RuntimeConfiguration::resolve_snapshot(values, @"", @{@"MTL_HUD_ENABLED": @"0"});
            CHECK([inherited[@"MTL_HUD_ENABLED"][@"source"] isEqual:@"environment"]);
            CHECK([inherited[@"MTL_HUD_ENABLED"][@"value"] isEqual:@"0"]);
            CHECK(![inherited[@"MTL_HUD_ENABLED"][@"editable"] boolValue]);
            auto overridden = RuntimeConfiguration::resolve_snapshot(values, @"MTL_HUD_ENABLED=0\nDXMT_TEXTURE_UPLOAD=shared", @{});
            CHECK([overridden[@"MTL_HUD_ENABLED"][@"source"] isEqual:@"advanced overrides"]);
            CHECK([overridden[@"MTL_HUD_ENABLED"][@"value"] isEqual:@"0"]);
            CHECK(![overridden[@"MTL_HUD_ENABLED"][@"editable"] boolValue]);
            CHECK([overridden[@"DXMT_TEXTURE_UPLOAD"][@"value"] isEqual:@"shared"]);
            return failures ? 1 : 0;
        }
        if (mode == "relaunch")
        {
            if (argc < 3)
                return 1;
            setenv("MTL_HUD_ENABLED", "0", 1);
            xr_settings_prepare_metal_preferences();
            CHECK(getenv("DXMT_TEXTURE_UPLOAD") && std::strcmp(getenv("DXMT_TEXTURE_UPLOAD"), "private") == 0);
            auto changed = [SettingsStore::saved_values() mutableCopy];
            changed[@"MTL_CAPTURE_ENABLED"] = @"0";
            CHECK([SettingsStore::store_settings(changed, @"") isEqual:@""]);
            // The cache helper sends these same variables through open(1).
            // Simulate the restarted process's settings resolution without touching caches.
            NSMutableDictionary* inherited = [NSMutableDictionary new];
            for (NSString* variable in relaunch_metal_environment())
            {
                NSRange equal = [variable rangeOfString:@"="];
                inherited[[variable substringToIndex:equal.location]] = [variable substringFromIndex:equal.location + 1];
            }
            auto restarted = RuntimeConfiguration::resolve_snapshot(changed, @"", inherited);
            CHECK([restarted[@"MTL_HUD_ENABLED"][@"source"] isEqual:@"environment"]);
            CHECK(![restarted[@"MTL_HUD_ENABLED"][@"editable"] boolValue]);
            CHECK([restarted[@"MTL_CAPTURE_ENABLED"][@"source"] isEqual:@"saved setting"]);
            CHECK([restarted[@"MTL_CAPTURE_ENABLED"][@"value"] isEqual:@"0"]);
            CHECK([restarted[@"MTL_CAPTURE_ENABLED"][@"editable"] boolValue]);
            CHECK([restarted[@"DXMT_UNCOMPRESSED_TO_PRIVATE"][@"source"] isEqual:@"default"]);
            CHECK([restarted[@"DXMT_UNCOMPRESSED_TO_PRIVATE"][@"editable"] boolValue]);

            NSString* debug = @"MTL_CAPTURE_ENABLED=1";
            CHECK(!SettingsStore::store_settings(changed, debug).length);
            CHECK([relaunch_metal_environment() containsObject:@"MTL_CAPTURE_ENABLED=1"]);
            restarted = RuntimeConfiguration::resolve_snapshot(changed, debug, inherited);
            CHECK([restarted[@"MTL_CAPTURE_ENABLED"][@"source"] isEqual:@"advanced overrides"]);
            CHECK(![restarted[@"MTL_CAPTURE_ENABLED"][@"editable"] boolValue]);
            CHECK(!SettingsStore::store_settings(changed, @"").length);
            setenv("DARWIN_RELAUNCH_RECORD", argv[2], 1);
            [NSApplication sharedApplication];
            if (!InstallationService::running_as_bundle())
            {
                std::fprintf(stderr, "not a bundle: %s\n", NSBundle.mainBundle.bundlePath.UTF8String);
                return 1;
            }
            xr_settings_note_stage("environment");
            relaunch_application();
            NSString* recorded = [NSString stringWithContentsOfFile:@(argv[2]) encoding:NSUTF8StringEncoding error:nil];
            CHECK([recorded containsString:@"exec /usr/bin/open -n"]);
            CHECK([recorded containsString:@"MTL_HUD_ENABLED=0"]);
            CHECK([recorded containsString:NSBundle.mainBundle.bundlePath]);
            CHECK(![recorded containsString:@"posix_spawn"]);
            return failures ? 1 : 0;
        }

        const std::string self = fs::absolute(argv[0]).string();
        clear_domain();
        CHECK(run_child(self, {"write"}) == 0);
        CHECK(run_child(self, {"read"}) == 0);
        const fs::path root = fs::temp_directory_path() / ("settings-persistence-" + std::to_string(getpid()));
        const fs::path macOS = root / "SettingsPersistence.app" / "Contents" / "MacOS";
        fs::create_directories(macOS);
        const fs::path bundled = macOS / "SettingsPersistence";
        fs::copy_file(self, bundled, fs::copy_options::overwrite_existing);
        fs::permissions(bundled, fs::perms::owner_all);
        std::ofstream(root / "SettingsPersistence.app" / "Contents" / "Info.plist") <<
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
            "<plist version=\"1.0\"><dict>"
            "<key>CFBundleExecutable</key><string>SettingsPersistence</string>"
            "<key>CFBundleIdentifier</key><string>test.launcher.settings-persistence</string>"
            "<key>CFBundlePackageType</key><string>APPL</string>"
            "</dict></plist>\n";
        const fs::path record = root / "relaunch.txt";
        CHECK(run_child(bundled.string(), {"relaunch", record.string()}) == 0);
        std::ifstream in(record);
        const std::string text((std::istreambuf_iterator<char>(in)), {});
        CHECK(text.find("exec /usr/bin/open -n") != std::string::npos);
        // The inherited HUD value overrides the saved one; the saved capture choice applies.
        CHECK(text.find("MTL_HUD_ENABLED=0") != std::string::npos);
        CHECK(text.find("MTL_CAPTURE_ENABLED=0") != std::string::npos);
        CHECK(text.find("DARWIN_LAUNCHER_METAL_PREFERENCES=MTL_CAPTURE_ENABLED,") != std::string::npos);
        CHECK(text.find("SettingsPersistence.app") != std::string::npos);
        clear_domain();
        fs::remove_all(root);
        if (!failures)
            std::puts("settings persistence, resolution and relaunch passed");
        return failures ? 1 : 0;
    }
}
