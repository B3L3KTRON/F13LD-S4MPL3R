#include "f13ld/Sweep.h"

#include <algorithm>
#include <cmath>

namespace f13ld
{

void Sweep::setParams (double beatsPerTurn, bool pendulum, bool clockwise, double gateBeats) noexcept
{
    turnBeats = std::clamp (beatsPerTurn, 0.5, 128.0);
    swing = pendulum;
    cw = clockwise;
    gate = std::clamp (gateBeats, 0.0625, 64.0);
}

void Sweep::setTarget (int slot, int player, double angle) noexcept
{
    if (slot >= 0 && slot < maxTargets)
        targets[static_cast<std::size_t> (slot)] = { player, angle - std::floor (angle) };
}

void Sweep::setTargetCount (int count) noexcept
{
    targetCount = std::clamp (count, 0, maxTargets);
}

double Sweep::positionAt (double beat) const noexcept
{
    double p = 0.0;

    if (swing)
    {
        // Out and back over one turn: 0 -> 1 -> 0
        const double u = beat / turnBeats - std::floor (beat / turnBeats);
        p = u < 0.5 ? 2.0 * u : 2.0 - 2.0 * u;
    }
    else
    {
        p = beat / turnBeats - std::floor (beat / turnBeats);
    }

    return cw ? p : 1.0 - p;
}

int Sweep::collectEvents (double beatStart, double beatSpan, double samplesPerBeat, int blockSize,
                          ClockEvent* out, int count, int capacity) const noexcept
{
    if (! active || targetCount == 0 || beatSpan <= 0.0)
        return count;

    const double b0 = beatStart, b1 = beatStart + beatSpan;

    auto emit = [&] (int player, double beat)
    {
        if (count >= capacity)
            return;

        auto offset = static_cast<int> (std::llround ((beat - beatStart) * samplesPerBeat));
        ClockEvent ev;
        ev.offset = std::clamp (offset, 0, blockSize - 1);
        ev.player = player;
        ev.gateBeats = gate;
        out[count++] = ev;
    };

    for (int i = 0; i < targetCount; ++i)
    {
        const auto& t = targets[static_cast<std::size_t> (i)];
        // Counter-clockwise: mirror the angle, then everything runs as clockwise.
        const double a = cw ? t.angle : (t.angle == 0.0 ? 0.0 : 1.0 - t.angle);

        if (! swing)
        {
            // The line passes angle a at beats (a + m) * turnBeats. Half-open [b0, b1):
            // a target on a block edge fires exactly once.
            const double m = std::ceil (b0 / turnBeats - a);
            for (double x = (a + m) * turnBeats; x < b1; x += turnBeats)
                if (x >= b0)
                    emit (t.player, x);
        }
        else
        {
            // Half-swings of length h: even ones go 0 -> 1, odd ones 1 -> 0.
            const double h = turnBeats * 0.5;
            const auto first = static_cast<long long> (std::floor (b0 / h));
            const auto last = static_cast<long long> (std::floor (b1 / h));

            for (long long k = first; k <= last; ++k)
            {
                const bool outward = (k % 2 + 2) % 2 == 0;
                if (! outward && a == 0.0)
                    continue; // the turning point belongs to the outward half: fire once

                const double start = static_cast<double> (k) * h;
                const double x = start + (outward ? a : 1.0 - a) * h;
                if (x >= b0 && x < b1)
                    emit (t.player, x);
            }
        }
    }

    return count;
}

} // namespace f13ld
