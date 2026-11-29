#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unistd.h>
#include <sys/stat.h>
#include <fcntl.h>

// X-Ray catalogs use the engine's legacy LZ/Huffman codec. Compile an isolated
// copy for the launcher so catalog scans neither depend on initialized xrCore
// allocation state nor share the codec's global working buffers with the game.
namespace xr_launcher_lzhuf {
using u8 = unsigned char;
using u32 = unsigned int;
std::mutex codec_mutex;
template <class T> void free_pointer(T*& pointer) { std::free(pointer); pointer = nullptr; }
#ifndef stdafxH
#define stdafxH
#define XR_LAUNCHER_DEFINED_STDAFX_GUARD
#endif
#define IC inline
#define xr_malloc std::malloc
#define xr_realloc std::realloc
#define xr_free free_pointer
#define _read read
#define _write write
#include "../../../xrCore/LzHuf.cpp"
#undef _write
#undef _read
#undef xr_free
#undef xr_realloc
#undef xr_malloc
#undef IC
#ifdef XR_LAUNCHER_DEFINED_STDAFX_GUARD
#undef XR_LAUNCHER_DEFINED_STDAFX_GUARD
#undef stdafxH
#endif
}

extern "C" bool xr_launcher_lzhuf_decompress(const unsigned char* source,
                                               unsigned sourceSize,
                                               unsigned char* destination,
                                               unsigned destinationSize) {
  std::lock_guard<std::mutex> lock(xr_launcher_lzhuf::codec_mutex);
  unsigned char* decoded = nullptr;
  unsigned decodedSize = 0;
  xr_launcher_lzhuf::_decompressLZ(&decoded, &decodedSize,
      const_cast<unsigned char*>(source), sourceSize);
  bool valid = decoded && decodedSize == destinationSize;
  if (valid) std::memcpy(destination, decoded, decodedSize);
  std::free(decoded);
  return valid;
}

extern "C" unsigned char* xr_launcher_lzhuf_compress(const unsigned char* source,
                                                       unsigned sourceSize,
                                                       unsigned* destinationSize) {
  std::lock_guard<std::mutex> lock(xr_launcher_lzhuf::codec_mutex);
  unsigned char* encoded = nullptr;
  xr_launcher_lzhuf::_compressLZ(&encoded, destinationSize,
      const_cast<unsigned char*>(source), sourceSize);
  return encoded;
}
