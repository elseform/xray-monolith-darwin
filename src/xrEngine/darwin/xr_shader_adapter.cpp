// Keep DXMT's COM declarations separate from the engine core's D3D9 value shims.
#include <windows_base.h>
#include <unknwn.h>
#include <dxgi1_3.h>
#include <cstdint>

extern "C" uint32_t xr_shader_adapter_vendor()
{
    uint32_t vendor = 0;
    IDXGIFactory1* factory = nullptr;
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
        IDXGIAdapter1* adapter = nullptr;
        if (SUCCEEDED(factory->EnumAdapters1(0, &adapter))) {
            DXGI_ADAPTER_DESC1 desc = {};
            if (SUCCEEDED(adapter->GetDesc1(&desc))) vendor = desc.VendorId;
            adapter->Release();
        }
        factory->Release();
    }
    return vendor;
}

#include <d3d11.h>
#include "../../Layers/xrRenderPC_R4/darwin/dxmt_pipeline_preparation.h"
#include <cstdio>

extern "C" void xr_prepare_metal_pipelines()
{
    std::puts("[DXMT pipelines] Loading saved recordings...");
    std::fflush(stdout);
    ID3D11Device* device = nullptr;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0};
    const HRESULT created = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 1, D3D11_SDK_VERSION, &device, nullptr, nullptr);
    if (FAILED(created) || !device) {
        std::fprintf(stderr, "[DXMT pipelines] Device unavailable (%08x); preparing during gameplay instead\n", unsigned(created));
        return;
    }
    IMTLD3D11PipelinePreparation1* preparation = nullptr;
    if (SUCCEEDED(device->QueryInterface(IID_IMTLD3D11PipelinePreparation1, reinterpret_cast<void**>(&preparation)))) {
        struct Progress {
            MTL_PIPELINE_PREPARATION_STATUS last{};
            bool received = false;
        } progress;
        const HRESULT result = preparation->PreparePipelines(
            [](const MTL_PIPELINE_PREPARATION_STATUS* status, void* context) -> BOOL {
                auto& progress = *static_cast<Progress*>(context);
                const auto previous = progress.last;
                const bool duplicate = progress.received && previous.Completed == status->Completed &&
                    previous.Total == status->Total && previous.Failed == status->Failed &&
                    previous.Unsupported == status->Unsupported && previous.Canceled == status->Canceled;
                progress.last = *status;
                progress.received = true;
                if (duplicate || !status->Total) return TRUE;
                std::printf("[DXMT pipelines %u/%u] failed %u, unsupported %u\n",
                    status->Completed, status->Total, status->Failed, status->Unsupported);
                std::fflush(stdout);
                return TRUE;
            }, &progress);
        if (FAILED(result))
            std::fprintf(stderr, "[DXMT pipelines] Preparation unavailable (%08x); preparing during gameplay instead\n", unsigned(result));
        else if (!progress.received)
            std::puts("[DXMT pipelines] No preparation result reported");
        else if (!progress.last.Total)
            std::puts("[DXMT pipelines] No saved recordings for this profile");
        else {
            const auto& status = progress.last;
            std::printf("[DXMT pipelines] Prepared %u; failed %u; unsupported %u%s\n",
                status.Completed - status.Failed - status.Unsupported, status.Failed, status.Unsupported,
                status.Canceled ? "; canceled" : "");
        }
        std::fflush(stdout);
        preparation->Release();
    } else std::fprintf(stderr, "[DXMT pipelines] Preparation unavailable; preparing during gameplay instead\n");
    // Prepare drains the compile scheduler and checkpoints archives. Release
    // all device-owned objects before main's intentional _Exit.
    device->Release();
}
