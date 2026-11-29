#include "../stdafx.h"
#ifdef __APPLE__
#include "r4_msc_pass.h"
#include "dxmt_context_ext.h"
#include "msc_shader.h"
#include "msc_shader_link.h"
#include "../../../xrCore/DarwinEnv.h"
#include <cctype>

namespace
{
// Per-pipeline progress lines; fallbacks and failures are always logged.
bool render_debug()
{
    static const bool on = darwin_env::debug();
    return on;
}

std::string semantic_key(const D3D11_INPUT_ELEMENT_DESC& element)
{
    std::string key = element.SemanticName;
    for (char& c : key)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return key + std::to_string(element.SemanticIndex);
}

u32 format_size(DXGI_FORMAT format)
{
    switch (format)
    {
    case DXGI_FORMAT_R32G32B32A32_FLOAT: return 16;
    case DXGI_FORMAT_R32G32B32_FLOAT: return 12;
    case DXGI_FORMAT_R32G32_FLOAT:
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
    case DXGI_FORMAT_R16G16B16A16_SINT:
    case DXGI_FORMAT_R16G16B16A16_SNORM:
    case DXGI_FORMAT_R16G16B16A16_UNORM: return 8;
    case DXGI_FORMAT_R32_FLOAT:
    case DXGI_FORMAT_R16G16_FLOAT:
    case DXGI_FORMAT_R16G16_SINT:
    case DXGI_FORMAT_R16G16_SNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_SNORM:
    case DXGI_FORMAT_R8G8B8A8_UINT:
    case DXGI_FORMAT_B8G8R8A8_UNORM: return 4;
    default: return 0;
    }
}

std::vector<MTL_MSC_BINDING> bindings(const xr_msc_shader::Stage& stage)
{
    std::vector<MTL_MSC_BINDING> result;
    for (const auto& binding : stage.bindings)
    {
        MTL_MSC_BINDING_TYPE type = MTL_MSC_BINDING_SRV;
        if (binding.type == xr_msc_shader::BindingType::ConstantBuffer)
            type = MTL_MSC_BINDING_CBV;
        if (binding.type == xr_msc_shader::BindingType::Sampler)
            type = MTL_MSC_BINDING_SAMPLER;
        result.push_back({type, binding.slot, binding.offset});
    }
    return result;
}
}

void CBackend::ResetMSC()
{
    msc_vs_ = nullptr;
    msc_ps_ = nullptr;
    msc_pass_.Reset();
}

R4MSCPass::~R4MSCPass()
{
    Reset();
}

void R4MSCPass::Reset()
{
    for (const auto& pipeline : pipelines_)
    {
        if (!pipeline->supported || !pipeline->created)
            continue;
        if (render_debug())
            Msg("* [msc] %s: submissions=%llu fallback=%llu vs=%s ps=%s formats=%u,%u,%u,%u depth=%u stride=%u",
                pipeline->name.c_str(), static_cast<unsigned long long>(pipeline->submitted),
                static_cast<unsigned long long>(pipeline->fallback), pipeline->vertex.c_str(), pipeline->pixel.c_str(),
                static_cast<unsigned>(pipeline->formats[0]), static_cast<unsigned>(pipeline->formats[1]),
                static_cast<unsigned>(pipeline->formats[2]), static_cast<unsigned>(pipeline->formats[3]),
                static_cast<unsigned>(pipeline->depth_format), pipeline->stride);
        if (context_ && pipeline->handle)
            context_->DestroyMSCPipeline(pipeline->handle);
    }
    if (context_)
    {
        context_->Release();
        context_ = nullptr;
    }
    lookup_.clear();
    pipelines_.clear();
    skipped_.clear();
}

void R4MSCPass::StartCoverage()
{
    reasons_.clear();
    msc_draws_ = ordinary_draws_ = 0;
    first_frame_ = Device.dwFrame;
    coverage_active_ = true;
}

void R4MSCPass::StopCoverage()
{
    if (!coverage_active_)
        return;
    coverage_active_ = false;
    u64 explained = 0;
    for (const auto& [reason, count] : reasons_)
    {
        Msg("* [msc coverage] ordinary=%llu reason=%s", count, reason.c_str());
        explained += count;
    }
    const u64 total = msc_draws_ + ordinary_draws_;
    Msg("* [msc coverage] frames_elapsed=%u msc=%llu ordinary=%llu total=%llu msc_pct=%.4f explained=%llu",
        Device.dwFrame - first_frame_, msc_draws_, ordinary_draws_, total,
        total ? 100.0 * msc_draws_ / total : 0.0, explained);
}

void R4MSCPass::CountReason(const char* reason)
{
    if (coverage_active_)
    {
        auto it = reasons_.lower_bound(reason);
        if (it == reasons_.end() || it->first != reason)
            it = reasons_.emplace_hint(it, reason, 0);
        ++it->second;
    }
}

void R4MSCPass::Skip(SVS* vertex, SPS* pixel, const char* reason)
{
    CountReason(ps_drwn_msc ? reason : "MSC disabled");
    if (!ps_drwn_msc || !reason || !skipped_.emplace(vertex, pixel).second)
        return;
    const char* vs = vertex && vertex->cName.c_str() ? vertex->cName.c_str() : "?";
    const char* ps = pixel && pixel->cName.c_str() ? pixel->cName.c_str() : "?";
    Msg("! [msc] %s/%s: %s, using DXMT", vs, ps, reason);
}

size_t R4MSCPass::KeyHash::operator()(const Key& key) const
{
    size_t hash = std::hash<const void*>{}(key.vertex);
    const auto mix = [&](size_t value) { hash ^= value + 0x9e3779b97f4a7c15ull + (hash << 6) + (hash >> 2); };
    mix(std::hash<const void*>{}(key.pixel));
    mix(std::hash<const void*>{}(key.declaration));
    mix(key.stride);
    for (auto format : key.formats)
        mix(format);
    mix(key.depth_format);
    return hash;
}

R4MSCPass::Pipeline* R4MSCPass::Find(SVS* vertex, SPS* pixel,
    SDeclaration* declaration, u32 stride, std::span<ID3D11RenderTargetView* const> targets, ID3D11DepthStencilView* depth)
{
    if (!vertex || !pixel || !vertex->msc_shader || !pixel->msc_shader || !declaration || targets.size() > 4)
        return nullptr;
    Key key{vertex, pixel, declaration, stride, {}, DXGI_FORMAT_UNKNOWN};
    // count runs to the last bound slot. A slot before it may be empty.
    u32 count = 0;
    bool texture2d = true;
    for (size_t i = 0; i < targets.size(); ++i)
    {
        if (!targets[i]) continue;
        D3D11_RENDER_TARGET_VIEW_DESC desc{};
        targets[i]->GetDesc(&desc);
        texture2d &= desc.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D;
        key.formats[i] = desc.Format;
        count = static_cast<u32>(i) + 1;
    }
    if (depth)
    {
        D3D11_DEPTH_STENCIL_VIEW_DESC desc{};
        depth->GetDesc(&desc);
        texture2d &= desc.ViewDimension == D3D11_DSV_DIMENSION_TEXTURE2D && !desc.Flags;
        key.depth_format = desc.Format;
    }
    if (auto found = lookup_.find(key); found != lookup_.end())
        return found->second.pipeline;

    const auto& vs = *vertex->msc_shader;
    const auto& ps = *pixel->msc_shader;
    Pipeline* pipeline = nullptr;
    for (auto& candidate : pipelines_)
    {
        if (candidate->vertex == vs.key && candidate->pixel == ps.key && candidate->declaration._get() == declaration &&
            candidate->stride == stride && candidate->formats == key.formats && candidate->depth_format == key.depth_format)
        {
            pipeline = candidate.get();
            break;
        }
    }
    if (!pipeline)
    {
        // Triangle draws with MSC libraries run for every texture2d
        // layout the extension can build.
        const char* reason = !texture2d ? "a target is not a 2D texture view" : !stride ? "no vertex buffer stride" :
            vs.attributes.empty() ? "the vertex shader reads no vertex attributes" :
            !count && !depth ? "no render target or depth target" : nullptr;
        const bool supported = !reason;
        std::string name = vs.name + "/" + ps.name;
        auto& created = pipelines_.emplace_back(std::make_unique<Pipeline>(Pipeline{std::move(name),
            vs.key, ps.key, declaration, vertex, pixel, stride, 0, key.formats, key.depth_format, count, supported}));
        pipeline = created.get();
        pipeline->reason = reason;
    }
    lookup_.emplace(key, Entry{pipeline, vertex, pixel, declaration});
    return pipeline;
}

void R4MSCPass::Create(Pipeline& pipeline)
{
    pipeline.created = true;
    if (!context_ && FAILED(HW.pContext->QueryInterface(IID_IMTLD3D11ContextExt5, reinterpret_cast<void**>(&context_))))
    {
        context_ = nullptr;
        pipeline.failure = "DXMT has no MSC draw extension";
        return;
    }
    const auto* vertex_stage = pipeline.vertex_resource->msc_shader.get();
    const auto* pixel = pipeline.pixel_resource->msc_shader.get();
    const auto& elements = pipeline.declaration->dx10_dcl_code;
    auto valid_element = [](const D3D11_INPUT_ELEMENT_DESC& item, bool* is_instance = nullptr) {
        if (!item.SemanticName)
            return false;
        const bool vertex_input = item.InputSlot == 0 && item.InputSlotClass == D3D11_INPUT_PER_VERTEX_DATA;
        // Slot 0 is per-vertex. Slot 1 per-instance data stepping once per
        // instance is supported by the extension for explicitly instanced layouts.
        const bool instance_input = item.InputSlot == 1 &&
            item.InputSlotClass == D3D11_INPUT_PER_INSTANCE_DATA && item.InstanceDataStepRate == 1 &&
            item.AlignedByteOffset != D3D11_APPEND_ALIGNED_ELEMENT;
        if (is_instance)
            *is_instance = instance_input;
        return vertex_input || instance_input;
    };
    auto find_element = [&](const std::string& semantic, bool& instance_input) {
        return std::find_if(elements.begin(), elements.end(), [&](const auto& item) {
            return valid_element(item, &instance_input) && semantic_key(item) == semantic;
        });
    };
    const bool missing_vertex_input = std::any_of(vertex_stage->attributes.begin(), vertex_stage->attributes.end(),
        [&](const auto& attribute) {
            bool instance_input = false;
            return find_element(attribute.semantic, instance_input) == elements.end();
        });
    if (missing_vertex_input)
    {
        std::vector<std::string> available_semantics;
        for (const auto& item : elements)
            if (valid_element(item))
                available_semantics.push_back(semantic_key(item));
        std::string error;
        pipeline.linked_vertex = xr_msc_shader::link_vertex(*vertex_stage, available_semantics, error);
        if (!pipeline.linked_vertex)
        {
            pipeline.failure = error;
            return;
        }
        if (pipeline.linked_vertex->attributes.empty())
        {
            pipeline.failure = "the vertex shader reads no vertex attributes";
            return;
        }
        vertex_stage = pipeline.linked_vertex.get();
        if (render_debug())
            Msg("* [msc] %s: vertex inputs linked to declaration", pipeline.name.c_str());
    }
    const auto& vs = *vertex_stage;
    // D3D11 links pixel inputs by register and reads unwritten ones as zero;
    // Metal links by name and rejects inputs the vertex shader does not write.
    if (xr_msc_shader::needs_link(pixel->signature.inputs, vs.signature.outputs))
    {
        std::string error;
        pipeline.linked_pixel = xr_msc_shader::link(vs, *pixel, error);
        if (!pipeline.linked_pixel)
        {
            pipeline.failure = error;
            return;
        }
        pixel = pipeline.linked_pixel.get();
        if (render_debug())
            Msg("* [msc] %s: pixel inputs linked by register", pipeline.name.c_str());
    }
    const auto& ps = *pixel;
    std::vector<MTL_MSC_VERTEX_ATTRIBUTE> attributes;
    std::vector<MTL_MSC_VERTEX_ATTRIBUTE> instance_attributes;
    for (const auto& attribute : vs.attributes)
    {
        bool instance_input = false;
        auto found = find_element(attribute.semantic, instance_input);
        if (found == elements.end())
        {
            pipeline.failure = "vertex input " + attribute.semantic + " is unavailable";
            return;
        }
        (instance_input ? instance_attributes : attributes).push_back({attribute.index, found->Format, found->AlignedByteOffset});
    }
    if (!instance_attributes.empty())
    {
        // The stride is the end of the declaration's slot-1 record.
        for (const auto& element : elements)
        {
            if (!element.SemanticName || element.InputSlot != 1)
                continue;
            const u32 size = format_size(element.Format);
            if (!size || element.AlignedByteOffset == D3D11_APPEND_ALIGNED_ELEMENT)
            {
                pipeline.failure = std::string("instance input ") + element.SemanticName + " has no fixed layout";
                return;
            }
            pipeline.instance_stride = std::max(pipeline.instance_stride, element.AlignedByteOffset + size);
        }
    }
    const auto vertex_bindings = bindings(vs);
    const auto pixel_bindings = bindings(ps);
    MTL_MSC_PIPELINE_D3D11_DESC desc{};
    desc.Size = sizeof(desc);
    // Targets the pixel shader does not write, and empty slots, keep their contents.
    u32 bound_targets = 0;
    for (u32 i = 0; i < pipeline.targets; ++i)
        if (pipeline.formats[i] != DXGI_FORMAT_UNKNOWN)
            bound_targets |= 1u << i;
    desc.PixelOutputMask = (ps.outputs ? ps.outputs : bound_targets) & bound_targets;
    desc.VertexLibrary = vs.library.data();
    desc.VertexLibrarySize = vs.library.size();
    desc.PixelLibrary = ps.library.data();
    desc.PixelLibrarySize = ps.library.size();
    desc.VertexBindings = vertex_bindings.data();
    desc.NumVertexBindings = static_cast<UINT>(vertex_bindings.size());
    desc.VertexTableSize = vs.table_size;
    desc.PixelBindings = pixel_bindings.data();
    desc.NumPixelBindings = static_cast<UINT>(pixel_bindings.size());
    desc.PixelTableSize = ps.table_size;
    desc.Attributes = attributes.data();
    desc.NumAttributes = static_cast<UINT>(attributes.size());
    desc.VertexStride = pipeline.stride;
    desc.DepthStencilFormat = pipeline.depth_format;
    desc.NumRenderTargets = pipeline.targets;
    std::copy(pipeline.formats.begin(), pipeline.formats.end(), desc.RenderTargetFormats);
    desc.InstanceAttributes = instance_attributes.data();
    desc.NumInstanceAttributes = static_cast<UINT>(instance_attributes.size());
    desc.InstanceStride = pipeline.instance_stride;
    desc.Flags = vs.draw_params ? MTL_MSC_PIPELINE_FLAG_DRAW_PARAMS : 0;
    if (FAILED(context_->CreateMSCPipeline(&desc, &pipeline.handle)))
    {
        pipeline.handle = 0;
        pipeline.failure = "DXMT rejected the pipeline";
    }
}

bool R4MSCPass::RenderNonIndexed(SVS* vertex, SPS* pixel, SDeclaration* declaration, u32 stride,
    std::span<ID3D11RenderTargetView* const> targets, ID3D11DepthStencilView* depth, u32 count, u32 start_vertex)
{
    return Draw(vertex, pixel, declaration, stride, targets, depth, count, start_vertex, 0, 0, 0, false);
}

bool R4MSCPass::Render(SVS* vertex, SPS* pixel, SDeclaration* declaration, u32 stride,
    std::span<ID3D11RenderTargetView* const> targets, ID3D11DepthStencilView* depth, u32 count, u32 start_index, INT base_vertex,
    u32 instances, u32 start_instance)
{
    return Draw(vertex, pixel, declaration, stride, targets, depth, count, start_index, base_vertex, instances,
        start_instance, true);
}

bool R4MSCPass::Draw(SVS* vertex, SPS* pixel, SDeclaration* declaration, u32 stride,
    std::span<ID3D11RenderTargetView* const> targets, ID3D11DepthStencilView* depth, u32 count, u32 start, INT base_vertex,
    u32 instances, u32 start_instance, bool indexed)
{
    if (!ps_drwn_msc)
    {
        CountReason("MSC disabled");
        return false;
    }
    if (!vertex || !vertex->msc_shader || !pixel || !pixel->msc_shader)
    {
        Skip(vertex, pixel, !vertex || !pixel ? "no vertex or pixel shader" :
            !vertex->msc_shader ? "the vertex shader has no MSC library" : "the pixel shader has no MSC library");
        return false;
    }
    auto* pipeline = Find(vertex, pixel, declaration, stride, targets, depth);
    if (!pipeline || !pipeline->supported)
    {
        Skip(vertex, pixel, !pipeline ? (!declaration ? "no input layout" : "more than 4 render targets") : pipeline->reason);
        return false;
    }
    if (!pipeline->created)
        Create(*pipeline);
    // An instance stream needs an instanced draw, and the reverse.
    if (!pipeline->handle || (pipeline->instance_stride != 0) != (instances != 0))
    {
        Skip(vertex, pixel, !pipeline->handle ? pipeline->failure.c_str() :
            instances ? "instanced draw without an instance stream" : "instance stream on a plain draw");
        ++pipeline->fallback;
        return false;
    }
    char reason[160] = {};
    MTL_MSC_DRAW_D3D11_DESC draw{};
    draw.Size = sizeof(draw);
    draw.Flags = indexed ? 0 : MTL_MSC_DRAW_FLAG_NON_INDEXED;
    draw.Pipeline = pipeline->handle;
    draw.IndexCount = count;
    draw.StartIndex = start;
    draw.BaseVertex = base_vertex;
    draw.Reason = reason;
    draw.ReasonSize = sizeof(reason);
    // D3D11 Draw and DrawIndexed are one instance; DXMT rejects a count of 0.
    draw.InstanceCount = instances ? instances : 1;
    draw.StartInstance = start_instance;
    if (FAILED(context_->DrawMSCIndexed(&draw)))
    {
        Skip(vertex, pixel, reason[0] ? reason : "DXMT rejected the draw");
        ++pipeline->fallback;
        return false;
    }
    if (!pipeline->submitted && render_debug())
        Msg("* [msc] %s: first draw submitted", pipeline->name.c_str());
    ++pipeline->submitted;
    return true;
}
#endif
