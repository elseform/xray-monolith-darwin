#pragma once
// Read precisely the records Level Editor writes, independently of pointer size.
#include "../LevelEditor/Engine/communicate.h"
using b_texture64 = b_texture_real;
static_assert(sizeof(b_texture64) == 144);

// The surface pointer exists only in compiler memory, never in build.prj.
#pragma pack(push, 4)
struct b_texture
{
    string128 name;
    u32 dwWidth;
    u32 dwHeight;
    BOOL bHasAlpha;
    u32* pSurface;
};
#pragma pack(pop)
