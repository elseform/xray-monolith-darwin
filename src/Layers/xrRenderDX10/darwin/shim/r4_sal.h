#pragma once
// Source-annotation macros the D3DX11 headers in sdk/include/dxsdk use; DXMT's
// MinGW-based headers do not provide them. They only document parameters.
#define __in_range(lo, hi)
#define __out_range(lo, hi)
#define __deref_out_range(lo, hi)
#define __in_ecount(n)
#define __in_ecount_opt(n)
#define __out_ecount(n)
#define __out_ecount_opt(n)
#define __in_bcount(n)
#define __in_bcount_opt(n)
#define __out_bcount(n)
#define __out_bcount_opt(n)
#define __inout_ecount(n)
#define __inout_ecount_opt(n)
#define __inout_bcount(n)
#define __in_xcount(n)
#define __in_xcount_opt(n)
#define __out_xcount(n)
#define __out_xcount_opt(n)
#define __out_ecount_part(n, m)
#define __out_ecount_part_opt(n, m)
#define __out_bcount_part(n, m)
#define __out_bcount_part_opt(n, m)
#define __in_xcount_opt(n)
#define __deref_out_ecount(n)
#define __deref_out_bcount(n)
// nvapi.h and the D3DX10 headers use the plain forms as well.
#define __in
#define __out
#define __inout
#define __in_opt
#define __out_opt
#define __inout_opt
#define __deref_out
#define __deref_out_opt
#define __deref_inout_opt
#define __inout_ecount_full(n)
#define __inout_ecount_full_opt(n)
#define __inout_ecount_part(n, m)
#define __inout_ecount_part_opt(n, m)
#define __out_ecount_full(n)
#define __out_ecount_full_opt(n)
#define __in_ecount_part(n, m)
#define __in_ecount_part_opt(n, m)
