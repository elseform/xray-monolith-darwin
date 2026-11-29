#pragma once
// Replacements for the D3DX9 vertex-declaration helpers the renderer calls
// (d3dx9.lib is Windows-only). Semantics follow D3DX9: sizes in bytes, a
// declaration is an array of D3DVERTEXELEMENT9 terminated by D3DDECL_END().
#include <d3d9types.h>

#ifndef MAX_FVF_DECL_SIZE
#define MAX_FVF_DECL_SIZE (MAXD3DDECLLENGTH + 1)
#endif

UINT D3DXGetFVFVertexSize(DWORD FVF);
UINT D3DXGetDeclVertexSize(const D3DVERTEXELEMENT9* pDecl, DWORD Stream);
UINT D3DXGetDeclLength(const D3DVERTEXELEMENT9* pDecl);
HRESULT D3DXDeclaratorFromFVF(DWORD FVF, D3DVERTEXELEMENT9 Declaration[MAX_FVF_DECL_SIZE]);
