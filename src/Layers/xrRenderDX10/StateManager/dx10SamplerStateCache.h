#ifndef	dx10SamplerStateCache_included
#define	dx10SamplerStateCache_included
#pragma once


class dx10SamplerStateCache
{
public:
	enum
	{
		hInvalidHandle = 0xFFFFFFFF,
		//	Bound-state marker that never matches a real or invalid handle
		hUnknownHandle = 0xFFFFFFFE
	};

	//	State handle
	typedef u32 SHandle;
	typedef xr_vector<SHandle> HArray;
public:
	dx10SamplerStateCache();
	~dx10SamplerStateCache();

	void ClearStateArray();

	SHandle GetState(D3D_SAMPLER_DESC& desc);

	void VSApplySamplers(HArray& samplers);
	void PSApplySamplers(HArray& samplers);
	void GSApplySamplers(HArray& samplers);
#ifdef USE_DX11
	void HSApplySamplers(HArray& samplers);
	void DSApplySamplers(HArray& samplers);
	void CSApplySamplers(HArray& samplers);
#endif

	void SetMaxAnisotropy(u32 uiMaxAniso);
	//	Scene bias applies only to geometry passes rendered at scene resolution
	//	(G-buffer, forward, sky, water, distortion); see SceneMipBiasScope.
	//	Full-screen lighting, combine, post, HUD and UI use the base bias.
	//	Each record keeps both variants, so switching only swaps pointers.
	void SetMipLODBias(float baseBias, float sceneBias);
	void SetSceneMipBias(bool scene);

	//	Marks all device sample as unused
	void ResetDeviceState();

	//	Forces the next Apply on every stage to rebind its samplers. Call after
	//	samplers were bound outside this cache or the state objects were recreated.
	void InvalidateBoundSamplers();

	//	Private declarations
private:
	typedef ID3DSamplerState IDeviceState;
	typedef D3D_SAMPLER_DESC StateDecs;

	struct StateRecord
	{
		u32 m_crc;
		IDeviceState* m_pState; // active variant
		IDeviceState* m_pVariant[2]; // 0 = base bias, 1 = scene bias
	};

private:
	void CreateState(StateDecs desc, IDeviceState** ppIState);
	void CreateVariants(StateDecs desc, StateRecord& rec);
	void ReleaseVariants(StateRecord& rec);
	SHandle FindState(const StateDecs& desc, u32 StateCRC);

	bool PrepareSamplerStates(
		HArray& samplers,
		ID3DSamplerState* pSS[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT],
		SHandle pCurrentState[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT],
		u32& uiMin,
		u32& uiMax
	) const;

	//	Private data
private:
	//	This must be cleared on device destroy
	xr_vector<StateRecord> m_StateArray;

	SHandle m_aPSSamplers[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT];
	SHandle m_aVSSamplers[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT];
	SHandle m_aGSSamplers[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT];
#ifdef USE_DX11
	SHandle m_aHSSamplers[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT];
	SHandle m_aDSSamplers[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT];
	SHandle m_aCSSamplers[D3D_COMMONSHADER_SAMPLER_SLOT_COUNT];
#endif

	u32 m_uiMaxAnisotropy;
	float m_fMipLODBias[2];
	u32 m_uActiveBias;
};

extern dx10SamplerStateCache SSManager;

//	Turns the scene mip bias on for one geometry pass and back to the base bias
//	on exit. Full-screen passes must stay outside: shaders read explicit mips
//	(SampleLevel) there, and the sampler bias shifts those too (native port).
//	No-op when both biases match (fixed mode, Windows).
struct SceneMipBiasScope
{
	explicit SceneMipBiasScope(bool on) { SSManager.SetSceneMipBias(on); }
	~SceneMipBiasScope() { SSManager.SetSceneMipBias(false); }
	SceneMipBiasScope(const SceneMipBiasScope&) = delete;
	SceneMipBiasScope& operator=(const SceneMipBiasScope&) = delete;
};

#endif	//	dx10SamplerStateCache_included
