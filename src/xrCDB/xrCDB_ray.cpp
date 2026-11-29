#include "stdafx.h"
#pragma hdrstop
#pragma warning(push)
#pragma warning(disable:4995)
#ifndef __APPLE__
#include <xmmintrin.h>
#endif
#pragma warning(pop)

#include "xrCDB.h"
#include "sse_intersect.h"

using namespace CDB;
using namespace Opcode;

class _MM_ALIGN16 cform_ray_collider
{
public:
	COLLIDER* dest;
	TRI* tris;
	Fvector* verts;

	ray_t ray;
#ifdef __APPLE__
	float32x4_t v_ray_pos;
	float32x4_t v_ray_dir;
	float32x4_t v_ray_dir_yzx;
	float32x4_t v_ray_dir_zxy;
#endif
	float rRange;
	float rRange2;

	bool bSSE = false;
	bool bCull = false;
	bool bFirst = false;
	bool bNearest = false;

	cform_ray_collider(bool SSE, bool Cull, bool First, bool Nearest)
		:bSSE(SSE), bCull(Cull), bFirst(First), bNearest(Nearest) {}

	IC void _init(COLLIDER* CL, Fvector* V, TRI* T, const Fvector& C, const Fvector& D, float R)
	{
		dest = CL;
		tris = T;
		verts = V;
		ray.pos.set(C);
		ray.inv_dir.set(1.f, 1.f, 1.f).div(D);
		ray.fwd_dir.set(D);
		rRange = R;
		rRange2 = R * R;
#ifdef __APPLE__
		// All three vectors are loaded as four lanes by the native triangle/box paths.
		ray.pos.pad = ray.fwd_dir.pad = ray.inv_dir.pad = 0.f;
		v_ray_pos = vld1q_f32(&ray.pos.x);
		v_ray_dir = vld1q_f32(&ray.fwd_dir.x);
		v_ray_dir_yzx = __builtin_shufflevector(v_ray_dir, v_ray_dir, 1, 2, 0, 3);
		v_ray_dir_zxy = __builtin_shufflevector(v_ray_dir, v_ray_dir, 2, 0, 1, 3);
#endif
		if (!bSSE)
		{
			// for FPU - zero out inf
			if (_abs(D.x) > flt_eps)
			{
			}
			else ray.inv_dir.x = 0;
			if (_abs(D.y) > flt_eps)
			{
			}
			else ray.inv_dir.y = 0;
			if (_abs(D.z) > flt_eps)
			{
			}
			else ray.inv_dir.z = 0;
		}
	}

	// fpu
	ICF BOOL _box_fpu(const Fvector& bCenter, const Fvector& bExtents, Fvector& coord)
	{
		Fbox BB;
		BB.min.sub(bCenter, bExtents);
		BB.max.add(bCenter, bExtents);
		return isect_fpu(BB.min, BB.max, ray, coord);
	}

	// sse
	ICF BOOL _box_sse(const Fvector& bCenter, const Fvector& bExtents, float& dist)
	{
#ifdef __APPLE__
		const float32x4_t c = {bCenter.x, bCenter.y, bCenter.z, 0.0f};
		const float32x4_t e = {bExtents.x, bExtents.y, bExtents.z, 0.0f};
		return isect_sse_core(vsubq_f32(c, e), vaddq_f32(c, e), ray, dist);
#else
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

		return isect_sse(box, ray, dist);
#endif
	}

#ifdef __APPLE__
	IC bool _tri(u32* p, float& u, float& v, float& range)
	{
		const Fvector& p0 = verts[p[0]];
		const Fvector& p1 = verts[p[1]];
		const Fvector& p2 = verts[p[2]];

		const float32x4_t v_p0 = {p0.x, p0.y, p0.z, 0.0f};
		const float32x4_t v_p1 = {p1.x, p1.y, p1.z, 0.0f};
		const float32x4_t v_p2 = {p2.x, p2.y, p2.z, 0.0f};

		const float32x4_t edge1 = vsubq_f32(v_p1, v_p0);
		const float32x4_t edge2 = vsubq_f32(v_p2, v_p0);

		// pvec = ray.fwd_dir x edge2
		const float32x4_t e2_zxy = __builtin_shufflevector(edge2, edge2, 2, 0, 1, 3);
		const float32x4_t e2_yzx = __builtin_shufflevector(edge2, edge2, 1, 2, 0, 3);
		const float32x4_t pvec   = vfmsq_f32(vmulq_f32(v_ray_dir_yzx, e2_zxy), v_ray_dir_zxy, e2_yzx);

		const float det = vaddvq_f32(vmulq_f32(edge1, pvec));

		if (bCull)
		{
			if (det < EPS) return false;

			const float32x4_t tvec = vsubq_f32(v_ray_pos, v_p0);
			const float u_val = vaddvq_f32(vmulq_f32(tvec, pvec));
			if (u_val < 0.0f || u_val > det) return false;

			const float32x4_t tvec_yzx  = __builtin_shufflevector(tvec, tvec, 1, 2, 0, 3);
			const float32x4_t edge1_zxy = __builtin_shufflevector(edge1, edge1, 2, 0, 1, 3);
			const float32x4_t tvec_zxy  = __builtin_shufflevector(tvec, tvec, 2, 0, 1, 3);
			const float32x4_t edge1_yzx = __builtin_shufflevector(edge1, edge1, 1, 2, 0, 3);
			const float32x4_t qvec      = vfmsq_f32(vmulq_f32(tvec_yzx, edge1_zxy), tvec_zxy, edge1_yzx);

			const float v_val = vaddvq_f32(vmulq_f32(v_ray_dir, qvec));
			if (v_val < 0.0f || (u_val + v_val) > det) return false;

			const float r_val = vaddvq_f32(vmulq_f32(edge2, qvec));
			const float inv_det = 1.0f / det;
			range = r_val * inv_det;
			u = u_val * inv_det;
			v = v_val * inv_det;
		}
		else
		{
			if (det > -EPS && det < EPS) return false;

			const float inv_det = 1.0f / det;
			const float32x4_t tvec = vsubq_f32(v_ray_pos, v_p0);
			const float u_val = vaddvq_f32(vmulq_f32(tvec, pvec)) * inv_det;
			if (u_val < 0.0f || u_val > 1.0f) return false;

			const float32x4_t tvec_yzx  = __builtin_shufflevector(tvec, tvec, 1, 2, 0, 3);
			const float32x4_t edge1_zxy = __builtin_shufflevector(edge1, edge1, 2, 0, 1, 3);
			const float32x4_t tvec_zxy  = __builtin_shufflevector(tvec, tvec, 2, 0, 1, 3);
			const float32x4_t edge1_yzx = __builtin_shufflevector(edge1, edge1, 1, 2, 0, 3);
			const float32x4_t qvec      = vfmsq_f32(vmulq_f32(tvec_yzx, edge1_zxy), tvec_zxy, edge1_yzx);

			const float v_val = vaddvq_f32(vmulq_f32(v_ray_dir, qvec)) * inv_det;
			if (v_val < 0.0f || (u_val + v_val) > 1.0f) return false;

			range = vaddvq_f32(vmulq_f32(edge2, qvec)) * inv_det;
			u = u_val;
			v = v_val;
		}
		return true;
	}
#else
	IC bool _tri(u32* p, float& u, float& v, float& range)
	{
		Fvector edge1, edge2, tvec, pvec, qvec;
		float det, inv_det;

		// find vectors for two edges sharing vert0
		Fvector& p0 = verts[p[0]];
		Fvector& p1 = verts[p[1]];
		Fvector& p2 = verts[p[2]];
		edge1.sub(p1, p0);
		edge2.sub(p2, p0);
		// begin calculating determinant - also used to calculate U parameter
		// if determinant is near zero, ray lies in plane of triangle
		pvec.crossproduct(ray.fwd_dir, edge2);
		det = edge1.dotproduct(pvec);
		if (bCull)
		{
			if (det < EPS) return false;
			tvec.sub(ray.pos, p0); // calculate distance from vert0 to ray origin
			u = tvec.dotproduct(pvec); // calculate U parameter and test bounds
			if (u < 0.f || u > det) return false;
			qvec.crossproduct(tvec, edge1); // prepare to test V parameter
			v = ray.fwd_dir.dotproduct(qvec); // calculate V parameter and test bounds
			if (v < 0.f || u + v > det) return false;
			range = edge2.dotproduct(qvec); // calculate t, scale parameters, ray intersects triangle
			inv_det = 1.0f / det;
			range *= inv_det;
			u *= inv_det;
			v *= inv_det;
		}
		else
		{
			if (det > -EPS && det < EPS) return false;
			inv_det = 1.0f / det;
			tvec.sub(ray.pos, p0); // calculate distance from vert0 to ray origin
			u = tvec.dotproduct(pvec) * inv_det; // calculate U parameter and test bounds
			if (u < 0.0f || u > 1.0f) return false;
			qvec.crossproduct(tvec, edge1); // prepare to test V parameter
			v = ray.fwd_dir.dotproduct(qvec) * inv_det; // calculate V parameter and test bounds
			if (v < 0.0f || u + v > 1.0f) return false;
			range = edge2.dotproduct(qvec) * inv_det; // calculate t, ray intersects triangle
		}
		return true;
	}
#endif

	void _prim(DWORD prim)
	{
		float u, v, r;
		if (!_tri(tris[prim].verts, u, v, r)) return;
		if (r <= 0 || r > rRange) return;

		if (bNearest)
		{
			if (dest->r_count())
			{
				RESULT& R = *dest->r_begin();
				if (r < R.range)
				{
					R.id = prim;
					R.range = r;
					R.u = u;
					R.v = v;
					R.verts[0] = verts[tris[prim].verts[0]];
					R.verts[1] = verts[tris[prim].verts[1]];
					R.verts[2] = verts[tris[prim].verts[2]];
					R.dummy = tris[prim].dummy;
					rRange = r;
					rRange2 = r * r;
				}
			}
			else
			{
				RESULT& R = dest->r_add();
				R.id = prim;
				R.range = r;
				R.u = u;
				R.v = v;
				R.verts[0] = verts[tris[prim].verts[0]];
				R.verts[1] = verts[tris[prim].verts[1]];
				R.verts[2] = verts[tris[prim].verts[2]];
				R.dummy = tris[prim].dummy;
				rRange = r;
				rRange2 = r * r;
			}
		}
		else
		{
			RESULT& R = dest->r_add();
			R.id = prim;
			R.range = r;
			R.u = u;
			R.v = v;
			R.verts[0] = verts[tris[prim].verts[0]];
			R.verts[1] = verts[tris[prim].verts[1]];
			R.verts[2] = verts[tris[prim].verts[2]];
			R.dummy = tris[prim].dummy;
		}
	}

void _stab(const AABBNoLeafNode* node)
{
    PROF_EVENT("xrCDB_ray::_stab")
	// Intersection filter stoping 
	//if (!continue_work)
	//	return;

	// Actual ray/aabb test
	if (bSSE)
	{
		// Should help
		#ifdef __APPLE__
		__builtin_prefetch(node->GetNeg(), 0, 0);
#else
		_mm_prefetch((char*)node->GetNeg(), _MM_HINT_NTA);
#endif

	// use SSE
	float d;
	if (!_box_sse((Fvector&)node->mAABB.mCenter, (Fvector&)node->mAABB.mExtents, d)) return;
	if (d > rRange) return;
	}
	else
	{
		// use FPU
		Fvector P;
		if (!_box_fpu((Fvector&)node->mAABB.mCenter, (Fvector&)node->mAABB.mExtents, P)) return;
		if (P.distance_to_sqr(ray.pos) > rRange2) return;
	}

	// 1st chield
	if (node->HasLeaf()) _prim(node->GetPrimitive());
	else _stab(node->GetPos());

	// Early exit for "only first"
	if (bFirst && dest->r_count()) return;

	// 2nd chield
	if (node->HasLeaf2()) _prim(node->GetPrimitive2());
	else _stab(node->GetNeg());
}
};

void COLLIDER::ray_query(const MODEL* m_def, const Fvector& r_start, const Fvector& r_dir, float r_range)
{
	PROF_EVENT("COLLIDER::ray_query");
	if (!m_def)
		return;

    if (!_finite(r_start.x) || !_finite(r_start.y) || !_finite(r_start.z))
    {
        VERIFY("![COLLIDER::ray_query] r_start has NaN members, abort ray_query");
        return;
    }

	const_cast<MODEL*>(m_def)->syncronize();

	// Get nodes
	const AABBNoLeafTree* T = (const AABBNoLeafTree*)m_def->tree->GetTree();
	const AABBNoLeafNode* N = T->GetNodes();
	r_clear();

	// SSE
	// Binary dispatcher
	const bool OptCull    = ray_mode & OPT_CULL;
	const bool OptFirst   = ray_mode & OPT_ONLYFIRST;
	const bool OptNearest = ray_mode & OPT_ONLYNEAREST;

	cform_ray_collider RC(!!(CPU::ID.feature & _CPU_FEATURE_SSE), !!(ray_mode&OPT_CULL), !!(ray_mode&OPT_ONLYFIRST), !!(ray_mode&OPT_ONLYNEAREST));
	RC._init(this, m_def->verts, m_def->tris, r_start, r_dir, r_range);
	RC._stab(N);
}
