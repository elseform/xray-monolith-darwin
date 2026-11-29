/* Save names are CP1251 engine strings; native installation roots are UTF-8.
 * Only the suffix beneath the savedgames directory crosses this boundary.
 * Never guess encoding from validity: CP1251 "Р°" is also valid UTF-8 bytes.
 * Other directories retain their existing path semantics.
 */
#ifndef XR_SAVE_PATH_H
#define XR_SAVE_PATH_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <errno.h>

static const uint16_t xr_save_cp1251[128] = {
    0x0402, 0x0403, 0x201a, 0x0453, 0x201e, 0x2026, 0x2020, 0x2021,
    0x20ac, 0x2030, 0x0409, 0x2039, 0x040a, 0x040c, 0x040b, 0x040f,
    0x0452, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
    0x0098, 0x2122, 0x0459, 0x203a, 0x045a, 0x045c, 0x045b, 0x045f,
    0x00a0, 0x040e, 0x045e, 0x0408, 0x00a4, 0x0490, 0x00a6, 0x00a7,
    0x0401, 0x00a9, 0x0404, 0x00ab, 0x00ac, 0x00ad, 0x00ae, 0x0407,
    0x00b0, 0x00b1, 0x0406, 0x0456, 0x0491, 0x00b5, 0x00b6, 0x00b7,
    0x0451, 0x2116, 0x0454, 0x00bb, 0x0458, 0x0405, 0x0455, 0x0457,
    0x0410, 0x0411, 0x0412, 0x0413, 0x0414, 0x0415, 0x0416, 0x0417,
    0x0418, 0x0419, 0x041a, 0x041b, 0x041c, 0x041d, 0x041e, 0x041f,
    0x0420, 0x0421, 0x0422, 0x0423, 0x0424, 0x0425, 0x0426, 0x0427,
    0x0428, 0x0429, 0x042a, 0x042b, 0x042c, 0x042d, 0x042e, 0x042f,
    0x0430, 0x0431, 0x0432, 0x0433, 0x0434, 0x0435, 0x0436, 0x0437,
    0x0438, 0x0439, 0x043a, 0x043b, 0x043c, 0x043d, 0x043e, 0x043f,
    0x0440, 0x0441, 0x0442, 0x0443, 0x0444, 0x0445, 0x0446, 0x0447,
    0x0448, 0x0449, 0x044a, 0x044b, 0x044c, 0x044d, 0x044e, 0x044f,
};

static inline int xr_save_separator(char c) { return c == '/' || c == '\\'; }

/* Return the final savedgames component's suffix, or NULL outside that domain. */
static inline const char *xr_save_path_suffix(const char *path)
{
    const char *suffix = NULL;
    const char *p = path;
    while (*p) {
        const char *start;
        size_t i;
        while (xr_save_separator(*p)) ++p;
        start = p;
        while (*p && !xr_save_separator(*p)) ++p;
        if ((size_t)(p - start) == 10) {
            static const char name[] = "savedgames";
            for (i = 0; i < 10; ++i) {
                unsigned char c = (unsigned char)start[i];
                if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
                if (c != (unsigned char)name[i]) break;
            }
            if (i == 10) suffix = *p ? p + 1 : p;
        }
    }
    return suffix;
}

static inline int xr_save_native_path(char *out, size_t capacity, const char *path)
{
    const char *suffix = xr_save_path_suffix(path);
    size_t n = 0;
    const unsigned char *p = (const unsigned char *)path;
    for (; *p; ++p) {
        uint32_t c = *p;
        size_t need = 1;
        if (suffix && (const char *)p >= suffix && c >= 128) {
            c = xr_save_cp1251[c - 128];
            need = c < 0x800 ? 2 : 3;
        }
        if (n + need >= capacity) { errno = ENAMETOOLONG; return 0; }
        if (need == 3) out[n++] = (char)(0xe0 | (c >> 12));
        if (need >= 2) {
            out[n++] = (char)((need == 3 ? 0x80 : 0xc0) | ((c >> 6) & (need == 3 ? 0x3f : 0x1f)));
            out[n++] = (char)(0x80 | (c & 0x3f));
        } else {
            out[n++] = *p == '\\' ? '/' : (char)*p;
        }
    }
    if (n >= capacity) { errno = ENAMETOOLONG; return 0; }
    out[n] = 0;
    return 1;
}

/* Directory enumeration must return the same logical bytes used by save/load.
 * Reject names outside CP1251 instead of returning a name that cannot reopen.
 */
static inline int xr_save_logical_name(char *out, size_t capacity, const char *name)
{
    const unsigned char *p = (const unsigned char *)name;
    size_t n = 0;
    while (*p) {
        uint32_t c = *p++;
        unsigned int byte = c;
        if (c >= 128) {
            size_t remaining, i;
            uint32_t minimum;
            if ((c & 0xe0) == 0xc0) { remaining = 1; minimum = 0x80; c &= 0x1f; }
            else if ((c & 0xf0) == 0xe0) { remaining = 2; minimum = 0x800; c &= 0x0f; }
            else if ((c & 0xf8) == 0xf0) { remaining = 3; minimum = 0x10000; c &= 7; }
            else { errno = EILSEQ; return 0; }
            for (i = 0; i < remaining; ++i) {
                if ((*p & 0xc0) != 0x80) { errno = EILSEQ; return 0; }
                c = (c << 6) | (*p++ & 0x3f);
            }
            if (c < minimum || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff)) { errno = EILSEQ; return 0; }
            for (i = 0; i < 128 && xr_save_cp1251[i] != c; ++i) {}
            if (i == 128) { errno = EILSEQ; return 0; }
            byte = (unsigned int)i + 128;
        }
        if (n + 1 >= capacity) { errno = ENAMETOOLONG; return 0; }
        out[n++] = (char)byte;
    }
    if (n >= capacity) { errno = ENAMETOOLONG; return 0; }
    out[n] = 0;
    return 1;
}
#endif
