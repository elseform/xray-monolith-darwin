// Exercise the engine's TemporalUpscale ABI on the native GPU, without a game/window.
// No arguments: reconstruct a deterministic native-size pattern for sixteen frames.
// [--legacy-output] [input.rgba width height [output.rgba]] accepts a trace's RGBA8
// color input. The legacy switch is a negative control and should fail the error gate.
#include <windows.h>
#include <d3d11.h>
#include "../Layers/xrRenderPC_R4/darwin/dxmt_context_ext.h"
#include "../Layers/xrRender/hud_scene_snapshot.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>
#include <array>
#include <chrono>
#include <thread>
#include <filesystem>
#include <unistd.h>

template<class T> struct Ref
{
    T* p = nullptr;
    ~Ref() { if (p) p->Release(); }
    T* operator->() const { return p; }
};

static int hud_background(ID3D11Device* device, ID3D11DeviceContext* context, bool legacy)
{
    HudSceneSnapshot snapshot;
    struct Case { UINT w, h; DXGI_FORMAT format; UINT pixel; };
    const Case cases[] = {{1716,964,DXGI_FORMAT_R8G8B8A8_UNORM,4},
        {1716,964,DXGI_FORMAT_R8G8B8A8_UNORM,4}, {120,64,DXGI_FORMAT_R8G8B8A8_UNORM,4},
        {120,64,DXGI_FORMAT_R16G16B16A16_FLOAT,8}, {17,9,DXGI_FORMAT_R8G8B8A8_UNORM,4}};
    ID3D11Texture2D* previous = nullptr;
    for (unsigned generation = 0; generation < 5; ++generation) {
        const auto& c = cases[generation];
        std::vector<unsigned char> pixels(size_t(c.w)*c.h*c.pixel);
        for (size_t i = 0; i < pixels.size(); ++i) pixels[i] = (i*13+generation*29)%256;
        D3D11_TEXTURE2D_DESC d = {};
        d.Width=c.w; d.Height=c.h; d.MipLevels=1; d.ArraySize=1; d.Format=c.format;
        d.SampleDesc.Count=1; d.Usage=D3D11_USAGE_DEFAULT;
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        D3D11_SUBRESOURCE_DATA initial = {pixels.data(),c.w*c.pixel,0};
        Ref<ID3D11Texture2D> source, readback;
        if (FAILED(device->CreateTexture2D(&d,&initial,&source.p))) return 2;
        if (legacy) {
            // Reproduce the old HUD copy's exact 6864 -> 13728 row mismatch.
            Ref<ID3D11Texture2D> lighting;
            d.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;
            if (FAILED(device->CreateTexture2D(&d,nullptr,&lighting.p))) return 2;
            context->CopyResource(lighting.p,source.p);
            context->Flush();
            d.Usage=D3D11_USAGE_STAGING; d.BindFlags=0; d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
            if (FAILED(device->CreateTexture2D(&d,nullptr,&readback.p))) return 2;
            context->CopyResource(readback.p,lighting.p);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (SUCCEEDED(context->Map(readback.p,0,D3D11_MAP_READ,0,&mapped))) context->Unmap(readback.p,0);
            return 1; // validation must reject this negative control
        }
        if (FAILED(snapshot.capture(device,context,source.p))) return 2;
        if (generation == 1 && snapshot.texture() != previous) return 1;
        previous = snapshot.texture();
        Ref<ID3D11ShaderResourceView> view;
        if (FAILED(device->CreateShaderResourceView(snapshot.texture(),nullptr,&view.p))) return 2;
        d.Usage=D3D11_USAGE_STAGING; d.BindFlags=0; d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        if (FAILED(device->CreateTexture2D(&d,nullptr,&readback.p))) return 2;
        context->CopyResource(readback.p,snapshot.texture());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(readback.p,0,D3D11_MAP_READ,0,&mapped))) return 2;
        bool matches=true;
        for (UINT y=0; y<c.h; ++y)
            matches &= std::memcmp(static_cast<char*>(mapped.pData)+size_t(y)*mapped.RowPitch,
                pixels.data()+size_t(y)*c.w*c.pixel,c.w*c.pixel)==0;
        context->Unmap(readback.p,0);
        if (!matches) return 1;
        std::printf("HUD snapshot generation=%u %ux%u pixel=%u exact readback passed\n",generation,c.w,c.h,c.pixel);
    }
    return 0;
}

// Replace all scene resources without draining previously submitted temporal work.
// Keep only readback destinations alive, so the production queue owns GPU lifetimes.
static int transition_stress(ID3D11Device* device, ID3D11DeviceContext* context, IMTLD3D11ContextExt2* ext,
    bool load_gap, int capture_probe = 0)
{
    constexpr UINT w = 1716, h = 964, ow = 2560, oh = 1440;
    constexpr int generations = 8, frames = 32;
    Ref<IMTLD3D11ContextExt3> capture;
    if (capture_probe) {
        if (FAILED(context->QueryInterface(IID_IMTLD3D11ContextExt3, reinterpret_cast<void**>(&capture.p)))) return 2;
        Ref<ID3D11DeviceContext> deferred;
        Ref<IMTLD3D11ContextExt3> deferred_capture;
        if (FAILED(device->CreateDeferredContext(0, &deferred.p)) ||
            FAILED(deferred->QueryInterface(IID_IMTLD3D11ContextExt3, reinterpret_cast<void**>(&deferred_capture.p))) ||
            deferred_capture->CaptureNextTemporalUpscale() != E_INVALIDARG) return 1;
    }
    std::array<Ref<ID3D11Texture2D>, generations> readbacks;
    std::array<Ref<ID3D11Texture2D>, 64> load_resources;
    const UINT rt = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    auto texture = [&](Ref<ID3D11Texture2D>& out, UINT width, UINT height, DXGI_FORMAT format,
        UINT bind, const void* data, UINT pitch, bool staging = false) {
        D3D11_TEXTURE2D_DESC d = {};
        d.Width = width; d.Height = height; d.ArraySize = 1; d.MipLevels = 1;
        d.Format = format; d.SampleDesc.Count = 1;
        d.Usage = staging ? D3D11_USAGE_STAGING : D3D11_USAGE_DEFAULT;
        d.BindFlags = bind; d.CPUAccessFlags = staging ? D3D11_CPU_ACCESS_READ : 0;
        D3D11_SUBRESOURCE_DATA initial = {data, pitch, 0};
        return SUCCEEDED(device->CreateTexture2D(&d, data ? &initial : nullptr, &out.p));
    };
    std::vector<float> z(size_t(w)*h, 0.98f);
    std::vector<unsigned short> mv(size_t(w)*h*2, 0);
    for (int generation = 0; generation < generations; ++generation) {
        if (load_gap && generation == 4) {
            // Retain the same cached scaler across uploads and a CPU loading gap.
            // Earlier temporal submissions are not explicitly drained here.
            std::vector<unsigned char> upload(1024*1024*4, 0x55);
            for (auto& resource : load_resources)
                if (!texture(resource,1024,1024,DXGI_FORMAT_R8G8B8A8_UNORM,
                    D3D11_BIND_SHADER_RESOURCE,upload.data(),1024*4)) return 2;
            context->Flush();
            std::fprintf(stderr,"Temporal load gap: 256 MiB uploaded, retaining cached scaler for 30 seconds\n");
            std::this_thread::sleep_for(std::chrono::seconds(30));
        }
        const unsigned char value = 32 + generation*24;
        std::vector<unsigned char> color(size_t(w)*h*4, value);
        for (size_t i = 3; i < color.size(); i += 4) color[i] = 255;
        Ref<ID3D11Texture2D> input, depth, motion, output;
        if (!texture(input, w, h, DXGI_FORMAT_R8G8B8A8_UNORM, rt, color.data(), w*4) ||
            !texture(depth, w, h, DXGI_FORMAT_R32_TYPELESS, D3D11_BIND_SHADER_RESOURCE |
                D3D11_BIND_DEPTH_STENCIL, z.data(), w*4) ||
            !texture(motion, w, h, DXGI_FORMAT_R16G16_FLOAT, rt, mv.data(), w*4) ||
            !texture(output, ow, oh, DXGI_FORMAT_R8G8B8A8_UNORM, rt | D3D11_BIND_UNORDERED_ACCESS, nullptr, 0) ||
            !texture(readbacks[generation], ow, oh, DXGI_FORMAT_R8G8B8A8_UNORM, 0, nullptr, 0, true)) return 2;
        Ref<ID3D11RenderTargetView> color_view, motion_view;
        Ref<ID3D11DepthStencilView> depth_view;
        D3D11_DEPTH_STENCIL_VIEW_DESC dv = {};
        dv.Format = DXGI_FORMAT_D32_FLOAT;
        dv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        if (FAILED(device->CreateRenderTargetView(input.p, nullptr, &color_view.p)) ||
            FAILED(device->CreateRenderTargetView(motion.p, nullptr, &motion_view.p)) ||
            FAILED(device->CreateDepthStencilView(depth.p, &dv, &depth_view.p))) return 2;
        MTL_TEMPORAL_UPSCALE_D3D11_DESC d = {};
        d.InputContentWidth = w; d.InputContentHeight = h;
        d.Color = input.p; d.Depth = depth.p; d.MotionVector = motion.p; d.Output = output.p;
        d.MotionVectorScaleX = -float(w); d.MotionVectorScaleY = -float(h); d.PreExposure = 1;
        for (int frame = 0; frame < frames; ++frame) {
            // Exercise render writes -> untracked scaler reads, including the
            // consecutive history resets used during engine precache frames.
            const float clear[] = {value/255.f, value/255.f, value/255.f, 1.f};
            const float zero[] = {0.f, 0.f, 0.f, 0.f};
            context->ClearRenderTargetView(color_view.p, clear);
            context->ClearRenderTargetView(motion_view.p, zero);
            context->ClearDepthStencilView(depth_view.p, D3D11_CLEAR_DEPTH, 0.98f, 0);
            if (capture_probe && generation == 4 && frame == 0) {
                const HRESULT result = capture->CaptureNextTemporalUpscale();
                if (result != (capture_probe == 2 ? E_FAIL : S_OK)) return 1;
                // Loading work and a rejected temporal submission must not consume
                // the request. Only the following valid temporal chunk may start it.
                context->Flush();
                auto invalid = d;
                invalid.DepthSubrectBaseX = w;
                ext->TemporalUpscale(&invalid);
                context->Flush();
            }
            d.InReset = frame < 20;
            ext->TemporalUpscale(&d);
            context->Flush();
        }
        context->CopyResource(readbacks[generation].p, output.p);
        context->Flush();
    }
    for (int generation = 0; generation < generations; ++generation) {
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED(context->Map(readbacks[generation].p, 0, D3D11_MAP_READ, 0, &mapped))) return 2;
        double error = 0;
        const int value = 32 + generation*24;
        for (UINT y = 0; y < oh; ++y) for (UINT x = 0; x < ow; ++x) for (UINT c = 0; c < 3; ++c)
            error += std::abs(int(static_cast<unsigned char*>(mapped.pData)[size_t(y)*mapped.RowPitch+x*4+c]) - value);
        context->Unmap(readbacks[generation].p, 0);
        error /= double(ow)*oh*3;
        std::printf("Temporal transition generation=%d frames=%d MAE=%.4f\n", generation, frames, error);
        if (error > 2) return 1;
    }
    return 0;
}

int main(int argc, char** argv)
{
    const int capture_probe = argc == 2 && std::strcmp(argv[1], "--transition-capture") == 0 ? 1 :
        argc == 2 && std::strcmp(argv[1], "--transition-capture-disabled") == 0 ? 2 :
        argc == 2 && std::strcmp(argv[1], "--transition-capture-failure") == 0 ? 3 : 0;
    std::string capture_directory;
    if (capture_probe) {
        char directory[] = "/tmp/temporal-transition-capture-XXXXXX";
        if (!mkdtemp(directory)) return 2;
        capture_directory = directory;
        if (capture_probe == 3) {
            std::ofstream blocked(capture_directory + "/blocked");
            blocked << "This file prevents creation of the capture directory.";
            if (!blocked) return 2;
        }
        setenv("DXMT_CAPTURE_OUTPUT_DIR",
            (capture_directory + (capture_probe == 3 ? "/blocked" : "")).c_str(), 1);
        setenv("DXMT_CAPTURE_EXECUTABLE", "XRay.TemporalGpuSample", 1);
        std::printf("Transition capture output: %s\n", directory);
    }
    const bool load_gap = argc == 2 && std::strcmp(argv[1], "--transition-load-gap") == 0;
    const bool transition = capture_probe || load_gap || (argc == 2 && std::strcmp(argv[1], "--transition-stress") == 0);
    const bool hud = argc == 2 && (std::strcmp(argv[1], "--hud-background") == 0 ||
        std::strcmp(argv[1], "--legacy-hud-copy") == 0);
    const bool legacy = argc > 1 && std::strcmp(argv[1], "--legacy-output") == 0;
    const int first = legacy ? 2 : 1;
    const int remaining = argc-first;
    if (!transition && !hud && remaining != 0 && remaining != 3 && remaining != 4) {
        std::fprintf(stderr, "usage: temporal-gpu-sample [--transition-stress | --transition-load-gap | --transition-capture | --transition-capture-disabled | --transition-capture-failure | --hud-background | --legacy-hud-copy | [--legacy-output] [input.rgba width height [output.rgba]]]\n");
        return 2;
    }
    const UINT w = argc > first+2 ? std::atoi(argv[first+1]) : 512;
    const UINT h = argc > first+2 ? std::atoi(argv[first+2]) : 256;
    if (!w || !h || w > 8192 || h > 8192) return 2;
    std::vector<unsigned char> color(size_t(w)*h*4);
    if (argc > first+2) {
        std::ifstream in(argv[first], std::ios::binary);
        if (!in.read(reinterpret_cast<char*>(color.data()), color.size())) return 2;
    } else {
        for (UINT y = 0; y < h; ++y) for (UINT x = 0; x < w; ++x) {
            const size_t i = (size_t(y)*w+x)*4;
            color[i] = (x*3+y*5)%192+32;
            color[i+1] = ((x/7+y/11)&1) ? 180 : 60;
            color[i+2] = (x+y)%128+64;
            color[i+3] = 255;
        }
    }
    Ref<ID3D11Device> device;
    Ref<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL level;
    const D3D_FEATURE_LEVEL requested[] = {D3D_FEATURE_LEVEL_11_0};
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, requested, 1,
        D3D11_SDK_VERSION, &device.p, &level, &context.p))) return 2;
    if (hud) return hud_background(device.p,context.p,std::strcmp(argv[1], "--legacy-hud-copy") == 0);
    Ref<IMTLD3D11ContextExt2> ext;
    if (FAILED(context->QueryInterface(IID_IMTLD3D11ContextExt2, reinterpret_cast<void**>(&ext.p)))) return 2;
    BOOL spatial = TRUE;
    if (ext->CheckFeatureSupport(MTL_FEATURE_DARWIN_METALFX_SPATIAL_SCALER, &spatial, sizeof(spatial)) != S_OK ||
        spatial || ext->SpatialUpscale(nullptr) != E_NOTIMPL) return 1;
    BOOL supported = FALSE;
    if (FAILED(ext->CheckFeatureSupport(MTL_FEATURE_DARWIN_METALFX_TEMPORAL_SCALER,
        &supported, sizeof(supported))) || !supported) return 2;
    if (transition) {
        int result = transition_stress(device.p, context.p, ext.p, load_gap, capture_probe);
        if (result || !capture_probe) return result;
        unsigned traces = 0;
        uintmax_t bytes = 0;
        for (const auto& file : std::filesystem::recursive_directory_iterator(capture_directory)) {
            if (file.path().extension() != ".gputrace") continue;
            ++traces;
            for (const auto& item : std::filesystem::recursive_directory_iterator(file.path()))
                if (item.is_regular_file()) bytes += item.file_size();
        }
        std::printf("Transition capture traces=%u bytes=%ju path=%s\n", traces, bytes, capture_directory.c_str());
        return traces == (capture_probe == 1 ? 1u : 0u) && (capture_probe != 1 || bytes > 0) ? 0 : 1;
    }

    auto texture = [&](Ref<ID3D11Texture2D>& out, DXGI_FORMAT format, UINT bind, const void* data, UINT pitch) {
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = w; desc.Height = h; desc.ArraySize = 1; desc.MipLevels = 1;
        desc.Format = format; desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT; desc.BindFlags = bind;
        D3D11_SUBRESOURCE_DATA init = {data, pitch, 0};
        return SUCCEEDED(device->CreateTexture2D(&desc, data ? &init : nullptr, &out.p));
    };
    Ref<ID3D11Texture2D> input, depth, motion, output, staging;
    std::vector<float> z(size_t(w)*h, 0.98f);
    std::vector<unsigned short> mv(size_t(w)*h*2, 0);
    const UINT rt = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    if (!texture(input, DXGI_FORMAT_R8G8B8A8_UNORM, rt, color.data(), w*4) ||
        !texture(depth, DXGI_FORMAT_R32_TYPELESS, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL, z.data(), w*4) ||
        !texture(motion, DXGI_FORMAT_R16G16_FLOAT, rt, mv.data(), w*4) ||
        !texture(output, DXGI_FORMAT_R8G8B8A8_UNORM, rt | (legacy ? 0 : D3D11_BIND_UNORDERED_ACCESS), nullptr, 0)) return 2;
    D3D11_TEXTURE2D_DESC sd;
    output->GetDesc(&sd);
    sd.Usage = D3D11_USAGE_STAGING; sd.BindFlags = 0; sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(device->CreateTexture2D(&sd, nullptr, &staging.p))) return 2;
    MTL_TEMPORAL_UPSCALE_D3D11_DESC desc = {};
    desc.InputContentWidth = w; desc.InputContentHeight = h;
    desc.Color = input.p; desc.Depth = depth.p; desc.MotionVector = motion.p; desc.Output = output.p;
    desc.MotionVectorScaleX = -float(w); desc.MotionVectorScaleY = -float(h); desc.PreExposure = 1;
    for (int frame = 0; frame < 16; ++frame) {
        desc.InReset = frame == 0;
        if (FAILED(ext->TemporalUpscale(&desc))) return 1;
        context->CopyResource(staging.p, output.p);
        D3D11_MAPPED_SUBRESOURCE mapped;
        if (FAILED(context->Map(staging.p, 0, D3D11_MAP_READ, 0, &mapped))) return 2;
        double error = 0;
        for (UINT y = 0; y < h; ++y) for (UINT x = 0; x < w; ++x) for (UINT c = 0; c < 3; ++c)
            error += std::abs(int(static_cast<unsigned char*>(mapped.pData)[size_t(y)*mapped.RowPitch+x*4+c]) -
                int(color[(size_t(y)*w+x)*4+c]));
        bool dumped = true;
        if (frame == 15 && argc > first+3) {
            std::ofstream dump(argv[first+3], std::ios::binary);
            for (UINT y = 0; y < h; ++y)
                dump.write(static_cast<char*>(mapped.pData)+size_t(y)*mapped.RowPitch, w*4);
            dumped = bool(dump);
        }
        context->Unmap(staging.p, 0);
        if (!dumped) return 2;
        error /= double(w)*h*3;
        if (frame == 15) {
            std::printf("TemporalUpscale %ux%u outputUAV=%d MAE=%.4f\n", w, h, !legacy, error);
            if (error > 8) return 1;
        }
    }
    return 0;
}
