#pragma once

#include "Theme.h"

#include <f13ld/Engine.h>
#include <f13ld/FieldModel.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <map>

/** The field: players and clocks placed by hand. Position is meaning.

    Mouse:
    - drag a player or clock to move it
    - double-click empty space to add a 1/8 clock
    - scroll on a clock to change its reach
    - right-click for menus (add clock, division, Euclid, speed, remove) */
class FieldView : public juce::Component
{
public:
    FieldView (f13ld::FieldModel& field, f13ld::Engine& engine, f13ld::SamplePool& pool);

    void setTheme (const Theme& t);

    /** Normalised field position (0..1) of a point in this component. */
    juce::Point<double> toField (juce::Point<float> p) const;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

private:
    struct Hit
    {
        enum class Kind { none, player, clock };
        Kind kind = Kind::none;
        int id = -1;
    };

    juce::Point<float> toScreen (double x, double y) const;
    juce::Rectangle<float> fieldArea() const;
    Hit hitAt (juce::Point<float> p) const;

    void showEmptyMenu (juce::Point<double> at);
    void showPlayerMenu (int id);
    void showClockMenu (int id);

    /** A glyph drawn from the sample's own audio: its loudness over time
        wrapped around a circle. Unit size, centred on 0,0. */
    const juce::Path& sigilFor (const f13ld::SampleData* sample);

    void paintBackground (juce::Graphics& g);
    void drawLink (juce::Graphics& g, const f13ld::FieldModel::Link& link);
    void drawLegend (juce::Graphics& g);
    void drawClock (juce::Graphics& g, const f13ld::FieldModel::ClockObject& k);
    void drawPlayer (juce::Graphics& g, const f13ld::FieldModel::PlayerObject& p);

    f13ld::FieldModel& field;
    f13ld::Engine& engine;
    f13ld::SamplePool& pool;
    Theme theme = allThemes()[0];

    std::map<const f13ld::SampleData*, juce::Path> sigils;
    std::array<float, f13ld::Engine::maxPlayers> smoothedPeaks {};

    Hit dragging;

    static constexpr float playerSize = 46.0f;
    static constexpr float clockSize = 22.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FieldView)
};
