#include "stdafx.h"
#include "ETools.h"

namespace ETOOLS
{
	void SimplifyCubeMap(u32* src_data, u32 src_width, u32 src_height, u32* dst_data, u32 dst_width, u32 dst_height, float, pb_callback cb, void* pb_data)
	{
		DXTUtils::Filter::Process(dst_data, dst_width, dst_height, src_data, src_width, src_height, DXTUtils::Filter::imf_box);
		if (cb)
		{
			float val = 1.f;
			cb(pb_data, val);
		}
	}
}
