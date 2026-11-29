// native port key-dump tool: opens a small window and prints, for every keyDown,
// keyUp and flagsChanged, NSEvent.keyCode (hex/decimal), the DIK the engine
// table produces and its display name, the characters, and the modifier flags.
// Use it to confirm xr_key_map_darwin.cpp on your own keyboards (ANSI, ISO,
// JIS, external, fn-row on/off).
//
// Build and run (from the repository root, after the usual cmake configure):
//   ninja -C build XRay.KeyDump && build/src/native_tests/XRay.KeyDump
// Or without CMake:
//   clang++ -std=c++17 -ObjC++ -fobjc-arc -framework Cocoa \
//     src/native_tests/key_dump.mm src/xrEngine/darwin/xr_key_map_darwin.cpp -o /tmp/XRay.KeyDump
// Click the window so it has focus, press keys; output goes to the terminal.
// Quit with Cmd+Q (the only key the tool leaves to the system) or close the window.
#import <Cocoa/Cocoa.h>
#include <cstdio>
#include "../xrEngine/darwin/xr_key_map_darwin.h"

// Device-dependent modifier bits (IOKit/hidsystem/IOLLEvent.h NX_DEVICE*).
static const NSUInteger kLCtl = 0x0001, kLShift = 0x0002, kRShift = 0x0004, kLCmd = 0x0008,
	kRCmd = 0x0010, kLAlt = 0x0020, kRAlt = 0x0040, kRCtl = 0x2000;

static NSString* FlagString(NSEventModifierFlags f)
{
	NSMutableString* s = [NSMutableString string];
	if (f & NSEventModifierFlagShift) [s appendString:@"shift "];
	if (f & NSEventModifierFlagControl) [s appendString:@"control "];
	if (f & NSEventModifierFlagOption) [s appendString:@"option "];
	if (f & NSEventModifierFlagCommand) [s appendString:@"command "];
	if (f & NSEventModifierFlagCapsLock) [s appendString:@"capslock "];
	if (f & NSEventModifierFlagFunction) [s appendString:@"fn "];
	if (f & NSEventModifierFlagNumericPad) [s appendString:@"keypad "];
	return s.length ? s : @"-";
}

static void Report(const char* kind, NSEvent* e, const char* extra)
{
	unsigned vk = e.keyCode;
	int dik = xr_vk_to_dik(vk);
	const char* name = dik ? xr_dik_name(dik) : nullptr;
	NSString* raw = e.type == NSEventTypeFlagsChanged ? @"" : e.characters;
	// Show control characters (Esc, Return, Tab) as \x escapes so they do not
	// move the terminal cursor.
	NSMutableString* chars = [NSMutableString string];
	for (NSUInteger i = 0; i < raw.length; ++i)
	{
		unichar c = [raw characterAtIndex:i];
		if (c < 0x20 || c == 0x7F)
			[chars appendFormat:@"\\x%02X", (unsigned)c];
		else
			[chars appendFormat:@"%C", c];
	}
	std::printf("%-5s keyCode=0x%02X (%3u)  DIK=%s0x%02X  name=%-14s chars=\"%s\"  flags=%s%s\n",
		kind, vk, vk, dik ? "" : "(unmapped) ", dik, dik ? (name ? name : "?") : "-",
		chars.UTF8String ? chars.UTF8String : "", FlagString(e.modifierFlags).UTF8String, extra);
	std::fflush(stdout);
}

@interface KeyView : NSView
@end

@implementation KeyView
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)performKeyEquivalent:(NSEvent*)e
{
	// Let the system have Command combos (Cmd+Q etc.).
	return NO;
}
- (void)keyDown:(NSEvent*)e { Report("down", e, e.isARepeat ? "  (repeat)" : ""); }
- (void)keyUp:(NSEvent*)e { Report("up", e, ""); }
- (void)flagsChanged:(NSEvent*)e
{
	NSUInteger raw = e.modifierFlags;
	NSUInteger mask = 0;
	switch (e.keyCode)
	{
	case 0x3B: mask = kLCtl; break;
	case 0x3E: mask = kRCtl; break;
	case 0x38: mask = kLShift; break;
	case 0x3C: mask = kRShift; break;
	case 0x37: mask = kLCmd; break;
	case 0x36: mask = kRCmd; break;
	case 0x3A: mask = kLAlt; break;
	case 0x3D: mask = kRAlt; break;
	case 0x39: mask = NSEventModifierFlagCapsLock; break;
	case 0x3F: mask = NSEventModifierFlagFunction; break;
	}
	const char* state = mask ? ((raw & mask) ? "  (pressed)" : "  (released)") : "";
	Report("flags", e, state);
}
- (void)drawRect:(NSRect)r
{
	NSString* t = @"Press keys; see the terminal.";
	[t drawAtPoint:NSMakePoint(12, r.size.height / 2) withAttributes:nil];
}
@end

@interface AppDel : NSObject <NSApplicationDelegate>
@end
@implementation AppDel
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)a { return YES; }
@end

int main()
{
	@autoreleasepool
	{
		NSApplication* app = [NSApplication sharedApplication];
		[app setActivationPolicy:NSApplicationActivationPolicyRegular];
		AppDel* del = [AppDel new];
		app.delegate = del;

		NSMenu* bar = [NSMenu new];
		NSMenuItem* appItem = [NSMenuItem new];
		[bar addItem:appItem];
		NSMenu* appMenu = [NSMenu new];
		[appMenu addItemWithTitle:@"Quit" action:@selector(terminate:) keyEquivalent:@"q"];
		appItem.submenu = appMenu;
		app.mainMenu = bar;

		NSWindow* win = [[NSWindow alloc] initWithContentRect:NSMakeRect(200, 200, 360, 120)
			styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
			backing:NSBackingStoreBuffered defer:NO];
		win.title = @"XRay.KeyDump";
		KeyView* v = [[KeyView alloc] initWithFrame:win.contentView.bounds];
		win.contentView = v;
		[win makeFirstResponder:v];
		[win makeKeyAndOrderFront:nil];
		[app activateIgnoringOtherApps:YES];
		[app run];
	}
	return 0;
}
