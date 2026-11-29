/*
* lmarshal.c
* A Lua library for serializing and deserializing Lua values
* Richard Hundt <richardhundt@gmail.com>
*
* License: MIT
*
* Copyright (c) 2010 Richard Hundt
*
* Permission is hereby granted, free of charge, to any person
* obtaining a copy of this software and associated documentation
* files (the "Software"), to deal in the Software without
* restriction, including without limitation the rights to use,
* copy, modify, merge, publish, distribute, sublicense, and/or sell
* copies of the Software, and to permit persons to whom the
* Software is furnished to do so, subject to the following
* conditions:
*
* The above copyright notice and this permission notice shall be
* included in all copies or substantial portions of the Software.
*
* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
* OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
* NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
* HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
* WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
* FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
* OTHER DEALINGS IN THE SOFTWARE.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "lua.h"
#include "lualib.h"
#include "lauxlib.h"
#include "lmarshal.h"


#define MAR_TREF 1
#define MAR_TVAL 2
#define MAR_TUSR 3

#define MAR_CHR 1
#define MAR_I32 4
#define MAR_I64 8

#define MAR_MAGIC 0x8e
#define SEEN_IDX  3

typedef struct mar_Buffer {
    size_t size;
    size_t seek;
    size_t head;
    char*  data;
} mar_Buffer;

static int mar_encode_table(lua_State *L, mar_Buffer *buf, size_t *idx);
static int mar_decode_table(lua_State *L, const char* buf, size_t len, size_t *idx);

static void buf_init(lua_State *L, mar_Buffer *buf)
{
    buf->size = 128;
    buf->seek = 0;
    buf->head = 0;
    if (!(buf->data = malloc(buf->size))) luaL_error(L, "Out of memory!");
}

static void buf_done(lua_State* L, mar_Buffer *buf)
{
    free(buf->data);
}

static int buf_write(lua_State* L, const char* str, size_t len, mar_Buffer *buf)
{
    if (len > UINT32_MAX) luaL_error(L, "buffer too long");
    if (buf->size - buf->head < len) {
        size_t new_size = buf->size << 1;
        size_t cur_head = buf->head;
        while (new_size - cur_head <= len) {
            new_size = new_size << 1;
        }
        if (!(buf->data = realloc(buf->data, new_size))) {
            luaL_error(L, "Out of memory!");
        }
        buf->size = new_size;
    }
    memcpy(&buf->data[buf->head], str, len);
    buf->head += len;
    return 0;
}

static const char* buf_read(lua_State *L, mar_Buffer *buf, size_t *len)
{
    if (buf->seek < buf->head) {
        buf->seek = buf->head;
        *len = buf->seek;
        return buf->data;
    }
    *len = 0;
    return NULL;
}


/*
** Portable closures.
**
** A closure is stored as `lua_dump` bytecode. The Windows engine (LuaJIT 2.0, bytecode format 1) and
** the native engine (LuaJIT 2.1 with GC64/FR2, format 2) write incompatible bytecode: the version
** and flags differ, eleven opcodes are only in 2.1 (so opcode numbers shift) and the call frame
** layout differs, so there is no general converter.
**
** Saves hold very few distinct functions (the CTime constructor closure of _g.script and the
** artefact movement `next` of drx_da_main_artefacts_movement.script). For exactly these known bodies
** the other format is substituted: when encoding, so a Windows engine can read a native save, and
** when decoding, so a Windows save keeps its closures natively. Any other function is untouched
** (encode) or rejected as before (decode). The upvalues are separate plain values and need no
** conversion. Writing the Windows format is on unless DARWIN_PORTABLE_SAVES=0 (ANOMALY_PORTABLE_SAVES accepted).
*/
static const unsigned char MAR_CTIME_V1[] = {
    0x82, 0x01, 0x00, 0x00, 0x0a, 0x07, 0x03, 0x00, 0x0e, 0x22, 0xb8, 0x04,
    0x04, 0x34, 0x00, 0x00, 0x00, 0x37, 0x00, 0x01, 0x00, 0x3e, 0x00, 0x01,
    0x02, 0x10, 0x02, 0x00, 0x00, 0x37, 0x01, 0x02, 0x00, 0x2b, 0x03, 0x00,
    0x00, 0x2b, 0x04, 0x01, 0x00, 0x2b, 0x05, 0x02, 0x00, 0x2b, 0x06, 0x03,
    0x00, 0x2b, 0x07, 0x04, 0x00, 0x2b, 0x08, 0x05, 0x00, 0x2b, 0x09, 0x06,
    0x00, 0x3e, 0x01, 0x09, 0x01, 0x48, 0x00, 0x02, 0x00, 0x01, 0x80, 0x02,
    0x80, 0x03, 0x80, 0x04, 0x80, 0x05, 0x80, 0x06, 0x80, 0x07, 0x80, 0x08,
    0x73, 0x65, 0x74, 0x0a, 0x43, 0x54, 0x69, 0x6d, 0x65, 0x09, 0x67, 0x61,
    0x6d, 0x65, 0x01, 0x01, 0x01, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02,
    0x02, 0x02, 0x02, 0x03, 0x59, 0x00, 0x4d, 0x00, 0x44, 0x00, 0x68, 0x00,
    0x6d, 0x00, 0x73, 0x00, 0x6d, 0x73, 0x00, 0x74, 0x00, 0x04, 0x0b, 0x00,
    0x00
};

static const unsigned char MAR_CTIME_V2[] = {
    0x82, 0x01, 0x80, 0x00, 0x0b, 0x07, 0x03, 0x00, 0x0e, 0x22, 0xb8, 0x04,
    0x04, 0x36, 0x00, 0x00, 0x00, 0x39, 0x00, 0x01, 0x00, 0x42, 0x00, 0x01,
    0x02, 0x12, 0x03, 0x00, 0x00, 0x39, 0x01, 0x02, 0x00, 0x2d, 0x04, 0x00,
    0x00, 0x2d, 0x05, 0x01, 0x00, 0x2d, 0x06, 0x02, 0x00, 0x2d, 0x07, 0x03,
    0x00, 0x2d, 0x08, 0x04, 0x00, 0x2d, 0x09, 0x05, 0x00, 0x2d, 0x0a, 0x06,
    0x00, 0x42, 0x01, 0x09, 0x01, 0x4c, 0x00, 0x02, 0x00, 0x01, 0x80, 0x02,
    0x80, 0x03, 0x80, 0x04, 0x80, 0x05, 0x80, 0x06, 0x80, 0x07, 0x80, 0x08,
    0x73, 0x65, 0x74, 0x0a, 0x43, 0x54, 0x69, 0x6d, 0x65, 0x09, 0x67, 0x61,
    0x6d, 0x65, 0x01, 0x01, 0x01, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02, 0x02,
    0x02, 0x02, 0x02, 0x03, 0x59, 0x00, 0x4d, 0x00, 0x44, 0x00, 0x68, 0x00,
    0x6d, 0x00, 0x73, 0x00, 0x6d, 0x73, 0x00, 0x74, 0x00, 0x04, 0x0b, 0x00,
    0x00
};

static const unsigned char MAR_DRX_V1[] = {
    0xad, 0x01, 0x00, 0x01, 0x04, 0x00, 0x03, 0x00, 0x1c, 0x24, 0x28, 0x09,
    0x37, 0x01, 0x00, 0x00, 0x0a, 0x01, 0x00, 0x00, 0x54, 0x01, 0x07, 0x80,
    0x37, 0x01, 0x01, 0x00, 0x37, 0x02, 0x00, 0x00, 0x36, 0x01, 0x02, 0x01,
    0x0e, 0x00, 0x01, 0x00, 0x54, 0x01, 0x02, 0x80, 0x29, 0x01, 0x00, 0x00,
    0x3a, 0x01, 0x00, 0x00, 0x34, 0x01, 0x02, 0x00, 0x37, 0x02, 0x01, 0x00,
    0x37, 0x03, 0x00, 0x00, 0x3e, 0x01, 0x03, 0x02, 0x3a, 0x01, 0x00, 0x00,
    0x37, 0x01, 0x00, 0x00, 0x0b, 0x01, 0x00, 0x00, 0x54, 0x01, 0x05, 0x80,
    0x34, 0x01, 0x02, 0x00, 0x37, 0x02, 0x01, 0x00, 0x37, 0x03, 0x00, 0x00,
    0x3e, 0x01, 0x03, 0x02, 0x3a, 0x01, 0x00, 0x00, 0x37, 0x01, 0x00, 0x00,
    0x37, 0x02, 0x01, 0x00, 0x37, 0x03, 0x00, 0x00, 0x36, 0x02, 0x03, 0x02,
    0x46, 0x01, 0x03, 0x00, 0x09, 0x6e, 0x65, 0x78, 0x74, 0x06, 0x74, 0x0c,
    0x63, 0x75, 0x72, 0x72, 0x65, 0x6e, 0x74, 0x01, 0x01, 0x01, 0x01, 0x01,
    0x01, 0x01, 0x01, 0x02, 0x02, 0x04, 0x04, 0x04, 0x04, 0x04, 0x05, 0x05,
    0x05, 0x06, 0x06, 0x06, 0x06, 0x06, 0x08, 0x08, 0x08, 0x08, 0x08, 0x73,
    0x65, 0x6c, 0x66, 0x00, 0x00, 0x1d, 0x00, 0x00
};

static const unsigned char MAR_DRX_V2[] = {
    0xad, 0x01, 0x00, 0x01, 0x05, 0x00, 0x03, 0x00, 0x1c, 0x24, 0x28, 0x09,
    0x39, 0x01, 0x00, 0x00, 0x0a, 0x01, 0x00, 0x00, 0x58, 0x01, 0x07, 0x80,
    0x39, 0x01, 0x01, 0x00, 0x39, 0x02, 0x00, 0x00, 0x38, 0x01, 0x02, 0x01,
    0x0e, 0x00, 0x01, 0x00, 0x58, 0x01, 0x02, 0x80, 0x2b, 0x01, 0x00, 0x00,
    0x3d, 0x01, 0x00, 0x00, 0x36, 0x01, 0x02, 0x00, 0x39, 0x03, 0x01, 0x00,
    0x39, 0x04, 0x00, 0x00, 0x42, 0x01, 0x03, 0x02, 0x3d, 0x01, 0x00, 0x00,
    0x39, 0x01, 0x00, 0x00, 0x0b, 0x01, 0x00, 0x00, 0x58, 0x01, 0x05, 0x80,
    0x36, 0x01, 0x02, 0x00, 0x39, 0x03, 0x01, 0x00, 0x39, 0x04, 0x00, 0x00,
    0x42, 0x01, 0x03, 0x02, 0x3d, 0x01, 0x00, 0x00, 0x39, 0x01, 0x00, 0x00,
    0x39, 0x02, 0x01, 0x00, 0x39, 0x03, 0x00, 0x00, 0x38, 0x02, 0x03, 0x02,
    0x4a, 0x01, 0x03, 0x00, 0x09, 0x6e, 0x65, 0x78, 0x74, 0x06, 0x74, 0x0c,
    0x63, 0x75, 0x72, 0x72, 0x65, 0x6e, 0x74, 0x01, 0x01, 0x01, 0x01, 0x01,
    0x01, 0x01, 0x01, 0x02, 0x02, 0x04, 0x04, 0x04, 0x04, 0x04, 0x05, 0x05,
    0x05, 0x06, 0x06, 0x06, 0x06, 0x06, 0x08, 0x08, 0x08, 0x08, 0x08, 0x73,
    0x65, 0x6c, 0x66, 0x00, 0x00, 0x1d, 0x00, 0x00
};

typedef struct mar_Known {
    const char *name;
    const unsigned char *v1; size_t v1n;   /* format 1 (Windows) body after the chunk name */
    const unsigned char *v2; size_t v2n;   /* format 2 (native) body after the chunk name */
    unsigned char v1_hflags, v2_hflags;    /* dump header flags written with the body */
} mar_Known;

#define MAR_COUNT(a) (sizeof(a) / sizeof((a)[0]))
static const mar_Known mar_known[] = {
    { "CTime constructor", MAR_CTIME_V1, sizeof(MAR_CTIME_V1), MAR_CTIME_V2, sizeof(MAR_CTIME_V2), 0x00, 0x18 },
    { "artefact movement next", MAR_DRX_V1, sizeof(MAR_DRX_V1), MAR_DRX_V2, sizeof(MAR_DRX_V2), 0x00, 0x08 },
};

static struct {
    unsigned converted;      /* closures written in the Windows format */
    unsigned native_only;    /* closures with no Windows counterpart, written natively */
    char first_native[3][96];
} mar_stats;

static int mar_uleb_read(const unsigned char *b, size_t n, size_t *pos, size_t *out)
{
    size_t v = 0;
    unsigned shift = 0;
    while (*pos < n && shift <= 28) {
        unsigned c = b[(*pos)++];
        v |= (size_t)(c & 0x7f) << shift;
        shift += 7;
        if (!(c & 0x80)) { *out = v; return 1; }
    }
    return 0;
}

/* Splits `ESC L J ver flags <uleb len><chunk name><body>`; only non-stripped dumps are handled. */
static int mar_dump_split(const unsigned char *b, size_t n, unsigned *ver, unsigned *flags,
                          const unsigned char **name, size_t *namen,
                          const unsigned char **body, size_t *bodyn)
{
    size_t pos = 5, len = 0;
    if (n < 7 || b[0] != 0x1b || b[1] != 'L' || b[2] != 'J') return 0;
    *ver = b[3];
    *flags = b[4];
    if (*flags & 0x02) return 0; /* BCDUMP_F_STRIP: no chunk name, no debug info */
    if (!mar_uleb_read(b, n, &pos, &len) || len > n - pos) return 0;
    *name = b + pos;
    *namen = len;
    *body = b + pos + len;
    *bodyn = n - pos - len;
    return 1;
}

/* Equal bodies, ignoring the prototype flags byte (it varies with the dump context). */
static int mar_same_body(const unsigned char *a, const unsigned char *b, size_t n)
{
    size_t i, skip = 0, len;
    if (!mar_uleb_read(a, n, &skip, &len)) return 0;
    for (i = 0; i < n; i++)
        if (i != skip && a[i] != b[i]) return 0;
    return 1;
}

static unsigned mar_proto_firstline(const unsigned char *body, size_t n)
{
    size_t pos = 0, v;
    if (!mar_uleb_read(body, n, &pos, &v)) return 0;      /* prototype length */
    pos += 4;                                              /* flags, params, framesize, upvalues */
    if (!mar_uleb_read(body, n, &pos, &v)) return 0;      /* sizekgc */
    if (!mar_uleb_read(body, n, &pos, &v)) return 0;      /* sizekn */
    if (!mar_uleb_read(body, n, &pos, &v)) return 0;      /* sizebc */
    if (!mar_uleb_read(body, n, &pos, &v)) return 0;      /* sizedbg */
    if (!mar_uleb_read(body, n, &pos, &v)) return 0;      /* firstline */
    return (unsigned)v;
}

/* Returns a malloc'd dump of the same function in the other format, or NULL if it is not known. */
static unsigned char *mar_swap_closure(const unsigned char *src, size_t srcn, int to_windows, size_t *outn)
{
    unsigned ver, flags;
    const unsigned char *name, *body;
    size_t namen, bodyn, i, k, total;
    unsigned char *out;
    if (!mar_dump_split(src, srcn, &ver, &flags, &name, &namen, &body, &bodyn)) return NULL;
    if (ver != (to_windows ? 2u : 1u)) return NULL;
    for (k = 0; k < MAR_COUNT(mar_known); k++) {
        const mar_Known *kn = &mar_known[k];
        const unsigned char *from = to_windows ? kn->v2 : kn->v1;
        size_t fromn = to_windows ? kn->v2n : kn->v1n;
        const unsigned char *to = to_windows ? kn->v1 : kn->v2;
        size_t ton = to_windows ? kn->v1n : kn->v2n;
        if (bodyn != fromn || !mar_same_body(body, from, fromn)) continue;
        total = 5 + 5 + namen + ton;
        out = (unsigned char *)malloc(total);
        if (!out) return NULL;
        i = 0;
        out[i++] = 0x1b; out[i++] = 'L'; out[i++] = 'J';
        out[i++] = to_windows ? 1 : 2;
        out[i++] = to_windows ? kn->v1_hflags : kn->v2_hflags;
        {   /* chunk name length */
            size_t l = namen;
            do { unsigned char c = (unsigned char)(l & 0x7f); l >>= 7; out[i++] = c | (l ? 0x80 : 0); } while (l);
        }
        memcpy(out + i, name, namen); i += namen;
        memcpy(out + i, to, ton); i += ton;
        *outn = i;
        return out;
    }
    return NULL;
}

static int mar_portable_enabled(void)
{
    const char *v = getenv("DARWIN_PORTABLE_SAVES");
    if (!v) v = getenv("ANOMALY_PORTABLE_SAVES");
    return !(v && v[0] == '0');
}

static void mar_note_native_only(const unsigned char *dump, size_t n)
{
    unsigned ver, flags;
    const unsigned char *name, *body;
    size_t namen, bodyn;
    unsigned idx;
    /* A dump already in format 1 is what the Windows engine reads (this file is also built
    ** against LuaJIT 2.0 there): nothing to report. */
    if (n >= 4 && dump[0] == 0x1b && dump[1] == 'L' && dump[2] == 'J' && dump[3] == 1) return;
    idx = mar_stats.native_only++;
    if (idx >= 3) return;
    if (mar_dump_split(dump, n, &ver, &flags, &name, &namen, &body, &bodyn)) {
        char file[64];
        size_t take = namen < 63 ? namen : 63, from = 0, j;
        for (j = 0; j < namen; j++)   /* keep the file name, not the install path */
            if (name[j] == '\\' || name[j] == '/') from = j + 1;
        take = namen - from < 63 ? namen - from : 63;
        memcpy(file, name + from, take);
        file[take] = 0;
        snprintf(mar_stats.first_native[idx], sizeof mar_stats.first_native[idx], "%s:%u",
                 file, mar_proto_firstline(body, bodyn));
    }
}

/* One engine-log line per marshal.encode when closures were seen. */
static void mar_report(lua_State *L)
{
    char msg[512];
    unsigned i, shown = mar_stats.native_only < 3 ? mar_stats.native_only : 3;
    int len;
    if (!mar_stats.converted && !mar_stats.native_only) return;
    len = snprintf(msg, sizeof msg, "marshal: %u closure(s) written in the Windows-compatible format",
                   mar_stats.converted);
    if (mar_stats.native_only && len > 0 && (size_t)len < sizeof msg) {
        len += snprintf(msg + len, sizeof msg - len, ", %u unknown closure(s) written natively (not readable by the Windows engine):",
                        mar_stats.native_only);
        for (i = 0; i < shown && len > 0 && (size_t)len < sizeof msg; i++)
            len += snprintf(msg + len, sizeof msg - len, " %s", mar_stats.first_native[i]);
    }
    lua_getglobal(L, "log");
    if (lua_isfunction(L, -1)) {
        lua_pushstring(L, msg);
        if (lua_pcall(L, 1, 0, 0) != 0) lua_pop(L, 1);
    } else {
        lua_pop(L, 1);
    }
}

static void mar_encode_value(lua_State *L, mar_Buffer *buf, int val, size_t *idx)
{
    size_t l;
    int val_type = lua_type(L, val);
    lua_pushvalue(L, val);

    buf_write(L, (void*)&val_type, MAR_CHR, buf);
    switch (val_type) {
    case LUA_TBOOLEAN: {
        int int_val = lua_toboolean(L, -1);
        buf_write(L, (void*)&int_val, MAR_CHR, buf);
        break;
    }
    case LUA_TSTRING: {
        const char *str_val = lua_tolstring(L, -1, &l);
        buf_write(L, (void*)&l, MAR_I32, buf);
        buf_write(L, str_val, l, buf);
        break;
    }
    case LUA_TNUMBER: {
        lua_Number num_val = lua_tonumber(L, -1);
        buf_write(L, (void*)&num_val, MAR_I64, buf);
        break;
    }
    case LUA_TTABLE: {
        int tag, ref;
        lua_pushvalue(L, -1);
        lua_rawget(L, SEEN_IDX);
        if (!lua_isnil(L, -1)) {
            ref = lua_tointeger(L, -1);
            tag = MAR_TREF;
            buf_write(L, (void*)&tag, MAR_CHR, buf);
            buf_write(L, (void*)&ref, MAR_I32, buf);
            lua_pop(L, 1);
        }
        else {
            mar_Buffer rec_buf;
            lua_pop(L, 1); /* pop nil */
            if (luaL_getmetafield(L, -1, "__persist")) {
                tag = MAR_TUSR;

                lua_pushvalue(L, -2); /* self */
                lua_call(L, 1, 1);
                if (!lua_isfunction(L, -1)) {
                    luaL_error(L, "__persist must return a function");
                }

                lua_remove(L, -2); /* __persist */

                lua_newtable(L);
                lua_pushvalue(L, -2); /* callback */
                lua_rawseti(L, -2, 1);

                buf_init(L, &rec_buf);
                mar_encode_table(L, &rec_buf, idx);

                buf_write(L, (void*)&tag, MAR_CHR, buf);
                buf_write(L, (void*)&rec_buf.head, MAR_I32, buf);
                buf_write(L, rec_buf.data, rec_buf.head, buf);
                buf_done(L, &rec_buf);
                lua_pop(L, 1);
            }
            else {
                tag = MAR_TVAL;

                lua_pushvalue(L, -1);
                lua_pushinteger(L, (*idx)++);
                lua_rawset(L, SEEN_IDX);

                lua_pushvalue(L, -1);
                buf_init(L, &rec_buf);
                mar_encode_table(L, &rec_buf, idx);
                lua_pop(L, 1);

                buf_write(L, (void*)&tag, MAR_CHR, buf);
                buf_write(L, (void*)&rec_buf.head, MAR_I32, buf);
                buf_write(L, rec_buf.data,rec_buf.head, buf);
                buf_done(L, &rec_buf);
            }
        }
        break;
    }
    case LUA_TFUNCTION: {
        int tag, ref;
        lua_pushvalue(L, -1);
        lua_rawget(L, SEEN_IDX);
        if (!lua_isnil(L, -1)) {
            ref = lua_tointeger(L, -1);
            tag = MAR_TREF;
            buf_write(L, (void*)&tag, MAR_CHR, buf);
            buf_write(L, (void*)&ref, MAR_I32, buf);
            lua_pop(L, 1);
        }
        else {
            mar_Buffer rec_buf;
            int i;
            lua_Debug ar;
            lua_pop(L, 1); /* pop nil */

            lua_pushvalue(L, -1);
            lua_getinfo(L, ">nuS", &ar);
            if (ar.what[0] != 'L') {
                luaL_error(L, "attempt to persist a C function '%s'", ar.name);
            }
            tag = MAR_TVAL;
            lua_pushvalue(L, -1);
            lua_pushinteger(L, (*idx)++);
            lua_rawset(L, SEEN_IDX);

            lua_pushvalue(L, -1);
            buf_init(L, &rec_buf);
            lua_dump(L, (lua_Writer)buf_write, &rec_buf);
            if (mar_portable_enabled()) {
                size_t swapn = 0;
                unsigned char *swapped = mar_swap_closure((const unsigned char *)rec_buf.data, rec_buf.head, 1, &swapn);
                if (swapped) {
                    free(rec_buf.data);
                    rec_buf.data = (char *)swapped;
                    rec_buf.size = rec_buf.head = swapn;
                    mar_stats.converted++;
                } else {
                    mar_note_native_only((const unsigned char *)rec_buf.data, rec_buf.head);
                }
            }

            buf_write(L, (void*)&tag, MAR_CHR, buf);
            buf_write(L, (void*)&rec_buf.head, MAR_I32, buf);
            buf_write(L, rec_buf.data, rec_buf.head, buf);
            buf_done(L, &rec_buf);
            lua_pop(L, 1);

            lua_newtable(L);
            for (i=1; i <= ar.nups; i++) {
                lua_getupvalue(L, -2, i);
                lua_rawseti(L, -2, i);
            }

            buf_init(L, &rec_buf);
            mar_encode_table(L, &rec_buf, idx);

            buf_write(L, (void*)&rec_buf.head, MAR_I32, buf);
            buf_write(L, rec_buf.data, rec_buf.head, buf);
            buf_done(L, &rec_buf);
            lua_pop(L, 1);
        }

        break;
    }
    case LUA_TUSERDATA: {
        int tag, ref;
        lua_pushvalue(L, -1);
        lua_rawget(L, SEEN_IDX);
        if (!lua_isnil(L, -1)) {
            ref = lua_tointeger(L, -1);
            tag = MAR_TREF;
            buf_write(L, (void*)&tag, MAR_CHR, buf);
            buf_write(L, (void*)&ref, MAR_I32, buf);
            lua_pop(L, 1);
        }
        else {
            mar_Buffer rec_buf;
            lua_pop(L, 1); /* pop nil */
            if (luaL_getmetafield(L, -1, "__persist")) {
                tag = MAR_TUSR;

                lua_pushvalue(L, -2);
                lua_pushinteger(L, (*idx)++);
                lua_rawset(L, SEEN_IDX);

                lua_pushvalue(L, -2);
                lua_call(L, 1, 1);
                if (!lua_isfunction(L, -1)) {
                    luaL_error(L, "__persist must return a function");
                }
                lua_newtable(L);
                lua_pushvalue(L, -2);
                lua_rawseti(L, -2, 1);
                lua_remove(L, -2);

                buf_init(L, &rec_buf);
                mar_encode_table(L, &rec_buf, idx);

                buf_write(L, (void*)&tag, MAR_CHR, buf);
                buf_write(L, (void*)&rec_buf.head, MAR_I32, buf);
		buf_write(L, rec_buf.data, rec_buf.head, buf);
		buf_done(L, &rec_buf);
            }
            else {
                luaL_error(L, "attempt to encode userdata (no __persist hook)");
            }
            lua_pop(L, 1);
        }
        break;
    }
    case LUA_TNIL: break;
    default:
        luaL_error(L, "invalid value type (%s)", lua_typename(L, val_type));
    }
    lua_pop(L, 1);
}

static int mar_encode_table(lua_State *L, mar_Buffer *buf, size_t *idx)
{
    lua_pushnil(L);
    while (lua_next(L, -2) != 0) {
        mar_encode_value(L, buf, -2, idx);
        mar_encode_value(L, buf, -1, idx);
        lua_pop(L, 1);
    }
    return 1;
}

#define mar_incr_ptr(l) \
    if (((*p)-buf)+(l) > len) luaL_error(L, "bad code"); (*p) += (l);

#define mar_next_len(l,T) \
    if (((*p)-buf)+sizeof(T) > len) luaL_error(L, "bad code"); \
    l = *(T*)*p; (*p) += sizeof(T);

static void mar_decode_value
    (lua_State *L, const char *buf, size_t len, const char **p, size_t *idx)
{
    size_t l;
    char val_type = **p;
    mar_incr_ptr(MAR_CHR);
    switch (val_type) {
    case LUA_TBOOLEAN:
        lua_pushboolean(L, *(char*)*p);
        mar_incr_ptr(MAR_CHR);
        break;
    case LUA_TNUMBER:
        lua_pushnumber(L, *(lua_Number*)*p);
        mar_incr_ptr(MAR_I64);
        break;
    case LUA_TSTRING:
        mar_next_len(l, uint32_t);
        lua_pushlstring(L, *p, l);
        mar_incr_ptr(l);
        break;
    case LUA_TTABLE: {
        char tag = *(char*)*p;
        mar_incr_ptr(MAR_CHR);
        if (tag == MAR_TREF) {
            int ref;
            mar_next_len(ref, int);
            lua_rawgeti(L, SEEN_IDX, ref);
        }
        else if (tag == MAR_TVAL) {
            mar_next_len(l, uint32_t);
            lua_newtable(L);
            lua_pushvalue(L, -1);
            lua_rawseti(L, SEEN_IDX, (*idx)++);
            mar_decode_table(L, *p, l, idx);
            mar_incr_ptr(l);
        }
        else if (tag == MAR_TUSR) {
            mar_next_len(l, uint32_t);
            lua_newtable(L);
            mar_decode_table(L, *p, l, idx);
            lua_rawgeti(L, -1, 1);
            if (lua_isfunction(L, -1)) {
                lua_call(L, 0, 1);
            } else { /* constructor lost with undecodable bytecode */
                lua_pop(L, 1);
                lua_pushnil(L);
            }
            lua_remove(L, -2);
            lua_pushvalue(L, -1);
            lua_rawseti(L, SEEN_IDX, (*idx)++);
            mar_incr_ptr(l);
        }
        else {
            luaL_error(L, "bad encoded data");
        }
        break;
    }
    case LUA_TFUNCTION: {
        size_t nups;
        int i;
        mar_Buffer dec_buf;
        char tag = *(char*)*p;
        mar_incr_ptr(1);
        if (tag == MAR_TREF) {
            int ref;
            mar_next_len(ref, int);
            lua_rawgeti(L, SEEN_IDX, ref);
        }
        else {
            mar_next_len(l, uint32_t);
            int loaded;
            dec_buf.data = (char*)*p;
            dec_buf.size = l;
            dec_buf.head = l;
            dec_buf.seek = 0;
            /* Bytecode written by another LuaJIT build (for example the 32-bit-GC
            ** Windows engine) is rejected by lua_load, which then leaves an error
            ** message on the stack instead of a function. */
            loaded = lua_load(L, (lua_Reader)buf_read, &dec_buf, "=marshal") == 0;
            if (!loaded) {
                /* A rejected body of a known function is replaced by the form this build
                ** reads and loaded again; trying the original first keeps a build that
                ** reads the stored format (for example LuaJIT 2.0) unchanged. */
                size_t swapn = 0;
                unsigned char *swapped = mar_swap_closure((const unsigned char *)*p, l, 0, &swapn);
                if (swapped) {
                    lua_pop(L, 1); /* the first load's error message */
                    dec_buf.data = (char *)swapped;
                    dec_buf.size = dec_buf.head = swapn;
                    dec_buf.seek = 0;
                    loaded = lua_load(L, (lua_Reader)buf_read, &dec_buf, "=marshal") == 0;
                    free(swapped);
                }
            }
            /* Still rejected: keep the slot as nil so the rest of the data still
            ** loads, and do not touch upvalues. */
            if (!loaded) {
                lua_pop(L, 1);
                lua_pushnil(L);
            }
            mar_incr_ptr(l);

            lua_pushvalue(L, -1);
            lua_rawseti(L, SEEN_IDX, (*idx)++);

            mar_next_len(l, uint32_t);
            lua_newtable(L);
            mar_decode_table(L, *p, l, idx);
            nups = lua_objlen(L, -1);
            if (loaded) {
                for (i=1; i <= nups; i++) {
                    lua_rawgeti(L, -1, i);
                    if (lua_setupvalue(L, -3, i) == NULL)
                        lua_pop(L, 1);
                }
            }
            lua_pop(L, 1);
            mar_incr_ptr(l);
        }
        break;
    }
    case LUA_TUSERDATA: {
        char tag = *(char*)*p;
        mar_incr_ptr(MAR_CHR);
        if (tag == MAR_TREF) {
            int ref;
            mar_next_len(ref, int);
            lua_rawgeti(L, SEEN_IDX, ref);
        }
        else if (tag == MAR_TUSR) {
            mar_next_len(l, uint32_t);
            lua_newtable(L);
            mar_decode_table(L, *p, l, idx);
            lua_rawgeti(L, -1, 1);
            if (lua_isfunction(L, -1)) {
                lua_call(L, 0, 1);
            } else { /* constructor lost with undecodable bytecode */
                lua_pop(L, 1);
                lua_pushnil(L);
            }
            lua_remove(L, -2);
            lua_pushvalue(L, -1);
            lua_rawseti(L, SEEN_IDX, (*idx)++);
            mar_incr_ptr(l);
        }
        else { /* tag == MAR_TVAL */
            lua_pushnil(L);
        }
        break;
    }
    case LUA_TNIL:
    case LUA_TTHREAD:
        lua_pushnil(L);
        break;
    default:
        luaL_error(L, "bad code");
    }
}

static int mar_decode_table(lua_State *L, const char* buf, size_t len, size_t *idx)
{
    const char* p;
    p = buf;
    while (p - buf < len) {
        mar_decode_value(L, buf, len, &p, idx);
        mar_decode_value(L, buf, len, &p, idx);
        lua_settable(L, -3);
    }
    return 1;
}

static int mar_encode(lua_State* L)
{
    const unsigned char m = MAR_MAGIC;
    size_t idx, len;
    mar_Buffer buf;

    memset(&mar_stats, 0, sizeof mar_stats);
    if (lua_isnone(L, 1)) {
        lua_pushnil(L);
    }
    if (lua_isnoneornil(L, 2)) {
        lua_newtable(L);
    }
    else if (!lua_istable(L, 2)) {
        luaL_error(L, "bad argument #2 to encode (expected table)");
    }
    lua_settop(L, 2);

    len = lua_objlen(L, 2);
    lua_newtable(L);
    for (idx = 1; idx <= len; idx++) {
        lua_rawgeti(L, 2, idx);
        if (lua_isnil(L, -1)) {
            lua_pop(L, 1);
            continue;
        }
        lua_pushinteger(L, idx);
        lua_rawset(L, SEEN_IDX);
    }
    lua_pushvalue(L, 1);

    buf_init(L, &buf);
    buf_write(L, (void*)&m, 1, &buf);

    mar_encode_value(L, &buf, -1, &idx);

    lua_pop(L, 1);

    lua_pushlstring(L, buf.data, buf.head);

    buf_done(L, &buf);

    lua_remove(L, SEEN_IDX);

    mar_report(L);

    return 1;
}

static int mar_decode(lua_State* L)
{
    size_t l, idx, len;
    const char *p;
    const char *s = luaL_checklstring(L, 1, &l);

    if (l < 1) luaL_error(L, "bad header");
    if (*(unsigned char *)s++ != MAR_MAGIC) luaL_error(L, "bad magic");
    l -= 1;

    if (lua_isnoneornil(L, 2)) {
        lua_newtable(L);
    }
    else if (!lua_istable(L, 2)) {
        luaL_error(L, "bad argument #2 to decode (expected table)");
    }
    lua_settop(L, 2);

    len = lua_objlen(L, 2);
    lua_newtable(L);
    for (idx = 1; idx <= len; idx++) {
        lua_rawgeti(L, 2, idx);
        lua_rawseti(L, SEEN_IDX, idx);
    }

    p = s;
    mar_decode_value(L, s, l, &p, &idx);

    lua_remove(L, SEEN_IDX);
    lua_remove(L, 2);

    return 1;
}

static int mar_clone(lua_State* L)
{
    mar_encode(L);
    lua_replace(L, 1);
    mar_decode(L);
    return 1;
}

static const struct luaL_reg R[] =
{
    {"encode",      mar_encode},
    {"decode",      mar_decode},
    {"clone",       mar_clone},
    {NULL,	    NULL},
};

int luaopen_marshal(lua_State *L)
{
    //lua_newtable(L);
    //luaL_register(L, NULL, R);
		luaL_register(L, "marshal", R);
    return 1;
}

