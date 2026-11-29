// Darwin F11 submenus: Rendering mirrors Graphics -> Basic; Diagnostics holds
// renderer status, GPU/frame-time captures, Lua profiling and memory logging.
#define IMGUI_DISABLE_OBSOLETE_KEYIO
#include <imgui.h>

#include "xr_imgui_darwin.h"
#include "launcher/xr_app_settings.h"
#include "xr_scene_scaler.h"
#include "xr_frame_generation.h"
#include "xr_memory.h"
#include "../../xrCore/DarwinEnv.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

// Implemented in xr_window_platform_darwin.mm: Metal capture (see xr_window_platform.h).
bool xr_metal_capture_available();
bool xr_capture_frame_request(std::string& message);
// Implemented in xrGame (native port): logs level, game time, weather and camera for a requested capture.
void capture_log_game_context();
// Implemented in device.cpp (native port): on-request frame-time capture.
extern int g_frametime_length_s;
bool frametime_capture_active();
void frametime_toggle_capture(std::string& message);
// Implemented in xr_luaprofile_darwin.cpp (native port/native port): on-request Lua profile capture.
extern int g_luaprofile_interval_ms;
extern int g_luaprofile_segment_s;
extern int g_luaprofile_auto;
bool luaprofile_session_active();
void luaprofile_toggle_session(std::string& message);

namespace
{
// A capture waits until the editor is gone from the presented frame.
constexpr double kCaptureSettleSeconds = 0.5;

struct MenuState
{
    std::string message;
    bool message_is_error = false;

    bool hide_editor = false; // set by a control that starts something; applied in frame()
    bool lighting_pending = false;
    bool capture_pending = false;
    std::chrono::steady_clock::time_point capture_at;
} g;

void set_message(const std::string& text, bool is_error)
{
    g.message = text;
    g.message_is_error = is_error;
}

struct Choice
{
    const char* token;
    const char* label;
};

template<std::size_t N>
const char* token_combo(const char* label, const char* current, const Choice (&choices)[N], std::size_t count = N)
{
    const char* preview = current;
    for (const Choice& choice : choices)
        if (std::strcmp(choice.token, current) == 0)
            preview = choice.label;
    const char* selected = nullptr;
    if (ImGui::BeginCombo(label, preview))
    {
        for (std::size_t i = 0; i < count; ++i)
        {
            const bool active = std::strcmp(choices[i].token, current) == 0;
            if (ImGui::Selectable(choices[i].label, active) && !active)
                selected = choices[i].token;
        }
        ImGui::EndCombo();
    }
    return selected;
}

void queue_option(const char* command, const char* value)
{
    const std::string line = std::string(command) + " " + value;
    xr_console_execute(line.c_str()); // copies the payload; runs at the next frame boundary
}

std::string resolution_label(const std::string& token, bool show_aspect)
{
    if (token == "match")
        return "Same as screen";
    if (!show_aspect)
        return token;
    unsigned w = 0, h = 0;
    if (std::sscanf(token.c_str(), "%ux%u", &w, &h) == 2 && w > 0 && h > 0)
    {
        const double aspect = double(w) / double(h);
        if (std::abs(aspect - 16.0 / 9.0) < 0.02)
            return token + " (16:9)";
        if (std::abs(aspect - 16.0 / 10.0) < 0.02)
            return token + " (16:10)";
    }
    return token;
}

std::string resolution_combo(const char* label, const std::string& current, const std::vector<std::string>& choices,
                             bool show_aspect = false)
{
    std::string selected;
    const std::string preview = resolution_label(current, show_aspect);
    if (ImGui::BeginCombo(label, preview.c_str()))
    {
        for (const std::string& choice : choices)
        {
            const std::string item = resolution_label(choice, show_aspect);
            if (ImGui::Selectable(item.c_str(), choice == current) && choice != current)
                selected = choice;
        }
        ImGui::EndCombo();
    }
    return selected;
}

void rendering_controls()
{
    const XrDarwinDisplayOptions display = xr_imgui_display_options();
    const XrSceneScalerState& state = g_xr_scene_scaler;
    static const Choice kScreenModes[] = {{"fullscreen", "Fullscreen"}, {"borderless", "Borderless"},
                                          {"windowed", "Windowed"}};
    static const Choice kScaling[] = {{"off", "Off"}, {"temporal", "MetalFX Temporal"}};
    static const Choice kPresets[] = {{"native", "Native (100%)"}, {"quality", "Quality (66.7%)"},
                                      {"balanced", "Balanced (58%)"}, {"performance", "Performance (50%)"},
                                      {"ultra", "Ultra Performance (33%)"}};
    const bool temporal = display.upscale_mode == "temporal";
    if (const char* selected = token_combo("Screen mode", display.screen_mode.c_str(), kScreenModes))
        queue_option("rs_screenmode", selected);
    const std::string screen = resolution_combo("Screen resolution", display.screen_resolution, display.screen_resolutions, true);
    if (!screen.empty())
        queue_option("vid_mode", screen.c_str());

    if (const char* selected = token_combo("Scaling", display.upscale_mode.c_str(), kScaling))
        queue_option("d_upscale_mode", selected);

    ImGui::BeginDisabled(!temporal);
    if (const char* selected = token_combo("Temporal quality", display.temporal_preset.c_str(), kPresets))
        queue_option("d_temporal_preset", selected);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Render size as a share of the screen. Native only anti-aliases.");
    float sharpness = state.temporal_sharpness;
    if (ImGui::SliderFloat("Temporal sharpness", &sharpness, 0.f, 2.f, "%.1f", ImGuiSliderFlags_AlwaysClamp))
    {
        char value[32];
        std::snprintf(value, sizeof(value), "%.1f", sharpness);
        queue_option("d_temporal_sharpness", value);
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("0 bypasses sharpening; 2 is strongest. Applies next frame without a device reset; "
                          "late PDA/sights and UI stay unchanged.");

    float reactive[4] = {display.temporal_reactive[0], display.temporal_reactive[1], display.temporal_reactive[2],
                         display.temporal_reactive[3]};
    bool reactive_changed = false;
    bool reactive_on = reactive[3] > 0.f;
    if (ImGui::Checkbox("Reactive mask", &reactive_on))
    {
        reactive[3] = reactive_on ? 1.f : 0.f;
        reactive_changed = true;
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Tells MetalFX to trust the current frame over history where forward draws change the scene, "
                          "such as particles and muzzle flashes. Water and rain are already in the snapshot.");
    ImGui::BeginDisabled(!reactive_on);
    reactive_changed |= ImGui::SliderFloat("Reactive strength", &reactive[0], 0.f, 4.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Scales how strongly forward-pass changes mark pixels (auto-normalized in SDR). Default 1.");
    reactive_changed |= ImGui::SliderFloat("Reactive foliage", &reactive[1], 0.f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Minimum mask on foliage tagged by a compatible motion shader. "
                          "0 leaves those pixels to the color comparison. Default 0.");
    reactive_changed |= ImGui::SliderFloat("Reactive cap", &reactive[2], 0.f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Upper limit of the mask; below 1 keeps some history everywhere. Default 0.9.");
    ImGui::EndDisabled();
    if (reactive_changed)
    {
        char value[96];
        std::snprintf(value, sizeof(value), "%.2f,%.2f,%.2f,%.0f", reactive[0], reactive[1], reactive[2], reactive[3]);
        queue_option("d_temporal_reactive", value);
    }
    ImGui::EndDisabled();

    // Each r__tf_mipbias change recreates every sampler, so write it once on release, not per drag frame.
    static float mip_bias_edit = 0.f;
    static bool mip_bias_dragging = false;
    if (!mip_bias_dragging)
        mip_bias_edit = display.mip_bias;
    ImGui::BeginDisabled(temporal);
    ImGui::SliderFloat("Mip bias", &mip_bias_edit, -2.f, 0.5f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    mip_bias_dragging = !temporal && ImGui::IsItemActive();
    if (!temporal && ImGui::IsItemDeactivatedAfterEdit())
    {
        char value[32];
        std::snprintf(value, sizeof(value), "%.2f", mip_bias_edit);
        queue_option("r__tf_mipbias", value);
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    {
        if (temporal)
        {
            const bool reduced = state.scene_w && state.output_w && state.scene_w < state.output_w;
            const float auto_bias = reduced ? std::log2(float(state.scene_w) / float(state.output_w)) : 0.f;
            ImGui::SetTooltip("Managed automatically in Temporal mode as log2(render/output). "
                              "Effective now: %.2f. User Mip bias applies only in Off mode.", auto_bias);
        }
        else
        {
            ImGui::SetTooltip("Texture LOD bias for Off mode; negative is sharper but can crawl. "
                              "Effective now: %.2f. Applies on release; recreates samplers.", display.mip_bias);
        }
    }

    bool frame_generation = g_xr_frame_generation.requested != 0;
    if (ImGui::Checkbox("MetalFX Framegen", &frame_generation))
        queue_option("d_frame_gen", frame_generation ? "1" : "0");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Adds an intermediate displayed frame when supported. May add input latency. "
                          "Requires macOS 26 and device support; MSAA bypasses it.");
    bool vsync = display.vsync;
    if (ImGui::Checkbox("VSync", &vsync))
        queue_option("rs_v_sync", vsync ? "on" : "off");
    if (ImGui::MenuItem("Lighting editor", nullptr, false, display.level_loaded))
    {
        g.lighting_pending = true;
        g.hide_editor = true;
    }
}

void rendering_diagnostics()
{
    const XrSceneScalerState& state = g_xr_scene_scaler;
    ImGui::SeparatorText("Rendering status");
    ImGui::TextDisabled("Render: %ux%u. Output: %ux%u", state.scene_w, state.scene_h, state.output_w, state.output_h);
    if (state.mode == 0)
        ImGui::TextUnformatted("Scaling: Off");
    else
        ImGui::TextWrapped("Temporal: %s", state.reason[0] ? state.reason : "active");
    ImGui::TextDisabled("MetalFX interpolation: %s", xr_frame_generation_supported() ? "supported" : "unavailable");
    ImGui::TextWrapped("Framegen requested: %s. Effective: %s - %s", g_xr_frame_generation.requested ? "on" : "off",
        g_xr_frame_generation.effective ? "on" : "off", g_xr_frame_generation.reason);
    ImGui::TextDisabled("Pending: %u. Presented real/generated: %llu/%llu", g_xr_frame_generation.pending,
        g_xr_frame_generation.real_count, g_xr_frame_generation.generated_count);
}

void menu()
{
    if (ImGui::BeginMenu("Darwin"))
    {
        if (ImGui::BeginMenu("Rendering"))
        {
            rendering_controls();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Diagnostics"))
        {
            rendering_diagnostics();
            ImGui::SeparatorText("Captures & Logging");
            const bool capture_ready = xr_metal_capture_available();
            if (ImGui::MenuItem("Capture frame", nullptr, g.capture_pending, capture_ready && !g.capture_pending))
            {
                g.capture_pending = true;
                g.hide_editor = true;
                g.capture_at = std::chrono::steady_clock::now() +
                               std::chrono::milliseconds(static_cast<int>(kCaptureSettleSeconds * 1000.0));
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip(capture_ready
                    ? "Closes this editor and captures the game frame right after, without the editor, into the "
                      "installation folder. Console: d_capture_frame."
                    : "Metal capture is not available in this session: turn it on in the launcher's Debug page; "
                      "the launcher restarts automatically.");

            const bool recording = frametime_capture_active();
            ImGui::TextUnformatted("Frame-time capture");
            ImGui::SameLine();
            if (ImGui::Button(recording ? "Stop##frametime" : "Start##frametime"))
            {
                std::string message;
                frametime_toggle_capture(message);
                set_message(message, false);
                g.hide_editor = !recording && frametime_capture_active();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Records frame times from now for the length below, or until Stop, into a CSV in "
                                  "the logs folder. Start closes this editor. Console: d_frametime.");
            ImGui::SetNextItemWidth(120.0f);
            if (ImGui::InputInt("Length (s)##frametime", &g_frametime_length_s, 10, 60))
                g_frametime_length_s = g_frametime_length_s < 1 ? 1 : (g_frametime_length_s > 3600 ? 3600 : g_frametime_length_s);

            const bool session = luaprofile_session_active();
            ImGui::TextUnformatted("Lua profile");
            ImGui::SameLine();
            if (ImGui::Button(session ? "Stop##luaprofile" : "Start##luaprofile"))
            {
                std::string message;
                luaprofile_toggle_session(message);
                set_message(message, false);
                g.hide_editor = !session && luaprofile_session_active();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Records normal play until Stop or quit, at one sample interval, with frame "
                                  "times and per-frame context (paused, UI open, combat, objects). Files are written "
                                  "per segment; level changes are fine (luaprofile_session_<epoch>.txt lists them). "
                                  "Start closes this editor. Console: d_luaprofile.");
            ImGui::BeginDisabled(session);
            ImGui::TextUnformatted("Interval");
            ImGui::SameLine();
            ImGui::RadioButton("2 ms##luaprofile", &g_luaprofile_interval_ms, 2);
            ImGui::SameLine();
            ImGui::RadioButton("5 ms##luaprofile", &g_luaprofile_interval_ms, 5);
            ImGui::SetNextItemWidth(120.0f);
            if (ImGui::InputInt("Segment (s)##luaprofile", &g_luaprofile_segment_s, 60, 300))
                g_luaprofile_segment_s = g_luaprofile_segment_s < 60 ? 60 : (g_luaprofile_segment_s > 3600 ? 3600 : g_luaprofile_segment_s);
            ImGui::EndDisabled();
            bool auto_start = g_luaprofile_auto != 0;
            if (ImGui::Checkbox("Start in every level##luaprofile", &auto_start))
                g_luaprofile_auto = auto_start ? 1 : 0;
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Saved. Starts a session automatically once a level is loaded; Stop pauses it until "
                                  "the next launch. Console: d_luaprofile_auto.");

            bool memory_log = g_mem_log != 0;
            if (ImGui::Checkbox("Memory log", &memory_log))
                xr_console_execute(memory_log ? "d_mem_log on" : "d_mem_log off");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Saved. Logs process footprint, texture state and pressure every 60 s, at "
                                  "level-load boundaries and on pressure changes. Console: d_mem_log.");

            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }
    if (g.capture_pending)
    {
        const double left = std::chrono::duration<double>(g.capture_at - std::chrono::steady_clock::now()).count();
        ImGui::TextDisabled("capturing in %.1f s", left > 0.0 ? left : 0.0);
    }
    if (!g.message.empty())
    {
        if (g.message_is_error)
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.4f, 0.4f, 1.0f));
        ImGui::TextUnformatted(g.message.c_str());
        if (g.message_is_error)
            ImGui::PopStyleColor();
    }
}

// Runs every active frame, also while the editor is hidden, so the countdown finishes.
void frame(bool shown)
{
    if (g.hide_editor)
    {
        g.hide_editor = false;
        if (shown)
            xr_imgui_hide_editor();
    }
    if (g.lighting_pending)
    {
        g.lighting_pending = false;
        if (!xr_imgui_open_lighting_editor())
            set_message("Lighting editor is unavailable without a loaded level and its UI script.", true);
    }
    if (g.capture_pending && std::chrono::steady_clock::now() >= g.capture_at)
    {
        g.capture_pending = false;
        std::string message;
        const bool requested = xr_capture_frame_request(message);
        if (requested)
            capture_log_game_context();
        set_message(message, !requested);
    }
}
} // namespace

void xr_imgui_install_darwin_menu()
{
    xr_imgui_set_extension(&menu, &frame);
}
