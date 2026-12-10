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

void Clock::setStepMode (bool enabled, int count) noexcept
{
    stepMode = enabled;
    stepCount = std::clamp (count, 1, maxSteps);
}

void Clock::setStep (int index, const Step& step) noexcept
{
    if (index >= 0 && index < maxSteps)
    {
        auto& s = pattern[index];
        s = step;
        s.probability = std::clamp (s.probability, 0, 100);
        s.semitones = std::clamp (s.semitones, -24.0, 24.0);
        s.level = std::clamp (s.level, 0.0, 1.0);
    }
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

        ClockEvent ev;
        ev.offset = offset;
        ev.clock = clockIndex;
        ev.step = step;

        if (stepMode)
        {
            const auto& s = pattern[static_cast<std::size_t> (step % stepCount)];
            if (! s.on)
                continue;
            if (s.probability < 100 && ! rng.chance (s.probability / 100.0))
                continue;

            ev.speed = std::pow (2.0, s.semitones / 12.0);
            ev.gain = s.level;
        }
        else if (! euclidHit (static_cast<int> (step % steps), steps, hits, rotation))
        {
            continue;
        }

        if (probability < 1.0 && ! rng.chance (probability))
            continue;

        if (count < capacity)
            out[count++] = ev;
    }

    return count;
}

} // namespace f13ld
