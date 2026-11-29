#include "xr_launcher_internal.h"
#include "../user_config_seed.h"

@implementation DisplayPageController
- (NSArray<NSString*>*)displayKeys
{
    return @[@"DXMT_DXGI_FORCESDR", @"DXMT_NANTOZERO"];
}

// Persist this page alone; pending Debug overrides must remain a draft.
- (void)displaySettingChanged:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    NSMutableDictionary* values = [SettingsStore::saved_values() mutableCopy];
    for (NSString* key in [self displayKeys])
    {
        if (![launcher.effectiveSettings[key][@"editable"] boolValue]) continue;
        NSString* value = [launcher valueOfControl:launcher.controls[key]];
        if (value.length) values[key] = value;
        else [values removeObjectForKey:key];
    }
    NSString* error = SettingsStore::store_settings(values, SettingsStore::saved_advanced());
    if (error.length)
    {
        for (NSString* key in [self displayKeys])
            [launcher applyValue:launcher.effectiveSettings[key][@"value"] toControl:launcher.controls[key]];
        show_message(@"Display", error);
        return;
    }
    for (NSString* key in [self displayKeys])
    {
        if (![launcher.effectiveSettings[key][@"editable"] boolValue]) continue;
        if (values[key]) launcher.draftSettings[key] = values[key];
        else [launcher.draftSettings removeObjectForKey:key];
    }
    [launcher refreshEffectiveSettings];
}

// Reset to default acts only on this page's Direct3D 11 display and driver options.
// It applies at the next start without restarting the launcher.
- (void)resetDisplay:(id)sender
{
    LauncherCoordinator* launcher = self.launcher;
    for (NSString* key in [self displayKeys])
        if ([launcher.effectiveSettings[key][@"editable"] boolValue])
            [launcher applyValue:@"" toControl:launcher.controls[key]];
    [self displaySettingChanged:sender];
}

- (NSView*)displaySection
{
    LauncherCoordinator* launcher = self.launcher;
    NSStackView* body = [launcher verticalStack];
    body.spacing = 10;
    [launcher addFullWidth:[launcher settingsRows:self.displayKeys trailingControls:YES] toStack:body];

    for (NSString* key in [self displayKeys])
    {
        launcher.controls[key].target = launcher;
        launcher.controls[key].action = @selector(displaySettingChanged:);
    }

    NSButton* resetButton = [NSButton buttonWithTitle:@"Reset Display" target:launcher action:@selector(resetDisplay:)];
    resetButton.accessibilityLabel = @"Reset display options to default";
    NSTextField* timing = [launcher caption:@"Applies on the next game start."];
    [launcher addFullWidth:[launcher cardSeparator] toStack:body];
    [launcher addFullWidth:[launcher formRowWithLabel:timing control:resetButton] toStack:body];
    return body;
}

@end
