#include "stdafx.h"

void CRenderTarget::phase_smap_direct(light* L, u32 sub_phase)
{
	//	TODO: DX10: Check thst we will never need old SMap implementation
	// Targets
	// SSS24 cascades can render into their own map (see R_sun.cpp).
	const ref_rt& depth = smap_direct_target ? smap_direct_target : rt_smap_depth;
	if (RImplementation.o.HW_smap) u_setrt(rt_smap_surf, NULL, NULL, depth->pZRT);
		//else								u_setrt	(rt_smap_surf, NULL, NULL, rt_smap_ZB);
	else
		VERIFY(!"Use HW SMap only for DX10!");


	//	Don't have rect clear for DX10
	//	TODO: DX9:	Full clear must be faster for the near phase for SLI
	//	inobody clears this buffer _this_ frame.
	// Clear
	//if (SE_SUN_NEAR==sub_phase)			{
	// optimized clear
	//	D3DRECT		R;
	//	R.x1		= L->X.D.minX;
	//	R.x2		= L->X.D.maxX;
	//	R.y1		= L->X.D.minY;
	//	R.y2		= L->X.D.maxY;
	//	CHK_DX							(HW.pDevice->Clear( 1L, &R,	  D3DCLEAR_ZBUFFER,	0xFFFFFFFF, 1.0f, 0L));
	//} else {
	// full-clear
	//	CHK_DX							(HW.pDevice->Clear( 0L, NULL, D3DCLEAR_ZBUFFER,	0xFFFFFFFF, 1.0f, 0L));
	//}

	HW.pContext->ClearDepthStencilView(depth->pZRT, D3D_CLEAR_DEPTH, 1.0f, 0L);

	//	Prepare viewport for shadow map rendering
	if (sub_phase != SE_SUN_RAIN_SMAP)
		RImplementation.rmNormal();
	else
	{
		D3D_VIEWPORT VP = {
			(float)L->X.D.minX, (float)L->X.D.minY,
			(float)(L->X.D.maxX - L->X.D.minX),
			(float)(L->X.D.maxY - L->X.D.minY),
			0, 1
		};
		//CHK_DX								(HW.pDevice->SetViewport(&VP));
		HW.pContext->RSSetViewports(1, &VP);
	}

	// Stencil	- disable
	RCache.set_Stencil(FALSE);

	//	TODO: DX10:	Implement culling reverse for DX10
	// Misc		- draw only front/back-faces
	/*
	if (SE_SUN_NEAR==sub_phase)			RCache.set_CullMode			( CULL_CCW	);	// near
	else								{
		if (RImplementation.o.HW_smap)	RCache.set_CullMode			( CULL_CW	);	// far, reversed
		else							RCache.set_CullMode			( CULL_CCW	);	// far, front-faces
	}
	if (RImplementation.o.HW_smap)		RCache.set_ColorWriteEnable	( FALSE		);
	else								RCache.set_ColorWriteEnable	( );
	*/
}

void CRenderTarget::phase_smap_direct_tsh(light* L, u32 sub_phase)
{
	VERIFY(RImplementation.o.Tshadows);
	//u32		_clr						= 0xffffffff;	//color_rgba(127,127,12,12);
	FLOAT ColorRGBA[4] = {1.0f, 1.0f, 1.0f, 1.0f};
	RCache.set_ColorWriteEnable();
	//	Prepare viewport for shadow map rendering
	RImplementation.rmNormal();
	HW.pContext->ClearRenderTargetView(RCache.get_RT(0), ColorRGBA);
	//CHK_DX								(HW.pDevice->Clear( 0L, NULL, D3DCLEAR_TARGET,	_clr,	1.0f, 0L));
}

bool CRenderTarget::ssfx_cascades_enabled() const
{
	if (!RImplementation.o.HW_smap)
		return false;
	for (u32 i = 0; i < 3; ++i)
		if (ps_ssfx_cascades_resolution[i] >= 1.f || ps_ssfx_cascades_delay[i] >= 1.f)
			return true;
	return false;
}

u32 CRenderTarget::ssfx_cascade_prepare(u32 index)
{
	SsfxCascadeMap& map = ssfx_cascade_maps[index];
	const u32 base = RImplementation.o.smapsize;
	u32 size = u32(ps_ssfx_cascades_resolution[index]);
	if (size < 256)
		size = base;
	// create_minmax_sm and the sun accum shaders compile SMAP_size in. A cascade
	// map larger than the base map gives the min-max pass partial coverage, and
	// Atmospherics then marks lit sun-shaft samples as umbra. A smaller map is
	// safe because each min-max tile covers more texels than it needs.
	if (size > base)
	{
		static bool logged = false;
		if (!logged)
		{
			Msg("! SSS24 cascade resolution %u is above the shadow map size %u. Use a larger -smapNNNN (up to -smap4096).",
			    size, base);
			logged = true;
		}
		size = base;
	}
	if (!map.rt || map.size != size)
	{
		string32 name;
		xr_sprintf(name, "$user$smap_cascade%u", index);
		map.rt.destroy();
		map.rt.create(name, size, size, (D3DFORMAT)RImplementation.o.HW_smap_FORMAT);
		map.size = size;
		map.valid = false;
	}
	return size;
}

// Camera changes that still allow a reuse. The map is placed and culled for the view it was rendered
// with, so a larger change would show areas that have no casters in the map.
static constexpr float cascade_reuse_move = 0.02f; // of the cascade extent
static constexpr float cascade_reuse_turn = 0.035f; // radians, 2 degrees

static u32 cascade_delay(u32 index)
{
	return u32(clampr(ps_ssfx_cascades_delay[index], 0.f, 5.f));
}

float CRenderTarget::ssfx_cascade_cull_margin(u32 index, float extent) const
{
	// The far corner of the map is extent * sqrt(2) away, which is where a turn moves the view most.
	return cascade_delay(index) ? extent * (cascade_reuse_move + cascade_reuse_turn * 1.5f) : 0.f;
}

bool CRenderTarget::ssfx_cascade_reuse(u32 index, const sun::cascade& cascade, const Fvector& light_dir) const
{
	const SsfxCascadeMap& map = ssfx_cascade_maps[index];
	const u32 delay = cascade_delay(index);
	// A delay of N renders the cascade every N + 1 frames.
	if (!delay || !map.valid || Device.m_SecondViewport.IsSVPActive())
		return false;
	// When another delayed map was rendered this frame, wait one more frame. This keeps two maps
	// with different delays from landing on the same frame again and again.
	const u32 wait = ssfx_cascade_delayed_frame == Device.dwFrame ? 1 : 0;
	if (Device.dwFrame - map.frame > delay + wait || map.extent != cascade.size || map.reset_chain != cascade.reset_chain)
		return false;
	// Teleports, fast travel and a sun/moon switch need a fresh map.
	if (map.camera.distance_to(Device.vCameraPosition) > cascade.size * cascade_reuse_move ||
		map.light_dir.dotproduct(light_dir) < 0.9999f)
		return false;
	// So do turns and zooms. A turn moves the culled volume faster when the view runs along the light.
	Fvector across;
	across.crossproduct(Device.vCameraDirection, light_dir);
	const float turn = cascade_reuse_turn * across.magnitude();
	return map.view_dir.distance_to(Device.vCameraDirection) <= turn &&
		map.view_top.distance_to(Device.vCameraTop) <= turn &&
		deg2rad(_abs(map.fov - Device.fFOV)) <= turn;
}

void CRenderTarget::ssfx_cascade_store(u32 index, const sun::cascade& cascade, const Fvector& light_dir)
{
	SsfxCascadeMap& map = ssfx_cascade_maps[index];
	// A scope second-viewport frame renders a different view into the same map.
	map.valid = !Device.m_SecondViewport.IsSVPFrame();
	map.frame = Device.dwFrame;
	map.extent = cascade.size;
	map.xform = cascade.xform;
	map.camera = Device.vCameraPosition;
	map.view_dir = Device.vCameraDirection;
	map.view_top = Device.vCameraTop;
	map.fov = Device.fFOV;
	map.reset_chain = cascade.reset_chain;
	map.light_dir = light_dir;
	if (cascade_delay(index))
		ssfx_cascade_delayed_frame = Device.dwFrame;
}
