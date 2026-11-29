#include "xrPlatform_Darwin.h"
#include <d3d9.h>
#ifndef D3D_OK
#define D3D_OK S_OK
#endif
#ifndef D3DERR_INVALIDCALL
#define D3DERR_INVALIDCALL ((HRESULT)0x80070057L)
#endif
#include "d3dx_compat.h"

namespace
{
UINT DeclTypeSize(DWORD type)
{
	switch (type)
	{
	case D3DDECLTYPE_FLOAT1: return 4;
	case D3DDECLTYPE_FLOAT2: return 8;
	case D3DDECLTYPE_FLOAT3: return 12;
	case D3DDECLTYPE_FLOAT4: return 16;
	case D3DDECLTYPE_D3DCOLOR: return 4;
	case D3DDECLTYPE_UBYTE4: return 4;
	case D3DDECLTYPE_SHORT2: return 4;
	case D3DDECLTYPE_SHORT4: return 8;
	case D3DDECLTYPE_UBYTE4N: return 4;
	case D3DDECLTYPE_SHORT2N: return 4;
	case D3DDECLTYPE_SHORT4N: return 8;
	case D3DDECLTYPE_USHORT2N: return 4;
	case D3DDECLTYPE_USHORT4N: return 8;
	case D3DDECLTYPE_UDEC3: return 4;
	case D3DDECLTYPE_DEC3N: return 4;
	case D3DDECLTYPE_FLOAT16_2: return 4;
	case D3DDECLTYPE_FLOAT16_4: return 8;
	default: return 0;
	}
}

// Number of blend weights for the D3DFVF_XYZB1..XYZB5 position formats.
UINT BlendWeightCount(DWORD positionType)
{
	switch (positionType)
	{
	case D3DFVF_XYZB1: return 1;
	case D3DFVF_XYZB2: return 2;
	case D3DFVF_XYZB3: return 3;
	case D3DFVF_XYZB4: return 4;
	case D3DFVF_XYZB5: return 5;
	default: return 0;
	}
}

UINT TexCoordSize(DWORD fvf, UINT index)
{
	switch ((fvf >> (16 + 2 * index)) & 3)
	{
	case D3DFVF_TEXTUREFORMAT1: return 4;
	case D3DFVF_TEXTUREFORMAT2: return 8;
	case D3DFVF_TEXTUREFORMAT3: return 12;
	default: return 16; // D3DFVF_TEXTUREFORMAT4
	}
}
} // namespace

UINT D3DXGetFVFVertexSize(DWORD FVF)
{
	UINT size = 0;
	const DWORD position = FVF & D3DFVF_POSITION_MASK;
	switch (position)
	{
	case D3DFVF_XYZ: size += 12; break;
	case D3DFVF_XYZRHW: size += 16; break;
	case D3DFVF_XYZW: size += 16; break;
	case D3DFVF_XYZB1:
	case D3DFVF_XYZB2:
	case D3DFVF_XYZB3:
	case D3DFVF_XYZB4:
	case D3DFVF_XYZB5:
		size += 12 + 4 * BlendWeightCount(position);
		if (FVF & D3DFVF_LASTBETA_UBYTE4) size += 0; // the last weight is stored as the UBYTE4 index
		break;
	default: break;
	}
	if (FVF & D3DFVF_NORMAL) size += 12;
	if (FVF & D3DFVF_PSIZE) size += 4;
	if (FVF & D3DFVF_DIFFUSE) size += 4;
	if (FVF & D3DFVF_SPECULAR) size += 4;
	const UINT tex_count = (FVF & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
	for (UINT i = 0; i < tex_count && i < 8; ++i) size += TexCoordSize(FVF, i);
	return size;
}

UINT D3DXGetDeclVertexSize(const D3DVERTEXELEMENT9* pDecl, DWORD Stream)
{
	if (!pDecl) return 0;
	UINT size = 0;
	for (const D3DVERTEXELEMENT9* e = pDecl; e->Stream != 0xFF; ++e)
	{
		if (e->Stream != Stream) continue;
		const UINT end = e->Offset + DeclTypeSize(e->Type);
		if (end > size) size = end;
	}
	return size;
}

UINT D3DXGetDeclLength(const D3DVERTEXELEMENT9* pDecl)
{
	if (!pDecl) return 0;
	UINT n = 0;
	while (pDecl[n].Stream != 0xFF) ++n;
	return n;
}

HRESULT D3DXDeclaratorFromFVF(DWORD FVF, D3DVERTEXELEMENT9 Declaration[MAX_FVF_DECL_SIZE])
{
	if (!Declaration) return D3DERR_INVALIDCALL;
	UINT n = 0;
	WORD offset = 0;
	auto add = [&](BYTE type, BYTE usage, BYTE usage_index) {
		D3DVERTEXELEMENT9 e = {0, offset, type, D3DDECLMETHOD_DEFAULT, usage, usage_index};
		Declaration[n++] = e;
		offset = WORD(offset + DeclTypeSize(type));
	};

	const DWORD position = FVF & D3DFVF_POSITION_MASK;
	switch (position)
	{
	case D3DFVF_XYZ: add(D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_POSITION, 0); break;
	case D3DFVF_XYZRHW: add(D3DDECLTYPE_FLOAT4, D3DDECLUSAGE_POSITIONT, 0); break;
	case D3DFVF_XYZW: add(D3DDECLTYPE_FLOAT4, D3DDECLUSAGE_POSITION, 0); break;
	case D3DFVF_XYZB1:
	case D3DFVF_XYZB2:
	case D3DFVF_XYZB3:
	case D3DFVF_XYZB4:
	case D3DFVF_XYZB5:
	{
		add(D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_POSITION, 0);
		UINT weights = BlendWeightCount(position);
		if (FVF & D3DFVF_LASTBETA_UBYTE4)
		{
			// The last blend value is an index packed in a UBYTE4.
			if (weights > 1) add(BYTE(D3DDECLTYPE_FLOAT1 + weights - 2), D3DDECLUSAGE_BLENDWEIGHT, 0);
			add(D3DDECLTYPE_UBYTE4, D3DDECLUSAGE_BLENDINDICES, 0);
		}
		else
		{
			add(BYTE(D3DDECLTYPE_FLOAT1 + weights - 1), D3DDECLUSAGE_BLENDWEIGHT, 0);
		}
		break;
	}
	default: break;
	}
	if (FVF & D3DFVF_NORMAL) add(D3DDECLTYPE_FLOAT3, D3DDECLUSAGE_NORMAL, 0);
	if (FVF & D3DFVF_PSIZE) add(D3DDECLTYPE_FLOAT1, D3DDECLUSAGE_PSIZE, 0);
	if (FVF & D3DFVF_DIFFUSE) add(D3DDECLTYPE_D3DCOLOR, D3DDECLUSAGE_COLOR, 0);
	if (FVF & D3DFVF_SPECULAR) add(D3DDECLTYPE_D3DCOLOR, D3DDECLUSAGE_COLOR, 1);
	const UINT tex_count = (FVF & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
	for (UINT i = 0; i < tex_count && i < 8; ++i)
	{
		BYTE type;
		switch ((FVF >> (16 + 2 * i)) & 3)
		{
		case D3DFVF_TEXTUREFORMAT1: type = D3DDECLTYPE_FLOAT1; break;
		case D3DFVF_TEXTUREFORMAT2: type = D3DDECLTYPE_FLOAT2; break;
		case D3DFVF_TEXTUREFORMAT3: type = D3DDECLTYPE_FLOAT3; break;
		default: type = D3DDECLTYPE_FLOAT4; break;
		}
		add(type, D3DDECLUSAGE_TEXCOORD, BYTE(i));
	}
	const D3DVERTEXELEMENT9 end = D3DDECL_END();
	Declaration[n] = end;
	return D3D_OK;
}
