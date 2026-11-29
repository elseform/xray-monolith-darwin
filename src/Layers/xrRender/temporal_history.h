#pragma once
#include <cstdint>

namespace xr_temporal
{
constexpr unsigned invalid_frame = ~0u;
enum Reset : unsigned
{
    Created = 1u, Settings = 2u, Level = 4u, Precache = 8u, Camera = 16u,
    Skipped = 32u, Failed = 64u, Plan = 128u, InvalidTransforms = 256u
};

// Main render thread only. Submission records eligibility; finish publishes
// acceptance after motion, late composition and frame-generation consumers.
struct History
{
    unsigned reasons = Created, jitterIndex = 0, acceptedFrame = invalid_frame;
    unsigned candidateFrame = invalid_frame;
    bool submitted = false;
    bool pending() const { return reasons != 0; }
    void reset(unsigned reason) { reasons |= reason; }
    bool begin(unsigned frame, bool secondary)
    {
        if (secondary) return false;
        candidateFrame = frame;
        submitted = false;
        return true;
    }
    void submission(bool success) { submitted = success; if (!success) reset(Failed); }
    bool finish(bool secondary)
    {
        if (secondary) return false;
        if (!submitted) { reset(Skipped); return false; }
        acceptedFrame = candidateFrame;
        ++jitterIndex;
        reasons = 0;
        submitted = false;
        return true;
    }
};

// Lazy promotion keeps each object's staged matrices alive through the entire
// frame without retaining object pointers in the history owner. A failed render
// can replace the candidate, but cannot replace the last accepted transforms.
struct ObjectCursor
{
    unsigned candidateFrame = invalid_frame;
    bool valid = false;
    bool promote(unsigned accepted) const
    { return valid && accepted != invalid_frame && candidateFrame == accepted; }
    void stage(unsigned frame) { candidateFrame = frame; valid = true; }
};

template<class Matrix> struct Transforms
{
    ObjectCursor cursor;
    Matrix accepted, candidate;
    unsigned acceptedFrame = invalid_frame;
    void stage(const Matrix& current, unsigned frame, const History& history)
    {
        if (cursor.valid && cursor.candidateFrame == frame) return;
        if (cursor.promote(history.acceptedFrame))
        { accepted = candidate; acceptedFrame = history.acceptedFrame; }
        candidate = current;
        cursor.stage(frame);
    }
    bool use_current(const History& history) const
    { return history.pending() || acceptedFrame == invalid_frame || acceptedFrame != history.acceptedFrame; }
    const Matrix& previous(const Matrix& current, const History& history) const
    { return use_current(history) ? current : accepted; }
};
}
