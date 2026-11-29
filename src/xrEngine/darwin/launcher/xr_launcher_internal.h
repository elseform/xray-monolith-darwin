#pragma once
#import <Cocoa/Cocoa.h>

#include "../../../xrCore/darwin/mo2_import.h"
#include "mo2_profile_document.h"
#include "mod_update.h"
#include "../../../xrCore/darwin/mod_runtime.h"
#include "xr_app_settings.h"
#include "xr_save_metadata.h"
#include "../xr_save_load_request.h"
#include "xr_mod_installer.h"
#include "../xr_shader_cache.h"
#include "../xr_startup_progress.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fcntl.h>
#include <memory>
#include <set>

// Sidebar title and tab identifier of the mods page.
static NSString* const XRLauncherModsPage = @"Mods";
static constexpr NSInteger XRNewModProfileItemTag = 1;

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
#include "xr_launch_arguments.h"
#include "xr_mod_session_service.h"

@interface XRSettingsBackgroundView : NSView
@property(copy) BOOL (^canInstall)(void);
@property(copy) void (^installURL)(NSURL *);
@property(copy) void (^installURLs)(NSArray<NSURL *> *);
@end
@interface XRModTableView : NSTableView
@end
@interface XRModHeaderView : NSTableHeaderView
@end
@interface XRModTintRow : NSTableRowView
@property(strong) NSColor* tint;
@end
@interface XRModMarkerStrip : NSView
@property(nonatomic, copy) NSArray<NSArray*>* markers; // @[fraction, NSColor]
@property(weak) NSTableView* table;
@end
@interface XRModSeparatorRow : NSTableRowView
@property BOOL fullColor;
@property(copy) NSString* title;
@property(copy) NSString* separatorName;
@property(strong) NSFont* titleFont;
@property(strong) NSTextField* titleLabel;
@property(strong) NSImageView* dragHandle;
@property(weak) NSTableView* table;
@property(strong) NSColor* tint;
@property(assign) BOOL centered;
@property(assign) NSInteger modCount;
- (NSRect)columnBounds;
- (NSRect)dragHandleHitBounds;
@end

inline constexpr CGFloat XRLauncherInspectorInset = 16;
inline constexpr CGFloat XRLauncherInspectorWidth = 360;

@interface LauncherCoordinator : NSObject <NSTableViewDataSource, NSTableViewDelegate, NSWindowDelegate,
                                            NSTextFieldDelegate, NSSearchFieldDelegate, NSTextViewDelegate, NSApplicationDelegate,
                                            NSOutlineViewDataSource, NSOutlineViewDelegate, NSSplitViewDelegate, NSMenuDelegate,
                                            NSMenuItemValidation, NSTabViewDelegate>
@property BOOL developerMode;
@property(assign) BOOL showDebugPage;
@property(strong) NSPanel* panel;
@property(strong) NSMutableDictionary<NSString*, NSControl*>* controls;
@property(strong) NSMutableDictionary<NSString*, NSTextField*>* settingLockLabels;
@property(strong) NSDictionary<NSString*, NSDictionary*>* effectiveSettings;
@property(strong) NSMutableDictionary<NSString*, NSString*>* draftSettings;
- (void)refreshEffectiveSettings;
@property(strong) NSButton* loadSaveButton;
@property(strong) NSButton* mainMenuButton;
@property(strong) NSButton* footerBuildButton;
@property(copy) NSString* footerBuildTitle;
@property(copy) NSString* footerBuildDetails;
@property(strong) NSTableView* sidebar;
@property(strong) NSTabView* pages;
@property(strong) NSDictionary<NSString*, NSView*>* cachedPages;
@property(strong) NSArray<NSDictionary*>* categories;
@property(nonatomic, assign) BOOL modConflictOptionHeld;
@property(strong) id modModifierMonitor;
@property(assign) NSPoint modPreConflictOrigin;
@property(assign) BOOL modHasPreConflictOrigin;
@property(strong) NSArray* pageControllers;
@property(strong) NSSplitView* playSplit;
@property(strong) NSView* advancedPane;
@property(strong) NSLayoutConstraint* advancedWidth;
@property(strong) NSButton* advancedDisclosure;
@property(assign) BOOL advancedShown;
@property(strong) NSButton* testMapButton;
- (void)dealloc;
- (void)setModConflictOptionHeld:(BOOL)held;
- (void)windowDidResignKey:(NSNotification*)notification;
- (NSControl*)controlForSetting:(NSDictionary*)setting;
- (NSString*)valueOfControl:(NSControl*)control;
- (void)applyValue:(NSString*)value toControl:(NSControl*)control;
- (void)loadControls;
- (NSTextField*)caption:(NSString*)text;
- (NSStackView*)verticalStack;
- (void)addFullWidth:(NSView*)view toStack:(NSStackView*)stack;
- (NSButton*)toolbarButtonWithSymbol:(NSString*)symbol title:(NSString*)title target:(id)target action:(SEL)action;
- (NSSwitch*)compactSwitch;
- (NSButton*)inspectorToggleButtonWithTitle:(NSString*)title target:(id)target action:(SEL)action;
- (void)updateInspectorToggleButton:(NSButton*)button active:(BOOL)active activeTooltip:(NSString*)activeTooltip inactiveTooltip:(NSString*)inactiveTooltip;
- (void)updatePrimaryLaunchAction;
- (NSScrollView*)tableScrollViewForTable:(NSTableView*)table;
- (NSView*)settingsRows:(NSArray<NSString*>*)keys;
- (NSView*)settingsRows:(NSArray<NSString*>*)keys trailingControls:(BOOL)trailingControls;
- (NSStackView*)formRowWithLabel:(NSView*)label control:(NSView*)control;
- (NSView*)sectionHeader:(NSView*)heading;
- (NSTextField*)sectionTitle:(NSString*)title;
- (NSBox*)cardSeparator;
- (NSBox*)settingsCardWithContent:(NSView*)content;
- (NSView*)settingsSectionWithTitle:(NSString*)title content:(NSView*)content;
- (NSScrollView*)scrollableForm:(NSView*)body maximumWidth:(CGFloat)maximumWidth;
- (NSView*)pageWithTitle:(NSString*)title body:(NSView*)body maximumWidth:(CGFloat)maximumWidth;
- (NSString*)modOverrideForKey:(NSString*)key;
- (void)build;
- (NSInteger)pageIndexForSidebarRow:(NSInteger)row;
- (NSInteger)sidebarRowForPageIndex:(NSInteger)page;
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)sender;
- (BOOL)windowShouldClose:(NSWindow*)sender;
- (void)quit:(id)sender;
- (BOOL)tableView:(NSTableView*)tableView isGroupRow:(NSInteger)row;
- (BOOL)tableView:(NSTableView*)tableView shouldSelectRow:(NSInteger)row;
- (NSIndexSet*)tableView:(NSTableView*)tableView selectionIndexesForProposedSelection:(NSIndexSet*)proposed;
- (NSInteger)numberOfRowsInTableView:(NSTableView*)tableView;
- (id)tableView:(NSTableView*)tableView objectValueForTableColumn:(NSTableColumn*)column row:(NSInteger)row;
- (NSTableRowView*)tableView:(NSTableView*)tableView rowViewForRow:(NSInteger)row;
- (CGFloat)tableView:(NSTableView*)tableView heightOfRow:(NSInteger)row;
- (NSView*)tableView:(NSTableView*)tableView viewForTableColumn:(NSTableColumn*)column row:(NSInteger)row;
- (void)tableViewSelectionDidChange:(NSNotification*)notification;
- (BOOL)runLauncher;
- (BOOL)persist;
- (BOOL)persistRequiringMods:(BOOL)requireMods;
@end

@interface LauncherCoordinator (PageState)
@property(strong) NSArray<NSDictionary*>* visibleSaves;
@property(strong) NSTableView* savesTable;
@property(strong) NSTextField* modsDirectoryPath;
@property(strong) NSButton* chooseModsButton;
@property(strong) NSButton* createModsButton;
@property(strong) NSTextField* gameDirectoryPath;
@property(strong) NSButton* chooseGameButton;
@property(strong) NSTextField* installationPaths;
@property(strong) NSDictionary<NSString*, NSString*>* savedModValues;
@property(assign) BOOL modsInstanceLocked;
@property(assign) BOOL modsProfileLocked;
@property(strong) NSTableView* modsTable;
@property(strong) NSTextField* modEnabledCount;
@property(copy) NSString* modConflictAnchor;
@property(assign) BOOL rebuildingModSelection;
@property(strong) NSMutableArray<NSNumber*>* visibleModIndexes;
@property(strong) NSMutableSet<NSString*>* collapsedSeparators;
@property(strong) NSMutableDictionary<NSString*, NSArray<NSNumber*>*>* separatorColors;
@property(assign) BOOL separatorCentered;
@property BOOL fullColorSeparators;
@property(strong) NSSearchField* modFilter;
@property(strong) NSButton* hideDisabledMods;
@property(strong) NSPopUpButton* modTextSize;
@property(assign) BOOL modViewReady;
@property(nonatomic) std::shared_ptr<ModSessionService> modSession;
@property(copy) NSString *modTargetFingerprint;
@property(copy) NSData* modDragSnapshot;
@property(copy) NSString* modDragProfile;
@property(copy) NSString* modDragTarget;
@property(strong) XRModMarkerStrip* modMarkers;
@property(strong) NSSplitView* modSplit;
@property(assign) CGFloat modDetailsWidth;
@property(assign) BOOL applyingModDetailsWidth;
@property(assign) BOOL fittingModColumns;
@property(assign) CGFloat modNameWidthOffset;
@property(strong) NSDictionary<NSString*, NSNumber*>* modHeaderInitialWidths;
@property(strong) NSMutableDictionary<NSString*, NSNumber*>* modColumnWidths; // user-chosen, Mod excluded
@property(strong) NSDictionary<NSString*, NSColor*>* modHighlights;
@property(strong) NSOutlineView* modDetailsOutline;
@property(strong) NSTabView* modDetailTabs;
@property(strong) NSSegmentedControl* modDetailTabPicker;
@property(strong) NSOutlineView* modPatchOutline;
@property(strong) NSArray<NSDictionary*>* modPatchRows;
@property(strong) NSArray<NSDictionary*>* modDetailTree;
@property(strong) NSTextField* modDetailsTitle;
@property(strong) NSTextField* modDetailsSummary;
@property(strong) NSTextField* modDetailsFooter;
@property(strong) NSView* modDetailsPane;
@property(strong) NSButton* modDetailsButton;
@property(assign) BOOL modDetailsShown;
@property(assign) std::shared_ptr<std::atomic_bool> detailCancel;
@property(strong) NSArray<NSDictionary*>* mods;
@property(strong) NSMutableDictionary<NSString*, NSArray*>* modMetadataCache; // path -> @[mtime, size, values]
@property(strong) NSTextField* modsStatus;
@property(strong) NSString* modsError;
@property(strong) NSMutableArray* modUndoStack;
@property(strong) NSMutableArray* modRedoStack;
@property(assign) NSUInteger modHistoryGeneration;
@property(assign) BOOL replayingModHistory;
@property BOOL rawMouseLocked;
@property BOOL functionKeysLocked;
@property(strong) NSTextView* advanced;
@property(strong) NSButton* testMapButton;
@property(strong) NSButton* applyDebugButton;
@property(strong) NSButton* discardDebugButton;
@property(strong) NSDictionary* debugBaseline;
@property(assign) BOOL debugDirty;
@end

// Existing controls and delegates keep the coordinator as their target.
@interface LauncherCoordinator (PageActions)
- (NSView*)aboutPage;
- (void)showAboutPage:(id)sender;
- (NSView*)playPage;
- (void)syncRawMouseControl;
- (void)syncFunctionKeyControl;
- (void)reloadModsWithProfile:(NSString*)requested;
- (BOOL)canCreateModProfile;
- (void)newModProfile:(id)sender;
- (void)discoverMods;
- (void)scheduleModDiscovery:(double)delay;
- (void)watchModsDirectory;
- (void)windowDidBecomeKey:(NSNotification *)notification;
- (std::vector<xr_mod::ConflictLayer>)modLayers;
- (NSArray<NSString*>*)ignorePatterns;
- (std::vector<std::string>)ignoreVector;
- (void)setIgnorePatterns:(NSArray<NSString*>*)patterns;
- (void)editIgnoredFiles:(id)sender;
- (NSTextField*)detailLabel:(NSString*)text size:(CGFloat)size weight:(NSFontWeight)weight;
- (NSView*)modDetailsView;
- (void)modDetailTabChanged:(id)sender;
- (void)syncModDetailFonts;
- (void)updateModPatchOutline;
- (void)updateConflictHighlights;
- (void)applyModDetailsWidth;
- (void)fitModColumns;
- (void)modSplitResized:(NSNotification*)notification;
- (void)updateModDetailsButton;
- (void)toggleModDetails:(id)sender;
- (void)modDetailsVisibilityChanged;
- (CGFloat)splitView:(NSSplitView*)splitView constrainSplitPosition:(CGFloat)position ofSubviewAt:(NSInteger)index;
- (BOOL)splitView:(NSSplitView*)splitView canCollapseSubview:(NSView*)subview;
- (BOOL)splitView:(NSSplitView*)splitView shouldCollapseSubview:(NSView*)subview forDoubleClickOnDividerAtIndex:(NSInteger)index;
- (void)setModDetailsVisible:(BOOL)visible;
- (NSArray<NSDictionary*>*)detailTreeForFiles:(NSArray<NSDictionary*>*)files patches:(NSArray*)patches
                                     summary:(NSString**)summary;
- (void)showModDetailTree:(NSArray*)tree;
- (void)updateModDetails;
- (NSInteger)outlineView:(NSOutlineView*)outlineView numberOfChildrenOfItem:(id)item;
- (id)outlineView:(NSOutlineView*)outlineView child:(NSInteger)index ofItem:(id)item;
- (BOOL)outlineView:(NSOutlineView*)outlineView isItemExpandable:(id)item;
- (NSView*)outlineView:(NSOutlineView*)outlineView viewForTableColumn:(NSTableColumn*)column item:(id)item;
- (void)revealModFile:(id)sender;
- (NSInteger)contextModIndex:(id)sender;
- (BOOL)validateMenuItem:(NSMenuItem*)item;
- (NSArray<NSString*>*)contextModNames:(id)sender;
- (void)setContextModsEnabled:(NSMenuItem*)sender;
- (void)menuNeedsUpdate:(NSMenu*)menu;
- (BOOL)moveModNames:(NSArray<NSString*>*)names before:(size_t)before;
- (BOOL)moveModNames:(NSArray<NSString*>*)names before:(size_t)before keepingSelection:(NSArray<NSString*>*)selectionNames;
- (void)sendModsToSeparator:(NSMenuItem*)sender;
- (void)setModPriority:(id)sender;
- (BOOL)checkModOrganizationTarget;
- (NSString*)separatorColorKey:(NSString*)name;
- (NSColor*)separatorColor:(NSString*)name;
- (NSColor*)displayedSeparatorColor:(NSString*)name;
- (void)setSeparatorColor:(NSColor*)color forName:(NSString*)name;
- (void)editSeparatorColor:(id)sender;
- (void)renameMod:(id)sender;
- (void)newSeparator:(id)sender;
- (void)installModToSeparator:(id)sender;
- (void)modTableDraggingExited;
- (void)modTableDraggingEnded;
- (BOOL)trashModAtPath:(NSString*)path error:(NSError**)error;
- (void)deleteMod:(id)sender;
- (NSString *)modSelectionFingerprint;
- (BOOL)modsEditable;
- (BOOL)resolvePendingMods;
- (BOOL)applyMods;
- (BOOL)commitModEdits;
- (void)clearModHistory;
- (BOOL)canUndoModEdit;
- (BOOL)canRedoModEdit;
- (NSString*)modUndoTitle;
- (NSString*)modRedoTitle;
- (void)undoModEdit;
- (void)redoModEdit;
- (void)revertMods:(id)sender;
- (void)refreshMods:(id)sender;
- (NSInteger)modIndexForRow:(NSInteger)row;
- (NSDictionary*)modAtRow:(NSInteger)row;
- (NSString*)separatorTitle:(NSDictionary*)mod;
- (void)clearModConflictView:(id)sender;
- (void)filterMods:(id)sender;
- (NSArray<NSString*>*)selectedModNames;
- (void)filterMods:(id)sender keepingSelection:(NSArray<NSString*>*)names;
- (void)saveModView;
- (void)restoreModView;
- (void)beginModHeaderTracking:(id)sender;
- (void)endModHeaderTracking:(id)sender;
- (void)modViewportChanged:(NSNotification*)notification;
- (void)modTextSizeChanged:(id)sender;
- (void)toggleModColumn:(NSMenuItem*)sender;
- (NSDictionary*)metadataForMod:(NSDictionary*)mod;
- (void)updateModRows;
- (void)toggleMod:(NSButton *)sender;
- (void)moveMod:(NSButton *)sender;
- (void)openModFolder:(id)sender;
- (void)cancelInstall:(id)sender;
- (void)installModURL:(NSURL *)url;
- (void)installModURL:(NSURL*)url beforeMod:(NSString*)anchor;
- (void)installModURL:(NSURL*)url beforeMod:(NSString*)anchor replaceName:(NSString*)replaceName;
- (void)installModURL:(NSURL*)url
            beforeMod:(NSString*)anchor
      targetSeparator:(NSString*)targetSeparator
          replaceName:(NSString*)replaceName
           batchIndex:(NSUInteger)batchIndex
           batchTotal:(NSUInteger)batchTotal
           completion:(void (^)(BOOL succeeded, BOOL cancelled, NSString* errorDesc))completion;
- (void)installModURLs:(NSArray<NSURL*>*)urls;
- (void)installModURLs:(NSArray<NSURL*>*)urls beforeMod:(NSString*)anchor;
- (void)installModURLs:(NSArray<NSURL*>*)urls beforeMod:(NSString*)anchor
       targetSeparator:(NSString*)targetSeparator linkDirectories:(BOOL)linkDirectories;
- (void)installMod:(id)sender;
- (void)installDroppedModURLs:(NSArray<NSURL*>*)urls beforeMod:(NSString*)anchor;
- (void)installDroppedModURLs:(NSArray<NSURL*>*)urls beforeMod:(NSString*)anchor
              targetSeparator:(NSString*)targetSeparator;
- (void)reinstallMod:(id)sender;
- (void)offerMovePackage:(NSURL*)url intoDownloadsForMod:(NSString*)modName;
- (NSString*)downloadDirectory;
- (void)updateInstallationPaths;
- (id<NSPasteboardWriting>)tableView:(NSTableView *)table pasteboardWriterForRow:(NSInteger)row;
- (NSData*)modDocumentSnapshot;
- (void)tableView:(NSTableView*)table draggingSession:(NSDraggingSession*)session
    endedAtPoint:(NSPoint)point operation:(NSDragOperation)operation;
- (NSDragOperation)tableView:(NSTableView *)table
                validateDrop:(id<NSDraggingInfo>)info
                 proposedRow:(NSInteger)row
       proposedDropOperation:(NSTableViewDropOperation)operation;
- (BOOL)tableView:(NSTableView *)table
       acceptDrop:(id<NSDraggingInfo>)info
              row:(NSInteger)row
    dropOperation:(NSTableViewDropOperation)operation;
- (BOOL)selectGameDirectory:(NSString*)folder;
- (void)chooseGameDirectory:(id)sender;
- (BOOL)saveModSelection;
- (BOOL)selectModsDirectory:(NSString*)folder;
- (void)chooseModsDirectory:(id)sender;
- (BOOL)createModsDirectory:(NSString*)folder;
- (void)createModsDirectoryAction:(id)sender;
- (void)modProfileChanged:(id)sender;
- (NSView*)modsPage;
- (NSView*)installationSection;
- (NSView*)settingsPage;
- (NSArray<NSString*>*)debugKeys;
- (NSDictionary*)debugValues;
- (void)debugChanged:(id)sender;
- (void)controlTextDidChange:(NSNotification*)notification;
- (void)textDidChange:(NSNotification*)notification;
- (void)discardDebug:(id)sender;
- (void)clearCaches:(id)sender;
- (void)applyDebug:(id)sender;
- (NSArray<NSString*>*)displayKeys;
- (void)resetDisplay:(id)sender;
- (void)displaySettingChanged:(id)sender;
- (void)resetDebug:(id)sender;
- (void)play:(id)sender;
- (void)startTestMap:(id)sender;
- (void)loadSave:(id)sender;
- (BOOL)canLoadSave;
- (void)toggleAdvancedSettings:(id)sender;
- (void)setAdvancedVisible:(BOOL)visible;
- (void)playSplitResized:(NSNotification*)notification;
- (void)metalSwitchChanged:(id)sender;
- (void)toggleShowDebugPage:(NSControl*)sender;
- (void)showEffectiveSettings:(id)sender;
- (void)rebuildSidebarAndPages;
- (void)toggleSeparator:(id)sender;
- (void)toggleSeparatorAlignment:(NSMenuItem*)sender;
- (void)scrollModlistToBottom;
- (NSView*)displaySection;
- (NSView*)inputSection;
- (NSView*)debugPage;
- (NSView*)troubleshootingPage;
- (NSView*)supportGroup;
- (void)toggleDeveloperMode:(NSButton*)sender;
- (void)showLogs:(id)sender;
- (void)collectReport:(id)sender;
@end


@interface PlayPageController : NSObject
@property(weak) LauncherCoordinator* launcher;
@property(strong) NSArray<NSDictionary*>* visibleSaves;
@property(strong) NSTableView* savesTable;
@property(strong) NSButton* testMapButton;
- (NSView*)playPage;
- (void)play:(id)sender;
- (void)startTestMap:(id)sender;
- (void)loadSave:(id)sender;
- (BOOL)canLoadSave;
- (void)toggleAdvancedSettings:(id)sender;
- (void)setAdvancedVisible:(BOOL)visible;
- (void)playSplitResized:(NSNotification*)notification;
- (void)metalSwitchChanged:(id)sender;
- (void)showLogs:(id)sender;
- (void)collectReport:(id)sender;
- (void)clearCaches:(id)sender;
@end

@interface InstallationPageController : NSObject
@property(weak) LauncherCoordinator* launcher;
@property(strong) NSTextField* modsDirectoryPath;
@property(strong) NSButton* chooseModsButton;
@property(strong) NSButton* createModsButton;
@property(strong) NSTextField* gameDirectoryPath;
@property(strong) NSButton* chooseGameButton;
@property(strong) NSDictionary<NSString*, NSString*>* savedModValues;
@property(assign) BOOL modsInstanceLocked;
@property(assign) BOOL modsProfileLocked;
- (BOOL)selectGameDirectory:(NSString*)folder;
- (void)chooseGameDirectory:(id)sender;
- (BOOL)saveModSelection;
- (BOOL)selectModsDirectory:(NSString*)folder;
- (void)chooseModsDirectory:(id)sender;
- (BOOL)createModsDirectory:(NSString*)folder;
- (void)createModsDirectoryAction:(id)sender;
- (void)modProfileChanged:(id)sender;
- (void)toggleShowDebugPage:(NSControl*)sender;
- (NSView*)developerSection;
- (NSView*)installationSection;
- (NSView*)settingsPage;
@end

@interface ModlistPageController : NSObject <NSMenuDelegate, NSMenuItemValidation>
@property(weak) LauncherCoordinator* launcher;
@property(strong) NSTextField* installationPaths;
@property(strong) NSTableView* modsTable;
@property(strong) NSTextField* modEnabledCount;
@property(copy) NSString* modConflictAnchor;
@property(assign) BOOL rebuildingModSelection;
@property(strong) NSMutableArray<NSNumber*>* visibleModIndexes;
@property(strong) NSMutableSet<NSString*>* collapsedSeparators;
@property(strong) NSMutableDictionary<NSString*, NSArray<NSNumber*>*>* separatorColors;
@property(assign) BOOL separatorCentered;
@property BOOL fullColorSeparators;
@property(strong) NSSearchField* modFilter;
@property(strong) NSButton* hideDisabledMods;
@property(strong) NSPopUpButton* modTextSize;
@property(assign) BOOL modViewReady;
@property(nonatomic) std::shared_ptr<ModSessionService> modSession;
@property(copy) NSString *modTargetFingerprint;
@property(copy) NSData* modDragSnapshot;
@property(copy) NSString* modDragProfile;
@property(copy) NSString* modDragTarget;
@property(strong) XRModMarkerStrip* modMarkers;
@property(strong) NSSplitView* modSplit;
@property(assign) CGFloat modDetailsWidth;
@property(assign) BOOL applyingModDetailsWidth;
@property(assign) BOOL fittingModColumns;
@property(assign) CGFloat modNameWidthOffset;
@property(strong) NSDictionary<NSString*, NSNumber*>* modHeaderInitialWidths;
@property(strong) NSMutableDictionary<NSString*, NSNumber*>* modColumnWidths; // user-chosen, Mod excluded
@property(strong) NSDictionary<NSString*, NSColor*>* modHighlights;
@property(strong) NSOutlineView* modDetailsOutline;
@property(strong) NSTabView* modDetailTabs;
@property(strong) NSSegmentedControl* modDetailTabPicker;
@property(strong) NSOutlineView* modPatchOutline;
@property(strong) NSArray<NSDictionary*>* modPatchRows;
@property(strong) NSArray<NSDictionary*>* modDetailTree;
@property(strong) NSTextField* modDetailsTitle;
@property(strong) NSTextField* modDetailsSummary;
@property(strong) NSTextField* modDetailsFooter;
@property(strong) NSView* modDetailsPane;
@property(strong) NSButton* modDetailsButton;
@property(assign) BOOL modDetailsShown;
@property(assign) std::shared_ptr<std::atomic_bool> detailCancel;
@property(strong) NSArray<NSDictionary*>* mods;
@property(strong) NSMutableDictionary<NSString*, NSArray*>* modMetadataCache; // path -> @[mtime, size, values]
@property(strong) NSTextField* modsStatus;
@property(strong) NSString* modsError;
@property(strong) NSMutableArray* modUndoStack;
@property(strong) NSMutableArray* modRedoStack;
@property(assign) NSUInteger modHistoryGeneration;
@property(assign) BOOL replayingModHistory;
- (void)reloadModsWithProfile:(NSString*)requested;
- (BOOL)canCreateModProfile;
- (void)newModProfile:(id)sender;
- (void)discoverMods;
- (void)scheduleModDiscovery:(double)delay;
- (void)watchModsDirectory;
- (void)windowDidBecomeKey:(NSNotification *)notification;
- (std::vector<xr_mod::ConflictLayer>)modLayers;
- (NSArray<NSString*>*)ignorePatterns;
- (std::vector<std::string>)ignoreVector;
- (void)setIgnorePatterns:(NSArray<NSString*>*)patterns;
- (void)editIgnoredFiles:(id)sender;
- (NSTextField*)detailLabel:(NSString*)text size:(CGFloat)size weight:(NSFontWeight)weight;
- (NSView*)modDetailsView;
- (void)modDetailTabChanged:(id)sender;
- (void)syncModDetailFonts;
- (void)updateModPatchOutline;
- (void)updateConflictHighlights;
- (void)applyModDetailsWidth;
- (void)fitModColumns;
- (void)modSplitResized:(NSNotification*)notification;
- (void)updateModDetailsButton;
- (void)toggleModDetails:(id)sender;
- (void)modDetailsVisibilityChanged;
- (CGFloat)splitView:(NSSplitView*)splitView constrainSplitPosition:(CGFloat)position ofSubviewAt:(NSInteger)index;
- (BOOL)splitView:(NSSplitView*)splitView canCollapseSubview:(NSView*)subview;
- (BOOL)splitView:(NSSplitView*)splitView shouldCollapseSubview:(NSView*)subview forDoubleClickOnDividerAtIndex:(NSInteger)index;
- (void)setModDetailsVisible:(BOOL)visible;
- (NSArray<NSDictionary*>*)detailTreeForFiles:(NSArray<NSDictionary*>*)files patches:(NSArray*)patches
                                     summary:(NSString**)summary;
- (void)showModDetailTree:(NSArray*)tree;
- (void)filterModConflicts:(id)sender;
- (void)updateModDetails;
- (NSInteger)outlineView:(NSOutlineView*)outlineView numberOfChildrenOfItem:(id)item;
- (id)outlineView:(NSOutlineView*)outlineView child:(NSInteger)index ofItem:(id)item;
- (BOOL)outlineView:(NSOutlineView*)outlineView isItemExpandable:(id)item;
- (NSView*)outlineView:(NSOutlineView*)outlineView viewForTableColumn:(NSTableColumn*)column item:(id)item;
- (void)revealModFile:(id)sender;
- (NSInteger)contextModIndex:(id)sender;
- (BOOL)validateMenuItem:(NSMenuItem*)item;
- (NSArray<NSString*>*)contextModNames:(id)sender;
- (void)setContextModsEnabled:(NSMenuItem*)sender;
- (void)menuNeedsUpdate:(NSMenu*)menu;
- (BOOL)moveModNames:(NSArray<NSString*>*)names before:(size_t)before;
- (BOOL)moveModNames:(NSArray<NSString*>*)names before:(size_t)before keepingSelection:(NSArray<NSString*>*)selectionNames;
- (void)sendModsToSeparator:(NSMenuItem*)sender;
- (void)setModPriority:(id)sender;
- (BOOL)checkModOrganizationTarget;
- (NSString*)separatorColorKey:(NSString*)name;
- (NSColor*)separatorColor:(NSString*)name;
- (NSColor*)displayedSeparatorColor:(NSString*)name;
- (void)setSeparatorColor:(NSColor*)color forName:(NSString*)name;
- (void)editSeparatorColor:(id)sender;
- (void)renameMod:(id)sender;
- (void)newSeparator:(id)sender;
- (void)installModToSeparator:(id)sender;
- (void)modTableDraggingExited;
- (void)modTableDraggingEnded;
- (BOOL)trashModAtPath:(NSString*)path error:(NSError**)error;
- (void)deleteMod:(id)sender;
- (NSString *)modSelectionFingerprint;
- (BOOL)modsEditable;
- (BOOL)resolvePendingMods;
- (BOOL)applyMods;
- (BOOL)commitModEdits;
- (void)clearModHistory;
- (BOOL)canUndoModEdit;
- (BOOL)canRedoModEdit;
- (NSString*)modUndoTitle;
- (NSString*)modRedoTitle;
- (void)undoModEdit;
- (void)redoModEdit;
- (void)revertMods:(id)sender;
- (void)refreshMods:(id)sender;
- (NSInteger)modIndexForRow:(NSInteger)row;
- (NSDictionary*)modAtRow:(NSInteger)row;
- (NSString*)separatorTitle:(NSDictionary*)mod;
- (void)clearModConflictView:(id)sender;
- (void)filterMods:(id)sender;
- (NSArray<NSString*>*)selectedModNames;
- (void)filterMods:(id)sender keepingSelection:(NSArray<NSString*>*)names;
- (void)saveModView;
- (void)restoreModView;
- (void)beginModHeaderTracking:(id)sender;
- (void)endModHeaderTracking:(id)sender;
- (void)modViewportChanged:(NSNotification*)notification;
- (void)modTextSizeChanged:(id)sender;
- (void)toggleModColumn:(NSMenuItem*)sender;
- (NSDictionary*)metadataForMod:(NSDictionary*)mod;
- (void)updateModRows;
- (void)toggleMod:(NSButton *)sender;
- (void)moveMod:(NSButton *)sender;
- (void)openModFolder:(id)sender;
- (void)cancelInstall:(id)sender;
- (void)installModURL:(NSURL *)url;
- (void)installModURL:(NSURL*)url beforeMod:(NSString*)anchor;
- (void)installModURL:(NSURL*)url beforeMod:(NSString*)anchor replaceName:(NSString*)replaceName;
- (void)installModURL:(NSURL*)url
            beforeMod:(NSString*)anchor
      targetSeparator:(NSString*)targetSeparator
          replaceName:(NSString*)replaceName
           batchIndex:(NSUInteger)batchIndex
           batchTotal:(NSUInteger)batchTotal
           completion:(void (^)(BOOL succeeded, BOOL cancelled, NSString* errorDesc))completion;
- (void)installModURLs:(NSArray<NSURL*>*)urls;
- (void)installModURLs:(NSArray<NSURL*>*)urls beforeMod:(NSString*)anchor;
- (void)installModURLs:(NSArray<NSURL*>*)urls beforeMod:(NSString*)anchor
       targetSeparator:(NSString*)targetSeparator linkDirectories:(BOOL)linkDirectories;
- (void)installMod:(id)sender;
- (void)installDroppedModURLs:(NSArray<NSURL*>*)urls beforeMod:(NSString*)anchor;
- (void)installDroppedModURLs:(NSArray<NSURL*>*)urls beforeMod:(NSString*)anchor
              targetSeparator:(NSString*)targetSeparator;
- (void)reinstallMod:(id)sender;
- (void)offerMovePackage:(NSURL*)url intoDownloadsForMod:(NSString*)modName;
- (NSString*)downloadDirectory;
- (void)updateInstallationPaths;
- (id<NSPasteboardWriting>)tableView:(NSTableView *)table pasteboardWriterForRow:(NSInteger)row;
- (NSData*)modDocumentSnapshot;
- (void)tableView:(NSTableView*)table draggingSession:(NSDraggingSession*)session
    endedAtPoint:(NSPoint)point operation:(NSDragOperation)operation;
- (NSDragOperation)tableView:(NSTableView *)table
                validateDrop:(id<NSDraggingInfo>)info
                 proposedRow:(NSInteger)row
       proposedDropOperation:(NSTableViewDropOperation)operation;
- (BOOL)tableView:(NSTableView *)table
       acceptDrop:(id<NSDraggingInfo>)info
              row:(NSInteger)row
    dropOperation:(NSTableViewDropOperation)operation;
- (NSView*)modsPage;
- (void)toggleSeparator:(id)sender;
- (void)toggleSeparatorAlignment:(NSMenuItem*)sender;
- (void)scrollModlistToBottom;
@end

@interface DisplayPageController : NSObject
@property(weak) LauncherCoordinator* launcher;
- (NSArray<NSString*>*)displayKeys;
- (void)resetDisplay:(id)sender;
- (void)displaySettingChanged:(id)sender;
- (NSView*)displaySection;
@end

@interface InputPageController : NSObject
@property(weak) LauncherCoordinator* launcher;
@property BOOL rawMouseLocked;
@property BOOL functionKeysLocked;
- (void)syncRawMouseControl;
- (void)syncFunctionKeyControl;
- (NSView*)inputSection;
@end

@interface DebugPageController : NSObject
@property(weak) LauncherCoordinator* launcher;
@property(strong) NSTextView* advanced;
@property(strong) NSButton* applyDebugButton;
@property(strong) NSButton* discardDebugButton;
@property(strong) NSDictionary* debugBaseline;
@property(assign) BOOL debugDirty;
- (NSArray<NSString*>*)debugKeys;
- (NSDictionary*)debugValues;
- (void)debugChanged:(id)sender;
- (void)controlTextDidChange:(NSNotification*)notification;
- (void)textDidChange:(NSNotification*)notification;
- (void)discardDebug:(id)sender;
- (void)applyDebug:(id)sender;
- (void)resetDebug:(id)sender;
- (void)showEffectiveSettings:(id)sender;
- (void)exportResolvedShaders:(id)sender;
- (NSView*)debugPage;
@end

@interface XRSettingsColumns : NSStackView
@property(copy) NSArray<NSLayoutConstraint*>* narrowWidths;
+ (instancetype)columnsWithLeft:(NSView*)left right:(NSView*)right;
@end

@interface AboutPageController : NSObject
@property(weak) LauncherCoordinator* launcher;
- (NSView*)aboutPage;
- (void)showAboutPage:(id)sender;
@end
