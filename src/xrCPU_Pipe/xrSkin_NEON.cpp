#include "stdafx.h"
#pragma hdrstop

#include <arm_neon.h>

#ifdef _EDITOR
#include "skeletonX.h"
#include "skeletoncustom.h"
#endif

namespace
{

inline void skin_transform_tiny_dir(float32x4_t& outP, float32x4_t& outN,
                                    const Fmatrix& M,
                                    const float32x4_t inP, const float32x4_t inN)
{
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
}

inline void store_dest_vert(vertRender* D, const float32x4_t P, const float32x4_t N, float u, float v)
{
    const float32x4_t v0 = {vgetq_lane_f32(P, 0), vgetq_lane_f32(P, 1), vgetq_lane_f32(P, 2), vgetq_lane_f32(N, 0)};
    const float32x4_t v1 = {vgetq_lane_f32(N, 1), vgetq_lane_f32(N, 2), u, v};
    vst1q_f32((float*)D, v0);
    vst1q_f32((float*)D + 4, v1);
}

} // namespace

void __stdcall xrSkin1W_NEON(vertRender* D,
                             vertBoned1W* S,
                             u32 vCount,
                             CBoneInstance* Bones)
{
    vertBoned1W* end = S + vCount;
    u32 last_matrix = 0xFFFFFFFF;
    float32x4_t m0 = {}, m1 = {}, m2 = {}, m3 = {};

    for (; S != end; ++S, ++D)
    {
        __builtin_prefetch(S + 4, 0, 0);

        if (S->matrix != last_matrix)
        {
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

        store_dest_vert(D, outP, outN, S->u, S->v);
    }
}

void __stdcall xrSkin2W_NEON(vertRender* D,
                             vertBoned2W* S,
                             u32 vCount,
                             CBoneInstance* Bones)
{
    vertBoned2W* end = S + vCount;

    for (; S != end; ++S, ++D)
    {
        __builtin_prefetch(S + 4, 0, 0);

        const float32x4_t inP = {S->P.x, S->P.y, S->P.z, 0.f};
        const float32x4_t inN = {S->N.x, S->N.y, S->N.z, 0.f};

        float32x4_t outP, outN;

        if (S->matrix1 != S->matrix0)
        {
            float32x4_t P0, N0, P1, N1;
            skin_transform_tiny_dir(P0, N0, Bones[S->matrix0].mRenderTransform, inP, inN);
            skin_transform_tiny_dir(P1, N1, Bones[S->matrix1].mRenderTransform, inP, inN);

            const float32x4_t w = vdupq_n_f32(S->w);
            outP = vfmaq_f32(P0, vsubq_f32(P1, P0), w);
            outN = vfmaq_f32(N0, vsubq_f32(N1, N0), w);
        }
        else
        {
            skin_transform_tiny_dir(outP, outN, Bones[S->matrix0].mRenderTransform, inP, inN);
        }

        store_dest_vert(D, outP, outN, S->u, S->v);
    }
}

void __stdcall xrSkin3W_NEON(vertRender* D,
                             vertBoned3W* S,
                             u32 vCount,
                             CBoneInstance* Bones)
{
    vertBoned3W* end = S + vCount;

    for (; S != end; ++S, ++D)
    {
        __builtin_prefetch(S + 4, 0, 0);

        const float32x4_t inP = {S->P.x, S->P.y, S->P.z, 0.f};
        const float32x4_t inN = {S->N.x, S->N.y, S->N.z, 0.f};

        float32x4_t P0, N0, P1, N1, P2, N2;
        skin_transform_tiny_dir(P0, N0, Bones[S->m[0]].mRenderTransform, inP, inN);
        skin_transform_tiny_dir(P1, N1, Bones[S->m[1]].mRenderTransform, inP, inN);
        skin_transform_tiny_dir(P2, N2, Bones[S->m[2]].mRenderTransform, inP, inN);

        const float w0 = S->w[0];
        const float w1 = S->w[1];
        const float w2 = 1.0f - w0 - w1;

        float32x4_t outP = vmulq_n_f32(P0, w0);
        outP = vfmaq_n_f32(outP, P1, w1);
        outP = vfmaq_n_f32(outP, P2, w2);

        float32x4_t outN = vmulq_n_f32(N0, w0);
        outN = vfmaq_n_f32(outN, N1, w1);
        outN = vfmaq_n_f32(outN, N2, w2);

        store_dest_vert(D, outP, outN, S->u, S->v);
    }
}

void __stdcall xrSkin4W_NEON(vertRender* D,
                             vertBoned4W* S,
                             u32 vCount,
                             CBoneInstance* Bones)
{
    vertBoned4W* end = S + vCount;

    for (; S != end; ++S, ++D)
    {
        __builtin_prefetch(S + 4, 0, 0);

        const float32x4_t inP = {S->P.x, S->P.y, S->P.z, 0.f};
        const float32x4_t inN = {S->N.x, S->N.y, S->N.z, 0.f};

        float32x4_t P0, N0, P1, N1, P2, N2, P3, N3;
        skin_transform_tiny_dir(P0, N0, Bones[S->m[0]].mRenderTransform, inP, inN);
        skin_transform_tiny_dir(P1, N1, Bones[S->m[1]].mRenderTransform, inP, inN);
        skin_transform_tiny_dir(P2, N2, Bones[S->m[2]].mRenderTransform, inP, inN);
        skin_transform_tiny_dir(P3, N3, Bones[S->m[3]].mRenderTransform, inP, inN);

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

        store_dest_vert(D, outP, outN, S->u, S->v);
    }
}
