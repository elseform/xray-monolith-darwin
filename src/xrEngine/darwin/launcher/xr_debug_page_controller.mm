#include "xr_launcher_internal.h"
#include "../xr_shader_compiler.h"
#include "xr_launcher_services.h"

@implementation DebugPageController
- (NSArray<NSString*>*)debugKeys
{
    return @[@"DXMT_TEXTURE_UPLOAD", @"DXMT_UNCOMPRESSED_TO_PRIVATE",
             @"DARWIN_DEBUG",
             @"DARWIN_COMPILE_SHADERS"];
}

- (NSDictionary*)debugValues
{
    LauncherCoordinator* launcher = self.launcher;
    NSMutableDictionary* values = [NSMutableDictionary new];
    for (NSString* key in [launcher debugKeys]) values[key] = launcher.draftSettings[key] ?: @"";
    values[@"overrides"] = [launcher.advanced.string copy] ?: @"";
    return values;
}

- (void)debugChanged:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    [launcher refreshEffectiveSettings];
    launcher.debugDirty = launcher.debugBaseline && ![[launcher debugValues] isEqual:launcher.debugBaseline];
    launcher.applyDebugButton.enabled = launcher.debugDirty;
    launcher.discardDebugButton.enabled = launcher.debugDirty;
    launcher.mainMenuButton.enabled = !launcher.debugDirty;
    launcher.testMapButton.enabled = !launcher.debugDirty;
    [launcher updatePrimaryLaunchAction];
    [launcher.sidebar reloadData];
    if (launcher.debugDirty)
    {
        NSUInteger row = [launcher.categories indexOfObjectPassingTest:^BOOL(NSDictionary* category, NSUInteger, BOOL*) {
            return [category[@"title"] isEqualToString:@"Debug"];
        }];
        if (row != NSNotFound) {
            [launcher.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
            NSInteger page = [launcher pageIndexForSidebarRow:row];
            if (page >= 0) [launcher.pages selectTabViewItemAtIndex:page];
        }
    }
    for (NSString* key in [launcher debugKeys])
        if (sender && sender == launcher.controls[key])
        {
            [launcher applyDebug:sender];
            break;
        }
}

- (void)controlTextDidChange:(NSNotification*)notification
{
    LauncherCoordinator* launcher = self.launcher;
    if (notification.object == launcher.modFilter) { [launcher filterMods:launcher.modFilter]; return; }
}

- (void)textDidChange:(NSNotification*)notification {
    LauncherCoordinator* launcher = self.launcher; [launcher debugChanged:nil]; }

- (void)discardDebug:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    for (NSString* key in [launcher debugKeys]) [launcher applyValue:launcher.debugBaseline[key] toControl:launcher.controls[key]];
    launcher.advanced.string = launcher.debugBaseline[@"overrides"] ?: @"";
    [launcher debugChanged:nil];
}

- (BOOL)saveDebugAndRestart
{
    LauncherCoordinator* launcher = self.launcher;
    if (!launcher.debugDirty || ![launcher persist]) return NO;
    SettingsStore::set_preference(@"LauncherDebugAfterRestart", @YES);
    CFPreferencesAppSynchronize(kDomain);
    relaunch_application();
    return YES;
}

- (void)applyDebug:(id)sender
{
    [self saveDebugAndRestart];
}

- (void)resetDebug:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    [launcher refreshEffectiveSettings];
    NSDictionary* previous = [launcher.draftSettings copy];
    NSString* previousAdvanced = [launcher.advanced.string copy];
    for (NSString* key in [launcher debugKeys])
    {
        if (![launcher.effectiveSettings[key][@"editable"] boolValue]) continue;
        [launcher.draftSettings removeObjectForKey:key];
        NSString* defaultValue = @"";
        for (NSDictionary* definition in RuntimeConfiguration::known_settings())
            if ([definition[@"key"] isEqual:key]) defaultValue = definition[@"default"] ?: @"";
        [launcher applyValue:defaultValue toControl:launcher.controls[key]];
    }
    NSMutableSet* protectedKeys = [NSMutableSet setWithObject:@"DXMT_SHADER_CACHE_PATH"];
    for (NSDictionary* definition in RuntimeConfiguration::known_settings())
        if (![[launcher debugKeys] containsObject:definition[@"key"]] ||
            ![launcher.effectiveSettings[definition[@"key"]][@"editable"] boolValue])
            [protectedKeys addObject:definition[@"key"]];
    NSMutableArray* retained = [NSMutableArray new];
    for (NSString* line in [previousAdvanced componentsSeparatedByString:@"\n"])
    {
        NSString* trimmed = [line stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        NSString* assignment = trimmed;
        if ([assignment hasPrefix:@"export"] && assignment.length > 6 &&
            [NSCharacterSet.whitespaceCharacterSet characterIsMember:[assignment characterAtIndex:6]])
            assignment = [[assignment substringFromIndex:6] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        NSRange equal = [assignment rangeOfString:@"="];
        NSString* key = equal.location == NSNotFound ? @"" : [[assignment substringToIndex:equal.location] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        if ([trimmed hasPrefix:@"#"] || !trimmed.length || [protectedKeys containsObject:key])
            [retained addObject:line];
    }
    launcher.advanced.string = [retained componentsJoinedByString:@"\n"];
    launcher.effectiveSettings = nil;
    [launcher debugChanged:nil];
    if (launcher.debugDirty && ![self saveDebugAndRestart])
    {
        launcher.draftSettings = [previous mutableCopy];
        launcher.advanced.string = previousAdvanced;
        launcher.effectiveSettings = nil;
        [launcher debugChanged:nil];
    }
}

- (void)showEffectiveSettings:(id)sender
{
    show_message(@"Effective settings", RuntimeConfiguration::effective_report());
}

- (void)exportResolvedShaders:(NSButton*)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSString* originalTitle = sender.title;
    sender.enabled = NO;

    NSString* gameRoot = InstallationService::working_directory();
    NSString* destination = InstallationService::runner_appdata_path(@"resolved_shaders");
    NSString* mo2Instance = launcher.effectiveSettings[@"DARWIN_MO2_INSTANCE"][@"value"] ?: @"";
    NSString* mo2Profile = launcher.effectiveSettings[@"DARWIN_MO2_PROFILE"][@"value"] ?: @"";

    auto session = launcher.modSession;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            if (session)
                session->finish_conflict_scan();
            auto result = xr_shader_compiler::export_resolved_shaders(
                gameRoot.fileSystemRepresentation,
                destination.fileSystemRepresentation,
                mo2Instance.UTF8String,
                mo2Profile.UTF8String,
                [sender](size_t completed, size_t total, const std::string& current) {
                    dispatch_async(dispatch_get_main_queue(), ^{
                        if (sender) {
                            sender.title = [NSString stringWithFormat:@"Exporting (%zu/%zu)…", completed, total];
                        }
                    });
                }
            );

            dispatch_async(dispatch_get_main_queue(), ^{
                sender.enabled = YES;
                sender.title = originalTitle;

                if (result.error.empty()) {
                    NSAlert* alert = [NSAlert new];
                    alert.messageText = @"Resolved Shaders Exported";
                    alert.informativeText = [NSString stringWithFormat:
                        @"Exported %zu shaders in %.2f seconds.\n\n• Base game: %zu\n• Darwin engine: %zu\n• Active mods: %zu\n\nDestination:\n%@",
                        result.total_files, result.elapsed_seconds,
                        result.base_count, result.engine_count, result.mod_count,
                        destination];
                    [alert addButtonWithTitle:@"Show in Finder"];
                    [alert addButtonWithTitle:@"OK"];

                    auto handler = ^(NSModalResponse response) {
                        if (response == NSAlertFirstButtonReturn) {
                            [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:destination]];
                        }
                    };

                    if (launcher.panel) {
                        [alert beginSheetModalForWindow:launcher.panel completionHandler:handler];
                    } else {
                        NSModalResponse resp = [alert runModal];
                        handler(resp);
                    }
                } else {
                    NSAlert* alert = [NSAlert new];
                    alert.alertStyle = NSAlertStyleCritical;
                    alert.messageText = @"Shader Export Failed";
                    alert.informativeText = @(result.error.c_str());
                    [alert addButtonWithTitle:@"OK"];
                    if (launcher.panel) {
                        [alert beginSheetModalForWindow:launcher.panel completionHandler:nil];
                    } else {
                        [alert runModal];
                    }
                }
            });
        }
    });
}

- (NSView*)debugPage
{
    LauncherCoordinator* launcher = self.launcher;
    NSStackView* left = [launcher verticalStack];
    NSStackView* right = [launcher verticalStack];
    left.spacing = right.spacing = 20;

    NSArray* sections = @[
        @[@"Runtime Options", @[@"DXMT_TEXTURE_UPLOAD", @"DXMT_UNCOMPRESSED_TO_PRIVATE"],
            @"Changing these options restarts the launcher."],
        @[@"Diagnostics", @[@"DARWIN_DEBUG"],
            @"Adds log detail and diagnostic checks. Changing it restarts the launcher."],
        @[@"Startup", @[@"DARWIN_COMPILE_SHADERS"],
            @"The next game start prepares missing shaders and reuses cached ones. Changing this option restarts the launcher."],
    ];
    for (NSArray* section in sections)
    {
        NSStackView* group = [launcher verticalStack];
        group.spacing = 8;
        [launcher addFullWidth:[launcher settingsRows:section[1] trailingControls:YES] toStack:group];
        [launcher addFullWidth:[launcher caption:section[2]] toStack:group];
        [launcher addFullWidth:[launcher settingsSectionWithTitle:section[0] content:group] toStack:left];
    }

    NSStackView* editor = [launcher verticalStack];
    editor.spacing = 8;
    NSScrollView* scroll = [NSTextView scrollableTextView];
    scroll.borderType = NSBezelBorder;
    launcher.advanced = scroll.documentView;
    launcher.advanced.accessibilityLabel = @"Environment overrides";
    launcher.advanced.accessibilityIdentifier = @"environmentOverrides";
    launcher.advanced.delegate = launcher;
    launcher.advanced.font = [NSFont monospacedSystemFontOfSize:13 weight:NSFontWeightRegular];
    launcher.advanced.automaticQuoteSubstitutionEnabled = NO;
    launcher.advanced.automaticDashSubstitutionEnabled = NO;
    [scroll.heightAnchor constraintEqualToConstant:100].active = YES;
    [launcher addFullWidth:scroll toStack:editor];
    launcher.applyDebugButton = [NSButton buttonWithTitle:@"Apply and Restart" target:launcher action:@selector(applyDebug:)];
    launcher.applyDebugButton.accessibilityIdentifier = @"applyOverrides";
    launcher.discardDebugButton = [NSButton buttonWithTitle:@"Discard" target:launcher action:@selector(discardDebug:)];
    launcher.discardDebugButton.accessibilityIdentifier = @"discardOverrides";
    NSStackView* editing = [NSStackView stackViewWithViews:@[launcher.discardDebugButton, launcher.applyDebugButton]];
    editing.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    editing.spacing = 8;
    [launcher addFullWidth:[launcher formRowWithLabel:[launcher caption:@"One KEY=VALUE entry per line."] control:editing] toStack:editor];
    [launcher addFullWidth:[launcher settingsSectionWithTitle:@"Environment Overrides" content:editor] toStack:right];

    NSStackView* tools = [launcher verticalStack];
    tools.spacing = 10;
    NSButton* effectiveButton = [NSButton buttonWithTitle:@"Effective Settings" target:self action:@selector(showEffectiveSettings:)];
    NSButton* exportButton = [NSButton buttonWithTitle:@"Export Shaders" target:self action:@selector(exportResolvedShaders:)];
    NSButton* resetButton = [NSButton buttonWithTitle:@"Reset Debug" target:launcher action:@selector(resetDebug:)];
    [launcher addFullWidth:[launcher formRowWithLabel:[NSTextField wrappingLabelWithString:@"Inspect resolved launcher values"] control:effectiveButton] toStack:tools];
    [launcher addFullWidth:[launcher cardSeparator] toStack:tools];
    [launcher addFullWidth:[launcher formRowWithLabel:[NSTextField wrappingLabelWithString:@"Export active shader tree to appdata/resolved_shaders"] control:exportButton] toStack:tools];
    [launcher addFullWidth:[launcher cardSeparator] toStack:tools];
    [launcher addFullWidth:[launcher formRowWithLabel:[NSTextField wrappingLabelWithString:@"Restore default debug options"] control:resetButton] toStack:tools];
    [launcher addFullWidth:[launcher settingsSectionWithTitle:@"Tools" content:tools] toStack:right];

    for (NSString* key in [launcher debugKeys])
    {
        NSControl* control = launcher.controls[key];
        if ([control isKindOfClass:NSTextField.class]) ((NSTextField*)control).delegate = launcher;
        else { control.target = launcher; control.action = @selector(debugChanged:); }
    }
    return [launcher pageWithTitle:@"Debug" body:[XRSettingsColumns columnsWithLeft:left right:right] maximumWidth:920];
}

@end
