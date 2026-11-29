#ifndef r_DStreamsH
#define r_DStreamsH
#pragma once

#include <span>
#include <cstring>

enum
{
	LOCKFLAGS_FLUSH = D3DLOCK_DISCARD,
	LOCKFLAGS_APPEND = D3DLOCK_NOOVERWRITE
};

class ECORE_API _VertexStream
{
private :
	ID3DVertexBuffer* pVB;
	u32 mSize; // size in bytes
	u32 mPosition; // position in bytes
	u32 mDiscardID; // ID of discard - usually for caching
public:
	ID3DVertexBuffer* old_pVB;
#ifdef DEBUG
	u32							dbg_lock;
#endif
private:
	void _clear();
public:
	void Create();
	void Destroy();
	void reset_begin();
	void reset_end();

	IC ID3DVertexBuffer* Buffer() { return pVB; }
	IC u32 DiscardID() { return mDiscardID; }
	IC void Flush() { mPosition = mSize; }

	void* Lock(u32 vl_Count, u32 Stride, u32& vOffset);
	void Unlock(u32 Count, u32 Stride);

	template <typename T>
	IC std::span<T> LockSpan(u32 count, u32 stride, u32& vOffset)
	{
		return std::span<T>(static_cast<T*>(Lock(count, stride, vOffset)), count);
	}

	template <typename T>
	IC std::span<T> LockSpan(u32 count, u32& vOffset)
	{
		return std::span<T>(static_cast<T*>(Lock(count, sizeof(T), vOffset)), count);
	}

	template <typename T>
	IC void Unlock(std::span<T> locked, u32 stride)
	{
		Unlock(static_cast<u32>(locked.size()), stride);
	}

	template <typename T>
	IC void Unlock(std::span<T> locked)
	{
		Unlock(static_cast<u32>(locked.size()), sizeof(T));
	}

	template <typename T>
	IC u32 Upload(std::span<const T> data, u32 stride)
	{
		u32 vOffset = 0;
		T* dest = static_cast<T*>(Lock(static_cast<u32>(data.size()), stride, vOffset));
		std::memcpy(dest, data.data(), data.size_bytes());
		Unlock(static_cast<u32>(data.size()), stride);
		return vOffset;
	}

	template <typename T>
	IC u32 Upload(std::span<const T> data)
	{
		return Upload<T>(data, sizeof(T));
	}

	u32 GetSize() { return mSize; }

	_VertexStream();
	~_VertexStream() { Destroy(); };
};

class ECORE_API _IndexStream
{
private :
	ID3DIndexBuffer* pIB;
	u32 mSize; // real size (usually mCount, aligned on 512b boundary)
	u32 mPosition;
	u32 mDiscardID;
public:
	ID3DIndexBuffer* old_pIB;
private:
	void _clear()
	{
		pIB = NULL;
		mSize = 0;
		mPosition = 0;
		mDiscardID = 0;
	}

public:
	void Create();
	void Destroy();
	void reset_begin();
	void reset_end();

	IC ID3DIndexBuffer* Buffer() { return pIB; }
	IC u32 DiscardID() { return mDiscardID; }
	void Flush() { mPosition = mSize; }

	u16* Lock(u32 Count, u32& vOffset);
	void Unlock(u32 RealCount);

	IC std::span<u16> LockSpan(u32 count, u32& iOffset)
	{
		return std::span<u16>(Lock(count, iOffset), count);
	}

	IC void Unlock(std::span<u16> locked)
	{
		Unlock(static_cast<u32>(locked.size()));
	}

	IC u32 Upload(std::span<const u16> indices)
	{
		u32 iOffset = 0;
		u16* dest = Lock(static_cast<u32>(indices.size()), iOffset);
		std::memcpy(dest, indices.data(), indices.size_bytes());
		Unlock(static_cast<u32>(indices.size()));
		return iOffset;
	}

	_IndexStream() { _clear(); };
	~_IndexStream() { Destroy(); };
};
#endif
