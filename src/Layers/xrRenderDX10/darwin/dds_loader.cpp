#include "dds_loader.h"
#include <algorithm>
#include <cstring>
#include <climits>
#include <limits>
#include <new>

namespace xray::dds
{
namespace
{
constexpr uint32_t FourCC(char a, char b, char c, char d)
{ return uint32_t(a) | uint32_t(b) << 8 | uint32_t(c) << 16 | uint32_t(d) << 24; }
uint32_t Read(const uint8_t* p, size_t offset)
{ return uint32_t(p[offset]) | uint32_t(p[offset+1]) << 8 | uint32_t(p[offset+2]) << 16 | uint32_t(p[offset+3]) << 24; }
UINT Levels(UINT w, UINT h, UINT d)
{ UINT n = 0; for (UINT v = std::max({w,h,d}); v; v >>= 1) ++n; return n; }

// Records the reason; callers log it only when no fallback decoder accepts the data.
static HRESULT Fail(const char* reason, const char** outReason, HRESULT hr = E_FAIL) noexcept
{
    if (outReason) *outReason = reason;
    return hr;
}

// Explicit typed format whitelist; depth, typeless, planar and packed video
// formats are unsupported rather than assigned an unsafe guessed stride.
UINT Stride(DXGI_FORMAT f, UINT& block)
{
    block = 0;
    switch (f)
    {
    case DXGI_FORMAT_BC1_UNORM: case DXGI_FORMAT_BC1_UNORM_SRGB:
    case DXGI_FORMAT_BC4_UNORM: case DXGI_FORMAT_BC4_SNORM: block = 8; return 0;
    case DXGI_FORMAT_BC2_UNORM: case DXGI_FORMAT_BC2_UNORM_SRGB:
    case DXGI_FORMAT_BC3_UNORM: case DXGI_FORMAT_BC3_UNORM_SRGB:
    case DXGI_FORMAT_BC5_UNORM: case DXGI_FORMAT_BC5_SNORM:
    case DXGI_FORMAT_BC6H_UF16: case DXGI_FORMAT_BC6H_SF16:
    case DXGI_FORMAT_BC7_UNORM: case DXGI_FORMAT_BC7_UNORM_SRGB: block = 16; return 0;
    case DXGI_FORMAT_R32G32B32A32_FLOAT: return 16;
    case DXGI_FORMAT_R16G16B16A16_FLOAT: case DXGI_FORMAT_R16G16B16A16_UNORM:
    case DXGI_FORMAT_R16G16B16A16_SNORM: case DXGI_FORMAT_R32G32_FLOAT: return 8;
    case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_R8G8B8A8_SNORM: case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8X8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB: case DXGI_FORMAT_R16G16_FLOAT:
    case DXGI_FORMAT_R16G16_UNORM: case DXGI_FORMAT_R16G16_SNORM:
    case DXGI_FORMAT_R32_FLOAT: case DXGI_FORMAT_R10G10B10A2_UNORM:
    case DXGI_FORMAT_R11G11B10_FLOAT: case DXGI_FORMAT_R9G9B9E5_SHAREDEXP: return 4;
    case DXGI_FORMAT_R8G8_UNORM: case DXGI_FORMAT_R8G8_SNORM:
    case DXGI_FORMAT_R16_UNORM: case DXGI_FORMAT_R16_FLOAT: case DXGI_FORMAT_R16_SNORM:
    case DXGI_FORMAT_B5G6R5_UNORM: case DXGI_FORMAT_B5G5R5A1_UNORM:
    case DXGI_FORMAT_B4G4R4A4_UNORM: return 2;
    case DXGI_FORMAT_R8_UNORM: case DXGI_FORMAT_R8_SNORM: case DXGI_FORMAT_A8_UNORM: return 1;
    default: return 0;
    }
}
DXGI_FORMAT Legacy(const uint8_t* p, UINT& expansion, bool& rgbOrder, UINT& luminance)
{
    auto flags = Read(p,80), cc = Read(p,84), bits = Read(p,88);
    auto r = Read(p,92), g = Read(p,96), b = Read(p,100), a = Read(p,104);
    auto masks = [&](UINT R, UINT G, UINT B, UINT A) { return r==R && g==G && b==B && a==A; };
    if (flags & 4)
    {
        switch (cc)
        {
        case FourCC('D','X','T','1'): return DXGI_FORMAT_BC1_UNORM;
        case FourCC('D','X','T','2'): case FourCC('D','X','T','3'): return DXGI_FORMAT_BC2_UNORM;
        case FourCC('D','X','T','4'): case FourCC('D','X','T','5'): return DXGI_FORMAT_BC3_UNORM;
        case FourCC('A','T','I','1'): case FourCC('B','C','4','U'): return DXGI_FORMAT_BC4_UNORM;
        case FourCC('B','C','4','S'): return DXGI_FORMAT_BC4_SNORM;
        case FourCC('A','T','I','2'): case FourCC('B','C','5','U'): return DXGI_FORMAT_BC5_UNORM;
        case FourCC('B','C','5','S'): return DXGI_FORMAT_BC5_SNORM;
        case 36: return DXGI_FORMAT_R16G16B16A16_UNORM;
        case 110: return DXGI_FORMAT_R16G16B16A16_SNORM;
        case 111: return DXGI_FORMAT_R16_FLOAT;
        case 112: return DXGI_FORMAT_R16G16_FLOAT;
        case 113: case 81: return DXGI_FORMAT_R16G16B16A16_FLOAT;
        case 114: return DXGI_FORMAT_R32_FLOAT;
        case 115: return DXGI_FORMAT_R32G32_FLOAT;
        case 116: return DXGI_FORMAT_R32G32B32A32_FLOAT;
        default: return DXGI_FORMAT_UNKNOWN;
        }
    }
    if (cc) return DXGI_FORMAT_UNKNOWN;
    if (flags & 0x40)
    {
        if (bits==32)
        {
            if (masks(255,65280,16711680,4278190080u)) return DXGI_FORMAT_R8G8B8A8_UNORM;
            if (masks(255,65280,16711680,0)) { expansion=4; return DXGI_FORMAT_R8G8B8A8_UNORM; }
            if (masks(16711680,65280,255,4278190080u)) return DXGI_FORMAT_B8G8R8A8_UNORM;
            if (masks(16711680,65280,255,0)) return DXGI_FORMAT_B8G8R8X8_UNORM;
            if (masks(1023,1047552,1072693248,3221225472u)) return DXGI_FORMAT_R10G10B10A2_UNORM;
            if (masks(65535,4294901760u,0,0)) return DXGI_FORMAT_R16G16_UNORM;
        }
        if (bits==24)
        {
            if (masks(16711680,65280,255,0)) { expansion=3; return DXGI_FORMAT_B8G8R8A8_UNORM; }
            if (masks(255,65280,16711680,0)) { expansion=3; rgbOrder=true; return DXGI_FORMAT_B8G8R8A8_UNORM; }
        }
        if (bits==16)
        {
            if (masks(0xf800,0x7e0,0x1f,0)) return DXGI_FORMAT_B5G6R5_UNORM;
            if (masks(0x7c00,0x3e0,0x1f,0x8000)) return DXGI_FORMAT_B5G5R5A1_UNORM;
            if (masks(0xf00,0xf0,0xf,0xf000)) return DXGI_FORMAT_B4G4R4A4_UNORM;
            if (masks(255,255,255,65280)) { luminance=2; return DXGI_FORMAT_R8G8B8A8_UNORM; } // A8L8 with DDPF_RGB
        }
    }
    if (flags & 0x20000)
    {
        // D3DX expands luminance to RGBA: (L, L, L, 1) and (L, L, L, A).
        if (bits==8 && masks(255,0,0,0)) { luminance=1; return DXGI_FORMAT_R8G8B8A8_UNORM; }
        if (bits==16 && masks(255,0,0,65280)) { luminance=2; return DXGI_FORMAT_R8G8B8A8_UNORM; }
        if (bits==16 && masks(65535,0,0,0)) { luminance=3; return DXGI_FORMAT_R16G16B16A16_UNORM; }
    }
    if ((flags & 2) && bits==8 && masks(0,0,0,255)) return DXGI_FORMAT_A8_UNORM;
    return DXGI_FORMAT_UNKNOWN;
}
// convert=false walks and validates the same payload but builds no subresources, so
// metadata queries skip legacy pixel conversion.
HRESULT ParseImage(const void* bytes, size_t size, Image& result, UINT skip, const char** errorReason, bool convert) noexcept
{
    result = Image{};
    if (!bytes || size < 128)
        return Fail("null pointer or file smaller than DDS header", errorReason, E_INVALIDARG);
    try
    {
        const auto* p = static_cast<const uint8_t*>(bytes);
        if (Read(p,0)!=FourCC('D','D','S',' ') || Read(p,4)!=124 || Read(p,76)!=32)
            return Fail("bad magic or header size", errorReason);
        Image image;
        auto& info = image.source;
        info.width=Read(p,16); info.height=Read(p,12); info.mipLevels=std::max(1u,Read(p,28));
        UINT expansion=0, luminance=0; // luminance: 1 L8, 2 A8L8, 3 L16
        bool rgbOrder=false;
        size_t offset=128;
        if ((Read(p,80)&4) && Read(p,84)==FourCC('D','X','1','0'))
        {
            if (size<148) return Fail("truncated DX10 header", errorReason);
            offset=148;
            info.format=static_cast<DXGI_FORMAT>(Read(p,128));
            info.dimension=static_cast<D3D11_RESOURCE_DIMENSION>(Read(p,132));
            info.miscFlags=Read(p,136)&D3D11_RESOURCE_MISC_TEXTURECUBE;
            info.arraySize=Read(p,140);
            if (info.dimension==D3D11_RESOURCE_DIMENSION_TEXTURE3D) info.depth=Read(p,24);
            const UINT miscFlags2 = Read(p,144);
            if ((miscFlags2 & ~0x7u) || (miscFlags2 & 0x7u) > 4)
                return Fail("unsupported DX10 miscFlags2", errorReason);
            if (!info.arraySize)
                return Fail("bad dimensions", errorReason);
            if (info.miscFlags)
            {
                if (info.dimension!=D3D11_RESOURCE_DIMENSION_TEXTURE2D || info.arraySize>2048/6)
                    return Fail("bad cube or 3D combination", errorReason);
                info.arraySize*=6;
            }
        }
        else
        {
            info.format=Legacy(p,expansion,rgbOrder,luminance);
            const UINT caps=Read(p,112);
            const UINT depth=Read(p,24);
            // DDSCAPS2_VOLUME is only a 3D texture when depth > 1. Legacy exports with depth <= 1
            // remain 2D textures (tolerates stray volume caps on 2D bump textures).
            if ((caps & 0x200000) && depth > 1)
            {
                info.dimension=D3D11_RESOURCE_DIMENSION_TEXTURE3D;
                info.depth=depth;
            }
            if (caps & 0xfc00)
            {
                if ((caps&0xfe00)!=0xfe00 || (caps&0x200000))
                    return Fail("bad cube or 3D combination", errorReason);
                info.miscFlags=D3D11_RESOURCE_MISC_TEXTURECUBE; info.arraySize=6;
            }
        }
        if (info.dimension==D3D11_RESOURCE_DIMENSION_TEXTURE1D)
        { if (info.height!=1) return Fail("bad dimensions", errorReason); }
        else if (info.dimension!=D3D11_RESOURCE_DIMENSION_TEXTURE2D &&
            info.dimension!=D3D11_RESOURCE_DIMENSION_TEXTURE3D)
            return Fail("bad dimensions", errorReason);
        UINT block=0, pixel=Stride(info.format,block);
        if (!block && !pixel) return Fail("unknown format", errorReason);
        if (!info.width || !info.height || !info.depth || info.arraySize>2048)
            return Fail("bad dimensions", errorReason);
        if (info.width>16384 || info.height>16384 || info.depth>2048)
            return Fail("bad dimensions", errorReason);
        if (info.dimension==D3D11_RESOURCE_DIMENSION_TEXTURE3D &&
            (info.arraySize!=1 || info.miscFlags || info.width>2048 || info.height>2048))
            return Fail("bad cube or 3D combination", errorReason);
        if (info.miscFlags && info.width!=info.height)
            return Fail("bad cube or 3D combination", errorReason);
        if (info.mipLevels>Levels(info.width,info.height,info.depth))
            return Fail("mip count above chain", errorReason);
        skip=std::min(skip,info.mipLevels-1);
        image.selected=info;
        image.selected.width=std::max(1u,info.width>>skip);
        image.selected.height=std::max(1u,info.height>>skip);
        image.selected.depth=std::max(1u,info.depth>>skip);
        image.selected.mipLevels-=skip;
        bool padded=false;
        if (expansion==3 && (Read(p,8)&8))
        {
            UINT tight=info.width*3, declared=Read(p,20);
            if (declared==((tight+3)&~3u) && declared!=tight) padded=true;
            else if (declared!=tight) return Fail("bad dimensions", errorReason);
        }
        if (convert)
        {
            image.subresources.reserve(size_t(info.arraySize)*image.selected.mipLevels);
            image.converted.reserve(size_t(info.arraySize)*image.selected.mipLevels);
        }
        if (luminance) expansion=luminance==2 ? 2 : luminance==3 ? 2 : 1;
        const UINT elemBytes = expansion ? expansion : pixel;
        for (UINT item=0; item<info.arraySize; ++item)
        {
            UINT w=info.width,h=info.height,d=info.depth;
            for (UINT mip=0; mip<info.mipLevels; ++mip)
            {
                uint64_t row=block ? uint64_t((w+3)/4)*block : uint64_t(w)*elemBytes;
                if (padded) row=(row+3)&~uint64_t(3);
                uint64_t slice=row*(block ? (h+3)/4 : h), total=slice*d;
                if (row>UINT_MAX || slice>UINT_MAX || total>size-offset)
                    return Fail("truncated payload", errorReason);
                if (convert && mip>=skip)
                {
                    D3D11_SUBRESOURCE_DATA sub{p+offset,UINT(row),UINT(slice)};
                    if (luminance==3)
                    {
                        auto& out=image.converted.emplace_back(size_t(w)*h*d*8);
                        for (UINT z=0;z<d;++z) for (UINT y=0;y<h;++y) for (UINT x=0;x<w;++x)
                        {
                            auto src=p+offset+z*slice+y*row+x*2;
                            auto dst=out.data()+(size_t(z)*h*w+size_t(y)*w+x)*8;
                            for (int c=0;c<3;++c) { dst[2*c]=src[0]; dst[2*c+1]=src[1]; }
                            dst[6]=dst[7]=255;
                        }
                        sub={out.data(),w*8,w*h*8};
                    }
                    else if (expansion)
                    {
                        auto& out=image.converted.emplace_back(size_t(w)*h*d*4);
                        for (UINT z=0;z<d;++z) for (UINT y=0;y<h;++y) for (UINT x=0;x<w;++x)
                        {
                            auto src=p+offset+z*slice+y*row+x*elemBytes;
                            auto dst=out.data()+(size_t(z)*h*w+size_t(y)*w+x)*4;
                            if (luminance)
                            {
                                dst[0]=dst[1]=dst[2]=src[0]; dst[3]=luminance==2 ? src[1] : 255;
                            }
                            else if (rgbOrder)
                            {
                                dst[0]=src[2]; dst[1]=src[1]; dst[2]=src[0]; dst[3]=255;
                            }
                            else
                            {
                                std::memcpy(dst,src,3); dst[3]=255;
                            }
                        }
                        sub={out.data(),w*4,w*h*4};
                    }
                    image.subresources.push_back(sub);
                }
                offset+=size_t(total);
                w=std::max(1u,w/2); h=std::max(1u,h/2); d=std::max(1u,d/2);
            }
        }
        if (errorReason) *errorReason = nullptr;
        result=std::move(image);
        return S_OK;
    }
    catch (const std::bad_alloc&) { return Fail("out of memory", errorReason, E_OUTOFMEMORY); }
    catch (...) { return Fail("unknown error", errorReason); }
}
}
HRESULT Parse(const void* bytes, size_t size, Image& result, UINT skip, const char** errorReason) noexcept
{
    return ParseImage(bytes, size, result, skip, errorReason, true);
}
HRESULT Inspect(const void* bytes, size_t size, ImageInfo& source, const char** errorReason) noexcept
{
    Image image;
    const HRESULT hr = ParseImage(bytes, size, image, 0, errorReason, false);
    if (SUCCEEDED(hr)) source = image.source;
    return hr;
}
HRESULT CreateTexture(ID3D11Device* device, const Image& image, ID3D11Resource** texture, bool staging) noexcept
{
    if (!texture) return E_INVALIDARG;
    *texture=nullptr;
    const auto& i=image.selected;
    if (!device || image.subresources.size()!=size_t(i.arraySize)*i.mipLevels || image.subresources.empty()) return E_INVALIDARG;
    auto usage=staging?D3D11_USAGE_STAGING:D3D11_USAGE_IMMUTABLE;
    UINT bind=staging?0:D3D11_BIND_SHADER_RESOURCE, cpu=staging?D3D11_CPU_ACCESS_WRITE:0;
    // miscFlags holds only TEXTURECUBE, which D3D11 allows on staging resources;
    // keeping it lets staging promotion recreate cubemaps from the staging desc.
    UINT misc=i.miscFlags;
    if (i.dimension==D3D11_RESOURCE_DIMENSION_TEXTURE2D)
    {
        D3D11_TEXTURE2D_DESC desc{i.width,i.height,i.mipLevels,i.arraySize,i.format,{1,0},usage,bind,cpu,misc};
        ID3D11Texture2D* out=nullptr;
        HRESULT hr=device->CreateTexture2D(&desc,image.subresources.data(),&out);
        if (SUCCEEDED(hr)) *texture=out;
        return hr;
    }
    if (i.dimension==D3D11_RESOURCE_DIMENSION_TEXTURE3D)
    {
        D3D11_TEXTURE3D_DESC desc{i.width,i.height,i.depth,i.mipLevels,i.format,usage,bind,cpu,misc};
        ID3D11Texture3D* out=nullptr;
        HRESULT hr=device->CreateTexture3D(&desc,image.subresources.data(),&out);
        if (SUCCEEDED(hr)) *texture=out;
        return hr;
    }
    if (i.dimension==D3D11_RESOURCE_DIMENSION_TEXTURE1D)
    {
        D3D11_TEXTURE1D_DESC desc{i.width,i.mipLevels,i.arraySize,i.format,usage,bind,cpu,misc};
        ID3D11Texture1D* out=nullptr;
        HRESULT hr=device->CreateTexture1D(&desc,image.subresources.data(),&out);
        if (SUCCEEDED(hr)) *texture=out;
        return hr;
    }
    return E_INVALIDARG;
}
HRESULT LoadTexture(ID3D11Device* device,const void* bytes,size_t size,ID3D11Resource** texture,UINT skip,bool staging,ImageInfo* sourceInfo,const char** errorReason) noexcept
{
    if (!texture) return E_INVALIDARG;
    *texture=nullptr;
    Image image;
    HRESULT hr=Parse(bytes,size,image,skip,errorReason);
    if (FAILED(hr)) return hr;
    if (sourceInfo) *sourceInfo=image.source;
    hr=CompleteCubeChain(image,bytes,size);
    if (FAILED(hr)) return hr;
    return CreateTexture(device,image,texture,staging);
}
HRESULT PointMip(const void* source,UINT w,UINT h,UINT pitch,UINT pixel,std::vector<uint8_t>& result) noexcept
{
    result.clear();
    if (!source || !w || !h || !pixel || pixel>16 || uint64_t(w)*pixel>pitch || w>16384 || h>16384) return E_INVALIDARG;
    try
    {
        UINT nw=std::max(1u,w/2),nh=std::max(1u,h/2);
        result.resize(size_t(nw)*nh*pixel);
        for (UINT y=0;y<nh;++y) for (UINT x=0;x<nw;++x)
        {
            // Sample at destination texel centers, including odd dimensions.
            UINT sx=UINT((uint64_t(2*x+1)*w)/(2*nw)), sy=UINT((uint64_t(2*y+1)*h)/(2*nh));
            std::memcpy(result.data()+(size_t(y)*nw+x)*pixel,
                static_cast<const uint8_t*>(source)+size_t(sy)*pitch+size_t(sx)*pixel,pixel);
        }
        return S_OK;
    }
    catch (...) { result.clear(); return E_OUTOFMEMORY; }
}
HRESULT FilterPoint(ID3D11DeviceContext* context, ID3D11Texture2D* texture) noexcept
{
    if (!context || !texture) return E_INVALIDARG;
    D3D11_TEXTURE2D_DESC desc{}; texture->GetDesc(&desc);
    UINT block=0,pixel=Stride(desc.Format,block);
    if (!pixel || block || desc.SampleDesc.Count!=1 || desc.ArraySize!=1 || desc.Usage!=D3D11_USAGE_DEFAULT) return E_INVALIDARG;
    if (desc.MipLevels<2) return S_OK;
    ID3D11Device* device=nullptr; context->GetDevice(&device);
    if (!device) return E_FAIL;
    auto readDesc=desc; readDesc.MipLevels=1; readDesc.Usage=D3D11_USAGE_STAGING;
    readDesc.BindFlags=0; readDesc.CPUAccessFlags=D3D11_CPU_ACCESS_READ; readDesc.MiscFlags=0;
    ID3D11Texture2D* read=nullptr;
    HRESULT hr=device->CreateTexture2D(&readDesc,nullptr,&read); device->Release();
    if (FAILED(hr)) return hr;
    context->CopySubresourceRegion(read,0,0,0,0,texture,0,nullptr);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    hr=context->Map(read,0,D3D11_MAP_READ,0,&mapped);
    if (FAILED(hr)) { read->Release(); return hr; }
    std::vector<uint8_t> data;
    hr=PointMip(mapped.pData,desc.Width,desc.Height,mapped.RowPitch,pixel,data);
    context->Unmap(read,0); read->Release();
    UINT w=std::max(1u,desc.Width/2),h=std::max(1u,desc.Height/2);
    for (UINT mip=1;SUCCEEDED(hr) && mip<desc.MipLevels;++mip)
    {
        context->UpdateSubresource(texture,mip,nullptr,data.data(),w*pixel,w*h*pixel);
        if (mip+1<desc.MipLevels)
        {
            std::vector<uint8_t> next;
            hr=PointMip(data.data(),w,h,w*pixel,pixel,next);
            data=std::move(next); w=std::max(1u,w/2); h=std::max(1u,h/2);
        }
    }
    return hr;
}
}
