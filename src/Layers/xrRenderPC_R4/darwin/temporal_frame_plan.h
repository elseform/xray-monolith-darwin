#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// Fixed target graph, not a scheduler. Until the pass migrations finish, legacy
// calls consume these declarations without executing them in target order.
namespace r4_temporal
{
enum class Phase : std::uint8_t
{
    SceneWorld = 1, WorldHoldouts, TemporalPrepare, TemporalUpscale,
    OutputAuxiliaries, TemporalSharpen, WorldComposite, WorldMotionBlur,
    LateOptics, PostPyramids, PresentationEffects, UIAndPresent, Count
};
inline constexpr std::array<const char*, 12> phase_names = {
    "SceneWorld", "WorldHoldouts", "TemporalPrepare", "TemporalUpscale",
    "OutputAuxiliaries", "TemporalSharpen", "WorldComposite", "WorldMotionBlur",
    "LateOptics", "PostPyramids", "PresentationEffects", "UIAndPresent"};
enum class Domain : std::uint8_t { Scene, Output, Pyramid, Imported };
enum class Format : std::uint8_t { RGBA16F, RGBA8, R8, RG16F, D32F, D24S8, RG8, R32F, OwnerDefined };
enum Usage : unsigned { Read = 1, Target = 2, Depth = 4, Write = 8 };
enum class History : std::uint8_t { Ignore, ConsumeMain, AcceptMain, SceneEffects, ScopePip, FrameGeneration };
enum class Gate : std::uint8_t
{
    Always, Sharpen, WorldBlur, Late, Distortion, Volume, Sunshafts, Fog,
    Blur, SsfxBloom, FallbackBloom, Lens, HdrWorking, HdrBloom, HdrFlare
};
// Independent storage gates from the inventory. Fallback bloom implies Blur;
// Lens requires SSFX bloom; the HDR working pair exists if either source does.
enum Feature : unsigned
{
    SsfxBloom = 1 << 0, MaskLens = 1 << 1, PostBlur = 1 << 2,
    Sharpen = 1 << 3, WorldBlur = 1 << 4, Late = 1 << 5,
    Distortion = 1 << 6, Volume = 1 << 7, Sunshafts = 1 << 8,
    Fog = 1 << 9, HdrBloom = 1 << 10, HdrFlare = 1 << 11
};
struct Extent
{
    unsigned width = 0, height = 0;
    constexpr bool operator==(const Extent&) const = default;
    constexpr std::uint64_t pixels() const { return std::uint64_t(width) * height; }
};
struct Config
{
    Extent scene, output;
    unsigned features = 0;
    constexpr bool operator==(const Config&) const = default;
};
// A resource's single writer is its phase owner; geometry/lighting updates
// inside SceneWorld and ping-pong work inside a phase share that ownership.
// Imported owners keep their own allocations and histories. They do not count
// toward the transient payload ceiling.
enum class Resource : std::uint8_t
{
    SceneColor, SceneDepth, SceneMotion, ScenePosition, SceneHeat, SceneFlags,
    OutputSceneColor, OutputDepth, LateDepth, OutputMotion, OutputPosition,
    OutputPostPosition, OutputHeat, OutputFlags, OutputSharpScene,
    OutputWorldColor, OutputBlurredWorld, WorldMotion, OutputComposedColor, LateSnapshot,
    ScopeBlurH, ScopeBlur, ScopeExclusion,
    PresentationScratch, FinalSceneColor, DistortionScene, DistortionOutput,
    VolumetricHoldout, VolumeScratch, SunshaftHoldout, SunshaftScratch,
    FogHoldout, FogQuarter, FogHalf,
    BlurHalfH, BlurHalfV, BlurQuarterH, BlurQuarterV, BlurEighthH, BlurEighthV,
    LegacyBloom1, LegacyBloom2, Lum64, Lum8, FallbackBloom, FallbackBloomScratch,
    Bloom1, BloomDown2, BloomDown4, BloomDown8, BloomDown16, BloomDown32,
    BloomDown64, BloomUp4, BloomUp8, BloomUp16, BloomUp32, BloomLens,
    HdrHalf0, HdrHalf1, HdrBloomSource, HdrFlareSource,
    SceneEffectInputs, SceneEmissive, SceneOcclusion, SceneHardwareDepth, ScopeImage, LuminanceHistory,
    FrameGenerationHistory, Count
};
enum class Size : std::uint8_t { Scene, Output, Scene2, Scene4, Scene8, Scene16, Scene32, Scene64,
    Output2, Output4, Output8, Output16, Output32, Output64, Fixed256, Fixed64, Fixed8, Fixed1, OwnerDefined };
struct ResourceDecl
{
    Resource id;
    const char* name;
    Domain domain;
    Format format;
    unsigned usage;
    Phase first, last;
    Gate gate = Gate::Always;
    History history = History::Ignore;
    Size size = Size::Output;
    bool imported = false;
    Extent active{}, allocation{};
    unsigned alias_group = 0; // zero means a dedicated allocation
};
inline constexpr unsigned rt = Read | Target, ds = Read | Depth;
// Inclusive content lifetimes and conservative formats from the Step 1 table.
// No aliasing or allocation reuse is assumed, including within a phase.
inline constexpr auto resource_declarations = std::to_array<ResourceDecl>({
    {Resource::SceneColor, "sceneColor", Domain::Scene, Format::RGBA16F, rt, Phase::SceneWorld, Phase::TemporalUpscale, Gate::Always, History::Ignore, Size::Scene, false},
    {Resource::SceneDepth, "sceneDepth", Domain::Scene, Format::D32F, ds, Phase::SceneWorld, Phase::WorldComposite, Gate::Always, History::Ignore, Size::Scene, false},
    {Resource::SceneMotion, "sceneMotion", Domain::Scene, Format::RG16F, rt, Phase::SceneWorld, Phase::OutputAuxiliaries, Gate::Always, History::Ignore, Size::Scene, false},
    {Resource::ScenePosition, "scenePosition", Domain::Scene, Format::RGBA16F, rt, Phase::SceneWorld, Phase::OutputAuxiliaries, Gate::Always, History::Ignore, Size::Scene, false},
    {Resource::SceneHeat, "sceneHeat", Domain::Scene, Format::RGBA8, rt, Phase::SceneWorld, Phase::OutputAuxiliaries, Gate::Always, History::Ignore, Size::Scene, false},
    {Resource::SceneFlags, "sceneFlags", Domain::Scene, Format::RG8, rt, Phase::SceneWorld, Phase::OutputAuxiliaries, Gate::Always, History::Ignore, Size::Scene, false},
    {Resource::OutputSceneColor, "outputSceneColor", Domain::Output, Format::RGBA16F, rt | Write, Phase::TemporalUpscale, Phase::LateOptics, Gate::Always, History::Ignore, Size::Output, false},
    {Resource::OutputDepth, "outputDepth", Domain::Output, Format::R32F, rt, Phase::OutputAuxiliaries, Phase::PresentationEffects, Gate::Always, History::Ignore, Size::Output, false},
    {Resource::LateDepth, "lateDepth", Domain::Output, Format::D24S8, ds, Phase::OutputAuxiliaries, Phase::PresentationEffects, Gate::Always, History::Ignore, Size::Output, false},
    {Resource::OutputMotion, "outputMotion", Domain::Output, Format::RG16F, rt, Phase::OutputAuxiliaries, Phase::PresentationEffects, Gate::Always, History::Ignore, Size::Output, false},
    {Resource::OutputPosition, "outputPosition", Domain::Output, Format::RGBA16F, rt, Phase::OutputAuxiliaries, Phase::PresentationEffects, Gate::Always, History::Ignore, Size::Output, false},
    {Resource::OutputPostPosition, "outputPostPosition", Domain::Output, Format::RGBA16F, rt, Phase::OutputAuxiliaries, Phase::PresentationEffects, Gate::Always, History::Ignore, Size::Output, false},
    {Resource::OutputHeat, "outputHeat", Domain::Output, Format::RGBA8, rt, Phase::OutputAuxiliaries, Phase::PresentationEffects, Gate::Always, History::Ignore, Size::Output, false},
    {Resource::OutputFlags, "outputFlags", Domain::Output, Format::RG8, rt, Phase::OutputAuxiliaries, Phase::PresentationEffects, Gate::Always, History::Ignore, Size::Output, false},
    {Resource::OutputSharpScene, "outputSharpScene", Domain::Output, Format::RGBA16F, rt, Phase::TemporalSharpen, Phase::LateOptics, Gate::Sharpen, History::Ignore, Size::Output, false},
    {Resource::OutputWorldColor, "outputWorldColor", Domain::Output, Format::RGBA16F, rt, Phase::WorldComposite, Phase::LateOptics, Gate::Always, History::Ignore, Size::Output, false},
    {Resource::OutputBlurredWorld, "outputBlurredWorld", Domain::Output, Format::RGBA16F, rt, Phase::WorldMotionBlur, Phase::LateOptics, Gate::WorldBlur, History::Ignore, Size::Output, false},
    {Resource::WorldMotion, "worldMotion", Domain::Output, Format::RGBA16F, rt, Phase::WorldMotionBlur, Phase::WorldMotionBlur, Gate::WorldBlur, History::Ignore, Size::Output, false},
    {Resource::OutputComposedColor, "outputComposedColor", Domain::Output, Format::RGBA16F, rt, Phase::LateOptics, Phase::PresentationEffects, Gate::Always, History::Ignore, Size::Output, false},
    {Resource::LateSnapshot, "lateSnapshot", Domain::Output, Format::RGBA16F, rt, Phase::LateOptics, Phase::LateOptics, Gate::Late, History::Ignore, Size::Output, false},
    {Resource::ScopeBlurH, "scopeBlurH", Domain::Pyramid, Format::RGBA8, rt, Phase::LateOptics, Phase::LateOptics, Gate::Late, History::Ignore, Size::Output2, false},
    {Resource::ScopeBlur, "scopeBlur", Domain::Pyramid, Format::RGBA8, rt, Phase::LateOptics, Phase::LateOptics, Gate::Late, History::Ignore, Size::Output2, false},
    {Resource::ScopeExclusion, "scopeExclusion", Domain::Output, Format::R8, rt, Phase::LateOptics, Phase::PresentationEffects, Gate::Late, History::Ignore, Size::Output, false},
    {Resource::PresentationScratch, "presentationScratch", Domain::Output, Format::RGBA16F, rt, Phase::PresentationEffects, Phase::PresentationEffects, Gate::Always, History::Ignore, Size::Output, false},
    {Resource::FinalSceneColor, "finalSceneColor", Domain::Output, Format::RGBA16F, rt, Phase::PresentationEffects, Phase::UIAndPresent, Gate::Always, History::Ignore, Size::Output, false},
    {Resource::DistortionScene, "distortionScene", Domain::Scene, Format::RGBA8, rt, Phase::WorldHoldouts, Phase::LateOptics, Gate::Distortion, History::Ignore, Size::Scene, false},
    {Resource::DistortionOutput, "distortionOutput", Domain::Output, Format::RGBA8, rt, Phase::LateOptics, Phase::LateOptics, Gate::Distortion, History::Ignore, Size::Output, false},
    {Resource::VolumetricHoldout, "volumetricHoldout", Domain::Pyramid, Format::RGBA16F, rt, Phase::WorldHoldouts, Phase::WorldHoldouts, Gate::Volume, History::Ignore, Size::Scene8, false},
    {Resource::VolumeScratch, "volumeScratch", Domain::Pyramid, Format::RGBA16F, rt, Phase::WorldHoldouts, Phase::WorldHoldouts, Gate::Volume, History::Ignore, Size::Scene8, false},
    {Resource::SunshaftHoldout, "sunshaftHoldout", Domain::Scene, Format::RGBA8, rt, Phase::WorldHoldouts, Phase::WorldComposite, Gate::Sunshafts, History::Ignore, Size::Scene, false},
    {Resource::SunshaftScratch, "sunshaftScratch", Domain::Scene, Format::RGBA8, rt, Phase::WorldHoldouts, Phase::WorldHoldouts, Gate::Sunshafts, History::Ignore, Size::Scene, false},
    {Resource::FogHoldout, "fogHoldout", Domain::Scene, Format::RGBA8, rt, Phase::WorldHoldouts, Phase::WorldComposite, Gate::Fog, History::Ignore, Size::Scene, false},
    {Resource::FogQuarter, "fogQuarter", Domain::Pyramid, Format::RGBA8, rt, Phase::WorldHoldouts, Phase::WorldHoldouts, Gate::Fog, History::Ignore, Size::Scene4, false},
    {Resource::FogHalf, "fogHalf", Domain::Pyramid, Format::RGBA8, rt, Phase::WorldHoldouts, Phase::WorldHoldouts, Gate::Fog, History::Ignore, Size::Scene2, false},
    {Resource::BlurHalfH, "blurHalfH", Domain::Pyramid, Format::RGBA8, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::Blur, History::Ignore, Size::Output2, false},
    {Resource::BlurHalfV, "blurHalfV", Domain::Pyramid, Format::RGBA8, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::Blur, History::Ignore, Size::Output2, false},
    {Resource::BlurQuarterH, "blurQuarterH", Domain::Pyramid, Format::RGBA8, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::Blur, History::Ignore, Size::Output4, false},
    {Resource::BlurQuarterV, "blurQuarterV", Domain::Pyramid, Format::RGBA8, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::Blur, History::Ignore, Size::Output4, false},
    {Resource::BlurEighthH, "blurEighthH", Domain::Pyramid, Format::RGBA8, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::Blur, History::Ignore, Size::Output8, false},
    {Resource::BlurEighthV, "blurEighthV", Domain::Pyramid, Format::RGBA8, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::Blur, History::Ignore, Size::Output8, false},
    {Resource::LegacyBloom1, "legacyBloom1", Domain::Pyramid, Format::RGBA8, rt, Phase::WorldHoldouts, Phase::PresentationEffects, Gate::Always, History::Ignore, Size::Fixed256, false},
    {Resource::LegacyBloom2, "legacyBloom2", Domain::Pyramid, Format::RGBA8, rt, Phase::WorldHoldouts, Phase::PresentationEffects, Gate::Always, History::Ignore, Size::Fixed256, false},
    {Resource::Lum64, "lum64", Domain::Pyramid, Format::RGBA16F, rt, Phase::WorldHoldouts, Phase::WorldHoldouts, Gate::Always, History::Ignore, Size::Fixed64, false},
    {Resource::Lum8, "lum8", Domain::Pyramid, Format::RGBA16F, rt, Phase::WorldHoldouts, Phase::WorldHoldouts, Gate::Always, History::Ignore, Size::Fixed8, false},
    {Resource::FallbackBloom, "fallbackBloom", Domain::Output, Format::RGBA8, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::FallbackBloom, History::Ignore, Size::Output, false},
    {Resource::FallbackBloomScratch, "fallbackBloomScratch", Domain::Output, Format::RGBA8, rt, Phase::PresentationEffects, Phase::PresentationEffects, Gate::FallbackBloom, History::Ignore, Size::Output, false},
    {Resource::Bloom1, "bloom1", Domain::Pyramid, Format::RGBA16F, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::SsfxBloom, History::Ignore, Size::Scene2, false},
    {Resource::BloomDown2, "bloomDown2", Domain::Pyramid, Format::RGBA16F, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::SsfxBloom, History::Ignore, Size::Scene2, false},
    {Resource::BloomDown4, "bloomDown4", Domain::Pyramid, Format::RGBA16F, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::SsfxBloom, History::Ignore, Size::Scene4, false},
    {Resource::BloomDown8, "bloomDown8", Domain::Pyramid, Format::RGBA16F, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::SsfxBloom, History::Ignore, Size::Scene8, false},
    {Resource::BloomDown16, "bloomDown16", Domain::Pyramid, Format::RGBA16F, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::SsfxBloom, History::Ignore, Size::Scene16, false},
    {Resource::BloomDown32, "bloomDown32", Domain::Pyramid, Format::RGBA16F, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::SsfxBloom, History::Ignore, Size::Scene32, false},
    {Resource::BloomDown64, "bloomDown64", Domain::Pyramid, Format::RGBA16F, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::SsfxBloom, History::Ignore, Size::Scene64, false},
    {Resource::BloomUp4, "bloomUp4", Domain::Pyramid, Format::RGBA16F, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::SsfxBloom, History::Ignore, Size::Scene4, false},
    {Resource::BloomUp8, "bloomUp8", Domain::Pyramid, Format::RGBA16F, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::SsfxBloom, History::Ignore, Size::Scene8, false},
    {Resource::BloomUp16, "bloomUp16", Domain::Pyramid, Format::RGBA16F, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::SsfxBloom, History::Ignore, Size::Scene16, false},
    {Resource::BloomUp32, "bloomUp32", Domain::Pyramid, Format::RGBA16F, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::SsfxBloom, History::Ignore, Size::Scene32, false},
    {Resource::BloomLens, "bloomLens", Domain::Pyramid, Format::RGBA8, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::Lens, History::Ignore, Size::Scene4, false},
    {Resource::HdrHalf0, "hdrHalf0", Domain::Pyramid, Format::RGBA16F, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::HdrWorking, History::Ignore, Size::Output2, false},
    {Resource::HdrHalf1, "hdrHalf1", Domain::Pyramid, Format::RGBA16F, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::HdrWorking, History::Ignore, Size::Output2, false},
    {Resource::HdrBloomSource, "hdrBloomSource", Domain::Pyramid, Format::RGBA16F, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::HdrBloom, History::Ignore, Size::Output2, false},
    {Resource::HdrFlareSource, "hdrFlareSource", Domain::Pyramid, Format::RGBA16F, rt, Phase::PostPyramids, Phase::PresentationEffects, Gate::HdrFlare, History::Ignore, Size::Output2, false},
    {Resource::SceneEffectInputs, "sceneEffectInputs", Domain::Imported, Format::OwnerDefined, Read, Phase::SceneWorld, Phase::WorldHoldouts, Gate::Always, History::SceneEffects, Size::OwnerDefined, true},
    {Resource::SceneEmissive, "sceneEmissive", Domain::Imported, Format::RGBA8, Read, Phase::SceneWorld, Phase::PostPyramids, Gate::Always, History::Ignore, Size::Scene, true},
    {Resource::SceneOcclusion, "sceneOcclusion", Domain::Imported, Format::RGBA16F, Read, Phase::SceneWorld, Phase::LateOptics, Gate::Always, History::Ignore, Size::Scene, true},
    {Resource::SceneHardwareDepth, "sceneHardwareDepth", Domain::Imported, Format::D24S8, ds, Phase::SceneWorld, Phase::LateOptics, Gate::Distortion, History::Ignore, Size::Scene, true},
    {Resource::ScopeImage, "scopeImage", Domain::Imported, Format::OwnerDefined, Read, Phase::SceneWorld, Phase::LateOptics, Gate::Always, History::ScopePip, Size::OwnerDefined, true},
    {Resource::LuminanceHistory, "luminanceHistory", Domain::Imported, Format::R32F, Read, Phase::SceneWorld, Phase::UIAndPresent, Gate::Always, History::SceneEffects, Size::Fixed1, true},
    {Resource::FrameGenerationHistory, "frameGenerationHistory", Domain::Imported, Format::OwnerDefined, Read, Phase::UIAndPresent, Phase::UIAndPresent, Gate::Always, History::FrameGeneration, Size::OwnerDefined, true},
});

struct PassDecl
{
    Phase phase;
    const char* name;
    std::array<Resource, static_cast<std::size_t>(Resource::Count)> inputs{};
    unsigned input_count = 0;
    std::array<Resource, static_cast<std::size_t>(Resource::Count)> outputs{};
    unsigned output_count = 0;
    // P2 updates the already initialized scene image in place; it does not
    // create a second resource or a second initial writer.
    Resource update = Resource::Count;
    History history = History::Ignore;
    bool samples_jittered_scene = false;
    bool permits_late_queue = false;
};
enum class Selection : std::uint8_t { NearestSameClassDepth, FarthestSameClassDepth, ClosestSameClassCenter };
struct AuxiliaryDecl
{
    Resource output, source;
    Selection selection;
    bool preserves_packed_payload;
};
inline constexpr auto auxiliary_declarations = std::to_array<AuxiliaryDecl>({
    {Resource::OutputDepth, Resource::SceneDepth, Selection::NearestSameClassDepth, false},
    {Resource::LateDepth, Resource::SceneDepth, Selection::FarthestSameClassDepth, false},
    {Resource::OutputMotion, Resource::SceneMotion, Selection::NearestSameClassDepth, true},
    {Resource::OutputPosition, Resource::ScenePosition, Selection::NearestSameClassDepth, true},
    {Resource::OutputPostPosition, Resource::ScenePosition, Selection::ClosestSameClassCenter, true},
    {Resource::OutputHeat, Resource::SceneHeat, Selection::NearestSameClassDepth, true},
    {Resource::OutputFlags, Resource::SceneFlags, Selection::NearestSameClassDepth, true}
});
// P5: classify HUD at the unshifted center, sample a jitter-shifted clamped 2x2
// footprint, discard the opposite class, break ties y then x, fall back to the
// unshifted center. Copy UV motion unchanged (previousUV-currentUV, +Y down).
// D32F output depth is non-reversed; late D24S8 depth uses LessEqual. Packed
// eye-space G-buffer position is never replaced with reconstructed XYZ.

// Each current operation has one target owner, even where legacy execution
// still mixes two target phases. Scope preparation is a separate camera graph;
// only its completed image can enter LateOptics. No P9 input may depend on P10.
struct OperationDecl { const char* operation; Phase owner; };
inline constexpr auto operations = std::to_array<OperationDecl>({
    {"G-buffer, decals, lights, SSS, emissive", Phase::SceneWorld},
    {"HDAO/SSAO, SSFX AO/IL", Phase::SceneWorld},
    {"sky/cloud geometry, combine_1", Phase::SceneWorld},
    {"SSR, water waves/refraction/draw, rain/thunder", Phase::SceneWorld},
    {"forward transparents, particles", Phase::WorldHoldouts},
    {"volumetric accumulation/blur", Phase::WorldHoldouts},
    {"sunshafts, fog extract/blur", Phase::WorldHoldouts},
    {"distortion queue, PP-UI PP producer", Phase::WorldHoldouts},
    {"temporal_prepare, canonical motion conversion", Phase::TemporalPrepare},
    {"MetalFX", Phase::TemporalUpscale},
    {"temporal_hud_aux, output depth/motion/flags", Phase::OutputAuxiliaries},
    {"temporal_sharpen", Phase::TemporalSharpen},
    {"combine_volumetric, legacy bloom and exposure adaptation", Phase::WorldHoldouts},
    {"sunshafts/fog composite", Phase::WorldComposite},
    {"ssfx_motion_blur, combine_2 motion blur", Phase::WorldMotionBlur},
    {"3DSS snapshot and reticle/lens groups", Phase::LateOptics},
    {"PiP/fake scope lens composite", Phase::LateOptics},
    {"PDA, tagged HUD/screens, afterupscaling", Phase::LateOptics},
    {"temporal_distort resample/composite", Phase::LateOptics},
    {"blur H/V", Phase::PostPyramids},
    {"SSFX bloom down/up/lens, fallback bloom source", Phase::PostPyramids},
    {"HDR bloom/flare extraction and blur", Phase::PostPyramids},
    {"bloom combine, DOF, LUT, mask distortion/drops", Phase::PresentationEffects},
    {"NVG, heat vision, native SMAA/TAA", Phase::PresentationEffects},
    {"combine_2 grading, HDR composites, flares, phase_pp", Phase::PresentationEffects},
    {"flat HUD/menus/atlas, screenshot, RenderToTarget, FG capture/present", Phase::UIAndPresent},
    {"luminance state swap", Phase::UIAndPresent}
});
struct Validation
{
    bool valid = false;
    const char* error = nullptr;
};

class FramePlan
{
public:
    FramePlan();
    void configure(Config config);
    Validation validate() const;
    std::uint64_t conservative_peak_bytes() const;
    Phase conservative_peak_phase() const;
    const Config& config() const { return config_; }
    const ResourceDecl& resource(Resource id) const { return resources_[static_cast<std::size_t>(id)]; }
    // Mutable declarations let subsequent migrations bind their active and
    // allocation extents before validation. They never own GPU storage.
    const auto& resources() const { return resources_; }
    auto& resources() { return resources_; }
    const auto& passes() const { return passes_; }
    auto& passes() { return passes_; }
    const PassDecl& pass(Phase phase) const { return passes_[static_cast<unsigned>(phase) - 1]; }
    bool active(Gate gate) const;

private:
    static unsigned bytes(Format format);
    static Extent extent(Size size, const Config& config);
    void apply_extents();
    Config config_{};
    std::array<ResourceDecl, static_cast<std::size_t>(Resource::Count)> resources_ = resource_declarations;
    std::array<PassDecl, 12> passes_{};
};
} // namespace r4_temporal
