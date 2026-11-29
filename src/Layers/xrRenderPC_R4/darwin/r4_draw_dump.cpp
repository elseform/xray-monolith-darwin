#include "../stdafx.h"
#if defined(__APPLE__) && !defined(_EDITOR)
#include "r4_draw_dump.h"
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;

namespace xr_draw_dump
{
int pending = 0;

namespace
{
enum class Mode { Off, Named, All };
Mode mode = Mode::Off;
int per_pair = 2;
u32 sweep_frame = 0;
u32 dumped = 0;
std::string target;
std::string active_pair;
fs::path sweep_root;
std::unordered_map<std::string, int> pair_counts;
std::unordered_map<void*, std::string> immutable_files;
bool capturing = false;
struct ShaderRec
{
    std::string cache;
    std::vector<u8> bytecode;
    std::vector<std::pair<std::string, std::string>> defines;
};
std::unordered_map<const void*, ShaderRec> shaders;

struct Active
{
    fs::path dir;
    ID3D11RenderTargetView* targets[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT] = {};
    std::ostringstream manifest;
} active;
bool in_draw = false;
u32 sequence = 0;

// Bytes per pixel, or per 4x4 block for block formats; 0 when unknown.
UINT format_bytes(DXGI_FORMAT f, bool& block)
{
    block = false;
    switch (f)
    {
    case DXGI_FORMAT_R32G32B32A32_TYPELESS: case DXGI_FORMAT_R32G32B32A32_FLOAT:
    case DXGI_FORMAT_R32G32B32A32_UINT: case DXGI_FORMAT_R32G32B32A32_SINT:
        return 16;
    case DXGI_FORMAT_R32G32B32_TYPELESS: case DXGI_FORMAT_R32G32B32_FLOAT:
    case DXGI_FORMAT_R32G32B32_UINT: case DXGI_FORMAT_R32G32B32_SINT:
        return 12;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS: case DXGI_FORMAT_R16G16B16A16_FLOAT:
    case DXGI_FORMAT_R16G16B16A16_UNORM: case DXGI_FORMAT_R16G16B16A16_UINT:
    case DXGI_FORMAT_R16G16B16A16_SNORM: case DXGI_FORMAT_R16G16B16A16_SINT:
    case DXGI_FORMAT_R32G32_TYPELESS: case DXGI_FORMAT_R32G32_FLOAT:
    case DXGI_FORMAT_R32G32_UINT: case DXGI_FORMAT_R32G32_SINT:
    case DXGI_FORMAT_R32G8X24_TYPELESS: case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
    case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS: case DXGI_FORMAT_X32_TYPELESS_G8X24_UINT:
        return 8;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS: case DXGI_FORMAT_R10G10B10A2_UNORM:
    case DXGI_FORMAT_R10G10B10A2_UINT: case DXGI_FORMAT_R11G11B10_FLOAT:
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: case DXGI_FORMAT_R8G8B8A8_UINT:
    case DXGI_FORMAT_R8G8B8A8_SNORM: case DXGI_FORMAT_R8G8B8A8_SINT:
    case DXGI_FORMAT_R16G16_TYPELESS: case DXGI_FORMAT_R16G16_FLOAT:
    case DXGI_FORMAT_R16G16_UNORM: case DXGI_FORMAT_R16G16_UINT:
    case DXGI_FORMAT_R16G16_SNORM: case DXGI_FORMAT_R16G16_SINT:
    case DXGI_FORMAT_R32_TYPELESS: case DXGI_FORMAT_D32_FLOAT: case DXGI_FORMAT_R32_FLOAT:
    case DXGI_FORMAT_R32_UINT: case DXGI_FORMAT_R32_SINT:
    case DXGI_FORMAT_R24G8_TYPELESS: case DXGI_FORMAT_D24_UNORM_S8_UINT:
    case DXGI_FORMAT_R24_UNORM_X8_TYPELESS: case DXGI_FORMAT_X24_TYPELESS_G8_UINT:
    case DXGI_FORMAT_R9G9B9E5_SHAREDEXP:
    case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8X8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8X8_TYPELESS: case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
        return 4;
    case DXGI_FORMAT_R8G8_TYPELESS: case DXGI_FORMAT_R8G8_UNORM: case DXGI_FORMAT_R8G8_UINT:
    case DXGI_FORMAT_R8G8_SNORM: case DXGI_FORMAT_R8G8_SINT:
    case DXGI_FORMAT_R16_TYPELESS: case DXGI_FORMAT_R16_FLOAT: case DXGI_FORMAT_D16_UNORM:
    case DXGI_FORMAT_R16_UNORM: case DXGI_FORMAT_R16_UINT: case DXGI_FORMAT_R16_SNORM:
    case DXGI_FORMAT_R16_SINT: case DXGI_FORMAT_B5G6R5_UNORM: case DXGI_FORMAT_B5G5R5A1_UNORM:
        return 2;
    case DXGI_FORMAT_R8_TYPELESS: case DXGI_FORMAT_R8_UNORM: case DXGI_FORMAT_R8_UINT:
    case DXGI_FORMAT_R8_SNORM: case DXGI_FORMAT_R8_SINT: case DXGI_FORMAT_A8_UNORM:
        return 1;
    case DXGI_FORMAT_BC1_TYPELESS: case DXGI_FORMAT_BC1_UNORM: case DXGI_FORMAT_BC1_UNORM_SRGB:
    case DXGI_FORMAT_BC4_TYPELESS: case DXGI_FORMAT_BC4_UNORM: case DXGI_FORMAT_BC4_SNORM:
        block = true;
        return 8;
    case DXGI_FORMAT_BC2_TYPELESS: case DXGI_FORMAT_BC2_UNORM: case DXGI_FORMAT_BC2_UNORM_SRGB:
    case DXGI_FORMAT_BC3_TYPELESS: case DXGI_FORMAT_BC3_UNORM: case DXGI_FORMAT_BC3_UNORM_SRGB:
    case DXGI_FORMAT_BC5_TYPELESS: case DXGI_FORMAT_BC5_UNORM: case DXGI_FORMAT_BC5_SNORM:
    case DXGI_FORMAT_BC6H_TYPELESS: case DXGI_FORMAT_BC6H_UF16: case DXGI_FORMAT_BC6H_SF16:
    case DXGI_FORMAT_BC7_TYPELESS: case DXGI_FORMAT_BC7_UNORM: case DXGI_FORMAT_BC7_UNORM_SRGB:
        block = true;
        return 16;
    default:
        return 0;
    }
}

template <class T>
void release(T*& p)
{
    if (p)
        p->Release();
    p = nullptr;
}

bool write_file(const fs::path& path, const std::vector<u8>& data)
{
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
    return bool(out);
}

u64 hash_blob(const std::vector<u8>& data)
{
    u64 hash = 14695981039346656037ull;
    const u8* bytes = data.data();
    size_t left = data.size();
    while (left >= 8)
    {
        u64 word = 0;
        std::memcpy(&word, bytes, 8);
        hash ^= word;
        hash *= 1099511628211ull;
        bytes += 8;
        left -= 8;
    }
    for (size_t i = 0; i < left; ++i)
    {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
    }
    hash ^= u64(data.size());
    hash *= 1099511628211ull;
    return hash;
}

void hex16(u64 value, char out[17])
{
    static const char* digits = "0123456789abcdef";
    for (int i = 15; i >= 0; --i)
    {
        out[i] = digits[value & 0xf];
        value >>= 4;
    }
    out[16] = 0;
}

// Shared sweep blobs live in <frame>_all/res/<hash>.bin. The manifest path is
// relative to the draw directory, which is where replay joins it.
std::string store_bytes(ID3D11Resource* resource, D3D11_USAGE usage, const std::string& name, const std::vector<u8>& data)
{
    if (mode == Mode::All)
    {
        char hex[17];
        hex16(hash_blob(data), hex);
        const fs::path file = sweep_root / "res" / (std::string(hex) + ".bin");
        if (!fs::exists(file) && !write_file(file, data))
            return " file=none";
        std::string field = std::string(" file=../res/") + hex + ".bin";
        if (resource && usage == D3D11_USAGE_IMMUTABLE)
            immutable_files[resource] = field;
        return field;
    }
    if (write_file(active.dir / (name + ".bin"), data))
        return " file=" + name + ".bin";
    return " file=none";
}

const std::string* cached_immutable(ID3D11Resource* resource, D3D11_USAGE usage)
{
    if (mode != Mode::All || usage != D3D11_USAGE_IMMUTABLE || !resource)
        return nullptr;
    const auto it = immutable_files.find(resource);
    return it == immutable_files.end() ? nullptr : &it->second;
}

// Copies a buffer through a staging buffer. Returns its bytes, or false.
bool read_buffer(ID3D11Buffer* buffer, std::vector<u8>& data)
{
    D3D11_BUFFER_DESC desc;
    buffer->GetDesc(&desc);
    D3D11_BUFFER_DESC staging_desc = {};
    staging_desc.ByteWidth = desc.ByteWidth;
    staging_desc.Usage = D3D11_USAGE_STAGING;
    staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ID3D11Buffer* staging = nullptr;
    if (FAILED(HW.pDevice->CreateBuffer(&staging_desc, nullptr, &staging)))
        return false;
    HW.pContext->CopyResource(staging, buffer);
    D3D11_MAPPED_SUBRESOURCE mapped;
    const bool ok = SUCCEEDED(HW.pContext->Map(staging, 0, D3D11_MAP_READ, 0, &mapped));
    if (ok)
    {
        data.assign(static_cast<const u8*>(mapped.pData), static_cast<const u8*>(mapped.pData) + desc.ByteWidth);
        HW.pContext->Unmap(staging, 0);
    }
    staging->Release();
    return ok;
}

// Writes every subresource in D3D11 order (subresource = mip + slice * mips), each
// with tightly packed rows: row bytes = width (in blocks) * format bytes.
// Returns the manifest fields for the resource.
std::string dump_resource(ID3D11Resource* resource, const std::string& name)
{
    std::ostringstream info;
    D3D11_RESOURCE_DIMENSION dimension;
    resource->GetType(&dimension);
    if (dimension == D3D11_RESOURCE_DIMENSION_BUFFER)
    {
        auto* buffer = static_cast<ID3D11Buffer*>(resource);
        D3D11_BUFFER_DESC desc;
        buffer->GetDesc(&desc);
        info << " type=buffer size=" << desc.ByteWidth << " stride=" << desc.StructureByteStride
             << " misc=" << desc.MiscFlags;
        if (const std::string* cached = cached_immutable(buffer, desc.Usage))
        {
            info << *cached;
            return info.str();
        }
        std::vector<u8> data;
        if (read_buffer(buffer, data))
            info << store_bytes(buffer, desc.Usage, name, data);
        else
            info << " file=none";
        return info.str();
    }

    UINT width = 1, height = 1, depth = 1, mips = 1, slices = 1, samples = 1, misc = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    D3D11_USAGE usage = D3D11_USAGE_DEFAULT;
    ID3D11Resource* staging = nullptr;
    if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D)
    {
        D3D11_TEXTURE2D_DESC desc;
        static_cast<ID3D11Texture2D*>(resource)->GetDesc(&desc);
        width = desc.Width, height = desc.Height, mips = desc.MipLevels, slices = desc.ArraySize;
        samples = desc.SampleDesc.Count, misc = desc.MiscFlags, format = desc.Format, usage = desc.Usage;
        info << " type=tex2d";
        if (const std::string* cached = cached_immutable(resource, usage))
        {
            info << " format=" << format << " width=" << width << " height=" << height << " depth=" << depth
                 << " mips=" << mips << " array=" << slices << " samples=" << samples << " misc=" << misc << *cached;
            return info.str();
        }
        if (samples == 1)
        {
            desc.Usage = D3D11_USAGE_STAGING;
            desc.BindFlags = 0;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            desc.MiscFlags = 0;
            ID3D11Texture2D* texture = nullptr;
            if (SUCCEEDED(HW.pDevice->CreateTexture2D(&desc, nullptr, &texture)))
                staging = texture;
        }
    }
    else if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE3D)
    {
        D3D11_TEXTURE3D_DESC desc;
        static_cast<ID3D11Texture3D*>(resource)->GetDesc(&desc);
        width = desc.Width, height = desc.Height, depth = desc.Depth, mips = desc.MipLevels;
        misc = desc.MiscFlags, format = desc.Format, usage = desc.Usage;
        info << " type=tex3d";
        if (const std::string* cached = cached_immutable(resource, usage))
        {
            info << " format=" << format << " width=" << width << " height=" << height << " depth=" << depth
                 << " mips=" << mips << " array=" << slices << " samples=" << samples << " misc=" << misc << *cached;
            return info.str();
        }
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        desc.MiscFlags = 0;
        ID3D11Texture3D* texture = nullptr;
        if (SUCCEEDED(HW.pDevice->CreateTexture3D(&desc, nullptr, &texture)))
            staging = texture;
    }
    else
    {
        info << " type=unsupported";
        return info.str();
    }
    info << " format=" << format << " width=" << width << " height=" << height << " depth=" << depth
         << " mips=" << mips << " array=" << slices << " samples=" << samples << " misc=" << misc;

    bool block = false;
    const UINT bytes = format_bytes(format, block);
    if (!staging || !bytes)
    {
        info << " file=none";
        if (samples > 1)
            info << "\nwarning msaa";
        if (staging)
            staging->Release();
        if (!bytes && samples == 1)
            Msg("! d_dump_draw: %s: format %u not handled", name.c_str(), UINT(format));
        return info.str();
    }
    HW.pContext->CopyResource(staging, resource);
    std::vector<u8> data;
    bool ok = true;
    for (UINT slice = 0; slice < slices && ok; ++slice)
        for (UINT mip = 0; mip < mips && ok; ++mip)
        {
            const UINT sub = D3D11CalcSubresource(mip, slice, mips);
            const UINT w = std::max(1u, width >> mip), h = std::max(1u, height >> mip), d = std::max(1u, depth >> mip);
            const UINT rows = block ? (h + 3) / 4 : h;
            const UINT row_bytes = (block ? (w + 3) / 4 : w) * bytes;
            D3D11_MAPPED_SUBRESOURCE mapped;
            if (FAILED(HW.pContext->Map(staging, sub, D3D11_MAP_READ, 0, &mapped)))
            {
                ok = false;
                break;
            }
            for (UINT z = 0; z < d; ++z)
                for (UINT r = 0; r < rows; ++r)
                {
                    const u8* src = static_cast<const u8*>(mapped.pData) + size_t(z) * mapped.DepthPitch +
                        size_t(r) * mapped.RowPitch;
                    data.insert(data.end(), src, src + row_bytes);
                }
            HW.pContext->Unmap(staging, sub);
        }
    staging->Release();
    if (ok)
        info << store_bytes(resource, usage, name, data);
    else
        info << " file=none";
    return info.str();
}

void dump_view(std::ostream& m, const char* stage, UINT slot, ID3D11ShaderResourceView* view)
{
    D3D11_SHADER_RESOURCE_VIEW_DESC desc;
    view->GetDesc(&desc);
    ID3D11Resource* resource = nullptr;
    view->GetResource(&resource);
    char name[32];
    xr_sprintf(name, "%s_t%u", stage, slot);
    m << "srv " << stage << " " << slot << " view_dim=" << desc.ViewDimension << " view_format=" << desc.Format;
    switch (desc.ViewDimension)
    {
    case D3D11_SRV_DIMENSION_BUFFER:
        m << " first=" << desc.Buffer.FirstElement << " count=" << desc.Buffer.NumElements;
        break;
    case D3D11_SRV_DIMENSION_BUFFEREX:
        m << " first=" << desc.BufferEx.FirstElement << " count=" << desc.BufferEx.NumElements
          << " flags=" << desc.BufferEx.Flags;
        break;
    case D3D11_SRV_DIMENSION_TEXTURE2D:
        m << " most_detailed=" << desc.Texture2D.MostDetailedMip << " view_mips=" << desc.Texture2D.MipLevels;
        break;
    case D3D11_SRV_DIMENSION_TEXTURE2DARRAY:
        m << " most_detailed=" << desc.Texture2DArray.MostDetailedMip << " view_mips=" << desc.Texture2DArray.MipLevels
          << " first_slice=" << desc.Texture2DArray.FirstArraySlice << " slices=" << desc.Texture2DArray.ArraySize;
        break;
    case D3D11_SRV_DIMENSION_TEXTURECUBE:
        m << " most_detailed=" << desc.TextureCube.MostDetailedMip << " view_mips=" << desc.TextureCube.MipLevels;
        break;
    case D3D11_SRV_DIMENSION_TEXTURECUBEARRAY:
        m << " most_detailed=" << desc.TextureCubeArray.MostDetailedMip << " view_mips=" << desc.TextureCubeArray.MipLevels
          << " first_face=" << desc.TextureCubeArray.First2DArrayFace << " cubes=" << desc.TextureCubeArray.NumCubes;
        break;
    case D3D11_SRV_DIMENSION_TEXTURE3D:
        m << " most_detailed=" << desc.Texture3D.MostDetailedMip << " view_mips=" << desc.Texture3D.MipLevels;
        break;
    default:
        break;
    }
    if (resource)
    {
        m << dump_resource(resource, name);
        resource->Release();
    }
    m << "\n";
}

void dump_stage(std::ostream& m, const char* stage, bool pixel)
{
    ID3D11ShaderResourceView* views[D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT] = {};
    ID3D11SamplerState* samplers[D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT] = {};
    ID3D11Buffer* buffers[D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT] = {};
    if (pixel)
    {
        HW.pContext->PSGetShaderResources(0, UINT(std::size(views)), views);
        HW.pContext->PSGetSamplers(0, UINT(std::size(samplers)), samplers);
        HW.pContext->PSGetConstantBuffers(0, UINT(std::size(buffers)), buffers);
    }
    else
    {
        HW.pContext->VSGetShaderResources(0, UINT(std::size(views)), views);
        HW.pContext->VSGetSamplers(0, UINT(std::size(samplers)), samplers);
        HW.pContext->VSGetConstantBuffers(0, UINT(std::size(buffers)), buffers);
    }
    for (UINT i = 0; i < std::size(views); ++i)
        if (views[i])
        {
            dump_view(m, stage, i, views[i]);
            release(views[i]);
        }
    for (UINT i = 0; i < std::size(samplers); ++i)
        if (samplers[i])
        {
            D3D11_SAMPLER_DESC d;
            samplers[i]->GetDesc(&d);
            m << "sampler " << stage << " " << i << " filter=" << d.Filter << " u=" << d.AddressU << " v=" << d.AddressV
              << " w=" << d.AddressW << " bias=" << d.MipLODBias << " aniso=" << d.MaxAnisotropy
              << " cmp=" << d.ComparisonFunc << " border=" << d.BorderColor[0] << "," << d.BorderColor[1] << ","
              << d.BorderColor[2] << "," << d.BorderColor[3] << " min_lod=" << d.MinLOD << " max_lod=" << d.MaxLOD << "\n";
            release(samplers[i]);
        }
    for (UINT i = 0; i < std::size(buffers); ++i)
        if (buffers[i])
        {
            char name[32];
            xr_sprintf(name, "%s_b%u", stage, i);
            m << "cb " << stage << " " << i << dump_resource(buffers[i], name) << "\n";
            release(buffers[i]);
        }
}

void dump_depth(std::ostream& m, const char* kind, const char* file_name)
{
    ID3D11DepthStencilView* dsv = nullptr;
    HW.pContext->OMGetRenderTargets(0, nullptr, &dsv);
    if (!dsv)
        return;
    D3D11_DEPTH_STENCIL_VIEW_DESC d;
    dsv->GetDesc(&d);
    ID3D11Resource* resource = nullptr;
    dsv->GetResource(&resource);
    m << kind << " view_dim=" << d.ViewDimension << " view_format=" << d.Format << " flags=" << d.Flags
      << " mip=" << d.Texture2D.MipSlice;
    if (resource)
    {
        m << dump_resource(resource, file_name);
        resource->Release();
    }
    m << "\n";
    dsv->Release();
}

void dump_targets(std::ostream& m, const char* when)
{
    for (UINT i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
    {
        ID3D11RenderTargetView* view = active.targets[i];
        if (!view)
            continue;
        D3D11_RENDER_TARGET_VIEW_DESC desc;
        view->GetDesc(&desc);
        ID3D11Resource* resource = nullptr;
        view->GetResource(&resource);
        char name[32];
        xr_sprintf(name, "rt%u_%s", i, when);
        m << "rt " << i << " " << when << " view_dim=" << desc.ViewDimension << " view_format=" << desc.Format
          << " mip=" << desc.Texture2D.MipSlice;
        if (resource)
        {
            m << dump_resource(resource, name);
            resource->Release();
        }
        m << "\n";
    }
}

bool name_matches(const char* name)
{
    if (!name || target.empty())
        return false;
    std::string lower(name);
    for (char& c : lower)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    return lower.find(target) != std::string::npos;
}

std::string sanitize(const char* name)
{
    std::string text = name && name[0] ? name : "ps";
    for (char& c : text)
        if (c == '/' || c == '\\')
            c = '_';
    if (text.size() > 80)
        text.resize(80);
    return text;
}

void finish_sweep()
{
    if (mode == Mode::All && !sweep_root.empty())
        Msg("d_dump_draw: sweep frame %u wrote %u draw(s) under %s", sweep_frame, dumped, sweep_root.c_str());
    pending = 0;
    mode = Mode::Off;
    pair_counts.clear();
    immutable_files.clear();
    sweep_root.clear();
    sweep_frame = 0;
}

bool ensure_sweep()
{
    if (mode != Mode::All || !pending)
        return false;
    if (sweep_frame == 0)
        sweep_frame = Device.dwFrame;
    else if (Device.dwFrame != sweep_frame)
    {
        finish_sweep();
        return false;
    }
    if (!sweep_root.empty())
        return true;
    string_path root;
    FS.update_path(root, "$app_data_root$", "draw_dumps\\");
    char folder[32];
    xr_sprintf(folder, "%u_all", sweep_frame);
    sweep_root = fs::path(xr_native_path(root).s) / folder;
    std::error_code error;
    fs::create_directories(sweep_root / "res", error);
    if (error)
    {
        Msg("! d_dump_draw: cannot create %s: %s", sweep_root.c_str(), error.message().c_str());
        pending = 0;
        mode = Mode::Off;
        return false;
    }
    return true;
}

void note_shader_stage(std::ostream& manifest, const char* warning, IUnknown* shader)
{
    if (!shader)
        return;
    manifest << "warning " << warning << "\n";
    shader->Release();
}
}

void Arm(const char* pixel_shader, int count)
{
    if (mode == Mode::All && pending)
        finish_sweep();
    pair_counts.clear();
    immutable_files.clear();
    sweep_root.clear();
    sweep_frame = 0;
    dumped = 0;
    sequence = 0;
    active_pair.clear();
    target.clear();
    if (!pixel_shader || !pixel_shader[0])
    {
        pending = 0;
        mode = Mode::Off;
        return;
    }
    if (pixel_shader[0] == '*' && pixel_shader[1] == 0)
    {
        mode = Mode::All;
        per_pair = std::max(count, 1);
        pending = 1;
        Msg("d_dump_draw: sweeping this frame, %d draw(s) per vertex|pixel pair", per_pair);
        return;
    }
    mode = Mode::Named;
    target = pixel_shader;
    for (char& c : target)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    pending = std::max(count, 1);
    Msg("d_dump_draw: dumping the next %d draw(s) with a pixel shader containing '%s'", pending, target.c_str());
}

void NoteShader(const void* shader, const void* bytecode, u32 size, const char* cache_path, const D3D_SHADER_MACRO* macros)
{
    if (!shader || !bytecode || !size)
        return;
    ShaderRec record;
    record.cache = cache_path ? cache_path : "";
    record.bytecode.assign(static_cast<const u8*>(bytecode), static_cast<const u8*>(bytecode) + size);
    for (const auto* macro = macros; macro && macro->Name; ++macro)
        record.defines.emplace_back(macro->Name, macro->Definition ? macro->Definition : "");
    shaders[shader] = std::move(record);
}

bool Begin(const Draw& draw)
{
    if (in_draw || !pending)
        return false;
    if (mode == Mode::All)
    {
        if (!ensure_sweep())
            return false;
        active_pair = std::string(draw.vs ? draw.vs : "?") + "|" + (draw.ps ? draw.ps : "");
        if (pair_counts[active_pair] >= per_pair)
            return false;
        char folder[128];
        xr_sprintf(folder, "%u_%s", sequence, sanitize(draw.ps).c_str());
        active.dir = sweep_root / folder;
    }
    else if (!name_matches(draw.ps))
        return false;
    else
    {
        string_path root;
        FS.update_path(root, "$app_data_root$", "draw_dumps\\");
        char folder[256];
        xr_sprintf(folder, "%u_%s_%u", Device.dwFrame, draw.ps, sequence);
        active.dir = fs::path(xr_native_path(root).s) / folder;
    }
    std::error_code error;
    fs::create_directories(active.dir, error);
    if (error)
    {
        Msg("! d_dump_draw: cannot create %s: %s", active.dir.c_str(), error.message().c_str());
        pending = 0;
        return false;
    }
    ++sequence;
    if (mode == Mode::All)
        ++pair_counts[active_pair];
    in_draw = true;
    auto& m = active.manifest;
    m.str({});
    m.clear();
    m << "frame " << Device.dwFrame << "\n";
    m << "vs " << (draw.vs ? draw.vs : "?") << "\n";
    m << "ps " << (draw.ps ? draw.ps : "?") << "\n";
    m << "draw indexed=" << draw.indexed << " count=" << draw.count << " start=" << draw.start
      << " base_vertex=" << draw.base_vertex << " instances=" << draw.instances
      << " start_instance=" << draw.start_instance << " topology=" << draw.topology << "\n";

    ID3D11GeometryShader* gs = nullptr;
    ID3D11HullShader* hs = nullptr;
    ID3D11DomainShader* ds = nullptr;
    ID3D11ComputeShader* cs = nullptr;
    HW.pContext->GSGetShader(&gs, nullptr, nullptr);
    HW.pContext->HSGetShader(&hs, nullptr, nullptr);
    HW.pContext->DSGetShader(&ds, nullptr, nullptr);
    HW.pContext->CSGetShader(&cs, nullptr, nullptr);
    note_shader_stage(m, "geometry_shader", gs);
    note_shader_stage(m, "hull_shader", hs);
    note_shader_stage(m, "domain_shader", ds);
    note_shader_stage(m, "compute_shader", cs);
    ID3D11UnorderedAccessView* uavs[8] = {};
    HW.pContext->OMGetRenderTargetsAndUnorderedAccessViews(0, nullptr, nullptr, 0, 8, uavs);
    for (auto* view : uavs)
        if (view)
        {
            m << "warning uav\n";
            view->Release();
        }
    ID3D11UnorderedAccessView* compute_uavs[8] = {};
    HW.pContext->CSGetUnorderedAccessViews(0, 8, compute_uavs);
    for (auto* view : compute_uavs)
        if (view)
        {
            m << "warning compute_uav\n";
            view->Release();
        }

    D3D11_VIEWPORT viewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT viewport_count = UINT(std::size(viewports));
    HW.pContext->RSGetViewports(&viewport_count, viewports);
    for (UINT i = 0; i < viewport_count; ++i)
        m << "viewport " << i << " x=" << viewports[i].TopLeftX << " y=" << viewports[i].TopLeftY
          << " w=" << viewports[i].Width << " h=" << viewports[i].Height << " min=" << viewports[i].MinDepth
          << " max=" << viewports[i].MaxDepth << "\n";
    D3D11_RECT scissors[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT scissor_count = UINT(std::size(scissors));
    HW.pContext->RSGetScissorRects(&scissor_count, scissors);
    for (UINT i = 0; i < scissor_count; ++i)
        m << "scissor " << i << " l=" << scissors[i].left << " t=" << scissors[i].top << " r=" << scissors[i].right
          << " b=" << scissors[i].bottom << "\n";

    ID3D11RasterizerState* rs = nullptr;
    HW.pContext->RSGetState(&rs);
    if (rs)
    {
        D3D11_RASTERIZER_DESC d;
        rs->GetDesc(&d);
        m << "raster fill=" << d.FillMode << " cull=" << d.CullMode << " front_ccw=" << d.FrontCounterClockwise
          << " depth_bias=" << d.DepthBias << " bias_clamp=" << d.DepthBiasClamp << " slope_bias=" << d.SlopeScaledDepthBias
          << " depth_clip=" << d.DepthClipEnable << " scissor=" << d.ScissorEnable << " msaa=" << d.MultisampleEnable
          << " aa_line=" << d.AntialiasedLineEnable << "\n";
        rs->Release();
    }
    else
        m << "raster default\n";

    ID3D11BlendState* bs = nullptr;
    FLOAT factor[4];
    UINT sample_mask = 0;
    HW.pContext->OMGetBlendState(&bs, factor, &sample_mask);
    m << "blend_factor " << factor[0] << "," << factor[1] << "," << factor[2] << "," << factor[3]
      << " sample_mask=" << sample_mask << "\n";
    if (bs)
    {
        D3D11_BLEND_DESC d;
        bs->GetDesc(&d);
        m << "blend alpha_to_coverage=" << d.AlphaToCoverageEnable << " independent=" << d.IndependentBlendEnable << "\n";
        for (UINT i = 0; i < 8; ++i)
        {
            const auto& t = d.RenderTarget[i];
            m << "blend_rt " << i << " enable=" << t.BlendEnable << " src=" << t.SrcBlend << " dst=" << t.DestBlend
              << " op=" << t.BlendOp << " src_a=" << t.SrcBlendAlpha << " dst_a=" << t.DestBlendAlpha
              << " op_a=" << t.BlendOpAlpha << " write=" << UINT(t.RenderTargetWriteMask) << "\n";
        }
        bs->Release();
    }
    else
        m << "blend default\n";

    ID3D11DepthStencilState* dss = nullptr;
    UINT stencil_ref = 0;
    HW.pContext->OMGetDepthStencilState(&dss, &stencil_ref);
    if (dss)
    {
        D3D11_DEPTH_STENCIL_DESC d;
        dss->GetDesc(&d);
        m << "depth_stencil depth=" << d.DepthEnable << " write=" << d.DepthWriteMask << " func=" << d.DepthFunc
          << " stencil=" << d.StencilEnable << " read_mask=" << UINT(d.StencilReadMask)
          << " write_mask=" << UINT(d.StencilWriteMask) << " ref=" << stencil_ref
          << " front=" << d.FrontFace.StencilFailOp << "," << d.FrontFace.StencilDepthFailOp << ","
          << d.FrontFace.StencilPassOp << "," << d.FrontFace.StencilFunc
          << " back=" << d.BackFace.StencilFailOp << "," << d.BackFace.StencilDepthFailOp << ","
          << d.BackFace.StencilPassOp << "," << d.BackFace.StencilFunc << "\n";
        dss->Release();
    }
    else
        m << "depth_stencil default ref=" << stencil_ref << "\n";

    if (draw.declaration)
        for (const auto& e : draw.declaration->dx10_dcl_code)
            if (e.SemanticName)
                m << "element semantic=" << e.SemanticName << " index=" << e.SemanticIndex << " format=" << e.Format
                  << " slot=" << e.InputSlot << " offset=" << e.AlignedByteOffset << " class=" << e.InputSlotClass
                  << " step=" << e.InstanceDataStepRate << "\n";

    ID3D11Buffer* vbs[2] = {};
    UINT strides[2] = {}, offsets[2] = {};
    HW.pContext->IAGetVertexBuffers(0, 2, vbs, strides, offsets);
    for (UINT i = 0; i < 2; ++i)
        if (vbs[i])
        {
            char name[16];
            xr_sprintf(name, "vb%u", i);
            m << "vb " << i << " stride=" << strides[i] << " offset=" << offsets[i] << dump_resource(vbs[i], name) << "\n";
            release(vbs[i]);
        }
    if (draw.indexed)
    {
        ID3D11Buffer* ib = nullptr;
        DXGI_FORMAT ib_format = DXGI_FORMAT_UNKNOWN;
        UINT ib_offset = 0;
        HW.pContext->IAGetIndexBuffer(&ib, &ib_format, &ib_offset);
        if (ib)
        {
            m << "ib format=" << ib_format << " offset=" << ib_offset << dump_resource(ib, "ib") << "\n";
            ib->Release();
        }
    }

    dump_stage(m, "vs", false);
    dump_stage(m, "ps", true);

    HW.pContext->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, active.targets, nullptr);
    dump_targets(m, "before");
    dump_depth(m, "dsv", "depth_before");

    auto write_stage = [&](const char* stage, const void* shader) {
        const auto it = shaders.find(shader);
        if (!shader || it == shaders.end())
        {
            m << "warning " << stage << "_bytecode_missing\n";
            return;
        }
        const ShaderRec& record = it->second;
        write_file(active.dir / (std::string(stage) + ".bin"), record.bytecode);
        std::ofstream defs(active.dir / (std::string(stage) + "_defines.txt"));
        for (const auto& [name, value] : record.defines)
            defs << name << "\t" << value << "\n";
        m << stage << "_cache " << record.cache << "\n";
    };
    write_stage("vs", draw.vs_shader);
    write_stage("ps", draw.ps_shader);
    return true;
}

void End(bool native)
{
    if (!in_draw)
        return;
    active.manifest << "path " << (native ? "native" : "dxmt") << "\n";
    dump_targets(active.manifest, "after");
    dump_depth(active.manifest, "depth_after", "depth_after");
    for (auto*& view : active.targets)
        release(view);
    std::ofstream out(active.dir / "manifest.txt");
    out << active.manifest.str();
    out.close();
    Msg("d_dump_draw: wrote %s", active.dir.c_str());
    in_draw = false;
    if (mode == Mode::All)
        ++dumped;
    else
        --pending;
}

namespace
{
template <class Operation>
void capture_op(const char* kind, ID3D11Resource* src, ID3D11Resource* dst, const std::string& extra, Operation&& operation)
{
    const bool record = mode == Mode::All && pending && !in_draw && !capturing && src && dst;
    if (!record)
    {
        operation();
        return;
    }
    capturing = true;
    if (!ensure_sweep())
    {
        capturing = false;
        operation();
        return;
    }
    char folder[64];
    xr_sprintf(folder, "%u_%s", sequence, kind);
    const fs::path saved = active.dir;
    active.dir = sweep_root / folder;
    std::error_code error;
    fs::create_directories(active.dir, error);
    if (error)
    {
        active.dir = saved;
        capturing = false;
        operation();
        return;
    }
    ++sequence;
    std::ostringstream manifest;
    manifest << "op " << kind << "\n";
    manifest << "frame " << Device.dwFrame << "\n";
    manifest << extra;
    manifest << "src" << dump_resource(src, "src") << "\n";
    if (std::strcmp(kind, "copy") != 0 && std::strcmp(kind, "mips") != 0)
        manifest << "dst_before" << dump_resource(dst, "dst_before") << "\n";
    operation();
    manifest << "dst" << dump_resource(dst, "dst") << "\n";
    std::ofstream out(active.dir / "manifest.txt");
    out << manifest.str();
    Msg("d_dump_draw: wrote %s", active.dir.c_str());
    active.dir = saved;
    capturing = false;
}
}

void CopyResource(ID3D11Resource* dst, ID3D11Resource* src)
{
    capture_op("copy", src, dst, {}, [&] { HW.pContext->CopyResource(dst, src); });
}

void CopySubresourceRegion(ID3D11Resource* dst, UINT dst_subresource, UINT dst_x, UINT dst_y, UINT dst_z,
    ID3D11Resource* src, UINT src_subresource, const D3D11_BOX* src_box)
{
    std::ostringstream extra;
    extra << "region dst_sub=" << dst_subresource << " src_sub=" << src_subresource << " x=" << dst_x << " y=" << dst_y
          << " z=" << dst_z << "\n";
    if (src_box)
        extra << "box l=" << src_box->left << " t=" << src_box->top << " f=" << src_box->front << " r=" << src_box->right
              << " b=" << src_box->bottom << " k=" << src_box->back << "\n";
    else
        extra << "box full\n";
    capture_op("region", src, dst, extra.str(), [&] {
        HW.pContext->CopySubresourceRegion(dst, dst_subresource, dst_x, dst_y, dst_z, src, src_subresource, src_box);
    });
}

void ResolveSubresource(ID3D11Resource* dst, UINT dst_subresource, ID3D11Resource* src, UINT src_subresource,
    DXGI_FORMAT format)
{
    std::ostringstream extra;
    extra << "region dst_sub=" << dst_subresource << " src_sub=" << src_subresource << " format=" << UINT(format) << "\n";
    capture_op("resolve", src, dst, extra.str(), [&] {
        HW.pContext->ResolveSubresource(dst, dst_subresource, src, src_subresource, format);
    });
}

void FilterTexture(ID3D11DeviceContext* context, ID3D11Resource* texture)
{
    capture_op("mips", texture, texture, {}, [&] { D3DX11FilterTexture(context, texture, 0, D3DX11_FILTER_POINT); });
}
}

#endif
