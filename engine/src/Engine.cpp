#include "f13ld/Engine.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace f13ld
{

Engine::Engine()
{
    for (auto& p : playerPeaks)
        p.store (0.0f, std::memory_order_relaxed);

    prepare (48000.0, 512);
}

void Engine::prepare (double newSampleRate, int /*maxBlockSize*/)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    smoothCoeff = std::exp (-1.0 / (0.02 * sampleRate));

    for (auto& p : players)
        p.prepare (sampleRate);
}

bool Engine::post (const Command& command) noexcept
{
    if (! queue.push (command))
        return false;

    ++posted;
    return true;
}

void Engine::applyCommand (const Command& c) noexcept
{
    const bool playerOk = c.index >= 0 && c.index < maxPlayers;
    const bool clockOk = c.index >= 0 && c.index < maxClocks;
    auto& player = players[static_cast<std::size_t> (playerOk ? c.index : 0)];
    auto& clock = clocks[static_cast<std::size_t> (clockOk ? c.index : 0)];

    switch (c.type)
    {
        case CommandType::setPlaying:
            playing = c.a != 0;
            if (! playing)
                for (auto& p : players)
                    p.setClock (-1); // everything fades out
            break;

        case CommandType::setTempo:      bpm = std::clamp (c.value, 20.0, 400.0); break;
        case CommandType::setMasterGain: masterGain = std::clamp (c.value, 0.0, 4.0); break;
        case CommandType::setSeed:       break; // reserved for the v3 seed system

        case CommandType::poolSetSlot:
            if (c.index >= 0 && c.index < maxPoolSlots)
            {
                const auto slot = static_cast<std::size_t> (c.index);
                const SampleData* previous = poolSlots[slot];

                if (previous != nullptr && previous != c.sample)
                    for (auto& p : players)
                        p.forgetSample (previous);

                poolSlots[slot] = c.sample;
                poolCount = std::max (poolCount, c.index + 1);
            }
            break;

        case CommandType::playerActivate:   if (playerOk) player.activate (c.seed); break;
        case CommandType::playerDeactivate: if (playerOk) player.deactivate(); break;

        case CommandType::playerSetSample:
            if (playerOk)
            {
                const SampleData* s = (c.a >= 0 && c.a < maxPoolSlots) ? poolSlots[static_cast<std::size_t> (c.a)] : nullptr;
                player.setSample (s, c.a);
            }
            break;

        case CommandType::playerSetClock:             if (playerOk) player.setClock (c.a); break;
        case CommandType::playerSetPan:               if (playerOk) player.setPan (c.value); break;
        case CommandType::playerSetGain:              if (playerOk) player.setGain (c.value); break;
        case CommandType::playerSetSpeed:             if (playerOk) player.setSpeed (c.value); break;
        case CommandType::playerSetChangeProbability: if (playerOk) player.setChangeProbability (c.value); break;
        case CommandType::playerSetLoopMax:           if (playerOk) player.setLoopMaxSeconds (c.value); break;
        case CommandType::playerSetDrift:             if (playerOk) player.setDrift (c.value); break;

        case CommandType::clockActivate:
            if (clockOk)
            {
                clock.activate (c.seed);
                clock.setDivision (c.a != 0 ? c.a : 8);
            }
            break;

        case CommandType::clockDeactivate:
            if (clockOk)
            {
                clock.deactivate();
                for (auto& p : players)
                    if (p.getClock() == c.index)
                        p.setClock (-1);
            }
            break;

        case CommandType::clockSetDivision:    if (clockOk) clock.setDivision (c.a); break;
        case CommandType::clockSetEuclid:      if (clockOk) clock.setEuclid (c.a, c.b, c.c); break;
        case CommandType::clockSetProbability: if (clockOk) clock.setProbability (c.value); break;
    }
}

void Engine::renderSegment (float* outL, float* outR, int start, int n) noexcept
{
    if (n <= 0)
        return;

    for (auto& p : players)
        p.render (outL, outR, start, n);
}

void Engine::process (float* outL, float* outR, int numSamples) noexcept
{
    if (numSamples <= 0)
        return;

    std::uint64_t applied = 0;
    Command c;

    while (queue.pop (c))
    {
        applyCommand (c);
        ++applied;
    }

    std::memset (outL, 0, sizeof (float) * static_cast<std::size_t> (numSamples));
    std::memset (outR, 0, sizeof (float) * static_cast<std::size_t> (numSamples));

    // 1. Collect every clock tick in this block, with its exact sample offset.
    const double samplesPerBeat = sampleRate * 60.0 / bpm;
    const double beatSpan = static_cast<double> (numSamples) / samplesPerBeat;
    int eventCount = 0;

    if (playing)
        for (int i = 0; i < maxClocks; ++i)
            eventCount = clocks[static_cast<std::size_t> (i)].collectEvents (i, beat, beatSpan, samplesPerBeat, numSamples,
                                                                              events.data(), eventCount, maxEventsPerBlock);

    // Insertion sort: stable, in place, never allocates (std::stable_sort may).
    for (int i = 1; i < eventCount; ++i)
    {
        const auto ev = events[static_cast<std::size_t> (i)];
        int j = i - 1;

        while (j >= 0 && events[static_cast<std::size_t> (j)].offset > ev.offset)
        {
            events[static_cast<std::size_t> (j + 1)] = events[static_cast<std::size_t> (j)];
            --j;
        }

        events[static_cast<std::size_t> (j + 1)] = ev;
    }

    // 2. Render in segments split at each tick, so triggers are sample-accurate.
    const PoolView pool { poolSlots.data(), poolCount };
    int pos = 0;

    for (int e = 0; e < eventCount; ++e)
    {
        const auto& ev = events[static_cast<std::size_t> (e)];
        renderSegment (outL, outR, pos, ev.offset - pos);
        pos = ev.offset;

        for (auto& p : players)
            if (p.isActive() && p.getClock() == ev.clock)
                p.trigger (pool);
    }

    renderSegment (outL, outR, pos, numSamples - pos);

    // 3. Master gain and soft limiter (ceiling -1 dBFS, no hard clipping).
    float peak = 0.0f;

    for (int k = 0; k < numSamples; ++k)
    {
        masterGainSmoothed = masterGain + (masterGainSmoothed - masterGain) * smoothCoeff;
        const auto g = static_cast<float> (masterGainSmoothed);

        outL[k] = ceiling * std::tanh (outL[k] * g / ceiling);
        outR[k] = ceiling * std::tanh (outR[k] * g / ceiling);
        peak = std::max (peak, std::max (std::abs (outL[k]), std::abs (outR[k])));
    }

    // 4. Advance time and publish meters.
    if (playing)
        beat += beatSpan;

    for (std::size_t i = 0; i < players.size(); ++i)
        playerPeaks[i].store (players[i].takePeak(), std::memory_order_relaxed);

    masterPeakValue.store (peak, std::memory_order_relaxed);
    beatPos.store (beat, std::memory_order_relaxed);
    playingFlag.store (playing, std::memory_order_relaxed);

    // Published last: after this, the message thread may free samples that
    // were removed before these commands.
    processed.fetch_add (applied, std::memory_order_release);
}

} // namespace f13ld
