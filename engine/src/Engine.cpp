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
    for (auto& m : fxMeters)
        m.store (0.0f, std::memory_order_relaxed);

    playerBuffers.assign (static_cast<std::size_t> (maxPlayers) * 2 * blockSize, 0.0f);
    prepare (48000.0, 512);
}

void Engine::prepare (double newSampleRate, int /*maxBlockSize*/)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    smoothCoeff = std::exp (-1.0 / (0.02 * sampleRate));

    for (auto& p : players)
        p.prepare (sampleRate);

    delay.prepare (sampleRate, 4.0);
    reverb.prepare (sampleRate);
}

float Engine::playerFx (int index, FxType type) const noexcept
{
    if (index < 0 || index >= maxPlayers)
        return 0.0f;
    return fxMeters[static_cast<std::size_t> (index * fxCount + static_cast<int> (type))].load (std::memory_order_relaxed);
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

        case CommandType::playerActivate:
            if (playerOk)
            {
                player.activate (c.seed);
                fx[static_cast<std::size_t> (c.index)].reset();
            }
            break;

        case CommandType::playerSetFx:
            if (playerOk && c.a >= 0 && c.a < fxCount)
            {
                const auto type = static_cast<FxType> (c.a);
                fx[static_cast<std::size_t> (c.index)].setTarget (type, c.value);
                if (type == FxType::reverse)
                    player.setReverse (c.value > 0.5);
            }
            break;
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

        case CommandType::clockSetStepMode: if (clockOk) clock.setStepMode (c.a != 0, c.b); break;

        case CommandType::clockSetStep:
            if (clockOk)
            {
                Step st;
                st.on = c.b != 0;
                st.probability = c.c;
                st.semitones = c.value;
                st.level = c.value2;
                clock.setStep (c.a, st);
            }
            break;

        case CommandType::sweepActivate:
        case CommandType::sweepDeactivate:
        case CommandType::sweepSetParams:
        case CommandType::sweepSetTarget:
        case CommandType::sweepSetTargetCount:
            if (c.index >= 0 && c.index < maxSweeps)
            {
                auto& sw = sweeps[static_cast<std::size_t> (c.index)];
                switch (c.type)
                {
                    case CommandType::sweepActivate:       sw.activate(); break;
                    case CommandType::sweepDeactivate:     sw.deactivate(); break;
                    case CommandType::sweepSetParams:      sw.setParams (c.value, c.a != 0, c.b != 0, c.value2); break;
                    case CommandType::sweepSetTarget:      sw.setTarget (c.a, c.b, c.value); break;
                    case CommandType::sweepSetTargetCount: sw.setTargetCount (c.a); break;
                    default: break;
                }
            }
            break;

        case CommandType::linkSet:
            if (c.index >= 0 && c.index < maxLinks && c.a >= 0 && c.a < maxPlayers && c.b >= 0 && c.b < maxPlayers && c.a != c.b)
                links[static_cast<std::size_t> (c.index)] = { true, c.a, c.b, static_cast<LinkType> (c.c) };
            break;

        case CommandType::linkClear:
            if (c.index >= 0 && c.index < maxLinks)
                links[static_cast<std::size_t> (c.index)] = {};
            break;
    }
}

void Engine::applyLinks (double blockSeconds) noexcept
{
    phaseError.fill (0.0);
    const double loopPull = 1.0 - std::exp (-blockSeconds / syncLoopSeconds);
    const double jumpChance = blockSeconds / jumpMeanSeconds;

    for (const auto& link : links)
    {
        if (! link.active)
            continue;

        auto& pa = players[static_cast<std::size_t> (link.a)];
        auto& pb = players[static_cast<std::size_t> (link.b)];

        if (! pa.isActive() || ! pb.isActive())
            continue;

        switch (link.type)
        {
            case LinkType::syncPosition:
            {
                // Gravitational pull: a slight rate bend, never a jump.
                const double a = pa.loopPhase(), b = pb.loopPhase();
                if (a < 0.0 || b < 0.0)
                    break;

                double err = b - a;
                if (err > 0.5)  err -= 1.0;
                if (err < -0.5) err += 1.0;

                phaseError[static_cast<std::size_t> (link.a)] += err;
                phaseError[static_cast<std::size_t> (link.b)] -= err;
                break;
            }

            case LinkType::syncLoop:
            {
                const double start = 0.5 * (pa.loopStartNorm() + pb.loopStartNorm());
                const double length = 0.5 * (pa.loopLengthNorm() + pb.loopLengthNorm());
                pa.pullLoopToward (start, length, loopPull);
                pb.pullLoopToward (start, length, loopPull);
                break;
            }

            case LinkType::jump:
            {
                if (! linkRng.chance (jumpChance))
                    break;

                const double a = pa.loopPhase(), b = pb.loopPhase();
                if (a >= 0.0 && b >= 0.0)
                {
                    pa.jumpToLoopPhase (b);
                    pb.jumpToLoopPhase (a);
                }
                break;
            }
        }
    }

    for (std::size_t i = 0; i < players.size(); ++i)
    {
        const double bend = std::clamp (phaseError[i] * syncPositionGain, -syncPositionMaxBend, syncPositionMaxBend);
        players[i].setRateBend (1.0 + bend);
    }
}

void Engine::renderSegment (int start, int n) noexcept
{
    if (n <= 0)
        return;

    for (std::size_t i = 0; i < players.size(); ++i)
        if (players[i].isActive())
            players[i].render (bufferL (i), bufferR (i), start, n);
}

void Engine::setExternalTransport (double beatAtBlockStart, double newBpm) noexcept
{
    externalPending = true;
    externalBeat = beatAtBlockStart;
    externalBpm = newBpm;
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

    if (externalPending)
    {
        externalPending = false;
        bpm = std::clamp (externalBpm, 20.0, 400.0);

        // Follow the external phase, but never step back by a hair: a tiny
        // backward correction would fire the same ticks again.
        const double diff = externalBeat - beat;
        if (diff > 0.0 || diff < -0.05)
            beat = externalBeat;
    }

    float peak = 0.0f;

    for (int offset = 0; offset < numSamples; offset += blockSize)
        processBlock (outL + offset, outR + offset, std::min (blockSize, numSamples - offset), peak);

    for (std::size_t i = 0; i < players.size(); ++i)
    {
        playerPeaks[i].store (players[i].takePeak(), std::memory_order_relaxed);
        for (int t = 0; t < fxCount; ++t)
            fxMeters[i * fxCount + static_cast<std::size_t> (t)].store (static_cast<float> (fx[i].amount (static_cast<FxType> (t))),
                                                                        std::memory_order_relaxed);
    }

    masterPeakValue.store (peak, std::memory_order_relaxed);
    beatPos.store (beat, std::memory_order_relaxed);
    playingFlag.store (playing, std::memory_order_relaxed);
    tempoValue.store (bpm, std::memory_order_relaxed);

    // Published last: after this, the message thread may free samples that
    // were removed before these commands.
    processed.fetch_add (applied, std::memory_order_release);
}

void Engine::processBlock (float* outL, float* outR, int numSamples, float& peak) noexcept
{
    std::fill_n (outL, numSamples, 0.0f);
    std::fill_n (outR, numSamples, 0.0f);

    // 1. Collect every clock tick in this block, with its exact sample offset.
    const double samplesPerBeat = sampleRate * 60.0 / bpm;
    const double beatSpan = static_cast<double> (numSamples) / samplesPerBeat;
    int eventCount = 0;

    if (playing)
    {
        for (int i = 0; i < maxClocks; ++i)
            eventCount = clocks[static_cast<std::size_t> (i)].collectEvents (i, beat, beatSpan, samplesPerBeat, numSamples,
                                                                              events.data(), eventCount, maxEventsPerBlock);

        for (auto& sw : sweeps)
            eventCount = sw.collectEvents (beat, beatSpan, samplesPerBeat, numSamples,
                                           events.data(), eventCount, maxEventsPerBlock);
    }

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

    applyLinks (static_cast<double> (numSamples) / sampleRate);

    // 2. Each active player renders into its own buffer, split at each tick
    //    so triggers are sample-accurate.
    for (std::size_t i = 0; i < players.size(); ++i)
        if (players[i].isActive())
        {
            std::fill_n (bufferL (i), numSamples, 0.0f);
            std::fill_n (bufferR (i), numSamples, 0.0f);
        }

    const PoolView pool { poolSlots.data(), poolCount };
    int pos = 0;

    for (int e = 0; e < eventCount; ++e)
    {
        const auto& ev = events[static_cast<std::size_t> (e)];
        renderSegment (pos, ev.offset - pos);
        pos = ev.offset;

        if (ev.player >= 0 && ev.player < maxPlayers)
        {
            auto& p = players[static_cast<std::size_t> (ev.player)];
            if (p.isActive())
                p.trigger (pool, static_cast<std::int64_t> (ev.gateBeats * samplesPerBeat), ev.speed, ev.gain);
        }
        else
        {
            for (auto& p : players)
                if (p.isActive() && p.getClock() == ev.clock)
                    p.trigger (pool, -1, ev.speed, ev.gain);
        }
    }

    renderSegment (pos, numSamples - pos);

    StemSink* stems = stemSink.load (std::memory_order_acquire);

    // 3. Per-player inserts (filters, crush), sends, and the dry mix.
    sendDelayL.fill (0.0f); sendDelayR.fill (0.0f);
    sendReverbL.fill (0.0f); sendReverbR.fill (0.0f);

    for (std::size_t i = 0; i < players.size(); ++i)
    {
        if (! players[i].isActive())
            continue;

        float* l = bufferL (i);
        float* r = bufferR (i);
        fx[i].process (l, r, numSamples, sampleRate,
                       sendDelayL.data(), sendDelayR.data(), sendReverbL.data(), sendReverbR.data());

        if (stems != nullptr)
            stems->pushTrack (static_cast<int> (i), l, r, numSamples);

        for (int k = 0; k < numSamples; ++k)
        {
            outL[k] += l[k];
            outR[k] += r[k];
        }
    }

    // 4. Shared buses: always run, so tails ring out after players leave a zone.
    std::fill_n (returnL.data(), numSamples, 0.0f);
    std::fill_n (returnR.data(), numSamples, 0.0f);
    delay.process (sendDelayL.data(), sendDelayR.data(), returnL.data(), returnR.data(), numSamples,
                   delayBeats * samplesPerBeat, delayFeedback, delayWet);
    reverb.process (sendReverbL.data(), sendReverbR.data(), returnL.data(), returnR.data(), numSamples, reverbWet);

    for (int k = 0; k < numSamples; ++k)
    {
        outL[k] += returnL[static_cast<std::size_t> (k)];
        outR[k] += returnR[static_cast<std::size_t> (k)];
    }

    if (stems != nullptr)
        stems->pushTrack (StemRecorder::returnsTrack, returnL.data(), returnR.data(), numSamples);

    // 5. Master gain and soft limiter (ceiling -1 dBFS, no hard clipping).
    for (int k = 0; k < numSamples; ++k)
    {
        masterGainSmoothed = masterGain + (masterGainSmoothed - masterGain) * smoothCoeff;
        const auto g = static_cast<float> (masterGainSmoothed);

        outL[k] = ceiling * std::tanh (outL[k] * g / ceiling);
        outR[k] = ceiling * std::tanh (outR[k] * g / ceiling);
        peak = std::max (peak, std::max (std::abs (outL[k]), std::abs (outR[k])));
    }

    if (stems != nullptr)
    {
        stems->pushTrack (StemRecorder::masterTrack, outL, outR, numSamples);
        stems->endBlock (numSamples);
    }

    if (playing)
        beat += beatSpan;
}

} // namespace f13ld
