#include "xr_launcher_internal.h"
#include "xr_launcher_scan_cache.h"
#include <set>
#import <QuartzCore/QuartzCore.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

// Status line under the modlist: shown only while it has something to say.
@interface XRAutoHideCaption : NSTextField
@end
@implementation XRAutoHideCaption
- (void)setStringValue:(NSString*)value
{
    [super setStringValue:value ?: @""];
    self.hidden = !value.length;
}
@end

@interface XRModFilesOutlineView : NSOutlineView <NSMenuItemValidation>
@end

@implementation XRModFilesOutlineView
- (NSString*)relativePathForCopy:(id)sender
{
    const BOOL contextMenu = [sender isKindOfClass:NSMenuItem.class] &&
        ((NSMenuItem*)sender).menu == self.menu;
    const NSInteger row = contextMenu && self.clickedRow >= 0 ? self.clickedRow : self.selectedRow;
    NSDictionary* item = row >= 0 ? [self itemAtRow:row] : nil;
    return item[@"relative"];
}

- (BOOL)validateMenuItem:(NSMenuItem*)item
{
    return item.action != @selector(copy:) || [self relativePathForCopy:item].length != 0;
}

- (void)copy:(id)sender
{
    NSString* path = [self relativePathForCopy:sender];
    if (!path.length)
        return;
    NSPasteboard* pasteboard = NSPasteboard.generalPasteboard;
    [pasteboard clearContents];
    [pasteboard writeObjects:@[path]];
}
@end

static xr_scan_cache::Installation scanInstallation(LauncherCoordinator* launcher)
{
    xr_scan_cache::Installation installation;
    if (!launcher.modSession) return installation;
    auto stored = launcher.modSession->document.installation();
    installation.mods = stored.mods_directory;
    installation.overwrite = stored.overwrite_directory;
    NSString* game = InstallationService::working_directory();
    installation.game = game.fileSystemRepresentation ? game.fileSystemRepresentation : "";
    return installation;
}

static NSString* trimmed_fomod_text(NSXMLElement* root, NSString* tag)
{
    for (NSXMLNode* node in root.children)
    {
        if (![node isKindOfClass:NSXMLElement.class]) continue;
        NSXMLElement* element = (NSXMLElement*)node;
        if ([element.name caseInsensitiveCompare:tag] != NSOrderedSame) continue;
        return [element.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    }
    return nil;
}
static BOOL acceptable_entry_name(NSString* name)
{
    if (!name.length || [name hasPrefix:@"."]) return NO;
    return [name rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"/\\:\r\n"]].location == NSNotFound;
}
// <Name>, with " - <Author>" when the author is not already in the name.
// An unusable package name falls back to the archive or folder name.
static NSString* entry_name_with_author(NSString* packageName, NSString* author, NSString* fallback)
{
    NSString* base = acceptable_entry_name(packageName) ? packageName : (fallback ?: @"");
    if (!author.length || !acceptable_entry_name(author)) return base;
    if (base.length && [base rangeOfString:author options:NSCaseInsensitiveSearch].location != NSNotFound)
        return base;
    NSString* combined = base.length ? [NSString stringWithFormat:@"%@ - %@", base, author] : author;
    return acceptable_entry_name(combined) ? combined : base;
}
static void read_package_identity(const std::filesystem::path& root, const xr_mod::Layout& layout,
                                  NSString* __strong* name, NSString* __strong* author, NSString* __strong* version)
{
    if (name) *name = nil;
    if (author) *author = nil;
    if (version) *version = nil;
    namespace fs = std::filesystem;
    auto usable = [](const fs::path& path) {
        std::error_code ec;
        return fs::is_regular_file(path, ec) && !fs::is_symlink(path, ec);
    };
    fs::path info;
    if (!layout.fomod.empty())
    {
        auto sibling = root / fs::path(layout.fomod).parent_path() / "info.xml";
        if (usable(sibling)) info = sibling;
    }
    if (info.empty())
    {
        std::error_code ec;
        fs::path found;
        bool ambiguous = false;
        for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
             !ambiguous && it != end; it.increment(ec))
        {
            if (ec) break;
            if (it.depth() > 5) { it.disable_recursion_pending(); continue; }
            if (!usable(it->path())) continue;
            NSString* rel = @(it->path().lexically_relative(root).generic_string().c_str());
            NSString* lower = rel.lowercaseString;
            if (![lower isEqualToString:@"fomod/info.xml"] && ![lower hasSuffix:@"/fomod/info.xml"]) continue;
            if (!found.empty()) { found.clear(); ambiguous = true; break; }
            found = it->path();
        }
        info = found;
    }
    if (info.empty()) return;
    std::error_code ec;
    auto bytes = fs::file_size(info, ec);
    if (ec || bytes == 0 || bytes > 2 * 1024 * 1024) return;
    NSData* data = [NSData dataWithContentsOfFile:@(info.c_str()) options:NSDataReadingMappedIfSafe error:nil];
    if (!data.length) return;
    NSString* raw = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
    if (!raw && data.length >= 2)
    {
        const auto* header = (const unsigned char*)data.bytes;
        NSStringEncoding encoding = 0;
        if (header[0] == 0xff && header[1] == 0xfe) encoding = NSUTF16LittleEndianStringEncoding;
        else if (header[0] == 0xfe && header[1] == 0xff) encoding = NSUTF16BigEndianStringEncoding;
        if (encoding) raw = [[NSString alloc] initWithData:data encoding:encoding];
    }
    if (!raw ||
        [raw rangeOfString:@"<!DOCTYPE" options:NSCaseInsensitiveSearch].location != NSNotFound ||
        [raw rangeOfString:@"<!ENTITY" options:NSCaseInsensitiveSearch].location != NSNotFound)
        return;
    NSError* xmlError = nil;
    NSXMLDocument* document = [[NSXMLDocument alloc] initWithData:data
                                                          options:NSXMLNodeLoadExternalEntitiesNever
                                                            error:&xmlError];
    NSXMLElement* fomod = document.rootElement;
    if (!fomod || [fomod.name caseInsensitiveCompare:@"fomod"] != NSOrderedSame) return;
    if (name) *name = trimmed_fomod_text(fomod, @"Name");
    if (author) *author = trimmed_fomod_text(fomod, @"Author");
    NSString* parsed = trimmed_fomod_text(fomod, @"Version");
    if (version && parsed.length && parsed.length <= 128 &&
        [parsed rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"\r\n"]].location == NSNotFound)
        *version = parsed;
}

@interface XRModHistoryEntry : NSObject
@property(copy) NSString* title;
@property(copy) NSString* profile;
@property(copy) XRModHistoryEntry* (^apply)(void);
@end
@implementation XRModHistoryEntry
@end

@interface XROverwriteRow : XRModSeparatorRow
@property(copy) void (^browse)(void);
@end
@implementation XROverwriteRow
- (NSRect)dragHandleHitBounds { return NSZeroRect; }
- (void)mouseDown:(NSEvent*)event { if (self.browse) self.browse(); }
- (BOOL)accessibilityPerformPress { if (self.browse) self.browse(); return YES; }
@end

@interface XRPatchLayerRow : NSTableRowView
@property BOOL showsLayerTint;
@end
@implementation XRPatchLayerRow
- (void)drawBackgroundInRect:(NSRect)dirtyRect
{
    [super drawBackgroundInRect:dirtyRect];
    if (!self.showsLayerTint || self.selected) return;
    [[NSColor.controlAccentColor colorWithAlphaComponent:0.09] setFill];
    NSRectFillUsingOperation(self.bounds, NSCompositingOperationSourceOver);
}
@end

// The fixed Overwrite row is presentation only. Profile indexes still describe ordinary mods.
@interface XRModContentDelegate : NSObject <NSTableViewDelegate, NSTableViewDataSource>
@property(weak) LauncherCoordinator* launcher;
@property(strong) NSMenu* overwriteMenu;
@property(copy) void (^browseOverwrite)(void);
@property(copy) NSString* overwriteCount;
@end
@implementation XRModContentDelegate
- (BOOL)respondsToSelector:(SEL)selector { return [super respondsToSelector:selector] || [self.launcher respondsToSelector:selector]; }
- (id)forwardingTargetForSelector:(SEL)selector { return self.launcher; }
- (BOOL)hasOverwriteRow
{
    auto session = self.launcher.modSession;
    return session && !session->document.path().empty() &&
        !session->document.installation().overwrite_directory.empty();
}
- (BOOL)isOverwriteRow:(NSInteger)row
{
    return [self hasOverwriteRow] && row == (NSInteger)self.launcher.visibleModIndexes.count;
}
- (NSInteger)numberOfRowsInTableView:(NSTableView*)table
{
    return [self.launcher numberOfRowsInTableView:table] + [self hasOverwriteRow];
}
- (BOOL)tableView:(NSTableView*)table shouldSelectRow:(NSInteger)row
{
    return ![self isOverwriteRow:row] && [self.launcher tableView:table shouldSelectRow:row];
}
- (NSIndexSet*)tableView:(NSTableView*)table selectionIndexesForProposedSelection:(NSIndexSet*)proposed
{
    NSMutableIndexSet* allowed = [[self.launcher tableView:table selectionIndexesForProposedSelection:proposed] mutableCopy];
    if ([self hasOverwriteRow]) [allowed removeIndex:self.launcher.visibleModIndexes.count];
    return allowed;
}
- (CGFloat)tableView:(NSTableView*)table heightOfRow:(NSInteger)row
{
    if ([self isOverwriteRow:row]) return MAX(28.0, self.launcher.modTextSize.selectedItem.tag + 14) + 4;
    return [self.launcher tableView:table heightOfRow:row];
}
- (NSTableRowView*)tableView:(NSTableView*)table rowViewForRow:(NSInteger)row
{
    if (![self isOverwriteRow:row]) return [self.launcher tableView:table rowViewForRow:row];
    XROverwriteRow* view = [XROverwriteRow new];
    view.table = table;
    view.title = [NSString stringWithFormat:@"OVERWRITE  (%@)", self.overwriteCount ?: @"Counting files…"];
    view.titleFont = [NSFont systemFontOfSize:self.launcher.modTextSize.selectedItem.tag weight:NSFontWeightSemibold];
    view.centered = self.launcher.separatorCentered;
    view.modCount = -1;
    view.dragHandle.hidden = YES;
    view.menu = self.overwriteMenu;
    view.browse = self.browseOverwrite;
    view.toolTip = @"Highest priority. Click to browse Overwrite files.";
    view.accessibilityLabel = [view.title stringByAppendingString:@", highest priority"];
    return view;
}
- (NSView*)tableView:(NSTableView*)tableView viewForTableColumn:(NSTableColumn*)column row:(NSInteger)row
{
    if ([self isOverwriteRow:row]) return nil;
    return [self.launcher tableView:tableView viewForTableColumn:column row:row];
}
@end

static BOOL required_mod_column(NSString* identifier)
{
    return [@[@"enabled", @"priority", @"conflicts", @"name"] containsObject:identifier];
}

// Enabled, Priority, Conflicts and Patches: their content sets their minimum width.
static BOOL status_mod_column(NSString* identifier)
{
    return [@[@"enabled", @"priority", @"conflicts", @"patches"] containsObject:identifier];
}

// Derive the viewport from its container. During live resizing AppKit can report
// the previous clip width while it is adding/removing a legacy scrollbar.
static CGFloat mod_list_viewport_width(NSScrollView* scroll, CGFloat frameWidth)
{
    NSTableView* table = scroll.documentView;
    CGFloat height = NSHeight(scroll.bounds);
    BOOL vertical = scroll.hasVerticalScroller && (!scroll.autohidesScrollers ||
        NSHeight(table.frame) > height - NSHeight(table.headerView.frame));
    NSSize content = [NSScrollView contentSizeForFrameSize:NSMakeSize(frameWidth, height)
        horizontalScrollerClass:Nil verticalScrollerClass:vertical ? NSScroller.class : Nil
        borderType:scroll.borderType controlSize:scroll.verticalScroller.controlSize scrollerStyle:scroll.scrollerStyle];
    return MAX(0, content.width - scroll.contentInsets.left - scroll.contentInsets.right);
}

static NSString* const kModToolbarLabels = @"ModToolbarLabels";

static NSMutableDictionary* decorate_symlink_info(NSMutableDictionary* row,
    const std::filesystem::path& modsDir, const std::string& name)
{
    std::error_code ec;
    auto path = modsDir / name;
    if (std::filesystem::is_symlink(path, ec))
    {
        row[@"symlink"] = @YES;
        auto target = std::filesystem::read_symlink(path, ec);
        if (!ec && !target.empty())
            row[@"symlinkTarget"] = @(target.string().c_str());
    }
    return row;
}

@interface XRModsToolbar : NSStackView
@property(copy) void (^resizeButtons)(BOOL compact);
@end

@implementation XRModsToolbar
- (void)setFrameSize:(NSSize)size
{
    [super setFrameSize:size];
    if (self.resizeButtons) self.resizeButtons(size.width < 920);
}
@end

@interface ModlistPageController ()
@property(strong) NSMutableSet<NSString*>* hiddenModColumns;
// Widths the user dragged status columns to; absent means "fit the content".
@property(strong) NSMutableDictionary<NSString*, NSNumber*>* statusColumnWidths;
@property(strong) NSArray* statusMetricsMods;
@property CGFloat statusMetricsTextSize;
@property(assign) BOOL fitColumnsToContents;
@property(strong) NSMenuItem* fitColumnsMenuItem;
@property(strong) NSArray* contentMetricsMods;
@property(strong) NSArray* contentMetricsVisibleModIndexes;
@property CGFloat contentMetricsTextSize;
@property(strong) NSDictionary<NSString*, NSNumber*>* contentColumnWidths;
@property BOOL modColumnFitPending;
@property BOOL modNameWidthCustomized;
@property(strong) NSOutlineView* filesOutline;
@property(strong) NSSearchField* fileSearch;
@property(strong) NSSearchField* conflictSearch;
@property(strong) NSTextField* conflictEmpty;
@property(strong) NSPopUpButton* conflictFilter;
@property(strong) NSArray<NSDictionary*>* conflictTree;
@property(strong) NSArray<NSDictionary*>* filesTree;
@property(strong) NSArray<NSDictionary*>* visibleFilesTree;
@property(copy) NSSet<NSString*>* fileSearchExpansion;
@property(copy) NSString* filesRoot;
@property(copy) NSString* pendingFileSelection;
@property(copy) NSString* pendingFileSelectionRoot;
@property(strong) NSMenu* modContextMenu;
@property(strong) NSMenu* textSizeMenu;
@property(strong) NSMenu* toolbarLabelsMenu;
@property(strong) NSDictionary<NSString*, NSButton*>* toolbarButtons;
@property BOOL compactToolbar;
@property(strong) NSArray<NSDictionary*>* patchOutlineRows;
@property(strong) NSTextField* patchEmptyLabel;
@property BOOL updatingPatchOutline;
@property(strong) NSTextField* modDetailsNotes;
@property(strong) NSView* modDetailsContent;
@property(strong) NSView* modDetailsSpacer;
@property BOOL toolbarLabeled;
@property(assign) BOOL browsingOverwrite;
@property(nonatomic) std::shared_ptr<std::atomic_bool> overwriteCountCancel;
@property(strong) XRModContentDelegate* contentDelegate;
@property(strong) NSPopUpButton* enabledFilter;
@property(assign) BOOL colorEditActive;
@property(copy) NSString* colorEditSeparatorName;
@property(copy) NSString* colorEditSeparatorKey;
@property(strong) NSColor* colorEditOriginalColor;
@property(strong) NSColor* colorEditPreviewColor;
@property(strong) id colorPanelCloseObserver;
@property(copy) NSString* springHoverSeparator;
@property(copy) dispatch_block_t springHoverWorkItem;
@property(copy) NSString* springExpandedSeparator;
@end

enum class XRLinkInstallResult { Installed, Cancelled, Failed };

@implementation ModlistPageController
- (void)dealloc
{
    if (_springHoverWorkItem) dispatch_block_cancel(_springHoverWorkItem);
    if (_colorPanelCloseObserver)
        [NSNotificationCenter.defaultCenter removeObserver:_colorPanelCloseObserver];
    if (_colorEditActive)
    {
        NSColorPanel* panel = NSColorPanel.sharedColorPanel;
        panel.target = nil;
        panel.action = nil;
        panel.accessoryView = nil;
        if (panel.visible) [panel orderOut:nil];
    }
}
- (void)reloadModsWithProfile:(NSString*)requested
{
    LauncherCoordinator* launcher = self.launcher;
    [self cancelSeparatorColorEdit:nil];
    [self cancelSpringDragStateAndCollapse:NO];
    self.browsingOverwrite = NO;
    self.contentDelegate.overwriteCount = nil;
    if (self.overwriteCountCancel) *self.overwriteCountCancel = true;
    launcher.modConflictOptionHeld = NO;
    launcher.modConflictAnchor = nil;
    [launcher clearModHistory];
    // Pending timers can keep the old session alive; stop its work before replacing it.
    if (launcher.modSession && launcher.modSession->scanCancel)
        *launcher.modSession->scanCancel = true;
    if (launcher.modSession && launcher.modSession->watcher)
    {
        dispatch_source_cancel(launcher.modSession->watcher);
        launcher.modSession->watcher = nil;
    }
    if (launcher.detailCancel)
        *launcher.detailCancel = true;
    launcher.modSession = std::make_shared<ModSessionService>();
    NSTextField* directory = (NSTextField*)launcher.controls[@"DARWIN_MO2_INSTANCE"];
    NSPopUpButton* profile = (NSPopUpButton*)launcher.controls[@"DARWIN_MO2_PROFILE"];
    if (launcher.effectiveSettings && [launcher.effectiveSettings[@"DARWIN_MO2_PROFILE"][@"editable"] boolValue])
    {
        if (requested.length) launcher.draftSettings[@"DARWIN_MO2_PROFILE"] = requested;
        else [launcher.draftSettings removeObjectForKey:@"DARWIN_MO2_PROFILE"];
    }
    [launcher refreshEffectiveSettings];
    NSDictionary* instanceEntry = launcher.effectiveSettings[@"DARWIN_MO2_INSTANCE"];
    NSDictionary* profileEntry = launcher.effectiveSettings[@"DARWIN_MO2_PROFILE"];
    directory.stringValue = instanceEntry[@"value"];
    requested = profileEntry[@"value"];
    launcher.modsInstanceLocked = ![instanceEntry[@"editable"] boolValue];
    launcher.modsProfileLocked = ![profileEntry[@"editable"] boolValue];
    NSString* instance = directory.stringValue;
    directory.toolTip = instance;
    launcher.chooseModsButton.enabled = !launcher.modsInstanceLocked;
    launcher.createModsButton.enabled = !launcher.modsInstanceLocked;
    launcher.modsDirectoryPath.stringValue = instance.length ? instance.stringByAbbreviatingWithTildeInPath : @"No mod library";
    launcher.modsDirectoryPath.toolTip = instance;
    launcher.chooseModsButton.title = @"Select…";
    launcher.chooseModsButton.accessibilityLabel = @"Select existing mod library";
    launcher.chooseModsButton.toolTip = instance.length ? instance : @"Choose an existing MO2 folder or native mod library";
    [launcher updateInstallationPaths];
    profile.enabled = NO;
    [profile removeAllItems];
    launcher.mods = @[];
    launcher.modEnabledCount.stringValue = @"Enabled: 0 / 0";
    launcher.modsError = @"";
    if (!instance.length)
    {
        [profile addItemWithTitle:@"Anomaly only"];
        profile.lastItem.representedObject = requested ?: @"";
        launcher.modsError = requested.length ? @"A profile requires a mod library." : @"";
        launcher.modsStatus.stringValue = launcher.modsError.length ? launcher.modsError :
            @"Playing Anomaly on its own. Choose a mod library in Settings to use profiles and mods.";
    }
    else
    {
        xr_mod::MO2Installation installation;
        xr_mod::ModList list;
        std::string error;
        bool loaded = false;
        try
        {
            loaded = xr_mod::read_mo2_installation(instance.fileSystemRepresentation, installation, error);
            if (loaded)
            {
                for (const std::string& name : installation.profiles)
                {
                    [profile addItemWithTitle:@(name.c_str())];
                    profile.lastItem.representedObject = @(name.c_str());
                }
                if (!requested.length && !launcher.modsProfileLocked)
                {
                    NSString* resolved = nil;
                    if (!installation.selected_profile.empty())
                    {
                        auto it = std::find(installation.profiles.begin(), installation.profiles.end(), installation.selected_profile);
                        if (it != installation.profiles.end())
                        {
                            std::filesystem::path modlistPath = std::filesystem::path(installation.profiles_directory) / installation.selected_profile / "modlist.txt";
                            std::error_code ec;
                            if (std::filesystem::is_regular_file(modlistPath, ec))
                                resolved = @(installation.selected_profile.c_str());
                        }
                    }
                    if (resolved.length)
                    {
                        NSDictionary* previous = SettingsStore::saved_values();
                        NSMutableDictionary* values = [previous mutableCopy];
                        values[@"DARWIN_MO2_PROFILE"] = resolved;
                        NSString* saveError = SettingsStore::store_settings(values, SettingsStore::saved_advanced());
                        if (saveError.length)
                        {
                            error = saveError.UTF8String;
                            loaded = false;
                        }
                        else
                        {
                            requested = resolved;
                            launcher.draftSettings[@"DARWIN_MO2_PROFILE"] = resolved;
                            launcher.savedModValues = values;
                        }
                    }
                }
                if (requested.length)
                {
                    BOOL found = NO;
                    for (NSMenuItem* item in profile.itemArray)
                        if ([item.representedObject isEqualToString:requested]) found = YES;
                    if (!found)
                    {
                        [profile addItemWithTitle:[NSString stringWithFormat:@"%@ (missing)", requested]];
                        profile.lastItem.representedObject = requested;
                    }
                    [launcher applyValue:requested toControl:profile];
                    profile.enabled = !launcher.modsProfileLocked;
                    loaded = xr_mod::read_mo2_modlist(installation, requested.UTF8String ?: "", list, error, false);
                }
                else
                {
                    if (profile.numberOfItems)
                    {
                        [profile insertItemWithTitle:@"Pick a profile" atIndex:0];
                        [profile itemAtIndex:0].representedObject = @"";
                        [profile selectItemAtIndex:0];
                    }
                    profile.enabled = !launcher.modsProfileLocked;
                    loaded = false;
                    if (!error.empty()) {} // Preserve a migration save failure.
                    else if (installation.profiles.empty())
                        error = "No profiles available. Create a profile before starting.";
                    else
                        error = "No valid profile selected. Choose a profile before starting.";
                }
            }
        }
        catch (const std::exception& exception) { loaded = false; error = exception.what(); }
        if (!loaded)
        {
            launcher.modsError = @(error.c_str());
            launcher.modsStatus.stringValue = launcher.modsError;
        }
        else
        {
            NSMutableArray<NSDictionary*>* rows = [NSMutableArray new];
            NSUInteger enabled = 0, missing = 0;
            const std::filesystem::path modsDir(installation.mods_directory);
            for (const auto& entry : list.entries)
            {
                if (entry.enabled) ++enabled;
                if (entry.enabled && !entry.available) ++missing;
                NSMutableDictionary* row = [@{@"name": @(entry.name.c_str()), @"enabled": @(entry.enabled), @"available": @(entry.available),
                                             @"priority": entry.enabled ? [NSString stringWithFormat:@"%u", entry.priority] : @"—"} mutableCopy];
                [rows addObject:decorate_symlink_info(row, modsDir, entry.name)];
            }
            launcher.mods = rows;
            NSString* caption = [NSString stringWithFormat:@"%lu enabled · %lu disabled. Higher priority overrides lower. Mod list is read-only.",
                (unsigned long)enabled, (unsigned long)(rows.count-enabled)];
            if (launcher.modsInstanceLocked || launcher.modsProfileLocked)
                caption = [caption stringByAppendingString:@" Environment or Debug overrides control locked settings."];
            if (missing)
            {
                launcher.modsError = [NSString stringWithFormat:@"%lu enabled mod folder(s) are missing. Restore them or choose another profile before starting.", (unsigned long)missing];
                caption = [launcher.modsError stringByAppendingFormat:@" %@", caption];
            }
            launcher.modsStatus.stringValue = caption;
        }
    }
    if (!profile.numberOfItems)
    {
        [profile addItemWithTitle:@"No profiles available"];
        profile.lastItem.representedObject = @"";
        [profile selectItemAtIndex:0];
    }
    if (instance.length)
    {
        [profile.menu addItem:NSMenuItem.separatorItem];
        NSMenuItem* create = [[NSMenuItem alloc] initWithTitle:@"New profile" action:nullptr keyEquivalent:@""];
        create.tag = XRNewModProfileItemTag;
        create.image = [NSImage imageWithSystemSymbolName:@"plus" accessibilityDescription:nil];
        [profile.menu addItem:create];
        create.enabled = NO; // Updated when the picker opens, after the source profile is loaded.
    }
    launcher.modsStatus.textColor = launcher.modsError.length ? NSColor.systemRedColor : NSColor.secondaryLabelColor;
    [launcher filterMods:nil];
    launcher.modTargetFingerprint = [launcher modSelectionFingerprint];
    std::string editError;
    if (instance.length && requested.length &&
        launcher.modSession->document.open(instance.fileSystemRepresentation, requested.UTF8String ?: "", editError))
    {
        {
        xr_mod::ProfileMutationLock guard(launcher.modSession->document, editError);
        if (!guard.owns(launcher.modSession->document) ||
            !xr_mod::recover_mod_updates(launcher.modSession->document, guard, editError))
        {
            launcher.modsError = @(editError.c_str()); launcher.modsStatus.stringValue = launcher.modsError;
            launcher.modSession->document = xr_mod::ProfileDocument();
            return;
        }
        }
        [launcher updateModRows];
        [launcher watchModsDirectory];
        [launcher discoverMods];
    }
    else if (instance.length && !editError.empty())
    {
        launcher.modsError = @(editError.c_str());
        launcher.modsStatus.stringValue = launcher.modsError;
    }
    [profile.menu itemWithTag:XRNewModProfileItemTag].enabled = [self canCreateModProfile];
}

// Reconcile external folder changes: register new folders disabled and remove absent
// disabled entries. Writes are pre-start and never commit pending user edits.
- (void)discoverMods
{
    LauncherCoordinator* launcher = self.launcher;
    if (![launcher modsEditable] || !launcher.panel.visible || launcher.modSession->document.dirty())
        return;
    auto &document = launcher.modSession->document;
    auto root = std::filesystem::path(document.installation().mods_directory);
    std::vector<std::string> ready;
    bool copying = false;
    for (auto &name : document.unlisted_mods())
    {
        // Folders still being filled are retried once their top level is quiet.
        std::error_code error;
        auto changed = std::filesystem::last_write_time(root / name, error);
        if (!error && std::filesystem::file_time_type::clock::now() - changed < std::chrono::seconds(3))
            copying = true;
        else
            ready.push_back(name);
    }
    if (copying)
        [launcher scheduleModDiscovery:3];
    std::string error, metadataError;
    xr_mod::ProfileMutationLock guard(document, error);
    size_t removed = 0;
    if (!guard.owns(document) || !document.prune_missing_disabled(guard, removed, error))
    {
        launcher.modsStatus.stringValue = [NSString stringWithFormat:@"Cannot reconcile mod folders: %s Refresh to retry.", error.c_str()];
        launcher.modsStatus.textColor = NSColor.systemRedColor;
        return;
    }
    for (const auto& name : ready) {
        auto path = root / name;
        std::error_code typeError;
        if (std::filesystem::is_directory(std::filesystem::symlink_status(path, typeError)))
            xr_mod::ensure_mod_metadata(path.string(), metadataError);
    }
    size_t added = document.register_discovered(ready, error);
    if (!added && !removed)
        return;
    [launcher clearModHistory];
    if (!document.save(error, &guard))
    {
        // Leave the folders unlisted; reopening drops the unsaved registrations.
        std::string reopen;
        document.open(document.installation().instance, document.requested(), reopen);
        [launcher updateModRows];
        launcher.modsStatus.stringValue = [NSString stringWithFormat:@"Cannot reconcile mod folders: %s Refresh to retry.", error.c_str()];
        launcher.modsStatus.textColor = NSColor.systemRedColor;
        return;
    }
    [launcher updateModRows];
    NSString *note = [NSString stringWithFormat:@"Registered %zu new mod(s) (disabled); removed %zu missing disabled entry/entries.%@ ", added, removed,
                                                metadataError.empty() ? @"" : [@" " stringByAppendingString:@(metadataError.c_str())]];
    launcher.modsStatus.stringValue = [note stringByAppendingString:launcher.modsStatus.stringValue];
}
- (void)scheduleModDiscovery:(double)delay
{
    LauncherCoordinator* launcher = self.launcher;
    if (!launcher.modSession)
        return;
    auto session = launcher.modSession;
    unsigned generation = ++session->discoveryGeneration;
    __weak LauncherCoordinator *weakSelf = launcher;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(delay * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
      LauncherCoordinator *strong = weakSelf;
      if (strong && strong.modSession == session && session->discoveryGeneration == generation)
          [strong discoverMods];
    });
}
- (void)watchModsDirectory
{
    LauncherCoordinator* launcher = self.launcher;
    if (!launcher.modSession)
        return;
    int fd = ::open(launcher.modSession->document.installation().mods_directory.c_str(), O_EVTONLY | O_DIRECTORY);
    if (fd < 0)
        return;
    auto source = dispatch_source_create(DISPATCH_SOURCE_TYPE_VNODE, fd,
                                         DISPATCH_VNODE_WRITE | DISPATCH_VNODE_RENAME | DISPATCH_VNODE_DELETE,
                                         dispatch_get_main_queue());
    __weak LauncherCoordinator *weakSelf = launcher;
    dispatch_source_set_event_handler(source, ^{ [weakSelf scheduleModDiscovery:2]; });
    dispatch_source_set_cancel_handler(source, ^{ close(fd); });
    launcher.modSession->watcher = source;
    dispatch_resume(source);
}
- (void)windowDidBecomeKey:(NSNotification *)notification
{
    LauncherCoordinator* launcher = self.launcher;
    launcher.modConflictOptionHeld = launcher.sidebar.selectedRow >= 0 && [launcher.categories[launcher.sidebar.selectedRow][@"title"] isEqual:XRLauncherModsPage] && (NSEvent.modifierFlags & NSEventModifierFlagOption);
    [launcher scheduleModDiscovery:0.5];
}

- (std::vector<xr_mod::ConflictLayer>)modLayers
{
    LauncherCoordinator* launcher = self.launcher;
    std::vector<xr_mod::ConflictLayer> layers;
    auto root = std::filesystem::path(launcher.modSession->document.installation().mods_directory);
    for (NSDictionary *row in launcher.mods)
        layers.push_back({[row[@"name"] UTF8String], (root / [row[@"name"] UTF8String]).string(),
                          [row[@"enabled"] boolValue] && ![row[@"separator"] boolValue]});
    return layers;
}
- (NSArray<NSString*>*)ignorePatterns
{
    id value = SettingsStore::copy_preference(@"ModConflictIgnore");
    // Unset preference → default ignore; empty array means the user cleared all patterns.
    if (value == nil)
        return @[ @".DS_Store" ];
    NSMutableArray* patterns = [NSMutableArray new];
    if ([value isKindOfClass:NSArray.class])
        for (id pattern in value)
            if ([pattern isKindOfClass:NSString.class] && [pattern length]) [patterns addObject:pattern];
    return patterns;
}
- (std::vector<std::string>)ignoreVector
{
    LauncherCoordinator* launcher = self.launcher;
    std::vector<std::string> patterns;
    for (NSString* pattern in [launcher ignorePatterns])
        patterns.push_back(pattern.lowercaseString.UTF8String);
    return patterns;
}
- (void)setIgnorePatterns:(NSArray<NSString*>*)patterns
{
    LauncherCoordinator* launcher = self.launcher;
    SettingsStore::set_preference(@"ModConflictIgnore", patterns ?: @[]);
    CFPreferencesAppSynchronize(kDomain);
    if (launcher.modSession && !launcher.modSession->document.path().empty())
        [launcher updateModRows];
}
// One case-insensitive glob per line; names without '/' match at any depth.
- (void)editIgnoredFiles:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSAlert* alert = [NSAlert new];
    alert.messageText = @"Ignored files";
    alert.informativeText = @"One pattern per line, excluded from conflicts and details. A pattern without “/” matches "
                            @"file names anywhere (readme*, *.md); with “/” it matches the path inside the mod "
                            @"(fomod/*, gamedata/configs/text/*).";
    NSScrollView* scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 0, 360, 160)];
    NSTextView* text = [[NSTextView alloc] initWithFrame:scroll.bounds];
    text.font = [NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
    text.string = [[launcher ignorePatterns] componentsJoinedByString:@"\n"];
    text.automaticQuoteSubstitutionEnabled = NO;
    scroll.documentView = text;
    scroll.hasVerticalScroller = YES;
    alert.accessoryView = scroll;
    [alert addButtonWithTitle:@"Save"];
    [alert addButtonWithTitle:@"Cancel"];
    if ([alert runModal] != NSAlertFirstButtonReturn)
        return;
    NSMutableArray* patterns = [NSMutableArray new];
    for (NSString* raw in [text.string componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet])
    {
        NSString* pattern = [raw stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        if (!pattern.length) continue;
        if ([pattern hasPrefix:@"/"] || [pattern containsString:@".."] || [pattern containsString:@"\\"])
        {
            show_message(@"Ignored files", [NSString stringWithFormat:@"Invalid pattern: %@. Use paths inside the mod with “/”.", pattern]);
            return;
        }
        if (![patterns containsObject:pattern]) [patterns addObject:pattern];
    }
    [launcher setIgnorePatterns:patterns];
}
- (size_t)documentIndexAtEndOfSeparator:(NSString*)separatorName
{
    if (!self.launcher.modSession || !separatorName.length)
        return self.launcher.modSession ? self.launcher.modSession->document.rows().size() : 0;
    const auto rows = self.launcher.modSession->document.rows();
    bool found = false;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (!rows[i].separator) continue;
        if (found) return i;
        if ([separatorName isEqual:@(rows[i].name.c_str())]) found = true;
    }
    return rows.size();
}
- (NSString*)anchorAfterSeparatorNamed:(NSString*)separatorName
{
    if (!self.launcher.modSession || !separatorName.length) return @"";
    const auto rows = self.launcher.modSession->document.rows();
    bool found = false;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (!rows[i].separator) continue;
        if (found) return @(rows[i].name.c_str());
        if ([separatorName isEqual:@(rows[i].name.c_str())]) found = true;
    }
    return @"";
}
- (XRLinkInstallResult)installModSymlinkURL:(NSURL*)sourceURL beforeMod:(NSString*)anchor
{
    return [self installModSymlinkURL:sourceURL beforeMod:anchor targetSeparator:nil];
}
- (XRLinkInstallResult)installModSymlinkURL:(NSURL*)sourceURL beforeMod:(NSString*)anchor targetSeparator:(NSString*)targetSeparator
{
    LauncherCoordinator* launcher = self.launcher;
    if (![launcher modsEditable]) return XRLinkInstallResult::Failed;
    NSString* sourcePath = sourceURL.path;
    BOOL isDir = NO;
    if (![NSFileManager.defaultManager fileExistsAtPath:sourcePath isDirectory:&isDir] || !isDir)
    {
        show_message(@"Install Symlink", @"The selected item must be an existing directory.");
        return XRLinkInstallResult::Failed;
    }

    auto session = launcher.modSession;
    if (!session || session->document.dirty())
    {
        show_message(@"Install Symlink", @"Reload the modlist before installing.");
        return XRLinkInstallResult::Failed;
    }

    NSString* fingerprint = [launcher modSelectionFingerprint];
    const auto rows = session->document.rows();
    NSAlert* alert = [NSAlert new];
    alert.messageText = @"Install Mod as Symlink";
    BOOL lockedPlacement = anchor != nil || targetSeparator.length > 0;
    NSString* placement = targetSeparator.length
        ? [NSString stringWithFormat:@" It will appear at the end of “%@”.", [launcher separatorTitle:@{@"name": targetSeparator}]]
        : (anchor.length ? [NSString stringWithFormat:@" It will appear before “%@”.", anchor]
                         : (anchor ? @" It will appear at the end of the list." : @""));
    alert.informativeText = [NSString stringWithFormat:@"Links to “%@”.%@", sourcePath, placement];

    NSTextField* field = [NSTextField textFieldWithString:sourceURL.lastPathComponent];
    field.frame = NSMakeRect(0, 0, 420, 24);
    [field setAccessibilityLabel:@"Link name"];

    NSPopUpButton* place = [NSPopUpButton new];
    [place addItemWithTitle:@"At the end of the list"];
    place.hidden = lockedPlacement;
    place.lastItem.tag = -1;
    NSString* lastPlace = [NSUserDefaults.standardUserDefaults stringForKey:@"ModInstallSeparator"];
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (rows[i].separator)
        {
            NSString* title = [launcher separatorTitle:@{@"name": @(rows[i].name.c_str())}];
            [place addItemWithTitle:[@"Under: " stringByAppendingString:title]];
            place.lastItem.tag = (NSInteger)i;
            place.lastItem.representedObject = @(rows[i].name.c_str());
            if ([lastPlace isEqualToString:place.lastItem.representedObject])
                [place selectItem:place.lastItem];
        }
    }

    NSButton* enable = [NSButton checkboxWithTitle:@"Enable mod immediately" target:nil action:nil];
    enable.state = NSControlStateValueOn;

    NSStackView* options = [NSStackView stackViewWithViews:@[ field, place, enable ]];
    options.orientation = NSUserInterfaceLayoutOrientationVertical;
    options.alignment = NSLayoutAttributeLeading;
    options.frame = NSMakeRect(0, 0, 420, lockedPlacement ? 62 : 90);
    alert.accessoryView = options;
    alert.window.initialFirstResponder = field;
    [alert addButtonWithTitle:@"Install"];
    [alert addButtonWithTitle:@"Cancel"];

    if ([alert runModal] != NSAlertFirstButtonReturn) return XRLinkInstallResult::Cancelled;

    if (session != launcher.modSession || ![fingerprint isEqual:[launcher modSelectionFingerprint]]) {
        show_message(@"Install Symlink", @"The selected profile changed. Drop the folder again.");
        return XRLinkInstallResult::Failed;
    }

    NSString* linkName = [field.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (!linkName.length)
    {
        show_message(@"Install Symlink", @"The mod name cannot be empty.");
        return XRLinkInstallResult::Failed;
    }

    size_t target = session->document.rows().size();
    if (targetSeparator.length) {
        target = [self documentIndexAtEndOfSeparator:targetSeparator];
    } else if (anchor) {
        const auto row = std::find_if(rows.begin(), rows.end(), [&](const auto& entry) {
            return entry.name == anchor.UTF8String;
        });
        if (row != rows.end()) target = std::distance(rows.begin(), row);
    } else if (place.selectedTag >= 0)
    {
        for (size_t i = place.selectedTag + 1; i < rows.size(); ++i)
            if (rows[i].separator) { target = i; break; }
    }

    std::string err;
    xr_mod::ProfileMutationLock guard(session->document, err);
    if (!guard.owns(session->document) ||
        !session->document.install_symlink(linkName.UTF8String, sourcePath.fileSystemRepresentation,
                                           target, enable.state == NSControlStateValueOn, guard, err))
    {
        show_message(@"Install Symlink", @(err.c_str()));
        guard.release();
        [launcher revertMods:nil];
        return XRLinkInstallResult::Failed;
    }

    if (!lockedPlacement)
        [NSUserDefaults.standardUserDefaults setObject:place.selectedItem.representedObject ?: @""
                                                forKey:@"ModInstallSeparator"];
    if (targetSeparator.length && [launcher.collapsedSeparators containsObject:targetSeparator])
    {
        [launcher.collapsedSeparators removeObject:targetSeparator];
        [launcher saveModView];
    }
    [launcher clearModHistory];

    if (session->inventory)
    {
        auto installedPath = (std::filesystem::path(session->document.installation().mods_directory) / linkName.UTF8String).string();
        xr_scan_cache::drop_listing(scanInstallation(launcher), *session->inventory, installedPath, true);
    }
    launcher.modConflictAnchor = nil;
    [launcher updateModRows];
    NSUInteger displayed = [launcher.visibleModIndexes indexOfObject:@(target)];
    if (displayed != NSNotFound)
    {
        [launcher.modsTable selectRowIndexes:[NSIndexSet indexSetWithIndex:displayed] byExtendingSelection:NO];
        [launcher.modsTable scrollRowToVisible:displayed];
    }
    return XRLinkInstallResult::Installed;
}
- (NSTextField*)detailLabel:(NSString*)text size:(CGFloat)size weight:(NSFontWeight)weight
{
    NSTextField* label = [NSTextField wrappingLabelWithString:text];
    label.font = [NSFont systemFontOfSize:size weight:weight];
    label.selectable = YES;
    return label;
}
- (NSView*)modDetailsView
{
    LauncherCoordinator* launcher = self.launcher;
    launcher.modDetailsTitle = [launcher detailLabel:@"Select a mod" size:14 weight:NSFontWeightSemibold];
    // Conflict summary is displayed inside the Conflicts tab; footer remains hidden.
    launcher.modDetailsSummary = [launcher detailLabel:@"" size:12 weight:NSFontWeightRegular];
    launcher.modDetailsSummary.hidden = YES;
    launcher.modDetailsFooter = [launcher detailLabel:@"" size:11 weight:NSFontWeightRegular];
    launcher.modDetailsFooter.hidden = YES;
    XRModFilesOutlineView* outline = [XRModFilesOutlineView new];
    NSTableColumn* column = [[NSTableColumn alloc] initWithIdentifier:@"detail"];
    column.resizingMask = NSTableColumnAutoresizingMask;
    [outline addTableColumn:column];
    outline.outlineTableColumn = column;
    outline.headerView = nil;
    outline.columnAutoresizingStyle = NSTableViewUniformColumnAutoresizingStyle;
    outline.style = NSTableViewStyleSourceList;
    outline.dataSource = launcher; outline.delegate = launcher;
    outline.target = launcher; outline.doubleAction = @selector(revealModFile:);
    NSMenu* providers = [NSMenu new];
    NSMenuItem* jump = [[NSMenuItem alloc] initWithTitle:@"Go to Mod" action:@selector(goToProvider:) keyEquivalent:@""];
    jump.target = self; [providers addItem:jump];
    [providers addItem:NSMenuItem.separatorItem];
    NSMenuItem* viewText = [[NSMenuItem alloc] initWithTitle:@"View text…" action:@selector(viewConflictModText:) keyEquivalent:@""];
    viewText.target = self; [providers addItem:viewText];
    NSMenuItem* reveal = [[NSMenuItem alloc] initWithTitle:@"Show in Finder" action:@selector(revealModFile:) keyEquivalent:@""];
    reveal.target = self; [providers addItem:reveal];
    NSMenuItem* copyConflictPath = [[NSMenuItem alloc] initWithTitle:@"Copy Relative Path" action:@selector(copy:) keyEquivalent:@""];
    copyConflictPath.target = outline; [providers addItem:copyConflictPath];
    [providers addItem:NSMenuItem.separatorItem];
    for (NSArray* spec in @[@[@"Hide", @"hideConflictModFile:"],
                            @[@"Rename…", @"renameConflictModFile:"],
                            @[@"Delete…", @"deleteConflictModFile:"]])
    {
        NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:spec[0] action:NSSelectorFromString(spec[1]) keyEquivalent:@""];
        item.target = self; [providers addItem:item];
    }
    outline.menu = providers;
    [outline setAccessibilityLabel:@"Mod overlap details"];
    launcher.modDetailsOutline = outline;
    NSScrollView* scroll = [NSScrollView new];
    scroll.documentView = outline;
    scroll.hasVerticalScroller = YES;
    scroll.autohidesScrollers = YES;
    scroll.drawsBackground = NO;
    NSTabView* tabs = [NSTabView new];
    launcher.modDetailTabs = tabs;
    tabs.tabViewType = NSNoTabsNoBorder;
    launcher.modDetailTabPicker = [NSSegmentedControl segmentedControlWithLabels:@[@"Files (0)", @"Conflicts (0)", @"Patches (0)"] trackingMode:NSSegmentSwitchTrackingSelectOne target:launcher action:@selector(modDetailTabChanged:)];
    launcher.modDetailTabPicker.selectedSegment = 0;
    [launcher.modDetailTabPicker setToolTip:@"Shared script patches" forSegment:2];
    NSTabViewItem* filesTab = [[NSTabViewItem alloc] initWithIdentifier:@"files"];
    filesTab.label = @"Files";
    XRModFilesOutlineView* allFiles = [XRModFilesOutlineView new];
    NSTableColumn* fileColumn = [[NSTableColumn alloc] initWithIdentifier:@"file"];
    fileColumn.resizingMask = NSTableColumnAutoresizingMask;
    [allFiles addTableColumn:fileColumn]; allFiles.outlineTableColumn = fileColumn;
    allFiles.headerView = nil; allFiles.dataSource = launcher; allFiles.delegate = launcher;
    allFiles.columnAutoresizingStyle = NSTableViewFirstColumnOnlyAutoresizingStyle;
    allFiles.indentationPerLevel = 14;
    allFiles.usesAlternatingRowBackgroundColors = YES;
    allFiles.target = self; allFiles.doubleAction = @selector(viewModText:);
    [allFiles setAccessibilityLabel:@"Mod files"];
    NSMenu* fileMenu = [NSMenu new];
    for (NSArray* spec in @[@[@"View text…", @"viewModText:"], @[@"Show in Finder", @"revealAllModFile:"],
                            @[@"Hide / Unhide", @"toggleModFileHidden:"],
                            @[@"Rename…", @"renameSelectedModFile:"], @[@"Delete…", @"deleteSelectedModFile:"]]) {
        NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:spec[0] action:NSSelectorFromString(spec[1]) keyEquivalent:@""];
        item.target = self; [fileMenu addItem:item];
    }
    NSMenuItem* copyPath = [[NSMenuItem alloc] initWithTitle:@"Copy Relative Path" action:@selector(copy:) keyEquivalent:@""];
    copyPath.target = allFiles;
    [fileMenu insertItem:copyPath atIndex:2];
    allFiles.menu = fileMenu; self.filesOutline = allFiles;
    NSScrollView* allScroll = [NSScrollView new]; allScroll.documentView = allFiles;
    allScroll.hasVerticalScroller = YES; allScroll.autohidesScrollers = YES;
    NSSearchField* search = [NSSearchField new];
    search.placeholderString = @"Find files or folders";
    search.accessibilityLabel = @"Find files or folders in the selected mod";
    search.target = self;
    search.action = @selector(filterModFiles:);
    search.enabled = NO;
    self.fileSearch = search;
    NSView* filesPane = [NSView new];
    for (NSView* view in @[search, allScroll])
    {
        view.translatesAutoresizingMaskIntoConstraints = NO;
        [filesPane addSubview:view];
    }
    [NSLayoutConstraint activateConstraints:@[
        [search.leadingAnchor constraintEqualToAnchor:filesPane.leadingAnchor constant:4],
        [search.trailingAnchor constraintEqualToAnchor:filesPane.trailingAnchor constant:-4],
        [search.topAnchor constraintEqualToAnchor:filesPane.topAnchor constant:4],
        [allScroll.topAnchor constraintEqualToAnchor:search.bottomAnchor constant:6],
        [allScroll.leadingAnchor constraintEqualToAnchor:filesPane.leadingAnchor],
        [allScroll.trailingAnchor constraintEqualToAnchor:filesPane.trailingAnchor],
        [allScroll.bottomAnchor constraintEqualToAnchor:filesPane.bottomAnchor],
    ]];
    filesTab.view = filesPane; [tabs addTabViewItem:filesTab];
    NSTabViewItem* conflictsTab = [[NSTabViewItem alloc] initWithIdentifier:@"conflicts"];
    self.conflictSearch = [NSSearchField new];
    self.conflictSearch.placeholderString = @"Find files or mods";
    self.conflictSearch.accessibilityLabel = @"Find conflicting files or mods";
    self.conflictSearch.target = self;
    self.conflictSearch.action = @selector(filterModConflicts:);
    self.conflictSearch.sendsSearchStringImmediately = YES;
    self.conflictFilter = [NSPopUpButton new];
    self.conflictFilter.accessibilityLabel = @"Filter conflicts by outcome";
    self.conflictFilter.target = self;
    self.conflictFilter.action = @selector(filterModConflicts:);
    [self.conflictFilter addItemsWithTitles:@[@"All (0)", @"This mod wins (0)", @"This mod loses (0)"]];
    launcher.modDetailsSummary.hidden = NO;
    self.conflictSearch.enabled = self.conflictFilter.enabled = NO;
    self.conflictEmpty = [launcher caption:@"No matching conflicts."];
    self.conflictEmpty.hidden = YES;
    NSView* conflictResults = [NSView new];
    for (NSView* view in @[scroll, self.conflictEmpty])
    {
        view.translatesAutoresizingMaskIntoConstraints = NO;
        [conflictResults addSubview:view];
        [NSLayoutConstraint activateConstraints:@[
            [view.leadingAnchor constraintEqualToAnchor:conflictResults.leadingAnchor],
            [view.trailingAnchor constraintEqualToAnchor:conflictResults.trailingAnchor],
            [view.topAnchor constraintEqualToAnchor:conflictResults.topAnchor]
        ]];
    }
    [scroll.bottomAnchor constraintEqualToAnchor:conflictResults.bottomAnchor].active = YES;
    NSView* conflictPane = [NSView new];
    NSArray<NSView*>* conflictViews = @[launcher.modDetailsSummary, self.conflictSearch,
        self.conflictFilter, conflictResults];
    NSView* previous = nil;
    for (NSView* view in conflictViews)
    {
        view.translatesAutoresizingMaskIntoConstraints = NO;
        [conflictPane addSubview:view];
        [NSLayoutConstraint activateConstraints:@[
            [view.leadingAnchor constraintEqualToAnchor:conflictPane.leadingAnchor constant:4],
            [view.trailingAnchor constraintEqualToAnchor:conflictPane.trailingAnchor constant:-4],
            [view.topAnchor constraintEqualToAnchor:(previous ? previous.bottomAnchor : conflictPane.topAnchor) constant:4]
        ]];
        previous = view;
    }
    [conflictResults.bottomAnchor constraintEqualToAnchor:conflictPane.bottomAnchor].active = YES;
    conflictsTab.label = @"Conflicts"; conflictsTab.view = conflictPane; [tabs addTabViewItem:conflictsTab];
    NSOutlineView* patches = [NSOutlineView new];
    NSTableColumn* function = [[NSTableColumn alloc] initWithIdentifier:@"function"];
    function.title = @"Function"; function.width = 240; function.minWidth = 120;
    NSTableColumn* count = [[NSTableColumn alloc] initWithIdentifier:@"count"];
    count.title = @"Mods / status"; count.width = 170; count.minWidth = 120; count.maxWidth = 190;
    [patches addTableColumn:function]; [patches addTableColumn:count];
    patches.outlineTableColumn = function;
    patches.indentationPerLevel = 14;
    patches.columnAutoresizingStyle = NSTableViewFirstColumnOnlyAutoresizingStyle;
    patches.dataSource = launcher; patches.delegate = launcher;
    patches.usesAlternatingRowBackgroundColors = NO;
    count.headerCell.alignment = NSTextAlignmentRight;
    [patches setAccessibilityLabel:@"Shared script functions and mod load order"];
    launcher.modPatchOutline = patches;
    NSScrollView* patchScroll = [NSScrollView new];
    patchScroll.documentView = patches;
    patchScroll.hasVerticalScroller = YES;
    patchScroll.autohidesScrollers = YES;
    patchScroll.drawsBackground = NO;
    for (NSTableView* table in @[allFiles, launcher.modDetailsOutline, patches])
    {
        table.usesAlternatingRowBackgroundColors = NO;
        table.backgroundColor = NSColor.controlBackgroundColor;
        table.enclosingScrollView.backgroundColor = NSColor.controlBackgroundColor;
    }
    self.patchOutlineRows = @[];
    self.patchEmptyLabel = [NSTextField labelWithString:@"No shared script functions."];
    self.patchEmptyLabel.textColor = NSColor.secondaryLabelColor;
    self.patchEmptyLabel.alignment = NSTextAlignmentCenter;
    NSView* patchPane = [NSView new];
    for (NSView* child in @[patchScroll, self.patchEmptyLabel])
    {
        child.translatesAutoresizingMaskIntoConstraints = NO;
        [patchPane addSubview:child];
    }
    [NSLayoutConstraint activateConstraints:@[
        [patchScroll.leadingAnchor constraintEqualToAnchor:patchPane.leadingAnchor],
        [patchScroll.trailingAnchor constraintEqualToAnchor:patchPane.trailingAnchor],
        [patchScroll.topAnchor constraintEqualToAnchor:patchPane.topAnchor],
        [patchScroll.bottomAnchor constraintEqualToAnchor:patchPane.bottomAnchor],
        [self.patchEmptyLabel.leadingAnchor constraintEqualToAnchor:patchPane.leadingAnchor constant:12],
        [self.patchEmptyLabel.trailingAnchor constraintEqualToAnchor:patchPane.trailingAnchor constant:-12],
        [self.patchEmptyLabel.centerYAnchor constraintEqualToAnchor:patchPane.centerYAnchor],
    ]];
    NSTabViewItem* patchesTab = [[NSTabViewItem alloc] initWithIdentifier:@"patches"];
    patchesTab.label = @"Patches (0)"; patchesTab.view = patchPane; [tabs addTabViewItem:patchesTab];
    NSView* detailBody = [NSView new];
    tabs.translatesAutoresizingMaskIntoConstraints = NO;
    [detailBody addSubview:tabs];
    [NSLayoutConstraint activateConstraints:@[[tabs.leadingAnchor constraintEqualToAnchor:detailBody.leadingAnchor],
        [tabs.trailingAnchor constraintEqualToAnchor:detailBody.trailingAnchor],
        [tabs.topAnchor constraintEqualToAnchor:detailBody.topAnchor],
        [tabs.bottomAnchor constraintEqualToAnchor:detailBody.bottomAnchor]]];
    [detailBody setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationVertical];
    NSView* title = [launcher sectionHeader:launcher.modDetailsTitle];
    self.modDetailsNotes = [launcher detailLabel:@"" size:12 weight:NSFontWeightRegular];
    self.modDetailsNotes.textColor = NSColor.secondaryLabelColor;
    self.modDetailsNotes.hidden = YES;
    NSStackView* content = [launcher verticalStack];
    content.spacing = 6;
    for (NSView* view in @[self.modDetailsNotes, launcher.modDetailTabPicker, detailBody])
        [launcher addFullWidth:view toStack:content];
    content.hidden = YES;
    [content setHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationVertical];
    self.modDetailsContent = content;

    self.modDetailsSpacer = [NSView new];
    [self.modDetailsSpacer setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationVertical];
    NSStackView* pane = [NSStackView stackViewWithViews:@[title, content, self.modDetailsSpacer]];
    pane.orientation = NSUserInterfaceLayoutOrientationVertical;
    pane.alignment = NSLayoutAttributeLeading;
    pane.spacing = 6;
    pane.edgeInsets = NSEdgeInsetsMake(0, XRLauncherInspectorInset, 0, 0);
    for (NSView* view in @[title, content, self.modDetailsSpacer])
        [view.widthAnchor constraintEqualToAnchor:pane.widthAnchor constant:-XRLauncherInspectorInset].active = YES;
    [tabs setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationVertical];
    [tabs setContentCompressionResistancePriority:250 forOrientation:NSLayoutConstraintOrientationVertical];
    [pane setHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationVertical];
    pane.distribution = NSStackViewDistributionFill;
    [pane.widthAnchor constraintGreaterThanOrEqualToConstant:260].active = YES;
    // Details start open; a saved view decides afterwards.
    pane.hidden = NO;
    launcher.modDetailsShown = YES;
    launcher.modDetailsPane = pane;
    [launcher syncModDetailFonts];
    return pane;
}
- (void)modDetailTabChanged:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    [launcher.modDetailTabs selectTabViewItemAtIndex:launcher.modDetailTabPicker.selectedSegment];
}
- (void)syncModDetailFonts
{
    LauncherCoordinator* launcher = self.launcher;
    CGFloat size = launcher.modTextSize.selectedItem.tag ?: 13;
    launcher.modDetailsTitle.font = [NSFont systemFontOfSize:size weight:NSFontWeightSemibold];
    launcher.modDetailsSummary.font = launcher.modDetailsFooter.font = [NSFont systemFontOfSize:size];
    self.patchEmptyLabel.font = [NSFont systemFontOfSize:size];
    self.filesOutline.rowHeight = launcher.modDetailsOutline.rowHeight = launcher.modPatchOutline.rowHeight = size + 14;
    [self.filesOutline reloadData];
    [launcher.modDetailsOutline reloadData];
    [launcher updateModPatchOutline];
}
- (void)updateModPatchOutline
{
    LauncherCoordinator* launcher = self.launcher;
    NSInteger selectedRow = launcher.modPatchOutline.selectedRow;
    NSDictionary* selectedItem = selectedRow >= 0 ? [launcher.modPatchOutline itemAtRow:selectedRow] : nil;
    NSString* selectedFunction = [selectedItem[@"patchFunction"] boolValue] ? selectedItem[@"title"] : nil;
    NSMutableArray<NSDictionary*>* functions = [NSMutableArray new];
    for (NSDictionary* patch in launcher.modPatchRows)
    {
        NSArray* participants = patch[@"participants"];
        NSMutableArray<NSDictionary*>* children = [NSMutableArray new];
        for (NSUInteger i = 0; i < participants.count; ++i)
        {
            BOOL selected = [participants[i] isEqual:patch[@"selected"]];
            BOOL last = i + 1 == participants.count;
            [children addObject:@{@"title":participants[i], @"rank":@(i + 1),
                @"patchParticipant":@YES, @"selected":@(selected), @"last":@(last),
                @"lowest":@(i == 0)}];
        }
        [functions addObject:@{@"title":patch[@"function"] ?: @"Unknown function",
            @"count":@(participants.count), @"patchFunction":@YES, @"children":children}];
    }
    self.patchOutlineRows = functions;
    self.patchEmptyLabel.hidden = functions.count != 0;
    launcher.modPatchOutline.enclosingScrollView.hidden = functions.count == 0;
    self.updatingPatchOutline = YES;
    [launcher.modPatchOutline reloadData];
    if (functions.count)
    {
        NSDictionary* active = functions.firstObject;
        for (NSDictionary* function in functions)
            if ([function[@"title"] isEqual:selectedFunction]) { active = function; break; }
        [launcher.modPatchOutline expandItem:active];
        NSInteger row = [launcher.modPatchOutline rowForItem:active];
        if (row >= 0) [launcher.modPatchOutline selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
    }
    self.updatingPatchOutline = NO;
}
// Priority is one order, so a shared file always goes to the later (lower-listed) mod:
// peers below the selected mod override it (green), peers above are overridden (orange).
- (void)updateConflictHighlights
{
    LauncherCoordinator* launcher = self.launcher;
    NSMutableDictionary* highlights = [NSMutableDictionary new];
    NSInteger selected = [launcher modIndexForRow:launcher.modsTable.selectedRow];
    if (selected >= 0 && selected < (NSInteger)launcher.mods.count && [launcher.mods[selected][@"enabled"] boolValue])
    {
        NSSet* peers = [NSSet setWithArray:launcher.mods[selected][@"peers"] ?: @[]];
        for (NSUInteger i = 0; i < launcher.mods.count; ++i)
        {
            NSDictionary* mod = launcher.mods[i];
            if ((NSInteger)i == selected || [mod[@"separator"] boolValue] || ![mod[@"enabled"] boolValue] ||
                ![peers containsObject:mod[@"name"]])
                continue;
            highlights[mod[@"name"]] = (NSInteger)i > selected ? NSColor.systemGreenColor : NSColor.systemOrangeColor;
        }
    }
    launcher.modHighlights = highlights;
    [launcher.modsTable enumerateAvailableRowViewsUsingBlock:^(NSTableRowView* view, NSInteger row) {
        if ([view isKindOfClass:XRModTintRow.class])
        {
            ((XRModTintRow*)view).tint = highlights[[launcher modAtRow:row][@"name"]];
            view.needsDisplay = YES;
        }
    }];
    NSMutableArray* markers = [NSMutableArray new];
    NSUInteger shown = launcher.visibleModIndexes.count;
    for (NSUInteger r = 0; r < shown; ++r)
    {
        NSInteger index = [launcher.visibleModIndexes[r] integerValue];
        NSColor* color = index == selected && highlights.count ? NSColor.controlAccentColor : highlights[launcher.mods[index][@"name"]];
        if (color) [markers addObject:@[@((r + 0.5) / shown), color]];
    }
    launcher.modMarkers.markers = markers;
}
// Use the remembered pane width and keep at least 280 pt for the list.
- (void)applyModDetailsWidth
{
    LauncherCoordinator* launcher = self.launcher;
    NSSplitView* split = launcher.modSplit;
    if (!split || launcher.modDetailsPane.hidden) return;
    launcher.applyingModDetailsWidth = YES;
    [split layoutSubtreeIfNeeded];
    CGFloat total = NSWidth(split.bounds);
    CGFloat width = MAX(260, MIN(launcher.modDetailsWidth >= 260 ? launcher.modDetailsWidth : XRLauncherInspectorWidth, total - split.dividerThickness - 280));
    if (total > 0)
    {
        [split setPosition:total - width - split.dividerThickness ofDividerAtIndex:0];
        // Settle layout while still applying, so its resize notifications are not taken
        // for a user drag.
        [split.window.contentView layoutSubtreeIfNeeded];
    }
    launcher.applyingModDetailsWidth = NO;
}
// Measure manual Name adjustments against the configured list with Details closed.
- (CGFloat)modListFullWidth
{
    LauncherCoordinator* launcher = self.launcher;
    NSScrollView* scroll = launcher.modsTable.enclosingScrollView;
    CGFloat width = NSWidth(scroll.bounds);
    if (launcher.modSplit && !launcher.modDetailsPane.hidden) {
        NSView* list = launcher.modSplit.arrangedSubviews.firstObject;
        width += MAX(0, NSWidth(launcher.modSplit.bounds) - NSWidth(list.frame));
    }
    return mod_list_viewport_width(scroll, width);
}

- (CGFloat)unadjustedModNameWidth
{
    LauncherCoordinator* launcher = self.launcher;
    NSTableView* table = launcher.modsTable;
    CGFloat width = [self modListFullWidth];
    for (NSTableColumn* column in table.tableColumns) {
        if ([self.hiddenModColumns containsObject:column.identifier]) continue;
        width -= table.intercellSpacing.width;
        if (![column.identifier isEqual:@"name"])
            width -= (launcher.modColumnWidths[column.identifier] ?: @(column.width)).doubleValue;
    }
    return MAX([table tableColumnWithIdentifier:@"name"].minWidth, width);
}

// Set the minimum width of Enabled, Priority, Conflicts and Patches to the widest value
// they can show at the current text size, with the same 8pt insets as other text cells.
- (void)fitStatusColumns
{
    LauncherCoordinator* launcher = self.launcher;
    NSTableView* table = launcher.modsTable;
    CGFloat textSize = launcher.modTextSize.selectedItem.tag ?: 13;
    if (self.statusMetricsMods == launcher.mods && self.statusMetricsTextSize == textSize)
    {
        for (NSString* identifier in @[@"enabled", @"priority", @"conflicts", @"patches"])
            launcher.modColumnWidths[identifier] = @(MAX(self.statusColumnWidths[identifier].doubleValue,
                [table tableColumnWithIdentifier:identifier].minWidth));
        return;
    }
    self.statusMetricsMods = launcher.mods;
    self.statusMetricsTextSize = textSize;
    // Measure with the same label the cells use, so its own padding is included.
    NSTextField* label = [NSTextField labelWithString:@""];
    label.font = [NSFont systemFontOfSize:textSize];
    NSUInteger priorityDigits = 2, patchDigits = 1;
    for (NSDictionary* mod in launcher.mods)
    {
        priorityDigits = MAX(priorityDigits, [[mod[@"priority"] description] length]);
        patchDigits = MAX(patchDigits, [[mod[@"patches"] description] length]);
    }
    auto widest = [&](NSArray<NSString*>* values) {
        CGFloat width = 0;
        for (NSString* value in values) { label.stringValue = value; width = MAX(width, ceil(label.fittingSize.width)); }
        return width + 16;
    };
    auto digits = [](NSUInteger count) { return [@"" stringByPaddingToLength:count withString:@"0" startingAtIndex:0]; };
    NSDictionary<NSString*, NSNumber*>* widths = @{
        @"enabled":@(ceil([NSButton checkboxWithTitle:@"" target:nil action:nil].fittingSize.width) + 12),
        @"priority":@(widest(@[digits(priorityDigits), @"—"])),
        @"conflicts":@(widest(@[@"↑", @"↓", @"↕", @"⛔", @"!", @"—"])),
        @"patches":@(widest(@[digits(patchDigits), @"—"])),
    };
    for (NSString* identifier in widths)
    {
        const CGFloat minimum = MAX(widths[identifier].doubleValue, 24);
        [table tableColumnWithIdentifier:identifier].minWidth = minimum;
        launcher.modColumnWidths[identifier] = @(MAX(self.statusColumnWidths[identifier].doubleValue, minimum));
    }
}

// Status columns dragged back to their minimum return to following their content.
- (void)recordModColumnWidth:(NSTableColumn*)column
{
    LauncherCoordinator* launcher = self.launcher;
    launcher.modColumnWidths[column.identifier] = @(column.width);
    if (!status_mod_column(column.identifier)) return;
    if (column.width > column.minWidth + 0.5) self.statusColumnWidths[column.identifier] = @(column.width);
    else [self.statusColumnWidths removeObjectForKey:column.identifier];
}

- (NSDictionary<NSString*, NSNumber*>*)measuredContentColumnWidths
{
    LauncherCoordinator* launcher = self.launcher;
    NSTableView* table = launcher.modsTable;
    CGFloat textSize = launcher.modTextSize.selectedItem.tag ?: 13;
    if (self.contentMetricsMods == launcher.mods &&
        self.contentMetricsVisibleModIndexes == launcher.visibleModIndexes &&
        self.contentMetricsTextSize == textSize && self.contentColumnWidths)
        return self.contentColumnWidths;
    self.contentMetricsMods = launcher.mods;
    self.contentMetricsVisibleModIndexes = launcher.visibleModIndexes;
    self.contentMetricsTextSize = textSize;

    NSDictionary* cellAttrs = @{NSFontAttributeName: [NSFont systemFontOfSize:textSize]};
    NSDictionary* headerAttrs = @{NSFontAttributeName: [NSFont systemFontOfSize:NSFont.smallSystemFontSize weight:NSFontWeightMedium]};
    NSMutableDictionary<NSString*, NSNumber*>* widths = [NSMutableDictionary new];
    for (NSTableColumn* column in table.tableColumns)
    {
        CGFloat headerWidth = column.title.length ? ceil([column.title sizeWithAttributes:headerAttrs].width) + 20.0 : 0;
        CGFloat width = MAX(column.minWidth, headerWidth);
        if (status_mod_column(column.identifier))
        {
            widths[column.identifier] = @(MIN(column.maxWidth, width));
            continue;
        }
        for (NSNumber* visibleIndex in launcher.visibleModIndexes)
        {
            NSUInteger index = visibleIndex.unsignedIntegerValue;
            if (index >= launcher.mods.count) continue;
            NSDictionary* mod = launcher.mods[index];
            if ([mod[@"separator"] boolValue]) continue;
            NSString* text = nil;
            if ([column.identifier isEqual:@"name"])
            {
                if (![mod[@"enabled"] boolValue]) text = [mod[@"name"] stringByAppendingString:@" (disabled)"];
                else text = [mod[@"available"] boolValue] ? mod[@"name"] : [mod[@"name"] stringByAppendingString:@" (missing)"];
            }
            else if ([column.identifier isEqual:@"installationfile"])
            {
                if ([mod[@"symlink"] boolValue])
                    text = @"Symlinked";
                else
                {
                    NSString* raw = mod[@"metadata"][@"installationfile"];
                    if (raw.length)
                    {
                        NSString* filename = [raw stringByReplacingOccurrencesOfString:@"\\" withString:@"/"].lastPathComponent;
                        text = filename.length ? filename : @"—";
                    }
                    else
                        text = @"—";
                }
            }
            else
                text = mod[@"metadata"][column.identifier] ?: @"—";
            if (!text.length) continue;
            CGFloat textWidth = ceil([text sizeWithAttributes:cellAttrs].width) + 20.0;
            width = MAX(width, textWidth);
        }
        widths[column.identifier] = @(MIN(column.maxWidth, width));
    }
    self.contentColumnWidths = widths;
    return widths;
}

- (void)toggleFitColumnsToContents:(id)sender
{
    self.fitColumnsToContents = !self.fitColumnsToContents;
    self.fitColumnsMenuItem.state = self.fitColumnsToContents ? NSControlStateValueOn : NSControlStateValueOff;
    [self.launcher fitModColumns];
    [self.launcher saveModView];
}

- (void)fitModColumns
{
    LauncherCoordinator* launcher = self.launcher;
    NSTableView* table = launcher.modsTable;
    if (!launcher.modViewReady || launcher.fittingModColumns) return;
    launcher.fittingModColumns = YES;
    NSScrollView* scroll = table.enclosingScrollView;
    CGFloat available = mod_list_viewport_width(scroll, NSWidth(scroll.bounds));
    if (available <= 0) { launcher.fittingModColumns = NO; return; }
    [self fitStatusColumns];

    NSTableColumn* name = [table tableColumnWithIdentifier:@"name"];
    CGFloat spacing = table.intercellSpacing.width;
    NSMutableArray<NSTableColumn*>* visible = [NSMutableArray new];
    NSMutableDictionary<NSString*, NSNumber*>* fittedWidths = [NSMutableDictionary new];
    BOOL details = !launcher.modDetailsPane.hidden;
    BOOL fitContents = self.fitColumnsToContents;
    NSDictionary<NSString*, NSNumber*>* contentWidths = fitContents ? [self measuredContentColumnWidths] : nil;
    CGFloat preferredName = fitContents
        ? MAX(name.minWidth, MIN(name.maxWidth, contentWidths[@"name"].doubleValue))
        : MAX(name.minWidth, [self unadjustedModNameWidth] + launcher.modNameWidthOffset);
    CGFloat nameFloor = MAX(name.minWidth, 160);
    if (fitContents) nameFloor = MIN(nameFloor, preferredName);
    CGFloat minimum = 0;

    for (NSTableColumn* column in table.tableColumns) {
        if ([self.hiddenModColumns containsObject:column.identifier]) continue;
        [visible addObject:column];
        CGFloat preferred = column == name ? preferredName :
            MAX(column.minWidth, fitContents
                ? MIN(column.maxWidth, contentWidths[column.identifier].doubleValue)
                : launcher.modColumnWidths[column.identifier].doubleValue);
        if (details && status_mod_column(column.identifier)) preferred = column.minWidth;
        fittedWidths[column.identifier] = @(preferred);
        minimum += (column == name ? nameFloor : column.minWidth) + spacing;
    }

    // Visibility depends only on configured or content columns and their minimums.
    // Current fitted widths must not feed back into the next layout pass.
    if (details) {
        for (NSTableColumn* column in [[visible copy] reverseObjectEnumerator]) {
            if (minimum <= available) break;
            if (required_mod_column(column.identifier)) continue;
            [visible removeObjectIdenticalTo:column];
            minimum -= column.minWidth + spacing;
        }
        CGFloat otherWidth = 0;
        for (NSTableColumn* column in visible)
            if (column != name) otherWidth += fittedWidths[column.identifier].doubleValue + spacing;
        CGFloat nameWidth = MAX(nameFloor, MIN(preferredName, available - otherWidth - spacing));
        // The automatic Name column fills any space left after optional columns return.
        if (!fitContents && !self.modNameWidthCustomized && launcher.modNameWidthOffset == 0)
            nameWidth = MAX(nameFloor, available - otherWidth - spacing);
        fittedWidths[@"name"] = @(nameWidth);
        CGFloat excess = MAX(0, nameWidth + otherWidth + spacing - available);
        for (NSTableColumn* column in visible.reverseObjectEnumerator) {
            if (required_mod_column(column.identifier)) continue;
            CGFloat preferred = fittedWidths[column.identifier].doubleValue;
            CGFloat shrink = MIN(excess, preferred - column.minWidth);
            fittedWidths[column.identifier] = @(preferred - shrink);
            excess -= shrink;
        }
    }

    NSPoint origin = scroll.contentView.bounds.origin;
    [NSAnimationContext beginGrouping];
    NSAnimationContext.currentContext.duration = 0;
    NSAnimationContext.currentContext.allowsImplicitAnimation = NO;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    for (NSTableColumn* column in table.tableColumns) {
        BOOL hidden = ![visible containsObject:column];
        if (column.hidden != hidden) column.hidden = hidden;
        if (!hidden) {
            CGFloat fitted = fittedWidths[column.identifier].doubleValue;
            if (fabs(column.width - fitted) > 0.5) column.width = fitted;
        }
    }
    [scroll layoutSubtreeIfNeeded];
    [table layoutSubtreeIfNeeded];
    CGFloat contentWidth = 0;
    for (NSTableColumn* column in visible) contentWidth += column.width + spacing;
    origin.x = MAX(0, MIN(origin.x, contentWidth - available));
    if (!NSEqualPoints(origin, scroll.contentView.bounds.origin)) {
        [scroll.contentView scrollToPoint:origin];
        [scroll reflectScrolledClipView:scroll.contentView];
    }
    [table enumerateAvailableRowViewsUsingBlock:^(NSTableRowView* view, NSInteger row) {
        if ([view isKindOfClass:XRModSeparatorRow.class]) view.needsLayout = YES;
    }];
    [CATransaction commit];
    [NSAnimationContext endGrouping];
    launcher.fittingModColumns = NO;
}
- (void)scheduleModColumnFit
{
    if (self.modColumnFitPending || self.launcher.fittingModColumns) return;
    self.modColumnFitPending = YES;
    __weak ModlistPageController* weakSelf = self;
    CFRunLoopPerformBlock(CFRunLoopGetMain(), kCFRunLoopCommonModes, ^{
        ModlistPageController* strong = weakSelf;
        if (!strong) return;
        strong.modColumnFitPending = NO;
        [strong fitModColumns];
    });
}
- (void)modClipFrameChanged:(NSNotification*)notification
{
    [self scheduleModColumnFit];
}
- (void)modSplitResized:(NSNotification*)notification
{
    LauncherCoordinator* launcher = self.launcher;
    [self scheduleModColumnFit];
    if (launcher.modViewReady && launcher.modDetailsShown == launcher.modDetailsPane.hidden)
        [launcher modDetailsVisibilityChanged];
}
- (void)updateModDetailsButton
{
    LauncherCoordinator* launcher = self.launcher;
    BOOL shown = !launcher.modDetailsPane.hidden;
    [launcher updateInspectorToggleButton:launcher.modDetailsButton active:shown
        activeTooltip:@"Hide details" inactiveTooltip:@"Show details"];
}
- (void)toggleModDetails:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    [launcher setModDetailsVisible:launcher.modDetailsPane.hidden];
}
// Collapsing by double-click or dragging the divider to the edge goes through here too.
- (void)modDetailsVisibilityChanged
{
    LauncherCoordinator* launcher = self.launcher;
    launcher.modDetailsShown = !launcher.modDetailsPane.hidden;
    [launcher updateModDetailsButton];
    [launcher saveModView];
    [launcher updateModDetails];
}
// Called only while the divider is dragged: the one place a chosen width is recorded
// (layout passes and window resizes never change it). Saved once the drag settles.
- (CGFloat)splitView:(NSSplitView*)splitView constrainSplitPosition:(CGFloat)position ofSubviewAt:(NSInteger)index
{
    LauncherCoordinator* launcher = self.launcher;
    CGFloat total = NSWidth(splitView.bounds), thickness = splitView.dividerThickness;
    if (launcher.modDetailsPane.hidden || total <= 0) return position;
    CGFloat width = total - position - thickness;
    if (width < 260) return position; // dragging past the minimum collapses the pane
    width = MIN(width, total - thickness - 280);
    launcher.modDetailsWidth = width;
    [NSObject cancelPreviousPerformRequestsWithTarget:launcher selector:@selector(saveModView) object:nil];
    [launcher performSelector:@selector(saveModView) withObject:nil afterDelay:0.3];
    return total - width - thickness;
}
- (BOOL)splitView:(NSSplitView*)splitView canCollapseSubview:(NSView*)subview
{
    LauncherCoordinator* launcher = self.launcher;
    return subview == launcher.modDetailsPane;
}
- (BOOL)splitView:(NSSplitView*)splitView shouldCollapseSubview:(NSView*)subview forDoubleClickOnDividerAtIndex:(NSInteger)index
{
    LauncherCoordinator* launcher = self.launcher;
    return subview == launcher.modDetailsPane;
}
- (void)setModDetailsVisible:(BOOL)visible
{
    LauncherCoordinator* launcher = self.launcher;
    launcher.modDetailsPane.hidden = !visible;
    [launcher applyModDetailsWidth];
    [launcher.modSplit layoutSubtreeIfNeeded];
    [launcher fitModColumns];
    [launcher modDetailsVisibilityChanged];
    [launcher syncModDetailFonts];
}
// Groups overlapping game files by the other mod: what this mod overrides and what overrides it.
- (NSArray<NSDictionary*>*)detailTreeForFiles:(NSArray<NSDictionary*>*)files patches:(NSArray*)patches
                                     summary:(NSString**)summary
{
    LauncherCoordinator* launcher = self.launcher;
    NSMutableDictionary<NSString*, NSMutableArray*>* overrides = [NSMutableDictionary new];
    NSMutableDictionary<NSString*, NSMutableArray*>* overriddenBy = [NSMutableDictionary new];
    NSUInteger won = 0, lost = 0;
    for (NSDictionary* file in files)
    {
        if ([file[@"wins"] boolValue])
        {
            ++won;
            for (NSString* other in file[@"others"])
                [overrides[other] ?: (overrides[other] = [NSMutableArray new]) addObject:file];
        }
        else
        {
            ++lost;
            NSString* winner = file[@"winner"];
            [overriddenBy[winner] ?: (overriddenBy[winner] = [NSMutableArray new]) addObject:file];
        }
    }
    auto groups = ^NSArray*(NSDictionary<NSString*, NSMutableArray*>* byMod, BOOL wins) {
        NSArray* names = [byMod.allKeys sortedArrayUsingComparator:^NSComparisonResult(NSString* a, NSString* b) {
            NSUInteger x = byMod[a].count, y = byMod[b].count;
            return x != y ? (x > y ? NSOrderedAscending : NSOrderedDescending) : [a localizedStandardCompare:b];
        }];
        NSMutableArray* nodes = [NSMutableArray new];
        for (NSString* name in names)
        {
            NSMutableArray* children = [NSMutableArray new];
            for (NSDictionary* file in byMod[name])
            {
                BOOL identical = wins ? [file[@"identicalOthers"] containsObject:name]
                                      : [file[@"identicalWinner"] boolValue];
                [children addObject:@{
                    @"title": file[@"key"],
                    @"relative": file[@"relative"] ?: file[@"key"],
                    @"path": file[@"path"],
                    @"peer": name,
                    @"identical": @(identical)
                }];
            }
            [nodes addObject:@{@"title": [NSString stringWithFormat:@"%@ — %lu file%@", name, (unsigned long)children.count,
                                                                 children.count == 1 ? @"" : @"s"],
                               @"provider": name, @"children": children}];
        }
        return nodes;
    };
    NSMutableArray* tree = [NSMutableArray new];
    if (overrides.count)
        [tree addObject:@{@"title": @"Overrides (this mod wins)",
                          @"section": @YES, @"wins": @YES, @"children": groups(overrides, YES)}];
    if (overriddenBy.count)
        [tree addObject:@{@"title": @"Overridden by",
                          @"section": @YES, @"wins": @NO, @"children": groups(overriddenBy, NO)}];
    (void)won; (void)lost;
    if (summary) *summary = tree.count ? @"" : @"No overlapping game files.";
    (void)patches;
    return tree;
}
- (void)showModDetailTree:(NSArray*)tree
{
    self.conflictTree = tree;
    self.conflictSearch.enabled = self.conflictFilter.enabled = tree.count != 0;
    NSMutableSet* wins = [NSMutableSet new];
    NSMutableSet* losses = [NSMutableSet new];
    for (NSDictionary* section in tree)
        for (NSDictionary* group in section[@"children"])
            for (NSDictionary* file in group[@"children"])
                [([section[@"wins"] boolValue] ? wins : losses) addObject:file[@"title"]];
    NSArray* counts = @[@(wins.count + losses.count), @(wins.count), @(losses.count)];
    NSArray* titles = @[@"All", @"This mod wins", @"This mod loses"];
    for (NSUInteger i = 0; i < titles.count; ++i)
        [self.conflictFilter itemAtIndex:i].title = [NSString stringWithFormat:@"%@ (%@)", titles[i], counts[i]];
    if (tree.count)
        self.launcher.modDetailsSummary.stringValue = [NSString stringWithFormat:@"Wins %lu file%@ · Loses %lu file%@", (unsigned long)wins.count, wins.count == 1 ? @"" : @"s", (unsigned long)losses.count, losses.count == 1 ? @"" : @"s"];
    else self.launcher.modDetailsSummary.stringValue = @"No overlapping game files.";
    [self filterModConflicts:nil];
}
- (void)filterModConflicts:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSString* query = [self.conflictSearch.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    NSInteger filter = self.conflictFilter.indexOfSelectedItem;
    NSMutableArray* visible = [NSMutableArray new];
    for (NSDictionary* section in self.conflictTree)
    {
        BOOL wins = [section[@"wins"] boolValue];
        if ((filter == 1 && !wins) || (filter == 2 && wins)) continue;
        NSMutableArray* groups = [NSMutableArray new];
        for (NSDictionary* group in section[@"children"])
        {
            BOOL matchMod = !query.length || [group[@"provider"] localizedStandardContainsString:query];
            NSMutableArray* files = [NSMutableArray new];
            for (NSDictionary* file in group[@"children"])
                if (matchMod || [file[@"title"] localizedStandardContainsString:query]) [files addObject:file];
            if (!files.count) continue;
            NSMutableDictionary* filtered = [group mutableCopy];
            filtered[@"children"] = files;
            filtered[@"title"] = [NSString stringWithFormat:@"%@ — %lu file%@", group[@"provider"], (unsigned long)files.count, files.count == 1 ? @"" : @"s"];
            [groups addObject:filtered];
        }
        if (!groups.count) continue;
        NSMutableDictionary* filtered = [section mutableCopy];
        filtered[@"children"] = groups;
        [visible addObject:filtered];
    }
    self.conflictEmpty.hidden = visible.count != 0 || self.conflictTree.count == 0;
    launcher.modDetailTree = visible;
    launcher.modDetailsOutline.enclosingScrollView.hidden = visible.count == 0;
    [launcher.modDetailsOutline reloadData];
    for (NSDictionary* section in visible)
    {
        [launcher.modDetailsOutline expandItem:section];
        if (query.length)
            for (NSDictionary* group in section[@"children"]) [launcher.modDetailsOutline expandItem:group];
    }
}
- (void)updateModDetails
{
    LauncherCoordinator* launcher = self.launcher;
    if (launcher.modDetailsPane.hidden)
    {
        if (launcher.detailCancel) *launcher.detailCancel = true;
        return;
    }
    if (!self.pendingFileSelection && self.filesOutline.selectedRow >= 0) {
        self.pendingFileSelection = [self.filesOutline itemAtRow:self.filesOutline.selectedRow][@"relative"];
        self.pendingFileSelectionRoot = self.filesRoot;
    }
    if (launcher.detailCancel) *launcher.detailCancel = true;
    [launcher showModDetailTree:@[]];
    launcher.modPatchRows = @[];
    [launcher updateModPatchOutline];
    [launcher.modDetailTabPicker setLabel:@"Files (0)" forSegment:0];
    [launcher.modDetailTabPicker setLabel:@"Conflicts (0)" forSegment:1];
    self.filesTree = self.visibleFilesTree = @[];
    self.filesRoot = nil;
    self.fileSearchExpansion = nil;
    self.fileSearch.enabled = NO;
    [self.filesOutline reloadData];
    [launcher.modDetailTabPicker setLabel:@"Patches (0)" forSegment:2];
    NSInteger row = [launcher modIndexForRow:launcher.modsTable.selectedRow];
    if (row >= 0) self.browsingOverwrite = NO;
    BOOL showingOverwrite = self.browsingOverwrite;
    [launcher.modDetailTabPicker setEnabled:!showingOverwrite forSegment:1];
    [launcher.modDetailTabPicker setEnabled:!showingOverwrite forSegment:2];
    if (launcher.modDetailsPane.hidden || !launcher.modSession || (!showingOverwrite && (row < 0 || row >= (NSInteger)launcher.mods.count ||
        [launcher.mods[row][@"separator"] boolValue])))
    {
        self.modDetailsContent.hidden = YES;
        self.modDetailsSpacer.hidden = NO;
        self.modDetailsNotes.hidden = YES;
        launcher.modDetailsTitle.stringValue = @"Select a mod";
        launcher.modDetailsSummary.stringValue = @"Select a mod to see which game files it overrides and which mods override it.";
        launcher.modDetailsFooter.stringValue = @"";
        return;
    }
    NSDictionary* mod = showingOverwrite ? @{@"name":@"Overwrite", @"enabled":@NO, @"overwrite":@YES} : launcher.mods[row];
    launcher.modDetailsTitle.stringValue = mod[@"name"];
    NSString* notes = mod[@"metadata"][@"notes"];
    self.modDetailsNotes.stringValue = notes.length ? [@"Notes: " stringByAppendingString:notes] : @"";
    self.modDetailsNotes.hidden = !notes.length;
    self.modDetailsSpacer.hidden = YES;
    self.modDetailsContent.hidden = NO;
    launcher.modDetailsFooter.stringValue = @"";
    [self loadAllModFiles:mod];
    if (![mod[@"enabled"] boolValue])
    {
        [launcher showModDetailTree:@[]];
        launcher.modDetailsSummary.stringValue = @"Disabled — enable it to see its overlaps with other enabled mods.";
        return;
    }
    launcher.modDetailsSummary.stringValue = @"Checking game files…";
    auto token = launcher.detailCancel;
    auto layers = [launcher modLayers];
    auto cache = launcher.modSession->inventory;
    auto overwrite = launcher.modSession->document.installation().overwrite_directory;
    std::string base = InstallationService::working_directory().fileSystemRepresentation;
    auto ignore = [launcher ignoreVector];
    NSArray* patches = mod[@"patchTargets"] ?: @[];
    launcher.modPatchRows = patches;
    [launcher.modDetailTabPicker setLabel:[NSString stringWithFormat:@"Patches (%lu)", patches.count] forSegment:2];
    [launcher updateModPatchOutline];
    __weak LauncherCoordinator* weakSelf = launcher;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
      auto files = xr_mod::conflict_details(layers, row, overwrite, base, *token, cache, ignore);
      NSMutableArray* rows = [NSMutableArray new];
      for (auto& file : files)
      {
          NSMutableArray* others = [NSMutableArray new];
          for (auto& other : file.others) [others addObject:@(other.c_str())];
          NSMutableSet* identicalOthers = [NSMutableSet new];
          for (auto& peer : file.identical_others) [identicalOthers addObject:@(peer.c_str())];
          [rows addObject:@{
              @"key": @(file.key.c_str()),
              @"relative": @(file.relative.c_str()),
              @"path": @(file.path.c_str()),
              @"wins": @(file.wins),
              @"winner": @(file.winner.c_str()),
              @"identicalWinner": @(file.identical_to_winner),
              @"others": others,
              @"identicalOthers": identicalOthers
          }];
      }
      dispatch_async(dispatch_get_main_queue(), ^{
        LauncherCoordinator* strong = weakSelf;
        if (!strong || *token) return;
        NSString* summary = nil;
        NSArray* tree = [strong detailTreeForFiles:rows patches:patches summary:&summary];
        strong.modDetailsSummary.stringValue = summary;
        [strong.modDetailTabPicker setLabel:[NSString stringWithFormat:@"Conflicts (%lu)", rows.count] forSegment:1];
        [strong showModDetailTree:tree];
      });
    });
}
- (NSInteger)outlineView:(NSOutlineView*)outlineView numberOfChildrenOfItem:(id)item
{
    LauncherCoordinator* launcher = self.launcher;
    if (outlineView == launcher.modPatchOutline)
        return item ? [item[@"children"] count] : self.patchOutlineRows.count;
    return (NSInteger)(item ? [item[@"children"] count] : (outlineView == self.filesOutline ? self.visibleFilesTree.count : launcher.modDetailTree.count));
}
- (id)outlineView:(NSOutlineView*)outlineView child:(NSInteger)index ofItem:(id)item
{
    LauncherCoordinator* launcher = self.launcher;
    if (outlineView == launcher.modPatchOutline)
        return item ? item[@"children"][index] : self.patchOutlineRows[index];
    return item ? item[@"children"][index] : (outlineView == self.filesOutline ? self.visibleFilesTree[index] : launcher.modDetailTree[index]);
}
- (BOOL)outlineView:(NSOutlineView*)outlineView isItemExpandable:(id)item
{
    return [item[@"children"] count] > 0;
}
- (NSTableRowView*)outlineView:(NSOutlineView*)outlineView rowViewForItem:(id)item
{
    if (outlineView != self.launcher.modPatchOutline) return nil;
    XRPatchLayerRow* row = [XRPatchLayerRow new];
    row.showsLayerTint = [item[@"patchParticipant"] boolValue] && [item[@"selected"] boolValue];
    return row;
}
- (NSView*)outlineView:(NSOutlineView*)outlineView viewForTableColumn:(NSTableColumn*)column item:(id)item
{
    LauncherCoordinator* launcher = self.launcher;
    if (outlineView == launcher.modPatchOutline)
    {
        BOOL function = [item[@"patchFunction"] boolValue];
        NSTableCellView* cell = [NSTableCellView new];
        NSString* title = item[@"title"] ?: @"";
        if (!function)
            title = [NSString stringWithFormat:@"%lu  %@", [item[@"rank"] unsignedIntegerValue], title];
        NSTextField* text = [NSTextField labelWithString:title];
        text.translatesAutoresizingMaskIntoConstraints = NO;
        text.lineBreakMode = NSLineBreakByTruncatingMiddle;
        text.font = [NSFont systemFontOfSize:launcher.modTextSize.selectedItem.tag
            weight:function ? NSFontWeightSemibold : NSFontWeightRegular];
        text.toolTip = item[@"title"];
        if (!function)
        {
            NSMutableArray<NSString*>* traits = [NSMutableArray new];
            if ([item[@"lowest"] boolValue]) [traits addObject:@"lowest priority"];
            if ([item[@"selected"] boolValue]) [traits addObject:@"selected mod"];
            if ([item[@"last"] boolValue]) [traits addObject:@"last loaded"];
            text.accessibilityLabel = [NSString stringWithFormat:@"%lu, %@%@",
                [item[@"rank"] unsignedIntegerValue], item[@"title"],
                traits.count ? [@", " stringByAppendingString:[traits componentsJoinedByString:@", "]] : @""];
        }
        cell.textField = text;
        [cell addSubview:text];
        if ([column.identifier isEqual:@"count"])
        {
            NSMutableArray<NSString*>* statuses = [NSMutableArray new];
            if ([item[@"lowest"] boolValue]) [statuses addObject:@"Lowest priority"];
            if ([item[@"selected"] boolValue]) [statuses addObject:@"Selected"];
            if ([item[@"last"] boolValue]) [statuses addObject:@"Last loaded"];
            text.stringValue = function ? [NSString stringWithFormat:@"%lu", [item[@"count"] unsignedIntegerValue]] :
                [statuses componentsJoinedByString:@" · "];
            text.alignment = NSTextAlignmentRight;
            if (!function)
            {
                text.font = [NSFont systemFontOfSize:MAX(10.0, launcher.modTextSize.selectedItem.tag - 2)
                    weight:NSFontWeightMedium];
                text.textColor = [item[@"selected"] boolValue] ? NSColor.controlAccentColor : NSColor.secondaryLabelColor;
                text.toolTip = text.stringValue;
            }
            [NSLayoutConstraint activateConstraints:@[
                [text.leadingAnchor constraintEqualToAnchor:cell.leadingAnchor constant:6],
                [text.trailingAnchor constraintEqualToAnchor:cell.trailingAnchor constant:-8],
                [text.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor]]];
            return cell;
        }
        [NSLayoutConstraint activateConstraints:@[
            [text.leadingAnchor constraintEqualToAnchor:cell.leadingAnchor constant:4],
            [text.trailingAnchor constraintEqualToAnchor:cell.trailingAnchor constant:-4],
            [text.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor]]];
        return cell;
    }
    BOOL isFiles = outlineView == self.filesOutline;
    NSTableCellView* cell = [NSTableCellView new];
    NSTextField* text = [NSTextField labelWithString:item[@"title"]];
    text.translatesAutoresizingMaskIntoConstraints = NO;
    text.lineBreakMode = NSLineBreakByTruncatingMiddle;
    NSString* relative = item[@"relative"];
    BOOL folder = isFiles && relative && item[@"children"];
    BOOL hidden = isFiles && ([relative.lowercaseString hasSuffix:@".mohidden"] ||
        (relative && [relative rangeOfString:@".mohidden/" options:NSCaseInsensitiveSearch].location != NSNotFound));
    BOOL identical = !isFiles && [item[@"identical"] boolValue];
    if (!isFiles && item[@"path"])
    {
        text.toolTip = identical
            ? [NSString stringWithFormat:@"%@ — Identical to %@", relative ?: item[@"title"], item[@"peer"] ?: @"other mod"]
            : (item[@"path"] ?: item[@"title"]);
    }
    else
        text.toolTip = relative ?: item[@"path"] ?: item[@"title"];
    text.font = [NSFont systemFontOfSize:launcher.modTextSize.selectedItem.tag
        weight:folder || [item[@"section"] boolValue] ? NSFontWeightSemibold : NSFontWeightRegular];
    text.selectable = !isFiles;
    if (hidden || (!isFiles && item[@"path"]))
        text.textColor = NSColor.secondaryLabelColor;
    if (hidden) text.accessibilityLabel = [item[@"title"] stringByAppendingString:@", hidden from the game"];
    else if (identical) text.accessibilityLabel = [NSString stringWithFormat:@"%@, identical to %@", item[@"title"], item[@"peer"] ?: @"other mod"];
    cell.textField = text;
    cell.toolTip = text.toolTip;
    [cell addSubview:text];
    NSLayoutXAxisAnchor* leading = cell.leadingAnchor;
    if (isFiles && relative)
    {
        NSString* symbol = [item[@"linked"] boolValue] ? @"link" : (folder ? @"folder" : @"doc");
        NSImageView* icon = [NSImageView imageViewWithImage:[NSImage imageWithSystemSymbolName:symbol accessibilityDescription:nil]];
        icon.translatesAutoresizingMaskIntoConstraints = NO;
        icon.contentTintColor = NSColor.secondaryLabelColor;
        [cell addSubview:icon];
        [NSLayoutConstraint activateConstraints:@[
            [icon.leadingAnchor constraintEqualToAnchor:cell.leadingAnchor constant:2],
            [icon.widthAnchor constraintEqualToConstant:14],
            [icon.heightAnchor constraintEqualToConstant:14],
            [icon.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor],
        ]];
        leading = icon.trailingAnchor;
    }
    if (identical)
    {
        NSTextField* badge = [NSTextField labelWithString:@"Identical"];
        badge.font = [NSFont systemFontOfSize:MAX(10.0, (launcher.modTextSize.selectedItem.tag ?: 13) - 2) weight:NSFontWeightMedium];
        badge.textColor = NSColor.secondaryLabelColor;
        badge.translatesAutoresizingMaskIntoConstraints = NO;
        [badge setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
        [badge setContentCompressionResistancePriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
        [cell addSubview:badge];
        [NSLayoutConstraint activateConstraints:@[
            [text.leadingAnchor constraintEqualToAnchor:leading constant:2],
            [badge.leadingAnchor constraintGreaterThanOrEqualToAnchor:text.trailingAnchor constant:8],
            [badge.trailingAnchor constraintEqualToAnchor:cell.trailingAnchor constant:-6],
            [badge.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor],
            [text.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor],
        ]];
        return cell;
    }
    [NSLayoutConstraint activateConstraints:@[
        [text.leadingAnchor constraintEqualToAnchor:leading constant:(isFiles && relative) ? 5 : 2],
        [text.trailingAnchor constraintEqualToAnchor:cell.trailingAnchor constant:-4],
        [text.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor],
    ]];
    return cell;
}
- (BOOL)outlineView:(NSOutlineView*)outlineView shouldSelectItem:(id)item
{
    if (outlineView != self.launcher.modPatchOutline) return YES;
    return [item[@"patchFunction"] boolValue];
}
- (void)outlineViewSelectionDidChange:(NSNotification*)notification
{
    if (notification.object != self.launcher.modPatchOutline || self.updatingPatchOutline) return;
    NSOutlineView* outline = self.launcher.modPatchOutline;
    NSInteger row = outline.selectedRow;
    NSDictionary* item = row >= 0 ? [outline itemAtRow:row] : nil;
    if (![item[@"patchFunction"] boolValue]) return;
    for (NSDictionary* function in self.patchOutlineRows)
        if (function != item && [outline isItemExpanded:function]) [outline collapseItem:function];
    [outline expandItem:item];
}
- (void)outlineViewItemDidExpand:(NSNotification*)notification
{
    NSOutlineView* outline = notification.object;
    if (outline != self.launcher.modPatchOutline || self.updatingPatchOutline) return;
    NSDictionary* item = notification.userInfo[@"NSObject"];
    if (![item[@"patchFunction"] boolValue]) return;
    self.updatingPatchOutline = YES;
    for (NSDictionary* function in self.patchOutlineRows)
        if (function != item && [outline isItemExpanded:function]) [outline collapseItem:function];
    NSInteger row = [outline rowForItem:item];
    if (row >= 0) [outline selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
    self.updatingPatchOutline = NO;
}
- (NSDictionary*)selectedConflictItem
{
    NSOutlineView* outline = self.launcher.modDetailsOutline;
    NSInteger row = outline.clickedRow >= 0 ? outline.clickedRow : outline.selectedRow;
    return row >= 0 ? [outline itemAtRow:row] : nil;
}
- (void)revealModFile:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSDictionary* item = [self selectedConflictItem];
    NSString* path = item[@"path"];
    if (!path)
    {
        if (item[@"children"] && sender == launcher.modDetailsOutline)
            [launcher.modDetailsOutline isItemExpanded:item] ? [launcher.modDetailsOutline collapseItem:item] : [launcher.modDetailsOutline expandItem:item];
        return;
    }
    if (!path.length || ![NSFileManager.defaultManager fileExistsAtPath:path])
    {
        show_message(@"Finder", @"This file no longer exists. Refresh the mod list.");
        return;
    }
    [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[[NSURL fileURLWithPath:path]]];
}
static NSArray<NSDictionary*>* matching_file_nodes(NSArray<NSDictionary*>* nodes, NSString* query)
{
    NSMutableArray<NSDictionary*>* matches = [NSMutableArray new];
    for (NSDictionary* node in nodes)
    {
        NSString* relative = node[@"relative"];
        if (!relative || [relative localizedStandardContainsString:query])
        {
            [matches addObject:node];
            continue;
        }
        NSArray* children = matching_file_nodes(node[@"children"], query);
        if (children.count)
        {
            NSMutableDictionary* folder = [node mutableCopy];
            folder[@"children"] = children;
            folder[@"searchAncestor"] = @YES;
            [matches addObject:folder];
        }
    }
    return matches;
}
- (void)selectFilePath:(NSString*)path inNodes:(NSArray<NSDictionary*>*)nodes
{
    if (!path.length) return;
    for (NSDictionary* node in nodes)
    {
        NSString* relative = node[@"relative"];
        if ([path isEqual:relative])
        {
            NSInteger row = [self.filesOutline rowForItem:node];
            if (row >= 0)
            {
                [self.filesOutline selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
                [self.filesOutline scrollRowToVisible:row];
            }
            return;
        }
        if (relative && [path hasPrefix:[relative stringByAppendingString:@"/"]])
        {
            [self.filesOutline expandItem:node];
            [self selectFilePath:path inNodes:node[@"children"]];
            return;
        }
    }
}
- (void)filterModFiles:(id)sender
{
    NSOutlineView* outline = self.filesOutline;
    NSString* query = [self.fileSearch.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    NSString* selected = self.pendingFileSelection ?:
        (outline.selectedRow >= 0 ? [outline itemAtRow:outline.selectedRow][@"relative"] : nil);
    if (query.length && !self.fileSearchExpansion)
    {
        NSMutableSet<NSString*>* expanded = [NSMutableSet new];
        for (NSInteger row = 0; row < outline.numberOfRows; ++row)
        {
            NSDictionary* node = [outline itemAtRow:row];
            if (node[@"relative"] && [outline isItemExpanded:node]) [expanded addObject:node[@"relative"]];
        }
        self.fileSearchExpansion = expanded;
    }
    NSArray* matches = query.length ? matching_file_nodes(self.filesTree, query) : self.filesTree;
    self.visibleFilesTree = matches.count ? matches : @[@{@"title": query.length ? @"No matching files" : @"No files to display"}];
    [outline deselectAll:nil];
    [outline reloadData];
    if (!query.length && self.fileSearchExpansion)
        [outline collapseItem:nil collapseChildren:YES];
    for (NSInteger row = 0; row < outline.numberOfRows; ++row)
    {
        NSDictionary* node = [outline itemAtRow:row];
        if ([node[@"searchAncestor"] boolValue] ||
            (!query.length && node[@"relative"] && [self.fileSearchExpansion containsObject:node[@"relative"]]))
            [outline expandItem:node];
    }
    if (!query.length) self.fileSearchExpansion = nil;
    [self selectFilePath:selected inNodes:self.visibleFilesTree];
}
- (void)loadAllModFiles:(NSDictionary*)mod
{
    LauncherCoordinator* launcher = self.launcher;
    auto session = launcher.modSession;
    NSString* root = [mod[@"overwrite"] boolValue] ? @(session->document.installation().overwrite_directory.c_str()) :
        @((std::filesystem::path(session->document.installation().mods_directory) / [mod[@"name"] UTF8String]).c_str());
    if (![root isEqual:self.pendingFileSelectionRoot]) self.pendingFileSelection = nil;
    self.filesRoot = root;
    auto ignore = [launcher ignoreVector];
    auto token = std::make_shared<std::atomic_bool>(false);
    launcher.detailCancel = token;
    __weak ModlistPageController* weak = self;
    ModSessionService::begin_conflict_scan(ModSessionService::ConflictScanKind::detail);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        NSMutableArray* tree = [NSMutableArray new];
        NSMutableDictionary* directories = [NSMutableDictionary new];
        NSString* failure = nil; NSUInteger count = 0;
        try {
            std::error_code ec;
            const bool missingOverwrite = [mod[@"overwrite"] boolValue] &&
                !std::filesystem::exists(root.fileSystemRepresentation, ec) && !ec;
            auto entries = missingOverwrite ? std::vector<xr_mod::ModFile>{}
                : xr_mod::browse_mod_files(root.fileSystemRepresentation, *token, ignore);
            for (const auto& entry : entries) {
                NSString* relative = @(entry.relative.c_str());
                NSString* parent = relative.stringByDeletingLastPathComponent;
                NSMutableDictionary* node = [@{@"title": relative.lastPathComponent, @"relative": relative,
                    @"path": [root stringByAppendingPathComponent:relative], @"linked": @(entry.linked)} mutableCopy];
                if (entry.directory) { node[@"children"] = [NSMutableArray new]; directories[relative] = node; }
                else ++count;
                NSMutableArray* siblings = [parent isEqual:@""] ? tree : directories[parent][@"children"];
                [siblings addObject:node];
            }
        } catch (const std::exception& e) { failure = @(e.what()); }
        ModSessionService::end_conflict_scan(ModSessionService::ConflictScanKind::detail);
        dispatch_async(dispatch_get_main_queue(), ^{
            ModlistPageController* strong = weak;
            if (!strong || *token || strong.launcher.modSession != session || ![strong.filesRoot isEqual:root]) return;
            strong.filesTree = failure ? @[@{@"title": failure}] : tree;
            strong.fileSearch.enabled = !failure && tree.count > 0;
            [strong filterModFiles:nil];
            [strong.launcher.modDetailTabPicker setLabel:[NSString stringWithFormat:@"Files (%lu)", count] forSegment:0];
            strong.pendingFileSelection = nil;
        });
    });
}
- (NSDictionary*)selectedAllModFile
{
    NSInteger row = self.filesOutline.clickedRow >= 0 ? self.filesOutline.clickedRow : self.filesOutline.selectedRow;
    return row >= 0 ? [self.filesOutline itemAtRow:row] : nil;
}
- (void)revealAllModFile:(id)sender
{
    NSString* path = [self selectedAllModFile][@"path"] ?: self.filesRoot;
    if (path) [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[[NSURL fileURLWithPath:path]]];
}
- (void)viewTextForItem:(NSDictionary*)item
{
    NSString* path = item[@"path"]; if (!path) return;
    // Read bytes only: never ask Launch Services to open or execute a selected file.
    int fd = open(path.fileSystemRepresentation, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size > 2 * 1024 * 1024) {
        if (fd >= 0) close(fd); show_message(@"Text viewer", @"Choose a regular text file of at most 2 MiB."); return;
    }
    NSMutableData* data = [NSMutableData dataWithLength:(NSUInteger)st.st_size];
    size_t offset = 0;
    while (offset < data.length) { ssize_t n = read(fd, (char*)data.mutableBytes + offset, data.length - offset); if (n <= 0) break; offset += n; }
    close(fd);
    NSString* text = offset == data.length ? [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] : nil;
    if (!text && offset == data.length) text = [[NSString alloc] initWithData:data encoding:NSWindowsCP1251StringEncoding];
    if (!text || [text rangeOfString:[NSString stringWithFormat:@"%C", (unichar)0]].location != NSNotFound) {
        show_message(@"Text viewer", @"This file could not be read as text."); return;
    }
    NSAlert* viewer = [NSAlert new]; viewer.messageText = path.lastPathComponent;
    NSScrollView* scroll = [NSTextView scrollableTextView]; scroll.frame = NSMakeRect(0, 0, 700, 440);
    NSTextView* view = scroll.documentView; view.editable = NO; view.selectable = YES; view.string = text;
    view.font = [NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
    viewer.accessoryView = scroll; [viewer addButtonWithTitle:@"Close"]; [viewer addButtonWithTitle:@"Copy"]; [viewer addButtonWithTitle:@"Show in Finder"];
    for (;;) {
        auto response = [viewer runModal];
        if (response == NSAlertSecondButtonReturn) { [NSPasteboard.generalPasteboard clearContents]; [NSPasteboard.generalPasteboard setString:text forType:NSPasteboardTypeString]; }
        else if (response == NSAlertThirdButtonReturn)
            [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[[NSURL fileURLWithPath:path]]];
        else break;
    }
}
- (void)viewModText:(id)sender
{
    NSDictionary* item = [self selectedAllModFile];
    if (item[@"children"]) {
        [self.filesOutline isItemExpanded:item] ? [self.filesOutline collapseItem:item] : [self.filesOutline expandItem:item]; return;
    }
    [self viewTextForItem:item];
}
- (void)viewConflictModText:(id)sender
{
    [self viewTextForItem:[self selectedConflictItem]];
}
- (void)toggleHiddenForItem:(NSDictionary*)item
{
    LauncherCoordinator* launcher = self.launcher;
    if (self.browsingOverwrite || ![launcher modsEditable] || !item[@"relative"] || [item[@"linked"] boolValue]) return;
    NSString* relative = item[@"relative"];
    BOOL hidden = [relative.lastPathComponent.lowercaseString hasSuffix:@".mohidden"];
    NSAlert* confirm = [NSAlert new]; confirm.messageText = hidden ? @"Unhide this provider?" : @"Hide this provider?";
    confirm.informativeText = @"This changes shared mod files for every profile using this mod. Takes effect on the next game start.";
    [confirm addButtonWithTitle:hidden ? @"Unhide" : @"Hide"]; [confirm addButtonWithTitle:@"Cancel"];
    auto session = launcher.modSession; NSString* root = self.filesRoot;
    if ([confirm runModal] != NSAlertFirstButtonReturn || session != launcher.modSession || ![root isEqual:self.filesRoot]) return;
    std::string error; xr_mod::ProfileMutationLock guard(session->document, error);
    if (!guard.owns(session->document) || !session->document.unchanged(error) ||
        !xr_mod::set_mod_file_hidden(root.fileSystemRepresentation, relative.UTF8String, !hidden, error)) {
        show_message(@"File visibility", @(error.c_str())); return;
    }
    self.pendingFileSelectionRoot = root;
    self.pendingFileSelection = hidden ? [relative substringToIndex:relative.length-9] : [relative stringByAppendingString:@".mohidden"];
    xr_scan_cache::drop_listing(scanInstallation(launcher), *session->inventory, root.fileSystemRepresentation, true);
    [launcher updateModRows];
}
- (void)toggleModFileHidden:(id)sender { [self toggleHiddenForItem:[self selectedAllModFile]]; }
- (void)hideConflictModFile:(id)sender { [self toggleHiddenForItem:[self selectedConflictItem]]; }
- (void)renameSelectedModFile:(id)sender { [self editFileForItem:[self selectedAllModFile] trash:NO]; }
- (void)deleteSelectedModFile:(id)sender { [self editFileForItem:[self selectedAllModFile] trash:YES]; }
- (void)renameConflictModFile:(id)sender { [self editFileForItem:[self selectedConflictItem] trash:NO]; }
- (void)deleteConflictModFile:(id)sender { [self editFileForItem:[self selectedConflictItem] trash:YES]; }

- (void)editFileForItem:(NSDictionary*)item trash:(BOOL)trash
{
    LauncherCoordinator* launcher = self.launcher;
    NSString* relative = item[@"relative"];
    if (self.browsingOverwrite || ![launcher modsEditable] || !relative.length || [item[@"linked"] boolValue]) return;
    auto session = launcher.modSession;
    NSString* root = self.filesRoot;
    NSAlert* alert = [NSAlert new];
    alert.messageText = [NSString stringWithFormat:trash ? @"Delete “%@”?" : @"Rename “%@”?", relative.lastPathComponent];
    alert.informativeText = trash
        ? @"Moves the selected item to Trash. This affects all profiles using this mod."
        : @"This changes the path for all profiles using this mod.";
    NSTextField* nameField = nil;
    if (!trash) {
        nameField = [NSTextField textFieldWithString:relative.lastPathComponent];
        nameField.frame = NSMakeRect(0, 0, 360, 24);
        alert.accessoryView = nameField;
        alert.window.initialFirstResponder = nameField;
    }
    [alert addButtonWithTitle:trash ? @"Move to Trash" : @"Rename"];
    [alert addButtonWithTitle:@"Cancel"];
    if ([alert runModal] != NSAlertFirstButtonReturn || session != launcher.modSession || ![root isEqual:self.filesRoot]) return;

    std::string error;
    xr_mod::ProfileMutationLock guard(session->document, error);
    if (!guard.owns(session->document) || !session->document.unchanged(error)) {
        show_message(trash ? @"Delete file" : @"Rename file", @(error.c_str()));
        return;
    }
    bool ok;
    if (trash) {
        ok = xr_mod::trash_mod_file(root.fileSystemRepresentation, relative.UTF8String, [launcher](const std::string& path) {
            return [launcher trashModAtPath:@(path.c_str()) error:nil];
        }, error);
    } else {
        ok = xr_mod::rename_mod_file(root.fileSystemRepresentation, relative.UTF8String, nameField.stringValue.UTF8String ?: "", error);
    }
    if (!ok) show_message(trash ? @"Delete file" : @"Rename file", @(error.c_str()));
    self.pendingFileSelectionRoot = root;
    NSString* parent = relative.stringByDeletingLastPathComponent;
    self.pendingFileSelection = ok && !trash ? [parent stringByAppendingPathComponent:nameField.stringValue]
        : (ok ? parent : relative);
    xr_scan_cache::drop_listing(scanInstallation(launcher), *session->inventory, root.fileSystemRepresentation, true);
    [launcher updateModRows];
}
- (NSString*)selectedConflictProvider
{
    NSOutlineView* outline = self.launcher.modDetailsOutline;
    NSInteger row = outline.clickedRow >= 0 ? outline.clickedRow : outline.selectedRow;
    NSDictionary* item = row >= 0 ? [outline itemAtRow:row] : nil;
    while (item && !item[@"provider"]) item = [outline parentForItem:item];
    return item[@"provider"];
}
- (void)goToProvider:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSString* name = [self selectedConflictProvider]; if (!name) return;
    if ([name isEqual:@"Overwrite"]) { [self showOverwriteFiles:nil]; return; }
    [self resetModFilters:nil];
    NSString* section = nil;
    for (NSDictionary* mod in launcher.mods) {
        if ([mod[@"separator"] boolValue]) section = mod[@"name"];
        else if ([mod[@"name"] isEqual:name]) { if (section) [launcher.collapsedSeparators removeObject:section]; break; }
    }
    [launcher filterMods:nil keepingSelection:@[name]];
    if (launcher.modsTable.selectedRow >= 0) [launcher.modsTable scrollRowToVisible:launcher.modsTable.selectedRow];
    [launcher updateModDetails];
}
- (NSInteger)contextModIndex:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSInteger row = [sender isKindOfClass:NSMenuItem.class] && launcher.modsTable.clickedRow >= 0
        ? launcher.modsTable.clickedRow : launcher.modsTable.selectedRow;
    return [launcher modIndexForRow:row];
}
- (BOOL)validateMenuItem:(NSMenuItem*)item
{
    LauncherCoordinator* launcher = self.launcher;
    if (item.action == @selector(goToProvider:)) {
        NSString* provider = [self selectedConflictProvider];
        if ([provider isEqual:@"Overwrite"]) return YES;
        for (NSDictionary* row in launcher.mods) if ([row[@"name"] isEqual:provider]) return YES;
        return NO;
    }
    if (item.action == @selector(revealModFile:) || item.action == @selector(viewConflictModText:))
        return [self selectedConflictItem][@"path"] != nil;
    if (item.action == @selector(hideConflictModFile:) ||
        item.action == @selector(renameConflictModFile:) || item.action == @selector(deleteConflictModFile:)) {
        NSDictionary* file = [self selectedConflictItem];
        std::error_code ec;
        return !self.browsingOverwrite && [launcher modsEditable] && self.filesRoot.length &&
            file[@"relative"] && file[@"path"] &&
            !std::filesystem::is_symlink(self.filesRoot.fileSystemRepresentation, ec) &&
            !std::filesystem::is_symlink([file[@"path"] fileSystemRepresentation], ec);
    }
    if (item.action == @selector(toggleFitColumnsToContents:)) {
        item.state = self.fitColumnsToContents ? NSControlStateValueOn : NSControlStateValueOff;
        return YES;
    }
    if (item.action == @selector(viewModText:) || item.action == @selector(revealAllModFile:))
        return [self selectedAllModFile][@"path"] != nil;
    if (item.action == @selector(toggleModFileHidden:) ||
        item.action == @selector(renameSelectedModFile:) || item.action == @selector(deleteSelectedModFile:)) {
        NSDictionary* file = [self selectedAllModFile];
        std::error_code ec;
        return !self.browsingOverwrite && [launcher modsEditable] && self.filesRoot.length && file[@"relative"] && ![file[@"linked"] boolValue] &&
            !std::filesystem::is_symlink(self.filesRoot.fileSystemRepresentation, ec);
    }
    if (item.action == @selector(installMod:)) return [launcher modsEditable];
    NSInteger index = [launcher contextModIndex:item];
    NSDictionary* mod = index >= 0 ? launcher.mods[index] : nil;
    NSArray<NSString*>* names = [launcher contextModNames:item];
    if (item.action == @selector(installModToSeparator:))
        return [launcher modsEditable] && [mod[@"separator"] boolValue];

    if (item.action == @selector(setContextModsEnabled:))
    {
        if (item.menu == self.modContextMenu) item.tag = ![mod[@"enabled"] boolValue];
        NSString* action = item.tag != 0 ? @"Enable" : @"Disable";
        if (names.count > 1) item.title = [NSString stringWithFormat:@"%@ %lu Mods", action, (unsigned long)names.count];
        else item.title = action;
        return [launcher modsEditable] && names.count > 0;
    }
    if (item.action == @selector(openModFolder:))
    {
        if (names.count > 1) item.title = [NSString stringWithFormat:@"Open %lu Folders in Finder", (unsigned long)names.count];
        else item.title = @"Open in Finder";
        return names.count > 0;
    }
    if (item.action == @selector(newSeparator:)) return [launcher modsEditable];
    if (item.action == @selector(renameMod:)) return [launcher modsEditable] && mod != nil;
    if (item.action == @selector(editSeparatorColor:)) return [mod[@"separator"] boolValue];
    if (item.action == @selector(sendModsToSeparator:))
    {
        if (item.hasSubmenu)
        {
            if (names.count > 1) item.title = [NSString stringWithFormat:@"Send %lu Mods to Separator", (unsigned long)names.count];
            else item.title = @"Send to Separator";
        }
        return [launcher modsEditable] && names.count > 0;
    }
    if (item.action == @selector(setModPriority:))
        return [launcher modsEditable] && names.count > 0;
    if (item.action == @selector(deleteMod:))
    {
        if (names.count > 1) item.title = [NSString stringWithFormat:@"Delete %lu Mods…", (unsigned long)names.count];
        else item.title = @"Delete…";
        return [launcher modsEditable] && (names.count > 0 || [mod[@"separator"] boolValue]);
    }
    if (item.action == @selector(duplicateMod:))
        return [launcher modsEditable] && names.count == 1 && [mod[@"available"] boolValue];
    if (item.action == @selector(installNewModVersion:) || item.action == @selector(restorePreviousModVersion:)) {
        if (![launcher modsEditable] || names.count != 1 || !mod || [mod[@"separator"] boolValue]) return NO;
        auto mods = launcher.modSession->document.installation().mods_directory;
        std::error_code ec;
        if (std::filesystem::is_symlink(std::filesystem::path(mods) / [mod[@"name"] UTF8String], ec)) return NO;
        return item.action == @selector(installNewModVersion:) || xr_mod::has_previous_mod_version(mods, [mod[@"name"] UTF8String]);
    }
    if (item.action == @selector(reinstallMod:))
        return [launcher modsEditable] && mod && ![mod[@"separator"] boolValue] && ![mod[@"unlisted"] boolValue];
    return YES;
}
- (NSArray<NSString*>*)contextModNames:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSInteger index = [launcher contextModIndex:sender];
    if (index < 0 || [launcher.mods[index][@"separator"] boolValue] || [launcher.mods[index][@"unlisted"] boolValue]) return @[];
    NSString* clicked = launcher.mods[index][@"name"];
    NSArray* selected = [launcher selectedModNames];
    if (![selected containsObject:clicked]) return @[clicked];
    NSMutableArray* valid = [NSMutableArray new];
    for (NSString* name in selected)
    {
        for (NSDictionary* mod in launcher.mods)
        {
            if ([mod[@"name"] isEqual:name])
            {
                if (![mod[@"separator"] boolValue] && ![mod[@"unlisted"] boolValue])
                    [valid addObject:name];
                break;
            }
        }
    }
    return valid;
}
- (void)setContextModsEnabled:(NSMenuItem*)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSArray<NSString*>* names = [launcher contextModNames:sender];
    if (!names.count || ![launcher checkModOrganizationTarget]) return;
    NSSet* wanted = [NSSet setWithArray:names];
    const auto rows = launcher.modSession->document.rows();
    std::string error;
    for (size_t i = 0; i < rows.size(); ++i)
        if (!rows[i].separator && [wanted containsObject:@(rows[i].name.c_str())] && rows[i].enabled != (sender.tag != 0))
            if (!launcher.modSession->document.toggle(i, error))
            { show_message(@"Mods", @(error.c_str())); [launcher refreshMods:nil]; return; }
    if ([launcher commitModEdits]) [launcher filterMods:nil keepingSelection:names];
}

- (void)menuNeedsUpdate:(NSMenu*)menu
{
    NSPopUpButton* profiles = (NSPopUpButton*)self.launcher.controls[@"DARWIN_MO2_PROFILE"];
    if (menu == profiles.menu)
    {
        [menu itemWithTag:XRNewModProfileItemTag].enabled = [self canCreateModProfile];
        return;
    }
    if (menu == self.modContextMenu) {
        NSInteger row = self.launcher.modsTable.clickedRow;
        NSInteger index = [self.launcher modIndexForRow:row];
        NSDictionary* mod = index >= 0 ? self.launcher.mods[index] : nil;
        BOOL separator = [mod[@"separator"] boolValue];
        for (NSMenuItem* item in menu.itemArray) {
            SEL action = item.action;
            BOOL separatorOnly = action == @selector(installModToSeparator:) || action == @selector(editSeparatorColor:) ||
                action == @selector(collapseAllSeparators:) || action == @selector(expandAllSeparators:) ||
                (item.isSeparatorItem && item.tag == 1);
            BOOL sharedAction = action == @selector(renameMod:) || action == @selector(deleteMod:);
            item.hidden = !mod || (separator ? !(separatorOnly || sharedAction) : separatorOnly);
            if (action == @selector(setContextModsEnabled:)) item.tag = ![mod[@"enabled"] boolValue];
        }
        return;
    }

    LauncherCoordinator* launcher = self.launcher;
    if (![menu.title isEqual:@"Send to Separator"]) return;
    [menu removeAllItems];
    if (launcher.modSession)
        for (const auto& row : launcher.modSession->document.rows()) if (row.separator)
        {
            NSString* name = @(row.name.c_str());
            NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:[launcher separatorTitle:@{@"name":name}]
                action:@selector(sendModsToSeparator:) keyEquivalent:@""];
            item.target = launcher; item.representedObject = name;
            [menu addItem:item];
        }
    if (!menu.numberOfItems)
    {
        NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:@"No separators" action:nil keyEquivalent:@""];
        item.enabled = NO; [menu addItem:item];
    }
}
- (BOOL)moveModNames:(NSArray<NSString*>*)names before:(size_t)before
{
    return [self moveModNames:names before:before keepingSelection:names];
}
- (BOOL)moveModNames:(NSArray<NSString*>*)names before:(size_t)before keepingSelection:(NSArray<NSString*>*)selectionNames
{
    LauncherCoordinator* launcher = self.launcher;
    if (!names.count || ![launcher checkModOrganizationTarget]) return NO;
    std::vector<size_t> indexes;
    const auto rows = launcher.modSession->document.rows();
    NSSet* wanted = [NSSet setWithArray:names];
    for (size_t i = 0; i < rows.size(); ++i)
        if ([wanted containsObject:@(rows[i].name.c_str())]) indexes.push_back(i);
    std::string error;
    if (indexes.size() != names.count)
    { show_message(@"Mods", @"Selected mods changed. Refresh before moving them."); return NO; }
    if (!launcher.modSession->document.move_many(indexes, before, error))
    { show_message(@"Mods", @(error.c_str())); return NO; }
    if (![launcher commitModEdits]) return NO;
    [launcher filterMods:nil keepingSelection:selectionNames ?: names];
    if (launcher.modsTable.selectedRow >= 0) [launcher.modsTable scrollRowToVisible:launcher.modsTable.selectedRow];
    [launcher updateModDetails]; [launcher updateConflictHighlights];
    return YES;
}
- (void)sendModsToSeparator:(NSMenuItem*)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSArray* names = [launcher contextModNames:sender];
    if (!names.count || ![launcher checkModOrganizationTarget]) return;
    const auto rows = launcher.modSession->document.rows();
    size_t before = rows.size();
    bool found = false;
    for (size_t i = 0; i < rows.size(); ++i) if (rows[i].separator)
    {
        if (found) { before = i; break; }
        if ([sender.representedObject isEqual:@(rows[i].name.c_str())]) found = true;
    }
    if (!found) { show_message(@"Mods", @"Separator changed. Reopen the menu."); return; }
    if ([launcher moveModNames:names before:before])
    {
        [launcher.collapsedSeparators removeObject:sender.representedObject];
        [launcher saveModView];
        [launcher filterMods:nil keepingSelection:names];
    }
}
- (void)setModPriority:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSArray* names = [launcher contextModNames:sender];
    if (!names.count || ![launcher checkModOrganizationTarget]) return;
    const size_t count = launcher.modSession->document.rows().size();
    if (names.count > count) return;
    const size_t maximum = count - names.count + 1;
    NSData* snapshot = [launcher modDocumentSnapshot];
    NSString* profile = @(launcher.modSession->document.path().c_str());
    NSAlert* alert = [NSAlert new];
    alert.messageText = @"Set priority";
    alert.informativeText = [NSString stringWithFormat:@"First position for %lu selected mod(s): 1–%lu. Matches the Priority column; separators count as positions. Selection order and enable states stay intact.", names.count, maximum];
    NSInteger index = [launcher.mods indexOfObjectPassingTest:^BOOL(NSDictionary* mod, NSUInteger, BOOL*) {
        return [mod[@"name"] isEqual:names.firstObject];
    }];
    NSTextField* field = [NSTextField textFieldWithString:[NSString stringWithFormat:@"%lu", MIN((size_t)index + 1, maximum)]];
    field.frame = NSMakeRect(0, 0, 300, 26); alert.accessoryView = field;
    [field setAccessibilityLabel:@"Priority"];
    [alert addButtonWithTitle:@"Move"]; [alert addButtonWithTitle:@"Cancel"];
    alert.window.initialFirstResponder = field;
    if ([alert runModal] != NSAlertFirstButtonReturn || ![launcher checkModOrganizationTarget]) return;
    if (![snapshot isEqual:[launcher modDocumentSnapshot]] || ![profile isEqual:@(launcher.modSession->document.path().c_str())])
    { show_message(@"Set priority", @"Profile changed. Reopen Set Priority."); return; }
    NSScanner* scanner = [NSScanner scannerWithString:field.stringValue];
    NSInteger priority = 0;
    if (![scanner scanInteger:&priority] || !scanner.isAtEnd || priority < 1 || (size_t)priority > maximum)
    { show_message(@"Set priority", [NSString stringWithFormat:@"Enter a whole number from 1 to %lu.", maximum]); return; }
    NSSet* moving = [NSSet setWithArray:names];
    const auto rows = launcher.modSession->document.rows();
    size_t remaining = 0, before = rows.size();
    for (size_t i = 0; i < rows.size(); ++i)
        if (![moving containsObject:@(rows[i].name.c_str())] && remaining++ == (size_t)priority - 1)
        { before = i; break; }
    [launcher moveModNames:names before:before];
}
- (BOOL)checkModOrganizationTarget
{
    LauncherCoordinator* launcher = self.launcher;
    if (![launcher modsEditable] || ![launcher resolvePendingMods]) return NO;
    if (![launcher.modTargetFingerprint isEqual:[launcher modSelectionFingerprint]])
    {
        show_message(@"Mods", @"Mods folder or profile overrides changed externally. Reload before editing.");
        return NO;
    }
    return YES;
}
static NSColor* decode_meta_color(NSString* raw)
{
    if (!raw.length) return nil;
    if ([raw hasPrefix:@"#"] && raw.length == 7)
    {
        unsigned int hex = 0;
        NSScanner* scanner = [NSScanner scannerWithString:[raw substringFromIndex:1]];
        if ([scanner scanHexInt:&hex])
        {
            CGFloat r = ((hex >> 16) & 0xFF) / 255.0;
            CGFloat g = ((hex >> 8) & 0xFF) / 255.0;
            CGFloat b = (hex & 0xFF) / 255.0;
            return [NSColor colorWithSRGBRed:r green:g blue:b alpha:1.0];
        }
    }
    if ([raw hasPrefix:@"@Variant("] && [raw hasSuffix:@")"])
    {
        NSString* inner = [raw substringWithRange:NSMakeRange(9, raw.length - 10)];
        std::vector<uint8_t> bytes;
        NSUInteger len = inner.length;
        for (NSUInteger i = 0; i < len; )
        {
            unichar c = [inner characterAtIndex:i];
            if (c == '\\')
            {
                i++;
                if (i >= len) break;
                unichar next = [inner characterAtIndex:i];
                if (next == '0')
                {
                    bytes.push_back(0); i++;
                }
                else if (next == 'x' && i + 2 < len)
                {
                    NSString* hexStr = [inner substringWithRange:NSMakeRange(i + 1, 2)];
                    unsigned int byteVal = 0;
                    NSScanner* scan = [NSScanner scannerWithString:hexStr];
                    if ([scan scanHexInt:&byteVal]) bytes.push_back((uint8_t)byteVal);
                    i += 3;
                }
                else
                {
                    bytes.push_back((uint8_t)next); i++;
                }
            }
            else
            {
                bytes.push_back((uint8_t)c); i++;
            }
        }
        if (bytes.size() >= 13)
        {
            uint8_t spec = bytes[4];
            if (spec == 1) // Rgb
            {
                uint16_t r16 = ((uint16_t)bytes[7] << 8) | bytes[8];
                uint16_t g16 = ((uint16_t)bytes[9] << 8) | bytes[10];
                uint16_t b16 = ((uint16_t)bytes[11] << 8) | bytes[12];
                return [NSColor colorWithSRGBRed:(r16 / 65535.0) green:(g16 / 65535.0) blue:(b16 / 65535.0) alpha:1.0];
            }
        }
    }
    return nil;
}

static NSString* encode_qvariant_color(NSColor* color)
{
    if (!color) return nil;
    NSColor* rgb = [color colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    if (!rgb) return nil;
    uint8_t r8 = (uint8_t)std::clamp((int)std::round(rgb.redComponent * 255.0), 0, 255);
    uint8_t g8 = (uint8_t)std::clamp((int)std::round(rgb.greenComponent * 255.0), 0, 255);
    uint8_t b8 = (uint8_t)std::clamp((int)std::round(rgb.blueComponent * 255.0), 0, 255);
    char buf[128];
    snprintf(buf, sizeof(buf), "@Variant(\\0\\0\\0\\x43\\x01\\xff\\xff\\x%02x\\x%02x\\x%02x\\x%02x\\x%02x\\x%02x\\0\\0)",
             r8, r8, g8, g8, b8, b8);
    return [NSString stringWithUTF8String:buf];
}

- (NSString*)separatorColorKey:(NSString*)name
{
    LauncherCoordinator* launcher = self.launcher;
    if (!launcher.modSession || launcher.modSession->document.path().empty()) return nil;
    std::error_code error;
    auto root = std::filesystem::weakly_canonical(launcher.modSession->document.installation().mods_directory, error);
    return error ? nil : [@(root.c_str()) stringByAppendingPathComponent:name.lowercaseString];
}
- (NSColor*)separatorColor:(NSString*)name
{
    LauncherCoordinator* launcher = self.launcher;
    if (!name.length) return nil;
    if (launcher.modSession && !launcher.modSession->document.path().empty())
    {
        NSDictionary* meta = [launcher metadataForMod:@{@"name": name}];
        NSString* rawColor = meta[@"color"];
        NSColor* fromMeta = decode_meta_color(rawColor);
        if (fromMeta) return fromMeta;
    }
    NSString* key = [launcher separatorColorKey:name];
    NSArray* rgb = key ? launcher.separatorColors[key] : nil;
    if (rgb.count == 3)
    {
        NSColor* existingColor = [NSColor colorWithSRGBRed:[rgb[0] doubleValue] green:[rgb[1] doubleValue]
                                                      blue:[rgb[2] doubleValue] alpha:1];
        // Automatically persist previously saved preference color into meta.ini
        if (launcher.modSession && !launcher.modSession->document.path().empty())
        {
            auto modDir = std::filesystem::path(launcher.modSession->document.installation().mods_directory) / name.UTF8String;
            std::string err;
            xr_mod::set_mod_meta_color(modDir.string(), [encode_qvariant_color(existingColor) UTF8String], err);
            [launcher.modMetadataCache removeObjectForKey:@((modDir / "meta.ini").c_str())];
        }
        return existingColor;
    }
    return nil;
}
- (void)setSeparatorColor:(NSColor*)color forName:(NSString*)name
{
    LauncherCoordinator* launcher = self.launcher;
    NSString* key = [launcher separatorColorKey:name];
    if (!key) return;
    if (!launcher.separatorColors) launcher.separatorColors = [NSMutableDictionary new];
    NSColor* rgb = [color colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    if (rgb) launcher.separatorColors[key] = @[@(rgb.redComponent), @(rgb.greenComponent), @(rgb.blueComponent)];
    else [launcher.separatorColors removeObjectForKey:key];
    [launcher saveModView];

    if (launcher.modSession && !launcher.modSession->document.path().empty())
    {
        auto modDir = std::filesystem::path(launcher.modSession->document.installation().mods_directory) / name.UTF8String;
        std::string err;
        xr_mod::set_mod_meta_color(modDir.string(), color ? [encode_qvariant_color(color) UTF8String] : "", err);
        [launcher.modMetadataCache removeObjectForKey:@((modDir / "meta.ini").c_str())];
    }

    [launcher.modsTable reloadData];
}
- (NSColor*)displayedSeparatorColor:(NSString*)name
{
    if (self.colorEditActive && name.length && [name isEqual:self.colorEditSeparatorName])
        return self.colorEditPreviewColor;
    return [self.launcher separatorColor:name];
}
- (void)updateVisibleSeparatorRowTint:(NSColor*)color forName:(NSString*)name
{
    if (!name.length) return;
    [self.launcher.modsTable enumerateAvailableRowViewsUsingBlock:^(NSTableRowView* view, NSInteger) {
        if ([view isKindOfClass:XRModSeparatorRow.class] &&
            [((XRModSeparatorRow*)view).separatorName isEqual:name])
        {
            ((XRModSeparatorRow*)view).tint = color;
            view.needsLayout = YES;
            view.needsDisplay = YES;
        }
    }];
}
- (void)tearDownSeparatorColorPanel:(BOOL)closePanel
{
    if (self.colorPanelCloseObserver)
    {
        [NSNotificationCenter.defaultCenter removeObserver:self.colorPanelCloseObserver];
        self.colorPanelCloseObserver = nil;
    }
    NSColorPanel* panel = NSColorPanel.sharedColorPanel;
    panel.target = nil;
    panel.action = nil;
    panel.accessoryView = nil;
    self.colorEditActive = NO;
    self.colorEditSeparatorName = nil;
    self.colorEditSeparatorKey = nil;
    self.colorEditOriginalColor = nil;
    self.colorEditPreviewColor = nil;
    if (closePanel && panel.visible)
        [panel orderOut:nil];
}
- (NSView*)separatorColorPanelAccessoryView
{
    NSButton* reset = [NSButton buttonWithTitle:@"Reset" target:self action:@selector(resetSeparatorColorEdit:)];
    NSButton* cancel = [NSButton buttonWithTitle:@"Cancel" target:self action:@selector(cancelSeparatorColorEdit:)];
    cancel.keyEquivalent = @"\033";
    NSButton* save = [NSButton buttonWithTitle:@"Save" target:self action:@selector(saveSeparatorColorEdit:)];
    save.keyEquivalent = @"\r";
    reset.accessibilityIdentifier = @"separatorColorReset";
    cancel.accessibilityIdentifier = @"separatorColorCancel";
    save.accessibilityIdentifier = @"separatorColorSave";

    NSView* spacer = [NSView new];
    [spacer setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    NSStackView* bar = [NSStackView stackViewWithViews:@[reset, spacer, cancel, save]];
    bar.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    bar.alignment = NSLayoutAttributeCenterY;
    bar.spacing = 8;
    bar.edgeInsets = NSEdgeInsetsMake(8, 12, 8, 12);
    bar.translatesAutoresizingMaskIntoConstraints = NO;

    NSView* host = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 240, 40)];
    [host addSubview:bar];
    [NSLayoutConstraint activateConstraints:@[
        [bar.leadingAnchor constraintEqualToAnchor:host.leadingAnchor],
        [bar.trailingAnchor constraintEqualToAnchor:host.trailingAnchor],
        [bar.topAnchor constraintEqualToAnchor:host.topAnchor],
        [bar.bottomAnchor constraintEqualToAnchor:host.bottomAnchor],
    ]];
    NSSize size = bar.fittingSize;
    [host setFrameSize:NSMakeSize(MAX(240, size.width), MAX(40, size.height))];
    return host;
}
- (void)separatorColorPanelChanged:(NSColorPanel*)sender
{
    if (!self.colorEditActive) return;
    self.colorEditPreviewColor = sender.color;
    [self updateVisibleSeparatorRowTint:sender.color forName:self.colorEditSeparatorName];
}
- (void)saveSeparatorColorEdit:(id)sender
{
    if (!self.colorEditActive) return;
    LauncherCoordinator* launcher = self.launcher;
    NSString* name = self.colorEditSeparatorName;
    NSString* key = self.colorEditSeparatorKey;
    NSColor* previous = self.colorEditOriginalColor;
    NSColor* chosen = NSColorPanel.sharedColorPanel.color;
    [self tearDownSeparatorColorPanel:YES];
    if (!name.length || ![key isEqual:[launcher separatorColorKey:name]])
    {
        [launcher.modsTable reloadData];
        return;
    }
    [launcher setSeparatorColor:chosen forName:name];
    [self recordModHistory:[self colorEntry:previous name:name current:chosen]];
}
- (void)resetSeparatorColorEdit:(id)sender
{
    if (!self.colorEditActive) return;
    LauncherCoordinator* launcher = self.launcher;
    NSString* name = self.colorEditSeparatorName;
    NSString* key = self.colorEditSeparatorKey;
    NSColor* previous = self.colorEditOriginalColor;
    [self tearDownSeparatorColorPanel:YES];
    if (!name.length || ![key isEqual:[launcher separatorColorKey:name]])
    {
        [launcher.modsTable reloadData];
        return;
    }
    [launcher setSeparatorColor:nil forName:name];
    [self recordModHistory:[self colorEntry:previous name:name current:nil]];
}
- (void)revertSeparatorColorEditClosingPanel:(BOOL)closePanel
{
    if (!self.colorEditActive) return;
    NSString* name = self.colorEditSeparatorName;
    NSColor* original = self.colorEditOriginalColor;
    [self tearDownSeparatorColorPanel:closePanel];
    [self updateVisibleSeparatorRowTint:original forName:name];
}
- (void)cancelSeparatorColorEdit:(id)sender
{
    [self revertSeparatorColorEditClosingPanel:YES];
}
- (void)editSeparatorColor:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSInteger index = [launcher contextModIndex:sender];
    if (index < 0 || ![launcher.mods[index][@"separator"] boolValue]) return;
    NSString* name = launcher.mods[index][@"name"];
    NSString* key = [launcher separatorColorKey:name];
    if (!key.length) return;
    [self cancelSeparatorColorEdit:nil];

    NSColor* original = [launcher separatorColor:name];
    self.colorEditActive = YES;
    self.colorEditSeparatorName = name;
    self.colorEditSeparatorKey = key;
    self.colorEditOriginalColor = original;
    self.colorEditPreviewColor = original;

    NSColorPanel* panel = NSColorPanel.sharedColorPanel;
    panel.showsAlpha = NO;
    panel.continuous = YES;
    panel.title = [NSString stringWithFormat:@"Color — %@", [launcher separatorTitle:launcher.mods[index]]];
    panel.accessoryView = [self separatorColorPanelAccessoryView];
    panel.color = original ?: NSColor.systemGrayColor;
    panel.target = self;
    panel.action = @selector(separatorColorPanelChanged:);

    __weak ModlistPageController* weakSelf = self;
    self.colorPanelCloseObserver = [NSNotificationCenter.defaultCenter
        addObserverForName:NSWindowWillCloseNotification
                    object:panel
                     queue:NSOperationQueue.mainQueue
                usingBlock:^(NSNotification*) {
        ModlistPageController* strong = weakSelf;
        if (strong && strong.colorEditActive)
            [strong revertSeparatorColorEditClosingPanel:NO];
    }];

    [panel makeKeyAndOrderFront:nil];
}
- (XRModHistoryEntry*)colorEntry:(NSColor*)color name:(NSString*)name current:(NSColor*)current
{
    __weak ModlistPageController* weakSelf = self;
    return [self historyEntry:@"Separator Color" apply:^XRModHistoryEntry* {
        ModlistPageController* strong = weakSelf;
        LauncherCoordinator* launcher = strong.launcher;
        if (!launcher || ![launcher modsEditable]) return nil;
        for (const auto& row : launcher.modSession->document.rows())
            if (row.separator && row.name == name.UTF8String)
            {
                [launcher setSeparatorColor:color forName:name];
                return [strong colorEntry:current name:name current:color];
            }
        [launcher clearModHistory];
        return nil;
    }];
}
- (void)renameMod:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSInteger index = [launcher contextModIndex:sender];
    NSDictionary* mod = index >= 0 ? launcher.mods[index] : nil;
    if (!mod || ![launcher checkModOrganizationTarget]) return;
    NSString* name = mod[@"name"];
    BOOL separator = [mod[@"separator"] boolValue];
    NSAlert* alert = [NSAlert new];
    alert.messageText = separator ? @"Rename separator" : @"Rename mod";
    alert.informativeText = @"Renames the folder and updates the selected profile, preserving order and enable state. Other profiles are not changed.";
    NSTextField* field = [NSTextField textFieldWithString:separator ? [launcher separatorTitle:mod] : name];
    field.frame = NSMakeRect(0, 0, 360, 26); alert.accessoryView = field;
    [field setAccessibilityLabel:@"New name"];
    [alert addButtonWithTitle:@"Rename"]; [alert addButtonWithTitle:@"Cancel"];
    alert.window.initialFirstResponder = field;
    if ([alert runModal] != NSAlertFirstButtonReturn || ![launcher checkModOrganizationTarget]) return;
    NSString* replacement = separator ? [field.stringValue stringByAppendingString:@"_separator"] : field.stringValue;
    if (![self renameModFolder:name to:replacement separator:separator] || [name isEqual:replacement]) return;
    if (separator) [self recordModHistory:[self renameEntry:replacement to:name]];
    else [launcher clearModHistory];
}
- (XRModHistoryEntry*)renameEntry:(NSString*)name to:(NSString*)replacement
{
    __weak ModlistPageController* weakSelf = self;
    return [self historyEntry:@"Rename Separator" apply:^XRModHistoryEntry* {
        ModlistPageController* strong = weakSelf;
        if (![strong.launcher checkModOrganizationTarget] || ![strong renameModFolder:name to:replacement separator:YES]) return nil;
        return [strong renameEntry:replacement to:name];
    }];
}
- (BOOL)renameModFolder:(NSString*)name to:(NSString*)replacement separator:(BOOL)separator
{
    LauncherCoordinator* launcher = self.launcher;
    std::string error;
    xr_mod::ProfileMutationLock guard(launcher.modSession->document, error);
    if (!guard.owns(launcher.modSession->document) ||
        !launcher.modSession->document.rename_mod(name.UTF8String, replacement.UTF8String, guard, error))
    {
        show_message(@"Rename", @(error.c_str())); guard.release(); [launcher revertMods:nil]; return NO;
    }
    if (separator)
    {
        if ([launcher.collapsedSeparators containsObject:name])
        { [launcher.collapsedSeparators removeObject:name]; [launcher.collapsedSeparators addObject:replacement]; }
        NSColor* color = [launcher separatorColor:name];
        if (color) { [launcher setSeparatorColor:nil forName:name]; [launcher setSeparatorColor:color forName:replacement]; }
        if ([[NSUserDefaults.standardUserDefaults stringForKey:@"ModInstallSeparator"] isEqual:name])
            [NSUserDefaults.standardUserDefaults setObject:replacement forKey:@"ModInstallSeparator"];
    }
    auto renamedRoot = scanInstallation(launcher);
    auto renamedMods = launcher.modSession->document.installation().mods_directory;
    xr_scan_cache::drop_listing(renamedRoot, *launcher.modSession->inventory, (std::filesystem::path(renamedMods) / name.UTF8String).string(), true);
    xr_scan_cache::drop_listing(renamedRoot, *launcher.modSession->inventory, (std::filesystem::path(renamedMods) / replacement.UTF8String).string(), true);
    [launcher.modMetadataCache removeAllObjects];
    [launcher saveModView]; [launcher updateModRows];
    for (NSUInteger row = 0; row < launcher.visibleModIndexes.count; ++row)
        if ([[launcher modAtRow:row][@"name"] isEqual:replacement] && !separator)
            [launcher.modsTable selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
    return YES;
}
- (void)newSeparator:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSInteger index = [launcher contextModIndex:sender];
    NSString* before = index >= 0 ? launcher.mods[index][@"name"] : nil;
    if (![launcher checkModOrganizationTarget]) return;
    NSAlert* alert = [NSAlert new];
    alert.messageText = @"New separator";
    alert.informativeText = before ? @"Creates a separator before this row in the active profile." : @"Creates a separator at the end of the active profile.";
    NSTextField* field = [NSTextField textFieldWithString:@"New section"];
    field.frame = NSMakeRect(0, 0, 360, 26); alert.accessoryView = field;
    [field setAccessibilityLabel:@"Separator title"];
    [alert addButtonWithTitle:@"Create"]; [alert addButtonWithTitle:@"Cancel"];
    alert.window.initialFirstResponder = field;
    if ([alert runModal] != NSAlertFirstButtonReturn || ![launcher checkModOrganizationTarget]) return;
    auto rows = launcher.modSession->document.rows();
    size_t position = rows.size();
    for (size_t row = 0; before && row < rows.size(); ++row)
        if ([before isEqual:@(rows[row].name.c_str())]) { position = row; break; }
    if ([self createSeparator:field.stringValue at:position])
        [self recordModHistory:[self removeSeparatorEntry:field.stringValue at:position]];
}
- (BOOL)createSeparator:(NSString*)title at:(size_t)position
{
    LauncherCoordinator* launcher = self.launcher;
    std::string error;
    xr_mod::ProfileMutationLock guard(launcher.modSession->document, error);
    if (!guard.owns(launcher.modSession->document) ||
        !launcher.modSession->document.create_separator(title.UTF8String, MIN(position, launcher.modSession->document.rows().size()), guard, error))
    { show_message(@"New separator", @(error.c_str())); guard.release(); [launcher revertMods:nil]; return NO; }
    [launcher updateModRows];
    [launcher filterMods:nil keepingSelection:@[[title stringByAppendingString:@"_separator"]]];
    return YES;
}
- (XRModHistoryEntry*)removeSeparatorEntry:(NSString*)title at:(size_t)position
{
    __weak ModlistPageController* weakSelf = self;
    return [self historyEntry:@"New Separator" apply:^XRModHistoryEntry* {
        ModlistPageController* strong = weakSelf;
        return [strong removeCreatedSeparator:title] ? [strong createSeparatorEntry:title at:position] : nil;
    }];
}
- (XRModHistoryEntry*)createSeparatorEntry:(NSString*)title at:(size_t)position
{
    __weak ModlistPageController* weakSelf = self;
    return [self historyEntry:@"New Separator" apply:^XRModHistoryEntry* {
        ModlistPageController* strong = weakSelf;
        if (![strong.launcher checkModOrganizationTarget] || ![strong createSeparator:title at:position]) return nil;
        return [strong removeSeparatorEntry:title at:position];
    }];
}
// Undoing a new separator removes its row and moves the folder it created to the Trash.
- (BOOL)removeCreatedSeparator:(NSString*)title
{
    LauncherCoordinator* launcher = self.launcher;
    if (![launcher checkModOrganizationTarget]) return NO;
    NSString* name = [title stringByAppendingString:@"_separator"];
    auto& document = launcher.modSession->document;
    std::string error;
    xr_mod::ProfileMutationLock guard(document, error);
    if (!guard.owns(document) || !document.unchanged(error))
    { show_message(@"Undo", @(error.c_str())); return NO; }
    const auto rows = document.rows();
    size_t row = 0;
    while (row < rows.size() && !(rows[row].separator && rows[row].name == name.UTF8String)) ++row;
    if (row == rows.size())
    { show_message(@"Undo", @"The separator is no longer listed. Undo history was cleared."); [launcher clearModHistory]; return NO; }
    if (!document.remove(row, error) || !document.save(error, &guard))
    { show_message(@"Undo", @(error.c_str())); guard.release(); [launcher revertMods:nil]; return NO; }
    guard.release();
    [launcher.collapsedSeparators removeObject:name];
    NSString* folder = @((std::filesystem::path(document.installation().mods_directory) / name.UTF8String).c_str());
    NSError* trashError = nil;
    if ([NSFileManager.defaultManager fileExistsAtPath:folder] && ![launcher trashModAtPath:folder error:&trashError])
    {
        show_message(@"Undo", [NSString stringWithFormat:@"The separator was removed, but its folder could not be moved to the Trash: %@", trashError.localizedDescription ?: @""]);
        [launcher clearModHistory];
    }
    [launcher updateModRows];
    return YES;
}
- (BOOL)trashModAtPath:(NSString*)path error:(NSError**)error
{
    return [NSFileManager.defaultManager trashItemAtURL:[NSURL fileURLWithPath:path] resultingItemURL:nil error:error];
}
// Moves the folder to Trash first, then removes the record from this profile only.
- (void)deleteMod:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    if (![launcher modsEditable]) return;
    NSInteger index = [launcher contextModIndex:sender];
    NSDictionary* mod = index >= 0 ? launcher.mods[index] : nil;
    if ([mod[@"separator"] boolValue])
    {
        NSString* name = mod[@"name"];
        if (![launcher resolvePendingMods] || ![launcher modsEditable]) return;
        NSAlert* confirm = [NSAlert new];
        confirm.messageText = [NSString stringWithFormat:@"Delete separator “%@”?", [launcher separatorTitle:mod]];
        confirm.informativeText = @"Removes this separator from the selected profile. Mods in its section and other profiles are kept.";
        [confirm addButtonWithTitle:@"Delete separator"];
        [confirm addButtonWithTitle:@"Cancel"];
        if ([confirm runModal] != NSAlertFirstButtonReturn) return;
        std::string error;
        xr_mod::ProfileMutationLock guard(launcher.modSession->document, error);
        if (!guard.owns(launcher.modSession->document) || !launcher.modSession->document.unchanged(error))
        { show_message(@"Delete separator", @(error.c_str())); return; }
        const auto rows = launcher.modSession->document.rows();
        for (size_t row = 0; row < rows.size(); ++row)
            if (rows[row].separator && rows[row].name == name.UTF8String)
            {
                if (!launcher.modSession->document.remove(row, error) ||
                    !launcher.modSession->document.save(error, &guard))
                {
                    show_message(@"Delete separator", @(error.c_str()));
                    guard.release();
                    [launcher revertMods:nil];
                    return;
                }
                [launcher.collapsedSeparators removeObject:name];
                [launcher clearModHistory];
                [launcher updateModRows];
                return;
            }
        return;
    }
    NSArray<NSString*>* names = [launcher contextModNames:sender];
    if (!names.count) return;
    if (![launcher resolvePendingMods] || ![launcher modsEditable]) return;

    auto installation = launcher.modSession->document.installation();
    std::string current = std::filesystem::path(launcher.modSession->document.path()).parent_path().filename().string();

    NSMutableArray<NSString*>* presentMods = [NSMutableArray new];
    NSMutableArray<NSString*>* otherProfiles = [NSMutableArray new];
    for (NSString* name in names)
    {
        auto folder = std::filesystem::path(installation.mods_directory) / name.UTF8String;
        std::error_code exists;
        if (std::filesystem::is_directory(folder, exists))
            [presentMods addObject:name];

        for (auto& profile : installation.profiles)
        {
            if (profile == current) continue;
            NSString* list = [NSString stringWithContentsOfFile:@((std::filesystem::path(installation.profiles_directory) / profile / "modlist.txt").c_str())
                                                       encoding:NSUTF8StringEncoding error:nil];
            for (NSString* raw in [list componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet])
            {
                NSString* line = [raw stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
                if (line.length > 1 && ([line hasPrefix:@"+"] || [line hasPrefix:@"-"]) &&
                    [[[line substringFromIndex:1] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet]
                        caseInsensitiveCompare:name] == NSOrderedSame)
                {
                    if (![otherProfiles containsObject:@(profile.c_str())])
                        [otherProfiles addObject:@(profile.c_str())];
                    break;
                }
            }
        }
    }

    NSAlert* confirm = [NSAlert new];
    if (names.count == 1)
    {
        confirm.messageText = [NSString stringWithFormat:@"Delete “%@”?", names.firstObject];
        NSMutableString* info = [NSMutableString stringWithString:presentMods.count ? @"The mod folder moves to the Trash. " : @"The mod folder is already missing. "];
        [info appendString:@"Its entry is removed from this profile. "];
        if (otherProfiles.count)
            [info appendFormat:@"Still listed in: %@. Those profiles keep a missing entry; disable it there before starting them.",
                               [otherProfiles componentsJoinedByString:@", "]];
        confirm.informativeText = info;
    }
    else
    {
        confirm.messageText = [NSString stringWithFormat:@"Delete %lu selected mods?", (unsigned long)names.count];
        NSMutableString* info = [NSMutableString stringWithFormat:@"%lu mod folder(s) will move to the Trash and will be removed from this profile. ", (unsigned long)presentMods.count];
        if (otherProfiles.count)
            [info appendFormat:@"Some mods are also listed in: %@.", [otherProfiles componentsJoinedByString:@", "]];
        confirm.informativeText = info;
    }
    [confirm addButtonWithTitle:@"Move to Trash"];
    [confirm addButtonWithTitle:@"Cancel"];
    confirm.alertStyle = NSAlertStyleWarning;
    if ([confirm runModal] != NSAlertFirstButtonReturn) return;

    std::string guardError;
    xr_mod::ProfileMutationLock guard(launcher.modSession->document, guardError);
    if (!guard.owns(launcher.modSession->document) || !launcher.modSession->document.unchanged(guardError))
    { show_message(@"Delete", @(guardError.c_str())); return; }

    NSMutableArray<NSString*>* trashErrors = [NSMutableArray new];
    for (NSString* name in presentMods)
    {
        auto folder = std::filesystem::path(installation.mods_directory) / name.UTF8String;
        NSError* err = nil;
        if (![launcher trashModAtPath:@(folder.c_str()) error:&err])
            [trashErrors addObject:[NSString stringWithFormat:@"%@: %@", name, err.localizedDescription ?: @""]];
        else {
            auto backup = std::filesystem::path(installation.mods_directory) / ".native-mod-backups" / name.UTF8String;
            if (std::filesystem::exists(backup) && ![launcher trashModAtPath:@(backup.c_str()) error:&err])
                [trashErrors addObject:[NSString stringWithFormat:@"%@ recovery snapshot: %@", name, err.localizedDescription ?: @""]];
        }
    }
    for (NSString* name in names) if (![presentMods containsObject:name]) {
        auto backup = std::filesystem::path(installation.mods_directory) / ".native-mod-backups" / name.UTF8String;
        NSError* err = nil;
        if (std::filesystem::exists(backup) && ![launcher trashModAtPath:@(backup.c_str()) error:&err])
            [trashErrors addObject:[NSString stringWithFormat:@"%@ recovery snapshot: %@", name, err.localizedDescription ?: @""]];
    }
    if (trashErrors.count)
    {
        show_message(@"Delete", [NSString stringWithFormat:@"Cannot move some mod(s) to Trash:\n%@\nProfile was not modified.",
                                                           [trashErrors componentsJoinedByString:@"\n"]]);
        return;
    }

    std::string error;
    for (NSString* name in names)
    {
        NSInteger profileRow = -1, n = 0;
        for (auto& r : launcher.modSession->document.rows())
        {
            if (r.name == name.UTF8String && !r.separator)
            {
                profileRow = n;
                break;
            }
            ++n;
        }
        if (profileRow >= 0)
        {
            launcher.modSession->document.remove(profileRow, error);
        }
    }
    if (!launcher.modSession->document.save(error, &guard))
    {
        std::string reopen;
        launcher.modSession->document.open(installation.instance, launcher.modSession->document.requested(), reopen);
        show_message(@"Delete", [NSString stringWithFormat:@"The folder(s) are in the Trash, but the profile could not be saved: %s", error.c_str()]);
    }
    [launcher clearModHistory];
    auto deletedRoot = scanInstallation(launcher);
    for (NSString* name in names)
        xr_scan_cache::drop_listing(deletedRoot, *launcher.modSession->inventory,
                                    (std::filesystem::path(installation.mods_directory) / name.UTF8String).string(), true);
    [launcher updateModRows];
}
- (NSString *)modSelectionFingerprint
{
    LauncherCoordinator* launcher = self.launcher;
    bool instancePresent = false, profilePresent = false;
    NSString *advancedInstance = RuntimeConfiguration::env_text_value(launcher.advanced.string, @"DARWIN_MO2_INSTANCE", &instancePresent);
    NSString *advancedProfile = RuntimeConfiguration::env_text_value(launcher.advanced.string, @"DARWIN_MO2_PROFILE", &profilePresent);
    return @[
        [launcher modOverrideForKey:@"DARWIN_MO2_INSTANCE"] ?: NSNull.null,
        [launcher modOverrideForKey:@"DARWIN_MO2_PROFILE"] ?: NSNull.null,
        instancePresent ? advancedInstance : (id)NSNull.null, profilePresent ? advancedProfile : (id)NSNull.null
    ]
        .description;
}

- (BOOL)canCreateModProfile
{
    LauncherCoordinator* launcher = self.launcher;
    if (launcher.modsProfileLocked || !launcher.modSession || launcher.modSession->busy)
        return NO;
    NSString* instance = [launcher valueOfControl:launcher.controls[@"DARWIN_MO2_INSTANCE"]];
    xr_mod::MO2Installation installation; std::string error;
    return instance.length && xr_mod::read_mo2_installation(instance.fileSystemRepresentation, installation, error);
}
- (void)newModProfile:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    if (![self canCreateModProfile] || ![launcher resolvePendingMods]) return;
    auto session = launcher.modSession;
    NSString* instance = [launcher valueOfControl:launcher.controls[@"DARWIN_MO2_INSTANCE"]];
    NSString* previous = [launcher valueOfControl:launcher.controls[@"DARWIN_MO2_PROFILE"]];
    NSString* fingerprint = [launcher modSelectionFingerprint];
    if (![fingerprint isEqual:launcher.modTargetFingerprint])
    { show_message(@"Profile", @"Mod library or profile overrides changed externally. Refresh before creating a profile."); return; }
    const BOOL hasSource = !session->document.path().empty();
    NSString* sourceName = hasSource ? @(std::filesystem::path(session->document.path()).parent_path().filename().c_str()) : @"";
    NSAlert* alert = [NSAlert new];
    alert.messageText = @"New profile";
    alert.informativeText = hasSource
        ? @"Creates a blank profile. Existing mod folders will be registered disabled; select Copy current profile to inherit its order, states and files."
        : @"Creates a blank profile. Existing mod folders will be registered disabled.";
    NSTextField* field = [NSTextField textFieldWithString:@"New profile"];
    field.frame = NSMakeRect(0, 0, 360, 26);
    [field.widthAnchor constraintEqualToConstant:360].active = YES;
    [field setAccessibilityLabel:@"Profile name"];
    NSButton* copy = [NSButton checkboxWithTitle:[NSString stringWithFormat:@"Copy current profile “%@”", sourceName]
                                         target:nil action:nil];
    copy.state = NSControlStateValueOff;
    NSStackView* accessory = [NSStackView stackViewWithViews:hasSource ? @[field, copy] : @[field]];
    accessory.orientation = NSUserInterfaceLayoutOrientationVertical;
    accessory.alignment = NSLayoutAttributeLeading;
    accessory.spacing = 8;
    const NSSize accessorySize = accessory.fittingSize;
    accessory.frame = NSMakeRect(0, 0, MAX(360, accessorySize.width), accessorySize.height);
    alert.accessoryView = accessory;
    [alert addButtonWithTitle:@"Create"]; [alert addButtonWithTitle:@"Cancel"];
    alert.window.initialFirstResponder = field;
    if ([alert runModal] != NSAlertFirstButtonReturn) return;
    if (session != launcher.modSession || ![self canCreateModProfile] ||
        ![fingerprint isEqual:[launcher modSelectionFingerprint]])
    { show_message(@"Profile", @"Mod library or profile changed. Refresh before creating a profile."); return; }
    std::string error;
    const std::string name(field.stringValue.UTF8String, [field.stringValue lengthOfBytesUsingEncoding:NSUTF8StringEncoding]);
    const xr_mod::ProfileDocument* source = hasSource && copy.state == NSControlStateValueOn
        ? &session->document : nullptr;
    if (!xr_mod::create_mo2_profile(instance.fileSystemRepresentation, name, source, error))
    { show_message(alert.messageText, @(error.c_str())); return; }
    NSString* created = field.stringValue;
    [launcher reloadModsWithProfile:created];
    if (![launcher saveModSelection])
    {
        [launcher reloadModsWithProfile:previous];
        show_message(@"Profile created", [NSString stringWithFormat:@"“%@” was created, but could not be selected. Your previous selection was kept. Choose the new profile to try again.", created]);
    }
}
- (BOOL)modsEditable
{
    LauncherCoordinator* launcher = self.launcher;
    return launcher.modSession && !launcher.modSession->busy && !launcher.modSession->document.path().empty();
}
- (BOOL)resolvePendingMods
{
    LauncherCoordinator* launcher = self.launcher;
    if (!launcher.modSession)
        return YES;
    if (launcher.modSession->busy)
    {
        show_message(@"Mods", @"Wait for installation or cancel it first.");
        return NO;
    }
    if (!launcher.modSession->document.dirty())
        return YES;
    NSAlert *alert = [NSAlert new];
    alert.messageText = @"Apply pending mod changes?";
    [alert addButtonWithTitle:@"Apply"];
    [alert addButtonWithTitle:@"Discard"];
    [alert addButtonWithTitle:@"Cancel"];
    NSInteger choice = [alert runModal];
    if (choice == NSAlertFirstButtonReturn)
        return [launcher applyMods];
    if (choice == NSAlertSecondButtonReturn)
    {
        [launcher revertMods:nil];
        return YES;
    }
    return NO;
}
- (BOOL)applyMods
{
    LauncherCoordinator* launcher = self.launcher;
    if (![launcher modsEditable])
        return NO;
    std::string error;
    auto &session = *launcher.modSession;
    if (!session.save([&] { return [launcher.modTargetFingerprint isEqual:[launcher modSelectionFingerprint]]; },
                      [&] { [launcher updateModRows]; }, error))
    {
        show_message(@"Mods", @(error.c_str()));
        return NO;
    }
    [launcher discoverMods];
    return YES;
}
// Every edit is written at once through the protected save; a failed write reloads the
// profile so the list always shows what is on disk. The saved file is the pre-edit
// layout, so each committed enable or order change becomes one undo step.
- (BOOL)commitModEdits
{
    LauncherCoordinator* launcher = self.launcher;
    NSArray* before = launcher.replayingModHistory ? nil : [self savedModLayout];
    const NSUInteger generation = launcher.modHistoryGeneration;
    if ([launcher applyMods])
    {
        if (before && generation == launcher.modHistoryGeneration)
        {
            NSArray* after = [self modLayout];
            if (![before isEqual:after])
            {
                NSMutableArray* beforeNames = [NSMutableArray new], *afterNames = [NSMutableArray new];
                for (NSArray* row in before) [beforeNames addObject:row[0]];
                for (NSArray* row in after) [afterNames addObject:row[0]];
                [self recordModHistory:[self layoutEntry:before title:[beforeNames isEqual:afterNames] ? @"Enable Change" : @"Reorder"]];
            }
        }
        return YES;
    }
    [launcher revertMods:nil];
    return NO;
}

// Undo history for the selected profile. Each entry applies one saved step and returns
// its inverse; anything that changes folders or reloads the profile clears the history.
static NSArray* layout_from_rows(const std::vector<xr_mod::ProfileRow>& rows)
{
    NSMutableArray* layout = [NSMutableArray arrayWithCapacity:rows.size()];
    for (const auto& row : rows) [layout addObject:@[@(row.name.c_str()), @(row.enabled)]];
    return layout;
}
- (NSArray*)modLayout
{
    return layout_from_rows(self.launcher.modSession->document.rows());
}
- (NSArray*)savedModLayout
{
    const auto& document = self.launcher.modSession->document;
    xr_mod::ProfileDocument saved;
    std::string error;
    if (!saved.open(document.installation().instance, document.requested(), error) || saved.path() != document.path())
        return nil;
    return layout_from_rows(saved.rows());
}
- (XRModHistoryEntry*)historyEntry:(NSString*)title apply:(XRModHistoryEntry* (^)(void))apply
{
    XRModHistoryEntry* entry = [XRModHistoryEntry new];
    entry.title = title;
    entry.profile = @(self.launcher.modSession->document.path().c_str());
    entry.apply = apply;
    return entry;
}
- (void)recordModHistory:(XRModHistoryEntry*)entry
{
    LauncherCoordinator* launcher = self.launcher;
    if (!entry || launcher.replayingModHistory) return;
    if (!launcher.modUndoStack) launcher.modUndoStack = [NSMutableArray new];
    [launcher.modUndoStack addObject:entry];
    if (launcher.modUndoStack.count > 100) [launcher.modUndoStack removeObjectAtIndex:0];
    [launcher.modRedoStack removeAllObjects];
}
- (void)clearModHistory
{
    LauncherCoordinator* launcher = self.launcher;
    ++launcher.modHistoryGeneration;
    [launcher.modUndoStack removeAllObjects];
    [launcher.modRedoStack removeAllObjects];
}
- (BOOL)canUndoModEdit { return self.launcher.modUndoStack.count && [self.launcher modsEditable]; }
- (BOOL)canRedoModEdit { return self.launcher.modRedoStack.count && [self.launcher modsEditable]; }
- (NSString*)modUndoTitle { return [self.launcher.modUndoStack.lastObject title]; }
- (NSString*)modRedoTitle { return [self.launcher.modRedoStack.lastObject title]; }
- (void)undoModEdit { [self replayModHistory:NO]; }
- (void)redoModEdit { [self replayModHistory:YES]; }
- (void)replayModHistory:(BOOL)redo
{
    LauncherCoordinator* launcher = self.launcher;
    NSMutableArray* from = redo ? launcher.modRedoStack : launcher.modUndoStack;
    XRModHistoryEntry* entry = from.lastObject;
    if (!entry || ![launcher modsEditable]) { NSBeep(); return; }
    if (![entry.profile isEqual:@(launcher.modSession->document.path().c_str())] || launcher.modSession->document.dirty())
    { [launcher clearModHistory]; NSBeep(); return; }
    [from removeLastObject];
    const NSUInteger generation = launcher.modHistoryGeneration;
    launcher.replayingModHistory = YES;
    XRModHistoryEntry* inverse = entry.apply();
    launcher.replayingModHistory = NO;
    if (!inverse || generation != launcher.modHistoryGeneration) return;
    if (redo) [launcher.modUndoStack addObject:inverse];
    else
    {
        if (!launcher.modRedoStack) launcher.modRedoStack = [NSMutableArray new];
        [launcher.modRedoStack addObject:inverse];
    }
}
- (XRModHistoryEntry*)layoutEntry:(NSArray*)target title:(NSString*)title
{
    __weak ModlistPageController* weakSelf = self;
    return [self historyEntry:title apply:^XRModHistoryEntry* {
        ModlistPageController* strong = weakSelf;
        if (!strong) return nil;
        NSArray* current = [strong modLayout];
        return [strong restoreModLayout:target] ? [strong layoutEntry:current title:title] : nil;
    }];
}
// Reorders and toggles rows back to a recorded layout. Rows added since then (an
// unlisted mod enabled from the list) keep their place and return to disabled.
- (BOOL)restoreModLayout:(NSArray*)target
{
    LauncherCoordinator* launcher = self.launcher;
    if (![launcher checkModOrganizationTarget]) return NO;
    auto& document = launcher.modSession->document;
    NSArray* current = [self modLayout];
    NSMutableSet* currentNames = [NSMutableSet new];
    for (NSArray* row in current) [currentNames addObject:row[0]];
    NSMutableArray<NSString*>* order = [NSMutableArray new];
    NSMutableDictionary<NSString*, NSNumber*>* enabled = [NSMutableDictionary new];
    for (NSArray* row in target)
    {
        if (![currentNames containsObject:row[0]])
        {
            show_message(@"Undo", @"The modlist changed since this step. Undo history was cleared.");
            [launcher clearModHistory];
            return NO;
        }
        [order addObject:row[0]]; enabled[row[0]] = row[1];
    }
    for (NSUInteger i = 0; i < current.count; ++i)
        if (!enabled[current[i][0]])
        { [order insertObject:current[i][0] atIndex:MIN(i, order.count)]; enabled[current[i][0]] = @NO; }
    NSArray* selection = [launcher selectedModNames];
    std::string error;
    for (size_t i = 0; i < order.count; ++i)
    {
        const auto rows = document.rows();
        const std::string name = order[i].UTF8String;
        size_t at = i;
        while (at < rows.size() && rows[at].name != name) ++at;
        if (at == rows.size() || (at != i && !document.move_many({at}, i, error)))
        {
            show_message(@"Undo", error.empty() ? @"The modlist changed. Refresh and try again." : @(error.c_str()));
            [launcher revertMods:nil];
            return NO;
        }
    }
    const auto rows = document.rows();
    for (size_t i = 0; i < rows.size(); ++i)
        if (!rows[i].separator && rows[i].enabled != [enabled[@(rows[i].name.c_str())] boolValue] && !document.toggle(i, error))
        {
            show_message(@"Undo", @(error.c_str()));
            [launcher revertMods:nil];
            return NO;
        }
    if (![launcher commitModEdits]) return NO;
    [launcher filterMods:nil keepingSelection:selection];
    [launcher updateModDetails]; [launcher updateConflictHighlights];
    return YES;
}
- (void)revertMods:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    if (launcher.modSession->busy)
        return;
    NSString *requested = @(launcher.modSession->document.requested().c_str());
    [launcher reloadModsWithProfile:requested];
}
- (void)refreshMods:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    if (![launcher resolvePendingMods])
        return;
    if (launcher.modSession)
        xr_scan_cache::clear_installation(scanInstallation(launcher));
    [launcher reloadModsWithProfile:[launcher valueOfControl:launcher.controls[@"DARWIN_MO2_PROFILE"]]];
}
// Display indexes never become profile indexes: filtering must not change edit targets.
- (NSInteger)modIndexForRow:(NSInteger)row
{
    LauncherCoordinator* launcher = self.launcher;
    return row >= 0 && row < (NSInteger)launcher.visibleModIndexes.count ? launcher.visibleModIndexes[row].integerValue : -1;
}
- (NSDictionary*)modAtRow:(NSInteger)row
{
    LauncherCoordinator* launcher = self.launcher;
    NSInteger index = [launcher modIndexForRow:row];
    return index >= 0 && index < (NSInteger)launcher.mods.count ? launcher.mods[index] : @{};
}
- (NSString*)separatorTitle:(NSDictionary*)mod
{
    NSString* name = mod[@"name"] ?: @"";
    return [name.lowercaseString hasSuffix:@"_separator"] ? [name substringToIndex:name.length - 10] : name;
}
- (void)clearModConflictView:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    if (!launcher.modConflictAnchor.length) return;
    launcher.modConflictAnchor = nil;
    [launcher filterMods:nil];
    [launcher updateConflictHighlights];
}
- (void)filterMods:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    [launcher filterMods:sender keepingSelection:[launcher selectedModNames]];
}
- (NSArray<NSString*>*)selectedModNames
{
    LauncherCoordinator* launcher = self.launcher;
    NSMutableArray* names = [NSMutableArray new];
    [launcher.modsTable.selectedRowIndexes enumerateIndexesUsingBlock:^(NSUInteger row, BOOL*) {
        NSString* name = [launcher modAtRow:row][@"name"];
        if (name) [names addObject:name];
    }];
    return names;
}
- (void)filterMods:(id)sender keepingSelection:(NSArray<NSString*>*)names
{
    LauncherCoordinator* launcher = self.launcher;
    if (sender) launcher.modConflictAnchor = nil;
    NSSet* selected = [NSSet setWithArray:names];
    NSString* query = [launcher.modFilter.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    NSSet* conflictNames = nil;
    for (NSDictionary* mod in launcher.mods)
        if (launcher.modConflictAnchor.length && [mod[@"name"] isEqual:launcher.modConflictAnchor] &&
            [mod[@"enabled"] boolValue] && [mod[@"peers"] count])
        {
            NSMutableSet* names = [NSMutableSet setWithArray:mod[@"peers"]];
            [names addObject:launcher.modConflictAnchor];
            conflictNames = names;
            break;
        }
    if (launcher.modConflictAnchor.length && !conflictNames) launcher.modConflictAnchor = nil;
    NSInteger enabledState = self.enabledFilter.indexOfSelectedItem;
    if (enabledState <= 0 && launcher.hideDisabledMods.state == NSControlStateValueOn) enabledState = 1;
    BOOL extraFilters = enabledState > 0;
    BOOL editable = [launcher modsEditable];
    self.toolbarButtons[@"Install mod"].enabled = editable;
    self.toolbarButtons[@"New separator"].enabled = editable;
    BOOL filtering = query.length || conflictNames || extraFilters;
    NSMutableArray* indexes = [NSMutableArray new];
    NSInteger section = -1;
    BOOL sectionShown = NO, sectionMatches = NO, sectionEmpty = NO, sectionCollapsed = NO;
    // Hide disabled mods hides sections whose mods are all disabled; a section with no
    // mods at all stays visible so it remains a drop target. Text filters still hide it.
    auto keepEmptySection = [&] {
        if (!filtering && section >= 0 && sectionEmpty && !sectionShown) [indexes addObject:@(section)];
    };
    for (NSUInteger i = 0; i < launcher.mods.count; ++i)
    {
        NSDictionary* mod = launcher.mods[i];
        if ([mod[@"separator"] boolValue])
        {
            keepEmptySection();
            section = i; sectionShown = NO; sectionEmpty = YES;
            sectionCollapsed = !conflictNames && [launcher.collapsedSeparators containsObject:mod[@"name"]];
            sectionMatches = query.length && [[launcher separatorTitle:mod] localizedStandardContainsString:query];
            if (!filtering)
            { [indexes addObject:@(i)]; sectionShown = YES; }
            continue;
        }
        sectionEmpty = NO;
        if (conflictNames && (![mod[@"enabled"] boolValue] || ![conflictNames containsObject:mod[@"name"]])) continue;
        BOOL enabled = [mod[@"enabled"] boolValue];
        if ((enabledState == 1 && !enabled) || (enabledState == 2 && enabled)) continue;
        NSString* searchable = [NSString stringWithFormat:@"%@ %@", mod[@"name"], [mod[@"metadata"] allValues] ?: @[]];
        if (query.length && !sectionMatches && ![searchable localizedStandardContainsString:query]) continue;
        if (section >= 0 && !sectionShown) { [indexes addObject:@(section)]; sectionShown = YES; }
        if (!sectionCollapsed) [indexes addObject:@(i)];
    }
    keepEmptySection();
    if (sender) [launcher saveModView];
    NSScrollView* scroll = launcher.modsTable.enclosingScrollView;
    NSPoint savedOrigin = scroll ? scroll.contentView.bounds.origin : NSZeroPoint;
    launcher.rebuildingModSelection = YES;
    launcher.visibleModIndexes = indexes;
    [launcher.modsTable reloadData];
    [launcher.modsTable layoutSubtreeIfNeeded];
    [launcher fitModColumns];
    [launcher.modsTable deselectAll:nil];
    NSMutableIndexSet* selection = [NSMutableIndexSet new];
    for (NSUInteger i = 0; i < indexes.count; ++i)
        if ([selected containsObject:launcher.mods[[indexes[i] integerValue]][@"name"]] &&
            ![launcher.mods[[indexes[i] integerValue]][@"separator"] boolValue]) [selection addIndex:i];
    [launcher.modsTable selectRowIndexes:selection byExtendingSelection:NO];
    launcher.rebuildingModSelection = NO;
    // Ordinary refresh/filtering retains the viewport; Option release explicitly
    // reveals its stable selected identity after restoring the full list.
    if (scroll)
    {
        [scroll.contentView scrollPoint:savedOrigin];
    }
}
- (void)modFiltersChanged:(id)sender
{
    if (sender == self.enabledFilter) self.launcher.hideDisabledMods.state = NSControlStateValueOff;
    [self.launcher filterMods:sender]; [self.launcher updateModDetails];
}
- (void)resetModFilters:(id)sender
{
    self.launcher.modFilter.stringValue = @""; self.launcher.modConflictAnchor = nil;
    self.launcher.hideDisabledMods.state = NSControlStateValueOff;
    [self.enabledFilter selectItemAtIndex:0];
    [self.launcher filterMods:sender];
}
- (void)saveModView
{
    LauncherCoordinator* launcher = self.launcher;
    if (!launcher.modViewReady) return;
    NSMutableArray* hidden = [NSMutableArray new];
    NSMutableArray* order = [NSMutableArray new];
    NSMutableDictionary* widths = [NSMutableDictionary new];
    for (NSTableColumn* column in launcher.modsTable.tableColumns)
    {
        [order addObject:column.identifier];
        if (status_mod_column(column.identifier)) widths[column.identifier] = self.statusColumnWidths[column.identifier];
        else widths[column.identifier] = launcher.modColumnWidths[column.identifier] ?: @(column.width);
        if ([self.hiddenModColumns containsObject:column.identifier]) [hidden addObject:column.identifier];
    }
    SettingsStore::set_preference(@"ModlistView", @{@"textSize":@(launcher.modTextSize.selectedItem.tag),
        @"filter":launcher.modFilter.stringValue, @"hideDisabled":@(launcher.hideDisabledMods.state == NSControlStateValueOn),
        @"enabledFilter":@(launcher.hideDisabledMods.state == NSControlStateValueOn ? 1 : self.enabledFilter.indexOfSelectedItem),
        @"hidden":hidden, @"order":order, @"columnOrderVersion":@2, @"collapsed":launcher.collapsedSeparators.allObjects ?: @[], @"widths":widths,
        @"fitColumnsToContents":@(self.fitColumnsToContents),
        @"separatorColors":launcher.separatorColors ?: @{},
        @"separatorCentered":@(launcher.separatorCentered), @"fullColorSeparators":@(launcher.fullColorSeparators),
        @"details":@(!launcher.modDetailsPane.hidden),
        @"detailsWidth":@(launcher.modDetailsWidth), @"nameWidthOffset":@(launcher.modNameWidthOffset),
        @"nameWidthCustomized":@(self.modNameWidthCustomized)});
}
- (void)restoreModView
{
    LauncherCoordinator* launcher = self.launcher;
    id value = SettingsStore::copy_preference(@"ModlistView");
    if (![value isKindOfClass:NSDictionary.class]) return;
    launcher.fittingModColumns = YES;
    NSDictionary* saved = value;
    if ([saved[@"separatorCentered"] isKindOfClass:NSNumber.class])
        launcher.separatorCentered = [saved[@"separatorCentered"] boolValue];
    if ([saved[@"fullColorSeparators"] isKindOfClass:NSNumber.class])
        launcher.fullColorSeparators = [saved[@"fullColorSeparators"] boolValue];
    launcher.separatorColors = [NSMutableDictionary new];
    if ([saved[@"separatorColors"] isKindOfClass:NSDictionary.class])
        for (NSString* key in saved[@"separatorColors"])
        {
            id rgb = saved[@"separatorColors"][key];
            if (![key isKindOfClass:NSString.class] || ![rgb isKindOfClass:NSArray.class] || [rgb count] != 3) continue;
            BOOL valid = YES;
            for (id value in rgb)
                if (![value isKindOfClass:NSNumber.class] || !std::isfinite([value doubleValue]) ||
                    [value doubleValue] < 0 || [value doubleValue] > 1) valid = NO;
            if (valid) launcher.separatorColors[key] = rgb;
        }
    self.modNameWidthCustomized = [saved[@"nameWidthCustomized"] isKindOfClass:NSNumber.class] &&
        [saved[@"nameWidthCustomized"] boolValue];
    id offset = saved[@"nameWidthOffset"];
    if ([offset isKindOfClass:NSNumber.class] && std::isfinite([offset doubleValue]) && fabs([offset doubleValue]) <= 10000)
        launcher.modNameWidthOffset = [offset doubleValue];
    if ([saved[@"textSize"] isKindOfClass:NSNumber.class])
        for (NSMenuItem* item in launcher.modTextSize.itemArray)
            if (item.tag == [saved[@"textSize"] integerValue]) [launcher.modTextSize selectItem:item];
    [self syncModTextSizeMenu];
    if ([saved[@"filter"] isKindOfClass:NSString.class]) launcher.modFilter.stringValue = saved[@"filter"];
    if ([saved[@"detailsWidth"] isKindOfClass:NSNumber.class] && [saved[@"detailsWidth"] doubleValue] >= 260)
        launcher.modDetailsWidth = [saved[@"detailsWidth"] doubleValue];
    if ([saved[@"details"] isKindOfClass:NSNumber.class])
    {
        launcher.modDetailsPane.hidden = ![saved[@"details"] boolValue];
        launcher.modDetailsShown = [saved[@"details"] boolValue];
        [launcher updateModDetailsButton];
    }
    if ([saved[@"hideDisabled"] isKindOfClass:NSNumber.class])
        launcher.hideDisabledMods.state = [saved[@"hideDisabled"] boolValue] ? NSControlStateValueOn : NSControlStateValueOff;
    NSInteger enabled = [saved[@"enabledFilter"] isKindOfClass:NSNumber.class] ? [saved[@"enabledFilter"] integerValue] : (launcher.hideDisabledMods.state == NSControlStateValueOn ? 1 : 0);
    if (enabled >= 0 && enabled <= 2) [self.enabledFilter selectItemAtIndex:enabled];
    launcher.hideDisabledMods.state = NSControlStateValueOff;
    self.fitColumnsToContents = [saved[@"fitColumnsToContents"] isKindOfClass:NSNumber.class] &&
        [saved[@"fitColumnsToContents"] boolValue];
    if ([saved[@"collapsed"] isKindOfClass:NSArray.class])
        launcher.collapsedSeparators = [NSMutableSet setWithArray:saved[@"collapsed"]];
    NSArray* hidden = [saved[@"hidden"] isKindOfClass:NSArray.class] ? saved[@"hidden"] : @[];
    NSDictionary* widths = [saved[@"widths"] isKindOfClass:NSDictionary.class] ? saved[@"widths"] : @{};
    // Adopt the compact defaults for views saved with the old default widths.
    // Distinct user-resized widths still restore normally.
    NSDictionary* oldDefaults = @{@"enabled": @40, @"priority": @80, @"conflicts": @90,
        @"patches": @80, @"version": @130, @"installationfile": @130,
        @"notes": @130, @"comments": @130, @"url": @130};
    [self.hiddenModColumns removeAllObjects];
    for (NSTableColumn* column in launcher.modsTable.tableColumns)
    {
        BOOL configuredHidden = !required_mod_column(column.identifier) && [hidden containsObject:column.identifier];
        if (configuredHidden) [self.hiddenModColumns addObject:column.identifier];
        column.hidden = configuredHidden;
        id width = widths[column.identifier];
        if ([width isKindOfClass:NSNumber.class] && [width isEqual:oldDefaults[column.identifier]])
            width = nil;
        if (status_mod_column(column.identifier))
        {
            // Widths saved at the earlier header-sized defaults follow the content instead.
            NSDictionary* headerDefaults = @{@"enabled":@64, @"priority":@56, @"conflicts":@64, @"patches":@60};
            if ([width isKindOfClass:NSNumber.class] && ![width isEqual:headerDefaults[column.identifier]] &&
                std::isfinite([width doubleValue]) && [width doubleValue] <= 10000)
                self.statusColumnWidths[column.identifier] = width;
            else
                [self.statusColumnWidths removeObjectForKey:column.identifier];
            continue;
        }
        if (![column.identifier isEqual:@"name"] && [width isKindOfClass:NSNumber.class] &&
            [width doubleValue] >= column.minWidth && [width doubleValue] <= MIN(column.maxWidth, 10000))
        {
            launcher.modColumnWidths[column.identifier] = width;
            column.width = [width doubleValue];
        }
    }
    if ([saved[@"order"] isKindOfClass:NSArray.class])
    {
        NSArray* legacyDefaultOrder = @[@"enabled", @"priority", @"conflicts", @"name", @"patches",
            @"content", @"version", @"installationfile", @"notes", @"comments", @"url"];
        BOOL migrateLegacyDefault = [saved[@"columnOrderVersion"] integerValue] < 2 &&
            [saved[@"order"] isEqualToArray:legacyDefaultOrder];
        if (!migrateLegacyDefault)
        {
            NSMutableSet* seen = [NSMutableSet new];
            NSUInteger destination = 0;
            for (id identifier in saved[@"order"])
            {
                if (![identifier isKindOfClass:NSString.class] || [seen containsObject:identifier]) continue;
                NSInteger source = [launcher.modsTable columnWithIdentifier:identifier];
                if (source < 0) continue;
                [seen addObject:identifier];
                [launcher.modsTable moveColumn:source toColumn:destination++];
            }
        }
    }
    for (NSMenuItem* item in launcher.modsTable.headerView.menu.itemArray)
        if (item.action == @selector(toggleModColumn:))
            item.state = [self.hiddenModColumns containsObject:item.representedObject] ? NSControlStateValueOff : NSControlStateValueOn;
    self.fitColumnsMenuItem.state = self.fitColumnsToContents ? NSControlStateValueOn : NSControlStateValueOff;
    launcher.fittingModColumns = NO;
    [launcher fitModColumns];
    launcher.modsTable.rowHeight = launcher.modTextSize.selectedItem.tag + 12;
    [launcher scrollModlistToBottom];
}
- (void)toggleSeparatorAlignment:(NSMenuItem*)sender
{
    LauncherCoordinator* launcher = self.launcher;
    launcher.separatorCentered = (sender.tag == 1);
    for (NSMenuItem* item in sender.menu.itemArray)
        item.state = (item.tag == sender.tag) ? NSControlStateValueOn : NSControlStateValueOff;
    [launcher saveModView];
    [launcher.modsTable reloadData];
}
- (void)changeSeparatorStyle:(NSMenuItem*)sender
{
    LauncherCoordinator* launcher = self.launcher;
    launcher.fullColorSeparators = sender.tag == 1;
    for (NSMenuItem* item in sender.menu.itemArray)
        item.state = item.tag == sender.tag ? NSControlStateValueOn : NSControlStateValueOff;
    [launcher saveModView];
    [launcher.modsTable reloadData];
}

- (void)scrollModlistToBottom
{
    LauncherCoordinator* launcher = self.launcher;
    if (launcher.modsTable.numberOfRows > 0 && launcher.modsTable)
    {
        dispatch_async(dispatch_get_main_queue(), ^{
            if (launcher.modsTable.numberOfRows > 0)
                [launcher.modsTable scrollRowToVisible:launcher.modsTable.numberOfRows - 1];
        });
    }
}
- (void)beginModHeaderTracking:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSMutableDictionary* widths = [NSMutableDictionary new];
    for (NSTableColumn* column in launcher.modsTable.tableColumns) widths[column.identifier] = @(column.width);
    launcher.modHeaderInitialWidths = widths;
    launcher.fittingModColumns = YES;
}
- (void)endModHeaderTracking:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSTableColumn* resizedName = nil;
    BOOL changed = NO;
    for (NSTableColumn* column in launcher.modsTable.tableColumns) {
        NSNumber* initial = launcher.modHeaderInitialWidths[column.identifier];
        if (!initial || fabs(column.width - initial.doubleValue) <= 0.5) continue;
        changed = YES;
        if ([column.identifier isEqual:@"name"]) resizedName = column;
        else [self recordModColumnWidth:column];
    }
    if (changed && self.fitColumnsToContents)
    {
        self.fitColumnsToContents = NO;
        self.fitColumnsMenuItem.state = NSControlStateValueOff;
    }
    if (resizedName)
    {
        launcher.modNameWidthOffset = resizedName.width - [self unadjustedModNameWidth];
        self.modNameWidthCustomized = YES;
    }
    launcher.fittingModColumns = NO;
    launcher.modHeaderInitialWidths = nil;
    [launcher fitModColumns];
    [launcher saveModView];
}
- (void)modViewportChanged:(NSNotification*)notification
{
    LauncherCoordinator* launcher = self.launcher;
    if (launcher.fittingModColumns) return;
    if (notification.object == launcher.modsTable && [notification.name isEqual:NSTableViewColumnDidResizeNotification] &&
        launcher.modViewReady)
    {
        NSTableColumn* column = notification.userInfo[@"NSTableColumn"];
        if (column)
        {
            if (self.fitColumnsToContents)
            {
                self.fitColumnsToContents = NO;
                self.fitColumnsMenuItem.state = NSControlStateValueOff;
            }
            if ([column.identifier isEqual:@"name"])
            {
                launcher.modNameWidthOffset = column.width - [self unadjustedModNameWidth];
                self.modNameWidthCustomized = YES;
            }
            else
                [self recordModColumnWidth:column];
        }
    }
    [launcher fitModColumns];
    if (notification.object == launcher.modsTable) [launcher saveModView];
}
- (void)syncModTextSizeMenu
{
    NSInteger size = self.launcher.modTextSize.selectedItem.tag;
    for (NSMenuItem* item in self.textSizeMenu.itemArray)
        item.state = item.tag == size ? NSControlStateValueOn : NSControlStateValueOff;
}
- (void)modTextSizeChanged:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    if ([sender isKindOfClass:NSMenuItem.class])
        [launcher.modTextSize selectItemWithTag:((NSMenuItem*)sender).tag];
    [self syncModTextSizeMenu];
    [launcher saveModView];
    [launcher syncModDetailFonts];
    CGFloat size = launcher.modTextSize.selectedItem.tag;
    launcher.modsTable.rowHeight = size + 12;
    [launcher fitModColumns];
    [launcher.modsTable noteHeightOfRowsWithIndexesChanged:[NSIndexSet indexSetWithIndexesInRange:NSMakeRange(0, launcher.visibleModIndexes.count)]];
    [launcher.modsTable reloadData];
}
- (void)toggleModColumn:(NSMenuItem*)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSTableColumn* column = [launcher.modsTable tableColumnWithIdentifier:sender.representedObject];
    if (!column || required_mod_column(column.identifier)) return;
    BOOL hide = ![self.hiddenModColumns containsObject:column.identifier];
    if (hide) [self.hiddenModColumns addObject:column.identifier];
    else [self.hiddenModColumns removeObject:column.identifier];
    for (NSMenuItem* item in launcher.modsTable.headerView.menu.itemArray)
        if (item.action == @selector(toggleModColumn:) && [item.representedObject isEqual:column.identifier])
            item.state = hide ? NSControlStateValueOff : NSControlStateValueOn;
    [launcher modViewportChanged:nil];
    [launcher saveModView];
}
- (NSDictionary*)metadataForMod:(NSDictionary*)mod
{
    LauncherCoordinator* launcher = self.launcher;
    if ([mod[@"separator"] boolValue]) return @{};
    auto path = std::filesystem::path(launcher.modSession->document.installation().mods_directory) /
        [mod[@"name"] UTF8String] / "meta.ini";
    // Metadata is display-only. Bound reads and ignore missing or malformed files.
    std::error_code error;
    auto bytes = std::filesystem::file_size(path, error);
    if (error || bytes > 1024 * 1024) return @{};
    auto modified = std::filesystem::last_write_time(path, error);
    if (error) return @{};
    // Row updates are frequent; reread only when the file changed.
    NSString* cacheKey = @(path.c_str());
    NSNumber* mtime = @((long long)modified.time_since_epoch().count());
    NSNumber* size = @((unsigned long long)bytes);
    NSArray* cached = launcher.modMetadataCache[cacheKey];
    if (cached && [cached[0] isEqual:mtime] && [cached[1] isEqual:size]) return cached[2];
    NSString* ini = [NSString stringWithContentsOfFile:@(path.c_str()) encoding:NSUTF8StringEncoding error:nil];
    NSMutableDictionary* values = [NSMutableDictionary new];
    BOOL general = NO;
    for (NSString* raw in [ini componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet])
    {
        NSString* line = [raw stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        if ([line hasPrefix:@"["]) { general = [line caseInsensitiveCompare:@"[General]"] == NSOrderedSame; continue; }
        if (!general || [line hasPrefix:@";"] || [line hasPrefix:@"#"]) continue;
        NSRange split = [line rangeOfString:@"="];
        if (split.location == NSNotFound) continue;
        NSString* key = [[line substringToIndex:split.location] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        NSString* value = [[line substringFromIndex:split.location + 1] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        if (value.length >= 2 && [value hasPrefix:@"\""] && [value hasSuffix:@"\""])
            value = [value substringWithRange:NSMakeRange(1, value.length - 2)];
        values[key.lowercaseString] = value;
    }
    if (!launcher.modMetadataCache) launcher.modMetadataCache = [NSMutableDictionary new];
    launcher.modMetadataCache[cacheKey] = @[mtime, size, values];
    return values;
}
- (void)updateModRows
{
    LauncherCoordinator* launcher = self.launcher;
    if (!launcher.modSession || launcher.modSession->document.path().empty())
        return;
    [self refreshOverwriteRow];
    NSArray* selected = [launcher selectedModNames];
    NSMutableArray *rows = [NSMutableArray new];
    unsigned priority = 0, missing = 0;
    for (auto &row : launcher.modSession->document.rows())
    {
        if (!row.separator && row.enabled)
            ++priority;
        if (!row.separator && row.enabled && !row.available)
            ++missing;
        [rows addObject:@{
            @"name" : @(row.name.c_str()),
            @"enabled" : @(row.enabled),
            @"available" : @(row.available),
            @"separator" : @(row.separator),
            @"priority" : row.separator ? @"—" : [NSString stringWithFormat:@"%lu", rows.count + 1],
            @"conflict" : row.enabled ? @"Scanning…" : @"—"
        }];
    }
    // Omitted folders stay visible as unlisted until discovery or an edit registers them.
    for (auto &name : launcher.modSession->document.unlisted_mods())
    {
        [rows addObject:@{
            @"name" : @(name.c_str()),
            @"enabled" : @NO,
            @"available" : @YES,
            @"separator" : @NO,
            @"priority" : @"—",
            @"conflict" : @"—",
            @"unlisted" : @YES
        }];
    }
    NSMutableArray* enriched = [NSMutableArray new];
    const std::filesystem::path modsDir(launcher.modSession->document.installation().mods_directory);
    for (NSDictionary* row in rows)
    {
        NSMutableDictionary* mod = [row mutableCopy];
        mod[@"metadata"] = [launcher metadataForMod:mod];
        if (![mod[@"separator"] boolValue])
            decorate_symlink_info(mod, modsDir, [mod[@"name"] UTF8String]);
        [enriched addObject:mod];
    }
    launcher.mods = enriched;
    [launcher fitModColumns];
    NSUInteger registered = 0;
    for (const auto& row : launcher.modSession->document.rows()) if (!row.separator) ++registered;
    launcher.modEnabledCount.stringValue = [NSString stringWithFormat:@"Enabled: %u / %lu", priority, registered];
    launcher.modsError = missing ? @"Enabled mod folders are missing. Disable or restore them before starting." : @"";
    launcher.modsStatus.stringValue = launcher.modsError;
    launcher.modsStatus.textColor = launcher.modsError.length ? NSColor.systemRedColor : NSColor.secondaryLabelColor;
    [launcher filterMods:nil keepingSelection:selected];
    if (launcher.modSession->scanCancel)
        *launcher.modSession->scanCancel = true;
    auto token = std::make_shared<std::atomic_bool>(false);
    launcher.modSession->scanCancel = token;
    auto cache = launcher.modSession->inventory;
    auto snapshot = launcher.mods;
    std::vector<xr_mod::ConflictLayer> layers;
    auto installation = launcher.modSession->document.installation();
    for (NSDictionary *row in snapshot)
        layers.push_back({[row[@"name"] UTF8String],
                          (std::filesystem::path(installation.mods_directory) / [row[@"name"] UTF8String]).string(),
                          [row[@"enabled"] boolValue] && ![row[@"separator"] boolValue]});
    std::string base = InstallationService::working_directory().fileSystemRepresentation;
    auto ignore = [launcher ignoreVector];
    xr_scan_cache::Installation stored{installation.mods_directory, installation.overwrite_directory, base};
    std::vector<std::string> enabledMods;
    for (const auto& layer : layers)
        if (layer.enabled) enabledMods.push_back(layer.path);
    auto session = launcher.modSession;
    __weak LauncherCoordinator *weakSelf = launcher;
    ModSessionService::begin_conflict_scan(ModSessionService::ConflictScanKind::conflict);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
      struct LeaveScan {
          ~LeaveScan() { ModSessionService::end_conflict_scan(ModSessionService::ConflictScanKind::conflict); }
      } leaveScan;
      if (!session->listingsReconciled.exchange(true))
      {
          auto replay = xr_scan_cache::reconcile(stored);
          if (replay.persistCursor)
          {
              session->listCursor = replay.eventId;
              session->persistListCursor = true;
          }
      }
      xr_scan_cache::load_listings(stored, *cache, enabledMods);
      std::set<std::string> hadLayers, hadScripts;
      {
          std::lock_guard<std::mutex> guard(cache->mutex);
          for (const auto& item : cache->layers) hadLayers.insert(item.first);
          for (const auto& item : cache->scripts) hadScripts.insert(item.first);
      }
      if (*token) return;
      auto statuses = xr_mod::scan_conflicts(layers, installation.overwrite_directory, base, *token, cache, ignore);
      if (*token)
          return;
      auto patches = xr_mod::scan_script_patches(layers, base, *token, cache);
      if (*token)
          return;
      if (session->persistListCursor.exchange(false))
          xr_scan_cache::store_cursor(stored, session->listCursor);
        NSMutableArray *decorated = [NSMutableArray new];
      for (NSUInteger i = 0; i < snapshot.count; ++i)
      {
          NSMutableDictionary *row = [snapshot[i] mutableCopy];
          const auto &status = statuses[i];
          row[@"hasConflict"] = @(layers[i].enabled && (status.wins || status.losses));
          row[@"scanIncomplete"] = @(layers[i].enabled && !status.warning.empty());
          NSString *symbol = status.fully_shadowed ? @"⛔" : (status.wins ? (status.losses ? @"↕" : @"↑") : (status.losses ? @"↓" : @"—"));
          row[@"conflict"] = !layers[i].enabled ? @"—" : (status.warning.empty() ? symbol : @"!");
          row[@"fullyShadowed"] = @(status.fully_shadowed);
          NSMutableArray *names = [NSMutableArray new];
          for (auto &n : status.peers)
              [names addObject:@(n.c_str())];
          row[@"peers"] = names;
          if (status.fully_shadowed)
              row[@"details"] = [NSString stringWithFormat:@"Fully overwritten: all %zu eligible file%s overwritten by higher-priority mods or Overwrite; shares files with %lu mod%@.",
                                 status.eligible_files, status.eligible_files == 1 ? "" : "s", (unsigned long)names.count, names.count == 1 ? @"" : @"s"];
          else
              row[@"details"] =
                  [NSString stringWithFormat:@"Overrides %zu game file%s, overridden in %zu; shares files with %lu mod%@. %@",
                                             status.wins, status.wins == 1 ? "" : "s", status.losses, (unsigned long)names.count,
                                             names.count == 1 ? @"" : @"s", @(status.warning.c_str())];
          if (layers[i].enabled)
              row[@"patches"] = patches.shared[i] ? [NSString stringWithFormat:@"%zu", patches.shared[i]] : @"—";
          NSMutableArray *lines = [NSMutableArray new];
          for (const auto& target : patches.targets)
          {
              auto base = patches.base_providers.find(target.first);
              bool baseParticipant = base != patches.base_providers.end();
              if ((!baseParticipant && target.second.size() < 2) ||
                  std::find(target.second.begin(), target.second.end(), i) == target.second.end()) continue;
              NSMutableArray* participants = [NSMutableArray new];
              if (baseParticipant)
                  for (const auto& provider : base->second)
                      [participants addObject:@(provider.c_str())];
              for (auto index : target.second) [participants addObject:@(layers[index].name.c_str())];
              [lines addObject:@{@"function":@(target.first.c_str()), @"participants":participants,
                                 @"selected":@(layers[i].name.c_str())}];
          }
          if (!layers[i].enabled) row[@"details"] = @"Conflicts are scanned only for enabled providers.";
          row[@"patchTargets"] = lines;
          [decorated addObject:row];
      }
      if (*token) return;
      xr_scan_cache::store_listings(stored, *cache, hadLayers, hadScripts);
      dispatch_async(dispatch_get_main_queue(), ^{
        LauncherCoordinator *strong = weakSelf;
        if (!strong || *token)
            return;
        strong.mods = decorated;
        [strong fitModColumns];
        [strong filterMods:nil];
        [strong updateModDetails];
        [strong updateConflictHighlights];
      });
    });
}
- (void)toggleMod:(NSButton *)sender
{
    LauncherCoordinator* launcher = self.launcher;
    if (![launcher modsEditable])
        return;
    std::string error;
    if (sender.tag < 0 || sender.tag >= (NSInteger)launcher.mods.count)
        return;
    if ([launcher.mods[sender.tag][@"unlisted"] boolValue])
    {
        if (!launcher.modSession->document.add_disabled([launcher.mods[sender.tag][@"name"] UTF8String], error))
        {
            show_message(@"Mods", @(error.c_str()));
            return;
        }
        sender.tag = launcher.modSession->document.rows().size() - 1;
    }
    if (!launcher.modSession->document.toggle(sender.tag, error))
    {
        show_message(@"Mods", @(error.c_str()));
        [launcher updateModRows];
        return;
    }
    [launcher commitModEdits];
}
- (void)moveMod:(NSButton *)sender
{
    LauncherCoordinator* launcher = self.launcher;
    if (![launcher modsEditable])
        return;
    NSInteger visible = launcher.modsTable.selectedRow;
    NSInteger row = [launcher modIndexForRow:visible], to = [launcher modIndexForRow:visible + sender.tag];
    if (row < 0 || to < 0 || to >= (NSInteger)launcher.modSession->document.rows().size())
        return;
    std::string error;
    if (!launcher.modSession->document.move(row, to, error))
    {
        show_message(@"Mods", @(error.c_str()));
        return;
    }
    if (![launcher commitModEdits])
        return;
    NSUInteger displayed = [launcher.visibleModIndexes indexOfObject:@(to)];
    if (displayed != NSNotFound)
        [launcher.modsTable selectRowIndexes:[NSIndexSet indexSetWithIndex:displayed] byExtendingSelection:NO];
}
- (void)openModFolder:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSArray<NSString*>* names = [launcher contextModNames:sender];
    if (!names.count || !launcher.modSession)
        return;
    auto installation = launcher.modSession->document.installation();
    NSMutableArray<NSURL*>* urls = [NSMutableArray new];
    for (NSString* name in names)
    {
        auto path = std::filesystem::path(installation.mods_directory) / name.UTF8String;
        if (std::filesystem::is_directory(path))
            [urls addObject:[NSURL fileURLWithPath:@(path.c_str())]];
    }
    if (urls.count)
        [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:urls];
    else
        show_message(@"Finder", @"Selected mod folder(s) are missing.");
}
- (void)cancelInstall:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    if (launcher.modSession)
        launcher.modSession->cancel = true;
}
- (void)updateInstallationPaths
{
    LauncherCoordinator* launcher = self.launcher;
    if (!launcher.installationPaths) return;
    NSString* game = InstallationService::working_directory().stringByAbbreviatingWithTildeInPath;
    NSString* mo2 = launcher.modsDirectoryPath.stringValue.length
        ? launcher.modsDirectoryPath.stringValue : @"No mod library";
    launcher.installationPaths.stringValue = [NSString stringWithFormat:@"%@ · %@", game, mo2];
    launcher.installationPaths.toolTip =
        [NSString stringWithFormat:@"%@\n%@", InstallationService::working_directory(),
         launcher.modsDirectoryPath.toolTip.length ? launcher.modsDirectoryPath.toolTip : @"No mod library"];
    if (launcher.gameDirectoryPath)
    {
        launcher.gameDirectoryPath.stringValue = game;
        launcher.gameDirectoryPath.toolTip = InstallationService::working_directory();
    }
}
- (NSString*)downloadDirectory
{
    LauncherCoordinator* launcher = self.launcher;
    if (!launcher.modSession) return nil;
    NSString* instance = @(launcher.modSession->document.installation().instance.c_str());
    if (!instance.length) return nil;
    xr_mod::MO2Installation installation;
    std::string error;
    if (!xr_mod::read_mo2_installation(instance.fileSystemRepresentation, installation, error))
        return [instance stringByAppendingPathComponent:@"downloads"];
    return @(installation.download_directory.c_str());
}
- (void)offerMovePackage:(NSURL*)url intoDownloadsForMod:(NSString*)modName
{
    LauncherCoordinator* launcher = self.launcher;
    if (!url.isFileURL || !modName.length || !launcher.modSession) return;
    std::string sourceError;
    auto sourceMod = (std::filesystem::path(launcher.modSession->document.installation().mods_directory) / modName.UTF8String).string();
    if (!xr_mod::set_mod_installation_file(sourceMod, url.path.fileSystemRepresentation, sourceError))
        show_message(@"Install", @(sourceError.c_str()));
    BOOL isDir = NO;
    if (![NSFileManager.defaultManager fileExistsAtPath:url.path isDirectory:&isDir] || isDir)
        return;
    NSString* downloads = [launcher downloadDirectory];
    if (!downloads.length) return;
    NSURL* downloadsURL = [NSURL fileURLWithPath:downloads isDirectory:YES];
    NSString* resolvedDownloads = downloadsURL.URLByResolvingSymlinksInPath.path;
    NSString* resolvedSource = url.URLByResolvingSymlinksInPath.path;
    if ([resolvedSource.stringByDeletingLastPathComponent.lowercaseString
            isEqual:resolvedDownloads.lowercaseString])
    {
        std::string err;
        auto modPath = (std::filesystem::path(launcher.modSession->document.installation().mods_directory) /
                        modName.UTF8String).string();
        if (xr_mod::set_mod_installation_file(modPath, url.lastPathComponent.UTF8String, err))
            [launcher.modMetadataCache removeObjectForKey:@((std::filesystem::path(modPath) / "meta.ini").c_str())];
        return;
    }
    NSAlert* offer = [NSAlert new];
    offer.messageText = @"Move package into the downloads folder?";
    offer.informativeText = [NSString stringWithFormat:
        @"“%@” will be moved into %@ so the next Reinstall can find it. Declining retains its current local path for Reinstall.",
        url.lastPathComponent, downloads.stringByAbbreviatingWithTildeInPath];
    [offer addButtonWithTitle:@"Move"];
    [offer addButtonWithTitle:@"Keep where it is"];
    if ([offer runModal] != NSAlertFirstButtonReturn) return;
    NSError* error = nil;
    if (![NSFileManager.defaultManager createDirectoryAtPath:downloads withIntermediateDirectories:YES attributes:nil error:&error])
    { show_message(@"Downloads", error.localizedDescription ?: @"Could not create the downloads folder."); return; }
    NSString* destName = url.lastPathComponent;
    NSString* destPath = [downloads stringByAppendingPathComponent:destName];
    if ([NSFileManager.defaultManager fileExistsAtPath:destPath])
    {
        NSString* stem = destName.stringByDeletingPathExtension;
        NSString* ext = destName.pathExtension;
        unsigned suffix = 2;
        do {
            destName = ext.length ? [NSString stringWithFormat:@"%@ %u.%@", stem, suffix++, ext]
                                 : [NSString stringWithFormat:@"%@ %u", stem, suffix++];
            destPath = [downloads stringByAppendingPathComponent:destName];
        } while ([NSFileManager.defaultManager fileExistsAtPath:destPath]);
    }
    NSURL* destURL = [NSURL fileURLWithPath:destPath];
    if (![NSFileManager.defaultManager moveItemAtURL:url toURL:destURL error:&error])
    { show_message(@"Downloads", error.localizedDescription ?: @"Could not move the package."); return; }
    std::string err;
    auto modPath = (std::filesystem::path(launcher.modSession->document.installation().mods_directory) /
                    modName.UTF8String).string();
    if (!xr_mod::set_mod_installation_file(modPath, destName.UTF8String, err))
        show_message(@"Install", @(err.c_str()));
    else
        [launcher.modMetadataCache removeObjectForKey:@((std::filesystem::path(modPath) / "meta.ini").c_str())];
}
- (void)installModURLs:(NSArray<NSURL*>*)urls
{
    [self installModURLs:urls beforeMod:nil];
}

- (void)installModURLs:(NSArray<NSURL*>*)urls beforeMod:(NSString*)anchor
{
    [self installModURLs:urls beforeMod:anchor targetSeparator:nil linkDirectories:NO];
}

- (void)installDroppedModURLs:(NSArray<NSURL*>*)urls beforeMod:(NSString*)anchor
{
    [self installDroppedModURLs:urls beforeMod:anchor targetSeparator:nil];
}

- (void)installDroppedModURLs:(NSArray<NSURL*>*)urls beforeMod:(NSString*)anchor targetSeparator:(NSString*)targetSeparator
{
    auto session = self.launcher.modSession;
    // Let AppKit finish the drag before presenting a confirmation modal.
    dispatch_async(dispatch_get_main_queue(), ^{
        if (session && session == self.launcher.modSession)
            [self installModURLs:urls beforeMod:anchor targetSeparator:targetSeparator linkDirectories:YES];
    });
}

- (void)installModURLs:(NSArray<NSURL*>*)urls
             beforeMod:(NSString*)anchor
       targetSeparator:(NSString*)targetSeparator
       linkDirectories:(BOOL)linkDirectories
{
    LauncherCoordinator* launcher = self.launcher;
    if (![launcher modsEditable] || !urls.count)
        return;

    NSMutableArray<NSURL*>* validURLs = [NSMutableArray new];
    for (NSURL* u in urls)
    {
        if (u.isFileURL) [validURLs addObject:u];
    }
    if (!validURLs.count) return;

    BOOL (^linkFolder)(NSURL*) = ^BOOL(NSURL* url) {
        BOOL directory = NO;
        return linkDirectories && [NSFileManager.defaultManager fileExistsAtPath:url.path isDirectory:&directory] && directory;
    };
    if (validURLs.count == 1)
    {
        NSURL* url = validURLs.firstObject;
        if (linkFolder(url)) [self installModSymlinkURL:url beforeMod:anchor targetSeparator:targetSeparator];
        else [self installModURL:url beforeMod:anchor targetSeparator:targetSeparator replaceName:nil
                      batchIndex:0 batchTotal:1 completion:nil];
        return;
    }

    auto session = launcher.modSession;
    __block NSUInteger index = 0;
    __block void (^advanceQueue)(void);

    void (^processCurrent)(void) = ^{
        if (index >= validURLs.count)
        {
            advanceQueue = nil;
            return;
        }

        if (session != launcher.modSession || ![launcher modsEditable] || session->document.dirty())
        {
            show_message(@"Install", @"Reload the modlist before installing another package.");
            advanceQueue = nil;
            return;
        }

        NSURL* currentURL = validURLs[index];
        void (^finished)(BOOL, BOOL, NSString*) = ^(BOOL succeeded, BOOL cancelled, NSString* errorDesc) {
            index++;
            if (index >= validURLs.count)
            {
                advanceQueue = nil;
                return;
            }

            NSUInteger remaining = validURLs.count - index;
            if (succeeded)
            {
                dispatch_async(dispatch_get_main_queue(), ^{
                    if (advanceQueue) advanceQueue();
                });
            }
            else
            {
                NSAlert* alert = [NSAlert new];
                if (cancelled)
                {
                    alert.messageText = [NSString stringWithFormat:@"Installation cancelled for “%@”.", currentURL.lastPathComponent];
                }
                else
                {
                    alert.messageText = [NSString stringWithFormat:@"Installation failed for “%@”.", currentURL.lastPathComponent];
                }
                alert.informativeText = [NSString stringWithFormat:@"Continue installing remaining %lu %@?",
                                         (unsigned long)remaining, remaining == 1 ? @"mod" : @"mods"];
                [alert addButtonWithTitle:@"Continue"];
                [alert addButtonWithTitle:@"Cancel batch"];
                if ([alert runModal] == NSAlertFirstButtonReturn)
                {
                    dispatch_async(dispatch_get_main_queue(), ^{
                        if (advanceQueue) advanceQueue();
                    });
                }
                else
                {
                    advanceQueue = nil;
                }
            }
        };
        if (linkFolder(currentURL)) {
            auto result = [self installModSymlinkURL:currentURL beforeMod:anchor targetSeparator:targetSeparator];
            finished(result == XRLinkInstallResult::Installed, result == XRLinkInstallResult::Cancelled, nil);
        } else {
            [self installModURL:currentURL beforeMod:anchor targetSeparator:targetSeparator replaceName:nil
                     batchIndex:index batchTotal:validURLs.count completion:finished];
        }
    };

    advanceQueue = processCurrent;
    processCurrent();
}

- (void)installModURL:(NSURL *)url
{
    LauncherCoordinator* launcher = self.launcher;
    [launcher installModURLs:@[url] beforeMod:nil];
}
- (void)installModURL:(NSURL*)url beforeMod:(NSString*)anchor
{
    [self.launcher installModURLs:@[url] beforeMod:anchor];
}
- (void)installModURL:(NSURL*)url beforeMod:(NSString*)anchor replaceName:(NSString*)replaceName
{
    [self installModURL:url beforeMod:anchor targetSeparator:nil replaceName:replaceName
             batchIndex:0 batchTotal:1 completion:nil];
}
- (void)installModURL:(NSURL*)url
            beforeMod:(NSString*)anchor
      targetSeparator:(NSString*)targetSeparator
          replaceName:(NSString*)replaceName
           batchIndex:(NSUInteger)batchIndex
           batchTotal:(NSUInteger)batchTotal
           completion:(void (^)(BOOL succeeded, BOOL cancelled, NSString* errorDesc))completion
{
    LauncherCoordinator* launcher = self.launcher;
    if (![launcher modsEditable] || launcher.modSession->document.dirty())
    {
        show_message(@"Install", @"Reload the modlist before installing another package.");
        if (completion) completion(NO, NO, @"Reload the modlist before installing another package.");
        return;
    }
    if (replaceName.length && std::filesystem::is_symlink(std::filesystem::path(launcher.modSession->document.installation().mods_directory) / replaceName.UTF8String)) {
        show_message(@"Install", @"Linked mods must use Install alongside with a new name.");
        if (completion) completion(NO, NO, @"Linked mods must use Install alongside."); return;
    }
    auto session = launcher.modSession;
    NSString* fingerprint = [launcher.modTargetFingerprint copy];
    session->busy = true;
    session->cancel = false;
    auto stage = std::make_shared<xr_mod::PackageStage>();
    auto mods = session->document.installation().mods_directory;
    NSAlert *progress = [NSAlert new];
    progress.messageText = batchTotal > 1
        ? [NSString stringWithFormat:@"Preparing mod package (%lu of %lu)…", (unsigned long)(batchIndex + 1), (unsigned long)batchTotal]
        : @"Preparing mod package…";
    progress.informativeText = @"Reading installer choices…";
    NSButton *cancel = [NSButton buttonWithTitle:@"Cancel installation" target:launcher action:@selector(cancelInstall:)];
    progress.accessoryView = cancel;
    [progress beginSheetModalForWindow:launcher.panel completionHandler:nil];
    progress.buttons.firstObject.hidden = YES;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
      std::string error;
      bool ok = stage->prepare(url.path.fileSystemRepresentation, mods, session->cancel, error);
      dispatch_async(dispatch_get_main_queue(), ^{
        [launcher.panel endSheet:progress.window];
        session->busy = false;
        if (!ok)
        {
            BOOL wasCancelled = (error == "Installation cancelled" || session->cancel);
            if (!wasCancelled) show_message(@"Install", @(error.c_str()));
            if (completion) completion(NO, wasCancelled, wasCancelled ? nil : @(error.c_str()));
            return;
        }
        try
        {
            auto layout = xr_mod::inspect_layout(stage->root());
            NSString* packageName = nil;
            NSString* packageAuthor = nil;
            NSString* packageVersion = nil;
            read_package_identity(stage->root(), layout, &packageName, &packageAuthor, &packageVersion);
            std::string selectionError;
            auto installation = session->document.installation();
            auto rows = session->document.rows();
            std::string base = InstallationService::working_directory().fileSystemRepresentation;
            std::vector<std::filesystem::path> enabledRoots{installation.overwrite_directory}, disabledRoots;
            for (auto i = rows.rbegin(); i != rows.rend(); ++i)
                if (i->enabled && !i->separator)
                    enabledRoots.push_back(std::filesystem::path(installation.mods_directory) / i->name);
            enabledRoots.push_back(base);
            for (auto &row : rows)
                if (!row.enabled && !row.separator)
                    disabledRoots.push_back(std::filesystem::path(installation.mods_directory) / row.name);
            std::map<std::string, int> activeCache;
            auto active = [enabledRoots = std::move(enabledRoots), disabledRoots = std::move(disabledRoots),
                           activeCache = std::move(activeCache)](const std::string &raw) mutable {
                std::string rel;
                if (!xr_mod::safe_package_path(raw, rel))
                    return -1;
                auto cached = activeCache.find(rel);
                if (cached != activeCache.end())
                    return cached->second;
                for (auto &root : enabledRoots)
                    if (std::filesystem::is_regular_file(root / rel))
                        return activeCache[rel] = 1;
                for (auto &root : disabledRoots)
                    if (std::filesystem::is_regular_file(root / rel))
                        return activeCache[rel] = 0;
                return activeCache[rel] = -1;
            };
            auto mapping = xr_choose_mod_content(stage->root(), layout, active, selectionError);
            if (mapping.empty())
            {
                if (!selectionError.empty())
                    show_message(@"Installer", @(selectionError.c_str()));
                if (completion) completion(NO, selectionError.empty(), selectionError.empty() ? nil : @(selectionError.c_str()));
                return;
            }
            std::string chosen;
            std::string matched;
            bool replace = false;
            auto updateMode = xr_mod::ModUpdateMode::Replace;
            NSPopUpButton* updateChoice = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 0, 420, 26) pullsDown:NO];
            [updateChoice addItemsWithTitles:@[@"Replace — remove obsolete files", @"Merge — retain files absent from package"]];
            updateChoice.toolTip = @"Both modes retain one complete previous version for Restore.";
            NSButton *enable = [NSButton checkboxWithTitle:@"Enable after installing" target:nil action:nil];
            enable.state = NSControlStateValueOn;
            NSPopUpButton *place = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 0, 420, 26) pullsDown:NO];
            [place addItemWithTitle:@"End of list (highest priority)"];
            place.lastItem.tag = -1;
            std::string err;
            if (replaceName.length)
            {
                chosen = replaceName.UTF8String;
                matched = chosen;
                replace = true;
                NSAlert* confirm = [NSAlert new];
                confirm.messageText = [NSString stringWithFormat:@"Install into “%s”?", matched.c_str()];
                NSString* affected = [self affectedProfilesForMod:@(matched.c_str())];
                if (!affected) { if (completion) completion(NO, NO, @"Could not inspect affected profiles."); return; }
                confirm.informativeText = [NSString stringWithFormat:
                    @"Target: %s\nPackage: %@\nChoose Replace (default) or Merge below.\n%zu selected files. Retains one complete previous version. Profile positions and enable states stay unchanged. Affected profiles: %@.",
                    matched.c_str(), url.path, mapping.size(), affected];
                confirm.accessoryView = updateChoice;
                [confirm addButtonWithTitle:@"Install"]; [confirm addButtonWithTitle:@"Cancel"];
                if ([confirm runModal] != NSAlertFirstButtonReturn)
                {
                    if (completion) completion(NO, YES, nil);
                    return;
                }
                updateMode = updateChoice.indexOfSelectedItem == 1 ? xr_mod::ModUpdateMode::Merge : xr_mod::ModUpdateMode::Replace;
                if (launcher.modSession != session || ![fingerprint isEqual:[launcher modSelectionFingerprint]] ||
                    !session->document.unchanged(err))
                {
                    show_message(@"Install", @"Selection changed. Reload and try again.");
                    if (completion) completion(NO, NO, @"Selection changed. Reload and try again.");
                    return;
                }
            }
            else
            {
                NSAlert *name = [NSAlert new];
                name.messageText = batchTotal > 1
                    ? [NSString stringWithFormat:@"Install mod (%lu of %lu)", (unsigned long)(batchIndex + 1), (unsigned long)batchTotal]
                    : @"Install mod";
                BOOL lockedPlacement = anchor != nil || targetSeparator.length > 0;
                NSString* placement = targetSeparator.length
                    ? [NSString stringWithFormat:@" It will appear at the end of “%@”.",
                       [launcher separatorTitle:@{@"name": targetSeparator}]]
                    : (anchor.length ? [NSString stringWithFormat:@" It will appear before “%@”.", anchor]
                                     : (anchor ? @" It will appear at the end of the list." : @""));
                name.informativeText = [NSString stringWithFormat:@"%zu selected files.%@", mapping.size(), placement];
                NSString* suggested = entry_name_with_author(packageName, packageAuthor,
                                                                url.lastPathComponent.stringByDeletingPathExtension);
                NSTextField *field = [NSTextField textFieldWithString:suggested];
                field.frame = NSMakeRect(0, 0, 420, 24);
                // Place under: the end of a separator's section, or the end of the list.
                NSString *lastPlace = [NSUserDefaults.standardUserDefaults stringForKey:@"ModInstallSeparator"];
                for (size_t i = 0; i < rows.size(); ++i)
                    if (rows[i].separator)
                    {
                        NSString *title = [launcher separatorTitle:@{@"name" : @(rows[i].name.c_str())}];
                        [place addItemWithTitle:[@"Under: " stringByAppendingString:title]];
                        place.lastItem.tag = (NSInteger)i;
                        place.lastItem.representedObject = @(rows[i].name.c_str());
                        if ([lastPlace isEqualToString:place.lastItem.representedObject])
                            [place selectItem:place.lastItem];
                    }
                NSStackView *options = [NSStackView stackViewWithViews:@[ field, place, enable ]];
                options.orientation = NSUserInterfaceLayoutOrientationVertical;
                options.alignment = NSLayoutAttributeLeading;
                place.hidden = lockedPlacement;
                options.frame = NSMakeRect(0, 0, 420, lockedPlacement ? 62 : 90);
                name.accessoryView = options;
                name.window.initialFirstResponder = field;
                [name addButtonWithTitle:@"Install"];
                [name addButtonWithTitle:@"Cancel"];
                if ([name runModal] != NSAlertFirstButtonReturn)
                {
                    if (completion) completion(NO, YES, nil);
                    return;
                }
                chosen = field.stringValue.UTF8String;
                if (launcher.modSession != session || ![fingerprint isEqual:[launcher modSelectionFingerprint]] ||
                    !session->document.unchanged(err))
                {
                    show_message(@"Install", @"The profile changed while preparing the package. Reload and try again.");
                    if (completion) completion(NO, NO, @"The profile changed while preparing the package. Reload and try again.");
                    return;
                }
                // Match the edited name, never package contents or a fuzzy suggestion.
                for (;;)
                {
                    auto candidates = xr_mod::find_update_candidates(chosen, mods, session->cancel);
                    if (session->cancel)
                    {
                        if (completion) completion(NO, YES, nil);
                        return;
                    }
                    if (candidates.empty()) break;
                    matched = candidates.front();
                    NSAlert* duplicate = [NSAlert new];
                    duplicate.messageText = @"A mod with this name already exists";
                    duplicate.informativeText = [NSString stringWithFormat:@"Install alongside “%s” with a new name, or replace its complete folder.", matched.c_str()];
                    std::string baseName = chosen + " (new)";
                    std::string unique = baseName;
                    unsigned suffix = 2;
                    while (!xr_mod::find_update_candidates(unique, mods, session->cancel).empty())
                        unique = baseName + " " + std::to_string(suffix++);
                    NSTextField* newName = [NSTextField textFieldWithString:@(unique.c_str())];
                    newName.frame = NSMakeRect(0, 0, 420, 24);
                    duplicate.accessoryView = newName;
                    duplicate.window.initialFirstResponder = newName;
                    [duplicate addButtonWithTitle:@"Install alongside"];
                    [duplicate addButtonWithTitle:@"Replace existing"];
                    [duplicate addButtonWithTitle:@"Cancel"];
                    if (std::filesystem::is_symlink(std::filesystem::path(mods)/matched)) {
                        duplicate.buttons[1].enabled = NO;
                        duplicate.informativeText = @"This mod is linked. Install alongside with a new name to keep the external folder unchanged.";
                    }
                    auto choice = [duplicate runModal];
                    if (choice == NSAlertSecondButtonReturn) { replace = true; break; }
                    if (choice != NSAlertFirstButtonReturn)
                    {
                        if (completion) completion(NO, YES, nil);
                        return;
                    }
                    chosen = newName.stringValue.UTF8String;
                    matched.clear();
                }
                if (replace)
                {
                    NSAlert* confirm = [NSAlert new];
                    confirm.messageText = [NSString stringWithFormat:@"Replace “%s”?", matched.c_str()];
                    NSMutableArray* references = [NSMutableArray new];
                    for (const auto& profileName : installation.profiles)
                    {
                        xr_mod::ModList profileList;
                        if (!xr_mod::read_mo2_modlist(installation, profileName, profileList, err, false))
                        {
                            show_message(@"Install", @(err.c_str()));
                            if (completion) completion(NO, NO, @(err.c_str()));
                            return;
                        }
                        for (const auto& entry : profileList.entries) if (entry.name == matched)
                        { [references addObject:@(profileName.c_str())]; break; }
                    }
                    confirm.informativeText = [NSString stringWithFormat:@"Target: %s\nPackage: %@\nChoose Replace (default) or Merge below.\nRetains one complete previous version. Profile positions and enable states stay unchanged. Affected profiles: %@.", matched.c_str(), url.path, references.count ? [references componentsJoinedByString:@", "] : @"no profiles"];
                    confirm.accessoryView = updateChoice;
                    [confirm addButtonWithTitle:@"Install"]; [confirm addButtonWithTitle:@"Cancel"];
                    if ([confirm runModal] != NSAlertFirstButtonReturn)
                    {
                        if (completion) completion(NO, YES, nil);
                        return;
                    }
                    updateMode = updateChoice.indexOfSelectedItem == 1 ? xr_mod::ModUpdateMode::Merge : xr_mod::ModUpdateMode::Replace;
                    if (launcher.modSession != session || ![fingerprint isEqual:[launcher modSelectionFingerprint]] ||
                        !session->document.unchanged(err))
                    {
                        show_message(@"Install", @"Selection changed. Reload and try again.");
                        if (completion) completion(NO, NO, @"Selection changed. Reload and try again.");
                        return;
                    }
                }
                if (!lockedPlacement)
                    [NSUserDefaults.standardUserDefaults setObject:place.selectedItem.representedObject ?: @""
                                                            forKey:@"ModInstallSeparator"];
            }
            void (^writePackageVersion)(NSString*) = ^(NSString* modName) {
              if (!packageVersion.length || !modName.length) return;
              std::string metaError;
              auto dir = (std::filesystem::path(mods) / modName.UTF8String).string();
              if (!xr_mod::set_mod_version(dir, packageVersion.UTF8String, metaError))
                  show_message(@"Install", @(metaError.c_str()));
              [launcher.modMetadataCache removeObjectForKey:@((std::filesystem::path(dir) / "meta.ini").c_str())];
            };
            void (^finish)(void) = ^{
              std::string err;
              try {
                if (launcher.modSession != session || ![fingerprint isEqual:[launcher modSelectionFingerprint]])
                {
                    show_message(@"Install", @"Profile selection changed. Reload and try again.");
                    if (completion) completion(NO, NO, @"Profile selection changed. Reload and try again.");
                    return;
                }
                xr_mod::ProfileMutationLock guard(session->document, err);
                if (!guard.owns(session->document) || !session->document.unchanged(err))
                {
                    show_message(@"Install", @(err.c_str()));
                    if (completion) completion(NO, NO, @(err.c_str()));
                    return;
                }
                if (replace)
                {
                    guard.release();
                    auto working = std::make_shared<xr_mod::ProfileDocument>(session->document);
                    session->busy = true;
                    progress.messageText = @"Preparing verified backup and update…";
                    progress.informativeText = @"The live mod and prior recovery point remain unchanged until publication.";
                    [progress beginSheetModalForWindow:launcher.panel completionHandler:nil]; progress.buttons.firstObject.hidden = YES;
                    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
                        std::string error;
                        xr_mod::ProfileMutationLock updateGuard(*working, error);
                        bool ok = updateGuard.owns(*working) && xr_mod::replace_mod(*stage, mapping, matched, *working, updateGuard,
                            session->cancel, error, packageVersion.UTF8String ?: "", url.path.fileSystemRepresentation, updateMode);
                        updateGuard.release();
                        dispatch_async(dispatch_get_main_queue(), ^{
                            [launcher.panel endSheet:progress.window]; session->busy = false;
                            if (session != launcher.modSession) return;
                            if (!ok) {
                                show_message(@"Install", @(error.c_str())); [launcher revertMods:nil];
                                if (completion) completion(NO, session->cancel, @(error.c_str())); return;
                            }
                            [launcher clearModHistory];
                            auto replacedPath = (std::filesystem::path(mods) / matched).string();
                            [launcher.modMetadataCache removeObjectForKey:@((std::filesystem::path(replacedPath) / "meta.ini").c_str())];
                            xr_scan_cache::drop_listing(scanInstallation(launcher), *session->inventory, replacedPath, true);
                            [launcher updateModRows];
                            launcher.modsStatus.stringValue = [NSString stringWithFormat:@"%@ %s.", updateMode == xr_mod::ModUpdateMode::Merge ? @"Merged" : @"Replaced", matched.c_str()];
                            [launcher offerMovePackage:url intoDownloadsForMod:@(matched.c_str())];
                            if (completion) completion(YES, NO, nil);
                        });
                    });
                    return;
                }
                // Alongside installs preserve the existing mod and its enable state.
                if (!stage->publish(chosen, mapping, mods, session->cancel, err))
                {
                    show_message(@"Install", @(err.c_str()));
                    if (completion) completion(NO, NO, @(err.c_str()));
                    return;
                }
                xr_mod::ensure_mod_metadata((std::filesystem::path(mods) / chosen).string(), err);
                writePackageVersion(@(chosen.c_str()));
                size_t target = session->document.rows().size();
                if (targetSeparator.length)
                {
                    target = [self documentIndexAtEndOfSeparator:targetSeparator];
                }
                else if (anchor)
                {
                    if (anchor.length)
                    {
                        auto found = std::find_if(rows.begin(), rows.end(), [&](const auto& r) { return r.name == anchor.UTF8String; });
                        if (found == rows.end())
                        {
                            target = session->document.rows().size();
                        }
                        else
                        {
                            target = std::distance(rows.begin(), found);
                        }
                    }
                }
                else if (place.selectedTag >= 0)
                    for (size_t i = place.selectedTag + 1; i < rows.size(); ++i)
                        if (rows[i].separator) { target = i; break; }
                if (!session->document.add_disabled(chosen, err))
                {
                    show_message(@"Install", @(err.c_str()));
                    guard.release();
                    [launcher revertMods:nil];
                    if (completion) completion(NO, NO, @(err.c_str()));
                    return;
                }
                size_t last = session->document.rows().size() - 1;
                bool ok = target == last || session->document.move(last, target, err);
                if (ok && enable.state == NSControlStateValueOn) ok = session->document.toggle(target, err);
                if (ok) ok = session->document.save(err, &guard);
                if (!ok)
                {
                    show_message(@"Install", [@(err.c_str()) stringByAppendingString:@" New folder remains disabled/unlisted; previous profile is retained. Reload to recover."]);
                    guard.release();
                    [launcher revertMods:nil];
                    if (completion) completion(NO, NO, @(err.c_str()));
                    return;
                }
                [launcher clearModHistory];
                if (targetSeparator.length && [launcher.collapsedSeparators containsObject:targetSeparator])
                {
                    [launcher.collapsedSeparators removeObject:targetSeparator];
                    [launcher saveModView];
                }
                if (session->inventory)
                {
                    auto installedPath = (std::filesystem::path(mods) / chosen).string();
                    xr_scan_cache::drop_listing(scanInstallation(launcher), *session->inventory, installedPath, true);
                }
                launcher.modConflictAnchor = nil;
                [launcher updateModRows];
                NSUInteger displayed = [launcher.visibleModIndexes indexOfObject:@(target)];
                if (displayed != NSNotFound)
                {
                    [launcher.modsTable selectRowIndexes:[NSIndexSet indexSetWithIndex:displayed] byExtendingSelection:NO];
                    [launcher.modsTable scrollRowToVisible:displayed];
                }
                [launcher offerMovePackage:url intoDownloadsForMod:@(chosen.c_str())];
                if (completion) completion(YES, NO, nil);
              } catch (const std::exception& e) {
                  show_message(@"Install", @(e.what()));
                  if (completion) completion(NO, NO, @(e.what()));
              }
            };
            session->busy = true;
            progress.messageText = batchTotal > 1
                ? [NSString stringWithFormat:@"Extracting selected files (%lu of %lu)…", (unsigned long)(batchIndex + 1), (unsigned long)batchTotal]
                : @"Extracting selected files…";
            progress.informativeText = @"Preparing your chosen content. Unselected files will not be installed.";
            [progress beginSheetModalForWindow:launcher.panel completionHandler:nil];
            progress.buttons.firstObject.hidden = YES;
            dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
              std::string extractionError;
              uint64_t reported = 0;
              bool extracted = stage->materialize(mapping, session->cancel, extractionError,
                  [&](size_t files, uint64_t bytes) {
                    if (bytes - reported < 4 * 1024 * 1024) return;
                    reported = bytes;
                    // The block runs after this lambda is destroyed. Copy the
                    // alert out of the [&] capture before the block retains it.
                    NSAlert *progressAlert = progress;
                    size_t extractedEntries = files;
                    double extractedMiB = static_cast<double>(bytes) / 1048576.0;
                    dispatch_async(dispatch_get_main_queue(), ^{
                      progressAlert.informativeText = [NSString stringWithFormat:@"%zu entries · %.1f MiB extracted.", extractedEntries, extractedMiB];
                    });
                  });
              dispatch_async(dispatch_get_main_queue(), ^{
                [launcher.panel endSheet:progress.window]; session->busy = false;
                if (!extracted)
                {
                    BOOL wasCancelled = (extractionError == "Installation cancelled" || session->cancel);
                    if (!wasCancelled) show_message(@"Install", @(extractionError.c_str()));
                    if (completion) completion(NO, wasCancelled, wasCancelled ? nil : @(extractionError.c_str()));
                    return;
                }
                finish();
              });
            });
        }
        catch (const std::exception &e)
        {
            show_message(@"Installer", @(e.what()));
            if (completion) completion(NO, NO, @(e.what()));
        }
      });
    });
}
- (void)installMod:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    if (![launcher modsEditable])
        return;
    NSOpenPanel *picker = [NSOpenPanel openPanel];
    picker.canChooseFiles = YES;
    picker.canChooseDirectories = YES;
    picker.allowsMultipleSelection = YES;
    [picker beginSheetModalForWindow:launcher.panel
                   completionHandler:^(NSModalResponse result) {
                     if (result == NSModalResponseOK && picker.URLs.count > 0)
                         [launcher installModURLs:picker.URLs];
                   }];
}
- (void)installModToSeparator:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSInteger index = [launcher contextModIndex:sender];
    if (![launcher modsEditable] || index < 0 || index >= (NSInteger)launcher.mods.count)
        return;
    NSDictionary* row = launcher.mods[index];
    if (![row[@"separator"] boolValue]) return;
    NSString* separatorName = row[@"name"];
    NSOpenPanel* picker = [NSOpenPanel openPanel];
    picker.canChooseFiles = YES;
    picker.canChooseDirectories = YES;
    picker.allowsMultipleSelection = YES;
    [picker beginSheetModalForWindow:launcher.panel completionHandler:^(NSModalResponse result) {
        if (result == NSModalResponseOK && picker.URLs.count > 0)
            [self installModURLs:picker.URLs beforeMod:nil targetSeparator:separatorName linkDirectories:NO];
    }];
}
- (NSString*)affectedProfilesForMod:(NSString*)name
{
    auto installation = self.launcher.modSession->document.installation();
    NSMutableArray* affected = [NSMutableArray new]; std::string error;
    for (const auto& profile : installation.profiles) {
        xr_mod::ModList list;
        if (!xr_mod::read_mo2_modlist(installation, profile, list, error, false)) {
            show_message(@"Mod update", @(error.c_str())); return nil;
        }
        for (const auto& entry : list.entries) if (entry.name == name.UTF8String) {
            [affected addObject:@(profile.c_str())]; break;
        }
    }
    return affected.count ? [affected componentsJoinedByString:@", "] : @"no profiles";
}
- (void)refreshOverwriteRow
{
    auto session = self.launcher.modSession; if (!session) return;
    if (self.overwriteCountCancel) *self.overwriteCountCancel = true;
    auto token = std::make_shared<std::atomic_bool>(false);
    self.overwriteCountCancel = token;
    auto root = session->document.installation().overwrite_directory;
    __weak ModlistPageController* weak = self;
    ModSessionService::begin_conflict_scan(ModSessionService::ConflictScanKind::overwrite);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        NSUInteger count = 0; BOOL readable = YES;
        try {
            std::error_code ec;
            if (std::filesystem::exists(root, ec))
                for (const auto& file : xr_mod::browse_mod_files(root, *token)) if (!file.directory) ++count;
            if (ec) readable = NO;
        } catch (...) { readable = NO; }
        ModSessionService::end_conflict_scan(ModSessionService::ConflictScanKind::overwrite);
        dispatch_async(dispatch_get_main_queue(), ^{
            ModlistPageController* strong = weak; if (!strong || *token || strong.launcher.modSession != session) return;
            strong.contentDelegate.overwriteCount = readable
                ? [NSString stringWithFormat:@"%lu %@", (unsigned long)count, count == 1 ? @"file" : @"files"]
                : @"Unreadable";
            NSTableView* table = strong.launcher.modsTable;
            NSInteger row = strong.launcher.visibleModIndexes.count;
            if ([strong.contentDelegate isOverwriteRow:row] && row < table.numberOfRows) {
                XROverwriteRow* view = (XROverwriteRow*)[table rowViewAtRow:row makeIfNecessary:NO];
                if ([view isKindOfClass:XROverwriteRow.class]) {
                    view.title = [NSString stringWithFormat:@"OVERWRITE  (%@)", strong.contentDelegate.overwriteCount];
                    view.accessibilityLabel = [view.title stringByAppendingString:@", highest priority"];
                    view.needsLayout = YES;
                }
            }
        });
    });
}
- (void)showOverwriteFiles:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    self.browsingOverwrite = YES;
    [launcher.modsTable deselectAll:nil];
    launcher.modDetailTabPicker.selectedSegment = 0;
    [launcher modDetailTabChanged:nil]; [launcher setModDetailsVisible:YES]; [launcher updateModDetails];
}
- (void)revealOverwrite:(id)sender
{
    if (!self.launcher.modSession) return;
    NSString* path = @(self.launcher.modSession->document.installation().overwrite_directory.c_str());
    [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[[NSURL fileURLWithPath:path]]];
}
- (void)duplicateMod:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    if (![launcher modsEditable] || launcher.modSession->document.dirty()) return;
    NSInteger index = [launcher contextModIndex:sender];
    if (index < 0 || [launcher contextModNames:sender].count != 1) return;
    NSString* source = launcher.mods[index][@"name"];
    auto session = launcher.modSession; NSString* fingerprint = launcher.modTargetFingerprint;
    NSAlert* prompt = [NSAlert new]; prompt.messageText = @"Duplicate mod";
    prompt.informativeText = @"Copies this mod’s files into a new folder and adds the duplicate disabled directly below the original.";
    NSTextField* field = [NSTextField textFieldWithString:[source stringByAppendingString:@" copy"]]; field.frame = NSMakeRect(0, 0, 420, 24);
    prompt.accessoryView = field; prompt.window.initialFirstResponder = field;
    [prompt addButtonWithTitle:@"Duplicate"]; [prompt addButtonWithTitle:@"Cancel"];
    if ([prompt runModal] != NSAlertFirstButtonReturn || session != launcher.modSession || ![fingerprint isEqual:[launcher modSelectionFingerprint]]) return;
    NSString* name = [field.stringValue copy];
    if (!acceptable_entry_name(name)) { show_message(@"Duplicate", @"Enter a unique mod folder name without path separators."); return; }
    NSAlert* progress = [NSAlert new]; progress.messageText = @"Copying mod files…";
    progress.informativeText = @"Verifying the copy before publication and profile saving.";
    progress.accessoryView = [NSButton buttonWithTitle:@"Cancel" target:launcher action:@selector(cancelInstall:)];
    session->busy = true; session->cancel = false;
    [progress beginSheetModalForWindow:launcher.panel completionHandler:nil]; progress.buttons.firstObject.hidden = YES;
    auto working = std::make_shared<xr_mod::ProfileDocument>(session->document);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        std::string error;
        xr_mod::ProfileMutationLock guard(*working, error);
        bool ok = guard.owns(*working) && xr_mod::duplicate_mod(source.UTF8String, name.UTF8String, *working, guard, session->cancel, error);
        guard.release();
        dispatch_async(dispatch_get_main_queue(), ^{
            [launcher.panel endSheet:progress.window]; session->busy = false;
            if (session != launcher.modSession) return;
            if (ok) session->document = *working;
            if (!ok && !session->cancel) show_message(@"Duplicate", @(error.c_str()));
            auto mods = session->document.installation().mods_directory;
            xr_scan_cache::drop_listing(scanInstallation(launcher), *session->inventory, (std::filesystem::path(mods)/name.UTF8String).string(), true);
            [launcher clearModHistory]; [launcher updateModRows];
            if (ok) {
                [launcher filterMods:nil keepingSelection:@[name]];
                if (launcher.modsTable.selectedRow >= 0)
                    [launcher.modsTable scrollRowToVisible:launcher.modsTable.selectedRow];
                [launcher updateModDetails];
            }
        });
    });
}
- (void)installNewModVersion:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSInteger index = [launcher contextModIndex:sender];
    if (![launcher modsEditable] || index < 0) return;
    NSString* name = launcher.mods[index][@"name"];
    auto session = launcher.modSession; NSString* fingerprint = launcher.modTargetFingerprint;
    NSOpenPanel* picker = [NSOpenPanel openPanel]; picker.canChooseFiles = YES; picker.canChooseDirectories = YES;
    picker.allowsMultipleSelection = NO; picker.prompt = @"Choose package";
    picker.message = [NSString stringWithFormat:@"Choose a local archive or folder for “%@”. The installed folder name remains unchanged.", name];
    [picker beginSheetModalForWindow:launcher.panel completionHandler:^(NSModalResponse result) {
        if (result == NSModalResponseOK && session == launcher.modSession && [fingerprint isEqual:[launcher modSelectionFingerprint]])
            [launcher installModURL:picker.URL beforeMod:nil replaceName:name];
    }];
}
- (void)restorePreviousModVersion:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSInteger index = [launcher contextModIndex:sender];
    if (![launcher modsEditable] || index < 0) return;
    NSString* name = launcher.mods[index][@"name"];
    auto session = launcher.modSession; NSString* fingerprint = launcher.modTargetFingerprint;
    NSString* affected = [self affectedProfilesForMod:name]; if (!affected) return;
    NSAlert* confirm = [NSAlert new]; confirm.messageText = [NSString stringWithFormat:@"Restore previous version of “%@”?", name];
    confirm.informativeText = [NSString stringWithFormat:@"Exchanges the current and retained complete versions. Restore again to reverse this. Shared files change for: %@. Profile positions and enable states stay unchanged. Takes effect on the next game start.", affected];
    [confirm addButtonWithTitle:@"Restore"]; [confirm addButtonWithTitle:@"Cancel"];
    if ([confirm runModal] != NSAlertFirstButtonReturn || session != launcher.modSession || ![fingerprint isEqual:[launcher modSelectionFingerprint]]) return;
    auto working = std::make_shared<xr_mod::ProfileDocument>(session->document);
    NSAlert* progress = [NSAlert new]; progress.messageText = @"Preparing verified restore…";
    progress.accessoryView = [NSButton buttonWithTitle:@"Cancel" target:launcher action:@selector(cancelInstall:)];
    session->busy = true; session->cancel = false;
    [progress beginSheetModalForWindow:launcher.panel completionHandler:nil]; progress.buttons.firstObject.hidden = YES;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        std::string error; xr_mod::ProfileMutationLock guard(*working, error);
        bool ok = guard.owns(*working) && xr_mod::restore_mod_version(name.UTF8String, *working, guard, session->cancel, error);
        guard.release();
        dispatch_async(dispatch_get_main_queue(), ^{
            [launcher.panel endSheet:progress.window]; session->busy = false;
            if (session != launcher.modSession) return;
            if (!ok) { show_message(@"Restore", @(error.c_str())); [launcher revertMods:nil]; return; }
            auto root = (std::filesystem::path(session->document.installation().mods_directory) / name.UTF8String).string();
            xr_scan_cache::drop_listing(scanInstallation(launcher), *session->inventory, root, true);
            [launcher.modMetadataCache removeAllObjects]; [launcher clearModHistory]; [launcher updateModRows];
        });
    });
}
- (void)reinstallMod:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    if (![launcher modsEditable]) return;
    NSInteger index = [launcher contextModIndex:sender];
    if (index < 0) index = [launcher modIndexForRow:launcher.modsTable.selectedRow];
    if (index < 0 || index >= (NSInteger)launcher.mods.count) return;
    NSDictionary* mod = launcher.mods[index];
    if ([mod[@"separator"] boolValue] || [mod[@"unlisted"] boolValue])
    {
        show_message(@"Reinstall", @"Separators and unlisted rows cannot be reinstalled.");
        return;
    }
    NSString* name = mod[@"name"];
    NSString* archive = mod[@"metadata"][@"installationfile"];
    NSString* downloads = [launcher downloadDirectory];
    void (^runWithURL)(NSURL*) = ^(NSURL* url) {
        [launcher installModURL:url beforeMod:nil replaceName:name];
    };
    BOOL isDir = NO;
    if (archive.isAbsolutePath && [NSFileManager.defaultManager fileExistsAtPath:archive]) {
        runWithURL([NSURL fileURLWithPath:archive]); return;
    }
    if (archive.length && downloads.length)
    {
        NSString* candidate = [downloads stringByAppendingPathComponent:archive.lastPathComponent];
        if ([NSFileManager.defaultManager fileExistsAtPath:candidate isDirectory:&isDir] && !isDir)
        {
            runWithURL([NSURL fileURLWithPath:candidate]);
            return;
        }
    }
    NSOpenPanel* picker = [NSOpenPanel openPanel];
    picker.canChooseFiles = YES;
    picker.canChooseDirectories = YES;
    picker.allowsMultipleSelection = NO;
    picker.prompt = @"Reinstall";
    picker.message = archive.length
        ? [NSString stringWithFormat:@"Could not find “%@” in downloads. Choose the package or folder to reinstall “%@”.", archive.lastPathComponent, name]
        : [NSString stringWithFormat:@"Choose the package or folder to reinstall “%@”.", name];
    if (downloads.length) picker.directoryURL = [NSURL fileURLWithPath:downloads isDirectory:YES];
    [picker beginSheetModalForWindow:launcher.panel completionHandler:^(NSModalResponse result) {
        if (result == NSModalResponseOK) runWithURL(picker.URL);
    }];
}
- (id<NSPasteboardWriting>)tableView:(NSTableView *)table pasteboardWriterForRow:(NSInteger)row
{
    LauncherCoordinator* launcher = self.launcher;
    NSDictionary* mod = [launcher modAtRow:row];
    if (table != launcher.modsTable || ![launcher modsEditable] || !mod[@"name"] || [mod[@"unlisted"] boolValue])
        return nil;
    launcher.modDragSnapshot = [launcher modDocumentSnapshot];
    launcher.modDragProfile = @(launcher.modSession->document.path().c_str());
    launcher.modDragTarget = [launcher modSelectionFingerprint];
    NSPasteboardItem *item = [NSPasteboardItem new];
    [item setString:mod[@"name"] forType:@"com.elseform.mod-row"];
    return item;
}
- (NSData*)modDocumentSnapshot
{
    LauncherCoordinator* launcher = self.launcher;
    const auto bytes = launcher.modSession->document.serialize();
    return [NSData dataWithBytes:bytes.data() length:bytes.size()];
}
- (BOOL)dragInfoContainsSeparator:(id<NSDraggingInfo>)info
{
    if (info.draggingSource != self.launcher.modsTable) return NO;
    const auto& rows = self.launcher.modSession->document.rows();
    for (NSPasteboardItem* item in info.draggingPasteboard.pasteboardItems)
    {
        NSString* name = [item stringForType:@"com.elseform.mod-row"];
        if (!name.length) continue;
        auto found = std::find_if(rows.begin(), rows.end(), [&](const auto& row) {
            return row.separator && row.name == name.UTF8String;
        });
        if (found != rows.end()) return YES;
    }
    return NO;
}
- (BOOL)visibleSpanOfSeparator:(NSString*)name lastRow:(NSInteger*)lastRow
{
    LauncherCoordinator* launcher = self.launcher;
    NSInteger separatorRow = -1;
    NSInteger last = -1;
    for (NSInteger row = 0; row < (NSInteger)launcher.visibleModIndexes.count; ++row)
    {
        NSDictionary* mod = [launcher modAtRow:row];
        if (separatorRow < 0)
        {
            if ([mod[@"separator"] boolValue] && [mod[@"name"] isEqual:name])
                separatorRow = last = row;
            continue;
        }
        if ([mod[@"separator"] boolValue]) break;
        last = row;
    }
    if (separatorRow < 0) return NO;
    if (lastRow) *lastRow = last;
    return YES;
}
- (void)cancelSpringDragStateAndCollapse:(BOOL)adjustScroll
{
    if (self.springHoverWorkItem)
    {
        dispatch_block_cancel(self.springHoverWorkItem);
        self.springHoverWorkItem = nil;
    }
    self.springHoverSeparator = nil;
    NSString* expanded = self.springExpandedSeparator;
    self.springExpandedSeparator = nil;
    if (!expanded.length) return;

    LauncherCoordinator* launcher = self.launcher;
    NSInteger lastRow = -1;
    [self visibleSpanOfSeparator:expanded lastRow:&lastRow];
    NSUInteger separatorIndex = [launcher.visibleModIndexes indexOfObjectPassingTest:
        ^BOOL(NSNumber* index, NSUInteger, BOOL*) {
            NSDictionary* mod = launcher.mods[index.unsignedIntegerValue];
            return [mod[@"separator"] boolValue] && [mod[@"name"] isEqual:expanded];
        }];
    NSInteger separatorRow = separatorIndex == NSNotFound ? -1 : (NSInteger)separatorIndex;
    NSScrollView* scroll = launcher.modsTable.enclosingScrollView;
    NSPoint origin = scroll ? scroll.contentView.bounds.origin : NSZeroPoint;
    CGFloat removedHeight = 0;
    BOOL removedAboveViewport = NO;
    if (separatorRow >= 0 && lastRow > separatorRow)
    {
        NSRect separatorRect = [launcher.modsTable rectOfRow:separatorRow];
        NSRect lastRect = [launcher.modsTable rectOfRow:lastRow];
        removedHeight = NSMaxY(lastRect) - NSMaxY(separatorRect);
        removedAboveViewport = NSMaxY(separatorRect) <= origin.y;
    }
    [launcher.collapsedSeparators addObject:expanded];
    [launcher filterMods:nil];
    if (adjustScroll && scroll && removedAboveViewport && removedHeight > 0)
    {
        origin.y = MAX(0, origin.y - removedHeight);
        [scroll.contentView scrollPoint:origin];
        [scroll reflectScrolledClipView:scroll.contentView];
    }
}
- (void)modTableDraggingExited
{
    [self cancelSpringDragStateAndCollapse:YES];
}
- (void)modTableDraggingEnded
{
    [self cancelSpringDragStateAndCollapse:YES];
}
- (void)tableView:(NSTableView*)table draggingSession:(NSDraggingSession*)session
    endedAtPoint:(NSPoint)point operation:(NSDragOperation)operation
{
    LauncherCoordinator* launcher = self.launcher;
    if (table == launcher.modsTable)
    {
        [self modTableDraggingEnded];
        launcher.modDragSnapshot = nil; launcher.modDragProfile = nil; launcher.modDragTarget = nil;
    }
}
- (NSDragOperation)tableView:(NSTableView *)table
                validateDrop:(id<NSDraggingInfo>)info
                 proposedRow:(NSInteger)row
       proposedDropOperation:(NSTableViewDropOperation)operation
{
    LauncherCoordinator* launcher = self.launcher;
    if (table != launcher.modsTable || ![launcher modsEditable] || row < 0 || row > (NSInteger)launcher.visibleModIndexes.count)
        return NSDragOperationNone;
    BOOL draggingSeparator = [self dragInfoContainsSeparator:info];
    NSDictionary* proposed = row < (NSInteger)launcher.visibleModIndexes.count ? [launcher modAtRow:row] : nil;
    BOOL dropOnSeparator = operation == NSTableViewDropOn && [proposed[@"separator"] boolValue] && !draggingSeparator;

    if (self.springExpandedSeparator.length)
    {
        NSInteger lastRow = -1;
        [self visibleSpanOfSeparator:self.springExpandedSeparator lastRow:&lastRow];
        NSUInteger separatorRow = [launcher.visibleModIndexes indexOfObjectPassingTest:
            ^BOOL(NSNumber* index, NSUInteger, BOOL*) {
                NSDictionary* mod = launcher.mods[index.unsignedIntegerValue];
                return [mod[@"separator"] boolValue] && [mod[@"name"] isEqual:self.springExpandedSeparator];
            }];
        BOOL insideExpanded = separatorRow != NSNotFound &&
            ((dropOnSeparator && row == (NSInteger)separatorRow) ||
             (row > (NSInteger)separatorRow && row <= lastRow));
        if (!insideExpanded)
            [self cancelSpringDragStateAndCollapse:YES];
    }

    if (dropOnSeparator)
    {
        NSString* separator = proposed[@"name"];
        [table setDropRow:row dropOperation:NSTableViewDropOn];
        if ([launcher.collapsedSeparators containsObject:separator] &&
            ![self.springHoverSeparator isEqual:separator])
        {
            if (self.springHoverWorkItem) dispatch_block_cancel(self.springHoverWorkItem);
            self.springHoverSeparator = separator;
            __weak ModlistPageController* weakSelf = self;
            dispatch_block_t work = dispatch_block_create(DISPATCH_BLOCK_INHERIT_QOS_CLASS, ^{
                ModlistPageController* strong = weakSelf;
                if (!strong || ![strong.springHoverSeparator isEqual:separator] ||
                    ![strong.launcher.collapsedSeparators containsObject:separator]) return;
                [strong.launcher.collapsedSeparators removeObject:separator];
                strong.springExpandedSeparator = separator;
                strong.springHoverWorkItem = nil;
                [strong.launcher filterMods:nil];
            });
            self.springHoverWorkItem = work;
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.4 * NSEC_PER_SEC)),
                           dispatch_get_main_queue(), work);
        }
    }
    else
    {
        if (self.springHoverWorkItem)
        {
            dispatch_block_cancel(self.springHoverWorkItem);
            self.springHoverWorkItem = nil;
        }
        self.springHoverSeparator = nil;
        [table setDropRow:row dropOperation:NSTableViewDropAbove];
    }
    return info.draggingSource == launcher.modsTable ? NSDragOperationMove : NSDragOperationCopy;
}
- (BOOL)tableView:(NSTableView *)table
       acceptDrop:(id<NSDraggingInfo>)info
              row:(NSInteger)row
    dropOperation:(NSTableViewDropOperation)operation
{
    LauncherCoordinator* launcher = self.launcher;
    if (table != launcher.modsTable || ![launcher modsEditable] || row < 0 || row > (NSInteger)launcher.visibleModIndexes.count)
        return NO;
    NSDictionary* dropRow = row < (NSInteger)launcher.visibleModIndexes.count ? [launcher modAtRow:row] : nil;
    NSString* targetSeparator = operation == NSTableViewDropOn && [dropRow[@"separator"] boolValue]
        ? dropRow[@"name"] : nil;
    if (info.draggingSource == launcher.modsTable)
    {
        if (![launcher.modDragSnapshot isEqual:[launcher modDocumentSnapshot]] ||
            ![launcher.modDragProfile isEqual:@(launcher.modSession->document.path().c_str())] ||
            ![launcher.modDragTarget isEqual:[launcher modSelectionFingerprint]]) return NO;
        NSMutableArray* rawNames = [NSMutableArray new];
        for (NSPasteboardItem* item in info.draggingPasteboard.pasteboardItems)
        {
            NSString* name = [item stringForType:@"com.elseform.mod-row"];
            if (!name || [rawNames containsObject:name]) return NO;
            [rawNames addObject:name];
        }

        const auto& docRows = launcher.modSession->document.rows();
        NSMutableArray<NSString*>* movingNames = [NSMutableArray new];
        NSMutableSet<NSString*>* seenNames = [NSMutableSet new];

        for (NSString* name in rawNames)
        {
            if (![seenNames containsObject:name])
            {
                [movingNames addObject:name];
                [seenNames addObject:name];
            }
            size_t sepIdx = SIZE_MAX;
            for (size_t i = 0; i < docRows.size(); ++i)
            {
                if (docRows[i].separator && [name isEqual:@(docRows[i].name.c_str())])
                {
                    sepIdx = i;
                    break;
                }
            }
            if (sepIdx != SIZE_MAX)
            {
                for (size_t i = sepIdx + 1; i < docRows.size(); ++i)
                {
                    if (docRows[i].separator) break;
                    NSString* childName = @(docRows[i].name.c_str());
                    if (![seenNames containsObject:childName])
                    {
                        [movingNames addObject:childName];
                        [seenNames addObject:childName];
                    }
                }
            }
        }

        NSInteger target = targetSeparator.length
            ? (NSInteger)[self documentIndexAtEndOfSeparator:targetSeparator]
            : (row == (NSInteger)launcher.visibleModIndexes.count ? launcher.modSession->document.rows().size()
                                                                  : [launcher modIndexForRow:row]);
        if (target < 0 || target > (NSInteger)launcher.modSession->document.rows().size()) return NO;

        if (rawNames.count == 1)
        {
            size_t firstIdx = SIZE_MAX, lastIdx = SIZE_MAX;
            for (size_t i = 0; i < docRows.size(); ++i)
            {
                if ([seenNames containsObject:@(docRows[i].name.c_str())])
                {
                    if (firstIdx == SIZE_MAX) firstIdx = i;
                    lastIdx = i;
                }
            }
            if (firstIdx != SIZE_MAX && (size_t)target >= firstIdx && (size_t)target <= lastIdx + 1)
                return YES;
        }

        BOOL moved = [launcher moveModNames:movingNames before:target keepingSelection:rawNames];
        if (moved && targetSeparator.length)
        {
            [launcher.collapsedSeparators removeObject:targetSeparator];
            self.springExpandedSeparator = nil;
            self.springHoverSeparator = nil;
            if (self.springHoverWorkItem) dispatch_block_cancel(self.springHoverWorkItem);
            self.springHoverWorkItem = nil;
            [launcher saveModView];
            [launcher filterMods:nil keepingSelection:rawNames];
        }
        return moved;
    }
    NSArray<NSURL *> *urls =
        [info.draggingPasteboard readObjectsForClasses:@[ NSURL.class ]
                                               options:@{NSPasteboardURLReadingFileURLsOnlyKey : @YES}];
    if (urls.count == 0)
        return NO;
    NSString* anchor = @"";
    if (row >= 0 && row < (NSInteger)launcher.visibleModIndexes.count)
    {
        NSDictionary* mod = [launcher modAtRow:row];
        if ([mod[@"unlisted"] boolValue]) return NO;
        anchor = mod[@"name"];
    }
    if (targetSeparator.length)
    {
        anchor = nil;
        [launcher.collapsedSeparators removeObject:targetSeparator];
        self.springExpandedSeparator = nil;
        [launcher saveModView];
    }
    [self installDroppedModURLs:urls beforeMod:anchor targetSeparator:targetSeparator];
    return YES;
}

- (void)applyToolbarLabels:(BOOL)labeled
{
    self.toolbarLabeled = labeled;
    [self.toolbarButtons enumerateKeysAndObjectsUsingBlock:^(NSString* title, NSButton* button, BOOL*) {
        if (button == self.launcher.modDetailsButton) return;
        BOOL showTitle = labeled && !self.compactToolbar;
        button.title = showTitle ? title : @"";
        button.imagePosition = showTitle ? NSImageLeft : NSImageOnly;
    }];
    for (NSMenuItem* item in self.toolbarLabelsMenu.itemArray)
        item.state = (item.tag == labeled) ? NSControlStateValueOn : NSControlStateValueOff;
}

- (void)changeToolbarLabels:(NSMenuItem*)sender
{
    BOOL labeled = sender.tag == 1;
    [self applyToolbarLabels:labeled];
    SettingsStore::set_preference(kModToolbarLabels, @(labeled));
    CFPreferencesAppSynchronize(kDomain);
}

- (NSMenu*)modToolbarSettingsMenu
{
    LauncherCoordinator* launcher = self.launcher;
    NSMenu* settingsMenu = [NSMenu new];

    NSMenuItem* labels = [[NSMenuItem alloc] initWithTitle:@"Toolbar labels" action:nullptr keyEquivalent:@""];
    self.toolbarLabelsMenu = [NSMenu new];
    for (NSString* title in @[@"Glyphs only", @"All labeled"])
    {
        NSMenuItem* item = [self.toolbarLabelsMenu addItemWithTitle:title action:@selector(changeToolbarLabels:) keyEquivalent:@""];
        item.target = self;
        item.tag = self.toolbarLabelsMenu.numberOfItems - 1;
    }
    labels.submenu = self.toolbarLabelsMenu;
    [settingsMenu addItem:labels];

    NSMenuItem* textSize = [[NSMenuItem alloc] initWithTitle:@"Text size" action:nil keyEquivalent:@""];
    textSize.submenu = [NSMenu new];
    self.textSizeMenu = textSize.submenu;
    for (NSMenuItem* sizeItem in launcher.modTextSize.itemArray)
    {
        NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:sizeItem.title action:@selector(modTextSizeChanged:) keyEquivalent:@""];
        item.target = launcher; item.tag = sizeItem.tag;
        item.state = sizeItem == launcher.modTextSize.selectedItem ? NSControlStateValueOn : NSControlStateValueOff;
        [textSize.submenu addItem:item];
    }
    [settingsMenu addItem:textSize];
    NSMenuItem* alignItem = [[NSMenuItem alloc] initWithTitle:@"Separator alignment" action:nil keyEquivalent:@""];
    alignItem.submenu = [NSMenu new];
    NSMenuItem* leftItem = [[NSMenuItem alloc] initWithTitle:@"Left-aligned" action:@selector(toggleSeparatorAlignment:) keyEquivalent:@""];
    leftItem.target = launcher; leftItem.tag = 0;
    leftItem.state = !launcher.separatorCentered ? NSControlStateValueOn : NSControlStateValueOff;
    NSMenuItem* centerItem = [[NSMenuItem alloc] initWithTitle:@"Centered" action:@selector(toggleSeparatorAlignment:) keyEquivalent:@""];
    centerItem.target = launcher; centerItem.tag = 1;
    centerItem.state = launcher.separatorCentered ? NSControlStateValueOn : NSControlStateValueOff;
    [alignItem.submenu addItem:leftItem];
    [alignItem.submenu addItem:centerItem];
    [settingsMenu addItem:alignItem];
    NSMenuItem* style = [[NSMenuItem alloc] initWithTitle:@"Separator colors" action:nil keyEquivalent:@""];
    style.submenu = [NSMenu new];
    for (NSString* title in @[@"Accent only", @"Fill entire row"])
    {
        NSMenuItem* item = [style.submenu addItemWithTitle:title action:@selector(changeSeparatorStyle:) keyEquivalent:@""];
        item.target = self;
        item.tag = style.submenu.numberOfItems - 1;
        item.state = item.tag == launcher.fullColorSeparators ? NSControlStateValueOn : NSControlStateValueOff;
    }
    [settingsMenu addItem:style];
    [settingsMenu addItem:NSMenuItem.separatorItem];
    NSMenuItem* ignored = [settingsMenu addItemWithTitle:@"Ignored files…" action:@selector(editIgnoredFiles:) keyEquivalent:@""];
    ignored.target = self;
    return settingsMenu;
}

- (void)showModToolbarMenu:(NSButton*)sender
{
    NSRect bounds = sender.bounds;
    [sender.menu popUpMenuPositioningItem:nil
        atLocation:NSMakePoint(NSMinX(bounds), sender.isFlipped ? NSMaxY(bounds) : NSMinY(bounds)) inView:sender];
}

- (NSStackView*)buildModToolbar
{
    LauncherCoordinator* launcher = self.launcher;
    NSPopUpButton* profile = (NSPopUpButton*)launcher.controls[@"DARWIN_MO2_PROFILE"];

    NSDictionary<NSString*, NSMenu*>* menus = @{@"Settings": [self modToolbarSettingsMenu]};
    NSMutableDictionary<NSString*, NSButton*>* buttons = [NSMutableDictionary new];
    for (NSArray<NSString*>* entry in @[
        @[@"Install mod", @"shippingbox", @"installMod:"],
        @[@"Refresh", @"arrow.clockwise", @"refreshMods:"],
        @[@"New separator", @"rectangle.split.3x1", @"newSeparator:"],
        @[@"Settings", @"slider.horizontal.3", @"showModToolbarMenu:"],
    ])
    {
        NSString* title = entry[0];
        NSButton* button = [launcher toolbarButtonWithSymbol:entry[1] title:title
            target:self action:NSSelectorFromString(entry[2])];
        button.accessibilityIdentifier = [@"modToolbar." stringByAppendingString:title];
        button.menu = menus[title];
        buttons[title] = button;
    }
    NSButton* detailsButton = [launcher inspectorToggleButtonWithTitle:@"Details"
        target:self action:@selector(toggleModDetails:)];
    detailsButton.accessibilityIdentifier = @"modToolbar.Details";
    buttons[@"Details"] = detailsButton;
    self.toolbarButtons = buttons;
    buttons[@"Install mod"].enabled = [launcher modsEditable];
    buttons[@"New separator"].enabled = [launcher modsEditable];
    launcher.modDetailsButton = detailsButton;
    [self updateModDetailsButton];
    [self applyToolbarLabels:[SettingsStore::copy_preference(kModToolbarLabels) isEqual:@YES]];

    NSView* toolbarSpacer = [NSView new];
    [toolbarSpacer setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    [toolbarSpacer setContentCompressionResistancePriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    [toolbarSpacer.widthAnchor constraintGreaterThanOrEqualToConstant:0].active = YES;

    NSView* filterField = [self buildModFilterField];
    XRModsToolbar* strip = [XRModsToolbar stackViewWithViews:@[
        profile, buttons[@"Refresh"],
        buttons[@"Install mod"], buttons[@"New separator"],
        self.enabledFilter, filterField,
        buttons[@"Settings"],
        toolbarSpacer,
        launcher.modDetailsButton
    ]];
    strip.spacing = 4;
    strip.alignment = NSLayoutAttributeCenterY;
    for (NSView* groupEnd in @[buttons[@"Refresh"], buttons[@"New separator"], filterField])
        [strip setCustomSpacing:12 afterView:groupEnd];
    __weak ModlistPageController* page = self;
    strip.resizeButtons = ^(BOOL compact) {
        ModlistPageController* controller = page;
        if (!controller || controller.compactToolbar == compact) return;
        controller.compactToolbar = compact;
        [controller applyToolbarLabels:controller.toolbarLabeled];
    };
    return strip;
}

- (NSView*)buildModFilterField
{
    NSSearchField* query = self.launcher.modFilter;
    query.bordered = NO;
    query.drawsBackground = NO;
    // Keep the magnifier outside the field editor so it cannot cover the placeholder.
    ((NSSearchFieldCell*)query.cell).searchButtonCell = nil;
    NSImageView* magnifier = [NSImageView imageViewWithImage:
        [NSImage imageWithSystemSymbolName:@"magnifyingglass" accessibilityDescription:nil]];
    magnifier.contentTintColor = NSColor.secondaryLabelColor;
    magnifier.accessibilityElement = NO;
    [magnifier.widthAnchor constraintEqualToConstant:14].active = YES;
    [magnifier.heightAnchor constraintEqualToConstant:14].active = YES;
    [query setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    [query setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow
        forOrientation:NSLayoutConstraintOrientationHorizontal];

    NSStackView* content = [NSStackView stackViewWithViews:@[magnifier, query]];
    content.alignment = NSLayoutAttributeCenterY;
    content.spacing = 4;
    content.edgeInsets = NSEdgeInsetsMake(2, 4, 2, 4);

    NSBox* field = [NSBox new];
    field.boxType = NSBoxCustom;
    field.titlePosition = NSNoTitle;
    field.cornerRadius = 6;
    field.borderWidth = 1;
    field.borderColor = NSColor.separatorColor;
    field.fillColor = NSColor.textBackgroundColor;
    field.contentViewMargins = NSZeroSize;
    NSView* host = [NSView new];
    for (NSView* layer in @[field, content])
    {
        layer.translatesAutoresizingMaskIntoConstraints = NO;
        [host addSubview:layer];
        [NSLayoutConstraint activateConstraints:@[
            [layer.leadingAnchor constraintEqualToAnchor:host.leadingAnchor],
            [layer.trailingAnchor constraintEqualToAnchor:host.trailingAnchor],
            [layer.topAnchor constraintEqualToAnchor:host.topAnchor],
            [layer.bottomAnchor constraintEqualToAnchor:host.bottomAnchor],
        ]];
    }
    [host.widthAnchor constraintGreaterThanOrEqualToConstant:140].active = YES;
    [host.widthAnchor constraintLessThanOrEqualToConstant:320].active = YES;
    NSLayoutConstraint* preferredFilterWidth = [host.widthAnchor constraintEqualToConstant:300];
    preferredFilterWidth.priority = NSLayoutPriorityDefaultLow + 5;
    preferredFilterWidth.active = YES;
    [host setContentHuggingPriority:NSLayoutPriorityDefaultLow + 2 forOrientation:NSLayoutConstraintOrientationHorizontal];
    [host setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    return host;
}

- (NSView*)modsPage
{
    LauncherCoordinator* launcher = self.launcher;
    NSTextField* directory = [NSTextField textFieldWithString:@""];
    directory.editable = NO;
    directory.selectable = YES;
    directory.lineBreakMode = NSLineBreakByTruncatingMiddle;
    [directory setAccessibilityLabel:@"Mod library"];
    launcher.controls[@"DARWIN_MO2_INSTANCE"] = directory;
    launcher.chooseModsButton = [NSButton buttonWithTitle:@"Select…" target:launcher action:@selector(chooseModsDirectory:)];
    [launcher.chooseModsButton setAccessibilityLabel:@"Select existing mod library"];
    launcher.createModsButton = [NSButton buttonWithTitle:@"Create New…" target:launcher action:@selector(createModsDirectoryAction:)];
    [launcher.createModsButton setAccessibilityLabel:@"Create new modpack"];
    launcher.modsDirectoryPath = [NSTextField labelWithString:@"No mod library"];
    launcher.modsDirectoryPath.selectable = YES;
    launcher.modsDirectoryPath.lineBreakMode = NSLineBreakByTruncatingMiddle;
    [launcher.modsDirectoryPath setAccessibilityLabel:@"Mod library"];
    [launcher.modsDirectoryPath setContentCompressionResistancePriority:250 forOrientation:NSLayoutConstraintOrientationHorizontal];
    launcher.installationPaths = [launcher caption:@""];
    launcher.installationPaths.lineBreakMode = NSLineBreakByTruncatingMiddle;
    [launcher.installationPaths setAccessibilityLabel:@"Game folder and mod library"];
    [launcher updateInstallationPaths];
    NSPopUpButton* profile = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    [profile.widthAnchor constraintGreaterThanOrEqualToConstant:105].active = YES;
    NSLayoutConstraint* preferredProfileWidth = [profile.widthAnchor constraintEqualToConstant:138];
    preferredProfileWidth.priority = NSLayoutPriorityDefaultLow - 2;
    preferredProfileWidth.active = YES;
    [profile setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow
        forOrientation:NSLayoutConstraintOrientationHorizontal];
    [profile setAccessibilityLabel:@"Active mod profile"];
    profile.autoenablesItems = NO;
    profile.menu.delegate = self;
    profile.target = launcher; profile.action = @selector(modProfileChanged:);
    launcher.controls[@"DARWIN_MO2_PROFILE"] = profile;
    launcher.modEnabledCount = [launcher caption:@"Enabled: 0 / 0"];
    [launcher.modEnabledCount setAccessibilityLabel:@"Enabled mods"];
    launcher.modFilter = [NSSearchField new];
    launcher.modFilter.placeholderString = @"Filter mods…";
    launcher.modFilter.delegate = launcher;
    launcher.modFilter.sendsSearchStringImmediately = YES;
    [launcher.modFilter setAccessibilityLabel:@"Filter mods"];
    launcher.modFilter.accessibilityIdentifier = @"modSearch";
    [launcher.modFilter.widthAnchor constraintGreaterThanOrEqualToConstant:110].active = YES;
    launcher.hideDisabledMods = [NSButton checkboxWithTitle:@"Hide disabled" target:launcher action:@selector(filterMods:)];
    launcher.modTextSize = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    for (NSNumber* size in @[@11, @13, @15, @18])
    {
        [launcher.modTextSize addItemWithTitle:[NSString stringWithFormat:@"%@ pt", size]];
        launcher.modTextSize.lastItem.tag = size.integerValue;
    }
    [launcher.modTextSize selectItemAtIndex:1];
    launcher.modTextSize.target = launcher; launcher.modTextSize.action = @selector(modTextSizeChanged:);
    [launcher.modTextSize setAccessibilityLabel:@"Mod list text size"];

    NSTableView* table = [XRModTableView new];
    // Status columns can shrink to their content (see fitStatusColumns), so their
    // headers are glyphs; full names stay in the header tooltips and the column menu.
    NSDictionary* columnNames = @{@"enabled":@"Enabled", @"priority":@"Priority", @"conflicts":@"Conflicts", @"patches":@"Patches"};
    for (NSArray* spec in @[
        @[@"enabled", @"", @"Enabled"],
        @[@"priority", @"#", @"Priority"],
        @[@"conflicts", @"↕", @"Conflicts (loose files only): ↑ wins, ↓ loses, ↕ both, ⛔ fully overwritten, ! incomplete scan."],
        @[@"patches", @"ƒ", @"Patches: script functions/tables this mod replaces that other enabled mods also replace. Possible overlap, not a proven conflict."]])
    {
        NSTableColumn* column = [[NSTableColumn alloc] initWithIdentifier:spec[0]];
        column.title = spec[1];
        column.headerToolTip = spec[2];
        column.width = column.minWidth = 32;
        [table addTableColumn:column];
    }
    NSTableColumn* name = [[NSTableColumn alloc] initWithIdentifier:@"name"];
    name.title = @"Name"; name.width = 420; name.minWidth = 60; name.maxWidth = CGFLOAT_MAX;
    [table addTableColumn:name];
    NSMenu* columns = [NSMenu new];
    columns.autoenablesItems = NO;
    for (NSArray* spec in @[
        @[@"version", @"Version"], @[@"installationfile", @"Installation file"],
        @[@"notes", @"Notes"], @[@"comments", @"Comments"], @[@"url", @"Website"]])
    {
        NSTableColumn* column = [[NSTableColumn alloc] initWithIdentifier:spec[0]];
        column.title = spec[1];
        column.width = [spec[0] isEqual:@"version"] ? 230 : 240;
        column.minWidth = 65;
        column.hidden = YES;
        [table addTableColumn:column];
    }
    self.hiddenModColumns = [NSMutableSet new];
    self.statusColumnWidths = [NSMutableDictionary new];
    launcher.modColumnWidths = [NSMutableDictionary new];
    for (NSTableColumn* column in table.tableColumns)
    {
        if (column != name) launcher.modColumnWidths[column.identifier] = @(column.width);
        if (column.hidden) [self.hiddenModColumns addObject:column.identifier];
        NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:columnNames[column.identifier] ?: column.title
            action:@selector(toggleModColumn:) keyEquivalent:@""];
        item.target = launcher; item.representedObject = column.identifier;
        item.state = column.hidden ? NSControlStateValueOff : NSControlStateValueOn;
        item.enabled = !required_mod_column(column.identifier);
        if (status_mod_column(column.identifier)) column.headerCell.alignment = NSTextAlignmentCenter;
        column.resizingMask = NSTableColumnUserResizingMask;
        [columns addItem:item];
    }
    [columns addItem:NSMenuItem.separatorItem];
    self.fitColumnsMenuItem = [columns addItemWithTitle:@"Fit column size to contents"
        action:@selector(toggleFitColumnsToContents:) keyEquivalent:@""];
    self.fitColumnsMenuItem.target = self;
    self.fitColumnsMenuItem.state = NSControlStateValueOff;
    table.headerView = [[XRModHeaderView alloc] initWithFrame:table.headerView.frame];
    table.headerView.menu = columns;
    [table registerForDraggedTypes:@[ @"com.elseform.mod-row", NSPasteboardTypeFileURL ]];
    [table setDraggingSourceOperationMask:NSDragOperationMove forLocal:YES];
    [table setDraggingSourceOperationMask:NSDragOperationNone forLocal:NO];
    NSMenu* menu = [NSMenu new];
    self.modContextMenu = menu;
    menu.delegate = self;
    for (NSArray* spec in @[
        @[@"Enable", @"setContextModsEnabled:"],
        @[@"Set Priority…", @"setModPriority:"],
        @[@"Send to Separator", @"sendModsToSeparator:"],
        @[@"Update…", @"installNewModVersion:"],
        @[@"Restore Previous Version…", @"restorePreviousModVersion:"],
        @[],
        @[@"Install Mod…", @"installModToSeparator:"],
        @[@"Reinstall…", @"reinstallMod:"],
        @[@"Duplicate…", @"duplicateMod:"],
        @[@"Rename…", @"renameMod:"],
        @[@"Separator Color…", @"editSeparatorColor:"],
        @[@"Delete…", @"deleteMod:"],
        @[@"Open in Finder", @"openModFolder:"],
        @[@"separator-only divider"],
        @[@"Collapse All Separators", @"collapseAllSeparators:"],
        @[@"Expand All Separators", @"expandAllSeparators:"]
    ]) {
        if (spec.count < 2) {
            NSMenuItem* divider = NSMenuItem.separatorItem;
            divider.tag = spec.count;
            [menu addItem:divider];
            continue;
        }
        SEL action = NSSelectorFromString(spec[1]);
        NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:spec[0] action:action keyEquivalent:@""];
        item.target = self;
        if (action == @selector(sendModsToSeparator:)) {
            item.submenu = [[NSMenu alloc] initWithTitle:spec[0]];
            item.submenu.delegate = self;
        }
        [menu addItem:item];
    }
    table.menu = menu;

    table.columnAutoresizingStyle = NSTableViewNoColumnAutoresizing;
    table.allowsColumnReordering = YES;
    table.style = NSTableViewStyleInset;
    table.rowHeight = launcher.modTextSize.selectedItem.tag + 12;
    table.usesAlternatingRowBackgroundColors = YES;
    table.allowsEmptySelection = YES;
    table.allowsMultipleSelection = YES;
    table.dataSource = launcher; table.delegate = launcher;
    self.contentDelegate = [XRModContentDelegate new]; self.contentDelegate.launcher = launcher;
    table.dataSource = self.contentDelegate;
    table.delegate = self.contentDelegate;
    __weak ModlistPageController* weakPage = self;
    self.contentDelegate.browseOverwrite = ^{ [weakPage showOverwriteFiles:nil]; };
    self.contentDelegate.overwriteMenu = [NSMenu new];
    for (NSArray* spec in @[@[@"Browse Files", @"showOverwriteFiles:"], @[@"Open in Finder", @"revealOverwrite:"]]) {
        NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:spec[0] action:NSSelectorFromString(spec[1]) keyEquivalent:@""];
        item.target = self;
        [self.contentDelegate.overwriteMenu addItem:item];
    }
    [table setAccessibilityLabel:@"Mod list"];
    launcher.modsTable = table;
    for (NSNotificationName name in @[NSTableViewColumnDidResizeNotification, NSTableViewColumnDidMoveNotification])
        [NSNotificationCenter.defaultCenter addObserver:launcher selector:@selector(modViewportChanged:)
            name:name object:table];
    NSScrollView* scroll = [launcher tableScrollViewForTable:table];
    scroll.contentView.postsFrameChangedNotifications = YES;
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(modClipFrameChanged:)
        name:NSViewFrameDidChangeNotification object:scroll.contentView];
    [scroll.heightAnchor constraintGreaterThanOrEqualToConstant:200].active = YES;
    XRAutoHideCaption* status = [XRAutoHideCaption wrappingLabelWithString:@""];
    status.font = [NSFont systemFontOfSize:11];
    status.textColor = NSColor.secondaryLabelColor;
    status.stringValue = @"Choose a mod library in Settings to browse its profiles and mods.";
    launcher.modsStatus = status;
    NSStackView* stack = [launcher verticalStack];
    // Folders are chosen and shown on the Settings page.
    stack.spacing = 8;
    self.enabledFilter = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    [self.enabledFilter addItemsWithTitles:@[@"Show all", @"Enabled only", @"Disabled only"]];
    self.enabledFilter.target = self; self.enabledFilter.action = @selector(modFiltersChanged:);
    self.enabledFilter.accessibilityLabel = @"Enabled state filter";
    self.enabledFilter.accessibilityIdentifier = @"modActivationFilter";
    [self.enabledFilter.widthAnchor constraintEqualToConstant:128].active = YES;
    NSSplitView* split = [NSSplitView new];
    split.vertical = YES;
    split.dividerStyle = NSSplitViewDividerStyleThin;
    NSView* list = [NSView new];
    XRModMarkerStrip* markers = [XRModMarkerStrip new];
    markers.table = table;
    markers.toolTip = @"Highlighted mods in the whole list. Click to scroll there.";
    launcher.modMarkers = markers;
    for (NSView* view in @[scroll, markers])
    {
        view.translatesAutoresizingMaskIntoConstraints = NO;
        [list addSubview:view];
    }
    [NSLayoutConstraint activateConstraints:@[
        [scroll.leadingAnchor constraintEqualToAnchor:list.leadingAnchor],
        [scroll.topAnchor constraintEqualToAnchor:list.topAnchor],
        [scroll.bottomAnchor constraintEqualToAnchor:list.bottomAnchor],
        [markers.leadingAnchor constraintEqualToAnchor:scroll.trailingAnchor constant:2],
        [markers.trailingAnchor constraintEqualToAnchor:list.trailingAnchor],
        [markers.widthAnchor constraintEqualToConstant:7],
        [markers.topAnchor constraintEqualToAnchor:scroll.topAnchor constant:24],
        [markers.bottomAnchor constraintEqualToAnchor:scroll.bottomAnchor constant:-14],
    ]];
    [split addArrangedSubview:list];
    [split addArrangedSubview:[launcher modDetailsView]];
    [split setHoldingPriority:NSLayoutPriorityDefaultLow - 1 forSubviewAtIndex:0];
    // The details pane keeps its dragged width when the window resizes; the list absorbs it.
    [split setHoldingPriority:NSLayoutPriorityDefaultLow + 10 forSubviewAtIndex:1];
    launcher.modSplit = split;
    split.delegate = launcher;
    [NSNotificationCenter.defaultCenter addObserver:launcher selector:@selector(modSplitResized:)
        name:NSSplitViewDidResizeSubviewsNotification object:split];
    [split setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationVertical];
    [launcher addFullWidth:split toStack:stack];
    [launcher addFullWidth:launcher.modsStatus toStack:stack];
    NSView* page = [NSView new];
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    [page addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[
        [stack.leadingAnchor constraintEqualToAnchor:page.leadingAnchor constant:24],
        [stack.trailingAnchor constraintEqualToAnchor:page.trailingAnchor constant:-24],
        [stack.topAnchor constraintEqualToAnchor:page.topAnchor constant:24],
        [stack.bottomAnchor constraintEqualToAnchor:page.bottomAnchor constant:-24],
    ]];
    [launcher restoreModView];
    NSStackView* toolbar = [self buildModToolbar];
    [stack insertArrangedSubview:toolbar atIndex:0];
    [toolbar.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active = YES;
    launcher.modViewReady = YES;
    [launcher updateModDetailsButton];
    [launcher fitModColumns];
    [launcher scrollModlistToBottom];
    return page;
}

- (void)setAllSeparatorsCollapsed:(BOOL)collapsed
{
    LauncherCoordinator* launcher = self.launcher;
    if (!launcher.collapsedSeparators) launcher.collapsedSeparators = [NSMutableSet new];
    for (NSNumber* index in launcher.visibleModIndexes)
    {
        NSDictionary* mod = launcher.mods[index.unsignedIntegerValue];
        NSString* name = mod[@"name"];
        if (![mod[@"separator"] boolValue] || !name.length) continue;
        if (collapsed) [launcher.collapsedSeparators addObject:name];
        else [launcher.collapsedSeparators removeObject:name];
    }
    [launcher filterMods:nil];
    [launcher saveModView];
}
- (void)collapseAllSeparators:(id)sender { [self setAllSeparatorsCollapsed:YES]; }
- (void)expandAllSeparators:(id)sender { [self setAllSeparatorsCollapsed:NO]; }

- (void)toggleSeparator:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSString* sepName = nil;
    XRModSeparatorRow* rowView = nil;
    if ([sender isKindOfClass:XRModSeparatorRow.class])
    {
        rowView = sender;
        sepName = rowView.separatorName.length ? rowView.separatorName : rowView.identifier;
    }
    else if ([sender respondsToSelector:@selector(identifier)])
        sepName = [sender identifier];
    if (!sepName.length) return;
    if (!launcher.collapsedSeparators) launcher.collapsedSeparators = [NSMutableSet new];
    BOOL wasCollapsed = [launcher.collapsedSeparators containsObject:sepName];
    BOOL willCollapse = !wasCollapsed;
    if (willCollapse)
        [launcher.collapsedSeparators addObject:sepName];
    else
        [launcher.collapsedSeparators removeObject:sepName];

    if (!rowView && [sender isKindOfClass:NSView.class] && [[(NSView*)sender superview] isKindOfClass:XRModSeparatorRow.class])
        rowView = (XRModSeparatorRow*)[(NSView*)sender superview];
    if (!rowView)
        rowView = (XRModSeparatorRow*)[launcher.modsTable rowViewAtRow:[launcher.modsTable rowForView:sender] makeIfNecessary:NO];
    if ([rowView isKindOfClass:XRModSeparatorRow.class])
    {
        NSString* title = rowView.title.length ? rowView.title : sepName;
        rowView.accessibilityLabel = [(willCollapse ? @"Expand " : @"Collapse ") stringByAppendingString:title];
    }

    // Full reload keeps row views and visibleModIndexes aligned; incremental
    // insert/remove desynced after repeated collapse + drag.
    [launcher filterMods:nil];
    [launcher saveModView];
}


@end
