#pragma once
#include "../../../Layers/xrRender/ETextureParams.h"
namespace CompilerDXT {
struct Filter {
    enum EIMF_Type { imf_filter, imf_box, imf_triangle, imf_bell, imf_b_spline,
        imf_lanczos3, imf_mitchell, imf_FORCEDWORD = 0xffffffff };
    static void Process(u32* dst, u32 dstW, u32 dstH, u32* src, u32 srcW, u32 srcH, EIMF_Type filter);
};
int Compress(const char* file, u8* source, u8* normal, u32 width, u32 height,
    u32 pitch, STextureParams* params, u32 depth);
}
