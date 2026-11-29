#pragma once

#define ETOOLS_API

#include "ArbitraryList.h"

#pragma pack(push,1)
struct VIPM_SWR
{
	u32		offset;
	u16		num_tris;
	u16		num_verts;
};
#pragma pack(pop)

struct ETOOLS_API VIPM_Result
{
	ArbitraryList<u16>		permute_verts;
	ArbitraryList<VIPM_SWR>	swr_records;
	ArbitraryList<u16>		indices;
	~VIPM_Result()
	{
		permute_verts.resize(0);
		swr_records.resize(0);
		indices.resize(0);
	}
};

class ETOOLS_API VIMP_Processor
{
	VIPM_Result* g_pResult = 0;

public:
	void				VIPM_Init();
	void				VIPM_AppendVertex(const Fvector3& pt, const Fvector2& uv);
	void				VIPM_AppendFace(u16 v0, u16 v1, u16 v2);
	VIPM_Result* VIPM_Convert(u32 max_sliding_window = u32(-1), float error_tolerance = 0.1f, u32 optimize_vertex_order = 1);
	void				VIPM_Destroy();
};
