#include "xr_launcher_internal.h"
#include "xr_engine_data.h"

@implementation XRSettingsColumns
+ (instancetype)columnsWithLeft:(NSView*)left right:(NSView*)right
{
    if ([left isKindOfClass:NSStackView.class])
        [(NSStackView*)left setHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationVertical];
    if ([right isKindOfClass:NSStackView.class])
        [(NSStackView*)right setHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationVertical];
    XRSettingsColumns* columns = [XRSettingsColumns stackViewWithViews:@[left, right]];
    columns.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    columns.alignment = NSLayoutAttributeTop;
    columns.distribution = NSStackViewDistributionFillEqually;
    columns.spacing = 28;
    [columns setHuggingPriority:NSLayoutPriorityFittingSizeCompression forOrientation:NSLayoutConstraintOrientationVertical];
    columns.narrowWidths = @[
        [left.widthAnchor constraintEqualToAnchor:columns.widthAnchor],
        [right.widthAnchor constraintEqualToAnchor:columns.widthAnchor],
    ];
    return columns;
}

- (void)setFrameSize:(NSSize)size
{
    BOOL narrow = size.width < 760;
    NSUserInterfaceLayoutOrientation direction = narrow ? NSUserInterfaceLayoutOrientationVertical :
        NSUserInterfaceLayoutOrientationHorizontal;
    if (self.orientation != direction)
    {
        self.orientation = direction;
        self.alignment = narrow ? NSLayoutAttributeLeading : NSLayoutAttributeTop;
        self.distribution = narrow ? NSStackViewDistributionFill : NSStackViewDistributionFillEqually;
        if (narrow) [NSLayoutConstraint activateConstraints:self.narrowWidths];
        else [NSLayoutConstraint deactivateConstraints:self.narrowWidths];
    }
    [super setFrameSize:size];
}
@end

@implementation InstallationPageController
- (BOOL)selectGameDirectory:(NSString*)folder
{
    LauncherCoordinator* launcher = self.launcher;
    NSString* fsgame = [folder stringByAppendingPathComponent:@"fsgame.ltx"];
    [launcher refreshEffectiveSettings];
    NSString* instance = launcher.effectiveSettings[@"DARWIN_MO2_INSTANCE"][@"value"];
    NSString* profile = launcher.effectiveSettings[@"DARWIN_MO2_PROFILE"][@"value"];
    NSDictionary* failures = InstallationService::preflight(fsgame, instance, profile, nil, false);
    if (failures[@"db"] && !failures[@"base"] && !failures[@"appdata"])
    {
        if (!EngineDataService::prepare(fsgame)) return NO;
        failures = InstallationService::preflight(fsgame, instance, profile, nil, false);
    }
    if (failures.count)
    {
        show_message(@"Installation needs repair", InstallationService::preflight_message(failures));
        return NO;
    }
    if ([folder isEqualToString:InstallationService::working_directory()]) return YES;
    NSDictionary* oldValues = SettingsStore::saved_values();
    NSString* oldAdvanced = SettingsStore::saved_advanced();
    if (![launcher persistRequiringMods:NO])
    {
        SettingsStore::store_settings(oldValues, oldAdvanced);
        return NO;
    }
    id previous = SettingsStore::copy_preference(@"FsgamePath");
    id reselect = SettingsStore::copy_preference(kReselectKey);
    SettingsStore::set_preference(@"FsgamePath", fsgame);
    SettingsStore::set_preference(kReselectKey, nil);
    if (!CFPreferencesAppSynchronize(kDomain))
    {
        SettingsStore::set_preference(@"FsgamePath", previous);
        SettingsStore::set_preference(kReselectKey, reselect);
        SettingsStore::store_settings(oldValues, oldAdvanced);
        CFPreferencesAppSynchronize(kDomain);
        show_message(@"Base game", @"The game folder could not be saved. The previous selection was kept. Check that your macOS preferences folder is writable, then try again.");
        return NO;
    }
    relaunch_application();
    return YES;
}

- (void)chooseGameDirectory:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSOpenPanel* picker = NSOpenPanel.openPanel;
    picker.canChooseDirectories = YES;
    picker.canChooseFiles = NO;
    picker.allowsMultipleSelection = NO;
    picker.prompt = @"Choose Base Game";
    picker.message = @"Choose the Anomaly folder containing fsgame.ltx and gamedata. The launcher restarts after choosing another game folder.";
    picker.directoryURL = [NSURL fileURLWithPath:InstallationService::working_directory()];
    [picker beginSheetModalForWindow:launcher.panel completionHandler:^(NSModalResponse response) {
        if (response == NSModalResponseOK) [launcher selectGameDirectory:picker.URL.path];
    }];
}

// Save only installation/profile choices; picking MO2 must not apply draft
// Display/Input/Debug changes or export environment overrides as saved values.
- (BOOL)saveModSelection
{
    LauncherCoordinator* launcher = self.launcher;
    // Missing enabled folders still permit selecting the profile for repair.
    if (launcher.modsError.length && launcher.modSession->document.path().empty())
    { show_message(@"Mods", launcher.modsError); return NO; }
    NSDictionary* previous = SettingsStore::saved_values();
    NSString* advanced = SettingsStore::saved_advanced();
    NSMutableDictionary* values = [previous mutableCopy];
    for (NSString* key in @[@"DARWIN_MO2_INSTANCE", @"DARWIN_MO2_PROFILE"])
    {
        BOOL locked = [key isEqual:@"DARWIN_MO2_INSTANCE"] ? launcher.modsInstanceLocked : launcher.modsProfileLocked;
        if (locked) continue;
        NSString* value = [launcher valueOfControl:launcher.controls[key]];
        if (value.length) values[key] = value;
        else [values removeObjectForKey:key];
    }
    NSDictionary* snapshot = RuntimeConfiguration::snapshot(values, advanced);
    NSString* instance = snapshot[@"DARWIN_MO2_INSTANCE"][@"value"];
    NSString* profile = snapshot[@"DARWIN_MO2_PROFILE"][@"value"];
    NSDictionary* failures = InstallationService::preflight(
        [InstallationService::working_directory() stringByAppendingPathComponent:@"fsgame.ltx"], instance, profile, nil, false);
    if (failures.count)
    {
        show_message(@"Installation needs repair", InstallationService::preflight_message(failures));
        return NO;
    }
    NSString* error = SettingsStore::store_settings(values, advanced);
    if (error.length)
    {
        // Synchronization can fail after updating the preferences cache.
        SettingsStore::store_settings(previous, advanced);
        show_message(@"Mods", error);
        return NO;
    }
    launcher.savedModValues = values;
    launcher.draftSettings[@"DARWIN_MO2_INSTANCE"] = values[@"DARWIN_MO2_INSTANCE"];
    launcher.draftSettings[@"DARWIN_MO2_PROFILE"] = values[@"DARWIN_MO2_PROFILE"];
    return YES;
}

- (BOOL)selectModsDirectory:(NSString*)folder
{
    LauncherCoordinator* launcher = self.launcher;
    if (launcher.modsInstanceLocked || ![launcher resolvePendingMods]) return NO;
    NSTextField* control = (NSTextField*)launcher.controls[@"DARWIN_MO2_INSTANCE"];
    NSString* previousInstance = control.stringValue;
    NSString* previousProfile = [launcher valueOfControl:launcher.controls[@"DARWIN_MO2_PROFILE"]];
    NSString* initialProfile = @"";
    if (folder.length)
    {
        std::string profile, error;
        if (!xr_mod::initialize_mod_library(folder.fileSystemRepresentation, profile, error))
        {
            show_message(@"Mod library", @(error.c_str()));
            return NO;
        }
        initialProfile = @(profile.c_str());
    }
    control.stringValue = folder;
    [launcher reloadModsWithProfile:initialProfile];
    if ([launcher saveModSelection]) return YES;
    control.stringValue = previousInstance;
    [launcher reloadModsWithProfile:previousProfile];
    return NO;
}

- (void)chooseModsDirectory:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    if (![launcher resolvePendingMods])
        return;
    NSOpenPanel* picker = [NSOpenPanel openPanel];
    picker.canChooseDirectories = YES;
    picker.canChooseFiles = NO;
    picker.allowsMultipleSelection = NO;
    picker.canCreateDirectories = NO;
    picker.prompt = @"Select";
    picker.message = @"Choose an existing MO2 installation or native mod library.";
    [picker beginSheetModalForWindow:launcher.panel completionHandler:^(NSModalResponse response) {
        if (response != NSModalResponseOK) return;
        [launcher selectModsDirectory:picker.URL.path];
    }];
}

- (BOOL)createModsDirectory:(NSString*)folder
{
    LauncherCoordinator* launcher = self.launcher;
    if (launcher.modsInstanceLocked || ![launcher resolvePendingMods]) return NO;
    NSString* error = InstallationService::create_mod_library_directory(folder);
    if (error.length)
    {
        show_message(@"Create New Modpack", error);
        return NO;
    }
    return [launcher selectModsDirectory:folder];
}

- (void)createModsDirectoryAction:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    if (launcher.modsInstanceLocked || ![launcher resolvePendingMods]) return;
    NSSavePanel* picker = xr_new_mod_library_panel();
    [picker beginSheetModalForWindow:launcher.panel completionHandler:^(NSModalResponse response) {
        if (response == NSModalResponseOK)
            [launcher createModsDirectory:picker.URL.path];
    }];
}

- (void)modProfileChanged:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSPopUpButton* profile = (NSPopUpButton*)launcher.controls[@"DARWIN_MO2_PROFILE"];
    NSString* previous = launcher.modSession ? @(launcher.modSession->document.requested().c_str()) : nil;
    if (!previous.length)
        previous = launcher.savedModValues[@"DARWIN_MO2_PROFILE"] ?: @"";
    if (profile.selectedTag == XRNewModProfileItemTag)
    {
        [launcher applyValue:previous toControl:profile];
        [launcher newModProfile:sender];
        return;
    }
    if (![launcher resolvePendingMods])
    {
        [launcher applyValue:previous toControl:profile];
        return;
    }
    [launcher reloadModsWithProfile:[launcher valueOfControl:profile]];
    if (![launcher saveModSelection]) [launcher reloadModsWithProfile:previous];
}

- (NSView*)installationSection
{
    LauncherCoordinator* launcher = self.launcher;
    NSStackView* body = [launcher verticalStack];
    body.spacing = 12;
    NSStackView* game = [launcher verticalStack];
    [game addArrangedSubview:[NSTextField labelWithString:@"Base game"]];
    launcher.gameDirectoryPath = [NSTextField labelWithString:InstallationService::working_directory().stringByAbbreviatingWithTildeInPath];
    launcher.gameDirectoryPath.selectable = YES;
    launcher.gameDirectoryPath.lineBreakMode = NSLineBreakByTruncatingMiddle;
    launcher.gameDirectoryPath.toolTip = InstallationService::working_directory();
    [launcher.gameDirectoryPath setAccessibilityLabel:@"Base game directory"];
    launcher.chooseGameButton = [NSButton buttonWithTitle:@"Change…" target:launcher action:@selector(chooseGameDirectory:)];
    launcher.chooseGameButton.accessibilityLabel = @"Change base game";
    [launcher updateInstallationPaths];
    [launcher addFullWidth:[launcher formRowWithLabel:launcher.gameDirectoryPath control:launcher.chooseGameButton] toStack:game];
    [launcher addFullWidth:[launcher caption:@"Choose the Anomaly folder containing fsgame.ltx and gamedata. Changing the base game saves your launcher settings and restarts the launcher."] toStack:game];
    [launcher addFullWidth:game toStack:body];
    [launcher addFullWidth:[launcher cardSeparator] toStack:body];
    NSStackView* mods = [launcher verticalStack];
    mods.detachesHiddenViews = YES;
    game.spacing = mods.spacing = 8;
    [mods addArrangedSubview:[NSTextField labelWithString:@"Mod library"]];
    NSStackView* modLibraryButtons = [NSStackView stackViewWithViews:@[launcher.chooseModsButton, launcher.createModsButton]];
    modLibraryButtons.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    modLibraryButtons.alignment = NSLayoutAttributeCenterY;
    modLibraryButtons.spacing = 8;
    [launcher addFullWidth:[launcher formRowWithLabel:launcher.modsDirectoryPath control:modLibraryButtons] toStack:mods];
    if (launcher.settingLockLabels)
    {
        NSTextField* lock = [launcher caption:@""];
        lock.hidden = YES;
        launcher.settingLockLabels[@"DARWIN_MO2_INSTANCE"] = lock;
        [launcher addFullWidth:lock toStack:mods];
    }
    [launcher addFullWidth:[launcher caption:@"Optional. Choose an existing MO2 folder or native library, or create a new modpack. Changes save immediately and apply on the next game start."] toStack:mods];
    [launcher addFullWidth:mods toStack:body];
    return body;
}

- (void)toggleShowDebugPage:(NSControl*)sender
{
    LauncherCoordinator* launcher = self.launcher;
    BOOL show = sender.integerValue != 0;
    if (!show && launcher.debugDirty)
    {
        sender.integerValue = 1;
        show_message(@"Debug page", @"Apply or discard your pending overrides before hiding the Debug page.");
        return;
    }
    launcher.showDebugPage = show;
    SettingsStore::set_preference(@"ShowDebugPage", @(show));
    CFPreferencesAppSynchronize(kDomain);
    [launcher rebuildSidebarAndPages];
}

- (NSView*)developerSection
{
    LauncherCoordinator* launcher = self.launcher;
    NSStackView* body = [launcher verticalStack];
    body.spacing = 8;
    NSSwitch* debugSwitch = [launcher compactSwitch];
    debugSwitch.target = self;
    debugSwitch.action = @selector(toggleShowDebugPage:);
    debugSwitch.accessibilityLabel = @"Show Debug page";
    debugSwitch.accessibilityIdentifier = @"showDebugPage";
    debugSwitch.state = launcher.showDebugPage ? NSControlStateValueOn : NSControlStateValueOff;
    [launcher addFullWidth:[launcher formRowWithLabel:[NSTextField wrappingLabelWithString:@"Show Debug page"] control:debugSwitch] toStack:body];
    [launcher addFullWidth:[launcher caption:@"Shows the Debug page in the sidebar with runtime diagnostics, tools and environment overrides."] toStack:body];
    return body;
}

// Settings: balanced two-column grouped cards for landscape monitors (Installation & Developer on left, Display & Input on right).
- (NSView*)settingsPage
{
    LauncherCoordinator* launcher = self.launcher;
    NSStackView* left = [launcher verticalStack], *right = [launcher verticalStack];
    left.spacing = right.spacing = 20;
    [launcher addFullWidth:[launcher settingsSectionWithTitle:@"Installation" content:[self installationSection]] toStack:left];
    [launcher addFullWidth:[launcher settingsSectionWithTitle:@"Developer" content:[self developerSection]] toStack:left];
    [launcher addFullWidth:[launcher settingsSectionWithTitle:@"Display" content:[launcher displaySection]] toStack:right];
    [launcher addFullWidth:[launcher settingsSectionWithTitle:@"Input" content:[launcher inputSection]] toStack:right];
    return [launcher pageWithTitle:@"Settings" body:[XRSettingsColumns columnsWithLeft:left right:right] maximumWidth:920];
}


@end
