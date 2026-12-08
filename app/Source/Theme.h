#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>

/** The three CI directions as switchable themes. Colours only for now;
    each theme's own drawing style (glyphs, scan lines, heat) builds on this. */
struct Theme
{
    juce::String name;
    juce::Colour background;
    juce::Colour grid;
    juce::Colour ink;     // main lines and text
    juce::Colour quiet;   // secondary text, radii
    juce::Colour accent;  // clocks, the seal, highlights
    juce::Colour link;    // player-to-clock lines
};

inline const std::array<Theme, 3>& allThemes()
{
    static const std::array<Theme, 3> themes {{
        { "Sigils",
          juce::Colour (0xffeee9df), juce::Colour (0xffd9d3c7), juce::Colour (0xff141210),
          juce::Colour (0xff8a857c), juce::Colour (0xffc8102e), juce::Colour (0xff141210) },

        { "Instrument panel",
          juce::Colour (0xff050805), juce::Colour (0xff0f1f14), juce::Colour (0xff7cff9b),
          juce::Colour (0xff2f6b3f), juce::Colour (0xffffb000), juce::Colour (0xff7cff9b) },

        { "Thermal map",
          juce::Colour (0xff0b0a2a), juce::Colour (0xff1a1946), juce::Colour (0xfff4f1ff),
          juce::Colour (0xff6b6a9a), juce::Colour (0xffff5a1f), juce::Colour (0xffffc23d) }
    }};

    return themes;
}

/** Thermal ramp from cold to white-hot, for activity (0..1). */
inline juce::Colour heat (float amount)
{
    const float a = juce::jlimit (0.0f, 1.0f, amount);
    static const juce::Colour stops[] { juce::Colour (0xff1b1fa8), juce::Colour (0xff8c1fbf),
                                        juce::Colour (0xffff3b1f), juce::Colour (0xffffc23d),
                                        juce::Colour (0xffffffff) };
    const float pos = a * 4.0f;
    const int i = juce::jmin (3, static_cast<int> (pos));
    return stops[i].interpolatedWith (stops[i + 1], pos - static_cast<float> (i));
}
