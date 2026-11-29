#pragma once

#include <d3d11.h>

// A shader-readable background for sorted HUD surfaces. CopyResource preserves
// bits; the snapshot must match scene color rather than the lighting accumulator.
class HudSceneSnapshot
{
    ID3D11Texture2D* image = nullptr;
public:
    HudSceneSnapshot() = default;
    HudSceneSnapshot(const HudSceneSnapshot&) = delete;
    HudSceneSnapshot& operator=(const HudSceneSnapshot&) = delete;
    ~HudSceneSnapshot() { if (image) image->Release(); }

    ID3D11Texture2D* texture() const { return image; }

    HRESULT capture(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Texture2D* source)
    {
        if (!device || !context || !source) return E_INVALIDARG;
        D3D11_TEXTURE2D_DESC desc{};
        source->GetDesc(&desc);
        if (desc.SampleDesc.Count != 1 || desc.MipLevels != 1 || desc.ArraySize != 1)
            return E_INVALIDARG;

        D3D11_TEXTURE2D_DESC cached{};
        if (image) image->GetDesc(&cached);
        if (!image || cached.Width != desc.Width || cached.Height != desc.Height || cached.Format != desc.Format)
        {
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            desc.CPUAccessFlags = 0;
            desc.MiscFlags = 0;
            ID3D11Texture2D* replacement = nullptr;
            const HRESULT result = device->CreateTexture2D(&desc, nullptr, &replacement);
            if (FAILED(result)) return result;
            if (image) image->Release();
            image = replacement;
        }
#if defined(__APPLE__) && !defined(_EDITOR) && defined(RENDER) && RENDER == R_R4
        xr_draw_dump::CopyResource(image, source);
#else
        context->CopyResource(image, source);
#endif
        return S_OK;
    }
};
