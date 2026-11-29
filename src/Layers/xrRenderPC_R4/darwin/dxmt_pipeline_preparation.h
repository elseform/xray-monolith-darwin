#pragma once
// Version 1 of DXMT's separate device extension; keep in sync with
// d3d11_interfaces.hpp. No existing context/device vtable changes.
struct MTL_PIPELINE_PREPARATION_STATUS {
    UINT Size, Version, Completed, Total, Failed, Unsupported;
    BOOL Canceled;
};
typedef BOOL (STDMETHODCALLTYPE *MTL_PIPELINE_PROGRESS)(const MTL_PIPELINE_PREPARATION_STATUS*, void*);
static const GUID IID_IMTLD3D11PipelinePreparation1 = {
    0x283c9e55, 0x3d63, 0x4f5f, {0xba, 0xce, 0x5e, 0x06, 0x25, 0x5e, 0x8f, 0x41}};
struct IMTLD3D11PipelinePreparation1 : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE PreparePipelines(MTL_PIPELINE_PROGRESS callback, void* context) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPipelinePreparationStatus(MTL_PIPELINE_PREPARATION_STATUS* status) = 0;
    virtual void STDMETHODCALLTYPE CancelPipelinePreparation() = 0;
};
