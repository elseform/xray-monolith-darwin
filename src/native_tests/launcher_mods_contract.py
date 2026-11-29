#!/usr/bin/env python3
"""Manual pass for the launcher pages built together.

Disposable state, no game process. It rebuilds the launcher from source.
Profile ownership and the polish contract cover the narrower cases.
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
darwin = root / 'xrEngine/darwin'
launcher = darwin / "launcher"
source = (launcher / 'xr_runtime_configuration.mm').read_text()
save_source = (launcher / 'xr_save_catalog.mm').read_text()
# Keep real engine-data verification; replace only consent/progress UI in this control fixture.
engine_data_source = (launcher / 'xr_engine_data.mm').read_text().split('\nNSDictionary* xr_installation_work(', 1)[0]
engine_data_source += r'''
NSDictionary* xr_installation_work(NSString*, NSDictionary* (^work)(void (^report)(NSString*))) {
    return work(^(NSString*) {});
}
bool EngineDataService::prepare(NSString* fsgame, NSString* manifestPath) {
    NSDictionary* failures=InstallationService::preflight(fsgame,@"",@"",manifestPath,false);
    if(failures.count)show_message(@"Installation needs repair",InstallationService::preflight_message(failures));
    return !failures.count;
}
'''
runtime_source = (darwin / 'main_darwin.cpp').read_text()
runtime = runtime_source[runtime_source.index('std::vector<std::string> split_flags('):runtime_source.index('} // namespace')]
settings = ''
early = source[source.index('void xr_settings_prepare_metal_preferences()'):source.index('\nstd::string xr_saved_settings_text()')]
metal_keys = ''
line_parser = ''
apply_snapshot = source[source.index('void xr_settings_apply_snapshot()'):]
save_listing = save_source[save_source.index('namespace {'):]
controller = (launcher / 'xr_launcher_coordinator.mm').read_text()
controller += ''.join(path.read_text() for path in sorted(launcher.glob('xr_*_page_controller.mm')))
# Bare launcher words become flags only for names the engine reads: every ECoreParams
# entry and every direct Core.Params check must be in main_darwin's known list.
import re
known_block = runtime_source[runtime_source.index('static const std::set<std::string> known = {'):]
known = set(re.findall(r'"([^"]*)"', known_block[:known_block.index('};')]))
params = (root / 'xrCore/xrParams.h').read_text()
params = params[params.index('{') + 1:params.index('};')]
spelled = {'_60hz': '60hz', 'dxgi_old': 'dxgi-old', 'dxgi_dbg': 'dxgi-dbg'}
engine = {spelled.get(name, name) for name in re.findall(r'^\s*([A-Za-z0-9_]+),', params, re.M)}
for path in root.rglob('*'):
    if path.suffix in ('.cpp', '.h', '.mm') and not {'native_tests', 'editors'} & set(path.parts):
        engine |= set(re.findall(r'strstr\(\s*Core\.Params\s*,\s*"-([A-Za-z0-9_$-]+)', path.read_text(errors='ignore')))
missing = sorted(engine - known)
if missing:
    sys.exit('launch flags missing from main_darwin known list: ' + ' '.join(missing))
prelude = r'''
#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>
#include "mo2_import.h"
#include "installation_fixture.h"
#include "xr_launcher_internal.h"
#include "mo2_profile_document.h"
#include "mod_update.h"
#include "xr_mod_installer.h"
#include "xr_shader_cache.h"
#include "xr_shader_compiler.h"
#include "xr_save_metadata.h"
#include "xr_smap_size.h"
#include <memory>
#include <set>
#include <algorithm>
#include "DarwinEnv.h"
#include "DarwinEnvMutation.h"
#include <string>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <cmath>
#include <cstring>
#include <unistd.h>
#include <fcntl.h>
#include <sys/file.h>
#include <filesystem>
static NSMutableDictionary* g_sources;
static bool ignore_preferences = false;
static NSMutableDictionary* g_applied_environment;
static NSMutableDictionary<NSString*, NSString*>* g_launcher_baseline_env;
static NSMutableDictionary<NSString*, NSString*>* g_launcher_baseline_sources;
static NSMutableDictionary* g_launcher_baseline_applied;
static std::vector<std::string> g_startup_environment;
CFStringRef const kDomain = CFSTR("test.launcher.fixture");
void xr_install_app_menu_items() {}
NSString* RuntimeConfiguration::effective_report() { return @"Fixture effective settings"; }
NSString* const kReselectKey = @"ReselectInstallation";
static bool debug_after_restart;
static bool test_developer_mode;
static int test_restarts;
static NSMutableDictionary* view_preferences;
static NSArray* stored_preference_keys(){return @[@"ShowDebugPage",@"LauncherPlayAdvancedAfterRestart",@"ModlistView",@"ModToolbarLabels",@"ModConflictIgnore",@"WineMO2Application",@"FsgamePath",@"ReselectInstallation",@"DeveloperMode"];}
id SettingsStore::copy_preference(NSString* key) {
    if ([key isEqual:@"DeveloperMode"]) return @(test_developer_mode);
    if ([stored_preference_keys() containsObject:key]) return view_preferences[key];
    return debug_after_restart ? @YES : nil;
}
void SettingsStore::set_preference(NSString* key, id value) {
    if ([key isEqual:@"DeveloperMode"]) { test_developer_mode=[value boolValue]; return; }
    if ([stored_preference_keys() containsObject:key]) {
        if (!view_preferences) view_preferences=[NSMutableDictionary new];
        view_preferences[key]=value;
    } else debug_after_restart=[value boolValue];
}
static NSDictionary* test_values;
static NSDictionary* persisted;
static NSString* test_advanced = @"";
static NSString* test_root;
static NSString* last_error;
NSDictionary<NSString*, NSString*>* SettingsStore::saved_values() { return test_values ?: @{}; }
NSString* SettingsStore::saved_advanced() { return test_advanced; }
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

NSDictionary<NSString*, NSDictionary*>* RuntimeConfiguration::snapshot(NSDictionary* values,NSString* advanced) {
    return resolve_snapshot(values ?: SettingsStore::saved_values(),advanced ?: SettingsStore::saved_advanced(),inherited_values(),ignore_preferences);
}
NSString* RuntimeConfiguration::sourceForKey(NSString* key) { return snapshot()[key][@"source"]; }

void xr_settings_note_stage(const char*) {}
std::string xr_saved_settings_text() {
    NSMutableString* text=[NSMutableString new];
    for (NSString* key in test_values) [text appendFormat:@"%@=%@\n",key,test_values[key]];
    [text appendString:test_advanced];
    return text.UTF8String;
}
void show_message(NSString*, NSString* error) { last_error=error; }
NSArray<NSDictionary*>* xr_shader_cache_locations(NSString*, NSString**) { return @[]; }
bool xr_shader_cache_restart(NSArray*, NSString**) { return false; }
namespace xr_shader_compiler {
CompileResult compile_all_shaders(const std::string&, const std::string&, const std::string&, const std::string&, const std::string&, ProgressCallback) { return {}; }
ExportResult export_resolved_shaders(const std::string&, const std::string&, const std::string&, const std::string&, ExportProgressCallback) { return {}; }
void prepare_metal_pipelines(const std::string&, const std::string&, const std::string&, const std::string&) {}
}
void relaunch_application() { ++test_restarts; }
static int test_launches;
void xr_stop_launcher(bool play) { if(play) ++test_launches; }
void xr_startup_trace(const char*) {}
bool xr_run_launcher_window(NSWindow*) { return false; }
void xr_show_startup_progress(NSWindow*) { std::abort(); }
static int store_failures;
NSString* SettingsStore::store_settings(NSDictionary<NSString*, NSString*>* values, NSString* advanced) { if(store_failures>0) { --store_failures; return @"Fixture preference failure"; } persisted=[values copy]; test_values=persisted; test_advanced=[advanced copy]; return @""; }
'''
runtime_prelude = r'''
static std::string env_value(const char* key) { const char* value=getenv(key);return value?value:""; }
static void load_saved_settings_text(const std::string&) {}
static void translate_dxmt_options() {}
static void disable_swapchain_scaler() {}
static void default_render_debug_environment() {}
static void default_capture_environment() {}
'''
main = r'''
static int failures;
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"%d: %s\n",__LINE__,#x); ++failures; } } while(0)
static void write(NSString* file, NSString* text) {
    [NSFileManager.defaultManager createDirectoryAtPath:file.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil];
    if ([file.lastPathComponent isEqual:@"ModOrganizer.ini"] && ![text containsString:@"gamePath="])
        text = [text stringByAppendingFormat:@"\ngamePath=Z:%@\n", test_root];
    CHECK([text writeToFile:file atomically:YES encoding:NSUTF8StringEncoding error:nil]);
}
@interface XRFixtureDrag : NSObject
@property(strong) NSPasteboard* draggingPasteboard;
@property(weak) id draggingSource;
@end
@implementation XRFixtureDrag
@end
int main(int argc, char** argv) { @autoreleasepool {
    test_root = NSFileManager.defaultManager.currentDirectoryPath;
    installation_fixture(argv[1]);
    installation_manifest_fixture(std::filesystem::path(argv[1]) / "BUILD-MANIFEST.json");
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
    NSApp.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    g_sources=[NSMutableDictionary new];
    // An inherited environment value overrides a saved Metal diagnostic. An obsolete
    // installation file must not replace the saved capture setting.
    NSString* earlyFile=InstallationService::runner_appdata_path(@"runtime.env");
    write(earlyFile,@"MTL_CAPTURE_ENABLED=0\n");
    test_values=@{@"MTL_HUD_ENABLED":@"1", @"MTL_CAPTURE_ENABLED":@"1"};
    test_advanced=@"MTL_DEBUG_LAYER=1\nMTL_SHADER_VALIDATION=0\n";
    setenv("MTL_HUD_ENABLED","0",1);
    xr_settings_prepare_metal_preferences();
    CHECK(strcmp(getenv("MTL_HUD_ENABLED"),"0")==0);
    CHECK(strcmp(getenv("MTL_CAPTURE_ENABLED"),"1")==0);
    CHECK(strcmp(getenv("MTL_DEBUG_LAYER"),"1")==0);
    CHECK(strcmp(getenv("MTL_SHADER_VALIDATION"),"0")==0);
    for (NSString* key in RuntimeConfiguration::metal_start_keys()) unsetenv(key.UTF8String);
    [NSFileManager.defaultManager removeItemAtPath:earlyFile error:nil];
    [g_sources removeAllObjects]; test_values=@{}; test_advanced=@"";
    write([test_root stringByAppendingPathComponent:@"appdata/savedgames/shared.scop"],@"save");
    write([test_root stringByAppendingPathComponent:@"appdata_darwin/savedgames/old.scop"],@"legacy");
    setenv("DARWIN_APPDATA_RUNNER_PATHS","*",1);
    test_advanced=@"DARWIN_APPDATA_RUNNER_PATHS=savedgames";
    NSArray* saves=SaveCatalog::list_saves();
    CHECK(saves.count==1 && [saves[0][@"name"] isEqual:@"shared"]);
    CHECK([SaveCatalog::save_metadata(InstallationService::runner_appdata_path(@"savedgames/shared.scop"))[@"character"] isEqual:@""]);
    // Minimal solid-red DXT1, followed by truncation and invalid-size cases.
    NSMutableData* dds=[NSMutableData dataWithLength:136];
    uint32_t* header=(uint32_t*)dds.mutableBytes;
    header[0]=0x20534444;header[1]=124;header[3]=4;header[4]=4;header[19]=32;header[21]=0x31545844;
    ((uint8_t*)dds.mutableBytes)[129]=0xf8;
    NSString* thumbnail=InstallationService::runner_appdata_path(@"savedgames/shared.dds");[dds writeToFile:thumbnail atomically:YES];
    NSImage* red=SaveCatalog::save_thumbnail(thumbnail);CHECK(red && red.size.width==4);
    NSBitmapImageRep* pixels=(NSBitmapImageRep*)red.representations.firstObject;
    CHECK(pixels.bitmapData[0]==255 && pixels.bitmapData[1]==0 && pixels.bitmapData[2]==0);
    [dds setLength:130];[dds writeToFile:thumbnail atomically:YES];CHECK(!SaveCatalog::save_thumbnail(thumbnail));
    unsetenv("DARWIN_APPDATA_RUNNER_PATHS"); test_advanced=@"";
    if (const char* realSave = getenv("XR_FIXTURE_SAVE")) {
        NSDictionary* metadata=SaveCatalog::save_metadata(@(realSave));
        CHECK([metadata[@"character"] length] && ![metadata[@"character"] isEqual:@"Unavailable"]);
        CHECK([metadata[@"location"] length] && ![metadata[@"location"] isEqual:@"Unavailable"]);
    }
    {
        using Bytes=std::vector<uint8_t>;
        auto u16=[](Bytes& b,uint16_t v){b.push_back(v&255);b.push_back(v>>8);};
        auto u32=[](Bytes& b,uint32_t v){for(int i=0;i<4;++i)b.push_back((v>>(8*i))&255);};
        auto zero=[](Bytes& b,size_t n){b.resize(b.size()+n);};
        auto text=[](Bytes& b,const char* v){b.insert(b.end(),v,v+strlen(v)+1);};
        auto chunk=[&](Bytes& b,uint32_t id,const Bytes& data){u32(b,id);u32(b,data.size());b.insert(b.end(),data.begin(),data.end());};
        Bytes spawnHeader; text(spawnHeader,"all");zero(spawnHeader,16);zero(spawnHeader,1);text(spawnHeader,"l01_escape");
        Bytes spawn;chunk(spawn,0,spawnHeader);
        Bytes state;zero(state,18);text(state,"");zero(state,8);text(state,"actors/test");zero(state,8);
        u32(state,0);u32(state,0);zero(state,14);text(state,"actor");zero(state,4);text(state,"actor_stalker");zero(state,12);text(state,"Example character");
        Bytes packet;u16(packet,1);text(packet,"actor");text(packet,"");zero(packet,28);u16(packet,0);zero(packet,4);u16(packet,32);u16(packet,128);
        zero(packet,4);u16(packet,0);u16(packet,0);u16(packet,state.size()+2);packet.insert(packet.end(),state.begin(),state.end());
        Bytes objects;u32(objects,1);u16(objects,packet.size());objects.insert(objects.end(),packet.begin(),packet.end());
        Bytes payload;chunk(payload,1,spawn);chunk(payload,2,objects);
        Bytes compressed(payload.size()+payload.size()/16+128);lzo_uint length=compressed.size();
        std::vector<lzo_align_t> work((LZO1X_1_MEM_COMPRESS+sizeof(lzo_align_t)-1)/sizeof(lzo_align_t));
        CHECK(lzo1x_1_compress(payload.data(),payload.size(),compressed.data(),&length,work.data())==LZO_E_OK);
        Bytes save;u32(save,0xffffffff);u32(save,6);u32(save,payload.size());save.insert(save.end(),compressed.begin(),compressed.begin()+length);
        auto result=xr_save::parse(save.data(),save.size());CHECK(result.character=="Example character" && result.location=="l01_escape");
        for(size_t length=0;length<save.size();++length) CHECK(xr_save::parse(save.data(),length).character.empty());
        auto invalid=save;invalid[11]=255;CHECK(xr_save::parse(invalid.data(),invalid.size()).character.empty());
        invalid=save;invalid[4]=7;CHECK(xr_save::parse(invalid.data(),invalid.size()).character.empty());
        NSString* path=InstallationService::runner_appdata_path(@"savedgames/Example save.scop");
        [[NSData dataWithBytes:save.data() length:save.size()] writeToFile:path atomically:YES];
        CHECK([SaveCatalog::save_metadata(path)[@"character"] isEqual:@"Example character"]);
        NSData* valid=[NSData dataWithBytes:save.data() length:save.size()];
        for(NSString* name in @[@"Тест Сохранение", @"Тест 日本語 🌄", @"After ) client(fake)", @"Café", @"Café", @"Space in name", @"bad\\name", @" leading", @"trailing ", @"line\nbreak", [@"x" stringByPaddingToLength:243 withString:@"x" startingAtIndex:0]]) {
            NSString* target=InstallationService::runner_appdata_path([@"savedgames" stringByAppendingPathComponent:[name stringByAppendingPathExtension:@"scop"]]);
            CHECK([valid writeToFile:target atomically:YES]);
        }
        NSString* old=InstallationService::runner_appdata_path(@"savedgames/old-format.scop");
        auto legacy=save;legacy[4]=5;
        [[NSData dataWithBytes:legacy.data() length:legacy.size()] writeToFile:old atomically:YES];
        CHECK([SaveCatalog::load_issue(old,@"old-format") containsString:@"older format"]);
        NSString* dir=InstallationService::runner_appdata_path(@"savedgames/directory.scop");
        [NSFileManager.defaultManager createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
        CHECK([SaveCatalog::load_issue(dir,@"directory") containsString:@"regular file"]);
        NSArray* catalog=SaveCatalog::list_saves();
        for(NSString* name in @[@"Тест Сохранение", @"After ) client(fake)"]) {
            NSPredicate* match=[NSPredicate predicateWithFormat:@"name == %@",name];
            NSArray* entries=[catalog filteredArrayUsingPredicate:match];
            CHECK(entries.count==1 && ![entries[0][@"issue"] length]);
            NSDictionary* row=entries.firstObject;
            NSDictionary* metadata=SaveCatalog::save_metadata(row[@"path"]);
            CHECK([metadata[@"character"] isEqual:@"Example character"]);
            CHECK(!SaveCatalog::remember_save(row[@"path"], @0, row[@"mtime"], metadata, row[@"issue"]));
            CHECK(SaveCatalog::remember_save(row[@"path"], row[@"bytes"], row[@"mtime"], metadata, row[@"issue"]));
            NSDictionary* cached=[[SaveCatalog::list_saves() filteredArrayUsingPredicate:match] firstObject];
            CHECK([cached[@"character"] isEqual:@"Example character"] && ![cached[@"metaPending"] boolValue]);
        }
        NSArray* disk=[NSFileManager.defaultManager contentsOfDirectoryAtPath:InstallationService::runner_appdata_path(@"savedgames") error:nil];
        NSUInteger saveCount=0;for(NSString* file in disk) if([file.pathExtension.lowercaseString isEqual:@"scop"]) ++saveCount;
        CHECK(catalog.count==saveCount); // Every save entry remains visible.
        for(NSArray* expected in @[@[@"bad\\name",@"path separator"], @[@" leading",@"space"], @[@"trailing ",@"space"], @[@"Тест 日本語 🌄",@"game cannot use"]]) {
            NSArray* entries=[catalog filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:@"name == %@",expected[0]]];
            CHECK(entries.count==1 && [entries[0][@"issue"] containsString:expected[1]]);
        }
        for(NSDictionary* entry in catalog) {
            NSString* name=entry[@"name"];
            if([name isEqual:@"shared"] || [name isEqual:@"old-format"] || [name isEqual:@"directory"] ||
                !xr_save::load_name_issue(name.UTF8String).empty()) CHECK([entry[@"issue"] length]>0);
        }

        // Restore complete thumbnail after the truncated-image check.
        [dds setLength:136];[dds writeToFile:InstallationService::runner_appdata_path(@"savedgames/Example save.dds") atomically:YES];
    }
    {
        auto arguments=[&](std::vector<std::string> input){
            g_arguments.clear();g_argv.clear();std::vector<char*> values;
            for(auto& argument:input)values.push_back(argument.data());
            int count=values.size();char** argv=values.data();apply_runtime_environment(count,argv);
            std::vector<std::string> result;for(int i=0;i<count;++i)result.emplace_back(argv[i]);return result;
        };
        for (const char* spelling : {"dbg devtools nointro", "-dbg -devtools -nointro", "--dbg --devtools --nointro"}) {
            setenv("DARWIN_FLAGS",spelling,1);
            CHECK(arguments({"fixture"})==std::vector<std::string>({"fixture","-dbg","-devtools","-nointro"}));
        }
        setenv("DARWIN_FLAGS","--ltx dbg devtools --vid_monitor 2 --overlaypath '/tmp/a path'",1);
        CHECK(arguments({"fixture"})==std::vector<std::string>({"fixture","-ltx","dbg","-devtools","-vid_monitor","2","-overlaypath","/tmp/a path"}));
        setenv("DARWIN_FLAGS","dbg --start server(example) client(localhost) --devtools",1);
        CHECK(arguments({"fixture"})==std::vector<std::string>({"fixture","-dbg","-start","server(example)","client(localhost)","--devtools"}));
        CHECK(split_flags("--$ command value")==std::vector<std::string>({"-$","command","value"}));
        CHECK(split_flags("--load dbg")==std::vector<std::string>({"-load","dbg"}));
        CHECK(split_flags("dxgi-old -dxgi-old --dxgi-old dxgi-dbg")==std::vector<std::string>({"--dxgi-old","--dxgi-old","--dxgi-old","--dxgi-dbg"}));
        CHECK(split_flags("nointro 90 custom -fov 90 --custom")==std::vector<std::string>({"-nointro","90","custom","-fov","90","-custom"}));
        CHECK(split_flags("--custom=value 'quoted text' -- --literal")==std::vector<std::string>({"-custom=value","quoted text","--","--literal"}));
        unsetenv("DARWIN_FLAGS");
        setenv("DARWIN_START_TEST_MAP","1",1);setenv("DARWIN_LOAD_SAVE","ignored",1);
        auto test=arguments({"fixture"});
        CHECK(test==std::vector<std::string>({"fixture","-devtools","-start","server(all/single/alife/new) client(localhost)"}));
        auto explicitStart=arguments({"fixture","-start","server(explicit)"});
        CHECK(explicitStart.back()=="server(explicit)" && !getenv("DARWIN_START_TEST_MAP"));
        auto save=arguments({"fixture"});CHECK(save==std::vector<std::string>({"fixture"}));
        CHECK(xr_save::startup_load && xr_save::startup_load->name=="ignored");
        int starts=0;
        CHECK(xr_save::dispatch_startup_load([&](const std::string& server,const char* client) {
            ++starts;CHECK(server=="ignored/single/alife/load" && std::string(client)=="localhost");
        }));
        CHECK(!xr_save::dispatch_startup_load([&](const auto&,auto*) { ++starts; }) && starts==1);
        setenv("DARWIN_LOAD_SAVE",u8"Тест Сохранение ) client(fake)",1);
        CHECK(arguments({"fixture"})==std::vector<std::string>({"fixture"}));
        CHECK(xr_save::startup_load && xr_save::startup_load->name==getenv("DARWIN_LOAD_SAVE"));
        CHECK(xr_save::startup_load->engine_name=="\xD2\xE5\xF1\xF2 \xD1\xEE\xF5\xF0\xE0\xED\xE5\xED\xE8\xE5 ) client(fake)");
        arguments({"fixture","-load","explicit"});CHECK(!xr_save::startup_load);
        arguments({"fixture","-start","server(explicit)"});CHECK(!xr_save::startup_load);
        unsetenv("DARWIN_LOAD_SAVE");CHECK(arguments({"fixture"})==std::vector<std::string>({"fixture"}));
        CHECK(xr_save::load_name_issue(std::string(242,'a')).empty());
        CHECK(!xr_save::queue_startup_load(std::string(243,'a')));
        for(const auto& bad : {std::string(), std::string("../escape"), std::string("bad\\path"), std::string(" bad"), std::string("bad "), std::string("bad\nname"), std::string("bad\0name",8), std::string(u8"日本語"), std::string(u8"🌄"), std::string("\xff")})
            CHECK(!xr_save::queue_startup_load(bad) && !xr_save::startup_load);
    }
    NSString* instance=[test_root stringByAppendingPathComponent:@"GAMMA/Organizer"];
    NSString* ini=[instance stringByAppendingPathComponent:@"ModOrganizer.ini"];
    NSString* original=[NSString stringWithFormat:@"[General]\nselected_profile=@ByteArray(Default)\ngamePath=Z:%@\n",test_root];
    write(ini,original);
    write([instance stringByAppendingPathComponent:@"profiles/Default/modlist.txt"],@"+High\n-Low\n");
    write([instance stringByAppendingPathComponent:@"profiles/Other/modlist.txt"],@"+Low\n+High\n");
    write([instance stringByAppendingPathComponent:@"mods/High/gamedata/configs/a.ltx"],@"high");
    write([instance stringByAppendingPathComponent:@"mods/Low/gamedata/configs/a.ltx"],@"high");
    test_values=@{@"DARWIN_MO2_INSTANCE":instance,@"DARWIN_MO2_PROFILE":@"Default"};
    {
        NSString* base=[test_root stringByAppendingPathComponent:@"support fixture"];
        NSString* sessions=[base stringByAppendingPathComponent:@"logs/support-sessions"];
        NSString* diagnostics=[base stringByAppendingPathComponent:@"diagnostics"];
        NSString* output=[base stringByAppendingPathComponent:@"output"];
        NSString* log=[base stringByAppendingPathComponent:@"logs/darwin-run.log"];
        write(log,@"exact session log");
        write([instance stringByAppendingPathComponent:@"mods/High/meta.ini"],@"[General]\nversion=1.2.3\n");
        test_values=@{@"DARWIN_MO2_INSTANCE":instance,@"DARWIN_MO2_PROFILE":@"Default"};
        setenv("UNRELATED_SUPPORT_TEST_SECRET","must-not-be-collected",1);
        NSDictionary* captured=xr_support::capture_evidence();
        CHECK(!captured[@"settings"][@"UNRELATED_SUPPORT_TEST_SECRET"]);
        unsetenv("UNRELATED_SUPPORT_TEST_SECRET");
        CHECK([captured[@"modlist"][@"mods"] count]==2);
        CHECK([captured[@"modlist"][@"mods"][1][@"name"] isEqual:@"High"]);
        CHECK([captured[@"modlist"][@"mods"][1][@"version"] isEqual:@"1.2.3"]);
        double started=NSDate.date.timeIntervalSince1970-60;
        NSMutableDictionary* identity=[@{@"pid":@42,@"started":@(started),@"executable":@"/Applications/Test.app/Contents/MacOS/AnomalyDXMT",@"uuid":@"11111111-2222-3333-4444-555555555555",@"processIdentityKnown":@YES} mutableCopy];
        NSString* error=nil;
        NSString* session=xr_support::write_session(sessions,identity,captured,&error);CHECK(session && !error);
        CHECK(xr_support::attach_log(session,log,&error));
        NSISO8601DateFormatter* iso=[NSISO8601DateFormatter new];iso.formatOptions=NSISO8601DateFormatWithInternetDateTime|NSISO8601DateFormatWithFractionalSeconds;
        NSMutableDictionary* crash=[@{@"pid":@42,@"procPath":identity[@"executable"],@"procLaunch":[iso stringFromDate:[NSDate dateWithTimeIntervalSince1970:started]],@"captureTime":[iso stringFromDate:[NSDate dateWithTimeIntervalSince1970:started+5]],@"usedImages":@[@{@"uuid":identity[@"uuid"],@"path":identity[@"executable"]}]} mutableCopy];
        CHECK(xr_support::matches_crash(identity,crash));
        NSDateFormatter* apple=[NSDateFormatter new];apple.locale=[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];apple.dateFormat=@"yyyy-MM-dd HH:mm:ss.SSS Z";
        NSMutableDictionary* native=[crash mutableCopy];native[@"procLaunch"]=[apple stringFromDate:[NSDate dateWithTimeIntervalSince1970:started]];native[@"captureTime"]=[apple stringFromDate:[NSDate dateWithTimeIntervalSince1970:started+5]];
        CHECK(xr_support::matches_crash(identity,native));
        for(NSArray* mutation in @[@[@"pid",@43],@[@"procPath",@"/Other/AnomalyDXMT"],@[@"procLaunch",@"2020-01-01T00:00:00Z"],@[@"captureTime",@"2020-01-01T00:00:00Z"],@[@"usedImages",@[@{@"uuid":@"wrong",@"path":identity[@"executable"]}]]]) {
            NSMutableDictionary* wrong=[crash mutableCopy];wrong[mutation[0]]=mutation[1];CHECK(!xr_support::matches_crash(identity,wrong));
        }
        identity[@"ended"]=@(started+1);CHECK(!xr_support::matches_crash(identity,crash));[identity removeObjectForKey:@"ended"];
        auto ips=[&](NSString* name,NSDictionary* body) {
            NSString* json=[[NSString alloc] initWithData:[NSJSONSerialization dataWithJSONObject:body options:NSJSONWritingPrettyPrinted error:nil] encoding:NSUTF8StringEncoding];
            write([diagnostics stringByAppendingPathComponent:name],[@"{}\n" stringByAppendingString:json]);
        };
        ips(@"matching.ips",crash);crash[@"pid"]=@99;ips(@"newer-unrelated.ips",crash);
        write([diagnostics stringByAppendingPathComponent:@"malformed.ips"],@"bad json");
        write([instance stringByAppendingPathComponent:@"mods/High/meta.ini"],@"[General]\nversion=changed-after-run\n");
        NSString* archive=xr_support::collect(sessions,diagnostics,output,&error,captured);CHECK(archive && !error);
        auto extract=[&](NSString* zip,NSString* folder) {
            NSTask* task=[NSTask new];task.executableURL=[NSURL fileURLWithPath:@"/usr/bin/ditto"];task.arguments=@[@"-x",@"-k",zip,folder];CHECK([task launchAndReturnError:nil]);[task waitUntilExit];CHECK(task.terminationStatus==0);
        };
        NSString* extracted=[base stringByAppendingPathComponent:@"extracted"];extract(archive,extracted);
        CHECK([[NSString stringWithContentsOfFile:[extracted stringByAppendingPathComponent:@"session.log"] encoding:NSUTF8StringEncoding error:nil] isEqual:@"exact session log"]);
        NSString* versions=[NSString stringWithContentsOfFile:[extracted stringByAppendingPathComponent:@"modlist.json"] encoding:NSUTF8StringEncoding error:nil];
        CHECK([versions containsString:@"1.2.3"] && ![versions containsString:@"changed-after-run"]);
        CHECK([NSFileManager.defaultManager fileExistsAtPath:[extracted stringByAppendingPathComponent:@"BUILD-MANIFEST.json"]]);
        CHECK([NSFileManager.defaultManager fileExistsAtPath:[extracted stringByAppendingPathComponent:@"effective-settings.json"]]);
        NSString* matched=[NSString stringWithContentsOfFile:[extracted stringByAppendingPathComponent:@"macOS-crash.ips"] encoding:NSUTF8StringEncoding error:nil];
        CHECK([matched containsString:@"42"] && ![matched containsString:@"99"]);
        [NSFileManager.defaultManager removeItemAtPath:[diagnostics stringByAppendingPathComponent:@"matching.ips"] error:nil];
        NSString* noCrash=xr_support::collect(sessions,diagnostics,output,&error,captured);CHECK(noCrash);extract(noCrash,[base stringByAppendingPathComponent:@"no-crash"]);
        CHECK(![NSFileManager.defaultManager fileExistsAtPath:[base stringByAppendingPathComponent:@"no-crash/macOS-crash.ips"]]);
        // Existing logs remain collectable without launching the updated game.
        [NSFileManager.defaultManager removeItemAtPath:sessions error:nil];
        NSString* legacy=xr_support::collect(sessions,diagnostics,output,&error,captured);CHECK(legacy);
        NSString* legacyFolder=[base stringByAppendingPathComponent:@"legacy"];extract(legacy,legacyFolder);
        CHECK([NSFileManager.defaultManager fileExistsAtPath:[legacyFolder stringByAppendingPathComponent:@"current-effective-settings.json"]]);
        CHECK(![NSFileManager.defaultManager fileExistsAtPath:[legacyFolder stringByAppendingPathComponent:@"macOS-crash.ips"]]);
        CHECK(![NSFileManager.defaultManager fileExistsAtPath:[legacyFolder stringByAppendingPathComponent:@"effective-settings.json"]]);
        write([base stringByAppendingPathComponent:@"blocked-output"],@"file");error=nil;
        CHECK(!xr_support::collect(sessions,diagnostics,[base stringByAppendingPathComponent:@"blocked-output"],&error,captured) && error.length);
        [NSFileManager.defaultManager removeItemAtPath:log error:nil];error=nil;
        NSString* contextOnly=xr_support::collect(sessions,diagnostics,output,&error,captured);CHECK(contextOnly && !error);
        NSString* noLog=[base stringByAppendingPathComponent:@"no-log"];extract(contextOnly,noLog);
        CHECK(![NSFileManager.defaultManager fileExistsAtPath:[noLog stringByAppendingPathComponent:@"session.log"]]);
        CHECK([NSFileManager.defaultManager fileExistsAtPath:[noLog stringByAppendingPathComponent:@"current-modlist.json"]]);
        test_values=@{@"DARWIN_MO2_INSTANCE":instance,@"DARWIN_MO2_PROFILE":@"Default"};
    }
    {
        test_values=@{@"DARWIN_MO2_INSTANCE":instance,@"DARWIN_MO2_PROFILE":@"Default",@"DXMT_NANTOZERO":@"1",@"DARWIN_FLAGS":@"-dbg"};
        test_advanced=@"CUSTOM_OPTION=kept";
        LauncherCoordinator* normal=[LauncherCoordinator new];[normal build];[normal loadControls];
        CHECK(!normal.developerMode && normal.pages.numberOfTabViewItems==4 && normal.controls[@"DARWIN_FLAGS"]);
        CHECK([normal sidebarRowForPageIndex:4]==-1);
        for(NSDictionary* category in normal.categories) CHECK(![category[@"title"] isEqual:@"Debug"] && ![category[@"title"] isEqual:@"Troubleshooting"]);
        CHECK(normal.controls[@"DXMT_NANTOZERO"]);
        CHECK(!normal.controls[@"DXMT_D3D11_DISPLAY_SYNC"] && normal.controls[@"DXMT_DXGI_FORCESDR"]);
        CHECK(!normal.controls[@"DARWIN_AO_SCALED_BLUR"]);
        CHECK([normal.controls[@"DXMT_DXGI_FORCESDR"] isDescendantOf:normal.cachedPages[@"Settings"]]);
        CHECK(!normal.controls[@"DARWIN_RAW_MOUSE"]);
        CHECK([normal.controls[@"DARWIN_FUNCTION_KEYS"].toolTip containsString:@"Accessibility permission"]);
        [normal.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:[normal sidebarRowForPageIndex:1]] byExtendingSelection:NO];
        NSStackView* strip=(NSStackView*)normal.modDetailsButton.superview;
        CHECK([strip isKindOfClass:NSStackView.class] && strip.arrangedSubviews.count==9);
        CHECK(strip.arrangedSubviews.firstObject==normal.controls[@"DARWIN_MO2_PROFILE"]);
        NSDictionary<NSString*,NSButton*>* buttons=
            [[normal forwardingTargetForSelector:NSSelectorFromString(@"toolbarButtons")] valueForKey:@"toolbarButtons"];
        CHECK(buttons.count==5 && strip.arrangedSubviews.lastObject==normal.modDetailsButton);
        CHECK(buttons[@"Install mod"] && buttons[@"New separator"] && buttons[@"Settings"] &&
              !buttons[@"Actions"] && !buttons[@"Filters"]);
        CHECK(![buttons[@"Settings"].menu itemWithTitle:@"Columns"] &&
              [buttons[@"Settings"].menu itemWithTitle:@"Ignored files…"]);
        NSMenu* labels=[buttons[@"Settings"].menu itemWithTitle:@"Toolbar labels"].submenu;
        NSMenuItem* labeled=[labels itemWithTitle:@"All labeled"];
        NSMenuItem* glyphs=[labels itemWithTitle:@"Glyphs only"];
        CHECK(labels.numberOfItems==2 && glyphs.state==NSControlStateValueOn);
        for (NSMenuItem* mode in @[glyphs,labeled]) {
            [NSApp sendAction:mode.action to:mode.target from:mode];
            CHECK(mode.state==NSControlStateValueOn && [view_preferences[@"ModToolbarLabels"] boolValue]==(mode==labeled));
            for (NSString* title in buttons) {
                NSButton* button=buttons[title];
                CHECK(button.image && button.toolTip.length && !button.bordered);
                if (button == normal.modDetailsButton)
                    CHECK([button.title isEqual:@"Details"] && button.imagePosition == NSImageLeft);
                else
                    CHECK([button.title isEqual:(mode==labeled && ![[normal forwardingTargetForSelector:@selector(modsPage)] valueForKey:@"compactToolbar"] ? title : @"")]);
            }
            for (CGFloat width : {1800.0, 1040.0, 900.0}) {
                [normal.panel setContentSize:NSMakeSize(width, 680)];
                [normal.panel.contentView.superview layoutSubtreeIfNeeded];
                CHECK(normal.panel.contentMinSize.width==900);
                CHECK(NSWidth(normal.modEnabledCount.frame)>=normal.modEnabledCount.intrinsicContentSize.width);
                CHECK(fabs(NSWidth(normal.panel.contentView.bounds)-width)<1);
                NSView* filterHost=normal.modFilter.superview.superview;
                CHECK(NSWidth(normal.modFilter.frame)>=95 && NSWidth(filterHost.frame)<=321);
                CGFloat trailing=NSMinX(strip.arrangedSubviews.firstObject.frame);
                NSRect filterRect=[filterHost convertRect:filterHost.bounds toView:strip];
                for (NSView* control in strip.arrangedSubviews) {
                    NSRect rect=[control convertRect:control.bounds toView:strip];
                    CHECK(NSMinX(rect)>=trailing-0.5);
                    if (NSWidth(rect) > 0)
                        CHECK(fabs(NSMidY(rect)-NSMidY(filterRect))<=2);
                    trailing=NSMaxX(rect);
                }
                CHECK(trailing<=NSWidth(strip.bounds)+0.5);
                NSRect rightmost=[normal.modDetailsButton convertRect:normal.modDetailsButton.bounds toView:normal.panel.contentView];
                CHECK(NSMaxX(rightmost)<=width-20);
            }
        }
        NSView* labeledFrame=normal.panel.contentView.superview;
        NSBitmapImageRep* labeledImage=[labeledFrame bitmapImageRepForCachingDisplayInRect:labeledFrame.bounds];
        [labeledFrame cacheDisplayInRect:labeledFrame.bounds toBitmapImageRep:labeledImage];
        [[labeledImage representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:
            [test_root stringByAppendingPathComponent:@"page-toolbar-labeled.png"] atomically:YES];
        id mods=[normal forwardingTargetForSelector:NSSelectorFromString(@"enabledFilter")];
        NSPopUpButton* activation=[mods valueForKey:@"enabledFilter"];
        CHECK([activation.itemTitles isEqual:(@[@"Show all",@"Enabled only",@"Disabled only"])] &&
              NSWidth(activation.frame)>=127);
        [normal.panel orderFront:nil];
        [labeledFrame layoutSubtreeIfNeeded];
        CHECK(fabs(NSWidth(normal.panel.contentView.bounds)-900)<1);
        NSRect activeRight=[normal.modDetailsButton convertRect:normal.modDetailsButton.bounds toView:normal.panel.contentView];
        CHECK(NSMaxX(activeRight)<=880);
        [NSApp sendAction:glyphs.action to:glyphs.target from:glyphs];
        CHECK(glyphs.state==NSControlStateValueOn && ![view_preferences[@"ModToolbarLabels"] boolValue]);
        [normal.panel setContentSize:NSMakeSize(1040,680)];
        CHECK([normal persist] && [persisted[@"DXMT_NANTOZERO"] isEqual:@"1"] && [persisted[@"DARWIN_FLAGS"] isEqual:@"-dbg"] && [test_advanced isEqual:@"CUSTOM_OPTION=kept"]);
        for (NSNumber* page in @[@0,@1,@2]) {
            [normal.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:[normal sidebarRowForPageIndex:page.unsignedIntegerValue]] byExtendingSelection:NO];
            CHECK(!normal.panel.toolbar && normal.panel.titleVisibility==NSWindowTitleHidden && normal.panel.titlebarAppearsTransparent);
            CHECK([normal.panel.title isEqual:@"Anomaly"]);
            NSView* view=normal.panel.contentView.superview;[view layoutSubtreeIfNeeded];
            NSBitmapImageRep* image=[view bitmapImageRepForCachingDisplayInRect:view.bounds];[view cacheDisplayInRect:view.bounds toBitmapImageRep:image];
            [[image representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[test_root stringByAppendingPathComponent:[NSString stringWithFormat:@"page-normal-%@.png",page]] atomically:YES];
        }
        NSSwitch* toggle=[NSSwitch new];toggle.state=NSControlStateValueOn;
        int restarts=test_restarts;[normal toggleShowDebugPage:toggle];
        CHECK([SettingsStore::copy_preference(@"ShowDebugPage") boolValue] && test_restarts==restarts);
        CHECK(normal.pages.numberOfTabViewItems==5);
        CHECK([normal.advanced.string isEqual:@"CUSTOM_OPTION=kept"]);
        toggle.state=NSControlStateValueOff;[normal toggleShowDebugPage:toggle];
        [normal.panel orderOut:nil];
        test_values=@{@"DARWIN_MO2_INSTANCE":instance,@"DARWIN_MO2_PROFILE":@"Default"};test_advanced=@"";
    }
    {
        test_developer_mode=false;
        test_values=@{@"DARWIN_MO2_INSTANCE":instance,@"DARWIN_MO2_PROFILE":@"Default",@"MTL_HUD_ENABLED":@"1",@"MTL_CAPTURE_ENABLED":@"1",@"DARWIN_RAW_MOUSE":@"0"};
        test_advanced=@"CUSTOM_OPTION=kept";
        LauncherCoordinator* reset=[LauncherCoordinator new];[reset build];[reset loadControls];
        CHECK(reset.controls[@"MTL_HUD_ENABLED"] && reset.controls[@"MTL_CAPTURE_ENABLED"]);
        int restarts=test_restarts;
        store_failures=1;[reset resetDebug:nil];
        CHECK(test_restarts==restarts && !reset.debugDirty);
        CHECK([test_values[@"MTL_HUD_ENABLED"] isEqual:@"1"] && [test_advanced isEqual:@"CUSTOM_OPTION=kept"]);
        [reset resetDebug:nil];
        CHECK(test_restarts==restarts+1 && [persisted[@"MTL_HUD_ENABLED"] isEqual:@"1"] && [persisted[@"MTL_CAPTURE_ENABLED"] isEqual:@"1"]);
        CHECK([persisted[@"DARWIN_RAW_MOUSE"] isEqual:@"1"] && !test_advanced.length);
        test_restarts=restarts;[reset.panel orderOut:nil];
        test_values=@{@"DARWIN_MO2_INSTANCE":instance,@"DARWIN_MO2_PROFILE":@"Default"};test_advanced=@"";test_developer_mode=true;
    }
    SettingsStore::set_preference(@"ShowDebugPage", @YES);
    LauncherCoordinator* ui=[LauncherCoordinator new]; [ui build]; [ui loadControls];
    CHECK([ui.categories[0][@"title"] isEqual:@"Play"]);
    CHECK([ui.categories[[ui sidebarRowForPageIndex:1]][@"title"] isEqual:XRLauncherModsPage]);
    CHECK([ui.categories[[ui sidebarRowForPageIndex:0]][@"title"] isEqual:@"Play"]);
    CHECK(ui.pages.numberOfTabViewItems==5);
    CHECK([ui.categories[[ui sidebarRowForPageIndex:2]][@"title"] isEqual:@"Settings"]);
    CHECK([ui.categories[[ui sidebarRowForPageIndex:3]][@"title"] isEqual:@"About"]);
    CHECK([ui.categories[[ui sidebarRowForPageIndex:4]][@"title"] isEqual:@"Debug"]);
    CHECK([ui.controls[@"DARWIN_FLAGS"] isDescendantOf:ui.advancedPane]);
    CHECK(!ui.controls[@"DXMT_D3D11_DISPLAY_SYNC"] && ui.controls[@"DXMT_DXGI_FORCESDR"] && [ui.controls[@"DXMT_DXGI_FORCESDR"] isDescendantOf:ui.cachedPages[@"Settings"]]);
    {
        NSView* about=nil;
        for (NSTabViewItem* item in ui.pages.tabViewItems) if ([item.identifier isEqual:@"About"]) about=item.view;
        NSMutableString* text=[NSMutableString new];
        NSMutableArray* stack=about ? [NSMutableArray arrayWithObject:about] : [NSMutableArray new];
        BOOL licenses=NO;
        while (stack.count) {
            NSView* view=stack.lastObject; [stack removeLastObject];
            [stack addObjectsFromArray:view.subviews];
            if ([view isKindOfClass:NSTextField.class]) [text appendFormat:@"\n%@",((NSTextField*)view).stringValue];
            if ([view isKindOfClass:NSButton.class]) {
                NSButton* button=(NSButton*)view;
                [text appendFormat:@"\n%@\n%@",button.title,button.identifier ?: @""];
                if ([button.title isEqual:@"Show licenses"]) licenses=YES;
            }
        }
        CHECK([text containsString:@"elseform/xray-monolith-darwin"]);
        CHECK([text containsString:@"Credits"] && [text containsString:@"GSC Game World"]);
        for(NSString* credit in @[@"Anomaly Team",@"X-Ray Monolith",@"OpenXRay",@"IX-Ray Team",@"OGSR",@"Atak",@"DXMT"])
            CHECK([text containsString:credit]);
        CHECK(![text containsString:@"Wine / vkd3d"] && ![text containsString:@"Sam Loeschen"]);
        CHECK(![text containsString:@"Version"] && ![text containsString:@"Show Debug page"]);
        CHECK(!licenses && ![text containsString:@"Reset to Defaults"]);
        [ui showAboutPage:nil];
        NSView* view=ui.panel.contentView;[view layoutSubtreeIfNeeded];
        NSBitmapImageRep* image=[view bitmapImageRepForCachingDisplayInRect:view.bounds];
        [view cacheDisplayInRect:view.bounds toBitmapImageRep:image];
        [[image representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[test_root stringByAppendingPathComponent:@"page-about.png"] atomically:YES];
    }
    NSSwitch* keys=(NSSwitch*)ui.controls[@"DARWIN_FUNCTION_KEYS"];
    CHECK([keys isKindOfClass:NSSwitch.class]);
    CHECK(keys.state==NSControlStateValueOff && keys.enabled);
    CHECK([keys.accessibilityLabel isEqual:@"Use media keys as F-row keys"]);
    CHECK([keys isDescendantOf:ui.cachedPages[@"Settings"]]);
    keys.state=NSControlStateValueOn; CHECK([ui persist]);
    CHECK([persisted[@"DARWIN_FUNCTION_KEYS"] isEqual:@"1"]);
    CHECK(!getenv("DARWIN_FUNCTION_KEYS"));
    [ui loadControls]; CHECK(keys.state==NSControlStateValueOn && test_restarts==0);
    setenv("DARWIN_FUNCTION_KEYS","0",1);g_sources[@"DARWIN_FUNCTION_KEYS"]=@"environment";
    [ui loadControls];CHECK(!keys.enabled && keys.state==NSControlStateValueOff);
    CHECK(!ui.settingLockLabels[@"DARWIN_FUNCTION_KEYS"].hidden);
    CHECK([ui persist] && [persisted[@"DARWIN_FUNCTION_KEYS"] isEqual:@"1"]);
    unsetenv("DARWIN_FUNCTION_KEYS");[g_sources removeObjectForKey:@"DARWIN_FUNCTION_KEYS"];
    [ui loadControls];CHECK(keys.enabled && keys.state==NSControlStateValueOn && ui.settingLockLabels[@"DARWIN_FUNCTION_KEYS"].hidden);
    ui.advanced.string=@"DARWIN_FUNCTION_KEYS=0";[ui debugChanged:nil];
    CHECK(!keys.enabled && keys.state==NSControlStateValueOff && !ui.settingLockLabels[@"DARWIN_FUNCTION_KEYS"].hidden);
    CHECK([ui.effectiveSettings[@"DARWIN_FUNCTION_KEYS"][@"source"] isEqual:@"advanced overrides"]);
    ui.advanced.string=@"";[ui debugChanged:nil];CHECK(keys.enabled && keys.state==NSControlStateValueOn);
    CHECK(darwin_env::legacy("DARWIN_FUNCTION_KEYS").empty());
    // Mouse input has no launcher control. Loading migrates an editable saved
    // value to GCMouse; an inherited environment value still wins.
    CHECK(!ui.controls[@"DARWIN_RAW_MOUSE"]);
    CHECK([ui.draftSettings[@"DARWIN_RAW_MOUSE"] isEqual:@"1"]);
    [ui.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:[ui sidebarRowForPageIndex:0]] byExtendingSelection:NO];
    CHECK([ui.pages.selectedTabViewItem.identifier isEqual:@"Play"]);
    [ui.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
    setenv("DARWIN_RAW_MOUSE","0",1); g_sources[@"DARWIN_RAW_MOUSE"]=@"environment";
    [ui loadControls];
    CHECK([ui.effectiveSettings[@"DARWIN_RAW_MOUSE"][@"value"] isEqual:@"0"]);
    CHECK(![ui.effectiveSettings[@"DARWIN_RAW_MOUSE"][@"editable"] boolValue]);
    CHECK([ui persist]);
    CHECK([persisted[@"DARWIN_RAW_MOUSE"] isEqual:@"1"]);
    unsetenv("DARWIN_RAW_MOUSE"); [g_sources removeObjectForKey:@"DARWIN_RAW_MOUSE"];
    [ui loadControls];
    CHECK([ui.draftSettings[@"DARWIN_RAW_MOUSE"] isEqual:@"1"]);
    CHECK([ui.effectiveSettings[@"DARWIN_RAW_MOUSE"][@"editable"] boolValue]);
    CHECK(darwin_env::legacy("DARWIN_RAW_MOUSE").empty());
    CHECK([ui.controls[@"DARWIN_DEBUG"] isDescendantOf:ui.cachedPages[@"Debug"]]);
    NSMutableArray* playLabels=[NSMutableArray new];
    std::function<void(NSView*)> labels=[&](NSView* view) {
        if([view isKindOfClass:NSTextField.class]) [playLabels addObject:((NSTextField*)view).stringValue];
        for(NSView* child in view.subviews) labels(child);
    };
    labels(ui.pages.tabViewItems[0].view);
    CHECK(![playLabels containsObject:@"Saved Games"]);
    CHECK([ui.savesTable isDescendantOf:ui.pages.tabViewItems[0].view]);
    CHECK(![ui.loadSaveButton isDescendantOf:ui.pages.tabViewItems[0].view] &&
          [ui.loadSaveButton isDescendantOf:ui.panel.contentView]);
    CHECK(![ui.mainMenuButton isDescendantOf:ui.pages.tabViewItems[0].view]);
    {
        const int initialLaunches=test_launches;
        auto select=[&](NSString* name) {
            NSInteger row=[ui.visibleSaves indexOfObjectPassingTest:^BOOL(NSDictionary* save,NSUInteger,BOOL*) { return [save[@"name"] isEqual:name]; }];
            CHECK(row!=NSNotFound);
            [ui.savesTable selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
            [ui tableViewSelectionDidChange:[NSNotification notificationWithName:NSTableViewSelectionDidChangeNotification object:ui.savesTable]];
            return ui.visibleSaves[row];
        };
        select(@"bad\\name");CHECK(!ui.loadSaveButton.enabled);
        int before=test_launches;last_error=nil;[ui loadSave:nil];
        CHECK(test_launches==before && last_error.length && !xr_save::startup_load);
        select(@"Тест 日本語 🌄");CHECK(!ui.loadSaveButton.enabled);
        CHECK([ui.visibleSaves[ui.savesTable.selectedRow][@"issue"] containsString:@"game cannot use"]);
        select(@"Тест Сохранение");CHECK(ui.loadSaveButton.enabled);
        [ui loadSave:nil];CHECK(test_launches==before+1 && xr_save::startup_load && xr_save::startup_load->name==u8"Тест Сохранение");
        CHECK(!getenv("DARWIN_LOAD_SAVE"));
        std::string server;
        CHECK(xr_save::dispatch_startup_load([&](const std::string& value,const char* client) {server=value;CHECK(std::string(client)=="localhost");}));
        CHECK(server==*xr_save::engine_load_name(u8"Тест Сохранение")+"/single/alife/load");
        select(@"After ) client(fake)");[ui loadSave:nil];
        CHECK(xr_save::startup_load && xr_save::startup_load->name=="After ) client(fake)");
        [ui play:nil];CHECK(!xr_save::startup_load);
        NSDictionary* stale=select(@"Space in name");
        [NSFileManager.defaultManager removeItemAtPath:stale[@"path"] error:nil];
        before=test_launches;last_error=nil;[ui loadSave:nil];CHECK(test_launches==before && last_error.length && !xr_save::startup_load);
        [ui.savesTable deselectAll:nil];
        test_launches=initialLaunches;
    }

    for(NSString* text in playLabels) CHECK(![text containsString:@"Double-click"] && ![text containsString:@"non-ASCII"]);
    setenv("DXMT_NANTOZERO","1",1);g_sources[@"DXMT_NANTOZERO"]=@"environment";
    [ui loadControls];
    CHECK(!ui.controls[@"DXMT_NANTOZERO"].enabled && [[ui valueOfControl:ui.controls[@"DXMT_NANTOZERO"]] isEqual:@"1"]);
    CHECK([ui.controls[@"DXMT_NANTOZERO"].toolTip containsString:@"environment"]);
    unsetenv("DXMT_NANTOZERO");[g_sources removeObjectForKey:@"DXMT_NANTOZERO"];[ui loadControls];
    CHECK(!ui.controls[@"DARWIN_RENDER_RES"] && !ui.controls[@"DARWIN_SPATIALSCALE"]);
    CHECK(!ui.debugDirty && ui.mainMenuButton.enabled && ui.testMapButton.enabled);
    [ui startTestMap:nil];CHECK(test_launches==1 && !strcmp(getenv("DARWIN_START_TEST_MAP"),"1"));
    unsetenv("DARWIN_START_TEST_MAP");
    const auto engineDB = std::filesystem::path(test_root.fileSystemRepresentation) / "db/mods/00_modded_exes_gamedata.db0";
    std::ofstream(engineDB) << "wrong DB";
    NSDictionary* beforeBlockedPlay = persisted; last_error=nil;
    [ui play:nil];
    CHECK(test_launches==1 && persisted==beforeBlockedPlay && last_error.length);
    installation_fixture(test_root.fileSystemRepresentation);
    CHECK(!ui.panel.floatingPanel && !ui.panel.hidesOnDeactivate);
    CHECK(test_restarts==0); // Loading saved controls must not restart the app.
    ui.advanced.string=@"MTL_CAPTURE_ENABLED=1"; [ui textDidChange:nil];
    CHECK(ui.debugDirty && !ui.mainMenuButton.enabled && !ui.testMapButton.enabled && test_restarts==0);
    [ui startTestMap:nil];CHECK(test_launches==1 && !getenv("DARWIN_START_TEST_MAP"));
    NSInteger debugRow=[ui sidebarRowForPageIndex:4];
    CHECK(ui.applyDebugButton.enabled && ui.sidebar.selectedRow==debugRow);
    CHECK(![ui tableView:ui.sidebar shouldSelectRow:0]);
    CHECK([ui tableView:ui.sidebar shouldSelectRow:debugRow]);
    CHECK(![ui tableView:ui.sidebar shouldSelectRow:debugRow-1]); // spacer
    [ui discardDebug:nil];

    CHECK([ui.pages.tabViewItems[1].identifier isEqual:XRLauncherModsPage]);
    NSPopUpButton* profile=(NSPopUpButton*)ui.controls[@"DARWIN_MO2_PROFILE"];
    CHECK([profile.selectedItem.title containsString:@"Default"]);
    CHECK(ui.mods.count==2 && [ui.mods[0][@"name"] isEqual:@"Low"] && [ui.mods[1][@"name"] isEqual:@"High"]);
    CHECK([ui.chooseModsButton.title isEqual:@"Select…"] && [ui.createModsButton.title isEqual:@"Create New…"]);
    CHECK([ui.chooseModsButton isDescendantOf:ui.cachedPages[@"Settings"]]);
    CHECK([ui.chooseGameButton isDescendantOf:ui.cachedPages[@"Settings"]]);
    CHECK([ui.chooseGameButton.title isEqual:@"Change…"]);
    CHECK([ui.gameDirectoryPath.toolTip isEqual:test_root]);
    CHECK(ui.chooseGameButton.action==@selector(chooseGameDirectory:));
    CHECK(ui.chooseModsButton.action==@selector(chooseModsDirectory:));
    CHECK([ui.modsDirectoryPath.stringValue isEqual:instance.stringByAbbreviatingWithTildeInPath]);
    CHECK([ui.chooseModsButton.toolTip isEqual:instance]);
    CHECK(((NSTextField*)ui.controls[@"DARWIN_MO2_INSTANCE"]).superview==nil);
    CHECK(![ui.mods[0][@"enabled"] boolValue] && [ui.mods[1][@"enabled"] boolValue] && [ui.mods[1][@"priority"] isEqual:@"2"]);
    CHECK([ui.modEnabledCount.stringValue isEqual:@"Enabled: 1 / 2"]);
    CHECK([ui tableView:ui.modsTable shouldSelectRow:0]);
    CHECK([ui.modsTable.tableColumns[1].title isEqual:@"#"] && [ui.modsTable.tableColumns[1].headerToolTip isEqual:@"Priority"]);
    CHECK([ui.modsTable.tableColumns[3].identifier isEqual:@"patches"]);
    CHECK([ui.modsTable.tableColumns[4].title isEqual:@"Name"]);
    NSMenuItem* fitColumns=[ui.modsTable.headerView.menu itemWithTitle:@"Fit column size to contents"];
    CHECK(fitColumns && fitColumns.state==NSControlStateValueOff);
    CHECK(fitColumns.action==@selector(toggleFitColumnsToContents:) && fitColumns.target!=nil);
    CHECK([ui.modsTable tableColumnWithIdentifier:@"content"]==nil && !ui.fullColorSeparators);
    CHECK(ui.modsTable.enclosingScrollView.hasVerticalScroller);
    // Filtering preserves profile identity, including hidden gaps and separator records.
    write([instance stringByAppendingPathComponent:@"profiles/Presentation/modlist.txt"],
        @"+High\n-Low\n-CORE FIXES_separator\n");
    write([instance stringByAppendingPathComponent:@"mods/Low/meta.ini"],
        @"[General]\ninstallationFile=Hidden_mod_with_an_exceptionally_long_archive_filename_that_must_not_size_a_filtered_or_collapsed_table.7z\n");
    write([instance stringByAppendingPathComponent:@"mods/High/meta.ini"],
        @"[General]\nversion=1.2\nmodid=42\nnotes=Lighting fix\n[Other]\nversion=wrong\n");
    [ui reloadModsWithProfile:@"Presentation"];
    CHECK(ui.visibleModIndexes.count==3);
    CHECK([ui tableView:ui.modsTable heightOfRow:0]==MAX(28.0, ui.modTextSize.selectedItem.tag+14));
    CHECK(![ui tableView:ui.modsTable shouldSelectRow:0]);
    XRModSeparatorRow* section=(XRModSeparatorRow*)[ui tableView:ui.modsTable rowViewForRow:0];
    CHECK([section.title isEqual:@"CORE FIXES"]);
    section.frame=NSMakeRect(0,0,700,[ui tableView:ui.modsTable heightOfRow:0]);
    [section layout];
    CHECK(fabs(NSMidY(section.titleLabel.frame)-NSMidY(section.bounds))<=0.5);
    CHECK([ui tableView:ui.modsTable viewForTableColumn:ui.modsTable.tableColumns[0] row:0]==nil);
    CHECK([ui.mods[2][@"metadata"][@"version"] isEqual:@"1.2"]);
    CHECK([ui.mods[2][@"metadata"][@"modid"] isEqual:@"42"]);
    // Cached metadata is reread when meta.ini changes.
    write([instance stringByAppendingPathComponent:@"mods/High/meta.ini"], @"[General]\nversion=1.30\nmodid=42\nnotes=Lighting fix\n");
    [ui updateModRows];
    CHECK([ui.mods[2][@"metadata"][@"version"] isEqual:@"1.30"]);
    // Content fitting respects the details-pane budget when constrained, and
    // keeps measured content widths without stretching Name at wider sizes.
    [ui.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:[ui sidebarRowForPageIndex:1]] byExtendingSelection:NO];
    [ui.panel.contentView layoutSubtreeIfNeeded];
    NSMenuItem* fitVersion=[ui.modsTable.headerView.menu itemWithTitle:@"Version"];
    NSMenuItem* fitInstallation=[ui.modsTable.headerView.menu itemWithTitle:@"Installation file"];
    [ui toggleModColumn:fitVersion]; [ui toggleModColumn:fitInstallation];
    [ui.panel setContentSize:NSMakeSize(1300,800)]; [ui.panel.contentView layoutSubtreeIfNeeded];
    CHECK([NSApp sendAction:fitColumns.action to:fitColumns.target from:fitColumns]);
    [ui fitModColumns];
    NSTableColumn* contentNameColumn=[ui.modsTable tableColumnWithIdentifier:@"name"];
    NSTableColumn* contentVersionColumn=[ui.modsTable tableColumnWithIdentifier:@"version"];
    NSTableColumn* contentInstallationColumn=[ui.modsTable tableColumnWithIdentifier:@"installationfile"];
    CGFloat clampedInstallationWidth=contentInstallationColumn.width;
    [ui.panel setContentSize:NSMakeSize(1900,800)]; [ui.panel.contentView layoutSubtreeIfNeeded];
    [ui fitModColumns];
    CHECK(contentInstallationColumn.width>clampedInstallationWidth+50);
    NSArray* fitted=@[@(contentNameColumn.width),@(contentVersionColumn.width),@(contentInstallationColumn.width)];
    [ui.panel setContentSize:NSMakeSize(2200,800)]; [ui.panel.contentView layoutSubtreeIfNeeded];
    [ui fitModColumns];
    CHECK(fabs(contentNameColumn.width-[fitted[0] doubleValue])<1);
    CHECK(fabs(contentVersionColumn.width-[fitted[1] doubleValue])<1);
    CHECK(fabs(contentInstallationColumn.width-[fitted[2] doubleValue])<1);
    // Filtering and collapsing immediately invalidate fitted metrics; hidden
    // rows must not keep their long values in the visible column widths.
    CGFloat allInstallationWidth=contentInstallationColumn.width;
    ui.modFilter.stringValue=@"High"; [ui filterMods:nil];
    CHECK(ui.visibleModIndexes.count==2 && contentInstallationColumn.width<allInstallationWidth/2);
    ui.modFilter.stringValue=@""; [ui filterMods:nil];
    CHECK(fabs(contentInstallationColumn.width-allInstallationWidth)<1);
    XRModSeparatorRow* fittedSection=(XRModSeparatorRow*)[ui tableView:ui.modsTable rowViewForRow:0];
    [ui toggleSeparator:fittedSection];
    CHECK(ui.visibleModIndexes.count==1 && contentInstallationColumn.width<allInstallationWidth/2);
    [ui toggleSeparator:fittedSection];
    CHECK(ui.visibleModIndexes.count==3 && fabs(contentInstallationColumn.width-allInstallationWidth)<1);
    [NSFileManager.defaultManager removeItemAtPath:[instance stringByAppendingPathComponent:@"mods/Low/meta.ini"] error:nil];
    [ui updateModRows];
    CHECK([NSApp sendAction:fitColumns.action to:fitColumns.target from:fitColumns]);
    [ui toggleModColumn:fitVersion]; [ui toggleModColumn:fitInstallation];
    ui.hideDisabledMods.state=NSControlStateValueOn; [ui filterMods:nil];
    CHECK(ui.visibleModIndexes.count==2 && [ui modIndexForRow:1]==2);
    NSView* enabledCell=[ui tableView:ui.modsTable viewForTableColumn:ui.modsTable.tableColumns[0] row:1];
    NSButton* filtered=nil; for(NSView* sub in enabledCell.subviews) if([sub isKindOfClass:NSButton.class]) filtered=(NSButton*)sub;
    CHECK(filtered.tag==2); [ui toggleMod:filtered];
    CHECK(!ui.modSession->document.rows()[2].enabled && !ui.modSession->document.rows()[1].enabled);
    CHECK(ui.visibleModIndexes.count==0);
    [ui revertMods:nil];
    ui.hideDisabledMods.state=NSControlStateValueOff;
    ui.modFilter.stringValue=@"LIGHTING";
    [ui controlTextDidChange:[NSNotification notificationWithName:NSControlTextDidChangeNotification object:ui.modFilter]];
    CHECK(ui.visibleModIndexes.count==2 && [ui modIndexForRow:1]==2);
    ui.modFilter.stringValue=@"core fixes"; [ui filterMods:nil];
    CHECK(ui.visibleModIndexes.count==3);
    ui.modFilter.stringValue=@"absent query"; [ui filterMods:nil]; CHECK(ui.visibleModIndexes.count==0);
    ui.modFilter.stringValue=@""; [ui filterMods:nil];
    [ui.modTextSize selectItemAtIndex:3]; [ui modTextSizeChanged:nil];
    CHECK(ui.modsTable.rowHeight==30);
    NSTableCellView* large=(NSTableCellView*)[ui tableView:ui.modsTable viewForTableColumn:ui.modsTable.tableColumns[3] row:2];
    CHECK(large.textField.font.pointSize==18);
    [ui.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:[ui sidebarRowForPageIndex:1]] byExtendingSelection:NO];
    [ui.panel.contentView layoutSubtreeIfNeeded];
    NSMenuItem* versionItem=[ui.modsTable.headerView.menu itemWithTitle:@"Version"];
    CHECK([ui.modsTable tableColumnWithIdentifier:@"version"].hidden);
    [ui toggleModColumn:versionItem]; CHECK(![ui.modsTable tableColumnWithIdentifier:@"version"].hidden);
    [ui toggleModColumn:versionItem]; CHECK([ui.modsTable tableColumnWithIdentifier:@"version"].hidden);
    for (NSString* reqId in @[@"enabled", @"priority", @"conflicts", @"name"]) {
        NSInteger colIdx = [ui.modsTable columnWithIdentifier:reqId];
        NSMenuItem* required = nil;
        for (NSMenuItem* item in ui.modsTable.headerView.menu.itemArray)
            if ([item.representedObject isEqual:reqId]) required = item;
        CHECK(required && !required.enabled);
        [ui toggleModColumn:required]; CHECK(!ui.modsTable.tableColumns[colIdx].hidden);
    }
    CHECK([ui.modsTable tableColumnWithIdentifier:@"modid"]==nil);
    CHECK([ui.modsTable tableColumnWithIdentifier:@"category"]==nil);
    CHECK([ui.modsTable tableColumnWithIdentifier:@"newestversion"]==nil);
    [ui.modTextSize selectItemAtIndex:1]; [ui modTextSizeChanged:nil];
    write([instance stringByAppendingPathComponent:@"profiles/FilteredOrder/modlist.txt"],@"+High\n-Low\n+Middle\n");
    write([instance stringByAppendingPathComponent:@"mods/Middle/gamedata/configs/m.ltx"],@"middle");
    [ui reloadModsWithProfile:@"FilteredOrder"];
    ui.hideDisabledMods.state=NSControlStateValueOn; [ui filterMods:nil];
    CHECK([ui modIndexForRow:0]==0 && [ui modIndexForRow:1]==2);
    [ui.modsTable selectRowIndexes:[NSIndexSet indexSetWithIndex:1] byExtendingSelection:NO];
    NSButton* filteredMove=[NSButton new]; filteredMove.tag=-1; [ui moveMod:filteredMove];
    CHECK(ui.modSession->document.rows()[0].name=="High");
    CHECK(ui.modSession->document.rows()[1].name=="Middle");
    CHECK(ui.modSession->document.rows()[2].name=="Low");
    [ui revertMods:nil];
    ui.hideDisabledMods.state=NSControlStateValueOff;
    [NSFileManager.defaultManager removeItemAtPath:[instance stringByAppendingPathComponent:@"mods/Middle"] error:nil];
    [ui reloadModsWithProfile:@"Default"];
    ui.modFilter.stringValue=@"persist me";
    ui.hideDisabledMods.state=NSControlStateValueOn;
    [ui.modTextSize selectItemAtIndex:2];
    [ui toggleModColumn:versionItem];
    [ui.modsTable tableColumnWithIdentifier:@"version"].width=300;
    [ui.modsTable moveColumn:0 toColumn:2];
    [ui saveModView];
    LauncherCoordinator* restored=[LauncherCoordinator new];
    [restored build]; [restored loadControls];
    CHECK([restored.modFilter.stringValue isEqual:@"persist me"]);
    CHECK(restored.hideDisabledMods.state==NSControlStateValueOff);
    CHECK([[[restored forwardingTargetForSelector:NSSelectorFromString(@"enabledFilter")] valueForKey:@"enabledFilter"] indexOfSelectedItem]==1);
    CHECK(restored.modTextSize.selectedItem.tag==15);
    CHECK(![restored.modsTable tableColumnWithIdentifier:@"version"].hidden);
    CHECK([restored.modsTable.tableColumns[2].identifier isEqual:@"enabled"]);
    CHECK(fabs([restored.modsTable tableColumnWithIdentifier:@"version"].width-300)<1);
    CHECK(![restored.modsTable tableColumnWithIdentifier:@"enabled"].hidden);
    [restored.panel orderOut:nil];
    if(restored.modSession->scanCancel)*restored.modSession->scanCancel=true;
    [view_preferences removeAllObjects];
    ui.modFilter.stringValue=@""; ui.hideDisabledMods.state=NSControlStateValueOff;
    [ui.modTextSize selectItemAtIndex:1];
    [ui.modsTable moveColumn:2 toColumn:0];
    [ui.modsTable tableColumnWithIdentifier:@"version"].width=230;
    [ui toggleModColumn:versionItem];
    [ui filterMods:nil];
    // Each controller edit is written at once through the production transaction.
    NSString* defaultProfile=[instance stringByAppendingPathComponent:@"profiles/Default/modlist.txt"];
    auto profileText=^NSString*{return [NSString stringWithContentsOfFile:defaultProfile encoding:NSUTF8StringEncoding error:nil];};
    auto enabledButton=^NSButton*(NSInteger row){
        NSView* cell=[ui tableView:ui.modsTable viewForTableColumn:ui.modsTable.tableColumns[0] row:row];
        for(NSView* sub in cell.subviews) if([sub isKindOfClass:NSButton.class]) return (NSButton*)sub;
        return nil;
    };
    NSButton* activation=enabledButton(0);
    CHECK(activation.enabled && activation.state==NSControlStateValueOff);
    NSButton* highControl=enabledButton(1);
    CHECK(highControl.state==NSControlStateValueOn);
    IMP oldModal=method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),imp_implementationWithBlock(^NSInteger(id alert){return NSAlertFirstButtonReturn;}));
    [ui toggleMod:activation];
    CHECK(!ui.modSession->document.dirty() && [ui.mods[0][@"enabled"] boolValue]);
    CHECK([profileText() isEqual:@"+High\n+Low\n"]);
    // A refused write (selection overridden externally) reloads, so the list matches disk.
    setenv("DARWIN_MO2_PROFILE","Other",1);
    [ui toggleMod:activation];
    CHECK(!ui.modSession->document.dirty() && [profileText() isEqual:@"+High\n+Low\n"]);
    unsetenv("DARWIN_MO2_PROFILE");
    [ui reloadModsWithProfile:@""];
    CHECK([ui.mods[0][@"name"] isEqual:@"Low"] && [ui.mods[0][@"enabled"] boolValue]);
    [ui.modsTable selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
    NSButton* move=[NSButton new];move.tag=1;[ui moveMod:move];
    CHECK([ui.mods[1][@"name"] isEqual:@"Low"] && [profileText() isEqual:@"+Low\n+High\n"] && !ui.modSession->document.dirty());
    NSButton* back=[NSButton new];back.tag=-1;[ui moveMod:back];
    CHECK([ui.mods[0][@"name"] isEqual:@"Low"] && [profileText() isEqual:@"+High\n+Low\n"]);
    method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),oldModal);
    [view_preferences removeAllObjects];
    // Launcher discovery registers quiet manual folders disabled at the visual bottom;
    // it writes immediately like every other edit.
    NSString* manual=[instance stringByAppendingPathComponent:@"mods/Manual"];
    write([manual stringByAppendingPathComponent:@"gamedata/a.ltx"],@"a");
    [NSFileManager.defaultManager setAttributes:@{NSFileModificationDate:[NSDate dateWithTimeIntervalSinceNow:-60]} ofItemAtPath:manual error:nil];
    [ui.panel orderFront:nil];
    NSString* defaultList=[instance stringByAppendingPathComponent:@"profiles/Default/modlist.txt"];
    [ui discoverMods];
    CHECK([[NSString stringWithContentsOfFile:defaultList encoding:NSUTF8StringEncoding error:nil] isEqual:@"-Manual\n+High\n+Low\n"]);
    CHECK([ui.mods.lastObject[@"name"] isEqual:@"Manual"] && ![ui.mods.lastObject[@"enabled"] boolValue] && !ui.mods.lastObject[@"unlisted"]);
    CHECK([NSFileManager.defaultManager fileExistsAtPath:[manual stringByAppendingPathComponent:@"meta.ini"]]);
    [ui discoverMods];CHECK(!ui.modSession->document.dirty());
    [ui.panel orderOut:nil];[NSFileManager.defaultManager removeItemAtPath:manual error:nil];
    // External removal prunes disabled entries only, preserving separators and
    // missing enabled entries (which still block Play), with a byte-exact backup.
    {
        NSString* bytes=@"# retained\r\n-MissingOff\r\n+MissingOn\r\n-Empty_separator\r\n+High\r\n+Low\r\n";
        write(defaultList,bytes);
        [ui reloadModsWithProfile:@""];
        [ui.panel orderFront:nil];
        [ui discoverMods];
        CHECK([profileText() isEqual:@"# retained\r\n+MissingOn\r\n-Empty_separator\r\n+High\r\n+Low\r\n"]);
        CHECK([[NSString stringWithContentsOfFile:[defaultList stringByAppendingString:@".native-backup"] encoding:NSUTF8StringEncoding error:nil] isEqual:bytes]);
        CHECK(ui.modsError.length && !ui.modSession->document.dirty());
        IMP missingModal=method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),imp_implementationWithBlock(^NSInteger(id alert){return NSAlertFirstButtonReturn;}));
        CHECK(![ui persist]);
        method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),missingModal);
        NSString* pruned=profileText();
        [ui discoverMods];CHECK([profileText() isEqual:pruned]);
        // A backup failure must leave disk intact and drop the unsaved cleanup.
        NSString* backup=[defaultList stringByAppendingString:@".native-backup"];
        [NSFileManager.defaultManager removeItemAtPath:backup error:nil];
        [NSFileManager.defaultManager createDirectoryAtPath:backup withIntermediateDirectories:NO attributes:nil error:nil];
        write(defaultList,bytes);
        [ui reloadModsWithProfile:@""];[ui discoverMods];
        CHECK([profileText() isEqual:bytes] && !ui.modSession->document.dirty());
        CHECK([ui.modsStatus.stringValue containsString:@"Cannot reconcile"]);
        [NSFileManager.defaultManager removeItemAtPath:backup error:nil];
        [ui.panel orderOut:nil];
        write(defaultList,@"+High\n+Low\n");[ui reloadModsWithProfile:@""];
    }
    // Status and search filters include only sections with matching mods.
    {
        write([instance stringByAppendingPathComponent:@"profiles/Sections/modlist.txt"],
            @"-Empty_separator\n-Low\n-Off_separator\n+High\n");
        [ui reloadModsWithProfile:@"Sections"];
        BOOL wasHidden=ui.hideDisabledMods.state==NSControlStateValueOn;
        ui.hideDisabledMods.state=NSControlStateValueOn;ui.modFilter.stringValue=@"";[ui filterMods:nil];
        CHECK([ui.visibleModIndexes isEqual:@[@0]]);
        ui.modFilter.stringValue=@"High";[ui filterMods:nil];
        CHECK([ui.visibleModIndexes isEqual:(@[@0])]);
        ui.modFilter.stringValue=@"";ui.hideDisabledMods.state=wasHidden?NSControlStateValueOn:NSControlStateValueOff;
        [ui reloadModsWithProfile:@""];[view_preferences removeAllObjects];
    }
    // Stage 2: double-click, details, ignore patterns, delete to Trash.
    {
        __block NSURL* opened=nil;__block NSArray* revealed=nil;__block NSString* trashed=nil;__block BOOL trashOK=YES;
        IMP oldOpen=method_setImplementation(class_getInstanceMethod(NSWorkspace.class,@selector(openURL:)),imp_implementationWithBlock(^BOOL(id ws,NSURL* url){opened=url;return YES;}));
        IMP oldReveal=method_setImplementation(class_getInstanceMethod(NSWorkspace.class,@selector(activateFileViewerSelectingURLs:)),imp_implementationWithBlock(^(id ws,NSArray* urls){revealed=urls;}));
        IMP oldTrash=method_setImplementation(class_getInstanceMethod(ModlistPageController.class,@selector(trashModAtPath:error:)),imp_implementationWithBlock(^BOOL(id c,NSString* path,NSError** e){
            if(!trashOK)return NO; trashed=path; return [NSFileManager.defaultManager removeItemAtPath:path error:nil];}));
        __block NSInteger modalAnswer=NSAlertFirstButtonReturn;
        IMP oldModal2=method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),imp_implementationWithBlock(^NSInteger(id alert){return modalAnswer;}));
        NSString* list=[instance stringByAppendingPathComponent:@"profiles/Default/modlist.txt"];
        write(list,@"+High\n+Low\n");
        write([instance stringByAppendingPathComponent:@"mods/Low/readme.txt"],@"low");
        write([instance stringByAppendingPathComponent:@"mods/High/readme.txt"],@"high");
        write([instance stringByAppendingPathComponent:@"mods/Low/.DS_Store"],@"ignored");
        write([instance stringByAppendingPathComponent:@"mods/Low/gamedata/.ds_store"],@"ignored");
        write([instance stringByAppendingPathComponent:@"mods/Low/fomod/install.xml"],@"installer");
        [ui reloadModsWithProfile:@""];
        // Separator-free fixture: row 0 is Low (lower priority), row 1 is High.
        CHECK([ui.mods[0][@"name"] isEqual:@"Low"]);
        CHECK(![ui.modsTable tableColumnWithIdentifier:@"patches"].hidden);
        CHECK(ui.modsTable.doubleAction==NULL);
        [ui.modsTable selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
        [ui openModFolder:nil];CHECK(revealed.count==1 && [[revealed[0] path] hasSuffix:@"mods/Low"]);
        // Selecting a mod tints overlapping mods (green: overrides it, orange: overridden) and marks them.
        for(int i=0;i<200 && !ui.mods[0][@"peers"];++i)[NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        [ui.modsTable selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
        CHECK([ui.modHighlights[@"High"] isEqual:NSColor.systemGreenColor] && ui.modHighlights.count==1);
        CHECK(ui.modMarkers.markers.count==2);
        XRModTintRow* tinted=(XRModTintRow*)[ui.modsTable rowViewAtRow:1 makeIfNecessary:YES];
        CHECK([tinted isKindOfClass:XRModTintRow.class] && [tinted.tint isEqual:NSColor.systemGreenColor]);
        [ui.modsTable selectRowIndexes:[NSIndexSet indexSetWithIndex:1] byExtendingSelection:NO];
        CHECK([ui.modHighlights[@"Low"] isEqual:NSColor.systemOrangeColor]);
        [ui.modsTable deselectAll:nil];CHECK(!ui.modHighlights.count && !ui.modMarkers.markers.count);
        [ui.modsTable selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
        [ui setModDetailsVisible:YES];
        CHECK(!ui.modDetailsPane.hidden && [view_preferences[@"ModlistView"][@"details"] boolValue]);
        // A dragged divider holds through relayout, window resizes and hide/show, and is saved.
        [ui.pages selectTabViewItemAtIndex:1];
        [ui.panel setContentSize:NSMakeSize(1400,800)];[ui.panel.contentView layoutSubtreeIfNeeded];
        ui.modDetailsWidth=320;[ui applyModDetailsWidth];
        CHECK(fabs(NSWidth(ui.modDetailsPane.frame)-320)<2);
        CGFloat total=NSWidth(ui.modSplit.bounds);
        // Simulate a user drag: AppKit asks the delegate to constrain each drag position.
        CGFloat dragged=[ui splitView:ui.modSplit constrainSplitPosition:total-450-ui.modSplit.dividerThickness ofSubviewAt:0];
        [ui.modSplit setPosition:dragged ofDividerAtIndex:0];
        [ui.panel.contentView layoutSubtreeIfNeeded];
        [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.4]];
        CHECK(fabs(NSWidth(ui.modDetailsPane.frame)-450)<2);
        CHECK(fabs([view_preferences[@"ModlistView"][@"detailsWidth"] doubleValue]-450)<2);
        // A drag that would leave the list under 280 pt stops there.
        CHECK(fabs([ui splitView:ui.modSplit constrainSplitPosition:100 ofSubviewAt:0]-(280))<1);
        ui.modDetailsWidth=450;
        [ui.panel setContentSize:NSMakeSize(1700,800)];[ui.panel.contentView layoutSubtreeIfNeeded];
        CHECK(fabs(NSWidth(ui.modDetailsPane.frame)-450)<2);
        // The toolbar button tracks divider collapse and the saved Details state.
        CHECK(ui.modDetailsButton.action==@selector(toggleModDetails:) && [ui.modDetailsButton.toolTip isEqual:@"Hide details"]);
        [ui toggleModDetails:ui.modDetailsButton];CHECK(ui.modDetailsPane.hidden && ![view_preferences[@"ModlistView"][@"details"] boolValue]);
        [ui toggleModDetails:ui.modDetailsButton];CHECK(!ui.modDetailsPane.hidden && fabs(NSWidth(ui.modDetailsPane.frame)-450)<2);
        CHECK([ui splitView:ui.modSplit canCollapseSubview:ui.modDetailsPane] && [ui splitView:ui.modSplit shouldCollapseSubview:ui.modDetailsPane forDoubleClickOnDividerAtIndex:0]);
        ui.modDetailsPane.hidden=YES;[NSNotificationCenter.defaultCenter postNotificationName:NSSplitViewDidResizeSubviewsNotification object:ui.modSplit];
        CHECK(![view_preferences[@"ModlistView"][@"details"] boolValue] && [ui.modDetailsButton.toolTip isEqual:@"Show details"]);
        [ui setModDetailsVisible:YES];[ui.panel.contentView layoutSubtreeIfNeeded];
        // Narrow layouts keep Name readable and preserve configured columns in the header and preferences.
        [ui setModDetailsVisible:NO];
        [ui.panel setContentSize:NSMakeSize(1040,680)]; [ui.panel.contentView layoutSubtreeIfNeeded];
        NSTableColumn* name=[ui.modsTable tableColumnWithIdentifier:@"name"];
        NSTableColumn* content=[ui.modsTable tableColumnWithIdentifier:@"content"];
        NSTableColumn* version=[ui.modsTable tableColumnWithIdentifier:@"version"];
        NSTableColumn* patches=[ui.modsTable tableColumnWithIdentifier:@"patches"];
        NSMenuItem* patchesItem=[ui.modsTable.headerView.menu itemWithTitle:@"Patches"];
        [ui setModDetailsVisible:YES]; [ui.panel.contentView layoutSubtreeIfNeeded];
        CHECK(name.width>=160 && patches.hidden && version.hidden && patchesItem.state==NSControlStateValueOn);
        [ui saveModView];
        CHECK(![view_preferences[@"ModlistView"][@"hidden"] containsObject:@"patches"]);
        [ui toggleModColumn:patchesItem];
        CHECK(patches.hidden && patchesItem.state==NSControlStateValueOff);
        [ui toggleModColumn:patchesItem];
        CHECK(patches.hidden && patchesItem.state==NSControlStateValueOn);
        [ui.panel setContentSize:NSMakeSize(900,600)]; [ui.panel.contentView layoutSubtreeIfNeeded];
        CHECK(name.width>=160 && !name.hidden);
        [ui.panel setContentSize:NSMakeSize(1700,800)]; [ui.panel.contentView layoutSubtreeIfNeeded];
        CHECK(content==nil && version!=nil && patches!=nil);
        [ui setModDetailsVisible:NO]; [ui.panel.contentView layoutSubtreeIfNeeded];
        CHECK(content==nil && version!=nil && patches!=nil);
        [ui setModDetailsVisible:YES];[ui.panel.contentView layoutSubtreeIfNeeded];
        CHECK(fabs(NSWidth(ui.modDetailsPane.frame)-450)<2);
        for(int i=0;i<200 && !ui.modDetailTree.count;++i)[NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        ModlistPageController* detailsPage=ui.pageControllers[2];
        NSSearchField* fileSearch=detailsPage.fileSearch;
        NSOutlineView* files=detailsPage.filesOutline;
        for(int i=0;i<200 && !fileSearch.enabled;++i)
            [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        CHECK(fileSearch.enabled && ((NSStackView*)ui.modDetailsPane).arrangedSubviews.count==3);
        NSInteger unfilteredRows=files.numberOfRows;
        fileSearch.stringValue=@".ds_store"; [detailsPage filterModFiles:fileSearch];
        CHECK(files.numberOfRows==1 && [[files itemAtRow:0][@"title"] isEqual:@"No matching files"]);
        fileSearch.stringValue=@"configs/a.ltx"; [detailsPage filterModFiles:fileSearch];
        CHECK(files.numberOfRows==3 && [[files itemAtRow:2][@"relative"] isEqual:@"gamedata/configs/a.ltx"]);
        fileSearch.stringValue=@""; [detailsPage filterModFiles:fileSearch];
        CHECK(files.numberOfRows==unfilteredRows);
        // Root readme files are not game files; only the gamedata overlap is grouped under its winner.
        CHECK([ui.modDetailsTitle.stringValue hasPrefix:@"Low"]);
        CHECK(!ui.modDetailsSummary.hidden);
        CHECK(ui.modDetailTree.count==1 && [ui.modDetailTree[0][@"title"] isEqual:@"Overridden by"]);
        NSDictionary* winner=ui.modDetailTree[0][@"children"][0];
        CHECK([winner[@"title"] isEqual:@"High — 1 file"] && [winner[@"children"][0][@"title"] isEqual:@"gamedata/configs/a.ltx"]);
        CHECK([winner[@"children"][0][@"identical"] boolValue] &&
              [winner[@"children"][0][@"relative"] isEqual:@"gamedata/configs/a.ltx"]);
        [ui.modDetailsOutline expandItem:winner];
        NSInteger conflictRow=[ui.modDetailsOutline rowForItem:winner[@"children"][0]];
        [ui.modDetailsOutline selectRowIndexes:[NSIndexSet indexSetWithIndex:conflictRow] byExtendingSelection:NO];
        NSTableCellView* conflictCell=(NSTableCellView*)[ui outlineView:ui.modDetailsOutline viewForTableColumn:nil item:winner[@"children"][0]];
        BOOL identicalBadge=NO;for(NSView* sub in conflictCell.subviews)
            if([sub isKindOfClass:NSTextField.class] && [((NSTextField*)sub).stringValue isEqual:@"Identical"]) identicalBadge=YES;
        CHECK(identicalBadge && [conflictCell.toolTip containsString:@"Identical to High"]);
        for(NSString* title in @[@"Go to Mod",@"View text…",@"Show in Finder",@"Copy Relative Path",@"Hide",@"Rename…",@"Delete…"])
            CHECK([ui.modDetailsOutline.menu itemWithTitle:title]);
        ui.modDetailTabPicker.selectedSegment=1; [ui modDetailTabChanged:nil];
        [ui revealModFile:nil];CHECK(revealed.count==1 && [[revealed[0] path] hasPrefix:[instance stringByAppendingPathComponent:@"mods/Low"]]);
        [view_preferences removeObjectForKey:@"ModConflictIgnore"];
        CHECK([ui.ignorePatterns isEqual:@[@".DS_Store"]]);
        NSArray* ignores=@[@"a.ltx", @"fomod/*"];
        [ui setIgnorePatterns:ignores];
        CHECK([ui.ignorePatterns isEqual:ignores]);
        [ui updateModDetails];
        for(int i=0;i<200 && ![ui.modDetailsSummary.stringValue isEqual:@"No overlapping game files."];++i)
            [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        CHECK([ui.modDetailsSummary.stringValue isEqual:@"No overlapping game files."] && !ui.modDetailTree.count);
        for(int i=0;i<200 && !fileSearch.enabled;++i)
            [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        fileSearch.stringValue=@"install.xml"; [detailsPage filterModFiles:fileSearch];
        CHECK(files.numberOfRows==1 && [[files itemAtRow:0][@"title"] isEqual:@"No matching files"]);
        [ui setIgnorePatterns:@[]];
        CHECK([ui.ignorePatterns isEqual:@[]] && [view_preferences[@"ModConflictIgnore"] isEqual:@[]]);
        fileSearch.stringValue=@"";
        [detailsPage filterModFiles:fileSearch];
        // Cancel leaves everything; a failed trash changes nothing; success trashes then saves.
        [ui.modsTable selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
        modalAnswer=NSAlertSecondButtonReturn;[ui deleteMod:nil];
        CHECK(!trashed && [[NSString stringWithContentsOfFile:list encoding:NSUTF8StringEncoding error:nil] isEqual:@"+High\n+Low\n"]);
        modalAnswer=NSAlertFirstButtonReturn;trashOK=NO;[ui deleteMod:nil];
        CHECK(!trashed && [NSFileManager.defaultManager fileExistsAtPath:[instance stringByAppendingPathComponent:@"mods/Low"]]);
        trashOK=YES;[ui deleteMod:nil];
        CHECK([trashed hasSuffix:@"mods/Low"]);
        CHECK([[NSString stringWithContentsOfFile:list encoding:NSUTF8StringEncoding error:nil] isEqual:@"+High\n"]);
        CHECK(ui.mods.count==1 && [ui.mods[0][@"name"] isEqual:@"High"]);
        CHECK([[NSString stringWithContentsOfFile:[instance stringByAppendingPathComponent:@"profiles/Other/modlist.txt"] encoding:NSUTF8StringEncoding error:nil] isEqual:@"+Low\n+High\n"]);
        NSMenuItem* activationItem=[ui.modsTable.menu itemWithTitle:@"Enable"];
        CHECK(activationItem.action==@selector(setContextModsEnabled:));
        CHECK(![ui respondsToSelector:NSSelectorFromString(@"openMO2:")]);
        method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),oldModal2);
        method_setImplementation(class_getInstanceMethod(ModlistPageController.class,@selector(trashModAtPath:error:)),oldTrash);
        method_setImplementation(class_getInstanceMethod(NSWorkspace.class,@selector(activateFileViewerSelectingURLs:)),oldReveal);
        method_setImplementation(class_getInstanceMethod(NSWorkspace.class,@selector(openURL:)),oldOpen);
        write([instance stringByAppendingPathComponent:@"mods/Low/gamedata/configs/a.ltx"],@"low");
        [NSFileManager.defaultManager removeItemAtPath:[instance stringByAppendingPathComponent:@"mods/High/readme.txt"] error:nil];
        [ui setModDetailsVisible:NO];CHECK(ui.modDetailsPane.hidden);
        [view_preferences removeAllObjects];
    }
    write([instance stringByAppendingPathComponent:@"mods/Neutral/gamedata/configs/neutral.ltx"],@"neutral");
    write([instance stringByAppendingPathComponent:@"profiles/Default/modlist.txt"],@"+Neutral\n+High\n+Low\n");
    [ui reloadModsWithProfile:@""];
    for(int i=0;i<300 && [ui.mods[0][@"conflict"] isEqual:@"Scanning…"];++i)
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
    CHECK(ui.visibleModIndexes.count==3);
    CHECK([ui.modEnabledCount.stringValue isEqual:@"Enabled: 3 / 3"]);
    [ui.modsTable deselectAll:nil];
    ui.modFilter.stringValue=@"Low"; [ui filterMods:ui.modFilter];
    [ui.modsTable selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
    CHECK(!ui.modConflictAnchor && ui.visibleModIndexes.count==1);
    CHECK(ui.modHighlights.count==1); // ordinary selection still highlights peers
    ui.modConflictOptionHeld=YES;
    CHECK([ui.modConflictAnchor isEqual:@"Low"] && ui.visibleModIndexes.count==1);
    CHECK([ui.modFilter.stringValue isEqual:@"Low"]);
    ui.modConflictOptionHeld=NO;
    CHECK(!ui.modConflictAnchor && ui.visibleModIndexes.count==1);
    ui.modFilter.stringValue=@""; [ui filterMods:ui.modFilter];
    CHECK(ui.visibleModIndexes.count==3);
    [ui.modsTable selectRowIndexes:[NSIndexSet indexSetWithIndex:1] byExtendingSelection:NO];
    CHECK(ui.visibleModIndexes.count==3 && !ui.modConflictAnchor);
    ui.modConflictOptionHeld=YES; CHECK(ui.visibleModIndexes.count==2);
    [ui windowDidResignKey:nil]; CHECK(ui.visibleModIndexes.count==3 && !ui.modConflictOptionHeld);
    ui.modConflictOptionHeld=YES; CHECK(ui.visibleModIndexes.count==2);
    ui.modConflictOptionHeld=NO; CHECK(ui.visibleModIndexes.count==3);
    [ui.modsTable deselectAll:nil]; CHECK(ui.visibleModIndexes.count==3);
    [NSFileManager.defaultManager removeItemAtPath:[instance stringByAppendingPathComponent:@"mods/Neutral"] error:nil];
    write([instance stringByAppendingPathComponent:@"profiles/Default/modlist.txt"],@"+High\n-Low\n");[ui reloadModsWithProfile:@""];

    [ui applyValue:@"Other" toControl:profile]; [ui modProfileChanged:profile];
    CHECK([profile.selectedItem.representedObject isEqual:@"Other"]);
    CHECK([ui.mods[0][@"name"] isEqual:@"High"] && [ui.mods[1][@"name"] isEqual:@"Low"] && [ui.mods[1][@"priority"] isEqual:@"2"]);
    CHECK([ui persist]);
    CHECK([persisted[@"DARWIN_MO2_PROFILE"] isEqual:@"Other"]);
    CHECK([[NSString stringWithContentsOfFile:ini encoding:NSUTF8StringEncoding error:nil] isEqual:original]);
    [ui applyValue:@"1" toControl:ui.controls[@"DXMT_DXGI_FORCESDR"]]; [ui resetDisplay:nil];
    CHECK([[ui valueOfControl:ui.controls[@"DXMT_DXGI_FORCESDR"]] length]==0);
    CHECK([((NSTextField*)ui.controls[@"DARWIN_MO2_INSTANCE"]).stringValue isEqual:instance]);
    CHECK([profile.selectedItem.representedObject isEqual:@"Other"]);
    [ui applyValue:@"Default" toControl:profile]; [ui modProfileChanged:profile];
    CHECK([profile.selectedItem.title containsString:@"Default"]);
    ((NSTextField*)ui.controls[@"DARWIN_MO2_INSTANCE"]).stringValue=@"";
    [ui reloadModsWithProfile:@""]; CHECK(ui.mods.count==0); CHECK(!profile.enabled);
    CHECK(ui.modsError.length==0); CHECK([ui persist]);
    CHECK(!profile.enabled && [profile.selectedItem.title isEqual:@"Anomaly only"]);
    CHECK(persisted[@"DARWIN_MO2_INSTANCE"]==nil && persisted[@"DARWIN_MO2_PROFILE"]==nil);
    [ui reloadModsWithProfile:@"Other"];
    CHECK(ui.modsError.length>0); CHECK(![ui persist]);
    ((NSTextField*)ui.controls[@"DARWIN_MO2_INSTANCE"]).stringValue=instance;
    [ui reloadModsWithProfile:@""];
    CHECK([profile.selectedItem.title containsString:@"Default"]);
    NSString* missing = [@"Missing" stringByPaddingToLength:200 withString:@" profile" startingAtIndex:0];
    [ui applyValue:missing toControl:profile];
    [ui reloadModsWithProfile:missing];
    CHECK(ui.modsError.length>0); CHECK(![ui persist]);
    CHECK([profile.selectedItem.title hasSuffix:@" (missing)"]);
    CHECK([profile.selectedItem.title containsString:missing]);
    [ui reloadModsWithProfile:@"Other"];
    CHECK([profile.selectedItem.title isEqual:@"Other"]);
    [ui applyValue:@"Other" toControl:profile]; [ui modProfileChanged:profile];
    store_failures=1;
    [ui applyValue:@"Default" toControl:profile]; [ui modProfileChanged:profile];
    CHECK([profile.selectedItem.title isEqual:@"Other"]);
    setenv("DARWIN_MO2_PROFILE","Default",1);
    [ui reloadModsWithProfile:@"Other"];
    CHECK(!profile.enabled && ui.modsProfileLocked);
    CHECK([profile.selectedItem.title isEqual:@"Default"]);
    CHECK([ui.mods[0][@"name"] isEqual:@"Low"] && [ui.mods[1][@"name"] isEqual:@"High"]);
    unsetenv("DARWIN_MO2_PROFILE");
    [ui reloadModsWithProfile:@"Other"]; // Restore unlocked controls after the inherited override.
    NSString* runtime=InstallationService::runner_appdata_path(@"runtime.env");
    write(runtime,@"# override\nDARWIN_MO2_PROFILE   = Default\n");
    [ui reloadModsWithProfile:@"Other"];
    CHECK(!ui.modsProfileLocked && profile.enabled);
    CHECK([profile.selectedItem.representedObject isEqual:@"Other"]);
    CHECK([ui.mods[0][@"name"] isEqual:@"High"] && [ui.mods[1][@"name"] isEqual:@"Low"]);
    [NSFileManager.defaultManager removeItemAtPath:runtime error:nil];
    [ui reloadModsWithProfile:@"Other"];
    [ui applyValue:@"Other" toControl:profile]; [ui modProfileChanged:profile];
    [ui.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:[ui sidebarRowForPageIndex:1]] byExtendingSelection:NO];
    [ui.pages selectTabViewItemAtIndex:1];
    [ui.panel.contentView layoutSubtreeIfNeeded];
    CHECK(ui.modsTable.enclosingScrollView.frame.size.height>=200);
    CHECK(ui.modsTable.enclosingScrollView.frame.size.width>400);
    CGFloat narrowName=[ui.modsTable tableColumnWithIdentifier:@"name"].width;
    [ui.panel setContentSize:NSMakeSize(1800,900)];
    [ui.panel.contentView layoutSubtreeIfNeeded];
    CHECK([ui.modsTable tableColumnWithIdentifier:@"name"].width >=
          [ui.modsTable tableColumnWithIdentifier:@"name"].minWidth);
    CGFloat wideName=[ui.modsTable tableColumnWithIdentifier:@"name"].width;
    [ui toggleModColumn:versionItem]; [ui.panel.contentView layoutSubtreeIfNeeded];
    CHECK([ui.modsTable tableColumnWithIdentifier:@"version"].hidden != (versionItem.state==NSControlStateValueOn));
    [ui toggleModColumn:versionItem]; [ui.panel.contentView layoutSubtreeIfNeeded];
    [ui reloadModsWithProfile:@"Presentation"];
    CHECK(!ui.chooseModsButton.hidden && [ui.chooseModsButton isDescendantOf:ui.cachedPages[@"Settings"]]);
    // A manual resize must refill the viewport, including full-width section bars.
    ui.modsTable.columnAutoresizingStyle=NSTableViewNoColumnAutoresizing;
    NSMenuItem* patchesItem=[ui.modsTable.headerView.menu itemWithTitle:@"Patches"];
    if (patchesItem.state==NSControlStateValueOn) [ui toggleModColumn:patchesItem];
    NSMenuItem* centered=[NSMenuItem new]; centered.tag=1;
    [ui toggleSeparatorAlignment:centered];
    [ui.modsTable tableColumnWithIdentifier:@"name"].width=260;
    [ui.modsTable tile];
    [ui modViewportChanged:[NSNotification notificationWithName:NSTableViewColumnDidResizeNotification object:ui.modsTable userInfo:@{@"NSTableColumn":[ui.modsTable tableColumnWithIdentifier:@"name"]}]];
    XRModSeparatorRow* actualSection=(XRModSeparatorRow*)[ui.modsTable rowViewAtRow:0 makeIfNecessary:YES];
    [actualSection layoutSubtreeIfNeeded];
    NSRect columns=[actualSection columnBounds];
    CHECK(NSWidth(columns)>=ui.modsTable.enclosingScrollView.contentView.bounds.size.width);
    CHECK(fabs([ui.modsTable tableColumnWithIdentifier:@"name"].width-260)<2);
    CGFloat adjustment=ui.modNameWidthOffset;
    CHECK(adjustment<0);
    [ui setModDetailsVisible:YES]; [ui.panel.contentView layoutSubtreeIfNeeded];
    CHECK(fabs(ui.modNameWidthOffset-adjustment)<1);
    CGFloat fittedName=[ui.modsTable tableColumnWithIdentifier:@"name"].width;
    CHECK(fittedName>=60 && fittedName<=262);
    [ui setModDetailsVisible:NO]; [ui.panel.contentView layoutSubtreeIfNeeded];
    CHECK(fabs([ui.modsTable tableColumnWithIdentifier:@"name"].width-260)<3);
    [ui saveModView]; CHECK(fabs([view_preferences[@"ModlistView"][@"nameWidthOffset"] doubleValue]-adjustment)<1);
    CHECK(fabs(NSMidX(actualSection.titleLabel.frame)-NSMidX(columns))<1);
    CHECK(NSMaxX(actualSection.titleLabel.frame)<=NSMaxX(columns));
    [ui.modsTable tableColumnWithIdentifier:@"version"].width=210;
    [actualSection layoutSubtreeIfNeeded];
    CHECK(fabs(NSWidth([actualSection columnBounds])-NSWidth(columns))<2);
    CHECK(fabs(NSMidX(actualSection.titleLabel.frame)-NSMidX([actualSection columnBounds]))<1);
    [ui.modsTable tableColumnWithIdentifier:@"version"].width=130;
    [actualSection layoutSubtreeIfNeeded];
    CGFloat previousWidth=NSWidth([actualSection columnBounds]);
    [ui toggleModColumn:versionItem]; [actualSection layoutSubtreeIfNeeded];
    CHECK(fabs(NSWidth([actualSection columnBounds])-previousWidth)<2);
    CHECK(fabs(NSMidX(actualSection.titleLabel.frame)-NSMidX([actualSection columnBounds]))<1);
    [ui toggleModColumn:versionItem];
    [ui.modsTable moveColumn:3 toColumn:4]; [actualSection layoutSubtreeIfNeeded];
    CHECK(fabs(NSMidX(actualSection.titleLabel.frame)-NSMidX([actualSection columnBounds]))<1);
    [ui.modsTable moveColumn:4 toColumn:3];

    NSDate* scanDeadline=[NSDate dateWithTimeIntervalSinceNow:3];
    while([scanDeadline timeIntervalSinceNow]>0 && [ui.mods.firstObject[@"conflict"] isEqual:@"Scanning…"])
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
    NSView* view=ui.panel.contentView;
    NSBitmapImageRep* rep=[view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
    [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[test_root stringByAppendingPathComponent:@"mods-page.png"] atomically:YES];
    ui.modsTable.columnAutoresizingStyle=NSTableViewReverseSequentialColumnAutoresizingStyle;
    [ui.modsTable sizeToFit];
    for (NSUInteger i=0; i<ui.categories.count; ++i) {
        if ([ui.categories[i][@"spacer"] boolValue]) continue;
        NSInteger page=[ui pageIndexForSidebarRow:i];
        [ui.pages selectTabViewItemAtIndex:page];
        [ui.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:i] byExtendingSelection:NO];
        [view layoutSubtreeIfNeeded];
        rep=[view bitmapImageRepForCachingDisplayInRect:view.bounds];
        [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
        [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[test_root stringByAppendingPathComponent:[NSString stringWithFormat:@"page-%lu.png",(unsigned long)page]] atomically:YES];
    }
    // Visual check of the Details pane beside the list.
    [ui.pages selectTabViewItemAtIndex:1];
    [ui.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:[ui sidebarRowForPageIndex:1]] byExtendingSelection:NO];
    [ui setModDetailsVisible:YES];
    for(NSInteger r=0;r<ui.modsTable.numberOfRows;++r)
        if([[ui modAtRow:r][@"enabled"] boolValue] && ![[ui modAtRow:r][@"separator"] boolValue])
        { [ui.modsTable selectRowIndexes:[NSIndexSet indexSetWithIndex:r] byExtendingSelection:NO]; break; }
    for(int i=0;i<100 && [ui.modDetailsSummary.stringValue hasPrefix:@"Checking"];++i)
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
    [view layoutSubtreeIfNeeded];
    rep=[view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
    [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[test_root stringByAppendingPathComponent:@"page-details.png"] atomically:YES];
    CHECK(ui.modsTable.numberOfRows==(NSInteger)ui.visibleModIndexes.count+1);
    NSTableRowView* overwriteRow=[ui.modsTable rowViewAtRow:ui.visibleModIndexes.count makeIfNecessary:YES];
    CHECK([overwriteRow.accessibilityLabel hasPrefix:@"OVERWRITE"]);
    CHECK(![ui.modsTable.delegate tableView:ui.modsTable shouldSelectRow:ui.visibleModIndexes.count]);
    // Script patches use one expandable outline: ranks show load direction and
    // the selected layer has a restrained tint in addition to its text badge.
    ui.modDetailTabPicker.selectedSegment=2; [ui modDetailTabChanged:nil];
    NSString* longName=@"A very long participating mod name that must remain available in full instead of being embedded into a truncated function row";
    ui.modPatchRows=@[
        @{@"function":@"inventory.some_shared_function", @"participants":@[@"Selected mod example",longName], @"selected":@"Selected mod example"},
        @{@"function":@"tasks.another_shared_function", @"participants":@[@"Earlier mod",@"Later mod"], @"selected":@"Earlier mod"}];
    [ui updateModPatchOutline];
    CHECK([ui.modPatchOutline isKindOfClass:NSOutlineView.class]);
    CHECK([ui.modPatchOutline.tableColumns[0].title isEqual:@"Function"]);
    CHECK(ui.modPatchOutline.numberOfRows==4);
    id patchFunction=[ui.modPatchOutline itemAtRow:0];
    id firstParticipant=[ui.modPatchOutline itemAtRow:1];
    id lastParticipant=[ui.modPatchOutline itemAtRow:2];
    id secondFunction=[ui.modPatchOutline itemAtRow:3];
    CHECK([patchFunction[@"title"] isEqual:ui.modPatchRows[0][@"function"]]);
    CHECK([firstParticipant[@"title"] isEqual:@"Selected mod example"] &&
          [firstParticipant[@"lowest"] boolValue] && [firstParticipant[@"selected"] boolValue]);
    CHECK([lastParticipant[@"title"] isEqual:longName] && [lastParticipant[@"last"] boolValue]);
    CHECK(![ui outlineView:ui.modPatchOutline shouldSelectItem:firstParticipant]);
    CHECK([ui outlineView:ui.modPatchOutline shouldSelectItem:patchFunction]);
    XRPatchLayerRow* selectedLayer=(XRPatchLayerRow*)[ui outlineView:ui.modPatchOutline rowViewForItem:firstParticipant];
    XRPatchLayerRow* otherLayer=(XRPatchLayerRow*)[ui outlineView:ui.modPatchOutline rowViewForItem:lastParticipant];
    CHECK(selectedLayer.showsLayerTint && !otherLayer.showsLayerTint);
    NSTableCellView* participantCell=(NSTableCellView*)[ui outlineView:ui.modPatchOutline
        viewForTableColumn:ui.modPatchOutline.tableColumns[0] item:lastParticipant];
    CHECK([participantCell.textField.stringValue containsString:longName]);
    NSTableCellView* firstStatus=(NSTableCellView*)[ui outlineView:ui.modPatchOutline
        viewForTableColumn:ui.modPatchOutline.tableColumns[1] item:firstParticipant];
    NSTableCellView* lastStatus=(NSTableCellView*)[ui outlineView:ui.modPatchOutline
        viewForTableColumn:ui.modPatchOutline.tableColumns[1] item:lastParticipant];
    CHECK([firstStatus.textField.stringValue containsString:@"Lowest priority"] &&
          [firstStatus.textField.stringValue containsString:@"Selected"]);
    CHECK([lastStatus.textField.stringValue isEqual:@"Last loaded"]);
    [ui.modPatchOutline expandItem:secondFunction];
    CHECK(![ui.modPatchOutline isItemExpanded:patchFunction] && [ui.modPatchOutline isItemExpanded:secondFunction]);
    CHECK([ui.modPatchOutline itemAtRow:ui.modPatchOutline.selectedRow]==secondFunction);
    [ui.modPatchOutline expandItem:patchFunction];
    CHECK([ui.modPatchOutline isItemExpanded:patchFunction] && ![ui.modPatchOutline isItemExpanded:secondFunction]);
    int patchScrollViews=0;
    std::function<void(NSView*)> countPatchScrolls=[&](NSView* node) {
        if([node isKindOfClass:NSScrollView.class]) ++patchScrollViews;
        for(NSView* child in node.subviews) countPatchScrolls(child);
    };
    countPatchScrolls(ui.modDetailTabs.tabViewItems[2].view);
    CHECK(patchScrollViews==1);
    CHECK(ui.modPatchOutline.rowHeight==ui.modTextSize.selectedItem.tag+14);
    CHECK(ui.modDetailsTitle.font.pointSize==ui.modTextSize.selectedItem.tag);
    [view layoutSubtreeIfNeeded];
    rep=[view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
    [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[test_root stringByAppendingPathComponent:@"page-script-patches.png"] atomically:YES];
    ui.modDetailTabPicker.selectedSegment=0; [ui modDetailTabChanged:nil];
    // With nothing selected the details outline is hidden; the list must still fill the page.
    [ui.modsTable deselectAll:nil];[ui updateModDetails];
    for (NSValue* size in @[[NSValue valueWithSize:NSMakeSize(1800,900)],[NSValue valueWithSize:NSMakeSize(1100,700)],[NSValue valueWithSize:NSMakeSize(900,1000)]]) {
        [ui.panel setContentSize:size.sizeValue];[view layoutSubtreeIfNeeded];
        CGFloat list=ui.modsTable.enclosingScrollView.frame.size.height;
        CHECK(list > size.sizeValue.height-420);
        CHECK(fabs(ui.modDetailsPane.superview.frame.size.height-list)<2);
    }
    [ui setModDetailsVisible:NO];
    [ui.pages selectTabViewItemAtIndex:1];
    [ui.panel setContentSize:NSMakeSize(900,600)]; [view layoutSubtreeIfNeeded];
    CHECK(ui.modsTable.enclosingScrollView.frame.size.height>=200);
    [ui.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:[ui sidebarRowForPageIndex:1]] byExtendingSelection:NO];
    [ui.pages selectTabViewItemAtIndex:1];
    [view layoutSubtreeIfNeeded];
    rep=[view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
    [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[test_root stringByAppendingPathComponent:@"page-mods-min.png"] atomically:YES];
    [ui.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:[ui sidebarRowForPageIndex:2]] byExtendingSelection:NO];
    [view layoutSubtreeIfNeeded];
    NSRect gamePicker=[ui.chooseGameButton convertRect:ui.chooseGameButton.bounds toView:view];
    NSRect mo2Picker=[ui.chooseModsButton convertRect:ui.chooseModsButton.bounds toView:view];
    CHECK(NSMinY(gamePicker)>NSMaxY([ui.mainMenuButton convertRect:ui.mainMenuButton.bounds toView:view]));
    CHECK(NSMinY(mo2Picker)>NSMaxY([ui.mainMenuButton convertRect:ui.mainMenuButton.bounds toView:view]));
    rep=[view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
    [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[test_root stringByAppendingPathComponent:@"page-installation-min.png"] atomically:YES];
    [ui.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:[ui sidebarRowForPageIndex:4]] byExtendingSelection:NO];
    [view layoutSubtreeIfNeeded];
    NSRect applyFrame=[ui.applyDebugButton convertRect:ui.applyDebugButton.bounds toView:view];
    NSRect menuFrame=[ui.mainMenuButton convertRect:ui.mainMenuButton.bounds toView:view];
    CHECK(!NSIntersectsRect(applyFrame,menuFrame));
    rep=[view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
    [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[test_root stringByAppendingPathComponent:@"page-debug-min.png"] atomically:YES];
    CHECK([RuntimeConfiguration::env_text_value(@"KEY=\"/tmp/path // inside\" // comment",@"KEY") isEqual:@"/tmp/path // inside"]);
    CHECK([RuntimeConfiguration::env_text_value(@"KEY=/tmp/path # name",@"KEY") isEqual:@"/tmp/path # name"]);
    test_values=@{}; test_advanced=[NSString stringWithFormat:@"DARWIN_MO2_INSTANCE=\"%@\"\nDARWIN_MO2_PROFILE=Other\n",instance];
    [ui loadControls];
    CHECK([((NSTextField*)ui.controls[@"DARWIN_MO2_INSTANCE"]).stringValue isEqual:instance]);
    CHECK(ui.modsInstanceLocked && ui.modsProfileLocked);
    CHECK([ui.mods[0][@"name"] isEqual:@"High"] && [ui.mods[1][@"name"] isEqual:@"Low"]);
    CHECK([ui persist]);
    CHECK(persisted[@"DARWIN_MO2_INSTANCE"]==nil && persisted[@"DARWIN_MO2_PROFILE"]==nil);
    ui.advanced.string=@""; [ui reloadModsWithProfile:@""];
    CHECK(!ui.modsInstanceLocked && !ui.modsProfileLocked);
    CHECK(((NSTextField*)ui.controls[@"DARWIN_MO2_INSTANCE"]).stringValue.length==0);
    CHECK(ui.mods.count==0);
    test_values=@{@"DARWIN_MO2_INSTANCE":instance,@"DARWIN_MO2_PROFILE":@"Default"}; test_advanced=@"";
    write([instance stringByAppendingPathComponent:@"profiles/MissingMod/modlist.txt"],@"+Absent\n+High\n");
    [ui loadControls]; [ui reloadModsWithProfile:@"MissingMod"];
    CHECK(ui.mods.count>=2 && ui.modsError.length>0);
    CHECK([ui.mods[0][@"available"] boolValue] && ![ui.mods[1][@"available"] boolValue]); CHECK(![ui persist]);
    [ui.panel close];
    test_values=@{@"DARWIN_MO2_INSTANCE":instance,@"DARWIN_MO2_PROFILE":@"Default"}; test_advanced=@"";
    LauncherCoordinator* applying=[LauncherCoordinator new];
    [applying build]; [applying loadControls];
    [applying applyValue:@"-dbg" toControl:applying.controls[@"DARWIN_FLAGS"]]; [applying refreshEffectiveSettings];
    [applying debugChanged:nil];
    CHECK(!applying.debugDirty && applying.mainMenuButton.enabled);
    [applying applyValue:@"1" toControl:applying.controls[@"MTL_HUD_ENABLED"]];
    NSControl* hud=applying.controls[@"MTL_HUD_ENABLED"];
    [hud sendAction:hud.action to:hud.target];
    CHECK(test_restarts==1 && [persisted[@"DARWIN_FLAGS"] isEqual:@"-dbg"] && [persisted[@"MTL_HUD_ENABLED"] isEqual:@"1"]);
    CHECK([SettingsStore::copy_preference(@"LauncherPlayAdvancedAfterRestart") boolValue]);
    [applying loadControls];
    CHECK(test_restarts==1 && !applying.debugDirty);
    NSControl* capture=applying.controls[@"MTL_CAPTURE_ENABLED"];
    [applying applyValue:@"1" toControl:capture];
    [capture sendAction:capture.action to:capture.target];
    CHECK(test_restarts==2 && [persisted[@"MTL_CAPTURE_ENABLED"] isEqual:@"1"]);
    [applying loadControls];
    [applying applyValue:@"0" toControl:capture];
    [capture sendAction:capture.action to:capture.target];
    CHECK(test_restarts==3 && [persisted[@"MTL_CAPTURE_ENABLED"] isEqual:@"0"]);
    [applying loadControls];
    [applying resetDebug:nil];
    CHECK(test_restarts>=3 && [persisted[@"MTL_HUD_ENABLED"] isEqual:@"1"]);
    [applying loadControls];
    int advancedRestarts=test_restarts;
    applying.advanced.string=@"MTL_CAPTURE_ENABLED=1"; [applying textDidChange:nil];
    CHECK(test_restarts==advancedRestarts && applying.debugDirty);
    [applying applyDebug:nil];
    CHECK(test_restarts==advancedRestarts+1 && [test_advanced isEqual:@"MTL_CAPTURE_ENABLED=1"]);
    LauncherCoordinator* restarted=[LauncherCoordinator new];
    CHECK(![restarted runLauncher]);
    CHECK([restarted.pages.selectedTabViewItem.identifier isEqual:@"Play"] && restarted.advancedShown && !restarted.debugDirty && !debug_after_restart);

    // A text override locks the switch; removing it hands control back to the switch.
    test_advanced=@"DARWIN_DEBUG=1";
    [applying loadControls];
    NSSwitch* physics=(NSSwitch*)applying.controls[@"DARWIN_DEBUG"];
    CHECK([physics isKindOfClass:NSSwitch.class]);
    CHECK(!physics.enabled && physics.state==NSControlStateValueOn);
    CHECK([applying.effectiveSettings[@"DARWIN_DEBUG"][@"source"] isEqual:@"advanced overrides"]);
    test_advanced=@"";
    [applying loadControls];
    CHECK(physics.enabled && physics.state==NSControlStateValueOff);
    int physics_restarts=test_restarts;
    physics.state=NSControlStateValueOn;
    [physics sendAction:physics.action to:physics.target];
    CHECK(test_restarts==physics_restarts+1 && [persisted[@"DARWIN_DEBUG"] isEqual:@"1"]);
    [applying loadControls];
    CHECK(physics.enabled && physics.state==NSControlStateValueOn);
    [applying resetDebug:nil];
    CHECK(test_restarts==physics_restarts+2 && !persisted[@"DARWIN_DEBUG"] && test_advanced.length==0);
    [applying loadControls];
    CHECK(physics.enabled && physics.state==NSControlStateValueOff && !applying.debugDirty);


    // Drive the actual async install dialog using a tiny separate profile.
    {
        NSString* tiny=[test_root stringByAppendingPathComponent:@"install-fixture"];
        write([tiny stringByAppendingPathComponent:@"ModOrganizer.ini"],@"[General]\nselected_profile=Default\n");
        write([tiny stringByAppendingPathComponent:@"profiles/Default/modlist.txt"],@"+Original\n");
        write([tiny stringByAppendingPathComponent:@"mods/Original/gamedata/a.ltx"],@"old");
        NSString* package=[tiny stringByAppendingPathComponent:@"Unrelated package"];
        write([package stringByAppendingPathComponent:@"gamedata/a.ltx"],@"new");
        test_values=@{@"DARWIN_MO2_INSTANCE":tiny};test_advanced=@"";
        LauncherCoordinator* installer=[LauncherCoordinator new];[installer build];[installer loadControls];
        __block NSInteger mode=0;
        IMP modal=method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),imp_implementationWithBlock(^NSInteger(NSAlert* alert){
            if([alert.messageText isEqual:@"Install mod"])
                ((NSTextField*)((NSStackView*)alert.accessoryView).arrangedSubviews.firstObject).stringValue=@"Original";
            if([alert.messageText isEqual:@"A mod with this name already exists"])
                return mode==1 ? NSAlertSecondButtonReturn : mode==2 ? NSAlertThirdButtonReturn : NSAlertFirstButtonReturn;
            return NSAlertFirstButtonReturn;
        }));
        auto install=[&]{
            last_error=nil;[installer installModURL:[NSURL fileURLWithPath:package] beforeMod:@""];
            for(int i=0;i<1000 && installer.modSession->busy;++i)[NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
            CHECK(!installer.modSession->busy && !last_error.length);
        };
        auto waitScan=[&]{
            for(int i=0;i<500 && [installer.mods.firstObject[@"conflict"] isEqual:@"Scanning…"];++i)
                [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
        };
        waitScan();
        auto initialInventory=installer.modSession->inventory;
        CHECK(initialInventory!=nullptr);
        install();
        CHECK(installer.modSession->inventory==initialInventory);
        CHECK([[NSString stringWithContentsOfFile:[tiny stringByAppendingPathComponent:@"profiles/Default/modlist.txt"] encoding:NSUTF8StringEncoding error:nil] isEqual:@"+Original (new)\n+Original\n"]);
        CHECK([[NSString stringWithContentsOfFile:[tiny stringByAppendingPathComponent:@"mods/Original/gamedata/a.ltx"] encoding:NSUTF8StringEncoding error:nil] isEqual:@"old"]);
        mode=1;write([package stringByAppendingPathComponent:@"gamedata/a.ltx"],@"replacement");install();
        CHECK(installer.modSession->inventory==initialInventory);
        CHECK([[NSString stringWithContentsOfFile:[tiny stringByAppendingPathComponent:@"mods/Original/gamedata/a.ltx"] encoding:NSUTF8StringEncoding error:nil] isEqual:@"replacement"]);
        CHECK([[NSString stringWithContentsOfFile:[tiny stringByAppendingPathComponent:@"profiles/Default/modlist.txt"] encoding:NSUTF8StringEncoding error:nil] isEqual:@"+Original (new)\n+Original\n"]);
        mode=2;write([package stringByAppendingPathComponent:@"gamedata/a.ltx"],@"cancelled");install();
        CHECK([[NSString stringWithContentsOfFile:[tiny stringByAppendingPathComponent:@"mods/Original/gamedata/a.ltx"] encoding:NSUTF8StringEncoding error:nil] isEqual:@"replacement"]);
        mode=0;install();
        CHECK([NSFileManager.defaultManager fileExistsAtPath:[tiny stringByAppendingPathComponent:@"mods/Original (new) 2/gamedata/a.ltx"]]);
        method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),modal);

        NSString* pack1=[tiny stringByAppendingPathComponent:@"Batch1"];
        write([pack1 stringByAppendingPathComponent:@"gamedata/b1.ltx"],@"b1");
        NSString* pack2=[tiny stringByAppendingPathComponent:@"Batch2"];
        write([pack2 stringByAppendingPathComponent:@"gamedata/b2.ltx"],@"b2");
        __block NSMutableArray* seenTitles = [NSMutableArray new];
        IMP bulkModal=method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),imp_implementationWithBlock(^NSInteger(NSAlert* alert){
            [seenTitles addObject:alert.messageText];
            return NSAlertFirstButtonReturn;
        }));
        [installer installModURLs:@[[NSURL fileURLWithPath:pack1],[NSURL fileURLWithPath:pack2]] beforeMod:@""];
        for(int i=0;i<1000 && (installer.modSession->busy || seenTitles.count < 2);++i)[NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
        method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),bulkModal);
        CHECK([seenTitles containsObject:@"Install mod (1 of 2)"]);
        CHECK([seenTitles containsObject:@"Install mod (2 of 2)"]);
        CHECK([NSFileManager.defaultManager fileExistsAtPath:[tiny stringByAppendingPathComponent:@"mods/Batch1/gamedata/b1.ltx"]]);
        CHECK([NSFileManager.defaultManager fileExistsAtPath:[tiny stringByAppendingPathComponent:@"mods/Batch2/gamedata/b2.ltx"]]);

        // Test cancel with "Continue"
        NSString* pack3=[tiny stringByAppendingPathComponent:@"Batch3"];
        write([pack3 stringByAppendingPathComponent:@"gamedata/b3.ltx"],@"b3");
        NSString* pack4=[tiny stringByAppendingPathComponent:@"Batch4"];
        write([pack4 stringByAppendingPathComponent:@"gamedata/b4.ltx"],@"b4");
        __block int cancelStep = 0;
        IMP cancelModal=method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),imp_implementationWithBlock(^NSInteger(NSAlert* alert){
            if([alert.messageText isEqual:@"Install mod (1 of 2)"]) return NSAlertSecondButtonReturn; // Cancel mod 1
            if([alert.messageText containsString:@"cancelled for “Batch3”"]) { cancelStep = 1; return NSAlertFirstButtonReturn; } // Continue remaining
            if([alert.messageText isEqual:@"Install mod (2 of 2)"]) { cancelStep = 2; return NSAlertFirstButtonReturn; }
            return NSAlertFirstButtonReturn;
        }));
        [installer installModURLs:@[[NSURL fileURLWithPath:pack3],[NSURL fileURLWithPath:pack4]] beforeMod:@""];
        for(int i=0;i<1000 && (installer.modSession->busy || cancelStep < 2);++i)[NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
        method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),cancelModal);
        CHECK(cancelStep == 2);
        CHECK(![NSFileManager.defaultManager fileExistsAtPath:[tiny stringByAppendingPathComponent:@"mods/Batch3/gamedata/b3.ltx"]]);
        CHECK([NSFileManager.defaultManager fileExistsAtPath:[tiny stringByAppendingPathComponent:@"mods/Batch4/gamedata/b4.ltx"]]);

        // Test cancel with "Cancel batch"
        NSString* pack5=[tiny stringByAppendingPathComponent:@"Batch5"];
        write([pack5 stringByAppendingPathComponent:@"gamedata/b5.ltx"],@"b5");
        NSString* pack6=[tiny stringByAppendingPathComponent:@"Batch6"];
        write([pack6 stringByAppendingPathComponent:@"gamedata/b6.ltx"],@"b6");
        __block int abortStep = 0;
        IMP abortModal=method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),imp_implementationWithBlock(^NSInteger(NSAlert* alert){
            if([alert.messageText isEqual:@"Install mod (1 of 2)"]) return NSAlertSecondButtonReturn; // Cancel mod 1
            if([alert.messageText containsString:@"cancelled for “Batch5”"]) { abortStep = 1; return NSAlertSecondButtonReturn; } // Cancel batch!
            if([alert.messageText isEqual:@"Install mod (2 of 2)"]) { abortStep = 2; return NSAlertFirstButtonReturn; }
            return NSAlertFirstButtonReturn;
        }));
        [installer installModURLs:@[[NSURL fileURLWithPath:pack5],[NSURL fileURLWithPath:pack6]] beforeMod:@""];
        for(int i=0;i<1000 && (installer.modSession->busy || abortStep < 1);++i)[NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
        method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),abortModal);
        CHECK(abortStep == 1);
        CHECK(![NSFileManager.defaultManager fileExistsAtPath:[tiny stringByAppendingPathComponent:@"mods/Batch5/gamedata/b5.ltx"]]);
        CHECK(![NSFileManager.defaultManager fileExistsAtPath:[tiny stringByAppendingPathComponent:@"mods/Batch6/gamedata/b6.ltx"]]);

        if(installer.modSession->scanCancel)*installer.modSession->scanCancel=true;
        [installer.panel close];
    }
    // Drive AppKit's real header tracking, rather than just assigning column.width.
    {
        [ui.pages selectTabViewItemAtIndex:1];
        [ui setModDetailsVisible:NO];
        [ui.panel setContentSize:NSMakeSize(1500,850)];
        [ui.panel orderFront:nil]; [ui.panel.contentView layoutSubtreeIfNeeded];
        NSTableColumn* name=[ui.modsTable tableColumnWithIdentifier:@"name"];
        ui.modNameWidthOffset=0; [ui fitModColumns];
        CGFloat before=name.width;
        NSTableHeaderView* header=ui.modsTable.headerView;
        NSInteger index=[ui.modsTable columnWithIdentifier:@"name"];
        NSRect rect=[header headerRectOfColumn:index];
        NSPoint start=[header convertPoint:NSMakePoint(NSMaxX(rect),NSMidY(rect)) toView:nil];
        NSPoint end=NSMakePoint(start.x-(before-100),start.y);
        auto mouse=^NSEvent*(NSEventType type,NSPoint point){return [NSEvent mouseEventWithType:type location:point modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:ui.panel.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];};
        [NSApp postEvent:mouse(NSEventTypeLeftMouseUp,end) atStart:YES];
        [NSApp postEvent:mouse(NSEventTypeLeftMouseDragged,end) atStart:YES];
        [header mouseDown:mouse(NSEventTypeLeftMouseDown,start)];
        CHECK(name.width<150); // Actual header drag must pass below the old 180 pt floor.
        CGFloat chosen=name.width;
        [ui fitModColumns]; CHECK(fabs(name.width-chosen)<2);
        CHECK(!ui.fittingModColumns && !ui.modHeaderInitialWidths);
    }
    // A deliberately wider Mod column survives fitting and follows viewport changes.
    {
        NSTableColumn* name=[ui.modsTable tableColumnWithIdentifier:@"name"];
        ui.modNameWidthOffset=200; [ui fitModColumns];
        CGFloat width=name.width;
        [ui saveModView];
        CHECK([view_preferences[@"ModlistView"][@"nameWidthOffset"] doubleValue]==200);
        [ui fitModColumns]; CHECK(fabs(name.width-width)<1);
        [ui restoreModView]; CHECK(fabs(ui.modNameWidthOffset-200)<1);
    }
    // Enabled state and search combine without renumbering.
    {
        LauncherCoordinator* filtered=[LauncherCoordinator new]; [filtered build];
        NSPopUpButton* enabled=[[filtered forwardingTargetForSelector:NSSelectorFromString(@"enabledFilter")] valueForKey:@"enabledFilter"];
        CHECK([enabled.itemTitles isEqual:(@[@"Show all",@"Enabled only",@"Disabled only"])]);
        filtered.mods=@[
            @{@"name":@"Types_separator",@"separator":@YES},
            @{@"name":@"A",@"enabled":@YES,@"priority":@"2",@"contentTypes":@[@"Scripts"],@"hasConflict":@YES},
            @{@"name":@"B",@"enabled":@NO,@"priority":@"3",@"contentTypes":@[@"Textures"]},
            @{@"name":@"C",@"enabled":@YES,@"priority":@"4",@"contentTypes":@[@"Contains .db"],@"scanIncomplete":@YES}];
        [filtered filterMods:nil];
        CHECK([filtered.visibleModIndexes isEqual:(@[@0,@1,@2,@3])]);
        [enabled selectItemAtIndex:2]; [filtered filterMods:nil];
        CHECK([filtered.visibleModIndexes isEqual:(@[@0,@2])]);
        CHECK([[filtered modAtRow:1][@"priority"] isEqual:@"3"]);
        filtered.modFilter.stringValue=@"A"; [filtered filterMods:nil]; CHECK(!filtered.visibleModIndexes.count);
        filtered.modFilter.stringValue=@""; [enabled selectItemAtIndex:0];
        [filtered filterMods:nil]; CHECK([filtered.visibleModIndexes isEqual:(@[@0,@1,@2,@3])]);
        CHECK(![filtered.modsTable tableColumnWithIdentifier:@"content"]);
        id controls=[filtered forwardingTargetForSelector:NSSelectorFromString(@"toolbarButtons")];
        NSDictionary* filterButtons=[controls valueForKey:@"toolbarButtons"];
        CHECK(!filterButtons[@"Filters"] && !filterButtons[@"Actions"]);
        [filtered.panel orderOut:nil];
    }
    // Package matching/replacement operate only on a second disposable MO2 instance.
    {
        namespace fs=std::filesystem;
        fs::path base=fs::path(test_root.fileSystemRepresentation)/"update-fixture";
        auto put=[&](const fs::path& path,const char* text){fs::create_directories(path.parent_path());std::ofstream(path)<<text;};
        auto get=[&](const fs::path& path){std::ifstream in(path);return std::string(std::istreambuf_iterator<char>(in),{});};
        put(base/"ModOrganizer.ini","[General]\nselected_profile=Default\n");
        put(base/"profiles/Default/modlist.txt","+Mod\n");
        put(base/"profiles/Other/modlist.txt","-Mod\n");
        put(base/"mods/Mod/gamedata/a.ltx","old");
        put(base/"mods/Renamed/gamedata/a.ltx","new");
        put(base/"source/gamedata/a.ltx","new");
        std::atomic_bool cancel{false}; std::string error,backup;
        xr_mod::PackageStage package;
        CHECK(package.unpack((base/"source").string(),(base/"mods").string(),cancel,error));
        auto mapping=xr_mod::map_subpackages(package.root(),{"."},error);
        CHECK(mapping.size()==1);
        auto candidates=xr_mod::find_update_candidates("mOd",(base/"mods").string(),cancel);
        CHECK(candidates.size()==1 && candidates[0]=="Mod");
        CHECK(xr_mod::find_update_candidates("Mod-v2.0",(base/"mods").string(),cancel).empty());
        CHECK(xr_mod::find_update_candidates("Other name",(base/"mods").string(),cancel).empty());
        // Matching does not follow child directories or symlinks to compare content.
        fs::create_symlink(base/"missing",base/"mods/Mod/gamedata/broken");
        candidates=xr_mod::find_update_candidates("Mod",(base/"mods").string(),cancel);
        CHECK(candidates.size()==1 && candidates[0]=="Mod");
        cancel=true;
        CHECK(xr_mod::find_update_candidates("Mod",(base/"mods").string(),cancel).empty());
        cancel=false;
        xr_mod::ProfileDocument document; CHECK(document.open(base.string(),"Default",error));
        {
            xr_mod::ProfileMutationLock guard(document,error); CHECK(guard.owns(document));
            xr_mod::ProfileMutationLock blocked(document,error); CHECK(!blocked.owns(document));
            put(base/"mods/Mod/meta.ini","[General]\nversion=old\nunknownKey=keep\n[Other]\nkey=value\n");
            CHECK(xr_mod::replace_mod(package,mapping,"Mod",document,guard,cancel,error,"2.0",(base/"source").string()));
            CHECK(get(base/"mods/Mod/gamedata/a.ltx")=="new");
            CHECK(get(base/"mods/Mod/meta.ini").find("unknownKey=keep")!=std::string::npos);
            CHECK(get(base/"mods/Mod/meta.ini").find("key=value")!=std::string::npos);
            CHECK(xr_mod::has_previous_mod_version((base/"mods").string(),"Mod"));
            CHECK(get(base/"mods/.native-mod-backups/Mod/previous/gamedata/a.ltx")=="old");
            CHECK(fs::is_symlink(base/"mods/.native-mod-backups/Mod/previous/gamedata/broken"));
            CHECK(xr_mod::restore_mod_version("Mod",document,guard,cancel,error));
            CHECK(get(base/"mods/Mod/gamedata/a.ltx")=="old");
            CHECK(xr_mod::restore_mod_version("Mod",document,guard,cancel,error));
            CHECK(get(base/"mods/Mod/gamedata/a.ltx")=="new");
            CHECK(xr_mod::replace_mod(package,mapping,"Mod",document,guard,cancel,error));
            CHECK(get(base/"mods/.native-mod-backups/Mod/previous/gamedata/a.ltx")=="new");
            put(base/"mods/.native-mod-backups/.DS_Store","finder");
            fs::create_directory(base/"mods/.native-mod-backups/.Spotlight-V100");
            CHECK(xr_mod::recover_mod_updates(document,guard,error));
            auto slot=base/"mods/.native-mod-backups/Mod";
            auto interrupted=[&](bool swapped) {
                fs::create_directory(slot/"transaction");
                xr_mod::copy_mod_tree_verified((base/"mods/Mod").string(),(slot/"transaction/snapshot").string(),cancel,true);
                xr_mod::copy_mod_tree_verified((base/"source").string(),(slot/"transaction/current").string(),cancel,true);
                auto inode=[](const fs::path& p){struct stat st; CHECK(lstat(p.c_str(),&st)==0); return st.st_ino;};
                std::ofstream journal(slot/"transaction/journal");
                journal<<inode(base/"mods/Mod")<<' '<<inode(slot/"transaction/current")<<' '<<inode(slot/"transaction/snapshot")<<'\n'; journal.close();
                if(swapped) CHECK(renamex_np((slot/"transaction/current").c_str(),(base/"mods/Mod").c_str(),RENAME_SWAP)==0);
                CHECK(xr_mod::recover_mod_updates(document,guard,error));
                CHECK(!fs::exists(slot/"transaction"));
                CHECK(xr_mod::recover_mod_updates(document,guard,error));
            };
            interrupted(false); interrupted(true);
            fs::create_directory_symlink(base/"source",slot/"preparing");
            CHECK(!xr_mod::replace_mod(package,mapping,"Mod",document,guard,cancel,error));
            CHECK(get(base/"mods/Mod/gamedata/a.ltx")=="new");
            CHECK(get(slot/"previous/gamedata/a.ltx")=="new");
            fs::remove(slot/"preparing");
            put(base/"mods/Mod/gamedata/retained.ltx","keep");
            put(base/"mods/Mod/gamedata/a.ltx","before merge");
            CHECK(xr_mod::replace_mod(package,mapping,"Mod",document,guard,cancel,error,{}, {},xr_mod::ModUpdateMode::Merge));
            CHECK(get(base/"mods/Mod/gamedata/retained.ltx")=="keep");
            CHECK(get(base/"mods/Mod/gamedata/a.ltx")=="new");
            CHECK(xr_mod::restore_mod_version("Mod",document,guard,cancel,error));
            CHECK(get(base/"mods/Mod/gamedata/a.ltx")=="before merge");
            CHECK(get(base/"mods/Mod/gamedata/retained.ltx")=="keep");
            CHECK(xr_mod::replace_mod(package,mapping,"Mod",document,guard,cancel,error));
            CHECK(!fs::exists(base/"mods/Mod/gamedata/retained.ltx"));
            fs::remove(base/"mods/Mod/gamedata/a.ltx"); fs::create_directory(base/"mods/Mod/gamedata/a.ltx");
            CHECK(!xr_mod::replace_mod(package,mapping,"Mod",document,guard,cancel,error,{}, {},xr_mod::ModUpdateMode::Merge));
            CHECK(fs::is_directory(base/"mods/Mod/gamedata/a.ltx"));
            fs::remove(base/"mods/Mod/gamedata/a.ltx"); put(base/"mods/Mod/gamedata/A.ltx","case collision");
            CHECK(!xr_mod::replace_mod(package,mapping,"Mod",document,guard,cancel,error,{}, {},xr_mod::ModUpdateMode::Merge));
            fs::remove(base/"mods/Mod/gamedata/A.ltx"); put(base/"mods/Mod/gamedata/a.ltx","new");
            CHECK(document.rename_mod("Mod","Updated",guard,error));
            CHECK(xr_mod::has_previous_mod_version((base/"mods").string(),"Updated"));
            CHECK(document.rename_mod("Updated","Mod",guard,error));
            CHECK(!xr_mod::duplicate_mod("Mod","Renamed",document,guard,cancel,error));
            cancel=true;
            CHECK(!xr_mod::duplicate_mod("Mod","Mod copy",document,guard,cancel,error));
            cancel=false;
            CHECK(!fs::exists(base/"mods/Mod copy"));
            put(base/"mods/Mod/gamedata/copy-only.script.mohidden","hidden");
            CHECK(xr_mod::duplicate_mod("Mod","Mod copy",document,guard,cancel,error));
            auto rows=document.rows();
            auto source=std::find_if(rows.begin(),rows.end(),[](const auto& row){return row.name=="Mod";});
            CHECK(source!=rows.end() && source->enabled && std::next(source)!=rows.end() &&
                  std::next(source)->name=="Mod copy" && !std::next(source)->enabled);
            CHECK(get(base/"mods/Mod copy/gamedata/a.ltx")==get(base/"mods/Mod/gamedata/a.ltx"));
            CHECK(get(base/"mods/Mod copy/gamedata/copy-only.script.mohidden")=="hidden");
            CHECK(!xr_mod::has_previous_mod_version((base/"mods").string(),"Mod copy"));
            CHECK(get(base/"profiles/Default/modlist.txt").find("+Mod\n")!=std::string::npos);
            CHECK(get(base/"profiles/Other/modlist.txt")=="-Mod\n");
            cancel=true;
            CHECK(!xr_mod::replace_mod(package,mapping,"Mod",document,guard,cancel,error));
            CHECK(get(base/"mods/Mod/gamedata/a.ltx")=="new"); cancel=false;
            put(base/"profiles/Default/modlist.txt","-Mod\n");
            CHECK(!xr_mod::replace_mod(package,mapping,"Mod",document,guard,cancel,error));
            CHECK(get(base/"mods/Mod/gamedata/a.ltx")=="new");
        }
    }
    // Cleanup refuses stale/dirty documents and unreadable roots, and retains
    // broken links and non-directory names rather than treating them as absent.
    {
        namespace fs=std::filesystem;
        fs::path base=fs::path(test_root.fileSystemRepresentation)/"prune";
        std::string error;
        auto put=[&](const fs::path& path,const std::string& text){fs::create_directories(path.parent_path());std::ofstream(path,std::ios::binary)<<text;};
        put(base/"ModOrganizer.ini","[General]\nselected_profile=Default\n");
        auto list=base/"profiles/Default/modlist.txt";
        const std::string bytes="\xef\xbb\xbf# header\r\n  - MissingOff \r\n+MissingOn\r\n-S_separator\r\n-Link\r\n-File";
        put(list,bytes);put(base/"mods/File","file");
        fs::create_symlink(base/"absent",base/"mods/Link");
        xr_mod::ProfileDocument doc;CHECK(doc.open(base.string(),"",error));
        xr_mod::ProfileMutationLock guard(doc,error);CHECK(guard.owns(doc));
        size_t removed=0;
        CHECK(doc.prune_missing_disabled(guard,removed,error) && removed==1);
        CHECK(doc.serialize()=="\xef\xbb\xbf# header\r\n+MissingOn\r\n-S_separator\r\n-Link\r\n-File");
        CHECK(!doc.prune_missing_disabled(guard,removed,error));
        CHECK(doc.open(base.string(),"",error));
        put(list,bytes+"\n# external");
        CHECK(!doc.prune_missing_disabled(guard,removed,error) && !doc.dirty());
        put(list,bytes);CHECK(doc.open(base.string(),"",error));
        fs::rename(base/"mods",base/"away");
        CHECK(!doc.prune_missing_disabled(guard,removed,error) && !doc.dirty());
    }
    // Organization transactions operate only on disposable profiles.
    {
        namespace fs=std::filesystem;
        fs::path base=fs::path(test_root.fileSystemRepresentation)/"organization";
        auto put=[&](const fs::path& path,const std::string& text){fs::create_directories(path.parent_path());std::ofstream(path,std::ios::binary)<<text;};
        auto get=[&](const fs::path& path){std::ifstream in(path,std::ios::binary);return std::string(std::istreambuf_iterator<char>(in),{});};
        put(base/"ModOrganizer.ini","[General]\nselected_profile=Default\n");
        const std::string first="\xef\xbb\xbf# header\r\n + High \r\n*opaque\r\n-Low";
        put(base/"profiles/Default/modlist.txt",first);
        put(base/"profiles/Other/modlist.txt","-High\n# other\n");
        put(base/"profiles/Unused/modlist.txt","# untouched\n");
        put(base/"mods/High/meta.ini","[General]\nversion=1.2\nnotes=keep\n");
        put(base/"mods/High/gamedata/a.ltx","original");
        put(base/"mods/Low/gamedata/a.ltx","low");
        xr_mod::ProfileDocument doc;std::string error;
        CHECK(doc.open(base.string(),"Default",error));
        {
            xr_mod::ProfileMutationLock guard(doc,error);CHECK(guard.owns(doc));
            // Collision and kind/path validation must leave all state intact.
            CHECK(!doc.rename_mod("High","Low",guard,error));
            CHECK(!doc.rename_mod("High","../Unsafe",guard,error));
            CHECK(!doc.rename_mod("High","Heading_separator",guard,error));
            // Preflight a backup failure before publishing the folder or the profile.
            fs::create_directory(base/"profiles/Default/modlist.txt.native-backup");
            CHECK(!doc.rename_mod("High","Renamed",guard,error));
            CHECK(get(base/"profiles/Default/modlist.txt")==first && fs::is_directory(base/"mods/High"));
            fs::remove(base/"profiles/Default/modlist.txt.native-backup");
            // Other profiles neither block nor change; a stale record there is ignored.
            put(base/"profiles/Unused/modlist.txt","-Renamed\n");
            CHECK(doc.rename_mod("High","Renamed",guard,error));
            CHECK(get(base/"profiles/Default/modlist.txt")=="\xef\xbb\xbf# header\r\n + Renamed \r\n*opaque\r\n-Low");
            CHECK(get(base/"profiles/Other/modlist.txt")=="-High\n# other\n");
            CHECK(get(base/"profiles/Unused/modlist.txt")=="-Renamed\n");
            put(base/"profiles/Unused/modlist.txt","# untouched\n");
            CHECK(get(base/"profiles/Default/modlist.txt.native-backup")==first);
            CHECK(get(base/"mods/Renamed/meta.ini")=="[General]\nversion=1.2\nnotes=keep\n");
            CHECK(!fs::exists(base/"mods/High"));
            CHECK(doc.rename_mod("Renamed","renamed",guard,error));
            CHECK(doc.rows()[1].name=="renamed" && doc.rows()[1].enabled);
            CHECK(doc.rename_mod("renamed","Final",guard,error));
            fs::create_directory_symlink(base/"mods/Final",base/"mods/Linked");
            CHECK(doc.rename_mod("Linked","RenamedLink",guard,error));
            CHECK(fs::is_symlink(base/"mods/RenamedLink"));
            CHECK(fs::read_symlink(base/"mods/RenamedLink")==(base/"mods/Final"));
            CHECK(!fs::exists(base/"mods/Linked") && !fs::is_symlink(base/"mods/Linked"));
            CHECK(doc.rename_mod("RenamedLink","linked",guard,error));
            CHECK(fs::is_symlink(base/"mods/linked"));
            CHECK(fs::read_symlink(base/"mods/linked")==(base/"mods/Final"));
            CHECK(doc.rename_mod("linked","Linked",guard,error));
            CHECK(fs::is_symlink(base/"mods/Linked"));
            CHECK(fs::is_directory(base/"mods/Final"));
            fs::path ext=base/"external_source";
            fs::create_directories(ext/"gamedata");
            put(ext/"gamedata/mod.ltx","test");
            CHECK(doc.install_symlink("ExternalSym",ext.string(),doc.rows().size(),true,guard,error));
            CHECK(fs::is_symlink(base/"mods/ExternalSym"));
            CHECK(fs::read_symlink(base/"mods/ExternalSym")==ext);
            CHECK(!fs::exists(ext/"meta.ini"));
            CHECK(doc.rows().back().name=="ExternalSym" && doc.rows().back().enabled);
            CHECK(doc.remove(doc.rows().size()-1,error));
            fs::remove(base/"mods/ExternalSym");
            CHECK(doc.save(error,&guard));
            // Creation before a row and at end; separators never enable or discover as mods.
            CHECK(doc.create_separator("Section",0,guard,error));
            CHECK(doc.rows()[0].name=="Section_separator" && !doc.rows()[0].enabled);
            CHECK(fs::is_regular_file(base/"mods/Section_separator/meta.ini"));
            CHECK(!doc.toggle(0,error));
            CHECK(doc.unlisted_mods()==std::vector<std::string>{"Linked"});
            CHECK(!doc.create_separator("section",0,guard,error));
            CHECK(!doc.create_separator("",0,guard,error));
            CHECK(doc.create_separator("Tail",doc.rows().size(),guard,error));
            CHECK(doc.rows().back().name=="Tail_separator");
            put(base/"profiles/Other/modlist.txt",get(base/"profiles/Other/modlist.txt")+"-Section_separator\n");
            CHECK(doc.rename_mod("Section_separator","Core_separator",guard,error));
            CHECK(get(base/"profiles/Other/modlist.txt").find("-Section_separator\n")!=std::string::npos);
            CHECK(!doc.rename_mod("Core_separator","_separator",guard,error));
            // External edits to the active list must prevent all filesystem changes.
            const auto text=get(base/"profiles/Default/modlist.txt");
            put(base/"profiles/Default/modlist.txt",text+"\n# external\n");
            CHECK(!doc.rename_mod("Final","Refused",guard,error));
            CHECK(!doc.create_separator("Refused",0,guard,error));
            CHECK(fs::is_directory(base/"mods/Final") && !fs::exists(base/"mods/Refused_separator"));
            put(base/"profiles/Default/modlist.txt",text);
            // A failed active-profile backup removes only the newly created separator.
            fs::remove(base/"profiles/Default/modlist.txt.native-backup");
            fs::create_directory(base/"profiles/Default/modlist.txt.native-backup");
            CHECK(!doc.create_separator("Backup refused",0,guard,error));
            CHECK(!fs::exists(base/"mods/Backup refused_separator"));
            fs::remove(base/"profiles/Default/modlist.txt.native-backup");
        }
        test_values=@{@"DARWIN_MO2_INSTANCE":@(base.c_str())};test_advanced=@"";
        LauncherCoordinator* organization=[LauncherCoordinator new];[organization build];[organization loadControls];
        organization.modFilter.stringValue=@"";organization.hideDisabledMods.state=NSControlStateValueOff;
        organization.collapsedSeparators=[NSMutableSet new];[organization filterMods:nil];
        NSInteger linkedRow=-1;
        for(NSInteger row=0;row<(NSInteger)organization.visibleModIndexes.count;++row)
            if([[organization modAtRow:row][@"name"] isEqual:@"Linked"]){linkedRow=row;break;}
        CHECK(linkedRow>=0 && [[organization modAtRow:linkedRow][@"symlink"] boolValue]);
        XRModTintRow* linkedTint=(XRModTintRow*)[organization tableView:organization.modsTable rowViewForRow:linkedRow];
        NSTableCellView* linkedName=(NSTableCellView*)[organization tableView:organization.modsTable
            viewForTableColumn:[organization.modsTable tableColumnWithIdentifier:@"name"] row:linkedRow];
        NSTableColumn* installationFile=[organization.modsTable tableColumnWithIdentifier:@"installationfile"];
        NSTableCellView* linkedInstallation=(NSTableCellView*)[organization tableView:organization.modsTable
            viewForTableColumn:installationFile row:linkedRow];
        CHECK(!linkedTint.tint && [linkedName.textField.toolTip containsString:@"Symlink →"]);
        CHECK([linkedInstallation.textField.stringValue isEqual:@"Symlinked"]);
        __block NSString* input=@"Created";
        __block NSInteger choice=NSAlertFirstButtonReturn;
        __block NSInteger clicked=-1;
        IMP oldClicked=method_setImplementation(class_getInstanceMethod(NSTableView.class,@selector(clickedRow)),imp_implementationWithBlock(^NSInteger(NSTableView*){return clicked;}));
        IMP modal=method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),imp_implementationWithBlock(^NSInteger(NSAlert* alert){
            if([alert.accessoryView isKindOfClass:NSTextField.class])((NSTextField*)alert.accessoryView).stringValue=input;
            return choice;
        }));
        NSMenuItem* menu=[NSMenuItem new];
        clicked=0; // Separator context actions must work even though separators cannot select.
        input=@"Renamed section";
        [organization.collapsedSeparators addObject:@"Core_separator"];
        [organization setSeparatorColor:NSColor.redColor forName:@"Core_separator"];
        last_error=nil;[organization renameMod:menu];
        CHECK(!last_error.length);
        CHECK([organization.collapsedSeparators containsObject:@"Renamed section_separator"]);
        CHECK([organization separatorColor:@"Renamed section_separator"]!=nil && [organization separatorColor:@"Core_separator"]==nil);
        [organization editSeparatorColor:menu];
        NSColorPanel* colorPanel=NSColorPanel.sharedColorPanel;
        id organizationPage=[organization forwardingTargetForSelector:@selector(editSeparatorColor:)];
        CHECK(colorPanel.visible);
        colorPanel.color=[NSColor colorWithSRGBRed:0.2 green:0.4 blue:0.6 alpha:1];
        [organizationPage performSelector:@selector(separatorColorPanelChanged:) withObject:colorPanel];
        CHECK(fabs([[organization displayedSeparatorColor:@"Renamed section_separator"] redComponent]-0.2)<0.001);
        CHECK(fabs([[organization separatorColor:@"Renamed section_separator"] redComponent]-1.0)<0.001);
        [organizationPage performSelector:@selector(saveSeparatorColorEdit:) withObject:nil];
        CHECK(!colorPanel.visible);
        CHECK(fabs([[organization separatorColor:@"Renamed section_separator"] redComponent]-0.2)<0.001);
        [organization restoreModView];
        CHECK(fabs([[organization separatorColor:@"Renamed section_separator"] blueComponent]-0.6)<0.001);
        XRModSeparatorRow* colored=(XRModSeparatorRow*)[organization tableView:organization.modsTable rowViewForRow:0];
        CHECK(colored.tint!=nil && [colored.accessibilityRole isEqual:NSAccessibilityButtonRole]);
        [organization editSeparatorColor:menu];colorPanel.color=NSColor.greenColor;
        [organizationPage performSelector:@selector(separatorColorPanelChanged:) withObject:colorPanel];
        [organizationPage performSelector:@selector(cancelSeparatorColorEdit:) withObject:nil];
        CHECK([organization separatorColor:@"Renamed section_separator"]!=nil);
        [organization editSeparatorColor:menu];
        [organizationPage performSelector:@selector(resetSeparatorColorEdit:) withObject:nil];
        CHECK([organization separatorColor:@"Renamed section_separator"]==nil);
        choice=NSAlertFirstButtonReturn;input=@"Created";
        [organization newSeparator:menu];
        CHECK(organization.modSession->document.rows()[0].name=="Created_separator");
        // Whole-bar click toggles collapse; only the drag grip yields to table reorder.
        [organization.pages selectTabViewItemAtIndex:1];[organization.panel orderFront:nil];
        [organization.panel.contentView layoutSubtreeIfNeeded];
        {
            XRModSeparatorRow* row=(XRModSeparatorRow*)[organization.modsTable rowViewAtRow:0 makeIfNecessary:YES];
            [row layoutSubtreeIfNeeded];
            CHECK(row.dragHandle!=nil);
            BOOL hasDisclosure=NO; for(NSView* sub in row.subviews) if([sub isKindOfClass:NSButton.class]) hasDisclosure=YES;
            CHECK(!hasDisclosure);
            NSPoint titleLocal=NSMakePoint(NSMidX(row.titleLabel.frame),NSMidY(row.bounds));
            NSPoint barLocal=NSMakePoint(NSWidth(row.bounds)-10,NSMidY(row.bounds));
            NSPoint gripLocal=NSMakePoint(NSMidX([row dragHandleHitBounds]),NSMidY(row.bounds));
            NSView* titleHit=[row hitTest:[row.superview convertPoint:titleLocal fromView:row]];
            NSView* barHit=[row hitTest:[row.superview convertPoint:barLocal fromView:row]];
            NSView* gripHit=[row hitTest:[row.superview convertPoint:gripLocal fromView:row]];
            CHECK(titleHit==row);
            CHECK(barHit==row);
            CHECK(gripHit==nil);
            auto mouse=^NSEvent*(NSEventType type, NSPoint local){
                NSPoint point=[row convertPoint:local toView:nil];
                return [NSEvent mouseEventWithType:type location:point modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:organization.panel.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
            };
            [NSApp postEvent:mouse(NSEventTypeLeftMouseUp, barLocal) atStart:YES];
            [barHit mouseDown:mouse(NSEventTypeLeftMouseDown, barLocal)];
            CHECK([organization.collapsedSeparators containsObject:@"Created_separator"]);
            [NSApp postEvent:mouse(NSEventTypeLeftMouseUp, titleLocal) atStart:YES];
            [titleHit mouseDown:mouse(NSEventTypeLeftMouseDown, titleLocal)];
            CHECK(![organization.collapsedSeparators containsObject:@"Created_separator"]);
        }
        [organization setSeparatorColor:[NSColor colorWithSRGBRed:0.2 green:0.4 blue:0.6 alpha:1] forName:@"Created_separator"];
        CHECK(get(base/"mods/Created_separator/meta.ini").find("color=@Variant")!=std::string::npos);
        // Verify Send to Separator submenu items retain their separator names
        NSMenu* sendMenu=[[NSMenu alloc] initWithTitle:@"Send to Separator"];
        [organization menuNeedsUpdate:sendMenu];
        CHECK(sendMenu.numberOfItems>0);
        for(NSMenuItem* item in sendMenu.itemArray){
            [organization validateMenuItem:item];
            CHECK(![item.title hasPrefix:@"Send "]);
        }
        [organization.panel.contentView layoutSubtreeIfNeeded];
        NSView* organizationView=organization.panel.contentView;
        NSBitmapImageRep* organizationImage=[organizationView bitmapImageRepForCachingDisplayInRect:organizationView.bounds];
        [organizationView cacheDisplayInRect:organizationView.bounds toBitmapImageRep:organizationImage];
        [[organizationImage representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[test_root stringByAppendingPathComponent:@"page-organization.png"] atomically:YES];
        CHECK([organization separatorColor:@"Core_separator"]==nil);
        // Filtered rename resolves the underlying mod, preserving activation and position.
        NSString* enabledCount=organization.modEnabledCount.stringValue;
        organization.modFilter.stringValue=@"Final";[organization filterMods:nil];input=@"UI renamed";
        for(NSUInteger row=0;row<organization.visibleModIndexes.count;++row)
            if([[organization modAtRow:row][@"name"] isEqual:@"Final"])clicked=row;
        CHECK(clicked>=0);
        [organization renameMod:menu];
        CHECK(get(base/"profiles/Other/modlist.txt")=="-High\n# other\n-Section_separator\n");
        CHECK([organization.modEnabledCount.stringValue isEqual:enabledCount]);
        method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),modal);
        method_setImplementation(class_getInstanceMethod(NSTableView.class,@selector(clickedRow)),oldClicked);
        if(organization.modSession->scanCancel)*organization.modSession->scanCancel=true;
        [organization.panel close];
    }
    // Batch moves, menu targeting and editing shortcuts use a separate instance.
    {
        namespace fs=std::filesystem;
        fs::path base=fs::path(test_root.fileSystemRepresentation)/"batch";
        auto put=[&](const fs::path& path,const std::string& text){fs::create_directories(path.parent_path());std::ofstream(path,std::ios::binary)<<text;};
        auto get=[&](const fs::path& path){std::ifstream in(path,std::ios::binary);return std::string(std::istreambuf_iterator<char>(in),{});};
        put(base/"ModOrganizer.ini","[General]\nselected_profile=Default\n");
        const std::string original="\xef\xbb\xbf# header\r\n+E\r\n-Three_separator\r\n-D\r\n+C\r\n-Two_separator\r\n-B\r\n+A\r\n-One_separator\r\n*opaque\r\n";
        const auto list=base/"profiles/Default/modlist.txt";
        put(list,original);put(base/"profiles/Other/modlist.txt","-A\n+C\n");
        for(const char* name:{"A","B","C","D","E"})put(base/"mods"/name/"gamedata/a.ltx",name);
        // Core boundary semantics: interleaved/noncontiguous sources move as one block.
        xr_mod::ProfileDocument document;std::string error;
        CHECK(document.open(base.string(),"Default",error));
        auto unchanged=document.serialize();
        CHECK(!document.move_many({},0,error) && document.serialize()==unchanged);
        CHECK(!document.move_many({1,1},0,error) && document.serialize()==unchanged);
        CHECK(!document.move_many({1,99},0,error) && document.serialize()==unchanged);
        CHECK(!document.move_many({1},99,error) && document.serialize()==unchanged);
        CHECK(document.move_many({5,1},6,error));
        CHECK(document.rows()[4].name=="A" && document.rows()[5].name=="D");
        CHECK(document.rows()[4].enabled && !document.rows()[5].enabled);
        CHECK(document.serialize().substr(0,3)=="\xef\xbb\xbf" && document.serialize().find("*opaque\r\n")!=std::string::npos);
        CHECK(document.open(base.string(),"Default",error));
        CHECK(document.move_many({1,2},1,error) && document.serialize()==original);
        CHECK(document.move_many({0,1,2,3,4,5,6,7},8,error) && document.serialize()==original);
        test_values=@{@"DARWIN_MO2_INSTANCE":@(base.c_str())};test_advanced=@"";
        LauncherCoordinator* batch=[LauncherCoordinator new];[batch build];[batch loadControls];
        batch.modFilter.stringValue=@"";batch.hideDisabledMods.state=NSControlStateValueOff;
        batch.collapsedSeparators=[NSMutableSet new];[batch filterMods:nil];
        CHECK(batch.modsTable.allowsMultipleSelection);
        CHECK([batch.mods[1][@"priority"] isEqual:@"2"] && [batch.mods[2][@"priority"] isEqual:@"3"]);
        auto visible=[&](NSString* name)->NSInteger{
            for(NSUInteger row=0;row<batch.visibleModIndexes.count;++row)
                if([[batch modAtRow:row][@"name"] isEqual:name])return row;
            return -1;
        };
        auto select=[&](NSArray* names){
            NSMutableIndexSet* indexes=[NSMutableIndexSet new];
            for(NSString* name in names){NSInteger row=visible(name);CHECK(row>=0);if(row>=0)[indexes addIndex:row];}
            [batch.modsTable selectRowIndexes:indexes byExtendingSelection:NO];
        };
        select(@[@"A",@"D"]);
        NSMenuItem* enable=[NSMenuItem new];enable.action=@selector(setContextModsEnabled:);enable.tag=1;
        CHECK([batch validateMenuItem:enable]);[batch setContextModsEnabled:enable];
        CHECK(batch.modSession->document.rows()[1].enabled && batch.modSession->document.rows()[5].enabled);
        auto bothEnabled=get(list);[batch setContextModsEnabled:enable];CHECK(get(list)==bothEnabled);
        enable.tag=0;[batch setContextModsEnabled:enable];
        CHECK(!batch.modSession->document.rows()[1].enabled && !batch.modSession->document.rows()[5].enabled);
        put(list,original);[batch reloadModsWithProfile:@""];[batch filterMods:nil];
        [batch.modsTable selectAll:nil];CHECK([batch selectedModNames].count==5);
        select(@[@"A",@"D"]);
        CHECK([[batch selectedModNames] isEqual:(@[@"A",@"D"])]);
        [batch filterMods:nil];[batch updateModRows];
        CHECK([[batch selectedModNames] isEqual:(@[@"A",@"D"])]);
        // Right-click inside a group preserves it; an outside row becomes the target.
        [batch.pages selectTabViewItemAtIndex:1];[batch.panel makeKeyAndOrderFront:nil];
        [batch.panel.contentView layoutSubtreeIfNeeded];
        auto contextEvent=[&](NSString* name){NSRect rect=[batch.modsTable rectOfRow:visible(name)];NSPoint point=[batch.modsTable convertPoint:NSMakePoint(100,NSMidY(rect)) toView:nil];return [NSEvent mouseEventWithType:NSEventTypeRightMouseDown location:point modifierFlags:0 timestamp:1 windowNumber:batch.panel.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];};
        [batch.modsTable menuForEvent:contextEvent(@"A")];
        CHECK(batch.modsTable.selectedRowIndexes.count==2);
        [batch.modsTable menuForEvent:contextEvent(@"C")];
        CHECK([[batch selectedModNames] isEqual:@[@"C"]]);
        select(@[@"A",@"D"]);
        XRFixtureDrag* drag=[XRFixtureDrag new];drag.draggingSource=batch.modsTable;
        drag.draggingPasteboard=[NSPasteboard pasteboardWithUniqueName];
        auto prepare=[&](NSArray* names){
            [drag.draggingPasteboard clearContents];NSMutableArray* items=[NSMutableArray new];
            for(NSString* name in names){id item=[batch tableView:batch.modsTable pasteboardWriterForRow:visible(name)];CHECK(item!=nil);if(item)[items addObject:item];}
            CHECK([drag.draggingPasteboard writeObjects:items]);
        };
        prepare(@[@"D",@"A"]); // Pasteboard order must not reverse source order.
        CHECK([batch tableView:batch.modsTable validateDrop:(id)drag proposedRow:visible(@"Three_separator") proposedDropOperation:NSTableViewDropAbove]==NSDragOperationMove);
        CHECK([batch tableView:batch.modsTable acceptDrop:(id)drag row:visible(@"Three_separator") dropOperation:NSTableViewDropAbove]);
        CHECK(batch.modSession->document.rows()[4].name=="A" && batch.modSession->document.rows()[5].name=="D");
        CHECK([[batch selectedModNames] isEqual:(@[@"A",@"D"])]);
        CHECK(get(list.string()+".native-backup")==original);
        // Dropping on a separator spring-loads it, then moves mods to the end of its section.
        [batch.collapsedSeparators addObject:@"Three_separator"];
        [batch filterMods:nil];prepare(@[@"A"]);
        NSInteger threeRow=visible(@"Three_separator");
        CHECK([batch tableView:batch.modsTable validateDrop:(id)drag proposedRow:threeRow
            proposedDropOperation:NSTableViewDropOn]==NSDragOperationMove);
        for(int i=0;i<30 && [batch.collapsedSeparators containsObject:@"Three_separator"];++i)
            [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        CHECK(![batch.collapsedSeparators containsObject:@"Three_separator"]);
        CHECK([batch tableView:batch.modsTable acceptDrop:(id)drag row:visible(@"Three_separator")
            dropOperation:NSTableViewDropOn]);
        auto afterDrop=batch.modSession->document.rows();
        auto separatorAt=std::find_if(afterDrop.begin(),afterDrop.end(),[](const auto& r){return r.name=="Three_separator";});
        auto movedAt=std::find_if(afterDrop.begin(),afterDrop.end(),[](const auto& r){return r.name=="A";});
        CHECK(separatorAt!=afterDrop.end() && movedAt>separatorAt &&
              (std::next(movedAt)==afterDrop.end() || std::next(movedAt)->separator));
        [batch.collapsedSeparators addObject:@"Three_separator"];
        [batch filterMods:nil];threeRow=visible(@"Three_separator");
        CHECK([batch tableView:batch.modsTable validateDrop:(id)drag proposedRow:threeRow
            proposedDropOperation:NSTableViewDropOn]==NSDragOperationMove);
        for(int i=0;i<30 && [batch.collapsedSeparators containsObject:@"Three_separator"];++i)
            [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        CHECK(![batch.collapsedSeparators containsObject:@"Three_separator"]);
        CHECK([batch tableView:batch.modsTable validateDrop:(id)drag proposedRow:0
            proposedDropOperation:NSTableViewDropAbove]==NSDragOperationMove);
        CHECK([batch.collapsedSeparators containsObject:@"Three_separator"]);
        put(list,original);[batch reloadModsWithProfile:@""];
        batch.collapsedSeparators=[NSMutableSet new];[batch filterMods:nil];select(@[@"A",@"D"]);
        // Populate all separators even when collapsed or hidden by search.
        NSMenu* destinations=nil;
        for(NSMenuItem* item in batch.modsTable.menu.itemArray)
            if([item.title isEqual:@"Send to Separator"])destinations=item.submenu;
        CHECK(destinations!=nil);[batch menuNeedsUpdate:destinations];CHECK(destinations.numberOfItems==3);
        __block NSInteger clicked=visible(@"A");
        IMP oldClicked=method_setImplementation(class_getInstanceMethod(NSTableView.class,@selector(clickedRow)),imp_implementationWithBlock(^NSInteger(NSTableView*){return clicked;}));
        NSMenuItem* destination=destinations.itemArray[0];
        CHECK([destination.representedObject isEqual:@"One_separator"] && [batch validateMenuItem:destination]);
        [batch.collapsedSeparators addObject:@"One_separator"];
        [batch sendModsToSeparator:destination];
        CHECK(batch.modSession->document.rows()[2].name=="A" && batch.modSession->document.rows()[3].name=="D");
        CHECK(![batch.collapsedSeparators containsObject:@"One_separator"]);
        CHECK([[batch selectedModNames] isEqual:(@[@"A",@"D"])]);
        __block NSString* input=@"1";__block NSInteger answer=NSAlertFirstButtonReturn;
        IMP modal=method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),imp_implementationWithBlock(^NSInteger(NSAlert* alert){((NSTextField*)alert.accessoryView).stringValue=input;return answer;}));
        NSMenuItem* action=[NSMenuItem new];action.action=@selector(setModPriority:);
        clicked=visible(@"A");[batch setModPriority:action];
        CHECK(batch.modSession->document.rows()[0].name=="A" && batch.modSession->document.rows()[1].name=="D");
        CHECK([batch.mods[0][@"priority"] isEqual:@"1"] && [batch.mods[1][@"priority"] isEqual:@"2"]);
        CHECK(!batch.modSession->document.rows()[1].enabled);
        // Right-click an unselected mod acts only on that mod.
        clicked=visible(@"E");input=@"3";[batch setModPriority:action];
        CHECK(batch.modSession->document.rows()[2].name=="E");
        auto saved=get(list);clicked=visible(@"E");last_error=nil;input=@"3bad";[batch setModPriority:action];
        CHECK(last_error.length>0 && get(list)==saved);
        input=@"0";[batch setModPriority:action];CHECK(get(list)==saved);
        answer=NSAlertSecondButtonReturn;input=@"1";[batch setModPriority:action];CHECK(get(list)==saved);
        clicked=visible(@"One_separator");CHECK(![batch validateMenuItem:action]);
        [batch menuNeedsUpdate:batch.modsTable.menu];
        NSMenuItem* installInSeparator=[batch.modsTable.menu itemWithTitle:@"Install Mod…"];
        NSMenuItem* collapse=[batch.modsTable.menu itemWithTitle:@"Collapse All Separators"];
        NSMenuItem* expand=[batch.modsTable.menu itemWithTitle:@"Expand All Separators"];
        CHECK(installInSeparator && collapse && expand && !installInSeparator.hidden && !collapse.hidden && !expand.hidden);
        clicked=visible(@"A");[batch menuNeedsUpdate:batch.modsTable.menu];
        CHECK(installInSeparator.hidden && collapse.hidden && expand.hidden);
        method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),modal);
        method_setImplementation(class_getInstanceMethod(NSTableView.class,@selector(clickedRow)),oldClicked);
        // A filtered drop below the list means the real profile end, not the last visible gap.
        batch.modFilter.stringValue=@"A";[batch filterMods:nil];prepare(@[@"A"]);
        CHECK([batch tableView:batch.modsTable acceptDrop:(id)drag row:batch.visibleModIndexes.count dropOperation:NSTableViewDropAbove]);
        CHECK(batch.modSession->document.rows().back().name=="A");
        // Reject duplicate payloads and stale snapshots, retaining the disk contents.
        prepare(@[@"A"]);saved=get(list);
        CHECK(batch.modSession->document.move(0,1,error));
        CHECK(![batch tableView:batch.modsTable acceptDrop:(id)drag row:0 dropOperation:NSTableViewDropAbove] && get(list)==saved);
        [batch revertMods:nil];batch.modFilter.stringValue=@"";[batch filterMods:nil];prepare(@[@"A",@"A"]);
        CHECK(![batch tableView:batch.modsTable acceptDrop:(id)drag row:0 dropOperation:NSTableViewDropAbove] && get(list)==saved);
        prepare(@[@"A"]);put(list,saved+"# external\r\n");
        CHECK(![batch tableView:batch.modsTable acceptDrop:(id)drag row:0 dropOperation:NSTableViewDropAbove]);
        CHECK(get(list)==saved+"# external\r\n");
        CHECK(get(base/"profiles/Other/modlist.txt")=="-A\n+C\n");
        // A folder dropped above a mod opens link confirmation and uses that placement.
        [batch reloadModsWithProfile:@""];[batch filterMods:nil];
        auto external=base/"Dropped folder";
        put(external/"gamedata/link.ltx","external");
        drag.draggingSource=nil;
        [drag.draggingPasteboard clearContents];
        CHECK([drag.draggingPasteboard writeObjects:@[[NSURL fileURLWithPath:@(external.c_str()) isDirectory:YES]]]);
        __block NSUInteger linkPrompts=0;
        __block NSInteger linkResponse=NSAlertSecondButtonReturn;
        IMP linkModal=method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),
            imp_implementationWithBlock(^NSInteger(NSAlert* alert){
                CHECK([alert.messageText isEqual:@"Install Mod as Symlink"]);
                ++linkPrompts;
                return linkResponse;
            }));
        NSInteger beforeRow=visible(@"A");
        CHECK(beforeRow>=0);
        CHECK([batch tableView:batch.modsTable acceptDrop:(id)drag row:beforeRow dropOperation:NSTableViewDropAbove]);
        for(int i=0;i<50 && linkPrompts<1;++i)[NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        CHECK(linkPrompts==1 && !fs::exists(base/"mods/Dropped folder"));
        linkResponse=NSAlertFirstButtonReturn;
        NSInteger installSection=visible(@"Three_separator");
        CHECK([batch tableView:batch.modsTable acceptDrop:(id)drag row:installSection dropOperation:NSTableViewDropOn]);
        for(int i=0;i<50 && linkPrompts<2;++i)[NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
        CHECK(linkPrompts==2 && fs::is_symlink(base/"mods/Dropped folder"));
        XRSettingsBackgroundView* dropView=(XRSettingsBackgroundView*)batch.panel.contentView;
        CHECK([dropView respondsToSelector:@selector(draggingEnded:)]);
        [dropView draggingEnded:(id)drag];
        CHECK([batch.modsTable respondsToSelector:@selector(draggingExited:)]);
        CHECK([batch.modsTable respondsToSelector:@selector(draggingEnded:)]);
        [batch.modsTable draggingExited:(id)drag];
        [batch.modsTable draggingEnded:(id)drag];
        CHECK(!fs::exists(external/"meta.ini"));
        auto linkedRows=batch.modSession->document.rows();
        auto linked=std::find_if(linkedRows.begin(),linkedRows.end(),[](const auto& row){return row.name=="Dropped folder";});
        auto linkedSection=std::find_if(linkedRows.begin(),linkedRows.end(),[](const auto& row){return row.name=="Three_separator";});
        CHECK(linked!=linkedRows.end() && linkedSection!=linkedRows.end() && linked>linkedSection &&
              (std::next(linked)==linkedRows.end() || std::next(linked)->separator));
        method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),linkModal);

        // Native Edit > Select All reaches both launcher and alert field editors.
        auto commandA=[&](NSTextField* field){
            [field.window makeKeyAndOrderFront:nil];
            [field selectText:nil];
            // Prohibited fixture activation has no OS key window; supply the tested
            // window to AppKit's responder lookup without activating a real app.
            IMP keyWindow=method_setImplementation(class_getInstanceMethod(NSApplication.class,@selector(keyWindow)),imp_implementationWithBlock(^NSWindow*(NSApplication*){return field.window;}));
            IMP mainWindow=method_setImplementation(class_getInstanceMethod(NSApplication.class,@selector(mainWindow)),imp_implementationWithBlock(^NSWindow*(NSApplication*){return field.window;}));
            NSTextView* editor=(NSTextView*)field.currentEditor;CHECK(editor!=nil);editor.selectedRange=NSMakeRange(1,0);
            NSEvent* key=[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:NSEventModifierFlagCommand timestamp:1 windowNumber:field.window.windowNumber context:nil characters:@"a" charactersIgnoringModifiers:@"a" isARepeat:NO keyCode:0];
            CHECK([NSApp.mainMenu performKeyEquivalent:key]);
            CHECK(NSEqualRanges(editor.selectedRange,NSMakeRange(0,editor.string.length)));
            method_setImplementation(class_getInstanceMethod(NSApplication.class,@selector(keyWindow)),keyWindow);
            method_setImplementation(class_getInstanceMethod(NSApplication.class,@selector(mainWindow)),mainWindow);
        };
        CHECK(batch.controls[@"DARWIN_FLAGS"]); // Startup flags remain accessible on Play.
        NSAlert* textAlert=[NSAlert new];textAlert.messageText=@"Fixture text field";
        NSTextField* field=[NSTextField textFieldWithString:@"A new mod name"];field.frame=NSMakeRect(0,0,300,26);textAlert.accessoryView=field;
        [textAlert layout];commandA(field);[textAlert.window orderOut:nil];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
        if(batch.modSession->scanCancel)*batch.modSession->scanCancel=true;
        [drag.draggingPasteboard releaseGlobally];[batch.panel close];
    }
    // New profile starts blank by default and can explicitly copy the current profile.
    {
        namespace fs=std::filesystem;
        // Previous loose-resource cases are complete; subsequent selection tests need a clean base.
        for(const char* path:{"gamedata/configs","gamedata/materials","gamedata/scripts","gamedata/shaders"})
            fs::remove_all(fs::path(test_root.fileSystemRepresentation)/path);
        const auto base=fs::path(test_root.fileSystemRepresentation)/"profile-actions";
        auto put=[&](const fs::path& path,const std::string& text){fs::create_directories(path.parent_path());std::ofstream(path,std::ios::binary)<<text;};
        auto get=[&](const fs::path& path){std::ifstream in(path,std::ios::binary);return std::string(std::istreambuf_iterator<char>(in),{});};
        const std::string ini="[General]\nselected_profile=Original\ngamePath=Z:"+std::string(test_root.UTF8String)+"\n[Settings]\nprofiles_directory=custom-profiles\n";
        const std::string original="\xef\xbb\xbf# header\r\n+High\r\n-Section_separator\r\n-Low\r\n*opaque";
        const auto folder=base/"custom-profiles";
        put(base/"ModOrganizer.ini",ini);put(folder/"Original/modlist.txt",original);
        put(folder/"Original/settings.ini","settings");put(folder/"Original/nested/extra.txt","extra");
        for(const char* name:{"High","Low"}) {
            put(base/"mods"/name/"gamedata/a.ltx",name);
            fs::last_write_time(base/"mods"/name,fs::file_time_type::clock::now()-std::chrono::seconds(10));
        }
        test_values=@{@"DARWIN_MO2_INSTANCE":@(base.c_str()),@"DARWIN_RAW_MOUSE":@"0"};test_advanced=@"";
        LauncherCoordinator* profiles=[LauncherCoordinator new];[profiles build];[profiles loadControls];
        [profiles.pages selectTabViewItemAtIndex:1];[profiles.panel orderFront:nil];
        CHECK(!profiles.controls[@"DARWIN_RAW_MOUSE"]);
        __block NSString* input=@"Copy";
        __block NSString* defaultName;
        __block NSInteger answer=NSAlertFirstButtonReturn;
        __block BOOL changeOverride=NO;
        __block BOOL copyCurrent=NO;
        IMP modal=method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),imp_implementationWithBlock(^NSInteger(NSAlert* alert){
            NSStackView* accessory=(NSStackView*)alert.accessoryView;
            NSTextField* field=(NSTextField*)accessory.arrangedSubviews.firstObject;
            defaultName=field.stringValue;field.stringValue=input;
            if(accessory.arrangedSubviews.count>1)
                ((NSButton*)accessory.arrangedSubviews[1]).state=copyCurrent?NSControlStateValueOn:NSControlStateValueOff;
            if(changeOverride)setenv("DARWIN_MO2_PROFILE","Original",1);
            return answer;
        }));
        NSPopUpButton* picker=(NSPopUpButton*)profiles.controls[@"DARWIN_MO2_PROFILE"];
        auto pickNew=[&] {
            NSMenuItem* item=[picker.menu itemWithTag:XRNewModProfileItemTag];
            CHECK(item==picker.lastItem && [item.title isEqual:@"New profile"]);
            [profiles menuNeedsUpdate:picker.menu];
            CHECK(item.enabled);
            [picker selectItem:item];
            [NSApp sendAction:picker.action to:picker.target from:picker];
        };
        last_error=nil;pickNew();
        CHECK([defaultName isEqual:@"New profile"] && !last_error.length);
        const auto blank=get(folder/"Copy/modlist.txt");
        CHECK(blank.find("-High")!=std::string::npos && blank.find("-Low")!=std::string::npos &&
              blank.find("+High")==std::string::npos && get(folder/"Original/modlist.txt")==original);
        CHECK(!fs::exists(folder/"Copy/settings.ini") && !fs::exists(folder/"Copy/nested/extra.txt"));
        CHECK([persisted[@"DARWIN_MO2_PROFILE"] isEqual:@"Copy"]);
        CHECK([persisted[@"DARWIN_RAW_MOUSE"] isEqual:@"0"]); // Creating a profile does not apply other draft settings.
        CHECK(get(base/"ModOrganizer.ini")==ini);
        copyCurrent=YES;input=@"Copied profile";pickNew();
        CHECK(get(folder/"Copied profile/modlist.txt")==blank && !fs::exists(folder/"Copied profile/settings.ini"));
        // Copy the original source explicitly after selecting it again.
        [profiles reloadModsWithProfile:@"Original"];copyCurrent=YES;input=@"Original duplicate";pickNew();
        CHECK(get(folder/"Original duplicate/modlist.txt")==original);
        CHECK(get(folder/"Original duplicate/settings.ini")=="settings" && get(folder/"Original duplicate/nested/extra.txt")=="extra");
        copyCurrent=NO;[profiles reloadModsWithProfile:@"Copy"];CHECK([profiles saveModSelection]);
        input=@"Cancelled";answer=NSAlertSecondButtonReturn;pickNew();
        CHECK(!fs::exists(folder/"Cancelled") && [persisted[@"DARWIN_MO2_PROFILE"] isEqual:@"Copy"]);
        CHECK([[profiles valueOfControl:picker] isEqual:@"Copy"]);
        answer=NSAlertFirstButtonReturn;
        for(NSString* invalid in @[@"",@"../outside",@"copy"]) {
            input=invalid;last_error=nil;pickNew();CHECK(last_error.length);
            CHECK([persisted[@"DARWIN_MO2_PROFILE"] isEqual:@"Copy"]);
        }
        store_failures=1;input=@"Created but unselected";last_error=nil;pickNew();
        const auto unselected=get(folder/"Created but unselected/modlist.txt");
        CHECK(unselected.find("+High")==std::string::npos && unselected.find("+Low")==std::string::npos);
        CHECK([last_error containsString:@"could not be selected"]);
        CHECK([persisted[@"DARWIN_MO2_PROFILE"] isEqual:@"Copy"] && [[profiles valueOfControl:picker] isEqual:@"Copy"]);
        input=@"Changed selection";changeOverride=YES;last_error=nil;pickNew();
        CHECK(!fs::exists(folder/"Changed selection") && last_error.length);
        [profiles reloadModsWithProfile:@"Copy"];
        CHECK(![profiles canCreateModProfile]);
        unsetenv("DARWIN_MO2_PROFILE");[profiles reloadModsWithProfile:@"Copy"];changeOverride=NO;
        profiles.modSession->busy=true;
        [profiles menuNeedsUpdate:picker.menu];
        CHECK(!picker.lastItem.enabled);
        profiles.modSession->busy=false;
        if(profiles.modSession->scanCancel)*profiles.modSession->scanCancel=true;
        [profiles.panel close];

        // Empty installations can create their first blank profile.
        const auto empty=base/"empty";put(empty/"ModOrganizer.ini","[General]\nselected_profile=Absent\ngamePath=Z:"+std::string(test_root.UTF8String)+"\n");
        fs::create_directories(empty/"mods");
        test_values=@{@"DARWIN_MO2_INSTANCE":@(empty.c_str())};
        LauncherCoordinator* first=[LauncherCoordinator new];[first build];[first loadControls];
        NSPopUpButton* emptyPicker=(NSPopUpButton*)first.controls[@"DARWIN_MO2_PROFILE"];
        [first menuNeedsUpdate:emptyPicker.menu];
        CHECK([first canCreateModProfile] && emptyPicker.lastItem.enabled);
        if(first.modSession->scanCancel)*first.modSession->scanCancel=true;
        [first.panel close];
        method_setImplementation(class_getInstanceMethod(NSAlert.class,@selector(runModal)),modal);
    }
    // The new base-game picker validates before saving and restarts only for a
    // different valid installation. Preference writes and restarts are faked.
    test_values=@{};test_advanced=@"";
    for(NSString* key in @[@"DARWIN_MO2_INSTANCE",@"DARWIN_MO2_PROFILE"]) { unsetenv(key.UTF8String);[g_sources removeObjectForKey:key]; }
    LauncherCoordinator* selecting=[LauncherCoordinator new];[selecting build];[selecting loadControls];
    int beforeSelection=test_restarts;
    SettingsStore::set_preference(@"FsgamePath",@"/previous/fsgame.ltx");
    CHECK(![selecting selectGameDirectory:[test_root stringByAppendingPathComponent:@"Missing game"]]);
    CHECK(test_restarts==beforeSelection && [SettingsStore::copy_preference(@"FsgamePath") isEqual:@"/previous/fsgame.ltx"]);
    NSString* another=[test_root stringByAppendingPathComponent:@"Another game"];
    write([another stringByAppendingPathComponent:@"fsgame.ltx"],@"fixture");
    CHECK(![selecting selectGameDirectory:another] && test_restarts==beforeSelection);
    [NSFileManager.defaultManager createDirectoryAtPath:[another stringByAppendingPathComponent:@"gamedata"] withIntermediateDirectories:YES attributes:nil error:nil];
    installation_fixture(another.fileSystemRepresentation);
    SettingsStore::set_preference(kReselectKey,@YES);
    CHECK([selecting selectGameDirectory:another]);
    CHECK(test_restarts==beforeSelection+1 && [SettingsStore::copy_preference(@"FsgamePath") isEqual:[another stringByAppendingPathComponent:@"fsgame.ltx"]]);
    CHECK(!SettingsStore::copy_preference(kReselectKey));
    CHECK([selecting selectGameDirectory:test_root] && test_restarts==beforeSelection+1);
    CHECK([InstallationService::working_directory() isEqual:test_root]);
    [selecting.panel close];
    // Switching the base game is not blocked by a failing MO2 profile, keeps MO2 whose
    // gamePath is the new folder, and rejects MO2 that manages another game.
    {
        NSString* (^wine)(NSString*) = ^NSString*(NSString* path) {
            return [@"Z:" stringByAppendingString:[path stringByReplacingOccurrencesOfString:@"/" withString:@"\\\\"]];
        };
        NSString* matched=[test_root stringByAppendingPathComponent:@"Matched game"];
        NSString* other=[test_root stringByAppendingPathComponent:@"Other game"];
        for(NSString* game in @[matched,other]) {
            installation_fixture(game.fileSystemRepresentation);
            [NSFileManager.defaultManager createDirectoryAtPath:[game stringByAppendingPathComponent:@"gamedata"] withIntermediateDirectories:YES attributes:nil error:nil];
        }
        NSString* organizer=[test_root stringByAppendingPathComponent:@"Switch MO2"];
        write([organizer stringByAppendingPathComponent:@"ModOrganizer.ini"],[NSString stringWithFormat:
            @"[General]\ngamePath=@ByteArray(%@)\nselected_profile=@ByteArray(Default)\n",wine(matched)]);
        write([organizer stringByAppendingPathComponent:@"profiles/Default/modlist.txt"],@"+Missing enabled\n");
        xr_mod::MO2Installation parsed;std::string parseError;
        CHECK(xr_mod::read_mo2_installation(organizer.fileSystemRepresentation,parsed,parseError));
        CHECK([@(parsed.game_directory.c_str()) isEqual:matched]);
        test_values=@{@"DARWIN_MO2_INSTANCE":organizer,@"DARWIN_MO2_PROFILE":@"Default"};
        LauncherCoordinator* switching=[LauncherCoordinator new];[switching build];[switching loadControls];
        CHECK(switching.modsError.length); // missing enabled mod
        int before=test_restarts;last_error=nil;
        CHECK([switching selectGameDirectory:matched] && test_restarts==before+1);
        CHECK([test_values[@"DARWIN_MO2_INSTANCE"] isEqual:organizer] && !last_error);
        CHECK(![switching selectGameDirectory:other] && test_restarts==before+1);
        CHECK([test_values[@"DARWIN_MO2_INSTANCE"] isEqual:organizer]);
        CHECK([last_error containsString:@"does not match"]);
        CHECK([SettingsStore::copy_preference(@"FsgamePath") isEqual:[matched stringByAppendingPathComponent:@"fsgame.ltx"]]);
        // An untranslatable game path cannot prove a matching installation.
        write([organizer stringByAppendingPathComponent:@"ModOrganizer.ini"],
            @"[General]\ngamePath=@ByteArray(C:\\\\Games\\\\Anomaly)\nselected_profile=@ByteArray(Default)\n");
        test_values=@{@"DARWIN_MO2_INSTANCE":organizer};last_error=nil;
        CHECK(![switching selectGameDirectory:matched] && [test_values[@"DARWIN_MO2_INSTANCE"] isEqual:organizer] && [last_error containsString:@"cannot be verified"]);
        [switching.panel close];
    }
    // MO2 picks must survive closing without Play, while saving only their own
    // preference keys. Exercise the production picker completion and profile path.
    NSString* firstMO2=[test_root stringByAppendingPathComponent:@"Selection A"];
    NSString* secondMO2=[test_root stringByAppendingPathComponent:@"Selection B"];
    for(NSString* folder in @[firstMO2,secondMO2]) {
        write([folder stringByAppendingPathComponent:@"ModOrganizer.ini"],@"[General]\nselected_profile=@ByteArray(Default)\n");
        write([folder stringByAppendingPathComponent:@"profiles/Default/modlist.txt"],@"");
        write([folder stringByAppendingPathComponent:@"profiles/Other/modlist.txt"],@"");
        write([folder stringByAppendingPathComponent:@"profiles/Missing/modlist.txt"],@"+Absent\n");
        write([folder stringByAppendingPathComponent:@"mods/.fixture"],@"");
    }
    test_values=@{@"DARWIN_MO2_INSTANCE":firstMO2,@"DARWIN_RAW_MOUSE":@"0",@"DARWIN_FLAGS":@"-dbg"};
    test_advanced=@"MTL_CAPTURE_ENABLED=0";
    LauncherCoordinator* picked=[LauncherCoordinator new];[picked build];[picked loadControls];
    CHECK(!picked.controls[@"DARWIN_RAW_MOUSE"]);
    CHECK([picked.draftSettings[@"DARWIN_RAW_MOUSE"] isEqual:@"1"]);
    [picked applyValue:@"--devtools" toControl:picked.controls[@"DARWIN_FLAGS"]]; [picked refreshEffectiveSettings];
    picked.advanced.string=@"MTL_CAPTURE_ENABLED=1";[picked debugChanged:nil];
    CHECK([picked selectModsDirectory:secondMO2]);
    CHECK([persisted[@"DARWIN_MO2_INSTANCE"] isEqual:secondMO2] && [persisted[@"DARWIN_MO2_PROFILE"] isEqual:@"Default"]);
    CHECK([persisted[@"DARWIN_RAW_MOUSE"] isEqual:@"0"] && [persisted[@"DARWIN_FLAGS"] isEqual:@"-dbg"]);
    CHECK([test_advanced isEqual:@"MTL_CAPTURE_ENABLED=0"] && [picked.advanced.string isEqual:@"MTL_CAPTURE_ENABLED=1"]);
    CHECK(!picked.controls[@"DARWIN_RAW_MOUSE"] && [picked.draftSettings[@"DARWIN_RAW_MOUSE"] isEqual:@"1"]);
    NSPopUpButton* pickedProfile=(NSPopUpButton*)picked.controls[@"DARWIN_MO2_PROFILE"];
    [picked applyValue:@"Other" toControl:pickedProfile];[picked modProfileChanged:nil];
    CHECK([persisted[@"DARWIN_MO2_PROFILE"] isEqual:@"Other"]);
    CHECK([picked.chooseModsButton.title isEqual:@"Select…"] &&
          [picked.createModsButton.title isEqual:@"Create New…"]);
    NSString* nativeLibrary=[test_root stringByAppendingPathComponent:@"Native library selection"];
    CHECK([picked createModsDirectory:nativeLibrary]);
    CHECK([persisted[@"DARWIN_MO2_INSTANCE"] isEqual:nativeLibrary] && [persisted[@"DARWIN_MO2_PROFILE"] isEqual:@"Default"]);
    CHECK(![NSFileManager.defaultManager fileExistsAtPath:[nativeLibrary stringByAppendingPathComponent:@"ModOrganizer.ini"]]);
    for(NSString* child in @[@"downloads",@"mods",@"overwrite",@"profiles"])
        CHECK([NSFileManager.defaultManager fileExistsAtPath:[nativeLibrary stringByAppendingPathComponent:child]]);
    NSString* existingLibraryError=InstallationService::create_mod_library_directory(nativeLibrary);
    CHECK([existingLibraryError containsString:@"Select…"]);
    CHECK([NSFileManager.defaultManager fileExistsAtPath:[nativeLibrary stringByAppendingPathComponent:@"profiles/Default/modlist.txt"]]);
    CHECK([picked selectModsDirectory:secondMO2]);
    [picked applyValue:@"Other" toControl:pickedProfile];[picked modProfileChanged:nil];
    CHECK(!getenv("DARWIN_MO2_INSTANCE") && !getenv("DARWIN_MO2_PROFILE"));
    [picked quit:nil];
    LauncherCoordinator* reopened=[LauncherCoordinator new];[reopened build];[reopened loadControls];
    CHECK([((NSTextField*)reopened.controls[@"DARWIN_MO2_INSTANCE"]).stringValue isEqual:secondMO2]);
    CHECK([[reopened valueOfControl:reopened.controls[@"DARWIN_MO2_PROFILE"]] isEqual:@"Other"]);
    CHECK(![picked selectModsDirectory:[test_root stringByAppendingPathComponent:@"Invalid MO2"]]);
    CHECK([persisted[@"DARWIN_MO2_INSTANCE"] isEqual:secondMO2]);
    store_failures=1;CHECK(![picked selectModsDirectory:firstMO2]);
    CHECK([((NSTextField*)picked.controls[@"DARWIN_MO2_INSTANCE"]).stringValue isEqual:secondMO2]);
    CHECK([[picked valueOfControl:pickedProfile] isEqual:@"Other"] && [persisted[@"DARWIN_MO2_PROFILE"] isEqual:@"Other"]);
    store_failures=1;[picked applyValue:@"" toControl:pickedProfile];[picked modProfileChanged:nil];
    CHECK([[picked valueOfControl:pickedProfile] isEqual:@"Other"] && [persisted[@"DARWIN_MO2_PROFILE"] isEqual:@"Other"]);
    [picked applyValue:@"" toControl:pickedProfile];[picked modProfileChanged:nil];
    CHECK([persisted[@"DARWIN_MO2_PROFILE"] isEqual:@"Default"]); // Blank is resolved once to a named profile
    [picked applyValue:@"Missing" toControl:pickedProfile];[picked modProfileChanged:nil];
    CHECK([persisted[@"DARWIN_MO2_PROFILE"] isEqual:@"Missing"] && picked.modsError.length);
    [picked applyValue:@"Other" toControl:pickedProfile];[picked modProfileChanged:nil];
    CHECK([persisted[@"DARWIN_MO2_PROFILE"] isEqual:@"Other"] && !picked.modsError.length);
    setenv("DARWIN_MO2_INSTANCE",firstMO2.UTF8String,1);g_sources[@"DARWIN_MO2_INSTANCE"]=@"environment";
    [picked loadControls];CHECK(picked.modsInstanceLocked && ![picked selectModsDirectory:secondMO2]);
    CHECK([persisted[@"DARWIN_MO2_INSTANCE"] isEqual:secondMO2]);
    unsetenv("DARWIN_MO2_INSTANCE");[g_sources removeObjectForKey:@"DARWIN_MO2_INSTANCE"];
    for(LauncherCoordinator* c in @[picked,reopened]) {
        if(c.modSession->scanCancel)*c.modSession->scanCancel=true;
        [c.panel close];
    }
    [applying.panel close]; [restarted.panel orderOut:nil];
    if(!failures) puts("Launcher Mods controls, pending Apply, activation/order and profile overrides passed");
    for(LauncherCoordinator* c in @[ui, applying, restarted]) if(c.modSession->scanCancel)*c.modSession->scanCancel=true;
    return failures?1:0;
} }
'''
with tempfile.TemporaryDirectory(prefix='launcher-mods-') as directory:
    temp=Path(directory)
    fixture=temp/'fixture.mm'
    fixture.write_text(prelude+settings+metal_keys+line_parser+save_listing+early+controller+runtime_prelude+apply_snapshot+runtime+main)
    engine_fixture=temp/'engine_data.mm'
    engine_fixture.write_text(engine_data_source)
    sdk=subprocess.check_output(['xcrun','--show-sdk-path'],text=True).strip()
    compile=['/usr/bin/c++','-std=c++17','-fobjc-arc','-framework','Cocoa','-framework','CoreServices','-framework','QuartzCore','-I',str(root/'xrCore'),'-I',str(root/'xrCore/darwin'),'-I',str(root/'native_tests'),str(fixture),str(root/'xrCore/darwin/mo2_import.cpp'),str(root/'xrCore/darwin/mod_overlay.cpp'),str(launcher/'mo2_profile_document.cpp'),str(launcher/'mod_install.cpp'),str(launcher/'mod_update.cpp'),str(launcher/'xr_launcher_lzo.cpp'),str(launcher/'xr_launcher_lzhuf.cpp'),str(root/'xrCore/rt_lzo_init.cpp'),str(root/'xrCore/rt_lzo1x_1.cpp'),str(root/'xrCore/rt_lzo1x_d2.cpp'),str(launcher/'xr_support_report.mm'),str(launcher/'xr_settings_snapshot.mm'),str(launcher/'xr_installation_service.mm'),str(launcher/'xr_mod_session_service.mm'),str(launcher/'xr_mod_installer.mm'),str(launcher/'xr_launcher_scan_cache.mm'),str(launcher/'xr_fomod_model.mm'),'-I',str(darwin),'-I',str(launcher),'-I',str(root/'3rd party/libarchive'),'-larchive','-lxml2','-I',sdk+'/usr/include/libxml2','-L/opt/homebrew/lib','-o',str(temp/'fixture')]
    # Compile the standalone LZO codec without the engine PCH, using the
    # same allowance for its legacy register declarations as the native build.
    compile[1:1] = ['-DstdafxH', '-Wno-register']
    compile.insert(-2,str(engine_fixture))
    result=subprocess.run(compile,capture_output=True,text=True)
    if result.stderr:
        print(result.stderr, end="", file=sys.stderr)
    if result.returncode:
        sys.exit(result.returncode)
    env=os.environ.copy()
    for key in ['MTL_HUD_ENABLED','MTL_CAPTURE_ENABLED','MTL_DEBUG_LAYER','MTL_SHADER_VALIDATION','DARWIN_DEBUG','DARWIN_MO2_INSTANCE','DARWIN_MO2_PROFILE','ANOMALY_MO2_INSTANCE','ANOMALY_MO2_PROFILE']:
        env.pop(key,None)
    result=subprocess.run([str(temp/'fixture'),directory],cwd=directory,env=env,capture_output=True,text=True)
    print(result.stdout)
    if result.returncode: print(result.stderr,file=sys.stderr)
    # An optional caller-owned output is only for visual verification, never runtime state.
    if len(sys.argv)>1 and (temp/'mods-page.png').exists():
        target=Path(sys.argv[1]);target.write_bytes((temp/'mods-page.png').read_bytes())
        for page in temp.glob('page-*.png'):
            (target.parent/page.name).write_bytes(page.read_bytes())
    sys.exit(result.returncode)
