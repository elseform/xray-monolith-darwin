#include "temporal_frame_plan.h"
#include <algorithm>
#include <initializer_list>

namespace r4_temporal
{
namespace
{
constexpr unsigned phase_number(Phase phase) { return static_cast<unsigned>(phase); }
constexpr std::size_t resource_index(Resource id) { return static_cast<std::size_t>(id); }
constexpr std::size_t phase_index(Phase phase) { return static_cast<std::size_t>(phase_number(phase) - 1); }
constexpr bool valid_phase_order(Phase first, Phase last) { return phase_number(first) <= phase_number(last); }

} // namespace

FramePlan::FramePlan()
{
    for (unsigned i = 0; i < passes_.size(); ++i)
        passes_[i] = {static_cast<Phase>(i + 1), phase_names[i]};
    // The resource table is also the single writer/ownership table.
    for (const auto& r : resources_)
        if (!r.imported)
        {
            auto& p = passes_[phase_index(r.first)];
            p.outputs[p.output_count++] = r.id;
        }
    auto inputs = [&](Phase phase, std::initializer_list<Resource> list) {
        auto& p = passes_[phase_index(phase)];
        for (auto id : list) p.inputs[p.input_count++] = id;
    };
    inputs(Phase::SceneWorld, {Resource::SceneEffectInputs, Resource::LuminanceHistory});
    passes_[phase_index(Phase::WorldHoldouts)].update = Resource::SceneColor;
    inputs(Phase::WorldHoldouts, {Resource::SceneColor, Resource::SceneDepth, Resource::ScenePosition, Resource::SceneHardwareDepth});
    inputs(Phase::TemporalPrepare, {Resource::SceneColor, Resource::SceneDepth, Resource::SceneMotion, Resource::SceneFlags});
    inputs(Phase::TemporalUpscale, {Resource::SceneColor, Resource::SceneDepth, Resource::SceneMotion});
    for (const auto& auxiliary : auxiliary_declarations)
    {
        auto& pass = passes_[phase_index(Phase::OutputAuxiliaries)];
        bool present = false;
        for (unsigned i = 0; i < pass.input_count; ++i) present |= pass.inputs[i] == auxiliary.source;
        if (!present) pass.inputs[pass.input_count++] = auxiliary.source;
    }
    inputs(Phase::TemporalSharpen, {Resource::OutputSceneColor});
    inputs(Phase::WorldComposite, {Resource::OutputSceneColor, Resource::OutputSharpScene, Resource::SunshaftHoldout, Resource::FogHoldout, Resource::SceneDepth, Resource::OutputDepth});
    inputs(Phase::WorldMotionBlur, {Resource::OutputWorldColor, Resource::OutputSceneColor, Resource::OutputSharpScene, Resource::OutputDepth, Resource::OutputMotion, Resource::OutputFlags});
    inputs(Phase::LateOptics, {Resource::OutputWorldColor, Resource::OutputBlurredWorld, Resource::OutputSceneColor, Resource::OutputSharpScene, Resource::OutputPosition, Resource::LateDepth, Resource::OutputHeat, Resource::ScopeImage, Resource::SceneOcclusion, Resource::SceneHardwareDepth, Resource::DistortionScene});
    inputs(Phase::PostPyramids, {Resource::OutputComposedColor, Resource::OutputPostPosition, Resource::SceneEmissive, Resource::LuminanceHistory});
    inputs(Phase::PresentationEffects, {Resource::OutputComposedColor, Resource::OutputDepth, Resource::OutputMotion, Resource::OutputPostPosition, Resource::OutputHeat, Resource::OutputFlags, Resource::ScopeExclusion, Resource::BlurHalfV, Resource::BlurQuarterV, Resource::BlurEighthV, Resource::LegacyBloom1, Resource::LegacyBloom2, Resource::FallbackBloom, Resource::Bloom1, Resource::BloomLens, Resource::HdrBloomSource, Resource::HdrFlareSource});
    inputs(Phase::UIAndPresent, {Resource::FinalSceneColor, Resource::LuminanceHistory, Resource::FrameGenerationHistory});
    for (auto& p : passes_)
        p.samples_jittered_scene = p.phase <= Phase::OutputAuxiliaries || p.phase == Phase::WorldComposite || p.phase == Phase::LateOptics;
    passes_[phase_index(Phase::TemporalPrepare)].history = History::ConsumeMain;
    passes_[phase_index(Phase::TemporalUpscale)].history = History::AcceptMain;
    passes_[phase_index(Phase::LateOptics)].permits_late_queue = true;
}

void FramePlan::configure(Config config)
{
    config_ = config;
    apply_extents();
}

bool FramePlan::active(Gate gate) const
{
    switch (gate)
    {
    case Gate::Always: return true;
    case Gate::Sharpen: return config_.features & Feature::Sharpen;
    case Gate::WorldBlur: return config_.features & Feature::WorldBlur;
    case Gate::Late: return config_.features & Feature::Late;
    case Gate::Distortion: return config_.features & Feature::Distortion;
    case Gate::Volume: return config_.features & Feature::Volume;
    case Gate::Sunshafts: return config_.features & Feature::Sunshafts;
    case Gate::Fog: return config_.features & Feature::Fog;
    case Gate::Blur: return (config_.features & Feature::PostBlur) || !(config_.features & Feature::SsfxBloom);
    case Gate::SsfxBloom: return config_.features & Feature::SsfxBloom;
    case Gate::FallbackBloom: return !(config_.features & Feature::SsfxBloom);
    case Gate::Lens: return (config_.features & Feature::SsfxBloom) && (config_.features & Feature::MaskLens);
    case Gate::HdrWorking: return config_.features & (Feature::HdrBloom | Feature::HdrFlare);
    case Gate::HdrBloom: return config_.features & Feature::HdrBloom;
    case Gate::HdrFlare: return config_.features & Feature::HdrFlare;
    }
    return false;
}

unsigned FramePlan::bytes(Format format)
{
    switch (format)
    {
    case Format::RGBA16F: return 8;
    case Format::RGBA8: return 4;
    case Format::R8: return 1;
    case Format::RG16F: return 4;
    case Format::D32F: return 4;
    case Format::D24S8: return 4;
    case Format::RG8: return 2;
    case Format::R32F: return 4;
    case Format::OwnerDefined: return 0; // separately owned/imported allocation
    }
    return 0;
}

Extent FramePlan::extent(Size size, const Config& config)
{
    const auto half = [](unsigned value, unsigned divisor) { return value / divisor; };
    switch (size)
    {
    case Size::Scene: return config.scene;
    case Size::Output: return config.output;
    case Size::Scene2: return {half(config.scene.width, 2), half(config.scene.height, 2)};
    case Size::Scene4: return {half(config.scene.width, 4), half(config.scene.height, 4)};
    case Size::Scene8: return {half(config.scene.width, 8), half(config.scene.height, 8)};
    case Size::Scene16: return {half(config.scene.width, 16), half(config.scene.height, 16)};
    case Size::Scene32: return {half(config.scene.width, 32), half(config.scene.height, 32)};
    case Size::Scene64: return {half(config.scene.width, 64), half(config.scene.height, 64)};
    case Size::Output2: return {half(config.output.width, 2), half(config.output.height, 2)};
    case Size::Output4: return {half(config.output.width, 4), half(config.output.height, 4)};
    case Size::Output8: return {half(config.output.width, 8), half(config.output.height, 8)};
    case Size::Output16: return {half(config.output.width, 16), half(config.output.height, 16)};
    case Size::Output32: return {half(config.output.width, 32), half(config.output.height, 32)};
    case Size::Output64: return {half(config.output.width, 64), half(config.output.height, 64)};
    case Size::Fixed256: return {256, 256};
    case Size::Fixed64: return {64, 64};
    case Size::Fixed8: return {8, 8};
    case Size::Fixed1: return {1, 1};
    case Size::OwnerDefined: return {}; // descriptor supplied by the external owner
    }
    return {};
}

void FramePlan::apply_extents()
{
    for (auto& resource : resources_)
    {
        resource.active = extent(resource.size, config_);
        resource.allocation = resource.active;
    }
}

Validation FramePlan::validate() const
{
    if (!config_.scene.width || !config_.scene.height || !config_.output.width || !config_.output.height)
        return {false, "scene and output extents must be non-zero"};
    if (config_.scene.width > config_.output.width || config_.scene.height > config_.output.height)
        return {false, "scene extent exceeds output extent"};
    if ((config_.scene.width & 1u) || (config_.scene.height & 1u))
        return {false, "scene extent must be even"};

    std::array<unsigned, static_cast<std::size_t>(Resource::Count)> writers{};
    for (unsigned p = 0; p < passes_.size(); ++p)
    {
        const auto& pass = passes_[p];
        if (phase_number(pass.phase) != p + 1) return {false, "invalid target phase order"};
        const auto expected_history = pass.phase == Phase::TemporalPrepare ? History::ConsumeMain :
            pass.phase == Phase::TemporalUpscale ? History::AcceptMain : History::Ignore;
        if (pass.history != expected_history) return {false, "invalid main history role"};
        const auto expected_update = pass.phase == Phase::WorldHoldouts ? Resource::SceneColor : Resource::Count;
        if (pass.update != expected_update) return {false, "undeclared in-place writer"};
        if (pass.input_count > pass.inputs.size() || pass.output_count > pass.outputs.size())
            return {false, "invalid pass resource count"};
        for (unsigned i = 0; i < pass.output_count; ++i)
        {
            if (resource_index(pass.outputs[i]) >= resources_.size()) return {false, "invalid output resource"};
            const auto& r = resource(pass.outputs[i]);
            if (!active(r.gate)) continue;
            if (++writers[resource_index(r.id)] != 1) return {false, "duplicate writer"};
            if (r.imported || r.first != pass.phase) return {false, "wrong resource owner"};
        }
    }
    for (std::size_t i = 0; i < resources_.size(); ++i)
    {
        const auto& r = resources_[i];
        if (resource_index(r.id) != i) return {false, "duplicate or invalid resource identity"};
        if (!active(r.gate)) continue;
        if (r.active != extent(r.size, config_) ||
            ((!r.imported || r.size != Size::OwnerDefined) && (!r.active.width || !r.active.height)) ||
            r.allocation.width < r.active.width || r.allocation.height < r.active.height)
            return {false, "wrong active/allocation extent"};
        const auto& expected = resource_declarations[i];
        if (r.size != expected.size || r.gate != expected.gate || r.format != expected.format || (r.usage & expected.usage) != expected.usage || r.domain != expected.domain)
            return {false, "wrong resource format, usage or domain"};
        if (!valid_phase_order(r.first, r.last) || r.first < Phase::SceneWorld || r.last >= Phase::Count)
            return {false, "invalid resource lifetime"};
        if (r.history != expected.history || r.imported != expected.imported)
            return {false, "invalid resource history role or owner"};
        if (!r.imported && writers[i] != 1) return {false, "missing producer"};
    }
    for (const auto& pass : passes_)
        for (unsigned i = 0; i < pass.input_count; ++i)
        {
            if (resource_index(pass.inputs[i]) >= resources_.size()) return {false, "invalid input resource"};
            const auto& r = resource(pass.inputs[i]);
            if (!active(r.gate)) continue; // declared optional input; bypass its own operation
            if (!valid_phase_order(r.first, pass.phase)) return {false, "read before producer"};
            if (!valid_phase_order(pass.phase, r.last))
                return {false, "read after lifetime"};
        }
    // Only resources explicitly marked for aliasing may share storage. This
    // catches accidental target reuse while allowing later graph optimization.
    for (std::size_t i = 0; i < resources_.size(); ++i)
    {
        const auto& a = resources_[i];
        if (!active(a.gate) || !a.alias_group) continue;
        for (std::size_t j = i + 1; j < resources_.size(); ++j)
        {
            const auto& b = resources_[j];
            if (active(b.gate) && a.alias_group == b.alias_group &&
                phase_number(a.first) <= phase_number(b.last) && phase_number(b.first) <= phase_number(a.last))
                return {false, "overlapping aliased lifetimes"};
        }
    }
    return {true, nullptr};
}

std::uint64_t FramePlan::conservative_peak_bytes() const
{
    std::uint64_t peak = 0;
    for (unsigned phase = 1; phase <= phase_number(Phase::UIAndPresent); ++phase)
    {
        std::uint64_t total = 0;
        for (const auto& resource : resources_)
        {
            if (resource.imported || !active(resource.gate)) continue;
            if (phase >= phase_number(resource.first) && phase <= phase_number(resource.last))
                total += resource.allocation.pixels() * bytes(resource.format);
        }
        peak = std::max(peak, total);
    }
    return peak;
}

Phase FramePlan::conservative_peak_phase() const
{
    std::uint64_t peak = 0;
    Phase result = Phase::SceneWorld;
    for (unsigned phase = 1; phase <= phase_number(Phase::UIAndPresent); ++phase)
    {
        std::uint64_t total = 0;
        for (const auto& resource : resources_)
            if (!resource.imported && active(resource.gate) && phase >= phase_number(resource.first) && phase <= phase_number(resource.last))
                total += resource.allocation.pixels() * bytes(resource.format);
        if (total > peak) { peak = total; result = static_cast<Phase>(phase); }
    }
    return result;
}
} // namespace r4_temporal
