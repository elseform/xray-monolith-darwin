//---------------------------------------------------------------------------
#include "stdafx.h"

#include "../xrEngine/GameFont.h"
#include "ImageManager.h"
#include "ui_main.h"
#include "render.h"
#include "../Engine/XrGameMaterialLibraryEditors.h"
#include "../Layers/xrRender/ResourceManager.h"
#include "../Layers/xrRender/dxRenderDeviceRender.h"
#include "../Layers/xrRender/dxImGuiRender.h"
#include "UI_ToolsCustom.h"
#include "SoundProcessor.h"
#include "editor_imgui.h"
#include "editor_launch.h"
#include "xr_window_platform.h"
#include <filesystem>
#include <imgui.h>

DECLARE_RP(DrawUI);
extern bool g_bIsEditor;

extern int	rsDVB_Size;
extern int	rsDIB_Size;

//CStatsPhysics* _BCL			CEditorRenderDevice::StatPhysics() { return Statistic; }
void	   _BCL			CEditorRenderDevice::AddSeqFrame(pureFrame* f, bool mt) { seqFrame.Add(f, REG_PRIORITY_LOW); }
void	   _BCL			CEditorRenderDevice::RemoveSeqFrame(pureFrame* f) { seqFrame.Remove(f); }

extern ENGINE_API xr_atomic_bool g_bRendering;
//---------------------------------------------------------------------------
#include <luabind/luabind.hpp>

static LPVOID __cdecl luabind_allocator(
	luabind::memory_allocation_function_parameter const,
	void const* const pointer,
	size_t const size
)
{
	if (!size)
	{
		LPVOID	non_const_pointer = const_cast<LPVOID>(pointer);
		xr_free(non_const_pointer);
		return	(0);
	}

	if (!pointer)
	{
		return	(Memory.mem_alloc(size));
	}

	LPVOID non_const_pointer = const_cast<LPVOID>(pointer);
	return (Memory.mem_realloc(non_const_pointer, size));
}

static void setup_luabind_allocator()
{
	luabind::allocator = &luabind_allocator;
	luabind::allocator_parameter = 0;
}


CEditorRenderDevice::CEditorRenderDevice()
{
	RenderRadius = 400;
	psDeviceFlags.assign(rsStatistic|rsFilterLinear|rsFog|rsDrawGrid);
// dynamic buffer size
	rsDVB_Size		= 1024 * 16;
	rsDIB_Size		= 2048;
// default initialization
    m_ScreenQuality = 1.f;
	//dwMaximized = 0;
    TargetWidth = TargetHeight = 256;
	HalfTargetWidth = HalfTargetHeight = 128;
	dwRealWidth = dwRealHeight = 256;
	mProject.identity();
    mFullTransform.identity();
    mView.identity	();
	m_WireShader	= 0;
	m_SelectionShader = 0;

    b_is_Ready 			= FALSE;
	b_is_Active			= FALSE;

	// Engine flow-control
	fTimeDelta		= 0;
	fTimeGlobal		= 0;
	dwTimeDelta		= 0;
	dwTimeGlobal	= 0;

	dwFillMode		= D3DFILL_SOLID;
    dwShadeMode		= D3DSHADE_GOURAUD;

    m_CurrentShader	= 0;
    //pSystemFont		= 0;

	fASPECT 		= 1.f;
	fFOV 			= 60.f;
    dwPrecacheFrame = 0;
	GameMaterialLibraryEditors = new XrGameMaterialLibraryEditors();
	PGMLib = GameMaterialLibraryEditors;

	DevicePtr = this;
	g_bIsEditor = true;

	setup_luabind_allocator();
}

CEditorRenderDevice::~CEditorRenderDevice()
{
	VERIFY(!b_is_Ready);
	GameMaterialLibraryEditors = nullptr;
}

#include "../../../Include/xrAPI/xrAPI.h"
#include "../../../Layers/xrRender/dxRenderFactory.h"
#include "../../../Layers/xrRender/dxUIRender.h"
#include "../../../Layers/xrRender/dxDebugRender.h"

typedef void __cdecl ttapi_Done_func(void);

void CEditorRenderDevice::Initialize()
{
    m_DefaultMat.set(1,1,1);

	RenderFactory = &RenderFactoryImpl;
	Render = &RImplementation;
	UIRender = &UIRenderImpl;

#ifdef DEBUG_DRAW
	DRender = &DebugRenderImpl;
#endif

	// compiler shader
    string_path fn;
    FS.update_path(fn,_game_data_,"shaders_xrlc.xr");
    if (FS.exist(fn)){
    	ShaderXRLC.Load(fn);
    }else{
    	ELog.DlgMsg(mtInformation,"Can't find file '%s'",fn);
    }
	CreateWindow();


	// Startup shaders
	Create();

    ::RImplementation.Initialize();
	UIRenderImpl.CreateUIGeom();

	Resize(EPrefs->start_w, EPrefs->start_h, EPrefs->start_maximized);


	if (psDeviceFlags.test(mtSound))
	{
		Device.seqFrameMT.Add(&ESoundProcessor);
	}
	else
	{
		Device.seqFrame.Add(&ESoundProcessor);
	}
}

void CEditorRenderDevice::ShutDown()
{
	UIRenderImpl.DestroyUIGeom();
	::RImplementation.ShutDown	();

	ShaderXRLC.Unload	();

	// destroy context
	Destroy();
	DestryWindow();

	if (psDeviceFlags.test(mtSound))
	{
		Device.seqFrameMT.Remove(&ESoundProcessor);
	}
	else
	{
		Device.seqFrame.Remove(&ESoundProcessor);
	}
}

void CEditorRenderDevice::InitTimer()
{
	Timer_MM_Delta = 0;
	{
		u32 time_mm = clock();
		while (clock() == time_mm);			// wait for next tick
		u32 time_system = clock();
		u32 time_local = TimerAsync();
		Timer_MM_Delta = time_system - time_local;
	}
}

void CEditorRenderDevice::Clear()
{
	float color[4] = { 0.33f, 0.33f, 0.33f, 1.f };
	if (EPrefs)
	{
		color[0] = color_get_R(EPrefs->scene_clear_color) / 255.f;
		color[1] = color_get_G(EPrefs->scene_clear_color) / 255.f;
		color[2] = color_get_B(EPrefs->scene_clear_color) / 255.f;
		color[3] = color_get_A(EPrefs->scene_clear_color) / 255.f;
	}
	if (!REContext)
		return;

	ID3D11RenderTargetView* rtv = nullptr;
	ID3D11DepthStencilView* dsv = nullptr;
	REContext->OMGetRenderTargets(1, &rtv, &dsv);
	if (rtv)
		REContext->ClearRenderTargetView(rtv, color);
	if (dsv)
		REContext->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
	if (rtv)
		rtv->Release();
	if (dsv)
		dsv->Release();
}

//---------------------------------------------------------------------------
void CEditorRenderDevice::RenderNearer(float n){
    mProject._43=m_fNearer-n;
    RCache.set_xform_project(mProject);
}
void CEditorRenderDevice::ResetNearer(){
    mProject._43=m_fNearer;
    RCache.set_xform_project(mProject);
}
//---------------------------------------------------------------------------
bool CEditorRenderDevice::Create()
{
	if (b_is_Ready)	return false;

	TimerGlobal.Start();
	//Statistic = EStatistic;
	ELog.Msg(mtInformation,"Starting RENDER device...");


	//HW.CreateDevice		(m_hWnd, true);
	if (UI)
	{
		string_path 		ini_path;
		string_path			ini_name;
		xr_strcpy			(ini_name, UI->EditorName());
		xr_strcat			(ini_name, "_imgui.ini");
		FS.update_path(ini_path, "$app_data_root$", ini_name);
		editor_map_write_path(ini_path, sizeof(ini_path));
		const bool has_ini = xr_editor_output_active()
			? std::filesystem::exists(ini_path)
			: FS.exist(ini_path) != nullptr;

		if (!has_ini)
			UI->ResetUI();

		if (m_pD3DDevice)
		{
			const char* ini_arg = (has_ini || xr_editor_output_active()) ? ini_path : nullptr;
			UI->Initialize(m_hWnd, m_pD3DDevice, ini_arg);
			if (!m_imgui_render)
				m_imgui_render = new dxImGuiRender();
			m_imgui_render->OnDeviceCreate(UI->GetImGuiContext());
			UI->SetRenderBackend(m_imgui_render);
		}
	}
	
	// after creation
	dwFrame				= 0;

	string_path 		sh;
    FS.update_path		(sh,_game_data_,"shaders.xr");

    IReader* F			= 0;
	if (FS.exist(sh))
		F				= FS.r_open(0,sh);
	Resources			= new CResourceManager	();

    // if build options - load textures immediately
    if (strstr(Core.Params,"-build")||strstr(Core.Params,"-ebuild"))
        EDevice->Resources->DeferredLoad(FALSE);

	g_FontManager = new CEditorFontManager();

    _Create				(F);
	FS.r_close			(F);

	::Render->create();

	g_FontManager->InitializeFonts();

	Statistic = new CEStats();
	Device.Statistic = Statistic;

	ELog.Msg			(mtInformation, "D3D: initialized");

	return true;
}

//---------------------------------------------------------------------------
void CEditorRenderDevice::Destroy()
{
	if (!b_is_Ready) return;
	ELog.Msg(mtInformation, "Destroying Direct3D...");

	SearchIcon.destroy();
	::Render->destroy();
	// before destroy
	_Destroy(FALSE);

	xr_delete(Resources);

	if (m_imgui_render)
	{
		m_imgui_render->OnDeviceDestroy();
		if (UI)
			UI->SetRenderBackend(nullptr);
		xr_delete(m_imgui_render);
	}

	if (UI)
		UI->Destroy();

	ELog.Msg(mtInformation, "D3D: device cleared");
}

//---------------------------------------------------------------------------
void CEditorRenderDevice::_SetupStates()
{
	ResetMaterial();
}

//---------------------------------------------------------------------------
void CEditorRenderDevice::_Create(IReader* F)
{
	b_is_Ready = TRUE;
	bReady = TRUE;

	// General Render States
    _SetupStates		();
    
    RCache.OnDeviceCreate		();
	Resources->OnDeviceCreate	(F);
	::RImplementation.OnDeviceCreate	();

    m_WireShader.create			("editor\\wire");
    m_SelectionShader.create	("editor\\selection");

	texture_null.create("ed\\ed_nodata");
	texture_null->Load();
	UIChooseForm::SetNullTexture(EditorImTexture(texture_null->pSurface));

	// signal another objects
    UI->OnDeviceCreate			();       

	EDevice->InitWindowStyle();
}

void CEditorRenderDevice::_Destroy(BOOL	bKeepTextures)
{
	b_is_Ready = FALSE;
	bReady = FALSE;
    m_CurrentShader				= 0;

    UI->OnDeviceDestroy			();

	m_WireShader.destroy		();
	m_SelectionShader.destroy	();
	texture_null.destroy		();

	::RImplementation.Models->OnDeviceDestroy	();

	Resources->OnDeviceDestroy	(bKeepTextures);

	RCache.OnDeviceDestroy		();
	::RImplementation.OnDeviceDestroy	();
}

//---------------------------------------------------------------------------
void  CEditorRenderDevice::Resize(int w, int h, bool maximized)
{
	m_RenderArea = w * h;

	dwRealWidth = w;
	dwRealHeight = h;

	Reset(false);
	UI->RedrawScene();
}

void CEditorRenderDevice::Reset(bool)
{
	u32 tm_start = TimerAsync();
	SearchIcon.destroy();

	Resources->reset_begin();
	Resources->DeferredUnload();
	UI->ResetBegin();

	Memory.mem_compact();
	dwWidth = dwRealWidth;
	dwHeight = dwRealHeight;

	Resources->reset_end();
	Resources->DeferredUpload();

	UI->ResetEnd(GetRenderDevice());
	_SetupStates();

	UIChooseForm::SetNullTexture(EditorImTexture(texture_null->pSurface));

	SearchIcon = EDevice->Resources->_CreateTexture("ed\\content_browser\\search");
	if (SearchIcon)
	{
		SearchIcon->Load();
		GUIManager->SearchIcon = SearchIcon->pSurface;
	}
	u32 tm_end = TimerAsync();
	Msg("*** RESET [%d ms]", tm_end - tm_start);
}

void CEditorRenderDevice::Reset(IReader* F, BOOL bKeepTextures)
{
	CTimer tm;
	tm.Start();
	_Destroy(bKeepTextures);
	_Create(F);
	Msg("*** RESET [%d ms]", tm.GetElapsed_ms());
}

void CEditorRenderDevice::MaximizedWindow()
{
	isZoomed = true;
}


void CEditorRenderDevice::ResoreWindow(bool moving)
{
	(void)moving;
	isZoomed = false;
}


bool CEditorRenderDevice::Begin()
{
	VERIFY(b_is_Ready);
	mFullTransform_saved = mFullTransform;
	mProject_saved = mProject;
	mView_saved = mView;
	vCameraPosition_saved = vCameraPosition;
	if (!REDevice)
		return FALSE;

	VERIFY(FALSE == g_bRendering);
	Clear();

	RCache.OnFrameBegin();
	g_bRendering = TRUE;
	return		TRUE;
}

//---------------------------------------------------------------------------
void CEditorRenderDevice::End()
{
	VERIFY(b_is_Ready);
	g_bRendering = 	FALSE;
	// end scene
	RCache.OnFrameEnd();
	if (HW.m_pSwapChain)
		m_lastPresent = HW.m_pSwapChain->Present(1, 0);
}

void CEditorRenderDevice::UpdateView()
{
// set camera matrix
	if (!Tools->UpdateCamera())
	{
		UI->CurrentView().m_Camera.GetView(mView);
	}
    RCache.set_xform_view(mView);
    mFullTransform.mul(mProject,mView);

// frustum culling sets
    ::Render->ViewBase.CreateFromMatrix(mFullTransform,FRUSTUM_P_ALL);
}

void CEditorRenderDevice::FrameMove()
{
	dwFrame++;

	// Timer
    float fPreviousFrameTime = Timer.GetElapsed_sec(); Timer.Start();	// previous frame
    fTimeDelta = 0.1f * fTimeDelta + 0.9f*fPreviousFrameTime;			// smooth random system activity - worst case ~7% error
    if (fTimeDelta>.1f) fTimeDelta=.1f;									// limit to 15fps minimum

    fTimeGlobal		= TimerGlobal.GetElapsed_sec(); //float(qTime)*CPU::cycles2seconds;
    dwTimeGlobal	= TimerGlobal.GetElapsed_ms	();	//u32((qTime*u64(1000))/CPU::cycles_per_second);
    dwTimeDelta		= iFloor(fTimeDelta*1000.f+0.5f);
    dwTimeContinual	= dwTimeGlobal;
	Device.dwFrame = dwFrame;
	Device.fTimeDelta = fTimeDelta;
	Device.fTimeGlobal = fTimeGlobal;
	Device.dwTimeGlobal = dwTimeGlobal;
	Device.dwTimeDelta = dwTimeDelta;
	Device.dwTimeContinual = dwTimeContinual;

	if (!Tools->UpdateCamera())
	{
		UI->CurrentView().m_Camera.Update(fTimeDelta);
	}

    // process objects
	seqFrame.Process(rp_Frame);
}

void CEditorRenderDevice::InitWindowStyle()
{
	if (UI)
		UI->InitWindowIcons();
}


void CEditorRenderDevice::DP(D3DPRIMITIVETYPE pt, ref_geom geom, u32 vBase, u32 pc)
{
	ref_shader S 			= m_CurrentShader?m_CurrentShader:m_WireShader;
    u32 dwRequired			= S->E[0]->passes.size();
    RCache.set_Geometry		(geom);
    for (u32 dwPass = 0; dwPass<dwRequired; dwPass++){
    	RCache.set_Shader	(S,dwPass);
		RCache.Render		(pt,vBase,pc);
    }
}

void CEditorRenderDevice::DIP(D3DPRIMITIVETYPE pt, ref_geom geom, u32 baseV, u32 startV, u32 countV, u32 startI, u32 PC)
{
	ref_shader S 			= m_CurrentShader?m_CurrentShader:m_WireShader;
    u32 dwRequired			= S->E[0]->passes.size();
    RCache.set_Geometry		(geom);
    for (u32 dwPass = 0; dwPass<dwRequired; dwPass++){
    	RCache.set_Shader	(S,dwPass);
		RCache.Render		(pt,baseV,startV,countV,startI,PC);
    }
}

void CEditorRenderDevice::ReloadTextures()
{
	string_path Path = {};

	FS.update_path(Path, _game_textures_, "");
	FS.rescan_path(Path, true);

	Msg("* Reload textures...");
	UI->Resize();
}

void CEditorRenderDevice::UnloadTextures()
{
}

void CEditorRenderDevice::time_factor(float v)
{
	 Timer.time_factor(v);
	 TimerGlobal.time_factor(v);
}

HWND CEditorRenderDevice::GetHWND() const
{
	return m_hWnd;
}

namespace
{
void editor_on_activate(bool active, bool minimized)
{
	if (EDevice)
		EDevice->b_is_Active = active && !minimized;
}

void editor_on_close()
{
	xr_request_quit();
}

void editor_on_resize(int w, int h, float)
{
	if (EDevice)
		EDevice->ResizeSwapchain(w, h);
}

void editor_bind_swapchain_texture(CEditorRenderDevice* device)
{
	if (device->m_pSwapChainTexture)
	{
		device->m_pSwapChainTexture->Release();
		device->m_pSwapChainTexture = nullptr;
	}
	if (!HW.m_pSwapChain)
		return;
	ID3D11Texture2D* back = nullptr;
	if (SUCCEEDED(HW.m_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&back))))
		device->m_pSwapChainTexture = back;
}
}

void CEditorRenderDevice::ResizeSwapchain(int w, int h)
{
	if (!HW.m_pSwapChain || w <= 0 || h <= 0)
		return;
	if ((u32)w == dwWidth && (u32)h == dwHeight)
		return;

	dwWidth = dwRealWidth = clientWidth = (u32)w;
	dwHeight = dwRealHeight = clientHeight = (u32)h;
	_RELEASE(HW.pBaseRT);
	_RELEASE(HW.pBaseZB);
	R_CHK(HW.m_pSwapChain->ResizeBuffers(2, (UINT)w, (UINT)h, DXGI_FORMAT_R8G8B8A8_UNORM, 0));
	HW.m_ChainDesc.Width = (UINT)w;
	HW.m_ChainDesc.Height = (UINT)h;
	HW.UpdateViews();
	editor_bind_swapchain_texture(this);
}

void CEditorRenderDevice::PrepareImGuiTarget()
{
	if (!HW.pContext || !HW.pBaseRT)
		return;
	HW.pContext->OMSetRenderTargets(1, &HW.pBaseRT, nullptr);
	const float clear[4] = { 0.f, 0.f, 0.f, 1.f };
	HW.pContext->ClearRenderTargetView(HW.pBaseRT, clear);
}

void CEditorRenderDevice::ApplyEditorImGuiFrame()
{
	if (!UI)
		return;
	ImGuiContext* ctx = UI->GetImGuiContext();
	if (!ctx)
		return;
	ImGui::SetCurrentContext(ctx);
	ImGuiIO& io = ImGui::GetIO();
	io.DisplaySize = ImVec2((float)dwWidth, (float)dwHeight);
	io.DisplayFramebufferScale = ImVec2(1.f, 1.f);
	io.DeltaTime = fTimeDelta > 0.f ? fTimeDelta : (1.f / 60.f);
	editor_imgui_apply_input();
	if (IImGuiRender* backend = UI->GetRenderBackend())
		backend->Frame();
}

void CEditorRenderDevice::CreateWindow()
{
	if (!xr_platform_ready())
		xr_platform_init(0, nullptr);

	const float scale = xr_window_get_backing_scale(nullptr);
	int width = EPrefs && EPrefs->start_w ? (int)EPrefs->start_w : int(1280 * scale);
	int height = EPrefs && EPrefs->start_h ? (int)EPrefs->start_h : int(800 * scale);
	// Recover preferences saved with the old render-target placeholder size.
	if (width < int(960 * scale) || height < int(640 * scale))
	{
		width = int(1280 * scale);
		height = int(800 * scale);
	}
	for (int i = 0; i < xr_monitor_count(); ++i)
	{
		xr_monitor_info monitor = {};
		if (xr_monitor_get(i, &monitor) && monitor.primary)
		{
			width = std::min(width, monitor.width - int(40 * scale));
			height = std::min(height, monitor.height - monitor.safe_top - int(100 * scale));
			break;
		}
	}

	xr_window_callbacks callbacks = {};
	callbacks.on_activate = editor_on_activate;
	callbacks.on_close = editor_on_close;
	callbacks.on_text = editor_imgui_on_text;
	callbacks.on_resize = editor_on_resize;
	callbacks.on_input = editor_imgui_on_input;
	xr_window_set_callbacks(&callbacks);

	xr_window_desc desc = {};
	desc.title = (UI && UI->EditorName()) ? UI->EditorName() : "X-Ray Editor";
	desc.mode = xr_window_mode_editor;
	desc.monitor = -1;
	desc.render_width = width;
	desc.render_height = height;
	m_hWnd = xr_window_create(&desc);
	R_ASSERT(m_hWnd);

	if (EPrefs && (EPrefs->start_x || EPrefs->start_y))
		xr_window_set_origin(m_hWnd, EPrefs->start_x, EPrefs->start_y);

	int view_w = 0, view_h = 0;
	xr_window_get_client_size(m_hWnd, &view_w, &view_h);
	if (view_w <= 0 || view_h <= 0)
	{
		view_w = width;
		view_h = height;
	}

	dwWidth = dwRealWidth = clientWidth = (u32)view_w;
	dwHeight = dwRealHeight = clientHeight = (u32)view_h;
	EPrefs->start_w = view_w;
	EPrefs->start_h = view_h;
	UI->m_Size.set(view_w, view_h);
	b_is_Active = TRUE;

	HW.m_hWnd = m_hWnd;
	HW.m_SupportsVRR = false;
	HW.m_pFactory = nullptr;
	HW.m_pAdapter = nullptr;
	HW.m_pOutput = nullptr;
	HW.pDevice = nullptr;
	HW.pContext = nullptr;
	HW.m_pSwapChain = nullptr;
	HW.pBaseRT = nullptr;
	HW.pBaseZB = nullptr;
	HW.pAnnotation = nullptr;
	R_CHK(CreateDXGIFactory2(0, IID_PPV_ARGS(&HW.m_pFactory)));

	D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0 };
	ID3D11Device* device = nullptr;
	ID3D11DeviceContext* context = nullptr;
	R_CHK(D3D11CreateDevice(
		nullptr,
		D3D_DRIVER_TYPE_HARDWARE,
		nullptr,
		D3D11_CREATE_DEVICE_BGRA_SUPPORT,
		levels,
		1,
		D3D11_SDK_VERSION,
		&device,
		&HW.FeatureLevel,
		&context));
	R_CHK(device->QueryInterface(&HW.pDevice));
	R_CHK(context->QueryInterface(&HW.pContext));
	_RELEASE(device);
	_RELEASE(context);

	ZeroMemory(&HW.m_ChainDesc, sizeof(HW.m_ChainDesc));
	HW.m_ChainDesc.Width = (UINT)view_w;
	HW.m_ChainDesc.Height = (UINT)view_h;
	HW.m_ChainDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	HW.m_ChainDesc.SampleDesc.Count = 1;
	HW.m_ChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	HW.m_ChainDesc.BufferCount = 2;
	HW.m_ChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	HW.m_ChainDesc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;

	ZeroMemory(&HW.m_ChainDescFullscreen, sizeof(HW.m_ChainDescFullscreen));
	HW.m_ChainDescFullscreen.Windowed = TRUE;
	HW.m_ChainDescFullscreen.RefreshRate.Numerator = 60;
	HW.m_ChainDescFullscreen.RefreshRate.Denominator = 1;

	R_CHK(HW.m_pFactory->CreateSwapChainForHwnd(
		HW.pDevice,
		(HWND)xr_window_get_view(m_hWnd),
		&HW.m_ChainDesc,
		&HW.m_ChainDescFullscreen,
		nullptr,
		&HW.m_pSwapChain));

	HW.Caps.fTarget = D3DFMT_X8R8G8B8;
	HW.Caps.fDepth = D3DFMT_D24S8;
	HW.Caps.Update();
	HW.UpdateViews();
	editor_bind_swapchain_texture(this);

	m_pD3DDevice = HW.pDevice;
	m_pD3DContext = HW.pContext;
	m_pSwapChain = HW.m_pSwapChain;
}

void CEditorRenderDevice::DestryWindow()
{
	editor_imgui_reset();
	if (m_pSwapChainTexture)
	{
		m_pSwapChainTexture->Release();
		m_pSwapChainTexture = nullptr;
	}
	m_pD3DDevice = nullptr;
	m_pD3DContext = nullptr;
	m_pSwapChain = nullptr;
	if (HW.pDevice || HW.m_pSwapChain)
		HW.DestroyDevice();
	if (m_hWnd)
	{
		xr_window_set_callbacks(nullptr);
		xr_window_destroy(m_hWnd);
		m_hWnd = nullptr;
	}
}
