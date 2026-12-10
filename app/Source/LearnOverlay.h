#pragma once

// Included by MainComponent.cpp and MainMidi.cpp.
#include "MainComponent.h"

//==============================================================================
/** Shown over the window in MIDI learn mode: every learnable control gets a
    box with its mapping. Click a box, then move a knob or press a pad. */
class MainComponent::LearnOverlay : public juce::Component
{
public:
    explicit LearnOverlay (MainComponent& m) : owner (m) { setInterceptsMouseClicks (true, false); }

    bool hitTest (int x, int y) override
    {
        // Leave the MIDI button usable, to leave learn mode.
        return ! owner.midiButton.getBounds().contains (x, y);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = allThemes()[static_cast<std::size_t> (owner.themeIndex)];
        g.fillAll (t.background.withAlpha (0.35f));
        g.setFont (juce::FontOptions (10.5f));

        for (const auto& [id, area] : owner.learnTargets())
        {
            const bool armed = owner.midi.getLearnTarget() == id;
            const auto mapped = owner.midi.sourceFor (id);
            const auto r = area.toFloat().expanded (2.0f);

            g.setColour ((armed ? t.accent : t.link).withAlpha (armed ? 0.35f : 0.12f));
            g.fillRect (r);
            g.setColour (armed ? t.accent : t.link);
            g.drawRect (r, armed ? 2.0f : 1.0f);

            g.setColour (t.ink);
            g.drawText (armed ? juce::String ("move a control...") : (mapped.isEmpty() ? juce::String ("-") : mapped),
                        r.withY (r.getBottom() + 1.0f).withHeight (12.0f).expanded (30.0f, 0.0f),
                        juce::Justification::centred);
        }

        g.setColour (t.ink);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText ("MIDI LEARN: click a control, then move a knob or press a pad. Right-click removes. Click MIDI to finish.",
                    getLocalBounds().removeFromBottom (owner.getHeight() - 60).removeFromTop (28), juce::Justification::centred);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        for (const auto& [id, area] : owner.learnTargets())
            if (area.expanded (3).contains (e.getPosition()))
            {
                if (e.mods.isPopupMenu())
                {
                    owner.midi.removeMapping (id);
                    owner.midi.setLearnTarget ({});
                }
                else
                {
                    owner.midi.setLearnTarget (id);
                }
                repaint();
                return;
            }
    }

private:
    MainComponent& owner;
};

