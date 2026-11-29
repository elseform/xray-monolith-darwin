#include "../stdafx.h"

#ifdef __APPLE__
#include "xr_temporal_scale.h"
#include "../../../xrCore/DarwinEnv.h"
#include "../../../xrEngine/IGame_Level.h"
#include "../../../xrEngine/darwin/xr_scene_scaler.h"
#include "dxmt_context_ext.h"
#include "../r4_rendertarget.h"
#include "../../xrRender/temporal_composition.h"
#include "../../xrRenderDX10/dx10DebugName.h"
#include "../../../xrEngine/darwin/xr_frame_generation.h"
#include <chrono>
#include <string>
#include <unordered_map>

extern bool g_temporal_force_output;
extern Fvector4 ps_dev_param_8;

namespace
{
// Reactive masking defaults to off (d_temporal_reactive.w == 0) and is
// lazily allocated only when enabled.
constexpr bool temporal_reactive_submitted = true;
bool trace_temporal_resets = false;

// Sample the same frames at each pass so the render log shows actual submission order.
bool trace_scaler_frame()
{
    static const bool enabled = darwin_env::debug();
    return enabled && Device.dwFrame % 64 == 0;
}

bool temporal_invert4(Fmatrix& out, const Fmatrix& in)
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
	if (!std::isfinite(det) || fabsf(det) <= 1e-12f)
	{
		out.identity();
		return false;
	}
	const float rcp = 1.f / det;
	float* o = &out._11;
	for (int i = 0; i < 16; ++i)
		o[i] = inv[i] * rcp;
    return true;
}

void temporal_draw_quad(ref_geom& geom, float w, float h)
{
	u32 offset = 0;
	FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, geom->vb_stride, offset);
	const u32 color = color_rgba(0, 0, 0, 255);
	pv->set(0, h, EPS_S, 1.f, color, 0.f, 1.f);
	pv++;
	pv->set(0, 0, EPS_S, 1.f, color, 0.f, 0.f);
	pv++;
	pv->set(w, h, EPS_S, 1.f, color, 1.f, 1.f);
	pv++;
	pv->set(w, 0, EPS_S, 1.f, color, 1.f, 0.f);
	pv++;
	RCache.Vertex.Unlock(4, geom->vb_stride);
	RCache.set_Geometry(geom);
	RCache.Render(D3DPT_TRIANGLELIST, offset, 0, 4, 0, 2);
}

void temporal_unbind(CTexture* texture)
{
	if (texture)
		RCache.invalidate_texture_bindings(texture);
}

const char* temporal_feature_reason()
{
	if (!HW.pContext)
		return "the MetalFX interface is missing";
	IMTLD3D11ContextExt2* ext = nullptr;
	if (FAILED(HW.pContext->QueryInterface(IID_IMTLD3D11ContextExt2, (void**)&ext)) || !ext)
		return "the MetalFX interface is missing";
	BOOL supported = FALSE;
	const HRESULT result = ext->CheckFeatureSupport(MTL_FEATURE_DARWIN_METALFX_TEMPORAL_SCALER,
		&supported, sizeof(supported));
	ext->Release();
	if (FAILED(result) || !supported)
		return "temporal scaler is not supported";
	return nullptr;
}
}

void CRenderTarget::temporal_choose_scene_size()
{
	g_xr_scene_scaler.mode = ps_drwn_upscale_mode;
	g_xr_scene_scaler.preset = ps_drwn_temporal_preset;
	g_xr_scene_scaler.output_w = Device.dwWidth;
	g_xr_scene_scaler.output_h = Device.dwHeight;
	temporal.submit = false;
	temporal.jitterX = 0.f;
	temporal.jitterY = 0.f;

	if (ps_drwn_upscale_mode == 0)
	{
		g_xr_scene_scaler.reason[0] = 0;
		dwSceneWidth = Device.dwWidth;
		dwSceneHeight = Device.dwHeight;
		g_xr_scene_scaler.scene_w = dwSceneWidth;
		g_xr_scene_scaler.scene_h = dwSceneHeight;
		SSManager.SetMipLODBias(r__base_mip_bias(), r__effective_mip_bias());
		return;
	}

	const bool forced = g_temporal_force_output;
	if (forced)
		g_temporal_force_output = false;

	u32 render_w = 0, render_h = 0;
	const char* reason = nullptr;
	if (!forced)
	{
		if (RImplementation.o.dx10_msaa)
			reason = "MSAA is enabled";
		else if (Device.dwWidth < 2 || Device.dwHeight < 2 || (Device.dwWidth & 1u) || (Device.dwHeight & 1u))
			reason = "output size is not even";
		else if (!xr_temporal_render_size(ps_drwn_temporal_preset, Device.dwWidth, Device.dwHeight, render_w, render_h))
			reason = "render size is not valid";
		else if (xr_temporal_scale_exceeds(Device.dwWidth, Device.dwHeight, render_w, render_h))
			reason = "render scale exceeds the MetalFX limit of 3.0";
		else
			reason = temporal_feature_reason();
	}

	if (forced || reason)
	{
		if (!forced && reason)
			xr_strcpy(g_xr_scene_scaler.reason, reason);
		dwSceneWidth = Device.dwWidth;
		dwSceneHeight = Device.dwHeight;
	}
	else
	{
		g_xr_scene_scaler.reason[0] = 0;
		dwSceneWidth = render_w;
		dwSceneHeight = render_h;
		temporal.submit = true;
		temporal.history.reset(xr_temporal::Created);
		temporal.history.jitterIndex = 0;
	}
	g_xr_scene_scaler.scene_w = dwSceneWidth;
	g_xr_scene_scaler.scene_h = dwSceneHeight;
	SSManager.SetMipLODBias(r__base_mip_bias(), r__effective_mip_bias());
}

ref_rt CRenderTarget::temporal_other_color(const ref_rt& exclude_a, const ref_rt& exclude_b) const
{
	const ref_rt* pool[] = {&temporal.sceneOutput, &temporal.color, &temporal.postScratch};
	for (const ref_rt* candidate : pool)
		if (*candidate && (*candidate)->pSurface && *candidate != exclude_a && *candidate != exclude_b)
			return *candidate;
	R_ASSERT2(false, "temporal output color pool exhausted");
	return temporal.color;
}

bool CRenderTarget::temporal_ensure_prepare_targets()
{
	if (!rt_Color || RImplementation.o.dx10_msaa || !dwSceneWidth || !dwSceneHeight)
		return false;
	if (!temporal.depth)
		temporal.depth.create(r2_RT_temporal_depth, dwSceneWidth, dwSceneHeight, D3DFMT_D32F_LOCKABLE, 1);
	if (!temporal.motion)
		temporal.motion.create(r2_RT_temporal_motion, dwSceneWidth, dwSceneHeight, D3DFMT_G16R16F, 1);
	return temporal.depth && temporal.depth->pSurface && temporal.depth->pZRT &&
		temporal.motion && temporal.motion->pSurface && temporal.motion->pRT;
}

bool CRenderTarget::temporal_ensure_world_motion()
{
	const u32 ow = Device.dwWidth, oh = Device.dwHeight;
	if (!ow || !oh) return false;
	if (!temporal.worldMotion)
		temporal.worldMotion.create(r2_RT_temporal_world_motion, ow, oh, D3DFMT_A16B16G16R16F, 1);
	return temporal.worldMotion && temporal.worldMotion->pSurface && temporal.worldMotion->pRT;
}

bool CRenderTarget::temporal_ensure_scope_blur()
{
	const u32 bw = Device.dwWidth / 2, bh = Device.dwHeight / 2;
	if (!bw || !bh) return false;
	if (!temporal.scopeBlurH)
		temporal.scopeBlurH.create(r2_RT_temporal_scope_blur_h, bw, bh, D3DFMT_A8R8G8B8, 1);
	if (!temporal.scopeBlur)
		temporal.scopeBlur.create(r2_RT_temporal_scope_blur, bw, bh, D3DFMT_A8R8G8B8, 1);
	return temporal.scopeBlurH && temporal.scopeBlurH->pRT &&
		temporal.scopeBlur && temporal.scopeBlur->pRT;
}

bool CRenderTarget::temporal_ensure_scope_exclusion()
{
	const u32 ow = Device.dwWidth, oh = Device.dwHeight;
	if (!ow || !oh) return false;
	if (!temporal.scopeExclusion)
		temporal.scopeExclusion.create("$user$temporal_scope_exclusion", ow, oh, D3DFMT_L8, 1);
	return temporal.scopeExclusion && temporal.scopeExclusion->pSurface && temporal.scopeExclusion->pRT;
}

bool CRenderTarget::temporal_ensure_fog_targets()
{
	if (!RImplementation.o.ssfx_fog || !dwSceneWidth || !dwSceneHeight)
		return false;
	if (!temporal.fogQuarter)
		temporal.fogQuarter.create(r2_RT_temporal_fog_q, dwSceneWidth / 4, dwSceneHeight / 4, D3DFMT_A8R8G8B8, 1);
	if (!temporal.fogHalf)
		temporal.fogHalf.create(r2_RT_temporal_fog_h, dwSceneWidth / 2, dwSceneHeight / 2, D3DFMT_A8R8G8B8, 1);
	if (!temporal.fogHoldout)
		temporal.fogHoldout.create(r2_RT_temporal_fog, dwSceneWidth, dwSceneHeight, D3DFMT_A8R8G8B8, 1);
	return temporal.fogQuarter && temporal.fogQuarter->pRT &&
		temporal.fogHalf && temporal.fogHalf->pRT &&
		temporal.fogHoldout && temporal.fogHoldout->pRT;
}

bool CRenderTarget::temporal_ensure_fallback_bloom()
{
	const u32 ow = Device.dwWidth, oh = Device.dwHeight;
	if (!ow || !oh) return false;
	if (!temporal.fallbackBloomScratch)
		temporal.fallbackBloomScratch.create("$user$temporal_fallback_bloom_scratch", ow, oh, D3DFMT_A8R8G8B8, 1);
	return temporal.fallbackBloomScratch && temporal.fallbackBloomScratch->pRT;
}

bool CRenderTarget::temporal_ensure_blur_targets()
{
	const u32 ow = Device.dwWidth, oh = Device.dwHeight;
	if (!temporal.submit || !ow || !oh)
		return false;
	const auto clamp1 = [](u32 v) { return v ? v : 1u; };
	const u32 hw = clamp1(ow / 2), hh = clamp1(oh / 2);
	const u32 qw = clamp1(ow / 4), qh = clamp1(oh / 4);
	const u32 ew = clamp1(ow / 8), eh = clamp1(oh / 8);
	const auto ensure = [](ref_rt& rt, LPCSTR name, u32 w, u32 h)
	{
		if (!rt || rt->dwWidth != w || rt->dwHeight != h)
			rt.create(name, w, h, D3DFMT_A8R8G8B8, 1);
		return rt && rt->pSurface && rt->pRT && rt->pTexture;
	};
	return ensure(temporal.blurHalfH, "$user$temporal_blur_h_2", hw, hh) &&
		ensure(temporal.blurHalf, "$user$temporal_blur_2", hw, hh) &&
		ensure(temporal.blurQuarterH, "$user$temporal_blur_h_4", qw, qh) &&
		ensure(temporal.blurQuarter, "$user$temporal_blur_4", qw, qh) &&
		ensure(temporal.blurEighthH, "$user$temporal_blur_h_8", ew, eh) &&
		ensure(temporal.blurEighth, "$user$temporal_blur_8", ew, eh);
}

bool CRenderTarget::temporal_ensure_hdr_bloom()
{
	const u32 hw = Device.dwWidth / 2, hh = Device.dwHeight / 2;
	if (!RImplementation.o.dx11_hdr10 || !hw || !hh) return false;
	const D3DFORMAT scene_fmt = rt_Generic_0 ? rt_Generic_0->fmt : D3DFMT_A16B16G16R16F;
	if (!temporal.hdrBloomSource)
		temporal.hdrBloomSource.create("$user$temporal_hdr_bloom", hw, hh, scene_fmt, 1);
	return temporal.hdrBloomSource && temporal.hdrBloomSource->pRT;
}

bool CRenderTarget::temporal_ensure_hdr_flare()
{
	const u32 hw = Device.dwWidth / 2, hh = Device.dwHeight / 2;
	if (!RImplementation.o.dx11_hdr10 || !hw || !hh) return false;
	const D3DFORMAT scene_fmt = rt_Generic_0 ? rt_Generic_0->fmt : D3DFMT_A16B16G16R16F;
	if (!temporal.hdrFlareSource)
		temporal.hdrFlareSource.create("$user$temporal_hdr_flare", hw, hh, scene_fmt, 1);
	return temporal.hdrFlareSource && temporal.hdrFlareSource->pRT;
}

void CRenderTarget::temporal_create_targets()
{
    if (!rt_Color || RImplementation.o.dx10_msaa || !temporal.submit) return;
    temporal_ensure_prepare_targets();
	const u32 ow = Device.dwWidth, oh = Device.dwHeight;
	const D3DFORMAT post_fmt = RImplementation.o.dx11_hdr10 ? D3DFMT_A16B16G16R16F : D3DFMT_A8R8G8B8;
	const D3DFORMAT scene_fmt = rt_Generic_0 ? rt_Generic_0->fmt : post_fmt;
	const D3DFORMAT distort_fmt = rt_Generic_1 ? rt_Generic_1->fmt : post_fmt;
	// Three-slot output-resolution color pool (sceneOutput + color + postScratch,
	// all at scene_fmt) avoids 8 Bpp SDR inflation and aliases non-overlapping
	// P6->P7->P8->P9->P11 outputs without mid-run allocation churn.
	temporal.color.create(r2_RT_temporal_color, ow, oh, scene_fmt, 1);
	temporal.postScratch.create("$user$temporal_dof", ow, oh, scene_fmt, 1);
	temporal.distortionScene.create(r2_RT_temporal_distort_scene, dwSceneWidth, dwSceneHeight, distort_fmt, 1);
	if (ps_drwn_temporal_reactive.w > 0.f)
		temporal.reactive.create(r2_RT_temporal_reactive, dwSceneWidth, dwSceneHeight, D3DFMT_L8, 1);
	temporal.lateDepth.create(r2_RT_temporal_hud_depth, ow, oh, D3DFMT_D24S8, 1);
	temporal.position.create(r2_RT_temporal_position, ow, oh, D3DFMT_A16B16G16R16F, 1);
	temporal.postPosition.create(r2_RT_temporal_post_position, ow, oh, D3DFMT_A16B16G16R16F, 1);
	temporal.heat.create(r2_RT_temporal_heat, ow, oh, D3DFMT_A8R8G8B8, 1);
	temporal.outputDepth.create(r2_RT_temporal_output_depth, ow, oh, D3DFMT_R32F, 1);
	temporal.outputMotion.create(r2_RT_temporal_output_motion, ow, oh, D3DFMT_G16R16F, 1);
	temporal.outputFlags.create(r2_RT_temporal_output_flags, ow, oh, D3DFMT_A8L8, 1);
}

// Build once per main view before jitter or geometry.
void CRenderTarget::temporal_plan_begin()
{
    using namespace r4_temporal;
    if (Device.m_SecondViewport.IsSVPFrame() || !temporal.submit) return;
    if (temporal.planFrame == Device.dwFrame) return;
    temporal.planFrame = Device.dwFrame;
    unsigned features = 0;
    if (RImplementation.o.ssfx_bloom) features |= SsfxBloom;
    if (ps_r2_mask_control.x > 0) features |= MaskLens;
    if (ps_r2_ls_flags.test(R2FLAG_DOF) || ps_r2_nightvision > 0 || ps_r2_heatvision > 0 || ps_dev_param_8.x >= 1.f)
        features |= PostBlur;
    if (g_xr_scene_scaler.temporal_sharpness > 0) features |= Sharpen;
    if (RImplementation.o.ssfx_motionblur && ps_ssfx_motionblur.y > 0) features |= WorldBlur;
    // These queues/weather contributions can become nonempty later in the frame.
    // Reserve their declared lifetimes conservatively before scene submission.
    features |= Late | Distortion;
    if (RImplementation.o.advancedpp) features |= Volume | Sunshafts;
    if (RImplementation.o.ssfx_fog && ps_ssfx_fog_scattering > 0) features |= Fog;
    if (RImplementation.o.dx11_hdr10 && ps_r4_hdr10_bloom_on) features |= HdrBloom;
    if (RImplementation.o.dx11_hdr10 && ps_r4_hdr10_flare_on) features |= HdrFlare;
    const Config config{{dwSceneWidth, dwSceneHeight}, {Device.dwWidth, Device.dwHeight}, features};
    if (temporal.planValid && temporal.plan.config() == config) return;
    // P6 sharpening runs after reconstruction and changes no scaler input, so
    // toggling it must not discard MetalFX history. Other gate changes reset.
    const auto& previous = temporal.plan.config();
    const bool reset = temporal.planValid && (previous.scene != config.scene || previous.output != config.output ||
        ((previous.features ^ config.features) & ~unsigned(Sharpen)));
    if (reset) temporal_reset_handoff(xr_temporal::Plan, "late composition plan changed");
    temporal.plan.configure(config);
    const auto validation = temporal.plan.validate();
    temporal.planValid = validation.valid;
    R_ASSERT2(validation.valid, validation.error ? validation.error : "invalid temporal frame plan");
    if (darwin_env::debug())
    {
        Msg("* [temporal-plan] target ownership valid scene=%ux%u output=%ux%u gates=0x%x peak=%llu phase=%s (payload; imported/driver/MetalFX/FG storage excluded)",
            dwSceneWidth, dwSceneHeight, Device.dwWidth, Device.dwHeight, features,
            static_cast<unsigned long long>(temporal.plan.conservative_peak_bytes()),
            phase_names[static_cast<unsigned>(temporal.plan.conservative_peak_phase()) - 1]);
        for (const auto& operation : operations)
            Msg("* [temporal-plan] owner=%s operation=%s",
                phase_names[static_cast<unsigned>(operation.owner) - 1], operation.operation);
    }
}

void CRenderTarget::temporal_plan_phase(r4_temporal::Phase phase) const
{
    if (!temporal.submit || Device.m_SecondViewport.IsSVPFrame() || temporal.planFrame != Device.dwFrame) return;
    R_ASSERT2(temporal.planValid, "invalid main-view frame plan");
    const auto& declaration = temporal.plan.pass(phase);
    R_ASSERT2(declaration.phase == phase, "wrong temporal phase owner");
    if (trace_scaler_frame())
        Msg("* [temporal-plan] frame=%u phase=%s", Device.dwFrame, declaration.name);
}

void CRenderTarget::temporal_plan_check(r4_temporal::Phase phase, r4_temporal::Resource resource,
    const ref_rt& target, D3DFORMAT legacy_format) const
{
    using namespace r4_temporal;
    // Native/frame-generation preparation owns a different graph. SVP never
    // validates or changes the main-view plan.
    if (!temporal.submit || Device.m_SecondViewport.IsSVPFrame()) return;
    R_ASSERT2(temporal.planValid && temporal.planFrame == Device.dwFrame, "missing main-view temporal plan");
    const auto& declaration = temporal.plan.resource(resource);
    const auto& pass = temporal.plan.pass(phase);
    bool declared = pass.update == resource;
    for (unsigned i = 0; i < pass.input_count; ++i) declared |= pass.inputs[i] == resource;
    for (unsigned i = 0; i < pass.output_count; ++i) declared |= pass.outputs[i] == resource;
    R_ASSERT2(declared, "temporal pass uses an undeclared resource");
    R_ASSERT2(target && target->pSurface, declaration.name);
    R_ASSERT2(target->dwWidth == declaration.active.width && target->dwHeight == declaration.active.height,
        declaration.name);
    D3DFORMAT expected = legacy_format;
    if (expected == D3DFMT_UNKNOWN)
        switch (declaration.format)
        {
        case Format::RGBA16F: expected = D3DFMT_A16B16G16R16F; break;
        case Format::RGBA8: expected = D3DFMT_A8R8G8B8; break;
        case Format::R8: expected = D3DFMT_L8; break;
        case Format::RG16F: expected = D3DFMT_G16R16F; break;
        case Format::D32F: expected = D3DFMT_D32F_LOCKABLE; break;
        case Format::D24S8: expected = D3DFMT_D24S8; break;
        case Format::R32F: expected = D3DFMT_R32F; break;
        case Format::OwnerDefined: break;
        case Format::RG8: expected = D3DFMT_A8L8; break;
        }
    R_ASSERT2(target->fmt == expected, declaration.name);
    // Existing SDR color/distortion formats are explicit compatibility inputs;
    // the frozen graph's RGBA16F/8 payload ceiling does not change allocations.
    D3D_TEXTURE2D_DESC desc{};
    target->pSurface->GetDesc(&desc);
    R_ASSERT2(desc.Width >= declaration.active.width && desc.Height >= declaration.active.height && desc.SampleDesc.Count == 1,
        declaration.name);
    if (declaration.usage & Write)
        R_ASSERT2(desc.BindFlags & D3D11_BIND_UNORDERED_ACCESS, declaration.name);
    if (declaration.usage & Read)
        R_ASSERT2(desc.BindFlags & D3D11_BIND_SHADER_RESOURCE, declaration.name);
}

void CRenderTarget::temporal_apply_jitter()
{
    if (Device.m_SecondViewport.IsSVPFrame()) return;
    temporal_plan_begin();
    temporal_plan_phase(r4_temporal::Phase::SceneWorld);
    temporal.history.begin(Device.dwFrame, false);
    const unsigned late_plan = (scope_fake_enabled ? 1u : 0u) |
        (scope_3D_fake_enabled ? 2u : 0u);
    if (temporal.settingsInitialized)
    {
        const auto& a = temporal.reactiveContract;
        const auto& b = ps_drwn_temporal_reactive;
        const bool reactive_changed = a.x != b.x || a.y != b.y || a.z != b.z || a.w != b.w;
        // An unsubmitted mask is not part of the scaler contract.
        if (temporal_reactive_submitted && reactive_changed)
            temporal_reset_handoff(xr_temporal::Settings, "temporal contract changed");
        if (temporal.latePlan != late_plan)
            temporal_reset_handoff(xr_temporal::Plan, "late optics plan changed");
    }
    temporal.latePlan = late_plan;
    temporal.reactiveContract = ps_drwn_temporal_reactive;
    temporal.settingsInitialized = true;
    temporal.jitterX = temporal.jitterY = 0.f;
    if (ps_drwn_upscale_mode == 0 || !temporal.submit)
    {
        temporal.history.reset(xr_temporal::Skipped);
        return;
    }
    if (g_pGameLevel != temporal.level)
        temporal_reset_handoff(xr_temporal::Level, "level changed");
    if (Device.dwPrecacheFrame)
        temporal_reset_handoff(xr_temporal::Precache, "precache");
    if (temporal.cameraValid &&
        (Device.vCameraPosition.distance_to(temporal.camera) > 5.f ||
         Device.vCameraDirection.dotproduct(temporal.direction) < .25f ||
         fabsf(Device.fFOV - temporal.fov) > 5.f))
        temporal_reset_handoff(xr_temporal::Camera, "camera discontinuity");
    if (!temporal.cameraValid)
        temporal.history.reset(xr_temporal::InvalidTransforms);

    temporal.currentView = Device.mView;
    temporal.currentProject = Device.mProject_saved;
    // All geometry and the preparation pass use the same accepted, unjittered
    // camera. On reset, use the current camera rather than invalid old matrices.
    Device.mView_prev = temporal.history.pending() ? temporal.currentView : temporal.acceptedView;
    Device.mProject_prev = temporal.history.pending() ? temporal.currentProject : temporal.acceptedProject;
    Device.mFullTransform_prev.mul(Device.mProject_prev, Device.mView_prev);
    Device.wind_anim_prev = temporal.history.pending() ?
        g_pGamePersistent->Environment().wind_anim : temporal.acceptedWind;
    if (!temporal.history.pending())
    {
        auto& grass = g_pGamePersistent->grass_shader_data;
        for (unsigned i = 0; i < 16; ++i)
        {
            grass.prev_pos[i] = temporal.acceptedGrassPosition[i];
            grass.prev_dir[i] = temporal.acceptedGrassDirection[i];
        }
    }
    Device.m_pRender->SetCacheXform_prev(Device.mView_prev, Device.mProject_prev);

    const auto jitter = xr_temporal_jitter(temporal.history.jitterIndex,
        Device.dwWidth, Device.dwHeight, dwSceneWidth, dwSceneHeight);
    temporal.jitterX = jitter.pixelX;
    temporal.jitterY = jitter.pixelY;
    temporal.jitterFrame = Device.dwFrame;
    Device.mProject._31 += jitter.clipX;
    Device.mProject._32 += jitter.clipY;
	Device.mFullTransform.mul(Device.mProject, Device.mView);
	temporal_invert4(Device.mInvFullTransform, Device.mFullTransform);
	RCache.set_xform_project(Device.mProject);
}

void CRender::temporal_apply_object(IRenderable* object)
{
    if (!Target->temporal.submit || ps_drwn_upscale_mode == 0 || Device.m_SecondViewport.IsSVPFrame()) return;
    if (!object) { RCache.set_xform_world_prev(RCache.xforms.m_w); return; }
    auto& transforms = object->renderable.temporalWorld;
    transforms.stage(RCache.xforms.m_w, Device.dwFrame, Target->temporal.history);
    RCache.set_xform_world_prev(transforms.previous(RCache.xforms.m_w, Target->temporal.history));
}

void CRenderTarget::temporal_reset_handoff(unsigned reason, const char* description)
{
    temporal.history.reset(reason);
    // Named handoff only for discontinuities which invalidate both histories.
    if (g_xr_frame_generation.requested || frame_gen_history >= 0)
        frame_generation_reset(description);
}

void CRenderTarget::temporal_finish_frame()
{
    if (Device.m_SecondViewport.IsSVPFrame()) return;
    if (!temporal.history.finish(false)) return;
    temporal.acceptedView = temporal.currentView;
    temporal.acceptedProject = temporal.currentProject;
    temporal.acceptedWind = g_pGamePersistent->Environment().wind_anim;
    const auto& grass = g_pGamePersistent->grass_shader_data;
    temporal.acceptedGrassPosition[0].set(Device.vCameraPosition.x, Device.vCameraPosition.y, Device.vCameraPosition.z, -1);
    temporal.acceptedGrassDirection[0].set(0, -99, 0, 1);
    for (unsigned i = 1; i < 16; ++i)
    {
        temporal.acceptedGrassPosition[i].set(grass.pos[i].x, grass.pos[i].y, grass.pos[i].z, grass.radius_curr[i]);
        temporal.acceptedGrassDirection[i].set(grass.dir[i].x, grass.dir[i].y, grass.dir[i].z, grass.str[i]);
    }
    temporal.camera = Device.vCameraPosition;
    temporal.direction = Device.vCameraDirection;
    temporal.fov = Device.fFOV;
    temporal.level = g_pGameLevel;
    temporal.cameraValid = true;
}

// HUD G-buffer pass only: offset the HUD projection by this frame's pixel jitter,
// matching the world projection. Late (afterupscaling) HUD keeps Device.mProjectHud.
void CRenderTarget::temporal_jitter_hud()
{
	if (Device.m_SecondViewport.IsSVPFrame() || temporal.jitterFrame != Device.dwFrame || !dwSceneWidth || !dwSceneHeight)
		return;
	Device.mProject._31 += 2.f * temporal.jitterX / float(dwSceneWidth);
	Device.mProject._32 += -2.f * temporal.jitterY / float(dwSceneHeight);
	Device.mFullTransform.mul(Device.mProject, Device.mView);
	RCache.set_xform_project(Device.mProject);
}

bool CRenderTarget::temporal_reject(const char* reason)
{
    temporal.history.reset(xr_temporal::Failed);
	xr_strcpy(g_xr_scene_scaler.reason, reason);
	g_xr_scene_scaler.mode = ps_drwn_upscale_mode;
	g_xr_scene_scaler.preset = ps_drwn_temporal_preset;
	if (!g_temporal_force_output)
	{
		g_temporal_force_output = true;
		xr_console_execute("vid_restart");
	}
	Msg("! temporal upscaling: %s (scene %ux%u, output %ux%u)", reason, dwSceneWidth, dwSceneHeight,
		Device.dwWidth, Device.dwHeight);
	return false;
}

bool CRenderTarget::temporal_prepare(bool frame_generation)
{
    if (temporal.inputsFrame == Device.dwFrame) return true;
    auto reject = [&](const char* reason) {
        if (!frame_generation) return temporal_reject(reason);
        if (reason != g_xr_frame_generation.reason) xr_strcpy(g_xr_frame_generation.reason, reason);
        return false;
    };
	if (frame_generation)
		temporal_ensure_prepare_targets();
	if (!rt_Color || !rt_Color->pSurface || (!frame_generation && (!temporal.sceneOutput || !temporal.sceneOutput->pSurface)) ||
		!temporal.depth || !temporal.depth->pSurface || !temporal.motion || !temporal.motion->pSurface ||
		!temporal.sceneDepth || !temporal.sceneDepth->pSurface || !rt_ssfx_motion_vectors || !s_temporal_motion)
		return reject("temporal targets are missing");

    if (!frame_generation)
    {
        D3D_TEXTURE2D_DESC output_desc = {};
        temporal.sceneOutput->pSurface->GetDesc(&output_desc);
        if (!(output_desc.BindFlags & D3D11_BIND_UNORDERED_ACCESS))
            return reject("temporal output is not writable by MetalFX");
    }
    temporal_plan_check(r4_temporal::Phase::TemporalPrepare, r4_temporal::Resource::SceneDepth, temporal.depth);
    temporal_plan_check(r4_temporal::Phase::TemporalPrepare, r4_temporal::Resource::SceneMotion, temporal.motion);
	const float rw = float(dwSceneWidth);
	const float rh = float(dwSceneHeight);
	RCache.set_Z(FALSE);

	if (!s_temporal_motion->E[0])
		return reject("temporal motion pass is missing");

	Fmatrix inverse_vp;
	temporal.currentVP.mul(Device.mProject_saved, Device.mView);
	temporal.previousVP.mul(Device.mProject_prev, Device.mView_prev);
    if (!temporal_invert4(inverse_vp, temporal.currentVP))
    {
        if (!frame_generation) temporal.history.reset(xr_temporal::InvalidTransforms);
        return reject("invalid temporal camera transform");
    }

	static const shared_str str_m_temporal_inv_vp("m_temporal_inv_vp");
	static const shared_str str_m_temporal_vp_prev("m_temporal_vp_prev");
	static const shared_str str_temporal_jitter("temporal_jitter");

	RCache.set_Element(s_temporal_motion->E[0]);
	RCache.set_c(str_m_temporal_inv_vp, inverse_vp);
	RCache.set_c(str_m_temporal_vp_prev, temporal.previousVP);
	const float uv_x = dwSceneWidth ? temporal.jitterX / float(dwSceneWidth) : 0.f;
	const float uv_y = dwSceneHeight ? temporal.jitterY / float(dwSceneHeight) : 0.f;
	RCache.set_c(str_temporal_jitter, uv_x, uv_y, 0.f, 0.f);
	u_setrt(dwSceneWidth, dwSceneHeight, temporal.motion->pRT, nullptr, nullptr, temporal.depth->pZRT);
	set_viewport_size(HW.pContext, rw, rh);
	temporal_draw_quad(g_combine, rw, rh);

	u_setrt(Device.dwWidth, Device.dwHeight, nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(rt_Color->pTexture._get());
	temporal_unbind(temporal.sceneDepth->pTexture._get());
	temporal_unbind(rt_ssfx_motion_vectors->pTexture._get());
	temporal_unbind(temporal.sceneOutput ? temporal.sceneOutput->pTexture._get() : nullptr);
	temporal_unbind(temporal.depth->pTexture._get());
	temporal_unbind(temporal.motion->pTexture._get());
    temporal.inputsFrame = Device.dwFrame;
	return true;
}

bool CRenderTarget::temporal_upscale()
{
	if (!temporal.submit || Device.m_SecondViewport.IsSVPFrame())
		return false;
	if (Device.dwPrecacheFrame)
    {
        temporal.history.reset(xr_temporal::Precache | xr_temporal::Skipped);
        return false;
    }
	temporal_plan_phase(r4_temporal::Phase::TemporalPrepare);
	if (!temporal_prepare())
		return false;
	temporal_plan_phase(r4_temporal::Phase::TemporalUpscale);

	IMTLD3D11ContextExt2* ext = nullptr;
	if (FAILED(HW.pContext->QueryInterface(IID_IMTLD3D11ContextExt2, (void**)&ext)) || !ext)
		return temporal_reject("the MetalFX interface is missing");

	MTL_TEMPORAL_UPSCALE_D3D11_DESC desc = {};
    xr_temporal_configure_inputs(desc, dwSceneWidth, dwSceneHeight,
        temporal.jitterX, temporal.jitterY, temporal.history.pending());
	const ref_rt& input = rt_Generic_0;
	const ref_rt& output = temporal.sceneOutput;
	if (!input || !input->pSurface || !output || !output->pSurface)
	{
		ext->Release();
		return temporal_reject("temporal targets are missing");
	}
    temporal_plan_check(r4_temporal::Phase::TemporalUpscale, r4_temporal::Resource::SceneColor, input,
        input->fmt);
    temporal_plan_check(r4_temporal::Phase::TemporalUpscale, r4_temporal::Resource::OutputSceneColor, output, input->fmt);
    D3D_TEXTURE2D_DESC color{}, depth{}, motion{}, destination{};
    input->pSurface->GetDesc(&color);
    temporal.depth->pSurface->GetDesc(&depth);
    temporal.motion->pSurface->GetDesc(&motion);
    output->pSurface->GetDesc(&destination);
    const bool valid = xr_temporal_content_valid(dwSceneWidth, dwSceneHeight,
        color.Width, color.Height, destination.Width, destination.Height) &&
        destination.Width == Device.dwWidth && destination.Height == Device.dwHeight &&
        depth.Width == color.Width && depth.Height == color.Height &&
        motion.Width == color.Width && motion.Height == color.Height &&
        color.SampleDesc.Count == 1 && depth.SampleDesc.Count == 1 &&
        motion.SampleDesc.Count == 1 && destination.SampleDesc.Count == 1 &&
        color.Format == destination.Format && depth.Format == DXGI_FORMAT_R32_TYPELESS &&
        motion.Format == DXGI_FORMAT_R16G16_FLOAT &&
        (color.BindFlags & D3D11_BIND_SHADER_RESOURCE) &&
        (depth.BindFlags & D3D11_BIND_SHADER_RESOURCE) &&
        (motion.BindFlags & D3D11_BIND_SHADER_RESOURCE) &&
        (destination.BindFlags & D3D11_BIND_UNORDERED_ACCESS);
    if (!valid)
    {
        ext->Release();
        return temporal_reject("invalid temporal resource contract");
    }
    temporal.inputAllocationWidth = color.Width;
    temporal.inputAllocationHeight = color.Height;
	// MetalFX writes the output from compute: no render-target or depth slot may
	// still reference it (or the inputs) when the scaler encodes.
	u_setrt(Device.dwWidth, Device.dwHeight, nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(input->pTexture._get());
	temporal_unbind(output->pTexture._get());
	// Eye adaptation is not a measured MetalFX exposure multiplier.
    temporal.resetReasons = temporal.history.reasons;
	desc.Color = input->pSurface;
	desc.Depth = temporal.depth->pSurface;
	desc.MotionVector = temporal.motion->pSurface;
	desc.Output = output->pSurface;
	desc.ReactiveMask = (ps_drwn_temporal_reactive.w > 0.f && temporal.reactive && temporal.reactiveFrame == Device.dwFrame)
		? temporal.reactive->pSurface
		: nullptr;
	const HRESULT submitted = ext->TemporalUpscale(&desc);
    temporal.history.submission(SUCCEEDED(submitted));
	ext->Release();
	// Output-resolution passes (late HUD, sharpen, post, UI) use the base bias.
	SSManager.SetSceneMipBias(false);
	if (FAILED(submitted))
	{
		// DXMT skipped the scaler: report it instead of claiming temporal output,
		// and let this frame use the ordinary path. No restart; the next frame retries.
		static bool reported = false;
		xr_strcpy(g_xr_scene_scaler.reason, "MetalFX temporal scaler rejected or failed this frame");
		g_xr_scene_scaler.mode = ps_drwn_upscale_mode;
		g_xr_scene_scaler.preset = ps_drwn_temporal_preset;
		if (!reported)
		{
			reported = true;
			Msg("! temporal upscaling: DXMT rejected the submission (hr=0x%08x, scene %ux%u, output %ux%u)",
				u32(submitted), dwSceneWidth, dwSceneHeight, Device.dwWidth, Device.dwHeight);
		}
		return false;
	}
    static const bool render_debug = darwin_env::debug();
    const bool log_submission = trace_scaler_frame() || ((render_debug || trace_temporal_resets) && desc.InReset);
    if (log_submission)
        Msg("* [scaling] frame=%u reconstruct scene=%ux%u output=%ux%u jitter=%.3f,%.3f mip=%.3f mask=%u reset=%u",
            Device.dwFrame, dwSceneWidth, dwSceneHeight, Device.dwWidth, Device.dwHeight, temporal.jitterX,
            temporal.jitterY, r__effective_mip_bias(), desc.ReactiveMask != nullptr, unsigned(desc.InReset));
    if (log_submission)
        Msg("* [temporal-inputs] frame=%u motion=current-to-previous-UV scale=%.0f,%.0f depthReversed=0 preExposure=1 autoExposure=0 exposure=null phases=%u index=%u resetReasons=0x%x",
            Device.dwFrame, desc.MotionVectorScaleX, desc.MotionVectorScaleY,
            xr_temporal_phase_count(Device.dwWidth, Device.dwHeight, dwSceneWidth, dwSceneHeight),
            temporal.history.jitterIndex, temporal.resetReasons);
	temporal.reconstructedFrame = Device.dwFrame;
	g_xr_scene_scaler.reason[0] = 0;
	g_xr_scene_scaler.mode = 1;
	g_xr_scene_scaler.preset = ps_drwn_temporal_preset;
	g_xr_scene_scaler.scene_w = dwSceneWidth;
	g_xr_scene_scaler.scene_h = dwSceneHeight;
	g_xr_scene_scaler.output_w = Device.dwWidth;
	g_xr_scene_scaler.output_h = Device.dwHeight;
	return true;
}

CTexture* CRenderTarget::temporal_prepare_reactive()
{
	g_xr_scene_scaler.temporal_reactive[0] = ps_drwn_temporal_reactive.x;
	g_xr_scene_scaler.temporal_reactive[1] = ps_drwn_temporal_reactive.y;
	g_xr_scene_scaler.temporal_reactive[2] = ps_drwn_temporal_reactive.z;
	g_xr_scene_scaler.temporal_reactive[3] = ps_drwn_temporal_reactive.w;
	if (Device.m_SecondViewport.IsSVPFrame())
		return nullptr;
	temporal.reactiveFrame = u32(-1);
	// The scaler receives a null reactive mask until R1 Step 7 decides masking,
	// so do not snapshot the scene or build a mask nobody consumes.
	if (!temporal_reactive_submitted || ps_drwn_upscale_mode == 0 || !temporal.submit || g_temporal_force_output || Device.dwPrecacheFrame ||
		ps_drwn_temporal_reactive.w <= 0.f || RImplementation.o.dx10_msaa)
		return nullptr;

	const auto sampleable = [](const ref_rt& target) {
		return target && target->pSurface && target->pTexture && target->pTexture->get_SRView();
	};
	if (!temporal.reactive || temporal.reactive->dwWidth != dwSceneWidth || temporal.reactive->dwHeight != dwSceneHeight)
		temporal.reactive.create(r2_RT_temporal_reactive, dwSceneWidth, dwSceneHeight, D3DFMT_L8, 1);
	if (!temporal.reactive || !temporal.reactive->pSurface || !temporal.reactive->pRT ||
		!s_temporal_reactive || !s_temporal_reactive->E[0] || !sampleable(rt_Generic_0) ||
		!sampleable(temporal.sceneDepth) || !sampleable(rt_ssfx_motion_vectors))
		return nullptr;

	// The glass copy follows this call, before any forward draws.
	if (RImplementation.o.ssfx_glass)
		return sampleable(rt_Generic_temp) ? rt_Generic_temp->pTexture._get() : nullptr;

	ID3D11Texture2D* previous = temporal.reactiveSnapshot.texture();
	if (FAILED(temporal.reactiveSnapshot.capture(HW.pDevice, HW.pContext, rt_Generic_0->pSurface)))
		return nullptr;

	ID3D11Texture2D* snapshot = temporal.reactiveSnapshot.texture();
	if (!temporal.reactiveSnapshotTexture)
		temporal.reactiveSnapshotTexture.create(r2_RT_temporal_reactive_snapshot);
	if (snapshot != previous || !temporal.reactiveSnapshotTexture->get_SRView())
	{
		dx10_set_debug_name(snapshot, r2_RT_temporal_reactive_snapshot);
		temporal_unbind(temporal.reactiveSnapshotTexture._get());
		temporal.reactiveSnapshotTexture->surface_set(snapshot);
	}
	return temporal.reactiveSnapshotTexture->get_SRView() ? temporal.reactiveSnapshotTexture._get() : nullptr;
}

void CRenderTarget::temporal_build_reactive(CTexture& snapshot)
{
	PIX_EVENT(temporal_reactive);
	static const shared_str str_temporal_reactive("temporal_reactive");
	const float rw = float(dwSceneWidth), rh = float(dwSceneHeight);
	u_setrt(dwSceneWidth, dwSceneHeight, temporal.reactive->pRT, nullptr, nullptr, nullptr);
	set_viewport_size(HW.pContext, rw, rh);
	// temporal_reactive.ps compresses color via c / (1 + max(c)), which maps SDR
	// [0, 1] into [0, 0.5] and halves forward-pass deltas compared to HDR16F.
	const float sdr_gain = (rt_Generic_0->fmt == D3DFMT_A16B16G16R16F) ? 1.f : 2.f;
	RCache.set_Element(s_temporal_reactive->E[0]);
	RCache.set_c(str_temporal_reactive, ps_drwn_temporal_reactive.x * sdr_gain, ps_drwn_temporal_reactive.y,
		ps_drwn_temporal_reactive.z, 0.f);
	temporal_draw_quad(g_combine, rw, rh);

	temporal_unbind(&snapshot);
	temporal_unbind(rt_Generic_0->pTexture._get());
	temporal_unbind(rt_ssfx_motion_vectors->pTexture._get());
	temporal_unbind(temporal.sceneDepth->pTexture._get());
	temporal_unbind(temporal.reactive->pTexture._get());
	// Restore the forward-pass targets for the PP-UI and volumetric passes that follow.
	u_setrt(rt_Generic_0, rt_Heat, rt_ssfx_motion_vectors, get_scene_zb());
    if (trace_scaler_frame())
        Msg("* [scaling] frame=%u reactive mask", Device.dwFrame);
	temporal.reactiveFrame = Device.dwFrame;
}

bool CRenderTarget::temporal_post_ready() const
{
	return temporal.submit && temporal_late_ready() && !Device.m_SecondViewport.IsSVPFrame() && !Device.dwPrecacheFrame &&
		rt_Generic_0 && rt_Color && rt_dof &&
		temporal.sceneOutput && temporal.sceneOutput->pSurface &&
		temporal.color && temporal.color->pSurface &&
		temporal.postScratch && temporal.postScratch->pSurface &&
		temporal.postPosition && temporal.postPosition->pSurface &&
		temporal.distort && temporal.distort->pSurface &&
		temporal.distortionScene && temporal.distortionScene->pSurface &&
		s_temporal_fog_holdout && s_temporal_fog_holdout->E[0] &&
		s_temporal_world_composite && s_temporal_world_composite->E[0] &&
		s_temporal_world_motion && s_temporal_world_motion->E[0] &&
		s_temporal_distort_composite && s_temporal_distort_composite->E[0] &&
		s_temporal_scope_blur && s_temporal_scope_blur->E[0] && s_temporal_scope_blur->E[1] &&
		s_temporal_late_mask && s_temporal_late_mask->E[0] && s_temporal_late_mask->E[1] &&
		s_temporal_p11_exclude && s_temporal_p11_exclude->E[0];
}

// Scene dimensions are never mutated; jitter UV always uses immutable scene dimensions.
bool CRenderTarget::temporal_resample_distort()
{
	if (!s_temporal_distort || !s_temporal_distort->E[0] || !temporal.distort || !temporal.distort->pRT ||
		!temporal.distortionScene || !temporal.distortionScene->pTexture || !dwSceneWidth || !dwSceneHeight)
		return false;
	temporal_plan_check(r4_temporal::Phase::LateOptics, r4_temporal::Resource::DistortionScene, temporal.distortionScene, rt_Generic_1->fmt);
	temporal_plan_check(r4_temporal::Phase::LateOptics, r4_temporal::Resource::DistortionOutput, temporal.distort, rt_Generic_1->fmt);
	PIX_EVENT(temporal_distort);
	const float w = float(Device.dwWidth), h = float(Device.dwHeight);
	u_setrt(Device.dwWidth, Device.dwHeight, nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(temporal.distortionScene->pTexture._get());
	temporal_unbind(temporal.distort->pTexture._get());
	const CBackend::TextureBinding bindings[] = {
		{rt_Generic_1->pTexture._get(), temporal.distortionScene->pTexture._get()}
	};
	RCache.set_Element(s_temporal_distort->E[0], 0, bindings);
	static const shared_str str_temporal_jitter("temporal_jitter");
	RCache.set_c(str_temporal_jitter, temporal.jitterX / float(dwSceneWidth),
		temporal.jitterY / float(dwSceneHeight), 0.f, 0.f);
	u_setrt(Device.dwWidth, Device.dwHeight, temporal.distort->pRT, nullptr, nullptr, nullptr);
	discard_rt(temporal.distort);
	set_viewport_size(HW.pContext, w, h);
	RCache.set_Stencil(FALSE);
	temporal_draw_quad(g_combine, w, h);
	u_setrt(Device.dwWidth, Device.dwHeight, nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(temporal.distortionScene->pTexture._get());
	temporal_unbind(temporal.distort->pTexture._get());
	return true;
}

ref_rt& CRenderTarget::temporal_post_scene()
{
    if (!temporal.outputPost) return rt_Generic_0;
    return temporal.currentPostScene ? temporal.currentPostScene : temporal.sceneOutput;
}

ref_rt& CRenderTarget::temporal_post_color()
{
    if (!temporal.outputPost) return rt_Color;
    return temporal.currentPostColor ? temporal.currentPostColor : temporal.color;
}

ref_rt& CRenderTarget::temporal_post_scratch()
{
    if (!temporal.outputPost) return rt_dof;
    return temporal.currentPostScratch ? temporal.currentPostScratch : temporal.postScratch;
}

ref_rt& CRenderTarget::temporal_post_blur_h_2()
{
    return (temporal.outputPost && temporal.blurHalfH) ? temporal.blurHalfH : rt_blur_h_2;
}

ref_rt& CRenderTarget::temporal_post_blur_2()
{
    return (temporal.outputPost && temporal.blurHalf) ? temporal.blurHalf : rt_blur_2;
}

ref_rt& CRenderTarget::temporal_post_blur_h_4()
{
    return (temporal.outputPost && temporal.blurQuarterH) ? temporal.blurQuarterH : rt_blur_h_4;
}

ref_rt& CRenderTarget::temporal_post_blur_4()
{
    return (temporal.outputPost && temporal.blurQuarter) ? temporal.blurQuarter : rt_blur_4;
}

ref_rt& CRenderTarget::temporal_post_blur_h_8()
{
    return (temporal.outputPost && temporal.blurEighthH) ? temporal.blurEighthH : rt_blur_h_8;
}

ref_rt& CRenderTarget::temporal_post_blur_8()
{
    return (temporal.outputPost && temporal.blurEighth) ? temporal.blurEighth : rt_blur_8;
}

void CRenderTarget::temporal_set_post_element(ShaderElement* element, u32 pass)
{
    if (!temporal.outputPost)
    {
        RCache.set_Element(element, pass);
        return;
    }
    const bool use_world_motion = temporal.submit && temporal.worldMotionFrame == Device.dwFrame &&
        temporal.worldMotion && temporal.worldMotion->pTexture;
    CBackend::TextureBinding bindings[11] = {
        {rt_Generic_0->pTexture._get(), temporal_post_scene()->pTexture._get()},
        {rt_dof->pTexture._get(), temporal_post_scratch()->pTexture._get()},
        {rt_Position->pTexture._get(), temporal.submit ? temporal.postPosition->pTexture._get() : rt_Position->pTexture._get()},
        {rt_Heat->pTexture._get(), temporal.submit ? temporal.heat->pTexture._get() : rt_Heat->pTexture._get()},
        {rt_ssfx_motion_vectors->pTexture._get(), use_world_motion ? temporal.worldMotion->pTexture._get() : rt_ssfx_motion_vectors->pTexture._get()}
    };
    std::size_t count = 5;
    const struct { const ref_rt& legacy; const ref_rt& post; } blur_maps[] = {
        {rt_blur_h_2, temporal.blurHalfH}, {rt_blur_2, temporal.blurHalf},
        {rt_blur_h_4, temporal.blurQuarterH}, {rt_blur_4, temporal.blurQuarter},
        {rt_blur_h_8, temporal.blurEighthH}, {rt_blur_8, temporal.blurEighth}
    };
    for (const auto& entry : blur_maps)
        if (entry.legacy && entry.legacy->pTexture && entry.post && entry.post->pTexture)
            bindings[count++] = {entry.legacy->pTexture._get(), entry.post->pTexture._get()};
    RCache.set_Element(element, pass, std::span<const CBackend::TextureBinding>(bindings, count));
}

void CRenderTarget::temporal_present_end(bool restore_backbuffer)
{
    if (!temporal.outputPost && !temporal.currentPostScene && !temporal.currentPostColor && !temporal.currentPostScratch)
        return;
    if (HW.pContext)
        u_setrt(Device.dwWidth, Device.dwHeight, nullptr, nullptr, nullptr, nullptr);
    const ref_rt* unbinds[] = {
        &temporal.sceneOutput, &temporal.color, &temporal.postScratch,
        &temporal.blurHalfH, &temporal.blurHalf,
        &temporal.blurQuarterH, &temporal.blurQuarter,
        &temporal.blurEighthH, &temporal.blurEighth,
        &temporal.fallbackBloomScratch
    };
    for (const ref_rt* target : unbinds)
        if (*target && (*target)->pTexture)
            temporal_unbind((*target)->pTexture._get());
    if (restore_backbuffer && HW.pContext && HW.pBaseRT)
    {
        u_setrt(Device.dwWidth, Device.dwHeight, HW.pBaseRT, nullptr, nullptr, HW.pBaseZB);
        set_viewport_size(HW.pContext, float(Device.dwWidth), float(Device.dwHeight));
    }
	temporal.outputPost = temporal.sharpened = false;
	temporal.outputDistort = temporal.lateExcludeActive = temporal.sceneScreenRes = false;
	temporal.currentPostScene = nullptr;
	temporal.currentPostColor = nullptr;
	temporal.currentPostScratch = nullptr;
	if (temporal.lateDepth && temporal.lateDepth->pZRT)
		discard_zb(temporal.lateDepth->pZRT);
}

// P6 TemporalSharpen: sharpens OutputSceneColor into OutputSharpScene before
// WorldComposite and LateOptics so sights, lens and PDA stay unsharpened.
void CRenderTarget::temporal_sharpen_scene()
{
	const float strength = g_xr_scene_scaler.temporal_sharpness;
	temporal.sharpened = false;
	temporal.currentPostScene = temporal.sceneOutput;
	if (!temporal.outputPost || strength <= 0.f || !s_temporal_sharpen || !s_temporal_sharpen->E[0])
		return;
	PIX_EVENT(temporal_sharpen);
	if (trace_scaler_frame())
		Msg("* [scaling] frame=%u sharpen strength=%.1f", Device.dwFrame, strength);
	const ref_rt dst = temporal_other_color(temporal.sceneOutput);
	temporal_plan_check(r4_temporal::Phase::TemporalSharpen, r4_temporal::Resource::OutputSceneColor,
		temporal.sceneOutput, temporal.sceneOutput->fmt);
	temporal_plan_check(r4_temporal::Phase::TemporalSharpen, r4_temporal::Resource::OutputSharpScene,
		dst, temporal.sceneOutput->fmt);
	const float w = float(Device.dwWidth), h = float(Device.dwHeight);
	u_setrt(Device.dwWidth, Device.dwHeight, nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(dst->pTexture._get());
	temporal_unbind(temporal.sceneOutput->pTexture._get());
	{
		RCache.set_Element(s_temporal_sharpen->E[0]);
		static const shared_str str_temporal_sharpness("temporal_sharpness");
		RCache.set_c(str_temporal_sharpness, strength, 0.f, 0.f, 0.f);
		u_setrt(Device.dwWidth, Device.dwHeight, dst->pRT, nullptr, nullptr, nullptr);
		discard_rt(dst);
		set_viewport_size(HW.pContext, w, h);
		RCache.set_Stencil(FALSE);
		temporal_draw_quad(g_combine, w, h);
		u_setrt(Device.dwWidth, Device.dwHeight, nullptr, nullptr, nullptr, nullptr);
	}
	temporal_unbind(dst->pTexture._get());
	temporal_unbind(temporal.sceneOutput->pTexture._get());
	temporal.sharpened = true;
	temporal.currentPostScene = dst;
}

// P7 WorldComposite: composite dedicated P2 holdouts (sunshafts, fog scattering)
// using depth-aware, jitter-compensated upsampling onto OutputWorldColor.
void CRenderTarget::temporal_composite_world(bool do_sunshafts, bool do_fog, bool apply_sharpen)
{
	if (!do_sunshafts && !do_fog)
		return;
	PIX_EVENT(temporal_world_composite);
	const bool sharpen_inline = apply_sharpen && !temporal.sharpened && temporal.outputPost && g_xr_scene_scaler.temporal_sharpness > 0.f;
	const ref_rt dst = temporal_other_color(temporal.currentPostScene);
	temporal_plan_check(r4_temporal::Phase::WorldComposite,
		temporal.sharpened ? r4_temporal::Resource::OutputSharpScene : r4_temporal::Resource::OutputSceneColor,
		temporal.currentPostScene, temporal.sceneOutput->fmt);
	temporal_plan_check(r4_temporal::Phase::WorldComposite, r4_temporal::Resource::OutputWorldColor,
		dst, temporal.sceneOutput->fmt);

	const u32 ow = Device.dwWidth, oh = Device.dwHeight;
	u_setrt(ow, oh, nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(temporal.currentPostScene->pTexture._get());
	temporal_unbind(dst->pTexture._get());

	if (do_sunshafts)
		temporal_plan_check(r4_temporal::Phase::WorldComposite, r4_temporal::Resource::SunshaftHoldout, rt_sunshafts_1);
	if (do_fog)
		temporal_plan_check(r4_temporal::Phase::WorldComposite, r4_temporal::Resource::FogHoldout, temporal.fogHoldout);

	temporal_plan_check(r4_temporal::Phase::WorldComposite, r4_temporal::Resource::SceneDepth, temporal.sceneDepth, D3DFMT_D24S8);
	temporal_plan_check(r4_temporal::Phase::WorldComposite, r4_temporal::Resource::OutputDepth, temporal.outputDepth);
	temporal_unbind(temporal.sceneDepth->pTexture._get());
	temporal_unbind(temporal.outputDepth->pTexture._get());
	if (rt_sunshafts_1) temporal_unbind(rt_sunshafts_1->pTexture._get());
	if (temporal.fogHoldout) temporal_unbind(temporal.fogHoldout->pTexture._get());

	const CBackend::TextureBinding bindings[] = {
		{rt_Generic_0->pTexture._get(), temporal.currentPostScene->pTexture._get()},
		{rt_sunshafts_0->pTexture._get(), (do_fog && temporal.fogHoldout) ? temporal.fogHoldout->pTexture._get() : rt_sunshafts_1->pTexture._get()}
	};
	RCache.set_Element(s_temporal_world_composite->E[0], 0, bindings);
	static const shared_str str_temporal_jitter("temporal_jitter");
	static const shared_str str_composite_params("temporal_composite_params");
	static const shared_str str_temporal_sharpness("temporal_sharpness");
	static const shared_str str_c_sunshafts("c_sunshafts");
	const float sw = float(dwSceneWidth), sh = float(dwSceneHeight);
	RCache.set_c(str_temporal_jitter, temporal.jitterX / sw, temporal.jitterY / sh, 0.f, 0.f);
	RCache.set_c(str_composite_params, do_sunshafts ? 1.f : 0.f, do_fog ? 1.f : 0.f, 1.f / sw, 1.f / sh);
	RCache.set_c(str_temporal_sharpness, sharpen_inline ? g_xr_scene_scaler.temporal_sharpness : 0.f, 0.f, 0.f, 0.f);
	CEnvDescriptor& env = *g_pGamePersistent->Environment().CurrentEnv;
	const float ss_exposure = env.m_fSunShaftsIntensity < 1.f ? (env.m_fSunShaftsIntensity * 2.0f) : 1.f;
	RCache.set_c(str_c_sunshafts, ss_exposure, ps_r2_ss_sunshafts_length, 0.f, ps_r2_ss_sunshafts_radius);

	u_setrt(ow, oh, dst->pRT, nullptr, nullptr, nullptr);
	discard_rt(dst);
	set_viewport_size(HW.pContext, float(ow), float(oh));
	RCache.set_Stencil(FALSE);
	temporal_draw_quad(g_combine, float(ow), float(oh));
	u_setrt(ow, oh, nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(dst->pTexture._get());
	temporal_unbind(temporal.currentPostScene->pTexture._get());
	temporal.currentPostScene = dst;
	if (sharpen_inline)
		temporal.sharpened = true;
}

bool CRenderTarget::temporal_prepare_world_motion()
{
	if (!temporal_ensure_world_motion())
		return false;
	PIX_EVENT(temporal_world_motion);
	const u32 ow = Device.dwWidth, oh = Device.dwHeight;
	temporal_plan_check(r4_temporal::Phase::WorldMotionBlur, r4_temporal::Resource::WorldMotion, temporal.worldMotion);
	temporal_plan_check(r4_temporal::Phase::WorldMotionBlur, r4_temporal::Resource::OutputMotion, temporal.outputMotion);
	temporal_plan_check(r4_temporal::Phase::WorldMotionBlur, r4_temporal::Resource::OutputFlags, temporal.outputFlags);
	u_setrt(ow, oh, nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(temporal.worldMotion->pTexture._get());
	RCache.set_Element(s_temporal_world_motion->E[0]);
	u_setrt(ow, oh, temporal.worldMotion->pRT, nullptr, nullptr, nullptr);
	discard_rt(temporal.worldMotion);
	set_viewport_size(HW.pContext, float(ow), float(oh));
	RCache.set_Stencil(FALSE);
	temporal_draw_quad(g_combine, float(ow), float(oh));
	u_setrt(ow, oh, nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(temporal.worldMotion->pTexture._get());
	temporal.worldMotionFrame = Device.dwFrame;
	return true;
}

void CRenderTarget::temporal_compose_distortion()
{
	PIX_EVENT(temporal_distort_composite);
	const u32 ow = Device.dwWidth, oh = Device.dwHeight;
	temporal.outputDistort = temporal_resample_distort();
	if (!temporal.outputDistort)
		return;
	const ref_rt dst = temporal_other_color(temporal.currentPostScene);
	temporal_plan_check(r4_temporal::Phase::LateOptics, r4_temporal::Resource::OutputComposedColor,
		dst, rt_Generic_0->fmt);
	u_setrt(ow, oh, nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(temporal.currentPostScene->pTexture._get());
	temporal_unbind(dst->pTexture._get());
	const ref_rt& distortion = temporal.distort;
	const ref_rt& position = temporal.postPosition;
	temporal_unbind(distortion->pTexture._get());
	const CBackend::TextureBinding bindings[] = {
		{rt_Generic_0->pTexture._get(), temporal.currentPostScene->pTexture._get()},
		{rt_Generic_1->pTexture._get(), distortion->pTexture._get()},
		{rt_Position->pTexture._get(), position->pTexture._get()}
	};
	RCache.set_Element(s_temporal_distort_composite->E[0], 0, bindings);
	u_setrt(ow, oh, dst->pRT, nullptr, nullptr, nullptr);
	discard_rt(dst);
	set_viewport_size(HW.pContext, float(ow), float(oh));
	RCache.set_Stencil(FALSE);
	temporal_draw_quad(g_combine, float(ow), float(oh));
	u_setrt(ow, oh, nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(dst->pTexture._get());
	temporal_unbind(temporal.currentPostScene->pTexture._get());
	temporal.currentPostScene = dst;
}

void CRenderTarget::temporal_prepare_scope_blur(const ref_rt& scene)
{
	PIX_EVENT(temporal_scope_blur);
	const u32 bw = temporal.scopeBlur->dwWidth, bh = temporal.scopeBlur->dwHeight;
	const float w = float(get_post_width()), h = float(get_post_height());
	static const shared_str params("temporal_scope_blur_params");

	u_setrt(bw, bh, nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(scene->pTexture._get());
	temporal_unbind(temporal.scopeBlurH->pTexture._get());
	temporal_unbind(temporal.scopeBlur->pTexture._get());
	// The shader uses the current screen_res, with a half-resolution viewport.
	const CBackend::TextureBinding source[] = {{rt_Generic_0->pTexture._get(), scene->pTexture._get()}};
	RCache.set_Element(s_temporal_scope_blur->E[0], 0, source);
	RCache.set_c(params, 1.5f / float(bw), 0.f, 0.f, 0.f);
	u_setrt(bw, bh, temporal.scopeBlurH->pRT, nullptr, nullptr, nullptr);
	set_viewport_size(HW.pContext, float(bw), float(bh));
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);
	temporal_draw_quad(g_combine, w, h);

	u_setrt(bw, bh, nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(temporal.scopeBlurH->pTexture._get());
	RCache.set_Element(s_temporal_scope_blur->E[1]);
	RCache.set_c(params, 0.f, 1.5f / float(bh), 0.f, 0.f);
	u_setrt(bw, bh, temporal.scopeBlur->pRT, nullptr, nullptr, nullptr);
	temporal_draw_quad(g_combine, w, h);
	u_setrt(u32(w), u32(h), nullptr, nullptr, nullptr, nullptr);
	set_viewport_size(HW.pContext, w, h);
}

void CRenderTarget::temporal_fakescope()
{
	extern float scope_radius;
	if (!g_pGamePersistent || !g_pGamePersistent->m_pGShaderConstants ||
		g_pGamePersistent->m_pGShaderConstants->hud_params.x <= 0.f || scope_radius <= 0.f ||
		!s_fakescope || !s_fakescope->E[0])
		return;
	if (!temporal_ensure_scope_blur())
		return;

	const ref_rt scene = temporal.outputPost ? temporal_post_scene() : rt_Generic_0;
	const ref_rt destination = temporal.outputPost ? temporal_other_color(scene) : rt_Generic_temp;
	temporal_prepare_scope_blur(scene);
	const u32 w = scene->dwWidth, h = scene->dwHeight;
	temporal_unbind(destination->pTexture._get());
	u_setrt(destination, nullptr, nullptr, nullptr);
	set_viewport_size(HW.pContext, float(w), float(h));
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);
	const CBackend::TextureBinding bindings[] = {
		{rt_Generic_0->pTexture._get(), scene->pTexture._get()},
		{rt_blur_2->pTexture._get(), temporal.scopeBlur->pTexture._get()}
	};
	RCache.set_Element(s_fakescope->E[0], 0, bindings);
	temporal_draw_quad(g_combine, float(w), float(h));
	u_setrt(w, h, nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(scene->pTexture._get());
	temporal_unbind(destination->pTexture._get());
	if (temporal.outputPost)
		temporal.currentPostScene = destination;
	else
		xr_draw_dump::CopyResource(scene->pSurface, destination->pSurface);
	if (temporal.outputPost && g_pGamePersistent->m_pGShaderConstants->hud_params.x >= 1.0f)
		temporal_mark_scope_mask(0.5f, 0.5f, scope_radius, float(w) / float(h));
}

void CRenderTarget::temporal_mark_stencil_mask()
{
	if (!temporal_ensure_scope_exclusion())
		return;
	const u32 ow = Device.dwWidth, oh = Device.dwHeight;
	temporal_plan_check(r4_temporal::Phase::LateOptics, r4_temporal::Resource::ScopeExclusion, temporal.scopeExclusion);
	if (!temporal.lateExcludeActive)
	{
		constexpr float clear_mask[4]{};
		HW.pContext->ClearRenderTargetView(temporal.scopeExclusion->pRT, clear_mask);
	}
	u_setrt(ow, oh, temporal.scopeExclusion->pRT, nullptr, nullptr, temporal.submit ? temporal.lateDepth->pZRT : temporal.sceneDepth->pZRT);
	set_viewport_size(HW.pContext, float(ow), float(oh));
	RCache.set_Element(s_temporal_late_mask->E[0]);
	RCache.set_Stencil(TRUE, D3DCMP_EQUAL, 254, 0xff, 0x00, D3DSTENCILOP_KEEP, D3DSTENCILOP_KEEP, D3DSTENCILOP_KEEP);
	static const shared_str str_scope_mask("temporal_scope_mask");
	RCache.set_c(str_scope_mask, 0.5f, 0.5f, 0.f, 0.f);
	temporal_draw_quad(g_combine, float(ow), float(oh));
	u_setrt(ow, oh, nullptr, nullptr, nullptr, nullptr);
	RCache.set_Stencil(FALSE);
	RCache.set_ColorWriteEnable();
	temporal_unbind(temporal.scopeExclusion->pTexture._get());
	temporal.lateExcludeActive = true;
}

void CRenderTarget::temporal_mark_scope_mask(float cx, float cy, float radius, float aspect)
{
	if (!temporal_ensure_scope_exclusion())
		return;
	const u32 ow = Device.dwWidth, oh = Device.dwHeight;
	temporal_plan_check(r4_temporal::Phase::LateOptics, r4_temporal::Resource::ScopeExclusion, temporal.scopeExclusion);
	if (!temporal.lateExcludeActive)
	{
		constexpr float clear_mask[4]{};
		HW.pContext->ClearRenderTargetView(temporal.scopeExclusion->pRT, clear_mask);
	}
	u_setrt(ow, oh, temporal.scopeExclusion->pRT, nullptr, nullptr, nullptr);
	set_viewport_size(HW.pContext, float(ow), float(oh));
	RCache.set_Element(s_temporal_late_mask->E[1]);
	static const shared_str str_scope_mask("temporal_scope_mask");
	RCache.set_c(str_scope_mask, cx, cy, radius, aspect);
	RCache.set_Stencil(FALSE);
	temporal_draw_quad(g_combine, float(ow), float(oh));
	u_setrt(ow, oh, nullptr, nullptr, nullptr, nullptr);
	RCache.set_ColorWriteEnable();
	temporal_unbind(temporal.scopeExclusion->pTexture._get());
	temporal.lateExcludeActive = true;
}

void CRenderTarget::temporal_restore_excluded(const ref_rt& pre, const ref_rt& dst)
{
	if (!temporal.lateExcludeActive || !temporal.scopeExclusion || !s_temporal_p11_exclude || !s_temporal_p11_exclude->E[0])
		return;
	const u32 ow = Device.dwWidth, oh = Device.dwHeight;
	// Sample the pre-effect and post-effect images, then write the selected
	// pixels into a third target.
	const ref_rt& post = temporal.currentPostColor;
	R_ASSERT2(pre != dst && post != dst, "scope restore requires distinct attachments");
	u_setrt(ow, oh, nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(pre->pTexture._get());
	temporal_unbind(post->pTexture._get());
	temporal_unbind(dst->pTexture._get());
	temporal_unbind(temporal.scopeExclusion->pTexture._get());
	const CBackend::TextureBinding bindings[] = {
		{rt_Generic_0->pTexture._get(), pre->pTexture._get()},
		{rt_Color->pTexture._get(), post->pTexture._get()}
	};
	RCache.set_Element(s_temporal_p11_exclude->E[0], 0, bindings);
	static const shared_str str_exclude("temporal_exclude_params");
	RCache.set_c(str_exclude, 0.f, 0.f, 0.f, 0.f);
	u_setrt(ow, oh, dst->pRT, nullptr, nullptr, nullptr);
	discard_rt(dst);
	set_viewport_size(HW.pContext, float(ow), float(oh));
	RCache.set_Stencil(FALSE);
	temporal_draw_quad(g_combine, float(ow), float(oh));
	u_setrt(ow, oh, nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(dst->pTexture._get());
	temporal_unbind(pre->pTexture._get());
	temporal_unbind(post->pTexture._get());
}

void CRenderTarget::temporal_mask_bloom_excluded(const ref_rt& bloom_rt)
{
	if (!temporal.lateExcludeActive || !temporal.scopeExclusion || !bloom_rt || !bloom_rt->pSurface ||
		!s_temporal_p11_exclude || !s_temporal_p11_exclude->E[0])
		return;
	const u32 w = bloom_rt->dwWidth, h = bloom_rt->dwHeight;
	if (bloom_rt != rt_Bloom_1 && bloom_rt != rt_ssfx_bloom1 && !temporal_ensure_fallback_bloom())
		return;
	const ref_rt& scratch = bloom_rt == rt_Bloom_1 ? rt_Bloom_2 :
		bloom_rt == rt_ssfx_bloom1 ? rt_ssfx_bloom_tmp2 : temporal.fallbackBloomScratch;
	if (!scratch || !scratch->pRT || scratch->dwWidth != w || scratch->dwHeight != h)
		return;
	if (!RImplementation.o.ssfx_bloom && scratch == temporal.fallbackBloomScratch)
		temporal_plan_check(r4_temporal::Phase::PresentationEffects, r4_temporal::Resource::FallbackBloomScratch, scratch);
	u_setrt(w, h, nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(bloom_rt->pTexture._get());
	temporal_unbind(scratch->pTexture._get());
	temporal_unbind(temporal.scopeExclusion->pTexture._get());
	const CBackend::TextureBinding bindings[] = {
		{rt_Generic_0->pTexture._get(), bloom_rt->pTexture._get()},
		{rt_Color->pTexture._get(), bloom_rt->pTexture._get()}
	};
	RCache.set_Element(s_temporal_p11_exclude->E[0], 0, bindings);
	static const shared_str str_exclude("temporal_exclude_params");
	RCache.set_c(str_exclude, 1.f, 0.f, 0.f, 0.f);
	u_setrt(w, h, scratch->pRT, nullptr, nullptr, nullptr);
	set_viewport_size(HW.pContext, float(w), float(h));
	RCache.set_Stencil(FALSE);
	temporal_draw_quad(g_combine, float(Device.dwWidth), float(Device.dwHeight));
	u_setrt(w, h, nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(scratch->pTexture._get());
	xr_draw_dump::CopyResource(bloom_rt->pSurface, scratch->pSurface);
	u_setrt(Device.dwWidth, Device.dwHeight, nullptr, nullptr, nullptr, nullptr);
	set_viewport_size(HW.pContext, float(Device.dwWidth), float(Device.dwHeight));
}

namespace
{
constexpr int kTimingSlots = 4;
constexpr int kTimingPoints = 6; // P7_start, P8_start, P9_start, P10_start, P11_start, P11_end
struct TemporalPhaseTimingRing
{
	ID3D11Query* queries[kTimingSlots][kTimingPoints]{};
	bool slot_active[kTimingSlots]{};
	std::chrono::steady_clock::time_point cpu_points[kTimingPoints]{};
	int write_slot = 0;
	double gpu_sum_ms[5]{};
	double cpu_sum_ms[5]{};
	u32 gpu_samples = 0;
	u32 cpu_samples = 0;
	bool initialized = false;
	bool supported = false;
} g_phase_timings;

void flush_timing_ring(bool wait_all)
{
	if (!g_phase_timings.initialized) return;
	if (g_phase_timings.supported && HW.pContext)
	{
		for (int i = 0; i < kTimingSlots; ++i)
		{
			const int slot = (g_phase_timings.write_slot + i) % kTimingSlots;
			if (!g_phase_timings.slot_active[slot]) continue;
			UINT64 ts[kTimingPoints]{};
			bool ready = true;
			const UINT flags = wait_all ? 0 : D3D11_ASYNC_GETDATA_DONOTFLUSH;
			for (int p = 0; p < kTimingPoints; ++p)
			{
				if (HW.pContext->GetData(g_phase_timings.queries[slot][p], &ts[p], sizeof(UINT64), flags) != S_OK)
				{
					ready = false;
					break;
				}
			}
			if (!ready) continue;
			g_phase_timings.slot_active[slot] = false;
			bool monotonic = true;
			for (int p = 0; p < 5; ++p)
				if (ts[p + 1] < ts[p]) { monotonic = false; break; }
			if (monotonic)
			{
				for (int p = 0; p < 5; ++p)
					g_phase_timings.gpu_sum_ms[p] += double(ts[p + 1] - ts[p]) / 1e6;
				++g_phase_timings.gpu_samples;
			}
		}
	}
}
} // namespace

void CRenderTarget::temporal_timing_mark(int stage)
{
	if (stage < 0 || stage >= kTimingPoints) return;
	// DXMT timestamp queries can split command buffers. Keep them out of throughput runs.
	const bool enabled = darwin_env::debug();
	if (!enabled || Device.m_SecondViewport.IsSVPFrame() || !HW.pDevice || !HW.pContext) return;
	if (!g_phase_timings.initialized)
	{
		g_phase_timings.initialized = true;
		g_phase_timings.supported = true;
		D3D11_QUERY_DESC qd{}; qd.Query = D3D11_QUERY_TIMESTAMP;
		for (int s = 0; s < kTimingSlots && g_phase_timings.supported; ++s)
			for (int p = 0; p < kTimingPoints; ++p)
				if (FAILED(HW.pDevice->CreateQuery(&qd, &g_phase_timings.queries[s][p])))
				{
					g_phase_timings.supported = false;
					break;
				}
	}
	if (stage == 0)
		flush_timing_ring(false);
	g_phase_timings.cpu_points[stage] = std::chrono::steady_clock::now();
	const int slot = g_phase_timings.write_slot;
	if (g_phase_timings.supported && !g_phase_timings.slot_active[slot])
		HW.pContext->End(g_phase_timings.queries[slot][stage]);
	if (stage == kTimingPoints - 1)
	{
		for (int p = 0; p < 5; ++p)
			g_phase_timings.cpu_sum_ms[p] += std::chrono::duration<double, std::milli>(
				g_phase_timings.cpu_points[p + 1] - g_phase_timings.cpu_points[p]).count();
		++g_phase_timings.cpu_samples;
		if (g_phase_timings.supported && !g_phase_timings.slot_active[slot])
		{
			g_phase_timings.slot_active[slot] = true;
			g_phase_timings.write_slot = (slot + 1) % kTimingSlots;
		}
		if (g_phase_timings.cpu_samples % 300 == 0)
		{
			const double gdiv = g_phase_timings.gpu_samples ? double(g_phase_timings.gpu_samples) : 1.0;
			const double cdiv = double(g_phase_timings.cpu_samples);
			Msg("* [temporal-timings] frames=%u gpu_samples=%u gpu_avg_ms(P7=%.3f P8=%.3f P9=%.3f P10=%.3f P11=%.3f) cpu_avg_ms(P7=%.3f P8=%.3f P9=%.3f P10=%.3f P11=%.3f)",
				g_phase_timings.cpu_samples, g_phase_timings.gpu_samples,
				g_phase_timings.gpu_sum_ms[0] / gdiv, g_phase_timings.gpu_sum_ms[1] / gdiv,
				g_phase_timings.gpu_sum_ms[2] / gdiv, g_phase_timings.gpu_sum_ms[3] / gdiv,
				g_phase_timings.gpu_sum_ms[4] / gdiv,
				g_phase_timings.cpu_sum_ms[0] / cdiv, g_phase_timings.cpu_sum_ms[1] / cdiv,
				g_phase_timings.cpu_sum_ms[2] / cdiv, g_phase_timings.cpu_sum_ms[3] / cdiv,
				g_phase_timings.cpu_sum_ms[4] / cdiv);
		}
	}
}

void CRenderTarget::temporal_timing_shutdown()
{
	if (!g_phase_timings.initialized) return;
	flush_timing_ring(true);
	if (g_phase_timings.cpu_samples > 0)
	{
		const double gdiv = g_phase_timings.gpu_samples ? double(g_phase_timings.gpu_samples) : 1.0;
		const double cdiv = double(g_phase_timings.cpu_samples);
		Msg("* [temporal-timings-final] frames=%u gpu_samples=%u gpu_avg_ms(P7=%.3f P8=%.3f P9=%.3f P10=%.3f P11=%.3f) cpu_avg_ms(P7=%.3f P8=%.3f P9=%.3f P10=%.3f P11=%.3f)",
			g_phase_timings.cpu_samples, g_phase_timings.gpu_samples,
			g_phase_timings.gpu_sum_ms[0] / gdiv, g_phase_timings.gpu_sum_ms[1] / gdiv,
			g_phase_timings.gpu_sum_ms[2] / gdiv, g_phase_timings.gpu_sum_ms[3] / gdiv,
			g_phase_timings.gpu_sum_ms[4] / gdiv,
			g_phase_timings.cpu_sum_ms[0] / cdiv, g_phase_timings.cpu_sum_ms[1] / cdiv,
			g_phase_timings.cpu_sum_ms[2] / cdiv, g_phase_timings.cpu_sum_ms[3] / cdiv,
			g_phase_timings.cpu_sum_ms[4] / cdiv);
	}
	for (int s = 0; s < kTimingSlots; ++s)
		for (int p = 0; p < kTimingPoints; ++p)
			_RELEASE(g_phase_timings.queries[s][p]);
	g_phase_timings = {};
}

bool CRenderTarget::phase_ssfx_fog_extract()
{
	if (!temporal_ensure_fog_targets())
		return false;
	static const shared_str str_blur_setup("blur_setup");
	static const shared_str str_ssfx_scattering_setup("ssfx_scattering_setup");
	const u32 C = color_rgba(255, 255, 255, 255);
	const float w = float(get_scene_width()), h = float(get_scene_height());
	u32 Offset = 0;

	temporal_plan_check(r4_temporal::Phase::WorldHoldouts, r4_temporal::Resource::FogQuarter, temporal.fogQuarter);
	temporal_plan_check(r4_temporal::Phase::WorldHoldouts, r4_temporal::Resource::FogHalf, temporal.fogHalf);
	temporal_plan_check(r4_temporal::Phase::WorldHoldouts, r4_temporal::Resource::FogHoldout, temporal.fogHoldout);

	const ref_rt* rt_blur[2] = {&temporal.fogQuarter, &temporal.fogHalf};
	for (int blurp = 0; blurp < 2; blurp++)
	{
		const float bw = float((*rt_blur[blurp])->dwWidth), bh = float((*rt_blur[blurp])->dwHeight);
		u_setrt(u32(bw), u32(bh), nullptr, nullptr, nullptr, nullptr);
		if (blurp == 1) temporal_unbind(temporal.fogQuarter->pTexture._get());
		u_setrt(*rt_blur[blurp], nullptr, nullptr, nullptr);
		set_viewport_size(HW.pContext, bw, bh);
		RCache.set_CullMode(CULL_NONE);
		RCache.set_Stencil(FALSE);
		FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
		pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
		pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
		pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
		pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
		RCache.Vertex.Unlock(4, g_combine->vb_stride);
		if (blurp == 1)
		{
			const CBackend::TextureBinding bindings[] = {
				{rt_blur_4->pTexture._get(), temporal.fogQuarter->pTexture._get()}
			};
			RCache.set_Element(s_ssfx_fog_scattering->E[3], 0, bindings);
		}
		else
			RCache.set_Element(s_ssfx_fog_scattering->E[2]);
		RCache.set_c(str_blur_setup, bw, bh, 0.f, 0.f);
		RCache.set_Geometry(g_combine);
		RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	}

	u_setrt(u32(w), u32(h), nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(temporal.fogHalf->pTexture._get());
	temporal_unbind(temporal.fogHoldout->pTexture._get());
	set_viewport_size(HW.pContext, w, h);
	u_setrt(temporal.fogHoldout, nullptr, nullptr, nullptr);
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);
	FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
	pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
	pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
	pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);
	RCache.set_Element(s_temporal_fog_holdout->E[0]);
	RCache.set_c(str_ssfx_scattering_setup, ps_ssfx_fog_scattering, 0.f, 0.f, 0.f);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	u_setrt(u32(w), u32(h), nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(temporal.fogHoldout->pTexture._get());
	return true;
}

bool CRenderTarget::temporal_late_ready() const
{
	return ps_drwn_upscale_mode != 0 && temporal.submit && !g_temporal_force_output && !Device.dwPrecacheFrame &&
		rt_Generic_temp && rt_Generic_2 && rt_Position && rt_Heat && rt_Accumulator &&
		temporal.sceneOutput && temporal.sceneOutput->pRT &&
		temporal.color && temporal.color->pRT &&
		temporal.postScratch && temporal.postScratch->pRT &&
		temporal.lateDepth && temporal.lateDepth->pZRT && temporal.position && temporal.position->pRT &&
		temporal.postPosition && temporal.postPosition->pRT && temporal.heat && temporal.heat->pRT &&
		temporal.distort && temporal.distort->pRT &&
		s_temporal_hud && s_temporal_hud->E[0] && s_temporal_output_aux && s_temporal_output_aux->E[0] &&
		temporal.outputDepth && temporal.outputDepth->pRT && temporal.outputMotion && temporal.outputMotion->pRT &&
		temporal.outputFlags && temporal.outputFlags->pRT;
}

// P5 OutputAuxiliaries: output-resolution position, heat, late depth, nearest
// depth, canonical motion and flags from the scene auxiliaries. Built once per
// reconstructed frame: before post effects when they run after MetalFX,
// otherwise on demand for late HUD composition. The backend binds four targets
// per draw, so one footprint rule is evaluated by two shaders over the same inputs.
void CRenderTarget::temporal_build_aux(bool build_output_aux, bool build_late_depth, bool build_output_motion_flags)
{
    using namespace r4_temporal;
    temporal_plan_check(Phase::OutputAuxiliaries, Resource::LateDepth, temporal.lateDepth);
    temporal_plan_check(Phase::OutputAuxiliaries, Resource::OutputPosition, temporal.position);
    temporal_plan_check(Phase::OutputAuxiliaries, Resource::OutputPostPosition, temporal.postPosition);
    temporal_plan_check(Phase::OutputAuxiliaries, Resource::OutputHeat, temporal.heat);
    temporal_plan_check(Phase::OutputAuxiliaries, Resource::OutputDepth, temporal.outputDepth);
    temporal_plan_check(Phase::OutputAuxiliaries, Resource::OutputMotion, temporal.outputMotion);
    temporal_plan_check(Phase::OutputAuxiliaries, Resource::OutputFlags, temporal.outputFlags);
	PIX_EVENT(temporal_hud_aux);
	const u32 w = Device.dwWidth, h = Device.dwHeight;
	static const shared_str str_temporal_jitter("temporal_jitter");
	const float jx = temporal.jitterX / float(dwSceneWidth), jy = temporal.jitterY / float(dwSceneHeight);

	if (temporal.auxFrame != Device.dwFrame || (build_late_depth && !temporal.lateDepthBuilt))
	{
		const bool combine_output_depth =
			build_output_aux && !build_output_motion_flags && s_temporal_hud->E[1] && temporal.auxFrame != Device.dwFrame;
		if (build_late_depth)
			HW.pContext->ClearDepthStencilView(temporal.lateDepth->pZRT, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
		else
			discard_zb(temporal.lateDepth->pZRT);
		RCache.set_Element(s_temporal_hud->E[combine_output_depth ? 1 : 0]);
		RCache.set_c(str_temporal_jitter, jx, jy, 0.f, 0.f);
		// temporal_hud_aux writes SV_Depth unconditionally, so keep a matching
		// DSV format bound even when lateDepth is skipped to avoid Metal PSO fallback.
		u_setrt(w, h, temporal.position->pRT, temporal.heat->pRT, temporal.postPosition->pRT,
			combine_output_depth ? temporal.outputDepth->pRT : nullptr, temporal.lateDepth->pZRT);
		discard_rt(temporal.position);
		discard_rt(temporal.heat);
		discard_rt(temporal.postPosition);
		if (combine_output_depth)
			discard_rt(temporal.outputDepth);
		if (!build_late_depth)
			discard_zb(temporal.lateDepth->pZRT);
		set_viewport_size(HW.pContext, float(w), float(h));
		temporal_draw_quad(g_combine, float(w), float(h));
		u_setrt(w, h, nullptr, nullptr, nullptr, nullptr, nullptr);
		if (!build_late_depth)
			discard_zb(temporal.lateDepth->pZRT);
		temporal_unbind(temporal.position->pTexture._get());
		temporal_unbind(temporal.heat->pTexture._get());
		temporal_unbind(temporal.postPosition->pTexture._get());
		temporal.auxFrame = Device.dwFrame;
		temporal.lateDepthBuilt = build_late_depth;
		if (combine_output_depth)
		{
			temporal_unbind(temporal.outputDepth->pTexture._get());
			temporal.outputAuxFrame = Device.dwFrame;
			temporal.outputMotionFlagsBuilt = false;
		}
	}

	if (build_output_aux && (temporal.outputAuxFrame != Device.dwFrame || (build_output_motion_flags && !temporal.outputMotionFlagsBuilt)))
	{
		const bool full_aux = build_output_motion_flags || !s_temporal_output_aux->E[1];
		RCache.set_Element(s_temporal_output_aux->E[full_aux ? 0 : 1]);
		RCache.set_c(str_temporal_jitter, jx, jy, 0.f, 0.f);
		if (full_aux)
		{
			u_setrt(w, h, temporal.outputDepth->pRT, temporal.outputMotion->pRT, temporal.outputFlags->pRT, nullptr);
			discard_rt(temporal.outputDepth);
			discard_rt(temporal.outputMotion);
			discard_rt(temporal.outputFlags);
		}
		else
		{
			u_setrt(w, h, temporal.outputDepth->pRT, nullptr, nullptr, nullptr);
			discard_rt(temporal.outputDepth);
		}
		set_viewport_size(HW.pContext, float(w), float(h));
		temporal_draw_quad(g_combine, float(w), float(h));
		u_setrt(w, h, nullptr, nullptr, nullptr, nullptr);
		temporal_unbind(temporal.outputDepth->pTexture._get());
		if (full_aux)
		{
			temporal_unbind(temporal.outputMotion->pTexture._get());
			temporal_unbind(temporal.outputFlags->pTexture._get());
		}
		temporal.outputAuxFrame = Device.dwFrame;
		temporal.outputMotionFlagsBuilt = full_aux;
	}
}

void CRenderTarget::temporal_compose_late(bool reconstructed, ref_rt& image)
{
	auto& queue = RImplementation.GMBase.RGraph.temporalHUD;
	if (queue.empty(Device.dwFrame)) return;
	PIX_EVENT(temporal_late_composition);

	const u32 w = reconstructed ? Device.dwWidth : dwSceneWidth;
	const u32 h = reconstructed ? Device.dwHeight : dwSceneHeight;
	ref_rt snapshot = temporal.outputPost ? temporal_other_color(image) : rt_Generic_temp;
	if (temporal.outputPost)
		temporal_plan_check(r4_temporal::Phase::LateOptics, r4_temporal::Resource::LateSnapshot, snapshot, rt_Generic_0->fmt);
	ID3DDepthStencilView* depth = get_scene_zb();
	if (reconstructed)
	{
		if (temporal.auxFrame != Device.dwFrame || !temporal.lateDepthBuilt)
			temporal_build_aux(false, true);
		depth = temporal.lateDepth->pZRT;
	}

	u_setrt(w, h, nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(snapshot->pTexture._get());
	temporal_unbind(image->pTexture._get());
	#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	xr_draw_dump::CopyResource(snapshot->pSurface, image->pSurface);
	#else
	HW.pContext->CopyResource(snapshot->pSurface, image->pSurface);
	#endif

    // Resolve the compatibility shader keys against explicit late inputs for
    // each queued draw. No backend alias state survives the draw.
    const CBackend::TextureBinding bindings[] = {
        {rt_Generic_temp->pTexture._get(), snapshot->pTexture._get()},
        {rt_Generic_2->pTexture._get(), reconstructed ? temporal.position->pTexture._get() : rt_Position->pTexture._get()},
        {rt_Heat->pTexture._get(), reconstructed ? temporal.heat->pTexture._get() : rt_Heat->pTexture._get()},
        {rt_Generic_0->pTexture._get(), snapshot->pTexture._get()},
        {rt_Accumulator->pTexture._get(), snapshot->pTexture._get()},
        {rt_Position->pTexture._get(), reconstructed ? temporal.postPosition->pTexture._get() : rt_Position->pTexture._get()},
        {rt_Color->pTexture._get(), reconstructed ? snapshot->pTexture._get() : rt_Color->pTexture._get()},
        {rt_Generic_1->pTexture._get(), temporal.outputDistort ? (reconstructed ? temporal.distort : temporal.distortionScene)->pTexture._get() : rt_Generic_1->pTexture._get()}
    };

	struct OutputSpace
	{
		bool& flag;
		bool saved;
		OutputSpace(bool& f, bool value) : flag(f), saved(f) { flag = value; }
		~OutputSpace() { flag = saved; }
	} output_space(temporal.lateOutput, reconstructed);
	const bool scope_zoom_active = g_pGamePersistent && g_pGamePersistent->m_pGShaderConstants &&
		temporal_scope_zoom_active(g_pGamePersistent->m_pGShaderConstants->hud_params.x);
	bool drew_scope_lens = false;
	u_setrt(w, h, image->pRT, nullptr, nullptr, depth);
	set_viewport_size(HW.pContext, float(w), float(h));
	// The lens snapshot predates the late reflex dot. Refresh it between stage 0
	// and stage 1 only during active ADS zoom so the lens magnifies/distorts the
	// dot without paying a second full-screen copy at hipfire.
	auto refresh_snapshot = [&](bool has_prior_items)
	{
		if (!has_prior_items || !scope_zoom_active) return;
		D3D11_VIEWPORT vp{};
		UINT vp_count = 1;
		HW.pContext->RSGetViewports(&vp_count, &vp);
		u_setrt(w, h, nullptr, nullptr, nullptr, nullptr);
		temporal_unbind(rt_Generic_temp->pTexture._get());
		temporal_unbind(rt_Generic_0->pTexture._get());
		temporal_unbind(rt_Accumulator->pTexture._get());
		temporal_unbind(snapshot->pTexture._get());
		temporal_unbind(image->pTexture._get());
		#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
		xr_draw_dump::CopyResource(snapshot->pSurface, image->pSurface);
		#else
		HW.pContext->CopyResource(snapshot->pSurface, image->pSurface);
		#endif
		u_setrt(w, h, image->pRT, nullptr, nullptr, depth);
		if (vp_count > 0)
			HW.pContext->RSSetViewports(1, &vp);
		else
			set_viewport_size(HW.pContext, float(w), float(h));
	};
	RImplementation.GMBase.r_dsgraph_render_temporal_hud(refresh_snapshot,
        [&](ShaderElement* element) {
            if (scope_zoom_active && element->flags.bScopeStencilWriter)
                drew_scope_lens = true;
            RCache.set_Element(element, 0, bindings);
        });
	RCache.set_Stencil(FALSE);
	u_setrt(w, h, nullptr, nullptr, nullptr, nullptr);
	temporal_unbind(image->pTexture._get());
	temporal_unbind(snapshot->pTexture._get());
	if (temporal.outputPost && drew_scope_lens)
		temporal_mark_stencil_mask();
}

namespace
{
u64 fg_generation = 1, fg_frame = 0;
unsigned fg_warmup = 0;
using FGClock = std::chrono::steady_clock;
double fg_now() { return std::chrono::duration<double>(FGClock::now().time_since_epoch()).count(); }
const char* fg_reason(unsigned reason)
{
    static const char* reasons[] = {"active", "presentation queue busy", "history reset", "GPU failure",
        "drawable unavailable", "midpoint deadline missed", "inactive or minimized", "warming history"};
    return reason < 8 ? reasons[reason] : "presentation unavailable";
}
IMTLDXGIFrameGeneration* fg_presenter()
{
    IMTLDXGIFrameGeneration* ext = nullptr;
    if (HW.m_pSwapChain) HW.m_pSwapChain->QueryInterface(IID_IMTLDXGIFrameGeneration, (void**)&ext);
    return ext;
}
bool fg_copy_target(ID3D11Texture2D*& target, ID3D11Texture2D* source, bool writable, bool copy = true)
{
    D3D11_TEXTURE2D_DESC d = {};
    source->GetDesc(&d);
    if (target)
    {
        D3D11_TEXTURE2D_DESC existing = {};
        target->GetDesc(&existing);
        if (existing.Width != d.Width || existing.Height != d.Height || existing.Format != d.Format)
            _RELEASE(target);
    }
    if (!target)
    {
        d.Usage = D3D11_USAGE_DEFAULT;
        d.CPUAccessFlags = 0; d.MiscFlags = 0;
        if (writable) d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET | D3D11_BIND_UNORDERED_ACCESS;
        if (FAILED(HW.pDevice->CreateTexture2D(&d, nullptr, &target))) return false;
    }
#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
    if (copy) xr_draw_dump::CopyResource(target, source);
#else
    if (copy) HW.pContext->CopyResource(target, source);
#endif
    return true;
}
void fg_update_counters(const MTL_FRAME_GENERATION_PRESENT_STATUS& s)
{
    g_xr_frame_generation.pending = s.Pending;
    g_xr_frame_generation.real_count = s.RealCount;
    g_xr_frame_generation.generated_count = s.GeneratedCount;
    g_xr_frame_generation.real_time = s.LastRealTime;
    g_xr_frame_generation.generated_time = s.LastGeneratedTime;
}
void fg_refresh_counters(IMTLDXGIFrameGeneration* presenter)
{
    if (!presenter) return;
    MTL_FRAME_GENERATION_PRESENT_STATUS s = {};
    s.Size = sizeof(s); s.Version = 1;
    presenter->GetFrameGenerationStatus(&s);
    fg_update_counters(s);
}
}
XrFrameGenerationState g_xr_frame_generation;
bool xr_frame_generation_supported()
{
    if (!HW.pContext) return false;
    IMTLD3D11ContextExt4* ext = nullptr;
    if (FAILED(HW.pContext->QueryInterface(IID_IMTLD3D11ContextExt4, (void**)&ext))) return false;
    BOOL supported = FALSE;
    const HRESULT hr = ext->CheckFeatureSupport(MTL_FEATURE_DARWIN_METALFX_FRAME_INTERPOLATION, &supported, sizeof(supported));
    ext->Release();
    return SUCCEEDED(hr) && supported;
}

void CRenderTarget::frame_generation_reset(const char* reason)
{
    {
        // Diagnostic: how often and why history is rewarmed (each reset costs two real-only frames).
        static std::unordered_map<std::string, u32> reset_counts;
        const u32 n = ++reset_counts[reason ? reason : "(none)"];
        if (n == 1 || n % 50 == 0)
            Msg("* [FG] reset '%s' x%u", reason ? reason : "(none)", n);
    }
    ++fg_generation;
    fg_warmup = 0;
    frame_gen_history = -1;
    frame_gen_capture_slot = -1;
    frame_gen_capture_busy = false;
    frame_gen_capture_frame = 0;
    frame_gen_history_gap = false;
    frame_gen_time = 0;
    frame_gen_level = nullptr;
    g_xr_frame_generation.effective = false;
    if (reason != g_xr_frame_generation.reason) xr_strcpy(g_xr_frame_generation.reason, reason);
    if (auto* ext = fg_presenter())
    {
        ext->ResetFrameGeneration(fg_generation);
        fg_refresh_counters(ext);
        ext->Release();
    }
    // Busy slots retain their contents until their old generation retires.
}
void xr_frame_generation_reset(const char* reason)
{
    if (RImplementation.Target) RImplementation.Target->frame_generation_reset(reason);
}
void xr_frame_generation_present()
{
    if (RImplementation.Target) RImplementation.Target->frame_generation_present();
}

void CRenderTarget::frame_generation_capture()
{
    if (Device.m_SecondViewport.IsSVPFrame()) return;
    frame_gen_capture_busy = false;
    if (!g_xr_frame_generation.requested) return;
    // FG detects its own discontinuities even in native rendering. This never
    // mutates the upscaler's accepted transforms, jitter or reset reasons.
    if (frame_gen_time && (frame_gen_level != g_pGameLevel ||
        Device.vCameraPosition.distance_to(frame_gen_position) > 5.f ||
        Device.vCameraDirection.dotproduct(frame_gen_direction) < .25f ||
        fabsf(Device.fFOV - frame_gen_fov) > 5.f))
        frame_generation_reset("camera discontinuity");
    const bool menu_active = g_pGamePersistent && g_pGamePersistent->m_pMainMenu &&
        g_pGamePersistent->m_pMainMenu->IsActive();
    const char* reason = nullptr;
    if (RImplementation.o.dx10_msaa) reason = "MSAA is enabled";
    else if (!g_pGameLevel || Device.dwPrecacheFrame) reason = "loading or precaching";
    else if (Device.Paused() || menu_active) reason = "paused or menu active";
    else if (ps_drwn_upscale_mode != 0 && temporal.submit && temporal.reconstructedFrame != Device.dwFrame)
        reason = "temporal upscaling skipped this frame";
    if (reason)
    {
        if (frame_gen_history >= 0 || frame_gen_capture_slot >= 0 || frame_gen_time != 0 ||
            xr_strcmp(g_xr_frame_generation.reason, reason) != 0)
            frame_generation_reset(reason);
        else if (auto* ext = fg_presenter())
        {
            fg_refresh_counters(ext);
            ext->Release();
        }
        return;
    }

    IMTLD3D11ContextExt4* interpolation = nullptr;
    if (FAILED(HW.pContext->QueryInterface(IID_IMTLD3D11ContextExt4, (void**)&interpolation)))
    { frame_generation_reset("frame interpolation interface unavailable"); return; }
    BOOL supported = FALSE;
    HRESULT hr = interpolation->CheckFeatureSupport(MTL_FEATURE_DARWIN_METALFX_FRAME_INTERPOLATION, &supported, sizeof(supported));
    MTL_FRAME_INTERPOLATION_D3D11_STATUS gpu = {}; gpu.Size = sizeof(gpu); gpu.Version = 1;
    interpolation->GetFrameInterpolationStatus(&gpu);
    interpolation->Release();
    if (FAILED(hr) || !supported) { frame_generation_reset("MetalFX frame interpolation unsupported"); return; }
    if (gpu.FailedGeneration == fg_generation) frame_generation_reset("interpolation failed; recovering");
    // Admission must precede attaching any generated output. A full GPU queue
    // can only shrink on this immediate-context thread until we submit below.
    if (gpu.Pending >= 3)
    {
        frame_gen_history_gap = true;
        frame_gen_capture_busy = true;
        frame_gen_capture_frame = Device.dwFrame;
        g_xr_frame_generation.effective = false;
        xr_strcpy(g_xr_frame_generation.reason, "interpolator busy");
        if (auto* ext = fg_presenter()) { fg_refresh_counters(ext); ext->Release(); }
        return;
    }

    constexpr double kMaxFrameGenDelta = 0.25;
    const double now = fg_now();
    if (frame_gen_time && (now - frame_gen_time) > kMaxFrameGenDelta)
        frame_generation_reset("frame stall; warming history");
    frame_gen_delta = frame_gen_time ? now - frame_gen_time : _max(double(Device.fTimeDelta), .001);
    frame_gen_delta = _min(_max(frame_gen_delta, .001), kMaxFrameGenDelta);

    auto* presenter = fg_presenter();
    if (!presenter) { frame_generation_reset("frame presentation interface unavailable"); return; }
    // Also initialize a newly created swapchain when the saved request was
    // loaded before render targets existed. Same-generation reset is idempotent.
    if (frame_gen_history < 0) presenter->ResetFrameGeneration(fg_generation);
    int selected = -1;
    MTL_FRAME_GENERATION_PRESENT_STATUS latest = {};
    for (int i = 0; i < 4; ++i)
    {
        auto& slot = frame_gen_slots[i];
        MTL_FRAME_GENERATION_PRESENT_STATUS s = {};
        s.Size = sizeof(s); s.Version = 1; s.Generation = slot.generation; s.FrameId = slot.retire_frame;
        const HRESULT retired = presenter->GetFrameGenerationStatus(&s);
        if (retired == S_OK) slot.pending = false;
        latest = s;
        if (i != frame_gen_history && !slot.pending && selected < 0) selected = i;
    }
    presenter->Release();
    fg_update_counters(latest);
    g_xr_frame_generation.effective = latest.Reason == 0 && latest.GeneratedCount != 0;
    if (g_xr_frame_generation.effective)
        xr_strcpy(g_xr_frame_generation.reason, "active");
    else if (latest.Reason != 0)
        xr_strcpy(g_xr_frame_generation.reason, fg_reason(latest.Reason));
    else
        xr_strcpy(g_xr_frame_generation.reason, "warming history");
    if (selected < 0)
    {
        frame_gen_history_gap = true;
        frame_gen_capture_busy = true;
        frame_gen_capture_frame = Device.dwFrame;
        g_xr_frame_generation.effective = false;
        xr_strcpy(g_xr_frame_generation.reason, "snapshot slots busy");
        return;
    }
    // Motion uses the previous main render, not the last accepted FG capture.
    // Keep queued pairs while busy, then rewarm once a new capture can proceed.
    if (frame_gen_history_gap && frame_gen_history >= 0)
    {
        frame_generation_reset("capture gap; warming history");
        frame_gen_delta = _min(_max(double(Device.fTimeDelta), .001), kMaxFrameGenDelta);
    }
    if (!temporal_prepare(true)) { frame_generation_reset(g_xr_frame_generation.reason); return; }

    ID3D11Texture2D* backbuffer = nullptr;
    if (FAILED(HW.m_pSwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&backbuffer)))
    { frame_generation_reset("backbuffer unavailable"); return; }
    D3D11_TEXTURE2D_DESC format = {}; backbuffer->GetDesc(&format);
    if (format.Format != DXGI_FORMAT_R8G8B8A8_UNORM && format.Format != DXGI_FORMAT_B8G8R8A8_UNORM &&
        format.Format != DXGI_FORMAT_R16G16B16A16_FLOAT)
    { backbuffer->Release(); frame_generation_reset("backbuffer format unsupported by MetalFX"); return; }
    auto& slot = frame_gen_slots[selected];
    u_setrt(Device.dwWidth, Device.dwHeight, nullptr, nullptr, nullptr, nullptr);
    const bool ok = fg_copy_target(slot.color, backbuffer, true) &&
        fg_copy_target(slot.depth, temporal.depth->pSurface, false) &&
        fg_copy_target(slot.motion, temporal.motion->pSurface, true) &&
        fg_copy_target(slot.ui, backbuffer, true, false) && fg_copy_target(slot.output, backbuffer, true, false);
    backbuffer->Release();
    // Subsequent ordinary UI keeps its existing backbuffer/depth target.
    u_setrt(Device.dwWidth, Device.dwHeight, HW.pBaseRT, nullptr, nullptr, HW.pBaseZB);
    if (!ok) { frame_generation_reset("snapshot allocation failed"); return; }
    frame_gen_capture_time = now;
    frame_gen_capture_slot = selected;
    frame_gen_capture_frame = Device.dwFrame;
}

void CRenderTarget::frame_generation_present()
{
    if (Device.m_SecondViewport.IsSVPFrame()) return;
    if (!g_xr_frame_generation.requested)
    {
        if (frame_gen_history >= 0) frame_generation_reset("disabled");
        return;
    }
    if (frame_gen_capture_slot < 0 || frame_gen_capture_frame != Device.dwFrame)
    {
        if ((!frame_gen_capture_busy || frame_gen_capture_frame != Device.dwFrame) && frame_gen_history >= 0)
            frame_generation_reset("no eligible main-world frame");
        return;
    }
    const int index = frame_gen_capture_slot;
    frame_gen_capture_slot = -1; frame_gen_capture_frame = 0;
    auto& slot = frame_gen_slots[index];
    IMTLD3D11ContextExt4* interpolation = nullptr;
    auto* presenter = fg_presenter();
    if (!presenter || FAILED(HW.pContext->QueryInterface(IID_IMTLD3D11ContextExt4, (void**)&interpolation)))
    { if (presenter) presenter->Release(); frame_generation_reset("frame generation interface unavailable"); return; }
    ID3D11Texture2D* backbuffer = nullptr;
    HW.m_pSwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&backbuffer);
    if (!backbuffer) { presenter->Release(); interpolation->Release(); frame_generation_reset("backbuffer unavailable"); return; }
    HW.pContext->OMSetRenderTargets(0, nullptr, nullptr);
    #if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
    xr_draw_dump::CopyResource(slot.ui, backbuffer);
    #else
    HW.pContext->CopyResource(slot.ui, backbuffer);
    #endif
    backbuffer->Release();
    MTL_FRAME_GENERATION_PRESENT_DESC pair = {};
    pair.Size = sizeof(pair); pair.Version = 1; pair.Generation = fg_generation; pair.FrameId = fg_frame + 1;
    pair.DeltaTime = float(frame_gen_delta); pair.Real = slot.ui; pair.Generated = fg_warmup >= 2 ? slot.output : nullptr;
    const HRESULT admitted = presenter->QueueFrameGeneration(&pair);
    presenter->Release();
    if (FAILED(admitted))
    {
        interpolation->Release();
        if (admitted == DXGI_ERROR_WAS_STILL_DRAWING)
        {
            frame_gen_history_gap = true;
            g_xr_frame_generation.effective = false;
            xr_strcpy(g_xr_frame_generation.reason, "presentation queue busy");
            return;
        }
        frame_generation_reset("presentation queue unavailable");
        return;
    }

    MTL_FRAME_INTERPOLATION_D3D11_DESC d = {};
    d.Size = sizeof(d); d.Version = 1; d.Generation = fg_generation; d.FrameId = pair.FrameId;
    d.PreviousFrameId = frame_gen_history >= 0 ? frame_gen_slots[frame_gen_history].frame : 0;
    d.Reset = frame_gen_history < 0; d.DepthReversed = FALSE; d.UIComposited = TRUE;
    d.MotionScaleX = float(dwSceneWidth); d.MotionScaleY = float(dwSceneHeight);
    d.JitterX = temporal.jitterX; d.JitterY = temporal.jitterY;
    d.DeltaTime = float(frame_gen_delta);
    d.NearPlane = -Device.mProject_saved._43 / Device.mProject_saved._33;
    // Projection encodes the actual raster far plane and vertical FOV.
    d.FarPlane = -Device.mProject_saved._43 / (Device.mProject_saved._33 - 1.f);
    d.FieldOfView = rad2deg(2.f * atanf(1.f / Device.mProject_saved._22));
    d.AspectRatio = Device.mProject_saved._22 / Device.mProject_saved._11;
    d.Color = slot.color; d.PreviousColor = frame_gen_history >= 0 ? frame_gen_slots[frame_gen_history].color : slot.color;
    d.Depth = slot.depth; d.Motion = slot.motion; d.UI = slot.ui; d.Output = slot.output;
    const HRESULT submitted = interpolation->InterpolateFrame(&d);
    interpolation->Release();
    if (FAILED(submitted))
    {
        // A pair is already attached. Cancel it before ordinary Present can
        // consume stale output from a submission that never happened.
        frame_generation_reset(submitted == DXGI_ERROR_WAS_STILL_DRAWING ?
            "interpolation admission changed; recovering" : "interpolation rejected; recovering");
        return;
    }
    ++fg_frame; ++fg_warmup;
    slot.generation = fg_generation; slot.frame = fg_frame; slot.retire_frame = fg_frame; slot.pending = true;
    if (frame_gen_history >= 0) {
        frame_gen_slots[frame_gen_history].retire_frame = fg_frame;
        frame_gen_slots[frame_gen_history].pending = true;
    }
    frame_gen_history = index;
    frame_gen_time = frame_gen_capture_time; frame_gen_level = g_pGameLevel;
    frame_gen_position = Device.vCameraPosition; frame_gen_direction = Device.vCameraDirection; frame_gen_fov = Device.fFOV;
    if (submitted == S_FALSE) xr_strcpy(g_xr_frame_generation.reason, "warming history");
}

void xr_temporal_reset()
{
    if (RImplementation.Target)
        RImplementation.Target->temporal.history.reset(xr_temporal::Skipped);
}

void xr_temporal_trace_resets(bool enabled)
{
    trace_temporal_resets = enabled;
    Msg("* [temporal-inputs] reset tracing %s", enabled ? "on" : "off");
}

void xr_temporal_dump_inputs()
{
    if (!RImplementation.Target) return;
    const auto& t = RImplementation.Target->temporal;
    const auto& h = t.history;
    const auto sample = xr_temporal_jitter(h.jitterIndex, Device.dwWidth, Device.dwHeight,
        RImplementation.Target->get_scene_width(), RImplementation.Target->get_scene_height());
    Msg("* [temporal-inputs] active=%ux%u allocation=%ux%u output=%ux%u acceptedFrame=%u nextIndex=%u pendingReasons=0x%x submittedReasons=0x%x",
        RImplementation.Target->get_scene_width(), RImplementation.Target->get_scene_height(),
        t.inputAllocationWidth, t.inputAllocationHeight, Device.dwWidth, Device.dwHeight,
        h.acceptedFrame, h.jitterIndex, h.reasons, t.resetReasons);
    Msg("* [temporal-inputs] lastPixelJitter=%.6f,%.6f nextPixelJitter=%.6f,%.6f nextProjectionJitter=%.8f,%.8f motion=current-to-previous-UV scale=+sceneWidth,+sceneHeight depth=non-reversed preExposure=1 autoExposure=0 exposure=null",
        t.jitterX, t.jitterY, sample.pixelX, sample.pixelY, sample.clipX, sample.clipY);
    Msg("* [temporal-inputs] resetBits: created/recreated=1 settings/reactive=2 level=4 precache=8 camera/teleport=16 skipped/fallback=32 failed=64 late-plan=128 invalid-transforms=256");
}

#endif
