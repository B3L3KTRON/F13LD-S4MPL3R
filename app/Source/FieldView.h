#pragma once

#include "Sigil.h"
#include "Theme.h"

#include <f13ld/Engine.h>
#include <f13ld/FieldModel.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <map>

/** The field: players and clocks placed by hand. Position is meaning.

    Mouse:
    - drag a player, clock or zone to move it
    - drag the edge of a circle to change its reach (or scroll over it)
    - double-click empty space to add a 1/8 clock
    - right-click for menus (add clock or zone, division, Euclid, speed, remove)
    - drop a sample from the shelf to create a player
    - step ring: click a step to switch it, drag up/down for pitch,
      Shift-drag for level, Alt-click for probability */
class FieldView : public juce::Component,
                  public juce::DragAndDropTarget
{
public:
    FieldView (f13ld::FieldModel& field, f13ld::Engine& engine, f13ld::SamplePool& pool);

    void setTheme (const Theme& t);

    /** Called right before the user changes the field (for undo). */
    std::function<void()> onBeforeEdit;
    /** Called for continuous edits (scroll wheel), which the owner may coalesce. */
    std::function<void()> onBeforeContinuousEdit;

    /** Normalised field position (0..1) of a point in this component. */
    juce::Point<double> toField (juce::Point<float> p) const;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMove (const juce::MouseEvent& e) override;

    // Samples dragged in from the shelf (description "pool:<slot>")
    bool isInterestedInDragSource (const SourceDetails& details) override;
    void itemDropped (const SourceDetails& details) override;

private:
    struct Hit
    {
        enum class Kind { none, player, clock, zone, sweep, stepDot, clockRing, zoneRing, sweepRing };
        Kind kind = Kind::none;
        int id = -1;
        int index = -1; // step number for stepDot
    };

    juce::Point<float> toScreen (double x, double y) const;
    juce::Rectangle<float> fieldArea() const;
    Hit hitAt (juce::Point<float> p) const;

    void showEmptyMenu (juce::Point<double> at);
    void showPlayerMenu (int id);
    void showClockMenu (int id);
    void showZoneMenu (int id);
    void showSweepMenu (int id);
    void drawSweep (juce::Graphics& g, const f13ld::FieldModel::SweepObject& sw);
    void drawStepRing (juce::Graphics& g, const f13ld::FieldModel::ClockObject& k, juce::Point<float> c);
    juce::Point<float> stepDotPosition (const f13ld::FieldModel::ClockObject& k, int step) const;
    static double sweepPosition (const f13ld::FieldModel::SweepObject& sw, double beat);
    void drawZone (juce::Graphics& g, const f13ld::FieldModel::ZoneObject& z);
    float reachPixels (double radius) const;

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
    f13ld::Step dragStartStep;      // step being edited by a drag
    bool stepDragged = false;

    static constexpr float playerSize = 46.0f;
    static constexpr float clockSize = 22.0f;
    static constexpr float zoneMarkerSize = 14.0f;
    static constexpr float ringGrab = 7.0f; // how close to a ring edge counts as grabbing it
    static constexpr float stepRingRadius = 46.0f;
    static constexpr float sweepMarkerSize = 9.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FieldView)
};
