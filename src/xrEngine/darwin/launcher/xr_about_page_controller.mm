#include "xr_launcher_internal.h"

@implementation AboutPageController
- (void)showAboutPage:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    if (launcher.debugDirty)
    {
        show_message(@"Overrides", @"Apply or discard pending environmental overrides first.");
        return;
    }
    NSUInteger row = [launcher.categories indexOfObjectPassingTest:^BOOL(NSDictionary* category, NSUInteger, BOOL*) {
        return [category[@"title"] isEqualToString:@"About"];
    }];
    if (row != NSNotFound) [launcher.sidebar selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
}

- (void)openCreditLink:(NSButton*)sender
{
    NSURL* url = [NSURL URLWithString:sender.identifier];
    [NSWorkspace.sharedWorkspace openURL:url];
}

- (NSButton*)externalLinkButtonWithURL:(NSString*)url title:(NSString*)title
{
    NSImage* icon = [NSImage imageWithSystemSymbolName:@"arrow.up.forward" accessibilityDescription:title];
    if (icon)
        icon = [icon imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:12 weight:NSFontWeightMedium]];
    NSButton* button = icon
        ? [NSButton buttonWithImage:icon target:self action:@selector(openCreditLink:)]
        : [NSButton buttonWithTitle:@"Open" target:self action:@selector(openCreditLink:)];
    button.identifier = url;
    button.toolTip = url;
    button.bordered = NO;
    button.bezelStyle = NSBezelStyleInline;
    if (icon)
    {
        button.imagePosition = NSImageOnly;
        button.contentTintColor = NSColor.secondaryLabelColor;
    }
    button.accessibilityLabel = [NSString stringWithFormat:@"Open %@ link", title];
    button.accessibilityRole = NSAccessibilityLinkRole;
    [button setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    [button setContentCompressionResistancePriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];
    return button;
}

- (NSView*)aboutRowWithTitle:(NSString*)title detail:(NSString*)detail url:(NSString*)url
{
    NSTextField* titleLabel = [NSTextField wrappingLabelWithString:title];
    titleLabel.font = [NSFont systemFontOfSize:13 weight:NSFontWeightMedium];
    NSTextField* detailLabel = [NSTextField wrappingLabelWithString:detail];
    detailLabel.font = [NSFont systemFontOfSize:12];
    detailLabel.textColor = NSColor.secondaryLabelColor;

    NSStackView* textStack = [self.launcher verticalStack];
    textStack.spacing = 2;
    [textStack setHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationVertical];
    [self.launcher addFullWidth:titleLabel toStack:textStack];
    [self.launcher addFullWidth:detailLabel toStack:textStack];

    if (![url length])
        return textStack;

    NSButton* linkButton = [self externalLinkButtonWithURL:url title:title];
    NSView* row = [NSView new];
    textStack.translatesAutoresizingMaskIntoConstraints = NO;
    linkButton.translatesAutoresizingMaskIntoConstraints = NO;
    [row addSubview:textStack];
    [row addSubview:linkButton];
    [NSLayoutConstraint activateConstraints:@[
        [textStack.leadingAnchor constraintEqualToAnchor:row.leadingAnchor],
        [textStack.topAnchor constraintEqualToAnchor:row.topAnchor],
        [textStack.bottomAnchor constraintEqualToAnchor:row.bottomAnchor],
        [textStack.trailingAnchor constraintEqualToAnchor:linkButton.leadingAnchor constant:-12],
        [linkButton.trailingAnchor constraintEqualToAnchor:row.trailingAnchor],
        [linkButton.centerYAnchor constraintEqualToAnchor:row.centerYAnchor],
    ]];
    return row;
}

- (NSView*)rowsStack:(NSArray<NSView*>*)rows
{
    LauncherCoordinator* launcher = self.launcher;
    NSStackView* stack = [launcher verticalStack];
    stack.spacing = 10;
    [stack setHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationVertical];
    for (NSUInteger i = 0; i < rows.count; ++i)
    {
        if (i > 0) [launcher addFullWidth:[launcher cardSeparator] toStack:stack];
        [launcher addFullWidth:rows[i] toStack:stack];
    }
    return stack;
}

- (NSView*)identityHeader
{
    NSImage* appIcon = NSApp.applicationIconImage
        ?: [NSImage imageNamed:NSImageNameApplicationIcon]
        ?: [NSImage imageWithSystemSymbolName:@"app.fill" accessibilityDescription:@"X-Ray Monolith Darwin"];
    NSImageView* iconView = [NSImageView imageViewWithImage:appIcon];
    iconView.imageScaling = NSImageScaleProportionallyUpOrDown;
    [iconView.widthAnchor constraintEqualToConstant:48].active = YES;
    [iconView.heightAnchor constraintEqualToConstant:48].active = YES;
    [iconView setContentHuggingPriority:NSLayoutPriorityRequired forOrientation:NSLayoutConstraintOrientationHorizontal];

    NSTextField* name = [NSTextField wrappingLabelWithString:@"X-Ray Monolith Darwin"];
    name.font = [NSFont systemFontOfSize:15 weight:NSFontWeightSemibold];

    NSView* row = [NSView new];
    row.accessibilityIdentifier = @"aboutIdentityHeader";
    iconView.translatesAutoresizingMaskIntoConstraints = NO;
    name.translatesAutoresizingMaskIntoConstraints = NO;
    [row addSubview:iconView];
    [row addSubview:name];
    [NSLayoutConstraint activateConstraints:@[
        [iconView.leadingAnchor constraintEqualToAnchor:row.leadingAnchor],
        [iconView.topAnchor constraintEqualToAnchor:row.topAnchor],
        [iconView.bottomAnchor constraintEqualToAnchor:row.bottomAnchor],
        [name.leadingAnchor constraintEqualToAnchor:iconView.trailingAnchor constant:14],
        [name.trailingAnchor constraintEqualToAnchor:row.trailingAnchor],
        [name.centerYAnchor constraintEqualToAnchor:iconView.centerYAnchor],
    ]];
    return row;
}

- (NSView*)aboutPage
{
    LauncherCoordinator* launcher = self.launcher;
    NSStackView* body = [launcher verticalStack];
    body.spacing = 20;
    [launcher addFullWidth:[launcher settingsCardWithContent:[self identityHeader]] toStack:body];

    NSMutableArray<NSView*>* projectRows = [NSMutableArray new];
    for (NSArray<NSString*>* item in @[
        @[@"Source repository", @"elseform/xray-monolith-darwin", @"https://github.com/elseform/xray-monolith-darwin"],
        @[@"Documentation wiki", @"Setup, graphics, mods and console", @"https://github.com/elseform/xray-monolith-darwin/wiki"],
        @[@"Troubleshooting", @"Logs, caches and reporting issues", @"https://github.com/elseform/xray-monolith-darwin/wiki/Troubleshooting"],
    ])
        [projectRows addObject:[self aboutRowWithTitle:item[0] detail:item[1] url:item[2]]];
    [launcher addFullWidth:[launcher settingsSectionWithTitle:@"Project & Docs" content:[self rowsStack:projectRows]] toStack:body];

    NSMutableArray<NSView*>* creditRows = [NSMutableArray new];
    for (NSArray<NSString*>* credit in @[
        @[@"GSC Game World", @"S.T.A.L.K.E.R. and the X-Ray Engine", @"https://www.gsc-game.com/"],
        @[@"Anomaly Team", @"S.T.A.L.K.E.R. Anomaly", @"https://www.moddb.com/mods/stalker-anomaly"],
        @[@"X-Ray Monolith", @"64-bit Anomaly engine fork", @"https://github.com/themrdemonized/xray-monolith"],
        @[@"OpenXRay", @"Cross-platform X-Ray engine", @"https://github.com/OpenXRay/xray-16"],
        @[@"IX-Ray Team", @"Modern X-Ray engine and editors", @"https://github.com/ixray-team/ixray-1.6-stcop"],
        @[@"OGSR", @"Community X-Ray engine improvements", @"https://github.com/OGSR/OGSR-Engine"],
        @[@"Atak", @"X-Ray texture handling research", @"https://github.com/noisethanks/atak"],
        @[@"DXMT", @"Direct3D 11 on Metal", @"https://github.com/3Shain/dxmt"],
    ])
        [creditRows addObject:[self aboutRowWithTitle:credit[0] detail:credit[1] url:credit[2]]];
    [launcher addFullWidth:[launcher settingsSectionWithTitle:@"Credits" content:[self rowsStack:creditRows]] toStack:body];

    return [launcher pageWithTitle:@"About" body:body maximumWidth:720];
}

@end
