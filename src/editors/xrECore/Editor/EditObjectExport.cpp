#include "stdafx.h"
#include "EditObject.h"
#include "ExportSkeleton.h"
#include "ExportObjectOGF.h"

bool CEditableObject::ExportOGF(LPCSTR fn, u8 infl)
{
	UpdateBox		();
	CMemoryWriter	F;

    if (PrepareOGF(F,infl,true,NULL))
	{
    	return F.save_to(fn);
    }
    return false;
}

bool CEditableObject::ExportOMF(LPCSTR fn)
{
	UpdateBox		();
	CMemoryWriter	F;
    if (PrepareOMF(F))
	{
    	return F.save_to(fn);
    }
    return false;
}

bool CEditableObject::ExportOBJ(LPCSTR fn)
{
	UpdateBox			();
    CExportObjectOGF E(this);
	CMemoryWriter F;
    if (E.ExportAsWavefrontOBJ(F,fn))
	{
    	return F.save_to(fn);
    }
    return false;
}
