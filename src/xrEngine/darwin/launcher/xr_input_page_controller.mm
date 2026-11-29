#include "xr_launcher_internal.h"

@implementation InputPageController
- (void)syncRawMouseControl { [self.launcher refreshEffectiveSettings]; }
- (void)syncFunctionKeyControl { [self.launcher refreshEffectiveSettings]; }

- (NSView*)inputSection
{
    LauncherCoordinator* launcher = self.launcher;
    NSStackView* body = [launcher verticalStack];
    body.spacing = 8;
    [launcher addFullWidth:[launcher settingsRows:@[@"DARWIN_FUNCTION_KEYS"] trailingControls:YES] toStack:body];
    [launcher addFullWidth:[launcher caption:@"Applies on the next game start. Allow Accessibility access in System Settings so macOS shortcuts do not intercept the F-row keys while you play."] toStack:body];
    return body;
}


@end
