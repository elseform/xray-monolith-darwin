#include "xr_mod_session_service.h"
#include <chrono>
#include <cstdio>

namespace {
std::mutex conflictScanMutex;
std::condition_variable conflictScanDone;
int conflictScans = 0;
int conflictHolders[3] = {};
std::chrono::steady_clock::time_point conflictHolderEnd[3];

int kind_index(ModSessionService::ConflictScanKind kind)
{
    return static_cast<int>(kind);
}
}

void ModSessionService::begin_conflict_scan(ConflictScanKind kind)
{
    std::lock_guard<std::mutex> lock(conflictScanMutex);
    ++conflictScans;
    ++conflictHolders[kind_index(kind)];
}

void ModSessionService::end_conflict_scan(ConflictScanKind kind)
{
    std::lock_guard<std::mutex> lock(conflictScanMutex);
    const int index = kind_index(kind);
    if (conflictHolders[index] > 0)
        --conflictHolders[index];
    conflictHolderEnd[index] = std::chrono::steady_clock::now();
    if (conflictScans > 0)
        --conflictScans;
    conflictScanDone.notify_all();
}

void ModSessionService::finish_conflict_scan()
{
    if (scanCancel)
        *scanCancel = true;
    const auto wait_start = std::chrono::steady_clock::now();
    int holders[3] = {};
    {
        std::lock_guard<std::mutex> snapshot(conflictScanMutex);
        for (int i = 0; i < 3; ++i) holders[i] = conflictHolders[i];
    }
    std::unique_lock<std::mutex> lock(conflictScanMutex);
    conflictScanDone.wait(lock, [] { return conflictScans == 0; });
    if (!xr_mod::phase_stats_enabled()) return;
    const double seconds = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - wait_start).count();
    auto remaining = [&](int index) {
        if (holders[index] <= 0) return 0.0;
        return std::chrono::duration<double>(conflictHolderEnd[index] - wait_start).count();
    };
    std::fprintf(stderr,
        "launcher: finish_conflict_scan wait %.3f s holders: conflict=%d (%.3f s) "
        "detail=%d (%.3f s) overwrite=%d (%.3f s)\n",
        seconds, holders[0], remaining(0), holders[1], remaining(1), holders[2], remaining(2));
}

ModSessionService::~ModSessionService()
{
    if (scanCancel)
        *scanCancel = true;
    if (watcher)
        dispatch_source_cancel(watcher);
}

bool ModSessionService::save(const std::function<bool()>& targetUnchanged,
                             const std::function<void()>& didSave, std::string& error)
{
    xr_mod::ProfileMutationLock guard(document, error);
    if (!guard.owns(document)) return false;
    if (!targetUnchanged())
    {
        error = "MO2 selection overrides changed externally. Reload before applying.";
        return false;
    }
    if (!document.unchanged(error)) return false;
    if (!document.save(error, &guard))
    {
        error += " Any completed mod folders remain installed but disabled/unlisted. Reload to recover.";
        return false;
    }
    didSave();
    guard.release();
    return true;
}
