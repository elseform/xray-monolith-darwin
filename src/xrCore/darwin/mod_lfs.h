#ifndef XR_MOD_LFS_H
#define XR_MOD_LFS_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Paths are already normalized/encoded by the caller. No archive members. */
int xr_mod_translate_path(char *out, size_t capacity, const char *path, const char *mode);
/* 1: handled, 0: inactive (use libc), -1: errno set. */
int xr_mod_change_dir(const char *path);
char *xr_mod_current_dir(void); /* malloc-owned; NULL on error */
/* 1: merged directory opened, 0: unmanaged (use libc), -1: errno set. */
int xr_mod_dir_open(const char *path, void **directory);
const char *xr_mod_dir_next(void *directory);
void xr_mod_dir_close(void *directory);
#ifdef __cplusplus
}
#endif
#endif
