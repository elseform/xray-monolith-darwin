#!/usr/bin/env python3
"""Exercise native port launcher polish:
1. Play startup flags, inherited locks, and GCMouse selection.
2. Conflict scanner fully shadowed mod detection with eligible/surviving files.
3. Option conflict view release viewport preservation and mod selection reveal (native port).
4. Sidebar order and optional Debug page.
5. Reset isolation for Display and Debug.
6. Application menu construction and item validation.
7. Play full-width saves, Launch settings side panel, resizing and save selection.
"""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

here = Path(__file__).resolve().parent
root = here.parent
darwin = root / "xrEngine" / "darwin"
launcher = darwin / "launcher"

runtime_source = (darwin / "main_darwin.cpp").read_text()
runtime_arguments = runtime_source[runtime_source.index("std::vector<std::string> split_flags("):
                                   runtime_source.index("int run_headless_shader_compiler(")]

test_source = r'''
#import <Cocoa/Cocoa.h>
#include "mo2_import.h"
#include "mo2_profile_document.h"
#include "mod_install.h"
#include "installation_fixture.h"
#include "xr_launcher_services.h"
#include "xr_launcher_internal.h"
#include "xr_startup_coordinator.h"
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
#include "xr_installation_setup_controller.mm"
#include "xr_smap_size.h"
#include "DarwinEnvMutation.h"
#include <cassert>
#include <iostream>
#include <fstream>
#include <atomic>
#include <objc/runtime.h>

__attribute__((weak)) void xr_install_app_menu_items();

void xr_show_startup_progress(NSWindow*) {}
bool xr_run_launcher_window(NSWindow*) { return true; }
static int launch_requests;
void xr_stop_launcher(bool play) { if (play) ++launch_requests; }
void xr_startup_trace(char const*) {}
bool xr_shader_cache_restart(NSArray<NSDictionary*>*, NSString* __autoreleasing*) { return true; }
NSArray<NSDictionary*>* xr_shader_cache_locations(NSString*, NSString* __autoreleasing*) { return @[]; }
namespace xr_shader_compiler {
CompileResult compile_all_shaders(const std::string&, const std::string&, const std::string&, const std::string&, const std::string&, ProgressCallback) { return {}; }
ExportResult export_resolved_shaders(const std::string&, const std::string&, const std::string&, const std::string&, ExportProgressCallback) { return {}; }
}
extern "C" int lzo1x_decompress_safe(const unsigned char*, unsigned long, unsigned char*, unsigned long*, void*) { return 0; }

bool EngineDataService::prepare(NSString*, NSString*) { return true; }
static NSString* engine_data_issue;
static bool engine_data_has_recovery;
static bool engine_data_first_install = true;
static int engine_data_prepare_inline_calls;
static NSString* engine_data_prepare_inline_error;
NSString* EngineDataService::issue(NSString*, NSString*) { return engine_data_issue; }
bool EngineDataService::has_pending_recovery(NSString*) { return engine_data_has_recovery; }
bool EngineDataService::is_first_install(NSString*, NSString*) { return engine_data_first_install; }
NSDictionary* EngineDataService::prepare_inline(NSString*, NSString*, void (^progress)(NSString*)) {
    ++engine_data_prepare_inline_calls;
    if (progress) progress(@"Installing engine data…");
    if (engine_data_prepare_inline_error.length) return @{@"error": engine_data_prepare_inline_error};
    engine_data_issue = nil;
    engine_data_has_recovery = false;
    return @{@"backup": @"/tmp/fixture-backup"};
}
NSDictionary* xr_installation_work(NSString*, NSDictionary* (^work)(void (^report)(NSString*))) { return work(^(NSString*) {}); }

bool xr_mod_prepare_for_launch(const std::string&, std::string&, const xr_mod::ModScanProgress&, const std::atomic_bool*) { return true; }
void xr_mod_reset_prepared() {}
xr_startup::Result StartupCoordinator::runTask(const std::string&, const std::function<xr_startup::Result()>& work,
                                               const std::function<void()>&, const std::function<void()>&) { return work(); }
void StartupCoordinator::setProgress(const std::string&, size_t, size_t, const char*) {}
void StartupCoordinator::beginGame() {}
void StartupCoordinator::trace(const char*) {}
void StartupCoordinator::note(const char*) {}
xr_startup::Action StartupCoordinator::recover(const xr_startup::Result&,
                                               const std::function<xr_startup::Action(const xr_startup::Result&)>&,
                                               const std::function<bool(const std::string&)>&) { return {}; }

static std::string env_value(const char* key) { return getenv(key) ?: ""; }
static void translate_dxmt_options() {}
static void disable_swapchain_scaler() {}
static void default_render_debug_environment() {}
static void default_capture_environment() {}
''' + runtime_arguments + r'''

static std::vector<std::string> engine_arguments()
{
    char program[] = "fixture";
    char* original[] = {program, nullptr};
    char** argv = original;
    int argc = 1;
    apply_runtime_environment(argc, argv);
    return {argv, argv + argc};
}

// Swizzle NSAlert runModal to prevent UI stalls during headless test runs.
static NSModalResponse modal_response = NSAlertFirstButtonReturn;
static NSModalResponse swizzled_runModal(id self, SEL _cmd) { return modal_response; }

static void test_conflict_controls(LauncherCoordinator* launcher)
{
    ModlistPageController* controller = nil;
    for (id page in launcher.pageControllers)
        if ([page isKindOfClass:ModlistPageController.class]) controller = page;
    assert(controller);
    NSArray* rows = @[
        @{@"key":@"scripts/shared.script", @"path":@"/fixture/shared.script", @"wins":@YES, @"winner":@"Selected", @"others":@[@"Alpha", @"Beta"], @"relative":@"scripts/shared.script", @"identicalOthers":[NSSet setWithObject:@"Alpha"]},
        @{@"key":@"textures/lost.dds", @"path":@"/fixture/lost.dds", @"wins":@NO, @"winner":@"Gamma", @"others":@[@"Selected"]}
    ];
    NSString* summary = nil;
    NSArray* tree = [launcher detailTreeForFiles:rows patches:@[] summary:&summary];
    controller.conflictSearch.stringValue = @"";
    [controller.conflictFilter selectItemAtIndex:0];
    [launcher showModDetailTree:tree];
    assert([launcher.modDetailsSummary.stringValue isEqual:@"Wins 1 file · Loses 1 file"]);
    assert(([controller.conflictFilter.itemTitles isEqual:@[@"All (2)", @"This mod wins (1)", @"This mod loses (1)"]]));
    assert(launcher.modDetailTree.count == 2);
    [controller.conflictFilter selectItemAtIndex:2];
    [controller filterModConflicts:nil];
    assert(launcher.modDetailTree.count == 1 && ![launcher.modDetailTree[0][@"wins"] boolValue]);
    [controller.conflictFilter selectItemAtIndex:0];
    controller.conflictSearch.stringValue = @"ALPHA";
    [controller filterModConflicts:nil];
    assert(launcher.modDetailTree.count == 1);
    assert([launcher.modDetailTree[0][@"children"] count] == 1);
    assert([launcher.modDetailTree[0][@"children"][0][@"provider"] isEqual:@"Alpha"]);
    NSDictionary* matchedFile = launcher.modDetailTree[0][@"children"][0][@"children"][0];
    assert([matchedFile[@"identical"] boolValue] && [matchedFile[@"peer"] isEqual:@"Alpha"]);
    assert([matchedFile[@"relative"] isEqual:@"scripts/shared.script"]);
    assert([launcher.modDetailsOutline isItemExpanded:launcher.modDetailTree[0][@"children"][0]]);
    assert(([controller.conflictFilter.itemTitles isEqual:@[@"All (2)", @"This mod wins (1)", @"This mod loses (1)"]]));
    controller.conflictSearch.stringValue = @"lost.dds";
    [controller filterModConflicts:nil];
    assert(launcher.modDetailTree.count == 1 && ![launcher.modDetailTree[0][@"wins"] boolValue]);
    [controller.conflictFilter selectItemAtIndex:1];
    [controller filterModConflicts:nil];
    assert(!launcher.modDetailTree.count && !controller.conflictEmpty.hidden);
    controller.conflictSearch.stringValue = @"";
    [controller.conflictFilter selectItemAtIndex:0];
    [launcher showModDetailTree:@[]];
    assert(!controller.conflictSearch.enabled && !controller.conflictFilter.enabled);
    assert([launcher.modDetailsSummary.stringValue isEqual:@"No overlapping game files."]);
    // A different scan result uses the retained query/filter, without old rows.
    controller.conflictSearch.stringValue = @"lost.dds";
    [controller.conflictFilter selectItemAtIndex:2];
    [launcher showModDetailTree:tree];
    assert(launcher.modDetailTree.count == 1);
    [launcher showModDetailTree:@[]];
    assert(!launcher.modDetailTree.count && controller.conflictEmpty.hidden);
    [launcher showModDetailTree:tree];
    assert(launcher.modDetailTree.count == 1 && controller.conflictFilter.indexOfSelectedItem == 2);
    controller.conflictSearch.stringValue = @"";
    [controller.conflictFilter selectItemAtIndex:0];
    [controller filterModConflicts:nil];
    assert(launcher.modDetailTree.count == 2);
    [launcher showModDetailTree:@[]];
    std::puts("Conflict search/filter checks passed.");
}

static void test_command_line_flags(LauncherCoordinator* launcher)
{
    std::cout << "Testing Play startup flags, inherited locks and GCMouse selection..." << std::endl;
    NSDictionary* savedBefore = SettingsStore::saved_values();
    NSString* advancedBefore = SettingsStore::saved_advanced();
    NSString* flags = @"-devtools -dbg -ltx \"custom config.ltx\" -nointro";
    NSTextField* field = (NSTextField*)launcher.controls[@"DARWIN_FLAGS"];
    assert(field.enabled && [field isDescendantOf:launcher.advancedPane] && field.superview != launcher.loadSaveButton.superview);
    assert(launcher.panel.defaultButtonCell == launcher.mainMenuButton.cell);
    field.stringValue = flags;
    assert([launcher persistRequiringMods:NO]);
    assert([SettingsStore::saved_values()[@"DARWIN_FLAGS"] isEqual:flags]);
    [launcher loadControls];
    assert([field.stringValue isEqual:flags]);

    [launcher setAdvancedVisible:YES];
    assert([launcher.panel makeFirstResponder:field]);
    assert(field.currentEditor);
    field.currentEditor.string = @"--nointro -ltx 'new config'";
    NSPopUpButton* shadowSize = (NSPopUpButton*)launcher.controls[@"DARWIN_SMAP_SIZE"];
    [shadowSize selectItemWithTitle:@"3072"];
    [launcher play:nil];
    assert(launch_requests == 1);
    assert(engine_arguments() == std::vector<std::string>({"fixture", "-nointro", "-ltx", "new config", "-smap3072"}));

    assert([launcher.panel makeFirstResponder:field]);
    field.currentEditor.string = @"";
    [shadowSize selectItemWithTitle:@"2048 (default)"];
    [launcher startTestMap:nil];
    assert(launch_requests == 2);
    assert(engine_arguments() == std::vector<std::string>({"fixture", "-devtools", "-start",
        "server(all/single/alife/new) client(localhost)"}));
    unsetenv("DARWIN_START_TEST_MAP");

    NSArray* savedCatalog = launcher.visibleSaves;
    NSString* savePath = [NSFileManager.defaultManager.currentDirectoryPath stringByAppendingPathComponent:@"fixture.scop"];
    const uint32_t saveHeader[] = {0xffffffff, 6, 1, 0};
    assert([[NSData dataWithBytes:saveHeader length:sizeof(saveHeader)] writeToFile:savePath atomically:YES]);
    launcher.visibleSaves = @[@{@"name": @"fixture", @"path": savePath, @"issue": @"", @"date": NSDate.date}];
    [launcher.savesTable reloadData];
    [launcher.savesTable selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
    assert(launcher.panel.defaultButtonCell == launcher.loadSaveButton.cell);
    assert([launcher.panel makeFirstResponder:field]);
    field.currentEditor.string = @"dbg";
    [launcher.loadSaveButton performClick:nil];
    assert(launch_requests == 3 && xr_save::startup_load && xr_save::startup_load->name == "fixture");
    assert(engine_arguments() == std::vector<std::string>({"fixture", "-dbg"}));
    xr_save::startup_load.reset();
    [launcher.savesTable deselectAll:nil];
    launcher.visibleSaves = savedCatalog;
    [launcher.savesTable reloadData];
    assert(launcher.panel.defaultButtonCell == launcher.mainMenuButton.cell);

    [launcher setAdvancedVisible:NO];
    [launcher.panel orderOut:nil];
    setenv("DARWIN_FLAGS", "--dbg -ltx 'external config'", 1);
    [launcher loadControls];
    assert(!field.enabled && [field.stringValue isEqual:@"--dbg -ltx 'external config'"]);
    assert(!launcher.settingLockLabels[@"DARWIN_FLAGS"].hidden);
    assert([launcher.settingLockLabels[@"DARWIN_FLAGS"].stringValue isEqual:@"Set by the process environment."]);
    field.stringValue = @"-nointro";
    [launcher refreshEffectiveSettings];
    assert([field.stringValue isEqual:@"--dbg -ltx 'external config'"]);
    unsetenv("DARWIN_FLAGS");
    NSMutableDictionary* oldMouse = [savedBefore mutableCopy];
    oldMouse[@"DARWIN_RAW_MOUSE"] = @"0";
    assert(!SettingsStore::store_settings(oldMouse, advancedBefore).length);
    [launcher loadControls];
    assert(!launcher.controls[@"DARWIN_RAW_MOUSE"]);
    assert([launcher.draftSettings[@"DARWIN_RAW_MOUSE"] isEqual:@"1"]);
    setenv("DARWIN_RAW_MOUSE", "0", 1);
    [launcher loadControls];
    assert([launcher.effectiveSettings[@"DARWIN_RAW_MOUSE"][@"value"] isEqual:@"0"]);
    unsetenv("DARWIN_RAW_MOUSE");
    assert(!SettingsStore::store_settings(savedBefore, advancedBefore).length);
    [launcher loadControls];
    std::cout << "  Passed: startup flags round trip, inherited locks and GCMouse migration" << std::endl;
}

static void test_fully_shadowed_mods(const std::filesystem::path& rootPath)
{
    std::cout << "Testing conflict scanner fully shadowed mod detection..." << std::endl;
    // Create directory layout:
    // Base game: system.ltx
    // Mod A (lower priority): textures/ui.dds
    // Mod B (higher priority): textures/ui.dds (shadows Mod A completely)
    // Mod C (enabled): textures/ui.dds AND configs/unique.ltx (partially shadowed)
    // Mod D (disabled): textures/ui.dds (disabled, should NOT be marked fully shadowed)
    // Mod E (empty mod): no files (should NOT be marked fully shadowed)
    std::filesystem::path baseDir = rootPath / "base";
    std::filesystem::path modADir = rootPath / "mods" / "ModA";
    std::filesystem::path modBDir = rootPath / "mods" / "ModB";
    std::filesystem::path modCDir = rootPath / "mods" / "ModC";
    std::filesystem::path modDDir = rootPath / "mods" / "ModD";
    std::filesystem::path modEDir = rootPath / "mods" / "ModE";
    std::filesystem::path overwriteDir = rootPath / "overwrite";

    std::filesystem::create_directories(baseDir / "gamedata");
    std::filesystem::create_directories(modADir / "gamedata" / "textures");
    std::filesystem::create_directories(modBDir / "gamedata" / "textures");
    std::filesystem::create_directories(modCDir / "gamedata" / "textures");
    std::filesystem::create_directories(modCDir / "gamedata" / "configs");
    std::filesystem::create_directories(modDDir / "gamedata" / "textures");
    std::filesystem::create_directories(modEDir);
    std::filesystem::create_directories(overwriteDir);

    auto writeFile = [](const std::filesystem::path& p, const std::string& content) {
        std::ofstream out(p);
        out << content;
    };

    writeFile(baseDir / "gamedata" / "system.ltx", "base system");
    writeFile(modADir / "gamedata" / "textures" / "ui.dds", "modA ui");
    writeFile(modBDir / "gamedata" / "textures" / "ui.dds", "modB ui");
    writeFile(modCDir / "gamedata" / "textures" / "ui.dds", "modC ui");
    writeFile(modCDir / "gamedata" / "configs" / "unique.ltx", "modC unique");
    writeFile(modDDir / "gamedata" / "textures" / "ui.dds", "modD ui");

    // In VFS order: index 0 is lowest priority, index N-1 is highest.
    std::vector<xr_mod::ConflictLayer> layers = {
        {"ModA", modADir.string(), true},
        {"ModC", modCDir.string(), true},
        {"ModB", modBDir.string(), true},
        {"ModD", modDDir.string(), false},
        {"ModE", modEDir.string(), true},
    };

    std::atomic_bool cancel{false};
    auto statuses = xr_mod::scan_conflicts(layers, overwriteDir.string(), baseDir.string(), cancel);
    assert(statuses.size() == 5);

    // ModA: eligible = 1, surviving = 0 -> fully_shadowed == true
    assert(statuses[0].eligible_files == 1);
    assert(statuses[0].surviving_files == 0);
    assert(statuses[0].fully_shadowed == true);

    // ModC: eligible = 2, surviving = 1 (unique.ltx survives, ui.dds lost to ModB) -> fully_shadowed == false
    assert(statuses[1].eligible_files == 2);
    assert(statuses[1].surviving_files == 1);
    assert(statuses[1].fully_shadowed == false);

    // ModB: eligible = 1, surviving = 1 -> fully_shadowed == false
    assert(statuses[2].eligible_files == 1);
    assert(statuses[2].surviving_files == 1);
    assert(statuses[2].fully_shadowed == false);

    // ModD (disabled): fully_shadowed == false
    assert(statuses[3].fully_shadowed == false);

    // ModE (empty): fully_shadowed == false
    assert(statuses[4].eligible_files == 0);
    assert(statuses[4].fully_shadowed == false);

    std::filesystem::create_directories(overwriteDir / "gamedata" / "textures");
    writeFile(overwriteDir / "gamedata" / "textures" / "ui.dds", "overwrite");
    statuses = xr_mod::scan_conflicts(layers, overwriteDir.string(), baseDir.string(), cancel);
    assert(statuses[2].fully_shadowed && !statuses[1].fully_shadowed);
    statuses = xr_mod::scan_conflicts(layers, overwriteDir.string(), baseDir.string(), cancel, {}, {"*.dds"});
    assert(statuses[0].eligible_files == 0 && !statuses[0].fully_shadowed);
    // Warned/symlink or file/directory inventories cannot assert complete shadowing.
    std::filesystem::create_symlink(modBDir / "gamedata" / "textures" / "ui.dds", modADir / "gamedata" / "link.dds");
    statuses = xr_mod::scan_conflicts(layers, overwriteDir.string(), baseDir.string(), cancel);
    assert(!statuses[0].warning.empty() && !statuses[0].fully_shadowed);
    std::filesystem::remove(modADir / "gamedata" / "link.dds");
    std::filesystem::remove(modBDir / "gamedata" / "textures" / "ui.dds");
    std::filesystem::create_directory(modBDir / "gamedata" / "textures" / "ui.dds");
    statuses = xr_mod::scan_conflicts(layers, overwriteDir.string(), baseDir.string(), cancel);
    assert(!statuses[0].warning.empty() && !statuses[0].fully_shadowed);
    std::vector<xr_mod::ConflictLayer> missing = {{"Unreadable", (rootPath / "missing").string(), true}};
    statuses = xr_mod::scan_conflicts(missing, "", baseDir.string(), cancel);
    assert(!statuses[0].warning.empty() && !statuses[0].fully_shadowed);
    std::cout << "  Passed: Conflict scanner fully shadowed mod detection" << std::endl;
}

static void test_save_character_filter(LauncherCoordinator* launcher)
{
    assert([character_label(@"st_actor_generic_name") isEqual:@"Debug"]);
    assert([location_label(@"y04_pole") isEqual:@"Meadow"]);
    PlayPageController* page = launcher.pageControllers[0];
    NSArray* savedCatalog = [page.saveCatalog copy];
    auto row = ^NSDictionary*(NSString* path, NSString* character, BOOL pending, NSString* issue) {
        return @{@"name":path, @"path":path, @"character":character, @"location":@"Cordon",
            @"date":NSDate.date, @"thumbnail":@"", @"metaPending":@(pending), @"issue":issue};
    };
    page.saveCatalog = [@[row(@"only", @"Zoya", NO, @"")] mutableCopy];
    [page updateCharacterPicker];
    [page updateVisibleSavesForPath:nil];
    NSPopUpButton* picker = page.characterPicker;
    assert(picker.hidden && !picker.enabled && [picker.titleOfSelectedItem isEqual:@"All characters"]);
    assert(launcher.savesTable.numberOfRows == 1);

    page.saveCatalog = [@[row(@"new", @"", YES, @""), row(@"selected", @"Zoya", NO, @""),
        row(@"older", @"Zoya", NO, @""), row(@"one", @"Ada", NO, @""),
        row(@"invalid", @"", NO, @"Invalid save"), row(@"unknown", @"", NO, @"")] mutableCopy];
    [page updateCharacterPicker];
    [page updateVisibleSavesForPath:nil];
    assert((!picker.hidden && picker.enabled && [picker.itemTitles isEqual:@[@"All characters", @"Ada", @"Zoya", @"Unknown character"]]));
    assert(launcher.savesTable.numberOfRows == 6 && [picker.titleOfSelectedItem isEqual:@"All characters"]);

    [picker selectItemWithTitle:@"Zoya"];
    [page characterFilterChanged:picker];
    assert(launcher.savesTable.numberOfRows == 2);
    [launcher.savesTable selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
    assert(launcher.loadSaveButton.enabled);

    page.saveCatalog[0] = row(@"new", @"Zoya", NO, @"");
    [page updateCharacterPicker];
    [page updateVisibleSavesForPath:@"new"];
    assert([picker.titleOfSelectedItem isEqual:@"Zoya"] && launcher.savesTable.selectedRow == 1);
    assert([launcher.visibleSaves[1][@"path"] isEqual:@"selected"] && launcher.loadSaveButton.enabled);

    [picker selectItemWithTitle:@"Unknown character"];
    [page characterFilterChanged:picker];
    assert(launcher.savesTable.numberOfRows == 2);
    assert(launcher.savesTable.selectedRow == -1 && !launcher.loadSaveButton.enabled);
    [launcher.savesTable selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
    assert(!launcher.loadSaveButton.enabled);
    [launcher.savesTable selectRowIndexes:[NSIndexSet indexSetWithIndex:1] byExtendingSelection:NO];
    assert(launcher.loadSaveButton.enabled);
    [picker selectItemWithTitle:@"All characters"];
    [page characterFilterChanged:picker];
    assert([launcher.visibleSaves[launcher.savesTable.selectedRow][@"path"] isEqual:@"unknown"]);
    page.saveCatalog = [savedCatalog mutableCopy];
    [page updateCharacterPicker];
    [page updateVisibleSavesForPath:nil];
    std::puts("  Passed: save filter choices, metadata arrival, path selection and load eligibility");
}

static void test_play_advanced_layout(LauncherCoordinator* launcher)
{
    std::cout << "Testing Play Launch Options side panel..." << std::endl;
    assert(launcher.playSplit.vertical);
    assert(launcher.advancedPane.hidden);
    assert([launcher.advancedDisclosure.title isEqual:@"Launch Options"]);
    assert(launcher.advancedDisclosure.image != nil && launcher.advancedDisclosure.imagePosition == NSImageLeft);
    assert(!launcher.advancedDisclosure.bordered);
    assert([launcher.advancedDisclosure.toolTip isEqual:@"Show launch options"]);
    assert(launcher.savesTable.cornerView == nil);
    assert(launcher.savesTable.enclosingScrollView.verticalScroller.controlSize == NSControlSizeSmall);
    assert(launcher.savesTable.enclosingScrollView.horizontalScroller.controlSize == NSControlSizeSmall);
    assert(launcher.panel.styleMask & NSWindowStyleMaskMiniaturizable);
    assert(launcher.panel.styleMask & NSWindowStyleMaskFullSizeContentView);
    assert(launcher.panel.titlebarAppearsTransparent);
    assert(launcher.panel.titleVisibility == NSWindowTitleHidden);
    assert(launcher.savesTable.tableColumns.count == 4);
    assert([launcher.savesTable.tableColumns[0].identifier isEqual:@"name"]);
    assert([launcher.savesTable.tableColumns[1].identifier isEqual:@"character"]);
    assert([launcher.savesTable.tableColumns[2].identifier isEqual:@"location"]);
    assert([launcher.savesTable.tableColumns[3].identifier isEqual:@"date"]);
    NSTextField* flags = (NSTextField*)launcher.controls[@"DARWIN_FLAGS"];
    assert([flags isDescendantOf:launcher.advancedPane] && flags.superview != launcher.loadSaveButton.superview);
    NSArray* savedCatalog = launcher.visibleSaves;
    launcher.visibleSaves = @[@{@"name": @"Layout fixture", @"character": @"Strelok", @"location": @"Cordon", @"issue": @"fixture", @"date": [NSDate date], @"thumbnail": @""}];
    [launcher.savesTable reloadData];
    assert([[launcher tableView:launcher.savesTable objectValueForTableColumn:launcher.savesTable.tableColumns[1] row:0] isEqual:@"Strelok"]);
    assert([[launcher tableView:launcher.savesTable objectValueForTableColumn:launcher.savesTable.tableColumns[2] row:0] isEqual:@"Cordon"]);
    [launcher.savesTable selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
    assert(launcher.panel.defaultButtonCell == launcher.mainMenuButton.cell);
    for (NSValue* size in @[[NSValue valueWithSize:NSMakeSize(900, 600)],
                            [NSValue valueWithSize:NSMakeSize(1280, 800)],
                            [NSValue valueWithSize:NSMakeSize(954, 731)]])
    {
        [launcher.panel setContentSize:size.sizeValue];
        [launcher.panel.contentView layoutSubtreeIfNeeded];
        NSRect requestedFrame = launcher.panel.frame;
        [launcher setAdvancedVisible:YES];
        [launcher.panel.contentView layoutSubtreeIfNeeded];
        NSSplitView* split = launcher.playSplit;
        NSView* saves = split.arrangedSubviews[0];
        NSView* advanced = launcher.advancedPane;
        assert(launcher.advancedShown && !advanced.hidden);
        assert([launcher.advancedDisclosure.title isEqual:@"Launch Options"]);
        assert(launcher.advancedDisclosure.state == NSControlStateValueOn);
        assert([launcher.advancedDisclosure.toolTip isEqual:@"Hide launch options"]);
        NSView* playView = launcher.pages.tabViewItems[0].view;
        PlayPageController* playPage = launcher.pageControllers[0];
        NSView* playHeading = nil;
        NSMutableArray* findHeading = [NSMutableArray arrayWithObject:playView];
        while (findHeading.count) {
            NSView* v = findHeading.lastObject; [findHeading removeLastObject];
            if ([v.accessibilityIdentifier isEqual:@"playHeading"] ||
                ([v isKindOfClass:NSTextField.class] && [((NSTextField*)v).stringValue isEqual:@"Play"])) {
                playHeading = v; break;
            }
            [findHeading addObjectsFromArray:v.subviews];
        }
        assert(playHeading == nil);
        assert(playPage.characterPicker.hidden);
        assert(fabs([launcher.advancedDisclosure alignmentRectForFrame:launcher.advancedDisclosure.bounds].size.height - 28.0) < 0.5);
        // Side panel at its preferred width; the save list fills the rest of the page.
        const CGFloat expectedWidth = MAX(280.0, MIN(360.0, NSWidth(split.bounds) - split.dividerThickness - 320.0));
        assert(fabs(NSWidth(advanced.frame) - expectedWidth) < 1);
        assert(NSMaxX(saves.frame) <= NSMinX(advanced.frame));
        assert(fabs(NSWidth(saves.frame) + NSWidth(advanced.frame) + split.dividerThickness - NSWidth(split.bounds)) < 1);
        assert(fabs(NSHeight(saves.frame) - NSHeight(split.bounds)) < 1);
        assert(fabs(NSWidth(launcher.savesTable.enclosingScrollView.frame) - NSWidth(saves.frame)) < 1);
        assert(![launcher.advancedDisclosure isDescendantOf:split]);
        assert(launcher.loadSaveButton.superview == launcher.mainMenuButton.superview);
        assert([launcher.testMapButton.title isEqual:@"Start Test Map"]);
        assert([launcher.loadSaveButton.title isEqual:@"Load Save"]);
        assert([launcher.mainMenuButton.title isEqual:@"Main Menu"]);
        NSScrollView* advancedScroll = advanced.subviews.firstObject;
        assert(advancedScroll.hasVerticalScroller);
        NSStackView* groups = (NSStackView*)advancedScroll.documentView.subviews.firstObject;
        assert(groups.orientation == NSUserInterfaceLayoutOrientationVertical && groups.arrangedSubviews.count == 8);
        for (NSView* group in groups.arrangedSubviews)
        {
            // Groups keep 16 pt from the divider and end at the panel's right edge.
            NSRect frame = [group convertRect:group.bounds toView:advanced];
            assert(fabs(NSMinX(frame) - 16) <= 1);
            assert(NSMaxX(frame) <= NSWidth(advanced.bounds) + 1);
        }
        NSView* diagnostics = groups.arrangedSubviews[5];
        NSMutableSet<NSString*>* actions = [NSMutableSet new];
        NSMutableArray<NSString*>* captions = [NSMutableArray new];
        std::function<void(NSView*)> inspect = [&](NSView* view) {
            if ([view isKindOfClass:NSButton.class])
                [actions addObject:NSStringFromSelector(((NSButton*)view).action) ?: @""];
            if ([view isKindOfClass:NSTextField.class])
                [captions addObject:((NSTextField*)view).stringValue ?: @""];
            for (NSView* child in view.subviews) inspect(child);
        };
        inspect(diagnostics);
        assert([actions containsObject:@"showLogs:"] && [actions containsObject:@"collectReport:"]);
        assert(![actions containsObject:@"clearCaches:"]);
        assert([captions containsObject:@"Changing either option restarts the launcher."]);
        actions = [NSMutableSet new];
        inspect(groups.arrangedSubviews[7]);
        assert([actions containsObject:@"clearCaches:"] && ![actions containsObject:@"precompileShaders:"]);
        assert(launcher.savesTable.selectedRow == 0);
        assert(NSEqualRects(launcher.panel.frame, requestedFrame));
        for (NSString* page in @[XRLauncherModsPage, @"Play", @"Settings", @"About", @"Play"])
        {
            [launcher.pages selectTabViewItemWithIdentifier:page];
            [launcher.panel.contentView layoutSubtreeIfNeeded];
            assert(launcher.loadSaveButton.hidden == ![page isEqual:@"Play"]);
            assert(!launcher.footerBuildButton.hidden);
            assert([launcher.footerBuildButton isDescendantOf:launcher.sidebar.enclosingScrollView.superview]);
            assert(launcher.panel.defaultButtonCell == launcher.mainMenuButton.cell);
            assert(NSEqualRects(launcher.panel.frame, requestedFrame));
            NSSize actual = launcher.panel.contentView.bounds.size;
            if (fabs(actual.width - size.sizeValue.width) > 1 || fabs(actual.height - size.sizeValue.height) > 1)
                NSLog(@"%@ requested %@ actual %@ frame %@ before %@", page, size, NSStringFromSize(actual),
                    NSStringFromRect(launcher.panel.frame), NSStringFromRect(requestedFrame));
            assert(fabs(actual.width - size.sizeValue.width) <= 1);
            assert(fabs(actual.height - size.sizeValue.height) <= 1);
        }

        // Dragging the divider keeps the save list at least 320 pt wide; dragging to the edge collapses the panel.
        [split setPosition:100 ofDividerAtIndex:0];
        [launcher.panel.contentView layoutSubtreeIfNeeded];
        assert(launcher.advancedShown);
        assert(NSWidth(saves.frame) >= 319);
        [split setPosition:NSWidth(split.bounds) - split.dividerThickness ofDividerAtIndex:0];
        [launcher.panel.contentView layoutSubtreeIfNeeded];
        assert(!launcher.advancedShown);
        [launcher toggleAdvancedSettings:nil];
        assert(launcher.advancedShown);
        [launcher setAdvancedVisible:NO];
        [launcher.panel.contentView layoutSubtreeIfNeeded];
        assert(!launcher.advancedShown && advanced.hidden);
        assert([launcher.advancedDisclosure.title isEqual:@"Launch Options"]);
        assert(launcher.advancedDisclosure.state == NSControlStateValueOff);
        assert([launcher.advancedDisclosure.toolTip isEqual:@"Show launch options"]);
        assert(launcher.savesTable.selectedRow == 0);
    }
    assert(!launcher.footerBuildButton.hidden && [launcher.footerBuildButton.attributedTitle.string isEqual:@"dev · Review build"]);
    assert(!launcher.footerBuildButton.bordered);
    NSSwitch* hud = (NSSwitch*)launcher.controls[@"MTL_HUD_ENABLED"];
    NSSwitch* capture = (NSSwitch*)launcher.controls[@"MTL_CAPTURE_ENABLED"];
    assert([hud isKindOfClass:NSSwitch.class] && hud.controlSize == NSControlSizeMini && hud.state == NSControlStateValueOff);
    assert([capture isKindOfClass:NSSwitch.class] && capture.controlSize == NSControlSizeMini && capture.state == NSControlStateValueOff);
    [launcher.footerBuildButton performClick:nil];
    NSString* copied = [NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
    assert([copied containsString:@"Engine dev · 012345678"] && ![copied containsString:@"uncommitted"]);
    assert([copied containsString:@"Build Review build"]);
    assert([launcher.footerBuildButton.attributedTitle.string isEqual:@"Copied build details"]);
    launcher.footerBuildButton.attributedTitle = [launcher footerBuildAttributedTitle:launcher.footerBuildTitle color:nil];

    launcher.visibleSaves = savedCatalog;
    [launcher.savesTable reloadData];
    std::cout << "  Passed: full-width saves, Launch Options side panel and retained selection" << std::endl;
}

static void test_page_visibility_and_reset_isolation(LauncherCoordinator* launcher)
{
    std::cout << "Testing page visibility and reset isolation..." << std::endl;

    launcher.showDebugPage = NO;
    [launcher rebuildSidebarAndPages];
    assert(launcher.categories.count == 4);
    assert([launcher.categories[0][@"title"] isEqual:@"Play"]);
    assert([launcher.categories[1][@"title"] isEqual:XRLauncherModsPage]);
    assert([launcher.categories[2][@"title"] isEqual:@"Settings"]);
    assert([launcher.categories[3][@"title"] isEqual:@"About"]);
    assert(!launcher.controls[@"DXMT_D3D11_DISPLAY_SYNC"]);
    assert([launcher.controls[@"DXMT_DXGI_FORCESDR"] isDescendantOf:launcher.cachedPages[@"Settings"]]);

    [launcher showAboutPage:nil];
    assert([launcher.pages.selectedTabViewItem.identifier isEqual:@"About"]);
    assert(launcher.sidebar.selectedRow == 3);

    NSSwitch* showDebug = [NSSwitch new];
    showDebug.controlSize = NSControlSizeMini;
    showDebug.state = NSControlStateValueOn;
    [launcher toggleShowDebugPage:showDebug];
    assert([SettingsStore::copy_preference(@"ShowDebugPage") boolValue]);
    assert(launcher.categories.count == 6 && launcher.pages.numberOfTabViewItems == 5);
    assert([launcher.categories[4][@"spacer"] boolValue]);
    assert([launcher.categories[5][@"title"] isEqual:@"Debug"]);
    assert([launcher.pages.selectedTabViewItem.identifier isEqual:@"About"]);

    auto collectText = ^(NSView* root) {
        NSMutableString* text = [NSMutableString new];
        NSMutableArray* stack = [NSMutableArray arrayWithObject:root];
        while (stack.count) {
            NSView* v = stack.lastObject; [stack removeLastObject];
            [stack addObjectsFromArray:v.subviews];
            if ([v isKindOfClass:NSTextField.class]) [text appendFormat:@"\n%@", ((NSTextField*)v).stringValue];
            if ([v isKindOfClass:NSButton.class]) [text appendFormat:@"\n%@", ((NSButton*)v).title];
        }
        return text;
    };
    NSString* aboutText = collectText(launcher.cachedPages[@"About"]);
    assert([aboutText containsString:@"elseform/xray-monolith-darwin"] && [aboutText containsString:@"GSC Game World"]);
    for (NSString* credit in @[@"Anomaly Team", @"X-Ray Monolith", @"OpenXRay", @"IX-Ray Team", @"OGSR", @"Atak", @"DXMT"])
        assert([aboutText containsString:credit]);
    assert(![aboutText containsString:@"Wine / vkd3d"] && ![aboutText containsString:@"Sam Loeschen"]);
    assert(![aboutText containsString:@"Version"] && ![aboutText containsString:@"Show Debug page"] && ![aboutText containsString:@"Copy build details"]);
    NSString* settingsText = collectText(launcher.cachedPages[@"Settings"]);
    assert([settingsText containsString:@"Show Debug page"]);

    // Reset isolation
    // Set non-default values across Settings and Debug.
    launcher.draftSettings[@"DARWIN_RAW_MOUSE"] = @"0";
    launcher.draftSettings[@"DXMT_NANTOZERO"] = @"1";
    launcher.draftSettings[@"DXMT_DXGI_FORCESDR"] = @"1";
    launcher.draftSettings[@"DARWIN_DEBUG"] = @"1";
    launcher.advanced.string = @"CUSTOM_OVERRIDE=1\nDARWIN_FUNCTION_KEYS=1\nDXMT_SHADER_CACHE_PATH=/tmp/fixture-cache";
    [launcher refreshEffectiveSettings];
    assert(!launcher.settingLockLabels[@"DARWIN_FUNCTION_KEYS"].hidden);
    assert([launcher.settingLockLabels[@"DARWIN_FUNCTION_KEYS"].stringValue isEqual:@"Set in Environment overrides."]);
    assert(launcher.settingLockLabels[@"DXMT_DXGI_FORCESDR"].hidden);

    NSDictionary* savedBefore = SettingsStore::saved_values();
    NSString* advancedBefore = SettingsStore::saved_advanced();
    [launcher applyValue:@"0" toControl:launcher.controls[@"DXMT_DXGI_FORCESDR"]];
    fail_setting_sync = true;
    [launcher displaySettingChanged:nil];
    assert([SettingsStore::saved_values() isEqual:savedBefore]);
    assert(![[launcher valueOfControl:launcher.controls[@"DXMT_DXGI_FORCESDR"]] isEqual:@"0"]);
    [launcher applyValue:@"0" toControl:launcher.controls[@"DXMT_DXGI_FORCESDR"]];
    [launcher displaySettingChanged:nil];
    assert([SettingsStore::saved_values()[@"DXMT_DXGI_FORCESDR"] isEqual:@"0"]);
    assert([SettingsStore::saved_advanced() isEqual:advancedBefore]);
    assert(!SettingsStore::saved_values()[@"DARWIN_DEBUG"]);
    assert([launcher.advanced.string containsString:@"CUSTOM_OVERRIDE=1"]);

    // Reset Display.
    [launcher resetDisplay:nil];
    // Display settings are cleared.
    assert(launcher.draftSettings[@"DXMT_NANTOZERO"] == nil);
    assert(launcher.draftSettings[@"DXMT_DXGI_FORCESDR"] == nil);
    // Mouse and Debug settings are retained.
    assert([launcher.draftSettings[@"DARWIN_RAW_MOUSE"] isEqualToString:@"0"]);
    assert([launcher.draftSettings[@"DARWIN_DEBUG"] isEqualToString:@"1"]);
    assert([launcher.advanced.string containsString:@"CUSTOM_OVERRIDE=1"]);

    // Reset Debug.
    // (Swizzle relaunch so saveDebugAndRestart doesn't exit)
    launcher.draftSettings[@"DXMT_DXGI_FORCESDR"] = @"1";
    [launcher resetDebug:nil];
    // Debug settings are cleared
    assert(launcher.draftSettings[@"DARWIN_DEBUG"] == nil);
    assert(![launcher.advanced.string containsString:@"CUSTOM_OVERRIDE"]);
    assert([launcher.advanced.string containsString:@"DARWIN_FUNCTION_KEYS=1"]);
    assert([launcher.advanced.string containsString:@"DXMT_SHADER_CACHE_PATH"]);
    // Display and mouse settings are retained.
    assert([launcher.draftSettings[@"DXMT_DXGI_FORCESDR"] isEqualToString:@"1"]);
    assert([launcher.draftSettings[@"DARWIN_RAW_MOUSE"] isEqualToString:@"0"]);

    std::cout << "  Passed: Page visibility and reset isolation" << std::endl;
}

static void test_bug022_option_filter_scroll(LauncherCoordinator* launcher)
{
    NSMutableArray* mods = [NSMutableArray new];
    for (int i = 0; i < 100; ++i)
        [mods addObject:@{@"name": [NSString stringWithFormat:@"Mod%d", i], @"enabled": @YES,
            @"available": @YES, @"priority": @(i + 1), @"separator": @NO,
            @"conflict": @"↕", @"patches": @"11", @"peers": @[@"Mod5", @"Mod90"]}];
    launcher.mods = mods;
    [launcher.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:1] byExtendingSelection:NO];
    [launcher.panel.contentView layoutSubtreeIfNeeded];
    [launcher filterMods:nil keepingSelection:@[@"Mod5"]];
    for (NSString* identifier in @[@"priority", @"conflicts", @"patches"])
    {
        NSTableColumn* column = [launcher.modsTable tableColumnWithIdentifier:identifier];
        NSTableCellView* cell = (NSTableCellView*)[launcher tableView:launcher.modsTable viewForTableColumn:column row:0];
        assert(cell.textField.alignment == NSTextAlignmentCenter);
        assert(column.headerCell.alignment == NSTextAlignmentCenter);
        assert(column.width >= column.minWidth && column.width <= 64);
    }
    // Status columns are sized to their content, not their header titles.
    assert([launcher.modsTable tableColumnWithIdentifier:@"enabled"].width <= 40);
    launcher.modConflictOptionHeld = YES;
    assert(launcher.visibleModIndexes.count < 100);
    [launcher filterMods:nil keepingSelection:@[@"Mod90"]];
    launcher.modConflictOptionHeld = NO;
    assert([[launcher modAtRow:launcher.modsTable.selectedRow][@"name"] isEqual:@"Mod90"]);
    [launcher.modsTable layoutSubtreeIfNeeded];
    assert(NSIntersectsRect([launcher.modsTable rectOfRow:launcher.modsTable.selectedRow], launcher.modsTable.visibleRect));
    NSScrollView* scroll = launcher.modsTable.enclosingScrollView;
    [scroll.contentView scrollPoint:NSMakePoint(0, 400)];
    NSPoint before = scroll.contentView.bounds.origin;
    launcher.modConflictOptionHeld = YES;
    [launcher.modsTable deselectAll:nil];
    [launcher windowDidResignKey:nil];
    assert(!launcher.modConflictOptionHeld && !launcher.modsTable.selectedRowIndexes.count);
    assert(fabs(scroll.contentView.bounds.origin.y - before.y) < 1);
    launcher.modFilter.stringValue = @"Mod9";
    [launcher filterMods:launcher.modFilter keepingSelection:@[@"Mod90"]];
    for (int i = 0; i < 3; ++i) { launcher.modConflictOptionHeld = YES; launcher.modConflictOptionHeld = NO; }
    assert([[launcher modAtRow:launcher.modsTable.selectedRow][@"name"] isEqual:@"Mod90"]);
    launcher.modFilter.stringValue = @"";
    [launcher filterMods:nil];
    std::cout << "  Passed: Option release/focus, selected peer visibility, no-selection viewport and search" << std::endl;
}

static void test_filter_layout_and_separator_state(LauncherCoordinator* launcher)
{
    const auto modsRow = [launcher sidebarRowForPageIndex:1];
    [launcher.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:modsRow] byExtendingSelection:NO];
    id mods = [launcher forwardingTargetForSelector:@selector(modsPage)];
    NSPopUpButton* activation = [mods valueForKey:@"enabledFilter"];
    assert([activation.itemTitles isEqualToArray:(@[@"Show all", @"Enabled only", @"Disabled only"])]);
    launcher.mods = @[
        @{@"name": @"Closed_separator", @"separator": @YES},
        @{@"name": @"Texture A", @"priority": @1, @"available": @YES, @"enabled": @YES, @"hasConflict": @YES,
          @"metadata": @{@"installationfile": @"/tmp/example/Downloads/Sound & Voices/Texture_A_v1.7z"}},
        @{@"name": @"Open_separator", @"separator": @YES},
        @{@"name": @"Texture B", @"priority": @2, @"available": @YES, @"enabled": @NO,
          @"metadata": @{@"installationfile": @"C:\\Downloads\\Texture_B_v2.rar"}},
        @{@"name": @"Absent_separator", @"separator": @YES},
        @{@"name": @"Script C", @"priority": @3, @"available": @YES, @"enabled": @YES},
    ];
    launcher.collapsedSeparators = [NSMutableSet setWithArray:@[@"Closed_separator", @"Absent_separator"]];
    launcher.modFilter.stringValue = @"Texture";
    [launcher filterMods:launcher.modFilter];
    assert([launcher.visibleModIndexes isEqualToArray:(@[@0, @2, @3])]);
    assert([launcher.modsTable tableColumnWithIdentifier:@"content"] == nil);
    NSTableColumn* installCol = [launcher.modsTable tableColumnWithIdentifier:@"installationfile"];
    assert([[launcher tableView:launcher.modsTable objectValueForTableColumn:installCol row:0] isEqual:@"Closed"]);
    [launcher.collapsedSeparators removeObject:@"Open_separator"];
    for (NSValue* size in @[[NSValue valueWithSize:NSMakeSize(1800, 900)],
                            [NSValue valueWithSize:NSMakeSize(1280, 800)],
                            [NSValue valueWithSize:NSMakeSize(1040, 680)],
                            [NSValue valueWithSize:NSMakeSize(900, 600)]])
    {
        [launcher.panel setContentSize:size.sizeValue];
        [launcher.panel.contentView layoutSubtreeIfNeeded];
        NSRect activationFrame = [activation convertRect:activation.bounds toView:launcher.panel.contentView];
        NSRect fieldFrame = [launcher.modFilter convertRect:launcher.modFilter.bounds toView:launcher.panel.contentView];
        NSRect field = [launcher.modFilter.superview convertRect:launcher.modFilter.superview.bounds toView:launcher.panel.contentView];
        NSRect details = [launcher.modDetailsButton convertRect:launcher.modDetailsButton.bounds toView:launcher.panel.contentView];
        NSDictionary* toolbarButtons = [mods valueForKey:@"toolbarButtons"];
        NSButton* settings = toolbarButtons[@"Settings"];
        NSRect settingsRect = [settings convertRect:settings.bounds toView:launcher.panel.contentView];
        assert(!toolbarButtons[@"Actions"] && !toolbarButtons[@"Filters"]);
        assert(NSWidth(fieldFrame) >= 109 && NSWidth(field) <= 321 && NSMaxX(activationFrame) <= NSMinX(field));
        assert(fabs(NSMidY(activationFrame) - NSMidY(fieldFrame)) <= 2);
        assert(NSMaxX(field) <= NSMinX(settingsRect) && NSMaxX(settingsRect) <= NSMinX(details));
        if (size.sizeValue.width >= 1200)
            assert(NSMinX(details) - NSMaxX(settingsRect) > 100);
        assert(NSMaxX(details) <= size.sizeValue.width - 23);
        assert(fabs([launcher.modDetailsButton alignmentRectForFrame:launcher.modDetailsButton.bounds].size.height - 28.0) < 0.5);
        assert(NSMaxX(fieldFrame) <= NSMaxX(field));
        assert(launcher.modsTable.cornerView == nil);
        assert(launcher.modsTable.enclosingScrollView.verticalScroller.controlSize == NSControlSizeSmall);
        assert(launcher.modsTable.enclosingScrollView.horizontalScroller.controlSize == NSControlSizeSmall);
    }
    // Verify default status column grouping: enabled, priority, conflicts, patches, name.
    assert([launcher.modsTable.tableColumns[0].identifier isEqual:@"enabled"]);
    assert([launcher.modsTable.tableColumns[1].identifier isEqual:@"priority"]);
    assert([launcher.modsTable.tableColumns[2].identifier isEqual:@"conflicts"]);
    assert([launcher.modsTable.tableColumns[3].identifier isEqual:@"patches"]);
    assert([launcher.modsTable.tableColumns[4].identifier isEqual:@"name"]);
    // Verify legacy saved default order migrates patches before name.
    SettingsStore::set_preference(@"ModlistView", @{
        @"order": @[@"enabled", @"priority", @"conflicts", @"name", @"patches",
                    @"content", @"version", @"installationfile", @"notes", @"comments", @"url"]
    });
    [launcher restoreModView];
    assert([launcher.modsTable.tableColumns[3].identifier isEqual:@"patches"]);
    assert([launcher.modsTable.tableColumns[4].identifier isEqual:@"name"]);
    // Verify installationfile filename-only formatting for POSIX and Windows paths.
    launcher.modFilter.stringValue = @"Texture";
    [launcher.collapsedSeparators removeObject:@"Closed_separator"];
    [activation selectItemAtIndex:0];
    [launcher filterMods:launcher.modFilter];
    assert([launcher.visibleModIndexes isEqualToArray:(@[@0, @1, @2, @3])]);
    assert([[launcher tableView:launcher.modsTable objectValueForTableColumn:installCol row:1] isEqual:@"Texture_A_v1.7z"]);
    [launcher.collapsedSeparators addObject:@"Closed_separator"];
    [activation selectItemAtIndex:2];
    [NSApp sendAction:activation.action to:activation.target from:activation];
    assert(launcher.visibleModIndexes.count == 2);
    assert([[launcher tableView:launcher.modsTable objectValueForTableColumn:installCol row:1] isEqual:@"Texture_B_v2.rar"]);
    assert([launcher.visibleModIndexes isEqualToArray:(@[@2, @3])]);
    NSTableRowView* separator = [launcher.modsTable rowViewAtRow:0 makeIfNecessary:YES];
    [launcher toggleSeparator:separator];
    assert([launcher.visibleModIndexes isEqualToArray:@[@2]]);
    [mods expandAllSeparators:nil];
    assert([launcher.visibleModIndexes isEqualToArray:(@[@2, @3])]);
    assert([launcher.collapsedSeparators isEqualToSet:([NSSet setWithArray:@[@"Closed_separator", @"Absent_separator"]])]);
    [launcher.collapsedSeparators removeObject:@"Absent_separator"];
    [mods collapseAllSeparators:nil];
    assert(![launcher.collapsedSeparators containsObject:@"Absent_separator"]);
    [mods performSelector:@selector(resetModFilters:) withObject:launcher.modFilter];
    assert([launcher.visibleModIndexes isEqualToArray:(@[@0, @2, @4, @5])]);
    [mods expandAllSeparators:nil];
    assert(launcher.visibleModIndexes.count == 6);
    NSMutableDictionary* texture = [launcher.mods[1] mutableCopy];
    texture[@"peers"] = @[@"Script C"];
    NSMutableArray* modsWithPeers = [launcher.mods mutableCopy];
    modsWithPeers[1] = texture;
    launcher.mods = modsWithPeers;
    [launcher.collapsedSeparators addObject:@"Absent_separator"];
    [launcher filterMods:nil keepingSelection:@[@"Texture A"]];
    assert(![launcher.visibleModIndexes containsObject:@5]);
    launcher.modConflictOptionHeld = YES;
    assert([launcher.visibleModIndexes containsObject:@5]);
    launcher.modConflictOptionHeld = NO;
    assert(![launcher.visibleModIndexes containsObject:@5]);
    assert([launcher.collapsedSeparators containsObject:@"Absent_separator"]);

    NSDictionary* buttons = [mods valueForKey:@"toolbarButtons"];
    assert(buttons[@"Install mod"] && buttons[@"New separator"] && !buttons[@"Actions"] && !buttons[@"Filters"]);
    NSButton* settingsButton = buttons[@"Settings"];
    assert(![settingsButton.menu itemWithTitle:@"Columns"]);
    assert([settingsButton.menu itemWithTitle:@"Ignored files…"]);
    NSMenuItem* fill = [[settingsButton.menu itemWithTitle:@"Separator colors"].submenu itemWithTitle:@"Fill entire row"];
    [NSApp sendAction:fill.action to:fill.target from:fill];
    assert(launcher.fullColorSeparators && fill.state == NSControlStateValueOn);
    assert([SettingsStore::copy_preference(@"ModlistView")[@"fullColorSeparators"] boolValue]);
    [launcher.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
    std::cout << "  Passed: Activation filter, toolbar layout and persistent separator state" << std::endl;
}

static void test_mod_column_adaptation(LauncherCoordinator* launcher)
{
    [launcher.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:[launcher sidebarRowForPageIndex:1]]
        byExtendingSelection:NO];
    auto* page = (ModlistPageController*)[launcher forwardingTargetForSelector:@selector(modsPage)];
    NSTableView* table = launcher.modsTable;
    [launcher.panel setContentSize:NSMakeSize(1280, 800)];
    [launcher setModDetailsVisible:NO];
    NSMutableArray* mods = [NSMutableArray new];
    for (NSUInteger i = 0; i < 750; ++i)
        [mods addObject:@{@"name":[NSString stringWithFormat:@"Mod %lu", i], @"priority":@(i),
            @"enabled":@(i % 2 == 0), @"available":@(i % 3 != 0), @"conflict":i % 2 ? @"—" : @"↑",
            @"patches":@"12", @"peers":@[@"Mod 2"]}];
    launcher.mods = mods;
    [launcher filterMods:nil keepingSelection:@[@"Mod 1"]];
    [table.enclosingScrollView.contentView scrollToPoint:NSMakePoint(0, 100)];
    NSArray* indexes = launcher.visibleModIndexes;
    [table selectRowIndexes:[NSIndexSet indexSetWithIndex:2] byExtendingSelection:NO];
    assert(launcher.visibleModIndexes == indexes);
    assert([[launcher modAtRow:table.selectedRow][@"name"] isEqual:@"Mod 2"]);
    for (NSUInteger target : {700u, 10u, 720u, 0u})
    {
        [table scrollRowToVisible:target];
        [table layoutSubtreeIfNeeded];
        NSRange rows = [table rowsInRect:table.visibleRect];
        for (NSUInteger row = rows.location; row < NSMaxRange(rows); ++row)
        {
            NSDictionary* mod = [launcher modAtRow:row];
            NSTableCellView* name = [table viewAtColumn:[table columnWithIdentifier:@"name"] row:row makeIfNecessary:YES];
            NSTableCellView* enabled = [table viewAtColumn:[table columnWithIdentifier:@"enabled"] row:row makeIfNecessary:YES];
            NSButton* checkbox = (NSButton*)enabled.subviews.firstObject;
            assert([name.textField.stringValue isEqual:[launcher tableView:table
                objectValueForTableColumn:[table tableColumnWithIdentifier:@"name"] row:row]]);
            NSColor* expected = ![mod[@"enabled"] boolValue] ? NSColor.secondaryLabelColor :
                ([mod[@"available"] boolValue] ? NSColor.labelColor : NSColor.systemRedColor);
            assert([name.textField.textColor isEqual:expected]);
            assert(checkbox.tag == (NSInteger)row);
            assert((checkbox.state == NSControlStateValueOn) == [mod[@"enabled"] boolValue]);
        }
    }

    // Both header and split drags must work with the required columns anywhere.
    for (NSArray<NSString*>* order in @[
        @[@"enabled", @"priority", @"conflicts", @"name", @"patches", @"version", @"notes"],
        @[@"name", @"version", @"patches", @"conflicts", @"notes", @"enabled", @"priority"],
        @[@"patches", @"notes", @"priority", @"name", @"enabled", @"version", @"conflicts"]])
    {
        launcher.fittingModColumns = YES;
        [page.hiddenModColumns removeAllObjects];
        for (NSTableColumn* column in table.tableColumns)
            if (![order containsObject:column.identifier]) [page.hiddenModColumns addObject:column.identifier];
        for (NSUInteger i = 0; i < order.count; ++i)
            [table moveColumn:[table columnWithIdentifier:order[i]] toColumn:i];
        launcher.modColumnWidths[@"version"] = @230;
        launcher.modColumnWidths[@"notes"] = @240;
        launcher.modNameWidthOffset = 120;
        page.modNameWidthCustomized = YES;
        launcher.fittingModColumns = NO;
        [launcher fitModColumns];
        CGFloat preferredName = [table tableColumnWithIdentifier:@"name"].width;
        NSSet* configuredHidden = [page.hiddenModColumns copy];
        [launcher setModDetailsVisible:YES];

        auto widthsAt = [&](CGFloat width) {
            CGFloat total = NSWidth(launcher.modSplit.bounds);
            [launcher.modSplit setPosition:width ofDividerAtIndex:0];
            [launcher.panel.contentView layoutSubtreeIfNeeded];
            [launcher fitModColumns];
            CGFloat available = NSWidth(table.enclosingScrollView.contentView.bounds);
            CGFloat occupied = 0;
            NSMutableDictionary* result = [NSMutableDictionary new];
            for (NSTableColumn* column in table.tableColumns)
            {
                result[column.identifier] = column.hidden ? @(-1) : @(column.width);
                if (column.hidden) continue;
                occupied += column.width + table.intercellSpacing.width;
                assert(column.width >= column.minWidth - 0.5);
                if (required_mod_column(column.identifier) && status_mod_column(column.identifier))
                    assert(fabs(column.width - column.minWidth) < 0.5);
            }
            assert([table tableColumnWithIdentifier:@"name"].width >= 160);
            if (occupied > available + 1)
                NSLog(@"column overflow order=%@ requested=%g available=%g occupied=%g widths=%@", order, width, available, occupied, result);
            assert(occupied <= available + 1);
            assert(total == NSWidth(launcher.modSplit.bounds));
            assert([page.hiddenModColumns isEqual:configuredHidden]);
            return result;
        };
        NSDictionary* wide = widthsAt(760);
        NSDictionary* narrow = widthsAt(400);
        assert(![narrow isEqual:wide]);
        assert([wide isEqual:widthsAt(760)]);
        NSDictionary* repeatedNarrow = widthsAt(400);
        if (![narrow isEqual:repeatedNarrow]) NSLog(@"unstable layout %@ -> %@", narrow, repeatedNarrow);
        assert([narrow isEqual:repeatedNarrow]);
        // Auto-hidden optional columns are a suffix in the user's optional order.
        BOOL hiddenOptional = NO;
        for (NSString* identifier in order)
        {
            if (required_mod_column(identifier)) continue;
            BOOL hidden = [table tableColumnWithIdentifier:identifier].hidden;
            assert(!hiddenOptional || hidden);
            hiddenOptional |= hidden;
        }
        // Horizontal offset is clamped when a smaller document replaces a wide one.
        [table.enclosingScrollView.contentView scrollToPoint:NSMakePoint(10000, 100)];
        [launcher fitModColumns];
        assert(table.enclosingScrollView.contentView.bounds.origin.x < 1);
        NSPoint origin = table.enclosingScrollView.contentView.bounds.origin;
        [table.enclosingScrollView.contentView scrollToPoint:NSMakePoint(0, origin.y + 50)];
        assert([narrow isEqual:widthsAt(400)]);
        [launcher setModDetailsVisible:NO];
        assert(fabs([table tableColumnWithIdentifier:@"name"].width - preferredName) < 1);
        assert([table tableColumnWithIdentifier:@"version"].width == 230);
        assert([table tableColumnWithIdentifier:@"notes"].width == 240);
        for (NSString* identifier in order) assert(![table tableColumnWithIdentifier:identifier].hidden);
        [launcher saveModView];
        [launcher restoreModView];
        for (NSUInteger i = 0; i < order.count; ++i)
            assert([table.tableColumns[i].identifier isEqual:order[i]]);
        assert(fabs([table tableColumnWithIdentifier:@"name"].width - preferredName) < 1);
    }
    std::cout << "  Passed: 750-row selection, reused cells, reordered columns, reversible fitting and restored widths" << std::endl;

}

static void test_mod_text_resize_baseline(LauncherCoordinator* launcher)
{
    auto* page = (ModlistPageController*)[launcher forwardingTargetForSelector:@selector(modsPage)];
    NSTableView* table = launcher.modsTable;
    NSMutableArray* mods = [launcher.mods mutableCopy];
    NSMutableDictionary* named = [mods[740] mutableCopy];
    named[@"name"] = @"Job_to_Done_-_Redone_ver._1.9.1";
    mods[740] = named;
    launcher.mods = mods;
    [table reloadData];
    [page.hiddenModColumns addObjectsFromArray:@[@"version", @"notes", @"comments", @"url", @"installationfile"]];
    page.modNameWidthCustomized = NO;
    launcher.modNameWidthOffset = 0;
    [launcher setModDetailsVisible:YES];
    launcher.panel.contentView.wantsLayer = YES;
    for (NSNumber* points in @[@11, @13, @15, @18])
    {
        [launcher.modTextSize selectItemWithTag:points.integerValue];
        [launcher modTextSizeChanged:launcher.modTextSize];
        [table scrollRowToVisible:749];
        [launcher.panel.contentView layoutSubtreeIfNeeded];
        CGFloat baseline = -1;
        double inkCenter = -1;
        for (NSUInteger step = 0; step <= 80; ++step)
        {
            CGFloat width = 390 + (step <= 40 ? step : 80 - step) * 0.5;
            [launcher.modSplit setPosition:width ofDividerAtIndex:0];
            [launcher.panel.contentView layoutSubtreeIfNeeded];
            [launcher fitModColumns];
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.001, false);
            NSTableCellView* cell = [table viewAtColumn:[table columnWithIdentifier:@"name"] row:740 makeIfNecessary:YES];
            [cell layoutSubtreeIfNeeded];
            NSTextField* label = cell.textField;
            assert(label.font.pointSize == points.doubleValue);
            CGFloat currentBaseline = NSMinY(label.frame) + label.firstBaselineOffsetFromTop;
            if (baseline < 0) baseline = currentBaseline;
            assert(fabs(currentBaseline - baseline) < 0.01);
            assert(NSMinY(label.frame) >= 0 && NSMaxY(label.frame) <= NSHeight(cell.bounds));
            // Inspect the rendered prefix so truncation at the right cannot
            // disguise a one-pixel vertical shift of the unchanged glyphs.
            label.textColor = NSColor.whiteColor;
            assert(NSMaxX(label.frame) <= NSWidth(cell.bounds));
            NSBitmapImageRep* bitmap = [cell bitmapImageRepForCachingDisplayInRect:cell.bounds];
            assert(bitmap);
            [cell cacheDisplayInRect:cell.bounds toBitmapImageRep:bitmap];
            double ink = 0, weightedY = 0;
            for (NSInteger y = 0; y < bitmap.pixelsHigh; ++y)
                for (NSInteger x = 12; x < MIN(72, bitmap.pixelsWide); ++x)
                {
                    NSColor* pixel = [bitmap colorAtX:x y:y];
                    double weight = pixel.redComponent * pixel.alphaComponent;
                    ink += weight;
                    weightedY += weight * y;
                }
            assert(ink > 0);
            double center = weightedY / ink;
            if (inkCenter < 0) inkCenter = center;
            assert(fabs(center - inkCenter) < 0.05);
        }
    }
    std::cout << "  Passed: rendered text baseline across divider drags at 11/13/15/18 pt" << std::endl;
}

static NSString* fixture_manifest_path;
static IMP original_bundle_resource;

static NSString* layout_bundle_resource(NSBundle* bundle, SEL selector, NSString* name, NSString* type)
{
    if (bundle == NSBundle.mainBundle && [name isEqual:@"BUILD-MANIFEST"] && [type isEqual:@"json"])
        return fixture_manifest_path;
    return ((NSString* (*)(NSBundle*, SEL, NSString*, NSString*))original_bundle_resource)(
        bundle, selector, name, type);
}

static void check_shared_inspector_layout(LauncherCoordinator* launcher)
{
    const char* captures = getenv("DARWIN_LAUNCHER_LAYOUT_CAPTURE_DIR");
    NSView* windowContent = launcher.panel.contentView;
    auto* play = (PlayPageController*)launcher.pageControllers[0];
    auto* mods = (ModlistPageController*)[launcher forwardingTargetForSelector:@selector(modsPage)];
    auto visit = [&](NSString* name) {
        NSInteger pageIndex = [launcher.pages indexOfTabViewItemWithIdentifier:name];
        NSInteger row = [launcher sidebarRowForPageIndex:pageIndex];
        assert(row >= 0);
        [launcher.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
        [windowContent layoutSubtreeIfNeeded];
        assert([launcher.pages.selectedTabViewItem.identifier isEqual:name]);
    };
    NSArray<NSDictionary*>* saved = [play.saveCatalog copy];
    const auto oldMods = launcher.mods;
    const auto oldPath = launcher.gameDirectoryPath.stringValue;
    const auto oldWidth = launcher.modDetailsWidth;
    const auto oldAppearance = launcher.panel.appearance;
    const auto oldSize = windowContent.bounds.size;
    NSString* longName = @"Screen Space Shaders, extended texture and lighting compatibility for Anomaly";
    launcher.gameDirectoryPath.stringValue = @"/Applications/Games and Applications/Anomaly/Anomaly with a very long installation path";
    launcher.mods = @[@{@"name": longName, @"priority": @1, @"available": @YES, @"enabled": @NO,
        @"metadata": @{@"notes": @"Compatibility notes for this mod."}}];
    [launcher filterMods:nil];
    for (NSString* appearance in @[NSAppearanceNameAqua, NSAppearanceNameDarkAqua])
    {
        launcher.panel.appearance = [NSAppearance appearanceNamed:appearance];
        for (NSValue* size in @[[NSValue valueWithSize:NSMakeSize(1280, 800)],
                               [NSValue valueWithSize:NSMakeSize(900, 600)]])
        {
            [launcher.panel setContentSize:size.sizeValue];
            auto capture = [&](NSString* name) {
                if (!captures) return;
                [windowContent layoutSubtreeIfNeeded];
                NSRect bounds = windowContent.bounds;
                NSBitmapImageRep* bitmap = [windowContent bitmapImageRepForCachingDisplayInRect:bounds];
                [windowContent cacheDisplayInRect:bounds toBitmapImageRep:bitmap];
                NSString* output = [NSString stringWithFormat:@"%s/%@-%@-%.0f.png", captures,
                    name, appearance, size.sizeValue.width];
                assert([[bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
                    writeToFile:output atomically:YES]);
            };
            visit(@"Play");
            [launcher setAdvancedVisible:YES];
            [play.saveCatalog removeAllObjects];
            [play updateVisibleSavesForPath:nil];
            [windowContent layoutSubtreeIfNeeded];
            assert(!play.emptySaveMessage.hidden && [play.emptySaveMessage isDescendantOf:launcher.playSplit]);
            {
                NSView* savesHost = launcher.playSplit.arrangedSubviews[0];
                NSRect emptyRect = [play.emptySaveMessage convertRect:play.emptySaveMessage.bounds toView:savesHost];
                assert(fabs(NSMidY(emptyRect) - NSMidY(savesHost.bounds)) <= 2);
                assert(fabs(NSMidX(emptyRect) - NSMidX(savesHost.bounds)) <= 2);
            }
            capture(@"Play");
            play.saveCatalog = [@[@{@"name": @"Autosave", @"path": @"/fixture/autosave.scop", @"date": NSDate.date}] mutableCopy];
            [play updateVisibleSavesForPath:nil];
            assert(play.emptySaveMessage.hidden);

            const NSRect playFrame = [launcher.playSplit convertRect:launcher.playSplit.bounds toView:windowContent];
            visit(XRLauncherModsPage);
            [launcher setModDetailsVisible:YES];
            [launcher.modsTable deselectAll:nil];
            [launcher updateModDetails];
            assert([launcher.modDetailsTitle.stringValue isEqual:@"Select a mod"]);
            assert(mods.modDetailsContent.hidden);
            [launcher.modsTable selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
            [launcher updateModDetails];
            [windowContent layoutSubtreeIfNeeded];
            assert([launcher.modDetailsTitle.stringValue isEqual:longName] && !mods.modDetailsContent.hidden);
            assert(!mods.modDetailsNotes.hidden);
            const NSRect modsFrame = [launcher.modSplit convertRect:launcher.modSplit.bounds toView:windowContent];
            assert(fabs(NSMaxY(playFrame) - NSMaxY(modsFrame)) <= 2);
            launcher.modDetailsWidth = 310;
            [launcher applyModDetailsWidth];
            assert(fabs(NSWidth(launcher.modDetailsPane.frame) - 310) <= 1);
            launcher.modDetailsWidth = 360;
            [launcher applyModDetailsWidth];
            capture(@"Mods");

            visit(@"Settings");
            assert(NSMaxX(launcher.gameDirectoryPath.frame) <= NSMinX(launcher.chooseGameButton.frame));
            if (size.sizeValue.width >= 1200) {
                NSScrollView* formScroll = (NSScrollView*)launcher.cachedPages[@"Settings"].subviews.firstObject;
                NSView* column = formScroll.documentView.subviews.firstObject;
                NSRect colRect = [column convertRect:column.bounds toView:formScroll.contentView];
                assert(fabs(NSWidth(colRect) - 920.0) <= 1.0);
                assert(fabs(NSMidX(colRect) - NSMidX(formScroll.contentView.bounds)) <= 1.5);
            }
            capture(@"Settings");
            visit(@"About");
            {
                if (size.sizeValue.width >= 1200) {
                    NSScrollView* aboutScroll = (NSScrollView*)launcher.cachedPages[@"About"].subviews.firstObject;
                    NSView* aboutCol = aboutScroll.documentView.subviews.firstObject;
                    NSRect aboutRect = [aboutCol convertRect:aboutCol.bounds toView:aboutScroll.contentView];
                    assert(fabs(NSWidth(aboutRect) - 720.0) <= 1.0);
                    assert(fabs(NSMidX(aboutRect) - NSMidX(aboutScroll.contentView.bounds)) <= 1.5);
                }
                NSView* identityHeader = nil;
                NSView* projectHeading = nil;
                NSView* sourceRepo = nil;
                NSMutableArray* stack = [NSMutableArray arrayWithObject:launcher.cachedPages[@"About"]];
                while (stack.count) {
                    NSView* v = stack.lastObject; [stack removeLastObject];
                    if ([v.accessibilityIdentifier isEqualToString:@"aboutIdentityHeader"])
                        identityHeader = v;
                    if ([v isKindOfClass:NSTextField.class]) {
                        NSString* s = ((NSTextField*)v).stringValue;
                        if ([s isEqualToString:@"Project & Docs"]) projectHeading = v;
                        if ([s isEqualToString:@"Source repository"]) sourceRepo = v;
                    }
                    [stack addObjectsFromArray:v.subviews];
                }
                assert(identityHeader != nil && projectHeading != nil && sourceRepo != nil);
                assert(NSHeight(identityHeader.frame) >= 44 && NSHeight(identityHeader.frame) <= 56);
                const NSRect headingRect = [projectHeading convertRect:projectHeading.bounds toView:windowContent];
                const NSRect repoRect = [sourceRepo convertRect:sourceRepo.bounds toView:windowContent];
                assert(NSMinY(headingRect) - NSMaxY(repoRect) <= 32);
            }
            capture(@"About");
            if (launcher.cachedPages[@"Debug"]) {
                visit(@"Debug");
                const NSRect applyFrame = [launcher.applyDebugButton convertRect:launcher.applyDebugButton.bounds toView:windowContent];
                assert(NSMaxX(applyFrame) <= NSMaxX(windowContent.bounds));
                capture(@"Debug");
            }
            assert(NSEqualSizes(windowContent.bounds.size, size.sizeValue));
        }
    }
    launcher.panel.appearance = oldAppearance;
    [launcher.panel setContentSize:oldSize];
    launcher.gameDirectoryPath.stringValue = oldPath;
    launcher.modDetailsWidth = oldWidth;
    launcher.mods = oldMods;
    [launcher filterMods:nil];
    play.saveCatalog = [saved mutableCopy];
    [play updateCharacterPicker];
    [play updateVisibleSavesForPath:nil];
    [launcher setAdvancedVisible:NO];
    visit(@"Play");
    std::puts("  Passed: Shared inspector geometry, selection, empty saves and form layout");
}

static void wait_for_setup_validation(XRInstallationSetupController* setup)
{
    NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:5.0];
    while ((setup.validating || setup.busy) && [deadline timeIntervalSinceNow] > 0)
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, false);
    assert(!setup.validating && !setup.busy);
}

static void test_installation_setup(NSString* folder)
{
    XRInstallationSetupController* setup = [XRInstallationSetupController new];
    setup.preferenceDomain = [NSString stringWithUTF8String:getenv("DARWIN_PREFERENCE_DOMAIN")];
    setup.manifestPath = @"fixture";
    [setup build];
    wait_for_setup_validation(setup);
    assert(!setup.continueButton.enabled);
    assert([setup.gameButton.title isEqual:@"Choose…"] && [setup.mo2Button.title isEqual:@"Select…"] && [setup.mo2CreateButton.title isEqual:@"Create New…"]);
    assert(setup.mo2ClearButton.hidden && setup.engineDBCallout.hidden);
    assert([setup.gameStatusIcon.accessibilityIdentifier isEqual:@"circle.dashed"]);
    [setup.window.contentView layoutSubtreeIfNeeded];
    NSRect baseChoose = [setup.gameButton convertRect:setup.gameButton.bounds toView:setup.window.contentView];
    NSRect modsChoose = [setup.mo2CreateButton convertRect:setup.mo2CreateButton.bounds toView:setup.window.contentView];
    NSRect primary = [setup.continueButton convertRect:setup.continueButton.bounds toView:setup.window.contentView];
    assert(fabs(NSMinX(baseChoose) - NSMinX(modsChoose)) <= 1);
    assert(NSMaxX(primary) >= NSWidth(setup.window.contentView.bounds) - 25);

    // Valid Anomaly folder needing EngineDB install shows inline callout + "Install & Continue".
    setup.gameFolder = folder;
    engine_data_issue = @"Prepare this installation for the current build.";
    engine_data_has_recovery = false;
    engine_data_first_install = true;
    [setup validate];
    wait_for_setup_validation(setup);
    assert(setup.continueButton.enabled && [setup.continueButton.title isEqual:@"Install & Continue"]);
    assert(!setup.engineDBCallout.hidden);
    assert([setup.gameButton.title isEqual:@"Change…"] && [setup.mo2Button.title isEqual:@"Select…"]);
    assert(setup.mo2ClearButton.hidden);
    [setup.window.contentView layoutSubtreeIfNeeded];
    baseChoose = [setup.gameButton convertRect:setup.gameButton.bounds toView:setup.window.contentView];
    modsChoose = [setup.mo2CreateButton convertRect:setup.mo2CreateButton.bounds toView:setup.window.contentView];
    assert(fabs(NSMinX(baseChoose) - NSMinX(modsChoose)) <= 1);
    assert(![setup.gamePath.textColor isEqual:NSColor.systemRedColor]);
    assert([setup.gameStatusIcon.accessibilityIdentifier isEqual:@"checkmark.circle.fill"] && setup.gameStatus.hidden);
    assert([setup.mo2StatusIcon.accessibilityIdentifier isEqual:@"circle.dashed"]);

    // Updates show the actual backup root before any files are changed.
    engine_data_first_install = false;
    [setup validate];
    wait_for_setup_validation(setup);
    NSString* backupRoot = [folder stringByAppendingPathComponent:@".darwin-backups"];
    NSString* expectedBackupText = [NSString stringWithFormat:@"Backup will be created in: %@", backupRoot];
    assert([setup.calloutDetail.stringValue isEqual:expectedBackupText]);

    // Interrupted installation shows recovery copy + "Recover & Continue".
    engine_data_has_recovery = true;
    [setup validate];
    wait_for_setup_validation(setup);
    assert(setup.continueButton.enabled && [setup.continueButton.title isEqual:@"Recover & Continue"]);
    assert(!setup.engineDBCallout.hidden);

    // Single-step "Recover & Continue" runs prepare_inline without extra modals and finishes cleanly.
    engine_data_prepare_inline_calls = 0;
    engine_data_prepare_inline_error = nil;
    [setup proceed:nil];
    wait_for_setup_validation(setup);
    assert(engine_data_prepare_inline_calls == 1 && !setup.needsPreparation);

    // Ready installation shows "Continue" and hides EngineDB callout.
    engine_data_issue = nil;
    engine_data_has_recovery = false;
    [setup validate];
    wait_for_setup_validation(setup);
    assert(setup.continueButton.enabled && [setup.continueButton.title isEqual:@"Continue"]);
    assert(setup.engineDBCallout.hidden);
    NSSavePanel* createPanel = xr_new_mod_library_panel();
    assert([createPanel.nameFieldStringValue isEqual:@"new-modpack"] &&
           [createPanel.prompt isEqual:@"Create Modpack"] && createPanel.canCreateDirectories);

    // Create New makes only the named root, keeps validation read-only, then
    // setup initializes the INI-less native library when committed.
    NSString* nativeLibrary = [folder stringByAppendingPathComponent:@"fixture-native-library"];
    assert(![NSFileManager.defaultManager fileExistsAtPath:nativeLibrary]);
    assert([setup createMO2AtPath:nativeLibrary]);
    wait_for_setup_validation(setup);
    assert(setup.continueButton.enabled);
    assert(![NSFileManager.defaultManager fileExistsAtPath:[nativeLibrary stringByAppendingPathComponent:@"profiles"]]);
    assert([setup persistSelection]);
    assert(![NSFileManager.defaultManager fileExistsAtPath:[nativeLibrary stringByAppendingPathComponent:@"ModOrganizer.ini"]]);
    assert([NSFileManager.defaultManager fileExistsAtPath:[nativeLibrary stringByAppendingPathComponent:@"profiles/Default/modlist.txt"]]);
    for (NSString* child in @[@"downloads", @"mods", @"overwrite", @"profiles"])
        assert([NSFileManager.defaultManager fileExistsAtPath:[nativeLibrary stringByAppendingPathComponent:child]]);

    // Re-confirming the same MO2 library (e.g. during an EngineDB update) preserves
    // the saved DARWIN_MO2_PROFILE instead of reverting to ModOrganizer.ini's selected_profile.
    NSString* mo2Fixture = [folder stringByAppendingPathComponent:@"fixture-mo2-keep-profile"];
    NSFileManager* fm = NSFileManager.defaultManager;
    [fm createDirectoryAtPath:[mo2Fixture stringByAppendingPathComponent:@"mods"] withIntermediateDirectories:YES attributes:nil error:nil];
    [fm createDirectoryAtPath:[mo2Fixture stringByAppendingPathComponent:@"profiles/clean-custom"] withIntermediateDirectories:YES attributes:nil error:nil];
    [fm createDirectoryAtPath:[mo2Fixture stringByAppendingPathComponent:@"profiles/dev2-custom"] withIntermediateDirectories:YES attributes:nil error:nil];
    [@"[@General]\nselected_profile=@ByteArray(clean-custom)\n" writeToFile:[mo2Fixture stringByAppendingPathComponent:@"ModOrganizer.ini"]
                                                                  atomically:YES encoding:NSUTF8StringEncoding error:nil];
    [@"" writeToFile:[mo2Fixture stringByAppendingPathComponent:@"profiles/clean-custom/modlist.txt"]
          atomically:YES encoding:NSUTF8StringEncoding error:nil];
    [@"" writeToFile:[mo2Fixture stringByAppendingPathComponent:@"profiles/dev2-custom/modlist.txt"]
          atomically:YES encoding:NSUTF8StringEncoding error:nil];
    CFPreferencesSetAppValue(CFSTR("RuntimeSettings"), (__bridge CFPropertyListRef)@{
        @"DARWIN_MO2_INSTANCE": mo2Fixture,
        @"DARWIN_MO2_PROFILE": @"dev2-custom",
    }, (__bridge CFStringRef)setup.preferenceDomain);
    CFPreferencesAppSynchronize((__bridge CFStringRef)setup.preferenceDomain);
    setup.gameFolder = folder;
    setup.mo2Folder = mo2Fixture;
    assert([setup persistSelection]);
    NSDictionary* preserved = CFBridgingRelease(CFPreferencesCopyAppValue(CFSTR("RuntimeSettings"), (__bridge CFStringRef)setup.preferenceDomain));
    assert([preserved[@"DARWIN_MO2_PROFILE"] isEqual:@"dev2-custom"]);

    // Optional MO2 folder shows Change… + inline Clear button; clearing restores Choose….
    setup.mo2Folder = [folder stringByAppendingPathComponent:@"nonexistent-mo2"];
    [setup validate];
    wait_for_setup_validation(setup);
    assert([setup.mo2Button.title isEqual:@"Select…"] && !setup.mo2ClearButton.hidden);
    assert(!setup.continueButton.enabled && [setup.mo2StatusIcon.accessibilityIdentifier isEqual:@"exclamationmark.triangle.fill"]);
    [setup.mo2ClearButton performClick:nil];
    wait_for_setup_validation(setup);
    assert(setup.mo2Folder.length == 0 && setup.mo2ClearButton.hidden && [setup.mo2Button.title isEqual:@"Select…"]);
    assert(setup.continueButton.enabled);

    // Invalid Anomaly folder disables Continue and shows SF Symbol warning + inline reason.
    setup.gameFolder = [folder stringByAppendingPathComponent:@"missing"];
    [setup validate];
    wait_for_setup_validation(setup);
    assert(!setup.continueButton.enabled && [setup.gameStatus.stringValue containsString:@"unreadable"]);
    assert([setup.gameStatusIcon.accessibilityIdentifier isEqual:@"exclamationmark.triangle.fill"] && [setup.gameButton.title isEqual:@"Change…"]);
    const auto normalHeight = NSHeight(setup.window.contentView.bounds);
    setup.gameFolder = [folder stringByAppendingPathComponent:[@"folder-" stringByPaddingToLength:420 withString:@"long" startingAtIndex:0]];
    [setup validate];
    wait_for_setup_validation(setup);
    assert(NSHeight(setup.window.contentView.bounds) > normalHeight);
    std::cout << "  Passed: setup onboarding, inline EngineDB install/recovery, optional MO2 clear and wrapping paths" << std::endl;
}

static void test_app_menu(void)
{
    std::cout << "Testing application menu structure..." << std::endl;
    xr_install_app_menu_items();
    NSMenu* appMenu = NSApp.mainMenu.itemArray.firstObject.submenu;
    assert(appMenu != nil);

    // Expected items:
    // 0: About Anomaly
    // 1: Separator
    // 2: Pick installation
    // 3: Licenses
    // 4: Separator
    // 5: Quit Anomaly
    assert(appMenu.numberOfItems == 6);
    assert([[appMenu itemAtIndex:0].title isEqualToString:@"About Anomaly"]);
    assert([appMenu itemAtIndex:1].isSeparatorItem);
    assert([[appMenu itemAtIndex:2].title isEqualToString:@"Pick installation"]);
    assert([[appMenu itemAtIndex:3].title isEqualToString:@"Licenses"]);
    assert([appMenu itemAtIndex:4].isSeparatorItem);
    assert([[appMenu itemAtIndex:5].title isEqualToString:@"Quit Anomaly"]);
    assert([[appMenu itemAtIndex:5].keyEquivalent isEqualToString:@"q"]);

    // Ensure removed items are NOT present anywhere in the menu
    for (NSMenuItem* item in appMenu.itemArray)
    {
        assert(![item.title containsString:@"Open Installation Folder"]);
        assert(![item.title containsString:@"Show Logs Folder"]);
        assert(![item.title containsString:@"Toggle Full Screen"]);
        assert(![item.title containsString:@"Effective settings"]);
    }

    std::cout << "  Passed: Application menu structure" << std::endl;
}

int main(int argc, char** argv)
{
    @autoreleasepool {
        Method origMethod = class_getInstanceMethod([NSAlert class], @selector(runModal));
        method_setImplementation(origMethod, (IMP)swizzled_runModal);

        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
        std::filesystem::path game = std::filesystem::temp_directory_path() / ("d99-game-" + std::to_string(getpid()));
        installation_fixture(game);
        [NSFileManager.defaultManager changeCurrentDirectoryPath:@(game.c_str())];
        setenv("DARWIN_RELAUNCH_RECORD", (game / "relaunch.txt").c_str(), 1);
        fixture_manifest_path = @((game / "BUILD-MANIFEST.json").c_str());
        NSData* manifest = [NSJSONSerialization dataWithJSONObject:@{
            @"engine": @{@"branch": @"dev", @"commit": @"0123456789abcdef", @"short_version": @"0.1.0",
                @"build_version": @"Review build"},
            @"meta": @{@"built_at": @"2026-11-17 19:00", @"dxmt_branch": @"dev", @"dxmt_commit": @"abcdef012345",
                @"vkd3d_branch": @"main", @"vkd3d_commit": @"123456789abc"}
        } options:0 error:nil];
        assert([manifest writeToFile:fixture_manifest_path atomically:YES]);
        Method resourceMethod = class_getInstanceMethod(NSBundle.class, @selector(pathForResource:ofType:));
        original_bundle_resource = method_setImplementation(resourceMethod, (IMP)layout_bundle_resource);
        LauncherCoordinator* launcher = [LauncherCoordinator new];
        [launcher build];
        [launcher loadControls];

        test_save_character_filter(launcher);
        test_play_advanced_layout(launcher);
        test_conflict_controls(launcher);
        test_command_line_flags(launcher);

        std::filesystem::path tempDir = std::filesystem::temp_directory_path() / ("launcher-test-" + std::to_string(getpid()));
        std::filesystem::create_directories(tempDir);
        test_fully_shadowed_mods(tempDir);
        std::filesystem::remove_all(tempDir);

        test_page_visibility_and_reset_isolation(launcher);
        test_bug022_option_filter_scroll(launcher);
        test_filter_layout_and_separator_state(launcher);
        test_mod_column_adaptation(launcher);
        test_mod_text_resize_baseline(launcher);
        test_installation_setup(@(game.c_str()));
        test_app_menu();
        check_shared_inspector_layout(launcher);

        std::filesystem::remove_all(game);
        std::puts("All native port launcher polish contract checks passed successfully!");
    }
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix="launcher-polish-contract-") as directory:
    fixture = Path(directory) / "fixture.mm"
    fixture.write_text(test_source)
    binary = Path(directory) / "contract_runner"
    sdk = subprocess.check_output(["xcrun", "--show-sdk-path"], text=True).strip()
    compile_cmd = [
        "/usr/bin/c++", "-std=c++20", "-Wno-register", "-fobjc-arc", "-framework", "Cocoa", "-framework", "CoreServices", "-framework", "QuartzCore",
        "-I", str(here), "-I", str(root / "xrCore"), "-I", str(root / "xrCore/darwin"), "-I", str(root / "xrEngine"), "-I", str(darwin), "-I", str(launcher),
        "-I", str(root / "3rd party/libarchive"), "-I", sdk + "/usr/include/libxml2",
        str(fixture),
        str(root / "xrCore/darwin" / "mo2_import.cpp"),
        str(root / "xrCore/darwin" / "mod_overlay.cpp"),
        str(launcher / "mo2_profile_document.cpp"),
        str(launcher / "mod_install.cpp"),
        str(launcher / "mod_update.cpp"),
        str(launcher / "xr_launcher_lzo.cpp"),
        str(launcher / "xr_launcher_lzhuf.cpp"),
        str(launcher / "xr_mod_installer.mm"),
        str(launcher / "xr_launcher_scan_cache.mm"),
        str(launcher / "xr_fomod_model.mm"),
        str(launcher / "xr_app_settings.mm"),
        "-larchive", "-lxml2",
        "-o", str(binary)
    ]
    subprocess.check_call(compile_cmd)
    env = os.environ.copy()
    env["DARWIN_PREFERENCE_DOMAIN"] = f"com.elseform.AnomalyDXMT.LauncherPolish.{os.getpid()}"
    for key in ("MTL_HUD_ENABLED", "MTL_CAPTURE_ENABLED", "MTL_DEBUG_LAYER", "MTL_SHADER_VALIDATION",
                "DARWIN_FLAGS"):
        env.pop(key, None)
    env.pop("DARWIN_SMAP_SIZE", None)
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
