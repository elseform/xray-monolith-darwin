// Replacements for the D3DX11 texture helpers the renderer calls (d3dx11.lib is
// Windows-only), over the portable DDS loader (xray::dds, native port).
//
// Implemented: D3DX11GetImageInfoFromMemory, D3DX11CreateTextureFromMemory and
// D3DX11FilterTexture (point filter, the only one R4 requests), plus the screenshot and
// thumbnail helpers (LoadTextureFromTexture, SaveTextureToMemory/File) over xray::dds
// (texture_export.h). Unsupported source or destination formats return E_NOTIMPL and log.
#include "xrPlatform_Darwin.h"
#include <d3d11.h>
#include <D3DX11tex.h>
#include <d3d11shader.h>
#include "dds_loader.h"
#include "../../../xrEngine/darwin/texture_load_stats.h"
#include "texture_export.h"
#include <atomic>
#include <cstdio>

// The renderer's IID_PPV_ARGS(&reflection) instantiates this DXMT template; dxbc_reflection.h
// specialises it inline in its own TU, so the renderer needs one emitted definition.
template<> GUID __uuidof_helper<ID3D11ShaderReflection&>()
{
	return {0x8d536ca1, 0x0cca, 0x4956, {0xa8, 0x37, 0x78, 0x69, 0x63, 0x75, 0x55, 0x84}};
}

static void NotImplemented(const char* name)
{
	fprintf(stderr, "native D3DX11 replacement: %s is not implemented\n", name);
}

HRESULT WINAPI D3DX11GetImageInfoFromMemory(LPCVOID pSrcData, SIZE_T SrcDataSize, ID3DX11ThreadPump*, D3DX11_IMAGE_INFO* pSrcInfo,
	HRESULT* pHResult)
{
	xray::dds::ImageInfo info;
	const char* reason = nullptr;
	HRESULT hr;
	{
		xr_texload::Scope timing(xr_texload::Info);
		hr = xray::dds::Inspect(pSrcData, SrcDataSize, info, &reason);
	}
	if (SUCCEEDED(hr))
	{
		if (pHResult)
			*pHResult = hr;
		if (pSrcInfo)
		{
			pSrcInfo->Width = info.width;
			pSrcInfo->Height = info.height;
			pSrcInfo->Depth = info.depth;
			pSrcInfo->ArraySize = info.arraySize;
			pSrcInfo->MipLevels = info.mipLevels;
			pSrcInfo->MiscFlags = info.miscFlags;
			pSrcInfo->Format = info.format;
			pSrcInfo->ResourceDimension = info.dimension;
			pSrcInfo->ImageFileFormat = D3DX11_IFF_DDS;
		}
		return S_OK;
	}

	// Fallback for non-DDS images (PNG, JPG, BMP) via ImageIO
	xray::image::DecodedImage decoded;
	if (xray::image::Decode(pSrcData, SrcDataSize, decoded))
	{
		if (pHResult)
			*pHResult = S_OK;
		if (pSrcInfo)
		{
			pSrcInfo->Width = decoded.width;
			pSrcInfo->Height = decoded.height;
			pSrcInfo->Depth = 1;
			pSrcInfo->ArraySize = 1;
			pSrcInfo->MipLevels = 1;
			pSrcInfo->MiscFlags = 0;
			pSrcInfo->Format = DXGI_FORMAT_R8G8B8A8_UNORM;
			pSrcInfo->ResourceDimension = D3D11_RESOURCE_DIMENSION_TEXTURE2D;
			pSrcInfo->ImageFileFormat = decoded.container == xray::image::Container::Jpeg ? D3DX11_IFF_JPG :
                decoded.container == xray::image::Container::Bmp ? D3DX11_IFF_BMP : D3DX11_IFF_PNG;
		}
		return S_OK;
	}

	fprintf(stderr, "native D3DX11 replacement: image info rejected (%zu bytes): %s\n", (size_t)SrcDataSize,
		reason ? reason : "unknown");
	if (pHResult)
		*pHResult = hr;
	return hr;
}

HRESULT WINAPI D3DX11CreateTextureFromMemory(ID3D11Device* pDevice, LPCVOID pSrcData, SIZE_T SrcDataSize,
	D3DX11_IMAGE_LOAD_INFO* pLoadInfo, ID3DX11ThreadPump*, ID3D11Resource** ppTexture, HRESULT* pHResult)
{
	const bool staging = pLoadInfo && pLoadInfo->Usage == D3D11_USAGE_STAGING;
	// FirstMipLevel is the engine's texture reduction: skip that many top mips.
	const UINT skip = (pLoadInfo && pLoadInfo->FirstMipLevel != (UINT)D3DX11_DEFAULT) ? pLoadInfo->FirstMipLevel : 0;
	const char* reason = nullptr;
	// LoadTexture's steps, timed separately for frame-time captures.
	HRESULT hr = E_INVALIDARG;
	if (ppTexture)
	{
		*ppTexture = nullptr;
		xray::dds::Image image;
		{
			xr_texload::Scope timing(xr_texload::Parse);
			hr = xray::dds::Parse(pSrcData, SrcDataSize, image, skip, &reason);
		}
		if (SUCCEEDED(hr))
		{
			xr_texload::Scope timing(xr_texload::Mips);
			hr = xray::dds::CompleteCubeChain(image, pSrcData, SrcDataSize);
		}
		if (SUCCEEDED(hr))
		{
			xr_texload::Scope timing(xr_texload::Create);
			hr = xray::dds::CreateTexture(pDevice, image, ppTexture, staging);
		}
		if (SUCCEEDED(hr))
			xr_texload::counters.loads.fetch_add(1, std::memory_order_relaxed);
	}
	if (SUCCEEDED(hr))
	{
		if (pHResult)
			*pHResult = hr;
		return hr;
	}

	// Fallback for non-DDS images (PNG, JPG, BMP) via ImageIO
	xray::image::DecodedImage decoded;
	if (pDevice && ppTexture && xray::image::Decode(pSrcData, SrcDataSize, decoded))
	{
		D3D11_SUBRESOURCE_DATA sub{decoded.rgba.data(), decoded.width * 4, (UINT)decoded.rgba.size()};
		D3D11_TEXTURE2D_DESC desc{
			decoded.width, decoded.height, 1, 1,
			DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0},
			staging ? D3D11_USAGE_STAGING : D3D11_USAGE_IMMUTABLE,
			staging ? 0u : (UINT)D3D11_BIND_SHADER_RESOURCE,
			staging ? (UINT)D3D11_CPU_ACCESS_WRITE : 0u,
			0
		};
		ID3D11Texture2D* out = nullptr;
		hr = pDevice->CreateTexture2D(&desc, &sub, &out);
		if (SUCCEEDED(hr))
			*ppTexture = out;
		if (pHResult)
			*pHResult = hr;
		return hr;
	}

	fprintf(stderr, "native D3DX11 replacement: texture rejected (%zu bytes, hr=0x%08x): %s\n", (size_t)SrcDataSize,
		(unsigned)hr, reason ? reason : "device or texture creation failed");
	if (pHResult)
		*pHResult = hr;
	return hr;
}

HRESULT WINAPI D3DX11FilterTexture(ID3D11DeviceContext* pContext, ID3D11Resource* pTexture, UINT, UINT Filter)
{
	ID3D11Texture2D* texture = nullptr;
	if (!pTexture || FAILED(pTexture->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&texture)))
		return E_INVALIDARG;
	// R4 asks for D3DX10_FILTER_POINT only (the noise mip chain).
	const HRESULT hr = xray::dds::FilterPoint(pContext, texture);
	texture->Release();
	return hr;
}

namespace
{
class MemoryBlob final : public ID3D10Blob
{
public:
	explicit MemoryBlob(std::vector<uint8_t>&& data) : m_data(std::move(data)) {}

	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override
	{
		if (!object)
			return E_POINTER;
		if (riid == __uuidof(IUnknown) || riid == __uuidof(ID3D10Blob))
		{
			*object = static_cast<ID3D10Blob*>(this);
			AddRef();
			return S_OK;
		}
		*object = nullptr;
		return E_NOINTERFACE;
	}
	ULONG STDMETHODCALLTYPE AddRef() override { return ++m_refs; }
	ULONG STDMETHODCALLTYPE Release() override
	{
		const ULONG refs = --m_refs;
		if (!refs)
			delete this;
		return refs;
	}
	LPVOID STDMETHODCALLTYPE GetBufferPointer() override { return m_data.data(); }
	SIZE_T STDMETHODCALLTYPE GetBufferSize() override { return m_data.size(); }

private:
	std::vector<uint8_t> m_data;
	std::atomic<ULONG> m_refs{1};
};

bool ToFileFormat(D3DX11_IMAGE_FILE_FORMAT format, xray::dds::FileFormat& out)
{
	switch (format)
	{
	case D3DX11_IFF_DDS: out = xray::dds::FileFormat::Dds; return true;
	case D3DX11_IFF_JPG: out = xray::dds::FileFormat::Jpg; return true;
	case D3DX11_IFF_PNG: out = xray::dds::FileFormat::Png; return true;
	case D3DX11_IFF_BMP: out = xray::dds::FileFormat::Bmp; return true;
	default: return false;
	}
}
}

HRESULT WINAPI D3DX11LoadTextureFromTexture(ID3D11DeviceContext* pContext, ID3D11Resource* pSrcTexture, D3DX11_TEXTURE_LOAD_INFO* pLoadInfo,
	ID3D11Resource* pDstTexture)
{
	// The renderer always passes no load info: whole source into whole destination.
	if (pLoadInfo)
	{
		NotImplemented("D3DX11LoadTextureFromTexture with load info");
		return E_NOTIMPL;
	}
	const HRESULT hr = xray::dds::Resample(pContext, pSrcTexture, pDstTexture);
	if (FAILED(hr))
		fprintf(stderr, "native D3DX11 replacement: LoadTextureFromTexture failed (0x%08x)\n", (unsigned)hr);
	return hr;
}

HRESULT WINAPI D3DX11SaveTextureToMemory(ID3D11DeviceContext* pContext, ID3D11Resource* pSrcTexture, D3DX11_IMAGE_FILE_FORMAT DestFormat,
	ID3D10Blob** ppDestBuf, UINT)
{
	xray::dds::FileFormat format;
	if (!ppDestBuf || !ToFileFormat(DestFormat, format))
		return E_INVALIDARG;
	std::vector<uint8_t> bytes;
	const HRESULT hr = xray::dds::Encode(pContext, pSrcTexture, format, bytes);
	if (FAILED(hr))
	{
		fprintf(stderr, "native D3DX11 replacement: SaveTextureToMemory failed (0x%08x)\n", (unsigned)hr);
		return hr;
	}
	*ppDestBuf = new MemoryBlob(std::move(bytes));
	return S_OK;
}

HRESULT WINAPI D3DX11SaveTextureToFileA(ID3D11DeviceContext* pContext, ID3D11Resource* pSrcTexture, D3DX11_IMAGE_FILE_FORMAT DestFormat, LPCSTR pDestFile)
{
	ID3D10Blob* blob = nullptr;
	const HRESULT hr = D3DX11SaveTextureToMemory(pContext, pSrcTexture, DestFormat, &blob, 0);
	if (FAILED(hr))
		return hr;
	FILE* file = pDestFile ? fopen(pDestFile, "wb") : nullptr;
	HRESULT result = E_FAIL;
	if (file)
	{
		if (fwrite(blob->GetBufferPointer(), 1, blob->GetBufferSize(), file) == blob->GetBufferSize())
			result = S_OK;
		fclose(file);
	}
	blob->Release();
	return result;
}
