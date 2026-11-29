#include "stdafx.h"
#include "post_process_view.h"

void CRenderTarget::phase_dof()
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

	//DoF vectors
	Fvector2 vDofKernel;
	vDofKernel.set(0.5f / float(get_post_pyramid_width()), 0.5f / float(get_post_pyramid_height()));
	vDofKernel.mul(ps_r2_dof_kernel_size);
	Fvector3 dof;
	g_pGamePersistent->GetCurrentDof(dof);

	//////////////////////////////////////////////////////////////////////////
	//Set MSAA/NonMSAA rendertarget
	u_setrt(post.scratch, 0, 0, nullptr);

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
	post.set_element(&*s_dof->E[0]);

	//Set paramterers
	//RCache.set_c("taa_params", ps_taa_params.x, ps_taa_params.y, 0, 0);
	static const shared_str str_dof_params("dof_params");
	static const shared_str str_dof_kernel("dof_kernel");
	RCache.set_c(str_dof_params, dof.x, dof.y, dof.z, ps_r2_dof_sky);	
	RCache.set_c(str_dof_kernel, vDofKernel.x, vDofKernel.y, ps_r2_dof_kernel_size, 0);
	
	//Set geometry
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);
	////////////////////////////////////////////////////////////////////////////
#if defined(USE_DX11)
	ref_rt& dest_rt = RImplementation.o.dx10_msaa ? rt_Generic : post.color;
	u_setrt(dest_rt, nullptr, nullptr, nullptr);
#else
	u_setrt(post.scene, nullptr, nullptr, nullptr);
#endif		

	RCache.set_CullMode(CULL_NONE);
	RCache.set_Stencil(FALSE);

	//Fill vertex buffer
	pv = (FVF::TL*)RCache.Vertex.Lock(4, g_combine->vb_stride, Offset);
	pv->set(0, float(h), d_Z, d_W, C, p0.x, p1.y); pv++;
	pv->set(0, 0, d_Z, d_W, C, p0.x, p0.y); pv++;
	pv->set(float(w), float(h), d_Z, d_W, C, p1.x, p1.y); pv++;
	pv->set(float(w), 0, d_Z, d_W, C, p1.x, p0.y); pv++;
	RCache.Vertex.Unlock(4, g_combine->vb_stride);

	//Set pass
#if defined(__APPLE__) && RENDER == R_R4
	if (temporal.outputPost && post.scratch && post.scratch->pTexture)
		RCache.invalidate_texture_bindings(post.scratch->pTexture._get());
#endif
	post.set_element(&*s_dof->E[1]);

	//Set geometry
	RCache.set_Geometry(g_combine);
	RCache.Render(D3DPT_TRIANGLELIST, Offset, 0, 4, 0, 2);

	//Resolve RT
#if defined(USE_DX11)
#if defined(__APPLE__) && RENDER == R_R4
	if (!temporal.outputPost)
#endif
	u_copy_rt(post.scene, dest_rt);
#endif
};
