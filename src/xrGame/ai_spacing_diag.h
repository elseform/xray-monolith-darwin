#pragma once

#ifdef __APPLE__
// DARWIN_DEBUG: every 10 s, logs the physics pair counters, how far
// level.vertex_in_direction actually moved, and how closely online NPCs and
// mutants stand to each other.
namespace ai_spacing_diag
{
void note_vertex_in_direction(float requested, float achieved, bool fell_back);
void update();
} // namespace ai_spacing_diag
#endif
