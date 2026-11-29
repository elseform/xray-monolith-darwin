#ifndef FS_internalH
#define FS_internalH
#pragma once

#include "lzhuf.h"
#ifdef __APPLE__
#include "darwin/mod_runtime.h"
#endif
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#include <sys\stat.h>
#include <share.h>
#else
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#endif

void* FileDownload(LPCSTR fn, u32* pdwSize = NULL);
void FileCompress(const char* fn, const char* sign, void* data, u32 size);
void* FileDecompress(const char* fn, const char* sign, u32* size = NULL);

class CFileWriter : public IWriter
{
private:
	FILE* hf;
#ifdef __APPLE__
	bool failed = false;
	bool closed = false;
#endif
public:
	CFileWriter(const char* name, bool exclusive)
	{
		R_ASSERT(name && name[0]);
		fName = name;
#ifdef __APPLE__
		const std::string output = xr_mod_write_path(name);
		const char* output_name = output.c_str();
#else
		const char* output_name = name;
#endif
		VerifyPath(output_name);
		if (exclusive)
		{
			int handle = _sopen(output_name,_O_WRONLY | _O_TRUNC | _O_CREAT | _O_BINARY,SH_DENYWR);
            if (handle==-1)
                Msg("!Can't create file: '%s'. Error: '%s'.", fName.c_str(), _sys_errlist[errno]);
			hf = handle == -1 ? nullptr : _fdopen(handle, "wb");
		}
		else
		{
			hf = fopen(xr_native_path(output_name), "wb");
			if (hf == 0)
				Msg("!Can't write file: '%s'. Error: '%s'.", fName.c_str(), _sys_errlist[errno]);
		}
#ifdef __APPLE__
		failed = hf == nullptr;
#endif
	}

	virtual ~CFileWriter()
	{
#ifdef __APPLE__
		finish();
		if (closed)
#else
		if (0 != hf)
#endif
		{
#ifndef __APPLE__
			fclose(hf);
#endif
			// release RO attrib
			DWORD dwAttr = GetFileAttributes(fName.c_str());
			if ((dwAttr != u32(-1)) && (dwAttr & FILE_ATTRIBUTE_READONLY))
			{
				dwAttr &= ~FILE_ATTRIBUTE_READONLY;
				SetFileAttributes(fName.c_str(), dwAttr);
			}
		}
	}

	// kernel
	virtual void w(const void* _ptr, u32 count)
	{
#ifdef __APPLE__
		if (failed) return;
#endif
		if ((0 != hf) && (0 != count))
		{
			const u32 mb_sz = 0x1000000;
			u8* ptr = (u8*)_ptr;
			int req_size;
			for (req_size = count; req_size > mb_sz; req_size -= mb_sz, ptr += mb_sz)
			{
				size_t W = fwrite(ptr, mb_sz, 1, hf);
#ifdef __APPLE__
				if (W != 1) failed = true;
#endif
				R_ASSERT3(W == 1, "Can't write mem block to file. Disk maybe full.", _sys_errlist[errno]);
			}
			if (req_size)
			{
				size_t W = fwrite(ptr, req_size, 1, hf);
#ifdef __APPLE__
				if (W != 1) failed = true;
#endif
				R_ASSERT3(W == 1, "Can't write mem block to file. Disk maybe full.", _sys_errlist[errno]);
			}
		}
	};
	virtual void seek(u32 pos) { if (0 != hf) fseek(hf, pos, SEEK_SET); };
	virtual u32 tell() { return (0 != hf) ? ftell(hf) : 0; };
#ifdef __APPLE__
	virtual bool valid() { return !failed && (hf || closed); }
	virtual void flush()
	{
		if (hf && (fflush(hf) != 0 || ferror(hf))) failed = true;
	}
	virtual bool finish()
	{
		if (hf)
		{
			flush();
			if (fclose(hf) != 0) failed = true;
			hf = nullptr;
			closed = true;
		}
		return valid();
	}
#else
	virtual bool valid() { return (0 != hf); }
	virtual void flush() { if (hf) fflush(hf); };
#endif
};

// It automatically frees memory after destruction
class CTempReader : public IReader
{
public:
	CTempReader(void* _data, int _size, int _iterpos) : IReader(_data, _size, _iterpos)
	{
	}

	virtual ~CTempReader();
};

class CPackReader : public IReader
{
	void* base_address;
public:
	CPackReader(void* _base, void* _data, int _size) : IReader(_data, _size) { base_address = _base; }
	virtual ~CPackReader();
};

class XRCORE_API CFileReader : public IReader
{
public:
	CFileReader(const char* name);
	virtual ~CFileReader();
};

class CCompressedReader : public IReader
{
public:
	CCompressedReader(const char* name, const char* sign);
	virtual ~CCompressedReader();
};

class CVirtualFileReader : public IReader
{
private:
	void *hSrcFile, *hSrcMap;
public:
	CVirtualFileReader(const char* cFileName);
	virtual ~CVirtualFileReader();
};

#endif
