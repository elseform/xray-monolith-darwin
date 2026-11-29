#pragma once

#ifdef __APPLE__
#include "../xrCore/DarwinEnv.h"

class CPHObject;

// DARWIN_DEBUG: counts how dynamic physics pairs get to contact creation, with
// character pairs (stalkers, mutants, actor) and AI-AI pairs split out, plus the
// Darwin island-chain fallbacks. The game reports and resets them periodically.
namespace ph_ai_collision_stats
{
enum Counter
{
    near_total,
    near_skip_no_island,
    near_skip_inactive_island,
    near_skip_cannot_merge,
    near_no_contacts,
    near_contacts,
    island_chain_fallback,
    char_query_pairs,
    char_skip_not_dirty,
    char_skip_collision_disabled,
    char_skip_validator,
    char_near,
    char_skip_no_island,
    char_skip_inactive_island,
    char_skip_cannot_merge,
    char_no_contacts,
    char_contacts,
    ai_near,
    ai_skip_inactive_island,
    ai_skip_cannot_merge,
    ai_no_contacts,
    ai_contacts,
    counter_count
};

enum PairKind
{
    pair_other,
    pair_character,
    pair_ai
};

inline bool enabled()
{
    static const bool value = darwin_env::debug();
    return value;
}

void add_counter(Counter counter);
PairKind pair_kind(CPHObject* obj1, CPHObject* obj2);
void report_and_reset();

inline void add(Counter counter)
{
    if (enabled())
        add_counter(counter);
}
} // namespace ph_ai_collision_stats
#endif
