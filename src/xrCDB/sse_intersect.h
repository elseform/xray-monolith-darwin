#pragma once
#include "StdAfx.h"

#pragma warning(push)
#pragma warning(disable:4995)
#ifndef __APPLE__
#include <xmmintrin.h>
#else
#include <arm_neon.h>
#endif
#pragma warning(pop)

// can you say "barebone"?
#ifndef _MM_ALIGN16
#	define _MM_ALIGN16		__declspec(align(16))
#endif // _MM_ALIGN16

struct	_MM_ALIGN16		vec_t : public Fvector3 {
	float		pad;
};
//static vec_t	vec_c	( float _x, float _y, float _z)	{ vec_t v; v.x=_x;v.y=_y;v.z=_z;v.pad=0; return v; }

struct _MM_ALIGN16		aabb_t {
	vec_t		min;
	vec_t		max;
};
struct _MM_ALIGN16		ray_t {
	vec_t		pos;
	vec_t		inv_dir;
	vec_t		fwd_dir;
};
struct ray_segment_t {
	float		t_near, t_far;
};

ICF u32& uf(float& x) { return (u32&)x; }
ICF BOOL isect_fpu(const Fvector& min, const Fvector& max, const ray_t& ray, Fvector& coord)
{
	Fvector				MaxT;
	MaxT.x = MaxT.y = MaxT.z = -1.0f;
	BOOL Inside = TRUE;

	// Find candidate planes.
	if (ray.pos[0] < min[0]) {
		coord[0] = min[0];
		Inside = FALSE;
		if (uf(ray.inv_dir[0]))	MaxT[0] = (min[0] - ray.pos[0]) * ray.inv_dir[0]; // Calculate T distances to candidate planes
	}
	else if (ray.pos[0] > max[0]) {
		coord[0] = max[0];
		Inside = FALSE;
		if (uf(ray.inv_dir[0]))	MaxT[0] = (max[0] - ray.pos[0]) * ray.inv_dir[0]; // Calculate T distances to candidate planes
	}
	if (ray.pos[1] < min[1]) {
		coord[1] = min[1];
		Inside = FALSE;
		if (uf(ray.inv_dir[1]))	MaxT[1] = (min[1] - ray.pos[1]) * ray.inv_dir[1]; // Calculate T distances to candidate planes
	}
	else if (ray.pos[1] > max[1]) {
		coord[1] = max[1];
		Inside = FALSE;
		if (uf(ray.inv_dir[1]))	MaxT[1] = (max[1] - ray.pos[1]) * ray.inv_dir[1]; // Calculate T distances to candidate planes
	}
	if (ray.pos[2] < min[2]) {
		coord[2] = min[2];
		Inside = FALSE;
		if (uf(ray.inv_dir[2]))	MaxT[2] = (min[2] - ray.pos[2]) * ray.inv_dir[2]; // Calculate T distances to candidate planes
	}
	else if (ray.pos[2] > max[2]) {
		coord[2] = max[2];
		Inside = FALSE;
		if (uf(ray.inv_dir[2]))	MaxT[2] = (max[2] - ray.pos[2]) * ray.inv_dir[2]; // Calculate T distances to candidate planes
	}

	// Ray ray.pos inside bounding box
	if (Inside) {
		coord = ray.pos;
		return		true;
	}

	// Get largest of the maxT's for final choice of intersection
	u32 WhichPlane = 0;
	if (MaxT[1] > MaxT[0])				WhichPlane = 1;
	if (MaxT[2] > MaxT[WhichPlane])	WhichPlane = 2;

	// Check final candidate actually inside box (if max < 0)
	if (uf(MaxT[WhichPlane]) & 0x80000000) return false;

	if (0 == WhichPlane) {	// 1 & 2
		coord[1] = ray.pos[1] + MaxT[0] * ray.fwd_dir[1];
		if ((coord[1] < min[1]) || (coord[1] > max[1]))	return false;
		coord[2] = ray.pos[2] + MaxT[0] * ray.fwd_dir[2];
		if ((coord[2] < min[2]) || (coord[2] > max[2]))	return false;
		return true;
	}
	if (1 == WhichPlane) {	// 0 & 2
		coord[0] = ray.pos[0] + MaxT[1] * ray.fwd_dir[0];
		if ((coord[0] < min[0]) || (coord[0] > max[0]))	return false;
		coord[2] = ray.pos[2] + MaxT[1] * ray.fwd_dir[2];
		if ((coord[2] < min[2]) || (coord[2] > max[2]))	return false;
		return true;
	}
	if (2 == WhichPlane) {	// 0 & 1
		coord[0] = ray.pos[0] + MaxT[2] * ray.fwd_dir[0];
		if ((coord[0] < min[0]) || (coord[0] > max[0]))	return false;
		coord[1] = ray.pos[1] + MaxT[2] * ray.fwd_dir[1];
		if ((coord[1] < min[1]) || (coord[1] > max[1]))	return false;
		return true;
	}
	return false;
}

#ifdef __APPLE__
// NEON slab intersection core on ARM64. Processes 3 axes simultaneously in 128-bit vector registers.
// Operates directly on vector registers without requiring memory spills.
// Handles parallel rays (fwd_dir == 0.0f) and signed zeros without 0 * inf NaN propagation.
ICF BOOL isect_sse_core(const float32x4_t b_min, const float32x4_t b_max, const ray_t& ray, float& dist)
{
    const float32x4_t v_pos = vld1q_f32(&ray.pos.x);
    const float32x4_t v_fwd = vld1q_f32(&ray.fwd_dir.x);
    const float32x4_t v_inv = vld1q_f32(&ray.inv_dir.x);

    // Parallel ray check: where fwd_dir == 0.0f
    const uint32x4_t zero_dir = vceqq_f32(v_fwd, vdupq_n_f32(0.0f));
    const uint32x4_t out_lo = vcltq_f32(v_pos, b_min);
    const uint32x4_t out_hi = vcgtq_f32(v_pos, b_max);
    const uint32x4_t miss_zero = vandq_u32(zero_dir, vorrq_u32(out_lo, out_hi));

    if ((vgetq_lane_u32(miss_zero, 0) | vgetq_lane_u32(miss_zero, 1) | vgetq_lane_u32(miss_zero, 2)) != 0)
        return FALSE;

    const float32x4_t t1 = vmulq_f32(vsubq_f32(b_min, v_pos), v_inv);
    const float32x4_t t2 = vmulq_f32(vsubq_f32(b_max, v_pos), v_inv);

    float32x4_t t_min = vminq_f32(t1, t2);
    float32x4_t t_max = vmaxq_f32(t1, t2);

    // Mask parallel lanes (fwd_dir == 0) and lane 3 (padding)
    static const uint32_t lane3_data[4] = {0, 0, 0, 0xFFFFFFFF};
    const uint32x4_t lane3_mask = vld1q_u32(lane3_data);
    const uint32x4_t ignore_lanes = vorrq_u32(zero_dir, lane3_mask);

    const float32x4_t v_neg_inf = vdupq_n_f32(-INFINITY);
    const float32x4_t v_pos_inf = vdupq_n_f32(INFINITY);

    t_min = vbslq_f32(ignore_lanes, v_neg_inf, t_min);
    t_max = vbslq_f32(ignore_lanes, v_pos_inf, t_max);

    const float near_distance = vmaxvq_f32(t_min);
    const float far_distance = vminvq_f32(t_max);

    dist = near_distance;
    return far_distance >= 0.0f && far_distance >= near_distance;
}

ICF BOOL isect_sse(const aabb_t& box, const ray_t& ray, float& dist)
{
    return isect_sse_core(vld1q_f32(&box.min.x), vld1q_f32(&box.max.x), ray, dist);
}
#else
// turn those verbose intrinsics into something readable.
#define loadps(mem)			_mm_load_ps((const float * const)(mem))
#define storess(ss,mem)		_mm_store_ss((float * const)(mem),(ss))
#define minss				_mm_min_ss
#define maxss				_mm_max_ss
#define minps				_mm_min_ps
#define maxps				_mm_max_ps
#define mulps				_mm_mul_ps
#define subps				_mm_sub_ps
#define rotatelps(ps)		_mm_shuffle_ps((ps),(ps), 0x39)	// a,b,c,d -> b,c,d,a
#define muxhps(low,high)	_mm_movehl_ps((low),(high))		// low{a,b,c,d}|high{e,f,g,h} = {c,d,g,h}


static const float flt_plus_inf = -logf(0);	// let's keep C and C++ compilers happy.
static const float _MM_ALIGN16
ps_cst_plus_inf[4] = { flt_plus_inf,  flt_plus_inf,  flt_plus_inf,  flt_plus_inf },
ps_cst_minus_inf[4] = { -flt_plus_inf, -flt_plus_inf, -flt_plus_inf, -flt_plus_inf };

ICF BOOL isect_sse(const aabb_t& box, const ray_t& ray, float& dist) {
	// you may already have those values hanging around somewhere
	const __m128
		plus_inf = loadps(ps_cst_plus_inf),
		minus_inf = loadps(ps_cst_minus_inf);

	// use whatever's apropriate to load.
	const __m128
		box_min = loadps(&box.min),
		box_max = loadps(&box.max),
		pos = loadps(&ray.pos),
		inv_dir = loadps(&ray.inv_dir);

	// use a div if inverted directions aren't available
	const __m128 l1 = mulps(subps(box_min, pos), inv_dir);
	const __m128 l2 = mulps(subps(box_max, pos), inv_dir);

	// the order we use for those min/max is vital to filter out
	// NaNs that happens when an inv_dir is +/- inf and
	// (box_min - pos) is 0. inf * 0 = NaN
	const __m128 filtered_l1a = minps(l1, plus_inf);
	const __m128 filtered_l2a = minps(l2, plus_inf);

	const __m128 filtered_l1b = maxps(l1, minus_inf);
	const __m128 filtered_l2b = maxps(l2, minus_inf);

	// now that we're back on our feet, test those slabs.
	__m128 lmax = maxps(filtered_l1a, filtered_l2a);
	__m128 lmin = minps(filtered_l1b, filtered_l2b);

	// unfold back. try to hide the latency of the shufps & co.
	const __m128 lmax0 = rotatelps(lmax);
	const __m128 lmin0 = rotatelps(lmin);
	lmax = minss(lmax, lmax0);
	lmin = maxss(lmin, lmin0);

	const __m128 lmax1 = muxhps(lmax, lmax);
	const __m128 lmin1 = muxhps(lmin, lmin);
	lmax = minss(lmax, lmax1);
	lmin = maxss(lmin, lmin1);

	const BOOL ret = _mm_comige_ss(lmax, _mm_setzero_ps()) & _mm_comige_ss(lmax, lmin);

	storess(lmin, &dist);
	//storess	(lmax, &rs.t_far);

	return  ret;
}

#endif

// fpu
ICF BOOL _box_fpu(ray_t& ray, const Fvector& n_C, const float n_R, Fvector& coord)
{
	// box
	float		n_vR = 2 * n_R;
	Fbox		BB;		BB.set(n_C.x - n_vR, n_C.y - n_vR, n_C.z - n_vR, n_C.x + n_vR, n_C.y + n_vR, n_C.z + n_vR);
	return 		isect_fpu(BB.min, BB.max, ray, coord);
}
ICF BOOL _box_fpu(ray_t& ray, const Fvector& bCenter, const Fvector& bExtents, Fvector& coord)
{
	Fbox		BB;
	BB.min.sub(bCenter, bExtents);
	BB.max.add(bCenter, bExtents);
	return 		isect_fpu(BB.min, BB.max, ray, coord);
}

#ifdef __APPLE__
ICF BOOL _box_sse(ray_t& ray, const Fvector& center, const Fvector& extents, float& dist)
{
    const float32x4_t c = {center.x, center.y, center.z, 0.f};
    const float32x4_t e = {extents.x, extents.y, extents.z, 0.f};
    return isect_sse_core(vsubq_f32(c, e), vaddq_f32(c, e), ray, dist);
}
ICF BOOL _box_sse(ray_t& ray, const Fvector& center, const float radius, float& dist)
{
    const float r2 = 2.f * radius;
    const float32x4_t c = {center.x, center.y, center.z, 0.f};
    const float32x4_t e = {r2, r2, r2, 0.f};
    return isect_sse_core(vsubq_f32(c, e), vaddq_f32(c, e), ray, dist);
}
#else
// sse
ICF BOOL _box_sse(ray_t& ray, const Fvector& n_C, const float n_R, float& dist)
{
	aabb_t		box;
	/*
		float		n_vR	=		2*n_R;
		box.min.set	(n_C.x-n_vR, n_C.y-n_vR, n_C.z-n_vR);	box.min.pad = 0;
		box.max.set	(n_C.x+n_vR, n_C.y+n_vR, n_C.z+n_vR);	box.max.pad = 0;
	*/
	__m128 NR = _mm_load_ss((float*)&n_R);
	__m128 NC = _mm_unpacklo_ps(_mm_load_ss((float*)&n_C.x), _mm_load_ss((float*)&n_C.y));
	NR = _mm_add_ss(NR, NR);
	NC = _mm_movelh_ps(NC, _mm_load_ss((float*)&n_C.z));
	NR = _mm_shuffle_ps(NR, NR, _MM_SHUFFLE(1, 0, 0, 0));

	_mm_store_ps((float*)&box.min, _mm_sub_ps(NC, NR));
	_mm_store_ps((float*)&box.max, _mm_add_ps(NC, NR));

	return 		isect_sse(box, ray, dist);
}
ICF BOOL _box_sse(ray_t& ray, const Fvector& bCenter, const Fvector& bExtents, float& dist)
{
	aabb_t box;
	/*
		box.min.sub (bCenter,bExtents);	box.min.pad = 0;
		box.max.add	(bCenter,bExtents); box.max.pad = 0;
	*/
	__m128 CN = _mm_unpacklo_ps(_mm_load_ss((float*)&bCenter.x), _mm_load_ss((float*)&bCenter.y));
	CN = _mm_movelh_ps(CN, _mm_load_ss((float*)&bCenter.z));
	__m128 EX = _mm_unpacklo_ps(_mm_load_ss((float*)&bExtents.x), _mm_load_ss((float*)&bExtents.y));
	EX = _mm_movelh_ps(EX, _mm_load_ss((float*)&bExtents.z));

	_mm_store_ps((float*)&box.min, _mm_sub_ps(CN, EX));
	_mm_store_ps((float*)&box.max, _mm_add_ps(CN, EX));

	return 		isect_sse(box, ray, dist);
}
#endif
