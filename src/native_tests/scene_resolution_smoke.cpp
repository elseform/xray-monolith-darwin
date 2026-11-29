// Check legacy scaler settings, display geometry, and temporal render dimensions.
#include "../xrEngine/scene_screen_res.h"
#include "../xrEngine/shared_user_config.h"
#include "../xrEngine/darwin/xr_display_modes.h"
#include "../Layers/xrRenderPC_R4/darwin/xr_temporal_scale.h"
#include "../Layers/xrRender/temporal_history.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL: %s (%s:%d)\n", #cond, __FILE__, __LINE__); \
        std::exit(1); \
    } \
} while (0)

namespace
{

void test_scaler_config_migration()
{
    for (auto original : {"d_scene_resolution 1280x720\nd_upscale_mode fixed\nd_scene_spatialscale metalfx\n",
                          "d_scene_spatialscale bilinear\nd_upscale_mode fixed\nd_scene_resolution match\n"})
    {
        const auto saved = xr_config::merge(std::string(original) + "mod_option 7\n", "d_upscale_mode off\n");
        CHECK(saved == "d_upscale_mode off\r\nmod_option 7\r\n");
    }
}

void test_duality_math()
{
    // Verify duality texel shift calculation using scene dimensions
    unsigned scene_w = 1920, scene_h = 1080;
    unsigned output_w = 2560, output_h = 1440;

    float blur = 0.5f;
    float duality_h = 0.05f;
    float duality_v = 0.05f;

    // Normalizing shifts by scene dimensions preserves exact blur radius
    float scene_one_x = 1.0f / float(scene_w);
    float scene_one_y = 1.0f / float(scene_h);
    float output_one_x = 1.0f / float(output_w);
    float output_one_y = 1.0f / float(output_h);

    CHECK(scene_one_x > output_one_x);
    CHECK(scene_one_y > output_one_y);

    // 16:9 aspect parity
    float scene_aspect = float(scene_w) / float(scene_h);
    float output_aspect = float(output_w) / float(output_h);
    CHECK(std::abs(scene_aspect - output_aspect) < 1e-4f);

    // Scale factors
    float scale_x = float(output_w) / float(scene_w);
    float scale_y = float(output_h) / float(scene_h);
    CHECK(std::abs(scale_x - 1.3333333f) < 1e-4f);
    CHECK(std::abs(scale_y - 1.3333333f) < 1e-4f);
}

void test_screen_res_policy()
{
    const unsigned sw = 1920, sh = 1080, ow = 2560, oh = 1440;

    // Scene pass: bound target is scene-sized, screen_res carries scene dimensions.
    CHECK(scene_screen_res_applies(sw, sh, ow, oh, sw, sh, false));
    // Half-resolution scene effect pass still addresses scene space.
    CHECK(scene_screen_res_applies(sw, sh, ow, oh, sw / 2, sh / 2, false));
    // Backbuffer / UI / final quad: output dimensions. UI vertex shaders divide by screen_res.zw.
    CHECK(!scene_screen_res_applies(sw, sh, ow, oh, ow, oh, false));
    // Legacy PP menu: UI drawn into a scene-sized target keeps output-space coordinates.
    CHECK(!scene_screen_res_applies(sw, sh, ow, oh, sw, sh, true));
    // Equal resolution is always baseline behaviour.
    CHECK(!scene_screen_res_applies(ow, oh, ow, oh, ow, oh, false));
    CHECK(!scene_screen_res_applies(ow, oh, ow, oh, ow / 2, oh / 2, false));
    CHECK(!scene_screen_res_applies(ow, oh, ow, oh, ow, oh, true));
}

void test_temporal_scale()
{
    unsigned rw = 0, rh = 0;
    CHECK(xr_temporal_render_size(0, 2560, 1440, rw, rh) && rw == 2560 && rh == 1440);
    CHECK(xr_temporal_render_size(1, 2560, 1440, rw, rh) && rw == 1706 && rh == 960);
    CHECK(xr_temporal_render_size(2, 2560, 1440, rw, rh) && rw == 1484 && rh == 836);
    CHECK(xr_temporal_render_size(3, 2560, 1440, rw, rh) && rw == 1280 && rh == 720);
    CHECK(xr_temporal_render_size(4, 2560, 1440, rw, rh) && rw == 854 && rh == 480);
    CHECK(xr_temporal_render_size(4, 3024, 1964, rw, rh) && rw == 1008 && rh == 656);
    CHECK(!xr_temporal_scale_exceeds(3024, 1964, 1008, 656) && xr_temporal_scale_exceeds(2560, 1440, 844, 476));
    CHECK(xr_temporal_render_size(1, 1920, 1080, rw, rh) && rw == 1280 && rh == 720);
    CHECK(xr_temporal_render_size(1, 3840, 2160, rw, rh) && rw == 2560 && rh == 1440);
    CHECK(!xr_temporal_render_size(1, 1921, 1080, rw, rh));
    CHECK(!xr_temporal_render_size(1, 1920, 1081, rw, rh));
    CHECK(xr_temporal_phase_count(100, 100) == 8);
    CHECK(xr_temporal_phase_count(200, 100) == 32);
    CHECK(xr_temporal_phase_count(1000, 100) == 128);
    CHECK(std::abs(xr_temporal_mip_bias(1706, 960, 2560, 1440) - std::log2(2.f / 3.f)) < 1e-3f);
    CHECK(std::abs(xr_temporal_mip_bias(1484, 900, 2560, 1440) - std::log2(0.625f)) < 1e-6f);
    CHECK(xr_temporal_mip_bias(2560, 1440, 2560, 1440) == 0.f);
    CHECK(xr_temporal_mip_bias(0, 960, 2560, 1440) == 0.f);
    CHECK(xr_temporal_mip_bias(3000, 1440, 2560, 1440) == 0.f);
    CHECK(xr_halton(0, 2) == 0.f);
    CHECK(xr_halton(1, 2) == 0.5f);
    CHECK(xr_halton(0, 2) - 0.5f == -0.5f);
    CHECK(xr_halton(1, 2) - 0.5f == 0.f);
    CHECK(xr_halton(0, 3) == 0.f);
}

void test_temporal_acceptance()
{
    using namespace xr_temporal;
    History h;
    Transforms<int> object;
    CHECK(!h.begin(0, true) && h.candidateFrame == invalid_frame);
    h.begin(1, false); object.stage(10, 1, h);
    CHECK(object.previous(10, h) == 10 && h.jitterIndex == 0);
    h.submission(false);
    CHECK(!h.finish(false) && h.pending() && h.acceptedFrame == invalid_frame);
    h.begin(2, false); object.stage(20, 2, h); h.submission(true);
    CHECK(h.jitterIndex == 0 && h.acceptedFrame == invalid_frame);
    CHECK(h.finish(false) && h.acceptedFrame == 2 && h.jitterIndex == 1 && !h.pending());
    h.begin(3, false); object.stage(30, 3, h);
    CHECK(object.previous(30, h) == 20);
    const auto before = h;
    CHECK(!h.begin(4, true) && !h.finish(true));
    CHECK(h.acceptedFrame == before.acceptedFrame && h.jitterIndex == before.jitterIndex &&
        h.reasons == before.reasons && h.candidateFrame == before.candidateFrame);
    CHECK(!h.finish(false)); // skipped/fallback doesn't publish candidate 30
    h.begin(5, false); object.stage(50, 5, h);
    CHECK(object.accepted == 20 && h.acceptedFrame == 2 && h.jitterIndex == 1);
    CHECK(object.previous(50, h) == 50); // reset uses current, preserves accepted
    h.submission(true); CHECK(h.finish(false));
    h.begin(6, false); object.stage(60, 6, h);
    CHECK(object.previous(60, h) == 50 && h.jitterIndex == 2);
    for (unsigned reason : {Created, Settings, Level, Precache, Camera, Skipped, Failed, Plan, InvalidTransforms})
    {
        h.reset(reason); CHECK((h.reasons & reason) && h.pending());
        h.submission(false); CHECK(!h.finish(false) && (h.reasons & reason));
        h.begin(++h.candidateFrame, false); h.submission(true); CHECK(h.finish(false) && !h.pending());
    }
    CHECK(xr_temporal_content_valid(1280, 720, 1290, 730, 2560, 1440));
    CHECK(!xr_temporal_content_valid(1281, 720, 1290, 730, 2560, 1440));
    CHECK(!xr_temporal_content_valid(1280, 720, 1278, 720, 2560, 1440));
    CHECK(!xr_temporal_content_valid(2, 2, 2, 2, 8, 8));
    CHECK(!xr_temporal_content_valid(0, 2, 2, 2, 2, 2));
    for (unsigned index = 0; index < 256; ++index)
    {
        const auto j = xr_temporal_jitter(index, 2560, 1440, 1706, 960);
        CHECK(j.pixelX >= -.5f && j.pixelX <= .5f && j.pixelY >= -.5f && j.pixelY <= .5f);
        CHECK(std::abs(j.clipX * 1706.f / 2.f - j.pixelX) < 1e-6f);
        CHECK(std::abs(j.clipY * -960.f / 2.f - j.pixelY) < 1e-6f);
        const auto repeat = xr_temporal_jitter(index + 19, 2560, 1440, 1706, 960);
        CHECK(j.pixelX == repeat.pixelX && j.pixelY == repeat.pixelY);
    }
    CHECK(xr_temporal_phase_count(100, 200, 100, 100) == 32);
    CHECK(xr_temporal_phase_count(2560, 1440, 1706, 960) == 19);
}

void test_display_modes()
{
    auto has_mode = [](const XrDisplayModeList& list, unsigned w, unsigned h)
    {
        for (unsigned i = 0; i < list.count; ++i)
            if (list.modes[i].w == w && list.modes[i].h == h)
                return true;
        return false;
    };

    // MacBook Pro 14" notched panel: below notch is exact 16:10 (3024x1890).
    unsigned uw = 0, uh = 0, fw = 0, fh = 0;
    xr_darwin_usable_size(3024, 1964, 74, uw, uh);
    CHECK(uw == 3024 && uh == 1890);
    xr_darwin_fit_supported_aspect(uw, uh, fw, fh);
    CHECK(fw == 3024 && fh == 1890);

    // MacBook Pro 16" notched panel: below notch is exact 16:10 (3456x2160).
    xr_darwin_usable_size(3456, 2234, 74, uw, uh);
    CHECK(uw == 3456 && uh == 2160);
    xr_darwin_fit_supported_aspect(uw, uh, fw, fh);
    CHECK(fw == 3456 && fh == 2160);

    // 4K 16:9 external display exposes both 16:9 native and pillarboxed 16:10 modes.
    const auto modes_4k = xr_darwin_build_vid_modes(3840, 2160);
    CHECK(has_mode(modes_4k, 3840, 2160));
    CHECK(has_mode(modes_4k, 3456, 2160));
    CHECK(has_mode(modes_4k, 3024, 1890));
    CHECK(has_mode(modes_4k, 1920, 1200));
    CHECK(has_mode(modes_4k, 1920, 1080));
    for (unsigned i = 0; i < modes_4k.count; ++i)
        CHECK(modes_4k.modes[i].w <= 3840 && modes_4k.modes[i].h <= 2160
              && (modes_4k.modes[i].w & 1u) == 0 && (modes_4k.modes[i].h & 1u) == 0);

    // 1440p 16:9 external display gets full-height 16:10 (2304x1440) and never overflows vertically.
    const auto modes_1440p = xr_darwin_build_vid_modes(2560, 1440);
    CHECK(has_mode(modes_1440p, 2560, 1440));
    CHECK(has_mode(modes_1440p, 2304, 1440));
    CHECK(has_mode(modes_1440p, 1920, 1200));
    CHECK(!has_mode(modes_1440p, 2560, 1600));
    for (unsigned i = 0; i < modes_1440p.count; ++i)
        CHECK(modes_1440p.modes[i].w <= 2560 && modes_1440p.modes[i].h <= 1440
              && (modes_1440p.modes[i].w & 1u) == 0 && (modes_1440p.modes[i].h & 1u) == 0);

    // MBP 14" below-notch gets native 16:10 + letterboxed 16:9 (3024x1700).
    const auto modes_mbp14 = xr_darwin_build_vid_modes(3024, 1890);
    CHECK(has_mode(modes_mbp14, 3024, 1890));
    CHECK(has_mode(modes_mbp14, 3024, 1700));
    CHECK(has_mode(modes_mbp14, 2560, 1600));
    CHECK(has_mode(modes_mbp14, 2560, 1440));
    CHECK(!has_mode(modes_mbp14, 3456, 2160));

    // Ultrawide 21:9 clamps default to 16:9 (2560x1440); 4:3 clamps default to 16:10 (1600x1000).
    xr_darwin_fit_supported_aspect(3440, 1440, fw, fh);
    CHECK(fw == 2560 && fh == 1440);
    xr_darwin_fit_supported_aspect(1600, 1200, fw, fh);
    CHECK(fw == 1600 && fh == 1000);

    // Saved 16:10 mode is preserved on a 16:9 display when it fits, and clamped when too tall.
    xr_darwin_clamp_to_monitor(1920, 1200, 2560, 1440, fw, fh);
    CHECK(fw == 1920 && fh == 1200);
    xr_darwin_clamp_to_monitor(3024, 1890, 2560, 1440, fw, fh);
    CHECK(fw == 2560 && fh == 1440);

    // MetalFX temporal accepts every generated 16:10 resolution.
    unsigned rw = 0, rh = 0;
    CHECK(xr_temporal_render_size(1, 3024, 1890, rw, rh) && rw == 2016 && rh == 1260);
    CHECK(xr_temporal_render_size(1, 3456, 2160, rw, rh) && rw == 2304 && rh == 1440);
    CHECK(xr_temporal_render_size(1, 2304, 1440, rw, rh) && rw == 1536 && rh == 960);
}

} // namespace

int main(int argc, char** argv)
{
    test_scaler_config_migration();
    test_duality_math();
    test_screen_res_policy();
    test_temporal_scale();
    test_temporal_acceptance();
    test_display_modes();
    std::printf("PASS: scene_resolution_smoke\n");
    return 0;
}
