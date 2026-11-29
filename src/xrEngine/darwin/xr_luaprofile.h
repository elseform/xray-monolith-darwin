#pragma once
// native port: Lua profile capture of the game script state (Darwin).
//
// Free of engine dependencies (LuaJIT and the standard library only) so the native tests can run it.
// Nothing runs unless a capture is started; when stopped, the profiler timer and the allocator wrapper
// are removed, so the game pays nothing.
//
// Sampling: LuaJIT's profiler (luaJIT_profile_start) with the wall-clock timer thread of the vendored
// LuaJIT (see luajit-2.1/VENDOR.md). Each callback receives the timer ticks since the last callback and
// the VM state of the first tick: I/N/J Lua (interpreted, compiled, trace exit), C (C function called
// from Lua), G (garbage collector), H (host outside any Lua call; the stack is then the next Lua entry
// and is not attributed).
//
// Allocation tracking: the state's allocator is wrapped during a capture. Bytes allocated since the
// previous sample are attributed to the next sample's stack; every alloc_sample_bytes an extra untimed
// sample is requested so the attribution stays close to the allocating code.
//
// Frames: frame() is called once per engine frame at the frame boundary; row k covers the interval that
// ends at boundary k, the same interval as row k of a frame-time capture started on the same frame.
//
// Files (base path + suffix): _frames.csv (self-describing header and one row per frame), _samples.csv
// (one row per callback), _stacks.csv (per stack totals), .folded (time, flamegraph input),
// _alloc.folded (allocated bytes), _lines.csv (per current line). While recording, all files are
// rewritten every checkpoint_s seconds with `# partial=1`.

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

struct lua_State;

namespace xr_luaprofile
{
struct Config
{
    std::string base_path;       // files are written as base_path + suffix
    double duration_s = 60.0;
    double checkpoint_s = 60.0;  // 0 disables checkpoints
    int interval_ms = 2;         // timer interval, 1..100
    bool track_alloc = true;
    size_t alloc_sample_bytes = 256 * 1024;
    std::string context;         // '#' comment lines for the header
    std::string context_columns; // extra _frames.csv columns, comma separated, filled by frame()
};

class Capture
{
public:
    using Clock = std::function<double()>; // monotonic seconds
    using Sink = std::function<bool(const std::string& path, const std::string& content)>;
    using Symbolizer = std::function<std::string(uintptr_t address)>; // C function name, may be empty

    Capture(Clock clock, Sink sink, Symbolizer symbolizer = nullptr);
    ~Capture();

    bool active() const { return L_ != nullptr; }
    bool owns(lua_State* L) const { return L_ && L_ == L; }
    lua_State* state() const { return L_; }
    unsigned frames() const { return frame_index_; }
    bool write_succeeded() const { return write_ok_; }
    // Lock-free check for the engine's GC timing (any thread).
    bool recording() const { return recording_.load(std::memory_order_relaxed); }

    // Main thread, at a frame boundary while no other thread runs Lua. False if already active.
    bool start(lua_State* L, const Config& config);
    // Main thread, at each frame boundary: closes the interval since the previous boundary, writes a
    // checkpoint when due and ends the capture once duration_s has passed. `lua_kb` is the heap size;
    // `context` holds the values of Config::context_columns for this frame, without a leading comma.
    void frame(unsigned engine_frame, int lua_kb, const char* context = nullptr);
    // Main thread: stops sampling, restores the allocator and writes the files. No effect when inactive.
    void stop(const char* reason);
    // Any thread: time spent in lua_gc steps (kind 0 main step, 1 parallel step).
    void note_gc(int kind, double us);

private:
    struct StackStats
    {
        std::string stack;
        uint64_t ticks_lua = 0, ticks_c = 0, ticks_gc = 0;
        uint64_t alloc_bytes = 0, alloc_samples = 0;
    };
    struct LineStats
    {
        uint64_t ticks = 0, alloc_bytes = 0;
    };
    struct SampleRow
    {
        uint32_t frame;
        char vmstate;
        uint32_t ticks;
        uint32_t stack_id; // UINT32_MAX: not attributed (H)
        uint64_t alloc_bytes;
    };

    static void profile_callback(void* data, lua_State* L, int samples, int vmstate);
    static void* alloc_wrapper(void* ud, void* ptr, size_t osize, size_t nsize);
    void on_sample(lua_State* L, int ticks, int vmstate);
    void on_alloc(size_t bytes);
    uint32_t stack_id(const std::string& stack);
    std::string symbolize(const std::string& stack);
    void write(bool partial);

    Clock clock_;
    Sink sink_;
    Symbolizer symbolizer_;
    Config config_;
    lua_State* L_ = nullptr;
    void* orig_alloc_ = nullptr; // lua_Alloc
    void* orig_ud_ = nullptr;
    std::atomic<bool> recording_{false};
    const char* ended_ = nullptr;
    bool write_ok_ = false;

    double start_ = 0.0, last_ = 0.0, last_checkpoint_ = 0.0;
    unsigned frame_index_ = 0;
    unsigned first_engine_frame_ = 0;
    std::atomic<uint32_t> current_frame_{0};

    // Per-frame accumulators (any thread).
    std::atomic<uint64_t> f_ticks_lua_{0}, f_ticks_gc_{0}, f_ticks_host_{0};
    std::atomic<uint64_t> f_alloc_bytes_{0}, f_alloc_count_{0};
    std::atomic<uint64_t> f_gc_main_us_{0}, f_gc_par_us_{0}, f_gc_par_calls_{0};
    // Allocation attribution.
    std::atomic<uint64_t> pending_alloc_{0};
    std::atomic<uint64_t> since_request_{0};

    std::mutex mutex_; // guards everything below
    std::unordered_map<std::string, uint32_t> stack_ids_;
    std::vector<StackStats> stacks_;
    std::unordered_map<std::string, LineStats> lines_;
    std::vector<SampleRow> samples_;
    uint64_t total_ticks_[4] = {}; // lua, c, gc, host
    uint64_t total_alloc_bytes_ = 0, total_alloc_count_ = 0, unattributed_alloc_ = 0;
    std::string frames_csv_;
    std::unordered_map<std::string, std::string> symbols_;
};
} // namespace xr_luaprofile
