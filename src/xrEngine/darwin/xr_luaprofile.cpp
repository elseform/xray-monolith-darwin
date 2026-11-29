// native port: Lua profile capture of the game script state. See xr_luaprofile.h.
#include "xr_luaprofile.h"

#include <lua.hpp>
#include <luajit.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// Vendored LuaJIT addition (luajit-2.1/VENDOR.md): one untimed sample at the next instruction boundary.
extern "C" void luaJIT_profile_request(lua_State* L);

namespace xr_luaprofile
{
namespace
{
// One capture per process, like LuaJIT's profiler. The original allocator stays readable after a stop, so
// a call that entered the wrapper just before the swap back still reaches it.
std::atomic<Capture*> s_capture{nullptr};
std::atomic<lua_Alloc> s_orig_alloc{nullptr};
thread_local bool t_in_callback = false;

constexpr uint32_t kNoStack = UINT32_MAX;

void append_csv_field(std::string& out, const std::string& text)
{
    out += '"';
    for (char c : text)
    {
        if (c == '"')
            out += '"';
        out += c;
    }
    out += '"';
}
} // namespace

Capture::Capture(Clock clock, Sink sink, Symbolizer symbolizer)
    : clock_(std::move(clock)), sink_(std::move(sink)), symbolizer_(std::move(symbolizer))
{
}

Capture::~Capture()
{
    if (active())
        stop("destroyed");
}

bool Capture::start(lua_State* L, const Config& config)
{
    if (L_ || !L)
        return false;
    Capture* expected = nullptr;
    if (!s_capture.compare_exchange_strong(expected, this))
        return false;
    config_ = config;
    config_.interval_ms = std::clamp(config_.interval_ms, 1, 100);
    L_ = L;
    ended_ = nullptr;
    write_ok_ = false;
    frame_index_ = 0;
    first_engine_frame_ = 0;
    current_frame_ = 0;
    for (auto* counter : {&f_ticks_lua_, &f_ticks_gc_, &f_ticks_host_, &f_alloc_bytes_, &f_alloc_count_, &f_gc_main_us_,
                          &f_gc_par_us_, &f_gc_par_calls_, &pending_alloc_, &since_request_})
        counter->store(0);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stack_ids_.clear();
        stacks_.clear();
        lines_.clear();
        samples_.clear();
        std::fill(std::begin(total_ticks_), std::end(total_ticks_), 0);
        total_alloc_bytes_ = total_alloc_count_ = unattributed_alloc_ = 0;
        frames_csv_.clear();
    }
    start_ = last_ = last_checkpoint_ = clock_();

    if (config_.track_alloc)
    {
        void* ud = nullptr;
        lua_Alloc f = lua_getallocf(L, &ud);
        orig_alloc_ = reinterpret_cast<void*>(f);
        orig_ud_ = ud;
        s_orig_alloc = f;
        lua_setallocf(L, &Capture::alloc_wrapper, ud);
    }
    char mode[16];
    std::snprintf(mode, sizeof(mode), "i%d", config_.interval_ms);
    luaJIT_profile_start(L, mode, &Capture::profile_callback, this);
    recording_ = true;
    return true;
}

void Capture::stop(const char* reason)
{
    if (!L_)
        return;
    recording_ = false;
    luaJIT_profile_stop(L_);
    if (config_.track_alloc)
    {
        void* ud = nullptr;
        if (lua_getallocf(L_, &ud) == &Capture::alloc_wrapper)
            lua_setallocf(L_, reinterpret_cast<lua_Alloc>(orig_alloc_), orig_ud_);
    }
    ended_ = reason;
    write(false);
    L_ = nullptr;
    s_capture = nullptr;
}

void Capture::frame(unsigned engine_frame, int lua_kb, const char* context)
{
    if (!L_)
        return;
    const double now = clock_();
    if (frame_index_ == 0)
        first_engine_frame_ = engine_frame;
    char row[256];
    std::snprintf(row, sizeof(row), "%u,%u,%.3f,%.3f,%d,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu", frame_index_,
                  engine_frame, (now - start_) * 1000.0, (now - last_) * 1000.0, lua_kb,
                  (unsigned long long)f_ticks_lua_.exchange(0), (unsigned long long)f_ticks_gc_.exchange(0),
                  (unsigned long long)f_ticks_host_.exchange(0), (unsigned long long)f_alloc_bytes_.exchange(0),
                  (unsigned long long)f_alloc_count_.exchange(0), (unsigned long long)f_gc_main_us_.exchange(0),
                  (unsigned long long)f_gc_par_us_.exchange(0), (unsigned long long)f_gc_par_calls_.exchange(0));
    std::string line = row;
    if (!config_.context_columns.empty())
        line += std::string(",") + (context ? context : "");
    line += '\n';
    {
        std::lock_guard<std::mutex> lock(mutex_);
        frames_csv_ += line;
    }
    last_ = now;
    ++frame_index_;
    current_frame_ = frame_index_; // samples from now on belong to the next row
    if (now - start_ >= config_.duration_s)
    {
        stop("duration");
        return;
    }
    if (config_.checkpoint_s > 0.0 && now - last_checkpoint_ >= config_.checkpoint_s)
    {
        last_checkpoint_ = now;
        write(true);
    }
}

void Capture::note_gc(int kind, double us)
{
    if (!recording())
        return;
    const uint64_t value = us > 0.0 ? uint64_t(us + 0.5) : 0;
    if (kind == 0)
        f_gc_main_us_ += value;
    else
    {
        f_gc_par_us_ += value;
        ++f_gc_par_calls_;
    }
}

void Capture::profile_callback(void* data, lua_State* L, int samples, int vmstate)
{
    static_cast<Capture*>(data)->on_sample(L, samples, vmstate);
}

void* Capture::alloc_wrapper(void* ud, void* ptr, size_t osize, size_t nsize)
{
    void* result = s_orig_alloc.load(std::memory_order_relaxed)(ud, ptr, osize, nsize);
    if (nsize && result && !t_in_callback)
    {
        const size_t grown = ptr ? (nsize > osize ? nsize - osize : 0) : nsize;
        if (grown)
            if (Capture* capture = s_capture.load(std::memory_order_relaxed))
                capture->on_alloc(grown);
    }
    return result;
}

void Capture::on_alloc(size_t bytes)
{
    f_alloc_bytes_ += bytes;
    ++f_alloc_count_;
    pending_alloc_ += bytes;
    if (since_request_.fetch_add(bytes) + bytes >= config_.alloc_sample_bytes)
    {
        since_request_ = 0;
        if (L_)
            luaJIT_profile_request(L_);
    }
}

void Capture::on_sample(lua_State* L, int ticks, int vmstate)
{
    t_in_callback = true; // the stack dumps below allocate through the wrapped allocator
    const uint64_t alloc = pending_alloc_.exchange(0);
    const uint32_t frame = current_frame_.load(std::memory_order_relaxed);
    const char state = char(vmstate);
    if (state == 'H')
    {
        f_ticks_host_ += uint64_t(ticks);
        std::lock_guard<std::mutex> lock(mutex_);
        total_ticks_[3] += uint64_t(ticks);
        unattributed_alloc_ += alloc;
        total_alloc_bytes_ += alloc;
        samples_.push_back({frame, state, uint32_t(ticks), kNoStack, alloc});
        t_in_callback = false;
        return;
    }
    size_t len = 0;
    const char* text = luaJIT_profile_dumpstack(L, "pFZ;", -64, &len);
    std::string stack(text, len);
    text = luaJIT_profile_dumpstack(L, "pl", 1, &len);
    std::string line(text, len);
    if (state == 'C')
        stack += ";[C]";
    else if (state == 'G')
        stack = "[gc];" + stack;
    if (state == 'G')
        f_ticks_gc_ += uint64_t(ticks);
    else
        f_ticks_lua_ += uint64_t(ticks);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const uint32_t id = stack_id(stack);
        StackStats& stats = stacks_[id];
        if (state == 'G')
            stats.ticks_gc += uint64_t(ticks), total_ticks_[2] += uint64_t(ticks);
        else if (state == 'C')
            stats.ticks_c += uint64_t(ticks), total_ticks_[1] += uint64_t(ticks);
        else
            stats.ticks_lua += uint64_t(ticks), total_ticks_[0] += uint64_t(ticks);
        if (alloc)
        {
            stats.alloc_bytes += alloc;
            ++stats.alloc_samples;
            total_alloc_bytes_ += alloc;
        }
        LineStats& line_stats = lines_[line];
        line_stats.ticks += uint64_t(ticks);
        line_stats.alloc_bytes += alloc;
        samples_.push_back({frame, state, uint32_t(ticks), id, alloc});
    }
    t_in_callback = false;
}

uint32_t Capture::stack_id(const std::string& stack)
{
    auto it = stack_ids_.find(stack);
    if (it != stack_ids_.end())
        return it->second;
    const uint32_t id = uint32_t(stacks_.size());
    stack_ids_.emplace(stack, id);
    stacks_.push_back(StackStats{stack});
    return id;
}

// Replaces "@0x..." C function addresses with symbol names where the symbolizer knows them; the
// address stays when it does not (header carries the image slide for offline symbolization).
std::string Capture::symbolize(const std::string& stack)
{
    if (!symbolizer_ || stack.find('@') == std::string::npos)
        return stack;
    std::string out;
    out.reserve(stack.size());
    size_t pos = 0;
    while (pos < stack.size())
    {
        const size_t at = stack.find("@0x", pos);
        if (at == std::string::npos)
        {
            out.append(stack, pos, std::string::npos);
            break;
        }
        out.append(stack, pos, at - pos);
        size_t end = at + 3;
        while (end < stack.size() && std::isxdigit(static_cast<unsigned char>(stack[end])))
            ++end;
        const std::string token = stack.substr(at, end - at);
        auto it = symbols_.find(token);
        if (it == symbols_.end())
        {
            std::string name = symbolizer_(uintptr_t(std::strtoull(token.c_str() + 1, nullptr, 16)));
            std::replace(name.begin(), name.end(), ';', ',');
            it = symbols_.emplace(token, name.empty() ? token : "C:" + name + token).first;
        }
        out += it->second;
        pos = end;
    }
    return out;
}

void Capture::write(bool partial)
{
    if (!sink_)
        return;
    const double now = clock_();
    std::lock_guard<std::mutex> lock(mutex_);
    std::string header = config_.context_columns.empty() ? "# luaprofile v1\n" : "# luaprofile v2\n";
    char line[512];
    std::snprintf(line, sizeof(line),
                  "# interval_ms=%d duration_s=%.3f track_alloc=%d alloc_sample_bytes=%zu first_engine_frame=%u\n",
                  config_.interval_ms, config_.duration_s, config_.track_alloc ? 1 : 0, config_.alloc_sample_bytes,
                  first_engine_frame_);
    header += line;
    header += config_.context;
    if (!config_.context.empty() && config_.context.back() != '\n')
        header += '\n';
    std::string footer;
    std::snprintf(line, sizeof(line),
                  "# frames=%u\n# wall_s=%.3f\n# ticks_lua=%llu ticks_c=%llu ticks_gc=%llu ticks_host=%llu\n"
                  "# alloc_bytes=%llu alloc_unattributed_bytes=%llu stacks=%zu callbacks=%zu\n",
                  frame_index_, now - start_, (unsigned long long)total_ticks_[0], (unsigned long long)total_ticks_[1],
                  (unsigned long long)total_ticks_[2], (unsigned long long)total_ticks_[3],
                  (unsigned long long)total_alloc_bytes_, (unsigned long long)unattributed_alloc_, stacks_.size(),
                  samples_.size());
    footer += line;
    if (partial)
        footer += "# partial=1\n";
    else if (ended_)
        footer += std::string("# ended=") + ended_ + "\n";

    const std::string& base = config_.base_path;
    bool ok = true;

    std::string frames = header;
    frames += "# columns: frame,engine_frame,t_ms,dt_ms,lua_kb,ticks_lua,ticks_gc,ticks_host,alloc_bytes,alloc_count,"
              "gc_main_us,gc_parallel_us,gc_parallel_calls";
    if (!config_.context_columns.empty())
        frames += "," + config_.context_columns;
    frames += "\n";
    frames += "# frame k covers the interval ending at frame boundary k (row k of a frame-time capture started "
              "together)\n";
    frames += frames_csv_;
    frames += footer;
    ok &= sink_(base + "_frames.csv", frames);

    std::string samples = "# luaprofile v1 samples (stack ids: _stacks.csv; vmstate I/N/J Lua, C C function, "
                          "G GC, H host outside Lua)\n# columns: frame,vmstate,ticks,alloc_bytes,stack_id\n";
    samples.reserve(samples.size() + samples_.size() * 24);
    for (const SampleRow& row : samples_)
    {
        std::snprintf(line, sizeof(line), "%u,%c,%u,%llu,%s\n", row.frame, row.vmstate ? row.vmstate : '?', row.ticks,
                      (unsigned long long)row.alloc_bytes,
                      row.stack_id == kNoStack ? "" : std::to_string(row.stack_id).c_str());
        samples += line;
    }
    samples += footer;
    ok &= sink_(base + "_samples.csv", samples);

    std::string stacks = "# luaprofile v1 stacks (root first; ticks are timer intervals)\n"
                         "# columns: stack_id,ticks_lua,ticks_c,ticks_gc,alloc_bytes,alloc_samples,stack\n";
    std::string folded, alloc_folded;
    for (size_t id = 0; id < stacks_.size(); ++id)
    {
        const StackStats& s = stacks_[id];
        const std::string named = symbolize(s.stack);
        std::snprintf(line, sizeof(line), "%zu,%llu,%llu,%llu,%llu,%llu,", id, (unsigned long long)s.ticks_lua,
                      (unsigned long long)s.ticks_c, (unsigned long long)s.ticks_gc,
                      (unsigned long long)s.alloc_bytes, (unsigned long long)s.alloc_samples);
        stacks += line;
        append_csv_field(stacks, named);
        stacks += '\n';
        const uint64_t ticks = s.ticks_lua + s.ticks_c + s.ticks_gc;
        if (ticks)
            folded += named + " " + std::to_string(ticks) + "\n";
        if (s.alloc_bytes)
            alloc_folded += named + " " + std::to_string(s.alloc_bytes) + "\n";
    }
    if (total_ticks_[3])
        folded += "[host] " + std::to_string(total_ticks_[3]) + "\n";
    if (unattributed_alloc_)
        alloc_folded += "[unattributed] " + std::to_string(unattributed_alloc_) + "\n";
    stacks += footer;
    ok &= sink_(base + "_stacks.csv", stacks);
    ok &= sink_(base + ".folded", folded);
    ok &= sink_(base + "_alloc.folded", alloc_folded);

    std::vector<std::pair<std::string, LineStats>> sorted(lines_.begin(), lines_.end());
    std::sort(sorted.begin(), sorted.end(),
              [](const auto& a, const auto& b) { return a.second.ticks > b.second.ticks; });
    std::string lines = "# luaprofile v1 current lines\n# columns: ticks,alloc_bytes,line\n";
    for (const auto& entry : sorted)
    {
        std::snprintf(line, sizeof(line), "%llu,%llu,", (unsigned long long)entry.second.ticks,
                      (unsigned long long)entry.second.alloc_bytes);
        lines += line;
        append_csv_field(lines, symbolize(entry.first));
        lines += '\n';
    }
    lines += footer;
    ok &= sink_(base + "_lines.csv", lines);
    write_ok_ = ok;
}
} // namespace xr_luaprofile
