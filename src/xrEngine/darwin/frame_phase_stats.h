#pragma once
// native port item 2: Darwin frame-phase timing. The main thread and GameThread add elapsed time per
// phase; frame-time captures read per-frame deltas (phase_* columns). Relaxed atomics: totals only.
#include <atomic>
#include <chrono>
#include <cstdint>

namespace xr_framephase
{
// PreRender: main-thread work from frame start to render (seqParallelBeforRender, FrameMove/seqFrame,
// particles, matrices, bones when not threaded). Render: the RenderTOTAL_Real region. Game: the
// GameThread task (HUD, sounds, scheduler, seqParallel, seqFrameMT) on its worker. Wait: main-thread
// time in secondary_tasks.wait() after render.
enum Phase { PreRender, Render, Game, Wait, PhaseCount };
inline std::atomic<uint64_t> counters[PhaseCount] = {};

inline uint64_t now_ns()
{
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

inline void add(Phase phase, uint64_t start_ns)
{
    counters[phase].fetch_add(now_ns() - start_ns, std::memory_order_relaxed);
}

// Adds the scope's elapsed time to `phase`.
class Scope
{
public:
    explicit Scope(Phase phase) : phase_(phase), start_(now_ns()) {}
    ~Scope() { add(phase_, start_); }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
private:
    Phase phase_;
    uint64_t start_;
};

struct Snapshot
{
    uint64_t ns[PhaseCount] = {};
};
inline Snapshot snapshot()
{
    Snapshot s;
    for (int i = 0; i < PhaseCount; ++i) s.ns[i] = counters[i].load(std::memory_order_relaxed);
    return s;
}
} // namespace xr_framephase
