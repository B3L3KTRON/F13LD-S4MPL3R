#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace f13ld
{

/** State-variable filter, topology-preserving transform (Zavalishin).
    Stays stable while its cutoff moves, so zones can sweep it freely. */
class Svf
{
public:
    void reset() noexcept { ic1 = ic2 = 0.0f; }

    void setCutoff (double hz, double sampleRate, double q = 0.707) noexcept
    {
        const double fc = std::fmin (hz, sampleRate * 0.45);
        g = static_cast<float> (std::tan (3.14159265358979323846 * fc / sampleRate));
        k = static_cast<float> (1.0 / q);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    /** Returns low-pass; high-pass is written to `hp`. */
    float process (float x, float& hp) noexcept
    {
        const float v3 = x - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        hp = x - k * v1 - v2;
        return v2;
    }

private:
    float g = 0.0f, k = 1.414f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
    float ic1 = 0.0f, ic2 = 0.0f;
};

/** Effect kinds a zone can apply. Inserts run per player; sends feed shared buses. */
enum class FxType : std::int32_t
{
    lowPass = 0,  // insert
    highPass,     // insert
    crush,        // insert: bit depth and sample-rate reduction
    reverse,      // playback direction (handled by the player)
    delay,        // send: tempo-synced ping-pong
    reverb,       // send
    count
};

constexpr int fxCount = static_cast<int> (FxType::count);

/** Per-player insert effects and send levels.
    Amounts (0..1) come from the zones a player sits in, smoothed per block. */
class PlayerFx
{
public:
    void reset() noexcept;
    void setTarget (FxType type, double amount) noexcept;
    double amount (FxType type) const noexcept { return current[static_cast<std::size_t> (type)]; }
    double target (FxType type) const noexcept { return targets[static_cast<std::size_t> (type)]; }

    /** Processes the player's block in place and adds it to the send buses. */
    void process (float* l, float* r, int n, double sampleRate,
                  float* delayL, float* delayR, float* reverbL, float* reverbR) noexcept;

private:
    std::array<double, fxCount> targets {};
    std::array<double, fxCount> current {};
    Svf lpL, lpR, hpL, hpR;
    float holdL = 0.0f, holdR = 0.0f;
    int holdCounter = 0;
};

/** Stereo ping-pong delay with a damped feedback path. Buffers are allocated in prepare(). */
class PingPongDelay
{
public:
    void prepare (double sampleRate, double maxSeconds);
    void clear() noexcept;

    /** Adds the wet signal of the send input to out. */
    void process (const float* inL, const float* inR, float* outL, float* outR, int n,
                  double delaySamples, float feedback, float wet) noexcept;

private:
    std::vector<float> bufL, bufR;
    std::size_t write = 0;
    float dampL = 0.0f, dampR = 0.0f, dampCoeff = 0.3f;
    double smoothedDelay = 0.0;
};

/** Freeverb-style reverb: 8 parallel combs and 4 series allpasses per channel. */
class Reverb
{
public:
    void prepare (double sampleRate);
    void clear() noexcept;
    void process (const float* inL, const float* inR, float* outL, float* outR, int n, float wet) noexcept;

private:
    struct Comb
    {
        std::vector<float> buf;
        std::size_t pos = 0;
        float store = 0.0f;
    };

    struct Allpass
    {
        std::vector<float> buf;
        std::size_t pos = 0;
    };

    std::array<Comb, 8> combL, combR;
    std::array<Allpass, 4> allL, allR;
    float feedback = 0.84f, damp = 0.25f;
};

} // namespace f13ld
