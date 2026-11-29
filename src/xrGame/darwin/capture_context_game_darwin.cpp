// native port: logs where and when a Metal frame capture was requested, so a .gputrace can be matched to
// its level, game time, weather and camera through the session log.
#include "pch_script.h"
#include "Level.h"
#include "date_time.h"
#include "xrEngine/device.h"
#include "xrEngine/Environment.h"
#include "xrEngine/IGame_Persistent.h"

void capture_log_game_context()
{
    if (!g_pGameLevel || !g_pGamePersistent)
    {
        Msg("[Capture] device_frame=%u level=none", Device.dwFrame);
        return;
    }
    u32 years, months, days, hours, minutes, seconds, ms;
    split_time(Level().GetGameTime(), years, months, days, hours, minutes, seconds, ms);
    CEnvironment& env = g_pGamePersistent->Environment();
    const float rain = env.CurrentEnv ? env.CurrentEnv->rain_density : 0.f;
    const float fog = env.CurrentEnv ? env.CurrentEnv->fog_density : 0.f;
    const Fvector& p = Device.vCameraPosition;
    const Fvector& d = Device.vCameraDirection;
    Msg("[Capture] device_frame=%u level=%s game_time=%02u.%02u.%04u %02u:%02u weather=%s wfx=%d rain=%.2f "
        "fog=%.3f camera=%.2f,%.2f,%.2f dir=%.2f,%.2f,%.2f",
        Device.dwFrame, Level().name().c_str(), days, months, years, hours, minutes, env.GetWeather().c_str(),
        env.IsWFXPlaying() ? 1 : 0, rain, fog, p.x, p.y, p.z, d.x, d.y, d.z);
}
