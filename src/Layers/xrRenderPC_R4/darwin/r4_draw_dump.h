#pragma once
#if defined(__APPLE__) && !defined(_EDITOR)

struct SDeclaration;

// d_dump_draw: saves the D3D11 input state of matching draws, including depth,
// so a draw can be replayed with the Windows driver and compared.
// `*` sweeps the current frame: up to `count` draws per vertex|pixel pair
// (default 2), with shared blobs under <frame>_all/res/.
namespace xr_draw_dump
{
// Draws still to dump. The draw functions test it before calling Begin.
extern int pending;

struct Draw
{
    const char* vs;
    const char* ps;
    D3D11_PRIMITIVE_TOPOLOGY topology;
    bool indexed;
    u32 count;
    u32 start;
    INT base_vertex;
    u32 instances;
    u32 start_instance;
    const SDeclaration* declaration;
    const void* vs_shader;
    const void* ps_shader;
};

void Arm(const char* pixel_shader, int count);
// True when this draw is dumped: the caller draws it on its normal path (native
// or DXMT) and calls End with the path it took.
bool Begin(const Draw& draw);
void End(bool native);
// One record per compiled SVS or SPS: cache path, DXBC and the macros used.
void NoteShader(const void* shader, const void* bytecode, u32 size, const char* cache_path,
    const D3D_SHADER_MACRO* defines);
// In a `*` sweep these record the source before the call and the destination after.
void CopyResource(ID3D11Resource* dst, ID3D11Resource* src);
void CopySubresourceRegion(ID3D11Resource* dst, UINT dst_subresource, UINT dst_x, UINT dst_y, UINT dst_z,
    ID3D11Resource* src, UINT src_subresource, const D3D11_BOX* src_box);
void ResolveSubresource(ID3D11Resource* dst, UINT dst_subresource, ID3D11Resource* src, UINT src_subresource,
    DXGI_FORMAT format);
void FilterTexture(ID3D11DeviceContext* context, ID3D11Resource* texture);
}

#endif
