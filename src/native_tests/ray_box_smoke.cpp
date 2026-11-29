// Darwin ray/AABB test (xrCDB/sse_intersect.h isect_sse and _box_sse on ARM64) against a double-precision slab
// reference: random boxes and rays, axis-parallel rays, origins inside boxes and signed-zero directions. Every ray
// cast in the game (rain, ray_pick, physics queries) uses this test to walk the collision tree.
#include "sse_intersect.h"
// Exercise the internal production collider directly, including poisoned padding before _init.
#include "../xrCDB/xrCDB_ray.cpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <random>

namespace
{
int failures = 0;

void check_production_ray()
{
    Fvector vertices[3] = {{0.f, 0.f, 5.f}, {0.f, 1.f, 5.f}, {1.f, 0.f, 5.f}};
    CDB::TRI triangle{};
    triangle.verts[0] = 0; triangle.verts[1] = 1; triangle.verts[2] = 2;
    CDB::COLLIDER results;
    const Fvector center = {0.5f, 0.5f, 5.f}, extents = {0.5f, 0.5f, 0.1f};
    const float poisons[] = {std::numeric_limits<float>::quiet_NaN(),
                            std::numeric_limits<float>::infinity(),
                            -std::numeric_limits<float>::infinity()};
    for (float poison : poisons)
    for (bool simd : {false, true})
    for (bool cull : {false, true})
    {
        cform_ray_collider collider(simd, cull, false, false);
        auto init = [&](const Fvector& origin, const Fvector& direction, float range)
        {
            collider.ray.pos.pad = collider.ray.fwd_dir.pad = collider.ray.inv_dir.pad = poison;
            collider._init(&results, vertices, &triangle, origin, direction, range);
            results.r_clear();
            if (collider.ray.pos.pad != 0.f || collider.ray.fwd_dir.pad != 0.f || collider.ray.inv_dir.pad != 0.f)
                ++failures;
        };
        init({0.25f, 0.25f, 0.f}, {0.f, 0.f, 1.f}, 10.f);
        float u, v, range;
        if (!collider._tri(triangle.verts, u, v, range) || !std::isfinite(u) || !std::isfinite(v) ||
            !std::isfinite(range) || std::fabs(u - 0.25f) > 1e-6f || std::fabs(v - 0.25f) > 1e-6f ||
            std::fabs(range - 5.f) > 1e-6f)
            ++failures;
        float distance;
        Fvector coord;
        if (simd ? !collider._box_sse(center, extents, distance) : !collider._box_fpu(center, extents, coord))
            ++failures;
        collider._prim(0);
        if (results.r_count() != 1) ++failures;

        // Preserve barycentric rejection, front/back culling and positive/range limits.
        init({0.75f, 0.75f, 0.f}, {0.f, 0.f, 1.f}, 10.f);
        collider._prim(0);
        if (results.r_count() != 0) ++failures;
        init({0.25f, 0.25f, 10.f}, {0.f, 0.f, -1.f}, 10.f);
        collider._prim(0);
        if (results.r_count() != (cull ? 0 : 1)) ++failures;
        init({0.25f, 0.25f, 0.f}, {0.f, 0.f, 1.f}, 4.f);
        collider._prim(0);
        if (results.r_count() != 0) ++failures;
        init({0.25f, 0.25f, 5.f}, {0.f, 0.f, 1.f}, 10.f);
        collider._prim(0);
        if (results.r_count() != 0) ++failures;
    }
    std::printf("production ray padding/culling/range: %d failures\n", failures);
}

void fail(const char* what, const aabb_t& box, const ray_t& ray, BOOL got, float got_dist, bool want, double want_dist)
{
    if (++failures > 20)
        return;
    std::fprintf(stderr,
                 "FAIL %s: box min(%g %g %g) max(%g %g %g) pos(%g %g %g) dir(%g %g %g) got %d/%g want %d/%g\n", what,
                 box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z, ray.pos.x, ray.pos.y, ray.pos.z,
                 ray.fwd_dir.x, ray.fwd_dir.y, ray.fwd_dir.z, got, got_dist, want, want_dist);
}

// Ray as xrCDB's cform_ray_collider::_init builds it for the SSE path: inv_dir = 1/D, infinite on a zero axis.
ray_t make_ray(float px, float py, float pz, float dx, float dy, float dz)
{
    ray_t ray{};
    ray.pos.set(px, py, pz);
    ray.fwd_dir.set(dx, dy, dz);
    ray.inv_dir.set(1.f / dx, 1.f / dy, 1.f / dz);
    return ray;
}

aabb_t make_box(float x0, float y0, float z0, float x1, float y1, float z1)
{
    aabb_t box{};
    box.min.set(x0, y0, z0);
    box.max.set(x1, y1, z1);
    return box;
}

// Reference slab test in double precision. `margin` is how far the decision is from flipping (in ray-parameter
// units); random cases closer than the float tolerance are skipped because either answer is acceptable there.
bool reference(const aabb_t& box, const ray_t& ray, double& near_out, double& margin)
{
    double near_t = -std::numeric_limits<double>::infinity();
    double far_t = std::numeric_limits<double>::infinity();
    margin = std::numeric_limits<double>::infinity();
    for (int axis = 0; axis != 3; ++axis)
    {
        const double p = ray.pos[axis], d = ray.fwd_dir[axis], lo = box.min[axis], hi = box.max[axis];
        if (d == 0.0)
        {
            if (p < lo || p > hi)
            {
                near_out = 0.0;
                margin = std::min(std::fabs(p - lo), std::fabs(p - hi));
                return false;
            }
            margin = std::min(margin, std::min(p - lo, hi - p));
            continue;
        }
        const double a = (lo - p) / d, b = (hi - p) / d;
        near_t = std::max(near_t, std::min(a, b));
        far_t = std::min(far_t, std::max(a, b));
    }
    near_out = near_t;
    margin = std::min(margin, std::min(std::fabs(far_t), std::fabs(far_t - near_t)));
    return far_t >= 0.0 && far_t >= near_t;
}

void check(const char* what, const aabb_t& box, const ray_t& ray, bool exact)
{
    double want_dist = 0.0, margin = 0.0;
    const bool want = reference(box, ray, want_dist, margin);
    float got_dist = 0.f;
    const BOOL got = isect_sse(box, ray, got_dist);
    if (!exact && margin < 1e-3)
        return;
    if (!!got != want)
    {
        fail(what, box, ray, got, got_dist, want, want_dist);
        return;
    }
    if (want && std::isfinite(want_dist) && std::fabs(got_dist - want_dist) > 1e-3 * (1.0 + std::fabs(want_dist)))
        fail("distance", box, ray, got, got_dist, want, want_dist);
}
} // namespace

int main()
{
    check_production_ray();
    // Fixed cases: hits, misses, origin inside (negative near), boxes behind the ray, axis-parallel rays inside,
    // outside and exactly on a face, and signed-zero directions.
    const aabb_t unit = make_box(-1, -1, -1, 1, 1, 1);
    check("hit +x", unit, make_ray(-5, 0, 0, 1, 0, 0), true);
    check("miss offset", unit, make_ray(-5, 2, 0, 1, 0, 0), true);
    check("behind", unit, make_ray(5, 0, 0, 1, 0, 0), true);
    check("inside", unit, make_ray(0, 0, 0, 0, 1, 0), true);
    check("parallel on face", unit, make_ray(-5, 1, 0, 1, 0, 0), true);
    check("parallel on edge", unit, make_ray(-5, 1, 1, 1, 0, 0), true);
    check("parallel just outside", unit, make_ray(-5, 1.0001f, 0, 1, 0, 0), true);
    check("negative zero dir", unit, make_ray(-5, 0, 0, 1, -0.f, -0.f), true);
    check("negative zero outside", unit, make_ray(-5, 2, 0, 1, -0.f, 0), true);
    check("diagonal", unit, make_ray(-3, -3, -3, 0.57735f, 0.57735f, 0.57735f), true);
    check("thin wall", make_box(0, -1, -1, 0.005f, 1, 1), make_ray(-5, 0, 0, 1, 0, 0), true);
    check("thin floor", make_box(-1, 0, -1, 1, 0.002f, 1), make_ray(0, 5, 0, 0, -1, 0), true);
    check("rain down",make_box(-10, 0, -10, 10, 3, 10), make_ray(0.5f, 50, 0.5f, 0, -1, 0), true);
    check("rain beside roof", make_box(-10, 0, -10, 10, 3, 10), make_ray(10.5f, 50, 0.5f, 0, -1, 0), true);

    // _box_sse(center, radius) builds a box of half-size 2*radius, like the FPU path and the Windows SSE path.
    {
        ray_t ray = make_ray(-10, 1.9f, 0, 1, 0, 0);
        float dist = 0.f;
        Fvector center;
        center.set(0, 0, 0);
        if (!_box_sse(ray, center, 1.f, dist) || std::fabs(dist - 8.f) > 1e-4f)
        {
            ++failures;
            std::fprintf(stderr, "FAIL radius box: hit %g\n", dist);
        }
    }

    // Random boxes and rays, including axis-aligned directions and origins inside boxes.
    std::mt19937 rng(20261023);
    std::uniform_real_distribution<float> coord(-200.f, 200.f), size(0.01f, 50.f), unit_dir(-1.f, 1.f);
    std::uniform_int_distribution<int> pick(0, 9);
    unsigned hits = 0;
    const unsigned cases = 2000000;
    for (unsigned i = 0; i != cases; ++i)
    {
        const float cx = coord(rng), cy = coord(rng), cz = coord(rng);
        const float ex = size(rng), ey = size(rng), ez = size(rng);
        const aabb_t box = make_box(cx - ex, cy - ey, cz - ez, cx + ex, cy + ey, cz + ez);
        float dx = unit_dir(rng), dy = unit_dir(rng), dz = unit_dir(rng);
        const int mode = pick(rng);
        if (mode == 0)
            dy = dz = 0.f;
        else if (mode == 1)
            dx = dz = 0.f;
        else if (mode == 2)
            dx = dy = 0.f;
        else if (mode == 3)
            dx = 0.f;
        float px = coord(rng), py = coord(rng), pz = coord(rng);
        if (mode == 4)
            px = cx, py = cy, pz = cz; // origin inside the box
        else if (mode == 5)
        {
            // Aim at a point inside the box so hits are common.
            dx = cx + ex * unit_dir(rng) - px;
            dy = cy + ey * unit_dir(rng) - py;
            dz = cz + ez * unit_dir(rng) - pz;
        }
        const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (len == 0.f)
            continue;
        const ray_t ray = make_ray(px, py, pz, dx / len, dy / len, dz / len);
        float d = 0.f;
        hits += isect_sse(box, ray, d) ? 1 : 0;
        check("random", box, ray, false);
    }

    if (failures)
    {
        std::fprintf(stderr, "ray box smoke: %d failures\n", failures);
        return 1;
    }
    std::printf("ray box smoke ok (%u random cases, %u hits)\n", cases, hits);
    return 0;
}
