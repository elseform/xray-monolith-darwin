#include "stdafx.h"
#ifdef __APPLE__
#include "darwin/r4_msc_pass.h"
#endif

void set_viewport(ID3DDeviceContext* dev, float w, float h)
{
	static D3D_VIEWPORT viewport[1] =
	{
		0, 0, w, h, 0.f, 1.f
	};
	dev->RSSetViewports(1, viewport);
}

void CRenderTarget::phase_ssao()
{
	u32 Offset = 0;

	FLOAT ColorRGBA[4] = {0.0f, 0.0f, 0.0f, 0.0f};
	HW.pContext->ClearRenderTargetView(rt_ssao_temp->pRT, ColorRGBA);

	// low/hi RTs
	if (!RImplementation.o.dx10_msaa)
	{
		u_setrt(rt_ssao_temp, 0, 0, 0/*HW.pBaseZB*/);
	}
	else
	{
		u_setrt(rt_ssao_temp, 0, 0, 0/*RImplementation.Target->rt_MSAADepth->pZRT*/);
	}

	RCache.set_Stencil(FALSE);

	/*RCache.set_Stencil					(TRUE,D3DCMP_LESSEQUAL,0x01,0xff,0x00);	// stencil should be >= 1
	if (RImplementation.o.nvstencil)	{
		u_stencil_optimize				(CRenderTarget::SO_Combine);
		RCache.set_ColorWriteEnable		();
	}*/

	// Compute params
	float fSSAONoise = 2.0f;
	fSSAONoise *= tan(deg2rad(67.5f));
	fSSAONoise /= tan(deg2rad(Device.fFOV));

	float fSSAOKernelSize = 150.0f;
	fSSAOKernelSize *= tan(deg2rad(67.5f));
	fSSAOKernelSize /= tan(deg2rad(Device.fFOV));

	// Fill VB
	float scale_X = float(dwSceneWidth) * 0.5f / float(TEX_jitter);
	float scale_Y = float(dwSceneHeight) * 0.5f / float(TEX_jitter);

	float _w = float(dwSceneWidth) * 0.5f;
	float _h = float(dwSceneHeight) * 0.5f;

	set_viewport(HW.pContext, _w, _h);

	// Fill vertex buffer
	FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(-1, 1, 0, 1, 0, 0, scale_Y);
	pv++;
	pv->set(-1, -1, 0, 0, 0, 0, 0);
	pv++;
	pv->set(1, 1, 1, 1, 0, scale_X, scale_Y);
	pv++;
	pv->set(1, -1, 1, 0, 0, scale_X, 0);
	pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	// Draw
	RCache.set_Element(s_ssao->E[0]);
	RCache.set_Geometry(g_combine);

	static const shared_str str_m_v2w("m_v2w");
	static const shared_str str_ssao_noise_tile_factor("ssao_noise_tile_factor");
	static const shared_str str_ssao_kernel_size("ssao_kernel_size");
	static const shared_str str_resolution("resolution");

	RCache.set_c(str_m_v2w, Device.mInvView);
	RCache.set_c(str_ssao_noise_tile_factor, fSSAONoise);
	RCache.set_c(str_ssao_kernel_size, fSSAOKernelSize);
	RCache.set_c(str_resolution, _w, _h, 1.0f / _w, 1.0f / _h);


	if (!RImplementation.o.dx10_msaa)
		RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	else
	{
		RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
		/*RCache.set_Stencil( TRUE, D3DCMP_EQUAL, 0x01, 0x81, 0 );
		RCache.Render		( D3DPT_TRIANGLELIST,Offset,0,4,0,2);
		if( RImplementation.o.dx10_msaa_opt )
		{
			RCache.set_Element( s_ssao_msaa[0]->E[0]	);
			RCache.set_Stencil( TRUE, D3DCMP_EQUAL, 0x81, 0x81, 0 );
			RCache.Render	  ( D3DPT_TRIANGLELIST,Offset,0,4,0,2);
		}
		else
		{
			for( u32 i = 0; i < RImplementation.o.dx10_msaa_samples; ++i )
			{
				RCache.set_Element			( s_ssao_msaa[i]->E[0]	);
				StateManager.SetSampleMask	( u32(1) << i  );
				RCache.set_Stencil			( TRUE, D3DCMP_EQUAL, 0x81, 0x81, 0 );
				RCache.Render				( D3DPT_TRIANGLELIST,Offset,0,4,0,2);
			}
			StateManager.SetSampleMask( 0xffffffff );
		}*/
		//RCache.set_Stencil( FALSE, D3DCMP_EQUAL, 0x01, 0xff, 0 );
	}

	set_viewport(HW.pContext, float(dwSceneWidth), float(dwSceneHeight));

	RCache.set_Stencil(FALSE);
}


void CRenderTarget::phase_downsamp()
{
	// DON'T DO THIS!!!
	//IDirect3DSurface9 *source, *dest;
	//rt_Position->pSurface->GetSurfaceLevel(0, &source);
	//rt_half_depth->pSurface->GetSurfaceLevel(0, &dest);
	//HW.pDevice->StretchRect(source, NULL, dest, NULL, D3DTEXF_POINT);

	//Fvector2	p0,p1;
	u32 Offset = 0;

	u_setrt(rt_half_depth, 0, 0, 0/*HW.pBaseZB*/);
	FLOAT ColorRGBA[4] = {0.0f, 0.0f, 0.0f, 0.0f};
	HW.pContext->ClearRenderTargetView(rt_half_depth->pRT, ColorRGBA);
	u32 w = dwSceneWidth;
	u32 h = dwSceneHeight;

	if (RImplementation.o.ssao_half_data)
	{
		set_viewport(HW.pContext, float(dwSceneWidth) * 0.5f, float(dwSceneHeight) * 0.5f);
		w /= 2;
		h /= 2;
	}

	RCache.set_Stencil(FALSE);

	{
		// Fill VB
		float scale_X = float(w) / float(TEX_jitter);
		float scale_Y = float(h) / float(TEX_jitter);

		// Fill vertex buffer
		FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
		pv->set(-1, 1, 0, 1, 0, 0, scale_Y);
		pv++;
		pv->set(-1, -1, 0, 0, 0, 0, 0);
		pv++;
		pv->set(1, 1, 1, 1, 0, scale_X, scale_Y);
		pv++;
		pv->set(1, -1, 1, 0, 0, scale_X, 0);
		pv++;
		RCache.Vertex.Unlock(4, g_combine->vb_stride);

		// Draw
		RCache.set_Element(s_ssao->E[1]);
		RCache.set_Geometry(g_combine);
		static const shared_str str_m_v2w("m_v2w");
		RCache.set_c(str_m_v2w, Device.mInvView);

		RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	}

	if (RImplementation.o.ssao_half_data)
		set_viewport(HW.pContext, float(dwSceneWidth), float(dwSceneHeight));
}

#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
namespace
{
struct SsfxHistoryTargets
{
	ref_rt write_rt;
	CBackend::TextureBinding first_binding[1] = {};
	u32 first_binding_count = 0;
	CBackend::TextureBinding blur_binding[1] = {};
};

SsfxHistoryTargets prepare_ssfx_history_targets(ref_rt& hist_primary, ref_rt& hist_alt, ref_rt& blur_slot, bool parity)
{
	SsfxHistoryTargets plan;
	// Odd/even parity lets E[0]/E[3] read last frame's history while writing
	// directly to the alternate RT, avoiding a full-screen CopyResource blit.
	ref_rt& read_rt = parity ? hist_primary : hist_alt;
	plan.write_rt = parity ? hist_alt : hist_primary;
	if (read_rt != hist_primary)
	{
		plan.first_binding[0] = {hist_primary->pTexture._get(), read_rt->pTexture._get()};
		plan.first_binding_count = 1;
	}
	plan.blur_binding[0] = {blur_slot->pTexture._get(), plan.write_rt->pTexture._get()};
	return plan;
}
}
#endif

void CRenderTarget::phase_ssfx_ao()
{
	PIX_EVENT(phase_ssfx_ao);

	//Constants
	u32 Offset = 0;
	u32 C = color_rgba(0, 0, 0, 255);

	float d_Z = EPS_S;
	float d_W = 1.0f;
	float w = float(dwSceneWidth);
	float h = float(dwSceneHeight);

	float ScaleFactor = std::min(std::max(ps_ssfx_ao.x, 1.0f), 8.0f);

	Fvector2 p0, p1;
	p0.set(0.0f, 0.0f);
	p1.set(1.0f / ScaleFactor, 1.0f / ScaleFactor);

	// Fill VB
	float scale_X = w / ScaleFactor;
	float scale_Y = h / ScaleFactor;

	// AO ///////////////////////////////////////////////////////////
#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	const SsfxHistoryTargets ao_plan = prepare_ssfx_history_targets(rt_ssfx_ao, rt_ssfx_ao_hist, rt_ssfx_temp, ssfx_ao_parity);
	RCache.invalidate_texture_bindings(ao_plan.write_rt->pTexture._get());
	u_setrt(ao_plan.write_rt, 0, 0, 0);
	discard_rt(ao_plan.write_rt);
#else
	u_setrt(rt_ssfx_temp, 0, 0, 0);
	discard_rt(rt_ssfx_temp);
#endif
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	set_viewport_size(HW.pContext, scale_X, scale_Y);

	//Fill vertex buffer
	FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	static const shared_str str_ao_setup("ao_setup");
	static const shared_str str_m_current("m_current");
	static const shared_str str_m_previous("m_previous");
	static const shared_str str_blur_setup("blur_setup");

	//Set pass
#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	RCache.set_Element(s_ssfx_ao->E[0], 0,
		std::span<const CBackend::TextureBinding>(ao_plan.first_binding, ao_plan.first_binding_count));
#else
	RCache.set_Element(s_ssfx_ao->E[0]);
#endif
	RCache.set_c(str_ao_setup, ps_ssfx_ao);

	RCache.set_c(str_m_current, Matrix_current);
	RCache.set_c(str_m_previous, Matrix_previous);

	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

#if !defined(__APPLE__) || defined(_EDITOR) || RENDER != R_R4
	// Save AO frame
	HW.pContext->CopyResource(rt_ssfx_ao->pTexture->surface_get_ref().get(), rt_ssfx_temp->pTexture->surface_get_ref().get());
#endif

	// Four full-frame blurs (stock SSS/Atmospherics blur shader).
	p1.set(1.0f, 1.0f);
	set_viewport_size(HW.pContext, w, h);

#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	RCache.invalidate_texture_bindings(rt_ssfx_temp3->pTexture._get());
#endif
	u_setrt(rt_ssfx_temp3, 0, 0, 0);
	discard_rt(rt_ssfx_temp3);
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);
	pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);
#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	RCache.set_Element(s_ssfx_ao->E[1], 0, ao_plan.blur_binding);
#else
	RCache.set_Element(s_ssfx_ao->E[1]);
#endif
	RCache.set_c(str_blur_setup, ps_ssfx_ao.x, 0.25f, scale_X, scale_Y);
	RCache.set_c(str_ao_setup, ps_ssfx_ao);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	RCache.invalidate_texture_bindings(rt_ssfx_temp->pTexture._get());
#endif
	u_setrt(rt_ssfx_temp, 0, 0, 0);
	discard_rt(rt_ssfx_temp);
	pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);
	RCache.set_Element(s_ssfx_ao->E[2]);
	RCache.set_c(str_blur_setup, 1, 0.5f, scale_X, scale_Y);
	RCache.set_c(str_ao_setup, ps_ssfx_ao);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	RCache.invalidate_texture_bindings(rt_ssfx_temp3->pTexture._get());
#endif
	u_setrt(rt_ssfx_temp3, 0, 0, 0);
	discard_rt(rt_ssfx_temp3);
	pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);
	RCache.set_Element(s_ssfx_ao->E[1]);
	RCache.set_c(str_blur_setup, 1, 0.75f, scale_X, scale_Y);
	RCache.set_c(str_ao_setup, ps_ssfx_ao);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	RCache.invalidate_texture_bindings(rt_ssfx_temp->pTexture._get());
#endif
	u_setrt(rt_ssfx_temp, 0, 0, 0);
	discard_rt(rt_ssfx_temp);
	pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);
	RCache.set_Element(s_ssfx_ao->E[2]);
	RCache.set_c(str_blur_setup, 1, 1.0f, scale_X, scale_Y);
	RCache.set_c(str_ao_setup, ps_ssfx_ao);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	set_viewport_size(HW.pContext, w, h);
#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	ssfx_ao_parity = !ssfx_ao_parity;
#endif
}


void CRenderTarget::phase_ssfx_il()
{

	//Constants
	u32 Offset = 0;
	u32 C = color_rgba(0, 0, 0, 255);

	float d_Z = EPS_S;
	float d_W = 1.0f;
	float w = float(dwSceneWidth);
	float h = float(dwSceneHeight);

	float ScaleFactor = std::min(std::max(ps_ssfx_il.x, 1.0f), 8.0f);

	Fvector2 p0, p1;
	p0.set(0.0f, 0.0f);
	p1.set(1.0f / ScaleFactor, 1.0f / ScaleFactor);

	// Fill VB
	float scale_X = w / ScaleFactor;
	float scale_Y = h / ScaleFactor;

	// IL ///////////////////////////////////////////////////////////
#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	const SsfxHistoryTargets il_plan = prepare_ssfx_history_targets(rt_ssfx_il, rt_ssfx_il_hist, rt_ssfx_temp2, ssfx_il_parity);
	RCache.invalidate_texture_bindings(il_plan.write_rt->pTexture._get());
	u_setrt(il_plan.write_rt, 0, 0, 0);
	discard_rt(il_plan.write_rt);
#else
	u_setrt(rt_ssfx_temp2, 0, 0, 0);
	discard_rt(rt_ssfx_temp2);
#endif
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	set_viewport_size(HW.pContext, scale_X, scale_Y);

	//Fill vertex buffer
	FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, h, d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(w, h, d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(w, 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	static const shared_str str_ao_setup("ao_setup");
	static const shared_str str_m_current("m_current");
	static const shared_str str_m_previous("m_previous");
	static const shared_str str_blur_setup("blur_setup");

	//Set pass
#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	RCache.set_Element(s_ssfx_ao->E[3], 0,
		std::span<const CBackend::TextureBinding>(il_plan.first_binding, il_plan.first_binding_count));
#else
	RCache.set_Element(s_ssfx_ao->E[3]);
#endif
	RCache.set_c(str_ao_setup, ps_ssfx_il);
	RCache.set_c(str_m_current, Matrix_current);
	RCache.set_c(str_m_previous, Matrix_previous);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);


#if !defined(__APPLE__) || defined(_EDITOR) || RENDER != R_R4
	// Save IL frame
	HW.pContext->CopyResource(rt_ssfx_il->pTexture->surface_get_ref().get(), rt_ssfx_temp2->pTexture->surface_get_ref().get());
#endif

	//scale_X = w / ScaleFactor;
	//scale_Y = h / ScaleFactor;

	//p1.set(1.0f / ScaleFactor, 1.0f / ScaleFactor);
	//set_viewport_size(HW.pContext, scale_X, scale_Y);

	// BLUR PHASE 1 //////////////////////////////////////////////////////////
#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	RCache.invalidate_texture_bindings(rt_ssfx_temp3->pTexture._get());
#endif
	u_setrt(rt_ssfx_temp3, 0, 0, 0);
	discard_rt(rt_ssfx_temp3);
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
#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	RCache.set_Element(s_ssfx_ao->E[4], 0, il_plan.blur_binding);
#else
	RCache.set_Element(s_ssfx_ao->E[4]);
#endif
	RCache.set_c(str_blur_setup, 1, 0.25f, scale_X, scale_Y);
	RCache.set_c(str_ao_setup, ps_ssfx_il);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);


	// BLUR PHASE 2 //////////////////////////////////////////////////////////
#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	RCache.invalidate_texture_bindings(rt_ssfx_temp2->pTexture._get());
#endif
	u_setrt(rt_ssfx_temp2, 0, 0, 0);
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
	RCache.set_Element(s_ssfx_ao->E[5]);
	RCache.set_c(str_blur_setup, 1, 0.5f, scale_X, scale_Y);
	RCache.set_c(str_ao_setup, ps_ssfx_il);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);


	// BLUR PHASE 3 //////////////////////////////////////////////////////////
#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	RCache.invalidate_texture_bindings(rt_ssfx_temp3->pTexture._get());
#endif
	u_setrt(rt_ssfx_temp3, 0, 0, 0);
	discard_rt(rt_ssfx_temp3);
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
	RCache.set_Element(s_ssfx_ao->E[4]);
	RCache.set_c(str_blur_setup, 1, 0.75f, scale_X, scale_Y);
	RCache.set_c(str_ao_setup, ps_ssfx_il);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

	// BLUR PHASE 4 //////////////////////////////////////////////////////////
#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	RCache.invalidate_texture_bindings(rt_ssfx_temp2->pTexture._get());
#endif
	u_setrt(rt_ssfx_temp2, 0, 0, 0);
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
	RCache.set_Element(s_ssfx_ao->E[5]);
	RCache.set_c(str_blur_setup, 1, 1.0f, scale_X, scale_Y);
	RCache.set_c(str_ao_setup, ps_ssfx_il);
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);


	set_viewport_size(HW.pContext, w, h);
#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
	ssfx_il_parity = !ssfx_il_parity;
#endif
}
