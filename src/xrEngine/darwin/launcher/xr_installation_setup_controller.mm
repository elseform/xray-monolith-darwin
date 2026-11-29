#include "xr_bundle_launch.h"
#include "xr_launcher_services.h"
#include "xr_engine_data.h"
#include "mo2_profile_document.h"
#include "../../../xrCore/darwin/mo2_import.h"
#include <algorithm>
#include <sys/stat.h>

namespace
{
const CFStringRef preference_key = CFSTR("FsgamePath");
constexpr CGFloat setupWindowWidth = 700;
constexpr CGFloat setupContentPadding = 24;
constexpr CGFloat setupCardInnerHPad = 14;
constexpr CGFloat setupIconSize = 20;
constexpr CGFloat setupButtonWidth = 112;
constexpr CGFloat setupClearSize = 20;
constexpr CGFloat setupMiddleMaxWidth = setupWindowWidth - 2 * setupContentPadding - 2 * setupCardInnerHPad -
    setupIconSize - 2 * setupButtonWidth - setupClearSize - 44;
enum FolderState { FolderUnset, FolderInvalid, FolderVerified, FolderUnchecked };

static BOOL url_is_directory(NSURL* url)
{
    if (!url || !url.isFileURL) return NO;
    NSNumber* isDir = nil;
    return [url getResourceValue:&isDir forKey:NSURLIsDirectoryKey error:nil] && isDir.boolValue;
}

static BOOL setup_same_directory(NSString* a, NSString* b)
{
    if (!a.length || !b.length) return NO;
    struct stat left{}, right{};
    return stat(a.fileSystemRepresentation, &left) == 0 && stat(b.fileSystemRepresentation, &right) == 0 &&
        left.st_dev == right.st_dev && left.st_ino == right.st_ino;
}
}

@interface XRSetupCardBox : NSBox
@property(assign) NSInteger tone; // 0 = neutral card, 1 = accent callout, 2 = warning/recovery, 3 = error
- (void)applyToneColors;
@end

@implementation XRSetupCardBox
- (void)applyToneColors
{
    BOOL dark = [self.effectiveAppearance bestMatchFromAppearancesWithNames:@[NSAppearanceNameAqua, NSAppearanceNameDarkAqua]] == NSAppearanceNameDarkAqua;
    switch (self.tone)
    {
        case 1: // Accent info callout
            self.fillColor = [NSColor.controlAccentColor colorWithAlphaComponent:dark ? 0.14 : 0.08];
            self.borderColor = [NSColor.controlAccentColor colorWithAlphaComponent:dark ? 0.32 : 0.24];
            break;
        case 2: // Recovery / warning callout
            self.fillColor = [NSColor.systemOrangeColor colorWithAlphaComponent:dark ? 0.15 : 0.09];
            self.borderColor = [NSColor.systemOrangeColor colorWithAlphaComponent:dark ? 0.36 : 0.28];
            break;
        case 3: // Error callout
            self.fillColor = [NSColor.systemRedColor colorWithAlphaComponent:dark ? 0.15 : 0.08];
            self.borderColor = [NSColor.systemRedColor colorWithAlphaComponent:dark ? 0.36 : 0.28];
            break;
        default: // Grouped card
            self.fillColor = dark ? [NSColor colorWithWhite:1.0 alpha:0.045] : [NSColor colorWithWhite:0.0 alpha:0.025];
            self.borderColor = dark ? [NSColor colorWithWhite:1.0 alpha:0.10] : [NSColor colorWithWhite:0.0 alpha:0.09];
            break;
    }
}
- (void)viewDidChangeEffectiveAppearance
{
    [super viewDidChangeEffectiveAppearance];
    [self applyToneColors];
}
@end

@interface XRSetupDropRow : NSView
@property(copy) BOOL (^canAcceptDrop)(void);
@property(copy) void (^onFolderDropped)(NSString* path);
@property(nonatomic, assign) BOOL dropHighlighted;
@end

@implementation XRSetupDropRow
- (instancetype)initWithFrame:(NSRect)frame
{
    if ((self = [super initWithFrame:frame]))
    {
        self.wantsLayer = YES;
        self.layer.cornerRadius = 8;
        [self registerForDraggedTypes:@[NSPasteboardTypeFileURL]];
    }
    return self;
}
- (void)setDropHighlighted:(BOOL)highlighted
{
    if (_dropHighlighted == highlighted) return;
    _dropHighlighted = highlighted;
    if (highlighted)
    {
        self.layer.backgroundColor = [NSColor.controlAccentColor colorWithAlphaComponent:0.12].CGColor;
        self.layer.borderColor = [NSColor.controlAccentColor colorWithAlphaComponent:0.55].CGColor;
        self.layer.borderWidth = 1.5;
    }
    else
    {
        self.layer.backgroundColor = nil;
        self.layer.borderColor = nil;
        self.layer.borderWidth = 0;
    }
}
- (NSURL*)droppedDirectoryURL:(id<NSDraggingInfo>)info
{
    if (self.canAcceptDrop && !self.canAcceptDrop()) return nil;
    NSArray<NSURL*>* urls = [info.draggingPasteboard readObjectsForClasses:@[NSURL.class]
        options:@{NSPasteboardURLReadingFileURLsOnlyKey: @YES}];
    if (urls.count != 1) return nil;
    NSURL* url = urls.firstObject;
    return url_is_directory(url) ? url : nil;
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)info
{
    BOOL ok = [self droppedDirectoryURL:info] != nil;
    self.dropHighlighted = ok;
    return ok ? NSDragOperationCopy : NSDragOperationNone;
}
- (void)draggingExited:(id<NSDraggingInfo>)info
{
    self.dropHighlighted = NO;
}
- (void)draggingEnded:(id<NSDraggingInfo>)info
{
    self.dropHighlighted = NO;
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)info
{
    self.dropHighlighted = NO;
    NSURL* url = [self droppedDirectoryURL:info];
    if (!url || !self.onFolderDropped) return NO;
    self.onFolderDropped(url.path);
    return YES;
}
@end

// Kept separate from the launcher: installation/CWD must be established before launcher settings load.
@interface XRInstallationSetupController : NSObject <NSWindowDelegate>
@property(strong) NSWindow* window;
@property(strong) XRSetupDropRow* gameRow;
@property(strong) XRSetupDropRow* mo2Row;
@property(strong) NSImageView* gameStatusIcon;
@property(strong) NSTextField* gamePath;
@property(strong) NSTextField* gameStatus;
@property(strong) NSButton* gameButton;
@property(strong) NSImageView* mo2StatusIcon;
@property(strong) NSTextField* mo2Path;
@property(strong) NSTextField* mo2Status;
@property(strong) NSButton* mo2Button;
@property(strong) NSButton* mo2CreateButton;
@property(strong) NSButton* mo2ClearButton;
@property(strong) XRSetupCardBox* engineDBCallout;
@property(strong) NSImageView* calloutIcon;
@property(strong) NSTextField* calloutTitle;
@property(strong) NSTextField* calloutDetail;
@property(strong) NSProgressIndicator* installProgress;
@property(strong) NSTextField* progressStatusLabel;
@property(strong) NSTextField* installErrorLabel;
@property(strong) NSButton* showBackupButton;
@property(copy) NSString* errorBackupPath;
@property(strong) NSStackView* checkingCluster;
@property(strong) NSProgressIndicator* checkingSpinner;
@property(strong) NSButton* cancelButton;
@property(strong) NSButton* continueButton;
@property(strong) NSStackView* content;
@property BOOL needsPreparation;
@property BOOL needsRecovery;
@property BOOL firstInstall;
@property BOOL validating;
@property BOOL busy;
@property NSUInteger validationGeneration;
@property(copy) NSString* gameFolder;
@property(copy) NSString* mo2Folder;
@property(copy) NSString* preferenceDomain;
@property(copy) NSString* manifestPath; // Optional explicit manifest for disposable fixtures.
- (void)build;
- (void)validate;
- (BOOL)createMO2AtPath:(NSString*)path;
@end

@implementation XRInstallationSetupController
- (NSTextField*)wrappingLabel:(NSString*)text size:(CGFloat)size
{
    NSTextField* label = [NSTextField wrappingLabelWithString:text];
    label.font = [NSFont systemFontOfSize:size];
    return label;
}

- (NSImageView*)statusIconView
{
    NSImageView* icon = [NSImageView new];
    icon.imageScaling = NSImageScaleProportionallyDown;
    icon.translatesAutoresizingMaskIntoConstraints = NO;
    [icon.widthAnchor constraintEqualToConstant:setupIconSize].active = YES;
    [icon.heightAnchor constraintEqualToConstant:setupIconSize].active = YES;
    [icon setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    [icon setContentCompressionResistancePriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    return icon;
}

- (NSTextField*)pathLabel:(NSString*)name
{
    NSTextField* path = [self wrappingLabel:@"" size:12];
    path.accessibilityLabel = name;
    path.selectable = YES;
    path.lineBreakMode = NSLineBreakByCharWrapping;
    path.maximumNumberOfLines = 0;
    path.preferredMaxLayoutWidth = setupMiddleMaxWidth;
    return path;
}

- (NSTextField*)errorLabel
{
    NSTextField* label = [self wrappingLabel:@"" size:11.5];
    label.textColor = NSColor.systemRedColor;
    label.preferredMaxLayoutWidth = setupMiddleMaxWidth;
    label.hidden = YES;
    return label;
}

- (NSButton*)folderButton:(SEL)action identifier:(NSString*)identifier
{
    NSButton* button = [NSButton buttonWithTitle:@"Choose…" target:self action:action];
    button.accessibilityIdentifier = identifier;
    button.translatesAutoresizingMaskIntoConstraints = NO;
    [button.widthAnchor constraintEqualToConstant:setupButtonWidth].active = YES;
    [button setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    [button setContentCompressionResistancePriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    return button;
}

- (XRSetupDropRow*)buildFolderRowWithTitle:(NSString*)title
                                  optional:(BOOL)optional
                                      icon:(NSImageView*)icon
                                      path:(NSTextField*)path
                                     error:(NSTextField*)error
                               clearButton:(NSButton*)clearButton
                              createButton:(NSButton*)createButton
                                    button:(NSButton*)button
                                   forGame:(BOOL)isGame
{
    XRSetupDropRow* row = [XRSetupDropRow new];
    row.translatesAutoresizingMaskIntoConstraints = NO;
    __weak XRInstallationSetupController* weakSelf = self;
    row.canAcceptDrop = ^BOOL {
        XRInstallationSetupController* strong = weakSelf;
        return strong && !strong.busy;
    };
    row.onFolderDropped = ^(NSString* folder) {
        XRInstallationSetupController* strong = weakSelf;
        if (!strong || strong.busy) return;
        if (isGame) strong.gameFolder = folder;
        else strong.mo2Folder = folder;
        [strong validate];
    };

    NSTextField* titleLabel = [NSTextField labelWithString:title];
    titleLabel.font = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
    NSView* titleLine = titleLabel;
    if (optional)
    {
        NSTextField* badge = [NSTextField labelWithString:@"Optional"];
        badge.font = [NSFont systemFontOfSize:11];
        badge.textColor = NSColor.secondaryLabelColor;
        NSStackView* heading = [NSStackView stackViewWithViews:@[titleLabel, badge]];
        heading.orientation = NSUserInterfaceLayoutOrientationHorizontal;
        heading.alignment = NSLayoutAttributeFirstBaseline;
        heading.spacing = 6;
        titleLine = heading;
    }

    NSStackView* middle = [NSStackView stackViewWithViews:@[titleLine, path, error]];
    middle.orientation = NSUserInterfaceLayoutOrientationVertical;
    middle.alignment = NSLayoutAttributeLeading;
    middle.spacing = 3;
    middle.detachesHiddenViews = YES;
    middle.translatesAutoresizingMaskIntoConstraints = NO;
    [middle setHuggingPriority:NSLayoutPriorityDefaultLow - 1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    [path.widthAnchor constraintEqualToAnchor:middle.widthAnchor].active = YES;
    [error.widthAnchor constraintEqualToAnchor:middle.widthAnchor].active = YES;

    NSMutableArray<NSView*>* trailingViews = [NSMutableArray new];
    if (clearButton) [trailingViews addObject:clearButton];
    [trailingViews addObject:button];
    if (createButton) [trailingViews addObject:createButton];
    NSStackView* trailing = [NSStackView stackViewWithViews:trailingViews];
    trailing.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    trailing.alignment = NSLayoutAttributeCenterY;
    trailing.spacing = 6;
    trailing.detachesHiddenViews = YES;
    trailing.translatesAutoresizingMaskIntoConstraints = NO;
    [trailing setHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    [trailing setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    [trailing setContentCompressionResistancePriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];

    [row addSubview:icon];
    [row addSubview:middle];
    [row addSubview:trailing];
    [NSLayoutConstraint activateConstraints:@[
        [icon.leadingAnchor constraintEqualToAnchor:row.leadingAnchor constant:setupCardInnerHPad],
        [icon.topAnchor constraintEqualToAnchor:row.topAnchor constant:14],
        [middle.leadingAnchor constraintEqualToAnchor:icon.trailingAnchor constant:12],
        [middle.topAnchor constraintEqualToAnchor:row.topAnchor constant:12],
        [middle.bottomAnchor constraintEqualToAnchor:row.bottomAnchor constant:-12],
        [middle.trailingAnchor constraintEqualToAnchor:trailing.leadingAnchor constant:-12],
        [trailing.trailingAnchor constraintEqualToAnchor:row.trailingAnchor constant:-setupCardInnerHPad],
        [trailing.topAnchor constraintEqualToAnchor:row.topAnchor constant:12],
    ]];
    return row;
}

- (NSView*)buildHeader
{
    NSImage* appIcon = NSApp.applicationIconImage
        ?: [NSImage imageNamed:NSImageNameApplicationIcon]
        ?: [NSImage imageWithSystemSymbolName:@"app.fill" accessibilityDescription:@"Anomaly"];
    NSImageView* iconView = [NSImageView imageViewWithImage:appIcon];
    iconView.imageScaling = NSImageScaleProportionallyUpOrDown;
    iconView.translatesAutoresizingMaskIntoConstraints = NO;
    [iconView.widthAnchor constraintEqualToConstant:48].active = YES;
    [iconView.heightAnchor constraintEqualToConstant:48].active = YES;

    NSTextField* title = [NSTextField labelWithString:@"Set up Anomaly"];
    title.font = [NSFont systemFontOfSize:18 weight:NSFontWeightBold];
    NSTextField* subtitle = [self wrappingLabel:@"Choose your Anomaly folder to get started. Mod Organizer 2 is optional." size:12];
    subtitle.textColor = NSColor.secondaryLabelColor;
    subtitle.preferredMaxLayoutWidth = setupWindowWidth - 2 * setupContentPadding - 48 - 14;

    NSStackView* text = [NSStackView stackViewWithViews:@[title, subtitle]];
    text.orientation = NSUserInterfaceLayoutOrientationVertical;
    text.alignment = NSLayoutAttributeLeading;
    text.spacing = 3;
    text.translatesAutoresizingMaskIntoConstraints = NO;
    [subtitle.widthAnchor constraintEqualToAnchor:text.widthAnchor].active = YES;

    NSView* header = [NSView new];
    header.translatesAutoresizingMaskIntoConstraints = NO;
    [header addSubview:iconView];
    [header addSubview:text];
    [NSLayoutConstraint activateConstraints:@[
        [iconView.leadingAnchor constraintEqualToAnchor:header.leadingAnchor],
        [iconView.topAnchor constraintEqualToAnchor:header.topAnchor],
        [iconView.bottomAnchor constraintEqualToAnchor:header.bottomAnchor],
        [text.leadingAnchor constraintEqualToAnchor:iconView.trailingAnchor constant:14],
        [text.trailingAnchor constraintEqualToAnchor:header.trailingAnchor],
        [text.centerYAnchor constraintEqualToAnchor:iconView.centerYAnchor],
    ]];
    return header;
}

- (XRSetupCardBox*)buildCalloutCard
{
    XRSetupCardBox* box = [XRSetupCardBox new];
    box.boxType = NSBoxCustom;
    box.titlePosition = NSNoTitle;
    box.cornerRadius = 8;
    box.borderWidth = 1;
    box.contentViewMargins = NSZeroSize;
    box.tone = 1;
    [box applyToneColors];
    box.hidden = YES;
    box.accessibilityIdentifier = @"engineDBCallout";

    self.calloutIcon = [self statusIconView];
    self.calloutTitle = [NSTextField labelWithString:@""];
    self.calloutTitle.font = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
    NSStackView* titleRow = [NSStackView stackViewWithViews:@[self.calloutIcon, self.calloutTitle]];
    titleRow.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    titleRow.alignment = NSLayoutAttributeCenterY;
    titleRow.spacing = 8;

    self.calloutDetail = [self wrappingLabel:@"" size:12];
    self.calloutDetail.textColor = NSColor.secondaryLabelColor;
    self.calloutDetail.preferredMaxLayoutWidth = setupWindowWidth - 2 * setupContentPadding - 28;

    self.installProgress = [NSProgressIndicator new];
    self.installProgress.style = NSProgressIndicatorStyleBar;
    self.installProgress.controlSize = NSControlSizeSmall;
    self.installProgress.indeterminate = YES;
    self.installProgress.hidden = YES;

    self.progressStatusLabel = [self wrappingLabel:@"" size:11.5];
    self.progressStatusLabel.textColor = NSColor.secondaryLabelColor;
    self.progressStatusLabel.preferredMaxLayoutWidth = setupWindowWidth - 2 * setupContentPadding - 28;
    self.progressStatusLabel.hidden = YES;

    self.installErrorLabel = [self wrappingLabel:@"" size:12];
    self.installErrorLabel.textColor = NSColor.systemRedColor;
    self.installErrorLabel.preferredMaxLayoutWidth = setupWindowWidth - 2 * setupContentPadding - 28;
    self.installErrorLabel.hidden = YES;

    self.showBackupButton = [NSButton buttonWithTitle:@"Show Backup in Finder" target:self action:@selector(showErrorBackup:)];
    self.showBackupButton.controlSize = NSControlSizeSmall;
    self.showBackupButton.hidden = YES;

    NSStackView* stack = [NSStackView stackViewWithViews:@[
        titleRow, self.calloutDetail, self.installProgress, self.progressStatusLabel,
        self.installErrorLabel, self.showBackupButton
    ]];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeLeading;
    stack.spacing = 6;
    stack.detachesHiddenViews = YES;
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    [box.contentView addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[
        [stack.leadingAnchor constraintEqualToAnchor:box.contentView.leadingAnchor constant:14],
        [stack.trailingAnchor constraintEqualToAnchor:box.contentView.trailingAnchor constant:-14],
        [stack.topAnchor constraintEqualToAnchor:box.contentView.topAnchor constant:12],
        [stack.bottomAnchor constraintEqualToAnchor:box.contentView.bottomAnchor constant:-12],
        [self.calloutDetail.widthAnchor constraintEqualToAnchor:stack.widthAnchor],
        [self.installProgress.widthAnchor constraintEqualToAnchor:stack.widthAnchor],
        [self.progressStatusLabel.widthAnchor constraintEqualToAnchor:stack.widthAnchor],
        [self.installErrorLabel.widthAnchor constraintEqualToAnchor:stack.widthAnchor],
    ]];
    return box;
}

- (void)build
{
    self.gameFolder = self.gameFolder ?: @"";
    self.mo2Folder = self.mo2Folder ?: @"";
    self.window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, setupWindowWidth, 0)
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
        backing:NSBackingStoreBuffered defer:NO];
    self.window.title = @"Set up Anomaly";
    self.window.releasedWhenClosed = NO;
    self.window.delegate = self;

    self.gameStatusIcon = [self statusIconView];
    self.gamePath = [self pathLabel:@"Anomaly folder"];
    self.gameStatus = [self errorLabel];
    self.gameButton = [self folderButton:@selector(gameAction:) identifier:@"baseGameFolder"];

    self.mo2StatusIcon = [self statusIconView];
    self.mo2Path = [self pathLabel:@"Mod library"];
    self.mo2Status = [self errorLabel];
    self.mo2Button = [self folderButton:@selector(mo2Action:) identifier:@"modOrganizerFolder"];
    self.mo2Button.title = @"Select…";
    self.mo2Button.accessibilityLabel = @"Select existing mod library";
    self.mo2CreateButton = [self folderButton:@selector(createMO2Action:) identifier:@"createModOrganizerFolder"];
    self.mo2CreateButton.title = @"Create New…";
    self.mo2CreateButton.accessibilityLabel = @"Create new modpack";

    NSImage* clearIcon = [NSImage imageWithSystemSymbolName:@"xmark.circle.fill"
        accessibilityDescription:@"Clear mod library"];
    clearIcon = [clearIcon imageWithSymbolConfiguration:
        [NSImageSymbolConfiguration configurationWithPointSize:14 weight:NSFontWeightRegular]];
    self.mo2ClearButton = clearIcon
        ? [NSButton buttonWithImage:clearIcon target:self action:@selector(clearMO2:)]
        : [NSButton buttonWithTitle:@"Clear" target:self action:@selector(clearMO2:)];
    self.mo2ClearButton.bordered = NO;
    self.mo2ClearButton.contentTintColor = NSColor.secondaryLabelColor;
    self.mo2ClearButton.accessibilityIdentifier = @"clearModOrganizerFolder";
    self.mo2ClearButton.accessibilityLabel = @"Clear mod library";
    self.mo2ClearButton.toolTip = @"Clear mod library";
    self.mo2ClearButton.hidden = YES;
    self.mo2ClearButton.translatesAutoresizingMaskIntoConstraints = NO;
    [self.mo2ClearButton.widthAnchor constraintEqualToConstant:setupClearSize].active = YES;
    [self.mo2ClearButton.heightAnchor constraintEqualToConstant:setupClearSize].active = YES;

    self.gameRow = [self buildFolderRowWithTitle:@"Anomaly" optional:NO
        icon:self.gameStatusIcon path:self.gamePath error:self.gameStatus
        clearButton:nil createButton:nil button:self.gameButton forGame:YES];
    self.mo2Row = [self buildFolderRowWithTitle:@"Mod library" optional:YES
        icon:self.mo2StatusIcon path:self.mo2Path error:self.mo2Status
        clearButton:self.mo2ClearButton createButton:self.mo2CreateButton button:self.mo2Button forGame:NO];

    NSBox* rowSeparator = [NSBox new];
    rowSeparator.boxType = NSBoxSeparator;
    rowSeparator.alphaValue = 0.65;
    rowSeparator.translatesAutoresizingMaskIntoConstraints = NO;
    NSView* separatorHost = [NSView new];
    separatorHost.translatesAutoresizingMaskIntoConstraints = NO;
    [separatorHost addSubview:rowSeparator];
    [NSLayoutConstraint activateConstraints:@[
        [rowSeparator.leadingAnchor constraintEqualToAnchor:separatorHost.leadingAnchor constant:setupCardInnerHPad],
        [rowSeparator.trailingAnchor constraintEqualToAnchor:separatorHost.trailingAnchor constant:-setupCardInnerHPad],
        [rowSeparator.topAnchor constraintEqualToAnchor:separatorHost.topAnchor],
        [rowSeparator.bottomAnchor constraintEqualToAnchor:separatorHost.bottomAnchor],
    ]];

    NSStackView* rows = [NSStackView stackViewWithViews:@[self.gameRow, separatorHost, self.mo2Row]];
    rows.orientation = NSUserInterfaceLayoutOrientationVertical;
    rows.alignment = NSLayoutAttributeLeading;
    rows.spacing = 0;
    rows.translatesAutoresizingMaskIntoConstraints = NO;
    [self.gameRow.widthAnchor constraintEqualToAnchor:rows.widthAnchor].active = YES;
    [separatorHost.widthAnchor constraintEqualToAnchor:rows.widthAnchor].active = YES;
    [self.mo2Row.widthAnchor constraintEqualToAnchor:rows.widthAnchor].active = YES;

    XRSetupCardBox* foldersCard = [XRSetupCardBox new];
    foldersCard.boxType = NSBoxCustom;
    foldersCard.titlePosition = NSNoTitle;
    foldersCard.cornerRadius = 10;
    foldersCard.borderWidth = 1;
    foldersCard.contentViewMargins = NSZeroSize;
    foldersCard.tone = 0;
    [foldersCard applyToneColors];
    [foldersCard.contentView addSubview:rows];
    [NSLayoutConstraint activateConstraints:@[
        [rows.leadingAnchor constraintEqualToAnchor:foldersCard.contentView.leadingAnchor],
        [rows.trailingAnchor constraintEqualToAnchor:foldersCard.contentView.trailingAnchor],
        [rows.topAnchor constraintEqualToAnchor:foldersCard.contentView.topAnchor],
        [rows.bottomAnchor constraintEqualToAnchor:foldersCard.contentView.bottomAnchor],
    ]];

    self.engineDBCallout = [self buildCalloutCard];

    self.checkingSpinner = [NSProgressIndicator new];
    self.checkingSpinner.style = NSProgressIndicatorStyleSpinning;
    self.checkingSpinner.controlSize = NSControlSizeSmall;
    NSTextField* checkingLabel = [NSTextField labelWithString:@"Checking installation…"];
    checkingLabel.font = [NSFont systemFontOfSize:12];
    checkingLabel.textColor = NSColor.secondaryLabelColor;
    self.checkingCluster = [NSStackView stackViewWithViews:@[self.checkingSpinner, checkingLabel]];
    self.checkingCluster.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    self.checkingCluster.alignment = NSLayoutAttributeCenterY;
    self.checkingCluster.spacing = 6;
    self.checkingCluster.hidden = YES;

    self.cancelButton = [NSButton buttonWithTitle:@"Cancel" target:self action:@selector(cancel:)];
    self.cancelButton.accessibilityIdentifier = @"cancelSetup";
    self.cancelButton.keyEquivalent = @"\e";
    self.continueButton = [NSButton buttonWithTitle:@"Continue" target:self action:@selector(proceed:)];
    self.continueButton.accessibilityIdentifier = @"continueSetup";
    self.continueButton.keyEquivalent = @"\r";
    NSStackView* buttons = [NSStackView stackViewWithViews:@[self.cancelButton, self.continueButton]];
    buttons.spacing = 8;
    buttons.translatesAutoresizingMaskIntoConstraints = NO;

    NSView* footer = [NSView new];
    self.checkingCluster.translatesAutoresizingMaskIntoConstraints = NO;
    [footer addSubview:self.checkingCluster];
    [footer addSubview:buttons];
    [NSLayoutConstraint activateConstraints:@[
        [self.checkingCluster.leadingAnchor constraintEqualToAnchor:footer.leadingAnchor],
        [self.checkingCluster.centerYAnchor constraintEqualToAnchor:footer.centerYAnchor],
        [buttons.topAnchor constraintEqualToAnchor:footer.topAnchor],
        [buttons.bottomAnchor constraintEqualToAnchor:footer.bottomAnchor],
        [buttons.trailingAnchor constraintEqualToAnchor:footer.trailingAnchor],
        [buttons.leadingAnchor constraintGreaterThanOrEqualToAnchor:self.checkingCluster.trailingAnchor constant:12],
    ]];

    NSView* header = [self buildHeader];
    self.content = [NSStackView stackViewWithViews:@[header, foldersCard, self.engineDBCallout, footer]];
    self.content.orientation = NSUserInterfaceLayoutOrientationVertical;
    self.content.alignment = NSLayoutAttributeLeading;
    self.content.spacing = 16;
    self.content.detachesHiddenViews = YES;
    self.content.translatesAutoresizingMaskIntoConstraints = NO;
    NSView* host = self.window.contentView;
    [host addSubview:self.content];
    [NSLayoutConstraint activateConstraints:@[
        [self.content.leadingAnchor constraintEqualToAnchor:host.leadingAnchor constant:setupContentPadding],
        [self.content.trailingAnchor constraintEqualToAnchor:host.trailingAnchor constant:-setupContentPadding],
        [self.content.topAnchor constraintEqualToAnchor:host.topAnchor constant:setupContentPadding],
        [header.widthAnchor constraintEqualToAnchor:self.content.widthAnchor],
        [foldersCard.widthAnchor constraintEqualToAnchor:self.content.widthAnchor],
        [self.engineDBCallout.widthAnchor constraintEqualToAnchor:self.content.widthAnchor],
        [footer.widthAnchor constraintEqualToAnchor:self.content.widthAnchor],
    ]];
    [self validate];
    [self.window center];
}

- (void)resizeWindowToFit
{
    [self.window.contentView layoutSubtreeIfNeeded];
    CGFloat height = ceil(NSHeight(self.content.frame)) + setupContentPadding * 2;
    [self.window setContentSize:NSMakeSize(setupWindowWidth, MAX(220, height))];
}

- (void)showRow:(NSImageView*)icon path:(NSTextField*)path button:(NSButton*)button
    clearButton:(NSButton*)clearButton error:(NSTextField*)errorLabel
         folder:(NSString*)folder placeholder:(NSString*)placeholder
          state:(FolderState)state reason:(NSString*)reason
{
    static NSString* const symbols[] = {@"circle.dashed", @"exclamationmark.triangle.fill", @"checkmark.circle.fill", @"circle.dashed"};
    static NSString* const names[] = {@"Not set", @"Invalid", @"Verified", @"Not verified"};
    NSImage* img = [NSImage imageWithSystemSymbolName:symbols[state] accessibilityDescription:names[state]];
    img = [img imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:16 weight:NSFontWeightMedium]];
    icon.image = img;
    icon.contentTintColor = state == FolderVerified ? NSColor.systemGreenColor :
        state == FolderInvalid ? NSColor.systemRedColor : NSColor.tertiaryLabelColor;
    icon.accessibilityLabel = names[state];
    icon.accessibilityIdentifier = symbols[state];
    icon.toolTip = reason;

    if (folder.length)
    {
        path.stringValue = folder.stringByAbbreviatingWithTildeInPath;
        path.textColor = NSColor.labelColor;
        path.toolTip = folder;
    }
    else
    {
        path.stringValue = placeholder;
        path.textColor = NSColor.secondaryLabelColor;
        path.toolTip = nil;
    }

    button.title = button == self.mo2Button ? @"Select…" :
        (folder.length ? @"Change…" : @"Choose…");
    if (clearButton) clearButton.hidden = folder.length == 0;

    errorLabel.stringValue = reason ?: @"";
    errorLabel.hidden = state != FolderInvalid || !reason.length;
}

- (void)updateCalloutForDBIssue:(NSString*)dbIssue gameUsable:(BOOL)gameUsable
{
    if (self.busy)
    {
        self.engineDBCallout.hidden = NO;
        return;
    }
    if (self.installErrorLabel.stringValue.length)
    {
        self.engineDBCallout.tone = 3;
        [self.engineDBCallout applyToneColors];
        self.calloutIcon.image = [[NSImage imageWithSystemSymbolName:@"exclamationmark.triangle.fill"
            accessibilityDescription:@"Error"] imageWithSymbolConfiguration:
            [NSImageSymbolConfiguration configurationWithPointSize:15 weight:NSFontWeightMedium]];
        self.calloutIcon.contentTintColor = NSColor.systemRedColor;
        self.calloutTitle.stringValue = @"Engine data preparation failed";
        self.calloutDetail.hidden = YES;
        self.engineDBCallout.hidden = NO;
        return;
    }
    if (!gameUsable || !dbIssue.length)
    {
        self.engineDBCallout.hidden = YES;
        return;
    }

    BOOL corruptApp = [dbIssue containsString:@"Reinstall the app"];
    if (corruptApp)
    {
        self.engineDBCallout.tone = 3;
        [self.engineDBCallout applyToneColors];
        self.calloutIcon.image = [[NSImage imageWithSystemSymbolName:@"exclamationmark.triangle.fill"
            accessibilityDescription:@"Error"] imageWithSymbolConfiguration:
            [NSImageSymbolConfiguration configurationWithPointSize:15 weight:NSFontWeightMedium]];
        self.calloutIcon.contentTintColor = NSColor.systemRedColor;
        self.calloutTitle.stringValue = @"Bundled engine data unavailable";
        self.calloutDetail.stringValue = dbIssue;
        self.calloutDetail.hidden = NO;
        self.engineDBCallout.hidden = NO;
        return;
    }

    self.engineDBCallout.tone = self.needsRecovery ? 2 : 1;
    [self.engineDBCallout applyToneColors];
    NSString* symbol = self.needsRecovery ? @"arrow.counterclockwise.circle.fill" : @"arrow.down.circle.fill";
    self.calloutIcon.image = [[NSImage imageWithSystemSymbolName:symbol accessibilityDescription:@"EngineDB"]
        imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:15 weight:NSFontWeightMedium]];
    self.calloutIcon.contentTintColor = self.needsRecovery ? NSColor.systemOrangeColor : NSColor.controlAccentColor;

    if (self.needsRecovery)
    {
        self.calloutTitle.stringValue = @"Interrupted installation detected";
        self.calloutDetail.stringValue = @"An earlier EngineDB preparation was interrupted. Recovering restores the verified backup first, then installs this build's EngineDB.";
    }
    else if (self.firstInstall)
    {
        self.calloutTitle.stringValue = @"EngineDB installation required";
        self.calloutDetail.stringValue = @"Backs up and clears loose gamedata (preserving configs/localization.ltx, axr_options.ltx and cache_dbg.ltx), then installs this build's EngineDB into db/mods.";
    }
    else
    {
        self.calloutTitle.stringValue = @"EngineDB update required";
        NSString* backupRoot = [self.gameFolder stringByAppendingPathComponent:@".darwin-backups"];
        self.calloutDetail.stringValue = [NSString stringWithFormat:@"Backup will be created in: %@", backupRoot];
    }
    self.calloutDetail.hidden = NO;
    self.engineDBCallout.hidden = NO;
}

- (void)applyValidationFailures:(NSDictionary<NSString*, NSString*>*)failures
                    hasRecovery:(BOOL)hasRecovery
                   firstInstall:(BOOL)firstInstall
{
    const bool hasGame = self.gameFolder.length > 0;
    const bool useMO2 = self.mo2Folder.length > 0;

    NSMutableDictionary* gameErrors = [failures mutableCopy];
    [gameErrors removeObjectsForKeys:@[@"mo2", @"db"]];
    const bool gameUsable = hasGame && !failures[@"base"] && !failures[@"appdata"];
    const FolderState gameState = !hasGame ? FolderUnset : gameErrors.count ? FolderInvalid : FolderVerified;
    [self showRow:self.gameStatusIcon path:self.gamePath button:self.gameButton clearButton:nil
            error:self.gameStatus folder:self.gameFolder
      placeholder:@"Folder containing fsgame.ltx and gamedata"
            state:gameState reason:gameErrors.count ? InstallationService::preflight_message(gameErrors) : nil];

    const FolderState mo2State = !useMO2 ? FolderUnset : failures[@"mo2"] ? FolderInvalid :
        gameUsable ? FolderVerified : FolderUnchecked;
    [self showRow:self.mo2StatusIcon path:self.mo2Path button:self.mo2Button clearButton:self.mo2ClearButton
            error:self.mo2Status folder:self.mo2Folder
      placeholder:@"Optional — existing MO2 folder or native mod library"
            state:mo2State reason:failures[@"mo2"]];

    NSString* dbIssue = failures[@"db"];
    const bool corruptApp = [dbIssue containsString:@"Reinstall the app"];
    self.needsPreparation = gameUsable && dbIssue.length > 0 && !corruptApp;
    self.needsRecovery = self.needsPreparation && hasRecovery;
    self.firstInstall = firstInstall;

    [self updateCalloutForDBIssue:dbIssue gameUsable:gameUsable];

    if (self.needsRecovery) self.continueButton.title = @"Recover & Continue";
    else if (self.needsPreparation) self.continueButton.title = @"Install & Continue";
    else self.continueButton.title = @"Continue";

    self.continueButton.enabled = !self.busy && !self.validating && gameUsable && !failures[@"mo2"] &&
        !corruptApp && (self.needsPreparation || failures.count == 0);
    [self resizeWindowToFit];
}

- (void)validate
{
    self.installErrorLabel.stringValue = @"";
    self.installErrorLabel.hidden = YES;
    self.showBackupButton.hidden = YES;
    self.errorBackupPath = nil;
    self.progressStatusLabel.stringValue = @"";
    self.progressStatusLabel.hidden = YES;

    const NSUInteger generation = ++self.validationGeneration;
    if (self.gameFolder.length == 0)
    {
        self.validating = NO;
        [self.checkingSpinner stopAnimation:nil];
        self.checkingCluster.hidden = YES;
        [self applyValidationFailures:@{} hasRecovery:NO firstInstall:YES];
        return;
    }

    // Immediately show chosen paths/buttons while validation runs off the main thread.
    [self showRow:self.gameStatusIcon path:self.gamePath button:self.gameButton clearButton:nil
            error:self.gameStatus folder:self.gameFolder
      placeholder:@"Folder containing fsgame.ltx and gamedata"
            state:FolderUnchecked reason:nil];
    [self showRow:self.mo2StatusIcon path:self.mo2Path button:self.mo2Button clearButton:self.mo2ClearButton
            error:self.mo2Status folder:self.mo2Folder
      placeholder:@"Optional — existing MO2 folder or native mod library"
            state:self.mo2Folder.length ? FolderUnchecked : FolderUnset reason:nil];
    self.validating = YES;
    self.continueButton.enabled = NO;

    NSString* gameFolder = [self.gameFolder copy];
    NSString* mo2Folder = [self.mo2Folder copy];
    NSString* manifestPath = [self.manifestPath copy];
    const char* instanceEnv = getenv("DARWIN_MO2_INSTANCE");
    const char* profileEnv = getenv("DARWIN_MO2_PROFILE");
    NSString* instanceOverride = instanceEnv ? @(instanceEnv) : nil;
    NSString* profileOverride = profileEnv ? @(profileEnv) : nil;

    __weak XRInstallationSetupController* weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(150 * NSEC_PER_MSEC)), dispatch_get_main_queue(), ^{
        XRInstallationSetupController* strong = weakSelf;
        if (!strong || strong.validationGeneration != generation || !strong.validating) return;
        strong.checkingCluster.hidden = NO;
        [strong.checkingSpinner startAnimation:nil];
    });

    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        @autoreleasepool {
            NSString* fsgame = [gameFolder stringByAppendingPathComponent:@"fsgame.ltx"];
            NSString* instance = mo2Folder.length ? mo2Folder : @"";
            NSMutableDictionary* failures = [InstallationService::preflight(fsgame, instance, @"", manifestPath, true, true) mutableCopy];
            if (instanceOverride || profileOverride)
            {
                NSDictionary* inherited = InstallationService::preflight(fsgame,
                    instanceOverride ?: instance, profileOverride ?: @"", manifestPath);
                if (inherited[@"mo2"])
                    failures[@"mo2"] = [NSString stringWithFormat:@"An inherited mod library override cannot be used. %@", inherited[@"mo2"]];
            }
            const bool gameUsable = !failures[@"base"] && !failures[@"appdata"];
            BOOL hasRecovery = NO;
            BOOL firstInstall = YES;
            if (gameUsable && failures[@"db"])
            {
                hasRecovery = EngineDataService::has_pending_recovery(fsgame);
                if (!hasRecovery) firstInstall = EngineDataService::is_first_install(fsgame, manifestPath);
            }
            dispatch_async(dispatch_get_main_queue(), ^{
                XRInstallationSetupController* strong = weakSelf;
                if (!strong || strong.validationGeneration != generation) return;
                strong.validating = NO;
                [strong.checkingSpinner stopAnimation:nil];
                strong.checkingCluster.hidden = YES;
                [strong applyValidationFailures:failures hasRecovery:hasRecovery firstInstall:firstInstall];
            });
        }
    });
}

- (void)pickFolder:(BOOL)game
{
    if (self.busy) return;
    NSOpenPanel* picker = NSOpenPanel.openPanel;
    picker.canChooseFiles = NO;
    picker.canChooseDirectories = YES;
    picker.allowsMultipleSelection = NO;
    picker.canCreateDirectories = NO;
    picker.prompt = game ? @"Choose" : @"Select";
    picker.message = game ? @"Choose the Anomaly folder containing fsgame.ltx." : @"Choose an existing MO2 installation or native mod library.";
    NSString* previous = game ? self.gameFolder : self.mo2Folder;
    if (previous.length) picker.directoryURL = [NSURL fileURLWithPath:previous];
    [picker beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response) {
        if (response != NSModalResponseOK) return;
        if (game) self.gameFolder = picker.URL.path;
        else self.mo2Folder = picker.URL.path;
        [self validate];
    }];
}
- (void)gameAction:(NSButton*)sender { [self pickFolder:YES]; }
- (void)mo2Action:(NSButton*)sender { [self pickFolder:NO]; }
- (BOOL)createMO2AtPath:(NSString*)path
{
    if (self.busy) return NO;
    NSString* error = InstallationService::create_mod_library_directory(path);
    if (error.length)
    {
        show_message(@"Create New Modpack", error);
        return NO;
    }
    self.mo2Folder = path;
    [self validate];
    return YES;
}
- (void)createMO2Action:(NSButton*)sender
{
    if (self.busy) return;
    NSSavePanel* picker = xr_new_mod_library_panel();
    [picker beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response) {
        if (response != NSModalResponseOK) return;
        [self createMO2AtPath:picker.URL.path];
    }];
}
- (void)clearMO2:(NSButton*)sender
{
    if (self.busy) return;
    self.mo2Folder = @"";
    [self validate];
}
- (void)showErrorBackup:(id)sender
{
    if (self.errorBackupPath.length)
        [NSWorkspace.sharedWorkspace selectFile:nil inFileViewerRootedAtPath:self.errorBackupPath];
}
- (void)cancel:(id)sender
{
    if (self.busy) return;
    [NSApp stopModalWithCode:NSModalResponseCancel];
}
- (BOOL)windowShouldClose:(NSWindow*)sender
{
    if (self.busy) return NO;
    [self cancel:nil];
    return NO;
}

- (void)setControlsBusy:(BOOL)busy
{
    self.busy = busy;
    self.gameButton.enabled = !busy;
    self.mo2Button.enabled = !busy;
    self.mo2CreateButton.enabled = !busy;
    self.mo2ClearButton.enabled = !busy;
    self.cancelButton.enabled = !busy;
    self.continueButton.enabled = !busy;
    [self.window standardWindowButton:NSWindowCloseButton].enabled = !busy;
}

- (BOOL)persistSelection
{
    CFStringRef domain = (__bridge CFStringRef)self.preferenceDomain;
    id oldGame = CFBridgingRelease(CFPreferencesCopyAppValue(preference_key, domain));
    id oldAdvanced = CFBridgingRelease(CFPreferencesCopyAppValue(CFSTR("RuntimeAdvanced"), domain));
    id stored = CFBridgingRelease(CFPreferencesCopyAppValue(CFSTR("RuntimeSettings"), domain));
    NSMutableDictionary* values = [stored isKindOfClass:NSDictionary.class] ? [stored mutableCopy] : [NSMutableDictionary new];
    NSString* previousInstance = [values[@"DARWIN_MO2_INSTANCE"] isKindOfClass:NSString.class]
        ? values[@"DARWIN_MO2_INSTANCE"]
        : ([values[@"ANOMALY_MO2_INSTANCE"] isKindOfClass:NSString.class] ? values[@"ANOMALY_MO2_INSTANCE"] : nil);
    NSString* previousProfile = [values[@"DARWIN_MO2_PROFILE"] isKindOfClass:NSString.class]
        ? values[@"DARWIN_MO2_PROFILE"]
        : ([values[@"ANOMALY_MO2_PROFILE"] isKindOfClass:NSString.class] ? values[@"ANOMALY_MO2_PROFILE"] : nil);
    const BOOL sameLibrary = self.mo2Folder.length && previousInstance.length &&
        setup_same_directory(self.mo2Folder, previousInstance);
    NSString* initialProfile = @"";
    if (self.mo2Folder.length)
    {
        std::string profile, error;
        if (!xr_mod::initialize_mod_library(self.mo2Folder.fileSystemRepresentation, profile, error))
        {
            self.installErrorLabel.stringValue = [NSString stringWithFormat:@"Could not initialize the mod library: %s", error.c_str()];
            self.installErrorLabel.hidden = NO;
            [self resizeWindowToFit];
            return NO;
        }
        initialProfile = @(profile.c_str());
        if (sameLibrary && previousProfile.length)
        {
            xr_mod::MO2Installation installation;
            std::string readError;
            if (xr_mod::read_mo2_installation(self.mo2Folder.fileSystemRepresentation, installation, readError) &&
                std::find(installation.profiles.begin(), installation.profiles.end(), previousProfile.UTF8String) != installation.profiles.end())
            {
                initialProfile = previousProfile;
            }
        }
    }
    // Setup stores the selected library and its initial usable profile, preserving an
    // existing saved profile when re-confirming the same mod library (e.g. EngineDB update).
    NSArray<NSString*>* mo2Keys = @[@"DARWIN_MO2_INSTANCE", @"DARWIN_MO2_PROFILE", @"ANOMALY_MO2_INSTANCE", @"ANOMALY_MO2_PROFILE"];
    for (NSString* key in mo2Keys)
        [values removeObjectForKey:key];
    if (self.mo2Folder.length)
        values[@"DARWIN_MO2_INSTANCE"] = self.mo2Folder;
    if (initialProfile.length)
        values[@"DARWIN_MO2_PROFILE"] = initialProfile;
    CFPreferencesSetAppValue(CFSTR("RuntimeSettings"), (__bridge CFPropertyListRef)values, domain);
    // Old Debug text must not silently restore the MO2 installation/profile just replaced here.
    if (!sameLibrary)
    {
        id advanced = CFBridgingRelease(CFPreferencesCopyAppValue(CFSTR("RuntimeAdvanced"), domain));
        if ([advanced isKindOfClass:NSString.class])
        {
            NSMutableArray<NSString*>* retained = [NSMutableArray new];
            for (NSString* line in [advanced componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet])
            {
                NSString* key = [[line componentsSeparatedByString:@"="].firstObject
                    stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
                // The saved-settings parser accepts an optional "export " prefix.
                if ([key hasPrefix:@"export "])
                    key = [[key substringFromIndex:7] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
                if (![mo2Keys containsObject:key]) [retained addObject:line];
            }
            CFPreferencesSetAppValue(CFSTR("RuntimeAdvanced"), (__bridge CFStringRef)[retained componentsJoinedByString:@"\n"], domain);
        }
    }
    // Store the game folder in the same synchronization, so the saved MO2 choice
    // never refers to an installation that failed to save.
    CFPreferencesSetAppValue(preference_key,
        (__bridge CFStringRef)[self.gameFolder stringByAppendingPathComponent:@"fsgame.ltx"], domain);
    if (!CFPreferencesAppSynchronize(domain))
    {
        CFPreferencesSetAppValue(preference_key, (__bridge CFPropertyListRef)oldGame, domain);
        CFPreferencesSetAppValue(CFSTR("RuntimeSettings"), (__bridge CFPropertyListRef)stored, domain);
        CFPreferencesSetAppValue(CFSTR("RuntimeAdvanced"), (__bridge CFPropertyListRef)oldAdvanced, domain);
        CFPreferencesAppSynchronize(domain);
        self.installErrorLabel.stringValue = @"Could not save installation settings. The previous selection was kept. Check that your macOS preferences folder is writable, then try again.";
        self.installErrorLabel.hidden = NO;
        self.errorBackupPath = nil;
        self.showBackupButton.hidden = YES;
        [self updateCalloutForDBIssue:nil gameUsable:YES];
        [self resizeWindowToFit];
        return NO;
    }
    return YES;
}

- (void)proceed:(id)sender
{
    if (self.busy || self.validating || !self.continueButton.enabled) return;
    if (!self.needsPreparation)
    {
        if ([self persistSelection])
            [NSApp stopModalWithCode:NSModalResponseOK];
        return;
    }

    // Single-step inline EngineDB recovery / installation with live progress.
    [self setControlsBusy:YES];
    self.continueButton.title = self.needsRecovery ? @"Recovering…" : @"Installing…";
    self.installErrorLabel.stringValue = @"";
    self.installErrorLabel.hidden = YES;
    self.errorBackupPath = nil;
    self.showBackupButton.hidden = YES;
    self.installProgress.hidden = NO;
    [self.installProgress startAnimation:nil];
    self.progressStatusLabel.stringValue = self.needsRecovery
        ? @"Recovering interrupted installation…"
        : @"Verifying bundled engine data…";
    self.progressStatusLabel.hidden = NO;
    self.engineDBCallout.hidden = NO;
    [self resizeWindowToFit];

    NSString* fsgame = [self.gameFolder stringByAppendingPathComponent:@"fsgame.ltx"];
    NSString* manifestPath = [self.manifestPath copy];
    __weak XRInstallationSetupController* weakSelf = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            NSDictionary* result = EngineDataService::prepare_inline(fsgame, manifestPath, ^(NSString* message) {
                NSString* copy = [message copy];
                dispatch_async(dispatch_get_main_queue(), ^{
                    XRInstallationSetupController* strong = weakSelf;
                    if (!strong || !strong.busy) return;
                    strong.progressStatusLabel.stringValue = copy ?: @"";
                    strong.progressStatusLabel.hidden = copy.length == 0;
                });
            });
            dispatch_async(dispatch_get_main_queue(), ^{
                XRInstallationSetupController* strong = weakSelf;
                if (!strong) return;
                [strong.installProgress stopAnimation:nil];
                strong.installProgress.hidden = YES;
                strong.progressStatusLabel.stringValue = @"";
                strong.progressStatusLabel.hidden = YES;
                [strong setControlsBusy:NO];
                if (result[@"error"])
                {
                    strong.installErrorLabel.stringValue = result[@"error"];
                    strong.installErrorLabel.hidden = NO;
                    strong.errorBackupPath = [result[@"backup"] isKindOfClass:NSString.class] ? result[@"backup"] : nil;
                    strong.showBackupButton.hidden = strong.errorBackupPath.length == 0;
                    strong.continueButton.title = strong.needsRecovery ? @"Recover & Continue" : @"Install & Continue";
                    strong.continueButton.enabled = YES;
                    [strong updateCalloutForDBIssue:nil gameUsable:YES];
                    [strong resizeWindowToFit];
                    return;
                }
                strong.needsPreparation = NO;
                strong.needsRecovery = NO;
                if ([strong persistSelection])
                    [NSApp stopModalWithCode:NSModalResponseOK];
                else
                    strong.continueButton.enabled = YES;
            });
        }
    });
}
@end

std::string xr_pick_fsgame(const std::string& previous)
{
    XRInstallationSetupController* setup = [XRInstallationSetupController new];
    setup.preferenceDomain = NSBundle.mainBundle.bundleIdentifier;
    setup.gameFolder = previous.empty() ? @"" : @(previous.c_str()).stringByDeletingLastPathComponent;
    id stored = CFBridgingRelease(CFPreferencesCopyAppValue(CFSTR("RuntimeSettings"), (__bridge CFStringRef)setup.preferenceDomain));
    if ([stored isKindOfClass:NSDictionary.class])
    {
        id instance = stored[@"DARWIN_MO2_INSTANCE"] ?: stored[@"ANOMALY_MO2_INSTANCE"];
        if ([instance isKindOfClass:NSString.class]) setup.mo2Folder = instance;
    }
    [setup build];
    [setup.window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    const NSModalResponse response = [NSApp runModalForWindow:setup.window];
    [setup.window orderOut:nil];
    if (response != NSModalResponseOK) return {};
    return [setup.gameFolder stringByAppendingPathComponent:@"fsgame.ltx"].fileSystemRepresentation;
}
