#pragma once
#import <Cocoa/Cocoa.h>
#include "mo2_profile_document.h"
#include "../../../xrCore/darwin/mod_runtime.h"
#include "mod_update.h"
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <functional>

struct ModSessionService
{
    xr_mod::ProfileDocument document;
    std::atomic_bool cancel{false};
    bool busy = false;
    std::shared_ptr<std::atomic_bool> scanCancel;
    // Counts directory walks on every session. Play waits until they leave the mod trees.
    enum class ConflictScanKind { conflict, detail, overwrite };
    static void begin_conflict_scan(ConflictScanKind kind);
    static void end_conflict_scan(ConflictScanKind kind);
    void finish_conflict_scan();
    std::shared_ptr<xr_mod::ConflictInventory> inventory = std::make_shared<xr_mod::ConflictInventory>();
    // The first scan of a session replays file events. Later scans reuse that result.
    std::atomic<bool> listingsReconciled{false};
    std::atomic<bool> persistListCursor{false};
    std::atomic<uint64_t> listCursor{0};
    dispatch_source_t watcher = nil;
    unsigned discoveryGeneration = 0;
    ~ModSessionService();
    // Keep the profile lock through the UI snapshot update, as for ordinary edits.
    bool save(const std::function<bool()>& targetUnchanged,
              const std::function<void()>& didSave, std::string& error);
};
