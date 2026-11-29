// Native SIMD microbenchmark and correctness harness for ARM64 Darwin.
// Evaluates performance and numerical parity of NEON vectorization vs scalar fallback for:
// 1. Ray-AABB intersection (xrCDB)
// 2. 4x4 matrix multiplication (xrCore)
// 3. Particle billboard quad generation (xrRender FillSprite)
// 4. Vector cross-product and normalization (xrRender FillSpriteTransform)
// 5. CPU Skeletal mesh skinning (xrCPU_Pipe xrSkin1W - xrSkin4W)
// 6. Ray-Triangle Möller-Trumbore & BVH Box registers (xrCDB)
// 7. Matrix transpose, vector transform4, and quaternions (xrCore)
// 8. Software occlusion depth downsampling (xrRender occRasterizer)
#include "xrCore.h"
#include "sse_intersect.h"

#include <arm_neon.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <random>
#include <pthread/qos.h>

namespace
{

// ----------------------------------------------------------------------------
// 1. Ray-AABB Intersection
// ----------------------------------------------------------------------------

ICF BOOL isect_scalar(const aabb_t& box, const ray_t& ray, float& dist)
{
    float near_distance = -INFINITY;
    float far_distance = INFINITY;
    for (int axis = 0; axis != 3; ++axis)
    {
        if (ray.fwd_dir[axis] == 0.f)
        {
            if (ray.pos[axis] < box.min[axis] || ray.pos[axis] > box.max[axis])
                return FALSE;
            continue;
        }
        const float first = (box.min[axis] - ray.pos[axis]) * ray.inv_dir[axis];
        const float second = (box.max[axis] - ray.pos[axis]) * ray.inv_dir[axis];
        near_distance = std::max(near_distance, std::min(first, second));
        far_distance = std::min(far_distance, std::max(first, second));
    }
    dist = near_distance;
    return far_distance >= 0.f && far_distance >= near_distance;
}

ICF BOOL isect_neon(const aabb_t& box, const ray_t& ray, float& dist)
{
    const float32x4_t v_pos = vld1q_f32(&ray.pos.x);
    const float32x4_t v_fwd = vld1q_f32(&ray.fwd_dir.x);
    const float32x4_t v_inv = vld1q_f32(&ray.inv_dir.x);
    const float32x4_t b_min = vld1q_f32(&box.min.x);
    const float32x4_t b_max = vld1q_f32(&box.max.x);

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

// ----------------------------------------------------------------------------
// 2. 4x4 Matrix Multiplication
// ----------------------------------------------------------------------------

void mul_matrix_scalar(Fmatrix& out, const Fmatrix& A, const Fmatrix& B)
{
    out.m[0][0] = A.m[0][0] * B.m[0][0] + A.m[1][0] * B.m[0][1] + A.m[2][0] * B.m[0][2] + A.m[3][0] * B.m[0][3];
    out.m[0][1] = A.m[0][1] * B.m[0][0] + A.m[1][1] * B.m[0][1] + A.m[2][1] * B.m[0][2] + A.m[3][1] * B.m[0][3];
    out.m[0][2] = A.m[0][2] * B.m[0][0] + A.m[1][2] * B.m[0][1] + A.m[2][2] * B.m[0][2] + A.m[3][2] * B.m[0][3];
    out.m[0][3] = A.m[0][3] * B.m[0][0] + A.m[1][3] * B.m[0][1] + A.m[2][3] * B.m[0][2] + A.m[3][3] * B.m[0][3];

    out.m[1][0] = A.m[0][0] * B.m[1][0] + A.m[1][0] * B.m[1][1] + A.m[2][0] * B.m[1][2] + A.m[3][0] * B.m[1][3];
    out.m[1][1] = A.m[0][1] * B.m[1][0] + A.m[1][1] * B.m[1][1] + A.m[2][1] * B.m[1][2] + A.m[3][1] * B.m[1][3];
    out.m[1][2] = A.m[0][2] * B.m[1][0] + A.m[1][2] * B.m[1][1] + A.m[2][2] * B.m[1][2] + A.m[3][2] * B.m[1][3];
    out.m[1][3] = A.m[0][3] * B.m[1][0] + A.m[1][3] * B.m[1][1] + A.m[2][3] * B.m[1][2] + A.m[3][3] * B.m[1][3];

    out.m[2][0] = A.m[0][0] * B.m[2][0] + A.m[1][0] * B.m[2][1] + A.m[2][0] * B.m[2][2] + A.m[3][0] * B.m[2][3];
    out.m[2][1] = A.m[0][1] * B.m[2][0] + A.m[1][1] * B.m[2][1] + A.m[2][1] * B.m[2][2] + A.m[3][1] * B.m[2][3];
    out.m[2][2] = A.m[0][2] * B.m[2][0] + A.m[1][2] * B.m[2][1] + A.m[2][2] * B.m[2][2] + A.m[3][2] * B.m[2][3];
    out.m[2][3] = A.m[0][3] * B.m[2][0] + A.m[1][3] * B.m[2][1] + A.m[2][3] * B.m[2][2] + A.m[3][3] * B.m[2][3];

    out.m[3][0] = A.m[0][0] * B.m[3][0] + A.m[1][0] * B.m[3][1] + A.m[2][0] * B.m[3][2] + A.m[3][0] * B.m[3][3];
    out.m[3][1] = A.m[0][1] * B.m[3][0] + A.m[1][1] * B.m[3][1] + A.m[2][1] * B.m[3][2] + A.m[3][1] * B.m[3][3];
    out.m[3][2] = A.m[0][2] * B.m[3][0] + A.m[1][2] * B.m[3][1] + A.m[2][2] * B.m[3][2] + A.m[3][2] * B.m[3][3];
    out.m[3][3] = A.m[0][3] * B.m[3][0] + A.m[1][3] * B.m[3][1] + A.m[2][3] * B.m[3][2] + A.m[3][3] * B.m[3][3];
}

void mul_matrix_neon(Fmatrix& out, const Fmatrix& A, const Fmatrix& B)
{
    const float32x4_t a0 = vld1q_f32(&A.m[0][0]);
    const float32x4_t a1 = vld1q_f32(&A.m[1][0]);
    const float32x4_t a2 = vld1q_f32(&A.m[2][0]);
    const float32x4_t a3 = vld1q_f32(&A.m[3][0]);

    for (int i = 0; i < 4; ++i)
    {
        const float32x4_t b_row = vld1q_f32(&B.m[i][0]);
        float32x4_t res = vmulq_laneq_f32(a0, b_row, 0);
        res = vfmaq_laneq_f32(res, a1, b_row, 1);
        res = vfmaq_laneq_f32(res, a2, b_row, 2);
        res = vfmaq_laneq_f32(res, a3, b_row, 3);
        vst1q_f32(&out.m[i][0], res);
    }
}

// ----------------------------------------------------------------------------
// 3. Particle Billboard Quad Generation (FillSprite)
// ----------------------------------------------------------------------------

struct TestVertex
{
    Fvector p;
    u32 color;
    Fvector2 t;
};

void fill_sprite_scalar(TestVertex* pv, const Fvector& T, const Fvector& R, const Fvector& pos,
                        const Fvector2& lt, const Fvector2& rb, float r1, float r2, u32 clr, float sina, float cosa)
{
    Fvector Vr, Vt, a, b, c, d;
    Vr.set(r1 * (T.x * sina + R.x * cosa), r1 * (T.y * sina + R.y * cosa), r1 * (T.z * sina + R.z * cosa));
    Vt.set(r2 * (T.x * cosa - R.x * sina), r2 * (T.y * cosa - R.y * sina), r2 * (T.z * cosa - R.z * sina));
    a.set(Vt.x - Vr.x + pos.x, Vt.y - Vr.y + pos.y, Vt.z - Vr.z + pos.z);
    b.set(Vt.x + Vr.x + pos.x, Vt.y + Vr.y + pos.y, Vt.z + Vr.z + pos.z);
    c.set(pos.x - (Vt.x - Vr.x), pos.y - (Vt.y - Vr.y), pos.z - (Vt.z - Vr.z));
    d.set(pos.x - (Vt.x + Vr.x), pos.y - (Vt.y + Vr.y), pos.z - (Vt.z + Vr.z));

    pv[0].p = d; pv[0].color = clr; pv[0].t.set(lt.x, rb.y);
    pv[1].p = a; pv[1].color = clr; pv[1].t.set(lt.x, lt.y);
    pv[2].p = c; pv[2].color = clr; pv[2].t.set(rb.x, rb.y);
    pv[3].p = b; pv[3].color = clr; pv[3].t.set(rb.x, lt.y);
}

void fill_sprite_neon(TestVertex* pv, const Fvector& T, const Fvector& R, const Fvector& pos,
                      const Fvector2& lt, const Fvector2& rb, float r1, float r2, u32 clr, float sina, float cosa)
{
    const float32x4_t vT = vld1q_f32(&T.x);
    const float32x4_t vR = vld1q_f32(&R.x);
    const float32x4_t vPos = vld1q_f32(&pos.x);

    const float32x4_t vSina = vdupq_n_f32(sina);
    const float32x4_t vCosa = vdupq_n_f32(cosa);
    const float32x4_t vR1 = vdupq_n_f32(r1);
    const float32x4_t vR2 = vdupq_n_f32(r2);

    // Vr = r1 * (T * sina + R * cosa)
    float32x4_t vVr = vmulq_f32(vT, vSina);
    vVr = vfmaq_f32(vVr, vR, vCosa);
    vVr = vmulq_f32(vVr, vR1);

    // Vt = r2 * (T * cosa - R * sina)
    float32x4_t vVt = vmulq_f32(vT, vCosa);
    vVt = vfmsq_f32(vVt, vR, vSina);
    vVt = vmulq_f32(vVt, vR2);

    const float32x4_t diff = vsubq_f32(vVt, vVr);
    const float32x4_t sum  = vaddq_f32(vVt, vVr);

    const float32x4_t a = vaddq_f32(vPos, diff);
    const float32x4_t b = vaddq_f32(vPos, sum);
    const float32x4_t c = vsubq_f32(vPos, diff);
    const float32x4_t d = vsubq_f32(vPos, sum);

    vst1q_lane_f32(&pv[0].p.x, d, 0); vst1q_lane_f32(&pv[0].p.y, d, 1); vst1q_lane_f32(&pv[0].p.z, d, 2);
    pv[0].color = clr; pv[0].t.set(lt.x, rb.y);

    vst1q_lane_f32(&pv[1].p.x, a, 0); vst1q_lane_f32(&pv[1].p.y, a, 1); vst1q_lane_f32(&pv[1].p.z, a, 2);
    pv[1].color = clr; pv[1].t.set(lt.x, lt.y);

    vst1q_lane_f32(&pv[2].p.x, c, 0); vst1q_lane_f32(&pv[2].p.y, c, 1); vst1q_lane_f32(&pv[2].p.z, c, 2);
    pv[2].color = clr; pv[2].t.set(rb.x, rb.y);

    vst1q_lane_f32(&pv[3].p.x, b, 0); vst1q_lane_f32(&pv[3].p.y, b, 1); vst1q_lane_f32(&pv[3].p.z, b, 2);
    pv[3].color = clr; pv[3].t.set(rb.x, lt.y);
}

// ----------------------------------------------------------------------------
// 4. Vector Cross-Product + Normalization
// ----------------------------------------------------------------------------

void cross_norm_scalar(const Fvector& T, const Fvector& camDir, Fvector& R)
{
    R.crossproduct(T, camDir);
    const float len2 = R.x * R.x + R.y * R.y + R.z * R.z;
    if (len2 > std::numeric_limits<float>::min())
    {
        const float inv = 1.f / sqrtf(len2);
        R.mul(inv);
    }
}

void cross_norm_neon(const Fvector& T, const Fvector& camDir, Fvector& R)
{
    const float32x4_t a = vld1q_f32(&T.x);
    const float32x4_t b = vld1q_f32(&camDir.x);

    // Cross product: (ay*bz - az*by, az*bx - ax*bz, ax*by - ay*bx)
    // a_yzx: (ay, az, ax, 0)
    // b_zxy: (bz, bx, by, 0)
    static const int32_t mask_yzx[4] = {1, 2, 0, 3};
    static const int32_t mask_zxy[4] = {2, 0, 1, 3};

    const float32x4_t a_yzx = {vgetq_lane_f32(a, 1), vgetq_lane_f32(a, 2), vgetq_lane_f32(a, 0), 0.0f};
    const float32x4_t b_zxy = {vgetq_lane_f32(b, 2), vgetq_lane_f32(b, 0), vgetq_lane_f32(b, 1), 0.0f};

    const float32x4_t a_zxy = {vgetq_lane_f32(a, 2), vgetq_lane_f32(a, 0), vgetq_lane_f32(a, 1), 0.0f};
    const float32x4_t b_yzx = {vgetq_lane_f32(b, 1), vgetq_lane_f32(b, 2), vgetq_lane_f32(b, 0), 0.0f};

    float32x4_t cp = vmulq_f32(a_yzx, b_zxy);
    cp = vfmsq_f32(cp, a_zxy, b_yzx);

    // Squared length: cp.x^2 + cp.y^2 + cp.z^2
    const float32x4_t cp2 = vmulq_f32(cp, cp);
    const float len2 = vgetq_lane_f32(cp2, 0) + vgetq_lane_f32(cp2, 1) + vgetq_lane_f32(cp2, 2);

    if (len2 > std::numeric_limits<float>::min())
    {
        // vrsqrteq_f32 + Newton-Raphson refinement
        const float32x4_t v_len2 = vdupq_n_f32(len2);
        float32x4_t rsq = vrsqrteq_f32(v_len2);
        // Step 1: rsq = rsq * (3 - v_len2 * rsq * rsq) / 2
        rsq = vmulq_f32(vrsqrtsq_f32(vmulq_f32(v_len2, rsq), rsq), rsq);
        // Step 2 for high single-precision parity
        rsq = vmulq_f32(vrsqrtsq_f32(vmulq_f32(v_len2, rsq), rsq), rsq);

        const float32x4_t norm = vmulq_f32(cp, rsq);
        R.x = vgetq_lane_f32(norm, 0);
        R.y = vgetq_lane_f32(norm, 1);
        R.z = vgetq_lane_f32(norm, 2);
    }
    else
    {
        R.set(0.f, 0.f, 0.f);
    }
}

// ----------------------------------------------------------------------------
// 6. Ray-Triangle Möller-Trumbore & BVH Box Direct Evaluation (xrCDB)
// ----------------------------------------------------------------------------

bool tri_scalar(const Fvector& ray_pos, const Fvector& ray_dir, const Fvector& p0, const Fvector& p1, const Fvector& p2,
                float& u, float& v, float& range, bool bCull)
{
    Fvector edge1, edge2, tvec, pvec, qvec;
    float det, inv_det;
    edge1.sub(p1, p0);
    edge2.sub(p2, p0);
    pvec.crossproduct(ray_dir, edge2);
    det = edge1.dotproduct(pvec);
    if (bCull)
    {
        if (det < EPS) return false;
        tvec.sub(ray_pos, p0);
        u = tvec.dotproduct(pvec);
        if (u < 0.f || u > det) return false;
        qvec.crossproduct(tvec, edge1);
        v = ray_dir.dotproduct(qvec);
        if (v < 0.f || u + v > det) return false;
        range = edge2.dotproduct(qvec);
        inv_det = 1.0f / det;
        range *= inv_det;
        u *= inv_det;
        v *= inv_det;
    }
    else
    {
        if (det > -EPS && det < EPS) return false;
        inv_det = 1.0f / det;
        tvec.sub(ray_pos, p0);
        u = tvec.dotproduct(pvec) * inv_det;
        if (u < 0.0f || u > 1.0f) return false;
        qvec.crossproduct(tvec, edge1);
        v = ray_dir.dotproduct(qvec) * inv_det;
        if (v < 0.0f || u + v > 1.0f) return false;
        range = edge2.dotproduct(qvec) * inv_det;
    }
    return true;
}

struct RayNeonTest
{
    float32x4_t pos;
    float32x4_t dir;
    float32x4_t dir_yzx;
    float32x4_t dir_zxy;

    void init(const Fvector& p, const Fvector& d)
    {
        pos = { p.x, p.y, p.z, 0.f };
        dir = { d.x, d.y, d.z, 0.f };
        dir_yzx = __builtin_shufflevector(dir, dir, 1, 2, 0, 3);
        dir_zxy = __builtin_shufflevector(dir, dir, 2, 0, 1, 3);
    }
};

bool tri_neon(const RayNeonTest& ray, const float32x4_t v_p0, const float32x4_t v_p1, const float32x4_t v_p2,
              float& u, float& v, float& range, bool bCull)
{
    const float32x4_t edge1 = vsubq_f32(v_p1, v_p0);
    const float32x4_t edge2 = vsubq_f32(v_p2, v_p0);

    const float32x4_t e2_zxy = __builtin_shufflevector(edge2, edge2, 2, 0, 1, 3);
    const float32x4_t e2_yzx = __builtin_shufflevector(edge2, edge2, 1, 2, 0, 3);
    const float32x4_t pvec   = vfmsq_f32(vmulq_f32(ray.dir_yzx, e2_zxy), ray.dir_zxy, e2_yzx);

    const float det = vaddvq_f32(vmulq_f32(edge1, pvec));

    if (bCull)
    {
        if (det < EPS) return false;

        const float32x4_t tvec = vsubq_f32(ray.pos, v_p0);
        const float u_val = vaddvq_f32(vmulq_f32(tvec, pvec));
        if (u_val < 0.0f || u_val > det) return false;

        const float32x4_t tvec_yzx  = __builtin_shufflevector(tvec, tvec, 1, 2, 0, 3);
        const float32x4_t edge1_zxy = __builtin_shufflevector(edge1, edge1, 2, 0, 1, 3);
        const float32x4_t tvec_zxy  = __builtin_shufflevector(tvec, tvec, 2, 0, 1, 3);
        const float32x4_t edge1_yzx = __builtin_shufflevector(edge1, edge1, 1, 2, 0, 3);
        const float32x4_t qvec      = vfmsq_f32(vmulq_f32(tvec_yzx, edge1_zxy), tvec_zxy, edge1_yzx);

        const float v_val = vaddvq_f32(vmulq_f32(ray.dir, qvec));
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
        const float32x4_t tvec = vsubq_f32(ray.pos, v_p0);
        const float u_val = vaddvq_f32(vmulq_f32(tvec, pvec)) * inv_det;
        if (u_val < 0.0f || u_val > 1.0f) return false;

        const float32x4_t tvec_yzx  = __builtin_shufflevector(tvec, tvec, 1, 2, 0, 3);
        const float32x4_t edge1_zxy = __builtin_shufflevector(edge1, edge1, 2, 0, 1, 3);
        const float32x4_t tvec_zxy  = __builtin_shufflevector(tvec, tvec, 2, 0, 1, 3);
        const float32x4_t edge1_yzx = __builtin_shufflevector(edge1, edge1, 1, 2, 0, 3);
        const float32x4_t qvec      = vfmsq_f32(vmulq_f32(tvec_yzx, edge1_zxy), tvec_zxy, edge1_yzx);

        const float v_val = vaddvq_f32(vmulq_f32(ray.dir, qvec)) * inv_det;
        if (v_val < 0.0f || (u_val + v_val) > 1.0f) return false;

        range = vaddvq_f32(vmulq_f32(edge2, qvec)) * inv_det;
        u = u_val;
        v = v_val;
    }
    return true;
}

bool box_stack_spill(ray_t& ray, const Fvector& center, const Fvector& extents, float& dist)
{
    aabb_t box;
    box.min.x = center.x - extents.x;
    box.min.y = center.y - extents.y;
    box.min.z = center.z - extents.z;
    box.min.pad = 0.f;
    box.max.x = center.x + extents.x;
    box.max.y = center.y + extents.y;
    box.max.z = center.z + extents.z;
    box.max.pad = 0.f;
    return isect_sse(box, ray, dist);
}

bool box_direct_vector(ray_t& ray, const Fvector& center, const Fvector& extents, float& dist)
{
    const float32x4_t c = { center.x, center.y, center.z, 0.0f };
    const float32x4_t e = { extents.x, extents.y, extents.z, 0.0f };
    return isect_sse_core(vsubq_f32(c, e), vaddq_f32(c, e), ray, dist);
}

// ----------------------------------------------------------------------------
// 8. Software Occlusion Depth Downsampling (occRasterizer)
// ----------------------------------------------------------------------------

void propagade_depth_scalar(s32* dest, const s32* src, int dim)
{
    const int src_stride = dim * 2;
    for (int y = 0; y < dim; y++)
    {
        for (int x = 0; x < dim; x++)
        {
            const s32* base0 = src + (y * 2 + 0) * src_stride + (x * 2);
            const s32* base1 = src + (y * 2 + 1) * src_stride + (x * 2);
            s32 f1 = base0[0];
            s32 f2 = base0[1];
            s32 f3 = base1[0];
            s32 f4 = base1[1];
            s32 f = f1;
            if (f2 > f) f = f2;
            if (f3 > f) f = f3;
            if (f4 > f) f = f4;
            dest[y * dim + x] = f;
        }
    }
}

void propagade_depth_neon(s32* dest, const s32* src, int dim)
{
    const int src_stride = dim * 2;
    for (int y = 0; y < dim; y++)
    {
        const s32* row0 = src + (y * 2 + 0) * src_stride;
        const s32* row1 = src + (y * 2 + 1) * src_stride;
        s32* dest_row = dest + y * dim;

        int x = 0;
        for (; x <= dim - 4; x += 4)
        {
            int32x4_t r0_0 = vld1q_s32((const int32_t*)(row0 + x * 2));
            int32x4_t r0_1 = vld1q_s32((const int32_t*)(row0 + x * 2 + 4));
            int32x4_t r1_0 = vld1q_s32((const int32_t*)(row1 + x * 2));
            int32x4_t r1_1 = vld1q_s32((const int32_t*)(row1 + x * 2 + 4));

            int32x4_t max_0 = vmaxq_s32(r0_0, r1_0);
            int32x4_t max_1 = vmaxq_s32(r0_1, r1_1);
            int32x4_t res = vpmaxq_s32(max_0, max_1);

            vst1q_s32((int32_t*)(dest_row + x), res);
        }

        for (; x < dim; x++)
        {
            s32 f1 = row0[x * 2 + 0];
            s32 f2 = row0[x * 2 + 1];
            s32 f3 = row1[x * 2 + 0];
            s32 f4 = row1[x * 2 + 1];
            s32 f = f1;
            if (f2 > f) f = f2;
            if (f3 > f) f = f3;
            if (f4 > f) f = f4;
            dest_row[x] = f;
        }
    }
}

// ----------------------------------------------------------------------------
// Benchmark timer
// ----------------------------------------------------------------------------

template <typename Func>
double measure_time(Func&& func, int warmup_runs, int timed_runs)
{
    for (int i = 0; i < warmup_runs; ++i)
        func();

    const auto start = std::chrono::high_resolution_clock::now();
    for (int i = 0; i < timed_runs; ++i)
        func();
    const auto end = std::chrono::high_resolution_clock::now();

    return std::chrono::duration<double, std::milli>(end - start).count();
}

} // namespace

int main()
{
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    std::printf("=== NEON SIMD vs Scalar Benchmark & Parity (Apple Silicon) ===\n\n");

    int failures = 0;

    // ------------------------------------------------------------------------
    // Test 1: Ray-AABB Parity and Performance
    // ------------------------------------------------------------------------
    {
        std::printf("[1] Ray-AABB Intersection (xrCDB)\n");
        const unsigned N_PARITY = 200000;
        std::mt19937 rng(20261101);
        std::uniform_real_distribution<float> coord(-100.f, 100.f), size(0.1f, 20.f), dir(-1.f, 1.f);
        std::uniform_int_distribution<int> pick(0, 9);

        std::vector<aabb_t> boxes(N_PARITY);
        std::vector<ray_t> rays(N_PARITY);

        for (unsigned i = 0; i < N_PARITY; ++i)
        {
            float cx = coord(rng), cy = coord(rng), cz = coord(rng);
            float ex = size(rng), ey = size(rng), ez = size(rng);
            boxes[i].min.set(cx - ex, cy - ey, cz - ez);
            boxes[i].max.set(cx + ex, cy + ey, cz + ez);

            float dx = dir(rng), dy = dir(rng), dz = dir(rng);
            const int mode = pick(rng);
            if (mode == 0) dy = dz = 0.f;
            else if (mode == 1) dx = dz = 0.f;
            else if (mode == 2) dx = dy = 0.f;
            else if (mode == 3) dx = 0.f;

            float px = coord(rng), py = coord(rng), pz = coord(rng);
            if (mode == 4) { px = cx; py = cy; pz = cz; }

            const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (len > 0.f) { dx /= len; dy /= len; dz /= len; }

            rays[i].pos.set(px, py, pz);
            rays[i].fwd_dir.set(dx, dy, dz);
            rays[i].inv_dir.set(dx != 0.f ? 1.f / dx : (dx >= 0.f ? INFINITY : -INFINITY),
                                dy != 0.f ? 1.f / dy : (dy >= 0.f ? INFINITY : -INFINITY),
                                dz != 0.f ? 1.f / dz : (dz >= 0.f ? INFINITY : -INFINITY));
        }

        // Parity verification
        unsigned hit_count_scalar = 0, hit_count_neon = 0;
        for (unsigned i = 0; i < N_PARITY; ++i)
        {
            float dist_scalar = 0.f, dist_neon = 0.f;
            BOOL hit_scalar = isect_scalar(boxes[i], rays[i], dist_scalar);
            BOOL hit_neon = isect_neon(boxes[i], rays[i], dist_neon);

            if (hit_scalar != hit_neon)
            {
                ++failures;
                if (failures <= 5)
                    std::fprintf(stderr, "  Mismatch at #%u: scalar=%d (dist=%f), neon=%d (dist=%f)\n",
                                 i, hit_scalar, dist_scalar, hit_neon, dist_neon);
            }
            else if (hit_scalar && std::fabs(dist_scalar - dist_neon) > 1e-3f * (1.0f + std::fabs(dist_scalar)))
            {
                ++failures;
                if (failures <= 5)
                    std::fprintf(stderr, "  Distance mismatch at #%u: scalar=%f, neon=%f\n",
                                 i, dist_scalar, dist_neon);
            }

            if (hit_scalar) ++hit_count_scalar;
            if (hit_neon) ++hit_count_neon;
        }

        std::printf("  Parity: %u cases, %u hits, failures=%d\n", N_PARITY, hit_count_scalar, failures);

        // Benchmark
        const int BENCH_LOOPS = 25;
        double t_scalar = measure_time([&] {
            unsigned dummy = 0;
            float d = 0.f;
            for (unsigned i = 0; i < N_PARITY; ++i)
                dummy += isect_scalar(boxes[i], rays[i], d);
            asm volatile("" : "+r"(dummy));
        }, 3, BENCH_LOOPS);

        double t_neon = measure_time([&] {
            unsigned dummy = 0;
            float d = 0.f;
            for (unsigned i = 0; i < N_PARITY; ++i)
                dummy += isect_neon(boxes[i], rays[i], d);
            asm volatile("" : "+r"(dummy));
        }, 3, BENCH_LOOPS);

        double total_rays = (double)N_PARITY * BENCH_LOOPS;
        double mops_scalar = (total_rays / (t_scalar / 1000.0)) / 1e6;
        double mops_neon = (total_rays / (t_neon / 1000.0)) / 1e6;
        std::printf("  Scalar: %.2f ms (%.2f M rays/sec)\n", t_scalar, mops_scalar);
        std::printf("  NEON:   %.2f ms (%.2f M rays/sec) -> \033[1;32m%.2fx speedup\033[0m\n\n",
                    t_neon, mops_neon, mops_neon / mops_scalar);
    }

    // ------------------------------------------------------------------------
    // Test 2: 4x4 Matrix Multiplication Parity and Performance
    // ------------------------------------------------------------------------
    {
        std::printf("[2] 4x4 Matrix Multiplication (xrCore Fmatrix::mul)\n");
        const unsigned N_MAT = 10000;
        std::mt19937 rng(12345);
        std::uniform_real_distribution<float> elem(-10.f, 10.f);

        std::vector<Fmatrix> matA(N_MAT), matB(N_MAT), matOutScalar(N_MAT), matOutNeon(N_MAT);
        for (unsigned i = 0; i < N_MAT; ++i)
        {
            for (int r = 0; r < 4; ++r)
            {
                for (int c = 0; c < 4; ++c)
                {
                    matA[i].m[r][c] = elem(rng);
                    matB[i].m[r][c] = elem(rng);
                }
            }
        }

        // Parity
        int mat_failures = 0;
        for (unsigned i = 0; i < N_MAT; ++i)
        {
            mul_matrix_scalar(matOutScalar[i], matA[i], matB[i]);
            matOutNeon[i].mul(matA[i], matB[i]);

            for (int r = 0; r < 4; ++r)
            {
                for (int c = 0; c < 4; ++c)
                {
                    float diff = std::fabs(matOutScalar[i].m[r][c] - matOutNeon[i].m[r][c]);
                    if (diff > 1e-4f * (1.0f + std::fabs(matOutScalar[i].m[r][c])))
                        ++mat_failures;
                }
            }
        }

        // Test Fmatrix::transform_tiny & transform_dir parity
        int transform_failures = 0;
        for (unsigned i = 0; i < N_MAT; ++i)
        {
            Fvector v_in = { matA[i]._11, matA[i]._22, matA[i]._33 };
            Fvector tiny_scalar = {
                v_in.x * matB[i]._11 + v_in.y * matB[i]._21 + v_in.z * matB[i]._31 + matB[i]._41,
                v_in.x * matB[i]._12 + v_in.y * matB[i]._22 + v_in.z * matB[i]._32 + matB[i]._42,
                v_in.x * matB[i]._13 + v_in.y * matB[i]._23 + v_in.z * matB[i]._33 + matB[i]._43
            };
            Fvector dir_scalar = {
                v_in.x * matB[i]._11 + v_in.y * matB[i]._21 + v_in.z * matB[i]._31,
                v_in.x * matB[i]._12 + v_in.y * matB[i]._22 + v_in.z * matB[i]._32,
                v_in.x * matB[i]._13 + v_in.y * matB[i]._23 + v_in.z * matB[i]._33
            };

            Fvector tiny_neon, dir_neon;
            matB[i].transform_tiny(tiny_neon, v_in);
            matB[i].transform_dir(dir_neon, v_in);

            float tiny_diff = std::fabs(tiny_scalar.x - tiny_neon.x) +
                              std::fabs(tiny_scalar.y - tiny_neon.y) +
                              std::fabs(tiny_scalar.z - tiny_neon.z);
            float dir_diff = std::fabs(dir_scalar.x - dir_neon.x) +
                             std::fabs(dir_scalar.y - dir_neon.y) +
                             std::fabs(dir_scalar.z - dir_neon.z);

            if (tiny_diff > 1e-4f || dir_diff > 1e-4f)
                ++transform_failures;
        }

        std::printf("  Parity: %u matrix pairs (mul=%d, transforms=%d failures)\n",
                    N_MAT, mat_failures, transform_failures);
        failures += mat_failures + transform_failures;

        // Benchmark
        const int BENCH_LOOPS = 500;
        double t_scalar = measure_time([&] {
            for (unsigned i = 0; i < N_MAT; ++i)
                mul_matrix_scalar(matOutScalar[i], matA[i], matB[i]);
        }, 5, BENCH_LOOPS);

        double t_neon = measure_time([&] {
            for (unsigned i = 0; i < N_MAT; ++i)
                matOutNeon[i].mul(matA[i], matB[i]);
        }, 5, BENCH_LOOPS);

        double total_mats = (double)N_MAT * BENCH_LOOPS;
        double mops_scalar = (total_mats / (t_scalar / 1000.0)) / 1e6;
        double mops_neon = (total_mats / (t_neon / 1000.0)) / 1e6;
        std::printf("  Scalar: %.2f ms (%.2f M ops/sec)\n", t_scalar, mops_scalar);
        std::printf("  NEON:   %.2f ms (%.2f M ops/sec) -> \033[1;32m%.2fx speedup\033[0m\n\n",
                    t_neon, mops_neon, mops_neon / mops_scalar);
    }

    // ------------------------------------------------------------------------
    // Test 3: Particle Billboard Quad Generation (FillSprite)
    // ------------------------------------------------------------------------
    {
        std::printf("[3] Particle Billboard Generation (xrRender FillSprite)\n");
        const unsigned N_PARTS = 20000;
        std::mt19937 rng(999);
        std::uniform_real_distribution<float> pos_dist(-50.f, 50.f), angle_dist(0.f, 6.2831853f), radius(0.1f, 5.f);

        struct ParticleInput
        {
            Fvector T, R, pos;
            Fvector2 lt, rb;
            float r1, r2, sina, cosa;
            u32 clr;
        };

        std::vector<ParticleInput> inputs(N_PARTS);
        for (unsigned i = 0; i < N_PARTS; ++i)
        {
            inputs[i].T.set(pos_dist(rng), pos_dist(rng), pos_dist(rng));
            inputs[i].R.set(pos_dist(rng), pos_dist(rng), pos_dist(rng));
            inputs[i].pos.set(pos_dist(rng), pos_dist(rng), pos_dist(rng));
            inputs[i].lt.set(0.f, 0.f); inputs[i].rb.set(1.f, 1.f);
            inputs[i].r1 = radius(rng); inputs[i].r2 = radius(rng);
            float a = angle_dist(rng);
            inputs[i].sina = sinf(a); inputs[i].cosa = cosf(a);
            inputs[i].clr = 0xFFFFFFFF;
        }

        std::vector<TestVertex> verts_scalar(N_PARTS * 4), verts_neon(N_PARTS * 4);

        int part_failures = 0;
        for (unsigned i = 0; i < N_PARTS; ++i)
        {
            fill_sprite_scalar(&verts_scalar[i * 4], inputs[i].T, inputs[i].R, inputs[i].pos,
                               inputs[i].lt, inputs[i].rb, inputs[i].r1, inputs[i].r2, inputs[i].clr, inputs[i].sina, inputs[i].cosa);
            fill_sprite_neon(&verts_neon[i * 4], inputs[i].T, inputs[i].R, inputs[i].pos,
                             inputs[i].lt, inputs[i].rb, inputs[i].r1, inputs[i].r2, inputs[i].clr, inputs[i].sina, inputs[i].cosa);

            for (int v = 0; v < 4; ++v)
            {
                if (std::fabs(verts_scalar[i * 4 + v].p.x - verts_neon[i * 4 + v].p.x) > 1e-3f ||
                    std::fabs(verts_scalar[i * 4 + v].p.y - verts_neon[i * 4 + v].p.y) > 1e-3f ||
                    std::fabs(verts_scalar[i * 4 + v].p.z - verts_neon[i * 4 + v].p.z) > 1e-3f)
                {
                    if (part_failures < 3)
                    {
                        std::printf("    Part mismatch i=%u v=%d: scalar=(%f, %f, %f) neon=(%f, %f, %f)\n",
                                    i, v,
                                    verts_scalar[i * 4 + v].p.x, verts_scalar[i * 4 + v].p.y, verts_scalar[i * 4 + v].p.z,
                                    verts_neon[i * 4 + v].p.x, verts_neon[i * 4 + v].p.y, verts_neon[i * 4 + v].p.z);
                    }
                    ++part_failures;
                }
            }
        }
        std::printf("  Parity: %u particles checked, failures=%d\n", N_PARTS, part_failures);

        // Benchmark
        const int BENCH_LOOPS = 200;
        double t_scalar = measure_time([&] {
            for (unsigned i = 0; i < N_PARTS; ++i)
                fill_sprite_scalar(&verts_scalar[i * 4], inputs[i].T, inputs[i].R, inputs[i].pos,
                                   inputs[i].lt, inputs[i].rb, inputs[i].r1, inputs[i].r2, inputs[i].clr, inputs[i].sina, inputs[i].cosa);
        }, 5, BENCH_LOOPS);

        double t_neon = measure_time([&] {
            for (unsigned i = 0; i < N_PARTS; ++i)
                fill_sprite_neon(&verts_neon[i * 4], inputs[i].T, inputs[i].R, inputs[i].pos,
                                 inputs[i].lt, inputs[i].rb, inputs[i].r1, inputs[i].r2, inputs[i].clr, inputs[i].sina, inputs[i].cosa);
        }, 5, BENCH_LOOPS);

        double total_parts = (double)N_PARTS * BENCH_LOOPS;
        double mops_scalar = (total_parts / (t_scalar / 1000.0)) / 1e6;
        double mops_neon = (total_parts / (t_neon / 1000.0)) / 1e6;
        std::printf("  Scalar: %.2f ms (%.2f M quads/sec)\n", t_scalar, mops_scalar);
        std::printf("  NEON:   %.2f ms (%.2f M quads/sec) -> \033[1;32m%.2fx speedup\033[0m\n\n",
                    t_neon, mops_neon, mops_neon / mops_scalar);
    }

    // ------------------------------------------------------------------------
    // Test 4: Vector Cross-Product & Normalization (FillSpriteTransform)
    // ------------------------------------------------------------------------
    {
        std::printf("[4] Vector Cross-Product & Normalization\n");
        const unsigned N_VEC = 50000;
        std::mt19937 rng(777);
        std::uniform_real_distribution<float> dist(-10.f, 10.f);

        std::vector<Fvector> T(N_VEC), cam(N_VEC), R_scalar(N_VEC), R_neon(N_VEC);
        for (unsigned i = 0; i < N_VEC; ++i)
        {
            T[i].set(dist(rng), dist(rng), dist(rng));
            cam[i].set(dist(rng), dist(rng), dist(rng));
        }

        int norm_failures = 0;
        for (unsigned i = 0; i < N_VEC; ++i)
        {
            cross_norm_scalar(T[i], cam[i], R_scalar[i]);
            cross_norm_neon(T[i], cam[i], R_neon[i]);

            float diff = std::fabs(R_scalar[i].x - R_neon[i].x) +
                         std::fabs(R_scalar[i].y - R_neon[i].y) +
                         std::fabs(R_scalar[i].z - R_neon[i].z);
            if (diff > 1e-3f)
                ++norm_failures;
        }
        std::printf("  Parity: %u vectors checked, failures=%d\n", N_VEC, norm_failures);

        // Benchmark
        const int BENCH_LOOPS = 200;
        double t_scalar = measure_time([&] {
            for (unsigned i = 0; i < N_VEC; ++i)
                cross_norm_scalar(T[i], cam[i], R_scalar[i]);
        }, 5, BENCH_LOOPS);

        double t_neon = measure_time([&] {
            for (unsigned i = 0; i < N_VEC; ++i)
                cross_norm_neon(T[i], cam[i], R_neon[i]);
        }, 5, BENCH_LOOPS);

        double total_vecs = (double)N_VEC * BENCH_LOOPS;
        double mops_scalar = (total_vecs / (t_scalar / 1000.0)) / 1e6;
        double mops_neon = (total_vecs / (t_neon / 1000.0)) / 1e6;
        std::printf("  Scalar: %.2f ms (%.2f M ops/sec)\n", t_scalar, mops_scalar);
        std::printf("  NEON:   %.2f ms (%.2f M ops/sec) -> \033[1;32m%.2fx speedup\033[0m\n\n",
                    t_neon, mops_neon, mops_neon / mops_scalar);
    }

    // ------------------------------------------------------------------------
    // Test 5: CPU Skeletal Mesh Skinning (xrSkin1W - xrSkin4W)
    // ------------------------------------------------------------------------
    {
        std::printf("[5] CPU Skeletal Mesh Skinning (xrCPU_Pipe xrSkin1W - xrSkin4W)\n");
        const unsigned N_BONES = 64;
        const unsigned N_VERTS = 10000;
        std::mt19937 rng(42);
        std::uniform_real_distribution<float> pos_dist(-10.f, 10.f), elem_dist(-2.f, 2.f), weight_dist(0.1f, 0.9f);
        std::uniform_int_distribution<unsigned> bone_picker(0, N_BONES - 1);

        struct TestRenderVertex { Fvector P; Fvector N; float u, v; };
        struct TestVertBoned1W { Fvector P, N, T, B; float u, v; u32 matrix; };
        struct TestVertBoned2W { u16 matrix0, matrix1; Fvector P, N, T, B; float w, u, v; };
        struct TestVertBoned4W { u16 m[4]; Fvector P, N, T, B; float w[3]; float u, v; };
        struct TestBone { Fmatrix mRenderTransform; };

        std::vector<TestBone> bones(N_BONES);
        for (unsigned b = 0; b < N_BONES; ++b)
        {
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 4; ++c)
                    bones[b].mRenderTransform.m[r][c] = elem_dist(rng);
        }

        auto skin_transform_tiny_dir_neon = [](float32x4_t& outP, float32x4_t& outN, const Fmatrix& M, const float32x4_t inP, const float32x4_t inN) {
            const float32x4_t m0 = vld1q_f32(&M.m[0][0]);
            const float32x4_t m1 = vld1q_f32(&M.m[1][0]);
            const float32x4_t m2 = vld1q_f32(&M.m[2][0]);
            const float32x4_t m3 = vld1q_f32(&M.m[3][0]);

            outP = vmulq_laneq_f32(m0, inP, 0);
            outP = vfmaq_laneq_f32(outP, m1, inP, 1);
            outP = vfmaq_laneq_f32(outP, m2, inP, 2);
            outP = vaddq_f32(outP, m3);

            outN = vmulq_laneq_f32(m0, inN, 0);
            outN = vfmaq_laneq_f32(outN, m1, inN, 1);
            outN = vfmaq_laneq_f32(outN, m2, inN, 2);
        };

        auto store_dest_vert_neon = [](TestRenderVertex* D, const float32x4_t P, const float32x4_t N, float u, float v) {
            const float32x4_t v0 = {vgetq_lane_f32(P, 0), vgetq_lane_f32(P, 1), vgetq_lane_f32(P, 2), vgetq_lane_f32(N, 0)};
            const float32x4_t v1 = {vgetq_lane_f32(N, 1), vgetq_lane_f32(N, 2), u, v};
            vst1q_f32((float*)D, v0);
            vst1q_f32((float*)D + 4, v1);
        };

        auto skin1w_scalar = [](TestRenderVertex* D, TestVertBoned1W* S, u32 vCount, TestBone* Bones) {
            for (u32 i = 0; i < vCount; ++i, ++S, ++D) {
                Fmatrix& M = Bones[S->matrix].mRenderTransform;
                M.transform_tiny(D->P, S->P);
                M.transform_dir(D->N, S->N);
                D->u = S->u;
                D->v = S->v;
            }
        };

        auto skin1w_neon = [&](TestRenderVertex* D, TestVertBoned1W* S, u32 vCount, TestBone* Bones) {
            u32 last_matrix = 0xFFFFFFFF;
            float32x4_t m0 = {}, m1 = {}, m2 = {}, m3 = {};
            for (u32 i = 0; i < vCount; ++i, ++S, ++D) {
                if (S->matrix != last_matrix) {
                    last_matrix = S->matrix;
                    const Fmatrix& M = Bones[last_matrix].mRenderTransform;
                    m0 = vld1q_f32(&M.m[0][0]);
                    m1 = vld1q_f32(&M.m[1][0]);
                    m2 = vld1q_f32(&M.m[2][0]);
                    m3 = vld1q_f32(&M.m[3][0]);
                }
                const float32x4_t inP = {S->P.x, S->P.y, S->P.z, 0.f};
                const float32x4_t inN = {S->N.x, S->N.y, S->N.z, 0.f};

                float32x4_t outP = vmulq_laneq_f32(m0, inP, 0);
                outP = vfmaq_laneq_f32(outP, m1, inP, 1);
                outP = vfmaq_laneq_f32(outP, m2, inP, 2);
                outP = vaddq_f32(outP, m3);

                float32x4_t outN = vmulq_laneq_f32(m0, inN, 0);
                outN = vfmaq_laneq_f32(outN, m1, inN, 1);
                outN = vfmaq_laneq_f32(outN, m2, inN, 2);

                store_dest_vert_neon(D, outP, outN, S->u, S->v);
            }
        };

        auto skin2w_scalar = [](TestRenderVertex* D, TestVertBoned2W* S, u32 vCount, TestBone* Bones) {
            Fvector P0, N0, P1, N1;
            for (u32 i = 0; i < vCount; ++i, ++S, ++D) {
                if (S->matrix1 != S->matrix0) {
                    Fmatrix& M0 = Bones[S->matrix0].mRenderTransform;
                    Fmatrix& M1 = Bones[S->matrix1].mRenderTransform;
                    M0.transform_tiny(P0, S->P); M0.transform_dir(N0, S->N);
                    M1.transform_tiny(P1, S->P); M1.transform_dir(N1, S->N);
                    D->P.lerp(P0, P1, S->w);
                    D->N.lerp(N0, N1, S->w);
                } else {
                    Fmatrix& M0 = Bones[S->matrix0].mRenderTransform;
                    M0.transform_tiny(D->P, S->P);
                    M0.transform_dir(D->N, S->N);
                }
                D->u = S->u;
                D->v = S->v;
            }
        };

        auto skin2w_neon = [&](TestRenderVertex* D, TestVertBoned2W* S, u32 vCount, TestBone* Bones) {
            for (u32 i = 0; i < vCount; ++i, ++S, ++D) {
                const float32x4_t inP = {S->P.x, S->P.y, S->P.z, 0.f};
                const float32x4_t inN = {S->N.x, S->N.y, S->N.z, 0.f};
                float32x4_t outP, outN;
                if (S->matrix1 != S->matrix0) {
                    float32x4_t P0, N0, P1, N1;
                    skin_transform_tiny_dir_neon(P0, N0, Bones[S->matrix0].mRenderTransform, inP, inN);
                    skin_transform_tiny_dir_neon(P1, N1, Bones[S->matrix1].mRenderTransform, inP, inN);
                    const float32x4_t w = vdupq_n_f32(S->w);
                    outP = vfmaq_f32(P0, vsubq_f32(P1, P0), w);
                    outN = vfmaq_f32(N0, vsubq_f32(N1, N0), w);
                } else {
                    skin_transform_tiny_dir_neon(outP, outN, Bones[S->matrix0].mRenderTransform, inP, inN);
                }
                store_dest_vert_neon(D, outP, outN, S->u, S->v);
            }
        };

        auto skin4w_scalar = [](TestRenderVertex* D, TestVertBoned4W* S, u32 vCount, TestBone* Bones) {
            Fvector P[4], N[4];
            for (u32 i = 0; i < vCount; ++i, ++S, ++D) {
                for (int k = 0; k < 4; ++k) {
                    Fmatrix& M = Bones[S->m[k]].mRenderTransform;
                    M.transform_tiny(P[k], S->P);
                    M.transform_dir(N[k], S->N);
                }
                const float w0 = S->w[0];
                const float w1 = S->w[1];
                const float w2 = S->w[2];
                const float w3 = 1.0f - w0 - w1 - w2;

                D->P.x = P[0].x * w0 + P[1].x * w1 + P[2].x * w2 + P[3].x * w3;
                D->P.y = P[0].y * w0 + P[1].y * w1 + P[2].y * w2 + P[3].y * w3;
                D->P.z = P[0].z * w0 + P[1].z * w1 + P[2].z * w2 + P[3].z * w3;

                D->N.x = N[0].x * w0 + N[1].x * w1 + N[2].x * w2 + N[3].x * w3;
                D->N.y = N[0].y * w0 + N[1].y * w1 + N[2].y * w2 + N[3].y * w3;
                D->N.z = N[0].z * w0 + N[1].z * w1 + N[2].z * w2 + N[3].z * w3;
                D->u = S->u;
                D->v = S->v;
            }
        };

        auto skin4w_neon = [&](TestRenderVertex* D, TestVertBoned4W* S, u32 vCount, TestBone* Bones) {
            for (u32 i = 0; i < vCount; ++i, ++S, ++D) {
                const float32x4_t inP = {S->P.x, S->P.y, S->P.z, 0.f};
                const float32x4_t inN = {S->N.x, S->N.y, S->N.z, 0.f};

                float32x4_t P0, N0, P1, N1, P2, N2, P3, N3;
                skin_transform_tiny_dir_neon(P0, N0, Bones[S->m[0]].mRenderTransform, inP, inN);
                skin_transform_tiny_dir_neon(P1, N1, Bones[S->m[1]].mRenderTransform, inP, inN);
                skin_transform_tiny_dir_neon(P2, N2, Bones[S->m[2]].mRenderTransform, inP, inN);
                skin_transform_tiny_dir_neon(P3, N3, Bones[S->m[3]].mRenderTransform, inP, inN);

                const float w0 = S->w[0];
                const float w1 = S->w[1];
                const float w2 = S->w[2];
                const float w3 = 1.0f - w0 - w1 - w2;

                float32x4_t outP = vmulq_n_f32(P0, w0);
                outP = vfmaq_n_f32(outP, P1, w1);
                outP = vfmaq_n_f32(outP, P2, w2);
                outP = vfmaq_n_f32(outP, P3, w3);

                float32x4_t outN = vmulq_n_f32(N0, w0);
                outN = vfmaq_n_f32(outN, N1, w1);
                outN = vfmaq_n_f32(outN, N2, w2);
                outN = vfmaq_n_f32(outN, N3, w3);

                store_dest_vert_neon(D, outP, outN, S->u, S->v);
            }
        };

        // Test 1W
        std::vector<TestVertBoned1W> s1w(N_VERTS);
        for (unsigned i = 0; i < N_VERTS; ++i) {
            s1w[i].P.set(pos_dist(rng), pos_dist(rng), pos_dist(rng));
            s1w[i].N.set(elem_dist(rng), elem_dist(rng), elem_dist(rng));
            s1w[i].u = 0.5f; s1w[i].v = 0.5f;
            s1w[i].matrix = bone_picker(rng);
        }
        std::vector<TestRenderVertex> d1w_scalar(N_VERTS), d1w_neon(N_VERTS);
        skin1w_scalar(d1w_scalar.data(), s1w.data(), N_VERTS, bones.data());
        skin1w_neon(d1w_neon.data(), s1w.data(), N_VERTS, bones.data());

        int skin1w_failures = 0;
        for (unsigned i = 0; i < N_VERTS; ++i) {
            float p_diff = std::fabs(d1w_scalar[i].P.x - d1w_neon[i].P.x) +
                           std::fabs(d1w_scalar[i].P.y - d1w_neon[i].P.y) +
                           std::fabs(d1w_scalar[i].P.z - d1w_neon[i].P.z);
            float n_diff = std::fabs(d1w_scalar[i].N.x - d1w_neon[i].N.x) +
                           std::fabs(d1w_scalar[i].N.y - d1w_neon[i].N.y) +
                           std::fabs(d1w_scalar[i].N.z - d1w_neon[i].N.z);
            if (p_diff > 1e-3f || n_diff > 1e-3f)
                ++skin1w_failures;
        }

        // Test 2W
        std::vector<TestVertBoned2W> s2w(N_VERTS);
        for (unsigned i = 0; i < N_VERTS; ++i) {
            s2w[i].P.set(pos_dist(rng), pos_dist(rng), pos_dist(rng));
            s2w[i].N.set(elem_dist(rng), elem_dist(rng), elem_dist(rng));
            s2w[i].u = 0.5f; s2w[i].v = 0.5f;
            s2w[i].matrix0 = (u16)bone_picker(rng);
            s2w[i].matrix1 = (u16)bone_picker(rng);
            s2w[i].w = weight_dist(rng);
        }
        std::vector<TestRenderVertex> d2w_scalar(N_VERTS), d2w_neon(N_VERTS);
        skin2w_scalar(d2w_scalar.data(), s2w.data(), N_VERTS, bones.data());
        skin2w_neon(d2w_neon.data(), s2w.data(), N_VERTS, bones.data());

        int skin2w_failures = 0;
        for (unsigned i = 0; i < N_VERTS; ++i) {
            float p_diff = std::fabs(d2w_scalar[i].P.x - d2w_neon[i].P.x) +
                           std::fabs(d2w_scalar[i].P.y - d2w_neon[i].P.y) +
                           std::fabs(d2w_scalar[i].P.z - d2w_neon[i].P.z);
            float n_diff = std::fabs(d2w_scalar[i].N.x - d2w_neon[i].N.x) +
                           std::fabs(d2w_scalar[i].N.y - d2w_neon[i].N.y) +
                           std::fabs(d2w_scalar[i].N.z - d2w_neon[i].N.z);
            if (p_diff > 1e-3f || n_diff > 1e-3f)
                ++skin2w_failures;
        }

        // Test 4W
        std::vector<TestVertBoned4W> s4w(N_VERTS);
        for (unsigned i = 0; i < N_VERTS; ++i) {
            s4w[i].P.set(pos_dist(rng), pos_dist(rng), pos_dist(rng));
            s4w[i].N.set(elem_dist(rng), elem_dist(rng), elem_dist(rng));
            s4w[i].u = 0.5f; s4w[i].v = 0.5f;
            for (int k = 0; k < 4; ++k)
                s4w[i].m[k] = (u16)bone_picker(rng);
            s4w[i].w[0] = 0.3f;
            s4w[i].w[1] = 0.3f;
            s4w[i].w[2] = 0.2f;
        }
        std::vector<TestRenderVertex> d4w_scalar(N_VERTS), d4w_neon(N_VERTS);
        skin4w_scalar(d4w_scalar.data(), s4w.data(), N_VERTS, bones.data());
        skin4w_neon(d4w_neon.data(), s4w.data(), N_VERTS, bones.data());

        int skin4w_failures = 0;
        for (unsigned i = 0; i < N_VERTS; ++i) {
            float p_diff = std::fabs(d4w_scalar[i].P.x - d4w_neon[i].P.x) +
                           std::fabs(d4w_scalar[i].P.y - d4w_neon[i].P.y) +
                           std::fabs(d4w_scalar[i].P.z - d4w_neon[i].P.z);
            float n_diff = std::fabs(d4w_scalar[i].N.x - d4w_neon[i].N.x) +
                           std::fabs(d4w_scalar[i].N.y - d4w_neon[i].N.y) +
                           std::fabs(d4w_scalar[i].N.z - d4w_neon[i].N.z);
            if (p_diff > 1e-3f || n_diff > 1e-3f)
                ++skin4w_failures;
        }

        std::printf("  Parity: 1W=%d failures, 2W=%d failures, 4W=%d failures (each %u verts)\n",
                    skin1w_failures, skin2w_failures, skin4w_failures, N_VERTS);
        failures += skin1w_failures + skin2w_failures + skin4w_failures;

        // Benchmark 1W
        const int BENCH_LOOPS = 200;
        double t_1w_scalar = measure_time([&] {
            skin1w_scalar(d1w_scalar.data(), s1w.data(), N_VERTS, bones.data());
        }, 5, BENCH_LOOPS);
        double t_1w_neon = measure_time([&] {
            skin1w_neon(d1w_neon.data(), s1w.data(), N_VERTS, bones.data());
        }, 5, BENCH_LOOPS);

        // Benchmark 2W
        double t_2w_scalar = measure_time([&] {
            skin2w_scalar(d2w_scalar.data(), s2w.data(), N_VERTS, bones.data());
        }, 5, BENCH_LOOPS);
        double t_2w_neon = measure_time([&] {
            skin2w_neon(d2w_neon.data(), s2w.data(), N_VERTS, bones.data());
        }, 5, BENCH_LOOPS);

        // Benchmark 4W
        double t_4w_scalar = measure_time([&] {
            skin4w_scalar(d4w_scalar.data(), s4w.data(), N_VERTS, bones.data());
        }, 5, BENCH_LOOPS);
        double t_4w_neon = measure_time([&] {
            skin4w_neon(d4w_neon.data(), s4w.data(), N_VERTS, bones.data());
        }, 5, BENCH_LOOPS);

        double total_verts = (double)N_VERTS * BENCH_LOOPS;
        std::printf("  Skin 1W: Scalar=%.2f ms (%.2f M/s) | NEON=%.2f ms (%.2f M/s) -> \033[1;32m%.2fx speedup\033[0m\n",
                    t_1w_scalar, (total_verts / (t_1w_scalar / 1000.0)) / 1e6,
                    t_1w_neon, (total_verts / (t_1w_neon / 1000.0)) / 1e6,
                    t_1w_scalar / t_1w_neon);

        std::printf("  Skin 2W: Scalar=%.2f ms (%.2f M/s) | NEON=%.2f ms (%.2f M/s) -> \033[1;32m%.2fx speedup\033[0m\n",
                    t_2w_scalar, (total_verts / (t_2w_scalar / 1000.0)) / 1e6,
                    t_2w_neon, (total_verts / (t_2w_neon / 1000.0)) / 1e6,
                    t_2w_scalar / t_2w_neon);

        std::printf("  Skin 4W: Scalar=%.2f ms (%.2f M/s) | NEON=%.2f ms (%.2f M/s) -> \033[1;32m%.2fx speedup\033[0m\n\n",
                    t_4w_scalar, (total_verts / (t_4w_scalar / 1000.0)) / 1e6,
                    t_4w_neon, (total_verts / (t_4w_neon / 1000.0)) / 1e6,
                    t_4w_scalar / t_4w_neon);
    }

    // ------------------------------------------------------------------------
    // Test 6: Ray-Triangle Möller-Trumbore & BVH Box Direct Evaluation (xrCDB)
    // ------------------------------------------------------------------------
    {
        std::printf("[6] Ray-Triangle Möller-Trumbore & BVH Direct Box (xrCDB)\n");
        const unsigned N_CASES = 100000;
        std::mt19937 rng(42);
        std::uniform_real_distribution<float> pos_dist(-50.f, 50.f);

        struct Case {
            Fvector p0, p1, p2;
            Fvector pos, dir;
            bool bCull;
        };
        std::vector<Case> cases(N_CASES);
        for (unsigned i = 0; i < N_CASES; ++i) {
            cases[i].p0.set(pos_dist(rng), pos_dist(rng), pos_dist(rng));
            cases[i].p1.set(pos_dist(rng), pos_dist(rng), pos_dist(rng));
            cases[i].p2.set(pos_dist(rng), pos_dist(rng), pos_dist(rng));
            cases[i].pos.set(pos_dist(rng), pos_dist(rng), pos_dist(rng));
            Fvector d;
            d.set(pos_dist(rng), pos_dist(rng), pos_dist(rng));
            float len = d.magnitude();
            if (len > 1e-6f) d.mul(1.f / len);
            cases[i].dir = d;
            cases[i].bCull = (i % 2 == 0);
        }

        std::vector<RayNeonTest> neon_rays(N_CASES);
        for (unsigned i = 0; i < N_CASES; ++i)
            neon_rays[i].init(cases[i].pos, cases[i].dir);

        int tri_failures = 0;
        int hits_count = 0;
        for (unsigned i = 0; i < N_CASES; ++i) {
            float u_s, v_s, r_s;
            bool hit_s = tri_scalar(cases[i].pos, cases[i].dir, cases[i].p0, cases[i].p1, cases[i].p2, u_s, v_s, r_s, cases[i].bCull);

            float32x4_t v_p0 = { cases[i].p0.x, cases[i].p0.y, cases[i].p0.z, 0.f };
            float32x4_t v_p1 = { cases[i].p1.x, cases[i].p1.y, cases[i].p1.z, 0.f };
            float32x4_t v_p2 = { cases[i].p2.x, cases[i].p2.y, cases[i].p2.z, 0.f };
            float u_n, v_n, r_n;
            bool hit_n = tri_neon(neon_rays[i], v_p0, v_p1, v_p2, u_n, v_n, r_n, cases[i].bCull);

            if (hit_s != hit_n) {
                ++tri_failures;
            } else if (hit_s) {
                ++hits_count;
                if (std::abs(u_s - u_n) > 1e-3f || std::abs(v_s - v_n) > 1e-3f || std::abs(r_s - r_n) > 1e-2f)
                    ++tri_failures;
            }
        }
        std::printf("  Parity: %d failures across %u random cases (%d hits)\n", tri_failures, N_CASES, hits_count);
        failures += tri_failures;

        // Benchmark Ray-Triangle
        const int BENCH_LOOPS = 20;
        double t_tri_scalar = measure_time([&] {
            unsigned h = 0;
            for (unsigned i = 0; i < N_CASES; ++i) {
                float u, v, r;
                if (tri_scalar(cases[i].pos, cases[i].dir, cases[i].p0, cases[i].p1, cases[i].p2, u, v, r, cases[i].bCull))
                    h++;
            }
            asm volatile("" : "+r"(h));
        }, 3, BENCH_LOOPS);

        double t_tri_neon = measure_time([&] {
            unsigned h = 0;
            for (unsigned i = 0; i < N_CASES; ++i) {
                float32x4_t v_p0 = { cases[i].p0.x, cases[i].p0.y, cases[i].p0.z, 0.f };
                float32x4_t v_p1 = { cases[i].p1.x, cases[i].p1.y, cases[i].p1.z, 0.f };
                float32x4_t v_p2 = { cases[i].p2.x, cases[i].p2.y, cases[i].p2.z, 0.f };
                float u, v, r;
                if (tri_neon(neon_rays[i], v_p0, v_p1, v_p2, u, v, r, cases[i].bCull))
                    h++;
            }
            asm volatile("" : "+r"(h));
        }, 3, BENCH_LOOPS);

        double total_tris = (double)N_CASES * BENCH_LOOPS;
        std::printf("  Ray-Tri: Scalar=%.2f ms (%.2f M/s) | NEON=%.2f ms (%.2f M/s) -> \033[1;32m%.2fx speedup\033[0m\n",
                    t_tri_scalar, (total_tris / (t_tri_scalar / 1000.0)) / 1e6,
                    t_tri_neon, (total_tris / (t_tri_neon / 1000.0)) / 1e6,
                    t_tri_scalar / t_tri_neon);

        // Benchmark BVH Box direct register passing vs stack spill
        std::vector<Fvector> centers(N_CASES), extents(N_CASES);
        for (unsigned i = 0; i < N_CASES; ++i) {
            centers[i].set(pos_dist(rng), pos_dist(rng), pos_dist(rng));
            extents[i].set(std::abs(pos_dist(rng)) * 0.1f + 0.1f,
                           std::abs(pos_dist(rng)) * 0.1f + 0.1f,
                           std::abs(pos_dist(rng)) * 0.1f + 0.1f);
        }
        ray_t test_ray;
        test_ray.pos.set(0.f, 0.f, -20.f); test_ray.pos.pad = 0.f;
        test_ray.fwd_dir.set(0.f, 0.f, 1.f); test_ray.fwd_dir.pad = 0.f;
        test_ray.inv_dir.set(1e9f, 1e9f, 1.f); test_ray.inv_dir.pad = 0.f;

        const int BOX_LOOPS = 50;
        double t_box_spill = measure_time([&] {
            unsigned h = 0;
            for (unsigned i = 0; i < N_CASES; ++i) {
                float d;
                if (box_stack_spill(test_ray, centers[i], extents[i], d)) h++;
            }
            asm volatile("" : "+r"(h));
        }, 5, BOX_LOOPS);

        double t_box_vector = measure_time([&] {
            unsigned h = 0;
            for (unsigned i = 0; i < N_CASES; ++i) {
                float d;
                if (box_direct_vector(test_ray, centers[i], extents[i], d)) h++;
            }
            asm volatile("" : "+r"(h));
        }, 5, BOX_LOOPS);

        double total_boxes = (double)N_CASES * BOX_LOOPS;
        std::printf("  BVH Box: Spill=%.2f ms (%.2f M/s) | Direct Vector=%.2f ms (%.2f M/s) -> \033[1;32m%.2fx speedup\033[0m\n\n",
                    t_box_spill, (total_boxes / (t_box_spill / 1000.0)) / 1e6,
                    t_box_vector, (total_boxes / (t_box_vector / 1000.0)) / 1e6,
                    t_box_spill / t_box_vector);
    }

    // ------------------------------------------------------------------------
    // Test 7: Core Matrix & Quaternion Extensions (xrCore)
    // ------------------------------------------------------------------------
    {
        std::printf("[7] Matrix Transpose/Transform & Quaternion Slerp/Normalize (xrCore)\n");
        const unsigned N_CASES = 100000;
        std::mt19937 rng(20261102);
        std::uniform_real_distribution<float> fdist(-10.f, 10.f);
        std::uniform_real_distribution<float> tdist(0.f, 1.f);

        std::vector<Fmatrix> mats(N_CASES);
        std::vector<Fvector4> v4s(N_CASES);
        std::vector<Fvector> v3s(N_CASES);
        std::vector<Fquaternion> q0s(N_CASES), q1s(N_CASES);
        std::vector<float> tms(N_CASES);

        for (unsigned i = 0; i < N_CASES; ++i) {
            for (int r = 0; r < 4; ++r) {
                for (int c = 0; c < 4; ++c) {
                    mats[i].m[r][c] = fdist(rng);
                }
            }
            v4s[i].set(fdist(rng), fdist(rng), fdist(rng), fdist(rng));
            v3s[i].set(fdist(rng), fdist(rng), fdist(rng));
            q0s[i].set(fdist(rng), fdist(rng), fdist(rng), fdist(rng));
            q0s[i].normalize();
            q1s[i].set(fdist(rng), fdist(rng), fdist(rng), fdist(rng));
            q1s[i].normalize();
            tms[i] = tdist(rng);
        }

        // 1. Matrix Transpose Parity
        unsigned transpose_mismatches = 0;
        for (unsigned i = 0; i < N_CASES; ++i) {
            Fmatrix m_scalar;
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 4; ++c)
                    m_scalar.m[r][c] = mats[i].m[c][r];

            Fmatrix m_neon = mats[i];
            m_neon.transpose();

            for (int r = 0; r < 4; ++r) {
                for (int c = 0; c < 4; ++c) {
                    if (m_neon.m[r][c] != m_scalar.m[r][c]) {
                        transpose_mismatches++;
                        break;
                    }
                }
            }
        }
        if (transpose_mismatches > 0) {
            failures += transpose_mismatches;
            std::fprintf(stderr, "  Matrix transpose mismatches: %u\n", transpose_mismatches);
        }

        // 2. Transform Parity: Fvector4 x Fmatrix
        unsigned transform4_mismatches = 0;
        for (unsigned i = 0; i < N_CASES; ++i) {
            const Fmatrix& m = mats[i];
            const Fvector4& v = v4s[i];
            Fvector4 res_scalar;
            res_scalar.w = v.x * m._14 + v.y * m._24 + v.z * m._34 + v.w * m._44;
            res_scalar.x = v.x * m._11 + v.y * m._21 + v.z * m._31 + v.w * m._41;
            res_scalar.y = v.x * m._12 + v.y * m._22 + v.z * m._32 + v.w * m._42;
            res_scalar.z = v.x * m._13 + v.y * m._23 + v.z * m._33 + v.w * m._43;

            Fvector4 res_neon;
            m.transform(res_neon, v);

            const float tol = 1e-4f;
            if (std::abs(res_scalar.x - res_neon.x) > tol ||
                std::abs(res_scalar.y - res_neon.y) > tol ||
                std::abs(res_scalar.z - res_neon.z) > tol ||
                std::abs(res_scalar.w - res_neon.w) > tol) {
                transform4_mismatches++;
            }
        }
        if (transform4_mismatches > 0) {
            failures += transform4_mismatches;
            std::fprintf(stderr, "  Transform4 mismatches: %u\n", transform4_mismatches);
        }

        // 3. Quaternion Normalize Parity
        const float QZERO_TOL = 0.00001f;
        unsigned norm_mismatches = 0;
        for (unsigned i = 0; i < N_CASES; ++i) {
            Fquaternion q_scalar = q0s[i];
            float mag = q_scalar.w * q_scalar.w + q_scalar.x * q_scalar.x + q_scalar.y * q_scalar.y + q_scalar.z * q_scalar.z;
            float m = std::sqrt(mag);
            if (!((m < QZERO_TOL) && (m > -QZERO_TOL))) {
                float iw = 1.0f / m;
                q_scalar.w *= iw; q_scalar.x *= iw; q_scalar.y *= iw; q_scalar.z *= iw;
            }

            Fquaternion q_neon = q0s[i];
            q_neon.normalize();

            const float tol = 1e-5f;
            if (std::abs(q_scalar.x - q_neon.x) > tol ||
                std::abs(q_scalar.y - q_neon.y) > tol ||
                std::abs(q_scalar.z - q_neon.z) > tol ||
                std::abs(q_scalar.w - q_neon.w) > tol) {
                norm_mismatches++;
            }
        }
        if (norm_mismatches > 0) {
            failures += norm_mismatches;
            std::fprintf(stderr, "  Quaternion normalize mismatches: %u\n", norm_mismatches);
        }

        // 4. Quaternion Slerp Parity
        unsigned slerp_mismatches = 0;
        for (unsigned i = 0; i < N_CASES; ++i) {
            const Fquaternion& Q0 = q0s[i];
            const Fquaternion& Q1 = q1s[i];
            float tm = tms[i];

            // Scalar reference
            float cosom = (Q0.w * Q1.w) + (Q0.x * Q1.x) + (Q0.y * Q1.y) + (Q0.z * Q1.z);
            float sign = 1.f;
            if (cosom < 0) { cosom = -cosom; sign = -1.f; }
            float Scale0, Scale1;
            if ((1.0f - cosom) > EPS) {
                float x = cosom;
                const float c1 = 0.892399f, c3 = 1.693204f, c5 = -3.853735f, c7 = 2.838933f;
                const float x2 = x * x;
                const float d = x * (c1 + x2 * (c3 + x2 * (c5 + x2 * c7)));
                float omega = PI_DIV_2 - d;
                float i_sinom = 1.f / std::sin(omega);
                float t_omega = tm * omega;
                Scale0 = std::sin(omega - t_omega) * i_sinom;
                Scale1 = std::sin(t_omega) * i_sinom;
            } else {
                Scale0 = 1.0f - tm;
                Scale1 = tm;
            }
            Scale1 *= sign;
            Fquaternion q_scalar;
            q_scalar.x = Scale0 * Q0.x + Scale1 * Q1.x;
            q_scalar.y = Scale0 * Q0.y + Scale1 * Q1.y;
            q_scalar.z = Scale0 * Q0.z + Scale1 * Q1.z;
            q_scalar.w = Scale0 * Q0.w + Scale1 * Q1.w;

            Fquaternion q_neon;
            q_neon.slerp(Q0, Q1, tm);

            const float tol = 1e-4f;
            if (std::abs(q_scalar.x - q_neon.x) > tol ||
                std::abs(q_scalar.y - q_neon.y) > tol ||
                std::abs(q_scalar.z - q_neon.z) > tol ||
                std::abs(q_scalar.w - q_neon.w) > tol) {
                slerp_mismatches++;
            }
        }
        if (slerp_mismatches > 0) {
            failures += slerp_mismatches;
            std::fprintf(stderr, "  Quaternion slerp mismatches: %u\n", slerp_mismatches);
        }

        std::printf("  Parity: %u cases, transpose_err=%u, transform4_err=%u, norm_err=%u, slerp_err=%u, failures=%d\n",
                    N_CASES, transpose_mismatches, transform4_mismatches, norm_mismatches, slerp_mismatches, failures);

        // Throughput Benchmarks
        const int BENCH_LOOPS = 25;
        // Benchmark Matrix Transpose: Scalar vs NEON (In-place self-transpose)
        std::vector<Fmatrix> m_tr_scalar = mats, m_tr_neon = mats;
        double t_tr_scalar = measure_time([&] {
            for (unsigned i = 0; i < N_CASES; ++i) {
                Fmatrix a = m_tr_scalar[i];
                for (int r = 0; r < 4; ++r)
                    for (int c = 0; c < 4; ++c)
                        m_tr_scalar[i].m[r][c] = a.m[c][r];
            }
        }, 2, BENCH_LOOPS);

        double t_tr_neon = measure_time([&] {
            for (unsigned i = 0; i < N_CASES; ++i) {
                m_tr_neon[i].transpose();
            }
        }, 2, BENCH_LOOPS);

        double total_tr = (double)N_CASES * BENCH_LOOPS;
        std::printf("  Matrix In-Place Transpose: Scalar=%.2f ms (%.2f M/s) | NEON=%.2f ms (%.2f M/s) -> \033[1;32m%.2fx speedup\033[0m\n",
                    t_tr_scalar, (total_tr / (t_tr_scalar / 1000.0)) / 1e6,
                    t_tr_neon, (total_tr / (t_tr_neon / 1000.0)) / 1e6,
                    t_tr_scalar / t_tr_neon);

        // Benchmark Matrix Transform4: Scalar vs NEON
        std::vector<Fvector4> out_v4_scalar(N_CASES), out_v4_neon(N_CASES);
        double t_tf_scalar = measure_time([&] {
            for (unsigned i = 0; i < N_CASES; ++i) {
                const Fmatrix& m = mats[i];
                const Fvector4& v = v4s[i];
                out_v4_scalar[i].w = v.x * m._14 + v.y * m._24 + v.z * m._34 + v.w * m._44;
                out_v4_scalar[i].x = v.x * m._11 + v.y * m._21 + v.z * m._31 + v.w * m._41;
                out_v4_scalar[i].y = v.x * m._12 + v.y * m._22 + v.z * m._32 + v.w * m._42;
                out_v4_scalar[i].z = v.x * m._13 + v.y * m._23 + v.z * m._33 + v.w * m._43;
            }
        }, 2, BENCH_LOOPS);

        double t_tf_neon = measure_time([&] {
            for (unsigned i = 0; i < N_CASES; ++i) {
                mats[i].transform(out_v4_neon[i], v4s[i]);
            }
        }, 2, BENCH_LOOPS);

        double total_tf = (double)N_CASES * BENCH_LOOPS;
        std::printf("  Matrix Transform4: Scalar=%.2f ms (%.2f M/s) | NEON=%.2f ms (%.2f M/s) -> \033[1;32m%.2fx speedup\033[0m\n",
                    t_tf_scalar, (total_tf / (t_tf_scalar / 1000.0)) / 1e6,
                    t_tf_neon, (total_tf / (t_tf_neon / 1000.0)) / 1e6,
                    t_tf_scalar / t_tf_neon);

        // Benchmark Quaternion Add: Scalar vs NEON
        std::vector<Fquaternion> out_add_scalar(N_CASES), out_add_neon(N_CASES);
        double t_add_scalar = measure_time([&] {
            for (unsigned i = 0; i < N_CASES; ++i) {
                out_add_scalar[i].x = q0s[i].x + q1s[i].x;
                out_add_scalar[i].y = q0s[i].y + q1s[i].y;
                out_add_scalar[i].z = q0s[i].z + q1s[i].z;
                out_add_scalar[i].w = q0s[i].w + q1s[i].w;
            }
        }, 2, BENCH_LOOPS);

        double t_add_neon = measure_time([&] {
            for (unsigned i = 0; i < N_CASES; ++i) {
                out_add_neon[i].add(q0s[i], q1s[i]);
            }
        }, 2, BENCH_LOOPS);

        double total_add = (double)N_CASES * BENCH_LOOPS;
        std::printf("  Quaternion Add: Scalar=%.2f ms (%.2f M/s) | NEON=%.2f ms (%.2f M/s) -> \033[1;32m%.2fx speedup\033[0m\n\n",
                    t_add_scalar, (total_add / (t_add_scalar / 1000.0)) / 1e6,
                    t_add_neon, (total_add / (t_add_neon / 1000.0)) / 1e6,
                    t_add_scalar / t_add_neon);
    }

    // ------------------------------------------------------------------------
    // Test 8: Software Occlusion Depth Downsampler (occRasterizer)
    // ------------------------------------------------------------------------
    {
        std::printf("[8] Occlusion Depth Pyramid Downsampling (occRasterizer)\n");
        const unsigned N_GRIDS = 10000;
        std::mt19937 rng(20261102);
        std::uniform_int_distribution<s32> dist_depth(-0x40000000, 0x40000000);

        std::vector<s32> src64(64 * 64);
        std::vector<s32> dest32_scalar(32 * 32), dest32_neon(32 * 32);
        std::vector<s32> dest16_scalar(16 * 16), dest16_neon(16 * 16);
        std::vector<s32> dest8_scalar(8 * 8), dest8_neon(8 * 8);

        int suite_failures = 0;
        for (unsigned g = 0; g < N_GRIDS; ++g)
        {
            for (int i = 0; i < 64 * 64; ++i)
                src64[i] = dist_depth(rng);

            // Level 0 -> Level 1 (64x64 -> 32x32)
            propagade_depth_scalar(dest32_scalar.data(), src64.data(), 32);
            propagade_depth_neon(dest32_neon.data(), src64.data(), 32);

            for (int i = 0; i < 32 * 32; ++i)
            {
                if (dest32_scalar[i] != dest32_neon[i])
                {
                    ++suite_failures;
                    if (suite_failures <= 5)
                        std::fprintf(stderr, "  Mismatch at 32x32 grid #%u [%d]: scalar=%d, neon=%d\n",
                                     g, i, dest32_scalar[i], dest32_neon[i]);
                    break;
                }
            }

            // Level 1 -> Level 2 (32x32 -> 16x16)
            propagade_depth_scalar(dest16_scalar.data(), dest32_scalar.data(), 16);
            propagade_depth_neon(dest16_neon.data(), dest32_neon.data(), 16);

            for (int i = 0; i < 16 * 16; ++i)
            {
                if (dest16_scalar[i] != dest16_neon[i])
                {
                    ++suite_failures;
                    if (suite_failures <= 5)
                        std::fprintf(stderr, "  Mismatch at 16x16 grid #%u [%d]: scalar=%d, neon=%d\n",
                                     g, i, dest16_scalar[i], dest16_neon[i]);
                    break;
                }
            }

            // Level 2 -> Level 3 (16x16 -> 8x8)
            propagade_depth_scalar(dest8_scalar.data(), dest16_scalar.data(), 8);
            propagade_depth_neon(dest8_neon.data(), dest16_neon.data(), 8);

            for (int i = 0; i < 8 * 8; ++i)
            {
                if (dest8_scalar[i] != dest8_neon[i])
                {
                    ++suite_failures;
                    if (suite_failures <= 5)
                        std::fprintf(stderr, "  Mismatch at 8x8 grid #%u [%d]: scalar=%d, neon=%d\n",
                                     g, i, dest8_scalar[i], dest8_neon[i]);
                    break;
                }
            }
        }
        failures += suite_failures;
        std::printf("  Parity: %u full pyramids (64->32->16->8), failures=%d\n", N_GRIDS, suite_failures);

        const int BENCH_PYRAMIDS = 20000;
        double t_scalar = measure_time([&] {
            for (int p = 0; p < BENCH_PYRAMIDS; ++p)
            {
                propagade_depth_scalar(dest32_scalar.data(), src64.data(), 32);
                propagade_depth_scalar(dest16_scalar.data(), dest32_scalar.data(), 16);
                propagade_depth_scalar(dest8_scalar.data(), dest16_scalar.data(), 8);
            }
        }, 10, 50);

        double t_neon = measure_time([&] {
            for (int p = 0; p < BENCH_PYRAMIDS; ++p)
            {
                propagade_depth_neon(dest32_neon.data(), src64.data(), 32);
                propagade_depth_neon(dest16_neon.data(), dest32_neon.data(), 16);
                propagade_depth_neon(dest8_neon.data(), dest16_neon.data(), 8);
            }
        }, 10, 50);

        double total_pixels = (double)BENCH_PYRAMIDS * 50 * 1344.0;
        std::printf("  Depth Pyramid Downsample: Scalar=%.2f ms (%.2f MPix/s) | NEON=%.2f ms (%.2f MPix/s) -> \033[1;32m%.2fx speedup\033[0m\n\n",
                    t_scalar, (total_pixels / (t_scalar / 1000.0)) / 1e6,
                    t_neon, (total_pixels / (t_neon / 1000.0)) / 1e6,
                    t_scalar / t_neon);
    }

    std::printf("=== Summary: All test suites completed with %d failures ===\n", failures);
    std::fflush(stdout);
    std::quick_exit(failures ? 1 : 0);
}
