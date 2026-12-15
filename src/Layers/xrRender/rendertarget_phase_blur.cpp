#include "stdafx.h"
#include "post_process_view.h"


IC bool SortLights(light* i, light* j)
{
	return (i->distance < j->distance&& i->sss_priority < j->sss_priority);
}

void CRenderTarget::phase_blur()
{
#if defined(__APPLE__) && RENDER == R_R4
	if (temporal.outputPost)
	{
		if (!temporal_ensure_blur_targets())
			return;
		temporal_plan_check(r4_temporal::Phase::PostPyramids, r4_temporal::Resource::BlurHalfH, temporal.blurHalfH);
		temporal_plan_check(r4_temporal::Phase::PostPyramids, r4_temporal::Resource::BlurHalfV, temporal.blurHalf);
		temporal_plan_check(r4_temporal::Phase::PostPyramids, r4_temporal::Resource::BlurQuarterH, temporal.blurQuarterH);
		temporal_plan_check(r4_temporal::Phase::PostPyramids, r4_temporal::Resource::BlurQuarterV, temporal.blurQuarter);
		temporal_plan_check(r4_temporal::Phase::PostPyramids, r4_temporal::Resource::BlurEighthH, temporal.blurEighthH);
		temporal_plan_check(r4_temporal::Phase::PostPyramids, r4_temporal::Resource::BlurEighthV, temporal.blurEighth);
	}
#endif
    PostProcessView post(*this);
	static const shared_str str_blur_params("blur_params");
	//Get common data
	u32 Offset = 0;
	float d_Z = EPS_S;
	float d_W = 1.0f;
	u32 C = color_rgba(0, 0, 0, 255);

	//Full resolution
	const float full_w = float(get_post_width());
	const float full_h = float(get_post_height());
	float w = full_w;
	float h = full_h;

	Fvector2 p0, p1;
#if defined(USE_DX11)
	p0.set(0.0f, 0.0f);
	p1.set(1.0f, 1.0f);
#else
	p0.set(0.5f / w, 0.5f / h);
	p1.set((w + 0.5f) / w, (h + 0.5f) / h);
#endif

#if defined(__APPLE__) && RENDER == R_R4
	const auto temporal_unbind_blur = [&](const ref_rt& target)
	{
		if (temporal.outputPost && target && target->pTexture)
			RCache.invalidate_texture_bindings(target->pTexture._get());
	};
	const auto temporal_clear_rt = [&]()
	{
		if (temporal.outputPost)
			u_setrt(u32(full_w), u32(full_h), nullptr, nullptr, nullptr, nullptr);
	};
	temporal_clear_rt();
	temporal_unbind_blur(post.scene);
	temporal_unbind_blur(post.blur_h_2);
#endif

	///////////////////////////////////////////////////////////////////////////////////
	////Horizontal blur
	///////////////////////////////////////////////////////////////////////////////////
	w = full_w * 0.5f;
	h = full_h * 0.5f;

#if defined(USE_DX11)
	set_viewport_size(HW.pContext, float(post.blur_h_2->dwWidth), float(post.blur_h_2->dwHeight));
	u_setrt(post.blur_h_2, 0, 0, 0);
	discard_rt(post.blur_h_2);
	const float q2_w = full_w, q2_h = full_h;
#else
	u_setrt(post.blur_h_2, 0, 0, rt_blur_2_zb);
	const float q2_w = w, q2_h = h;
#endif
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	// Fill vertex buffer
	FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, q2_h, d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(q2_w, q2_h, d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(q2_w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	// Draw COLOR
	post.set_element(&*s_blur->E[0]);
	RCache.set_c(str_blur_params, 1.0, 0.0, w, h);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	///////////////////////////////////////////////////////////////////////////////////
	////Final blur
	///////////////////////////////////////////////////////////////////////////////////
#if defined(__APPLE__) && RENDER == R_R4
	temporal_clear_rt();
	temporal_unbind_blur(post.blur_h_2);
	temporal_unbind_blur(post.blur_2);
	set_viewport_size(HW.pContext, float(post.blur_2->dwWidth), float(post.blur_2->dwHeight));
#endif
#if defined(USE_DX11)
	u_setrt(post.blur_2, 0, 0, 0);
	discard_rt(post.blur_2);
#else
	u_setrt(post.blur_2, 0, 0, rt_blur_2_zb);
#endif
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	// Fill vertex buffer
	pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, q2_h, d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(q2_w, q2_h, d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(q2_w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	// Draw COLOR
	post.set_element(&*s_blur->E[1]);
	RCache.set_c(str_blur_params, 0.0, 1.0, w, h);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	///////////////////////////////////////////////////////////////////////////////////
	////Horizontal blur / Half res
	///////////////////////////////////////////////////////////////////////////////////
	w = full_w * 0.25f;
	h = full_h * 0.25f;

#if defined(__APPLE__) && RENDER == R_R4
	temporal_clear_rt();
	temporal_unbind_blur(post.blur_h_4);
#endif
#if defined(USE_DX11)
	set_viewport_size(HW.pContext, float(post.blur_h_4->dwWidth), float(post.blur_h_4->dwHeight));
	u_setrt(post.blur_h_4, 0, 0, 0);
	discard_rt(post.blur_h_4);
	const float q4_w = full_w, q4_h = full_h;
#else
	u_setrt(post.blur_h_4, 0, 0, rt_blur_4_zb);
	const float q4_w = w, q4_h = h;
#endif
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	// Fill vertex buffer
	pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, q4_h, d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(q4_w, q4_h, d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(q4_w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	// Draw COLOR
	post.set_element(&*s_blur->E[2]);
	RCache.set_c(str_blur_params, 1.0, 0.0, w, h);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	///////////////////////////////////////////////////////////////////////////////////
	////Final blur
	///////////////////////////////////////////////////////////////////////////////////
#if defined(__APPLE__) && RENDER == R_R4
	temporal_clear_rt();
	temporal_unbind_blur(post.blur_h_4);
	temporal_unbind_blur(post.blur_4);
	set_viewport_size(HW.pContext, float(post.blur_4->dwWidth), float(post.blur_4->dwHeight));
#endif
#if defined(USE_DX11)
	u_setrt(post.blur_4, 0, 0, 0);
	discard_rt(post.blur_4);
#else
	u_setrt(post.blur_4, 0, 0, rt_blur_4_zb);
#endif
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	// Fill vertex buffer
	pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, q4_h, d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(q4_w, q4_h, d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(q4_w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	// Draw COLOR
	post.set_element(&*s_blur->E[3]);
	RCache.set_c(str_blur_params, 0.0, 1.0, w, h);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	///////////////////////////////////////////////////////////////////////////////////
	////Horizontal blur
	///////////////////////////////////////////////////////////////////////////////////
	w = full_w * 0.125f;
	h = full_h * 0.125f;

#if defined(__APPLE__) && RENDER == R_R4
	temporal_clear_rt();
	temporal_unbind_blur(post.blur_h_8);
#endif
#if defined(USE_DX11)
	set_viewport_size(HW.pContext, float(post.blur_h_8->dwWidth), float(post.blur_h_8->dwHeight));
	u_setrt(post.blur_h_8, 0, 0, 0);
	discard_rt(post.blur_h_8);
	const float q8_w = full_w, q8_h = full_h;
#else
	u_setrt(post.blur_h_8, 0, 0, rt_blur_8_zb);
	const float q8_w = w, q8_h = h;
#endif
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	// Fill vertex buffer
	pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, q8_h, d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(q8_w, q8_h, d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(q8_w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	// Draw COLOR
	post.set_element(&*s_blur->E[4]);
	RCache.set_c(str_blur_params, 1.0, 0.0, w, h);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	///////////////////////////////////////////////////////////////////////////////////
	////Final blur
	///////////////////////////////////////////////////////////////////////////////////
#if defined(__APPLE__) && RENDER == R_R4
	temporal_clear_rt();
	temporal_unbind_blur(post.blur_h_8);
	temporal_unbind_blur(post.blur_8);
	set_viewport_size(HW.pContext, float(post.blur_8->dwWidth), float(post.blur_8->dwHeight));
#endif
#if defined(USE_DX11)
	u_setrt(post.blur_8, 0, 0, 0);
	discard_rt(post.blur_8);
#else
	u_setrt(post.blur_8, 0, 0, rt_blur_8_zb);
#endif
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	// Fill vertex buffer
	pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, q8_h, d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(q8_w, q8_h, d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(q8_w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	// Draw COLOR
	post.set_element(&*s_blur->E[5]);
	RCache.set_c(str_blur_params, 0.0, 1.0, w, h);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
#if defined(__APPLE__) && RENDER == R_R4
	temporal_clear_rt();
	temporal_unbind_blur(post.blur_2);
	temporal_unbind_blur(post.blur_4);
	temporal_unbind_blur(post.blur_8);
#endif
#if defined(USE_DX11)
	set_viewport_size(HW.pContext, float(get_post_width()), float(get_post_height()));
#endif
	///////////////////////////////////////////////////////////////////////////////////
};

#if defined(USE_DX11)

void CRenderTarget::phase_ssfx_ssr()
{
	//Constants
	u32 Offset = 0;
	u32 C = color_rgba(0, 0, 0, 255);

	float d_Z = EPS_S;
	float d_W = 1.0f;
	float w = float(get_scene_width());
	float h = float(get_scene_height());

	float ScaleFactor = std::min(std::max(ps_ssfx_ssr.x, 1.0f), 2.0f);

	Fvector2 p0, p1;
	p0.set(0.0f, 0.0f);
	p1.set(1.0f, 1.0f);


	// GLOSS /////////////////////////////////////////////////////////////////
	u_setrt(rt_ssfx_temp3, 0, 0, nullptr);
	discard_rt(rt_ssfx_temp3);
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	// Fill vertex buffer
	FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	// Draw COLOR
	RCache.set_Element(s_ssfx_ssr->E[5]);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	///////////////////////////////////////////////////////////////////////////

	p1.set(1.0f / ScaleFactor, 1.0f / ScaleFactor);

	// Fill VB
	float scale_X = w / ScaleFactor;
	float scale_Y = h / ScaleFactor;

	// SSR ///////////////////////////////////////////////////////////
	u_setrt(rt_ssfx, 0, 0, nullptr);
	if (ScaleFactor <= 1.0f)
		discard_rt(rt_ssfx);
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	if (ScaleFactor > 1.0f)
		set_viewport_size(HW.pContext, scale_X, scale_Y);

	//Fill vertex buffer
	pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	//Set pass
	RCache.set_Element(s_ssfx_ssr->E[0]);
	static const shared_str str_m_current("m_current");
	static const shared_str str_m_previous("m_previous");
	static const shared_str str_cam_pos("cam_pos");
	static const shared_str str_ssr_setup("ssr_setup");
	static const shared_str str_blur_params("blur_params");

	RCache.set_c(str_m_current, Matrix_current);
	RCache.set_c(str_m_previous, Matrix_previous);
	RCache.set_c(str_cam_pos, ::Random.randF(-1.0, 1.0), ::Random.randF(-1.0, 1.0), 0.0f, 0.0f);

	RCache.set_c(str_ssr_setup, ps_ssfx_ssr);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

	// COPY SSR RESULT ( ACC ) ////////////////////////////////////////////
	#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	xr_draw_dump::CopyResource(rt_ssfx_ssr->pTexture->surface_get_ref().get(), rt_ssfx->pTexture->surface_get_ref().get());
	#else
	HW.pContext->CopyResource(rt_ssfx_ssr->pTexture->surface_get_ref().get(), rt_ssfx->pTexture->surface_get_ref().get());
	#endif

	// Disable/Enable Blur if the value is <= 0
	//if (ps_ssfx_ssr.y > 0 || ps_ssfx_ssr.x > 1.0)
	{
		// BLUR PHASE 1 //////////////////////////////////////////////////////////
		// The single-sample blur target cannot share the MSAA depth buffer.
		u_setrt(rt_ssfx_temp, 0, 0, RImplementation.o.dx10_msaa ? nullptr : get_scene_zb());
		discard_rt(rt_ssfx_temp);
		RCache.set_CullMode(CULL_NONE);
		RCache.set_Stencil(FALSE);

		// Fill vertex buffer
		pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
		pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
		pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
		pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
		pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
		RCache.Vertex.Unlock(4, g_combine->vb_stride);

		// Draw COLOR
		RCache.set_Element(s_ssfx_ssr->E[1]);
		RCache.set_c(str_blur_params, 1.0, 0.0, scale_X, scale_Y);
		RCache.set_c(str_ssr_setup, ps_ssfx_ssr);
		RCache.set_Geometry(g_combine);
		RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);


		// BLUR PHASE 2 //////////////////////////////////////////////////////////
		u_setrt(rt_ssfx_temp2, 0, 0, nullptr);
		discard_rt(rt_ssfx_temp2);
		RCache.set_CullMode(CULL_NONE);
		RCache.set_Stencil(FALSE);

		// Fill vertex buffer
		pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
		pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
		pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
		pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
		pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
		RCache.Vertex.Unlock(4, g_combine->vb_stride);

		// Draw COLOR
		RCache.set_Element(s_ssfx_ssr->E[2]);
		RCache.set_c(str_blur_params, 0.0, 1.0, w, h);
		RCache.set_c(str_ssr_setup, ps_ssfx_ssr);
		RCache.set_Geometry(g_combine);
		RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	}

	// COMBINE //////////////////////////////////////////////////////////
	// Reset Viewport
	if (ScaleFactor > 1.0f)
		set_viewport_size(HW.pContext, w, h);

	p1.set(1.0f, 1.0f);

	if (!RImplementation.o.dx10_msaa)
		u_setrt(rt_Generic_0, nullptr, nullptr, nullptr);
	else
		u_setrt(rt_Generic_0_r, nullptr, nullptr, nullptr);

	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	// Fill vertex buffer
	pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	// Draw COLOR
	RCache.set_Element(s_ssfx_ssr->E[3]);
	RCache.set_c(str_ssr_setup, ps_ssfx_ssr);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
};

void CRenderTarget::phase_ssfx_volumetric_blur()
{
	// Be careful and clear the buffer ( rt_Generic_2 contain unspeakable stuff if no volumetric is written )
	if (!m_bHasActiveVolumetric)
	{
		FLOAT ColorRGBA[4] = { 0.0, 0.0, 0.0, 0.0 };
		HW.pContext->ClearRenderTargetView(rt_Generic_2->pRT, ColorRGBA);
	}

	if (!m_bHasActiveVolumetric_spot)
	{
		FLOAT ColorRGBA[4] = { 0.0, 0.0, 0.0, 0.0 };
		HW.pContext->ClearRenderTargetView(rt_ssfx_volumetric->pRT, ColorRGBA);
		return;
	}

	//Constants
	u32 Offset = 0;
	u32 C = color_rgba(0, 0, 0, 255);

	FVF::TL* pv;
	float w = float(get_scene_width());
	float h = float(get_scene_height());

	Fvector2 p0, p1;
	p0.set(0.0f, 0.0f);
	p1.set(1.0f, 1.0f);

	// Volumetric always at volsize res, default 1/8
	set_viewport_size(HW.pContext, w / RImplementation.o.volsize, h / RImplementation.o.volsize);

	ref_rt* rt_VolBlur[2] = { &rt_ssfx_volumetric_tmp, &rt_ssfx_volumetric };
	int pixelsize[4] = { 0, 1, 1, 2 }; // half pixel + pixelsize
	float pixelscale[4] = { 2.0f, 0.5f, 2.0f, 0.5f };

	// BLUR ///////////////////////////////////////////////////////////////////
	for (int b = 0; b < 4; b++)
	{
		u_setrt(*rt_VolBlur[b % 2], 0, 0, NULL);
		RCache.set_CullMode(CULL_NONE);
		RCache.set_Stencil(FALSE);

		// Fill vertex buffer
		pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
		pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
		pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
		pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
		pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
		RCache.Vertex.Unlock(4, g_combine->vb_stride);

		// Draw COLOR
		RCache.set_Element(s_ssfx_volumetric_blur->E[b % 2]);
		static const shared_str str_blur_setup("blur_setup");
		RCache.set_c(str_blur_setup, w / RImplementation.o.volsize, h / RImplementation.o.volsize, pixelsize[b], pixelscale[b]);
		RCache.set_Geometry(g_combine);
		RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	}

	// Restore Viewport
	set_viewport_size(HW.pContext, w, h);

	// COMBINE ////////////////////////////////////////////////////////////////
	u_setrt(rt_ssfx_accum, 0, 0, NULL);
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	// Fill vertex buffer
	pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
	pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
	pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
	pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	// Draw COLOR
	RCache.set_Element(s_ssfx_volumetric_blur->E[5]);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

	#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	xr_draw_dump::CopyResource(rt_Generic_2->pTexture->surface_get_ref().get(), rt_ssfx_accum->pTexture->surface_get_ref().get());
	#else
	HW.pContext->CopyResource(rt_Generic_2->pTexture->surface_get_ref().get(), rt_ssfx_accum->pTexture->surface_get_ref().get());
	#endif
};

void CRenderTarget::phase_ssfx_water_blur()
{
	static const shared_str str_blur_setup("blur_setup");
	//Constants
	u32 Offset = 0;
	u32 C = color_rgba(0, 0, 0, 255);

	float d_Z = EPS_S;
	float d_W = 1.0f;
	float w = float(get_scene_width());
	float h = float(get_scene_height());

	Fvector2 p0, p1;
	p0.set(0.0f, 0.0f);
	p1.set(0.5f, 0.5f);

	set_viewport_size(HW.pContext, w / 2, h / 2);

	if (ps_ssfx_water.y > 0)
	{
		// BLUR PHASE 1 //////////////////////////////////////////////////////////
		u_setrt(rt_ssfx_temp2, 0, 0, NULL);
		RCache.set_CullMode(CULL_NONE);
		RCache.set_Stencil(FALSE);

		// Fill vertex buffer
		FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
		pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
		pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
		pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
		pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
		RCache.Vertex.Unlock(4, g_combine->vb_stride);

		// Draw COLOR
		RCache.set_Element(s_ssfx_water_blur->E[0]);
		RCache.set_c(str_blur_setup, 1, 0, 0, 2.0f / ps_ssfx_water.x);
		RCache.set_Geometry(g_combine);
		RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

		// BLUR PHASE 2 //////////////////////////////////////////////////////////
		u_setrt(rt_ssfx_temp, 0, 0, NULL);
		RCache.set_CullMode(CULL_NONE);
		RCache.set_Stencil(FALSE);

		// Fill vertex buffer
		pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
		pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
		pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
		pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
		pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
		RCache.Vertex.Unlock(4, g_combine->vb_stride);

		// Draw COLOR
		RCache.set_Element(s_ssfx_water_blur->E[1]);
		RCache.set_c(str_blur_setup, 0, 1, 0, 1.0f);

		RCache.set_Geometry(g_combine);
		RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	}
	else
	{
		#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
		xr_draw_dump::CopyResource(rt_ssfx_temp2->pTexture->surface_get_ref().get(), rt_ssfx_temp->pTexture->surface_get_ref().get());
		#else
		HW.pContext->CopyResource(rt_ssfx_temp2->pTexture->surface_get_ref().get(), rt_ssfx_temp->pTexture->surface_get_ref().get());
		#endif

		u_setrt(rt_ssfx_temp, 0, 0, NULL);
		RCache.set_CullMode(CULL_NONE);
		RCache.set_Stencil(FALSE);

		// Fill vertex buffer
		FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
		pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
		pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
		pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
		pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
		RCache.Vertex.Unlock(4, g_combine->vb_stride);

		// Draw COLOR
		RCache.set_Element(s_ssfx_water_blur->E[2]);
		RCache.set_c(str_blur_setup, 0, 0, 0, 2.0f / ps_ssfx_water.x);
		RCache.set_Geometry(g_combine);
		RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	}

	set_viewport_size(HW.pContext, w, h);
	p1.set(1.0f, 1.0f);

};

void CRenderTarget::phase_ssfx_water_waves()
{
	//Constants
	u32 Offset = 0;
	u32 C = color_rgba(0, 0, 0, 255);

	float d_Z = EPS_S;
	float d_W = 1.0f;
	u32 w = get_scene_width();
	u32 h = get_scene_height();


	Fvector2 p0, p1;
	p0.set(0.0f, 0.0f);
	p1.set(1.0f, 1.0f);

	set_viewport_size(HW.pContext, 512, 512);

	// SSS24 writes wave heights first and builds normals from them in a second pass.
	// Older packs write the final texture directly.
	const bool build = RImplementation.o.ssfx_water_waves_build && rt_ssfx_water_waves_tmp;
	const ref_rt& waves = build ? rt_ssfx_water_waves_tmp : rt_ssfx_water_waves;
	u_setrt(waves, 0, 0, NULL);
	discard_rt(waves);
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	// Fill vertex buffer
	FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	// Draw COLOR
	RCache.set_Element(s_ssfx_water_blur->E[5]);
	static const shared_str str_wind_setup("wind_setup");
	RCache.set_c(str_wind_setup, g_pGamePersistent->Environment().wind_anim.w, g_pGamePersistent->Environment().CurrentEnv->wind_velocity, 0, 0);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

	if (build)
	{
		u_setrt(rt_ssfx_water_waves, 0, 0, NULL);
		discard_rt(rt_ssfx_water_waves);
		set_viewport_size(HW.pContext, 512, 512);
		RCache.set_Element(s_ssfx_water_blur->E[3]);
		RCache.set_c(str_wind_setup, g_pGamePersistent->Environment().wind_anim.w, g_pGamePersistent->Environment().CurrentEnv->wind_velocity, 0, 0);
		RCache.set_Geometry(g_combine);
		RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	}

	set_viewport_size(HW.pContext, w, h);
};

void CRenderTarget::phase_ssfx_rain_ripples()
{
	if (!RImplementation.o.ssfx_rain_ripples || !s_ssfx_rain_ripples || !rt_ssfx_rain_ripples)
		return;

	u32 Offset = 0;
	const u32 C = color_rgba(0, 0, 0, 255);
	const float w = float(get_scene_width());
	const float h = float(get_scene_height());

	FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, h, EPS_S, 1.f, C, 0.f, 1.f); pv++;
	pv->set(0, 0, EPS_S, 1.f, C, 0.f, 0.f); pv++;
	pv->set(w, h, EPS_S, 1.f, C, 1.f, 1.f); pv++;
	pv->set(w, 0, EPS_S, 1.f, C, 1.f, 0.f); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);
	RCache.set_Geometry(g_combine);
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	// Step the simulation from the current state into the other target.
	const u32 read = ssfx_rain_ripples_current;
	const u32 write = read ^ 1u;
	u_setrt(rt_ssfx_rain_ripples_sim[write], 0, 0, NULL);
	discard_rt(rt_ssfx_rain_ripples_sim[write]);
	set_viewport_size(HW.pContext, 512, 512);
	RCache.set_Element(s_ssfx_rain_ripples->E[read]);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	ssfx_rain_ripples_current = write;

	// Build normals from the new state. E[2] reads sim1, E[3] reads sim0.
	u_setrt(rt_ssfx_rain_ripples, 0, 0, NULL);
	discard_rt(rt_ssfx_rain_ripples);
	set_viewport_size(HW.pContext, 512, 512);
	RCache.set_Element(s_ssfx_rain_ripples->E[write == 1 ? 2 : 3]);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

	set_viewport_size(HW.pContext, w, h);
}

void CRenderTarget::phase_ssfx_pos_special()
{
	if (!s_ssfx_pos_special || !rt_ssfx_pos_special)
		return;

	u32 Offset = 0;
	const u32 C = color_rgba(0, 0, 0, 255);
	const float w = float(get_scene_width());
	const float h = float(get_scene_height());

	u_setrt(rt_ssfx_pos_special, 0, 0, NULL);
	discard_rt(rt_ssfx_pos_special);
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, h, EPS_S, 1.f, C, 0.f, 1.f); pv++;
	pv->set(0, 0, EPS_S, 1.f, C, 0.f, 0.f); pv++;
	pv->set(w, h, EPS_S, 1.f, C, 1.f, 1.f); pv++;
	pv->set(w, 0, EPS_S, 1.f, C, 1.f, 0.f); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	// The script reads a depth without the HUD from $user$accum. This renderer does not
	// keep one, so the pass reads the G-buffer depth. World rays then pass through
	// HUD pixels, because the ray thickness test rejects the large depth gap.
#if defined(__APPLE__)
	const CBackend::TextureBinding bindings[] = {
		{rt_Accumulator->pTexture._get(), rt_Position->pTexture._get()}
	};
	RCache.set_Element(s_ssfx_pos_special->E[0], 0, bindings);
#else
	RCache.set_Element(s_ssfx_pos_special->E[0]);
#endif
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
}

void CRenderTarget::phase_ssfx_sss()
{
	static const shared_str str_m_current("m_current");
	static const shared_str str_m_previous("m_previous");
	static const shared_str str_ssfx_sss("ssfx_sss");
	static const shared_str str_blur_setup("blur_setup");
	//Constants
	u32 Offset = 0;
	u32 C = color_rgba(255, 255, 255, 255);

	float d_Z = EPS_S;
	float d_W = 1.0f;
	float w = float(get_scene_width());
	float h = float(get_scene_height());

	Fvector2 p0, p1;
	p0.set(0.0f, 0.0f);
	p1.set(1.0f, 1.0f);

	u_setrt(rt_ssfx, nullptr, nullptr, nullptr);
	discard_rt(rt_ssfx);

	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	// Fill vertex buffer
	FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	// Draw COLOR
	RCache.set_Element(s_ssfx_sss->E[0]);

	RCache.set_c(str_m_current, Matrix_current);
	RCache.set_c(str_m_previous, Matrix_previous);
	RCache.set_c(str_ssfx_sss, ps_ssfx_sss);

	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);


	// BLUR
	u_setrt(rt_ssfx_temp, nullptr, nullptr, nullptr);
	discard_rt(rt_ssfx_temp);

	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	// Fill vertex buffer
	pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	// Draw COLOR
	RCache.set_Element(s_ssfx_sss->E[1]);

	RCache.set_c(str_blur_setup, 0, 1, 0, 0);

	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);


	// BLUR
#ifdef __APPLE__
	// E[2] reads rt_ssfx_temp only. Finish in the history target directly:
	// identical size/format, without a full-scene copy and blit encoder split.
	RCache.invalidate_texture_bindings(rt_ssfx_sss->pTexture._get());
	u_setrt(rt_ssfx_sss, nullptr, nullptr, nullptr);
	discard_rt(rt_ssfx_sss);
#else
	u_setrt(rt_ssfx_temp2, nullptr, nullptr, nullptr);
#endif

	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	// Fill vertex buffer
	pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	// Draw COLOR
	RCache.set_Element(s_ssfx_sss->E[2]);

	RCache.set_c(str_blur_setup, 1, 0, 2, 0);

	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);


#ifndef __APPLE__
	#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	xr_draw_dump::CopyResource(rt_ssfx_sss->pTexture->surface_get_ref().get(), rt_ssfx_temp2->pTexture->surface_get_ref().get());
	#else
	HW.pContext->CopyResource(rt_ssfx_sss->pTexture->surface_get_ref().get(), rt_ssfx_temp2->pTexture->surface_get_ref().get());
	#endif
#endif

};

void CRenderTarget::phase_ssfx_sss_ext(light_Package& LP)
{
	static shared_str strLights("lights_data");
	static const shared_str str_m_current("m_current");
	static const shared_str str_m_previous("m_previous");
	static const shared_str str_ssfx_sss("ssfx_sss");
	static const shared_str str_id_offset("id_offset");
	static light* LightSlot[8];
	static u32 sss_currentframe;
	static bool lo_active_prev = false, hi_active_prev = false, tmp_active_prev = false;
	static void* last_ext_surf = nullptr;
	static void* last_ext2_surf = nullptr;
	static void* last_tmp_surf = nullptr;

    static auto OnLightDestroy = [](light* l)
    {
        for (int i = 0; i < 8; i++)
        {
            if (LightSlot[i] == l)
                LightSlot[i] = nullptr;
        }
    };

	Fvector4 slot_data[8]{};
	bool CheckPackage = true;

	if (Device.dwFrame > sss_currentframe)
	{
		sss_currentframe = Device.dwFrame + 2;

		xr_vector<light*>& source = LP.v_shadowed;
		static xr_vector<light*> LightsSort;
        LightsSort.clear();

        // demonized: use whatever omni light visible by checking its parent
        // normally it should be omnipart_num 0, but with omnipart_vischeck its not guaranteed, hope its stable
        static xr_unordered_flat_set<light*> omni_parents;
        omni_parents.clear();
		for (u32 it = 0; it < source.size(); it++)
		{
			light* L = source[it];
            light* parent = L->omipart_parent;

			if ((L->omnipart_num == 0 || (parent && omni_parents.find(parent) == omni_parents.end())) && L->range > 1.5f)
			{
                light* to_insert = L->omnipart_num == 0 ? L : parent;
                if (to_insert)
                    omni_parents.insert(to_insert);

				if (L->distance < 800 && L->flags.bActive)
				{
					L->distance_lpos = Device.vCameraPosition.distance_to(L->position);

					if (L->distance_lpos <= L->range)
						L->sss_priority = 0;
					else
						L->sss_priority = 1;

					LightsSort.push_back(L);
				}
			}

			// Refresh hierarchy ( Look for a better way? )
			if (L->sss_refresh)
			{
				L->sss_refresh = false;
				int done = 0;

				for (u32 lit = 0; lit < source.size(); lit++)
				{
					light* L2 = source[lit];
					if (L2->omipart_parent == L->omipart_parent)
					{
						L2->sss_id = L->sss_id;
						done++;
						if (done >= 6) break; // Update done.
					}
				}
			}
		}

		// Sort Distance
		std::sort(LightsSort.begin(), LightsSort.end(), SortLights);

		for (int x = 0; x < LightsSort.size(); x++)
		{
			light* L = LightsSort[x];

			bool Add = true;
			int FreeSlot = -1;

			for (int slot = 0; slot < 8; slot++)
			{
				if (LightSlot[slot])
				{
					if (LightSlot[slot] == L)
					{
						Add = false;
						break;
					}
				}
				else
					FreeSlot = slot;
			}

			if (Add && FreeSlot > -1)
			{
				LightSlot[FreeSlot] = L;

				L->sss_id = FreeSlot;
                L->sss_remove_latency = 0;
                L->sss_on_light_destroy.bind(OnLightDestroy);

				if (L->flags.type == IRender_Light::OMNIPART)
					L->sss_refresh = true;
			}
		}

		for (int slot = 0; slot < 8; slot++)
		{
			if (!LightSlot[slot]) continue;
			bool Remove = true;
			for (int x = 0; x < LightsSort.size(); x++)
			{
				if (LightsSort[x] == LightSlot[slot])
				{
					Remove = false;
					break;
				}
			}
			float Dist = LightSlot[slot]->distance_lpos;
			if (Dist > (LightSlot[slot]->range * 2.0f))
				Remove = true;

			if (!LightSlot[slot]->flags.bActive || Remove)
			{
                // demonized: keep the light pointer for some frames to eliminate flicker, but also check if its actually been disabled
                LightSlot[slot]->sss_remove_latency++;
                if (!LightSlot[slot]->flags.bActive || LightSlot[slot]->sss_remove_latency > 5)
                {
                    if (LightSlot[slot]->flags.type == IRender_Light::OMNIPART)
                        LightSlot[slot]->sss_refresh = true;

                    LightSlot[slot]->sss_id = -1;
                    LightSlot[slot]->sss_on_light_destroy.clear();
                    LightSlot[slot] = NULL;
                }
			}
			else
			{
                LightSlot[slot]->sss_remove_latency = 0;
				Fvector L_pos;
				Device.mView.transform_tiny(L_pos, LightSlot[slot]->position);
				float MaxAtte = 1.0f - (clampr((LightSlot[slot]->distance - 780) / -100, 0.f, 1.f));
				float Atte = 1.0f - (clampr((Dist - LightSlot[slot]->range * 1.9f) / -(LightSlot[slot]->range / 2.0f), 0.f, 1.f));
				// ( Reminder ) The value is inverted ( 1.0 = Fadeout ~ 0.0 = Full Visible )
				slot_data[slot].set(L_pos.x, L_pos.y, L_pos.z, std::max(MaxAtte, Atte));
			}
		}
	}
	else
	{
		CheckPackage = false;
		for (int slot = 0; slot < 8; slot++)
		{
			if (!LightSlot[slot]) continue;
			LightSlot[slot]->distance_lpos = Device.vCameraPosition.distance_to(LightSlot[slot]->position);
			float Dist = LightSlot[slot]->distance_lpos;
			if (!LightSlot[slot]->flags.bActive || Dist > (LightSlot[slot]->range * 2.0f))
			{
                LightSlot[slot]->sss_remove_latency++;
                if (!LightSlot[slot]->flags.bActive || LightSlot[slot]->sss_remove_latency > 5)
                {
                    if (LightSlot[slot]->flags.type == IRender_Light::OMNIPART)
                        LightSlot[slot]->sss_refresh = true;

                    LightSlot[slot]->sss_id = -1;
                    LightSlot[slot]->sss_on_light_destroy.clear();
                    LightSlot[slot] = NULL;
                }
			}
			else
			{
                LightSlot[slot]->sss_remove_latency = 0;
				Fvector L_pos;
				Device.mView.transform_tiny(L_pos, LightSlot[slot]->position);
				float MaxAtte = 1.0f - (clampr((LightSlot[slot]->distance - 780) / -100, 0.f, 1.f));
				float Atte = 1.0f - (clampr((Dist - LightSlot[slot]->range * 1.9f) / -(LightSlot[slot]->range / 2.0f), 0.f, 1.f));
				slot_data[slot].set(L_pos.x, L_pos.y, L_pos.z, std::max(MaxAtte, Atte));
			}
		}
	}
	(void)CheckPackage;

	const bool has_lo = LightSlot[0] || LightSlot[1] || LightSlot[2] || LightSlot[3];
	const bool has_hi = LightSlot[4] || LightSlot[5] || LightSlot[6] || LightSlot[7];
	const float clear_white[4] = {1.0f, 1.0f, 1.0f, 1.0f};
	auto clear_once_white = [&](const ref_rt& rt, bool& active_prev, void*& last_surf)
	{
		if (rt && (active_prev || rt->pSurface != last_surf))
		{
			HW.pContext->ClearRenderTargetView(rt->pRT, clear_white);
			active_prev = false;
			last_surf = rt->pSurface;
		}
	};

	if (!has_lo && !has_hi)
	{
		clear_once_white(rt_ssfx_sss_ext, lo_active_prev, last_ext_surf);
		clear_once_white(rt_ssfx_sss_ext2, hi_active_prev, last_ext2_surf);
		clear_once_white(rt_ssfx_sss_tmp, tmp_active_prev, last_tmp_surf);
		return;
	}

	const float w = float(get_scene_width());
	const float h = float(get_scene_height());
	auto draw_quad = [&]()
	{
		u32 Offset = 0;
		const u32 C = color_rgba(255, 255, 255, 255);
		FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
		pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
		pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
		pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
		pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
		RCache.Vertex.Unlock(4, g_combine->vb_stride);
		RCache.set_Geometry(g_combine);
		RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	};

	auto run_ext_half = [&](int half_idx, const ref_rt& dst_ext, bool& active_prev, void*& last_surf)
	{
		u_setrt(rt_ssfx_sss_tmp, nullptr, nullptr, nullptr);
		discard_rt(rt_ssfx_sss_tmp);
		RCache.set_CullMode(CULL_NONE);
		RCache.set_Stencil(FALSE);
		RCache.set_Element(s_ssfx_sss_ext->E[half_idx]);
		RCache.set_c(str_m_current, Matrix_current);
		RCache.set_c(str_m_previous, Matrix_previous);
		RCache.set_c(str_ssfx_sss, ps_ssfx_sss);
		RCache.set_c(str_id_offset, half_idx);
		void* LightData = nullptr;
		RCache.get_ConstantDirect(strLights, 4 * sizeof(Fvector4) * 2, 0, 0, &LightData);
		VERIFY(LightData);
		if (LightData)
			CopyMemory(LightData, slot_data, sizeof(slot_data));
		draw_quad();
#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
		xr_draw_dump::CopyResource(dst_ext->pTexture->surface_get_ref().get(), rt_ssfx_sss_tmp->pTexture->surface_get_ref().get());
#else
		HW.pContext->CopyResource(dst_ext->pTexture->surface_get_ref().get(), rt_ssfx_sss_tmp->pTexture->surface_get_ref().get());
#endif
		active_prev = true;
		last_surf = dst_ext->pSurface;
	};

	if (has_lo)
		run_ext_half(0, rt_ssfx_sss_ext, lo_active_prev, last_ext_surf);
	else
		clear_once_white(rt_ssfx_sss_ext, lo_active_prev, last_ext_surf);

	if (has_hi)
		run_ext_half(1, rt_ssfx_sss_ext2, hi_active_prev, last_ext2_surf);
	else
		clear_once_white(rt_ssfx_sss_ext2, hi_active_prev, last_ext2_surf);

	// Combine ---------------------------------------------------------
	u_setrt(rt_ssfx_sss_tmp, nullptr, nullptr, nullptr);
	discard_rt(rt_ssfx_sss_tmp);
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);
	RCache.set_Element(s_ssfx_sss_ext->E[2]);
	draw_quad();
	tmp_active_prev = true;
	last_tmp_surf = rt_ssfx_sss_tmp->pSurface;
}


void CRenderTarget::phase_ssfx_fog_scattering()
{
	static const shared_str str_blur_setup("blur_setup");
	static const shared_str str_ssfx_scattering_setup("ssfx_scattering_setup");
	u32 Offset = 0;
	Fvector2 p0, p1;

	u32 C = color_rgba(255, 255, 255, 255);
	float w = float(get_scene_width());
	float h = float(get_scene_height());

	p0.set(0.0f, 0.0f);
	p1.set(1.0f, 1.0f);

	FVF::TL* pv;

	ref_rt* rt_Blur[2] = {&rt_blur_4, &rt_blur_2};
	
	for (int blurp = 0; blurp < 2; blurp++)
	{
		int SampleScale = 1 << (2 - blurp); // 0 = 4 -> 1 = 2

		set_viewport_size(HW.pContext, w / SampleScale, h / SampleScale);

		u_setrt(*rt_Blur[blurp], 0, 0, NULL);
		RCache.set_CullMode(CULL_NONE);
		RCache.set_Stencil(FALSE);

		// Fill vertex buffer
		pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
		pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
		pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
		pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
		pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
		RCache.Vertex.Unlock(4, g_combine->vb_stride);

		// Draw COLOR
		RCache.set_Element(s_ssfx_fog_scattering->E[2 + blurp]);
		RCache.set_c(str_blur_setup, w / SampleScale, h / SampleScale, 0, 0);
		RCache.set_Geometry(g_combine);
		RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	}

	set_viewport_size(HW.pContext, w, h);

	ref_rt& dest_rt = RImplementation.o.dx10_msaa ? rt_Generic : rt_Color;

	// Fog Scattering
	u_setrt(dest_rt, nullptr, nullptr, nullptr);
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
	pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
	pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
	pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	// Draw COLOR
	RCache.set_Element(s_ssfx_fog_scattering->E[0]);
	RCache.set_c(str_ssfx_scattering_setup, ps_ssfx_fog_scattering,0,0,0);

	RCache.set_Geometry(g_combine);

	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

	u_copy_rt(rt_Generic_0, dest_rt);

}

void CRenderTarget::phase_ssfx_motion_blur()
{
    PostProcessView post(*this);
	u32 Offset = 0;
	Fvector2 p0, p1;

	u32 C = color_rgba(255, 255, 255, 255);
	float w = float(get_post_width());
	float h = float(get_post_height());

	p0.set(0.0f, 0.0f);
	p1.set(1.0f, 1.0f);

	ref_rt& dest_rt = RImplementation.o.dx10_msaa ? rt_Generic : post.color;

	// Motion Blur
	u_setrt(dest_rt, nullptr, nullptr, nullptr);
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, h, EPS_S, 1.0f, C, 0.0f, 1.0f); pv++;
	pv->set(0, 0, EPS_S, 1.0f, C, 0.0f, 0.0f); pv++;
	pv->set(w, h, EPS_S, 1.0f, C, 1.0f, 1.0f); pv++;
	pv->set(w, 0, EPS_S, 1.0f, C, 1.0f, 0.0f); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	// Draw COLOR
	post.set_element(&*s_ssfx_motion_blur->E[0]);

	static const shared_str str_m_current("m_current");
	static const shared_str str_m_previous("m_previous");
#if defined(__APPLE__) && RENDER == R_R4
	if (temporal.outputPost)
	{
		Fmatrix previous_projection;
		previous_projection.mul(temporal.previousVP, Device.mInvView);
		RCache.set_c(str_m_current, Device.mProject_saved);
		RCache.set_c(str_m_previous, previous_projection);
	}
	else
#endif
	{
		RCache.set_c(str_m_current, Matrix_current);
		RCache.set_c(str_m_previous, Matrix_previous);
	}

	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

#if defined(__APPLE__) && RENDER == R_R4
	if (!temporal.outputPost)
#endif
	u_copy_rt(post.scene, dest_rt);
}

#endif
