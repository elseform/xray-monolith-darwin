#include "stdafx.h"
#include "dx10SamplerStateCache.h"

#include "../dx10StateUtils.h"

using dx10StateUtils::operator==;

dx10SamplerStateCache SSManager;

dx10SamplerStateCache::dx10SamplerStateCache():
	m_uiMaxAnisotropy(1), m_uActiveBias(0)
{
	m_fMipLODBias[0] = m_fMipLODBias[1] = 0.0f;
	static const int iMaxRSStates = 10;
	m_StateArray.reserve(iMaxRSStates);
	ResetDeviceState();
}

dx10SamplerStateCache::~dx10SamplerStateCache()
{
	ClearStateArray();
}

dx10SamplerStateCache::SHandle dx10SamplerStateCache::GetState(D3D_SAMPLER_DESC& desc)
{
	SHandle hResult;

	//	MaxAnisitropy is reset by ValidateState if not aplicable
	//	to the filter mode used.
	desc.MaxAnisotropy = m_uiMaxAnisotropy;
	desc.MipLODBias = m_fMipLODBias[0];
	dx10StateUtils::ValidateState(desc);

	u32 crc = dx10StateUtils::GetHash(desc);

	hResult = FindState(desc, crc);

	if (hResult == hInvalidHandle)
	{
		StateRecord rec;
		rec.m_crc = crc;
		CreateVariants(desc, rec);
		hResult = m_StateArray.size();
		m_StateArray.push_back(rec);
	}

	return hResult;
}

void dx10SamplerStateCache::CreateState(StateDecs desc, IDeviceState** ppIState)
{
	CHK_DX(HW.pDevice->CreateSamplerState( &desc, ppIState));
}

//	desc carries the base bias. The scene variant shares the base object when
//	both biases match.
void dx10SamplerStateCache::CreateVariants(StateDecs desc, StateRecord& rec)
{
	desc.MipLODBias = m_fMipLODBias[0];
	CreateState(desc, &rec.m_pVariant[0]);
	if (m_fMipLODBias[1] == m_fMipLODBias[0])
	{
		rec.m_pVariant[1] = rec.m_pVariant[0];
		rec.m_pVariant[1]->AddRef();
	}
	else
	{
		desc.MipLODBias = m_fMipLODBias[1];
		CreateState(desc, &rec.m_pVariant[1]);
	}
	rec.m_pState = rec.m_pVariant[m_uActiveBias];
}

void dx10SamplerStateCache::ReleaseVariants(StateRecord& rec)
{
	_RELEASE(rec.m_pVariant[0]);
	_RELEASE(rec.m_pVariant[1]);
	rec.m_pState = NULL;
}

dx10SamplerStateCache::SHandle dx10SamplerStateCache::FindState(const StateDecs& desc, u32 StateCRC)
{
	u32 res = 0xffffffff;
	u32 i = 0;
	for (; i < m_StateArray.size(); ++i)
	{
		if (m_StateArray[i].m_crc == StateCRC)
		{
			StateDecs descCandidate;
			m_StateArray[i].m_pVariant[0]->GetDesc(&descCandidate);
			if (descCandidate == desc)
				//return i;
				//	TEST
			{
				//return i;
				res = i;
				break;
			}
			//else
			//{
			//	VERIFY(0);
			//}
		}
	}

	return res != 0xffffffff ? i : (u32)hInvalidHandle;
}

void dx10SamplerStateCache::ClearStateArray()
{
	for (u32 i = 0; i < m_StateArray.size(); ++i)
	{
		ReleaseVariants(m_StateArray[i]);
	}

	m_StateArray.clear_not_free();
}

bool dx10SamplerStateCache::PrepareSamplerStates(
	HArray& samplers,
	ID3DSamplerState* pSS[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT],
	SHandle pCurrentState[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT],
	u32& uiMin,
	u32& uiMax
) const
{
	ZeroMemory(pSS, sizeof(pSS[0])*D3D_COMMONSHADER_SAMPLER_SLOT_COUNT);

	const u32 count = _min((u32)samplers.size(), (u32)D3D_COMMONSHADER_SAMPLER_SLOT_COUNT);
	for (u32 i = 0; i < count; ++i)
	{
		const SHandle h = samplers[i];
		if (h != hInvalidHandle)
		{
			VERIFY(h < m_StateArray.size());
			pSS[i] = m_StateArray[h].m_pState;
		}
		pCurrentState[i] = h;
	}
	for (u32 i = count; i < D3D_COMMONSHADER_SAMPLER_SLOT_COUNT; ++i)
		pCurrentState[i] = (SHandle)hInvalidHandle;

	//	Always rebind every slot. Device sampler state can change outside this
	//	cache (DXMT/MetalFX upscaler, ImGui, direct binds), so a skip-unchanged
	//	shadow goes stale and later draws sample with the wrong state (native port).
	uiMin = 0;
	uiMax = D3D_COMMONSHADER_SAMPLER_SLOT_COUNT - 1;
	return true;
}

void dx10SamplerStateCache::VSApplySamplers(HArray& samplers)
{
	ID3DSamplerState* pSS[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT];
	u32 uiMin;
	u32 uiMax;
	if (PrepareSamplerStates(samplers, pSS, m_aVSSamplers, uiMin, uiMax))
		HW.pContext->VSSetSamplers(uiMin, uiMax - uiMin + 1, &pSS[uiMin]);
}

void dx10SamplerStateCache::PSApplySamplers(HArray& samplers)
{
	ID3DSamplerState* pSS[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT];
	u32 uiMin;
	u32 uiMax;
	if (PrepareSamplerStates(samplers, pSS, m_aPSSamplers, uiMin, uiMax))
		HW.pContext->PSSetSamplers(uiMin, uiMax - uiMin + 1, &pSS[uiMin]);
}

void dx10SamplerStateCache::GSApplySamplers(HArray& samplers)
{
	ID3DSamplerState* pSS[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT];
	u32 uiMin;
	u32 uiMax;
	if (PrepareSamplerStates(samplers, pSS, m_aGSSamplers, uiMin, uiMax))
		HW.pContext->GSSetSamplers(uiMin, uiMax - uiMin + 1, &pSS[uiMin]);
}

#ifdef USE_DX11
void dx10SamplerStateCache::HSApplySamplers(HArray& samplers)
{
	ID3DSamplerState* pSS[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT];
	u32 uiMin;
	u32 uiMax;
	if (PrepareSamplerStates(samplers, pSS, m_aHSSamplers, uiMin, uiMax))
		HW.pContext->HSSetSamplers(uiMin, uiMax - uiMin + 1, &pSS[uiMin]);
}

void dx10SamplerStateCache::DSApplySamplers(HArray& samplers)
{
	ID3DSamplerState* pSS[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT];
	u32 uiMin;
	u32 uiMax;
	if (PrepareSamplerStates(samplers, pSS, m_aDSSamplers, uiMin, uiMax))
		HW.pContext->DSSetSamplers(uiMin, uiMax - uiMin + 1, &pSS[uiMin]);
}

void dx10SamplerStateCache::CSApplySamplers(HArray& samplers)
{
	ID3DSamplerState* pSS[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT];
	u32 uiMin;
	u32 uiMax;
	if (PrepareSamplerStates(samplers, pSS, m_aCSSamplers, uiMin, uiMax))
		HW.pContext->CSSetSamplers(uiMin, uiMax - uiMin + 1, &pSS[uiMin]);
}
#endif


void dx10SamplerStateCache::SetMaxAnisotropy(u32 uiMaxAniso)
{
	clamp(uiMaxAniso, (u32)1, (u32)16);

	if (m_uiMaxAnisotropy == uiMaxAniso)
		return;

	m_uiMaxAnisotropy = uiMaxAniso;

	for (u32 i = 0; i < m_StateArray.size(); ++i)
	{
		StateRecord& rec = m_StateArray[i];
		StateDecs desc;

		if (!rec.m_pVariant[0])
			continue;

		rec.m_pVariant[0]->GetDesc(&desc);

		//	MaxAnisitropy is reset by ValidateState if not aplicable
		//	to the filter mode used.
		//	Reason: all checks for aniso applicability are done
		//	in ValidateState.
		desc.MaxAnisotropy = m_uiMaxAnisotropy;
		dx10StateUtils::ValidateState(desc);

		//	This can cause fragmentation if called too often
		ReleaseVariants(rec);
		CreateVariants(desc, rec);
	}

	InvalidateBoundSamplers();
}

void dx10SamplerStateCache::SetMipLODBias(float baseBias, float sceneBias)
{
	if (m_fMipLODBias[0] == baseBias && m_fMipLODBias[1] == sceneBias)
		return;

	m_fMipLODBias[0] = baseBias;
	m_fMipLODBias[1] = sceneBias;

	for (u32 i = 0; i < m_StateArray.size(); ++i)
	{
		StateRecord& rec = m_StateArray[i];
		StateDecs desc;

		if (!rec.m_pVariant[0])
			continue;

		rec.m_pVariant[0]->GetDesc(&desc);
		dx10StateUtils::ValidateState(desc);

		//	This can cause fragmentation if called too often
		ReleaseVariants(rec);
		CreateVariants(desc, rec);
	}

	InvalidateBoundSamplers();
}

void dx10SamplerStateCache::SetSceneMipBias(bool scene)
{
	const u32 active = scene ? 1 : 0;
	if (m_uActiveBias == active)
		return;

	m_uActiveBias = active;
	if (m_fMipLODBias[0] == m_fMipLODBias[1])
		return;

	for (u32 i = 0; i < m_StateArray.size(); ++i)
		m_StateArray[i].m_pState = m_StateArray[i].m_pVariant[active];

	InvalidateBoundSamplers();
}


void dx10SamplerStateCache::ResetDeviceState()
{
	for (int i = 0; i < sizeof(m_aPSSamplers) / sizeof(m_aPSSamplers[0]); ++i)
	{
		m_aPSSamplers[i] = (SHandle)hInvalidHandle;
		m_aVSSamplers[i] = (SHandle)hInvalidHandle;
		m_aGSSamplers[i] = (SHandle)hInvalidHandle;
#ifdef USE_DX11
		m_aHSSamplers[i] = (SHandle)hInvalidHandle;
		m_aDSSamplers[i] = (SHandle)hInvalidHandle;
		m_aCSSamplers[i] = (SHandle)hInvalidHandle;
#endif
	}
}

void dx10SamplerStateCache::InvalidateBoundSamplers()
{
	for (int i = 0; i < sizeof(m_aPSSamplers) / sizeof(m_aPSSamplers[0]); ++i)
	{
		m_aPSSamplers[i] = (SHandle)hUnknownHandle;
		m_aVSSamplers[i] = (SHandle)hUnknownHandle;
		m_aGSSamplers[i] = (SHandle)hUnknownHandle;
#ifdef USE_DX11
		m_aHSSamplers[i] = (SHandle)hUnknownHandle;
		m_aDSSamplers[i] = (SHandle)hUnknownHandle;
		m_aCSSamplers[i] = (SHandle)hUnknownHandle;
#endif
	}
}
