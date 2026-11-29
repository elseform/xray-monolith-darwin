#pragma once
#include <cstdint>
#include <chrono>
#include <thread>

// Native startup only. A completed event after Present fences the renderer's
// actual DXMT command stream, including its private child Metal layer.
class NativeStartupFrameFence
{
    ID3D11Query* query_ = nullptr;
    std::uint64_t token_ = 0;
public:
    NativeStartupFrameFence() = default;
    NativeStartupFrameFence(const NativeStartupFrameFence&) = delete;
    NativeStartupFrameFence& operator=(const NativeStartupFrameFence&) = delete;
    ~NativeStartupFrameFence() { reset(); }
    void reset()
    {
        if (query_) query_->Release();
        query_ = nullptr;
        token_ = 0;
    }
    // Loading may stop rendering immediately after this presentation. Poll its
    // fence now, servicing only platform events, rather than requiring another frame.
    template<class ServiceEvents>
    bool wait_after_present(ID3D11Device* device, ID3D11DeviceContext* context,
        std::uint64_t token, ServiceEvents service)
    {
        if (!token) { reset(); return false; }
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        do
        {
            if (poll_after_present(device, context, token)) return true;
            if (!service()) { reset(); return false; }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        } while (std::chrono::steady_clock::now() < deadline);
        return false;
    }
    bool poll_after_present(ID3D11Device* device, ID3D11DeviceContext* context, std::uint64_t token)
    {
        if (!token) { reset(); return false; }
        if (token != token_) reset();
        if (!query_)
        {
            const D3D11_QUERY_DESC desc = { D3D11_QUERY_EVENT, 0 };
            if (FAILED(device->CreateQuery(&desc, &query_))) return false;
            token_ = token;
            context->End(query_);
            context->Flush();
        }
        BOOL complete = FALSE;
        const HRESULT result = context->GetData(query_, &complete, sizeof(complete), 0);
        if (result == S_OK && complete) { reset(); return true; }
        if (FAILED(result)) reset();
        return false;
    }
};
