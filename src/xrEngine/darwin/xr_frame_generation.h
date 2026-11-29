#pragma once
// Engine thread only. Both option surfaces read this same effective state.
struct XrFrameGenerationState
{
    int requested = 0;
    bool effective = false;
    unsigned pending = 0;
    unsigned long long real_count = 0, generated_count = 0;
    double real_time = 0, generated_time = 0;
    char reason[160] = "disabled";
};
extern XrFrameGenerationState g_xr_frame_generation;
bool xr_frame_generation_supported();
void xr_frame_generation_present();
void xr_frame_generation_reset(const char* reason);
