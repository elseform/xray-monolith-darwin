#pragma once

#include "../../../xrEngine/device.h"
#include "UI_Camera.h"
#include "../../../Layers/xrRender/HWCaps.h"
#include "../../../Layers/xrRender/HW.h"
#include "../../../xrEngine/pure.h"
#include "../../../xrCore/FTimer.h"
#include "EStats.h"
#include "../../../xrEngine/Shader_xrLC.h"
#include "../../../Layers/xrRender/Shader.h"
#include "../../../Layers/xrRender/R_Backend.h"

//---------------------------------------------------------------------------
// refs
class CGameFont;
class CInifile;
class CResourceManager;
#undef CreateWindow
//------------------------------------------------------------------------------
class ECORE_API CEditorRenderDevice;
extern ECORE_API CEditorRenderDevice* EDevice;

#define REContext ((ID3D11DeviceContext1*)EDevice->GetRenderContext())
#define REDevice ((ID3D11Device1*)EDevice->GetRenderDevice())
#define RESwapchainTarget ((ID3D11Texture2D*)EDevice->GetSwapchainTexture())
#define RETarget ((ID3D11Texture2D*)EDevice->GetRenderTexture())
#define REDepth ((ID3D11Texture2D*)EDevice->GetDepthTexture())
#define RESwapchain ((IDXGISwapChain1*)EDevice->GetSwapchain())

DECLARE_MESSAGE(DrawUI);

class ECORE_API CEditorRenderDevice :
	public CRenderDevice
{
	friend class CUI_Camera;
	friend class TUI;

private:
	float m_fNearer;

	ref_shader m_CurrentShader;
	ref_texture SearchIcon;

	void _SetupStates();
	void _Create(IReader* F);
	void _Destroy(BOOL bKeepTextures);

public:
	ref_shader m_WireShader;
	ref_shader m_SelectionShader;

	ref_texture texture_null;
	Fmaterial m_DefaultMat;

	float RenderRadius;
	u32 dwRealWidth, dwRealHeight;
	u32 TargetWidth = 0, TargetHeight = 0;
	float HalfTargetWidth = 0.f, HalfTargetHeight = 0.f;
	BOOL bReady = FALSE;
	float m_RenderArea;
	float m_ScreenQuality;

	u32 dwFillMode;
	u32 dwShadeMode;

	ID3D11Device1* m_pD3DDevice = nullptr;
	ID3D11DeviceContext1* m_pD3DContext = nullptr;
	IDXGISwapChain1* m_pSwapChain = nullptr;
	ID3D11Texture2D* m_pSwapChainTexture = nullptr;
	ID3D11Texture2D* m_pRenderTexture = nullptr;
	ID3D11Texture2D* m_pDepthTexture = nullptr;
	class dxImGuiRender* m_imgui_render = nullptr;
	HRESULT m_lastPresent = E_FAIL;

	RECT NormalWinSize;
	bool NormalWinSizeSaved = false;
	bool isZoomed = false;

public:
	CEditorRenderDevice();
	virtual ~CEditorRenderDevice();


	virtual bool Paused() const { return FALSE; };
	void time_factor(float);
	bool Create();
	void Destroy();
	void Resize(int w, int h, bool maximized);
	void ReloadTextures();
	void UnloadTextures();

	void RenderNearer(float f_Near);
	void ResetNearer();
	bool Begin();
	void End();

	void Initialize(void);
	void ShutDown(void);
	void Reset(IReader* F, BOOL bKeepTextures);

	void MaximizedWindow();
	void ResoreWindow(bool moving);
	void InitWindowStyle();

	virtual void DumpResourcesMemoryUsage()
	{
	}

	IC float GetRenderArea() { return m_RenderArea; }
	// Sprite rendering
	IC float _x2real(float x)
	{
		return (x + 1) * TargetWidth * 0.5f;
	}

	IC float _y2real(float y)
	{
		return (y + 1) * TargetHeight * 0.5f;
	}

	// draw
	void SetShader(ref_shader sh) { m_CurrentShader = sh; }
	ref_shader GetShader() { return m_CurrentShader; }
	void DP(D3DPRIMITIVETYPE pt, ref_geom geom, u32 startV, u32 pc);
	void DIP(D3DPRIMITIVETYPE pt, ref_geom geom, u32 baseV, u32 startV, u32 countV, u32 startI, u32 PC);

	IC void SetRS(D3DRENDERSTATETYPE, u32)
	{
	}

	IC void SetSS(u32, D3DSAMPLERSTATETYPE, u32)
	{
	}

	IC void LightEnable(u32, BOOL)
	{
	}

	IC void SetLight(u32, Flight&)
	{
	}

	IC void SetMaterial(Fmaterial&)
	{
	}

	IC void ResetMaterial()
	{
	}

	// update
	void UpdateView();
	void FrameMove();

	bool MakeScreenshot(U32Vec& pixels, u32 width, u32 height);


	void InitTimer();

	// Mode control
	void Pause(BOOL bOn, BOOL bTimer, BOOL bSound, LPCSTR reason)
	{
	}

	void PreCache(u32 amount, bool b_draw_loadscreen, bool b_wait_user_input)
	{
	}

	virtual void Clear();

public:
	Shader_xrLC_LIB ShaderXRLC;

	// camera
	CRegistrator<pureDrawUI> seqDrawUI;

	// Dependent classes
	CResourceManager* Resources;

private:
	virtual void _BCL AddSeqFrame(pureFrame* f, bool mt);
	virtual void _BCL RemoveSeqFrame(pureFrame* f);

public:
	HWND GetHWND() const;
	void CreateWindow();
	void DestryWindow();
	void Reset(bool precache);
	bool IsEditorMode() { return true; }
	void PrepareImGuiTarget();
	void ApplyEditorImGuiFrame();
	void ResizeSwapchain(int w, int h);
	HRESULT LastPresentResult() const { return m_lastPresent; }

	void* GetRenderDevice() const { return m_pD3DDevice; }
	void* GetRenderContext() const { return m_pD3DContext; }
	void* GetRenderTexture() const { return m_pRenderTexture; }
	void* GetDepthTexture() const { return m_pDepthTexture; }
	void* GetSwapchainTexture() const { return m_pSwapChainTexture; }
	void* GetSwapchain() const { return m_pSwapChain; }
};

inline ID3D11Texture2D* EditorCreateTexture2D(u32 w, u32 h, const void* pixels = nullptr, u32 pitch = 0)
{
	if (!REDevice || !w || !h)
		return nullptr;
	D3D11_TEXTURE2D_DESC desc = {};
	desc.Width = w;
	desc.Height = h;
	desc.MipLevels = 1;
	desc.ArraySize = 1;
	desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	D3D11_SUBRESOURCE_DATA data = {};
	data.pSysMem = pixels;
	data.SysMemPitch = pitch ? pitch : w * 4;
	ID3D11Texture2D* texture = nullptr;
	R_CHK(REDevice->CreateTexture2D(&desc, pixels ? &data : nullptr, &texture));
	return texture;
}

inline void EditorUpdateTexture2D(ID3D11Texture2D* texture, u32 w, u32 h, const void* pixels, u32 pitch = 0)
{
	if (!texture || !REContext || !pixels || !w || !h)
		return;
	REContext->UpdateSubresource(texture, 0, nullptr, pixels, pitch ? pitch : w * 4, 0);
}

// video
enum
{
	rsFilterLinear = (1ul << 20ul),
	rsEdgedFaces = (1ul << 21ul),
	rsRenderTextures = (1ul << 22ul),
	rsFog = (1ul << 24ul),
	rsRenderRealTime = (1ul << 25ul),
	rsDrawGrid = (1ul << 26ul),
	rsDrawSafeRect = (1ul << 27ul),
	rsMuteSounds = (1ul << 28ul),
	rsEnvironment = (1ul << 29ul),
	rsDrawAxis = (1ul << 30ul),
	rsDisableAxisCube = (1ul << 31ul),
};

#define DEFAULT_CLEARCOLOR 0x00555555

#define REQ_CREATE()	if (!EDevice->bReady)	return;
#define REQ_DESTROY()	if (EDevice->bReady)	return;

#include "../../../Layers/xrRender/R_Backend_Runtime.h"
