#pragma once
// Opt-in per-frame time recorder (native port benchmark route).
//
// Header-only and free of engine dependencies so the production logic can be unit tested.
// Nothing is recorded unless a log path is configured; while recording, no file I/O happens:
// rows are buffered in memory and written once when the window ends.
//
// Window: frames are ignored until the world is ready, then `warmup_s` seconds are skipped,
// then `duration_s` seconds are recorded. A level load inside the window ends it early
// (`# ended=world_left`), keeping what was recorded. The CSV holds one row per rendered frame:
//   frame,t_ms,dt_ms,paused,menu (v1); optional footprint_mb,device_frame appended in v2;
//   v3 appends the caller's extra columns after those (Darwin: texture-load timings)
// preceded by `#` comment lines (format, caller-supplied context, level-load timings) and followed
// by a footer (`# frames=`, `# wall_s=`, `# cpu_s=`).
//
// Load timings (not part of the window): `on_load_begin`/`on_load_end` bracket the outermost
// level load and the first ready frame marks the end of precaching. The header carries
// `load_s` (begin to end), `precache_s` (end to first ready frame) and `load_to_ready_s`, each only
// when both of its ends were seen before the window started.
//
// Starting: the engine records only on request (Darwin menu Start or the console command d_frametime),
// without a warm-up, for d_frametime_length seconds into `<logs>/frametime_<epoch>.csv`; Stop ends it
// early and writes what was recorded (`# ended=stopped`). While recording, the CSV so far is rewritten
// every `checkpoint_s` seconds, so a crash loses at most one interval; such a file ends with `# partial=1`.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <utility>

namespace xr_frametime
{
struct Config
{
    std::string path; // empty: disabled; "auto": caller resolves a default file name
    double warmup_s = 10.0;
    double duration_s = 60.0;
    bool memory_column = false; // Darwin captures opt in; -1 means unavailable
    std::string extra_columns;  // with memory_column: ",name,..." appended per row from on_frame's extra
    double checkpoint_s = 60.0; // while recording, rewrite the CSV so far this often; 0 disables

    bool enabled() const { return !path.empty(); }
    bool wants_auto_path() const { return path == "auto"; }
};

// Parses a positive number of seconds; anything else yields `fallback`.
inline double parse_seconds(const char* text, double fallback)
{
    if (!text || !*text)
        return fallback;
    char* end = nullptr;
    const double value = std::strtod(text, &end);
    if (end == text || *end != '\0' || !(value >= 0.0))
        return fallback;
    return value;
}

class Recorder
{
public:
    using Clock = std::function<double()>;               // monotonic seconds
    using CpuClock = std::function<double()>;            // process CPU seconds, negative if unknown
    using Sink = std::function<bool(const std::string&)>; // receives the complete CSV; true on success

    enum class State { Disabled, WaitingForWorld, Warmup, Recording, Done };

    Recorder(Config config, Clock clock, CpuClock cpu, Sink sink)
        : config_(std::move(config)), clock_(std::move(clock)), cpu_(std::move(cpu)), sink_(std::move(sink))
    {
        state_ = config_.enabled() ? State::WaitingForWorld : State::Disabled;
    }

    State state() const { return state_; }
    bool finished() const { return state_ == State::Done; }
    bool write_succeeded() const { return write_ok_; }
    unsigned frames_recorded() const { return frames_; }

    // Outermost level load: the timer restarts at every new load, so the figures describe the load that
    // led to the window. Ignored once the window has started or the recorder is off.
    void on_load_begin()
    {
        if (state_ != State::WaitingForWorld && state_ != State::Warmup)
            return;
        load_begin_ = clock_();
        load_end_ = -1.0;
        ready_ = -1.0;
        state_ = State::WaitingForWorld;
    }

    void on_load_end()
    {
        if ((state_ != State::WaitingForWorld && state_ != State::Warmup) || load_begin_ < 0.0)
            return;
        load_end_ = clock_();
    }

    // Ends a window that is being recorded (quit, shutdown) and writes what exists. No effect otherwise.
    void finish_now(const char* reason)
    {
        if (state_ != State::Recording)
            return;
        ended_reason_ = reason;
        finish(clock_());
    }

    // True from a request until its window is written or cancelled.
    bool active() const
    {
        return state_ == State::WaitingForWorld || state_ == State::Warmup || state_ == State::Recording;
    }

    // Stops a request (the in-game Stop): a window being recorded is written with what it has; a request
    // still waiting for the world is dropped without a file.
    void stop(const char* reason)
    {
        if (state_ == State::Recording)
            finish_now(reason);
        else if (active())
            state_ = State::Disabled;
    }

    // Starts a new window on request (the in-game button): replaces the configuration and sink, clears what
    // an earlier window recorded and waits for the world like a configured start. Returns false, changing
    // nothing, while a window is being recorded.
    bool request(Config config, Sink sink)
    {
        if (state_ == State::Recording)
            return false;
        config_ = std::move(config);
        sink_ = std::move(sink);
        buffer_.clear();
        frames_ = 0;
        write_ok_ = false;
        ended_reason_ = nullptr;
        load_begin_ = load_end_ = ready_ = -1.0;
        cpu_start_ = -1.0;
        state_ = State::WaitingForWorld;
        return true;
    }

    // Lines written under the format header, for example resolution; call before the window starts.
    void set_context(const std::string& comment_lines) { context_ = comment_lines; }

    // Call once per rendered frame. `world_ready` is true once a level is loaded and precaching is over.
    void on_frame(bool world_ready, bool paused, bool menu, double footprint_mb = -1.0, unsigned device_frame = 0,
                  const char* extra = nullptr)
    {
        if (state_ == State::Disabled || state_ == State::Done)
            return;
        const double now = clock_();
        if (!world_ready)
        {
            if (state_ == State::Recording)
            {
                ended_reason_ = "world_left"; // a level load began inside the window: keep what was recorded
                finish(now);
                return;
            }
            state_ = State::WaitingForWorld;
            return;
        }
        if (state_ == State::WaitingForWorld)
        {
            warmup_start_ = now;
            ready_ = now;
            state_ = State::Warmup;
        }
        if (state_ == State::Warmup)
        {
            if (now - warmup_start_ < config_.warmup_s)
                return;
            begin(now);
        }
        // Recording.
        char row[96];
        const double t = now - start_;
        const double dt = now - last_;
        std::snprintf(row, sizeof(row), "%u,%.3f,%.3f,%d,%d\n", frames_, t * 1000.0, dt * 1000.0, paused ? 1 : 0,
                      menu ? 1 : 0);
        if (config_.memory_column)
        {
            row[std::strlen(row) - 1] = '\0';
            buffer_ += row;
            std::snprintf(row, sizeof(row), ",%.3f,%u\n", footprint_mb, device_frame);
            if (!config_.extra_columns.empty() && extra)
            {
                row[std::strlen(row) - 1] = '\0';
                buffer_ += row;
                buffer_ += extra;
                std::snprintf(row, sizeof(row), "\n");
            }
        }
        buffer_ += row;
        last_ = now;
        ++frames_;
        if (t >= config_.duration_s)
        {
            finish(now);
            return;
        }
        if (config_.checkpoint_s > 0.0 && now - last_checkpoint_ >= config_.checkpoint_s)
        {
            last_checkpoint_ = now;
            if (sink_)
            {
                char tail[96];
                std::snprintf(tail, sizeof(tail), "# partial=1\n# frames=%u\n# wall_s=%.3f\n", frames_, t);
                sink_(buffer_ + tail);
            }
        }
    }

private:
    void begin(double now)
    {
        start_ = last_ = last_checkpoint_ = now;
        cpu_start_ = cpu_ ? cpu_() : -1.0;
        const bool extra = config_.memory_column && !config_.extra_columns.empty();
        buffer_ += extra ? "# frametime v3\n" : config_.memory_column ? "# frametime v2\n" : "# frametime v1\n";
        buffer_ += config_.memory_column ? "# columns: frame,t_ms,dt_ms,paused,menu,footprint_mb,device_frame"
                                        : "# columns: frame,t_ms,dt_ms,paused,menu";
        if (extra)
            buffer_ += config_.extra_columns;
        buffer_ += '\n';
        char line[96];
        std::snprintf(line, sizeof(line), "# warmup_s=%.3f duration_s=%.3f\n", config_.warmup_s, config_.duration_s);
        buffer_ += line;
        buffer_ += context_;
        if (!context_.empty() && context_.back() != '\n')
            buffer_ += '\n';
        append_load_timings();
        state_ = State::Recording;
    }

    void append_load_timings()
    {
        char line[160];
        line[0] = '\0';
        size_t used = 0;
        auto add = [&](const char* name, double value)
        {
            used += std::snprintf(line + used, sizeof(line) - used, "%s%s=%.3f", used ? " " : "# ", name, value);
        };
        if (load_begin_ >= 0.0 && load_end_ >= load_begin_)
            add("load_s", load_end_ - load_begin_);
        if (load_end_ >= 0.0 && ready_ >= load_end_)
            add("precache_s", ready_ - load_end_);
        if (load_begin_ >= 0.0 && ready_ >= load_begin_)
            add("load_to_ready_s", ready_ - load_begin_);
        if (used)
        {
            buffer_ += line;
            buffer_ += '\n';
        }
    }

    void finish(double now)
    {
        char line[96];
        // An early end (level load, quit) closes the window at the last recorded frame.
        const double end = ended_reason_ ? last_ : now;
        std::snprintf(line, sizeof(line), "# frames=%u\n# wall_s=%.3f\n", frames_, end - start_);
        buffer_ += line;
        if (ended_reason_)
        {
            buffer_ += "# ended=";
            buffer_ += ended_reason_;
            buffer_ += '\n';
        }
        const double cpu_end = cpu_ ? cpu_() : -1.0;
        if (cpu_start_ >= 0.0 && cpu_end >= 0.0)
        {
            std::snprintf(line, sizeof(line), "# cpu_s=%.3f\n", cpu_end - cpu_start_);
            buffer_ += line;
        }
        write_ok_ = sink_ ? sink_(buffer_) : false;
        buffer_.clear();
        buffer_.shrink_to_fit();
        state_ = State::Done;
    }

    Config config_;
    Clock clock_;
    CpuClock cpu_;
    Sink sink_;
    State state_ = State::Disabled;
    std::string context_;
    std::string buffer_;
    double warmup_start_ = 0.0;
    double load_begin_ = -1.0;
    double load_end_ = -1.0;
    double ready_ = -1.0;
    double start_ = 0.0;
    double last_ = 0.0;
    double cpu_start_ = -1.0;
    unsigned frames_ = 0;
    bool write_ok_ = false;
    const char* ended_reason_ = nullptr;
    double last_checkpoint_ = 0.0;
};
} // namespace xr_frametime
