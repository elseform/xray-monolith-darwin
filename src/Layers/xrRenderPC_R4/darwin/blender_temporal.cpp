#include "../stdafx.h"
#pragma hdrstop

#include "blender_temporal.h"

CBlender_temporal_motion::CBlender_temporal_motion() { description.CLS = 0; }
CBlender_temporal_motion::~CBlender_temporal_motion() {}

void CBlender_temporal_motion::Compile(CBlender_Compile& C)
{
	IBlender::Compile(C);
	C.r_Pass("stub_screen_space", "temporal_motion", FALSE, FALSE, TRUE);
	C.r_dx10Texture("s_motion", r2_RT_ssfx_motion_vectors);
	C.r_dx10Texture("s_depth", r2_RT_scenedepth);
	C.r_End();
}

CBlender_temporal_hud::CBlender_temporal_hud() { description.CLS = 0; }
void CBlender_temporal_hud::Compile(CBlender_Compile& C)
{
	IBlender::Compile(C);
	switch (C.iElement)
	{
	case 0:
	case 1:
		C.r_Pass("stub_screen_space", C.iElement == 1 ? "temporal_hud_aux_depth" : "temporal_hud_aux", FALSE, FALSE, TRUE);
		C.r_dx10Texture("s_depth", r2_RT_scenedepth);
		C.r_dx10Texture("s_motion", r2_RT_ssfx_motion_vectors);
		C.r_dx10Texture("s_position", r2_RT_P);
		C.r_dx10Texture("s_heat", r2_RT_heat);
		C.r_End();
		break;
	}
}

void CBlender_temporal_output_aux::Compile(CBlender_Compile& C)
{
	IBlender::Compile(C);
	switch (C.iElement)
	{
	case 0:
		C.r_Pass("stub_screen_space", "temporal_output_aux", FALSE, FALSE, FALSE);
		C.r_dx10Texture("s_depth", r2_RT_scenedepth);
		C.r_dx10Texture("s_motion", r2_RT_ssfx_motion_vectors);
		C.r_dx10Texture("s_prepared", r2_RT_temporal_motion);
		C.r_End();
		break;
	case 1:
		C.r_Pass("stub_screen_space", "temporal_output_depth", FALSE, FALSE, FALSE);
		C.r_dx10Texture("s_depth", r2_RT_scenedepth);
		C.r_dx10Texture("s_motion", r2_RT_ssfx_motion_vectors);
		C.r_End();
		break;
	}
}

void CBlender_temporal_distort::Compile(CBlender_Compile& C)
{
	IBlender::Compile(C);
	C.r_Pass("stub_screen_space", "temporal_distort", FALSE, FALSE, FALSE);
	C.r_dx10Texture("s_distort", r2_RT_generic1);
	C.r_dx10Sampler("smp_rtlinear");
	C.r_End();
}

void CBlender_temporal_sharpen::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);
    C.r_Pass("stub_screen_space", "temporal_sharpen", FALSE, FALSE, FALSE);
    C.r_dx10Texture("s_image", "$user$temporal_generic0");
    C.r_End();
}

void CBlender_temporal_reactive::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);
    C.r_Pass("stub_screen_space", "temporal_reactive", FALSE, FALSE, FALSE);
    C.r_dx10Texture("s_opaque", RImplementation.o.ssfx_glass ? "$user$generic_temp" : r2_RT_temporal_reactive_snapshot);
    C.r_dx10Texture("s_scene", r2_RT_generic0);
    C.r_dx10Texture("s_motion", r2_RT_ssfx_motion_vectors);
    C.r_dx10Texture("s_depth", r2_RT_scenedepth);
    C.r_End();
}

void CBlender_temporal_fog_holdout::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);
    C.r_Pass("stub_screen_space", "temporal_fog_holdout", FALSE, FALSE, FALSE);
    C.r_dx10Texture("s_position", r2_RT_P);
    C.r_dx10Texture("s_image", r2_RT_generic0);
    C.r_dx10Texture("s_blur_2", r2_RT_temporal_fog_h);
    C.r_dx10Sampler("smp_nofilter");
    C.r_dx10Sampler("smp_linear");
    C.r_End();
}

void CBlender_temporal_world_composite::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);
    C.r_Pass("stub_screen_space", "temporal_world_composite", FALSE, FALSE, FALSE);
    C.r_dx10Texture("s_image", r2_RT_generic0);
    C.r_dx10Texture("s_scene_depth", r2_RT_scenedepth);
    C.r_dx10Texture("s_output_depth", r2_RT_temporal_output_depth);
    C.r_dx10Texture("s_sun_shafts", r2_RT_sunshafts1);
    // Bound via TextureBinding in temporal_composite_world so lazy fogHoldout is never null-bound.
    C.r_dx10Texture("s_fog", r2_RT_sunshafts0);
    C.r_dx10Sampler("smp_rtlinear");
    C.r_End();
}

void CBlender_temporal_world_motion::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);
    C.r_Pass("stub_screen_space", "temporal_world_motion", FALSE, FALSE, FALSE);
    C.r_dx10Texture("s_motion", r2_RT_temporal_output_motion);
    C.r_dx10Texture("s_flags", r2_RT_temporal_output_flags);
    C.r_End();
}

void CBlender_temporal_distort_composite::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);
    C.r_Pass("stub_screen_space", "temporal_distort_composite", FALSE, FALSE, FALSE);
    C.r_dx10Texture("s_position", r2_RT_P);
    C.r_dx10Texture("s_image", r2_RT_generic0);
    C.r_dx10Texture("s_distort", r2_RT_generic1);
    C.r_dx10Sampler("smp_nofilter");
    C.r_dx10Sampler("smp_rtlinear");
    C.r_End();
}

void CBlender_temporal_scope_blur::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);
    switch (C.iElement)
    {
    case 0:
    case 1:
        C.r_Pass("stub_screen_space", "temporal_scope_blur", FALSE, FALSE, FALSE);
        C.r_dx10Texture("s_image", C.iElement == 0 ? r2_RT_generic0 : r2_RT_temporal_scope_blur_h);
        C.r_dx10Sampler("smp_rtlinear");
        C.r_End();
        break;
    }
}

void CBlender_temporal_late_mask::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);
    // Element 0: stencil == 254 3DSS scope mask into outputFlags.g
    // Element 1: circle mask (fakescope) without stencil
    switch (C.iElement)
    {
    case 0:
    case 1:
        C.r_Pass("stub_screen_space", "temporal_late_mask", FALSE, FALSE, FALSE);
        if (C.iElement == 0)
        {
            C.r_Stencil(TRUE, D3DCMP_EQUAL, 0xff, 0x00, D3DSTENCILOP_KEEP, D3DSTENCILOP_KEEP, D3DSTENCILOP_KEEP);
            C.r_StencilRef(254);
        }
        C.r_ColorWriteEnable(true, false, false, false);
        C.r_End();
        break;
    }
}

void CBlender_temporal_p11_exclude::Compile(CBlender_Compile& C)
{
    IBlender::Compile(C);
    C.r_Pass("stub_screen_space", "temporal_p11_exclude", FALSE, FALSE, FALSE);
    C.r_dx10Texture("s_pre", r2_RT_generic0);
    C.r_dx10Texture("s_post", r2_RT_albedo);
    C.r_dx10Texture("s_scope_mask", "$user$temporal_scope_exclusion");
    C.r_dx10Sampler("smp_rtlinear");
    C.r_End();
}
