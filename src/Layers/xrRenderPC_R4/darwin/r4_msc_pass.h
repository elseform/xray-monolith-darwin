#pragma once
#ifdef __APPLE__

#include <string>
#include <vector>
#include <array>
#include <span>
#include <memory>
#include <map>
#include <unordered_map>
#include <set>
#include <utility>

struct IMTLD3D11ContextExt5;
namespace xr_msc_shader { struct Stage; }

// The shared R4 backend owns these handles. DXMT retains each submitted pipeline
// and its resources until the associated commands have been encoded.
class R4MSCPass
{
public:
    R4MSCPass() = default;
    ~R4MSCPass();
    R4MSCPass(const R4MSCPass&) = delete;
    R4MSCPass& operator=(const R4MSCPass&) = delete;

    void Reset();
    void StartCoverage();
    void StopCoverage();
    void CountDraw(bool msc)
    {
        if (coverage_active_)
            ++(msc ? msc_draws_ : ordinary_draws_);
    }
    // Called after the shared backend has applied the complete D3D11 draw state.
    // instances 0 is a plain DrawIndexed; otherwise as DrawIndexedInstanced.
    bool Render(SVS* vertex, SPS* pixel, SDeclaration* declaration, u32 stride,
        std::span<ID3D11RenderTargetView* const> targets, ID3D11DepthStencilView* depth,
        u32 count, u32 start_index, INT base_vertex, u32 instances = 0, u32 start_instance = 0);
    // As Draw: count vertices from start_vertex, no index buffer.
    bool RenderNonIndexed(SVS* vertex, SPS* pixel, SDeclaration* declaration, u32 stride,
        std::span<ID3D11RenderTargetView* const> targets, ID3D11DepthStencilView* depth,
        u32 count, u32 start_vertex);
    // Logs once per shader pair why DXMT draws it while d_msc is on.
    void Skip(SVS* vertex, SPS* pixel, const char* reason);

private:
    bool coverage_active_ = false;
    u64 msc_draws_ = 0;
    u64 ordinary_draws_ = 0;
    u32 first_frame_ = 0;
    std::map<std::string, u64, std::less<>> reasons_;
    void CountReason(const char* reason);

    struct Pipeline
    {
        std::string name;
        std::string vertex;
        std::string pixel;
        ref_declaration declaration;
        ref_vs vertex_resource;
        ref_ps pixel_resource;
        u32 stride = 0;
        // Per-instance stride of vertex buffer slot 1; 0 for per-vertex pipelines.
        u32 instance_stride = 0;
        std::array<DXGI_FORMAT, 4> formats;
        DXGI_FORMAT depth_format;
        u32 targets = 0;
        bool supported = false;
        bool created = false;
        u64 handle = 0;
        u64 submitted = 0;
        u64 fallback = 0;
        // The vertex/pixel variants matching this declaration and vertex outputs.
        std::shared_ptr<const xr_msc_shader::Stage> linked_vertex;
        std::shared_ptr<const xr_msc_shader::Stage> linked_pixel;
        // Why an unsupported pipeline stays on DXMT.
        const char* reason = nullptr;
        // Why a supported pipeline has no handle.
        std::string failure;
    };

    struct Key
    {
        const void* vertex;
        const void* pixel;
        const void* declaration;
        u32 stride;
        std::array<DXGI_FORMAT, 4> formats;
        DXGI_FORMAT depth_format;
        bool operator==(const Key&) const = default;
    };
    struct KeyHash
    {
        size_t operator()(const Key& key) const;
    };

    // Draw states are looked up by resource identity on every draw; pipelines
    // are created on the first draw and shared by converted variant.
    Pipeline* Find(SVS* vertex, SPS* pixel, SDeclaration* declaration, u32 stride,
        std::span<ID3D11RenderTargetView* const> targets, ID3D11DepthStencilView* depth);
    void Create(Pipeline& pipeline);
    bool Draw(SVS* vertex, SPS* pixel, SDeclaration* declaration, u32 stride,
        std::span<ID3D11RenderTargetView* const> targets, ID3D11DepthStencilView* depth,
        u32 count, u32 start, INT base_vertex, u32 instances, u32 start_instance, bool indexed);
    IMTLD3D11ContextExt5* context_ = nullptr;
    std::vector<std::unique_ptr<Pipeline>> pipelines_;
    // Entries keep their shaders and declaration alive so a key's addresses
    // cannot be reused by other resources while it is cached.
    struct Entry
    {
        Pipeline* pipeline;
        ref_vs vertex;
        ref_ps pixel;
        ref_declaration declaration;
    };
    std::unordered_map<Key, Entry, KeyHash> lookup_;
    std::set<std::pair<const void*, const void*>> skipped_;
};

#endif
