#pragma once

#include "Rng.h"
#include "SampleData.h"

namespace f13ld
{

/** Read-only view of the sample pool for the audio thread. */
struct PoolView
{
    const SampleData* const* slots = nullptr;
    int count = 0;
};

/** A looping voice in the field.

    - Silent until a clock triggers it; falls silent when its clock is removed.
    - Each trigger restarts the read head at the loop start, after a small
      random drift of the loop window, and may swap to another pool sample.
    - Retriggers and loop wraps use an equal-power crossfade between two read
      heads, so the voice never clicks.
    - Cubic Hermite interpolation; gain and pan are smoothed per sample. */
class Player
{
public:
    void prepare (double engineSampleRate) noexcept;
    void activate (std::uint64_t seed) noexcept;
    void deactivate() noexcept;
    bool isActive() const noexcept { return active; }

    void setSample (const SampleData* s, int slot) noexcept;
    void setClock (int clockIndex) noexcept;
    void setPan (double p) noexcept;
    void setGain (double g) noexcept { targetGain = g; }
    void setSpeed (double s) noexcept;
    void setChangeProbability (double p) noexcept;
    void setLoopMaxSeconds (double s) noexcept;
    void setDrift (double d) noexcept;

    int getClock() const noexcept { return clock; }
    int getSampleSlot() const noexcept { return sampleSlot; }
    const SampleData* getSample() const noexcept { return sample; }

    /** Plays the loop backwards (a reverse zone). Turns around crossfaded. */
    void setReverse (bool shouldReverse) noexcept;
    bool isReverse() const noexcept { return reverse; }

    /** True when the voice produces no sound and needs no processing. */
    bool isIdle() const noexcept;

    /** Called by the engine at the exact sample of a trigger.
        gateSamples < 0: keep sounding (clock); otherwise fall silent after that long (sweep).
        stepSpeed / stepGain: per-step locks from a step ring. */
    void trigger (const PoolView& pool, std::int64_t gateSamples = -1,
                  double stepSpeed = 1.0, double stepGain = 1.0) noexcept;

    /** Adds this voice to the output from `start` for `n` samples. */
    void render (float* outL, float* outR, int start, int n) noexcept;

    // Links ---------------------------------------------------------------
    /** Read position inside the loop window, 0..1, or -1 when silent. */
    double loopPhase() const noexcept;
    /** Loop window relative to the sample length, 0..1. */
    double loopStartNorm() const noexcept;
    double loopLengthNorm() const noexcept;
    /** Playback rate multiplier for this block (SYNC POS pull). */
    void setRateBend (double bend) noexcept { rateBend = bend; }
    /** Moves the loop window toward a target, by amount 0..1 (SYNC LOOP). */
    void pullLoopToward (double startNorm, double lengthNorm, double amount) noexcept;
    /** Crossfades the read head to a phase inside the loop (JUMP). */
    void jumpToLoopPhase (double phase) noexcept;

    /** Stops any read head that still points at `s`. The engine calls this
        when a sample leaves the pool, before its memory can be freed. */
    void forgetSample (const SampleData* s) noexcept;

    /** Peak level of the last rendered block, for the UI. */
    float takePeak() noexcept;

    static constexpr double crossfadeSeconds = 0.006;
    static constexpr double gateSeconds = 0.008;

private:
    struct Head
    {
        const SampleData* src = nullptr;
        double pos = 0.0;
        double rate = 1.0;
        double fade = 0.0;  // 0..1 progress of the fade-in (main) or fade-out (tail)
        double startGain = 1.0; // a tail fades out from the level its head had
        bool running = false;
    };

    void restartHead (double newPos) noexcept;
    void fitLoopWindow (bool randomise) noexcept;
    void driftLoopWindow() noexcept;
    void updateRate() noexcept;
    double loopEntry() const noexcept;
    static double fadeInGain (double fade) noexcept;
    bool anyTailRunning() const noexcept;
    static float readAt (const SampleData& s, bool rightChannel, double pos) noexcept;

    bool active = false;
    bool deactivating = false;
    bool reverse = false;
    double sampleRate = 48000.0;

    const SampleData* sample = nullptr;
    int sampleSlot = -1;
    int clock = -1;

    double loopStart = 0.0;  // samples in the source
    double loopLength = 0.0; // samples in the source
    double loopMaxSeconds = 1.0;
    double drift = 0.2;
    double changeProbability = 0.0;
    double speed = 1.0;
    double rate = 1.0;       // speed * source rate / engine rate
    double rateBend = 1.0;   // set per block by links
    double stepSpeed = 1.0;  // pitch lock of the last trigger
    double stepGain = 1.0, stepGainTarget = 1.0;
    std::int64_t holdRemaining = -1; // samples until the gate closes, -1 = hold

    static constexpr int numTails = 3;

    Head main;
    Head tails[numTails];
    double fadeStep = 0.0;

    double gate = 0.0, gateTarget = 0.0, gateStep = 0.0;
    double gain = 0.0, targetGain = 0.8;
    double pan = 0.0, targetPan = 0.0;
    double smoothCoeff = 0.0;

    float peak = 0.0f;
    Rng rng;
};

} // namespace f13ld
