#include "stdafx.h"
#include "PropSlimTools.h"

void VIMP_Processor::VIPM_Init()
{
	VIPM_Destroy();
}

void VIMP_Processor::VIPM_AppendVertex(const Fvector3&, const Fvector2&)
{
}

void VIMP_Processor::VIPM_AppendFace(u16, u16, u16)
{
}

VIPM_Result* VIMP_Processor::VIPM_Convert(u32, float, u32)
{
	return nullptr;
}

void VIMP_Processor::VIPM_Destroy()
{
	xr_delete(g_pResult);
}
