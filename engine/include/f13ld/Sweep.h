#pragma once

#include "Clock.h"

#include <array>

namespace f13ld
{

/** A radar sweep: a line turns around its centre in time with the tempo
    and triggers every player it passes. Where a player sits around the
    sweep decides when it plays: angles become time.

    Angles run 0..1, clockwise from 12 o'clock. The message thread sends
    the angle of each player in reach; the sweep itself keeps no state
    besides its settings, so its position always follows the beat. */
class Sweep
{
public:
    static constexpr int maxTargets = 64;

    void activate() noexcept { active = true; targetCount = 0; }
    void deactivate() noexcept { active = false; targetCount = 0; }
    bool isActive() const noexcept { return active; }

    /** beatsPerTurn: one full turn (or one swing out and back, for a pendulum). */
    void setParams (double beatsPerTurn, bool pendulum, bool clockwise, double gateBeats) noexcept;
    void setTarget (int slot, int player, double angle) noexcept;
    void setTargetCount (int count) noexcept;

    /** Position of the line (0..1) at a beat. */
    double positionAt (double beat) const noexcept;

    /** Appends a trigger for every target the line crosses in
        [beatStart, beatStart + beatSpan). Real-time safe. */
    int collectEvents (double beatStart, double beatSpan, double samplesPerBeat, int blockSize,
                       ClockEvent* out, int count, int capacity) const noexcept;

    double getBeatsPerTurn() const noexcept { return turnBeats; }

private:
    struct Target
    {
        int player = -1;
        double angle = 0.0;
    };

    bool active = false;
    double turnBeats = 4.0;
    bool swing = false;
    bool cw = true;
    double gate = 1.0;

    std::array<Target, maxTargets> targets {};
    int targetCount = 0;
};

} // namespace f13ld
