#pragma once

#include <f13ld/SampleData.h>
#include <f13ld/Effects.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cmath>

/** A glyph drawn from the sample's own audio: its loudness over time
    wrapped around a circle. Unit size, centred on 0,0. */
inline juce::Path makeSigil (const f13ld::SampleData* sample)
{
    juce::Path path;

    if (sample == nullptr || sample->length() == 0)
        return path;

    constexpr int bands = 48;
    std::array<float, bands> rms {};
    float maxRms = 1.0e-6f;
    const auto len = sample->length();

    for (int b = 0; b < bands; ++b)
    {
        const auto from = len * static_cast<std::size_t> (b) / bands;
        const auto to = juce::jmax (from + 1, len * static_cast<std::size_t> (b + 1) / bands);
        double sum = 0.0;

        for (auto i = from; i < to && i < len; ++i)
            sum += static_cast<double> (sample->left[i]) * sample->left[i];

        rms[static_cast<std::size_t> (b)] = static_cast<float> (std::sqrt (sum / static_cast<double> (to - from)));
        maxRms = juce::jmax (maxRms, rms[static_cast<std::size_t> (b)]);
    }

    for (int b = 0; b < bands; ++b)
    {
        const float angle = juce::MathConstants<float>::twoPi * static_cast<float> (b) / bands;
        const float radius = 0.25f + 0.75f * rms[static_cast<std::size_t> (b)] / maxRms;
        const juce::Point<float> pt (radius * std::sin (angle), -radius * std::cos (angle));

        if (b == 0) path.startNewSubPath (pt);
        else        path.lineTo (pt);
    }

    path.closeSubPath();
    return path;
}

inline juce::String fxName (f13ld::FxType type)
{
    switch (type)
    {
        case f13ld::FxType::lowPass:  return "Low-pass";
        case f13ld::FxType::highPass: return "High-pass";
        case f13ld::FxType::crush:    return "Crush";
        case f13ld::FxType::reverse:  return "Reverse";
        case f13ld::FxType::delay:    return "Delay";
        case f13ld::FxType::reverb:   return "Reverb";
        case f13ld::FxType::count:    break;
    }
    return {};
}

/** A small line symbol per effect, drawn inside a unit square (0..1). */
inline juce::Path fxSymbol (f13ld::FxType type)
{
    juce::Path p;

    switch (type)
    {
        case f13ld::FxType::lowPass:   // flat, then falling
            p.startNewSubPath (0.0f, 0.35f); p.lineTo (0.55f, 0.35f); p.quadraticTo (0.8f, 0.35f, 1.0f, 1.0f);
            break;
        case f13ld::FxType::highPass:  // rising, then flat
            p.startNewSubPath (0.0f, 1.0f); p.quadraticTo (0.2f, 0.35f, 0.45f, 0.35f); p.lineTo (1.0f, 0.35f);
            break;
        case f13ld::FxType::crush:     // stairs
            p.startNewSubPath (0.0f, 1.0f);
            for (int i = 0; i < 4; ++i)
            {
                const float x = static_cast<float> (i) * 0.25f;
                const float y = 1.0f - static_cast<float> (i + 1) * 0.22f;
                p.lineTo (x, y); p.lineTo (x + 0.25f, y);
            }
            break;
        case f13ld::FxType::reverse:   // arrow pointing back
            p.startNewSubPath (1.0f, 0.5f); p.lineTo (0.05f, 0.5f);
            p.startNewSubPath (0.35f, 0.2f); p.lineTo (0.05f, 0.5f); p.lineTo (0.35f, 0.8f);
            break;
        case f13ld::FxType::delay:     // repeats getting quieter
            for (int i = 0; i < 4; ++i)
            {
                const float x = 0.1f + static_cast<float> (i) * 0.27f;
                p.startNewSubPath (x, 1.0f); p.lineTo (x, 0.1f + static_cast<float> (i) * 0.22f);
            }
            break;
        case f13ld::FxType::reverb:    // widening arcs
            for (int i = 1; i <= 3; ++i)
            {
                const float r = 0.17f * static_cast<float> (i);
                p.addCentredArc (0.15f, 0.5f, r, r * 1.6f, 0.0f, 0.6f, 2.55f, true);
            }
            break;
        case f13ld::FxType::count:
            break;
    }

    return p;
}
