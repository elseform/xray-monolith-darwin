#pragma once
#ifndef XR_PLATFORM_DARWIN_H
#define XR_PLATFORM_DARWIN_H

#ifdef __APPLE__

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <limits.h>
#include <ctype.h>
#include <stdio.h>
#include <wchar.h>
#include <wctype.h>
#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <mach-o/dyld.h>
#include <mach/mach_time.h>
#include <mach/mach.h>
#include <mach/vm_map.h>
#include <arm_neon.h>
#include <unistd.h>
#include <time.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <errno.h>
#include <alloca.h>
#include <utime.h>
#include <malloc/malloc.h>
#include <pwd.h>
#include <string>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include <memory>
#include <new>
#include <unordered_map>
#include "xr_save_path.h"

// The engine builds every file path with '\\' separators (VFS keys, fsgame.ltx
// roots, hard-coded script paths). POSIX calls need '/', so each OS file call
// that receives an engine-built path goes through xr_native_path. VFS keys and
// archive entry names keep '\\'; only the string handed to the OS changes.
struct xr_native_path
{
    std::string s;
    xr_native_path(const char* p) : s(p ? p : "")
    {
        std::string native(s.size() * 3 + 1, '\0');
        if (xr_save_native_path(&native[0], native.size(), s.c_str()))
        {
            native.resize(strlen(native.c_str()));
            s.swap(native);
        }
    }
    operator const char*() const { return s.c_str(); }
    const char* c_str() const { return s.c_str(); }
};

#define _alloca alloca
#define _stat stat
#define _rmdir(p) rmdir(xr_native_path(p))
#define _utime utime
#define _utimbuf utimbuf

inline void* _aligned_malloc(size_t size, size_t alignment) {
    void* ptr = nullptr;
    if (alignment < sizeof(void*)) alignment = sizeof(void*);
    if (posix_memalign(&ptr, alignment, size) != 0) return nullptr;
    return ptr;
}
inline void _aligned_free(void* ptr) {
    free(ptr);
}
inline size_t _aligned_msize(void* ptr, size_t alignment, size_t offset) {
    (void)alignment; (void)offset;
    return ptr ? malloc_size(ptr) : 0;
}
inline void* _aligned_realloc(void* ptr, size_t size, size_t alignment) {
    if (!ptr) return _aligned_malloc(size, alignment);
    if (size == 0) { _aligned_free(ptr); return nullptr; }
    void* new_ptr = _aligned_malloc(size, alignment);
    if (!new_ptr) return nullptr;
    size_t old_size = malloc_size(ptr);
    memcpy(new_ptr, ptr, old_size < size ? old_size : size);
    _aligned_free(ptr);
    return new_ptr;
}

// Calling conventions and attributes
#define _finite(value) __builtin_isfinite(value)
#define __assume(condition) __builtin_assume(condition)
#define _MM_ALIGN16 __attribute__((aligned(16)))
#define __int64 long long
#define DLL_PROCESS_ATTACH 1
#define DLL_THREAD_ATTACH 2
#define DLL_THREAD_DETACH 3
#define DLL_PROCESS_DETACH 0

#define __stdcall
#define _stdcall
#define __cdecl
#define _cdecl
#define __fastcall
#define _fastcall
#define WINAPI
#define APIENTRY
#define CALLBACK
#define __forceinline inline __attribute__((always_inline))
#define _inline inline
#define __declspec(x)

// Windows Basic Types

typedef int32_t           BOOL;
#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif

typedef uint8_t           BYTE;
typedef BYTE*             LPBYTE;
typedef uint16_t          WORD;
typedef int               errno_t;
typedef uint32_t          DWORD;
typedef uint32_t*         LPDWORD;
typedef int32_t*          LPBOOL;
typedef uint32_t          UINT;
typedef int32_t           LONG;
typedef void*             HMONITOR;
typedef intptr_t          LRESULT;
typedef uintptr_t         WPARAM;
typedef intptr_t          LPARAM;
typedef uint32_t          UINT32;
typedef int32_t           HRESULT;
struct RECT { LONG left, top, right, bottom; };
struct POINT { LONG x, y; };
typedef POINT* LPPOINT;
inline DWORD GetTickCount() { return (DWORD)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000ull); }
inline DWORD timeGetTime() { return GetTickCount(); }
typedef unsigned char boolean;
struct SYSTEMTIME { WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; };
#ifndef interface
#define interface struct
#endif
#ifndef __min
#define __min(a, b) (((a) < (b)) ? (a) : (b))
#define __max(a, b) (((a) > (b)) ? (a) : (b))
#endif
#ifndef FILE_ATTRIBUTE_HIDDEN
#define FILE_ATTRIBUTE_HIDDEN 0x00000002
#endif
#ifndef WM_USER
#define WM_USER 0x0400
#endif
#ifndef VK_CAPITAL
#define VK_CAPITAL 0x14
#define VK_NUMLOCK 0x90
#endif
#ifndef VK_SHIFT
#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_MENU 0x12
#define VK_ESCAPE 0x1B
#define VK_OEM_3 0xC0
#endif
#define _unlink unlink
#ifndef CopyMemory
#define CopyMemory memcpy
#endif
#ifndef _TRUNCATE
#define _TRUNCATE ((size_t)-1)
#endif
#ifndef RGB
#define RGB(r, g, b) ((uint32_t)(((uint8_t)(r) | ((uint16_t)((uint8_t)(g)) << 8)) | (((uint32_t)(uint8_t)(b)) << 16)))
#endif
#define strcmpi strcasecmp
typedef uint32_t          ULONG;
typedef int64_t           LONGLONG;
typedef uint64_t          ULONGLONG;

typedef char*             LPSTR;
typedef char*             PSTR;
typedef const char*       LPCSTR;
typedef const char*       PCSTR;
typedef wchar_t           WCHAR;
typedef wchar_t*          LPWSTR;
typedef const wchar_t*    LPCWSTR;
typedef const char*       LPCTSTR;
typedef intptr_t          INT_PTR;
typedef uintptr_t         UINT_PTR;
typedef intptr_t          LONG_PTR;
typedef uintptr_t         ULONG_PTR;
typedef ULONG_PTR         DWORD_PTR;
typedef size_t            SIZE_T;
typedef LONG*             PLONG;

#define MB_OK                       0x00000000L
#define MB_OKCANCEL                 0x00000001L
#define MB_YESNO                    0x00000004L
#define MB_ICONERROR                0x00000010L
#define MB_ICONWARNING              0x00000030L
#define MB_SYSTEMMODAL              0x00001000L
#define SW_HIDE                     0
#define SW_SHOWNORMAL               1
#define SW_SHOWMINIMIZED            2
#define SW_SHOWMAXIMIZED            3
#define SW_SHOW                     5
#define SW_FORCEMINIMIZE            11
#define FORMAT_MESSAGE_ALLOCATE_BUFFER 0x00000100
#define FORMAT_MESSAGE_FROM_SYSTEM     0x00001000
#define LANG_NEUTRAL                   0x00
#define SUBLANG_DEFAULT                0x01
#define MAKELANGID(p, s)               ((((WORD)(s)) << 10) | (WORD)(p))

#define _WRITE_ABORT_MSG               0x1
#define _CALL_REPORTFAULT              0x2
#define SIGABRT_COMPAT                 6

inline void DebugBreak() { __builtin_trap(); }
typedef void              VOID;
typedef void*             LPVOID;
typedef const void*       LPCVOID;
typedef void*             PVOID;

#define CP_ACP                    0
#define CP_UTF8                   65001

#define _vsnprintf                vsnprintf
#define _snprintf                 snprintf

#define _open                     open
#define _close                    close
#define _read                     read
#define _write                    write
#define _lseek                    lseek
#define _tell(fd)                 lseek(fd, 0, SEEK_CUR)
#define _O_RDONLY                 O_RDONLY
#define _O_WRONLY                 O_WRONLY
#define _O_RDWR                   O_RDWR
#define _O_CREAT                  O_CREAT
#define _O_TRUNC                  O_TRUNC
#define _O_BINARY                 0
#define O_BINARY                  0
#define _SH_DENYNO                0
#define _SH_DENYWR                0
#define _SH_DENYRD                0
#define _SH_DENYRW                0

typedef void*             HANDLE;
typedef void*             HMODULE;
typedef void*             HINSTANCE;
typedef void*             HWND;
typedef void*             HDC;
typedef void*             HGLRC;
typedef void*             HRSRC;
typedef void*             HGLOBAL;
typedef void*             HLOCAL;

// GlobalAlloc and Clipboard Win32 Stubs
#define GHND 0x0042
#define CF_TEXT 1

inline HGLOBAL GlobalAlloc(UINT uFlags, SIZE_T dwBytes) {
    (void)uFlags;
    return (HGLOBAL)malloc(dwBytes);
}
inline LPVOID GlobalLock(HGLOBAL hMem) { return (LPVOID)hMem; }
inline BOOL GlobalUnlock(HGLOBAL hMem) { (void)hMem; return TRUE; }
inline HGLOBAL GlobalFree(HGLOBAL hMem) { free(hMem); return nullptr; }

inline BOOL OpenClipboard(HWND hWndNewOwner) { (void)hWndNewOwner; return TRUE; }
inline BOOL CloseClipboard() { return TRUE; }
inline BOOL EmptyClipboard() { return TRUE; }
inline HANDLE SetClipboardData(UINT uFormat, HANDLE hMem) { (void)uFormat; return hMem; }
inline HANDLE GetClipboardData(UINT uFormat) { (void)uFormat; return nullptr; }


#define INVALID_HANDLE_VALUE      ((HANDLE)(intptr_t)-1)

#define GENERIC_READ              0x80000000L
#define GENERIC_WRITE             0x40000000L
#define GENERIC_EXECUTE           0x20000000L
#define GENERIC_ALL               0x10000000L

#define FILE_SHARE_READ           0x00000001
#define FILE_SHARE_WRITE          0x00000002
#define FILE_SHARE_DELETE         0x00000004

#define CREATE_NEW                1
#define CREATE_ALWAYS             2
#define OPEN_EXISTING             3
#define OPEN_ALWAYS               4
#define TRUNCATE_EXISTING         5

#define FILE_ATTRIBUTE_NORMAL     0x00000080
#define FILE_ATTRIBUTE_READONLY   0x00000001
#define FILE_FLAG_NO_BUFFERING    0x20000000

#define PAGE_NOACCESS             0x01
#define PAGE_READONLY             0x02
#define PAGE_READWRITE            0x04
#define PAGE_WRITECOPY            0x08

#define MEM_COMMIT                0x1000
#define MEM_RESERVE               0x2000
#define MEM_DECOMMIT              0x4000
#define MEM_RELEASE               0x8000
#define MEM_FREE                  0x10000

typedef struct _MEMORY_BASIC_INFORMATION {
    PVOID BaseAddress;
    PVOID AllocationBase;
    DWORD AllocationProtect;
    SIZE_T RegionSize;
    DWORD State;
    DWORD Protect;
    DWORD Type;
} MEMORY_BASIC_INFORMATION, *PMEMORY_BASIC_INFORMATION;

inline SIZE_T VirtualQuery(LPCVOID lpAddress, PMEMORY_BASIC_INFORMATION lpBuffer, SIZE_T dwLength) {
    if (!lpBuffer || dwLength < sizeof(MEMORY_BASIC_INFORMATION)) return 0;
    memset(lpBuffer, 0, sizeof(MEMORY_BASIC_INFORMATION));
    lpBuffer->BaseAddress = (PVOID)lpAddress;
    lpBuffer->RegionSize = 4096;
    lpBuffer->State = MEM_FREE;
    return 0; // End of address space enumeration
}

// CRT Heap Walk Stubs
#define _HEAPEMPTY    (-1)
#define _HEAPOK       (-2)
#define _HEAPBADBEGIN (-3)
#define _HEAPBADNODE  (-4)
#define _HEAPEND      (-5)
#define _HEAPBADPTR   (-6)
#define _FREEENTRY    0
#define _USEDENTRY    1

typedef struct _heapinfo {
    int* _pentry;
    size_t _size;
    int _useflag;
} _HEAPINFO;

inline int _heapwalk(_HEAPINFO* entryinfo) {
    (void)entryinfo;
    return _HEAPEND;
}

#define FILE_MAP_WRITE            0x0002
#define FILE_MAP_READ             0x0004
#define FILE_MAP_ALL_ACCESS       0x001f
#define FILE_MAP_COPY             0x0001

#define _CRTIMP

#ifndef MAX_PATH
#define MAX_PATH 260
#endif

typedef union _LARGE_INTEGER {
    struct {
        DWORD LowPart;
        LONG HighPart;
    };
    struct {
        DWORD LowPart;
        LONG HighPart;
    } u;
    LONGLONG QuadPart;
} LARGE_INTEGER, *PLARGE_INTEGER;

// Exception handling types
typedef struct _CONTEXT {
    DWORD ContextFlags;
} CONTEXT, *PCONTEXT;

typedef struct _EXCEPTION_RECORD {
    DWORD ExceptionCode;
    DWORD ExceptionFlags;
    struct _EXCEPTION_RECORD* ExceptionRecord;
    PVOID ExceptionAddress;
    DWORD NumberParameters;
    ULONG_PTR ExceptionInformation[15];
} EXCEPTION_RECORD, *PEXCEPTION_RECORD;

typedef struct _EXCEPTION_POINTERS {
    PEXCEPTION_RECORD ExceptionRecord;
    PCONTEXT ContextRecord;
} EXCEPTION_POINTERS, *PEXCEPTION_POINTERS;

#define EXCEPTION_EXECUTE_HANDLER 1
#define EXCEPTION_CONTINUE_SEARCH 0
#define EXCEPTION_CONTINUE_EXECUTION -1

typedef LONG (WINAPI *PTOP_LEVEL_EXCEPTION_FILTER)(struct _EXCEPTION_POINTERS *ExceptionInfo);
typedef PTOP_LEVEL_EXCEPTION_FILTER LPTOP_LEVEL_EXCEPTION_FILTER;

inline LPTOP_LEVEL_EXCEPTION_FILTER SetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER lpTopLevelExceptionFilter) {
    return NULL;
}

// File attributes and finddata polyfills
#define _A_NORMAL       0x00
#define _A_RDONLY       0x01
#define _A_HIDDEN       0x02
#define _A_SYSTEM       0x04
#define _A_SUBDIR       0x10
#define _A_ARCH         0x20

#include <dirent.h>
#include <fnmatch.h>

struct _finddata_t {
    unsigned    attrib;
    time_t      time_create;
    time_t      time_access;
    time_t      time_write;
    uint64_t    size;
    char        name[260];
};

struct _finddata64i32_t {
    unsigned    attrib;
    time_t      time_create;
    time_t      time_access;
    time_t      time_write;
    long        size;
    char        name[260];
};

struct DarwinFindHandle {
    DIR* dir;
    char dir_path[1024];
    char pattern[780];
    bool save_names;
};

inline intptr_t _findfirst(const char* filespec, struct _finddata_t* fileinfo) {
    if (!filespec || !fileinfo) return -1;
    char dir_part[1024] = "";
    char pattern_part[260] = "";
    const char* last_slash = strrchr(filespec, '/');
    const char* last_backslash = strrchr(filespec, '\\');
    const char* slash = (last_slash > last_backslash) ? last_slash : last_backslash;

    if (slash) {
        size_t dlen = slash - filespec;
        if (dlen >= sizeof(dir_part)) dlen = sizeof(dir_part) - 1;
        strncpy(dir_part, filespec, dlen);
        dir_part[dlen] = '\0';
        strncpy(pattern_part, slash + 1, sizeof(pattern_part) - 1);
    } else {
        strcpy(dir_part, ".");
        strncpy(pattern_part, filespec, sizeof(pattern_part) - 1);
    }

    xr_native_path dir_native(dir_part[0] ? dir_part : ".");
    DIR* d = opendir(dir_native);
    if (!d) return -1;

    DarwinFindHandle* h = new DarwinFindHandle();
    h->dir = d;
    h->save_names = xr_save_path_suffix(dir_part) != nullptr;
    strncpy(h->dir_path, dir_native.c_str(), sizeof(h->dir_path) - 1);
    if (h->save_names) {
        const std::string logical_pattern = std::string("savedgames/") + pattern_part;
        char native_pattern[sizeof(h->pattern) + 11];
        if (!xr_save_native_path(native_pattern, sizeof(native_pattern), logical_pattern.c_str())) {
            closedir(d); delete h; return -1;
        }
        strncpy(h->pattern, native_pattern + 11, sizeof(h->pattern) - 1);
    } else {
        strncpy(h->pattern, pattern_part, sizeof(h->pattern) - 1);
    }
    h->dir_path[sizeof(h->dir_path) - 1] = 0;
    h->pattern[sizeof(h->pattern) - 1] = 0;

    struct dirent* entry;
    while ((entry = readdir(h->dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        char logical_name[sizeof(fileinfo->name)];
        const char* name = entry->d_name;
        if (h->save_names) {
            if (!xr_save_logical_name(logical_name, sizeof(logical_name), name)) continue;
            name = logical_name;
        }
        if (strcmp(h->pattern, "*.*") == 0 || strcmp(h->pattern, "*") == 0 || fnmatch(h->pattern, entry->d_name, FNM_CASEFOLD) == 0) {
            strncpy(fileinfo->name, name, sizeof(fileinfo->name) - 1);
            fileinfo->name[sizeof(fileinfo->name) - 1] = '\0';
            char full_path[2048];
            snprintf(full_path, sizeof(full_path), "%s/%s", h->dir_path, entry->d_name);
            struct stat st;
            if (stat(full_path, &st) == 0) {
                fileinfo->attrib = S_ISDIR(st.st_mode) ? _A_SUBDIR : _A_NORMAL;
                fileinfo->size = st.st_size;
                fileinfo->time_write = st.st_mtime;
                fileinfo->time_access = st.st_atime;
                fileinfo->time_create = st.st_ctime;
            } else {
                fileinfo->attrib = _A_NORMAL;
                fileinfo->size = 0;
                fileinfo->time_write = 0;
            }
            return (intptr_t)h;
        }
    }

    closedir(d);
    delete h;
    return -1;
}

inline int _findnext(intptr_t handle, struct _finddata_t* fileinfo) {
    if (handle == -1 || !fileinfo) return -1;
    DarwinFindHandle* h = (DarwinFindHandle*)handle;
    struct dirent* entry;
    while ((entry = readdir(h->dir)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        char logical_name[sizeof(fileinfo->name)];
        const char* name = entry->d_name;
        if (h->save_names) {
            if (!xr_save_logical_name(logical_name, sizeof(logical_name), name)) continue;
            name = logical_name;
        }
        if (strcmp(h->pattern, "*.*") == 0 || strcmp(h->pattern, "*") == 0 || fnmatch(h->pattern, entry->d_name, FNM_CASEFOLD) == 0) {
            strncpy(fileinfo->name, name, sizeof(fileinfo->name) - 1);
            fileinfo->name[sizeof(fileinfo->name) - 1] = '\0';
            char full_path[2048];
            snprintf(full_path, sizeof(full_path), "%s/%s", h->dir_path, entry->d_name);
            struct stat st;
            if (stat(full_path, &st) == 0) {
                fileinfo->attrib = S_ISDIR(st.st_mode) ? _A_SUBDIR : _A_NORMAL;
                fileinfo->size = st.st_size;
                fileinfo->time_write = st.st_mtime;
                fileinfo->time_access = st.st_atime;
                fileinfo->time_create = st.st_ctime;
            } else {
                fileinfo->attrib = _A_NORMAL;
                fileinfo->size = 0;
                fileinfo->time_write = 0;
            }
            return 0;
        }
    }
    return -1;
}

inline int _findclose(intptr_t handle) {
    if (handle == -1) return -1;
    DarwinFindHandle* h = (DarwinFindHandle*)handle;
    if (h->dir) closedir(h->dir);
    delete h;
    return 0;
}

// Threading & Synchronization
typedef struct _CRITICAL_SECTION {
    pthread_mutex_t mutex;
} CRITICAL_SECTION, *PCRITICAL_SECTION, *LPCRITICAL_SECTION;

typedef struct _SRWLOCK {
    pthread_rwlock_t rwlock;
} SRWLOCK, *PSRWLOCK;

inline void InitializeCriticalSection(LPCRITICAL_SECTION lpCriticalSection) {
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&lpCriticalSection->mutex, &attr);
    pthread_mutexattr_destroy(&attr);
}

inline void DeleteCriticalSection(LPCRITICAL_SECTION lpCriticalSection) {
    pthread_mutex_destroy(&lpCriticalSection->mutex);
}

inline void EnterCriticalSection(LPCRITICAL_SECTION lpCriticalSection) {
    pthread_mutex_lock(&lpCriticalSection->mutex);
}

inline void LeaveCriticalSection(LPCRITICAL_SECTION lpCriticalSection) {
    pthread_mutex_unlock(&lpCriticalSection->mutex);
}

inline BOOL TryEnterCriticalSection(LPCRITICAL_SECTION lpCriticalSection) {
    return (pthread_mutex_trylock(&lpCriticalSection->mutex) == 0) ? TRUE : FALSE;
}

inline void InitializeSRWLock(PSRWLOCK SRWLock) {
    pthread_rwlock_init(&SRWLock->rwlock, NULL);
}

inline void AcquireSRWLockExclusive(PSRWLOCK SRWLock) {
    pthread_rwlock_wrlock(&SRWLock->rwlock);
}

inline void ReleaseSRWLockExclusive(PSRWLOCK SRWLock) {
    pthread_rwlock_unlock(&SRWLock->rwlock);
}

inline void AcquireSRWLockShared(PSRWLOCK SRWLock) {
    pthread_rwlock_rdlock(&SRWLock->rwlock);
}

inline void ReleaseSRWLockShared(PSRWLOCK SRWLock) {
    pthread_rwlock_unlock(&SRWLock->rwlock);
}

inline BOOL TryAcquireSRWLockExclusive(PSRWLOCK SRWLock) {
    return (pthread_rwlock_trywrlock(&SRWLock->rwlock) == 0) ? TRUE : FALSE;
}

inline BOOL TryAcquireSRWLockShared(PSRWLOCK SRWLock) {
    return (pthread_rwlock_tryrdlock(&SRWLock->rwlock) == 0) ? TRUE : FALSE;
}

// Interlocked operations & Thread helpers
inline LONG InterlockedExchange(LONG volatile* Target, LONG Value) {
    return __atomic_exchange_n(Target, Value, __ATOMIC_SEQ_CST);
}

inline LONG InterlockedIncrement(LONG volatile* Addend) {
    return __atomic_add_fetch(Addend, 1, __ATOMIC_SEQ_CST);
}

inline LONG InterlockedDecrement(LONG volatile* Addend) {
    return __atomic_sub_fetch(Addend, 1, __ATOMIC_SEQ_CST);
}

inline LONG InterlockedExchangeAdd(LONG volatile* Addend, LONG Value) {
    return __atomic_fetch_add(Addend, Value, __ATOMIC_SEQ_CST);
}

inline LONG InterlockedCompareExchange(LONG volatile* Destination, LONG Exchange, LONG Comperand) {
    LONG expected = Comperand;
    __atomic_compare_exchange_n(Destination, &expected, Exchange, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    return expected;
}
// MSVC intrinsic form. Callers pass `long*`, which is 64-bit here, so reinterpret as the 32-bit LONG.
#define _InterlockedCompareExchange(dst, exch, comp) \
    InterlockedCompareExchange((LONG volatile*)(dst), (LONG)(exch), (LONG)(comp))

inline BOOL SwitchToThread() { return sched_yield() == 0; }
inline void Sleep(DWORD dwMilliseconds) {
    if (dwMilliseconds == 0) {
        sched_yield();
    } else {
        usleep(dwMilliseconds * 1000);
    }
}

#define _stricmp strcasecmp
#define stricmp strcasecmp
#define _strnicmp strncasecmp
#define strnicmp strncasecmp

inline char* strlwr(char* str) {
    if (!str) return nullptr;
    char* p = str;
    while (*p) {
        *p = (char)tolower((unsigned char)*p);
        p++;
    }
    return str;
}

inline char* _strlwr(char* str) {
    return strlwr(str);
}

inline char* strupr(char* str) {
    if (!str) return nullptr;
    char* p = str;
    while (*p) {
        *p = (char)toupper((unsigned char)*p);
        p++;
    }
    return str;
}

inline char* _strupr(char* str) {
    return strupr(str);
}

inline errno_t strncpy_s(char* dest, size_t destsz, const char* src, size_t count) {
    if (!dest || destsz == 0) return EINVAL;
    if (!src) {
        dest[0] = '\0';
        return EINVAL;
    }
    size_t n = (count < destsz - 1) ? count : (destsz - 1);
    strncpy(dest, src, n);
    dest[n] = '\0';
    return 0;
}

inline int vsnprintf_s(char* dest, size_t destsz, size_t count, const char* format, va_list args) {
    if (!dest || destsz == 0) return -1;
    size_t limit = (count < destsz - 1) ? count : (destsz - 1);
    int res = vsnprintf(dest, limit + 1, format, args);
    dest[destsz - 1] = '\0';
    return res;
}

inline int vsprintf_s(char* dest, size_t destsz, const char* format, va_list args) {
    return vsnprintf_s(dest, destsz, destsz - 1, format, args);
}

template <size_t size>
inline int vsprintf_s(char (&buffer)[size], const char* format, va_list args) {
    return vsprintf_s(buffer, size, format, args);
}

#define _mkdir(dir) mkdir(xr_native_path(dir), 0777)
#define _S_IREAD S_IRUSR
#define _S_IWRITE S_IWUSR
#define IsBadReadPtr(ptr, size) ((ptr) == NULL)

inline errno_t _sopen_s(int* pfh, const char* filename, int oflag, int shflag, int pmode) {
    if (!pfh) return EINVAL;
    *pfh = open(xr_native_path(filename), oflag, pmode);
    if (*pfh < 0) return errno;
    return 0;
}

inline errno_t wcstombs_s(size_t* pReturnValue, char* mbstr, size_t sizeInBytes, const wchar_t* wcstr, size_t count) {
    if (!mbstr || sizeInBytes == 0) {
        if (!wcstr) return EINVAL;
        size_t needed = wcstombs(nullptr, wcstr, 0);
        if (pReturnValue) *pReturnValue = needed;
        return 0;
    }
    if (!wcstr) {
        mbstr[0] = '\0';
        return EINVAL;
    }
    size_t limit = (count < sizeInBytes - 1) ? count : (sizeInBytes - 1);
    size_t res = wcstombs(mbstr, wcstr, limit);
    if (res == (size_t)-1) {
        mbstr[0] = '\0';
        return EILSEQ;
    }
    mbstr[res] = '\0';
    if (pReturnValue) *pReturnValue = res + 1;
    return 0;
}

#define _copysign copysign

inline void _mm_pause() {
    __builtin_arm_isb(0xF);
}

inline BOOL QueryPerformanceFrequency(LARGE_INTEGER* lpFrequency) {
    if (!lpFrequency) return FALSE;
    mach_timebase_info_data_t tb;
    mach_timebase_info(&tb);
    // 1 second in nanoseconds = 1,000,000,000
    // ticks_per_sec = 1e9 * numer / denom
    uint64_t freq = (1000000000ULL * (uint64_t)tb.denom) / (uint64_t)tb.numer;
    lpFrequency->QuadPart = (LONGLONG)freq;
    return TRUE;
}

inline BOOL QueryPerformanceCounter(LARGE_INTEGER* lpPerformanceCount) {
    if (!lpPerformanceCount) return FALSE;
    lpPerformanceCount->QuadPart = (LONGLONG)mach_absolute_time();
    return TRUE;
}

inline unsigned long long __rdtsc() {
    return (unsigned long long)mach_absolute_time();
}

inline unsigned long _byteswap_ulong(unsigned long val) {
    return __builtin_bswap32(val);
}

inline unsigned short _byteswap_ushort(unsigned short val) {
    return __builtin_bswap16(val);
}

inline unsigned long long _byteswap_uint64(unsigned long long val) {
    return __builtin_bswap64(val);
}

// FPU control polyfill on Darwin implemented in _math.cpp

inline int MultiByteToWideChar(UINT CodePage, DWORD dwFlags, LPCSTR lpMultiByteStr, int cbMultiByte, LPWSTR lpWideCharStr, int cchWideChar) {
    if (!lpMultiByteStr) return 0;
    size_t in_len = (cbMultiByte < 0) ? strlen(lpMultiByteStr) + 1 : (size_t)cbMultiByte;
    if (cchWideChar == 0 || !lpWideCharStr) {
        // Return required length in wide characters
        size_t count = 0;
        const char* p = lpMultiByteStr;
        const char* end = p + in_len;
        while (p < end && *p) {
            unsigned char c = (unsigned char)*p;
            if ((c & 0x80) == 0) { p += 1; }
            else if ((c & 0xE0) == 0xC0) { p += 2; }
            else if ((c & 0xF0) == 0xE0) { p += 3; }
            else if ((c & 0xF8) == 0xF0) { p += 4; }
            else { p += 1; }
            count++;
        }
        if (cbMultiByte < 0) count++;
        return (int)count;
    }
    // Simple conversion (ASCII / UTF-8 pass-through for basic engine needs)
    int written = 0;
    const char* p = lpMultiByteStr;
    const char* end = p + in_len;
    while (p < end && written < cchWideChar) {
        if (cbMultiByte < 0 && *p == '\0') {
            lpWideCharStr[written++] = L'\0';
            break;
        }
        unsigned char c = (unsigned char)*p;
        if ((c & 0x80) == 0) {
            lpWideCharStr[written++] = (wchar_t)*p++;
        } else if ((c & 0xE0) == 0xC0 && p + 1 < end) {
            wchar_t wc = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F);
            lpWideCharStr[written++] = wc;
            p += 2;
        } else if ((c & 0xF0) == 0xE0 && p + 2 < end) {
            wchar_t wc = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
            lpWideCharStr[written++] = wc;
            p += 3;
        } else {
            lpWideCharStr[written++] = (wchar_t)(unsigned char)*p++;
        }
    }
    return written;
}

inline int WideCharToMultiByte(UINT CodePage, DWORD dwFlags, LPCWSTR lpWideCharStr, int cchWideChar, LPSTR lpMultiByteStr, int cbMultiByte, LPCSTR lpDefaultChar, BOOL* lpUsedDefaultChar) {
    if (!lpWideCharStr) return 0;
    size_t in_len = (cchWideChar < 0) ? wcslen(lpWideCharStr) + 1 : (size_t)cchWideChar;
    if (cbMultiByte == 0 || !lpMultiByteStr) {
        return (int)in_len;
    }
    int written = 0;
    for (size_t i = 0; i < in_len && written < cbMultiByte; ++i) {
        wchar_t wc = lpWideCharStr[i];
        if (wc < 0x80) {
            lpMultiByteStr[written++] = (char)wc;
        } else {
            // Basic fallback or CP1251 cyrillic mapping range (0x0410 - 0x044F -> 0xC0 - 0xFF)
            if (wc >= 0x0410 && wc <= 0x044F) {
                lpMultiByteStr[written++] = (char)(wc - 0x0410 + 0xC0);
            } else if (wc == 0x0401) { // Ё
                lpMultiByteStr[written++] = (char)0xA8;
            } else {
                lpMultiByteStr[written++] = (lpDefaultChar ? *lpDefaultChar : '?');
            }
        }
    }
    return written;
}

#define COINIT_MULTITHREADED 0
#define COINIT_APARTMENTTHREADED 2
#define S_OK ((int32_t)0)
#define S_FALSE ((int32_t)1)

inline int32_t CoInitializeEx(LPVOID pvReserved, DWORD dwCoInit) { return S_OK; }
inline void CoUninitialize() {}

// The process command line. main() calls xr_set_command_line(argc, argv) before
// anything reads it; arguments are joined with spaces, as Windows presents them.
inline std::string& xr_command_line_storage() {
    static std::string line;
    return line;
}
inline void xr_set_command_line(int argc, char** argv) {
    std::string& line = xr_command_line_storage();
    line.clear();
    for (int i = 0; i < argc; ++i) {
        if (i) line += ' ';
        line += argv[i];
    }
}
inline LPCSTR GetCommandLineA() { return xr_command_line_storage().c_str(); }
inline LPCSTR GetCommandLine() { return xr_command_line_storage().c_str(); }

inline HMODULE GetModuleHandle(LPCSTR lpModuleName) { return (HMODULE)1; }
inline HMODULE GetModuleHandleA(LPCSTR lpModuleName) { return (HMODULE)1; }

inline DWORD GetModuleFileName(HMODULE hModule, LPSTR lpFilename, DWORD nSize) {
    if (!lpFilename || nSize == 0) return 0;
    uint32_t size = nSize;
    if (_NSGetExecutablePath(lpFilename, &size) == 0) {
        return (DWORD)strlen(lpFilename);
    }
    lpFilename[0] = '\0';
    return 0;
}
inline DWORD GetModuleFileNameA(HMODULE hModule, LPSTR lpFilename, DWORD nSize) {
    return GetModuleFileName(hModule, lpFilename, nSize);
}

inline DWORD GetCurrentDirectory(DWORD nBufferLength, LPSTR lpBuffer) {
    if (getcwd(lpBuffer, nBufferLength)) {
        return (DWORD)strlen(lpBuffer);
    }
    return 0;
}
inline DWORD GetCurrentDirectoryA(DWORD nBufferLength, LPSTR lpBuffer) {
    return GetCurrentDirectory(nBufferLength, lpBuffer);
}

inline BOOL GetUserName(LPSTR lpBuffer, LPDWORD pcbBuffer) {
    // getpwuid does not depend on the environment, which is minimal under launchd.
    const struct passwd* pw = getpwuid(getuid());
    const char* user = (pw && pw->pw_name) ? pw->pw_name : getenv("USER");
    if (!user) user = "user";
    if (pcbBuffer && *pcbBuffer > strlen(user)) {
        strncpy(lpBuffer, user, *pcbBuffer);
        *pcbBuffer = (DWORD)strlen(user);
        return TRUE;
    }
    return FALSE;
}
inline BOOL GetUserNameA(LPSTR lpBuffer, LPDWORD pcbBuffer) {
    return GetUserName(lpBuffer, pcbBuffer);
}

inline BOOL GetComputerName(LPSTR lpBuffer, LPDWORD nSize) {
    if (gethostname(lpBuffer, *nSize) == 0) {
        *nSize = (DWORD)strlen(lpBuffer);
        return TRUE;
    }
    return FALSE;
}
inline BOOL GetComputerNameA(LPSTR lpBuffer, LPDWORD nSize) {
    return GetComputerName(lpBuffer, nSize);
}

inline void _splitpath(const char* path, char* drive, char* dir, char* fname, char* ext) {
    if (drive) drive[0] = '\0';
    if (!path) {
        if (dir) dir[0] = '\0';
        if (fname) fname[0] = '\0';
        if (ext) ext[0] = '\0';
        return;
    }
    const char* last_slash = strrchr(path, '/');
    const char* last_backslash = strrchr(path, '\\');
    const char* slash = (last_slash > last_backslash) ? last_slash : last_backslash;
    const char* file_start = slash ? slash + 1 : path;

    if (dir) {
        if (slash) {
            size_t len = slash - path + 1;
            strncpy(dir, path, len);
            dir[len] = '\0';
        } else {
            dir[0] = '\0';
        }
    }

    const char* dot = strrchr(file_start, '.');
    if (fname) {
        if (dot) {
            size_t len = dot - file_start;
            strncpy(fname, file_start, len);
            fname[len] = '\0';
        } else {
            strcpy(fname, file_start);
        }
    }
    if (ext) {
        if (dot) {
            strcpy(ext, dot);
        } else {
            ext[0] = '\0';
        }
    }
}

inline errno_t _splitpath_s(const char* path, char* drive, size_t drive_len, char* dir, size_t dir_len, char* fname, size_t fname_len, char* ext, size_t ext_len) {
    if (drive && drive_len > 0) drive[0] = '\0';
    if (!path) {
        if (dir && dir_len > 0) dir[0] = '\0';
        if (fname && fname_len > 0) fname[0] = '\0';
        if (ext && ext_len > 0) ext[0] = '\0';
        return 0;
    }
    const char* last_slash = strrchr(path, '/');
    const char* last_backslash = strrchr(path, '\\');
    const char* slash = (last_slash > last_backslash) ? last_slash : last_backslash;
    const char* file_start = slash ? slash + 1 : path;

    if (dir && dir_len > 0) {
        if (slash) {
            size_t len = slash - path + 1;
            if (len >= dir_len) len = dir_len - 1;
            strncpy(dir, path, len);
            dir[len] = '\0';
        } else {
            dir[0] = '\0';
        }
    }

    const char* dot = strrchr(file_start, '.');
    if (fname && fname_len > 0) {
        if (dot) {
            size_t len = dot - file_start;
            if (len >= fname_len) len = fname_len - 1;
            strncpy(fname, file_start, len);
            fname[len] = '\0';
        } else {
            strncpy(fname, file_start, fname_len - 1);
            fname[fname_len - 1] = '\0';
        }
    }
    if (ext && ext_len > 0) {
        if (dot) {
            strncpy(ext, dot, ext_len - 1);
            ext[ext_len - 1] = '\0';
        } else {
            ext[0] = '\0';
        }
    }
    return 0;
}

#define _strtoui64 strtoull
#define _atoi64 atoll
#define _strtoi64 strtoll

#define _tzset tzset

inline char* _strdate(char* buffer) {
    if (!buffer) return NULL;
    time_t rawtime;
    time(&rawtime);
    struct tm* timeinfo = localtime(&rawtime);
    strftime(buffer, 16, "%m/%d/%y", timeinfo);
    return buffer;
}

inline char* _strtime(char* buffer) {
    if (!buffer) return NULL;
    time_t rawtime;
    time(&rawtime);
    struct tm* timeinfo = localtime(&rawtime);
    strftime(buffer, 16, "%H:%M:%S", timeinfo);
    return buffer;
}

inline char* _itoa(int value, char* str, int radix) {
    if (!str) return nullptr;
    if (radix == 10) snprintf(str, 33, "%d", value);
    else if (radix == 16) snprintf(str, 33, "%x", value);
    else if (radix == 8) snprintf(str, 33, "%o", value);
    else snprintf(str, 33, "%d", value);
    return str;
}
#define itoa _itoa

inline errno_t _ui64toa_s(unsigned long long value, char* buffer, size_t sizeInCharacters, int radix) {
    if (!buffer || sizeInCharacters == 0) return EINVAL;
    if (radix == 10) {
        snprintf(buffer, sizeInCharacters, "%llu", value);
    } else if (radix == 16) {
        snprintf(buffer, sizeInCharacters, "%llx", value);
    } else if (radix == 8) {
        snprintf(buffer, sizeInCharacters, "%llo", value);
    } else {
        snprintf(buffer, sizeInCharacters, "%llu", value);
    }
    return 0;
}

inline errno_t _i64toa_s(long long value, char* buffer, size_t sizeInCharacters, int radix) {
    if (!buffer || sizeInCharacters == 0) return EINVAL;
    if (radix == 10) {
        snprintf(buffer, sizeInCharacters, "%lld", value);
    } else if (radix == 16) {
        snprintf(buffer, sizeInCharacters, "%llx", value);
    } else if (radix == 8) {
        snprintf(buffer, sizeInCharacters, "%llo", value);
    } else {
        snprintf(buffer, sizeInCharacters, "%lld", value);
    }
    return 0;
}

inline void timeBeginPeriod(UINT uPeriod) {}
inline void timeEndPeriod(UINT uPeriod) {}

inline BOOL IsDebuggerPresent() { return FALSE; }
inline HANDLE GetCurrentProcess() { return (HANDLE)1; }
inline DWORD GetCurrentProcessId() { return (DWORD)getpid(); }
inline DWORD GetCurrentThreadId() { return (DWORD)(uintptr_t)pthread_self(); }
// Win32 process termination does not run C++ destructors or atexit handlers.
inline void TerminateProcess(HANDLE hProcess, UINT uExitCode) { _exit((int)uExitCode); }

inline int MessageBox(HWND hWnd, LPCSTR lpText, LPCSTR lpCaption, UINT uType) {
    fprintf(stderr, "\n==================== FATAL ERROR ====================\n%s\n%s\n=====================================================\n", lpCaption ? lpCaption : "Error", lpText ? lpText : "");
    return 1;
}

inline int MessageBoxA(HWND hWnd, LPCSTR lpText, LPCSTR lpCaption, UINT uType) {
    return MessageBox(hWnd, lpText, lpCaption, uType);
}

inline HWND GetActiveWindow() { return NULL; }
inline BOOL ShowWindow(HWND hWnd, int nCmdShow) { return TRUE; }

inline DWORD GetLastError() { return (DWORD)errno; }
inline void LocalFree(HLOCAL hMem) {}
inline HWND GetTopWindow(HWND hWnd) { return NULL; }

inline DWORD FormatMessage(DWORD dwFlags, LPCVOID lpSource, DWORD dwMessageId, DWORD dwLanguageId, LPSTR lpBuffer, DWORD nSize, va_list* Arguments) {
    if (lpBuffer && nSize > 0) {
        snprintf(lpBuffer, nSize, "System error %u", (unsigned int)dwMessageId);
        return (DWORD)strlen(lpBuffer);
    }
    return 0;
}

inline unsigned int _set_abort_behavior(unsigned int flags, unsigned int mask) { return 0; }

typedef void (*_invalid_parameter_handler)(const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t);
inline _invalid_parameter_handler _set_invalid_parameter_handler(_invalid_parameter_handler pHandler) { return NULL; }

typedef void (*_purecall_handler)(void);
inline _purecall_handler _set_purecall_handler(_purecall_handler pHandler) { return NULL; }

inline void OutputDebugStringA(LPCSTR lpOutputString) {
    if (lpOutputString) {
        fputs(lpOutputString, stderr);
    }
}
inline void OutputDebugStringW(LPCWSTR lpOutputString) {
    if (lpOutputString) {
        fputws(lpOutputString, stderr);
    }
}
#define OutputDebugString OutputDebugStringA

#define INFINITE 0xFFFFFFFF
#define WAIT_OBJECT_0 0
#define WAIT_TIMEOUT 0x00000102
#define WAIT_FAILED 0xFFFFFFFF

enum DarwinHandleType {
    HANDLE_TYPE_UNKNOWN = 0,
    HANDLE_TYPE_FILE_MAPPING,
    HANDLE_TYPE_EVENT,
    HANDLE_TYPE_THREAD
};

struct DarwinThreadState {
    std::mutex mutex;
    std::condition_variable changed;
    bool finished = false;
};

struct DarwinThreadHandle {
    DarwinHandleType magic = HANDLE_TYPE_THREAD;
    std::shared_ptr<DarwinThreadState> state;
    explicit DarwinThreadHandle(std::shared_ptr<DarwinThreadState> s) : state(std::move(s)) {}
};

// Initialized before the engine entry point, so this guard is destroyed after
// the entry point's C++ thread-local objects, including on pthread_exit.
struct DarwinThreadCompletion {
    std::shared_ptr<DarwinThreadState> state;
    ~DarwinThreadCompletion() {
        std::lock_guard<std::mutex> lock(state->mutex);
        state->finished = true;
        state->changed.notify_all();
    }
};

struct DarwinThreadStartup {
    std::shared_ptr<DarwinThreadState> state;
    void* (*entry)(void*);
    void* argument;
};

inline void* xr_darwin_waitable_thread_entry(void* argument) {
    std::unique_ptr<DarwinThreadStartup> startup(static_cast<DarwinThreadStartup*>(argument));
    thread_local DarwinThreadCompletion completion{startup->state};
    auto entry = startup->entry;
    void* parameter = startup->argument;
    startup.reset();
    return entry(parameter);
}

inline int xr_darwin_start_detached_thread(void* (*entry)(void*), void* argument,
    unsigned stack, int (*create)(pthread_t*, const pthread_attr_t*, void* (*)(void*), void*) = ::pthread_create) {
    pthread_attr_t attributes;
    int error = pthread_attr_init(&attributes);
    if (error) return error;
    error = pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    if (!error && stack) error = pthread_attr_setstacksize(&attributes, stack);
    pthread_t thread;
    if (!error) error = create(&thread, &attributes, entry, argument);
    pthread_attr_destroy(&attributes);
    return error;
}

// On failure the caller still owns argument; successful creation transfers it
// to entry. Detached pthreads reclaim native resources independently of handles.
inline HANDLE xr_darwin_create_waitable_thread(void* (*entry)(void*), void* argument,
    unsigned stack, int (*create)(pthread_t*, const pthread_attr_t*, void* (*)(void*), void*) = ::pthread_create) {
    if (!entry) { errno = EINVAL; return nullptr; }
    try {
        auto state = std::make_shared<DarwinThreadState>();
        std::unique_ptr<DarwinThreadHandle> handle(new DarwinThreadHandle(state));
        std::unique_ptr<DarwinThreadStartup> startup(new DarwinThreadStartup{state, entry, argument});
        const int error = xr_darwin_start_detached_thread(xr_darwin_waitable_thread_entry,
            startup.get(), stack, create);
        if (error) { errno = error; return nullptr; }
        startup.release();
        return handle.release();
    } catch (const std::bad_alloc&) {
        errno = ENOMEM;
        return nullptr;
    }
}

struct DarwinEvent {
    DarwinHandleType magic;
    pthread_mutex_t mutex;
    pthread_cond_t cond;
    bool manual_reset;
    bool signaled;
    DarwinEvent(bool manual, bool initial) : magic(HANDLE_TYPE_EVENT), manual_reset(manual), signaled(initial) {
        pthread_mutex_init(&mutex, NULL);
        pthread_cond_init(&cond, NULL);
    }
    ~DarwinEvent() {
        pthread_mutex_destroy(&mutex);
        pthread_cond_destroy(&cond);
    }
};

inline HANDLE CreateEvent(LPVOID lpEventAttributes, BOOL bManualReset, BOOL bInitialState, LPCSTR lpName) {
    return (HANDLE)new DarwinEvent(bManualReset != FALSE, bInitialState != FALSE);
}

inline BOOL SetEvent(HANDLE hEvent) {
    if (!hEvent || hEvent == INVALID_HANDLE_VALUE) return FALSE;
    DarwinEvent* ev = (DarwinEvent*)hEvent;
    pthread_mutex_lock(&ev->mutex);
    ev->signaled = true;
    if (ev->manual_reset) pthread_cond_broadcast(&ev->cond);
    else pthread_cond_signal(&ev->cond);
    pthread_mutex_unlock(&ev->mutex);
    return TRUE;
}

inline BOOL ResetEvent(HANDLE hEvent) {
    if (!hEvent || hEvent == INVALID_HANDLE_VALUE) return FALSE;
    DarwinEvent* ev = (DarwinEvent*)hEvent;
    pthread_mutex_lock(&ev->mutex);
    ev->signaled = false;
    pthread_mutex_unlock(&ev->mutex);
    return TRUE;
}

inline DWORD WaitForSingleObject(HANDLE hHandle, DWORD dwMilliseconds) {
    if (!hHandle || hHandle == INVALID_HANDLE_VALUE) return WAIT_FAILED;
    DarwinHandleType* magic = (DarwinHandleType*)hHandle;
    if (*magic == HANDLE_TYPE_THREAD) {
        const auto state = static_cast<DarwinThreadHandle*>(hHandle)->state;
        std::unique_lock<std::mutex> lock(state->mutex);
        if (dwMilliseconds == INFINITE) {
            state->changed.wait(lock, [&] { return state->finished; });
            return WAIT_OBJECT_0;
        }
        if (dwMilliseconds == 0)
            return state->finished ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
        return state->changed.wait_for(lock, std::chrono::milliseconds(dwMilliseconds),
            [&] { return state->finished; }) ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
    }
    if (*magic != HANDLE_TYPE_EVENT) { errno = EINVAL; return WAIT_FAILED; }
    DarwinEvent* ev = (DarwinEvent*)hHandle;
    pthread_mutex_lock(&ev->mutex);
    if (dwMilliseconds == INFINITE) {
        while (!ev->signaled) {
            pthread_cond_wait(&ev->cond, &ev->mutex);
        }
        if (!ev->manual_reset) ev->signaled = false;
        pthread_mutex_unlock(&ev->mutex);
        return WAIT_OBJECT_0;
    } else {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_sec += dwMilliseconds / 1000;
        ts.tv_nsec += (dwMilliseconds % 1000) * 1000000;
        if (ts.tv_nsec >= 1000000000) {
            ts.tv_sec += 1;
            ts.tv_nsec -= 1000000000;
        }
        while (!ev->signaled) {
            int res = pthread_cond_timedwait(&ev->cond, &ev->mutex, &ts);
            if (res == ETIMEDOUT) {
                pthread_mutex_unlock(&ev->mutex);
                return WAIT_TIMEOUT;
            }
        }
        if (!ev->manual_reset) ev->signaled = false;
        pthread_mutex_unlock(&ev->mutex);
        return WAIT_OBJECT_0;
    }
}

// Win32 File & Memory-Mapping Polyfills backed by POSIX & mmap
struct FileMappingDarwin {
    DarwinHandleType magic;
    int fd;
    size_t size;
    int prot;
    bool own_fd;
    FileMappingDarwin() : magic(HANDLE_TYPE_FILE_MAPPING), fd(-1), size(0), prot(0), own_fd(false) {}
};

inline HANDLE CreateFile(LPCSTR lpFileName, DWORD dwDesiredAccess, DWORD dwShareMode, LPVOID lpSecurityAttributes, DWORD dwCreationDisposition, DWORD dwFlagsAndAttributes, HANDLE hTemplateFile) {
    if (!lpFileName) return INVALID_HANDLE_VALUE;
    int flags = 0;
    if ((dwDesiredAccess & GENERIC_READ) && (dwDesiredAccess & GENERIC_WRITE)) flags = O_RDWR;
    else if (dwDesiredAccess & GENERIC_WRITE) flags = O_WRONLY;
    else flags = O_RDONLY;

    if (dwCreationDisposition == CREATE_ALWAYS) flags |= O_CREAT | O_TRUNC;
    else if (dwCreationDisposition == CREATE_NEW) flags |= O_CREAT | O_EXCL;
    else if (dwCreationDisposition == OPEN_ALWAYS) flags |= O_CREAT;

    int fd = open(xr_native_path(lpFileName), flags, 0666);
    if (fd < 0) return INVALID_HANDLE_VALUE;
    return (HANDLE)(intptr_t)fd;
}

inline BOOL CloseHandle(HANDLE hObject) {
    if (hObject == INVALID_HANDLE_VALUE || hObject == NULL) return FALSE;
    uintptr_t val = (uintptr_t)hObject;
    if (val < 65536) {
        return (close((int)val) == 0) ? TRUE : FALSE;
    }
    DarwinHandleType* magic = (DarwinHandleType*)hObject;
    if (*magic == HANDLE_TYPE_FILE_MAPPING) {
        FileMappingDarwin* mapping = (FileMappingDarwin*)hObject;
        if (mapping->own_fd && mapping->fd >= 0) {
            close(mapping->fd);
        }
        delete mapping;
        return TRUE;
    } else if (*magic == HANDLE_TYPE_EVENT) {
        delete (DarwinEvent*)hObject;
        return TRUE;
    } else if (*magic == HANDLE_TYPE_THREAD) {
        delete (DarwinThreadHandle*)hObject;
        return TRUE;
    }
    return FALSE;
}

inline DWORD GetFileSize(HANDLE hFile, LPDWORD lpFileSizeHigh) {
    if (hFile == INVALID_HANDLE_VALUE || hFile == NULL) return 0;
    int fd = (int)(intptr_t)hFile;
    struct stat st;
    if (fstat(fd, &st) == 0) {
        if (lpFileSizeHigh) *lpFileSizeHigh = (DWORD)(st.st_size >> 32);
        return (DWORD)(st.st_size & 0xFFFFFFFF);
    }
    return 0;
}

inline long _filelength(int fd) {
    struct stat st;
    if (fstat(fd, &st) == 0) return (long)st.st_size;
    return 0;
}
inline long filelength(int fd) { return _filelength(fd); }

inline HANDLE CreateFileMapping(HANDLE hFile, LPVOID lpFileMappingAttributes, DWORD flProtect, DWORD dwMaximumSizeHigh, DWORD dwMaximumSizeLow, LPCSTR lpName) {
    if (hFile == INVALID_HANDLE_VALUE || hFile == NULL) {
        errno = EBADF; return NULL;
    }
    const int fd = (int)(intptr_t)hFile;
    struct stat st;
    if (fstat(fd, &st) != 0) return NULL;
    size_t sz = (size_t)st.st_size;
    if (((uint64_t)dwMaximumSizeHigh << 32) | dwMaximumSizeLow) {
        sz = (size_t)(((uint64_t)dwMaximumSizeHigh << 32) | dwMaximumSizeLow);
    }

    if (!sz) { errno = EINVAL; return NULL; }
    int prot = PROT_READ;
    if (flProtect == PAGE_READWRITE) prot |= PROT_WRITE;

    FileMappingDarwin* m = new FileMappingDarwin();
    m->fd = fd;
    m->size = sz;
    m->prot = prot;
    m->own_fd = false;
    return (HANDLE)m;
}

// A view can span several Mach VM regions after protection changes. Keep the
// extent returned by mmap rather than reconstructing ownership from vm_region.
struct DarwinMappedViews {
    std::mutex mutex;
    std::unordered_map<LPCVOID, size_t> lengths;

    BOOL release(LPCVOID address, int (*unmap)(void*, size_t) = ::munmap) {
        std::lock_guard<std::mutex> guard(mutex);
        const auto found = lengths.find(address);
        if (found == lengths.end()) { errno = EINVAL; return FALSE; }
        if (unmap(const_cast<void*>(address), found->second) != 0) return FALSE;
        lengths.erase(found);
        return TRUE;
    }
};
inline DarwinMappedViews& xr_darwin_mapped_views() {
    // One registry across translation units and independent mapping handles.
    static DarwinMappedViews views;
    return views;
}

inline LPVOID MapViewOfFile(HANDLE hFileMappingObject, DWORD dwDesiredAccess, DWORD dwFileOffsetHigh, DWORD dwFileOffsetLow, size_t dwNumberOfBytesToMap) {
    if (!hFileMappingObject || hFileMappingObject == INVALID_HANDLE_VALUE) {
        errno = EBADF; return NULL;
    }
    FileMappingDarwin* m = (FileMappingDarwin*)hFileMappingObject;
    const uint64_t offset = ((uint64_t)dwFileOffsetHigh << 32) | dwFileOffsetLow;
    // Reject empty/out-of-range views before subtracting an unsigned offset.
    if (offset >= m->size || dwNumberOfBytesToMap > m->size - offset) {
        errno = EINVAL; return NULL;
    }
    const size_t len = dwNumberOfBytesToMap ? dwNumberOfBytesToMap : m->size - offset;
    int prot = PROT_READ;
    if (dwDesiredAccess & FILE_MAP_WRITE || dwDesiredAccess == FILE_MAP_ALL_ACCESS) prot |= PROT_WRITE;
    const int flags = (prot & PROT_WRITE) ? MAP_SHARED : MAP_PRIVATE;
    auto& views = xr_darwin_mapped_views();
    std::lock_guard<std::mutex> guard(views.mutex);
    void* address = mmap(NULL, len, prot, flags, m->fd, static_cast<off_t>(offset));
    if (address == MAP_FAILED) return NULL;
    try {
        views.lengths.emplace(address, len);
    } catch (const std::bad_alloc&) {
        munmap(address, len);
        errno = ENOMEM;
        return NULL;
    }
    return address;
}

inline BOOL UnmapViewOfFile(LPCVOID lpBaseAddress) {
    return xr_darwin_mapped_views().release(lpBaseAddress);
}

// File sharing & low-level attributes
#ifndef SH_DENYWR
#define SH_DENYWR 0x20
#endif
#ifndef SH_DENYRD
#define SH_DENYRD 0x30
#endif
#ifndef SH_DENYNO
#define SH_DENYNO 0x40
#endif

#define _sys_errlist sys_errlist
#define _fdopen fdopen

inline int _sopen(const char* filename, int oflag, int shflag, int pmode = 0666) {
    return open(xr_native_path(filename), oflag, pmode);
}

#ifndef INVALID_FILE_ATTRIBUTES
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#endif
#ifndef FILE_ATTRIBUTE_READONLY
#define FILE_ATTRIBUTE_READONLY 0x00000001
#endif
#ifndef FILE_ATTRIBUTE_DIRECTORY
#define FILE_ATTRIBUTE_DIRECTORY 0x00000010
#endif
#ifndef FILE_ATTRIBUTE_NORMAL
#define FILE_ATTRIBUTE_NORMAL 0x00000080
#endif

inline DWORD GetFileAttributes(LPCSTR lpFileName) {
    if (!lpFileName) return INVALID_FILE_ATTRIBUTES;
    struct stat st;
    if (stat(xr_native_path(lpFileName), &st) != 0) return INVALID_FILE_ATTRIBUTES;
    DWORD attr = 0;
    if (S_ISDIR(st.st_mode)) attr |= FILE_ATTRIBUTE_DIRECTORY;
    else attr |= FILE_ATTRIBUTE_NORMAL;
    if ((st.st_mode & S_IWUSR) == 0) attr |= FILE_ATTRIBUTE_READONLY;
    return attr;
}
inline DWORD GetFileAttributesA(LPCSTR lpFileName) { return GetFileAttributes(lpFileName); }

inline BOOL SetFileAttributes(LPCSTR lpFileName, DWORD dwFileAttributes) {
    if (!lpFileName) return FALSE;
    struct stat st;
    if (stat(xr_native_path(lpFileName), &st) != 0) return FALSE;
    mode_t mode = st.st_mode;
    if (dwFileAttributes & FILE_ATTRIBUTE_READONLY) {
        mode &= ~(S_IWUSR | S_IWGRP | S_IWOTH);
    } else {
        mode |= S_IWUSR;
    }
    return (chmod(xr_native_path(lpFileName), mode) == 0) ? TRUE : FALSE;
}
inline BOOL SetFileAttributesA(LPCSTR lpFileName, DWORD dwFileAttributes) { return SetFileAttributes(lpFileName, dwFileAttributes); }

// System Info
typedef struct _SYSTEM_INFO {
    DWORD dwOemId;
    DWORD dwPageSize;
    LPVOID lpMinimumApplicationAddress;
    LPVOID lpMaximumApplicationAddress;
    DWORD_PTR dwActiveProcessorMask;
    DWORD dwNumberOfProcessors;
    DWORD dwProcessorType;
    DWORD dwAllocationGranularity;
    WORD wProcessorLevel;
    WORD wProcessorRevision;
} SYSTEM_INFO, *LPSYSTEM_INFO;

inline void GetSystemInfo(LPSYSTEM_INFO lpSystemInfo) {
    if (!lpSystemInfo) return;
    memset(lpSystemInfo, 0, sizeof(SYSTEM_INFO));
    lpSystemInfo->dwPageSize = (DWORD)sysconf(_SC_PAGESIZE);
    lpSystemInfo->dwAllocationGranularity = (DWORD)sysconf(_SC_PAGESIZE);
    long nprocs = sysconf(_SC_NPROCESSORS_ONLN);
    lpSystemInfo->dwNumberOfProcessors = (nprocs > 0) ? (DWORD)nprocs : 1;
}

// File pointer and Read/Write primitives
#ifndef FILE_BEGIN
#define FILE_BEGIN 0
#endif
#ifndef FILE_CURRENT
#define FILE_CURRENT 1
#endif
#ifndef FILE_END
#define FILE_END 2
#endif
#ifndef INVALID_SET_FILE_POINTER
#define INVALID_SET_FILE_POINTER ((DWORD)-1)
#endif

inline DWORD SetFilePointer(HANDLE hFile, LONG lDistanceToMove, PLONG lpDistanceToMoveHigh, DWORD dwMoveMethod) {
    if (!hFile || hFile == INVALID_HANDLE_VALUE) return INVALID_SET_FILE_POINTER;
    int fd = (int)(intptr_t)hFile;
    int whence = SEEK_SET;
    if (dwMoveMethod == FILE_CURRENT) whence = SEEK_CUR;
    else if (dwMoveMethod == FILE_END) whence = SEEK_END;

    off_t offset = (off_t)lDistanceToMove;
    if (lpDistanceToMoveHigh) {
        offset |= ((off_t)*lpDistanceToMoveHigh) << 32;
    }

    off_t new_pos = lseek(fd, offset, whence);
    if (new_pos == (off_t)-1) return INVALID_SET_FILE_POINTER;
    if (lpDistanceToMoveHigh) {
        *lpDistanceToMoveHigh = (LONG)(new_pos >> 32);
    }
    return (DWORD)(new_pos & 0xFFFFFFFF);
}

inline BOOL ReadFile(HANDLE hFile, LPVOID lpBuffer, DWORD nNumberOfBytesToRead, LPDWORD lpNumberOfBytesRead, LPVOID lpOverlapped) {
    if (!hFile || hFile == INVALID_HANDLE_VALUE || !lpBuffer) return FALSE;
    int fd = (int)(intptr_t)hFile;
    ssize_t bytes = read(fd, lpBuffer, (size_t)nNumberOfBytesToRead);
    if (bytes < 0) {
        if (lpNumberOfBytesRead) *lpNumberOfBytesRead = 0;
        return FALSE;
    }
    if (lpNumberOfBytesRead) *lpNumberOfBytesRead = (DWORD)bytes;
    return TRUE;
}

inline BOOL WriteFile(HANDLE hFile, LPCVOID lpBuffer, DWORD nNumberOfBytesToWrite, LPDWORD lpNumberOfBytesWritten, LPVOID lpOverlapped) {
    if (!hFile || hFile == INVALID_HANDLE_VALUE || !lpBuffer) return FALSE;
    int fd = (int)(intptr_t)hFile;
    ssize_t bytes = write(fd, lpBuffer, (size_t)nNumberOfBytesToWrite);
    if (bytes < 0) {
        if (lpNumberOfBytesWritten) *lpNumberOfBytesWritten = 0;
        return FALSE;
    }
    if (lpNumberOfBytesWritten) *lpNumberOfBytesWritten = (DWORD)bytes;
    return TRUE;
}

#endif // __APPLE__


// MSVC secure scanf: %s, %c and %[ conversions are followed by a buffer-size
// argument that standard sscanf does not take. Collect the destination
// pointers, skipping the size arguments, and forward them to sscanf.
#include <stdarg.h>
inline int sscanf_s(const char* str, const char* fmt, ...) {
    void* args[16] = {};
    int count = 0;
    va_list ap;
    va_start(ap, fmt);
    for (const char* p = fmt; *p && count < 16; ++p) {
        if (*p != '%') continue;
        ++p;
        if (*p == '%') continue;
        bool suppress = false;
        if (*p == '*') { suppress = true; ++p; }
        while (*p >= '0' && *p <= '9') ++p;
        while (*p == 'h' || *p == 'l' || *p == 'L' || *p == 'z' || *p == 'j' || *p == 't') ++p;
        char conv = *p;
        if (!conv) break;
        if (suppress) continue;
        args[count++] = va_arg(ap, void*);
        if (conv == 's' || conv == 'c' || conv == '[') {
            if (conv == '[') { while (*p && *p != ']') ++p; }
            (void)va_arg(ap, unsigned int);
        }
    }
    va_end(ap);
    return sscanf(str, fmt, args[0], args[1], args[2], args[3], args[4], args[5], args[6], args[7]);
}

// More MSVC CRT / Win32 helpers the game code calls.
typedef int32_t __time32_t;
inline __time32_t _time32(__time32_t* out) {
    const __time32_t now = (__time32_t)time(nullptr);
    if (out) *out = now;
    return now;
}
inline int _strupr_s(char* str, size_t size) {
    for (size_t i = 0; i < size && str[i]; ++i) str[i] = (char)toupper((unsigned char)str[i]);
    return 0;
}
template <size_t N> inline int _strupr_s(char (&str)[N]) { return _strupr_s(str, N); }
inline char* ultoa(unsigned long value, char* str, int radix) {
    char tmp[72];
    int n = 0;
    do { tmp[n++] = "0123456789abcdefghijklmnopqrstuvwxyz"[value % radix]; value /= radix; } while (value);
    char* out = str;
    while (n) *out++ = tmp[--n];
    *out = 0;
    return str;
}
// Full path of a file; *file_part points at the last component, as on Windows.
inline DWORD GetFullPathName(LPCSTR file_name, DWORD size, LPSTR buffer, LPSTR* file_part) {
    char resolved[PATH_MAX];
    if (!realpath(file_name, resolved)) snprintf(resolved, sizeof(resolved), "%s", file_name);
    const DWORD length = (DWORD)strlen(resolved);
    if (length >= size) return length + 1;
    memcpy(buffer, resolved, length + 1);
    if (file_part) {
        char* slash = strrchr(buffer, '/');
        *file_part = slash ? slash + 1 : buffer;
    }
    return length;
}
typedef struct _SECURITY_ATTRIBUTES* LPSECURITY_ATTRIBUTES;
inline int xr_vsnprintf_checked(char* buf, size_t size, const char* fmt, va_list ap) {
    int r = vsnprintf(buf, size, fmt, ap);
    return r;
}
template <size_t N>
inline int sprintf_s(char (&buf)[N], const char* fmt, ...) {
    va_list ap; va_start(ap, fmt);
    int r = xr_vsnprintf_checked(buf, N, fmt, ap);
    va_end(ap);
    return r;
}
inline int sprintf_s(char* buf, size_t size, const char* fmt, ...) {
    va_list ap; va_start(ap, fmt);
    int r = xr_vsnprintf_checked(buf, size, fmt, ap);
    va_end(ap);
    return r;
}
template <size_t N>
inline char* strncpy_s(char (&dst)[N], const char* src, size_t count) {
    size_t n = count < N - 1 ? count : N - 1;
    strncpy(dst, src, n);
    dst[n] = 0;
    return dst;
}
inline errno_t strncat_s(char* dst, size_t size, const char* src, size_t count) {
    size_t len = strlen(dst);
    if (len >= size) return 1;
    size_t room = size - len - 1;
    size_t n = count < room ? count : room;
    strncat(dst, src, n);
    return 0;
}
template <size_t N>
inline errno_t strncat_s(char (&dst)[N], const char* src, size_t count) {
    return strncat_s(dst, N, src, count);
}
inline void GetLocalTime(SYSTEMTIME* st) {
    time_t t = time(nullptr);
    struct tm tmv;
    localtime_r(&t, &tmv);
    st->wYear = (WORD)(tmv.tm_year + 1900);
    st->wMonth = (WORD)(tmv.tm_mon + 1);
    st->wDayOfWeek = (WORD)tmv.tm_wday;
    st->wDay = (WORD)tmv.tm_mday;
    st->wHour = (WORD)tmv.tm_hour;
    st->wMinute = (WORD)tmv.tm_min;
    st->wSecond = (WORD)tmv.tm_sec;
    st->wMilliseconds = 0;
}
inline time_t _time64(time_t* t) { return time(t); }
inline struct tm* _localtime64(const time_t* t) {
    static thread_local struct tm result;
    return localtime_r(t, &result);
}
#endif // XR_PLATFORM_DARWIN_H
