#pragma once
#include <filesystem>
#include <algorithm>
#include <cstdlib>
#include <unistd.h>
#include <cstdio>
#include "../../xrEngine/cl_intersect.h"


class xr_path : public std::filesystem::path
{
public:
 using std::filesystem::path::path;
 xr_path(const std::filesystem::path& p) : std::filesystem::path(p) {}
 xr_path(const xr_string& p) : std::filesystem::path(p.c_str()) {}
 xr_string xstring() const { return string().c_str(); }
 xr_string xfilename() const { return filename().string().c_str(); }
};
template <class It> void random_shuffle(It first, It last)
{
 for (auto n = last - first; n > 1; --n) std::iter_swap(first + n - 1, first + std::rand() % n);
}
inline bool NaturalCompare(const char* a, const char* b) { return stricmp(a, b) < 0; }
inline bool EditorTempFile(const char* root, const char* prefix, char* destination, size_t capacity)
{
 // FS aliases retain engine separators; mkstemp requires a native path.
 const int length = std::snprintf(destination, capacity, "%s/%sXXXXXX", xr_native_path(root).c_str(), prefix);
 if (length < 0 || static_cast<size_t>(length) >= capacity) return false;
 const int fd = mkstemp(destination);
 if (fd < 0) { Msg("! Cannot create editor temporary file: %s", strerror(errno)); return false; }
 close(fd);
 return true;
}
