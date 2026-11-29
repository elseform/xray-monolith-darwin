// Keep launcher archive inspection independent of Core initialization and its
// global filesystem. This is the engine's safe LZO decoder under a private name.
#include "../../../xrCore/rt_config1x.h"

#define LZO_TEST_OVERRUN
#define DO_DECOMPRESS xr_launcher_lzo1x_decompress_safe

extern "C" {
#include "../../../xrCore/rt_lzo1x_d.ch"
}
