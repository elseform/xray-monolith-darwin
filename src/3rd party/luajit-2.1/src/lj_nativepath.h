/*
** Native path translation for the X-Ray engine port (macOS).
** The engine hands scripts paths such as "<game root>/appdata\savedgames\x.scop"
** (the VFS builds backslash-separated paths). POSIX needs '/', so every
** library function that passes a script-supplied path to libc translates it.
*/

#ifndef _LJ_NATIVEPATH_H
#define _LJ_NATIVEPATH_H

#include <stddef.h>
#include "lj_arch.h"
#if LJ_TARGET_OSX
#include "xr_save_path.h"
#endif

#if LJ_TARGET_OSX
/* Bound by the engine after VM creation; standalone LuaJIT leaves this NULL. */
extern int (*xr_native_path_hook)(char *out, size_t capacity, const char *path, const char *mode);
static const char *lj_native_path_mode(char *buf, size_t n, const char *p, const char *mode)
{
  if (!xr_save_native_path(buf, n, p)) return p;
  if (xr_native_path_hook) xr_native_path_hook(buf, n, buf, mode);
  return buf;
}
#define LJ_NATIVE(buf, p) lj_native_path_mode(buf, sizeof(buf), p, "r")
#define LJ_NATIVE_MODE(buf, p, mode) lj_native_path_mode(buf, sizeof(buf), p, mode)
#else
#define LJ_NATIVE(buf, p) (p)
#define LJ_NATIVE_MODE(buf, p, mode) (p)
#endif

#endif
