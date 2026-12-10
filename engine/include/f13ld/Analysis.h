#pragma once

#include <cstddef>
#include <vector>

namespace f13ld
{

/** Timbre of a sound, for sorting and placing samples by how they sound. */
struct SampleFeatures
{
    double brightnessHz = 0.0; // spectral centroid, energy-weighted over time
    double loudnessDb = -120.0; // RMS of the sounding part, dBFS
    double noisiness = 0.0;     // spectral flatness, 0 = tonal, 1 = noise
};

/** Analyses a mono signal. Not real-time: for loader threads. */
SampleFeatures analyse (const float* mono, std::size_t numSamples, double sampleRate);

/** Onsets (attacks) by spectral flux with an adaptive threshold.
    sensitivity 0..1 (higher finds softer attacks). Positions in samples,
    snapped back to a nearby zero crossing; the first is always 0. */
std::vector<std::size_t> detectOnsets (const float* mono, std::size_t numSamples, double sampleRate,
                                       double sensitivity = 0.5, double minGapSeconds = 0.06);

struct SliceRange
{
    std::size_t start = 0, end = 0; // [start, end) in samples
};

/** Cuts a signal at its onsets. Slices shorter than minSeconds join the one
    before; at most maxSlices are returned. */
std::vector<SliceRange> sliceAtOnsets (const float* mono, std::size_t numSamples, double sampleRate,
                                       double sensitivity = 0.5, double minSeconds = 0.08, std::size_t maxSlices = 64);

/** In-place radix-2 FFT (size must be a power of two). */
void fft (std::vector<double>& re, std::vector<double>& im);

} // namespace f13ld
