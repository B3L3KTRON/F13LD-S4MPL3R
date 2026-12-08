#include "f13ld/Clock.h"
#include "f13ld/Euclid.h"

#include <algorithm>
#include <cmath>

namespace f13ld
{

void Clock::activate (std::uint64_t seed) noexcept
{
    active = true;
    lastStep = -1;
    rng.reseed (seed);
}

void Clock::setDivision (int newDivision) noexcept
{
    switch (newDivision)
    {
        case 2: case 4: case 8: case 16: case 32:
            division = newDivision;
            break;
        default:
            break;
    }

    lastStep = -1;
}

void Clock::setEuclid (int newSteps, int newHits, int newRotation) noexcept
{
    steps = std::clamp (newSteps, 1, 64);
    hits = std::clamp (newHits, 0, steps);
    rotation = newRotation;
}

void Clock::setProbability (double p) noexcept
{
    probability = std::clamp (p, 0.0, 1.0);
}

int Clock::collectEvents (int clockIndex, double beatStart, double beatSpan, double samplesPerBeat,
                          int blockSize, ClockEvent* out, int count, int capacity) noexcept
{
    if (! active || beatSpan <= 0.0)
        return count;

    const double len = stepBeats();

    // First step boundary at or after beatStart. A tiny epsilon keeps a
    // boundary that lands exactly on the block start in this block.
    auto step = static_cast<std::int64_t> (std::ceil (beatStart / len - 1e-9));

    for (;; ++step)
    {
        const double boundary = static_cast<double> (step) * len;

        if (boundary >= beatStart + beatSpan)
            break;

        if (step <= lastStep)
            continue; // already fired in an earlier block

        lastStep = step;

        auto offset = static_cast<int> (std::llround ((boundary - beatStart) * samplesPerBeat));
        offset = std::clamp (offset, 0, blockSize - 1);

        if (! euclidHit (static_cast<int> (step % steps), steps, hits, rotation))
            continue;

        if (probability < 1.0 && ! rng.chance (probability))
            continue;

        if (count < capacity)
            out[count++] = { offset, clockIndex, step };
    }

    return count;
}

} // namespace f13ld
