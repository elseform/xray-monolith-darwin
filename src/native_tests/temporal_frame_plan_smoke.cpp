// CPU-only checks of the production declaration graph. No renderer or profile.
#include "../Layers/xrRenderPC_R4/darwin/temporal_frame_plan.h"
#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace r4_temporal;
#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "FAIL: %s line %d\n", #condition, __LINE__); std::exit(1); } } while (0)

static FramePlan plan(unsigned features = 0)
{
    FramePlan result;
    result.configure({{1484, 836}, {2560, 1440}, features});
    const auto validation = result.validate();
    if (!validation.valid) std::fprintf(stderr, "invalid plan: %s\n", validation.error);
    CHECK(validation.valid);
    return result;
}
static std::size_t index(Resource id) { return static_cast<std::size_t>(id); }
static std::size_t index(Phase phase) { return static_cast<unsigned>(phase) - 1; }

int main()
{
    struct Case { unsigned features; std::uint64_t bytes; Phase boundary; };
    const Case cases[] = {
        {0, 253503488, Phase::PresentationEffects},
        {SsfxBloom | PostBlur, 230621320, Phase::PresentationEffects},
        {SsfxBloom | PostBlur | MaskLens, 230931476, Phase::PresentationEffects},
        {Sharpen | WorldBlur | Late | Distortion, 333576384, Phase::LateOptics},
        {4095, 333576384, Phase::LateOptics}
    };
    for (const auto& expected : cases)
    {
        const auto p = plan(expected.features);
        std::printf("gates=%u peak=%llu phase=%u\n", expected.features,
            static_cast<unsigned long long>(p.conservative_peak_bytes()), unsigned(p.conservative_peak_phase()));
        CHECK(p.conservative_peak_bytes() == expected.bytes);
        CHECK(p.conservative_peak_phase() == expected.boundary);
    }
    std::uint64_t minimum = std::numeric_limits<std::uint64_t>::max(), maximum = 0;
    for (unsigned features = 0; features < 4096; ++features)
    {
        auto p = plan(features);
        const auto peak = p.conservative_peak_bytes();
        if (peak < minimum) minimum = peak;
        if (peak > maximum) maximum = peak;
    }
    CHECK(minimum == 220944520 && maximum == 333576384);

    auto broken = plan();
    broken.resources()[index(Resource::OutputMotion)].active.width = 1484;
    CHECK(!broken.validate().valid);
    broken = plan();
    broken.resources()[index(Resource::OutputMotion)].format = Format::RGBA8;
    CHECK(!broken.validate().valid);
    broken = plan();
    broken.resources()[index(Resource::OutputSceneColor)].usage &= ~Write;
    CHECK(!broken.validate().valid);
    broken = plan();
    auto& scene = broken.passes()[index(Phase::SceneWorld)];
    scene.outputs[scene.output_count++] = Resource::SceneColor;
    CHECK(!broken.validate().valid);
    broken = plan();
    broken.passes()[index(Phase::WorldHoldouts)].update = Resource::ScenePosition;
    CHECK(!broken.validate().valid);
    broken = plan();
    --broken.passes()[index(Phase::SceneWorld)].output_count;
    CHECK(!broken.validate().valid);
    broken = plan();
    auto& late = broken.passes()[index(Phase::LateOptics)];
    late.inputs[late.input_count++] = Resource::BlurHalfV;
    CHECK(!broken.validate().valid); // scope cannot depend on later post pyramids
    broken = plan(Late);
    broken.resources()[index(Resource::ScopeExclusion)].last = Phase::LateOptics;
    CHECK(!broken.validate().valid);
    broken = plan();
    broken.passes()[index(Phase::LateOptics)].history = History::AcceptMain;
    CHECK(!broken.validate().valid);
    broken = plan();
    broken.passes()[index(Phase::TemporalUpscale)].history = History::ScopePip;
    CHECK(!broken.validate().valid);
    broken = plan();
    broken.resources()[index(Resource::ScopeImage)].history = History::ConsumeMain;
    CHECK(!broken.validate().valid);
    broken = plan();
    broken.resources()[index(Resource::OutputDepth)].alias_group = 1;
    broken.resources()[index(Resource::LateDepth)].alias_group = 1;
    CHECK(!broken.validate().valid);
    // Inclusive boundaries cannot share storage, but disjoint lifetimes can.
    broken = plan();
    broken.resources()[index(Resource::SceneColor)].alias_group = 1;
    broken.resources()[index(Resource::FinalSceneColor)].alias_group = 1;
    CHECK(broken.validate().valid);
    broken = plan();
    broken.resources()[index(Resource::SceneColor)].allocation.width += 64;
    CHECK(broken.validate().valid); // active extent is independent of allocation
    broken.configure({{1485, 836}, {2560, 1440}, 0});
    CHECK(!broken.validate().valid);
    broken.configure({{2562, 1440}, {2560, 1440}, 0});
    CHECK(!broken.validate().valid);
    broken.configure({{0, 0}, {2560, 1440}, 0});
    CHECK(!broken.validate().valid);
    std::puts("temporal frame plan: all 4096 storage gates and migration hazards passed");
}
