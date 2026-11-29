#include "stdafx.h"
#include "post_process_view.h"

void CRenderTarget::phase_gasmask_drops()
{
    PostProcessView post(*this);
	//Constants
	u32 Offset = 0;
	u32 C = color_rgba(0, 0, 0, 255);

	float d_Z = EPS_S;
	float d_W = 1.0f;
	float w = float(get_post_width());
	float h = float(get_post_height());

	Fvector2 p0, p1;
#if defined(USE_DX11)	
	p0.set(0.0f, 0.0f);
	p1.set(1.0f, 1.0f);
#else
	p0.set(0.5f / w, 0.5f / h);
	p1.set((w + 0.5f) / w, (h + 0.5f) / h);
#endif
	

	//////////////////////////////////////////////////////////////////////////
	//Set MSAA/NonMSAA rendertarget
#if defined(USE_DX11)
	ref_rt& dest_rt = RImplementation.o.dx10_msaa ? rt_Generic : post.color;
	u_setrt(dest_rt, nullptr, nullptr, nullptr);
#else
	u_setrt(post.scene, nullptr, nullptr, nullptr);
#endif		

	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	//Fill vertex buffer
	FVF::TL* pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, float(h), d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(float(w), float(h), d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(float(w), 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	//Set pass
	post.set_element(&*s_gasmask_drops->E[0]);
	
	//Set parameters
	static const shared_str str_drops_control("drops_control");
	static const shared_str str_mask_control("mask_control");
	RCache.set_c(str_drops_control, ps_r2_drops_control.x, ps_r2_drops_control.y, ps_r2_drops_control.z, 0);
	RCache.set_c(str_mask_control, ps_r2_mask_control.x, ps_r2_mask_control.y, ps_r2_mask_control.z, ps_r2_mask_control.w);	

	//Set geometry
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	
#if defined(USE_DX11)
#if defined(__APPLE__) && RENDER == R_R4
	if (!temporal.outputPost)
#endif
	u_copy_rt(post.scene, dest_rt);
#endif
};
