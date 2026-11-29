#include "stdafx.h"


#include "EThumbnail.h"

//------------------------------------------------------------------------------
// Custom Thumbnail
//------------------------------------------------------------------------------
ECustomThumbnail::ECustomThumbnail(LPCSTR src_name, THMType type)
{
	m_Type		= type;
    m_SrcName   = src_name;
	m_Name 		= ChangeFileExt(xr_string(src_name),".thm");
    m_Age		= 0;
}

//------------------------------------------------------------------------------
ECustomThumbnail::~ECustomThumbnail()
{
}

//------------------------------------------------------------------------------
// Image Thumbnail
//------------------------------------------------------------------------------
EImageThumbnail::~EImageThumbnail()
{
	m_Pixels.clear();
}

void EImageThumbnail::VFlip()
{
	R_ASSERT(!m_Pixels.empty());
	u32 line[THUMB_WIDTH];
    u32 sz_ln=sizeof(u32)*THUMB_WIDTH;
    u32 y2 = THUMB_WIDTH-1;
    for (int y=0; y<THUMB_HEIGHT/2; y++,y2--){
    	CopyMemory(line,m_Pixels.data()+y2*THUMB_WIDTH,sz_ln);
    	CopyMemory(m_Pixels.data()+y2*THUMB_WIDTH,m_Pixels.data()+y*THUMB_WIDTH,sz_ln);
    	CopyMemory(m_Pixels.data()+y*THUMB_WIDTH,line,sz_ln);
    }
}

void EImageThumbnail::CreatePixels(u32* p, u32 w, u32 h)
{
    R_ASSERT(p && (w > 0) && (h > 0));
    m_Pixels.resize(THUMB_SIZE);
    DXTUtils::Filter::Process(m_Pixels.data(), THUMB_WIDTH, THUMB_HEIGHT, p, w, h, DXTUtils::Filter::imf_mitchell);
}

void EImageThumbnail::Update(ID3DBaseTexture*& Texture)
{
    if (m_Pixels.size() == 0)
    {
        if (Texture)
            IM_TEXTURE_RELEASE(Texture);

        Texture = nullptr;

        return;
    }

    ID3D11Device1* device = REDevice;
    if (!device)
        return;

    ID3D11Texture2D* pTexture = nullptr;
    if (Texture != nullptr)
        Texture->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&pTexture);
    else
    {
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = THUMB_WIDTH;
        desc.Height = THUMB_HEIGHT;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        R_CHK(device->CreateTexture2D(&desc, nullptr, &pTexture));
        Texture = pTexture;
    }
    if (!pTexture || !EDevice->GetRenderContext())
        return;
    auto* ctx = (ID3D11DeviceContext1*)EDevice->GetRenderContext();
    for (int i = 0; i < THUMB_HEIGHT; i++)
    {
        D3D11_BOX box = {};
        box.left = 0;
        box.right = THUMB_WIDTH;
        box.top = i;
        box.bottom = i + 1;
        box.front = 0;
        box.back = 1;
        ctx->UpdateSubresource(pTexture, 0, &box,
            Pixels() + (THUMB_WIDTH * (THUMB_HEIGHT - i - 1)),
            THUMB_WIDTH * 4, 0);
    }
    if (Texture != pTexture)
        pTexture->Release();
}


