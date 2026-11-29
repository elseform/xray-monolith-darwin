#pragma once
#ifndef MOD_OVERLAY_H_INCLUDED
#define MOD_OVERLAY_H_INCLUDED

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace xr_mod {

struct LayerCache;
// Serialized on scan workers. A zero total marks the merge after scanning.
using ModScanProgress = std::function<void(std::string_view name, size_t completed, size_t total)>;

// Case-insensitive runtime exclusions for loose paths and archive member names.
// Accepts either path separator and rejects matching components at any depth.
bool runtime_path_excluded(std::string_view path);

// Process-wide lookup counters for session profiling; recorded only while enabled.
struct OverlayStats {
    std::atomic<uint64_t> resolves{0};
    std::atomic<uint64_t> resolve_ns{0};
    std::atomic<uint64_t> overwrite_hits{0};
    std::atomic<uint64_t> cached{0};
    std::atomic<uint64_t> walked{0};
    std::atomic<uint64_t> missing{0};
    std::atomic<uint64_t> lists{0};
    std::atomic<uint64_t> list_ns{0};
    std::atomic<uint64_t> writes{0};
    std::atomic<uint64_t> index_build_ns{0};
    std::atomic<uint64_t> fs_init_ns{0};
    std::atomic<uint64_t> register_find_insert_ns{0};
    std::atomic<uint64_t> register_exist_ns{0};
    std::atomic<uint64_t> archive_open_ns{0};
    std::atomic<uint64_t> read_path_ns{0};
    std::atomic<uint64_t> read_path_calls{0};
    std::atomic<uint64_t> overwrite_lstat_ns{0};
    std::atomic<uint64_t> overwrite_lstat_calls{0};
};
OverlayStats& overlay_stats();
void set_overlay_stats_enabled(bool enabled);
bool overlay_stats_enabled();
void set_phase_stats_enabled(bool enabled);
bool phase_stats_enabled();

// Adds elapsed time when phase timers are enabled; free otherwise.
class PhaseTimer {
public:
    explicit PhaseTimer(std::atomic<uint64_t>* target)
        : target_(target && phase_stats_enabled() ? target : nullptr) {
        if (target_) start_ = std::chrono::steady_clock::now();
    }
    ~PhaseTimer() { stop(); }
    PhaseTimer(const PhaseTimer&) = delete;
    PhaseTimer& operator=(const PhaseTimer&) = delete;
    void stop() {
        if (!target_) return;
        const auto elapsed = std::chrono::steady_clock::now() - start_;
        target_->fetch_add(static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count()),
            std::memory_order_relaxed);
        target_ = nullptr;
    }
private:
    std::atomic<uint64_t>* target_;
    std::chrono::steady_clock::time_point start_{};
};

struct Entry {
    std::string name;
    std::string physical;
    bool directory;
    // Size and modification time from the launch scan; has_stat is false when not known.
    uint64_t size = 0;
    int64_t mtime = 0;
    bool has_stat = false;
};

class ModOverlay {
public:
    ModOverlay();
    ~ModOverlay();

    ModOverlay(const ModOverlay&) = default;
    ModOverlay& operator=(const ModOverlay&) = default;
    ModOverlay(ModOverlay&&) noexcept = default;
    ModOverlay& operator=(ModOverlay&&) noexcept = default;

    bool load_mo2(const std::string& instance, const std::string& profile, const std::string& game_root, std::string& error);
    // Editor projects: explicit layers above the base game, highest priority
    // first. `live_top` is probed live above them, like MO2 Overwrite.
    bool load_layers(const std::string& label, const std::vector<std::string>& layers,
        const std::string& live_top, const std::string& game_root, std::string& error);
    bool active() const;
    const std::string& profile() const;
    const std::string& instance() const;
    const std::string& game_root() const;
    // Excluded components resolve to an empty path, including base-game providers.
    std::string resolve(const std::string& path) const;
    // Game-relative '/' key: already lowercased, stripped of the root, and free of
    // '..' and excluded components. Overwrite is still probed. Physical spelling
    // comes from IndexEntry.rel. Root stripping, saves, live appdata and mixed
    // or escaped paths stay on resolve().
    std::string resolve_indexed(const std::string& key) const;
    std::string write_path(const std::string& path) const;
    bool manages(const std::string& path) const;
    // Recover the logical location of a physical working directory in a provider.
    std::string logical_directory(const std::string& physical) const;
    bool list(const std::string& directory, std::vector<Entry>& out) const;
    // Build the launch index before gameplay; overwrite and runner data stay live.
    // Returns the number of indexed directories.
    size_t prewarm(const ModScanProgress& progress = {}, const std::atomic_bool* cancel = nullptr) const;
    // Explicit mutation boundary: discard shared lookup/listing metadata, not configuration.
    void invalidate_cache() const;
    void clear();

private:
    void finish_layers();
    bool active_ = false;
    std::string instance_;
    std::string profile_;
    std::string game_root_;
    std::string overwrite_path_;
    bool overwrite_case_sensitive_ = false;
    std::vector<std::string> mod_paths_;
    std::vector<std::string> physical_directory_roots_;
    // Shared by copies: launch index of the immutable layers (mods, base game).
    std::shared_ptr<LayerCache> cache_;
};

} // namespace xr_mod

#endif // MOD_OVERLAY_H_INCLUDED
