#include "stdafx.h"

#ifdef __APPLE__
#include "ai_spacing_diag.h"
#include "CustomMonster.h"
#include "Level.h"
#include "../xrEngine/xr_object_list.h"
#include "../xrPhysics/PHAiCollisionStats.h"

#include <algorithm>

namespace ai_spacing_diag
{
namespace
{
constexpr u32 report_period_ms = 10000;
constexpr float overlap_distance = 0.35f;
constexpr float touch_distance = 0.7f;
constexpr float same_floor_height = 1.f;

struct VertexStats
{
    u32 calls = 0;
    u32 fell_back = 0;
    u32 short_moves = 0;
    float requested = 0.f;
    float achieved = 0.f;
};

VertexStats vertex_stats;
u32 next_report = 0;

struct ClosePair
{
    float distance;
    shared_str a;
    shared_str b;
};

void report_vertex_stats()
{
    if (!vertex_stats.calls)
    {
        Msg("* [AIDiag] vertex_in_direction: calls=0");
        return;
    }
    Msg("* [AIDiag] vertex_in_direction: calls=%u fell_back_to_start=%u under_half_distance=%u "
        "avg_requested=%.2f avg_achieved=%.2f",
        vertex_stats.calls, vertex_stats.fell_back, vertex_stats.short_moves,
        vertex_stats.requested / vertex_stats.calls, vertex_stats.achieved / vertex_stats.calls);
    vertex_stats = {};
}

void report_spacing()
{
    struct Entry
    {
        Fvector position;
        shared_str name;
    };
    xr_vector<Entry> entries;
    for (u32 i = 0, n = Level().Objects.o_count(); i < n; ++i)
    {
        CObject* object = Level().Objects.o_get_by_iterator(i);
        CCustomMonster* monster = object ? smart_cast<CCustomMonster*>(object) : nullptr;
        if (!monster || !monster->g_Alive() || monster->getDestroy())
            continue;
        entries.push_back({monster->Position(), monster->cName()});
    }

    u32 overlapping = 0;
    u32 touching = 0;
    xr_vector<ClosePair> closest;
    for (u32 i = 0; i < entries.size(); ++i)
    {
        for (u32 j = i + 1; j < entries.size(); ++j)
        {
            const Fvector& a = entries[i].position;
            const Fvector& b = entries[j].position;
            if (_abs(a.y - b.y) > same_floor_height)
                continue;
            const float distance = a.distance_to_xz(b);
            if (distance >= touch_distance)
                continue;
            ++touching;
            if (distance < overlap_distance)
                ++overlapping;
            closest.push_back({distance, entries[i].name, entries[j].name});
        }
    }
    std::sort(closest.begin(), closest.end(),
              [](const ClosePair& l, const ClosePair& r) { return l.distance < r.distance; });

    Msg("* [AIDiag] spacing: ai=%u pairs_under_%.0fcm=%u pairs_under_%.0fcm=%u", u32(entries.size()),
        overlap_distance * 100.f, overlapping, touch_distance * 100.f, touching);
    for (u32 i = 0; i < closest.size() && i < 5; ++i)
        Msg("* [AIDiag]   %.1fcm %s <-> %s", closest[i].distance * 100.f, closest[i].a.c_str(),
            closest[i].b.c_str());
}
} // namespace

void note_vertex_in_direction(float requested, float achieved, bool fell_back)
{
    if (!ph_ai_collision_stats::enabled())
        return;
    ++vertex_stats.calls;
    if (fell_back)
        ++vertex_stats.fell_back;
    if (achieved < requested * .5f)
        ++vertex_stats.short_moves;
    vertex_stats.requested += requested;
    vertex_stats.achieved += achieved;
}

void update()
{
    if (!ph_ai_collision_stats::enabled())
        return;
    const u32 now = Device.dwTimeGlobal;
    if (!next_report)
    {
        next_report = now + report_period_ms;
        Msg("* [AIDiag] AI spacing diagnostics on, reporting every %us", report_period_ms / 1000);
        return;
    }
    if (now < next_report)
        return;
    next_report = now + report_period_ms;

    ph_ai_collision_stats::report_and_reset();
    report_vertex_stats();
    report_spacing();
}
} // namespace ai_spacing_diag
#endif
