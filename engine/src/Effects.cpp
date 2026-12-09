#include "f13ld/Effects.h"

#include <algorithm>

namespace f13ld
{

//==============================================================================
void PlayerFx::reset() noexcept
{
    targets.fill (0.0);
    current.fill (0.0);
    lpL.reset(); lpR.reset(); hpL.reset(); hpR.reset();
    holdL = holdR = 0.0f;
    holdCounter = 0;
}

void PlayerFx::setTarget (FxType type, double amountValue) noexcept
{
    const auto i = static_cast<std::size_t> (type);
    if (i < targets.size())
        targets[i] = std::clamp (amountValue, 0.0, 1.0);
}

void PlayerFx::process (float* l, float* r, int n, double sampleRate,
                        float* delayL, float* delayR, float* reverbL, float* reverbR) noexcept
{
    // Per-block smoothing (~25 ms at 256-sample blocks): zones can move without zipper noise.
    for (std::size_t i = 0; i < current.size(); ++i)
    {
        current[i] += (targets[i] - current[i]) * 0.3;
        if (std::abs (current[i] - targets[i]) < 1.0e-4)
            current[i] = targets[i];
    }

    const double lp = current[static_cast<std::size_t> (FxType::lowPass)];
    const double hp = current[static_cast<std::size_t> (FxType::highPass)];
    const double crush = current[static_cast<std::size_t> (FxType::crush)];

    // Low-pass sweeps 18 kHz -> 250 Hz, high-pass 20 Hz -> 2.5 kHz, both exponentially.
    if (lp > 1.0e-3)
    {
        const double fc = 18000.0 * std::pow (250.0 / 18000.0, lp);
        lpL.setCutoff (fc, sampleRate, 0.8);
        lpR.setCutoff (fc, sampleRate, 0.8);
        float unused = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            l[i] = lpL.process (l[i], unused);
            r[i] = lpR.process (r[i], unused);
        }
    }

    if (hp > 1.0e-3)
    {
        const double fc = 20.0 * std::pow (2500.0 / 20.0, hp);
        hpL.setCutoff (fc, sampleRate, 0.8);
        hpR.setCutoff (fc, sampleRate, 0.8);
        for (int i = 0; i < n; ++i)
        {
            float outL = 0.0f, outR = 0.0f;
            hpL.process (l[i], outL);
            hpR.process (r[i], outR);
            l[i] = outL;
            r[i] = outR;
        }
    }

    if (crush > 1.0e-3)
    {
        // 16 -> 4 bits, hold 1 -> 16 samples; wet fades in over the first third.
        const double bits = 16.0 - 12.0 * crush;
        const auto steps = static_cast<float> (std::pow (2.0, bits - 1.0));
        const int hold = 1 + static_cast<int> (crush * 15.0);
        const auto wet = static_cast<float> (std::min (1.0, crush * 3.0));

        for (int i = 0; i < n; ++i)
        {
            if (holdCounter <= 0)
            {
                holdL = std::round (l[i] * steps) / steps;
                holdR = std::round (r[i] * steps) / steps;
                holdCounter = hold;
            }
            --holdCounter;
            l[i] += (holdL - l[i]) * wet;
            r[i] += (holdR - r[i]) * wet;
        }
    }

    const auto dSend = static_cast<float> (current[static_cast<std::size_t> (FxType::delay)]);
    const auto rSend = static_cast<float> (current[static_cast<std::size_t> (FxType::reverb)]);

    if (dSend > 1.0e-4f)
        for (int i = 0; i < n; ++i)
        {
            delayL[i] += l[i] * dSend;
            delayR[i] += r[i] * dSend;
        }

    if (rSend > 1.0e-4f)
        for (int i = 0; i < n; ++i)
        {
            reverbL[i] += l[i] * rSend;
            reverbR[i] += r[i] * rSend;
        }
}

//==============================================================================
void PingPongDelay::prepare (double sampleRate, double maxSeconds)
{
    const auto size = static_cast<std::size_t> (sampleRate * maxSeconds) + 4;
    bufL.assign (size, 0.0f);
    bufR.assign (size, 0.0f);
    write = 0;
    dampCoeff = static_cast<float> (1.0 - std::exp (-2.0 * 3.14159265358979323846 * 4500.0 / sampleRate));
    smoothedDelay = 0.0;
}

void PingPongDelay::clear() noexcept
{
    std::fill (bufL.begin(), bufL.end(), 0.0f);
    std::fill (bufR.begin(), bufR.end(), 0.0f);
    dampL = dampR = 0.0f;
}

void PingPongDelay::process (const float* inL, const float* inR, float* outL, float* outR, int n,
                             double delaySamples, float feedback, float wet) noexcept
{
    const std::size_t size = bufL.size();
    if (size < 4)
        return;

    const double target = std::clamp (delaySamples, 1.0, static_cast<double> (size - 3));
    if (smoothedDelay <= 0.0)
        smoothedDelay = target;

    for (int i = 0; i < n; ++i)
    {
        // Glide to a new tempo instead of jumping (no clicks on tempo changes).
        smoothedDelay += (target - smoothedDelay) * 0.0005;

        double readPos = static_cast<double> (write) - smoothedDelay;
        if (readPos < 0.0)
            readPos += static_cast<double> (size);

        const auto i0 = static_cast<std::size_t> (readPos);
        const auto i1 = (i0 + 1) % size;
        const auto frac = static_cast<float> (readPos - static_cast<double> (i0));
        const float dl = bufL[i0] + (bufL[i1] - bufL[i0]) * frac;
        const float dr = bufR[i0] + (bufR[i1] - bufR[i0]) * frac;

        dampL += (dl - dampL) * dampCoeff;
        dampR += (dr - dampR) * dampCoeff;

        // Ping-pong: the input enters the left line, each line feeds the other.
        bufL[write] = (inL[i] + inR[i]) * 0.5f + dampR * feedback;
        bufR[write] = dampL * feedback;
        write = (write + 1) % size;

        outL[i] += dl * wet;
        outR[i] += dr * wet;
    }
}

//==============================================================================
namespace
{
    constexpr int combTuning[8] { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };
    constexpr int allpassTuning[4] { 556, 441, 341, 225 };
    constexpr int stereoSpread = 23;
}

void Reverb::prepare (double sampleRate)
{
    const double scale = sampleRate / 44100.0;

    for (std::size_t i = 0; i < 8; ++i)
    {
        combL[i] = {};
        combR[i] = {};
        combL[i].buf.assign (static_cast<std::size_t> (combTuning[i] * scale), 0.0f);
        combR[i].buf.assign (static_cast<std::size_t> ((combTuning[i] + stereoSpread) * scale), 0.0f);
    }

    for (std::size_t i = 0; i < 4; ++i)
    {
        allL[i] = {};
        allR[i] = {};
        allL[i].buf.assign (static_cast<std::size_t> (allpassTuning[i] * scale), 0.0f);
        allR[i].buf.assign (static_cast<std::size_t> ((allpassTuning[i] + stereoSpread) * scale), 0.0f);
    }
}

void Reverb::clear() noexcept
{
    for (auto* bank : { &combL, &combR })
        for (auto& c : *bank) { std::fill (c.buf.begin(), c.buf.end(), 0.0f); c.store = 0.0f; }

    for (auto* bank : { &allL, &allR })
        for (auto& a : *bank) std::fill (a.buf.begin(), a.buf.end(), 0.0f);
}

void Reverb::process (const float* inL, const float* inR, float* outL, float* outR, int n, float wet) noexcept
{
    constexpr float inputGain = 0.015f;

    auto comb = [this] (Comb& c, float x)
    {
        const float y = c.buf[c.pos];
        c.store = y * (1.0f - damp) + c.store * damp;
        c.buf[c.pos] = x + c.store * feedback;
        if (++c.pos >= c.buf.size()) c.pos = 0;
        return y;
    };

    auto allpass = [] (Allpass& a, float x)
    {
        const float b = a.buf[a.pos];
        a.buf[a.pos] = x + b * 0.5f;
        if (++a.pos >= a.buf.size()) a.pos = 0;
        return b - x;
    };

    for (int i = 0; i < n; ++i)
    {
        const float x = (inL[i] + inR[i]) * inputGain;
        float yl = 0.0f, yr = 0.0f;

        for (std::size_t c = 0; c < 8; ++c)
        {
            yl += comb (combL[c], x);
            yr += comb (combR[c], x);
        }

        for (std::size_t a = 0; a < 4; ++a)
        {
            yl = allpass (allL[a], yl);
            yr = allpass (allR[a], yr);
        }

        outL[i] += yl * wet;
        outR[i] += yr * wet;
    }
}

} // namespace f13ld
