#include "stdafx.h"
#include "DXTUtils.h"
#include "../../Layers/xrRenderDX10/darwin/dds_loader.h"
#include "../../Layers/xrRenderDX10/darwin/image_encode.h"
#include <algorithm>

namespace
{
	bool ReadFileBytes(const char* fileName, xr_vector<u8>& bytes)
	{
		if (!fileName || !fileName[0])
			return false;
		if (!FS.TryLoad(fileName))
			return false;
		IReader* reader = FS.r_open(fileName);
		if (!reader)
			return false;
		const int size = reader->length();
		bytes.resize(size);
		if (size)
			reader->r(bytes.data(), size);
		FS.r_close(reader);
		return true;
	}

	bool WriteFileBytes(const char* fileName, const void* data, u32 size)
	{
		if (!fileName || !fileName[0])
			return false;
		IWriter* writer = FS.w_open(fileName);
		if (!writer)
			return false;
		if (size)
			writer->w(data, size);
		FS.w_close(writer);
		return true;
	}

	void BoxFilter(u32* dst, u32 dstW, u32 dstH, const u32* src, u32 srcW, u32 srcH)
	{
		if (!dst || !src || !dstW || !dstH || !srcW || !srcH)
			return;
		for (u32 y = 0; y < dstH; ++y)
		{
			const u32 y0 = y * srcH / dstH;
			const u32 y1 = std::max(y0 + 1, (y + 1) * srcH / dstH);
			for (u32 x = 0; x < dstW; ++x)
			{
				const u32 x0 = x * srcW / dstW;
				const u32 x1 = std::max(x0 + 1, (x + 1) * srcW / dstW);
				u64 a = 0, r = 0, g = 0, b = 0, n = 0;
				for (u32 sy = y0; sy < y1; ++sy)
				{
					for (u32 sx = x0; sx < x1; ++sx)
					{
						const u32 p = src[sy * srcW + sx];
						a += color_get_A(p);
						r += color_get_R(p);
						g += color_get_G(p);
						b += color_get_B(p);
						++n;
					}
				}
				if (!n)
					n = 1;
				dst[y * dstW + x] = color_rgba(u32(r / n), u32(g / n), u32(b / n), u32(a / n));
			}
		}
	}

	bool PixelsFromParsedDDS(const xray::dds::Image& image, U8Vec& pixels, u32& w, u32& h, shared_str& format)
	{
		if (image.subresources.empty())
			return false;
		w = image.selected.width;
		h = image.selected.height;
		const D3D11_SUBRESOURCE_DATA& mip0 = image.subresources[0];
		const DXGI_FORMAT fmt = image.selected.format;
		format = "DDS";
		if (fmt == DXGI_FORMAT_R8G8B8A8_UNORM || fmt == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB ||
			fmt == DXGI_FORMAT_B8G8R8A8_UNORM || fmt == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB ||
			fmt == DXGI_FORMAT_B8G8R8X8_UNORM || fmt == DXGI_FORMAT_B8G8R8X8_UNORM_SRGB)
		{
			pixels.resize(w * h * 4);
			const bool bgra = (fmt == DXGI_FORMAT_B8G8R8A8_UNORM || fmt == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB ||
				fmt == DXGI_FORMAT_B8G8R8X8_UNORM || fmt == DXGI_FORMAT_B8G8R8X8_UNORM_SRGB);
			for (u32 y = 0; y < h; ++y)
			{
				const u8* row = static_cast<const u8*>(mip0.pSysMem) + y * mip0.SysMemPitch;
				u8* dest = pixels.data() + y * w * 4;
				for (u32 x = 0; x < w; ++x)
				{
					const u8* px = row + x * 4;
					if (bgra)
					{
						dest[x * 4 + 0] = px[2];
						dest[x * 4 + 1] = px[1];
						dest[x * 4 + 2] = px[0];
						dest[x * 4 + 3] = px[3];
					}
					else
						memcpy(dest + x * 4, px, 4);
				}
			}
			return true;
		}
		return false;
	}

	bool LoadPixels(const char* fileName, U8Vec& pixels, u32& w, u32& h, shared_str& format)
	{
		xr_vector<u8> bytes;
		if (!ReadFileBytes(fileName, bytes) || bytes.empty())
			return false;

		xray::dds::Image image;
		if (SUCCEEDED(xray::dds::Parse(bytes.data(), bytes.size(), image)))
		{
			if (PixelsFromParsedDDS(image, pixels, w, h, format))
				return true;
		}

		xray::image::DecodedImage decoded;
		if (xray::image::Decode(bytes.data(), bytes.size(), decoded) && !decoded.rgba.empty())
		{
			w = decoded.width;
			h = decoded.height;
			pixels.assign(decoded.rgba.begin(), decoded.rgba.end());
			format = "RGBA8";
			return true;
		}
		return false;
	}

	void WriteTGA32(const char* fileName, u32 w, u32 h, const u32* pixels)
	{
		xr_vector<u8> out;
		out.resize(18 + w * h * 4);
		u8* hdr = out.data();
		memset(hdr, 0, 18);
		hdr[2] = 2;
		hdr[12] = u8(w & 0xff);
		hdr[13] = u8((w >> 8) & 0xff);
		hdr[14] = u8(h & 0xff);
		hdr[15] = u8((h >> 8) & 0xff);
		hdr[16] = 32;
		hdr[17] = 8;
		u8* dest = hdr + 18;
		for (u32 y = 0; y < h; ++y)
		{
			const u32* row = pixels + (h - 1 - y) * w;
			for (u32 x = 0; x < w; ++x)
			{
				const u32 p = row[x];
				*dest++ = u8(color_get_B(p));
				*dest++ = u8(color_get_G(p));
				*dest++ = u8(color_get_R(p));
				*dest++ = u8(color_get_A(p));
			}
		}
		WriteFileBytes(fileName, out.data(), (u32)out.size());
	}
}

void DXTUtils::Filter::Process(u32* dst, u32 dstW, u32 dstH, u32* src, u32 srcW, u32 srcH, EIMF_Type)
{
	BoxFilter(dst, dstW, dstH, src, srcW, srcH);
}

void DXTUtils::Filter::Resize(u32* dst, u32 dstW, u32 dstH, u32* out, u32 outW, u32 outH)
{
	BoxFilter(out, outW, outH, dst, dstW, dstH);
}

void DXTUtils::Converter::MakeTGA(const char* From, const char* To)
{
	ImageInfo info = GitPixels(From);
	if (info.W && info.H && !info.P.empty())
		MakeTGA(info.W, info.H, reinterpret_cast<U32Vec&>(info.P), To);
}

void DXTUtils::Converter::MakeTGA(const xr_string& From, const xr_string& To)
{
	MakeTGA(From.c_str(), To.c_str());
}

void DXTUtils::Converter::MakeTGA(u32 w, u32 h, U32Vec& From, const char* To)
{
	if (!From.empty())
		WriteTGA32(To, w, h, From.data());
}

void DXTUtils::Converter::MakeTGA(u32 w, u32 h, U32Vec& From, const xr_string& To)
{
	MakeTGA(w, h, From, To.c_str());
}

void DXTUtils::Converter::MakePNG(const char* From, const char* To)
{
	ImageInfo info = GitPixels(From);
	if (!info.W || !info.H || info.P.empty())
		return;
	std::vector<uint8_t> encoded;
	if (!xray::image::Encode(xray::image::Container::Png, info.P.data(), info.W, info.H, encoded))
		return;
	WriteFileBytes(To, encoded.data(), (u32)encoded.size());
}

void DXTUtils::Converter::MakePNG(const xr_string& From, const xr_string& To)
{
	MakePNG(From.c_str(), To.c_str());
}

int DXTUtils::Compress(const char* out_name, u8* raw_data, u8* /*normal_map*/, u32 w, u32 h, u32 pitch, STextureParams* fmt, u32 /*depth*/)
{
	if (!out_name || !raw_data || !w || !h)
		return -1;
	U8Vec rgba(w * h * 4);
	for (u32 y = 0; y < h; ++y)
	{
		const u8* src = raw_data + y * pitch;
		u8* dst = rgba.data() + y * w * 4;
		if (pitch >= w * 4)
			memcpy(dst, src, w * 4);
		else
			memset(dst, 0, w * 4);
	}
	if (fmt && (fmt->fmt == STextureParams::tfRGB || fmt->fmt == STextureParams::tfRGBA || fmt->fmt == STextureParams::tfA8))
	{
		std::vector<uint8_t> encoded;
		if (xray::image::Encode(xray::image::Container::Png, rgba.data(), w, h, encoded) &&
			WriteFileBytes(out_name, encoded.data(), (u32)encoded.size()))
			return 1;
	}
	U32Vec pixels(w * h);
	memcpy(pixels.data(), rgba.data(), pixels.size() * 4);
	WriteTGA32(out_name, w, h, pixels.data());
	return 1;
}

U8Vec DXTUtils::GitPixels(const char* FileName, u32 NewW, u32 NewH)
{
	ImageInfo info = GitPixels(FileName);
	if (!info.W || !info.H || info.P.empty() || !NewW || !NewH)
		return {};
	if (info.W == NewW && info.H == NewH)
		return info.P;
	U32Vec src(info.W * info.H);
	memcpy(src.data(), info.P.data(), src.size() * 4);
	U32Vec dst(NewW * NewH);
	Filter::Process(dst.data(), NewW, NewH, src.data(), info.W, info.H, Filter::imf_box);
	U8Vec out(NewW * NewH * 4);
	memcpy(out.data(), dst.data(), out.size());
	return out;
}

DXTUtils::ImageInfo DXTUtils::GitPixels(const char* FileName)
{
	ImageInfo info;
	if (!LoadPixels(FileName, info.P, info.W, info.H, info.Format))
		Msg("! DXTUtils::GitPixels failed for '%s'", FileName ? FileName : "");
	return info;
}
