#pragma once
#import <Cocoa/Cocoa.h>
#include <string>

extern CFStringRef const kDomain;
extern NSString* const kReselectKey;

class SettingsStore
{
public:
    static id copy_preference(NSString* key);
    static void set_preference(NSString* key, id value);
    static NSDictionary<NSString*, NSString*>* saved_values();
    static NSString* saved_advanced();
    static NSString* store_settings(NSDictionary<NSString*, NSString*>* values, NSString* advanced_text);
};

class RuntimeConfiguration
{
public:
    static NSArray<NSArray<NSString*>*>* tristate();
    static NSArray<NSDictionary*>* known_settings();
    static NSArray<NSString*>* metal_start_keys();
    static NSString* env_text_value(NSString* text, NSString* key, bool* present = nullptr);
    static NSString* effective_report();
    static NSString* sourceForKey(NSString* key);
    // Each immutable entry has value, source, present, editable and managed fields.
    static NSDictionary<NSString*, NSDictionary*>* resolve_snapshot(NSDictionary* values,
        NSString* advanced, NSDictionary* inherited, bool ignorePreferences = false);
    static NSDictionary<NSString*, NSDictionary*>* snapshot(NSDictionary* values = nil, NSString* advanced = nil);
    static NSDictionary<NSString*, NSString*>* inherited_values();
};

class InstallationService
{
public:
    // Empty dictionary means success; each failure contains a concrete repair action.
    static NSDictionary<NSString*, NSString*>* preflight(NSString* fsgame, NSString* mo2,
        NSString* profile, NSString* manifestPath = nil, bool requireMods = true,
        bool allowLibraryInitialization = false);
    static NSString* preflight_message(NSDictionary<NSString*, NSString*>* failures);
    static NSString* build_manifest_path();
    static bool valid_fsgame(NSString* path);
    static bool has_directory(NSString* folder, NSString* name);
    static bool valid_installation(NSString* fsgame);
    static NSString* working_directory();
    static NSString* runner_appdata_path(NSString* name);
    static bool running_as_bundle();
    // Creates only the selected root directory; never adopts or overwrites an
    // existing path. Returns an empty string on success.
    static NSString* create_mod_library_directory(NSString* path);
};

// Shared save-style chooser for creating a native mod library.
NSSavePanel* xr_new_mod_library_panel();

class SaveCatalog
{
public:
    static NSString* load_issue(NSString* path, NSString* name);
    static NSDictionary* save_metadata(NSString* path);
    static NSImage* save_thumbnail(NSString* path);
    static NSArray<NSDictionary*>* list_saves();
    // Stores a readable parse. Unreadable files are left uncached.
    static bool remember_save(NSString* path, NSNumber* bytes, NSNumber* mtime, NSDictionary* metadata, NSString* issue);
};

void show_message(NSString* title, NSString* text);
NSArray<NSString*>* relaunch_metal_environment();
int spawn_with_startup_environment(const char* executable, char* const arguments[]);
void relaunch_application();
