#include "f13ld/Analysis.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace f13ld
{

namespace
{
    constexpr double pi = 3.14159265358979323846;
    constexpr std::size_t frameSize = 1024;

    std::vector<double> hann (std::size_t n)
    {
        std::vector<double> w (n);
        for (std::size_t i = 0; i < n; ++i)
            w[i] = 0.5 - 0.5 * std::cos (2.0 * pi * static_cast<double> (i) / static_cast<double> (n));
        return w;
    }

    /** Magnitude spectrum (frameSize / 2 bins) of the frame starting at `start`. */
    void spectrum (const float* x, std::size_t n, std::size_t start, const std::vector<double>& window,
                   std::vector<double>& re, std::vector<double>& im, std::vector<double>& mag)
    {
        for (std::size_t i = 0; i < frameSize; ++i)
        {
            const std::size_t k = start + i;
            re[i] = k < n ? static_cast<double> (x[k]) * window[i] : 0.0;
            im[i] = 0.0;
        }

        fft (re, im);

        for (std::size_t b = 0; b < frameSize / 2; ++b)
            mag[b] = std::sqrt (re[b] * re[b] + im[b] * im[b]);
    }
}

void fft (std::vector<double>& re, std::vector<double>& im)
{
    const std::size_t n = re.size();

    for (std::size_t i = 1, j = 0; i < n; ++i)
    {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
        {
            std::swap (re[i], re[j]);
            std::swap (im[i], im[j]);
        }
    }

    for (std::size_t len = 2; len <= n; len <<= 1)
    {
        const double angle = -2.0 * pi / static_cast<double> (len);
        const double wr = std::cos (angle), wi = std::sin (angle);

        for (std::size_t i = 0; i < n; i += len)
        {
            double cr = 1.0, ci = 0.0;
            for (std::size_t k = 0; k < len / 2; ++k)
            {
                const std::size_t a = i + k, b = i + k + len / 2;
                const double tr = re[b] * cr - im[b] * ci;
                const double ti = re[b] * ci + im[b] * cr;
                re[b] = re[a] - tr; im[b] = im[a] - ti;
                re[a] += tr;        im[a] += ti;
                const double ncr = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = ncr;
            }
        }
    }
}

SampleFeatures analyse (const float* x, std::size_t n, double sampleRate)
{
    SampleFeatures f;
    if (n == 0 || sampleRate <= 0.0)
        return f;

    const auto window = hann (frameSize);
    std::vector<double> re (frameSize), im (frameSize), mag (frameSize / 2);
    const std::size_t hop = frameSize / 2;

    double weightedCentroid = 0.0, weightedFlatness = 0.0, totalWeight = 0.0;
    double soundingEnergy = 0.0;
    std::size_t soundingSamples = 0;

    // Analyse at most ~30 s, spread over the file.
    const std::size_t frames = n / hop + 1;
    const std::size_t step = std::max<std::size_t> (1, frames / 1500);

    for (std::size_t fIndex = 0; fIndex < frames; fIndex += step)
    {
        const std::size_t start = fIndex * hop;
        spectrum (x, n, start, window, re, im, mag);

        double energy = 0.0, weightedFreq = 0.0, logSum = 0.0;
        for (std::size_t b = 1; b < mag.size(); ++b)
        {
            const double p = mag[b] * mag[b];
            energy += p;
            weightedFreq += p * static_cast<double> (b) * sampleRate / static_cast<double> (frameSize);
            logSum += std::log (p + 1.0e-20);
        }

        if (energy < 1.0e-9)
            continue; // silence says nothing about timbre

        const double bins = static_cast<double> (mag.size() - 1);
        const double flatness = std::exp (logSum / bins) / (energy / bins);

        weightedCentroid += weightedFreq;          // = centroid * energy
        weightedFlatness += flatness * energy;
        totalWeight += energy;

        for (std::size_t i = start; i < std::min (n, start + hop); ++i)
        {
            soundingEnergy += static_cast<double> (x[i]) * x[i];
            ++soundingSamples;
        }
    }

    if (totalWeight > 0.0)
    {
        f.brightnessHz = weightedCentroid / totalWeight;
        f.noisiness = std::clamp (weightedFlatness / totalWeight, 0.0, 1.0);
    }

    if (soundingSamples > 0 && soundingEnergy > 0.0)
        f.loudnessDb = 10.0 * std::log10 (soundingEnergy / static_cast<double> (soundingSamples));

    return f;
}

std::vector<std::size_t> detectOnsets (const float* x, std::size_t n, double sampleRate,
                                       double sensitivity, double minGapSeconds)
{
    std::vector<std::size_t> onsets { 0 };
    if (n < frameSize || sampleRate <= 0.0)
        return onsets;

    const std::size_t hop = 256;
    const auto window = hann (frameSize);
    std::vector<double> re (frameSize), im (frameSize), mag (frameSize / 2), prev (frameSize / 2, 0.0);
    std::vector<double> flux;

    // Spectral flux: how much the spectrum grows from one frame to the next,
    // on a log scale so quiet attacks count too.
    for (std::size_t start = 0; start + hop < n; start += hop)
    {
        spectrum (x, n, start, window, re, im, mag);
        double sum = 0.0;
        for (std::size_t b = 1; b < mag.size(); ++b)
        {
            const double v = std::log1p (100.0 * mag[b]);
            sum += std::max (0.0, v - prev[b]);
            prev[b] = v;
        }
        flux.push_back (sum);
    }

    const double peak = *std::max_element (flux.begin(), flux.end());
    if (peak <= 0.0)
        return onsets;

    for (auto& v : flux)
        v /= peak;

    // Adaptive threshold: local median plus an offset set by the sensitivity.
    const double delta = 0.30 - 0.25 * std::clamp (sensitivity, 0.0, 1.0);
    const auto minGap = static_cast<std::size_t> (minGapSeconds * sampleRate);
    const int halfWindow = 8;
    std::vector<double> local;

    for (std::size_t i = 1; i + 1 < flux.size(); ++i)
    {
        local.clear();
        for (int k = -halfWindow; k <= halfWindow; ++k)
        {
            const auto j = static_cast<long long> (i) + k;
            if (j >= 0 && j < static_cast<long long> (flux.size()))
                local.push_back (flux[static_cast<std::size_t> (j)]);
        }
        std::nth_element (local.begin(), local.begin() + static_cast<std::ptrdiff_t> (local.size() / 2), local.end());
        const double threshold = local[local.size() / 2] + delta;

        if (flux[i] > threshold && flux[i] >= flux[i - 1] && flux[i] > flux[i + 1])
        {
            // The flux only says which frame; find the attack in the signal itself:
            // the first sample that reaches a fifth of the loudest one around it.
            const std::size_t from = i * hop;
            const std::size_t to = std::min (n, from + frameSize + hop);
            float loudest = 0.0f;
            for (std::size_t k = from; k < to; ++k)
                loudest = std::max (loudest, std::abs (x[k]));

            std::size_t pos = from;
            while (pos < to && std::abs (x[pos]) < 0.2f * loudest)
                ++pos;

            // Then back to a zero crossing, so a slice starts without a click.
            const auto limit = static_cast<std::size_t> (0.002 * sampleRate);
            for (std::size_t back = 0; back < limit && pos > 1; ++back, --pos)
                if ((x[pos - 1] <= 0.0f) != (x[pos] <= 0.0f) || x[pos - 1] == 0.0f)
                    break;

            if (pos >= onsets.back() + minGap)
                onsets.push_back (pos);
        }
    }

    return onsets;
}

std::vector<SliceRange> sliceAtOnsets (const float* x, std::size_t n, double sampleRate,
                                       double sensitivity, double minSeconds, std::size_t maxSlices)
{
    std::vector<SliceRange> slices;
    const auto onsets = detectOnsets (x, n, sampleRate, sensitivity);
    const auto minLength = static_cast<std::size_t> (minSeconds * sampleRate);

    for (std::size_t i = 0; i < onsets.size(); ++i)
    {
        const std::size_t start = onsets[i];
        const std::size_t end = i + 1 < onsets.size() ? onsets[i + 1] : n;

        if (! slices.empty() && end - start < minLength)
            slices.back().end = end; // too short: joins the slice before
        else
            slices.push_back ({ start, end });
    }

    // Silent slices (a quiet lead-in, gaps) are not worth a tile.
    slices.erase (std::remove_if (slices.begin(), slices.end(), [x] (const SliceRange& r)
    {
        double e = 0.0;
        for (std::size_t i = r.start; i < r.end; ++i)
            e += static_cast<double> (x[i]) * x[i];
        return r.end <= r.start || e / static_cast<double> (r.end - r.start) < 1.0e-6; // below -60 dBFS
    }), slices.end());

    // Too many: join neighbours, shortest first, until it fits.
    while (slices.size() > maxSlices && slices.size() > 1)
    {
        std::size_t shortest = 0;
        for (std::size_t i = 1; i < slices.size(); ++i)
            if (slices[i].end - slices[i].start < slices[shortest].end - slices[shortest].start)
                shortest = i;

        if (shortest == 0)
        {
            slices[1].start = slices[0].start;
            slices.erase (slices.begin());
        }
        else
        {
            slices[shortest - 1].end = slices[shortest].end;
            slices.erase (slices.begin() + static_cast<std::ptrdiff_t> (shortest));
        }
    }

    return slices;
}

} // namespace f13ld
