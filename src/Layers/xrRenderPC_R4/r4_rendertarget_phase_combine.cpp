#include "stdafx.h"
#include "../xrRender/post_process_view.h"
#include "../../xrEngine/igame_persistent.h"
#include "../../xrEngine/environment.h"

#include "../xrRender/dxEnvironmentRender.h"

#ifdef __APPLE__
#include "../../xrCore/DarwinEnv.h"
extern Fvector4 ps_dev_param_8;
#endif

#define STENCIL_CULL 0

void CRenderTarget::DoAsyncScreenshot()
{
	//	Igor: screenshot will not have postprocess applied.
	//	TODO: fox that later
	if (RImplementation.m_bMakeAsyncSS)
	{
		PIX_EVENT(async_screenshot);
		HRESULT hr;

		//	HACK: unbind RT. CopyResourcess needs src and targetr to be unbound.
		//u_setrt				( Device.dwWidth,Device.dwHeight,HW.pBaseRT,NULL,NULL,HW.pBaseZB);

		//ID3DTexture2D *pTex = 0;
		//if (RImplementation.o.dx10_msaa)
		//	pTex = rt_Generic->pSurface;
		//else
		//	pTex = rt_Color->pSurface;


		//HW.pDevice->CopyResource( t_ss_async, pTex );
		ID3DTexture2D* pBuffer;
		hr = HW.m_pSwapChain->GetBuffer(0, __uuidof( ID3D10Texture2D), (LPVOID*)&pBuffer);
		// TODO: this won't work in DX11 with HDR due to texture format incompat
		#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
		xr_draw_dump::CopyResource(t_ss_async, pBuffer);
		#else
		HW.pContext->CopyResource(t_ss_async, pBuffer);
		#endif


		RImplementation.m_bMakeAsyncSS = false;
	}
}

float hclip(float v, float dim) { return 2.f * v / dim - 1.f; }

void CRenderTarget::phase_combine()
{
	PIX_EVENT_C(phase_combine, dx10_marker_combine);
	
	bool ssfx_PrevPos_Requiered = false;
	// Only geometry draws below take the scene mip bias; combine_1, SSR, fog and
	// post keep the base bias so explicit-mip reads match Windows (native port).
	const bool scene_mip_bias = !Device.m_SecondViewport.IsSVPFrame();

	//	TODO: DX10: Remove half poxel offset
	bool _menu_pp = g_pGamePersistent ? g_pGamePersistent->OnRenderPPUI_query() : false;

	u32 Offset = 0;
	Fvector2 p0, p1;

	//*** exposure-pipeline
	if (Device.m_SecondViewport.IsSVPActive())	//--#SM+#-- +SecondVP+ Fix for screen flickering
	{
		if (t_LUM_src != rt_LUM_pool[0]->pTexture)
			t_LUM_src->surface_set(rt_LUM_pool[0]->pSurface);
		if (t_LUM_dest != rt_LUM_pool[1]->pTexture)
			t_LUM_dest->surface_set(rt_LUM_pool[1]->pSurface);
	}
	else
	{
		if (t_LUM_src != rt_LUM_pool[0]->pTexture)
			t_LUM_src->surface_set(rt_LUM_pool[0]->pSurface);
		if (t_LUM_dest != rt_LUM_pool[1]->pTexture)
			t_LUM_dest->surface_set(rt_LUM_pool[1]->pSurface);
	}

	if (RImplementation.o.ssao_hdao && RImplementation.o.ssao_ultra)
	{
		if (ps_r_ssao > 0)
		{
			PROF_EVENT("PHASE_AMBIENT_OCCLUSION", PROF_CAT(Rendering));
			PIX_EVENT(phase_hdao);
			phase_hdao();
		}
	}
	else
	{
		if (RImplementation.o.ssao_opt_data)
		{
			PIX_EVENT(phase_downsamp);
			phase_downsamp();
			//phase_ssao();
		}
		else if (RImplementation.o.ssao_blur_on)
		{
			PIX_EVENT(phase_ssao);
			phase_ssao();
		}
	}

	// Save previus and current matrices
	Fvector2 m_blur_scale;
	{
		static Fmatrix m_saved_viewproj;

		if (!Device.m_SecondViewport.IsSVPFrame())
		{
			static Fvector3 saved_position;
			Position_previous.set(saved_position);
			saved_position.set(Device.vCameraPosition);

			Matrix_previous.mul(m_saved_viewproj, Device.mInvView);
			Matrix_current.set(Device.mProject);
			m_saved_viewproj.set(Device.mFullTransform);
		}
		float scale = ps_r2_mblur / 2.f;
		m_blur_scale.set(scale, -scale).div(12.f);
	}

	{
		// Disable when rendering SecondViewport
		if (!Device.m_SecondViewport.IsSVPFrame())
		{
			// Clear RT
			{
				PIX_EVENT(combine_clear_ssfx);
				FLOAT ColorRGBA[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
				HW.pContext->ClearRenderTargetView(rt_ssfx_temp->pRT, ColorRGBA);
				HW.pContext->ClearRenderTargetView(rt_ssfx_temp2->pRT, ColorRGBA);
			}

			if (RImplementation.o.ssfx_ao && ps_ssfx_ao.y > 0)
			{
				ssfx_PrevPos_Requiered = true;
				phase_ssfx_ao(); // [SSFX] - New AO Phase
			}

			if (RImplementation.o.ssfx_il && ps_ssfx_il.y > 0)
			{
				PIX_EVENT(phase_ssfx_il);
				ssfx_PrevPos_Requiered = true;
				phase_ssfx_il(); // [SSFX] - New IL Phase
			}
		}
	}

	FLOAT ColorRGBA[4] = {0.0f, 0.0f, 0.0f, 0.0f};
	// low/hi RTs
	if (!RImplementation.o.dx10_msaa)
	{
		PIX_EVENT(combine_clear_generic);
		HW.pContext->ClearRenderTargetView(rt_Generic_0->pRT, ColorRGBA);
		HW.pContext->ClearRenderTargetView(rt_Generic_1->pRT, ColorRGBA);
		u_setrt(rt_Generic_0, rt_Generic_1, 0, get_scene_zb());
	}
	else
	{
		PIX_EVENT(combine_clear_generic_msaa);
		HW.pContext->ClearRenderTargetView(rt_Generic_0_r->pRT, ColorRGBA);
		HW.pContext->ClearRenderTargetView(rt_Generic_1_r->pRT, ColorRGBA);
		u_setrt(rt_Generic_0_r, rt_Generic_1_r, 0, RImplementation.Target->rt_MSAADepth->pZRT);
	}
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	BOOL split_the_scene_to_minimize_wait = FALSE;
	if (ps_r2_ls_flags.test(R2FLAG_EXP_SPLIT_SCENE)) split_the_scene_to_minimize_wait = TRUE;

	// draw skybox
	if (1)
	{
		PIX_EVENT(combine_sky);
		//	Moved to shader!
		//RCache.set_ColorWriteEnable					();
		//	Moved to shader!
		//RCache.set_Z(FALSE);
		SceneMipBiasScope bias(scene_mip_bias);
		g_pGamePersistent->Environment().RenderSky();

		//	Igor: Render clouds before compine without Z-test
		//	to avoid siluets. HOwever, it's a bit slower process.
		g_pGamePersistent->Environment().RenderClouds();

		//	Moved to shader!
		//RCache.set_Z(TRUE);
	}

	// 
	//if (RImplementation.o.bug)	{
	RCache.set_Stencil(TRUE, D3DCMP_LESSEQUAL, 0x01, 0xff, 0x00); // stencil should be >= 1
	if (RImplementation.o.nvstencil)
	{
		u_stencil_optimize(CRenderTarget::SO_Combine);
		RCache.set_ColorWriteEnable();
	}
	//}

	// calc m-blur matrices
	/*Fmatrix m_previous, m_current;
	Fvector2 m_blur_scale;
	{
		static Fmatrix m_saved_viewproj;

		// (new-camera) -> (world) -> (old_viewproj)
		m_previous.mul(m_saved_viewproj, Device.mInvView);
		m_current.set(Device.mProject);
		m_saved_viewproj.set(Device.mFullTransform);
		float scale = ps_r2_mblur / 2.f;
		m_blur_scale.set(scale, -scale).div(12.f);
	}*/

	// Draw full-screen quad textured with our scene image
	if (!_menu_pp)
	{
		PIX_EVENT_C(combine_1, dx10_marker_combine);
		// Compute params
		CEnvDescriptorMixer& envdesc = *g_pGamePersistent->Environment().CurrentEnv;
		const float minamb = 0.001f;
		Fvector4 ambclr = {
			_max(envdesc.ambient.x * 2, minamb), _max(envdesc.ambient.y * 2, minamb),
			_max(envdesc.ambient.z * 2, minamb), 0
		};
		ambclr.mul(ps_r2_sun_lumscale_amb + g_pGamePersistent->nv_shader_data.lum_factor);

		//.		Fvector4	envclr			= { envdesc.sky_color.x*2+EPS,	envdesc.sky_color.y*2+EPS,	envdesc.sky_color.z*2+EPS,	envdesc.weight					};
		Fvector4 envclr = {
			envdesc.hemi_color.x * 2 + EPS, envdesc.hemi_color.y * 2 + EPS, envdesc.hemi_color.z * 2 + EPS,
			envdesc.weight
		};

		Fvector4 fogclr = { envdesc.fog_color.x, envdesc.fog_color.y, envdesc.fog_color.z, 0 };
		envclr.x *= 2 * ps_r2_sun_lumscale_hemi;
		envclr.y *= 2 * ps_r2_sun_lumscale_hemi;
		envclr.z *= 2 * ps_r2_sun_lumscale_hemi;
		Fvector4 sunclr, sundir;

		float fSSAONoise = 2.0f;
		fSSAONoise *= tan(deg2rad(67.5f / 2.0f));
		fSSAONoise /= tan(deg2rad(Device.fFOV / 2.0f));

		float fSSAOKernelSize = 150.0f;
		fSSAOKernelSize *= tan(deg2rad(67.5f / 2.0f));
		fSSAOKernelSize /= tan(deg2rad(Device.fFOV / 2.0f));


		// sun-params
		{
			light* fuckingsun = (light*)RImplementation.Lights.sun_adapted._get();
			Fvector L_dir, L_clr;
			float L_spec;
			L_clr.set(fuckingsun->color.r, fuckingsun->color.g, fuckingsun->color.b);
			L_spec = u_diffuse2s(L_clr);
			Device.mView.transform_dir(L_dir, fuckingsun->direction);
			L_dir.normalize();

			sunclr.set(L_clr.x, L_clr.y, L_clr.z, L_spec);
			sundir.set(L_dir.x, L_dir.y, L_dir.z, 0);
		}

		/*
		// Fill VB
		//float	_w					= float(Device.dwWidth);
		//float	_h					= float(Device.dwHeight);
		//p0.set						(.5f/_w, .5f/_h);
		//p1.set						((_w+.5f)/_w, (_h+.5f)/_h );
		//p0.set						(.5f/_w, .5f/_h);
		//p1.set						((_w+.5f)/_w, (_h+.5f)/_h );

		// Fill vertex buffer
		Fvector4* pv				= (Fvector4*)	RCache.Vertex.Lock	(4,g_combine_VP->vb_stride,Offset);
		//pv->set						(hclip(EPS,		_w),	hclip(_h+EPS,	_h),	p0.x, p1.y);	pv++;
		//pv->set						(hclip(EPS,		_w),	hclip(EPS,		_h),	p0.x, p0.y);	pv++;
		//pv->set						(hclip(_w+EPS,	_w),	hclip(_h+EPS,	_h),	p1.x, p1.y);	pv++;
		//pv->set						(hclip(_w+EPS,	_w),	hclip(EPS,		_h),	p1.x, p0.y);	pv++;
		pv->set						(-1,	1,	0, 1);	pv++;
		pv->set						(-1,	-1,	0, 0);	pv++;
		pv->set						(1,		1,	1, 1);	pv++;
		pv->set						(1,		-1,	1, 0);	pv++;
		RCache.Vertex.Unlock		(4,g_combine_VP->vb_stride);
		*/

		// Fill VB
		float scale_X = float(dwSceneWidth) / float(TEX_jitter);
		float scale_Y = float(dwSceneHeight) / float(TEX_jitter);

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

		dxEnvDescriptorMixerRender& envdescren = *(dxEnvDescriptorMixerRender*)(&*envdesc.m_pDescriptorMixer);

		// Setup textures
		ID3DBaseTexture* e0 = _menu_pp ? 0 : envdescren.sky_r_textures_env[0].second->surface_get();
		ID3DBaseTexture* e1 = _menu_pp ? 0 : envdescren.sky_r_textures_env[1].second->surface_get();
		t_envmap_0->surface_set(e0);
		_RELEASE(e0);
		t_envmap_1->surface_set(e1);
		_RELEASE(e1);

		// Draw
		RCache.set_Element(s_combine->E[0]);
		//RCache.set_Geometry			(g_combine_VP		);
		RCache.set_Geometry(g_combine);

		static const shared_str str_m_v2w("m_v2w");
		static const shared_str str_L_ambient("L_ambient");
		static const shared_str str_Ldynamic_color("Ldynamic_color");
		static const shared_str str_Ldynamic_dir("Ldynamic_dir");
		static const shared_str str_env_color("env_color");
		static const shared_str str_fog_color("fog_color");
		static const shared_str str_ssao_noise_tile_factor("ssao_noise_tile_factor");
		static const shared_str str_ssao_kernel_size("ssao_kernel_size");

		RCache.set_c(str_m_v2w, Device.mInvView);
		RCache.set_c(str_L_ambient, ambclr);

		RCache.set_c(str_Ldynamic_color, sunclr);
		RCache.set_c(str_Ldynamic_dir, sundir);

		RCache.set_c(str_env_color, envclr);
		RCache.set_c(str_fog_color, fogclr);

		RCache.set_c(str_ssao_noise_tile_factor, fSSAONoise);
		RCache.set_c(str_ssao_kernel_size, fSSAOKernelSize);

		if (!RImplementation.o.dx10_msaa)
			RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
		else
		{
			RCache.set_Stencil(TRUE, D3DCMP_EQUAL, 0x01, 0x81, 0);
			RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
			if (RImplementation.o.dx10_msaa_opt)
			{
				RCache.set_Element(s_combine_msaa[0]->E[0]);
				RCache.set_Stencil(TRUE, D3DCMP_EQUAL, 0x81, 0x81, 0);
				RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
			}
			else
			{
				for (u32 i = 0; i < RImplementation.o.dx10_msaa_samples; ++i)
				{
					RCache.set_Element(s_combine_msaa[i]->E[0]);
					StateManager.SetSampleMask(u32(1) << i);
					RCache.set_Stencil(TRUE, D3DCMP_EQUAL, 0x81, 0x81, 0);
					RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
				}
				StateManager.SetSampleMask(0xffffffff);
			}
			RCache.set_Stencil(FALSE, D3DCMP_EQUAL, 0x01, 0xff, 0);
		}
	}

	//Copy previous rt
	{
		PIX_EVENT(copy_generic_temp);
		if (!RImplementation.o.dx10_msaa)
			#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
			xr_draw_dump::CopyResource(rt_Generic_temp->pTexture->surface_get_ref().get(), rt_Generic_0->pTexture->surface_get_ref().get());
			#else
			HW.pContext->CopyResource(rt_Generic_temp->pTexture->surface_get_ref().get(), rt_Generic_0->pTexture->surface_get_ref().get());
			#endif
		else
			#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
			xr_draw_dump::CopyResource(rt_Generic_temp->pTexture->surface_get_ref().get(), rt_Generic_0_r->pTexture->surface_get_ref().get());
			#else
			HW.pContext->CopyResource(rt_Generic_temp->pTexture->surface_get_ref().get(), rt_Generic_0_r->pTexture->surface_get_ref().get());
			#endif
	}

	if (RImplementation.o.ssfx_ssr && !Device.m_SecondViewport.IsSVPFrame())
	{
		PIX_EVENT(phase_ssfx_ssr);
		ssfx_PrevPos_Requiered = true;
		phase_ssfx_ssr(); // [SSFX] - New SSR Phase
	}

	// [SSFX] - Water SSR rendering
	if (RImplementation.o.ssfx_water && !Device.m_SecondViewport.IsSVPFrame())
	{
		PIX_EVENT(phase_ssfx_water);
		FLOAT ColorRGBA[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
		HW.pContext->ClearRenderTargetView(rt_ssfx_temp->pRT, ColorRGBA);
		// Without water on screen nothing samples the reflections, and the blur of a black buffer is the
		// clear above, which the 3DSS scope mask needs.
		const bool water_visible = !RImplementation.GMBase.RGraph.mapWater.empty();
		if (water_visible)
		{
			// The SSR pass blends with the last frame. Do not blend with one from before the water was hidden.
			if (!ssfx_water_history)
				HW.pContext->ClearRenderTargetView(rt_ssfx_water->pRT, ColorRGBA);
			HW.pContext->ClearRenderTargetView(rt_ssfx_temp2->pRT, ColorRGBA);

			if (!RImplementation.o.dx10_msaa)
				u_setrt(rt_ssfx_temp, 0, 0, 0);
			else
				u_setrt(rt_ssfx_temp, 0, 0, 0);

			float w = float(get_scene_width());
			float h = float(get_scene_height());

			// Render Scale
			set_viewport_size(HW.pContext, w / ps_ssfx_water.x, h / ps_ssfx_water.x);

			// Render Water SSR
			RCache.set_xform_world(Fidentity);
			RImplementation.GMBase.r_dsgraph_render_water_ssr();

			// Restore Viewport
			set_viewport_size(HW.pContext, w, h);

			// Save Frame
			#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
			xr_draw_dump::CopyResource(rt_ssfx_water->pTexture->surface_get_ref().get(), rt_ssfx_temp->pTexture->surface_get_ref().get());
			#else
			HW.pContext->CopyResource(rt_ssfx_water->pTexture->surface_get_ref().get(), rt_ssfx_temp->pTexture->surface_get_ref().get());
			#endif

			// Water SSR Blur
			{
				PIX_EVENT(phase_ssfx_water_blur);
				phase_ssfx_water_blur();
			}
		}
		ssfx_water_history = water_visible;

		// Water waves. Glossy Puddles particles also sample them, so they always run.
		{
			PIX_EVENT(phase_ssfx_water_waves);
			phase_ssfx_water_waves();
		}

		// SSS24 rain ripples. Only the water samples them. The simulation keeps running in rain, so the
		// ripples are already there when the water comes into view.
		if (RImplementation.o.ssfx_rain_ripples &&
			(water_visible || g_pGamePersistent->Environment().CurrentEnv->rain_density > 0.f))
		{
			PIX_EVENT(phase_ssfx_rain_ripples);
			phase_ssfx_rain_ripples();
		}
	}

	if (!RImplementation.o.dx10_msaa)
		u_setrt(rt_Generic_0, 0, 0, get_scene_zb());
	else
		u_setrt(rt_Generic_0_r, 0, 0, rt_MSAADepth->pZRT);

	// Final water rendering ( All the code above can be omitted if the Water module isn't installed )
	{
		PIX_EVENT(render_water);
		RCache.set_xform_world(Fidentity);
		SceneMipBiasScope bias(scene_mip_bias);
		RImplementation.GMBase.r_dsgraph_render_water();
	}
	{
		if (RImplementation.o.ssfx_rain)
		{
			{
				PIX_EVENT(phase_ssfx_rain);
				phase_ssfx_rain(); // Render a small color buffer to do the refraction and more
			}

			if (!RImplementation.o.dx10_msaa)
				u_setrt(rt_Generic_0, 0, rt_ssfx_motion_vectors, get_scene_zb());
			else
				u_setrt(rt_Generic_0_r, 0, rt_ssfx_motion_vectors, rt_MSAADepth->pZRT);
		}

		PIX_EVENT(render_last);
		SceneMipBiasScope bias(scene_mip_bias);
		g_pGamePersistent->Environment().RenderLast(); // rain/thunder-bolts
	}

	/*if (ssfx_PrevPos_Requiered)
		HW.pContext->CopyResource(rt_ssfx_prevPos->pTexture->surface_get(), rt_Position->pTexture->surface_get());*/

#ifdef __APPLE__
	temporal_plan_phase(r4_temporal::Phase::WorldHoldouts);
	CTexture* reactive_snapshot = temporal_prepare_reactive();
#endif
	// Update rt_Generic_temp ( rain and water )
	if (RImplementation.o.ssfx_glass)
	{
		PIX_EVENT(copy_glass);
		if (!RImplementation.o.dx10_msaa)
			#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
			xr_draw_dump::CopyResource(rt_Generic_temp->pTexture->surface_get_ref().get(), rt_Generic_0->pTexture->surface_get_ref().get());
			#else
			HW.pContext->CopyResource(rt_Generic_temp->pTexture->surface_get_ref().get(), rt_Generic_0->pTexture->surface_get_ref().get());
			#endif
		else
			#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
			xr_draw_dump::CopyResource(rt_Generic_temp->pTexture->surface_get_ref().get(), rt_Generic_0_r->pTexture->surface_get_ref().get());
			#else
			HW.pContext->CopyResource(rt_Generic_temp->pTexture->surface_get_ref().get(), rt_Generic_0_r->pTexture->surface_get_ref().get());
			#endif
	}

	// Forward rendering
	{
		PIX_EVENT(Forward_rendering);

		//--DSR-- HeatVision_start
		if (!RImplementation.o.dx10_msaa)
			u_setrt(rt_Generic_0, rt_Heat, rt_ssfx_motion_vectors, get_scene_zb()); // LDR RT
		else
			u_setrt(rt_Generic_0_r, rt_Heat, rt_ssfx_motion_vectors, RImplementation.Target->rt_MSAADepth->pZRT); // LDR RT
		//--DSR-- HeatVision_end

		RCache.set_CullMode(CULL_CCW);
		RCache.set_Stencil(FALSE);
		RCache.set_ColorWriteEnable();
		//	TODO: DX10: CHeck this!
		//g_pGamePersistent->Environment().RenderClouds	();
		{
			SceneMipBiasScope bias(scene_mip_bias);
			RImplementation.render_forward();
		}
#ifdef __APPLE__
		if (reactive_snapshot)
			temporal_build_reactive(*reactive_snapshot);
#endif
		if (g_pGamePersistent) g_pGamePersistent->OnRenderPPUI_main(); // PP-UI
	}

	//	Igor: for volumetric lights
	//	combine light volume here
	if (RImplementation.o.ssfx_volumetric)
	{
		if (m_bHasActiveVolumetric || m_bHasActiveVolumetric_spot)
        {
#ifdef __APPLE__
            temporal_plan_phase(r4_temporal::Phase::WorldHoldouts);
#endif
            phase_combine_volumetric();
        }
	}
	else
	{
		if (m_bHasActiveVolumetric)
        {
#ifdef __APPLE__
            temporal_plan_phase(r4_temporal::Phase::WorldHoldouts);
#endif
            phase_combine_volumetric();
        }
	}

	// Perform blooming filter and distortion if needed
	RCache.set_Stencil(FALSE);

	if (RImplementation.o.dx10_msaa)
	{
		PIX_EVENT(resolve_msaa);
		// we need to resolve rt_Generic_1 into rt_Generic_1_r
		#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
		xr_draw_dump::ResolveSubresource(rt_Generic_1->pTexture->surface_get_ref().get(), 0,
		                                rt_Generic_1_r->pTexture->surface_get_ref().get(), 0, DXGI_FORMAT_R8G8B8A8_UNORM);
		#else
		HW.pContext->ResolveSubresource(rt_Generic_1->pTexture->surface_get_ref().get(), 0,
		                                rt_Generic_1_r->pTexture->surface_get_ref().get(), 0, DXGI_FORMAT_R8G8B8A8_UNORM);
		#endif
		#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
		xr_draw_dump::ResolveSubresource(rt_Generic_0->pTexture->surface_get_ref().get(), 0,
		                                rt_Generic_0_r->pTexture->surface_get_ref().get(), 0, DXGI_FORMAT_R8G8B8A8_UNORM);
		#else
		HW.pContext->ResolveSubresource(rt_Generic_0->pTexture->surface_get_ref().get(), 0,
		                                rt_Generic_0_r->pTexture->surface_get_ref().get(), 0, DXGI_FORMAT_R8G8B8A8_UNORM);
		#endif
	}

	const bool motion_blur = RImplementation.o.ssfx_motionblur && ps_ssfx_motionblur.y > 0;
#ifdef __APPLE__
	const bool temporal_post_planned = temporal_post_ready();
	temporal_plan_phase(r4_temporal::Phase::WorldHoldouts);
#else
	const bool temporal_post_planned = false;
#endif

	// Adapt exposure from the same scene bloom-high buffer as Step 5.
	phase_bloom();

	// Distortion filter
	BOOL bDistort = RImplementation.o.distortion_enabled; // This can be modified
	{
		if ((
			0 == RImplementation.GMBase.RGraph.mapStaticSorted.Distort.size() &&
			0 == RImplementation.GMBase.RGraph.mapDynamicSorted.Distort.size() &&
			0 == RImplementation.GMBase.RGraph.mapHUDSorted.Distort.size()
			) && !_menu_pp
		)
			bDistort = FALSE;
		if (bDistort)
		{
			PIX_EVENT(render_distort_objects);
			FLOAT ColorRGBA[4] = {127.0f / 255.0f, 127.0f / 255.0f, 0.0f, 127.0f / 255.0f};
			if (!RImplementation.o.dx10_msaa)
			{
#ifdef __APPLE__
				if (temporal_post_planned)
					temporal_plan_check(r4_temporal::Phase::WorldHoldouts, r4_temporal::Resource::DistortionScene, temporal.distortionScene, rt_Generic_1->fmt);
				const ref_rt& distort_rt = temporal_post_planned ? temporal.distortionScene : rt_Generic_1;
#else
				const ref_rt& distort_rt = rt_Generic_1;
#endif
				u_setrt(distort_rt, 0, 0, get_scene_zb()); // Now RT is a distortion mask
				HW.pContext->ClearRenderTargetView(distort_rt->pRT, ColorRGBA);
			}
			else
			{
				u_setrt(rt_Generic_1_r, 0, 0, RImplementation.Target->rt_MSAADepth->pZRT);
				// Now RT is a distortion mask
				HW.pContext->ClearRenderTargetView(rt_Generic_1_r->pRT, ColorRGBA);
			}
			RCache.set_CullMode(CULL_CCW);
			RCache.set_Stencil(FALSE);
			RCache.set_ColorWriteEnable();
			SceneMipBiasScope bias(scene_mip_bias);
			RImplementation.GMBase.r_dsgraph_render_distort();
			if (g_pGamePersistent) g_pGamePersistent->OnRenderPPUI_PP(); // PP-UI
		}
	}
	RCache.set_Stencil(FALSE);

	bool temporal_frame = false;
	bool sunshafts_applied = false;
	bool fog_extracted = false;

	if (temporal_post_planned)
	{
#ifdef __APPLE__
		if (!_menu_pp && (ps_sunshafts_mode == R2SS_SCREEN_SPACE || ps_sunshafts_mode == R2SS_COMBINE_SUNSHAFTS))
		{
			PIX_EVENT(phase_sunshafts);
			sunshafts_applied = phase_sunshafts(false);
		}
		if (RImplementation.o.ssfx_fog && ps_ssfx_fog_scattering > 0)
		{
			PIX_EVENT(phase_ssfx_fog_extract);
			fog_extracted = phase_ssfx_fog_extract();
		}
		if (scope_3D_fake_enabled)
		{
			// Fallback for any scene-phase iScopeLense==3 shader kept out of P9.
			phase_3DSSReticle();
		}
		{
			PIX_EVENT_C(temporal_upscale, dx10_marker_post);
			temporal_frame = temporal_upscale();
		}
		if (!temporal_frame)
		{
			// Single-frame scaler rejection fallback: restore legacy scene-domain contracts cleanly.
			if (bDistort && temporal.distortionScene && rt_Generic_1)
			{
				u_setrt(dwSceneWidth, dwSceneHeight, nullptr, nullptr, nullptr, nullptr);
				RCache.invalidate_texture_bindings(rt_Generic_1->pTexture._get());
				RCache.invalidate_texture_bindings(temporal.distortionScene->pTexture._get());
				xr_draw_dump::CopyResource(rt_Generic_1->pSurface, temporal.distortionScene->pSurface);
			}
		}
#endif
	}

	if (!temporal_frame)
	{
		if (!sunshafts_applied && !_menu_pp && (ps_sunshafts_mode == R2SS_SCREEN_SPACE || ps_sunshafts_mode == R2SS_COMBINE_SUNSHAFTS))
		{
			PIX_EVENT(phase_sunshafts);
			phase_sunshafts();
		}
		if (RImplementation.o.ssfx_fog && ps_ssfx_fog_scattering > 0)
		{
			PIX_EVENT(phase_ssfx_fog_scattering);
			phase_ssfx_fog_scattering();
		}
		if (motion_blur)
		{
			PIX_EVENT(phase_ssfx_motion_blur);
			phase_ssfx_motion_blur();
		}
		if (scope_3D_fake_enabled && !temporal_post_planned)
		{
			PIX_EVENT(phase_3DSSReticle);
			phase_3DSSReticle();
		}
#ifdef __APPLE__
		if (!Device.m_SecondViewport.IsSVPFrame())
			temporal_compose_late(false, rt_Generic_0);
#endif
		if (!Device.m_SecondViewport.IsSVPFrame())
		{
			PIX_EVENT(phase_blur);
			phase_blur();
		}
		if (RImplementation.o.ssfx_bloom)
		{
			if (!Device.m_SecondViewport.IsSVPFrame())
				phase_ssfx_bloom();
			else
				HW.pContext->ClearRenderTargetView(rt_ssfx_bloom1->pRT, ColorRGBA);
		}
		else
		{
			PIX_EVENT(phase_pp_bloom);
			phase_pp_bloom();
		}
		if (ps_r2_ls_flags.test(R2FLAG_DOF)) { PIX_EVENT(phase_dof); phase_dof(); }
		{ PIX_EVENT(phase_lut); phase_lut(); }
		if (ps_r2_mask_control.x > 0)
		{
			{ PIX_EVENT(phase_gasmask_dudv); phase_gasmask_dudv(); }
			if (ps_r2_drops_control.x > 0) { PIX_EVENT(phase_gasmask_drops); phase_gasmask_drops(); }
		}
		if (ps_r2_nightvision > 0) { PIX_EVENT(phase_nightvision); phase_nightvision(); }
		if (ps_r2_heatvision > 0) { PIX_EVENT(phase_heatvision); phase_heatvision(); }
		if (scope_fake_enabled) { PIX_EVENT(phase_fakescope); phase_fakescope(); }
		if (ps_smaa_quality)
		{
			PIX_EVENT(SMAA);
			phase_smaa();
			RCache.set_Stencil(FALSE);
		}
		if (RImplementation.o.ssfx_taa && ps_ssfx_taa.x > 0
#ifdef __APPLE__
			&& temporal.jitterFrame != Device.dwFrame && !Device.m_SecondViewport.IsSVPFrame()
#endif
			)
		{
			ssfx_PrevPos_Requiered = true;
			PIX_EVENT(phase_ssfx_taa);
			phase_ssfx_taa();
		}
		if (ssfx_PrevPos_Requiered)
		{
			PIX_EVENT(copy_prev_pos);
#if defined(__APPLE__) && !defined(_EDITOR) && RENDER == R_R4
			xr_draw_dump::CopyResource(rt_ssfx_prevPos->pTexture->surface_get_ref().get(), rt_Position->pTexture->surface_get_ref().get());
#else
			HW.pContext->CopyResource(rt_ssfx_prevPos->pTexture->surface_get_ref().get(), rt_Position->pTexture->surface_get_ref().get());
#endif
		}
	}
#ifdef __APPLE__
	if (temporal_frame)
	{
		if (ssfx_PrevPos_Requiered)
		{
			PIX_EVENT(copy_prev_pos);
			xr_draw_dump::CopyResource(rt_ssfx_prevPos->pTexture->surface_get_ref().get(), rt_Position->pTexture->surface_get_ref().get());
		}

		temporal.outputPost = true;
		temporal.lateExcludeActive = false;

		temporal_plan_phase(r4_temporal::Phase::OutputAuxiliaries);
		const bool need_output_aux = fog_extracted || motion_blur;
		const bool need_late_depth = !RImplementation.GMBase.RGraph.temporalHUD.empty(Device.dwFrame) || scope_fake_enabled;
		temporal_build_aux(need_output_aux, need_late_depth, motion_blur);
		temporal.sharpened = false;
		temporal.currentPostScene = temporal.sceneOutput;
		if (!fog_extracted)
		{
			temporal_plan_phase(r4_temporal::Phase::TemporalSharpen);
			temporal_sharpen_scene();
		}

		{
			PIX_EVENT_C(P7_WorldComposite, dx10_marker_post);
			temporal_timing_mark(0);
			temporal_plan_phase(r4_temporal::Phase::WorldComposite);
			temporal_composite_world(false, fog_extracted, true);
		}

		{
			PIX_EVENT_C(P8_WorldMotionBlur, dx10_marker_post);
			temporal_timing_mark(1);
			temporal_plan_phase(r4_temporal::Phase::WorldMotionBlur);
			if (motion_blur && temporal_prepare_world_motion())
			{
				const ref_rt dst = temporal_other_color(temporal.currentPostScene);
				temporal_plan_check(r4_temporal::Phase::WorldMotionBlur, r4_temporal::Resource::OutputBlurredWorld,
					dst, temporal.sceneOutput->fmt);
				RCache.invalidate_texture_bindings(dst->pTexture._get());
				temporal.currentPostColor = dst;
				phase_ssfx_motion_blur();
				temporal.currentPostScene = dst;
			}
		}

		{
			PIX_EVENT_C(P9_LateOptics, dx10_marker_post);
			temporal_timing_mark(2);
			temporal_plan_phase(r4_temporal::Phase::LateOptics);
			if (bDistort)
				temporal_compose_distortion();
			temporal_plan_check(r4_temporal::Phase::LateOptics, r4_temporal::Resource::OutputComposedColor,
				temporal.currentPostScene, rt_Generic_0->fmt);
			temporal_compose_late(true, temporal.currentPostScene);
			if (scope_fake_enabled)
				phase_fakescope();
		}

		{
			PIX_EVENT_C(P10_PostPyramids, dx10_marker_post);
			temporal_timing_mark(3);
			temporal_plan_phase(r4_temporal::Phase::PostPyramids);
			const bool needs_blur = !RImplementation.o.ssfx_bloom || ps_r2_ls_flags.test(R2FLAG_DOF) ||
				ps_r2_nightvision > 0 || ps_r2_heatvision > 0 || ps_dev_param_8.x >= 1.f;
			if (needs_blur)
				phase_blur();
			if (RImplementation.o.dx11_hdr10 && ps_r4_hdr10_bloom_on && temporal_ensure_hdr_bloom())
				phase_hdr10_bloom(&temporal.currentPostScene, &temporal.hdrBloomSource);
			if (RImplementation.o.dx11_hdr10 && ps_r4_hdr10_flare_on && temporal_ensure_hdr_flare())
				phase_hdr10_lens_flare(&temporal.currentPostScene, &temporal.hdrFlareSource);
			if (RImplementation.o.ssfx_bloom)
				phase_ssfx_bloom();
			else
				phase_pp_bloom();
		}

		{
			PIX_EVENT_C(P11_PresentationEffects, dx10_marker_post);
			temporal_timing_mark(4);
			temporal_plan_phase(r4_temporal::Phase::PresentationEffects);
			temporal_plan_check(r4_temporal::Phase::PresentationEffects, r4_temporal::Resource::PresentationScratch,
				temporal_other_color(temporal.currentPostScene), rt_Generic_0->fmt);
			set_viewport_size(HW.pContext, float(Device.dwWidth), float(Device.dwHeight));
			auto run_p11_step = [&](bool preserve_excluded, auto&& fn)
			{
				const ref_rt pre_buf = temporal.currentPostScene;
				const ref_rt dst_buf = temporal_other_color(pre_buf);
				const ref_rt aux_buf = temporal_other_color(pre_buf, dst_buf);
				RCache.invalidate_texture_bindings(dst_buf->pTexture._get());
				RCache.invalidate_texture_bindings(aux_buf->pTexture._get());
				temporal.currentPostColor = dst_buf;
				temporal.currentPostScratch = aux_buf;
				fn();
				if (preserve_excluded && temporal.lateExcludeActive)
				{
					temporal_restore_excluded(pre_buf, aux_buf);
					temporal.currentPostScene = aux_buf;
				}
				else
					temporal.currentPostScene = dst_buf;
			};

			if (ps_r2_ls_flags.test(R2FLAG_DOF))
				run_p11_step(true, [&] { PIX_EVENT(phase_dof); phase_dof(); });
			run_p11_step(false, [&] { PIX_EVENT(phase_lut); phase_lut(); });
			if (ps_r2_mask_control.x > 0)
			{
				run_p11_step(false, [&] { phase_gasmask_dudv(); });
				if (ps_r2_drops_control.x > 0)
					run_p11_step(false, [&] { phase_gasmask_drops(); });
			}
			if (ps_r2_nightvision > 0)
				run_p11_step(false, [&] { phase_nightvision(); });
			if (ps_r2_heatvision > 0)
				run_p11_step(true, [&] { phase_heatvision(); });

			if (temporal.lateExcludeActive)
			{
				temporal_mask_bloom_excluded(rt_Bloom_1);
				if (RImplementation.o.ssfx_bloom)
					temporal_mask_bloom_excluded(rt_ssfx_bloom1);
				else
					temporal_mask_bloom_excluded(rt_pp_bloom);
			}
		}
	}
#endif

	// PP enabled ?
	//	Render to RT texture to be able to copy RT even in windowed mode.
	BOOL PP_Complex = u_need_PP() | (BOOL)RImplementation.m_bMakeAsyncSS;
	if (_menu_pp) PP_Complex = FALSE;

	// HOLGER - HACK
	PP_Complex = TRUE;

    PostProcessView post(*this);
#ifdef __APPLE__
	const ref_rt temporal_grade_target = temporal_frame ? temporal_other_color(temporal.currentPostScene) : ref_rt();
#endif
	// Combine everything + perform AA
#ifdef __APPLE__
	if (temporal_frame)
	{
		RCache.invalidate_texture_bindings(temporal_grade_target->pTexture._get());
		temporal_plan_check(r4_temporal::Phase::PresentationEffects, r4_temporal::Resource::FinalSceneColor,
			temporal_grade_target, rt_Generic_0->fmt);
		u_setrt(Device.dwWidth, Device.dwHeight, temporal_grade_target->pRT, nullptr, nullptr, nullptr);
		discard_rt(temporal_grade_target);
		set_viewport_size(HW.pContext, float(Device.dwWidth), float(Device.dwHeight));
	}
	else
#endif
	if (RImplementation.o.dx10_msaa)
	{
		if (PP_Complex) u_setrt(rt_Generic, 0, 0, get_scene_zb()); // LDR RT
		else u_setrt(Device.dwWidth, Device.dwHeight, HW.pBaseRT,NULL,NULL, HW.pBaseZB);
	}
	else
	{
		if (PP_Complex) u_setrt(post.color, 0, 0, get_scene_zb()); // LDR RT
		else u_setrt(Device.dwWidth, Device.dwHeight, HW.pBaseRT,NULL,NULL, HW.pBaseZB);
	}
	set_viewport_size(HW.pContext, float(get_post_width()), float(get_post_height()));
	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	if (1)
	{
		PIX_EVENT_C(combine_2, dx10_marker_combine);
		struct v_aa
		{
			Fvector4 p;
			Fvector2 uv0;
			Fvector2 uv1;
			Fvector2 uv2;
			Fvector2 uv3;
			Fvector2 uv4;
			Fvector4 uv5;
			Fvector4 uv6;
		};

		float _w = float(PP_Complex ? get_post_width() : Device.dwWidth);
		float _h = float(PP_Complex ? get_post_height() : Device.dwHeight);
		float ddw = 1.f / _w;
		float ddh = 1.f / _h;
		// stub_notransform_aa_AA shifts raster positions by half a pixel. Match that
		// shift in UV so combine_2 integer loads address texel centers.
		p0.set(.5f * ddw, .5f * ddh);
		p1.set(1.f + p0.x, 1.f + p0.y);

		// Fill vertex buffer
		v_aa* pv = (v_aa*)RCache.Vertex.Lock(4, g_aa_AA->vb_stride, Offset);
		pv->p.set(EPS, float(_h + EPS), EPS, 1.f);
		pv->uv0.set(p0.x, p1.y);
		pv->uv1.set(p0.x - ddw, p1.y - ddh);
		pv->uv2.set(p0.x + ddw, p1.y + ddh);
		pv->uv3.set(p0.x + ddw, p1.y - ddh);
		pv->uv4.set(p0.x - ddw, p1.y + ddh);
		pv->uv5.set(p0.x - ddw, p1.y, p1.y, p0.x + ddw);
		pv->uv6.set(p0.x, p1.y - ddh, p1.y + ddh, p0.x);
		pv++;
		pv->p.set(EPS, EPS, EPS, 1.f);
		pv->uv0.set(p0.x, p0.y);
		pv->uv1.set(p0.x - ddw, p0.y - ddh);
		pv->uv2.set(p0.x + ddw, p0.y + ddh);
		pv->uv3.set(p0.x + ddw, p0.y - ddh);
		pv->uv4.set(p0.x - ddw, p0.y + ddh);
		pv->uv5.set(p0.x - ddw, p0.y, p0.y, p0.x + ddw);
		pv->uv6.set(p0.x, p0.y - ddh, p0.y + ddh, p0.x);
		pv++;
		pv->p.set(float(_w + EPS), float(_h + EPS), EPS, 1.f);
		pv->uv0.set(p1.x, p1.y);
		pv->uv1.set(p1.x - ddw, p1.y - ddh);
		pv->uv2.set(p1.x + ddw, p1.y + ddh);
		pv->uv3.set(p1.x + ddw, p1.y - ddh);
		pv->uv4.set(p1.x - ddw, p1.y + ddh);
		pv->uv5.set(p1.x - ddw, p1.y, p1.y, p1.x + ddw);
		pv->uv6.set(p1.x, p1.y - ddh, p1.y + ddh, p1.x);
		pv++;
		pv->p.set(float(_w + EPS), EPS, EPS, 1.f);
		pv->uv0.set(p1.x, p0.y);
		pv->uv1.set(p1.x - ddw, p0.y - ddh);
		pv->uv2.set(p1.x + ddw, p0.y + ddh);
		pv->uv3.set(p1.x + ddw, p0.y - ddh);
		pv->uv4.set(p1.x - ddw, p0.y + ddh);
		pv->uv5.set(p1.x - ddw, p0.y, p0.y, p1.x + ddw);
		pv->uv6.set(p1.x, p0.y - ddh, p0.y + ddh, p1.x);
		pv++;
		RCache.Vertex.Unlock(4, g_aa_AA->vb_stride);

		// Draw COLOR
		if (temporal_frame)
			post.set_element(&*s_combine->E[2]);
		else if (!RImplementation.o.dx10_msaa)
		{
			if (ps_r2_ls_flags.test(R2FLAG_AA)) post.set_element(&*s_combine->E[bDistort ? 3 : 1]);
			else post.set_element(&*s_combine->E[bDistort ? 4 : 2]);
		}
		else
		{
			if (ps_r2_ls_flags.test(R2FLAG_AA)) post.set_element(&*s_combine_msaa[0]->E[bDistort ? 3 : 1]);
			else post.set_element(&*s_combine_msaa[0]->E[bDistort ? 4 : 2]);
		}
		static const shared_str str_e_barrier("e_barrier");
		static const shared_str str_e_weights("e_weights");
		static const shared_str str_e_kernel("e_kernel");
		static const shared_str str_m_current("m_current");
		static const shared_str str_m_previous("m_previous");
		static const shared_str str_m_blur("m_blur");
		static const shared_str str_mask_control("mask_control");
		static const shared_str str_tnmp_a("tnmp_a");
		static const shared_str str_tnmp_b("tnmp_b");
		static const shared_str str_tnmp_c("tnmp_c");
		static const shared_str str_tnmp_d("tnmp_d");
		static const shared_str str_tnmp_e("tnmp_e");
		static const shared_str str_tnmp_f("tnmp_f");
		static const shared_str str_tnmp_w("tnmp_w");
		static const shared_str str_tnmp_exposure("tnmp_exposure");
		static const shared_str str_tnmp_gamma("tnmp_gamma");
		static const shared_str str_tnmp_onoff("tnmp_onoff");

		RCache.set_c(str_e_barrier, ps_r2_aa_barier.x, ps_r2_aa_barier.y, ps_r2_aa_barier.z, 0);
		RCache.set_c(str_e_weights, ps_r2_aa_weight.x, ps_r2_aa_weight.y, ps_r2_aa_weight.z, 0);
		RCache.set_c(str_e_kernel, ps_r2_aa_kernel, ps_r2_aa_kernel, ps_r2_aa_kernel, 0);
		RCache.set_c(str_m_current, Matrix_current);
		RCache.set_c(str_m_previous, Matrix_previous);
		RCache.set_c(str_m_blur, temporal_frame ? 0.f : m_blur_scale.x, temporal_frame ? 0.f : m_blur_scale.y, 0, 0);
		RCache.set_c(str_mask_control, ps_r2_mask_control.x, ps_r2_mask_control.y, ps_r2_mask_control.z, ps_r2_mask_control.w);

		RCache.set_c(str_tnmp_a, ps_r2_tnmp_a);
		RCache.set_c(str_tnmp_b, ps_r2_tnmp_b);
		RCache.set_c(str_tnmp_c, ps_r2_tnmp_c);
		RCache.set_c(str_tnmp_d, ps_r2_tnmp_d);
		RCache.set_c(str_tnmp_e, ps_r2_tnmp_e);
		RCache.set_c(str_tnmp_f, ps_r2_tnmp_f);
		RCache.set_c(str_tnmp_w, ps_r2_tnmp_w);

		RCache.set_c(str_tnmp_exposure, ps_r2_tnmp_exposure);
		RCache.set_c(str_tnmp_gamma, ps_r2_tnmp_gamma);
		RCache.set_c(str_tnmp_onoff, ps_r2_tnmp_onoff);

		RCache.set_Geometry(g_aa_AA);
		RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	}
	RCache.set_Stencil(FALSE);

#ifdef __APPLE__
	if (temporal_frame)
	{
		const u32 ow = Device.dwWidth, oh = Device.dwHeight;
		temporal.currentPostScene = temporal_grade_target;
		auto composite_hdr = [&](auto effect, const ref_rt& filtered)
		{
			const ref_rt dst = temporal_other_color(temporal.currentPostScene);
			RCache.invalidate_texture_bindings(dst->pTexture._get());
			(this->*effect)(&temporal.currentPostScene, &filtered, &dst);
			temporal.currentPostScene = dst;
		};
		if (RImplementation.o.dx11_hdr10 && ps_r4_hdr10_bloom_on && temporal.hdrBloomSource)
			composite_hdr(&CRenderTarget::phase_hdr10_bloom, temporal.hdrBloomSource);
		if (RImplementation.o.dx11_hdr10 && ps_r4_hdr10_flare_on && temporal.hdrFlareSource)
			composite_hdr(&CRenderTarget::phase_hdr10_lens_flare, temporal.hdrFlareSource);

		if (ps_r2_anomaly_flags.test(R2_AN_FLAG_FLARES) && ps_r2_heatvision == 0)
		{
			RCache.invalidate_texture_bindings(temporal.currentPostScene->pTexture._get());
			u_setrt(ow, oh, temporal.currentPostScene->pRT, nullptr, nullptr, nullptr);
			RImplementation.rmNormal();
			g_pGamePersistent->Environment().RenderFlares();
		}
		if (PP_Complex)
		{
			PIX_EVENT_C(phase_pp, dx10_marker_post);
			phase_pp(&temporal.currentPostScene);
		}
		temporal_present_end();
		temporal_timing_mark(5);
		temporal_plan_phase(r4_temporal::Phase::UIAndPresent);
	}
	else
#endif
	{
		if (RImplementation.o.dx11_hdr10) {
			if (ps_r4_hdr10_bloom_on) {
				u_copy_rt(rt_Generic_0, rt_Color);
				phase_hdr10_bloom(); // samples from rt_Generic_0, writes to rt_Color
			}
			if (ps_r4_hdr10_flare_on) {
				u_copy_rt(rt_Generic_0, rt_Color);
				phase_hdr10_lens_flare(); // samples from rt_Generic_0, writes to rt_Color
			}
		}

		if (ps_r2_anomaly_flags.test(R2_AN_FLAG_FLARES) && ps_r2_heatvision == 0) //--DSR-- HeatVision
			g_pGamePersistent->Environment().RenderFlares(); // lens-flares

		//	PP-if required
		if (PP_Complex)
		{
			PIX_EVENT_C(phase_pp, dx10_marker_post);
			phase_pp();
		}
	}

	//	Re-adapt luminance
	RCache.set_Stencil(FALSE);

	//*** exposure-pipeline-clear
	{
		std::swap(rt_LUM_pool[0], rt_LUM_pool[1]);
		t_LUM_src->surface_set(NULL);
		t_LUM_dest->surface_set(NULL);
	}

#ifdef DEBUG
	RCache.set_CullMode	( CULL_CCW );
	static	xr_vector<Fplane>		saved_dbg_planes;
	if (bDebug)		saved_dbg_planes= dbg_planes;
	else			dbg_planes		= saved_dbg_planes;
	if (1) for (u32 it=0; it<dbg_planes.size(); it++)
	{
		Fplane&		P	=	dbg_planes[it];
		Fvector		zero	;
		zero.mul	(P.n,P.d);
		
		Fvector             L_dir,L_up=P.n,L_right;
		L_dir.set           (0,0,1);                if (_abs(L_up.dotproduct(L_dir))>.99f)  L_dir.set(1,0,0);
		L_right.crossproduct(L_up,L_dir);           L_right.normalize       ();
		L_dir.crossproduct  (L_right,L_up);         L_dir.normalize         ();

		Fvector				p0,p1,p2,p3;
		float				sz	= 100.f;
		p0.mad				(zero,L_right,sz).mad	(L_dir,sz);
		p1.mad				(zero,L_right,sz).mad	(L_dir,-sz);
		p2.mad				(zero,L_right,-sz).mad	(L_dir,-sz);
		p3.mad				(zero,L_right,-sz).mad	(L_dir,+sz);
		RCache.dbg_DrawTRI	(Fidentity,p0,p1,p2,0xffffffff);
		RCache.dbg_DrawTRI	(Fidentity,p2,p3,p0,0xffffffff);
	}

	static	xr_vector<dbg_line_t>	saved_dbg_lines;
	if (bDebug)		saved_dbg_lines	= dbg_lines;
	else			dbg_lines		= saved_dbg_lines;
	if (1) for (u32 it=0; it<dbg_lines.size(); it++)
	{
		RCache.dbg_DrawLINE		(Fidentity,dbg_lines[it].P0,dbg_lines[it].P1,dbg_lines[it].color);
	}
#endif

	// ********************* Debug
	/*
	if (0)		{
		u32		C					= color_rgba	(255,255,255,255);
		float	_w					= float(Device.dwWidth)/3;
		float	_h					= float(Device.dwHeight)/3;

		// draw light-spheres
#ifdef DEBUG
		if (0) for (u32 it=0; it<dbg_spheres.size(); it++)
		{
			Fsphere				S	= dbg_spheres[it].first;
			Fmatrix				M;	
			u32				ccc		= dbg_spheres[it].second.get();
			M.scale					(S.R,S.R,S.R);
			M.translate_over		(S.P);
			RCache.dbg_DrawEllipse	(M,ccc);
			RCache.dbg_DrawAABB		(S.P,.05f,.05f,.05f,ccc);
		}
#endif
		// Draw quater-screen quad textured with our direct-shadow-map-image
		if (1) 
		{
			u32							IX=0,IY=1;
			p0.set						(.5f/_w, .5f/_h);
			p1.set						((_w+.5f)/_w, (_h+.5f)/_h );

			// Fill vertex buffer
			FVF::TL* pv					= (FVF::TL*) RCache.Vertex.Lock	(4,g_combine->vb_stride,Offset);
			pv->set						((IX+0)*_w+EPS,	(IY+1)*_h+EPS,	EPS,	1.f, C, p0.x, p1.y);	pv++;
			pv->set						((IX+0)*_w+EPS,	(IY+0)*_h+EPS,	EPS,	1.f, C, p0.x, p0.y);	pv++;
			pv->set						((IX+1)*_w+EPS,	(IY+1)*_h+EPS,	EPS,	1.f, C, p1.x, p1.y);	pv++;
			pv->set						((IX+1)*_w+EPS,	(IY+0)*_h+EPS,	EPS,	1.f, C, p1.x, p0.y);	pv++;
			RCache.Vertex.Unlock		(4,g_combine->vb_stride);

			// Draw COLOR
			RCache.set_Shader			(s_combine_dbg_0);
			RCache.set_Geometry			(g_combine);
			RCache.Render				(D3DPT_TRIANGLELIST,Offset,0,4,0,2);
		}

		// Draw quater-screen quad textured with our accumulator
		if (0)
		{
			u32							IX=1,IY=1;
			p0.set						(.5f/_w, .5f/_h);
			p1.set						((_w+.5f)/_w, (_h+.5f)/_h );

			// Fill vertex buffer
			FVF::TL* pv					= (FVF::TL*) RCache.Vertex.Lock	(4,g_combine->vb_stride,Offset);
			pv->set						((IX+0)*_w+EPS,	(IY+1)*_h+EPS,	EPS,	1.f, C, p0.x, p1.y);	pv++;
			pv->set						((IX+0)*_w+EPS,	(IY+0)*_h+EPS,	EPS,	1.f, C, p0.x, p0.y);	pv++;
			pv->set						((IX+1)*_w+EPS,	(IY+1)*_h+EPS,	EPS,	1.f, C, p1.x, p1.y);	pv++;
			pv->set						((IX+1)*_w+EPS,	(IY+0)*_h+EPS,	EPS,	1.f, C, p1.x, p0.y);	pv++;
			RCache.Vertex.Unlock		(4,g_combine->vb_stride);

			// Draw COLOR
			RCache.set_Shader			(s_combine_dbg_1);
			RCache.set_Geometry			(g_combine);
			RCache.Render				(D3DPT_TRIANGLELIST,Offset,0,4,0,2);
		}
	}
	*/
#ifdef DEBUG
	dbg_spheres.clear	();
	dbg_lines.clear		();
	dbg_planes.clear	();
#endif
}

void CRenderTarget::phase_wallmarks()
{
	// Targets
	RCache.set_RT(NULL, 2);
	RCache.set_RT(NULL, 1);
	if (!RImplementation.o.dx10_msaa)
		u_setrt(rt_Color,NULL,NULL, get_scene_zb());
	else
		u_setrt(rt_Color,NULL,NULL, rt_MSAADepth->pZRT);
	// Stencil	- draw only where stencil >= 0x1
	RCache.set_Stencil(TRUE, D3DCMP_LESSEQUAL, 0x01, 0xff, 0x00);
	RCache.set_CullMode(CULL_CCW);
	RCache.set_ColorWriteEnable(D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE);
}

void CRenderTarget::phase_combine_volumetric()
{
	PIX_EVENT(phase_combine_volumetric);
	u32 Offset = 0;
	//Fvector2	p0,p1;

	//	TODO: DX10: Remove half pixel offset here

	//u_setrt(rt_Generic_0,0,0,HW.pBaseZB );			// LDR RT
	if (!RImplementation.o.dx10_msaa)
		u_setrt(rt_Generic_0, rt_Generic_1, 0, get_scene_zb());
	else
		u_setrt(rt_Generic_0_r, rt_Generic_1_r, 0, RImplementation.Target->rt_MSAADepth->pZRT);
	//	Sets limits to both render targets
	RCache.set_ColorWriteEnable(D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE);
	{
		// Fill VB
		//float scale_X = float(Device.dwWidth) / float(TEX_jitter);
		//float scale_Y = float(Device.dwHeight) / float(TEX_jitter);

		// Fill vertex buffer
		FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
		pv->set(-1, 1, 0, 1, 0, 0, 1); pv++;
		pv->set(-1, -1, 0, 0, 0, 0, 0); pv++;
		pv->set(1, 1, 1, 1, 0, 1, 1); pv++;
		pv->set(1, -1, 1, 0, 0, 1, 0); pv++;
		RCache.Vertex.Unlock(4, g_combine->vb_stride);

		// Draw
		RCache.set_Element(s_combine_volumetric->E[0]);
		//RCache.set_Geometry			(g_combine_VP		);
		RCache.set_Geometry(g_combine);
		RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	}
	RCache.set_ColorWriteEnable();
}
