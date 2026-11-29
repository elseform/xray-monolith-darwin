#pragma once
// Engine-side declaration of DXMT's context extension, queried from the immediate context.
// Must match dxmt/src/d3d11/d3d11_interfaces.hpp: the vtable order is IUnknown, then
// IMTLD3D11ContextExt (TemporalUpscale, BeginUAVOverlap, EndUAVOverlap), IMTLD3D11ContextExt1
// (CheckFeatureSupport), IMTLD3D11ContextExt2 (SpatialUpscale), IMTLD3D11ContextExt3
// (CaptureNextTemporalUpscale), IMTLD3D11ContextExt4 (InterpolateFrame,
// GetFrameInterpolationStatus), IMTLD3D11ContextExt5 (CreateMSCPipeline,
// DestroyMSCPipeline, DrawMSCIndexed). The context-extension ABI CTest
// compares the GUID and the method order against the DXMT checkout.

// Field order matches DXMT MTL_TEMPORAL_UPSCALE_D3D11_DESC. BOOL is 4 bytes.
struct MTL_TEMPORAL_UPSCALE_D3D11_DESC
{
    UINT InputContentWidth;
    UINT InputContentHeight;
    UINT ColorSubrectBaseX;
    UINT ColorSubrectBaseY;
    UINT DepthSubrectBaseX;
    UINT DepthSubrectBaseY;
    UINT MotionVectorSubrectBaseX;
    UINT MotionVectorSubrectBaseY;
    UINT OutputSubrectBaseX;
    UINT OutputSubrectBaseY;
    BOOL AutoExposure;
    BOOL InReset;
    BOOL DepthReversed;
    BOOL MotionVectorInDisplayRes;
    ID3D11Resource* Color;
    ID3D11Resource* Depth;
    ID3D11Resource* MotionVector;
    ID3D11Resource* Output;
    FLOAT MotionVectorScaleX;
    FLOAT MotionVectorScaleY;
    FLOAT PreExposure;
    ID3D11Resource* ExposureTexture;
    FLOAT JitterOffsetX;
    FLOAT JitterOffsetY;
    ID3D11Resource* ReactiveMask; // optional, Color size: 0 keeps history, 1 ignores it
};

struct MTL_SPATIAL_UPSCALE_D3D11_DESC
{
    ID3D11Resource* Color;
    ID3D11Resource* Output;
};

enum MTL_FEATURE_DARWIN
{
    MTL_FEATURE_DARWIN_METALFX_TEMPORAL_SCALER = 0,
    MTL_FEATURE_DARWIN_METALFX_SPATIAL_SCALER = 1,
    MTL_FEATURE_DARWIN_METALFX_FRAME_INTERPOLATION = 2,
};

// 5d8b3f0c-6a2e-4c1f-9b47-2e0a8c91f6d3
static const GUID IID_IMTLD3D11ContextExt2 = {
    0x5d8b3f0c, 0x6a2e, 0x4c1f, {0x9b, 0x47, 0x2e, 0x0a, 0x8c, 0x91, 0xf6, 0xd3}};

struct IMTLD3D11ContextExt2 : public IUnknown
{
    virtual HRESULT STDMETHODCALLTYPE TemporalUpscale(const MTL_TEMPORAL_UPSCALE_D3D11_DESC* pDesc) = 0;
    virtual void STDMETHODCALLTYPE BeginUAVOverlap() = 0;
    virtual void STDMETHODCALLTYPE EndUAVOverlap() = 0;
    virtual HRESULT STDMETHODCALLTYPE CheckFeatureSupport(MTL_FEATURE_DARWIN Feature, void* pData, UINT Size) = 0;
    virtual HRESULT STDMETHODCALLTYPE SpatialUpscale(const MTL_SPATIAL_UPSCALE_D3D11_DESC* pDesc) = 0;
};

// b1d82f74-52ad-49cc-93d7-72f8e9a04136
static const GUID IID_IMTLD3D11ContextExt3 = {
    0xb1d82f74, 0x52ad, 0x49cc, {0x93, 0xd7, 0x72, 0xf8, 0xe9, 0xa0, 0x41, 0x36}};

struct IMTLD3D11ContextExt3 : public IMTLD3D11ContextExt2
{
    // Capture the chunk containing the next valid temporal submission; requires
    // MTL_CAPTURE_ENABLED=1 before the first Metal device is created.
    virtual HRESULT STDMETHODCALLTYPE CaptureNextTemporalUpscale() = 0;
};

// Version 1: caller-owned immutable snapshots and generated output. S_FALSE
// accepts warm-up work without making that generated frame presentation-ready.
struct MTL_FRAME_INTERPOLATION_D3D11_DESC
{
    UINT Size, Version;
    UINT64 Generation, FrameId, PreviousFrameId;
    BOOL Reset, DepthReversed, UIComposited;
    FLOAT MotionScaleX, MotionScaleY, JitterX, JitterY;
    FLOAT DeltaTime, NearPlane, FarPlane, FieldOfView, AspectRatio;
    ID3D11Resource *Color, *PreviousColor, *Depth, *Motion, *UI, *Output;
};

struct MTL_FRAME_INTERPOLATION_D3D11_STATUS
{
    UINT Size, Version, Phase, Pending;
    BOOL Ready;
    UINT64 Generation, QueuedFrame, CompletedGeneration, CompletedFrame;
    UINT64 FailedGeneration, FailedFrame, Error;
};

enum MTL_FRAME_INTERPOLATION_PHASE
{
    MTL_FRAME_INTERPOLATION_IDLE = 0,
    MTL_FRAME_INTERPOLATION_QUEUED = 1,
    MTL_FRAME_INTERPOLATION_WARMING = 2,
    MTL_FRAME_INTERPOLATION_COMPLETED = 3,
    MTL_FRAME_INTERPOLATION_FAILED = 4,
    MTL_FRAME_INTERPOLATION_CANCELED = 5,
};

static const GUID IID_IMTLD3D11ContextExt4 = {
    0x2a390d61, 0x84a3, 0x4d51, {0xbc, 0x91, 0x32, 0x6c, 0x1e, 0xa2, 0x65, 0x73}};

struct IMTLD3D11ContextExt4 : public IMTLD3D11ContextExt3
{
    virtual HRESULT STDMETHODCALLTYPE InterpolateFrame(const MTL_FRAME_INTERPOLATION_D3D11_DESC* desc) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetFrameInterpolationStatus(MTL_FRAME_INTERPOLATION_D3D11_STATUS* status) = 0;
};

// MSC draws: Metal Shader Converter libraries drawn inside DXMT's command stream
// with the currently bound D3D11 state. Matches DXMT's IMTLD3D11ContextExt5.
// An SRV binding takes a texture, or a raw or structured buffer.
enum MTL_MSC_BINDING_TYPE : UINT
{
    MTL_MSC_BINDING_SRV = 0,
    MTL_MSC_BINDING_CBV = 1,
    MTL_MSC_BINDING_SAMPLER = 2,
};

struct MTL_MSC_BINDING
{
    UINT Type;   // MTL_MSC_BINDING_TYPE
    UINT Slot;   // D3D11 register of the shader's stage
    UINT Offset; // byte offset of the entry in the top-level argument buffer
};

struct MTL_MSC_VERTEX_ATTRIBUTE
{
    UINT Index; // Metal attribute index from the converter's reflection
    DXGI_FORMAT Format;
    UINT Offset; // byte offset in the attribute's vertex buffer
};

struct MTL_MSC_PIPELINE_D3D11_DESC
{
    UINT Size; // sizeof(MTL_MSC_PIPELINE_D3D11_DESC)
    const void* VertexLibrary;
    UINT64 VertexLibrarySize;
    const void* PixelLibrary;
    UINT64 PixelLibrarySize;
    const MTL_MSC_BINDING* VertexBindings;
    UINT NumVertexBindings;
    UINT VertexTableSize;
    const MTL_MSC_BINDING* PixelBindings;
    UINT NumPixelBindings;
    UINT PixelTableSize;
    const MTL_MSC_VERTEX_ATTRIBUTE* Attributes;
    UINT NumAttributes;
    UINT VertexStride;
    // UNKNOWN selects a color-only pass.
    DXGI_FORMAT DepthStencilFormat;
    // Zero targets is a depth-only pass; the converted fragment shader still
    // runs, so discard in the source still applies. RenderTargetFormats[i] may
    // be UNKNOWN below NumRenderTargets for a slot that stays unbound.
    UINT NumRenderTargets;
    DXGI_FORMAT RenderTargetFormats[8];
    // Optional per-instance attributes in vertex buffer slot 1, one step per
    // instance. Zero attributes keep the pipeline per-vertex only.
    const MTL_MSC_VERTEX_ATTRIBUTE* InstanceAttributes;
    UINT NumInstanceAttributes;
    UINT InstanceStride;
    // Bit i is set when the pixel shader writes SV_Target i. Attachments it
    // does not write keep their contents.
    UINT PixelOutputMask;
    UINT Flags; // MTL_MSC_PIPELINE_FLAG_*
};

enum MTL_MSC_PIPELINE_FLAG : UINT
{
    // The vertex library reads SV_VertexID or SV_InstanceID. Each draw passes
    // the converter's draw arguments and index type in vertex slots 4 and 5.
    MTL_MSC_PIPELINE_FLAG_DRAW_PARAMS = 1,
};

// Draws with viewport 0, vertex buffer slot 0 (and slot 1 for instanced
// pipelines), the index buffer and reflected VS/PS resources. The bound RTVs,
// depth/stencil view, blend state, blend factor, scissor, depth/stencil and
// rasterizer state apply as for a translated draw. Unbound SRVs, constant
// buffers and samplers read as DXMT's translated draws read them. DXMT draws
// a pipeline with one fully written target, no depth and no instance stream
// with culling off.
struct MTL_MSC_DRAW_D3D11_DESC
{
    UINT Size; // sizeof(MTL_MSC_DRAW_D3D11_DESC)
    UINT Flags; // MTL_MSC_DRAW_FLAG_*
    UINT64 Pipeline;
    UINT IndexCount, StartIndex;
    INT BaseVertex;
    // As DrawIndexedInstanced; plain draws pass 1.
    UINT InstanceCount, StartInstance;
    // When the bound state is rejected, the reason is written here,
    // NUL-terminated and truncated to ReasonSize.
    char* Reason;
    UINT ReasonSize;
};

enum MTL_MSC_DRAW_FLAG : UINT
{
    // As Draw/DrawInstanced: IndexCount is the vertex count and StartIndex the
    // start vertex; BaseVertex is ignored and no index buffer is read.
    MTL_MSC_DRAW_FLAG_NON_INDEXED = 1,
};

// e74b97ab-af3b-4a6f-9920-dc03541e74a2
static const GUID IID_IMTLD3D11ContextExt5 = {
    0xe74b97ab, 0xaf3b, 0x4a6f, {0x99, 0x20, 0xdc, 0x03, 0x54, 0x1e, 0x74, 0xa2}};

struct IMTLD3D11ContextExt5 : public IMTLD3D11ContextExt4
{
    virtual HRESULT STDMETHODCALLTYPE CreateMSCPipeline(const MTL_MSC_PIPELINE_D3D11_DESC* desc, UINT64* pipeline) = 0;
    virtual void STDMETHODCALLTYPE DestroyMSCPipeline(UINT64 pipeline) = 0;
    virtual HRESULT STDMETHODCALLTYPE DrawMSCIndexed(const MTL_MSC_DRAW_D3D11_DESC* desc) = 0;
};

// One-shot immutable real/generated pair consumed by the next ordinary Present.
struct MTL_FRAME_GENERATION_PRESENT_DESC {
  UINT Size, Version;
  UINT64 Generation, FrameId;
  FLOAT DeltaTime;
  ID3D11Resource *Real, *Generated;
};
struct MTL_FRAME_GENERATION_PRESENT_STATUS {
  UINT Size, Version;
  UINT64 Generation, FrameId;
  UINT Pending, Reason;
  UINT64 RealCount, GeneratedCount;
  double LastRealTime, LastGeneratedTime;
};
static const GUID IID_IMTLDXGIFrameGeneration = {
    0x8c7da702, 0xf137, 0x4c73, {0xa7, 0x90, 0x62, 0xd7, 0x9e, 0x92, 0x16, 0x81}};
struct IMTLDXGIFrameGeneration : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE QueueFrameGeneration(const MTL_FRAME_GENERATION_PRESENT_DESC *desc) = 0;
  virtual HRESULT STDMETHODCALLTYPE ResetFrameGeneration(UINT64 generation) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetFrameGenerationStatus(MTL_FRAME_GENERATION_PRESENT_STATUS *status) = 0;
};
