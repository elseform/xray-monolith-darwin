#pragma once
// native port item 5: Darwin texture-load timing. Loader stages add elapsed time from any thread;
// frame-time captures read per-frame deltas (tex_* columns). Relaxed atomics: totals only.
#include <atomic>
#include <chrono>
#include <cstdint>

namespace xr_texload
{
enum Stage { Read, Info, Parse, Mips, Create, BindWait, StageCount };
struct Counters
{
    std::atomic<uint64_t> ns[StageCount] = {};
    std::atomic<uint64_t> loads{0}, bindWaits{0};
};
inline Counters counters;

inline uint64_t now_ns()
{
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

// Adds the scope's elapsed time to `stage`.
class Scope
{
public:
    explicit Scope(Stage stage) : stage_(stage), start_(now_ns()) {}
    ~Scope() { counters.ns[stage_].fetch_add(now_ns() - start_, std::memory_order_relaxed); }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
private:
    Stage stage_;
    uint64_t start_;
};

struct Snapshot
{
    uint64_t ns[StageCount] = {};
    uint64_t loads = 0, bindWaits = 0;
};
inline Snapshot snapshot()
{
    Snapshot s;
    for (int i = 0; i < StageCount; ++i) s.ns[i] = counters.ns[i].load(std::memory_order_relaxed);
    s.loads = counters.loads.load(std::memory_order_relaxed);
    s.bindWaits = counters.bindWaits.load(std::memory_order_relaxed);
    return s;
}
} // namespace xr_texload
