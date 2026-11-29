// Exercise the production native DXMT bridge without a game, window or present.
#include <windows.h>
#include <d3d11.h>
#include "../Layers/xrRenderPC_R4/darwin/dxmt_context_ext.h"
#include "frame_interpolation_inputs.h"
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
#include <utility>

template<class T> struct Ref {
    T* p = nullptr;
    Ref() = default;
    Ref(const Ref&) = delete;
    Ref& operator=(const Ref&) = delete;
    ~Ref() { if (p) p->Release(); }
    T* operator->() const { return p; }
};

static void require(bool result, const char* message)
{
    if (!result) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

using frame_interpolation_test::Frame;
using frame_interpolation_test::MotionCase;

static void texture(ID3D11Device* device, Ref<ID3D11Texture2D>& out, UINT w, UINT h,
    DXGI_FORMAT format, UINT bind, const void* pixels, UINT pitch, bool staging = false)
{
    D3D11_TEXTURE2D_DESC d{};
    d.Width=w; d.Height=h; d.MipLevels=1; d.ArraySize=1; d.Format=format;
    d.SampleDesc.Count=1; d.Usage=staging ? D3D11_USAGE_STAGING : D3D11_USAGE_DEFAULT;
    d.BindFlags=bind; d.CPUAccessFlags=staging ? D3D11_CPU_ACCESS_READ : 0;
    D3D11_SUBRESOURCE_DATA data{pixels,pitch,0};
    require(SUCCEEDED(device->CreateTexture2D(&d,pixels ? &data : nullptr,&out.p)), "create texture");
}

static bool readback(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Texture2D* output,
    const Frame& expected, bool hdr, bool ui, unsigned rx, unsigned ry)
{
    Ref<ID3D11Texture2D> staging;
    texture(device,staging,expected.width,expected.height,
        hdr ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM,0,nullptr,0,true);
    context->CopyResource(staging.p,output);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    require(SUCCEEDED(context->Map(staging.p,0,D3D11_MAP_READ,0,&mapped)), "map readback");
    auto reference = [&](unsigned x, unsigned y, unsigned c) {
        return (ui ? expected.composited : expected.color)[(size_t(y)*expected.width+x)*4+c];
    };
    bool reported=false;
    auto matches = [&](unsigned x, unsigned y) {
        auto row=static_cast<const unsigned char*>(mapped.pData)+size_t(y)*mapped.RowPitch;
        for (unsigned c=0;c<4;++c) {
            const float actual=hdr ? float(reinterpret_cast<const __fp16*>(row)[x*4+c])*255.f : row[x*4+c];
            if (!std::isfinite(actual) || std::abs(actual-reference(x,y,c)) > 1.0f) {
                if (!reported) std::fprintf(stderr,"pixel (%u,%u) channel=%u expected=%u actual=%g\n",
                    x,y,c,unsigned(reference(x,y,c)),double(actual));
                reported=true;
                return false;
            }
        }
        return true;
    };
    bool good=true;
    // The moving interior has known correspondence. Disoccluded background is
    // measured separately by the native probe, rather than asserted pixel-exact.
    for (unsigned y=ry+4;y<ry+28;++y)
        for (unsigned x=rx+4;x<rx+28;++x) good &= matches(x,y);
    if (ui)
        for (unsigned y=8;y<24;++y)
            for (unsigned x=8;x<72;++x) good &= matches(x,y);
    context->Unmap(staging.p,0);
    return good;
}

static void run_case(ID3D11Device* device, ID3D11DeviceContext* context, IMTLD3D11ContextExt4* ext,
    MotionCase motion, unsigned ui_mode, UINT64 generation, bool hdr=false, unsigned scale=1)
{
    constexpr unsigned w=256,h=144;
    const UINT read=D3D11_BIND_SHADER_RESOURCE;
    const DXGI_FORMAT color_format=hdr ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM;
    const unsigned color_bytes=hdr ? 8 : 4;
    std::array<Ref<ID3D11Texture2D>,3> outputs;
    for (unsigned i=1;i<=3;++i) {
        auto current=frame_interpolation_test::makeCaseFrame(motion,float(i),w,h);
        auto previous=frame_interpolation_test::makeCaseFrame(motion,float(i-1),w,h);
        Ref<ID3D11Texture2D> color,prev,depth,mv,ui;
        auto color_texture=[&](Ref<ID3D11Texture2D>& result, const std::vector<unsigned char>& pixels) {
            std::vector<__fp16> half;
            if (hdr) {
                half.resize(pixels.size());
                for (size_t k=0;k<pixels.size();++k) half[k]=pixels[k]/255.f;
            }
            texture(device,result,w,h,color_format,read|D3D11_BIND_RENDER_TARGET,
                hdr ? static_cast<const void*>(half.data()) : pixels.data(),w*color_bytes);
        };
        color_texture(color,current.color);
        color_texture(prev,previous.color);
        if (ui_mode) color_texture(ui,ui_mode==1 ? current.ui : current.composited);
        const unsigned iw=w/scale,ih=h/scale;
        std::vector<float> z(size_t(iw)*ih);
        std::vector<__fp16> vectors(size_t(iw)*ih*2,0);
        for (unsigned y=0;y<ih;++y) for (unsigned x=0;x<iw;++x) {
            const size_t source=size_t(y*scale)*w+x*scale, dest=size_t(y)*iw+x;
            z[dest]=current.depth[source];
            vectors[dest*2]=current.motion[source*2]/float(scale);
            vectors[dest*2+1]=current.motion[source*2+1]/float(scale);
        }
        texture(device,depth,iw,ih,DXGI_FORMAT_D32_FLOAT,read|D3D11_BIND_DEPTH_STENCIL,z.data(),iw*4);
        // Match the engine's writable FG snapshot flags; copy from a prepared RT.
        Ref<ID3D11Texture2D> prepared;
        texture(device,prepared,iw,ih,DXGI_FORMAT_R16G16_FLOAT,
            read|D3D11_BIND_RENDER_TARGET,vectors.data(),iw*4);
        texture(device,mv,iw,ih,DXGI_FORMAT_R16G16_FLOAT,
            read|D3D11_BIND_RENDER_TARGET|D3D11_BIND_UNORDERED_ACCESS,nullptr,0);
        context->CopyResource(mv.p,prepared.p);
        texture(device,outputs[i-1],w,h,color_format,
            read|D3D11_BIND_RENDER_TARGET|D3D11_BIND_UNORDERED_ACCESS,nullptr,0);
        MTL_FRAME_INTERPOLATION_D3D11_DESC d{};
        d.Size=sizeof(d); d.Version=1; d.Generation=generation; d.FrameId=i; d.PreviousFrameId=i-1;
        d.Reset=i==1; d.UIComposited=ui_mode==2;
        d.MotionScaleX=d.MotionScaleY=1; d.DeltaTime=1.f/30; d.NearPlane=.1f;
        d.FarPlane=100; d.FieldOfView=60; d.AspectRatio=float(w)/h;
        d.Color=color.p; d.PreviousColor=prev.p; d.Depth=depth.p; d.Motion=mv.p;
        d.UI=ui.p; d.Output=outputs[i-1].p;
        if (i==1) {
            auto bad=d; bad.Version=2;
            require(ext->InterpolateFrame(&bad)==E_INVALIDARG,"reject unknown version");
            bad=d; bad.Output=d.Color;
            require(ext->InterpolateFrame(&bad)==E_INVALIDARG,"reject output alias");
            bad=d; bad.DeltaTime=std::numeric_limits<float>::quiet_NaN();
            require(ext->InterpolateFrame(&bad)==E_INVALIDARG,"reject nonfinite metadata");
            bad=d; bad.Reset=FALSE;
            require(ext->InterpolateFrame(&bad)==E_INVALIDARG,"require reset for new generation");
        }
        require(ext->InterpolateFrame(&d)==(i<3 ? S_FALSE : S_OK),"warm-up/ready result");
        MTL_FRAME_INTERPOLATION_D3D11_STATUS status{};
        status.Size=sizeof(status); status.Version=1;
        require(SUCCEEDED(ext->GetFrameInterpolationStatus(&status)),"query queued status");
        require(status.Pending==i && status.QueuedFrame==i && bool(status.Ready)==(i==3),"bounded queued status");
        if (i==3) {
            auto busy=d; busy.FrameId=4; busy.PreviousFrameId=3;
            require(ext->InterpolateFrame(&busy)==DXGI_ERROR_WAS_STILL_DRAWING,"reject fourth in-flight frame");
        }
        // Release every caller-owned input before Flush: the production stream
        // and completion payload must retain the resources they consume.
    }
    context->Flush();
    auto reset=frame_interpolation_test::makeCaseFrame(motion,1,w,h);
    require(readback(device,context,outputs[0].p,reset,hdr,ui_mode, motion==MotionCase::Vertical?32:42,
        motion==MotionCase::Horizontal?56:60),"reset real-frame output and UI");
    auto midpoint=frame_interpolation_test::makeCaseFrame(motion,2.5f,w,h);
    require(readback(device,context,outputs[2].p,midpoint,hdr,ui_mode,
        motion==MotionCase::Vertical?32:57,motion==MotionCase::Horizontal?56:66),"generated midpoint and UI");
    MTL_FRAME_INTERPOLATION_D3D11_STATUS status{};
    status.Size=sizeof(status); status.Version=1;
    for (unsigned attempt=0;attempt<5000;++attempt) {
        require(SUCCEEDED(ext->GetFrameInterpolationStatus(&status)),"query completion status");
        if (!status.Pending) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    require(!status.Pending && status.CompletedGeneration==generation && status.CompletedFrame==3 &&
        status.FailedFrame==0 && status.Ready && status.Phase==MTL_FRAME_INTERPOLATION_COMPLETED,
        "successful completion and retirement");
    std::printf("bridge GPU case generation=%llu motion=%u ui=%u hdr=%u scale=%u passed\n",
        static_cast<unsigned long long>(generation),unsigned(motion),ui_mode,unsigned(hdr),scale);
}

int main()
{
    Ref<ID3D11Device> device;
    Ref<ID3D11DeviceContext> context,deferred;
    D3D_FEATURE_LEVEL level;
    require(SUCCEEDED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,
        D3D11_SDK_VERSION,&device.p,&level,&context.p)),"create native device");
    Ref<IMTLD3D11ContextExt4> ext,other;
    require(SUCCEEDED(context->QueryInterface(IID_IMTLD3D11ContextExt4,reinterpret_cast<void**>(&ext.p))),"query v4");
    BOOL supported=FALSE;
    require(SUCCEEDED(ext->CheckFeatureSupport(MTL_FEATURE_DARWIN_METALFX_FRAME_INTERPOLATION,&supported,sizeof(supported))) && supported,"frame interpolation capability");
    require(ext->InterpolateFrame(nullptr)==E_POINTER,"reject null descriptor");
    require(SUCCEEDED(device->CreateDeferredContext(0,&deferred.p)),"create deferred context");
    require(SUCCEEDED(deferred->QueryInterface(IID_IMTLD3D11ContextExt4,reinterpret_cast<void**>(&other.p))),"query deferred v4");
    MTL_FRAME_INTERPOLATION_D3D11_DESC invalid{}; invalid.Size=sizeof(invalid); invalid.Version=1;
    require(other->InterpolateFrame(&invalid)==E_INVALIDARG,"reject deferred submission");
    UINT64 generation=0;
    for (auto motion : {MotionCase::Horizontal,MotionCase::Vertical,MotionCase::Diagonal})
        for (unsigned ui : {1u,0u,2u}) run_case(device.p,context.p,ext.p,motion,ui,++generation);
    run_case(device.p,context.p,ext.p,MotionCase::Diagonal,2,++generation,false,2);
    run_case(device.p,context.p,ext.p,MotionCase::Diagonal,2,++generation,true);
    std::puts("native frame interpolation bridge: all GPU cases passed");
}
