#include "stdafx.h"
#pragma hdrstop

#pragma warning(push)
#pragma warning(disable:4995)
#include <d3dx9.h>
#pragma warning(pop)

#include "../../xrCDB/frustum.h"

#if defined(USE_DX11)
#include "../xrRenderDX10/StateManager/dx10StateManager.h"
#include "../xrRenderDX10/StateManager/dx10ShaderResourceStateCache.h"
#endif

void CBackend::OnFrameEnd()
{
	//#ifndef DEDICATED_SERVER
#ifndef _EDITOR
	if (!g_dedicated_server)
#endif
	{
#if defined(USE_DX11)
		HW.pContext->ClearState();
		Invalidate();
#else

		for (u32 stage = 0; stage < HW.Caps.raster.dwStages; stage++)
			CHK_DX(HW.pDevice->SetTexture(0,0));
		CHK_DX(HW.pDevice->SetStreamSource (0,0,0,0));
		CHK_DX(HW.pDevice->SetIndices (0));
		CHK_DX(HW.pDevice->SetVertexShader (0));
		CHK_DX(HW.pDevice->SetPixelShader (0));
		Invalidate();
#endif
	}
	//#endif
}

void CBackend::OnFrameBegin()
{
	//#ifndef DEDICATED_SERVER
#ifndef _EDITOR
	if (!g_dedicated_server)
#endif
	{
		PGO(Msg("PGO:*****frame[%d]*****",RDEVICE.dwFrame));
#if defined(USE_DX11)
		Invalidate();
		//	DX9 sets base rt nd base zb by default
		RImplementation.rmNormal();
		set_RT(HW.pBaseRT);
		set_ZB(HW.pBaseZB);
#endif
		Memory.mem_fill(&stat, 0, sizeof(stat));
		Vertex.Flush();
		Index.Flush();
		set_Stencil(FALSE);
	}
	//#endif
}

void CBackend::Invalidate()
{
#if defined(__APPLE__) && defined(USE_DX11) && !defined(_EDITOR)
	msc_vs_ = nullptr;
	msc_ps_ = nullptr;
#endif
	pRT[0] = NULL;
	pRT[1] = NULL;
	pRT[2] = NULL;
	pRT[3] = NULL;
	pZB = NULL;

	decl = NULL;
	vb = NULL;
	ib = NULL;
	vb_stride = 0;

	state = NULL;
	ps = NULL;
	vs = NULL;
#if defined(USE_DX11)	
	gs = NULL;
#endif
	
#ifdef USE_DX11
	hs = 0;
	ds = 0;
	cs = 0;
#endif
	ctable = NULL;

	T = NULL;
	M = NULL;
	C = NULL;

	stencil_enable = u32(-1);
	stencil_func = u32(-1);
	stencil_ref = u32(-1);
	stencil_mask = u32(-1);
	stencil_writemask = u32(-1);
	stencil_fail = u32(-1);
	stencil_pass = u32(-1);
	stencil_zfail = u32(-1);
	fill_mode = u32(-1);
	cull_mode = u32(-1);
	z_enable = u32(-1);
	z_func = u32(-1);
	alpha_ref = u32(-1);
	colorwrite_mask = u32(-1);

	//	Since constant buffers are unmapped (for DirecX 10)
	//	transform setting handlers should be unmapped too.
	xforms.unmap();

#if defined(USE_DX11)
	m_pInputLayout = NULL;
	m_PrimitiveTopology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
	m_bChangedRTorZB = false;
	m_pInputSignature = NULL;
	texture_override_count = 0;
	for (int i = 0; i < MaxCBuffers; ++i)
	{
		m_aPixelConstants[i] = 0;
		m_aVertexConstants[i] = 0;
		m_aGeometryConstants[i] = 0;
#ifdef USE_DX11
		m_aHullConstants[i] = 0;
		m_aDomainConstants[i] = 0;
		m_aComputeConstants[i] = 0;
#endif
	}
	StateManager.Reset();
	//	Redundant call. Just no note that we need to unmap const
	//	if we create dedicated class.
	StateManager.UnmapConstants();
	SSManager.ResetDeviceState();
	SRVSManager.ResetDeviceState();

	for (u32 gs_it = 0; gs_it < mtMaxGeometryShaderTextures;) textures_gs[gs_it++] = 0;
#ifdef USE_DX11
	for (u32 hs_it = 0; hs_it < mtMaxHullShaderTextures;) textures_hs[hs_it++] = 0;
	for (u32 ds_it = 0; ds_it < mtMaxDomainShaderTextures;) textures_ds[ds_it++] = 0;
	for (u32 cs_it = 0; cs_it < mtMaxComputeShaderTextures;) textures_cs[cs_it++] = 0;
#endif
#endif

	for (u32 ps_it = 0; ps_it < mtMaxPixelShaderTextures;) textures_ps[ps_it++] = 0;
	for (u32 vs_it = 0; vs_it < mtMaxVertexShaderTextures;) textures_vs[vs_it++] = 0;
#ifdef _EDITOR
	for (u32 m_it =0; m_it< 8;)		matrices	[m_it++]	= 0;
#endif
}

void CBackend::set_ClipPlanes(u32 _enable, Fplane* _planes /*=NULL */, u32 count/* =0*/)
{
#if defined(USE_DX11)
	//	TODO: DX10: Implement in the corresponding vertex shaders
	//	Use this to set up location, were shader setup code will get data
	//VERIFY(!"CBackend::set_ClipPlanes not implemented!");
	return;
#else
	if (0 == HW.Caps.geometry.dwClipPlanes) return;
	if (!_enable)
	{
		CHK_DX(HW.pDevice->SetRenderState(D3DRS_CLIPPLANEENABLE,FALSE));
		return;
	}

	// Enable and setup planes
	VERIFY(_planes && count);
	if (count > HW.Caps.geometry.dwClipPlanes) count = HW.Caps.geometry.dwClipPlanes;

	D3DXMATRIX worldToClipMatrixIT;
	D3DXMatrixInverse(&worldToClipMatrixIT,NULL, (D3DXMATRIX*)&RDEVICE.mFullTransform);
	D3DXMatrixTranspose(&worldToClipMatrixIT, &worldToClipMatrixIT);
	for (u32 it = 0; it < count; it++)
	{
		Fplane& P = _planes[it];
		D3DXPLANE planeWorld(-P.n.x, -P.n.y, -P.n.z, -P.d), planeClip;
		D3DXPlaneNormalize(&planeWorld, &planeWorld);
		D3DXPlaneTransform(&planeClip, &planeWorld, &worldToClipMatrixIT);
		CHK_DX(HW.pDevice->SetClipPlane(it,planeClip));
	}

	// Enable them
	u32 e_mask = (1 << count) - 1;
	CHK_DX(HW.pDevice->SetRenderState(D3DRS_CLIPPLANEENABLE,e_mask));
#endif
}

#ifndef DEDICATED_SREVER
void CBackend::set_ClipPlanes(u32 _enable, Fmatrix* _xform /*=NULL */, u32 fmask/* =0xff */)
{
	if (0 == HW.Caps.geometry.dwClipPlanes) return;
	if (!_enable)
	{
#if defined(USE_DX11)
		//	TODO: DX10: Implement in the corresponding vertex shaders
		//	Use this to set up location, were shader setup code will get data
		//VERIFY(!"CBackend::set_ClipPlanes not implemented!");
#else
		CHK_DX(HW.pDevice->SetRenderState(D3DRS_CLIPPLANEENABLE,FALSE));
#endif
		return;
	}
	VERIFY(_xform && fmask);
	CFrustum F;
	F.CreateFromMatrix(*_xform, fmask);
	set_ClipPlanes(_enable, F.planes, F.p_count);
}

#if defined(USE_DX11)
namespace
{
template <size_t SlotCount>
void ClearTextureSlots(CTexture* (&slots)[SlotCount], u32 first, const CTexture* texture,
    void (dx10ShaderResourceStateCache::*setResource)(u32, ID3DShaderResourceView*))
{
    for (u32 slot = first; slot < SlotCount; ++slot)
    {
        if (!slots[slot] || (texture && slots[slot] != texture))
            continue;

        slots[slot] = nullptr;
        (SRVSManager.*setResource)(slot, nullptr);
    }
}
}
#endif

void CBackend::set_Textures(STextureList* _T, std::span<const TextureBinding> bindings)
{
	PROF_EVENT("set_Textures");
	if (bindings.empty() && T == _T) return;
	// Explicit resources belong to this draw. Force the next ordinary bind to
	// restore the compiled table even when it uses the same ShaderElement.
	T = bindings.empty() ? _T : nullptr;
	//	If resources weren't set at all we should clear from resource #0.
	int _last_ps = -1;
	int _last_vs = -1;
#if defined(USE_DX11)
	int _last_gs = -1;
#	ifdef USE_DX11
	int _last_hs = -1;
	int _last_ds = -1;
	int _last_cs = -1;
#	endif
#endif
	STextureList::iterator _it = _T->begin();
	STextureList::iterator _end = _T->end();

	for (; _it != _end; _it++)
	{
		std::pair<u32, ref_texture>& loader = *_it;
		u32 load_id = loader.first;
		CTexture* load_surf = &*loader.second;
#if defined(USE_DX11)
		load_surf = resolve_texture_override(load_surf);
#endif
        for (const auto& binding : bindings)
            if (binding.shaderTexture == &*loader.second)
            {
                load_surf = binding.resource;
                break;
            }
		//		if (load_id < 256)		{
		if (load_id < CTexture::rstVertex)
		{
			//	Set up pixel shader resources
			VERIFY(load_id<mtMaxPixelShaderTextures);
			// ordinary pixel surface
			if ((int)load_id > _last_ps) _last_ps = load_id;
			if (textures_ps[load_id] != load_surf)
			{
				textures_ps[load_id] = load_surf;
#ifdef DEBUG
				stat.textures			++;
#endif
				if (load_surf)
				{
					PGO(Msg("PGO:tex%d:%s",load_id,load_surf->cName.c_str()));
					load_surf->bind(load_id);
					//					load_surf->Apply	(load_id);
				}
			}
		}
		else
#if	defined(USE_DX11)
			if (load_id < CTexture::rstGeometry)
#endif	//	UDE_DX10
		{
			//	Set up pixel shader resources
			VERIFY(load_id < CTexture::rstVertex+mtMaxVertexShaderTextures);

			// vertex only //d-map or vertex	
			u32 load_id_remapped = load_id - CTexture::rstVertex;
			if ((int)load_id_remapped > _last_vs) _last_vs = load_id_remapped;
			if (textures_vs[load_id_remapped] != load_surf)
			{
				textures_vs[load_id_remapped] = load_surf;
#ifdef DEBUG
				stat.textures	++;
#endif
				if (load_surf)
				{
					PGO(Msg("PGO:tex%d:%s",load_id,load_surf->cName.c_str()));
					load_surf->bind(load_id);
					//					load_surf->Apply	(load_id);
				}
			}
		}
#if	defined(USE_DX11)
			else if (load_id < CTexture::rstHull)
			{
				//	Set up pixel shader resources
				VERIFY(load_id < CTexture::rstGeometry+mtMaxGeometryShaderTextures);

				// vertex only //d-map or vertex	
				u32 load_id_remapped = load_id - CTexture::rstGeometry;
				if ((int)load_id_remapped > _last_gs) _last_gs = load_id_remapped;
				if (textures_gs[load_id_remapped] != load_surf)
				{
					textures_gs[load_id_remapped] = load_surf;
#ifdef DEBUG
				stat.textures	++;
#endif
					if (load_surf)
					{
						PGO(Msg("PGO:tex%d:%s",load_id,load_surf->cName.c_str()));
						load_surf->bind(load_id);
						//					load_surf->Apply	(load_id);
					}
				}
			}
#ifdef USE_DX11
			else if (load_id < CTexture::rstDomain)
			{
				//	Set up pixel shader resources
				VERIFY(load_id < CTexture::rstHull+mtMaxHullShaderTextures);

				// vertex only //d-map or vertex	
				u32 load_id_remapped = load_id - CTexture::rstHull;
				if ((int)load_id_remapped > _last_hs) _last_hs = load_id_remapped;
				if (textures_hs[load_id_remapped] != load_surf)
				{
					textures_hs[load_id_remapped] = load_surf;
#ifdef DEBUG
				stat.textures	++;
#endif
					if (load_surf)
					{
						PGO(Msg("PGO:tex%d:%s",load_id,load_surf->cName.c_str()));
						load_surf->bind(load_id);
						//					load_surf->Apply	(load_id);
					}
				}
			}
			else if (load_id < CTexture::rstCompute)
			{
				//	Set up pixel shader resources
				VERIFY(load_id < CTexture::rstDomain+mtMaxDomainShaderTextures);

				// vertex only //d-map or vertex	
				u32 load_id_remapped = load_id - CTexture::rstDomain;
				if ((int)load_id_remapped > _last_ds) _last_ds = load_id_remapped;
				if (textures_ds[load_id_remapped] != load_surf)
				{
					textures_ds[load_id_remapped] = load_surf;
#ifdef DEBUG
				stat.textures	++;
#endif
					if (load_surf)
					{
						PGO(Msg("PGO:tex%d:%s",load_id,load_surf->cName.c_str()));
						load_surf->bind(load_id);
						//					load_surf->Apply	(load_id);
					}
				}
			}
			else if (load_id < CTexture::rstInvalid)
			{
				//	Set up pixel shader resources
				VERIFY(load_id < CTexture::rstCompute+mtMaxComputeShaderTextures);

				// vertex only //d-map or vertex	
				u32 load_id_remapped = load_id - CTexture::rstCompute;
				if ((int)load_id_remapped > _last_cs) _last_cs = load_id_remapped;
				if (textures_cs[load_id_remapped] != load_surf)
				{
					textures_cs[load_id_remapped] = load_surf;
#ifdef DEBUG
				stat.textures	++;
#endif
					if (load_surf)
					{
						PGO(Msg("PGO:tex%d:%s",load_id,load_surf->cName.c_str()));
						load_surf->bind(load_id);
						//					load_surf->Apply	(load_id);
					}
				}
			}
#endif
			else
				VERIFY("Invalid enum");
#endif	//	UDE_DX10
	}


#if defined(USE_DX11)
    ClearTextureSlots(textures_ps, _last_ps + 1, nullptr, &dx10ShaderResourceStateCache::SetPSResource);
    ClearTextureSlots(textures_vs, _last_vs + 1, nullptr, &dx10ShaderResourceStateCache::SetVSResource);
    ClearTextureSlots(textures_gs, _last_gs + 1, nullptr, &dx10ShaderResourceStateCache::SetGSResource);
    ClearTextureSlots(textures_hs, _last_hs + 1, nullptr, &dx10ShaderResourceStateCache::SetHSResource);
    ClearTextureSlots(textures_ds, _last_ds + 1, nullptr, &dx10ShaderResourceStateCache::SetDSResource);
    ClearTextureSlots(textures_cs, _last_cs + 1, nullptr, &dx10ShaderResourceStateCache::SetCSResource);
#else
	// clear remaining stages (PS)
	for (++_last_ps; _last_ps < mtMaxPixelShaderTextures; _last_ps++)
	{
		if (!textures_ps[_last_ps])
			continue;

		textures_ps[_last_ps] = 0;
		CHK_DX(HW.pDevice->SetTexture(_last_ps,NULL));
	}
	// clear remaining stages (VS)
	for (++_last_vs; _last_vs < mtMaxVertexShaderTextures; _last_vs++)
	{
		if (!textures_vs[_last_vs])
			continue;

		textures_vs[_last_vs] = 0;
		CHK_DX(HW.pDevice->SetTexture(_last_vs+CTexture::rstVertex,NULL));
	}

#endif
}

#if defined(USE_DX11)
u32 CBackend::push_texture_override(const CTexture* source, CTexture* replacement)
{
    if (!source || !replacement)
        return 0;

    VERIFY(texture_override_count < kMaxTextureBindingOverrides);
    if (texture_override_count >= kMaxTextureBindingOverrides)
        return 0;

    const CTexture* active = resolve_texture_override(const_cast<CTexture*>(source));
    u32 id = ++next_texture_override_id;
    if (id == 0)
        id = ++next_texture_override_id;
    texture_overrides[texture_override_count++] = {id, source, replacement};
    invalidate_texture_bindings(source);
    if (active && active != source)
        invalidate_texture_bindings(active);
    return id;
}

void CBackend::remove_texture_override(u32 id)
{
    if (id == 0)
        return;

    for (u32 i = texture_override_count; i > 0; --i)
    {
        if (texture_overrides[i - 1].id != id)
            continue;

        CTexture* replacement = texture_overrides[i - 1].replacement;
        for (u32 j = i; j < texture_override_count; ++j)
            texture_overrides[j - 1] = texture_overrides[j];
        texture_overrides[--texture_override_count] = {};
        invalidate_texture_bindings(replacement);
        return;
    }
}

CTexture* CBackend::resolve_texture_override(CTexture* texture) const
{
    if (!texture || texture_override_count == 0)
        return texture;

    for (u32 i = texture_override_count; i > 0; --i)
    {
        if (texture_overrides[i - 1].source == texture)
            return texture_overrides[i - 1].replacement;
    }
    return texture;
}

CBackend::ScopedTextureOverride::ScopedTextureOverride(const CTexture* source, CTexture* replacement)
    : id_(RCache.push_texture_override(source, replacement))
{
}

CBackend::ScopedTextureOverride::~ScopedTextureOverride()
{
    RCache.remove_texture_override(id_);
}

void CBackend::invalidate_texture_bindings(const CTexture* texture)
{
    if (!texture)
        return;

    ClearTextureSlots(textures_ps, 0, texture, &dx10ShaderResourceStateCache::SetPSResource);
    ClearTextureSlots(textures_vs, 0, texture, &dx10ShaderResourceStateCache::SetVSResource);
    ClearTextureSlots(textures_gs, 0, texture, &dx10ShaderResourceStateCache::SetGSResource);
    ClearTextureSlots(textures_hs, 0, texture, &dx10ShaderResourceStateCache::SetHSResource);
    ClearTextureSlots(textures_ds, 0, texture, &dx10ShaderResourceStateCache::SetDSResource);
    ClearTextureSlots(textures_cs, 0, texture, &dx10ShaderResourceStateCache::SetCSResource);

    // A pass can reuse the same texture list after a surface changes.
    T = nullptr;
}

void CBackend::set_VSBuffer(u32 slot, ID3DShaderResourceView* view)
{
    textures_vs[slot] = nullptr;
    SRVSManager.SetVSResource(slot, view);
}
#endif

#else

void	CBackend::set_ClipPlanes	(u32 _enable, Fmatrix*	_xform  /*=NULL */, u32 fmask/* =0xff */) {}
void CBackend::set_Textures(STextureList*, std::span<const TextureBinding>) {}
#if defined(USE_DX11)
u32 CBackend::push_texture_override(const CTexture*, CTexture*) { return 0; }
void CBackend::remove_texture_override(u32) {}
CTexture* CBackend::resolve_texture_override(CTexture* texture) const { return texture; }
CBackend::ScopedTextureOverride::ScopedTextureOverride(const CTexture*, CTexture*) {}
CBackend::ScopedTextureOverride::~ScopedTextureOverride() {}
void CBackend::invalidate_texture_bindings(const CTexture*) {}
void CBackend::set_VSBuffer(u32, ID3DShaderResourceView*) {}
#endif

#endif
