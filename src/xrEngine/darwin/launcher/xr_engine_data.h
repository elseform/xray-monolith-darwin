#pragma once
#import <Cocoa/Cocoa.h>

// All filesystem operations run independently of UI. Explicit paths support disposable fixtures.
class EngineDataService
{
public:
    static NSString* issue(NSString* fsgame, NSString* manifestPath = nil);
    static bool has_pending_recovery(NSString* fsgame);
    static bool is_first_install(NSString* fsgame, NSString* manifestPath = nil);
    static NSString* backup_path(NSString* fsgame);
    static NSDictionary* install(NSString* fsgame, NSString* backup, NSString* manifestPath = nil,
        void (^progress)(NSString*) = nil, void (^checkpoint)(NSString*) = nil);
    static NSDictionary* recover(NSString* fsgame);
    // Non-UI recovery + EngineDB installation for inline progress consumers (e.g. Setup).
    static NSDictionary* prepare_inline(NSString* fsgame, NSString* manifestPath = nil,
        void (^progress)(NSString*) = nil);
    // Main-thread consent/progress UI; returns only after the worker has completed.
    static bool prepare(NSString* fsgame, NSString* manifestPath = nil);
};
NSDictionary* xr_installation_work(NSString* title, NSDictionary* (^work)(void (^report)(NSString*)));
