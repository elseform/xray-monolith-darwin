#include "stdafx.h"
#ifdef __APPLE__
#include "darwin/xr_scene_scaler.h"
#include "darwin/xr_frame_generation.h"
#include "darwin/xr_memory.h"
#include "darwin/xr_display_modes.h"
#endif
#ifdef __APPLE__
#include "xr_window_platform.h"
#endif
#include "../xrCDB/frustum.h"
#include "xr_ioconsole.h"
#include "xr_input.h"
#include "../xrCore/profiler.h"

#pragma warning(disable:4995)
// mmsystem.h
#define MMNOSOUND
#define MMNOMIDI
#define MMNOAUX
#define MMNOMIXER
#define MMNOJOY
#include <mmsystem.h>
// d3dx9.h
#include <d3dx9.h>
#pragma warning(default:4995)

#include "x_ray.h"
#ifndef __APPLE__
#include "discord\discord.h"
#endif
#include "render.h"
#include "renderdoc_integration.h"
#include <chrono>
#include <atomic>
#include <cctype>
#include <fstream>
#include "FrameTimeLog.h"
#ifdef __APPLE__
#include "darwin/texture_load_stats.h"
#include "darwin/frame_phase_stats.h"
#include "darwin/xr_startup_progress.h"
#endif
#ifdef __APPLE__
#include <sys/resource.h>
#include <thread>
#endif

// must be defined before include of FS_impl.h
#define INCLUDE_FROM_ENGINE
#include "../xrCore/FS_impl.h"
#ifdef __APPLE__
#include "../xrCore/darwin/mod_runtime.h"
#endif

#ifdef INGAME_EDITOR
# include "../include/editor/ide.hpp"
# include "engine_impl.hpp"
#endif // #ifdef INGAME_EDITOR

#include "xrSash.h"
#include "igame_persistent.h"
#include "shader_bus.h"

#include "CustomHUD.h"
#include "EngineThreading.h"
#include "IGame_Level.h"

#include "Rain.h"

#pragma comment( lib, "d3dx9.lib" )

#ifdef __APPLE__
// General 4x4 inverse (D3DXMatrixInverse). Fmatrix::invert is the affine 4x3 one and
// cannot invert a projection. A singular matrix leaves the output untouched, as D3DX does.
static void xr_invert_4x4(Fmatrix& out, const Fmatrix& in)
{
	const float* m = &in._11;
	float inv[16];
	inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
	inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
	inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
	inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
	inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
	inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
	inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
	inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
	inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
	inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
	inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
	inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
	inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
	inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
	inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
	inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];

	const float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
	if (det == 0.f)
		return;
	const float rcp = 1.f / det;
	float* o = &out._11;
	for (int i = 0; i < 16; ++i)
		o[i] = inv[i] * rcp;
}
#endif

ENGINE_API CRenderDevice Device;
ENGINE_API CLoadScreenRenderer load_screen_renderer;
ENGINE_API CRenderDevice* DevicePtr = nullptr;

ENGINE_API xr_atomic_bool g_bRendering = false;
#if XRCORE_PROFILER == PROFILER_OPTICK
// Frames left in a profiler capture started by prof_capture
ENGINE_API int g_prof_capture_frames = 0;
#endif
extern ENGINE_API float psHUD_FOV;
extern float psCAM_ATTACHED_FOV;
extern ENGINE_API float psCamAttachedFOV;

BOOL g_bLoaded = FALSE;
ref_light precache_light = 0;

BOOL mt_calc_bones = TRUE;
BOOL psLua_ParallelGC = TRUE;
BOOL psLua_ParallelGC_debug = FALSE;

#ifndef __APPLE__
extern discord::Core* discord_core;
extern bool use_discord;
#endif

extern Fvector4 ps_ssfx_grass_interactive;

#ifdef ECO_RENDER
std::chrono::high_resolution_clock::time_point tlastf = std::chrono::high_resolution_clock::now(), tcurrentf = std::
	                                               chrono::high_resolution_clock::now();
std::chrono::duration<float> time_span;
ENGINE_API float refresh_rate = 0;
#endif // ECO_RENDER


BOOL CRenderDevice::Begin()
{
	PROF_EVENT("Render: Begin", PROF_CAT(Rendering));

#ifdef __APPLE__
	// Console commands queued by the F11 Darwin menu run here, before any frame work, because some of
	// them reset the device (xr_scene_scaler.h).
	xr_console_flush_pending();
#endif

#ifndef DEDICATED_SERVER
	switch (m_pRender->GetDeviceState())
	{
	case IRenderDeviceRender::dsOK:
		break;

	case IRenderDeviceRender::dsLost:
		// If the device was lost, do not render until we get it back
		Sleep(33);
		return FALSE;
		break;

	case IRenderDeviceRender::dsNeedReset:
		// Check if the device is ready to be reset
		Reset();
		break;

	default:
		R_ASSERT(0);
	}

	m_pRender->Begin();

	FPU::m24r();
	g_bRendering = true;
#endif
	return TRUE;
}

void CRenderDevice::Clear()
{
	m_pRender->Clear();
}


extern void CheckPrivilegySlowdown();

void CRenderDevice::End(void)
{
	PROF_EVENT("Render: End", PROF_CAT(Rendering));

#ifndef DEDICATED_SERVER


#ifdef INGAME_EDITOR
    bool load_finished = false;
#endif // #ifdef INGAME_EDITOR
	if (dwPrecacheFrame)
	{
		::Sound->set_master_volume(0.f);
		dwPrecacheFrame--;

		if (!dwPrecacheFrame)
		{
#ifdef INGAME_EDITOR
            load_finished = true;
#endif // #ifdef INGAME_EDITOR

			m_pRender->updateGamma();

			if (precache_light)
			{
				precache_light->set_active(false);
				precache_light.destroy();
			}
			::Sound->set_master_volume(1.f);

			m_pRender->ResourcesDestroyNecessaryTextures();

			Msg("* [x-ray]: Handled Necessary Textures Destruction");
#ifdef __APPLE__
			xr_mod_stats_report("level loaded");
#endif
			Memory.mem_compact();
			//Msg("* MEMORY USAGE: %lld K", Memory.mem_usage() / 1024);
			//Msg("* End of synchronization A[%d] R[%d]", b_is_Active, b_is_Ready);

#ifdef FIND_CHUNK_BENCHMARK_ENABLE
            g_find_chunk_counter.flush();
#endif // FIND_CHUNK_BENCHMARK_ENABLE

			CheckPrivilegySlowdown();
		}
	}

	g_bRendering = false;
	// end scene
	// Present goes here, so call OA Frame end.
	if (g_SASH.IsBenchmarkRunning())
		g_SASH.DisplayFrame(Device.fTimeGlobal);
	m_pRender->End();

# ifdef INGAME_EDITOR
    if (load_finished && m_editor)
        m_editor->on_load_finished();
# endif // #ifdef INGAME_EDITOR
#endif
}

void CRenderDevice::PreCache(u32 amount, bool b_draw_loadscreen, bool b_wait_user_input)
{
#ifdef DEDICATED_SERVER
    amount = 0;
#else
	if (m_pRender->GetForceGPU_REF())
		amount = 0;
#endif

	dwPrecacheFrame = dwPrecacheTotal = amount;
	if (amount && !precache_light && g_pGameLevel && g_loading_events.empty())
	{
		precache_light = ::Render->light_create();
		precache_light->set_shadow(false);
		precache_light->set_position(vCameraPosition);
		precache_light->set_color(255, 255, 255);
		precache_light->set_range(5.0f);
		precache_light->set_active(true);
	}

	if (amount && b_draw_loadscreen && !load_screen_renderer.b_registered)
	{
		load_screen_renderer.start(b_wait_user_input);
	}
}

int g_svDedicateServerUpdateReate = 100;

ENGINE_API xr_list<LOADING_EVENT> g_loading_events;

extern bool IsMainMenuActive(); //ECO_RENDER add

static HMONITOR g_StartupMonitor = NULL;

#include "MonitorList.h"

#ifdef __APPLE__
// A monitor handle is the 1-based index into the platform layer's monitor list.
static bool GetMonitorInfoByHandle(HMONITOR h, xr_monitor_info& info)
{
	const int index = (int)(uintptr_t)h - 1;
	return index >= 0 && xr_monitor_get(index, &info);
}

static void InitMonitor()
{
	if (g_StartupMonitor)
		return;

	HMONITOR chosen = ResolveSelectedMonitor();
	xr_monitor_info info;
	if (chosen)
	{
		if (GetMonitorInfoByHandle(chosen, info))
		{
			g_StartupMonitor = chosen;
			return;
		}
		Msg("! vid_monitor: resolved handle is invalid, using Auto");
	}

	// Auto: the primary screen
	int primary = 0;
	for (int i = 0, n = xr_monitor_count(); i < n; ++i)
		if (xr_monitor_get(i, &info) && info.primary)
			primary = i;
	g_StartupMonitor = (HMONITOR)(uintptr_t)(primary + 1);
}

ENGINE_API void ResetStartupMonitor()
{
	g_StartupMonitor = NULL;
}

ENGINE_API void SetStartupMonitor(HMONITOR h)
{
	g_StartupMonitor = h;
}

ENGINE_API HMONITOR GetStartupMonitor()
{
	InitMonitor();
	return g_StartupMonitor;
}

void GetMonitorResolution(u32& horizontal, u32& vertical)
{
	InitMonitor();

	xr_monitor_info info;
	if (GetMonitorInfoByHandle(g_StartupMonitor, info))
	{
		unsigned usable_w = 0, usable_h = 0;
		xr_darwin_usable_size((unsigned)info.width, (unsigned)info.height,
			info.safe_top > 0 ? (unsigned)info.safe_top : 0u, usable_w, usable_h);
		horizontal = usable_w;
		vertical = usable_h;
	}
	else
	{
		horizontal = 1920;
		vertical = 1080;
	}
}

void GetMonitorPosition(int& x, int& y)
{
	InitMonitor();

	xr_monitor_info info;
	if (GetMonitorInfoByHandle(g_StartupMonitor, info))
	{
		x = info.x;
		y = info.y;
	}
	else
	{
		x = 0;
		y = 0;
	}
}

float GetMonitorRefresh()
{
	InitMonitor();

	xr_monitor_info info;
	if (GetMonitorInfoByHandle(g_StartupMonitor, info) && info.refresh_hz > 0.f)
		return 1.f / info.refresh_hz;
	return 1.f / 60.f;
}
#else
static void InitMonitor()
{
	if (g_StartupMonitor)
		return;

	HMONITOR chosen = ResolveSelectedMonitor();
	if (chosen)
	{
		MONITORINFO mi;
		mi.cbSize = sizeof(mi);
		if (GetMonitorInfoA(chosen, &mi))
		{
			g_StartupMonitor = chosen;
			return;
		}
		Msg("! vid_monitor: resolved handle is invalid, using Auto");
	}

	POINT cursorPos;
	GetCursorPos(&cursorPos);
	g_StartupMonitor = MonitorFromPoint(cursorPos, MONITOR_DEFAULTTOPRIMARY);
}

ENGINE_API void ResetStartupMonitor()
{
	g_StartupMonitor = NULL;
}

ENGINE_API void SetStartupMonitor(HMONITOR h)
{
	g_StartupMonitor = h;
}

ENGINE_API HMONITOR GetStartupMonitor()
{
	InitMonitor();
	return g_StartupMonitor;
}

void GetMonitorResolution(u32& horizontal, u32& vertical)
{
	InitMonitor();

	MONITORINFO mi;
	mi.cbSize = sizeof(mi);
	if (GetMonitorInfoA(g_StartupMonitor, &mi))
	{
		horizontal = mi.rcMonitor.right - mi.rcMonitor.left;
		vertical = mi.rcMonitor.bottom - mi.rcMonitor.top;
	}
	else
	{
		RECT desktop;
		const HWND hDesktop = GetDesktopWindow();
		GetWindowRect(hDesktop, &desktop);
		horizontal = desktop.right - desktop.left;
		vertical = desktop.bottom - desktop.top;
	}
}

void GetMonitorPosition(int& x, int& y)
{
	InitMonitor();

	MONITORINFO mi;
	mi.cbSize = sizeof(mi);
	if (GetMonitorInfoA(g_StartupMonitor, &mi))
	{
		x = mi.rcMonitor.left;
		y = mi.rcMonitor.top;
	}
	else
	{
		x = 0;
		y = 0;
	}
}

float GetMonitorRefresh()
{
	DEVMODE lpDevMode;
	memset(&lpDevMode, 0, sizeof(DEVMODE));
	lpDevMode.dmSize = sizeof(DEVMODE);
	lpDevMode.dmDriverExtra = 0;

	if (EnumDisplaySettings(NULL, ENUM_CURRENT_SETTINGS, &lpDevMode) == 0)
	{
		return 1.f / 60.f;
	}
	else
		return 1.f / lpDevMode.dmDisplayFrequency;
}

#endif // __APPLE__

extern int ps_framelimiter;
extern u32 g_screenmode;

CTimer FreezeTimer;
void mt_FreezeThread(void *ptr) {
	float freezetime = 0.f;
	float repeatcheck = 500.f;

	while (true)
	{
		PROF_EVENT(PROF_CAT(Debug));

		if (g_loading_events.size())
			freezetime = 25000.0f;
		else
			freezetime = 5000.0f;

		repeatcheck = 500.f;

		START_PROFILE("Check timer", PROF_CAT(Debug));
		if (FreezeTimer.GetElapsed_sec()*1000.f > freezetime)
		{
			xrLogger::FlushLog();
			repeatcheck = 5000.f;
		}
		STOP_PROFILE;

		Sleep(repeatcheck);
	}
}

namespace
{
	// native port: frame-time recording, started only on request (Darwin menu or d_frametime) and written to
	// <logs>/frametime_<epoch>.csv after d_frametime_length seconds or on Stop (see FrameTimeLog.h).
	double frametime_clock_seconds()
	{
		return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
	}

	double frametime_cpu_seconds()
	{
#ifdef __APPLE__
		rusage usage;
		if (getrusage(RUSAGE_SELF, &usage) != 0)
			return -1.0;
		return double(usage.ru_utime.tv_sec) + double(usage.ru_utime.tv_usec) * 1e-6 +
			double(usage.ru_stime.tv_sec) + double(usage.ru_stime.tv_usec) * 1e-6;
#else
		return -1.0;
#endif
	}

	xr_frametime::Recorder::Sink frametime_file_sink(const std::string& path)
	{
		return [path](const std::string& csv)
		{
			FILE* file = std::fopen(xr_native_path(path.c_str()), "wb");
			if (!file)
			{
				Msg("FRAMETIME: cannot open %s", path.c_str());
				return false;
			}
            const bool written = std::fwrite(csv.data(), 1, csv.size(), file) == csv.size();
            const bool closed = std::fclose(file) == 0;
            const bool ok = written && closed;
			Msg("FRAMETIME: wrote %s (%s)", path.c_str(), ok ? "ok" : "short write");
			return ok;
		};
	}

	xr_frametime::Recorder& frametime_recorder()
	{
		static xr_frametime::Recorder recorder(xr_frametime::Config{}, frametime_clock_seconds, frametime_cpu_seconds,
			frametime_file_sink(std::string()));
		return recorder;
	}

	void frametime_on_frame(bool world_ready)
	{
		xr_frametime::Recorder& recorder = frametime_recorder();
#ifdef __APPLE__
        // Texture-load work finished since the previous frame (loader stages run on worker
        // threads; bind waits are render-thread time spent waiting for an in-flight load).
        // Sampled every frame so a capture's first row holds one frame's work only.
        static xr_texload::Snapshot previous = xr_texload::snapshot();
        const xr_texload::Snapshot current = xr_texload::snapshot();
        auto ms = [&](int stage) { return double(current.ns[stage] - previous.ns[stage]) / 1e6; };
        char texload[256];
        std::snprintf(texload, sizeof(texload), ",%llu,%.3f,%llu,%.3f,%.3f,%.3f,%.3f,%.3f",
            (unsigned long long)(current.loads - previous.loads), ms(xr_texload::BindWait),
            (unsigned long long)(current.bindWaits - previous.bindWaits), ms(xr_texload::Read), ms(xr_texload::Info),
            ms(xr_texload::Parse), ms(xr_texload::Mips), ms(xr_texload::Create));
        previous = current;
        // Frame phases of the previous frame (native port): the same window as dt_ms.
        static xr_framephase::Snapshot phase_previous = xr_framephase::snapshot();
        const xr_framephase::Snapshot phase_current = xr_framephase::snapshot();
        auto phase_ms = [&](int phase) { return double(phase_current.ns[phase] - phase_previous.ns[phase]) / 1e6; };
        const size_t texload_len = std::strlen(texload);
        std::snprintf(texload + texload_len, sizeof(texload) - texload_len, ",%.3f,%.3f,%.3f,%.3f",
            phase_ms(xr_framephase::PreRender), phase_ms(xr_framephase::Render), phase_ms(xr_framephase::Game),
            phase_ms(xr_framephase::Wait));
        phase_previous = phase_current;
#endif
		if (recorder.state() == xr_frametime::Recorder::State::Disabled || recorder.finished())
			return;
		if (world_ready && recorder.state() == xr_frametime::Recorder::State::WaitingForWorld)
		{
			char context[160];
			u32 scene_w = Device.dwWidth, scene_h = Device.dwHeight;
			if (::Render && ::Render->getTarget())
			{
				scene_w = ::Render->getTarget()->get_scene_width();
				scene_h = ::Render->getTarget()->get_scene_height();
			}
			const bool dbg = Core.Params && std::strstr(Core.Params, "-dbg") != nullptr;
			std::snprintf(context, sizeof(context), "# output=%ux%u scene=%ux%u dbg=%d\n", Device.dwWidth, Device.dwHeight, scene_w, scene_h, dbg ? 1 : 0);
#ifdef __APPLE__
            recorder.set_context(std::string(context) + memlog_capture_context());
#else
            recorder.set_context(context);
#endif
		}
#ifdef __APPLE__
        recorder.on_frame(world_ready, Device.Paused() != FALSE, IsMainMenuActive(),
            world_ready ? xr_memory_footprint_mb() : -1.0, Device.dwFrame, texload);
#else
        recorder.on_frame(world_ready, Device.Paused() != FALSE, IsMainMenuActive());
#endif
	}
}

// Called by CApplication::LoadBegin/LoadEnd for the outermost level load (native port load timings).
void frametime_note_load_begin()
{
#ifdef __APPLE__
    memlog_note_load("load_begin");
#endif
    frametime_recorder().on_load_begin();
}

void frametime_note_load_end()
{
    frametime_recorder().on_load_end();
#ifdef __APPLE__
    memlog_note_load("load_end");
#endif
}

// Seconds a frame-time capture records (console d_frametime_length, saved with the user config).
int g_frametime_length_s = 60;

bool frametime_capture_active()
{
	return frametime_recorder().active();
}

bool frametime_start_capture(long long epoch, int length_s, std::string& message);

// Start/Stop (Darwin menu button and d_frametime): starts a window now, without a warm-up, for
// d_frametime_length seconds, or stops the active one. The message describes what happened.
void frametime_toggle_capture(std::string& message)
{
	xr_frametime::Recorder& recorder = frametime_recorder();
	if (recorder.active())
	{
		recorder.stop("stopped");
		Msg("FRAMETIME: stopped");
		message = "Frame-time capture stopped.";
		return;
	}
	frametime_start_capture(std::time(nullptr), g_frametime_length_s, message);
}

// Starts a window of `length_s` seconds into frametime_<epoch>.csv; native port passes the epoch of a Lua profile
// started on the same frame. False, changing nothing, while a window is being recorded.
bool frametime_start_capture(long long epoch, int length_s, std::string& message)
{
	xr_frametime::Recorder& recorder = frametime_recorder();
	xr_frametime::Config config;
	string_path dir;
	FS.update_path(dir, "$logs$", "");
	config.path = std::string(dir) + "frametime_" + std::to_string(epoch) + ".csv";
	config.warmup_s = 0.0;
	config.duration_s = double(length_s);
#ifdef __APPLE__
    config.memory_column = true;
    config.extra_columns = ",tex_loads,tex_wait_ms,tex_waits,tex_read_ms,tex_info_ms,tex_parse_ms,tex_mips_ms,tex_create_ms"
                           ",phase_pre_ms,phase_render_ms,phase_game_ms,phase_wait_ms";
#endif
	if (!recorder.request(config, frametime_file_sink(config.path)))
	{
		message = "Frame-time capture is already recording.";
		return false;
	}
	Msg("FRAMETIME: recording to %s for %d s", config.path.c_str(), length_s);
	message = "Frame-time capture started: " + std::to_string(length_s) + " s, written to the logs folder.";
	return true;
}

void frametime_stop_capture(const char* reason)
{
    frametime_recorder().stop(reason);
}

bool frametime_capture_written()
{
    return frametime_recorder().finished() && frametime_recorder().write_succeeded();
}

#ifdef __APPLE__
// native port benchmark: DARWIN_BENCHMARK=<demo>[,loops] (with DARWIN_LOAD_SAVE) plays $game_saves$/<demo>.xrdemo
// once the level has run unpaused for a few seconds, records frame times for the playback and quits
// when it ends (CDemoPlay::stat_Stop with g_bBenchmark set). DARWIN_BENCHMARK_LUAPROFILE=1 records a Lua
// profile with its paired frame-time capture instead; the memory log runs for the playback either way.
extern int g_luaprofile_length_s;
void luaprofile_toggle_capture(bool with_frametime, std::string& message);
namespace
{
constexpr double benchmark_settle_s = 5.0;
constexpr double benchmark_phase_settle_s = 0.5;
constexpr double benchmark_post_exec_settle_s = 1.5;

struct BenchmarkPhase
{
    std::string name;
    std::string demo;
    std::vector<std::string> exec;
    double capture_after_s = -1.0;
};

enum class PlanStage
{
    SettleBeforeExec,
    SettleAfterExec,
    Playing,
    CooldownAfterStop,
    Done
};

bool g_benchmark_started = false, g_benchmark_capturing = false, g_benchmark_exec_done = false;
double g_benchmark_settle_from = -1.0;
int g_benchmark_saved_lua_length = 0;
unsigned g_benchmark_saved_mem_log = 0;

std::string g_plan_last_csv;
size_t g_plan_index = 0;
PlanStage g_plan_stage = PlanStage::SettleBeforeExec;
int g_plan_cooldown_frames = 0;
double g_plan_capture_start_s = -1.0;
bool g_plan_capture_fired = false;

const std::string& benchmark_arg()
{
    static const std::string value = std::getenv("DARWIN_BENCHMARK") ? std::getenv("DARWIN_BENCHMARK") : "";
    return value;
}

std::string trim_ascii(const std::string& text)
{
    size_t start = 0;
    while (start < text.size() && std::isspace(static_cast<unsigned char>(text[start])))
        ++start;
    size_t end = text.size();
    while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1])))
        --end;
    return text.substr(start, end - start);
}

std::vector<BenchmarkPhase> load_benchmark_plan()
{
    std::vector<BenchmarkPhase> phases;
    const char* path = std::getenv("DARWIN_BENCHMARK_PLAN");
    if (!path || !*path)
        return phases;
    std::ifstream in(path);
    if (!in)
    {
        Msg("! BENCHMARK: cannot open DARWIN_BENCHMARK_PLAN '%s'", path);
        return phases;
    }
    std::string raw;
    bool have_phase = false;
    while (std::getline(in, raw))
    {
        const std::string line = trim_ascii(raw);
        if (line.empty() || line[0] == '#' || line[0] == ';')
            continue;
        if (line == "[phase]")
        {
            phases.emplace_back();
            phases.back().name = "phase_" + std::to_string(phases.size());
            phases.back().demo = benchmark_arg();
            have_phase = true;
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        if (!have_phase)
        {
            phases.emplace_back();
            phases.back().name = "phase_1";
            phases.back().demo = benchmark_arg();
            have_phase = true;
        }
        const std::string key = trim_ascii(line.substr(0, eq));
        const std::string val = trim_ascii(line.substr(eq + 1));
        BenchmarkPhase& cur = phases.back();
        if (key == "name" && !val.empty())
            cur.name = val;
        else if (key == "demo" && !val.empty())
            cur.demo = val;
        else if (key == "exec" && !val.empty())
            cur.exec.push_back(val);
        else if (key == "capture_after_s" && !val.empty())
            cur.capture_after_s = std::atof(val.c_str());
    }
    return phases;
}

const std::vector<BenchmarkPhase>& plan_phases()
{
    static const std::vector<BenchmarkPhase> phases = load_benchmark_plan();
    return phases;
}

bool start_phase_recording(const char* phase_tag, std::string& out_csv)
{
    g_benchmark_saved_mem_log = g_mem_log;
    g_mem_log = 1;
    std::string message;
    const char* lua = std::getenv("DARWIN_BENCHMARK_LUAPROFILE");
    if (lua && std::strcmp(lua, "1") == 0)
    {
        g_benchmark_saved_lua_length = g_luaprofile_length_s;
        g_luaprofile_length_s = 3600;
        luaprofile_toggle_capture(true, message);
        out_csv.clear();
    }
    else
    {
        const long long epoch = static_cast<long long>(std::time(nullptr));
        string_path dir;
        FS.update_path(dir, "$logs$", "");
        out_csv = std::string(dir) + "frametime_" + std::to_string(epoch) + ".csv";
        frametime_start_capture(epoch, 3600, message);
    }
    Msg("BENCHMARK: %s%s%s", message.c_str(), phase_tag ? " phase=" : "", phase_tag ? phase_tag : "");
    return true;
}

bool gpu_timeline_active()
{
    if (!Console->GetCommand("r__gpu_timeline"))
        return false;
    int min_v = 0, max_v = 0;
    return Console->GetInteger("r__gpu_timeline", min_v, max_v) != 0;
}

void arm_gpu_timeline_for_phase()
{
    if (gpu_timeline_active())
        Console->Execute("gpu_timeline log");
}

void launch_demo(const std::string& arg)
{
    string_path fn;
    FS.update_path(fn, "$game_saves$", (arg.substr(0, arg.find(',')) + ".xrdemo").c_str());
    if (!FS.exist(fn))
    {
        Msg("! BENCHMARK: demo '%s' not found", fn);
        Console->Execute("quit");
        return;
    }
    g_bBenchmark = true;
    Msg("BENCHMARK: playing %s", arg.c_str());
    Console->Execute(("demo_play " + arg).c_str());
}

void plan_on_frame(bool world_ready)
{
    const auto& phases = plan_phases();
    if (g_plan_index >= phases.size() || g_plan_stage == PlanStage::Done)
        return;
    const BenchmarkPhase& phase = phases[g_plan_index];
    if (g_plan_stage == PlanStage::CooldownAfterStop)
    {
        if (g_plan_cooldown_frames > 0)
            --g_plan_cooldown_frames;
        if (g_plan_cooldown_frames == 0)
        {
            ++g_plan_index;
            if (g_plan_index < phases.size())
            {
                g_plan_stage = PlanStage::SettleBeforeExec;
                g_benchmark_settle_from = -1.0;
            }
            else
                g_plan_stage = PlanStage::Done;
        }
        return;
    }
    if (g_plan_stage == PlanStage::Playing)
    {
        if (!g_benchmark_capturing)
        {
            if (world_ready)
            {
                start_phase_recording(phase.name.c_str(), g_plan_last_csv);
                arm_gpu_timeline_for_phase();
                g_plan_capture_start_s = frametime_clock_seconds();
                g_plan_capture_fired = false;
                Msg("BENCHMARK_PHASE_START tag=%s index=%zu frame=%u t_ms=%.3f csv=%s",
                    phase.name.c_str(), g_plan_index, Device.dwFrame, g_plan_capture_start_s * 1000.0,
                    g_plan_last_csv.c_str());
                g_benchmark_capturing = true;
            }
            return;
        }
        if (phase.capture_after_s >= 0.0 && !g_plan_capture_fired &&
            (frametime_clock_seconds() - g_plan_capture_start_s) >= phase.capture_after_s)
        {
            g_plan_capture_fired = true;
            Msg("BENCHMARK_CAPTURE tag=%s frame=%u t_ms=%.3f",
                phase.name.c_str(), Device.dwFrame, frametime_clock_seconds() * 1000.0);
            Console->Execute("d_capture_frame");
        }
        return;
    }
    if (!world_ready || Device.Paused() || IsMainMenuActive())
    {
        g_benchmark_settle_from = -1.0;
        return;
    }
    const double now = frametime_clock_seconds();
    if (g_benchmark_settle_from < 0.0)
        g_benchmark_settle_from = now;
    if (g_plan_stage == PlanStage::SettleBeforeExec)
    {
        const double wait_s = (g_plan_index == 0) ? benchmark_settle_s : benchmark_phase_settle_s;
        if (now - g_benchmark_settle_from < wait_s)
            return;
        for (const std::string& cmd : phase.exec)
        {
            Msg("BENCHMARK: [%s] exec %s", phase.name.c_str(), cmd.c_str());
            Console->Execute(cmd.c_str());
        }
        g_plan_stage = PlanStage::SettleAfterExec;
        g_benchmark_settle_from = -1.0;
        return;
    }
    if (g_plan_stage == PlanStage::SettleAfterExec)
    {
        if (now - g_benchmark_settle_from < benchmark_post_exec_settle_s)
            return;
        g_benchmark_capturing = false;
        g_plan_stage = PlanStage::Playing;
        launch_demo(phase.demo);
    }
}

void benchmark_on_frame(bool world_ready)
{
    if (!plan_phases().empty())
    {
        plan_on_frame(world_ready);
        return;
    }
    if (g_benchmark_capturing || benchmark_arg().empty())
        return;
    if (g_benchmark_started)
    {
        // CDemoPlay precaches 50 frames, which the recorder treats as leaving the world: start after it.
        if (world_ready)
        {
            std::string unused_csv;
            start_phase_recording(nullptr, unused_csv);
            if (std::getenv("DARWIN_BENCHMARK_MSC_COVERAGE"))
                Console->Execute("d_msc_coverage start");
            g_benchmark_capturing = true;
        }
        return;
    }
    if (!world_ready || Device.Paused() || IsMainMenuActive())
    {
        g_benchmark_settle_from = -1.0;
        return;
    }
    const double now = frametime_clock_seconds();
    if (g_benchmark_settle_from < 0.0)
        g_benchmark_settle_from = now;
    if (now - g_benchmark_settle_from < benchmark_settle_s)
        return;
    // DARWIN_BENCHMARK_EXEC: newline-separated console commands run after the scripts applied their
    // settings (weather, time, ssfx_*); the demo starts after another settle period.
    if (!g_benchmark_exec_done)
    {
        g_benchmark_exec_done = true;
        if (const char* exec = std::getenv("DARWIN_BENCHMARK_EXEC"); exec && *exec)
        {
            std::string commands = exec;
            for (size_t from = 0; from < commands.size();)
            {
                size_t to = commands.find('\n', from);
                if (to == std::string::npos)
                    to = commands.size();
                const std::string command = commands.substr(from, to - from);
                if (!command.empty())
                {
                    Msg("BENCHMARK: exec %s", command.c_str());
                    Console->Execute(command.c_str());
                }
                from = to + 1;
            }
            g_benchmark_settle_from = now;
            return;
        }
    }
    g_benchmark_started = true;
    launch_demo(benchmark_arg());
}
}

bool darwin_benchmark_plan_active()
{
    return !plan_phases().empty();
}

bool darwin_benchmark_requested()
{
    return !benchmark_arg().empty() || darwin_benchmark_plan_active();
}

// Playback ended: close the frame-time window and put user settings back before the config is saved.
// Returns true when the process should quit; false advances multi-phase DARWIN_BENCHMARK_PLAN.
bool darwin_benchmark_finish()
{
    const auto& phases = plan_phases();
    if (!phases.empty() && g_plan_index < phases.size())
    {
        const BenchmarkPhase& phase = phases[g_plan_index];
        Msg("BENCHMARK_PHASE_END tag=%s index=%zu frame=%u t_ms=%.3f",
            phase.name.c_str(), g_plan_index, Device.dwFrame, frametime_clock_seconds() * 1000.0);
        frametime_stop_capture("benchmark");
        g_benchmark_capturing = false;
        g_mem_log = g_benchmark_saved_mem_log;
        if (g_benchmark_saved_lua_length)
            g_luaprofile_length_s = g_benchmark_saved_lua_length;
        const bool has_more = (g_plan_index + 1) < phases.size();
        if (has_more)
        {
            if (gpu_timeline_active())
                Console->Execute("gpu_timeline log");
            g_bBenchmark = false;
            Console->Execute("hud_draw 1");
            g_plan_stage = PlanStage::CooldownAfterStop;
            g_plan_cooldown_frames = 3;
            return false;
        }
        g_plan_stage = PlanStage::Done;
        return true;
    }
    if (g_benchmark_capturing && std::getenv("DARWIN_BENCHMARK_MSC_COVERAGE"))
        Console->Execute("d_msc_coverage stop");
    frametime_stop_capture("benchmark");
    g_mem_log = g_benchmark_saved_mem_log;
    if (g_benchmark_saved_lua_length)
        g_luaprofile_length_s = g_benchmark_saved_lua_length;
    return true;
}
#endif

// Called when the main loop has ended: a window still being recorded is written.
void frametime_flush_at_exit()
{
    frametime_recorder().finish_now("quit");
#ifdef __APPLE__
	void luaprofile_flush_at_exit(); // native port
	luaprofile_flush_at_exit();
#endif
}

void CRenderDevice::on_idle()
{

	FreezeTimer.Start();

	if (!b_is_Ready)
	{
		Sleep(100);
		return;
	}

	PROF_FRAME("Main Thread");

#if XRCORE_PROFILER == PROFILER_OPTICK
	if (g_prof_capture_frames > 0 && --g_prof_capture_frames == 0)
	{
		PROF_STOP_CAPTURE();
		string_path fn;
		FS.update_path(fn, "$logs$", "optick.opt");
		FILETIME before;
		GetSystemTimeAsFileTime(&before);
		PROF_SAVE_CAPTURE(fn);
		// Optick reports success even when it cannot open the file, so the file itself is checked
		WIN32_FILE_ATTRIBUTE_DATA fa;
		if (GetFileAttributesExA(fn, GetFileExInfoStandard, &fa) && CompareFileTime(&fa.ftLastWriteTime, &before) >= 0 && (fa.nFileSizeLow || fa.nFileSizeHigh))
			Msg("~ profiler capture saved to %s", fn);
		else
			Msg("! profiler capture could not be saved to %s", fn);
	}
#endif

#ifdef DEDICATED_SERVER
    u32 FrameStartTime = TimerGlobal.GetElapsed_ms();
#endif

	START_PROFILE("Set stat gathering", PROF_CAT(Debug));
	if (psDeviceFlags.test(rsStatistic))
		g_bEnableStatGather = TRUE;
	else g_bEnableStatGather = FALSE;
	STOP_PROFILE;

	if (g_loading_events.size())
	{
		// Loads lower the perf hub's gate, so the hub skips the frames they span
		frame_record_on = false;
		{
			PROF_EVENT("Loading...", PROF_CAT(UI));
			if (g_loading_events.front()())
				g_loading_events.pop_front();
		}
		PROF_EVENT("LoadDraw", PROF_CAT(UI));
		pApp->LoadDraw();
		return;
	}

	if (!Device.dwPrecacheFrame && !g_SASH.IsBenchmarkRunning() && g_bLoaded)
	{
		PROF_EVENT("Start xrSASH Benchmark", PROF_CAT(Debug));
		g_SASH.StartBenchmark();
	}

	// g_bLoaded is also true in the main menu; a level must exist for the world to count as ready.
	{
		const bool world_ready = !Device.dwPrecacheFrame && g_bLoaded && g_pGameLevel != nullptr;
#ifdef __APPLE__
		// native port Lua profile first: a paired frame-time capture it starts then records this same frame as row 0.
		void luaprofile_on_frame(bool world_ready);
        memlog_on_frame();
        luaprofile_on_frame(world_ready);
        benchmark_on_frame(world_ready);
#endif
		frametime_on_frame(world_ready);
	}
#ifdef __APPLE__
	const uint64_t phase_pre_start = xr_framephase::now_ns();
	// Ordinary frame captures start after precache. Keep slow first-world frames
	// visible too, using the existing counters rather than attributing their whole
	// present interval to the PSOs that happened to finish during it.
	const u32 startup_precache = dwPrecacheFrame;
	const auto startup_phases = startup_precache ? xr_framephase::snapshot() : xr_framephase::Snapshot{};
	const auto startup_textures = startup_precache ? xr_texload::snapshot() : xr_texload::Snapshot{};
#endif

	if (Device.ModelDefferClear)
	{
		Device.ModelDefferClear();
	}

	{
		PROF_EVENT("seqParallelBeforRender", PROF_CAT(GameLogic));
		xrCriticalSectionGuard guard(&Device.seqParallelBeforRenderCS);

		// A callback invoked here can destroy an object that owns a particle
		// group, and PS::CParticleGroup::SItem::~SItem cancels its own pending
		// entry in this very vector. That cancellation clears the entry in
		// place instead of erasing it, so the vector never changes size while
		// we walk it. Skip the cleared entries; the clear() below drops them.
		// Index by position and copy each delegate before invoking it, so an
		// entry appended by a callback is still handled safely.
		for (size_t it = 0; it < Device.seqParallelBeforRender.size(); ++it)
		{
			auto Callback = Device.seqParallelBeforRender[it];
			if (Callback)
				Callback();
		}

		Device.seqParallelBeforRender.clear();
	}

	// The perf hub raises the gate in seqFrame, so it holds from FrameMove to the next
	if (frame_record_on)
		frame_record.start = CPU::QPC();
	FrameMove();
	const bool record = frame_record_on;

    if (g_pGamePersistent != nullptr)
    {
        PROF_EVENT("Update Particles", PROF_CAT(VFX));
        g_pGamePersistent->UpdateParticles();
    }
    secondary_tasks.run(&XRay::Engine::PreRenderThread);

	// Precache
	if (dwPrecacheFrame)
	{
		// Precache frames are part of the load for the perf hub too
		frame_record_on = false;
		PROF_EVENT("Precache frame", PROF_CAT(Rendering));
		float factor = float(dwPrecacheFrame) / float(dwPrecacheTotal);
		float angle = PI_MUL_2 * factor;
		vCameraDirection.set(_sin(angle), 0, _cos(angle));
		vCameraDirection.normalize();
		vCameraTop.set(0, 1, 0);
		vCameraRight.crossproduct(vCameraTop, vCameraDirection);

		mView.build_camera_dir(vCameraPosition, vCameraDirection, vCameraTop);
	}

	// Matrices
	START_PROFILE("Matrices", PROF_CAT(Camera));
	mFullTransform.mul(mProject, mView);
	mFullTransformHud.mul(mProjectHud, mView);
	mFullTransformCam.mul(mProjectCam, mView);
	mFullTransformCamAttached.mul(mProjectCamAttached, mView);
	mFullTransform3DIcons.mul(mProject3DIcons, mView);
	m_pRender->SetCacheXform(mView, mProject);

	mViewHud_prev = mViewHud;
	mProjectHud_prev = mProjectHud;
	mFullTransformHud_prev = mFullTransformHud;
	mViewCam_prev = mViewCam;
	mProjectCam_prev = mProjectCam;
	mFullTransformCam_prev = mFullTransformCam;

	// Previous frame data -- 
#ifdef __APPLE__
    if (!m_SecondViewport.IsSVPFrame())
#endif
    {
        mView_prev = mView_saved;
        mProject_prev = mProject_saved;
        mFullTransform_prev = mFullTransform_saved;
    }

	m_pRender->SetCacheXform_prev(mView_prev, mProject_prev);

	mProjectHud.build_projection(deg2rad(psHUD_FOV * 83.f), fASPECT, R_VIEWPORT_NEAR, g_pGamePersistent->Environment().CurrentEnv->far_plane);
	mProjectCam.build_projection(deg2rad(psCamAttachedFOV * psCAM_ATTACHED_FOV), fASPECT, R_VIEWPORT_NEAR, g_pGamePersistent->Environment().CurrentEnv->far_plane);
	mProjectCamAttached = mProjectCam;
	
	mViewHud.set(mView);
	mViewCam.set(mView);
	mFullTransformHud.mul(mProjectHud, mViewHud);
	mFullTransformCam.mul(mProjectCam, mViewCam);
	mFullTransformCamAttached = mFullTransformCam;

	// Save previous frame grass benders data
	IGame_Persistent::grass_data& GData = g_pGamePersistent->grass_shader_data;

	GData.prev_pos[0].set(Device.vCameraPosition.x, Device.vCameraPosition.y, Device.vCameraPosition.z, -1);
	GData.prev_dir[0].set(0.0f, -99.0f, 0.0f, 1.0f);

	for (int pBend = 1; pBend < _min(16, ps_ssfx_grass_interactive.y + 1); pBend++)
	{
		GData.prev_pos[pBend].set(GData.pos[pBend].x, GData.pos[pBend].y, GData.pos[pBend].z, GData.radius_curr[pBend]);
		GData.prev_dir[pBend].set(GData.dir[pBend].x, GData.dir[pBend].y, GData.dir[pBend].z, GData.str[pBend]);
	}

	// Save wind animation position
	wind_anim_prev = wind_anim_saved;
	wind_anim_saved = g_pGamePersistent->Environment().wind_anim;

	//RCache.set_xform_view ( mView );
	//RCache.set_xform_project ( mProject );
#ifdef __APPLE__
	xr_invert_4x4(mInvFullTransform, mFullTransform);
#else
	D3DXMatrixInverse((D3DXMATRIX*)&mInvFullTransform, 0, (D3DXMATRIX*)&mFullTransform);
#endif

	vCameraPosition_saved = vCameraPosition;
#ifdef __APPLE__
    if (!m_SecondViewport.IsSVPFrame())
#endif
    {
        mFullTransform_saved = mFullTransform;
        mView_saved = mView;
        mProject_saved = mProject;
    }

	STOP_PROFILE;

    // TODO: Try to move this upper
    secondary_tasks.run(&XRay::Engine::PreRenderPostTransformsThread);
	if (mt_calc_bones)
		secondary_tasks.run(&XRay::Engine::CalculateBonesThread);
	else
		XRay::Engine::CalculateBonesThread();

	Device.isRendering = true;
	Device.LuaGCDone = false;
	Device.LuaGCCount = 0;

	secondary_tasks.run(&XRay::Engine::GameThread);
#ifdef __APPLE__
	xr_framephase::add(xr_framephase::PreRender, phase_pre_start);
#endif
	
	if (record)
		frame_record.cap[0] = CPU::QPC();
#ifdef ECO_RENDER // ECO_RENDER START
	if (Device.Paused() || IsMainMenuActive() || ps_framelimiter)
	{
		PROF_EVENT("Eco Render", PROF_CAT(Wait));

		if (refresh_rate == 0)
			refresh_rate = GetMonitorRefresh();

		float rr;

		if (ps_framelimiter)
			rr = 1.f / ps_framelimiter;
		else
			rr = refresh_rate;

#ifdef __APPLE__
		const auto target_period = std::chrono::duration_cast<std::chrono::high_resolution_clock::duration>(
			std::chrono::duration<double>(rr));
		const auto deadline = tlastf + target_period;
		for (;;)
		{
			tcurrentf = std::chrono::high_resolution_clock::now();
			const auto remaining = deadline - tcurrentf;
			if (remaining <= std::chrono::high_resolution_clock::duration::zero())
				break;
			if (remaining > std::chrono::milliseconds(2))
				std::this_thread::sleep_for(remaining - std::chrono::milliseconds(1));
			else
				std::this_thread::yield();
		}
		tlastf = tcurrentf;
#else
		time_span = std::chrono::duration_cast<std::chrono::duration<float>>(tcurrentf - tlastf);
		while (time_span.count() < rr)
		{
			tcurrentf = std::chrono::high_resolution_clock::now();
			time_span = std::chrono::duration_cast<std::chrono::duration<float>>(tcurrentf - tlastf);
		}
		tlastf = std::chrono::high_resolution_clock::now();
#endif
	}
#endif // ECO_RENDER END
	if (record)
		frame_record.cap[1] = CPU::QPC();

#ifndef DEDICATED_SERVER
#ifdef __APPLE__
	const uint64_t phase_render_start = xr_framephase::now_ns();
#endif
	Statistic->RenderTOTAL_Real.FrameStart();
	Statistic->RenderTOTAL_Real.Begin();

#ifdef __APPLE__
    // The game window stays hidden until its first image is prepared. Waiting
    // for it to become key before rendering would deadlock Main Menu startup.
    const bool render_active = b_is_Active || xr_window_startup_frame_token() != 0;
#else
    const bool render_active = b_is_Active;
#endif
    if (render_active && Begin())
	{
		START_PROFILE("Process seqRender", PROF_CAT(Rendering));
		seqRender.Process(rp_Render);
		STOP_PROFILE;

		if (psDeviceFlags.test(rsCameraPos) || psDeviceFlags.test(rsStatistic) || Statistic->errors.size())
		{
			PROF_EVENT("Draw statistics", PROF_CAT(Debug));
			RENDER_SCOPE(stats);
			Statistic->Show();
		}

		End();
	}
	Statistic->RenderTOTAL_Real.End();
	Statistic->RenderTOTAL_Real.FrameEnd();
	Statistic->RenderTOTAL.accum = Statistic->RenderTOTAL_Real.accum;
#ifdef __APPLE__
	xr_framephase::add(xr_framephase::Render, phase_render_start);
#endif
#endif 
	Device.isRendering = false;

	if (record)
		frame_record.join[0] = CPU::QPC();
	{
#ifdef __APPLE__
		xr_framephase::Scope phase_wait(xr_framephase::Wait);
#endif
		PROF_EVENT("secondary_tasks.wait", PROF_CAT(Wait));
		secondary_tasks.wait();
	}
	if (record)
	{
		frame_record.join[1] = CPU::QPC();
		frame_record.frame = dwFrame;
	}

#ifdef __APPLE__
	if (startup_precache && xr_framephase::now_ns() - phase_pre_start >= 250000000)
	{
		const double startup_ms = double(xr_framephase::now_ns() - phase_pre_start) / 1e6;
		const auto phases = xr_framephase::snapshot();
		const auto textures = xr_texload::snapshot();
		auto phase_ms = [&](int p) { return double(phases.ns[p] - startup_phases.ns[p]) / 1e6; };
		auto texture_ms = [&](int p) { return double(textures.ns[p] - startup_textures.ns[p]) / 1e6; };
		char report[512];
		std::snprintf(report, sizeof(report),
			"slow precache frame=%u remaining=%u wall_ms=%.1f pre_ms=%.1f render_ms=%.1f game_ms=%.1f wait_ms=%.1f "
			"tex_loads=%llu tex_read_ms=%.1f tex_create_ms=%.1f tex_wait_ms=%.1f",
			dwFrame, startup_precache, startup_ms,
			phase_ms(xr_framephase::PreRender), phase_ms(xr_framephase::Render),
			phase_ms(xr_framephase::Game), phase_ms(xr_framephase::Wait),
			(unsigned long long)(textures.loads - startup_textures.loads),
			texture_ms(xr_texload::Read), texture_ms(xr_texload::Create), texture_ms(xr_texload::BindWait));
		xr_startup_trace(report);
	}
#endif

	if (psLua_ParallelGC_debug && psLua_ParallelGC && Device.LuaGCDebug)
	{
		Device.LuaGCDebug();
	}

#ifdef DEDICATED_SERVER
    u32 FrameEndTime = TimerGlobal.GetElapsed_ms();
    u32 FrameTime = (FrameEndTime - FrameStartTime);
    u32 DSUpdateDelta = 1000 / g_svDedicateServerUpdateReate;
    if (FrameTime < DSUpdateDelta)
        Sleep(DSUpdateDelta - FrameTime);
#endif
	if (!b_is_Active)
		Sleep(1);
}

#ifdef INGAME_EDITOR
void CRenderDevice::message_loop_editor()
{
    m_editor->run();
    m_editor_finalize(m_editor);
    xr_delete(m_engine);
}
#endif // #ifdef INGAME_EDITOR

void CRenderDevice::Screenshot()
{
	PROF_EVENT(PROF_CAT(IO));
	Render->Screenshot();
}

void CRenderDevice::message_loop()
{
#ifdef INGAME_EDITOR
    if (editor())
    {
        message_loop_editor();
        return;
    }
#endif
#ifdef __APPLE__
	while (!xr_quit_requested())
	{
		xr_pump_events();
		on_idle();
	}
#else
	MSG msg;
	PeekMessage(&msg, NULL, 0U, 0U, PM_NOREMOVE);
	while (msg.message != WM_QUIT)
	{
		if (PeekMessage(&msg, NULL, 0U, 0U, PM_REMOVE))
		{
			TranslateMessage(&msg);
			DispatchMessage(&msg);
			continue;
		}
		on_idle();
	}
#endif
}

void mt_DiscordThread(void*)
{
	while (true)
	{
		if (!pApp)
		{
			Msg("[Discord] pApp destroyed, killing thread");
			return;
		}

#ifdef __APPLE__
		// Discord presence is not part of the native build.
		Sleep(1000);
		continue;
#else
		//Discord
		if (use_discord && psDeviceFlags2.test(rsDiscord))
		{
			START_PROFILE("Discord", PROF_CAT(Network));
			discord_core->RunCallbacks();
			updateDiscordPresence();
			STOP_PROFILE;
			Sleep(int(discord_update_rate * 1000));
		}
		else
		{
			Sleep(1000); // Sleep for 1 second if Discord is not used or disabled
		}
#endif
	}
}

#ifdef __APPLE__
#include <pthread.h>
#include <mach/mach.h>
#include <mach/thread_policy.h>

// Opt-in DARWIN_THREAD_PRIORITY: a, b and c raise the render thread to
// user-interactive QoS and opt it out of priority decay. DXMT handles its own threads.
static void darwin_apply_render_thread_priority()
{
	const char* set = std::getenv("DARWIN_THREAD_PRIORITY");
	if (!set || (strcmp(set, "a") && strcmp(set, "b") && strcmp(set, "c")))
		return;
	const bool qos = pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0) == 0;
	thread_extended_policy_data_t policy = {FALSE};
	const bool fixed = thread_policy_set(pthread_mach_thread_np(pthread_self()), THREAD_EXTENDED_POLICY,
		(thread_policy_t)&policy, THREAD_EXTENDED_POLICY_COUNT) == KERN_SUCCESS;
	Msg("* DARWIN_THREAD_PRIORITY=%s: render thread qos=%d fixed=%d", set, qos, fixed);
}
#endif

void CRenderDevice::Run()
{
	// DUMP_PHASE;
	g_bLoaded = FALSE;
	Log("Starting engine...");
	thread_name("X-RAY Primary thread");
#ifdef __APPLE__
	darwin_apply_render_thread_priority();
#endif
	// Startup timers and calculate timer delta
	dwTimeGlobal = 0;
	Timer_MM_Delta = 0;
	{
		u32 time_mm = timeGetTime();
		while (timeGetTime() == time_mm); // wait for next tick
		u32 time_system = timeGetTime();
		u32 time_local = TimerAsync();
		Timer_MM_Delta = time_system - time_local;
	}

	// Start extra threads
	thread_spawn(mt_FreezeThread, "Freeze detecting thread", 0, 0);
	thread_spawn(mt_DiscordThread, "X-RAY Discord thread", 0, 0);

	// Message cycle
	seqAppStart.Process(rp_AppStart);

	//m_pRender->ClearTarget();
#ifdef __APPLE__
	xr_window_request_foreground(m_hWnd);
#else
	SetForegroundWindow(m_hWnd);
#endif
	message_loop();

	seqAppEnd.Process(rp_AppEnd);

	secondary_tasks.wait();
	ParticleWorkerCallback.clear();
}

u32 app_inactive_time = 0;
u32 app_inactive_time_start = 0;


void CRenderDevice::FrameMove()
{
	PROF_EVENT("Render: Frame Move", PROF_CAT(Rendering));

	if (InterlockedExchange(&g_monitor_list_dirty, 0))
		refresh_vid_monitor_list();

	dwFrame++;
	Core.dwFrame = dwFrame;
#ifdef __APPLE__
	if (dwFrame == 1)
		xr_mod_stats_report("first frame");
	xr_mod_stats_frame();
#endif
	renderdoc_poll_captures();
	dwTimeContinual = TimerMM.GetElapsed_ms() - app_inactive_time;
	if (psDeviceFlags.test(rsConstantFPS))
	{
		PROF_EVENT("Constant FPS", PROF_CAT(Debug));

		// 20ms = 50fps
		//fTimeDelta = 0.020f;
		//fTimeGlobal += 0.020f;
		//dwTimeDelta = 20;
		//dwTimeGlobal += 20;
		// 33ms = 30fps
		fTimeDelta = 0.033f;
		fTimeGlobal += 0.033f;
		dwTimeDelta = 33;
		dwTimeGlobal += 33;
	}
	else
	{
		PROF_EVENT("Timer FPS", PROF_CAT(Debug));

		// Timer
		float fPreviousFrameTime = Timer.GetElapsed_sec();
		Timer.Start(); // previous frame
		fTimeDelta = 0.1f * fTimeDelta + 0.9f * fPreviousFrameTime;
		// smooth random system activity - worst case ~7% error
		//fTimeDelta = 0.7f * fTimeDelta + 0.3f*fPreviousFrameTime; // smooth random system activity
		if (fTimeDelta > .1f)
			fTimeDelta = .1f; // limit to 15fps minimum
		if (fTimeDelta <= 0.f)
			fTimeDelta = EPS_S + EPS_S; // limit to 15fps minimum
		if (Paused())
			fTimeDelta = 0.0f;
		// u64 qTime = TimerGlobal.GetElapsed_clk();
		fTimeGlobal = TimerGlobal.GetElapsed_sec(); //float(qTime)*CPU::cycles2seconds;
		u32 _old_global = dwTimeGlobal;
		dwTimeGlobal = TimerGlobal.GetElapsed_ms();
		dwTimeDelta = dwTimeGlobal - _old_global;
	}

	// Frame move
	Statistic->EngineTOTAL.Begin();

	ShaderBus::frame_latch();
	
	START_PROFILE("Process seqFrame", PROF_CAT(GameLogic));
	Device.seqFrame.Process(rp_Frame);
	STOP_PROFILE;
	
	g_bLoaded = TRUE;
	
	Statistic->EngineTOTAL.End();
}

ENGINE_API BOOL bShowPauseString = TRUE;

void CRenderDevice::Pause(BOOL bOn, BOOL bTimer, BOOL bSound, LPCSTR reason)
{
	PROF_EVENT(PROF_CAT(GameLogic));

	static int snd_emitters_ = -1;

	if (g_bBenchmark)
		return;
#ifndef DEDICATED_SERVER
	if (bOn)
	{
		if (!Paused())
			bShowPauseString =
#ifdef INGAME_EDITOR
                editor() ? FALSE :
#endif // #ifdef INGAME_EDITOR
#ifdef DEBUG
                !xr_strcmp(reason, "li_pause_key_no_clip") ? FALSE :
#endif // DEBUG
				TRUE;

		if (bTimer && (!g_pGamePersistent || g_pGamePersistent->CanBePaused()))
		{
			g_pauseMngr().Pause(true);
#ifdef DEBUG
            if (!xr_strcmp(reason, "li_pause_key_no_clip"))
                TimerGlobal.Pause(FALSE);
#endif // DEBUG
		}

		if (bSound && ::Sound)
		{
			snd_emitters_ = ::Sound->pause_emitters(true);
#ifdef DEBUG
			// Log("snd_emitters_[true]",snd_emitters_);
#endif // DEBUG
		}
	}
	else
	{
		if (bTimer && g_pauseMngr().Paused())
		{
			fTimeDelta = EPS_S + EPS_S;
			g_pauseMngr().Pause(false);
		}

		if (bSound)
		{
			if (snd_emitters_ > 0) //avoid crash
			{
				snd_emitters_ = ::Sound->pause_emitters(false);
#ifdef DEBUG
				// Log("snd_emitters_[false]",snd_emitters_);
#endif
			}
			else
			{
#ifdef DEBUG
                Log("Sound->pause_emitters underflow");
#endif
			}
		}
	}

#endif
}

bool CRenderDevice::Paused()
{
	return g_pauseMngr().Paused();
}

void CRenderDevice::OnWM_Activate(WPARAM wParam, LPARAM lParam)
{
	u16 fActive = LOWORD(wParam);
	BOOL fMinimized = (BOOL)HIWORD(wParam);
	BOOL bActive = ((fActive != WA_INACTIVE) && (!fMinimized)) ? TRUE : FALSE;

	if (psDeviceFlags2.test(rsAlwaysActive) && g_screenmode != 2)
	{
		Device.b_is_Active = TRUE;

		if (Device.b_hide_cursor != bActive)
		{
			Device.b_hide_cursor = bActive;

			if (Device.b_hide_cursor)
			{
				ShowCursor(FALSE);
				if (m_hWnd)
				{
					RECT winRect;
					GetClientRect(m_hWnd, &winRect);
					MapWindowPoints(m_hWnd, nullptr, reinterpret_cast<LPPOINT>(&winRect), 2);
					ClipCursor(&winRect);
				}
				pInput->OnAppActivate();
			}
			else
			{
				ShowCursor(TRUE);
				ClipCursor(NULL);
				pInput->OnAppDeactivate();
			}
		}

		return;
	}

	if (bActive != Device.b_is_Active)
	{
		Device.b_is_Active = bActive;

		if (Device.b_is_Active)
		{
			Device.seqAppActivate.Process(rp_AppActivate);
			app_inactive_time += TimerMM.GetElapsed_ms() - app_inactive_time_start;

#ifndef DEDICATED_SERVER
# ifdef INGAME_EDITOR
            if (!editor())
# endif // #ifdef INGAME_EDITOR
			ShowCursor(FALSE);
			if (m_hWnd)
			{
				RECT winRect;
				GetClientRect(m_hWnd, &winRect);
				MapWindowPoints(m_hWnd, nullptr, reinterpret_cast<LPPOINT>(&winRect), 2);
				ClipCursor(&winRect);
			}
#endif // #ifndef DEDICATED_SERVER
		}
		else
		{
#ifdef __APPLE__
            xr_temporal_reset();
            xr_frame_generation_reset("inactive or minimized");
#endif
			app_inactive_time_start = TimerMM.GetElapsed_ms();
			Device.seqAppDeactivate.Process(rp_AppDeactivate);
			ShowCursor(TRUE);
			ClipCursor(NULL);
		}
	}
}

void CRenderDevice::AddSeqFrame(pureFrame* f, bool mt)
{
	PROF_EVENT(PROF_CAT(GameLogic));

	if (mt)
		seqFrameMT.Add(f, REG_PRIORITY_HIGH);
	else
		seqFrame.Add(f, REG_PRIORITY_LOW);
}

void CRenderDevice::RemoveSeqFrame(pureFrame* f)
{
	PROF_EVENT(PROF_CAT(GameLogic));

	seqFrameMT.Remove(f);
	seqFrame.Remove(f);
}

CLoadScreenRenderer::CLoadScreenRenderer()
	: b_registered(false)
{
}

void CLoadScreenRenderer::start(bool b_user_input)
{
	PROF_EVENT(PROF_CAT(UI));

	Device.seqRender.Add(this, 0);
	b_registered = true;
	b_need_user_input = b_user_input;
}

void CLoadScreenRenderer::stop()
{
	PROF_EVENT(PROF_CAT(UI));

	if (!b_registered)
		return;
	Device.seqRender.Remove(this);
	pApp->destroy_loading_shaders();
	b_registered = false;
	b_need_user_input = false;
}

void CLoadScreenRenderer::OnRender()
{
	PROF_EVENT(PROF_CAT(UI));
	RENDER_SCOPE(load_screen);

	pApp->load_draw_internal();
}

void CRenderDevice::CSecondVPParams::SetSVPActive(bool bState) //--#SM+#-- +SecondVP+
{
	isActive = bState;
	if (g_pGamePersistent != NULL)
		g_pGamePersistent->m_pGShaderConstants->m_blender_mode.z = (isActive ? 1.0f : 0.0f);
}

bool CRenderDevice::CSecondVPParams::IsSVPFrame() //--#SM+#-- +SecondVP+
{
	return IsSVPActive() && Device.dwFrame % frameDelay == 0;
}
