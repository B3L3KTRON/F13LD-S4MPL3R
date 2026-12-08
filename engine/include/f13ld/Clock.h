#pragma once

#include "Rng.h"

#include <cstdint>

namespace f13ld
{

/** A clock tick inside the current audio block. */
struct ClockEvent
{
    int offset = 0;        // sample offset in the block
    int clock = -1;        // clock index
    std::int64_t step = 0; // absolute step number
};

/** A rhythmic source in the field. Players near it are triggered on its hits.
    Division follows note values: 2 = half, 4 = quarter, 8 = eighth, 16, 32. */
class Clock
{
public:
    void activate (std::uint64_t seed) noexcept;
    void deactivate() noexcept { active = false; }
    bool isActive() const noexcept { return active; }

    void setDivision (int newDivision) noexcept;
    void setEuclid (int steps, int hits, int rotation) noexcept;
    void setProbability (double p) noexcept;

    int getDivision() const noexcept { return division; }

    /** Length of one step in quarter-note beats. */
    double stepBeats() const noexcept { return 4.0 / static_cast<double> (division); }

    /** Appends the ticks that fall in [beatStart, beatStart + beatSpan) to `out`.
        Euclidean gaps and probability are applied here. Returns the new event count.
        Real-time safe. */
    int collectEvents (int clockIndex, double beatStart, double beatSpan, double samplesPerBeat,
                       int blockSize, ClockEvent* out, int count, int capacity) noexcept;

private:
    bool active = false;
    int division = 8;
    int steps = 1, hits = 1, rotation = 0;
    double probability = 1.0;
    std::int64_t lastStep = -1;
    Rng rng;
};

} // namespace f13ld
