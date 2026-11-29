#ifndef _BITWISE_
#define _BITWISE_
#pragma once

#include <limits.h>
#include <math.h>
#include <bit>

// float values defines
#define fdSGN 0x080000000 // mask for sign bit
#define fdMABS 0x07FFFFFFF // mask for absolute value (~sgn)
#define fdMANT 0x0007FFFFF // mask for mantissa
#define fdEXPO 0x07F800000 // mask for exponent
#define fdONE 0x03F800000 // 1.0f
#define fdHALF 0x03F000000 // 0.5f
#define fdTWO 0x040000000 // 2.0
#define fdOOB 0x000000000 // "out of bounds" value
#define fdNAN 0x07fffffff // "Not a number" value
#define fdMAX 0x07F7FFFFF // FLT_MAX
#define fdRLE10 0x03ede5bdb // 1/ln10

// integer math on floats
#if defined(_M_AMD64) || defined(__aarch64__) || defined(_M_ARM64)
IC bool negative(const float f) { return (std::bit_cast<u32>(f) & fdSGN) != 0; }
IC bool positive(const float f) { return (std::bit_cast<u32>(f) & fdSGN) == 0; }
IC void set_negative(float& f) { f = -fabsf(f); }
IC void set_positive(float& f) { f = fabsf(f); }
#else
IC BOOL negative(const float& f) { return (*((unsigned*)(&f))&fdSGN); }
IC BOOL positive(const float& f) { return (*((unsigned*)(&f))&fdSGN) == 0; }
IC void set_negative(float& f) { (*(unsigned*)(&f)) |= fdSGN; }
IC void set_positive(float& f) { (*(unsigned*)(&f)) &= ~fdSGN; }
#endif

/*
 * Here are a few nice tricks for 2's complement based machines
 * that I discovered a few months ago.
 */
IC int btwLowestBitMask(int v) { return (v & -v); }
IC u32 btwLowestBitMask(u32 x) { return x & ~(x - 1); }

/* Ok, so now we are cooking on gass. Here we use this function for some */
/* rather useful utility functions */
IC bool btwIsPow2(int v) { return (btwLowestBitMask(v) == v); }
IC bool btwIsPow2(u32 v) { return (btwLowestBitMask(v) == v); }

IC int btwPow2_Ceil(int v)
{
	int i = btwLowestBitMask(v);
	while (i < v) i <<= 1;
	return i;
}

IC u32 btwPow2_Ceil(u32 v)
{
	u32 i = btwLowestBitMask(v);
	while (i < v) i <<= 1;
	return i;
}

// Counting number of nonzero bits
IC u8 btwCount1(u8 v)
{
	return (u8)std::popcount(v);
}

IC u32 btwCount1(u32 v)
{
	return (u32)std::popcount(v);
}

IC u64 btwCount1(u64 v)
{
	return (u64)std::popcount(v);
}


ICF int iFloor(float x)
{
	// The original bit tricks shift by amounts outside 0..31, which x86 wraps and arm64 does not.
	// A plain cast of NaN or an out-of-range value is undefined, so saturate instead.
	const float f = floorf(x);
	if (!(f > -2147483648.f)) return f != f ? 0 : INT_MIN;
	if (f >= 2147483648.f) return INT_MAX;
	return (int)f;
}

/* intCeil() is a non-interesting variant, since effectively
 ceil(x) == -floor(-x)
 */
ICF int iCeil(float x)
{
	const float f = ceilf(x);
	if (!(f > -2147483648.f)) return f != f ? 0 : INT_MIN;
	if (f >= 2147483648.f) return INT_MAX;
	return (int)f;
}

// Validity checks
IC bool fis_gremlin(const float& f)
{
	u8 value = u8(((std::bit_cast<u32>(f) & 0x7f800000) >> 23) - 0x20);
	return value > 0xc0;
}

IC bool fis_denormal(const float& f)
{
	return !(std::bit_cast<u32>(f) & 0x7f800000);
}

// Approximated calculations
IC float apx_InvSqrt(const float& n)
{
	long tmp = (long(0xBE800000) - *(long*)&n) >> 1;
	float y = *(float*)&tmp;
	return y * (1.47f - 0.47f * n * y * y);
}

// Only for [0..1] (positive) range
IC float apx_asin(const float x)
{
	const float c1 = 0.892399f;
	const float c3 = 1.693204f;
	const float c5 = -3.853735f;
	const float c7 = 2.838933f;

	const float x2 = x * x;
	const float d = x * (c1 + x2 * (c3 + x2 * (c5 + x2 * c7)));

	return d;
}

// Only for [0..1] (positive) range
IC float apx_acos(const float x)
{
	return PI_DIV_2 - apx_asin(x);
}

#endif
