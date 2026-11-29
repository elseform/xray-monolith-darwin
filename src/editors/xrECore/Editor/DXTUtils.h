#pragma once

#include "../../Layers/xrRender/ETextureParams.h"

namespace DXTUtils
{
	struct ImageInfo
	{
		u32 W = 0;
		u32 H = 0;
		U8Vec P;
		shared_str Format;
	};

	struct Converter
	{
		static void MakeTGA(const char* From, const char* To);
		static void MakeTGA(const xr_string& From, const xr_string& To);
		static void MakeTGA(u32 w, u32 h, U32Vec& From, const char* To);
		static void MakeTGA(u32 w, u32 h, U32Vec& From, const xr_string& To);
		static void MakePNG(const char* From, const char* To);
		static void MakePNG(const xr_string& From, const xr_string& To);
	};

	struct Filter
	{
		enum EIMF_Type
		{
			imf_filter = 0,
			imf_box,
			imf_triangle,
			imf_bell,
			imf_b_spline,
			imf_lanczos3,
			imf_mitchell,
			imf_FORCEDWORD = 0xffffffff
		};

		static void Process(u32* dst, u32 dstW, u32 dstH, u32* src, u32 srcW, u32 srcH, EIMF_Type FILTER);
		static void Resize(u32* dst, u32 dstW, u32 dstH, u32* out, u32 outW, u32 outH);
	};

	int Compress(const char* out_name, u8* raw_data, u8* normal_map, u32 w, u32 h, u32 pitch, STextureParams* fmt, u32 depth);
	U8Vec GitPixels(const char* FileName, u32 NewW, u32 NewH);
	ImageInfo GitPixels(const char* FileName);
}
