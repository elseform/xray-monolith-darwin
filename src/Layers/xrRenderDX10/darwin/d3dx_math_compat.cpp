// Replacements for the D3DX9 math functions the renderer calls (d3dx9.lib is
// Windows-only). Semantics follow D3DX9: row-major matrices, row vectors, left-handed
// projections. Only the functions R4 uses are defined.
#include "xrPlatform_Darwin.h"
#include <d3dx9.h>
#include <cmath>
#include <cstdint>
#include <cstring>

extern "C" {

D3DXMATRIX* WINAPI D3DXMatrixMultiply(D3DXMATRIX* pout, const D3DXMATRIX* pm1, const D3DXMATRIX* pm2)
{
	D3DXMATRIX r;
	for (int i = 0; i < 4; ++i)
		for (int j = 0; j < 4; ++j)
			r.m[i][j] = pm1->m[i][0] * pm2->m[0][j] + pm1->m[i][1] * pm2->m[1][j] + pm1->m[i][2] * pm2->m[2][j] +
				pm1->m[i][3] * pm2->m[3][j];
	*pout = r;
	return pout;
}

D3DXMATRIX* WINAPI D3DXMatrixInverse(D3DXMATRIX* pout, FLOAT* pdeterminant, const D3DXMATRIX* pm)
{
	const float* m = &pm->m[0][0];
	float inv[16];

	inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
	inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
	inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
	inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
	inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
	inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
	inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
	inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
	inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
	inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
	inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
	inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
	inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
	inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
	inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
	inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];

	const float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
	if (pdeterminant)
		*pdeterminant = det;
	if (det == 0.f)
		return nullptr;

	const float inv_det = 1.f / det;
	float* out = &pout->m[0][0];
	for (int i = 0; i < 16; ++i)
		out[i] = inv[i] * inv_det;
	return pout;
}

D3DXMATRIX* WINAPI D3DXMatrixOrthoOffCenterLH(D3DXMATRIX* pout, FLOAT l, FLOAT r, FLOAT b, FLOAT t, FLOAT zn, FLOAT zf)
{
	memset(pout, 0, sizeof(*pout));
	pout->m[0][0] = 2.f / (r - l);
	pout->m[1][1] = 2.f / (t - b);
	pout->m[2][2] = 1.f / (zf - zn);
	pout->m[3][0] = (l + r) / (l - r);
	pout->m[3][1] = (t + b) / (b - t);
	pout->m[3][2] = zn / (zn - zf);
	pout->m[3][3] = 1.f;
	return pout;
}

D3DXMATRIX* WINAPI D3DXMatrixScaling(D3DXMATRIX* pout, FLOAT sx, FLOAT sy, FLOAT sz)
{
	memset(pout, 0, sizeof(*pout));
	pout->m[0][0] = sx;
	pout->m[1][1] = sy;
	pout->m[2][2] = sz;
	pout->m[3][3] = 1.f;
	return pout;
}

D3DXMATRIX* WINAPI D3DXMatrixTranslation(D3DXMATRIX* pout, FLOAT x, FLOAT y, FLOAT z)
{
	memset(pout, 0, sizeof(*pout));
	pout->m[0][0] = pout->m[1][1] = pout->m[2][2] = pout->m[3][3] = 1.f;
	pout->m[3][0] = x;
	pout->m[3][1] = y;
	pout->m[3][2] = z;
	return pout;
}

D3DXVECTOR4* WINAPI D3DXVec3Transform(D3DXVECTOR4* pout, const D3DXVECTOR3* pv, const D3DXMATRIX* pm)
{
	D3DXVECTOR4 r;
	r.x = pv->x * pm->m[0][0] + pv->y * pm->m[1][0] + pv->z * pm->m[2][0] + pm->m[3][0];
	r.y = pv->x * pm->m[0][1] + pv->y * pm->m[1][1] + pv->z * pm->m[2][1] + pm->m[3][1];
	r.z = pv->x * pm->m[0][2] + pv->y * pm->m[1][2] + pv->z * pm->m[2][2] + pm->m[3][2];
	r.w = pv->x * pm->m[0][3] + pv->y * pm->m[1][3] + pv->z * pm->m[2][3] + pm->m[3][3];
	*pout = r;
	return pout;
}

// IEEE half conversion, round to nearest even (what D3DX16 does for finite values).
static uint16_t FloatToHalf(float value)
{
	uint32_t f;
	memcpy(&f, &value, sizeof(f));
	const uint32_t sign = (f >> 16) & 0x8000;
	int32_t exponent = (int32_t)((f >> 23) & 0xff) - 127 + 15;
	uint32_t mantissa = f & 0x7fffff;

	if (((f >> 23) & 0xff) == 0xff) // inf or nan
		return (uint16_t)(sign | 0x7c00 | (mantissa ? 0x200 : 0));
	if (exponent >= 31) // overflow
		return (uint16_t)(sign | 0x7c00);
	if (exponent <= 0) // subnormal or zero
	{
		if (exponent < -10)
			return (uint16_t)sign;
		mantissa |= 0x800000;
		const int shift = 14 - exponent;
		uint32_t half = mantissa >> shift;
		const uint32_t rest = mantissa & ((1u << shift) - 1), halfway = 1u << (shift - 1);
		if (rest > halfway || (rest == halfway && (half & 1)))
			++half;
		return (uint16_t)(sign | half);
	}
	uint32_t half = ((uint32_t)exponent << 10) | (mantissa >> 13);
	const uint32_t rest = mantissa & 0x1fff;
	if (rest > 0x1000 || (rest == 0x1000 && (half & 1)))
		++half; // a carry into the exponent rounds up correctly
	return (uint16_t)(sign | half);
}

D3DXFLOAT16* WINAPI D3DXFloat32To16Array(D3DXFLOAT16* pout, const FLOAT* pin, UINT n)
{
	uint16_t* out = reinterpret_cast<uint16_t*>(pout);
	for (UINT i = 0; i < n; ++i)
		out[i] = FloatToHalf(pin[i]);
	return pout;
}

} // extern "C"
