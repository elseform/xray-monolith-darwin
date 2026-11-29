#include "stdafx.h"

#ifdef __APPLE__
#include "PHAiCollisionStats.h"
#include "PHObject.h"
#include "PHCharacter.h"

#include <atomic>

namespace ph_ai_collision_stats
{
namespace
{
std::atomic<u32> counters[counter_count];

u32 take(Counter counter)
{
    return counters[counter].exchange(0, std::memory_order_relaxed);
}
} // namespace

void add_counter(Counter counter)
{
    counters[counter].fetch_add(1, std::memory_order_relaxed);
}

PairKind pair_kind(CPHObject* obj1, CPHObject* obj2)
{
    const bool char1 = obj1->CastType() == CPHObject::tpCharacter;
    const bool char2 = obj2->CastType() == CPHObject::tpCharacter;
    if (!char1 && !char2)
        return pair_other;
    if (!char1 || !char2)
        return pair_character;
    CPHCharacter* c1 = smart_cast<CPHCharacter*>(obj1);
    CPHCharacter* c2 = smart_cast<CPHCharacter*>(obj2);
    if (c1 && c2 && c1->CastAICharacter() && c2->CastAICharacter())
        return pair_ai;
    return pair_character;
}

void report_and_reset()
{
    u32 v[counter_count];
    for (int i = 0; i < counter_count; ++i)
        v[i] = take(Counter(i));

    Msg("* [AIDiag] physics pairs: near=%u skip_no_island=%u skip_inactive_island=%u skip_cannot_merge=%u "
        "no_contacts=%u contacts=%u island_chain_fallback=%u",
        v[near_total], v[near_skip_no_island], v[near_skip_inactive_island], v[near_skip_cannot_merge],
        v[near_no_contacts], v[near_contacts], v[island_chain_fallback]);
    Msg("* [AIDiag] character pairs: query=%u skip_not_dirty=%u skip_collision_disabled=%u skip_validator=%u "
        "near=%u skip_no_island=%u skip_inactive_island=%u skip_cannot_merge=%u no_contacts=%u contacts=%u",
        v[char_query_pairs], v[char_skip_not_dirty], v[char_skip_collision_disabled], v[char_skip_validator],
        v[char_near], v[char_skip_no_island], v[char_skip_inactive_island], v[char_skip_cannot_merge],
        v[char_no_contacts], v[char_contacts]);
    Msg("* [AIDiag] AI-AI pairs: near=%u skip_inactive_island=%u skip_cannot_merge=%u no_contacts=%u contacts=%u",
        v[ai_near], v[ai_skip_inactive_island], v[ai_skip_cannot_merge], v[ai_no_contacts], v[ai_contacts]);
}
} // namespace ph_ai_collision_stats
#endif
