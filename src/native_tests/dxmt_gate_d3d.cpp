// native port gate, Direct3D half: creates a D3D11 device and a flip-discard swapchain on the
// host's NSView through DXMT (native dylibs), clears and presents. Only DXMT's
// Windows-style headers are included here; the AppKit half is dxmt_gate_main.mm.
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <cstdio>
#include <cstdint>
#include "../Layers/xrRender/startup_frame_fence.h"
static NativeStartupFrameFence startup_frame_fence;
static HRESULT last_present_result = E_FAIL;

extern "C" {
bool gate_d3d_init(void* view, int width, int height);
void gate_d3d_frame(float r, float g, float b);
void gate_d3d_shutdown();
bool gate_d3d_center_pixel(unsigned char rgb[3]);
}

static IDXGIFactory2* g_factory;
static ID3D11Device* g_device;
static ID3D11DeviceContext* g_context;
static IDXGISwapChain1* g_swapchain;
static ID3D11RenderTargetView* g_rtv;
static ID3D11Texture2D* g_back;
static ID3D11Texture2D* g_staging;
static int g_width, g_height;
static unsigned char g_center[3];
static bool g_center_ok;

static void narrow(const WCHAR* w, char* out, int size)
{
	int i = 0;
	for (; w[i] && i < size - 1; ++i)
		out[i] = (char)w[i];
	out[i] = 0;
}

bool gate_d3d_init(void* view, int width, int height)
{
	HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&g_factory));
	printf("CreateDXGIFactory2: 0x%08x\n", (unsigned)hr);
	if (FAILED(hr))
		return false;

	IDXGIAdapter1* adapter = nullptr;
	if (SUCCEEDED(g_factory->EnumAdapters1(0, &adapter)))
	{
		DXGI_ADAPTER_DESC desc;
		adapter->GetDesc(&desc);
		char name[128];
		narrow(desc.Description, name, sizeof(name));
		printf("adapter 0: %s\n", name);
		for (UINT oi = 0;; ++oi)
		{
			IDXGIOutput* output = nullptr;
			if (adapter->EnumOutputs(oi, &output) == DXGI_ERROR_NOT_FOUND)
				break;
			DXGI_OUTPUT_DESC od;
			output->GetDesc(&od);
			char dev[64];
			narrow(od.DeviceName, dev, sizeof(dev));
			UINT modes = 0;
			output->GetDisplayModeList(DXGI_FORMAT_R8G8B8A8_UNORM, 0, &modes, nullptr);
			printf("  output %u: %s monitor=%p desktop=%ld,%ld..%ld,%ld modes=%u\n", oi, dev, (void*)od.Monitor,
				(long)od.DesktopCoordinates.left, (long)od.DesktopCoordinates.top, (long)od.DesktopCoordinates.right,
				(long)od.DesktopCoordinates.bottom, modes);
			output->Release();
		}
		adapter->Release();
	}

	D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0};
	D3D_FEATURE_LEVEL level = {};
	hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 1,
		D3D11_SDK_VERSION, &g_device, &level, &g_context);
	printf("D3D11CreateDevice: 0x%08x feature level 0x%x\n", (unsigned)hr, (unsigned)level);
	if (FAILED(hr))
		return false;

	DXGI_SWAP_CHAIN_DESC1 sd = {};
	sd.Width = (UINT)width;
	sd.Height = (UINT)height;
	sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	sd.SampleDesc.Count = 1;
	sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	sd.BufferCount = 2;
	sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
	sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
	DXGI_SWAP_CHAIN_FULLSCREEN_DESC fs = {};
	fs.Windowed = TRUE;
	fs.RefreshRate.Numerator = 60;
	fs.RefreshRate.Denominator = 1;

	hr = g_factory->CreateSwapChainForHwnd(g_device, (HWND)view, &sd, &fs, nullptr, &g_swapchain);
	printf("CreateSwapChainForHwnd: 0x%08x\n", (unsigned)hr);
	if (FAILED(hr))
		return false;

	g_width = width;
	g_height = height;
	ID3D11Texture2D* back = nullptr;
	hr = g_swapchain->GetBuffer(0, IID_PPV_ARGS(&back));
	if (FAILED(hr))
		return false;
	hr = g_device->CreateRenderTargetView(back, nullptr, &g_rtv);
	back->Release();
	D3D11_TEXTURE2D_DESC td = {};
	td.Width = 1;
	td.Height = 1;
	td.MipLevels = 1;
	td.ArraySize = 1;
	td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	td.SampleDesc.Count = 1;
	td.Usage = D3D11_USAGE_STAGING;
	td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	g_device->CreateTexture2D(&td, nullptr, &g_staging);
	printf("CreateRenderTargetView: 0x%08x\n", (unsigned)hr);
	return SUCCEEDED(hr);
}

void gate_d3d_frame(float r, float g, float b)
{
	const float color[4] = {r, g, b, 1.f};
	g_context->OMSetRenderTargets(1, &g_rtv, nullptr);
	g_context->ClearRenderTargetView(g_rtv, color);

	// Read the centre texel back through a one-pixel staging copy (every 30th frame).
	static int frame;
	if (g_staging && (++frame % 30) == 0)
	{
		ID3D11Resource* target = nullptr;
		g_rtv->GetResource(&target);
		D3D11_BOX box = {(UINT)(g_width / 2), (UINT)(g_height / 2), 0, (UINT)(g_width / 2 + 1), (UINT)(g_height / 2 + 1), 1};
		g_context->CopySubresourceRegion(g_staging, 0, 0, 0, 0, target, 0, &box);
		target->Release();
		D3D11_MAPPED_SUBRESOURCE mapped;
		if (SUCCEEDED(g_context->Map(g_staging, 0, D3D11_MAP_READ, 0, &mapped)))
		{
			const unsigned char* p = (const unsigned char*)mapped.pData;
			g_center[0] = p[0];
			g_center[1] = p[1];
			g_center[2] = p[2];
			g_center_ok = true;
			g_context->Unmap(g_staging, 0);
		}
	}
	last_present_result = g_swapchain->Present(1, 0);
    if (last_present_result != S_OK) fprintf(stderr, "gate Present: 0x%08x\n", (unsigned)last_present_result);
}

bool gate_d3d_center_pixel(unsigned char rgb[3])
{
	rgb[0] = g_center[0];
	rgb[1] = g_center[1];
	rgb[2] = g_center[2];
	return g_center_ok;
}

void gate_d3d_shutdown()
{
    startup_frame_fence.reset();
	if (g_context) g_context->ClearState();
	if (g_staging) g_staging->Release();
	if (g_rtv) g_rtv->Release();
	if (g_swapchain) g_swapchain->Release();
	if (g_context) g_context->Release();
	if (g_device) g_device->Release();
	if (g_factory) g_factory->Release();
	g_staging = nullptr; g_rtv = nullptr; g_swapchain = nullptr; g_context = nullptr; g_device = nullptr; g_factory = nullptr;
}

extern "C" bool gate_d3d_startup_ready(std::uint64_t token)
{
    return last_present_result == S_OK && startup_frame_fence.poll_after_present(g_device, g_context, token);
}

extern "C" bool gate_d3d_startup_wait(std::uint64_t token, bool (*service)())
{
    return last_present_result == S_OK &&
        startup_frame_fence.wait_after_present(g_device, g_context, token, service);
}
