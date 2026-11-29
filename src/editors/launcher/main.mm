#import <AppKit/AppKit.h>

#include "SetupModel.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <spawn.h>
#include <string>
#include <vector>

#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

// Preferences live in this app's domain, matching CFBundleIdentifier.
static NSString* BundleID(void) {
    return @XRAY_EDITOR_BUNDLE_ID;
}

static NSString* Ns(const std::string& text) {
    if (text.empty())
        return @"";
    return [NSString stringWithUTF8String:text.c_str()] ?: @"";
}

static std::string Fs(NSString* path) {
    if (path.length == 0)
        return {};
    const char* rep = path.fileSystemRepresentation;
    return rep ? std::string(rep) : std::string();
}

static NSString* Shown(NSString* path) {
    return path.length ? path.stringByAbbreviatingWithTildeInPath : @"";
}

static NSString* PrefString(CFStringRef key) {
    id value = CFBridgingRelease(CFPreferencesCopyAppValue(key, (__bridge CFStringRef)BundleID()));
    return [value isKindOfClass:NSString.class] ? value : @"";
}

@interface EditorController : NSObject <NSApplicationDelegate, NSWindowDelegate>
@property(strong) NSWindow* window;
@property(copy) NSString* anomalyFolder;
@property(copy) NSString* projectFolder;
@property(strong) NSButton* chooseAnomaly;
@property(strong) NSButton* clearAnomaly;
@property(strong) NSTextField* anomalyPath;
@property(strong) NSTextField* anomalyStatus;
@property(strong) NSButton* chooseProject;
@property(strong) NSButton* clearProject;
@property(strong) NSTextField* projectPath;
@property(strong) NSTextField* projectStatus;
@property(strong) NSButton* continueButton;
@property(strong) NSTextField* hubStatus;
@property(strong) NSMutableArray* childSources;
@end

@implementation EditorController

- (EditorSetup)currentSetup {
    EditorSetup setup;
    setup.anomaly = Fs(self.anomalyFolder);
    setup.project = Fs(self.projectFolder);
    return setup;
}

- (SetupReport)currentReport {
    return evaluate_setup([self currentSetup]);
}

- (NSTextField*)wrapping:(NSString*)text size:(CGFloat)size {
    NSTextField* label = [NSTextField wrappingLabelWithString:text];
    label.font = [NSFont systemFontOfSize:size];
    return label;
}

- (NSButton*)button:(NSString*)title action:(SEL)action {
    return [NSButton buttonWithTitle:title target:self action:action];
}

- (NSStackView*)folderRow:(NSString*)caption choose:(NSButton*)choose path:(NSTextField*)path clear:(NSButton*)clear {
    NSTextField* label = [NSTextField labelWithString:caption];
    label.font = [NSFont systemFontOfSize:13 weight:NSFontWeightMedium];
    [label.widthAnchor constraintEqualToConstant:150].active = YES;
    path.lineBreakMode = NSLineBreakByTruncatingMiddle;
    path.maximumNumberOfLines = 1;
    [path setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow
        forOrientation:NSLayoutConstraintOrientationHorizontal];
    NSStackView* row = [NSStackView stackViewWithViews:@[label, choose, path, clear]];
    row.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    row.alignment = NSLayoutAttributeFirstBaseline;
    row.spacing = 8;
    row.detachesHiddenViews = YES;
    return row;
}

- (NSView*)page:(NSStackView*)stack {
    NSView* container = [NSView new];
    stack.translatesAutoresizingMaskIntoConstraints = NO;
    [container addSubview:stack];
    [NSLayoutConstraint activateConstraints:@[
        [stack.leadingAnchor constraintEqualToAnchor:container.leadingAnchor constant:28],
        [stack.trailingAnchor constraintEqualToAnchor:container.trailingAnchor constant:-28],
        [stack.topAnchor constraintEqualToAnchor:container.topAnchor constant:24],
        [stack.bottomAnchor constraintLessThanOrEqualToAnchor:container.bottomAnchor constant:-20],
    ]];
    return container;
}

- (void)pickFolder:(NSString*)current message:(NSString*)message create:(BOOL)create completion:(void (^)(NSString* path))completion {
    NSOpenPanel* picker = NSOpenPanel.openPanel;
    picker.canChooseFiles = NO;
    picker.canChooseDirectories = YES;
    picker.allowsMultipleSelection = NO;
    picker.canCreateDirectories = create;
    picker.prompt = @"Choose";
    picker.message = message;
    if (current.length)
        picker.directoryURL = [NSURL fileURLWithPath:current];
    [picker beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response) {
        if (response != NSModalResponseOK)
            return;
        completion(picker.URL.path ?: @"");
    }];
}

- (void)applyFolder:(NSTextField*)path choose:(NSButton*)choose clear:(NSButton*)clear value:(NSString*)value ok:(BOOL)valid {
    const BOOL chosen = value.length > 0;
    choose.hidden = chosen;
    path.hidden = clear.hidden = !chosen;
    path.stringValue = Shown(value);
    path.toolTip = value;
    path.textColor = !chosen ? NSColor.labelColor : (valid ? NSColor.systemGreenColor : NSColor.systemRedColor);
}

- (void)refreshSetup {
    const SetupReport report = [self currentReport];
    [self applyFolder:self.anomalyPath choose:self.chooseAnomaly clear:self.clearAnomaly
        value:self.anomalyFolder ok:report.anomaly_ok];
    self.anomalyStatus.stringValue = Ns(report.anomaly_detail);
    self.anomalyStatus.hidden = self.anomalyStatus.stringValue.length == 0;

    [self applyFolder:self.projectPath choose:self.chooseProject clear:self.clearProject
        value:self.projectFolder ok:report.project_ok];
    if (report.project_ok) {
        self.projectStatus.stringValue = [NSString stringWithFormat:@"%zu sources. Output mod: %@",
            report.project.sources.size(), Shown(Ns(report.project.output))];
        self.projectStatus.textColor = NSColor.secondaryLabelColor;
    } else if (self.projectFolder.length == 0) {
        self.projectStatus.stringValue = @"Choose a folder outside the Anomaly folder and MO2. A new folder becomes an empty project.";
        self.projectStatus.textColor = NSColor.secondaryLabelColor;
    } else {
        self.projectStatus.stringValue = Ns(report.project_detail);
        self.projectStatus.textColor = NSColor.systemRedColor;
    }
    self.projectStatus.hidden = self.projectStatus.stringValue.length == 0;
    self.continueButton.enabled = report.ready();
}

- (void)showSetup {
    self.chooseAnomaly = [self button:@"Select…" action:@selector(pickAnomaly:)];
    self.clearAnomaly = [self button:@"Clear" action:@selector(clearAnomaly:)];
    self.clearAnomaly.accessibilityLabel = @"Clear Anomaly folder";
    self.anomalyPath = [NSTextField labelWithString:@""];
    self.anomalyPath.accessibilityLabel = @"Anomaly folder";
    NSStackView* anomalyRow = [self folderRow:@"Anomaly folder" choose:self.chooseAnomaly path:self.anomalyPath clear:self.clearAnomaly];
    self.anomalyStatus = [self wrapping:@"" size:12];
    self.anomalyStatus.textColor = NSColor.systemRedColor;

    self.chooseProject = [self button:@"Select…" action:@selector(pickProject:)];
    self.clearProject = [self button:@"Clear" action:@selector(clearProject:)];
    self.clearProject.accessibilityLabel = @"Clear project folder";
    self.projectPath = [NSTextField labelWithString:@""];
    self.projectPath.accessibilityLabel = @"Project folder";
    NSStackView* projectRow = [self folderRow:@"Project folder" choose:self.chooseProject path:self.projectPath clear:self.clearProject];
    self.projectStatus = [self wrapping:@"" size:12];

    NSButton* quit = [self button:@"Quit" action:@selector(quit:)];
    quit.keyEquivalent = @"\e";
    self.continueButton = [self button:@"Continue" action:@selector(proceed:)];
    self.continueButton.keyEquivalent = @"\r";
    NSView* spacer = [NSView new];
    [spacer setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
    NSStackView* buttons = [NSStackView stackViewWithViews:@[spacer, quit, self.continueButton]];
    buttons.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    buttons.spacing = 12;

    NSStackView* stack = [NSStackView new];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeLeading;
    stack.spacing = 10;
    stack.detachesHiddenViews = YES;
    NSTextField* title = [self wrapping:@"Anomaly Editors" size:22];
    title.font = [NSFont boldSystemFontOfSize:22];
    NSTextField* body = [self wrapping:@"Reads the Anomaly folder and the project's sources. Saves sources in the project and compiled files in its output mod." size:13];
    body.textColor = NSColor.secondaryLabelColor;
    for (NSView* view in @[title, body, anomalyRow, self.anomalyStatus, projectRow, self.projectStatus, buttons])
        [stack addArrangedSubview:view];
    [stack setCustomSpacing:16 afterView:body];
    [stack setCustomSpacing:18 afterView:self.projectStatus];
    for (NSView* view in @[title, body, anomalyRow, projectRow, buttons])
        [view.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active = YES;
    self.window.contentView = [self page:stack];
    self.window.title = @"Anomaly Editors";
    [self refreshSetup];
}

- (NSArray<NSDictionary<NSString*, NSString*>*>*)bundledEditors {
    NSString* manifest = [NSBundle.mainBundle pathForResource:@"editors" ofType:@"json"];
    NSData* data = manifest ? [NSData dataWithContentsOfFile:manifest] : nil;
    id json = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
    NSArray* editors = [json isKindOfClass:NSDictionary.class] ? json[@"editors"] : nil;
    if (![editors isKindOfClass:NSArray.class])
        return @[];
    NSString* macos = [NSBundle.mainBundle.executablePath stringByDeletingLastPathComponent];
    NSMutableArray* found = [NSMutableArray new];
    for (id item in editors) {
        if (![item isKindOfClass:NSDictionary.class])
            continue;
        NSString* executable = item[@"executable"];
        NSString* title = item[@"title"];
        if (![executable isKindOfClass:NSString.class] || executable.length == 0)
            continue;
        if ([executable containsString:@"/"] || [executable containsString:@".."])
            continue;
        if (![title isKindOfClass:NSString.class] || title.length == 0)
            title = executable;
        NSString* binary = [macos stringByAppendingPathComponent:executable];
        if (![NSFileManager.defaultManager isExecutableFileAtPath:binary])
            continue;
        [found addObject:@{@"executable": executable, @"title": title, @"binary": binary}];
    }
    return found;
}

- (void)showHub {
    const SetupReport report = [self currentReport];
    NSStackView* stack = [NSStackView new];
    stack.orientation = NSUserInterfaceLayoutOrientationVertical;
    stack.alignment = NSLayoutAttributeLeading;
    stack.spacing = 8;
    NSTextField* title = [self wrapping:@"Anomaly Editors" size:22];
    title.font = [NSFont boldSystemFontOfSize:22];
    [stack addArrangedSubview:title];
    size_t enabled = 0;
    for (const EditorSource& source : report.project.sources)
        enabled += source.enabled ? 1 : 0;
    NSTextField* summary = [self wrapping:[NSString stringWithFormat:@"Anomaly: %@\nProject: %@\nSources: %zu of %zu enabled\nOutput: %@",
        Shown(self.anomalyFolder), Shown(self.projectFolder), enabled, report.project.sources.size(),
        Shown(Ns(report.project.output))] size:13];
    summary.maximumNumberOfLines = 6;
    [stack addArrangedSubview:summary];
    NSButton* change = [self button:@"Change Setup…" action:@selector(showSetupAction:)];
    [stack addArrangedSubview:change];
    [stack setCustomSpacing:18 afterView:change];

    NSTextField* heading = [NSTextField labelWithString:@"Editors"];
    heading.font = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
    [stack addArrangedSubview:heading];
    NSArray* editors = [self bundledEditors];
    if (editors.count == 0) {
        NSTextField* empty = [self wrapping:@"No editors are packaged in this app." size:13];
        empty.textColor = NSColor.secondaryLabelColor;
        [stack addArrangedSubview:empty];
    }
    for (NSDictionary* editor in editors) {
        NSTextField* label = [NSTextField labelWithString:editor[@"title"]];
        label.font = [NSFont systemFontOfSize:13];
        NSButton* open = [self button:@"Open" action:@selector(openEditor:)];
        open.identifier = editor[@"executable"];
        open.toolTip = editor[@"title"];
        open.accessibilityLabel = [NSString stringWithFormat:@"Open %@", editor[@"title"]];
        NSView* gap = [NSView new];
        [gap setContentHuggingPriority:1 forOrientation:NSLayoutConstraintOrientationHorizontal];
        NSStackView* row = [NSStackView stackViewWithViews:@[label, gap, open]];
        row.orientation = NSUserInterfaceLayoutOrientationHorizontal;
        row.spacing = 8;
        [stack addArrangedSubview:row];
        [row.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active = YES;
    }
    self.hubStatus = [self wrapping:@"" size:12];
    self.hubStatus.textColor = NSColor.secondaryLabelColor;
    [stack addArrangedSubview:self.hubStatus];
    for (NSView* view in @[title, summary, heading, self.hubStatus])
        [view.widthAnchor constraintEqualToAnchor:stack.widthAnchor].active = YES;
    self.window.contentView = [self page:stack];
    self.window.title = @"Anomaly Editors";
}

- (BOOL)storePreferences:(NSString**)error {
    CFStringRef domain = (__bridge CFStringRef)BundleID();
    CFPreferencesSetAppValue(CFSTR("AnomalyFolder"), (__bridge CFStringRef)(self.anomalyFolder ?: @""), domain);
    CFPreferencesSetAppValue(CFSTR("ProjectFolder"), (__bridge CFStringRef)(self.projectFolder ?: @""), domain);
    if (!CFPreferencesAppSynchronize(domain)) {
        if (error)
            *error = @"Could not save preferences.";
        return NO;
    }
    return YES;
}

- (void)pickAnomaly:(id)sender {
    [self pickFolder:self.anomalyFolder message:@"Choose the Anomaly folder that contains fsgame.ltx." create:NO completion:^(NSString* path) {
        self.anomalyFolder = path;
        [self refreshSetup];
    }];
}
- (void)clearAnomaly:(id)sender { self.anomalyFolder = @""; [self refreshSetup]; }
- (void)pickProject:(id)sender {
    [self pickFolder:self.projectFolder message:@"Choose or create a project folder. A folder without project.json becomes a new, empty project." create:YES completion:^(NSString* path) {
        self.projectFolder = path;
        EditorProject project;
        std::string error;
        load_project(Fs(path), true, project, error);
        [self refreshSetup];
    }];
}
- (void)clearProject:(id)sender { self.projectFolder = @""; [self refreshSetup]; }
- (void)quit:(id)sender { [NSApp terminate:nil]; }
- (void)showSetupAction:(id)sender { [self showSetup]; }

- (void)proceed:(id)sender {
    [self refreshSetup];
    if (!self.continueButton.enabled)
        return;
    NSString* error = nil;
    if (![self storePreferences:&error]) {
        self.projectStatus.hidden = NO;
        self.projectStatus.textColor = NSColor.systemRedColor;
        self.projectStatus.stringValue = error;
        return;
    }
    [self showHub];
}

- (void)watchChild:(pid_t)pid title:(NSString*)title {
    dispatch_source_t source = dispatch_source_create(DISPATCH_SOURCE_TYPE_PROC, pid, DISPATCH_PROC_EXIT, dispatch_get_main_queue());
    if (!source)
        return;
    [self.childSources addObject:source];
    __weak EditorController* weakSelf = self;
    dispatch_source_set_event_handler(source, ^{
        int status = 0;
        waitpid(pid, &status, WNOHANG);
        dispatch_source_cancel(source);
        EditorController* controller = weakSelf;
        if (!controller)
            return;
        [controller.childSources removeObject:source];
        if (!WIFEXITED(status) || WEXITSTATUS(status) == 0)
            return;
        controller.hubStatus.textColor = NSColor.systemRedColor;
        controller.hubStatus.stringValue = [NSString stringWithFormat:@"%@ stopped (exit %d).", title, WEXITSTATUS(status)];
    });
    dispatch_resume(source);
}

- (void)openEditor:(NSButton*)sender {
    const SetupReport report = [self currentReport];
    if (!report.ready()) {
        [self showSetup];
        return;
    }
    NSString* executable = sender.identifier;
    NSString* macos = [NSBundle.mainBundle.executablePath stringByDeletingLastPathComponent];
    NSString* binary = [macos stringByAppendingPathComponent:executable];
    NSString* title = sender.toolTip.length ? sender.toolTip : executable;
    const EditorSetup setup = [self currentSetup];
    std::vector<std::string> args = {Fs(binary), "--project", setup.project};
    std::vector<char*> argv;
    for (std::string& arg : args)
        argv.push_back(arg.data());
    argv.push_back(nullptr);

    std::vector<std::string> env_storage;
    for (char** cursor = environ; cursor && *cursor; ++cursor) {
        std::string entry(*cursor);
        if (entry.rfind("DARWIN_MO2_INSTANCE=", 0) == 0 || entry.rfind("DARWIN_MO2_PROFILE=", 0) == 0)
            continue;
        env_storage.push_back(std::move(entry));
    }
    std::vector<char*> envp;
    for (std::string& entry : env_storage)
        envp.push_back(entry.data());
    envp.push_back(nullptr);

    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attr;
    pid_t pid = 0;
    std::string error;
    const bool actions_ready = posix_spawn_file_actions_init(&actions) == 0;
    const bool attr_ready = posix_spawnattr_init(&attr) == 0;
    if (!actions_ready || !attr_ready) {
        error = "Could not prepare the editor process.";
    } else {
        const int chdir_result = posix_spawn_file_actions_addchdir(&actions, setup.anomaly.c_str());
        posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP);
        posix_spawnattr_setpgroup(&attr, 0);
        const int spawned = chdir_result != 0 ? chdir_result
            : posix_spawn(&pid, argv[0], &actions, &attr, argv.data(), envp.data());
        if (chdir_result != 0)
            error = "Could not use the Anomaly folder as the working directory.";
        else if (spawned != 0)
            error = std::string("Could not open the editor: ") + std::strerror(spawned);
    }
    if (attr_ready)
        posix_spawnattr_destroy(&attr);
    if (actions_ready)
        posix_spawn_file_actions_destroy(&actions);
    if (!error.empty()) {
        std::fprintf(stderr, "anomaly editors: %s\n", error.c_str());
        self.hubStatus.textColor = NSColor.systemRedColor;
        self.hubStatus.stringValue = Ns(error);
        return;
    }
    self.hubStatus.textColor = NSColor.secondaryLabelColor;
    self.hubStatus.stringValue = [NSString stringWithFormat:@"Opened %@.", title];
    [self watchChild:pid title:title];
}

- (void)applicationDidFinishLaunching:(NSNotification*)notification {
    self.childSources = [NSMutableArray new];
    self.anomalyFolder = PrefString(CFSTR("AnomalyFolder"));
    self.projectFolder = PrefString(CFSTR("ProjectFolder"));

    NSMenu* bar = [NSMenu new];
    NSMenuItem* appItem = [NSMenuItem new];
    [bar addItem:appItem];
    NSMenu* appMenu = [[NSMenu alloc] initWithTitle:@"Anomaly Editors"];
    [appMenu addItemWithTitle:@"Quit Anomaly Editors" action:@selector(terminate:) keyEquivalent:@"q"];
    appItem.submenu = appMenu;
    NSApp.mainMenu = bar;

    self.window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 700, 560)
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable
        backing:NSBackingStoreBuffered defer:NO];
    self.window.releasedWhenClosed = NO;
    self.window.delegate = self;
    self.window.title = @"Anomaly Editors";
    if ([self currentReport].ready())
        [self showHub];
    else
        [self showSetup];
    [self.window center];
    [self.window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)sender {
    return YES;
}

@end

int main(int argc, const char* argv[]) {
    (void)argc;
    (void)argv;
    @autoreleasepool {
        [NSApplication sharedApplication];
        EditorController* controller = [EditorController new];
        NSApp.delegate = controller;
        NSApp.activationPolicy = NSApplicationActivationPolicyRegular;
        [NSApp run];
    }
    return 0;
}
