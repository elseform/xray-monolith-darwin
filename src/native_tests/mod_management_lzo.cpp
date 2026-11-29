// Test-fixture compressor matching the engine's archive payload format.
#define LZO_NEED_DICT_H
#define D_BITS 14
#define D_INDEX1(d,p) d = DM(DMUL(0x21,DX3(p,5,5,6)) >> 5)
#define D_INDEX2(d,p) d = (d & (D_MASK & 0x7ff)) ^ (D_HIGH | 0x1f)

#include "../xrCore/rt_config1x.h"

#define DO_COMPRESS xr_test_lzo1x_1_compress

extern "C" {
#include "../xrCore/rt_lzo1x_c.ch"
}
