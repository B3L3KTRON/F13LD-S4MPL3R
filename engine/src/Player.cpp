#include "f13ld/Player.h"

#include <algorithm>
#include <cmath>

namespace f13ld
{

namespace
{
    constexpr double halfPi = 1.57079632679489661923;
    constexpr double quarterPi = 0.78539816339744830962;
}

void Player::prepare (double engineSampleRate) noexcept
{
    sampleRate = engineSampleRate > 0.0 ? engineSampleRate : 48000.0;
    fadeStep = 1.0 / (crossfadeSeconds * sampleRate);
    gateStep = 1.0 / (gateSeconds * sampleRate);
    smoothCoeff = std::exp (-1.0 / (0.02 * sampleRate)); // 20 ms one-pole
    updateRate();
}

void Player::activate (std::uint64_t seed) noexcept
{
    active = true;
    deactivating = false;
    reverse = false;
    rng.reseed (seed);
    clock = -1;
    gate = gateTarget = 0.0;
    holdRemaining = -1;
    stepSpeed = stepGain = stepGainTarget = 1.0;
    main = {};
    for (auto& t : tails)
        t = {};
    gain = targetGain;
    pan = targetPan;
    peak = 0.0f;
}

void Player::deactivate() noexcept
{
    if (! active)
        return;

    deactivating = true;
    gateTarget = 0.0;
}

void Player::setSample (const SampleData* s, int slot) noexcept
{
    sample = s;
    sampleSlot = s != nullptr ? slot : -1;
    loopLength = 0.0;
    fitLoopWindow (true);
    updateRate();
}

void Player::forgetSample (const SampleData* s) noexcept
{
    if (s == nullptr)
        return;

    if (main.src == s) main = {};
    for (auto& t : tails)
        if (t.src == s)
            t = {};

    if (sample == s)
    {
        sample = nullptr;
        sampleSlot = -1;
    }
}

void Player::setClock (int clockIndex) noexcept
{
    clock = clockIndex;

    if (clock < 0)
        gateTarget = 0.0; // fade out; the next trigger starts fresh
}

void Player::setPan (double p) noexcept { targetPan = std::clamp (p, -1.0, 1.0); }

void Player::setSpeed (double s) noexcept
{
    speed = std::clamp (s, 0.05, 4.0);
    updateRate();
}

void Player::setChangeProbability (double p) noexcept { changeProbability = std::clamp (p, 0.0, 1.0); }

void Player::setLoopMaxSeconds (double s) noexcept
{
    loopMaxSeconds = std::clamp (s, 0.01, 30.0);
    fitLoopWindow (false);
}

void Player::setDrift (double d) noexcept { drift = std::clamp (d, 0.0, 1.0); }

void Player::updateRate() noexcept
{
    const double sourceRate = sample != nullptr ? sample->sampleRate : sampleRate;
    rate = speed * stepSpeed * sourceRate / sampleRate;
}

void Player::fitLoopWindow (bool randomise) noexcept
{
    if (sample == nullptr || sample->length() < 4)
    {
        loopStart = loopLength = 0.0;
        return;
    }

    // Keep room before the loop start and after its end, so a fading tail
    // never reads past the data in either playback direction.
    const double margin = std::min (crossfadeSeconds * sample->sampleRate * 4.0 + 4.0,
                                    static_cast<double> (sample->length()) * 0.25);
    const double lo = margin;
    const double hi = std::max (lo + 4.0, static_cast<double> (sample->length()) - margin);
    const double span = hi - lo;
    const double maxLen = std::min (span, loopMaxSeconds * sample->sampleRate);
    const double minLen = std::min (maxLen, 0.01 * sample->sampleRate);

    if (randomise || loopLength <= 0.0)
    {
        loopLength = maxLen * rng.range (0.35, 1.0);
        loopStart = lo + rng.range (0.0, span - loopLength);
    }

    loopLength = std::clamp (loopLength, minLen, maxLen);
    loopStart = std::clamp (loopStart, lo, hi - loopLength);
}

void Player::driftLoopWindow() noexcept
{
    if (sample == nullptr || drift <= 0.0)
        return;

    const double len = static_cast<double> (sample->length());
    loopStart += rng.range (-1.0, 1.0) * drift * 0.1 * len;
    loopLength *= std::exp (rng.range (-1.0, 1.0) * drift * 0.5);
    fitLoopWindow (false);
}

void Player::trigger (const PoolView& pool, std::int64_t gateSamples, double newStepSpeed, double newStepGain) noexcept
{
    if (! active || deactivating)
        return;

    holdRemaining = gateSamples < 0 ? -1 : std::max<std::int64_t> (1, gateSamples);
    stepSpeed = std::clamp (newStepSpeed, 0.0625, 16.0);
    stepGainTarget = std::clamp (newStepGain, 0.0, 1.0);
    updateRate();

    if (changeProbability > 0.0 && pool.count > 0 && rng.chance (changeProbability))
    {
        // A few tries to land on an occupied slot; the pool may have holes.
        for (int attempt = 0; attempt < 8; ++attempt)
        {
            const int slot = rng.below (pool.count);
            const SampleData* candidate = pool.slots[slot];

            if (candidate != nullptr && candidate != sample)
            {
                sample = candidate;
                sampleSlot = slot;
                updateRate();
                fitLoopWindow (true);
                break;
            }
        }
    }

    if (sample == nullptr)
        return;

    driftLoopWindow();
    gateTarget = 1.0;
    restartHead (loopEntry());
}

void Player::restartHead (double newPos) noexcept
{
    if (main.running)
    {
        // Hand the current head to a free tail, or steal the quietest one.
        Head* slot = &tails[0];
        double quietest = 2.0;

        for (auto& t : tails)
        {
            if (! t.running) { slot = &t; break; }

            const double level = t.startGain * std::cos (t.fade * halfPi);
            if (level < quietest) { quietest = level; slot = &t; }
        }

        *slot = main;
        slot->startGain = fadeInGain (main.fade);
        slot->fade = 0.0;
    }

    main.src = sample;
    main.pos = newPos;
    main.rate = reverse ? -rate : rate;
    main.fade = 0.0;
    main.running = sample != nullptr;
}

float Player::readAt (const SampleData& s, bool rightChannel, double pos) noexcept
{
    const auto& d = rightChannel ? s.right : s.left;
    const auto n = static_cast<long long> (d.size());

    const auto i = static_cast<long long> (std::floor (pos));
    const auto t = static_cast<float> (pos - static_cast<double> (i));

    auto at = [&d, n] (long long k) noexcept { return (k >= 0 && k < n) ? d[static_cast<std::size_t> (k)] : 0.0f; };

    const float xm1 = at (i - 1), x0 = at (i), x1 = at (i + 1), x2 = at (i + 2);

    // 4-point, 3rd-order Hermite
    const float c1 = 0.5f * (x1 - xm1);
    const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + x0;
}

void Player::render (float* outL, float* outR, int start, int n) noexcept
{
    if (! active)
        return;

    if (gate <= 0.0 && gateTarget <= 0.0 && ! main.running && ! anyTailRunning())
    {
        if (deactivating)
            active = false;
        return;
    }

    for (int k = start; k < start + n; ++k)
    {
        gain = targetGain + (gain - targetGain) * smoothCoeff;
        stepGain = stepGainTarget + (stepGain - stepGainTarget) * smoothCoeff;

        if (holdRemaining > 0 && --holdRemaining == 0)
            gateTarget = 0.0; // a sweep's gate ends: fade out
        pan = targetPan + (pan - targetPan) * smoothCoeff;

        if (gate < gateTarget)      gate = std::min (gateTarget, gate + gateStep);
        else if (gate > gateTarget) gate = std::max (gateTarget, gate - gateStep);

        float l = 0.0f, r = 0.0f;

        // Tails first: a head handed over at a loop wrap below must not be
        // heard twice in the same sample.
        for (auto& t : tails)
        {
            if (! t.running)
                continue;

            const auto g = static_cast<float> (t.startGain * std::cos (t.fade * halfPi));
            l += readAt (*t.src, false, t.pos) * g;
            r += readAt (*t.src, true, t.pos) * g;

            t.fade += fadeStep;
            t.pos += t.rate;

            if (t.fade >= 1.0)
                t.running = false;
        }

        if (main.running)
        {
            const auto g = static_cast<float> (fadeInGain (main.fade));
            l += readAt (*main.src, false, main.pos) * g;
            r += readAt (*main.src, true, main.pos) * g;

            main.fade = std::min (1.0, main.fade + fadeStep);
            main.pos += main.rate * rateBend;

            const bool forward = main.rate >= 0.0;

            if (main.src == sample && loopLength > 0.0
                && (forward ? main.pos >= loopStart + loopLength : main.pos <= loopStart))
                restartHead (loopEntry()); // seamless wrap: old head becomes the fading tail
            else if (main.pos >= static_cast<double> (main.src->length()) || main.pos < 0.0)
                restartHead (loopEntry());
        }

        const double angle = (pan + 1.0) * quarterPi;
        const auto level = static_cast<float> (gain * stepGain * gate);
        const float outLeft = l * level * static_cast<float> (std::cos (angle));
        const float outRight = r * level * static_cast<float> (std::sin (angle));

        outL[k] += outLeft;
        outR[k] += outRight;
        peak = std::max (peak, std::max (std::abs (outLeft), std::abs (outRight)));

        if (gateTarget <= 0.0 && gate <= 0.0)
        {
            main.running = false;
            for (auto& t : tails)
                t.running = false;

            if (deactivating)
                active = false;

            break;
        }
    }
}

double Player::loopEntry() const noexcept
{
    return reverse ? loopStart + loopLength - 1.0 : loopStart;
}

void Player::setReverse (bool shouldReverse) noexcept
{
    if (reverse == shouldReverse)
        return;

    reverse = shouldReverse;

    // Turn around where we are, crossfaded.
    if (main.running && main.src == sample)
        restartHead (main.pos);
}

bool Player::isIdle() const noexcept
{
    return ! active || (gate <= 0.0 && gateTarget <= 0.0 && ! main.running && ! anyTailRunning());
}

double Player::loopPhase() const noexcept
{
    if (! main.running || main.src != sample || sample == nullptr || loopLength <= 0.0)
        return -1.0;

    return std::clamp ((main.pos - loopStart) / loopLength, 0.0, 1.0);
}

double Player::loopStartNorm() const noexcept
{
    return sample != nullptr && sample->length() > 0 ? loopStart / static_cast<double> (sample->length()) : 0.0;
}

double Player::loopLengthNorm() const noexcept
{
    return sample != nullptr && sample->length() > 0 ? loopLength / static_cast<double> (sample->length()) : 0.0;
}

void Player::pullLoopToward (double startNorm, double lengthNorm, double amount) noexcept
{
    if (sample == nullptr || amount <= 0.0)
        return;

    const double len = static_cast<double> (sample->length());
    const double a = std::clamp (amount, 0.0, 1.0);
    loopStart += (startNorm * len - loopStart) * a;
    loopLength += (lengthNorm * len - loopLength) * a;
    fitLoopWindow (false); // takes effect at the next wrap: no click
}

void Player::jumpToLoopPhase (double phase) noexcept
{
    if (sample == nullptr || loopLength <= 0.0 || ! main.running)
        return;

    restartHead (loopStart + std::clamp (phase, 0.0, 0.999) * loopLength); // crossfaded
}

double Player::fadeInGain (double fade) noexcept
{
    return fade < 1.0 ? std::sin (fade * halfPi) : 1.0;
}

bool Player::anyTailRunning() const noexcept
{
    for (const auto& t : tails)
        if (t.running)
            return true;
    return false;
}

float Player::takePeak() noexcept
{
    const float p = peak;
    peak = 0.0f;
    return p;
}

} // namespace f13ld
