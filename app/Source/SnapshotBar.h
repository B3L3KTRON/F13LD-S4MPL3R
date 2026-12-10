#pragma once

#include "Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

/** Eight snapshot slots.
    - click an empty slot: store the field
    - click a stored slot: recall it (morphing over the morph time)
    - Shift-click: store (overwrite) · Alt-click: clear
    - right-click: morph time and mutation */
class SnapshotBar : public juce::Component,
                    public juce::SettableTooltipClient
{
public:
    static constexpr int slots = 8;

    SnapshotBar();

    void setTheme (const Theme& t) { theme = t; repaint(); }
    void setStored (int slot, bool stored);
    void setActive (int slot) { active = slot; repaint(); }
    void setMorphProgress (float p) { morphProgress = p; repaint(); }

    double morphSeconds = 2.0;
    bool mutateOnRecall = false;

    std::function<void (int)> onRecall, onStore, onClear;
    std::function<void()> onSettingsChanged;

    void paint (juce::Graphics& g) override;
    void mouseUp (const juce::MouseEvent& e) override;

private:
    int slotAt (juce::Point<float> p) const;
    juce::Rectangle<float> cell (int slot) const;
    void showMenu();

    Theme theme = allThemes()[0];
    std::array<bool, slots> stored {};
    int active = -1;
    float morphProgress = 1.0f;
};
