#include "stdafx.h"
#include "EThumbnail.h"

ECORE_API EImageThumbnail* CreateThumbnail(LPCSTR src_name, ECustomThumbnail::THMType type, bool bLoad)
{
    switch (type){
    case ECustomThumbnail::ETObject: 	return new EObjectThumbnail	(src_name,bLoad);
    case ECustomThumbnail::ETTexture:	return new ETextureThumbnail(src_name,bLoad);
    case ECustomThumbnail::ETGroup:		return new EGroupThumbnail	(src_name,bLoad);
    default: NODEFAULT;
    }
    return 0;
}
