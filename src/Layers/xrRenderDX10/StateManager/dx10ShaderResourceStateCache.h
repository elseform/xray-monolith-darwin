#ifndef	dx10ShaderResourceStateCache_included
#define	dx10ShaderResourceStateCache_included
#pragma once

class dx10ShaderResourceStateCache
{
public:
	dx10ShaderResourceStateCache();

	void ResetDeviceState();

	void Apply();

	void SetPSResource(u32 uiSlot, ID3DShaderResourceView* pRes);
	void SetGSResource(u32 uiSlot, ID3DShaderResourceView* pRes);
	void SetVSResource(u32 uiSlot, ID3DShaderResourceView* pRes);
#ifdef USE_DX11
	void SetDSResource(u32 uiSlot, ID3DShaderResourceView* pRes);
	void SetHSResource(u32 uiSlot, ID3DShaderResourceView* pRes);
	void SetCSResource(u32 uiSlot, ID3DShaderResourceView* pRes);
#endif

private:
	ID3DShaderResourceView* m_PSViews[CBackend::mtMaxPixelShaderTextures];
	ID3DShaderResourceView* m_GSViews[CBackend::mtMaxGeometryShaderTextures];
	ID3DShaderResourceView* m_VSViews[CBackend::mtMaxVertexShaderTextures];
#ifdef USE_DX11
	ID3DShaderResourceView* m_HSViews[CBackend::mtMaxHullShaderTextures];
	ID3DShaderResourceView* m_DSViews[CBackend::mtMaxDomainShaderTextures];
	ID3DShaderResourceView* m_CSViews[CBackend::mtMaxComputeShaderTextures];
#endif

	u32 m_uiDirtyPSMask;
	u32 m_uiDirtyGSMask;
	u32 m_uiDirtyVSMask;
#ifdef USE_DX11
	u32 m_uiDirtyHSMask;
	u32 m_uiDirtyDSMask;
	u32 m_uiDirtyCSMask;
#endif
};

extern dx10ShaderResourceStateCache SRVSManager;

#endif	//	dx10ShaderResourceStateCache_included
