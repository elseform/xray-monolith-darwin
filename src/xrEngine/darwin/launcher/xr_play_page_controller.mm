#include "xr_launcher_internal.h"
#include "../xr_shader_cache.h"
#include "xr_support_report.h"

@interface PlayPageController () <NSTextFieldDelegate>
@property(strong) NSMutableArray<NSDictionary*>* saveCatalog;
@property NSUInteger saveCatalogGeneration;
@property(strong) NSPopUpButton* characterPicker;
@property(strong) NSTextField* emptySaveMessage;
@end

@implementation PlayPageController

- (void)toggleAdvancedSettings:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    [self setAdvancedVisible:!launcher.advancedShown];
}

- (void)playSplitResized:(NSNotification*)notification
{
    LauncherCoordinator* launcher = self.launcher;
    // An explicit show or hide is the request. A split-view drag uses the frame,
    // which is still empty before the window has a size.
    BOOL visible = notification ? (!launcher.advancedPane.hidden && NSWidth(launcher.advancedPane.frame) > 1)
                                : !launcher.advancedPane.hidden;
    launcher.advancedShown = visible;
    [launcher updateInspectorToggleButton:launcher.advancedDisclosure active:visible
        activeTooltip:@"Hide launch options" inactiveTooltip:@"Show launch options"];
}

- (void)setAdvancedVisible:(BOOL)visible
{
    LauncherCoordinator* launcher = self.launcher;
    launcher.advancedPane.hidden = !visible;
    if (visible)
    {
        // Like Mods → Details: a fixed-width side panel; the save list keeps the rest.
        [launcher.playSplit layoutSubtreeIfNeeded];
        CGFloat total = NSWidth(launcher.playSplit.bounds);
        CGFloat width = MAX(280.0, MIN(XRLauncherInspectorWidth, total - launcher.playSplit.dividerThickness - 320.0));
        launcher.advancedWidth.constant = width;
        if (total > 0)
            [launcher.playSplit setPosition:total - width - launcher.playSplit.dividerThickness ofDividerAtIndex:0];
    }
    [launcher.panel.contentView layoutSubtreeIfNeeded];
    if (visible)
    {
        NSScrollView* scroll = launcher.advancedPane.subviews.firstObject;
        CGFloat top = scroll.documentView.flipped ? 0 : MAX(0.0,
            NSHeight(scroll.documentView.bounds) - NSHeight(scroll.contentView.bounds));
        [scroll.contentView scrollToPoint:NSMakePoint(0, top)];
        [scroll reflectScrolledClipView:scroll.contentView];
    }
    [self playSplitResized:nil];
}

- (void)metalSwitchChanged:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    if (launcher.debugDirty)
    {
        show_message(@"Overrides", @"Apply or discard pending environmental overrides first.");
        [launcher refreshEffectiveSettings];
        return;
    }
    for (NSString* key in @[@"MTL_HUD_ENABLED", @"MTL_CAPTURE_ENABLED"])
    {
        if (sender == launcher.controls[key])
        {
            NSString* value = [launcher valueOfControl:launcher.controls[key]];
            if ([value isEqual:launcher.effectiveSettings[key][@"value"]]) return;
            launcher.draftSettings[key] = value;
            break;
        }
    }
    [launcher refreshEffectiveSettings];
    if (![launcher persist]) return;
    SettingsStore::set_preference(@"LauncherPlayAdvancedAfterRestart", @YES);
    CFPreferencesAppSynchronize(kDomain);
    relaunch_application();
}

- (void)showLogs:(id)sender
{
    NSString* logs = InstallationService::runner_appdata_path(@"logs");
    if (![NSWorkspace.sharedWorkspace openURL:[NSURL fileURLWithPath:logs]])
        show_message(@"Logs", @"No game log folder is available yet. Start the game first.");
}

- (void)collectReport:(id)sender
{
    NSButton* button = [sender isKindOfClass:NSButton.class] ? sender : nil;
    button.enabled = NO;
    NSString* sessions = InstallationService::runner_appdata_path(@"logs/support-sessions");
    NSString* diagnostics = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Logs/DiagnosticReports"];
    NSString* output = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Logs/AnomalyDXMT/Reports"];
    NSDictionary* current = xr_support::capture_evidence();
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{ @autoreleasepool {
        NSString* error = nil;
        NSString* archive = xr_support::collect(sessions, diagnostics, output, &error, current);
        dispatch_async(dispatch_get_main_queue(), ^{
            button.enabled = YES;
            if (archive) [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[[NSURL fileURLWithPath:archive]]];
            else show_message(@"Could not collect report", error ?: @"The report could not be created.");
        });
    }});
}

- (void)clearCaches:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    if (!InstallationService::running_as_bundle()) { show_message(@"Caches", @"Use the packaged app to clear caches and restart the launcher."); return; }
    if (launcher.debugDirty) { show_message(@"Caches", @"Apply or discard pending environmental overrides first."); return; }
    if (![launcher resolvePendingMods]) return;
    NSString* override = [launcher modOverrideForKey:@"DXMT_SHADER_CACHE_PATH"];
    if (!override) override = RuntimeConfiguration::env_text_value(SettingsStore::saved_advanced(), @"DXMT_SHADER_CACHE_PATH");
    NSString* error = nil;
    NSArray* targets = xr_shader_cache_locations(override, &error);
    if (!targets) { show_message(@"Caches", error); return; }
    NSAlert* confirm = [NSAlert new];
    confirm.messageText = @"Clear native caches and restart launcher?";
    confirm.informativeText = [NSString stringWithFormat:@"The next game start will recompile shaders and regenerate texture mips. Launcher mod conflict and save listing caches are also cleared. Game saves and settings are retained.\n\n%@", [[targets valueForKey:@"path"] componentsJoinedByString:@"\n"]];
    [confirm addButtonWithTitle:@"Clear and restart"]; [confirm addButtonWithTitle:@"Cancel"];
    if ([confirm runModal] != NSAlertFirstButtonReturn || ![launcher persist]) return;
    if (!xr_shader_cache_restart(targets, &error)) { show_message(@"Caches", error); return; }
    [NSApp terminate:nil];
}

- (void)commitStartupFlags:(id)sender
{
    [self.launcher refreshEffectiveSettings];
}

- (BOOL)control:(NSControl*)control textView:(NSTextView*)editor doCommandBySelector:(SEL)command
{
    if (command != @selector(insertNewline:)) return NO;
    [control.window makeFirstResponder:control.nextKeyView];
    [self commitStartupFlags:control];
    return YES;
}

- (void)updateCharacterPicker
{
    id selected = self.characterPicker.selectedItem.representedObject;
    NSMutableSet<NSString*>* names = [NSMutableSet new];
    BOOL hasUnknown = NO;
    for (NSDictionary* save in self.saveCatalog)
    {
        if ([save[@"metaPending"] boolValue]) continue;
        NSString* name = save[@"character"];
        if (name.length) [names addObject:name];
        else hasUnknown = YES;
    }

    const BOOL multiple = names.count >= 2;
    self.characterPicker.hidden = !multiple;
    self.characterPicker.enabled = multiple;
    if (!multiple)
    {
        if (self.characterPicker.numberOfItems != 1 || self.characterPicker.itemArray.firstObject.representedObject != NSNull.null)
        {
            [self.characterPicker removeAllItems];
            [self.characterPicker addItemWithTitle:@"All characters"];
            self.characterPicker.lastItem.representedObject = NSNull.null;
        }
        [self.characterPicker selectItemAtIndex:0];
        return;
    }
    NSMutableArray* choices = [NSMutableArray arrayWithObject:NSNull.null];
    [choices addObjectsFromArray:[names.allObjects sortedArrayUsingComparator:^NSComparisonResult(NSString* a, NSString* b) {
        NSComparisonResult order = [a localizedCaseInsensitiveCompare:b];
        return order == NSOrderedSame ? [a compare:b options:NSLiteralSearch] : order;
    }]];
    if (hasUnknown) [choices addObject:@""];
    if ([choices isEqualToArray:[self.characterPicker.itemArray valueForKey:@"representedObject"]]) return;
    [self.characterPicker removeAllItems];
    for (id choice in choices)
    {
        NSString* title = choice == NSNull.null ? @"All characters" :
            ([choice length] ? choice : @"Unknown character");
        NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:title action:nil keyEquivalent:@""];
        item.representedObject = choice;
        [self.characterPicker.menu addItem:item];
    }
    NSUInteger index = [choices indexOfObject:selected ?: NSNull.null];
    [self.characterPicker selectItemAtIndex:index == NSNotFound ? 0 : (NSInteger)index];
}

- (void)updateVisibleSavesForPath:(NSString*)changedPath
{
    LauncherCoordinator* launcher = self.launcher;
    NSTableView* table = launcher.savesTable;
    NSArray* previous = launcher.visibleSaves;
    NSInteger row = table.selectedRow;
    NSString* selectedPath = row >= 0 && row < (NSInteger)previous.count ? previous[row][@"path"] : nil;
    id choice = !self.characterPicker.enabled ? NSNull.null : self.characterPicker.selectedItem.representedObject;
    NSMutableArray* visible = [NSMutableArray new];
    for (NSDictionary* save in self.saveCatalog)
        if (choice == NSNull.null || (![save[@"metaPending"] boolValue] && [save[@"character"] isEqual:choice]))
            [visible addObject:save];

    launcher.visibleSaves = visible;
    self.emptySaveMessage.hidden = visible.count != 0;
    NSArray* paths = [visible valueForKey:@"path"];
    if (![paths isEqualToArray:[previous valueForKey:@"path"]])
    {
        [table reloadData];
        NSUInteger selected = selectedPath ? [paths indexOfObject:selectedPath] : NSNotFound;
        if (selected == NSNotFound) [table deselectAll:nil];
        else [table selectRowIndexes:[NSIndexSet indexSetWithIndex:selected] byExtendingSelection:NO];
    }
    else if (changedPath)
    {
        NSUInteger changed = [paths indexOfObject:changedPath];
        if (changed != NSNotFound)
            [table reloadDataForRowIndexes:[NSIndexSet indexSetWithIndex:changed]
                columnIndexes:[NSIndexSet indexSetWithIndexesInRange:NSMakeRange(0, table.numberOfColumns)]];
    }
    [launcher updatePrimaryLaunchAction];
}

- (void)characterFilterChanged:(id)sender
{
    [self updateVisibleSavesForPath:nil];
}

- (void)resolveSaveMetadata
{
    NSArray* snapshot = [self.saveCatalog copy];
    NSUInteger generation = self.saveCatalogGeneration;
    __weak PlayPageController* target = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        for (NSUInteger row = 0; row < snapshot.count; ++row) @autoreleasepool {
            NSDictionary* save = snapshot[row];
            if (![save[@"metaPending"] boolValue]) continue;
            NSString* path = save[@"path"];
            NSDictionary* metadata = SaveCatalog::save_metadata(path);
            if (!SaveCatalog::remember_save(path, save[@"bytes"], save[@"mtime"], metadata, save[@"issue"])) continue;
            dispatch_async(dispatch_get_main_queue(), ^{
                PlayPageController* controller = target;
                if (!controller || controller.saveCatalogGeneration != generation || row >= controller.saveCatalog.count) return;
                NSDictionary* current = controller.saveCatalog[row];
                if (![current[@"path"] isEqual:path] || ![current[@"bytes"] isEqual:save[@"bytes"]] ||
                    ![current[@"mtime"] isEqual:save[@"mtime"]]) return;
                NSMutableDictionary* resolved = [current mutableCopy];
                [resolved addEntriesFromDictionary:metadata];
                resolved[@"metaPending"] = @NO;
                controller.saveCatalog[row] = resolved;
                [controller updateCharacterPicker];
                [controller updateVisibleSavesForPath:path];
            });
        }
    });
}

- (NSView*)playPage
{
    LauncherCoordinator* launcher = self.launcher;
    self.saveCatalog = [SaveCatalog::list_saves() mutableCopy];
    ++self.saveCatalogGeneration;
    launcher.visibleSaves = [self.saveCatalog copy];
    NSTableView* table = [NSTableView new];
    NSTableColumn* nameColumn = [[NSTableColumn alloc] initWithIdentifier:@"name"];
    nameColumn.title = @"Saved game";
    nameColumn.width = 260;
    nameColumn.minWidth = 200;
    nameColumn.resizingMask = NSTableColumnAutoresizingMask | NSTableColumnUserResizingMask;
    NSTableColumn* characterColumn = [[NSTableColumn alloc] initWithIdentifier:@"character"];
    characterColumn.title = @"Character";
    characterColumn.width = 160;
    characterColumn.minWidth = 110;
    characterColumn.resizingMask = NSTableColumnUserResizingMask;
    NSTableColumn* locationColumn = [[NSTableColumn alloc] initWithIdentifier:@"location"];
    locationColumn.title = @"Location";
    locationColumn.width = 170;
    locationColumn.minWidth = 120;
    locationColumn.resizingMask = NSTableColumnUserResizingMask;
    NSTableColumn* dateColumn = [[NSTableColumn alloc] initWithIdentifier:@"date"];
    dateColumn.title = @"Modified";
    dateColumn.width = 155;
    dateColumn.minWidth = 140;
    dateColumn.resizingMask = NSTableColumnUserResizingMask;
    [table addTableColumn:nameColumn];
    [table addTableColumn:characterColumn];
    [table addTableColumn:locationColumn];
    [table addTableColumn:dateColumn];
    table.columnAutoresizingStyle = NSTableViewFirstColumnOnlyAutoresizingStyle;
    table.style = NSTableViewStyleInset;
    table.rowHeight = 60;
    table.usesAlternatingRowBackgroundColors = NO;
    table.dataSource = launcher;
    table.delegate = launcher;
    table.allowsEmptySelection = YES;
    table.allowsMultipleSelection = NO;
    table.target = launcher;
    table.doubleAction = @selector(loadSave:);
    launcher.savesTable = table;
    NSScrollView* scroll = [launcher tableScrollViewForTable:table];

    NSView* savesListContainer = [NSView new];
    savesListContainer.translatesAutoresizingMaskIntoConstraints = NO;
    scroll.translatesAutoresizingMaskIntoConstraints = NO;
    [savesListContainer addSubview:scroll];
    [NSLayoutConstraint activateConstraints:@[
        [scroll.leadingAnchor constraintEqualToAnchor:savesListContainer.leadingAnchor],
        [scroll.trailingAnchor constraintEqualToAnchor:savesListContainer.trailingAnchor],
        [scroll.topAnchor constraintEqualToAnchor:savesListContainer.topAnchor],
        [scroll.bottomAnchor constraintEqualToAnchor:savesListContainer.bottomAnchor],
    ]];

    self.emptySaveMessage = [launcher caption:@"No saved games found for this installation."];
    self.emptySaveMessage.alignment = NSTextAlignmentCenter;
    self.emptySaveMessage.accessibilityIdentifier = @"emptySaveMessage";
    self.emptySaveMessage.hidden = launcher.visibleSaves.count != 0;
    self.emptySaveMessage.translatesAutoresizingMaskIntoConstraints = NO;
    [savesListContainer addSubview:self.emptySaveMessage];
    [NSLayoutConstraint activateConstraints:@[
        [self.emptySaveMessage.centerXAnchor constraintEqualToAnchor:savesListContainer.centerXAnchor],
        [self.emptySaveMessage.centerYAnchor constraintEqualToAnchor:savesListContainer.centerYAnchor],
        [self.emptySaveMessage.leadingAnchor constraintGreaterThanOrEqualToAnchor:savesListContainer.leadingAnchor constant:16],
        [self.emptySaveMessage.trailingAnchor constraintLessThanOrEqualToAnchor:savesListContainer.trailingAnchor constant:-16],
    ]];

    NSStackView* advancedContent = [launcher verticalStack];
    advancedContent.spacing = 10;
    advancedContent.edgeInsets = NSEdgeInsetsMake(0, XRLauncherInspectorInset, 12, 0);
    auto addGroup = [&](NSView* group) {
        [advancedContent addArrangedSubview:group];
        [group.widthAnchor constraintEqualToAnchor:advancedContent.widthAnchor
            constant:-XRLauncherInspectorInset].active = YES;
    };

    addGroup([launcher sectionHeader:[launcher sectionTitle:@"Startup"]]);
    addGroup([launcher settingsRows:@[@"DARWIN_SMAP_SIZE"] trailingControls:YES]);

    NSTextField* flags = [NSTextField textFieldWithString:@""];
    flags.placeholderString = @"";
    flags.accessibilityLabel = @"Startup flags";
    flags.accessibilityIdentifier = @"DARWIN_FLAGS";
    flags.target = self;
    flags.action = @selector(commitStartupFlags:);
    flags.cell.sendsActionOnEndEditing = YES;
    flags.cell.usesSingleLineMode = YES;
    flags.delegate = self;
    launcher.controls[@"DARWIN_FLAGS"] = flags;

    NSStackView* flagsGroup = [launcher verticalStack];
    flagsGroup.spacing = 6;
    flagsGroup.detachesHiddenViews = YES;
    [flagsGroup addArrangedSubview:[NSTextField labelWithString:@"Startup flags"]];
    [launcher addFullWidth:flags toStack:flagsGroup];
    if (launcher.settingLockLabels)
    {
        NSTextField* lock = [launcher caption:@""];
        lock.hidden = YES;
        launcher.settingLockLabels[@"DARWIN_FLAGS"] = lock;
        [launcher addFullWidth:lock toStack:flagsGroup];
    }
    addGroup(flagsGroup);

    launcher.testMapButton = [NSButton buttonWithTitle:@"Start Test Map" target:launcher action:@selector(startTestMap:)];
    launcher.testMapButton.accessibilityLabel = @"Start Test Map";
    addGroup([launcher formRowWithLabel:[NSTextField labelWithString:@"Test map"] control:launcher.testMapButton]);

    addGroup([launcher sectionHeader:[launcher sectionTitle:@"Diagnostics"]]);
    NSStackView* diagStack = [launcher verticalStack];
    diagStack.spacing = 8;
    [launcher addFullWidth:[launcher settingsRows:@[@"MTL_HUD_ENABLED", @"MTL_CAPTURE_ENABLED"]
        trailingControls:YES] toStack:diagStack];
    for (NSString* key in @[@"MTL_HUD_ENABLED", @"MTL_CAPTURE_ENABLED"])
    {
        NSControl* c = launcher.controls[key];
        if (c)
        {
            c.target = launcher;
            c.action = @selector(metalSwitchChanged:);
        }
    }
    [launcher addFullWidth:[launcher caption:@"Changing either option restarts the launcher."] toStack:diagStack];
    NSButton* logs = [NSButton buttonWithTitle:@"Open Logs Folder" target:launcher action:@selector(showLogs:)];
    NSButton* report = [NSButton buttonWithTitle:@"Collect Report" target:launcher action:@selector(collectReport:)];
    NSStackView* support = [NSStackView stackViewWithViews:@[logs, report]];
    support.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    support.distribution = NSStackViewDistributionFill;
    support.spacing = 8;
    [diagStack addArrangedSubview:support];
    addGroup(diagStack);
    addGroup([launcher sectionHeader:[launcher sectionTitle:@"Maintenance"]] );
    NSStackView* maintenance = [launcher verticalStack];
    NSButton* clear = [NSButton buttonWithTitle:@"Clear Caches…" target:launcher action:@selector(clearCaches:)];
    clear.accessibilityIdentifier = @"clearCaches";
    [maintenance addArrangedSubview:clear];
    addGroup(maintenance);

    NSScrollView* advancedScroll = [launcher scrollableForm:advancedContent maximumWidth:720];

    NSView* advancedPane = [NSView new];
    advancedPane.translatesAutoresizingMaskIntoConstraints = NO;
    advancedScroll.translatesAutoresizingMaskIntoConstraints = NO;
    [advancedPane addSubview:advancedScroll];
    [NSLayoutConstraint activateConstraints:@[
        [advancedScroll.leadingAnchor constraintEqualToAnchor:advancedPane.leadingAnchor],
        [advancedScroll.trailingAnchor constraintEqualToAnchor:advancedPane.trailingAnchor],
        [advancedScroll.topAnchor constraintEqualToAnchor:advancedPane.topAnchor],
        [advancedScroll.bottomAnchor constraintEqualToAnchor:advancedPane.bottomAnchor],
    ]];
    // Prefer a useful panel width without preventing the split from collapsing it.
    launcher.advancedWidth = [advancedPane.widthAnchor constraintEqualToConstant:XRLauncherInspectorWidth];
    launcher.advancedWidth.priority = NSLayoutPriorityDefaultHigh;
    launcher.advancedWidth.active = YES;
    advancedPane.hidden = YES;
    launcher.advancedPane = advancedPane;
    launcher.advancedShown = NO;

    NSSplitView* split = [NSSplitView new];
    split.vertical = YES;
    split.dividerStyle = NSSplitViewDividerStyleThin;
    [split addArrangedSubview:savesListContainer];
    [split addArrangedSubview:advancedPane];
    [split setHoldingPriority:NSLayoutPriorityDefaultLow - 1 forSubviewAtIndex:0];
    [split setHoldingPriority:NSLayoutPriorityDefaultLow + 10 forSubviewAtIndex:1];
    split.delegate = launcher;
    launcher.playSplit = split;
    [NSNotificationCenter.defaultCenter addObserver:launcher selector:@selector(playSplitResized:)
        name:NSSplitViewDidResizeSubviewsNotification object:split];

    NSStackView* topBar = [NSStackView stackViewWithViews:@[]];
    topBar.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    topBar.alignment = NSLayoutAttributeCenterY;
    topBar.spacing = 12;
    topBar.detachesHiddenViews = YES;

    self.characterPicker = [NSPopUpButton new];
    [self.characterPicker addItemWithTitle:@"All characters"];
    self.characterPicker.lastItem.representedObject = NSNull.null;
    self.characterPicker.target = self;
    self.characterPicker.action = @selector(characterFilterChanged:);
    self.characterPicker.accessibilityLabel = @"Filter saves by character";
    [self.characterPicker.widthAnchor constraintLessThanOrEqualToConstant:240].active = YES;
    [topBar addArrangedSubview:self.characterPicker];
    [self updateCharacterPicker];

    NSView* spacer = [NSView new];
    [spacer setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    [topBar addArrangedSubview:spacer];

    // Identical toggle style to Mods -> Details.
    NSButton* advancedToggle = [launcher inspectorToggleButtonWithTitle:@"Launch Options"
        target:launcher action:@selector(toggleAdvancedSettings:)];
    advancedToggle.accessibilityIdentifier = @"launchSettings";
    launcher.advancedDisclosure = advancedToggle;
    [launcher updateInspectorToggleButton:advancedToggle active:NO
        activeTooltip:@"Hide launch options" inactiveTooltip:@"Show launch options"];
    [topBar addArrangedSubview:advancedToggle];

    launcher.loadSaveButton = [NSButton buttonWithTitle:@"Load Save" target:launcher action:@selector(loadSave:)];
    launcher.loadSaveButton.enabled = NO;
    launcher.loadSaveButton.accessibilityIdentifier = @"loadSave";

    NSView* page = [NSView new];
    NSStackView* stack = [launcher verticalStack];
    stack.spacing = 8;
    [launcher addFullWidth:topBar toStack:stack];
    // Size the split from the page. Its pane constraints must not size the window
    // when AppKit mounts Play again or when the window is dragged smaller.
    NSView* splitHost = [NSView new];
    split.frame = splitHost.bounds;
    split.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [splitHost addSubview:split];
    [launcher addFullWidth:splitHost toStack:stack];

    stack.translatesAutoresizingMaskIntoConstraints = NO;
    [page addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[
        [stack.leadingAnchor constraintEqualToAnchor:page.leadingAnchor constant:24],
        [stack.trailingAnchor constraintEqualToAnchor:page.trailingAnchor constant:-24],
        [stack.topAnchor constraintEqualToAnchor:page.topAnchor constant:24],
        [stack.bottomAnchor constraintEqualToAnchor:page.bottomAnchor constant:-24],
    ]];
    [self resolveSaveMetadata];
    return page;
}

- (void)play:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    if (launcher.debugDirty) return;
    if ([launcher persist])
    {
        xr_save::startup_load.reset();
        unsetenv("DARWIN_START_TEST_MAP");
        unsetenv("DARWIN_LOAD_SAVE");
        unsetenv("ANOMALY_LOAD_SAVE");
        xr_startup_trace("Main Menu selected");
        if (launcher.modSession)
            launcher.modSession->finish_conflict_scan();
        xr_stop_launcher(true);
    }
}

- (void)startTestMap:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    if (launcher.debugDirty || ![launcher persist]) return;
    xr_save::startup_load.reset();
    unsetenv("DARWIN_LOAD_SAVE"); unsetenv("ANOMALY_LOAD_SAVE");
    setenv("DARWIN_START_TEST_MAP", "1", 1);
    xr_startup_trace("Test map selected");
    if (launcher.modSession)
        launcher.modSession->finish_conflict_scan();
    xr_stop_launcher(true);
}

- (BOOL)canLoadSave
{
    LauncherCoordinator* launcher = self.launcher;
    const NSInteger row = launcher.savesTable.selectedRow;
    return !launcher.debugDirty && row >= 0 && row < (NSInteger)launcher.visibleSaves.count &&
        ![launcher.visibleSaves[row][@"issue"] length];
}

- (void)loadSave:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    const NSInteger row = sender == launcher.savesTable ? launcher.savesTable.clickedRow : launcher.savesTable.selectedRow;
    if (launcher.debugDirty || row < 0 || row >= (NSInteger)launcher.visibleSaves.count) return;
    NSDictionary* save = launcher.visibleSaves[row];
    NSString* issue = SaveCatalog::load_issue(save[@"path"], save[@"name"]);
    if (issue.length) { show_message(@"Cannot load save", issue); return; }
    if (![launcher persist]) return;
    if (!xr_save::queue_startup_load([save[@"name"] UTF8String])) return;
    unsetenv("DARWIN_START_TEST_MAP");
    unsetenv("DARWIN_LOAD_SAVE"); unsetenv("ANOMALY_LOAD_SAVE");
    xr_startup_trace("Load Save selected");
    if (launcher.modSession)
        launcher.modSession->finish_conflict_scan();
    xr_stop_launcher(true);
}

@end
