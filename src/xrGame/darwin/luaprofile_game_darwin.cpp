// native port: game side of the Lua profile capture (xrEngine/darwin/xr_luaprofile_darwin.cpp): the game
// script state, the header lines that make a capture self-describing and the per-frame context columns.
#include "pch_script.h"
#include "Level.h"
#include "ai_space.h"
#include "script_engine.h"
#include "mt_config.h"
#include "xrEngine/device.h"
#include "xrEngine/xr_object_list.h"
#include "UIGameCustom.h"

#include <string>

extern int psLUA_GCSTEP;
extern int psLua_ParallelGCStep;
extern int psLua_ParallelGC_CallAmount;
extern BOOL psLua_ParallelGC;

// The game script state, or null outside a level.
lua_State* luaprofile_game_state()
{
    if (!g_pGameLevel)
        return nullptr;
    return ai().script_engine().lua();
}

std::string luaprofile_game_context()
{
    char line[512];
    std::string context;
    std::snprintf(line, sizeof(line),
                  "# lua_gcstep=%d lua_parallel_gc=%d lua_parallel_gcstep=%d lua_parallel_gc_call_amount=%d "
                  "mt_script_gc=%d\n",
                  psLUA_GCSTEP, psLua_ParallelGC ? 1 : 0, psLua_ParallelGCStep, psLua_ParallelGC_CallAmount,
                  g_mt_config.test(mtLUA_GC) ? 1 : 0);
    context += line;
    std::snprintf(line, sizeof(line), "# level=%s\n", g_pGameLevel ? Level().name().c_str() : "");
    context += line;
    return context;
}

// native port: last engine time (ms) the actor was hit or fired a weapon; set from CActor.
static u32 s_actor_combat_ms = 0;
constexpr u32 kCombatWindowMs = 10000;

void luaprofile_note_actor_combat()
{
    s_actor_combat_ms = Device.dwTimeGlobal ? Device.dwTimeGlobal : 1;
}

// Values for the luaprofile_frame_context_columns() columns of the current frame.
const char* luaprofile_frame_context_columns()
{
    return "paused,ui,combat,objects";
}

std::string luaprofile_game_frame_context()
{
    const bool paused = Device.Paused();
    CUIGameCustom* ui = g_pGameLevel ? CurrentGameUI() : nullptr;
    const bool dialog = ui && ui->TopInputReceiver() != nullptr;
    const bool combat = s_actor_combat_ms != 0 && Device.dwTimeGlobal - s_actor_combat_ms < kCombatWindowMs;
    const unsigned objects = g_pGameLevel ? g_pGameLevel->Objects.o_count() : 0;
    char line[64];
    std::snprintf(line, sizeof(line), "%d,%d,%d,%u", paused ? 1 : 0, dialog ? 1 : 0, combat ? 1 : 0, objects);
    return line;
}

// Current level name, empty outside a level.
std::string luaprofile_game_level()
{
    return g_pGameLevel ? std::string(Level().name().c_str()) : std::string();
}
