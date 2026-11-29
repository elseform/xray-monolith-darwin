#include "dds_loader.h"
#include "image_encode.h"
#define BCDEC_STATIC
#define BCDEC_IMPLEMENTATION
#include "../3rd party/bc7/bcdec.h"
#include <unistd.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>
using namespace xray::dds;
static void CheckAt(bool ok,int line) { if (!ok) { std::cerr << "DDS check failed at line " << line << "\n"; std::exit(1); } }
#define Check(expr) CheckAt((expr),__LINE__)
static void Put(std::vector<uint8_t>& b,size_t o,uint32_t v)
{ for (int i=0;i<4;++i) b[o+i]=uint8_t(v>>(i*8)); }
static uint32_t CC(const char* s) { return uint32_t(s[0])|uint32_t(s[1])<<8|uint32_t(s[2])<<16|uint32_t(s[3])<<24; }
static std::vector<uint8_t> Header(UINT w=8,UINT h=8,UINT mips=4)
{
    std::vector<uint8_t> b(128); Put(b,0,CC("DDS ")); Put(b,4,124);
    Put(b,12,h); Put(b,16,w); Put(b,28,mips); Put(b,76,32);
    Put(b,80,4); Put(b,84,CC("DXT1")); return b;
}
static void Payload(std::vector<uint8_t>& b,size_t n)
{ auto old=b.size(); b.resize(old+n); for(size_t i=old;i<b.size();++i) b[i]=uint8_t(i); }
static void Raw(std::vector<uint8_t>& b,UINT bits,UINT flags,UINT r,UINT g,UINT blue,UINT a)
{ Put(b,80,flags); Put(b,84,0); Put(b,88,bits); Put(b,92,r); Put(b,96,g); Put(b,100,blue); Put(b,104,a); }
static std::vector<uint8_t> DX10(UINT format,UINT dimension=3,UINT array=1,UINT misc=0)
{ auto b=Header(); Put(b,84,CC("DX10")); b.resize(148); Put(b,128,format); Put(b,132,dimension); Put(b,136,misc); Put(b,140,array); return b; }
// Mode 6 block with equal endpoints and zero indices: every texel is `c` (channels share
// the endpoint p-bit, so all four must have the same parity).
static std::vector<uint8_t> Bc7Flat(const uint8_t c[4])
{
    std::vector<uint8_t> b(16); UINT pos=0;
    auto bits=[&](UINT v,UINT n) { for (UINT i=0;i<n;++i,++pos) if (v>>i&1) b[pos/8]|=uint8_t(1u<<(pos%8)); };
    bits(1u<<6,7);
    for (int ch=0;ch<4;++ch) { bits(c[ch]>>1,7); bits(c[ch]>>1,7); }
    bits(c[0]&1,1); bits(c[0]&1,1);
    return b;
}
static bool NearFlat(const D3D11_SUBRESOURCE_DATA& sub,UINT w,UINT h,const uint8_t c[4])
{
    for (UINT by=0;by<(h+3)/4;++by)
        for (UINT bx=0;bx<(w+3)/4;++bx)
        {
            uint8_t px[64];
            bcdec_bc7(static_cast<const uint8_t*>(sub.pSysMem)+size_t(by)*sub.SysMemPitch+bx*16,px,16);
            for (int i=0;i<64;++i) if (std::abs(int(px[i])-int(c[i%4]))>1) return false;
        }
    return true;
}
static std::vector<uint8_t> Generated(const Image& image,UINT stored)
{
    std::vector<uint8_t> out;
    for (UINT face=0;face<6;++face)
        for (UINT mip=stored;mip<image.selected.mipLevels;++mip)
        {
            const auto& s=image.subresources[face*image.selected.mipLevels+mip];
            auto p=static_cast<const uint8_t*>(s.pSysMem); out.insert(out.end(),p,p+s.SysMemSlicePitch);
        }
    return out;
}
static void Bc7CubeSmoke()
{
    Image image;
    const uint8_t colour[4]={201,101,51,255}, lower[4]={15,99,177,253};
    // Single stored level, 8x8: levels 1-3 are generated and stay within 1 of the flat colour.
    auto one=DX10(98,3,1,4); Put(one,28,1); Put(one,112,0xfe00);
    for (int i=0;i<6*4;++i) { auto blk=Bc7Flat(colour); one.insert(one.end(),blk.begin(),blk.end()); }
    Check(SUCCEEDED(Parse(one.data(),one.size(),image)) && image.selected.mipLevels==1 && image.selected.arraySize==6);
    Check(SUCCEEDED(CompleteCubeChain(image,one.data(),one.size())) && image.selected.mipLevels==4 && image.subresources.size()==24);
    for (UINT face=0;face<6;++face)
        for (UINT mip=1;mip<4;++mip)
        {
            const auto& s=image.subresources[face*4+mip]; const UINT w=std::max(1u,8u>>mip);
            Check(s.SysMemPitch==((w+3)/4)*16 && NearFlat(s,w,w,colour));
        }
    // sRGB variant takes the same path.
    Put(one,128,99);
    Check(SUCCEEDED(Parse(one.data(),one.size(),image)) && SUCCEEDED(CompleteCubeChain(image,one.data(),one.size())) && image.selected.mipLevels==4);
    Put(one,128,98);
    // Two of three stored levels, 4x4: stored levels are the file bytes, level 2 comes from level 1.
    auto partial=DX10(98,3,1,4); Put(partial,12,4); Put(partial,16,4); Put(partial,28,2); Put(partial,112,0xfe00);
    for (int face=0;face<6;++face)
        for (const uint8_t* c : {colour,lower}) { auto blk=Bc7Flat(c); partial.insert(partial.end(),blk.begin(),blk.end()); }
    Check(SUCCEEDED(Parse(partial.data(),partial.size(),image)) && image.selected.mipLevels==2);
    Check(SUCCEEDED(CompleteCubeChain(image,partial.data(),partial.size())) && image.selected.mipLevels==3 && image.subresources.size()==18);
    for (UINT face=0;face<6;++face)
    {
        for (UINT mip=0;mip<2;++mip)
        {
            const auto& s=image.subresources[face*3+mip];
            const uint8_t* file=partial.data()+148+(face*2+mip)*16;
            Check(s.pSysMem==file && std::memcmp(s.pSysMem,file,16)==0);
        }
        Check(NearFlat(image.subresources[face*3+2],1,1,lower));
    }
    // Cache: a second load reads identical bytes from the cache file; a file left by another
    // cache version is ignored and the levels are regenerated.
    namespace fs=std::filesystem;
    const fs::path dir=fs::temp_directory_path()/("xray-dds-smoke-"+std::to_string(::getpid()));
    fs::remove_all(dir);
    SetMipCacheDirectory(dir.string().c_str());
    Check(SUCCEEDED(Parse(one.data(),one.size(),image)) && SUCCEEDED(CompleteCubeChain(image,one.data(),one.size())));
    const auto fresh=Generated(image,1);
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(dir)) files.push_back(e.path());
    Check(files.size()==1 && fs::file_size(files[0])==fresh.size());
    Check(SUCCEEDED(Parse(one.data(),one.size(),image)) && SUCCEEDED(CompleteCubeChain(image,one.data(),one.size())) && Generated(image,1)==fresh);
    // Prove the cache is read: tampered contents come back as they are.
    { std::fstream f(files[0],std::ios::in|std::ios::out|std::ios::binary); f.seekp(0); f.put(char(fresh[0]^0xff)); }
    Check(SUCCEEDED(Parse(one.data(),one.size(),image)) && SUCCEEDED(CompleteCubeChain(image,one.data(),one.size())) && Generated(image,1)[0]==uint8_t(fresh[0]^0xff));
    // Rename the tampered file to the next cache version: it no longer matches, levels regenerate.
    std::string name=files[0].filename().string();
    const size_t dash=name.rfind('-'), dot=name.rfind('.');
    name=name.substr(0,dash+1)+std::to_string(std::stoul(name.substr(dash+1,dot-dash-1))+1)+name.substr(dot);
    fs::rename(files[0],dir/name);
    Check(SUCCEEDED(Parse(one.data(),one.size(),image)) && SUCCEEDED(CompleteCubeChain(image,one.data(),one.size())) && Generated(image,1)==fresh);
    SetMipCacheDirectory(nullptr);
    fs::remove_all(dir);
}
static void Smoke()
{
    Image image;
    for (auto family : {"DXT1","DXT2","DXT3","DXT4","DXT5","ATI1","ATI2","BC4U","BC4S","BC5U","BC5S"})
    {
        auto b=Header(); Put(b,84,CC(family)); UINT block=(std::string(family)=="DXT1" || std::string(family)=="ATI1" || std::string(family).substr(0,3)=="BC4")?8:16;
        Payload(b,7*block); Check(SUCCEEDED(Parse(b.data(),b.size(),image)));
        Check(image.subresources.size()==4 && image.subresources[0].SysMemPitch==2*block && image.subresources[0].SysMemSlicePitch==4*block);
        Check(image.subresources[3].SysMemSlicePitch==block);
        Check(SUCCEEDED(Parse(b.data(),b.size(),image,2)) && image.selected.width==2 && image.selected.mipLevels==2);
        Check(image.subresources[0].pSysMem==b.data()+128+5*block);
        Check(SUCCEEDED(Parse(b.data(),b.size(),image,99)) && image.selected.mipLevels==1);
        b.pop_back(); Check(FAILED(Parse(b.data(),b.size(),image)) && image.subresources.empty());
    }
    for (UINT format : {71u,72u,74u,75u,77u,78u,80u,81u,83u,84u,95u,96u,98u,99u})
    {
        auto b=DX10(format); UINT block=(format==71 || format==72 || format==80 || format==81)?8:16;
        Payload(b,7*block); Check(SUCCEEDED(Parse(b.data(),b.size(),image)) && UINT(image.source.format)==format);
        for (UINT alpha=0; alpha<=4; ++alpha)
        { Put(b,144,alpha); Check(SUCCEEDED(Parse(b.data(),b.size(),image))); }
        Put(b,144,5); Check(FAILED(Parse(b.data(),b.size(),image)));
    }
    auto cube=Header(); Put(cube,112,0xfe00); Payload(cube,6*56);
    Check(SUCCEEDED(Parse(cube.data(),cube.size(),image,1)) && image.source.arraySize==6 && image.subresources.size()==18);
    Check(image.subresources[3].pSysMem==cube.data()+128+56+32);
    auto array=DX10(98,3,2,4); Payload(array,12*112);
    Check(SUCCEEDED(Parse(array.data(),array.size(),image)) && image.source.arraySize==12 && image.subresources.size()==48);
    Put(array,140,0); Check(FAILED(Parse(array.data(),array.size(),image)));
    Put(cube,112,0x600); Check(FAILED(Parse(cube.data(),cube.size(),image)));
    Put(cube,112,0x200); Check(SUCCEEDED(Parse(cube.data(),cube.size(),image)) && !image.source.miscFlags);
    auto partial=Header(5,7,2); Payload(partial,40); Check(SUCCEEDED(Parse(partial.data(),partial.size(),image)) && image.subresources[0].SysMemSlicePitch==32);
    auto volume=Header(4,4,3); Raw(volume,32,0x41,255,65280,16711680,4278190080u); Put(volume,112,0x200000); Put(volume,24,4); Payload(volume,292);
    Check(SUCCEEDED(Parse(volume.data(),volume.size(),image)) && image.source.depth==4 && image.subresources.size()==3);
    Check(image.subresources[0].SysMemSlicePitch==64 && image.subresources[1].pSysMem==volume.data()+384);
    Check(SUCCEEDED(Parse(volume.data(),volume.size(),image,1)) && image.selected.depth==2);
    auto bcVolume=Header(8,8,2); Put(bcVolume,112,0x200000); Put(bcVolume,24,4); Payload(bcVolume,4*32+2*8);
    Check(SUCCEEDED(Parse(bcVolume.data(),bcVolume.size(),image)) && image.source.dimension==D3D11_RESOURCE_DIMENSION_TEXTURE3D);
    Check(image.subresources[0].SysMemSlicePitch==32 && image.subresources[1].pSysMem==bcVolume.data()+128+128);
    bcVolume.pop_back(); Check(FAILED(Parse(bcVolume.data(),bcVolume.size(),image)));
    for (auto layout : std::vector<std::vector<UINT>>{
        {32,0x41,255,65280,16711680,4278190080u,28,4},
        {32,0x41,16711680,65280,255,4278190080u,87,4},
        {32,0x40,16711680,65280,255,0,88,4},
        {8,0x20000,255,0,0,0,28,4}, {8,2,0,0,0,255,65,1},
        {16,0x20001,255,0,0,65280,28,4}, {16,0x20000,65535,0,0,0,11,8},
        {16,0x40,0xf800,0x7e0,0x1f,0,85,2}, {16,0x41,0x7c00,0x3e0,0x1f,0x8000,86,2},
        {16,0x41,0xf00,0xf0,0xf,0xf000,115,2},
        {16,0x41,255,255,255,65280,28,4}, {24,0x40,255,65280,16711680,0,87,4}})
    {
        auto b=Header(4,2,1); Raw(b,layout[0],layout[1],layout[2],layout[3],layout[4],layout[5]); Payload(b,8*layout[7]);
        Check(SUCCEEDED(Parse(b.data(),b.size(),image)) && UINT(image.source.format)==layout[6] && image.subresources[0].SysMemPitch==4*layout[7]);
    }
    for (auto mapping : std::vector<std::pair<UINT,UINT>>{{36,11},{110,13},{111,54},{112,34},{113,10},{81,10},{114,41},{115,16},{116,2}})
    {
        auto b=Header(1,1,1); Put(b,84,mapping.first); Payload(b,16);
        Check(SUCCEEDED(Parse(b.data(),b.size(),image)) && UINT(image.source.format)==mapping.second);
    }
    // Luminance expands as D3DX does: L8 -> (L, L, L, 1), A8L8 -> (L, L, L, A), L16 -> RGBA16.
    auto l8=Header(2,1,1); Raw(l8,8,0x20000,255,0,0,0); l8.push_back(0x40); l8.push_back(0x80);
    Check(SUCCEEDED(Parse(l8.data(),l8.size(),image)));
    auto lp=static_cast<const uint8_t*>(image.subresources[0].pSysMem);
    Check(lp[0]==0x40 && lp[1]==0x40 && lp[2]==0x40 && lp[3]==255 && lp[4]==0x80 && lp[7]==255);
    auto a8l8=Header(1,1,1); Raw(a8l8,16,0x20001,255,0,0,65280); a8l8.push_back(0x21); a8l8.push_back(0x99);
    Check(SUCCEEDED(Parse(a8l8.data(),a8l8.size(),image)));
    lp=static_cast<const uint8_t*>(image.subresources[0].pSysMem);
    Check(lp[0]==0x21 && lp[1]==0x21 && lp[2]==0x21 && lp[3]==0x99);
    auto l16=Header(1,1,1); Raw(l16,16,0x20000,65535,0,0,0); l16.push_back(0x34); l16.push_back(0x12);
    Check(SUCCEEDED(Parse(l16.data(),l16.size(),image)));
    lp=static_cast<const uint8_t*>(image.subresources[0].pSysMem);
    Check(lp[0]==0x34 && lp[1]==0x12 && lp[4]==0x34 && lp[5]==0x12 && lp[6]==255 && lp[7]==255);
    // Short uncompressed cube chains are completed with rounded 2x2 box mips; BC cubes are not.
    auto shortCube=Header(4,4,1); Raw(shortCube,32,0x41,16711680,65280,255,4278190080u); Put(shortCube,112,0xfe00);
    for (int i=0;i<6*16*4;++i) shortCube.push_back(uint8_t(i*7));
    Check(SUCCEEDED(Parse(shortCube.data(),shortCube.size(),image)) && image.selected.mipLevels==1);
    Check(SUCCEEDED(CompleteCubeChain(image,shortCube.data(),shortCube.size())) && image.selected.mipLevels==3 && image.subresources.size()==18);
    Check(image.source.mipLevels==1 && image.subresources[2].SysMemPitch==4);
    auto mip1=static_cast<const uint8_t*>(image.subresources[1].pSysMem);
    Check(mip1[0]==uint8_t((shortCube[128]+shortCube[132]+shortCube[144]+shortCube[148]+2)/4));
    auto bcCube=Header(4,4,1); Put(bcCube,112,0xfe00); Payload(bcCube,6*8);
    Check(SUCCEEDED(Parse(bcCube.data(),bcCube.size(),image)) && image.selected.mipLevels==1);
    // BC cubes get re-encoded levels: a flat block stays flat in every generated level.
    for (size_t i=128;i<bcCube.size();i+=8) { bcCube[i]=0x1f; bcCube[i+1]=0xf8; bcCube[i+2]=0x1f; bcCube[i+3]=0xf8; bcCube[i+4]=bcCube[i+5]=bcCube[i+6]=bcCube[i+7]=0; }
    Check(SUCCEEDED(CompleteCubeChain(image,bcCube.data(),bcCube.size())) && image.selected.mipLevels==3 && image.subresources.size()==18);
    auto flat=static_cast<const uint8_t*>(image.subresources[2].pSysMem);
    Check(image.subresources[2].SysMemPitch==8 && flat[0]==0x1f && flat[1]==0xf8 && flat[4]==0);
    Bc7CubeSmoke();
    auto rgb=Header(3,2,2); Raw(rgb,24,0x40,16711680,65280,255,0); Put(rgb,8,8); Put(rgb,20,12); Payload(rgb,28);
    Check(SUCCEEDED(Parse(rgb.data(),rgb.size(),image)) && image.subresources[0].SysMemPitch==12);
    auto pixels=static_cast<const uint8_t*>(image.subresources[0].pSysMem);
    Check(pixels[0]==rgb[128] && pixels[3]==255 && pixels[12]==rgb[140]);
    Check(SUCCEEDED(Parse(rgb.data(),rgb.size(),image,1)) && image.converted[0][0]==rgb[152]);
    Put(rgb,20,11); Check(FAILED(Parse(rgb.data(),rgb.size(),image)));
    auto rgbx=Header(2,1,1); Raw(rgbx,32,0x40,255,65280,16711680,0); Payload(rgbx,8);
    Check(SUCCEEDED(Parse(rgbx.data(),rgbx.size(),image)) && image.converted[0][3]==255 && image.converted[0][7]==255);
    auto tight=Header(3,2,1); Raw(tight,24,0x40,16711680,65280,255,0); Payload(tight,18);
    Check(SUCCEEDED(Parse(tight.data(),tight.size(),image)) && image.converted[0][12]==tight[137]);
    // Typeless and X-channel 16-bit layouts are rejected rather than guessed.
    for (UINT typeless : {70u,73u,76u,79u,82u,94u,97u})
    { auto b=DX10(typeless); Payload(b,7*16); Check(FAILED(Parse(b.data(),b.size(),image))); }
    for (auto layout : std::vector<std::vector<UINT>>{{16,0x40,0x7c00,0x3e0,0x1f,0},{16,0x40,0xf00,0xf0,0xf,0}})
    { auto b=Header(4,2,1); Raw(b,layout[0],layout[1],layout[2],layout[3],layout[4],layout[5]); Payload(b,16); Check(FAILED(Parse(b.data(),b.size(),image))); }
    for (auto fmt : std::vector<std::pair<UINT,UINT>>{{26,4},{67,4},{63,1},{58,2}})
    {
        auto b=DX10(fmt.first); Payload(b,85*fmt.second);
        Check(SUCCEEDED(Parse(b.data(),b.size(),image)) && UINT(image.source.format)==fmt.first && image.subresources[0].SysMemPitch==8*fmt.second);
    }
    auto rgb24=Header(2,1,1); Raw(rgb24,24,0x40,255,65280,16711680,0); Payload(rgb24,6);
    Check(SUCCEEDED(Parse(rgb24.data(),rgb24.size(),image)) && UINT(image.source.format)==87);
    Check(image.converted[0][0]==rgb24[130] && image.converted[0][1]==rgb24[129] && image.converted[0][2]==rgb24[128] && image.converted[0][3]==255);
    auto flatVolume=Header(4,4,1); Raw(flatVolume,32,0x41,255,65280,16711680,4278190080u); Put(flatVolume,112,0x200000); Put(flatVolume,24,0); Payload(flatVolume,64);
    Check(SUCCEEDED(Parse(flatVolume.data(),flatVolume.size(),image)) && image.source.dimension==D3D11_RESOURCE_DIMENSION_TEXTURE2D);
    {
        const char* reason=nullptr;
        auto magic=Header(); Put(magic,0,0); Payload(magic,56);
        Check(FAILED(Parse(magic.data(),magic.size(),image,0,&reason)) && reason && std::string(reason)=="bad magic or header size");
        auto cut=Header(); Payload(cut,7*8); cut.pop_back();
        Check(FAILED(Parse(cut.data(),cut.size(),image,0,&reason)) && reason && std::string(reason)=="truncated payload");
        auto unknown=DX10(0); Payload(unknown,64);
        Check(FAILED(Parse(unknown.data(),unknown.size(),image,0,&reason)) && reason && std::string(reason)=="unknown format");
        auto mips=Header(8,8,9); Payload(mips,128);
        Check(FAILED(Parse(mips.data(),mips.size(),image,0,&reason)) && reason && std::string(reason)=="mip count above chain");
        auto ok=Header(); Payload(ok,56);
        Check(SUCCEEDED(Parse(ok.data(),ok.size(),image,0,&reason)) && reason==nullptr);
    }
    auto extended=DX10(98); Payload(extended,112);
    for (auto mutation : std::vector<std::pair<UINT,UINT>>{{128,0},{132,0},{132,4},{140,2049},{136,4},{144,8}})
    {
        auto b=extended; Put(b,mutation.first,mutation.second);
        if (mutation.first==136) Put(b,16,4);
        Check(FAILED(Parse(b.data(),b.size(),image)));
    }
    auto volume10=DX10(10,4); Put(volume10,16,4); Put(volume10,12,4); Put(volume10,24,4); Put(volume10,28,3); Payload(volume10,584);
    Check(SUCCEEDED(Parse(volume10.data(),volume10.size(),image)) && image.source.depth==4 && image.subresources[0].SysMemSlicePitch==128);
    Put(volume10,140,2); Check(FAILED(Parse(volume10.data(),volume10.size(),image)));
    auto one=DX10(28,2); Put(one,12,1); Payload(one,60); Check(SUCCEEDED(Parse(one.data(),one.size(),image)));
    auto bad=Header(); Payload(bad,56);
    for (auto mutation : std::vector<std::pair<UINT,UINT>>{{0,0},{4,120},{76,24},{16,0},{12,0},{28,100},{80,0},{84,0}})
    { auto b=bad; Put(b,mutation.first,mutation.second); Check(FAILED(Parse(b.data(),b.size(),image))); }
    for (size_t n=0;n<bad.size();++n) Check(FAILED(Parse(bad.data(),n,image)));
    // Inspect reports Parse's source info and rejects the same structural damage.
    ImageInfo info;
    for (auto* dds : {&l8,&a8l8,&l16,&shortCube,&one})
    {
        Check(SUCCEEDED(Parse(dds->data(),dds->size(),image)) && SUCCEEDED(Inspect(dds->data(),dds->size(),info)));
        Check(info.format==image.source.format && info.width==image.source.width && info.mipLevels==image.source.mipLevels &&
            info.arraySize==image.source.arraySize && info.miscFlags==image.source.miscFlags);
    }
    for (size_t n=0;n<bad.size();++n) Check(FAILED(Inspect(bad.data(),n,info)));
    Check(FAILED(Parse(nullptr,1000,image)));
    std::vector<uint8_t> input(4*4*4); for(size_t i=0;i<input.size();++i) input[i]=uint8_t(i);
    std::vector<uint8_t> mip; Check(SUCCEEDED(PointMip(input.data(),4,4,16,4,mip)) && mip.size()==16 && mip[0]==20 && mip[4]==28 && mip[8]==52);
    Check(FAILED(PointMip(input.data(),4,4,1,4,mip)));
    ID3D11Resource* output=reinterpret_cast<ID3D11Resource*>(1);
    Check(FAILED(LoadTexture(nullptr,bad.data(),bad.size(),&output)) && output==nullptr);
    std::cout << "DDS synthetic format/layout/mip/conversion/corruption checks passed\n";
}
static void ImageSmoke()
{
    using namespace xray::image;
    const uint8_t pixels[] = {255,0,0,255, 0,255,0,255, 0,0,255,255, 255,255,255,255};
    for (auto container : {Container::Png, Container::Jpeg, Container::Bmp})
    {
        std::vector<uint8_t> bytes;
        DecodedImage decoded;
        Check(Encode(container, pixels, 2, 2, bytes));
        Check(Decode(bytes.data(), bytes.size(), decoded));
        Check(decoded.container == container && decoded.width == 2 && decoded.height == 2 && decoded.rgba.size() == 16);
        if (container != Container::Jpeg)
            Check(std::equal(decoded.rgba.begin(), decoded.rgba.end(), pixels));
        Check(!Decode(bytes.data(), 8, decoded));
    }
    // A one-pixel, half-transparent red PNG must retain straight RGB, not darken it.
    const uint8_t transparent[] = {137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,1,0,0,0,1,8,6,0,0,0,31,21,196,137,0,0,0,13,73,68,65,84,120,156,99,248,207,192,208,0,0,4,129,1,128,44,85,206,176,0,0,0,0,73,69,78,68,174,66,96,130};
    DecodedImage decoded;
    Check(Decode(transparent, sizeof(transparent), decoded));
    Check(decoded.rgba == std::vector<uint8_t>({255,0,0,128}));
    Check(!Decode(nullptr, 0, decoded));
    std::cout << "ImageIO format/dimension/pixel/alpha/corruption checks passed\n";
}
int main(int argc,char** argv)
{
    if (argc==2)
    {
        std::ifstream file(argv[1],std::ios::binary);
        std::vector<uint8_t> b((std::istreambuf_iterator<char>(file)),{});
        Image image; auto hr=Parse(b.data(),b.size(),image);
        if (FAILED(hr)) return 2;
        const auto& i=image.source;
        std::cout<<i.width<<' '<<i.height<<' '<<i.depth<<' '<<i.arraySize<<' '<<i.mipLevels<<' '<<UINT(i.format)<<' '<<UINT(i.dimension)<<' '<<i.miscFlags<<'\n';
        for (const auto& s:image.subresources)
        {
            // Golden samples use native storage; converted storage is marked -1.
            auto ptr=static_cast<const uint8_t*>(s.pSysMem);
            bool converted=false; for(const auto& v:image.converted) if(ptr==v.data()) converted=true;
            std::cout<<(converted?-1:static_cast<long long>(ptr-b.data()))<<' '<<s.SysMemPitch<<' '<<s.SysMemSlicePitch<<'\n';
        }
        return 0;
    }
    Smoke();
    ImageSmoke();
}
