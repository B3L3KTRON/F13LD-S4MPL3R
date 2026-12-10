#pragma once

#include "Rng.h"

#include <cstdint>

namespace f13ld
{

/** A trigger inside the current audio block, from a clock or a sweep. */
struct ClockEvent
{
    int offset = 0;         // sample offset in the block
    int clock = -1;         // clock index: triggers every player on that clock
    std::int64_t step = 0;  // absolute step number
    int player = -1;        // >= 0: triggers only this player (sweeps)
    double gateBeats = 0.0; // > 0: the player falls silent after this long
    double speed = 1.0;     // per-step pitch lock (playback rate multiplier)
    double gain = 1.0;      // per-step level lock
};

/** One step of a step-ring pattern, with its parameter locks. */
struct Step
{
    bool on = false;
    int probability = 100; // percent
    double semitones = 0.0; // -12..+12
    double level = 1.0;     // 0..1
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

    static constexpr int maxSteps = 32;

    /** Step-ring mode: a pattern of steps with locks replaces the Euclidean pattern. */
    void setStepMode (bool enabled, int stepCount) noexcept;
    void setStep (int index, const Step& step) noexcept;
    bool isStepMode() const noexcept { return stepMode; }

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
    bool stepMode = false;
    int stepCount = 16;
    Step pattern[maxSteps] {};
    Rng rng;
};

} // namespace f13ld
