// native port/native port: engine side of the Lua profile capture (see xr_luaprofile.h): Start/Stop requests from the Darwin
// menu and d_luaprofile, applied at the frame boundary (CRenderDevice::on_idle, before the frame's worker
// tasks run Lua), files in the logs folder as luaprofile_<epoch>_*, optional frame-time capture with the
// same epoch, and the lua_gc step timing the game reports while recording.
#include "stdafx.h"
#include "xr_luaprofile.h"
#include "xr_memory.h"

#include <lua.hpp>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <cxxabi.h>
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <string>

// Implemented in xrGame/darwin/luaprofile_game_darwin.cpp.
lua_State* luaprofile_game_state();
std::string luaprofile_game_context();
std::string luaprofile_game_level();
const char* luaprofile_frame_context_columns();
std::string luaprofile_game_frame_context();
// Implemented in device.cpp (native port).
bool frametime_capture_active();
bool frametime_start_capture(long long epoch, int length_s, std::string& message);
void frametime_toggle_capture(std::string& message);
void frametime_stop_capture(const char* reason);

// Seconds a single capture records (d_luaprofile_length) and the timer interval (d_luaprofile_interval).
int g_luaprofile_length_s = 60;
int g_luaprofile_interval_ms = 5;
// native port session: segment length in seconds (d_luaprofile_segment) and automatic start in every level
// (d_luaprofile_auto); both saved.
int g_luaprofile_segment_s = 600;
int g_luaprofile_auto = 0;

namespace
{
enum class Request { None, Start, Stop };

struct State
{
    std::atomic<Request> request{Request::None};
    bool request_frametime = false;
    bool paired_frametime = false; // the running capture started a frame-time capture
    long long epoch = 0;
    long long last_epoch = 0;
    bool context_logged = false;
} g;

double clock_seconds()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool file_sink(const std::string& path, const std::string& content)
{
    FILE* file = std::fopen(xr_native_path(path.c_str()), "wb");
    if (!file)
    {
        Msg("! LUAPROFILE: cannot open %s", path.c_str());
        return false;
    }
    const bool ok = std::fwrite(content.data(), 1, content.size(), file) == content.size();
    std::fclose(file);
    return ok;
}

std::string symbolize(uintptr_t address)
{
    Dl_info info{};
    if (!dladdr(reinterpret_cast<void*>(address), &info) || !info.dli_sname)
        return std::string();
    int status = 0;
    char* demangled = abi::__cxa_demangle(info.dli_sname, nullptr, nullptr, &status);
    std::string name = status == 0 && demangled ? demangled : info.dli_sname;
    std::free(demangled);
    if (name.size() > 240)
        name = name.substr(0, 240) + "...";
    return name;
}

xr_luaprofile::Capture& capture()
{
    static xr_luaprofile::Capture instance(clock_seconds, file_sink, symbolize);
    return instance;
}

std::string header_context(lua_State* L)
{
    std::string context;
    char line[1024];
    char exe[1024];
    uint32_t exe_size = sizeof(exe);
    if (_NSGetExecutablePath(exe, &exe_size) != 0)
        exe[0] = '\0';
    std::snprintf(line, sizeof(line), "# epoch=%lld build=%s %s exe=%s image_slide=0x%llx\n", g.epoch, __DATE__,
                  __TIME__, exe, (unsigned long long)_dyld_get_image_vmaddr_slide(0));
    context += line;
    std::snprintf(line, sizeof(line), "# lua_kb_at_start=%d paired_frametime=%s\n", lua_gc(L, LUA_GCCOUNT, 0),
                  g.paired_frametime ? ("frametime_" + std::to_string(g.epoch) + ".csv").c_str() : "none");
    context += line;
    context += luaprofile_game_context();
    return context;
}

void stop_capture(const char* reason)
{
    xr_luaprofile::Capture& c = capture();
    if (!c.active())
        return;
    const unsigned frames = c.frames();
    c.stop(reason);
    Msg("LUAPROFILE: %s after %u frames, files luaprofile_%lld_* %s", reason, frames, g.epoch,
        c.write_succeeded() ? "written" : "NOT fully written");
}
} // namespace

bool luaprofile_capture_active()
{
    const Request request = g.request.load();
    return request == Request::Start || (capture().active() && request != Request::Stop);
}

// Session (Darwin menu Start, d_luaprofile session, or d_luaprofile_auto 1): records ordinary play at
// d_luaprofile_interval until Stop or quit, as segments of d_luaprofile_segment seconds, each with a frame-time capture
// of the same epoch. A level change ends the current segment; the next one starts once the new level is ready.
// luaprofile_session_<epoch>.txt lists every segment with its level and files.
namespace
{
struct Session
{
    bool running = false;
    bool stop_requested = false;
    bool stopped_by_user = false; // no automatic start again in this launch
    long long epoch = 0;
    unsigned next = 0;
    std::string manifest;
} g_session;

void session_finish(const char* ended)
{
    if (!g_session.running)
        return;
    g_session.running = false;
    string_path dir;
    FS.update_path(dir, "$logs$", "");
    const std::string path = std::string(dir) + "luaprofile_session_" + std::to_string(g_session.epoch) + ".txt";
    file_sink(path, g_session.manifest + "# ended=" + ended + "\n");
    Msg("LUAPROFILE: session %s after %u segments, manifest %s", ended, g_session.next, path.c_str());
}

void session_begin()
{
    g_session = Session{};
    g_session.running = true;
    g_session.epoch = (long long)std::time(nullptr);
    g_session.manifest = "# luaprofile session v1\n# session_epoch=" + std::to_string(g_session.epoch) +
                         " interval_ms=" + std::to_string(g_luaprofile_interval_ms) + " segment_s=" +
                         std::to_string(g_luaprofile_segment_s) + "\n# columns: segment,epoch,level,files\n";
}
} // namespace

bool luaprofile_session_active()
{
    return g_session.running;
}

void luaprofile_toggle_session(std::string& message)
{
    if (g_session.running)
    {
        g_session.stop_requested = true;
        g_session.stopped_by_user = true;
        message = "Lua session stopping; files so far are written to the logs folder.";
        return;
    }
    if (luaprofile_capture_active() || frametime_capture_active())
    {
        message = "Stop the running Lua/frame-time capture before starting a session.";
        return;
    }
    session_begin();
    message = "Lua session: " + std::to_string(g_luaprofile_interval_ms) + " ms samples until Stop or quit, files every " +
              std::to_string(g_luaprofile_segment_s) + " s. Close F11 and play as usual; level changes are fine.";
}

// Single capture (d_luaprofile start/both/stop). `with_frametime` starts a frame-time capture of the same
// length and epoch, unless one is already recording.
void luaprofile_toggle_capture(bool with_frametime, std::string& message)
{
    if (g_session.running)
    {
        luaprofile_toggle_session(message);
        return;
    }
    if (luaprofile_capture_active())
    {
        g.request = Request::Stop;
        message = "Lua profile stopping; files are written to the logs folder.";
        return;
    }
    g.request_frametime = with_frametime;
    g.request = Request::Start;
    message = "Lua profile starts on the next frame in a level: " + std::to_string(g_luaprofile_length_s) +
              " s at " + std::to_string(g_luaprofile_interval_ms) + " ms" +
              (with_frametime ? ", with frame-time capture." : ".");
}

namespace
{
// Seconds the current capture records: a session segment, otherwise d_luaprofile_length.
int capture_length_s()
{
    return g_session.running ? g_luaprofile_segment_s : g_luaprofile_length_s;
}

long long next_epoch()
{
    long long epoch = (long long)std::time(nullptr);
    if (epoch <= g.last_epoch)
        epoch = g.last_epoch + 1;
    g.last_epoch = epoch;
    return epoch;
}

bool start_capture(lua_State* L, int interval_ms, bool with_frametime, long long epoch)
{
    xr_luaprofile::Capture& c = capture();
    g.epoch = epoch;
    g.paired_frametime = false;
    if (with_frametime && !frametime_capture_active())
    {
        std::string message;
        g.paired_frametime = frametime_start_capture(g.epoch, capture_length_s(), message);
    }
    string_path dir;
    FS.update_path(dir, "$logs$", "");
    xr_luaprofile::Config config;
    config.base_path = std::string(dir) + "luaprofile_" + std::to_string(g.epoch);
    config.duration_s = double(capture_length_s());
    config.interval_ms = interval_ms;
    config.context = header_context(L);
    config.context_columns = luaprofile_frame_context_columns();
    if (g_session.running)
        config.context += "# session_epoch=" + std::to_string(g_session.epoch) + " session_segment=" +
                          std::to_string(g_session.next) + "\n";
    if (!c.start(L, config))
    {
        Msg("! LUAPROFILE: the Lua profiler is in use");
        return false;
    }
    c.frame(Device.dwFrame, lua_gc(L, LUA_GCCOUNT, 0), luaprofile_game_frame_context().c_str()); // row 0: the start boundary
    Msg("LUAPROFILE: recording to %s_* for %d s at %d ms%s", config.base_path.c_str(), capture_length_s(),
        interval_ms, g.paired_frametime ? " with frame-time capture" : "");
    return true;
}

// Starts the next session segment once nothing records and a level is ready.
void session_on_frame(bool world_ready)
{
    if (g_session.stop_requested)
    {
        if (capture().active())
            stop_capture("stopped");
        if (g.paired_frametime && frametime_capture_active())
            frametime_stop_capture("stopped");
        session_finish("stopped");
        return;
    }
    if (!world_ready)
    {
        if (g.paired_frametime && frametime_capture_active())
            frametime_stop_capture("world_left"); // the segment's Lua capture already ended
        return;
    }
    if (capture().active() || frametime_capture_active())
        return;
    lua_State* L = luaprofile_game_state();
    if (!L)
        return;
    const long long epoch = next_epoch();
    if (!start_capture(L, g_luaprofile_interval_ms, true, epoch))
    {
        session_finish("profiler_busy");
        return;
    }
    g_session.manifest += std::to_string(g_session.next) + "," + std::to_string(epoch) + "," + luaprofile_game_level() +
                          ",luaprofile_" + std::to_string(epoch) + "_*;frametime_" + std::to_string(epoch) + ".csv\n";
    ++g_session.next;
}
} // namespace

// Called by CRenderDevice::on_idle at the frame boundary, before the frame-time recorder.
void luaprofile_on_frame(bool world_ready)
{
    xr_luaprofile::Capture& c = capture();
    const Request request = g.request.exchange(Request::None);
    if (c.active())
    {
        lua_State* L = c.state();
        if (request == Request::Stop)
        {
            stop_capture("stopped");
            if (g.paired_frametime && frametime_capture_active())
            {
                std::string message;
                frametime_toggle_capture(message); // stops the paired frame-time capture
            }
        }
        else if (!world_ready || luaprofile_game_state() != L)
            stop_capture("world_left");
        else
        {
            c.frame(Device.dwFrame, lua_gc(L, LUA_GCCOUNT, 0), luaprofile_game_frame_context().c_str());
            if (!c.active())
                Msg("LUAPROFILE: finished, files luaprofile_%lld_* %s", g.epoch,
                    c.write_succeeded() ? "written" : "NOT fully written");
        }
        if (g_session.running && g_session.stop_requested)
            session_on_frame(world_ready);
        return;
    }
    if (g_session.running)
    {
        session_on_frame(world_ready);
        return;
    }
    if (g_luaprofile_auto && !g_session.stopped_by_user && world_ready && request == Request::None &&
        !frametime_capture_active() && luaprofile_game_state())
    {
        session_begin();
        Msg("LUAPROFILE: session started automatically (d_luaprofile_auto 1)");
        session_on_frame(world_ready);
        return;
    }
    if (request == Request::Stop)
        return;
    if (request == Request::Start && !world_ready)
    {
        g.request = Request::Start; // wait for a level, like a frame-time request
        return;
    }
    if (request != Request::Start)
        return;
    lua_State* L = luaprofile_game_state();
    if (!L)
    {
        Msg("! LUAPROFILE: no game script state");
        return;
    }
    start_capture(L, g_luaprofile_interval_ms, g.request_frametime, (long long)std::time(nullptr));
}

// Called by CScriptStorage before it closes a script state: a capture of that state ends first.
void luaprofile_on_state_close(lua_State* L)
{
    if (capture().owns(L))
        stop_capture("state_closed");
}

// Called when the main loop has ended.
void luaprofile_flush_at_exit()
{
    stop_capture("quit");
    session_finish("quit");
}

// lua_gc step timing from the game (CLevel::script_gc kind 0, CLevel::LuaGC kind 1), any thread.
bool luaprofile_recording()
{
    return capture().recording();
}

void luaprofile_note_gc(int kind, double us)
{
    capture().note_gc(kind, us);
}
