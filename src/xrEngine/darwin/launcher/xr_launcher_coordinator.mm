#include "xr_engine_data.h"
#include "xr_launcher_internal.h"
#include "../user_config_seed.h"

// The startup splash reuses this panel and resizes it. The name is cleared first so that size is not saved.
static NSString* const kLauncherFrameAutosaveName = @"AnomalyLauncher";

@implementation XRSettingsBackgroundView
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)info
{
    return self.canInstall && self.canInstall() &&
                   [info.draggingPasteboard availableTypeFromArray:@[ NSPasteboardTypeFileURL ]]
               ? NSDragOperationCopy
               : NSDragOperationNone;
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)info
{
    if (!self.canInstall || !self.canInstall())
        return NO;
    NSArray<NSURL *> *urls =
        [info.draggingPasteboard readObjectsForClasses:@[ NSURL.class ]
                                               options:@{NSPasteboardURLReadingFileURLsOnlyKey : @YES}];
    if (urls.count == 0)
        return NO;
    if (self.installURLs)
        self.installURLs(urls);
    else if (self.installURL)
        self.installURL(urls.firstObject);
    return YES;
}
- (void)draggingExited:(id<NSDraggingInfo>)info
{
}
- (void)draggingEnded:(id<NSDraggingInfo>)info
{
}
- (void)drawRect:(NSRect)dirtyRect
{
    [NSColor.windowBackgroundColor setFill];
    NSRectFill(dirtyRect);
}
@end

// Keep the label on the same vertical pixel boundary at every column width,
// including odd-height rows whose mathematical center lies on a half point.
@interface XRModTextCellView : NSTableCellView
@end

@implementation XRModTextCellView
- (void)setFrameSize:(NSSize)size
{
    [super setFrameSize:size];
    self.needsLayout = YES;
}
- (void)layout
{
    [super layout];
    NSTextField* label = self.textField;
    if (!label) return;
    CGFloat height = ceil(label.intrinsicContentSize.height);
    NSEdgeInsets insets = label.alignmentRectInsets;
    label.frame = NSMakeRect(NSMinX(self.bounds) + 8 - insets.left,
        NSMinY(self.bounds) + round((NSHeight(self.bounds) - height) / 2),
        MAX(0, NSWidth(self.bounds) - 16 + insets.left + insets.right), height);
}
@end

// Section geometry follows the full table content width.
// Forwards Delete/Backspace on the mod list to the controller's delete action.
@implementation XRModTableView
- (NSMenu*)menuForEvent:(NSEvent*)event
{
    NSInteger row = [self rowAtPoint:[self convertPoint:event.locationInWindow fromView:nil]];
    if (row >= 0 && ![self.selectedRowIndexes containsIndex:row] &&
        [self.delegate tableView:self shouldSelectRow:row])
        [self selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
    return [super menuForEvent:event];
}
- (void)keyDown:(NSEvent*)event
{
    unichar key = event.charactersIgnoringModifiers.length ? [event.charactersIgnoringModifiers characterAtIndex:0] : 0;
    if ((key == NSDeleteCharacter || key == NSDeleteFunctionKey) && [self.delegate respondsToSelector:@selector(deleteMod:)])
        [(id)self.delegate performSelector:@selector(deleteMod:) withObject:self];
    else
        [super keyDown:event];
}
- (void)draggingExited:(id<NSDraggingInfo>)sender
{
    if ([NSTableView instancesRespondToSelector:@selector(draggingExited:)])
        [super draggingExited:sender];
    id owner = self.delegate;
    if ([owner respondsToSelector:@selector(modTableDraggingExited)])
        [owner modTableDraggingExited];
}
- (void)draggingEnded:(id<NSDraggingInfo>)sender
{
    if ([NSTableView instancesRespondToSelector:@selector(draggingEnded:)])
        [super draggingEnded:sender];
    id owner = self.delegate;
    if ([owner respondsToSelector:@selector(modTableDraggingEnded)])
        [owner modTableDraggingEnded];
}
@end

// AppKit tiles the table during live header tracking, before its resize notification.
// Suspend fitting for that entire gesture so layout cannot undo the user's drag.
@implementation XRModHeaderView
- (void)mouseDown:(NSEvent*)event
{
    id owner = self.tableView.delegate;
    if ([owner respondsToSelector:@selector(beginModHeaderTracking:)])
        [owner performSelector:@selector(beginModHeaderTracking:) withObject:self];
    @try { [super mouseDown:event]; }
    @finally {
        if ([owner respondsToSelector:@selector(endModHeaderTracking:)])
            [owner performSelector:@selector(endModHeaderTracking:) withObject:self];
    }
}
@end

// Tints a mod row that overlaps the selected mod: orange when the selected mod overrides
// it, green when it overrides the selected mod (the colors of its own ↓/↑ glyphs).
@implementation XRModTintRow
- (void)drawBackgroundInRect:(NSRect)dirtyRect
{
    [super drawBackgroundInRect:dirtyRect];
    if (self.selected) return;
    if (self.tint)
    {
        [[self.tint colorWithAlphaComponent:0.22] setFill];
        NSRectFillUsingOperation(self.bounds, NSCompositingOperationSourceOver);
        [self.tint setFill];
        NSRectFill(NSMakeRect(0, 0, 3, NSHeight(self.bounds)));
        return;
    }
}
@end

// Thin strip beside the list: one tick per highlighted row at its place in the whole
// list, so related mods outside the visible area can be found. Click scrolls there.
@implementation XRModMarkerStrip
- (BOOL)isFlipped { return YES; }
- (void)setMarkers:(NSArray<NSArray*>*)markers { _markers = [markers copy]; self.needsDisplay = YES; }
- (void)drawRect:(NSRect)dirtyRect
{
    CGFloat height = NSHeight(self.bounds) - 3;
    for (NSArray* marker in self.markers)
    {
        [(NSColor*)marker[1] setFill];
        CGFloat y = floor([marker[0] doubleValue] * height);
        [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(1, y, NSWidth(self.bounds) - 2, 3) xRadius:1 yRadius:1] fill];
    }
}
- (void)mouseDown:(NSEvent*)event
{
    NSInteger rows = self.table.numberOfRows;
    if (!rows) return;
    CGFloat y = [self convertPoint:event.locationInWindow fromView:nil].y / MAX(NSHeight(self.bounds), 1);
    [self.table scrollRowToVisible:MIN(rows - 1, MAX(0, (NSInteger)(y * rows)))];
}
@end

@implementation XRModSeparatorRow
- (instancetype)initWithFrame:(NSRect)frame
{
    if ((self = [super initWithFrame:frame]))
    {
        self.clipsToBounds = YES;
        self.dragHandle = [NSImageView new];
        self.dragHandle.image = [NSImage imageWithSystemSymbolName:@"line.3.horizontal"
                                         accessibilityDescription:@"Drag to reorder"];
        self.dragHandle.imageScaling = NSImageScaleProportionallyDown;
        self.dragHandle.toolTip = @"Drag to reorder";
        self.dragHandle.contentTintColor = NSColor.tertiaryLabelColor;
        self.dragHandle.accessibilityElement = NO;
        [self addSubview:self.dragHandle];
        self.titleLabel = [NSTextField labelWithString:@""];
        self.titleLabel.alignment = NSTextAlignmentLeft;
        self.titleLabel.lineBreakMode = NSLineBreakByTruncatingTail;
        [self addSubview:self.titleLabel];
    }
    return self;
}
- (NSRect)columnBounds
{
    if (!self.table) return self.bounds;
    NSRect columns = self.bounds;
    columns.size.width = MAX(NSWidth(self.table.bounds), NSWidth(self.table.enclosingScrollView.contentView.bounds));
    return columns;
}
- (NSRect)dragHandleHitBounds
{
    return NSInsetRect(self.dragHandle.frame, -6, -4);
}
- (NSView*)hitTest:(NSPoint)point
{
    NSPoint local = [self convertPoint:point fromView:self.superview];
    if (self.isHidden || self.alphaValue <= 0 || !NSMouseInRect(local, self.bounds, self.isFlipped))
        return nil;
    // Drag handle yields to the table so reorder works; everywhere else toggles collapse.
    if (NSMouseInRect(local, [self dragHandleHitBounds], self.isFlipped))
        return nil;
    return self;
}
- (void)mouseDown:(NSEvent*)event
{
    id owner = self.table.delegate;
    if ([owner respondsToSelector:@selector(toggleSeparator:)])
        [owner performSelector:@selector(toggleSeparator:) withObject:self];
}
- (NSAccessibilityRole)accessibilityRole
{
    return NSAccessibilityButtonRole;
}
- (BOOL)accessibilityPerformPress
{
    id owner = self.table.delegate;
    if ([owner respondsToSelector:@selector(toggleSeparator:)])
        [owner performSelector:@selector(toggleSeparator:) withObject:self];
    return YES;
}
- (void)layout
{
    [super layout];
    NSString* titleText = self.title ?: @"";
    NSString* countText = self.modCount >= 0 ? [NSString stringWithFormat:@"  (%ld %@)", (long)self.modCount, self.modCount == 1 ? @"mod" : @"mods"] : @"";
    NSColor* textColor = NSColor.labelColor;
    NSFont* titleFont = self.titleFont ?: [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
    NSMutableParagraphStyle* paragraph = [NSMutableParagraphStyle new];
    paragraph.alignment = self.centered ? NSTextAlignmentCenter : NSTextAlignmentLeft;
    paragraph.lineBreakMode = NSLineBreakByTruncatingTail;
    NSDictionary* titleAttrs = @{
        NSFontAttributeName: titleFont,
        NSForegroundColorAttributeName: textColor,
        NSParagraphStyleAttributeName: paragraph
    };
    NSMutableAttributedString* attr = [[NSMutableAttributedString alloc] initWithString:titleText attributes:titleAttrs];
    if (countText.length)
    {
        NSFont* countFont = [NSFont systemFontOfSize:MAX(10.0, titleFont.pointSize - 1.5) weight:NSFontWeightRegular];
        NSColor* countColor = self.tint ? [textColor colorWithAlphaComponent:0.75] : NSColor.secondaryLabelColor;
        [attr appendAttributedString:[[NSAttributedString alloc] initWithString:countText attributes:@{
            NSFontAttributeName: countFont,
            NSForegroundColorAttributeName: countColor,
            NSParagraphStyleAttributeName: paragraph
        }]];
    }
    self.titleLabel.attributedStringValue = attr;
    self.titleLabel.alignment = paragraph.alignment;
    if (self.tint) self.dragHandle.contentTintColor = [textColor colorWithAlphaComponent:0.55];
    else self.dragHandle.contentTintColor = NSColor.tertiaryLabelColor;

    NSRect rect = [self columnBounds];
    CGFloat handleSize = 12;
    self.dragHandle.frame = NSMakeRect(NSMinX(rect) + 8, floor(NSMidY(self.bounds) - handleSize / 2), handleSize, handleSize);
    // Font metrics keep the label flush with the drawn glyphs so the row looks vertically centered.
    CGFloat textHeight = MIN(ceil(titleFont.ascender - titleFont.descender), NSHeight(self.bounds));
    CGFloat textY = floor(NSMidY(self.bounds) - textHeight / 2);
    if (self.centered)
    {
        // Full-width frame so centered glyphs sit on the bar midline; grip floats over the left pad.
        self.titleLabel.frame = NSMakeRect(NSMinX(rect) + 12, textY, MAX(0, NSWidth(rect) - 24), textHeight);
    }
    else
    {
        CGFloat textLeft = NSMaxX(self.dragHandle.frame) + 8;
        self.titleLabel.frame = NSMakeRect(textLeft, textY, MAX(0, NSMaxX(rect) - 12 - textLeft), textHeight);
    }
}
- (void)drawBackgroundInRect:(NSRect)dirtyRect
{
    NSRect rect = [self columnBounds];
    NSRect drawRect = NSIntersectionRect(dirtyRect, rect);
    if (NSIsEmptyRect(drawRect)) return;

    if (self.selected)
    {
        [[NSColor.selectedContentBackgroundColor colorWithAlphaComponent:0.35] setFill];
        NSRectFillUsingOperation(drawRect, NSCompositingOperationSourceOver);
    }
    else
    {
        NSColor* fill = self.fullColor && self.tint ?
            [self.tint colorWithAlphaComponent:0.26] : [NSColor.separatorColor colorWithAlphaComponent:0.10];
        [fill setFill];
        NSRectFillUsingOperation(drawRect, NSCompositingOperationSourceOver);
    }

    if (self.tint)
    {
        NSRect bar = NSMakeRect(rect.origin.x, rect.origin.y, 3, rect.size.height);
        NSRect barDraw = NSIntersectionRect(dirtyRect, bar);
        if (!NSIsEmptyRect(barDraw))
        {
            [self.tint setFill];
            NSRectFillUsingOperation(barDraw, NSCompositingOperationSourceOver);
        }
    }

    NSRect topBorder = NSMakeRect(rect.origin.x, NSMaxY(rect) - 0.5, rect.size.width, 0.5);
    NSRect borderDraw = NSIntersectionRect(dirtyRect, topBorder);
    if (!NSIsEmptyRect(borderDraw))
    {
        [[NSColor.separatorColor colorWithAlphaComponent:0.35] setFill];
        NSRectFillUsingOperation(borderDraw, NSCompositingOperationSourceOver);
    }
}
@end

// Standard responder-chain action also reaches the field editor in modal alerts.
void install_text_edit_menu()
{
    xr_install_app_menu_items();
    NSMenu* main = NSApp.mainMenu;
    if (!main)
    {
        main = [[NSMenu alloc] initWithTitle:@"Main"];
        NSMenuItem* app = [[NSMenuItem alloc] initWithTitle:@"Application" action:nil keyEquivalent:@""];
        app.submenu = [[NSMenu alloc] initWithTitle:@"Application"];
        [main addItem:app]; NSApp.mainMenu = main;
    }
    // Standard text editing items, in menu order. Key equivalents only reach the
    // first responder (text fields, alerts) when a matching menu item exists.
    struct { NSString* title; SEL action; NSString* key; NSEventModifierFlags mods; } const items[] = {
        {@"Undo", @selector(undo:), @"z", NSEventModifierFlagCommand},
        {@"Redo", @selector(redo:), @"z", NSEventModifierFlagCommand | NSEventModifierFlagShift},
        {nil, nil, nil, 0},
        {@"Cut", @selector(cut:), @"x", NSEventModifierFlagCommand},
        {@"Copy", @selector(copy:), @"c", NSEventModifierFlagCommand},
        {@"Paste", @selector(paste:), @"v", NSEventModifierFlagCommand},
        {nil, nil, nil, 0},
        {@"Select All", @selector(selectAll:), @"a", NSEventModifierFlagCommand},
    };
    NSMenu* edit = nil;
    NSMutableSet<NSString*>* present = [NSMutableSet set];
    for (NSMenuItem* item in main.itemArray)
    {
        for (NSMenuItem* action in item.submenu.itemArray)
            if (action.action) [present addObject:NSStringFromSelector(action.action)];
        if ([item.title isEqual:@"Edit"]) edit = item.submenu;
    }
    BOOL missing = NO;
    for (auto const& entry : items)
        if (entry.action && ![present containsObject:NSStringFromSelector(entry.action)]) missing = YES;
    if (!missing) return;
    if (!edit)
    {
        NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:@"Edit" action:nil keyEquivalent:@""];
        edit = [[NSMenu alloc] initWithTitle:@"Edit"]; item.submenu = edit;
        [main insertItem:item atIndex:MIN((NSInteger)1, main.numberOfItems)];
    }
    // NSWindow validates and titles Undo/Redo from its undo manager.
    BOOL pendingSeparator = NO;
    for (auto const& entry : items)
    {
        if (!entry.action) { pendingSeparator = YES; continue; }
        if ([present containsObject:NSStringFromSelector(entry.action)]) continue;
        if (pendingSeparator && edit.numberOfItems && !edit.itemArray.lastObject.isSeparatorItem)
            [edit addItem:NSMenuItem.separatorItem];
        pendingSeparator = NO;
        NSMenuItem* menuItem = [[NSMenuItem alloc] initWithTitle:entry.title action:entry.action keyEquivalent:entry.key];
        menuItem.keyEquivalentModifierMask = entry.mods;
        [edit addItem:menuItem];
    }
}

static BOOL handle_launcher_clipboard_shortcut(NSEvent* event, NSWindow* launcherWindow)
{
    const auto modifiers = event.modifierFlags & (NSEventModifierFlagCommand |
        NSEventModifierFlagShift | NSEventModifierFlagControl | NSEventModifierFlagOption);
    if (modifiers != NSEventModifierFlagCommand)
        return NO;

    NSString* key = event.characters.lowercaseString;
    if (!key.length) key = event.charactersIgnoringModifiers.lowercaseString;
    if (![key isEqualToString:@"c"] && ![key isEqualToString:@"v"])
        return NO;

    // The event's window owns the field editor. Route directly to it so
    // these shortcuts do not depend on application-menu target lookup.
    NSWindow* window = event.window ?: NSApp.keyWindow;
    NSWindow* activeWindow = NSApp.modalWindow ?: launcherWindow;
    if (!window || window != activeWindow ||
        ![window.firstResponder isKindOfClass:NSTextView.class])
        return NO;

    NSTextView* editor = (NSTextView*)window.firstResponder;
    if ([key isEqualToString:@"c"] && editor.isSelectable && editor.selectedRange.length)
        [editor copy:nil];
    else if ([key isEqualToString:@"v"] && editor.isEditable)
        [editor paste:nil];
    else
        return NO;
    return YES;
}

// Text editing keeps the standard undo stack; elsewhere on the Mods page ⌘Z steps
// through the selected profile's modlist history.
@interface XRLauncherUndoManager : NSUndoManager
@property(weak) LauncherCoordinator* launcher;
@end
@implementation XRLauncherUndoManager
- (BOOL)modHistoryActive
{
    LauncherCoordinator* launcher = self.launcher;
    if (!launcher || [launcher.panel.firstResponder isKindOfClass:NSText.class]) return NO;
    return [launcher.pages.selectedTabViewItem.identifier isEqual:XRLauncherModsPage];
}
- (BOOL)canUndo { return self.modHistoryActive ? [self.launcher canUndoModEdit] : [super canUndo]; }
- (BOOL)canRedo { return self.modHistoryActive ? [self.launcher canRedoModEdit] : [super canRedo]; }
- (void)undo { if (self.modHistoryActive) [self.launcher undoModEdit]; else [super undo]; }
- (void)redo { if (self.modHistoryActive) [self.launcher redoModEdit]; else [super redo]; }
- (NSString*)undoMenuItemTitle
{
    return self.modHistoryActive ? [self undoMenuTitleForUndoActionName:[self.launcher modUndoTitle] ?: @""] : [super undoMenuItemTitle];
}
- (NSString*)redoMenuItemTitle
{
    return self.modHistoryActive ? [self redoMenuTitleForUndoActionName:[self.launcher modRedoTitle] ?: @""] : [super redoMenuItemTitle];
}
@end


@interface XRLauncherCardBox : NSBox
- (void)refreshCardColors;
@end

@implementation XRLauncherCardBox
- (void)refreshCardColors
{
    BOOL dark = [self.effectiveAppearance bestMatchFromAppearancesWithNames:@[NSAppearanceNameAqua, NSAppearanceNameDarkAqua]] == NSAppearanceNameDarkAqua;
    self.fillColor = dark ? [NSColor colorWithWhite:1.0 alpha:0.045] : [NSColor colorWithWhite:0.0 alpha:0.025];
    self.borderColor = dark ? [NSColor colorWithWhite:1.0 alpha:0.10] : [NSColor colorWithWhite:0.0 alpha:0.085];
}
- (void)viewDidChangeEffectiveAppearance
{
    [super viewDidChangeEffectiveAppearance];
    [self refreshCardColors];
}
@end

@interface XRLauncherFormDocument : NSView
@end

@implementation XRLauncherFormDocument
- (BOOL)isFlipped { return YES; }
@end

@interface XRLauncherFormScroll : NSScrollView
@property CGFloat maximumFormWidth;
@property CGFloat horizontalInset;
@property(strong) NSLayoutConstraint* documentWidth;
@property(strong) NSLayoutConstraint* contentWidth;
@end

@implementation XRLauncherFormScroll
- (void)tile
{
    [super tile];
    CGFloat viewport = NSWidth(self.contentView.bounds);
    if (viewport != self.documentWidth.constant) self.documentWidth.constant = viewport;
    CGFloat available = MAX(0, viewport - self.horizontalInset * 2);
    CGFloat width = MIN(self.maximumFormWidth, available);
    if (width != self.contentWidth.constant) self.contentWidth.constant = width;
}
@end

static NSColor* sidebar_dynamic_label_color(CGFloat alpha)
{
    return [NSColor colorWithName:nil dynamicProvider:^NSColor*(NSAppearance* appearance) {
        __block NSColor* resolved = nil;
        [appearance performAsCurrentDrawingAppearance:^{
            resolved = alpha < 1.0 ? [NSColor.labelColor colorWithAlphaComponent:alpha] : NSColor.labelColor;
        }];
        return resolved;
    }];
}

static NSColor* sidebar_text_color()
{
    static NSColor* color;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ color = sidebar_dynamic_label_color(1.0); });
    return color;
}

static NSColor* sidebar_inactive_icon_color()
{
    static NSColor* color;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ color = sidebar_dynamic_label_color(0.78); });
    return color;
}

static NSColor* sidebar_secondary_text_color()
{
    static NSColor* color;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ color = sidebar_dynamic_label_color(0.62); });
    return color;
}

@interface XRSidebarCellView : NSTableCellView
- (void)updateSidebarColors;
@end

@implementation XRSidebarCellView
- (void)updateSidebarColors
{
    NSTableRowView* rowView = [self.superview isKindOfClass:NSTableRowView.class]
        ? (NSTableRowView*)self.superview : nil;
    const BOOL selected = rowView && rowView.selected;
    const BOOL focused = !self.window || self.window.isKeyWindow;
    self.textField.textColor = sidebar_text_color();
    self.textField.font = [NSFont systemFontOfSize:13 weight:selected ? NSFontWeightMedium : NSFontWeightRegular];
    self.imageView.contentTintColor = selected
        ? (focused ? NSColor.controlAccentColor : [NSColor.controlAccentColor colorWithAlphaComponent:0.72])
        : sidebar_inactive_icon_color();
}

- (void)setBackgroundStyle:(NSBackgroundStyle)backgroundStyle
{
    [super setBackgroundStyle:backgroundStyle];
    [self updateSidebarColors];
}

- (void)viewDidMoveToSuperview
{
    [super viewDidMoveToSuperview];
    [self updateSidebarColors];
}

- (void)viewDidChangeEffectiveAppearance
{
    [super viewDidChangeEffectiveAppearance];
    [self updateSidebarColors];
}
@end

@interface XRFooterTextButton : NSButton
@end

@implementation XRFooterTextButton
- (void)resetCursorRects
{
    [self addCursorRect:self.bounds cursor:NSCursor.pointingHandCursor];
}
- (void)viewDidChangeEffectiveAppearance
{
    [super viewDidChangeEffectiveAppearance];
    self.needsDisplay = YES;
}
@end

@implementation LauncherCoordinator
- (instancetype)init
{
    if ((self = [super init]))
    {
        self.showDebugPage = [SettingsStore::copy_preference(@"ShowDebugPage") boolValue];
        self.pageControllers = @[[PlayPageController new], [InstallationPageController new], [ModlistPageController new], [DisplayPageController new], [InputPageController new], [DebugPageController new], [AboutPageController new]];
        for (id controller in self.pageControllers) [controller setLauncher:self];
    }
    return self;
}

- (id)pageControllerForSelector:(SEL)selector
{
    for (id controller in self.pageControllers)
        if ([controller respondsToSelector:selector]) return controller;
    return nil;
}

- (BOOL)respondsToSelector:(SEL)selector
{
    return [super respondsToSelector:selector] || [self pageControllerForSelector:selector] != nil;
}

- (NSUndoManager*)windowWillReturnUndoManager:(NSWindow*)window
{
    static XRLauncherUndoManager* manager;
    if (window != self.panel) return nil;
    if (!manager) manager = [XRLauncherUndoManager new];
    manager.launcher = self;
    return manager;
}

- (id)forwardingTargetForSelector:(SEL)selector
{
    return [self pageControllerForSelector:selector] ?: [super forwardingTargetForSelector:selector];
}

- (void)dealloc
{
    if (_modModifierMonitor) [NSEvent removeMonitor:_modModifierMonitor];
}
- (void)setModConflictOptionHeld:(BOOL)held
{
    if (_modConflictOptionHeld == held) return;
    if (held)
    {
        NSScrollView* scroll = self.modsTable.enclosingScrollView;
        self.modPreConflictOrigin = scroll.contentView.bounds.origin;
        self.modHasPreConflictOrigin = scroll != nil;
    }
    _modConflictOptionHeld = held;
    if (held)
        [self tableViewSelectionDidChange:[NSNotification notificationWithName:NSTableViewSelectionDidChangeNotification object:self.modsTable]];
    else
    {
        [self clearModConflictView:nil];
        [self.modsTable layoutSubtreeIfNeeded];
        if (self.modsTable.selectedRow >= 0)
            [self.modsTable scrollRowToVisible:self.modsTable.selectedRow];
        else if (self.modHasPreConflictOrigin)
        {
            NSScrollView* scroll = self.modsTable.enclosingScrollView;
            [scroll.contentView scrollPoint:self.modPreConflictOrigin];
            [scroll reflectScrolledClipView:scroll.contentView];
        }
        self.modHasPreConflictOrigin = NO;
    }
}
- (void)refreshSidebarSelectionColors
{
    [self.sidebar enumerateAvailableRowViewsUsingBlock:^(NSTableRowView* view, NSInteger) {
        id cell = view.numberOfColumns > 0 ? [view viewAtColumn:0] : nil;
        if ([cell respondsToSelector:@selector(updateSidebarColors)])
            [cell updateSidebarColors];
    }];
}
- (void)windowDidBecomeKey:(NSNotification*)notification
{
    [[self pageControllerForSelector:_cmd] windowDidBecomeKey:notification];
    [self refreshSidebarSelectionColors];
}
- (void)windowDidResignKey:(NSNotification*)notification
{
    self.modConflictOptionHeld = NO;
    [self refreshSidebarSelectionColors];
}

- (NSSwitch*)compactSwitch
{
    NSSwitch* toggle = [NSSwitch new];
    toggle.controlSize = NSControlSizeMini;
    return toggle;
}

- (NSControl*)controlForSetting:(NSDictionary*)setting
{
    if ([setting[@"switch"] boolValue] || [setting[@"checkbox"] boolValue])
        return [self compactSwitch];
    NSArray<NSArray<NSString*>*>* choices = setting[@"choices"];
    if (!choices)
    {
        NSTextField* field = [NSTextField textFieldWithString:@""];

        return field;
    }
    NSPopUpButton* popup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    for (NSArray<NSString*>* choice in choices)
    {
        [popup addItemWithTitle:choice[0]];
        popup.lastItem.representedObject = choice[1];
    }

    return popup;
}

- (NSString*)valueOfControl:(NSControl*)control
{
    if ([control isKindOfClass:NSSwitch.class])
        return ((NSSwitch*)control).state == NSControlStateValueOn ? @"1" : @"0";
    if ([control isKindOfClass:NSButton.class] && ![control isKindOfClass:NSPopUpButton.class])
        return ((NSButton*)control).state == NSControlStateValueOn ? @"1" : @"0";
    if ([control isKindOfClass:NSPopUpButton.class])
        return [(NSPopUpButton*)control selectedItem].representedObject ?: @"";
    NSTextField* field = (NSTextField*)control;
    return [(field.currentEditor.string ?: field.stringValue)
        stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
}

- (void)applyValue:(NSString*)value toControl:(NSControl*)control
{
    if (!control) return;
    if ([control isKindOfClass:NSSwitch.class])
    { ((NSSwitch*)control).state = [value isEqual:@"1"] ? NSControlStateValueOn : NSControlStateValueOff; return; }
    if ([control isKindOfClass:NSButton.class] && ![control isKindOfClass:NSPopUpButton.class])
    { ((NSButton*)control).state = [value isEqual:@"1"] ? NSControlStateValueOn : NSControlStateValueOff; return; }
    if ([control isKindOfClass:NSPopUpButton.class])
    {
        NSPopUpButton* popup = (NSPopUpButton*)control;
        NSInteger index = -1;
        for (NSInteger i = 0; i < popup.numberOfItems; ++i)
            if ([[popup itemAtIndex:i].representedObject isEqual:value])
                index = i;
        // The in-game list can save display modes/custom sizes beyond the
        // launcher's short list. Preserve them instead of selecting Default.
        if (index < 0 && value.length)
        {
            [popup addItemWithTitle:value];
            popup.lastItem.representedObject = value;
            index = popup.numberOfItems - 1;
        }
        [popup selectItemAtIndex:index < 0 ? 0 : index];
        return;
    }
    ((NSTextField*)control).stringValue = value ?: @"";
}

- (void)refreshEffectiveSettings
{
    if (!self.draftSettings) self.draftSettings = [SettingsStore::saved_values() mutableCopy];
    for (NSString* key in self.effectiveSettings)
    {
        if (!self.controls[key] || ![self.effectiveSettings[key][@"editable"] boolValue]) continue;
        NSString* value = [self valueOfControl:self.controls[key]];
        if ([value isEqual:self.effectiveSettings[key][@"value"]]) continue;
        if (value.length) self.draftSettings[key] = value;
        else [self.draftSettings removeObjectForKey:key];
    }
    self.effectiveSettings = RuntimeConfiguration::snapshot(self.draftSettings, self.advanced.string ?: @"");
    NSMutableDictionary* help = [NSMutableDictionary new];
    for (NSDictionary* definition in RuntimeConfiguration::known_settings())
        if (definition[@"help"]) help[definition[@"key"]] = definition[@"help"];
    for (NSString* key in self.controls)
    {
        NSDictionary* entry = self.effectiveSettings[key];
        if (!entry) continue;
        NSControl* control = self.controls[key];
        if (!control.currentEditor || ![entry[@"editable"] boolValue])
            [self applyValue:entry[@"value"] toControl:control];
        control.enabled = [entry[@"editable"] boolValue];
        NSTextField* lock = self.settingLockLabels[key];
        NSString* source = entry[@"source"];
        lock.stringValue = [source isEqual:@"environment"] ? @"Set by the process environment." :
            [source isEqual:@"advanced overrides"] ? @"Set in Environment overrides." : @"Locked by safe mode.";
        lock.hidden = control.enabled;

        NSString* detail = self.developerMode ? [NSString stringWithFormat:@"%@=%@ · %@%@", key, entry[@"value"], entry[@"source"],
            control.enabled ? @"" : @" (locked)"] :
            [NSString stringWithFormat:control.enabled ? @"Changes apply when the game starts (%@)." : @"Set outside the launcher (%@). Change that override to edit this option.", entry[@"source"]];
        control.toolTip = help[key] ? (self.developerMode || !control.enabled
            ? [NSString stringWithFormat:@"%@\n\n%@", help[key], detail] : help[key]) : detail;
    }
    self.rawMouseLocked = ![self.effectiveSettings[@"DARWIN_RAW_MOUSE"][@"editable"] boolValue];
    self.functionKeysLocked = ![self.effectiveSettings[@"DARWIN_FUNCTION_KEYS"][@"editable"] boolValue];
    if (self.chooseModsButton && self.effectiveSettings[@"DARWIN_MO2_INSTANCE"])
        self.chooseModsButton.enabled = [self.effectiveSettings[@"DARWIN_MO2_INSTANCE"][@"editable"] boolValue];
    if (self.createModsButton && self.effectiveSettings[@"DARWIN_MO2_INSTANCE"])
        self.createModsButton.enabled = [self.effectiveSettings[@"DARWIN_MO2_INSTANCE"][@"editable"] boolValue];
}

- (void)loadControls
{
    NSDictionary<NSString*, NSString*>* values = SettingsStore::saved_values();
    self.draftSettings = [values mutableCopy];
    self.effectiveSettings = nil;
    self.savedModValues = values;
    self.advanced.string = SettingsStore::saved_advanced();
    [self refreshEffectiveSettings];
    if ([self.effectiveSettings[@"DARWIN_RAW_MOUSE"][@"editable"] boolValue])
    {
        self.draftSettings[@"DARWIN_RAW_MOUSE"] = @"1";
        [self refreshEffectiveSettings];
    }
    [self reloadModsWithProfile:self.effectiveSettings[@"DARWIN_MO2_PROFILE"][@"value"]];
    self.debugBaseline = [self debugValues];
    [self debugChanged:nil];
}

// Keep the configurator's sidebar, grouped forms and bottom bar in AppKit. The
// native launcher has one engine; its Play page is a save table, not an app grid.
- (NSTextField*)caption:(NSString*)text
{
    NSTextField* label = [NSTextField wrappingLabelWithString:text];
    label.font = [NSFont systemFontOfSize:11];
    label.textColor = NSColor.secondaryLabelColor;
    return label;
}

- (NSStackView*)verticalStack
{
    NSStackView* stack = [NSStackView stackViewWithViews:@[]];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeLeading;
    stack.spacing = 16;
    return stack;
}

- (void)addFullWidth:(NSView*)view toStack:(NSStackView*)stack
{
    [stack addArrangedSubview:view];
    [view.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active = YES;
}

- (NSButton*)toolbarButtonWithSymbol:(NSString*)symbol title:(NSString*)title target:(id)target action:(SEL)action
{
    NSImage* image = [NSImage imageWithSystemSymbolName:symbol accessibilityDescription:title];
    image = [image imageWithSymbolConfiguration:
        [NSImageSymbolConfiguration configurationWithPointSize:15 weight:NSFontWeightMedium]];
    NSButton* button = [NSButton buttonWithImage:image target:target action:action];
    button.bordered = NO;
    button.title = @"";
    button.imagePosition = NSImageOnly;
    button.toolTip = title;
    button.accessibilityLabel = title;
    button.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
    [button.widthAnchor constraintGreaterThanOrEqualToConstant:28].active = YES;
    [button.heightAnchor constraintEqualToConstant:28].active = YES;
    [button setContentCompressionResistancePriority:NSLayoutPriorityRequired
        forOrientation:NSLayoutConstraintOrientationHorizontal];
    return button;
}

- (NSButton*)inspectorToggleButtonWithTitle:(NSString*)title target:(id)target action:(SEL)action
{
    NSImage* image = [NSImage imageWithSystemSymbolName:@"sidebar.right" accessibilityDescription:title];
    image = [image imageWithSymbolConfiguration:
        [NSImageSymbolConfiguration configurationWithPointSize:15 weight:NSFontWeightMedium]];
    NSButton* button = [NSButton buttonWithTitle:title image:image target:target action:action];
    [button setButtonType:NSButtonTypeToggle];
    button.bordered = NO;
    button.imagePosition = NSImageLeft;
    button.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
    button.toolTip = title;
    button.accessibilityLabel = title;
    [button.heightAnchor constraintEqualToConstant:28].active = YES;
    [button setContentCompressionResistancePriority:NSLayoutPriorityRequired
        forOrientation:NSLayoutConstraintOrientationHorizontal];
    return button;
}

- (void)updateInspectorToggleButton:(NSButton*)button active:(BOOL)active activeTooltip:(NSString*)activeTooltip inactiveTooltip:(NSString*)inactiveTooltip
{
    NSString* action = active ? activeTooltip : inactiveTooltip;
    button.state = active ? NSControlStateValueOn : NSControlStateValueOff;
    button.contentTintColor = active ? NSColor.controlAccentColor : nil;
    button.toolTip = action;
    button.accessibilityLabel = action;
}

- (void)updatePrimaryLaunchAction
{
    BOOL play = [self.pages.selectedTabViewItem.identifier isEqual:@"Play"];
    BOOL loadPrimary = play && [self canLoadSave];
    self.loadSaveButton.enabled = loadPrimary;
    self.loadSaveButton.keyEquivalent = loadPrimary ? @"\r" : @"";
    self.mainMenuButton.keyEquivalent = loadPrimary ? @"" : @"\r";
    self.panel.defaultButtonCell = (NSButtonCell*)(loadPrimary ? self.loadSaveButton.cell : self.mainMenuButton.cell);
}

- (NSScrollView*)tableScrollViewForTable:(NSTableView*)table
{
    // Clear the macOS table corner view so no stray banner box appears above a legacy scroller.
    table.cornerView = nil;
    NSScrollView* scroll = [NSScrollView new];
    scroll.documentView = table;
    scroll.hasVerticalScroller = YES;
    scroll.hasHorizontalScroller = YES;
    scroll.autohidesScrollers = YES;
    scroll.borderType = NSNoBorder;
    scroll.verticalScroller.controlSize = NSControlSizeSmall;
    scroll.horizontalScroller.controlSize = NSControlSizeSmall;
    return scroll;
}

- (NSStackView*)formRowWithLabel:(NSView*)label control:(NSView*)control
{
    NSStackView* row = [NSStackView stackViewWithViews:@[label, control]];
    row.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    row.alignment = NSLayoutAttributeCenterY;
    row.spacing = 8;
    [label setContentHuggingPriority:NSLayoutPriorityDefaultLow - 1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    [label setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow forOrientation:NSLayoutConstraintOrientationHorizontal];
    [control setContentHuggingPriority:NSLayoutPriorityDefaultHigh forOrientation:NSLayoutConstraintOrientationHorizontal];
    return row;
}

- (NSTextField*)sectionTitle:(NSString*)title
{
    NSTextField* label = [NSTextField labelWithString:title];
    label.font = [NSFont systemFontOfSize:14 weight:NSFontWeightSemibold];
    return label;
}

- (NSView*)sectionHeader:(NSView*)heading
{
    NSStackView* header = [self verticalStack];
    header.spacing = 5;
    header.edgeInsets = NSEdgeInsetsMake(2, 0, 0, 0);
    [header setHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationVertical];
    [self addFullWidth:heading toStack:header];
    NSBox* divider = [NSBox new];
    divider.boxType = NSBoxSeparator;
    [self addFullWidth:divider toStack:header];
    [header.heightAnchor constraintGreaterThanOrEqualToConstant:25].active = YES;
    return header;
}

- (NSView*)settingsRows:(NSArray<NSString*>*)keys
{
    return [self settingsRows:keys trailingControls:NO];
}

- (NSView*)settingsRows:(NSArray<NSString*>*)keys trailingControls:(BOOL)trailingControls
{
    NSStackView* group = [self verticalStack];
    group.spacing = 8;
    group.detachesHiddenViews = YES;
    for (NSString* key in keys)
    {
        NSDictionary* setting = nil;
        for (NSDictionary* candidate in RuntimeConfiguration::known_settings())
            if ([candidate[@"key"] isEqualToString:key])
                setting = candidate;
        NSControl* control = [self controlForSetting:setting];
        control.toolTip = self.developerMode ? key : nil;
        control.accessibilityLabel = setting[@"title"];
        control.accessibilityIdentifier = key;
        self.controls[key] = control;
        const BOOL isSwitch = [setting[@"switch"] boolValue] || [setting[@"checkbox"] boolValue];
        NSTextField* label = [NSTextField wrappingLabelWithString:setting[@"title"]];
        label.toolTip = self.developerMode ? key : nil;
        if (isSwitch || trailingControls)
        {
            if (!isSwitch)
                [control.widthAnchor constraintEqualToConstant:136].active = YES;
            [self addFullWidth:[self formRowWithLabel:label control:control] toStack:group];
        }
        else
        {
            [label.widthAnchor constraintEqualToConstant:125].active = YES;
            [control.widthAnchor constraintLessThanOrEqualToConstant:220].active = YES;
            [control setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow
                forOrientation:NSLayoutConstraintOrientationHorizontal];
            NSStackView* row = [NSStackView stackViewWithViews:@[label, control]];
            row.orientation = NSUserInterfaceLayoutOrientationHorizontal;
            row.alignment = NSLayoutAttributeCenterY;
            row.spacing = 8;
            [group addArrangedSubview:row];
            NSLayoutConstraint* fill = [row.widthAnchor constraintEqualToAnchor:group.widthAnchor];
            fill.priority = NSLayoutPriorityDefaultHigh;
            fill.active = YES;
            [row.widthAnchor constraintLessThanOrEqualToAnchor:group.widthAnchor].active = YES;
        }
        if (self.settingLockLabels)
        {
            NSTextField* lock = [self caption:@""];
            lock.hidden = YES;
            self.settingLockLabels[key] = lock;
            [self addFullWidth:lock toStack:group];
        }
    }
    return group;
}

- (NSBox*)cardSeparator
{
    NSBox* divider = [NSBox new];
    divider.boxType = NSBoxSeparator;
    divider.alphaValue = 0.6;
    return divider;
}

- (NSBox*)settingsCardWithContent:(NSView*)content
{
    XRLauncherCardBox* card = [XRLauncherCardBox new];
    card.boxType = NSBoxCustom;
    card.titlePosition = NSNoTitle;
    card.cornerRadius = 10;
    card.borderWidth = 1;
    card.contentViewMargins = NSZeroSize;
    [card refreshCardColors];
    content.translatesAutoresizingMaskIntoConstraints = NO;
    [card.contentView addSubview:content];
    [NSLayoutConstraint activateConstraints:@[
        [content.leadingAnchor constraintEqualToAnchor:card.contentView.leadingAnchor constant:16],
        [content.trailingAnchor constraintEqualToAnchor:card.contentView.trailingAnchor constant:-16],
        [content.topAnchor constraintEqualToAnchor:card.contentView.topAnchor constant:14],
        [content.bottomAnchor constraintEqualToAnchor:card.contentView.bottomAnchor constant:-14],
    ]];
    return card;
}

- (NSView*)settingsSectionWithTitle:(NSString*)title content:(NSView*)content
{
    NSStackView* section = [self verticalStack];
    section.spacing = 8;
    [section setHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationVertical];
    NSTextField* heading = [self sectionTitle:title];
    NSView* headingRow = [NSView new];
    heading.translatesAutoresizingMaskIntoConstraints = NO;
    [headingRow addSubview:heading];
    [NSLayoutConstraint activateConstraints:@[
        [heading.leadingAnchor constraintEqualToAnchor:headingRow.leadingAnchor constant:4],
        [heading.trailingAnchor constraintEqualToAnchor:headingRow.trailingAnchor],
        [heading.topAnchor constraintEqualToAnchor:headingRow.topAnchor],
        [heading.bottomAnchor constraintEqualToAnchor:headingRow.bottomAnchor],
    ]];
    [self addFullWidth:headingRow toStack:section];
    [self addFullWidth:[self settingsCardWithContent:content] toStack:section];
    return section;
}

- (NSScrollView*)scrollableForm:(NSView*)body
                   maximumWidth:(CGFloat)maximumWidth
                horizontalInset:(CGFloat)horizontalInset
                       topInset:(CGFloat)topInset
                    bottomInset:(CGFloat)bottomInset
{
    XRLauncherFormScroll* scroll = [XRLauncherFormScroll new];
    scroll.maximumFormWidth = maximumWidth;
    scroll.horizontalInset = horizontalInset;
    scroll.drawsBackground = NO;
    scroll.hasVerticalScroller = YES;
    scroll.autohidesScrollers = YES;
    NSView* document = [XRLauncherFormDocument new];
    scroll.documentView = document;
    document.translatesAutoresizingMaskIntoConstraints = NO;
    body.translatesAutoresizingMaskIntoConstraints = NO;
    [document addSubview:body];
    scroll.documentWidth = [document.widthAnchor constraintEqualToConstant:maximumWidth + horizontalInset * 2];
    scroll.contentWidth = [body.widthAnchor constraintEqualToConstant:maximumWidth];
    [NSLayoutConstraint activateConstraints:@[
        [document.topAnchor constraintEqualToAnchor:scroll.contentView.topAnchor],
        [document.leadingAnchor constraintEqualToAnchor:scroll.contentView.leadingAnchor],
        scroll.documentWidth,
        [body.topAnchor constraintEqualToAnchor:document.topAnchor constant:topInset],
        [body.bottomAnchor constraintEqualToAnchor:document.bottomAnchor constant:-bottomInset],
        [body.centerXAnchor constraintEqualToAnchor:document.centerXAnchor],
        scroll.contentWidth,
    ]];
    return scroll;
}

- (NSScrollView*)scrollableForm:(NSView*)body maximumWidth:(CGFloat)maximumWidth
{
    return [self scrollableForm:body maximumWidth:maximumWidth horizontalInset:0 topInset:0 bottomInset:0];
}

- (NSView*)pageWithTitle:(NSString*)title body:(NSView*)body maximumWidth:(CGFloat)maximumWidth
{
    NSStackView* column = [self verticalStack];
    column.spacing = 20;
    NSTextField* heading = [NSTextField labelWithString:title];
    heading.font = [NSFont systemFontOfSize:22 weight:NSFontWeightBold];
    [column addArrangedSubview:heading];
    [self addFullWidth:body toStack:column];

    NSScrollView* scroll = [self scrollableForm:column maximumWidth:maximumWidth
                                horizontalInset:24 topInset:28 bottomInset:24];
    NSView* page = [NSView new];
    scroll.translatesAutoresizingMaskIntoConstraints = NO;
    [page addSubview:scroll];
    [NSLayoutConstraint activateConstraints:@[
        [scroll.leadingAnchor constraintEqualToAnchor:page.leadingAnchor],
        [scroll.trailingAnchor constraintEqualToAnchor:page.trailingAnchor],
        [scroll.topAnchor constraintEqualToAnchor:page.topAnchor],
        [scroll.bottomAnchor constraintEqualToAnchor:page.bottomAnchor],
    ]];
    return page;
}

// About: the exact engine, DXMT and vkd3d builds, read from the BUILD-MANIFEST.json that packaging
// writes into the bundle, so a test or bug report can name them.
- (NSString*)modOverrideForKey:(NSString*)key
{
    NSDictionary* entry = RuntimeConfiguration::snapshot(self.draftSettings ?: SettingsStore::saved_values(), self.advanced.string)[key];
    return [entry[@"source"] isEqual:@"environment"] ? entry[@"value"] : nil;
}

- (void)rebuildSidebarAndPages
{
    NSString* currentlySelectedTitle = self.pages.selectedTabViewItem.identifier;

    NSMutableArray* categories = [@[
        @{@"title": @"Play", @"symbol": @"play.circle"},
        @{@"title": XRLauncherModsPage, @"symbol": @"square.stack.3d.up"},
        @{@"title": @"Settings", @"symbol": @"gearshape"},
        @{@"title": @"About", @"symbol": @"info.circle"},
    ] mutableCopy];
    if (self.showDebugPage)
    {
        [categories addObject:@{@"spacer": @YES}];
        [categories addObject:@{@"title": @"Debug", @"symbol": @"ladybug"}];
    }
    self.categories = categories;

    if (!self.pages)
    {
        self.pages = [NSTabView new];
        self.pages.delegate = self;
        self.pages.tabViewType = NSNoTabsNoBorder;
        self.pages.translatesAutoresizingMaskIntoConstraints = NO;
    }
    while (self.pages.tabViewItems.count > 0)
        [self.pages removeTabViewItem:self.pages.tabViewItems.firstObject];

    auto addPage = ^(NSString* title, NSView* view) {
        NSTabViewItem* item = [[NSTabViewItem alloc] initWithIdentifier:title];
        item.view = view;
        [self.pages addTabViewItem:item];
    };
    // Construct every page once. Hidden diagnostics retain their override draft,
    // and changing navigation never replaces controls or the selected save/mod.
    // The Mods page creates the shared folder controls that Settings shows.
    if (!self.cachedPages)
    {
        NSView* play = [self playPage], *mods = [self modsPage];
        self.cachedPages = @{@"Play": play, XRLauncherModsPage: mods, @"Settings": [self settingsPage],
            @"Debug": [self debugPage], @"About": [self aboutPage]};
    }
    for (NSDictionary* category in self.categories)
        if (category[@"title"]) addPage(category[@"title"], self.cachedPages[category[@"title"]]);

    [self.sidebar reloadData];
    NSInteger targetRow = 0;
    if (currentlySelectedTitle)
    {
        for (NSInteger r = 0; r < (NSInteger)self.categories.count; ++r)
        {
            if ([self.categories[r][@"title"] isEqualToString:currentlySelectedTitle])
            {
                targetRow = r;
                break;
            }
        }
    }
    [self.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:targetRow] byExtendingSelection:NO];
    NSInteger pageIndex = [self pageIndexForSidebarRow:targetRow];
    if (pageIndex >= 0 && pageIndex < self.pages.numberOfTabViewItems)
        [self.pages selectTabViewItemAtIndex:pageIndex];
}

- (NSAttributedString*)footerBuildAttributedTitle:(NSString*)title color:(NSColor*)color
{
    return [[NSAttributedString alloc] initWithString:title ?: @"" attributes:@{
        NSFontAttributeName: [NSFont systemFontOfSize:11],
        NSForegroundColorAttributeName: color ?: sidebar_secondary_text_color(),
    }];
}

- (void)loadFooterBuildInfo
{
    NSString* path = [NSBundle.mainBundle pathForResource:@"BUILD-MANIFEST" ofType:@"json"];
    NSData* data = path ? [NSData dataWithContentsOfFile:path] : nil;
    NSDictionary* manifest = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
    if (![manifest isKindOfClass:NSDictionary.class])
    {
        self.footerBuildTitle = nil;
        self.footerBuildDetails = nil;
        return;
    }
    NSDictionary* engine = [manifest[@"engine"] isKindOfClass:NSDictionary.class] ? manifest[@"engine"] : @{};
    NSDictionary* meta = [manifest[@"meta"] isKindOfClass:NSDictionary.class] ? manifest[@"meta"] : @{};
    NSString* (^text)(id) = ^NSString*(id value) {
        return [value isKindOfClass:NSString.class] && [value length] ? value : @"unknown";
    };
    NSString* (^build)(id, id) = ^NSString*(id branch, id commit) {
        NSString* hash = text(commit);
        return [NSString stringWithFormat:@"%@ · %@", text(branch), hash.length > 9 ? [hash substringToIndex:9] : hash];
    };
    self.footerBuildTitle = [NSString stringWithFormat:@"%@ · %@", text(engine[@"branch"]), text(engine[@"build_version"])];
    self.footerBuildDetails = [NSString stringWithFormat:@"Engine %@\nBuild %@ · built %@\nDXMT %@\nvkd3d %@",
        build(engine[@"branch"], engine[@"commit"]), text(engine[@"build_version"]), text(meta[@"built_at"]),
        build(meta[@"dxmt_branch"], meta[@"dxmt_commit"]), build(meta[@"vkd3d_branch"], meta[@"vkd3d_commit"])];
}

- (void)copyBuildDetails:(id)sender
{
    if (!self.footerBuildDetails.length) return;
    [NSPasteboard.generalPasteboard clearContents];
    [NSPasteboard.generalPasteboard setString:self.footerBuildDetails forType:NSPasteboardTypeString];
    self.footerBuildButton.attributedTitle = [self footerBuildAttributedTitle:@"Copied build details" color:sidebar_text_color()];
    __weak LauncherCoordinator* weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(1.5 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        LauncherCoordinator* target = weakSelf;
        if (target && target.footerBuildTitle.length)
            target.footerBuildButton.attributedTitle = [target footerBuildAttributedTitle:target.footerBuildTitle color:sidebar_secondary_text_color()];
    });
}

- (void)tabView:(NSTabView*)tabView didSelectTabViewItem:(NSTabViewItem*)item
{
    BOOL mods = [item.identifier isEqual:XRLauncherModsPage];
    BOOL play = [item.identifier isEqual:@"Play"];
    self.loadSaveButton.hidden = !play;
    self.modEnabledCount.hidden = !mods;
    self.footerBuildButton.hidden = !self.footerBuildDetails.length;
    [self updatePrimaryLaunchAction];
}

- (void)build
{
    if (self.modModifierMonitor) [NSEvent removeMonitor:self.modModifierMonitor];
    __weak LauncherCoordinator* modifierTarget = self;
    self.modModifierMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskFlagsChanged handler:^NSEvent*(NSEvent* event) {
        LauncherCoordinator* target = modifierTarget;
        if (target.panel.isKeyWindow && target.sidebar.selectedRow >= 0 && [target.categories[target.sidebar.selectedRow][@"title"] isEqual:XRLauncherModsPage])
            target.modConflictOptionHeld = (event.modifierFlags & NSEventModifierFlagOption) != 0;
        return event;
    }];
    self.controls = [NSMutableDictionary new];
    self.settingLockLabels = [NSMutableDictionary new];
    self.cachedPages = nil;
    self.showDebugPage = [SettingsStore::copy_preference(@"ShowDebugPage") boolValue];

    NSVisualEffectView* sidebarBackground = [NSVisualEffectView new];
    sidebarBackground.material = NSVisualEffectMaterialSidebar;
    sidebarBackground.blendingMode = NSVisualEffectBlendingModeBehindWindow;
    sidebarBackground.translatesAutoresizingMaskIntoConstraints = NO;
    self.sidebar = [NSTableView new];
    [self.sidebar addTableColumn:[[NSTableColumn alloc] initWithIdentifier:@"category"]];
    self.sidebar.headerView = nil;
    self.sidebar.style = NSTableViewStyleSourceList;
    self.sidebar.selectionHighlightStyle = NSTableViewSelectionHighlightStyleNone;
    self.sidebar.backgroundColor = NSColor.clearColor;
    self.sidebar.rowHeight = 36;
    self.sidebar.dataSource = self;
    self.sidebar.delegate = self;
    self.sidebar.allowsEmptySelection = YES;
    self.sidebar.allowsMultipleSelection = NO;
    [self.sidebar setAccessibilityLabel:@"Launcher categories"];
    NSScrollView* sidebarScroll = [NSScrollView new];
    sidebarScroll.drawsBackground = NO;
    sidebarScroll.documentView = self.sidebar;
    sidebarScroll.translatesAutoresizingMaskIntoConstraints = NO;

    [self loadFooterBuildInfo];
    XRFooterTextButton* buildButton = [XRFooterTextButton buttonWithTitle:@"" target:self action:@selector(copyBuildDetails:)];
    buildButton.bordered = NO;
    buildButton.alignment = NSTextAlignmentLeft;
    buildButton.cell.lineBreakMode = NSLineBreakByTruncatingTail;
    buildButton.accessibilityIdentifier = @"copyBuildDetails";
    buildButton.accessibilityLabel = self.footerBuildTitle.length
        ? [NSString stringWithFormat:@"Copy build details (%@)", self.footerBuildTitle] : @"Copy build details";
    buildButton.toolTip = @"Click to copy build details";
    buildButton.attributedTitle = [self footerBuildAttributedTitle:self.footerBuildTitle color:sidebar_secondary_text_color()];
    buildButton.hidden = !self.footerBuildDetails.length;
    buildButton.translatesAutoresizingMaskIntoConstraints = NO;
    [buildButton setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow
        forOrientation:NSLayoutConstraintOrientationHorizontal];
    self.footerBuildButton = buildButton;

    [sidebarBackground addSubview:sidebarScroll];
    [sidebarBackground addSubview:self.footerBuildButton];
    [NSLayoutConstraint activateConstraints:@[
        [sidebarScroll.leadingAnchor constraintEqualToAnchor:sidebarBackground.leadingAnchor constant:8],
        [sidebarScroll.trailingAnchor constraintEqualToAnchor:sidebarBackground.trailingAnchor constant:-8],
        [sidebarScroll.topAnchor constraintEqualToAnchor:sidebarBackground.topAnchor constant:44],
        [sidebarScroll.bottomAnchor constraintEqualToAnchor:self.footerBuildButton.topAnchor constant:-8],
        [self.footerBuildButton.leadingAnchor constraintEqualToAnchor:sidebarBackground.leadingAnchor constant:14],
        [self.footerBuildButton.trailingAnchor constraintEqualToAnchor:sidebarBackground.trailingAnchor constant:-12],
        [self.footerBuildButton.bottomAnchor constraintEqualToAnchor:sidebarBackground.bottomAnchor constant:-14],
    ]];

    [self rebuildSidebarAndPages];

    NSView* spacer = [NSView new];
    [spacer setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    NSButton* menu = [NSButton buttonWithTitle:@"Main Menu" target:self action:@selector(play:)];
    self.mainMenuButton = menu;
    menu.keyEquivalent = @"\r";
    [menu setContentCompressionResistancePriority:NSLayoutPriorityRequired
        forOrientation:NSLayoutConstraintOrientationHorizontal];
    self.modEnabledCount.hidden = YES;
    NSStackView* buttons = [NSStackView stackViewWithViews:@[self.modEnabledCount, spacer, self.loadSaveButton, menu]];
    buttons.alignment = NSLayoutAttributeCenterY;
    buttons.detachesHiddenViews = YES;
    buttons.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    buttons.spacing = 12;
    buttons.translatesAutoresizingMaskIntoConstraints = NO;
    NSBox* divider = [NSBox new];
    divider.boxType = NSBoxSeparator;
    divider.translatesAutoresizingMaskIntoConstraints = NO;
    NSBox* sidebarDivider = [NSBox new];
    sidebarDivider.boxType = NSBoxSeparator;
    sidebarDivider.translatesAutoresizingMaskIntoConstraints = NO;
    XRSettingsBackgroundView *root = [XRSettingsBackgroundView new];
    __weak LauncherCoordinator *dropTarget = self;
    root.canInstall = ^BOOL {
      LauncherCoordinator *target = dropTarget;
      return target && [target modsEditable];
    };
    root.installURLs = ^(NSArray<NSURL *> *urls) {
      [dropTarget installDroppedModURLs:urls beforeMod:nil];
    };
    root.installURL = ^(NSURL *url) {
      if (url) [dropTarget installDroppedModURLs:@[url] beforeMod:nil];
    };
    [root registerForDraggedTypes:@[ NSPasteboardTypeFileURL ]];
    [root addSubview:sidebarBackground];
    [root addSubview:self.pages];
    [root addSubview:buttons];
    [root addSubview:divider];
    [root addSubview:sidebarDivider];
    [NSLayoutConstraint activateConstraints:@[
        [sidebarBackground.topAnchor constraintEqualToAnchor:root.topAnchor],
        [sidebarBackground.leadingAnchor constraintEqualToAnchor:root.leadingAnchor],
        [sidebarBackground.widthAnchor constraintEqualToConstant:160],
        [sidebarBackground.bottomAnchor constraintEqualToAnchor:root.bottomAnchor],
        [sidebarDivider.leadingAnchor constraintEqualToAnchor:sidebarBackground.trailingAnchor],
        [sidebarDivider.widthAnchor constraintEqualToConstant:1],
        [sidebarDivider.topAnchor constraintEqualToAnchor:root.topAnchor],
        [sidebarDivider.bottomAnchor constraintEqualToAnchor:root.bottomAnchor],
        [buttons.leadingAnchor constraintEqualToAnchor:sidebarDivider.trailingAnchor constant:24],
        [buttons.trailingAnchor constraintEqualToAnchor:root.trailingAnchor constant:-24],
        [buttons.bottomAnchor constraintEqualToAnchor:root.bottomAnchor constant:-16],
        [divider.leadingAnchor constraintEqualToAnchor:sidebarDivider.trailingAnchor],
        [divider.trailingAnchor constraintEqualToAnchor:root.trailingAnchor],
        [divider.bottomAnchor constraintEqualToAnchor:buttons.topAnchor constant:-16],
        [self.pages.leadingAnchor constraintEqualToAnchor:sidebarDivider.trailingAnchor],
        [self.pages.trailingAnchor constraintEqualToAnchor:root.trailingAnchor],
        [self.pages.topAnchor constraintEqualToAnchor:root.topAnchor],
        [self.pages.bottomAnchor constraintEqualToAnchor:divider.topAnchor],
    ]];
    install_text_edit_menu();
    // Balanced default size for first run; user frame is restored via kLauncherFrameAutosaveName.
    self.panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 1280, 800)
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                  NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable |
                  NSWindowStyleMaskFullSizeContentView
        backing:NSBackingStoreBuffered defer:NO];
    self.panel.title = @"Anomaly";
    self.panel.titleVisibility = NSWindowTitleHidden;
    self.panel.titlebarAppearsTransparent = YES;
    self.panel.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
    self.panel.contentMinSize = NSMakeSize(900, 600);
    self.panel.releasedWhenClosed = NO;
    // The launcher's normal window stays visible when another app takes focus.
    self.panel.hidesOnDeactivate = NO;
    self.panel.delegate = self;
    self.panel.contentView = root;
    [self.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
    [self updatePrimaryLaunchAction];
    [self.panel center];
    NSScreen* screen = self.panel.screen;
    if (screen) {
        NSRect visible = screen.visibleFrame;
        NSRect frame = self.panel.frame;
        if (NSWidth(frame) > NSWidth(visible) || NSHeight(frame) > NSHeight(visible)) {
            frame.size.width = MIN(NSWidth(frame), NSWidth(visible));
            frame.size.height = MIN(NSHeight(frame), NSHeight(visible));
            [self.panel setFrame:frame display:NO];
            [self.panel center];
        }
    }
    // A saved frame replaces the default above.
    [self.panel setFrameAutosaveName:kLauncherFrameAutosaveName];
}

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)sender
{
    if ([self resolvePendingMods])
        xr_stop_launcher(false);
    return NSTerminateCancel;
}
- (BOOL)windowShouldClose:(NSWindow*)sender
{
    if ([self resolvePendingMods])
        xr_stop_launcher(false);
    return NO;
}

- (void)quit:(id)sender
{
    if ([self resolvePendingMods])
        xr_stop_launcher(false);
}

- (NSInteger)pageIndexForSidebarRow:(NSInteger)row
{
    if (row < 0 || row >= (NSInteger)self.categories.count || [self.categories[row][@"spacer"] boolValue])
        return -1;
    NSInteger page = 0;
    for (NSInteger i = 0; i < row; ++i)
        if (![self.categories[i][@"spacer"] boolValue]) ++page;
    return page;
}

- (NSInteger)sidebarRowForPageIndex:(NSInteger)page
{
    NSInteger current = 0;
    for (NSInteger row = 0; row < (NSInteger)self.categories.count; ++row)
    {
        if ([self.categories[row][@"spacer"] boolValue]) continue;
        if (current == page) return row;
        ++current;
    }
    return -1;
}

- (BOOL)tableView:(NSTableView*)tableView isGroupRow:(NSInteger)row
{
    return tableView == self.sidebar && [self.categories[row][@"spacer"] boolValue];
}

- (BOOL)tableView:(NSTableView*)tableView shouldSelectRow:(NSInteger)row
{
    if (tableView == self.sidebar)
    {
        if ([self.categories[row][@"spacer"] boolValue]) return NO;
        return !(self.debugDirty && ![self.categories[row][@"title"] isEqualToString:@"Debug"]);
    }
    if (tableView == self.modsTable)
        return ![[self modAtRow:row][@"separator"] boolValue];
    return YES;
}
- (NSIndexSet*)tableView:(NSTableView*)tableView selectionIndexesForProposedSelection:(NSIndexSet*)proposed
{
    NSMutableIndexSet* allowed = [proposed mutableCopy];
    [proposed enumerateIndexesUsingBlock:^(NSUInteger row, BOOL*) {
        if (![self tableView:tableView shouldSelectRow:row]) [allowed removeIndex:row];
    }];
    if (tableView == self.sidebar && proposed.count && !allowed.count) return tableView.selectedRowIndexes;
    return allowed;
}

- (NSInteger)numberOfRowsInTableView:(NSTableView*)tableView
{
    if (tableView == self.modsTable) return (NSInteger)self.visibleModIndexes.count;
    return (NSInteger)(tableView == self.sidebar ? self.categories.count : self.visibleSaves.count);
}

- (id)tableView:(NSTableView*)tableView objectValueForTableColumn:(NSTableColumn*)column row:(NSInteger)row
{
    if (tableView == self.sidebar)
        return [self.categories[row][@"spacer"] boolValue] ? @"" : self.categories[row][@"title"];
    if (tableView == self.modsTable)
    {
        NSDictionary* mod = [self modAtRow:row];
        if ([column.identifier isEqual:@"enabled"])
            return mod[@"enabled"];
        if ([column.identifier isEqualToString:@"priority"]) return mod[@"priority"];
        if ([column.identifier isEqual:@"conflicts"])
            return mod[@"conflict"] ?: @"—";
        if ([mod[@"separator"] boolValue]) return [self separatorTitle:mod];
        if ([column.identifier isEqual:@"patches"]) return mod[@"patches"] ?: @"—";
        if ([column.identifier isEqual:@"installationfile"])
        {
            if ([mod[@"symlink"] boolValue]) return @"Symlinked";
            NSString* raw = mod[@"metadata"][@"installationfile"];
            if (!raw.length) return @"—";
            NSString* filename = [raw stringByReplacingOccurrencesOfString:@"\\" withString:@"/"].lastPathComponent;
            return filename.length ? filename : @"—";
        }
        if (![column.identifier isEqual:@"name"]) return mod[@"metadata"][column.identifier] ?: @"—";
        if (![mod[@"enabled"] boolValue]) return [mod[@"name"] stringByAppendingString:@" (disabled)"];
        return [mod[@"available"] boolValue] ? mod[@"name"] : [mod[@"name"] stringByAppendingString:@" (missing)"];
    }
    NSDictionary* save = self.visibleSaves[row];
    if ([column.identifier isEqualToString:@"character"])
        return [save[@"metaPending"] boolValue] ? @"Loading…" :
            ([save[@"character"] length] ? save[@"character"] : @"Unknown character");
    if ([column.identifier isEqualToString:@"location"])
        return [save[@"metaPending"] boolValue] ? @"" : (save[@"location"] ?: @"");
    if (![column.identifier isEqualToString:@"date"])
        return save[column.identifier] ?: @"";
    return [NSDateFormatter localizedStringFromDate:save[@"date"]
                                          dateStyle:NSDateFormatterShortStyle
                                          timeStyle:NSDateFormatterShortStyle];
}

- (NSTableRowView*)tableView:(NSTableView*)tableView rowViewForRow:(NSInteger)row
{
    if (tableView == self.modsTable && ![[self modAtRow:row][@"separator"] boolValue])
    {
        XRModTintRow* view = [tableView makeViewWithIdentifier:@"modRow" owner:nil];
        if (!view) { view = [XRModTintRow new]; view.identifier = @"modRow"; }
        NSDictionary* mod = [self modAtRow:row];
        view.tint = self.modHighlights[mod[@"name"]];
        return view;
    }
    if (tableView != self.modsTable) return nil;
    XRModSeparatorRow* view = [tableView makeViewWithIdentifier:@"modSeparatorRow" owner:nil];
    if (!view) { view = [XRModSeparatorRow new]; view.identifier = @"modSeparatorRow"; }
    view.table = tableView;
    view.title = [self separatorTitle:[self modAtRow:row]];
    view.titleFont = [NSFont systemFontOfSize:self.modTextSize.selectedItem.tag weight:NSFontWeightSemibold];
    view.centered = self.separatorCentered;
    view.fullColor = self.fullColorSeparators;
    NSString* name = [self modAtRow:row][@"name"];
    view.separatorName = name;
    view.tint = [self displayedSeparatorColor:name];
    BOOL collapsed = [self.collapsedSeparators containsObject:name];
    view.accessibilityLabel = [(collapsed ? @"Expand " : @"Collapse ") stringByAppendingString:view.title];

    NSInteger modIndex = [self modIndexForRow:row];
    NSInteger count = 0;
    for (NSInteger i = modIndex + 1; i < (NSInteger)self.mods.count; ++i)
    {
        if ([self.mods[i][@"separator"] boolValue]) break;
        ++count;
    }
    view.modCount = count;
    return view;
}

- (CGFloat)tableView:(NSTableView*)tableView heightOfRow:(NSInteger)row
{
    if (tableView == self.sidebar && [self.categories[row][@"spacer"] boolValue]) return 10;
    if (tableView == self.modsTable && [[self modAtRow:row][@"separator"] boolValue])
        return MAX(28.0, self.modTextSize.selectedItem.tag + 14);
    return tableView.rowHeight;
}

- (NSView*)tableView:(NSTableView*)tableView viewForTableColumn:(NSTableColumn*)column row:(NSInteger)row
{
    if (tableView == self.savesTable && [column.identifier isEqual:@"name"])
    {
        NSDictionary* save = self.visibleSaves[row];
        NSTableCellView* cell = [NSTableCellView new];
        NSImageView* image = [NSImageView new];
        NSImage* thumb = SaveCatalog::save_thumbnail(save[@"thumbnail"]);
        if (thumb)
        {
            image.image = thumb;
            image.imageScaling = NSImageScaleProportionallyUpOrDown;
        }
        else
        {
            image.image = [NSImage imageWithSystemSymbolName:@"photo" accessibilityDescription:@"Screenshot unavailable"];
            image.imageScaling = NSImageScaleProportionallyDown;
            image.contentTintColor = NSColor.secondaryLabelColor;
        }
        image.translatesAutoresizingMaskIntoConstraints = NO;
        NSTextField* name = [NSTextField labelWithString:save[@"name"] ?: @""];
        name.font = [NSFont systemFontOfSize:13 weight:NSFontWeightMedium];
        name.lineBreakMode = NSLineBreakByTruncatingTail;
        name.toolTip = name.stringValue;
        NSString* issue = save[@"issue"];
        NSMutableArray<NSView*>* labelViews = [NSMutableArray arrayWithObject:name];
        NSTextField* issueField = nil;
        if (issue.length)
        {
            issueField = [NSTextField labelWithString:issue];
            issueField.font = [NSFont systemFontOfSize:11];
            issueField.textColor = NSColor.systemRedColor;
            issueField.lineBreakMode = NSLineBreakByTruncatingTail;
            issueField.toolTip = issue;
            [labelViews addObject:issueField];
        }
        NSStackView* labels = [NSStackView stackViewWithViews:labelViews];
        labels.orientation = NSUserInterfaceLayoutOrientationVertical;
        labels.alignment = NSLayoutAttributeLeading;
        labels.spacing = 3;
        labels.translatesAutoresizingMaskIntoConstraints = NO;
        [cell addSubview:image]; [cell addSubview:labels]; cell.textField = name; cell.imageView = image;
        NSMutableArray<NSLayoutConstraint*>* constraints = [@[
            [image.leadingAnchor constraintEqualToAnchor:cell.leadingAnchor constant:4],
            [image.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor],
            [image.widthAnchor constraintEqualToConstant:48], [image.heightAnchor constraintEqualToConstant:48],
            [labels.leadingAnchor constraintEqualToAnchor:image.trailingAnchor constant:10],
            [labels.trailingAnchor constraintEqualToAnchor:cell.trailingAnchor constant:-8],
            [labels.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor],
            [name.widthAnchor constraintEqualToAnchor:labels.widthAnchor],
        ] mutableCopy];
        if (issueField) [constraints addObject:[issueField.widthAnchor constraintEqualToAnchor:labels.widthAnchor]];
        [NSLayoutConstraint activateConstraints:constraints];
        return cell;
    }

    if (tableView == self.modsTable && [[self modAtRow:row][@"separator"] boolValue]) return nil;
    if (tableView == self.modsTable && [column.identifier isEqual:@"enabled"])
    {
        NSTableCellView* cell = [tableView makeViewWithIdentifier:@"modEnabled" owner:nil];
        NSButton* button = (NSButton*)cell.subviews.firstObject;
        if (!cell)
        {
            cell = [NSTableCellView new]; cell.identifier = @"modEnabled";
            button = [NSButton checkboxWithTitle:@"" target:self action:@selector(toggleMod:)];
            button.translatesAutoresizingMaskIntoConstraints = NO;
            [cell addSubview:button];
            [NSLayoutConstraint activateConstraints:@[
                [button.centerXAnchor constraintEqualToAnchor:cell.centerXAnchor],
                [button.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor],
            ]];
        }
        button.tag = [self modIndexForRow:row];
        button.state = [[self modAtRow:row][@"enabled"] boolValue] ? NSControlStateValueOn : NSControlStateValueOff;
        button.enabled = [self modsEditable] && ![[self modAtRow:row][@"separator"] boolValue];
        button.accessibilityLabel = [@"Enable " stringByAppendingString:[self modAtRow:row][@"name"]];
        return cell;
    }
    NSString* identifier = tableView == self.modsTable ? [@"mod." stringByAppendingString:column.identifier] : nil;
    NSTableCellView* cell = identifier ? [tableView makeViewWithIdentifier:identifier owner:nil] : nil;
    BOOL created = cell == nil;
    if (created)
    {
        cell = tableView == self.modsTable ? [XRModTextCellView new]
            : (tableView == self.sidebar ? [XRSidebarCellView new] : [NSTableCellView new]);
        cell.identifier = identifier;
        NSTextField* label = [NSTextField labelWithString:@""];
        label.translatesAutoresizingMaskIntoConstraints = tableView == self.modsTable;
        if (tableView == self.modsTable)
        {
            label.cell.usesSingleLineMode = YES;
            label.maximumNumberOfLines = 1;
        }
        cell.textField = label;
        [cell addSubview:label];
    }
    NSTextField* text = cell.textField;
    text.textColor = NSColor.labelColor;
    cell.accessibilityLabel = nil;
    if (tableView == self.modsTable) text.font = [NSFont systemFontOfSize:self.modTextSize.selectedItem.tag];
    if (tableView == self.sidebar)
    {
        if ([self.categories[row][@"spacer"] boolValue]) return nil;
        NSDictionary* category = self.categories[row];
        text.stringValue = category[@"title"];
        NSImageView* icon = [NSImageView new];
        icon.image = [NSImage imageWithSystemSymbolName:category[@"symbol"] accessibilityDescription:category[@"title"]];
        icon.translatesAutoresizingMaskIntoConstraints = NO;
        cell.imageView = icon;
        [cell addSubview:icon];
        [NSLayoutConstraint activateConstraints:@[
            [icon.leadingAnchor constraintEqualToAnchor:cell.leadingAnchor constant:8],
            [icon.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor],
            [icon.widthAnchor constraintEqualToConstant:18],
            [icon.heightAnchor constraintEqualToConstant:18],
            [text.leadingAnchor constraintEqualToAnchor:icon.trailingAnchor constant:10],
        ]];
        [(XRSidebarCellView*)cell updateSidebarColors];
    }
    else
    {
        text.stringValue = [self tableView:tableView objectValueForTableColumn:column row:row];
        if (tableView == self.modsTable && [@[@"priority", @"conflicts", @"patches"] containsObject:column.identifier])
            text.alignment = NSTextAlignmentCenter;
        if (created && tableView != self.modsTable)
            [text.leadingAnchor constraintEqualToAnchor:cell.leadingAnchor constant:8].active = YES;
        text.lineBreakMode = NSLineBreakByTruncatingTail;
        text.toolTip = text.stringValue;
        if (tableView == self.modsTable && [column.identifier isEqual:@"name"])
        {
            NSDictionary* mod = [self modAtRow:row];
            if ([mod[@"symlink"] boolValue])
            {
                NSString* target = mod[@"symlinkTarget"];
                text.toolTip = target.length
                    ? [NSString stringWithFormat:@"%@\nSymlink → %@", text.stringValue, target.stringByAbbreviatingWithTildeInPath]
                    : [NSString stringWithFormat:@"%@ (symlink)", text.stringValue];
                cell.accessibilityLabel = [NSString stringWithFormat:@"%@, symlink", text.stringValue];
            }
        }
        if (tableView == self.modsTable && [text.stringValue isEqual:@"—"])
            text.textColor = NSColor.secondaryLabelColor;
        if (tableView == self.modsTable && [column.identifier isEqual:@"conflicts"])
        {
            NSString *c = [self modAtRow:row][@"conflict"];
            // Glyph legend lives in the tooltip; conflicts count loose files only.
            NSDictionary* meaning = @{@"↑": @"↑ Wins: overrides other mods' loose files.",
                @"↓": @"↓ Loses: loose files overridden by other mods.",
                @"↕": @"↕ Both: wins some loose files, loses others.",
                @"⛔": @"⛔ Fully overwritten: every loose file is overridden.",
                @"!": @"! Incomplete scan.",
                @"—": @"— No loose-file conflicts."};
            NSString* details = [self modAtRow:row][@"details"];
            text.toolTip = ![[self modAtRow:row][@"enabled"] boolValue] ? details :
                (meaning[c] ? (details.length ? [NSString stringWithFormat:@"%@\n%@", meaning[c], details] : meaning[c]) : details);
            text.textColor = [c isEqual:@"↑"]   ? NSColor.systemGreenColor
                             : [c isEqual:@"↓"] ? NSColor.systemOrangeColor
                             : [c isEqual:@"↕"] ? NSColor.systemPurpleColor
                             : [c isEqual:@"⛔"] ? NSColor.systemRedColor
                             : [c isEqual:@"!"] ? NSColor.systemYellowColor
                                                : NSColor.secondaryLabelColor;
            if ([c isEqual:@"⛔"])
                cell.accessibilityLabel = [NSString stringWithFormat:@"%@: Fully overwritten", [self modAtRow:row][@"name"]];
            else if ([c isEqual:@"↑"])
                cell.accessibilityLabel = [NSString stringWithFormat:@"%@: Overrides other mods", [self modAtRow:row][@"name"]];
            else if ([c isEqual:@"↓"])
                cell.accessibilityLabel = [NSString stringWithFormat:@"%@: Overridden by other mods", [self modAtRow:row][@"name"]];
            else if ([c isEqual:@"↕"])
                cell.accessibilityLabel = [NSString stringWithFormat:@"%@: Mixed conflicts", [self modAtRow:row][@"name"]];
        }
        if ([column.identifier isEqualToString:@"date"] ||
            (tableView == self.savesTable && [column.identifier isEqualToString:@"character"] &&
                ([text.stringValue isEqualToString:@"Loading…"] || [text.stringValue isEqualToString:@"Unknown character"])) ||
            (tableView == self.modsTable && ![[self modAtRow:row][@"enabled"] boolValue]))
            text.textColor = NSColor.secondaryLabelColor;
        if (tableView == self.modsTable && [[self modAtRow:row][@"enabled"] boolValue] && ![[self modAtRow:row][@"available"] boolValue])
            text.textColor = NSColor.systemRedColor;
    }
    if (created && tableView != self.modsTable)
        [NSLayoutConstraint activateConstraints:@[
            [text.trailingAnchor constraintEqualToAnchor:cell.trailingAnchor constant:-8],
            [text.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor],
        ]];
    if (tableView == self.modsTable) cell.needsLayout = YES;
    return cell;
}

- (void)tableViewSelectionDidChange:(NSNotification*)notification
{
    if (notification.object == self.modsTable)
    {
        if (self.rebuildingModSelection) return;
        NSDictionary* selected = [self modAtRow:self.modsTable.selectedRow];
        NSString* anchor = self.modConflictOptionHeld && [selected[@"enabled"] boolValue] && [selected[@"peers"] count] ? selected[@"name"] : nil;
        if (anchor != self.modConflictAnchor && ![anchor isEqual:self.modConflictAnchor])
        {
            self.modConflictAnchor = anchor;
            [self filterMods:nil];
        }
        [self updateModDetails]; [self updateConflictHighlights]; return;
    }
    if (notification.object == self.sidebar)
    {
        NSInteger row = self.sidebar.selectedRow;
        NSString* title = row >= 0 ? self.categories[row][@"title"] : nil;
        BOOL modlist = [title isEqual:XRLauncherModsPage];
        if (!modlist) self.modConflictOptionHeld = NO;
        NSInteger page = [self pageIndexForSidebarRow:row];
        if (page >= 0)
            [self.pages selectTabViewItemAtIndex:page];
        [self.sidebar enumerateAvailableRowViewsUsingBlock:^(NSTableRowView* view, NSInteger) {
            id cell = view.numberOfColumns > 0 ? [view viewAtColumn:0] : nil;
            if ([cell respondsToSelector:@selector(updateSidebarColors)])
                [cell updateSidebarColors];
        }];
        if (modlist)
        {
            [self applyModDetailsWidth];
            [self scrollModlistToBottom];
        }
        return;
    }
    [self updatePrimaryLaunchAction];
}

- (CGFloat)splitView:(NSSplitView*)splitView constrainSplitPosition:(CGFloat)position ofSubviewAt:(NSInteger)index
{
    if (splitView == self.playSplit)
    {
        CGFloat total = NSWidth(splitView.bounds), thickness = splitView.dividerThickness;
        if (self.advancedPane.hidden || total <= 0) return position;
        // Like Mods → Details: dragging past the panel minimum collapses it; the list keeps 320 pt.
        CGFloat width = total - position - thickness;
        if (width < 280.0) return position;
        width = MIN(width, total - thickness - 320.0);
        self.advancedWidth.constant = width;
        return total - width - thickness;
    }
    return [self.pageControllers[2] splitView:splitView constrainSplitPosition:position ofSubviewAt:index];
}

- (BOOL)splitView:(NSSplitView*)splitView canCollapseSubview:(NSView*)subview
{
    if (splitView == self.playSplit)
        return subview == self.advancedPane;
    return [self.pageControllers[2] splitView:splitView canCollapseSubview:subview];
}

- (BOOL)splitView:(NSSplitView*)splitView shouldCollapseSubview:(NSView*)subview forDoubleClickOnDividerAtIndex:(NSInteger)index
{
    if (splitView == self.playSplit)
        return subview == self.advancedPane;
    return [self.pageControllers[2] splitView:splitView shouldCollapseSubview:subview forDoubleClickOnDividerAtIndex:index];
}

- (BOOL)runLauncher
{
    [self build];
    [self loadControls];
    BOOL returnToPlay = [SettingsStore::copy_preference(@"LauncherPlayAdvancedAfterRestart") boolValue];
    if (returnToPlay || [SettingsStore::copy_preference(@"LauncherDebugAfterRestart") boolValue])
    {
        SettingsStore::set_preference(@"LauncherDebugAfterRestart", nil);
        SettingsStore::set_preference(@"LauncherPlayAdvancedAfterRestart", nil);
        CFPreferencesAppSynchronize(kDomain);
        NSString* targetPage = !returnToPlay && self.showDebugPage ? @"Debug" : @"Play";
        NSUInteger row = [self.categories indexOfObjectPassingTest:^BOOL(NSDictionary* category, NSUInteger, BOOL*) {
            return [category[@"title"] isEqualToString:targetPage];
        }];
        if (row != NSNotFound) {
            [self.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
            NSInteger page = [self pageIndexForSidebarRow:row];
            if (page >= 0) [self.pages selectTabViewItemAtIndex:page];
        }
        if ([targetPage isEqualToString:@"Play"])
            [self setAdvancedVisible:YES];
    }
    id cacheResult = SettingsStore::copy_preference(@"ShaderCacheClearResult");
    if ([cacheResult isKindOfClass:NSString.class] && [cacheResult length])
    {
        SettingsStore::set_preference(@"ShaderCacheClearResult", nil); CFPreferencesAppSynchronize(kDomain);
        NSUInteger row = [self.categories indexOfObjectPassingTest:^BOOL(NSDictionary* category, NSUInteger, BOOL*) {
            return [category[@"title"] isEqualToString:@"Play"];
        }];
        if (row != NSNotFound) {
            [self.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
            NSInteger page = [self pageIndexForSidebarRow:row];
            if (page >= 0) [self.pages selectTabViewItemAtIndex:page];
        }
        [self setAdvancedVisible:YES];
        show_message(@"Caches", cacheResult);
    }
    self.panel.floatingPanel = NO;
    [NSApp activateIgnoringOtherApps:YES];
    id<NSApplicationDelegate> previousDelegate = NSApp.delegate;
    NSApp.delegate = self;
    NSWindow* launcherWindow = self.panel;
    id clipboardMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown handler:^NSEvent*(NSEvent* event) {
        return handle_launcher_clipboard_shortcut(event, launcherWindow) ? nil : event;
    }];
    const bool play = xr_run_launcher_window(self.panel);
    if (clipboardMonitor) [NSEvent removeMonitor:clipboardMonitor];
    NSApp.delegate = previousDelegate;
    if (play)
    {
        std::error_code ec;
        std::filesystem::path appdata = InstallationService::runner_appdata_path(@"").fileSystemRepresentation;
        xr_config::seed_native_config(appdata, ec);

        if (self.modSession && self.modSession->watcher)
            dispatch_source_cancel(self.modSession->watcher);
        [self.panel saveFrameUsingName:kLauncherFrameAutosaveName];
        // The setter requires a name. An empty one turns autosaving off before the splash resizes this panel.
        [self.panel setFrameAutosaveName:@""];
        xr_show_startup_progress(self.panel);
        // Startup owns the panel now; discard the launcher's controller/UI graph.
        self.panel.delegate = nil;
        self.panel = nil;
    }
    else
        [self.panel orderOut:nil];
    return play;
}

- (BOOL)persist
{
    return [self persistRequiringMods:YES];
}

// Switching the base game may need to repair or replace a failing MO2 profile, so it
// saves the remaining settings without requiring a valid mod list.
- (BOOL)persistRequiringMods:(BOOL)requireMods
{
    if ([self.controls[@"DARWIN_FLAGS"] currentEditor] && ![self.panel makeFirstResponder:nil])
        return NO;
    [self refreshEffectiveSettings];
    if (![self resolvePendingMods])
        return NO;
    [self reloadModsWithProfile:[self valueOfControl:self.controls[@"DARWIN_MO2_PROFILE"]]];
    if (requireMods)
    {
        NSString* fsgame = [InstallationService::working_directory() stringByAppendingPathComponent:@"fsgame.ltx"];
        NSString* mo2 = [self valueOfControl:self.controls[@"DARWIN_MO2_INSTANCE"]];
        NSString* profile = [self valueOfControl:self.controls[@"DARWIN_MO2_PROFILE"]];
        NSDictionary* failures = InstallationService::preflight(fsgame, mo2, profile);
        if (failures[@"db"] && !failures[@"base"] && !failures[@"appdata"])
        {
            if (!EngineDataService::prepare(fsgame)) return NO;
            failures = InstallationService::preflight(fsgame, mo2, profile);
        }
        if (failures.count)
        {
            show_message(@"Installation needs repair", InstallationService::preflight_message(failures));
            return NO;
        }
        std::error_code ec;
        std::filesystem::path appdata = InstallationService::runner_appdata_path(@"").fileSystemRepresentation;
        xr_config::seed_native_config(appdata, ec);
    }
    if (requireMods && self.modsError.length) { show_message(@"Mods", self.modsError); return NO; }
    NSMutableDictionary<NSString*, NSString*>* values = [self.draftSettings mutableCopy];
    NSString* error = SettingsStore::store_settings(values, self.advanced.string);
    if (error.length)
    {
        show_message(@"Settings", error);
        return NO;
    }
    return YES;
}
@end
