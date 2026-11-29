#include "stdafx.h"
#include "dx10ShaderResourceStateCache.h"
#include <bit>

dx10ShaderResourceStateCache SRVSManager;

dx10ShaderResourceStateCache::dx10ShaderResourceStateCache()
{
	ResetDeviceState();
}

void dx10ShaderResourceStateCache::ResetDeviceState()
{
	ZeroMemory(m_PSViews, sizeof(m_PSViews));
	ZeroMemory(m_GSViews, sizeof(m_GSViews));
	ZeroMemory(m_VSViews, sizeof(m_VSViews));
#ifdef USE_DX11
	ZeroMemory(m_HSViews, sizeof(m_HSViews));
	ZeroMemory(m_DSViews, sizeof(m_DSViews));
	ZeroMemory(m_CSViews, sizeof(m_CSViews));
#endif

	m_uiDirtyPSMask = 0;
	m_uiDirtyGSMask = 0;
	m_uiDirtyVSMask = 0;
#ifdef USE_DX11
	m_uiDirtyHSMask = 0;
	m_uiDirtyDSMask = 0;
	m_uiDirtyCSMask = 0;
#endif
}

void dx10ShaderResourceStateCache::Apply()
{
	if (m_uiDirtyPSMask)
	{
		const u32 uiMin = std::countr_zero(m_uiDirtyPSMask);
		const u32 uiMax = 31u - std::countl_zero(m_uiDirtyPSMask);
		HW.pContext->PSSetShaderResources(uiMin, uiMax - uiMin + 1, &m_PSViews[uiMin]);
		m_uiDirtyPSMask = 0;
	}

	if (m_uiDirtyGSMask)
	{
		const u32 uiMin = std::countr_zero(m_uiDirtyGSMask);
		const u32 uiMax = 31u - std::countl_zero(m_uiDirtyGSMask);
		HW.pContext->GSSetShaderResources(uiMin, uiMax - uiMin + 1, &m_GSViews[uiMin]);
		m_uiDirtyGSMask = 0;
	}

	if (m_uiDirtyVSMask)
	{
		const u32 uiMin = std::countr_zero(m_uiDirtyVSMask);
		const u32 uiMax = 31u - std::countl_zero(m_uiDirtyVSMask);
		HW.pContext->VSSetShaderResources(uiMin, uiMax - uiMin + 1, &m_VSViews[uiMin]);
		m_uiDirtyVSMask = 0;
	}

#ifdef USE_DX11
	if (m_uiDirtyHSMask)
	{
		const u32 uiMin = std::countr_zero(m_uiDirtyHSMask);
		const u32 uiMax = 31u - std::countl_zero(m_uiDirtyHSMask);
		HW.pContext->HSSetShaderResources(uiMin, uiMax - uiMin + 1, &m_HSViews[uiMin]);
		m_uiDirtyHSMask = 0;
	}

	if (m_uiDirtyDSMask)
	{
		const u32 uiMin = std::countr_zero(m_uiDirtyDSMask);
		const u32 uiMax = 31u - std::countl_zero(m_uiDirtyDSMask);
		HW.pContext->DSSetShaderResources(uiMin, uiMax - uiMin + 1, &m_DSViews[uiMin]);
		m_uiDirtyDSMask = 0;
	}

	if (m_uiDirtyCSMask)
	{
		const u32 uiMin = std::countr_zero(m_uiDirtyCSMask);
		const u32 uiMax = 31u - std::countl_zero(m_uiDirtyCSMask);
		HW.pContext->CSSetShaderResources(uiMin, uiMax - uiMin + 1, &m_CSViews[uiMin]);
		m_uiDirtyCSMask = 0;
	}
#endif
}

void dx10ShaderResourceStateCache::SetPSResource(u32 uiSlot, ID3DShaderResourceView* pRes)
{
	VERIFY(uiSlot<CBackend::mtMaxPixelShaderTextures);

	if (m_PSViews[uiSlot] != pRes)
	{
		m_PSViews[uiSlot] = pRes;
		m_uiDirtyPSMask |= (1u << uiSlot);
	}
}

void dx10ShaderResourceStateCache::SetGSResource(u32 uiSlot, ID3DShaderResourceView* pRes)
{
	VERIFY(uiSlot<CBackend::mtMaxGeometryShaderTextures);

	if (m_GSViews[uiSlot] != pRes)
	{
		m_GSViews[uiSlot] = pRes;
		m_uiDirtyGSMask |= (1u << uiSlot);
	}
}

void dx10ShaderResourceStateCache::SetVSResource(u32 uiSlot, ID3DShaderResourceView* pRes)
{
	VERIFY(uiSlot<CBackend::mtMaxVertexShaderTextures);

	if (m_VSViews[uiSlot] != pRes)
	{
		m_VSViews[uiSlot] = pRes;
		m_uiDirtyVSMask |= (1u << uiSlot);
	}
}

#ifdef USE_DX11
void dx10ShaderResourceStateCache::SetHSResource(u32 uiSlot, ID3DShaderResourceView* pRes)
{
	VERIFY(uiSlot<CBackend::mtMaxHullShaderTextures);

	if (m_HSViews[uiSlot] != pRes)
	{
		m_HSViews[uiSlot] = pRes;
		m_uiDirtyHSMask |= (1u << uiSlot);
	}
}

void dx10ShaderResourceStateCache::SetDSResource(u32 uiSlot, ID3DShaderResourceView* pRes)
{
	VERIFY(uiSlot<CBackend::mtMaxHullShaderTextures);

	if (m_DSViews[uiSlot] != pRes)
	{
		m_DSViews[uiSlot] = pRes;
		m_uiDirtyDSMask |= (1u << uiSlot);
	}
}

void dx10ShaderResourceStateCache::SetCSResource(u32 uiSlot, ID3DShaderResourceView* pRes)
{
	VERIFY(uiSlot<CBackend::mtMaxComputeShaderTextures);

	if (m_CSViews[uiSlot] != pRes)
	{
		m_CSViews[uiSlot] = pRes;
		m_uiDirtyCSMask |= (1u << uiSlot);
	}
}
#endif
