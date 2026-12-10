// MIDI learn, MIDI clock and Ableton Link for MainComponent.

#include "MainComponent.h"

#include "LearnOverlay.h"

//==============================================================================
std::vector<std::pair<juce::String, juce::Rectangle<int>>> MainComponent::learnTargets() const
{
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> t {
        { "play", playButton.getBounds() },
        { "clear", clearButton.getBounds() },
        { "random", randomButton.getBounds() },
        { "tempo", tempoSlider.getBounds() },
        { "loop", loopSlider.getBounds() },
        { "volume", volumeSlider.getBounds() },
        { "rec", tapeDeck.recBounds() + tapeDeck.getPosition() },
        { "keep", tapeDeck.keepBounds() + tapeDeck.getPosition() },
    };

    const auto bar = snapshotBar.getBounds();
    const int w = bar.getWidth() / SnapshotBar::slots;
    for (int i = 0; i < SnapshotBar::slots; ++i)
        t.push_back ({ "snapshot" + juce::String (i + 1), juce::Rectangle<int> (bar.getX() + i * w, bar.getY(), w, bar.getHeight()).reduced (2, 6) });

    return t;
}

void MainComponent::setLearnMode (bool on)
{
    learnMode = on;
    midi.setLearnTarget ({});
    midiButton.setToggleState (on, juce::dontSendNotification);

    if (on)
    {
        learnOverlay = std::make_unique<LearnOverlay> (*this);
        addAndMakeVisible (*learnOverlay);
        learnOverlay->setBounds (getLocalBounds());
        midiButton.toFront (false);
    }
    else
    {
        learnOverlay.reset();
    }
}

void MainComponent::handleMidiControl (const juce::String& target, float value, bool press)
{
    auto setSlider = [value] (juce::Slider& s)
    {
        s.setValue (s.proportionOfLengthToValue (static_cast<double> (value)), juce::sendNotificationSync);
    };

    if (target == "tempo")       setSlider (tempoSlider);
    else if (target == "loop")   setSlider (loopSlider);
    else if (target == "volume") setSlider (volumeSlider);
    else if (! press)            return;
    else if (target == "play")   playButton.triggerClick();
    else if (target == "clear")  clearButton.triggerClick();
    else if (target == "random") randomButton.triggerClick();
    else if (target == "rec")    tapeDeck.toggleRecording();
    else if (target == "keep")   tapeDeck.keepLast (30.0);
    else if (target.startsWith ("snapshot"))
        recallSnapshot (target.getTrailingIntValue() - 1);
}

void MainComponent::showMidiMenu()
{
    juce::PopupMenu clockOut;
    clockOut.addItem (1000, "Off", true, midi.getClockOutDevice().isEmpty());
    const auto outputs = juce::MidiOutput::getAvailableDevices();
    for (int i = 0; i < outputs.size(); ++i)
        clockOut.addItem (1001 + i, outputs[i].name, true, outputs[i].identifier == midi.getClockOutDevice());

    juce::PopupMenu inputs;
    for (const auto& name : midi.inputNames())
        inputs.addItem (-1, name, false);
    if (midi.inputNames().isEmpty())
        inputs.addItem (-1, "No MIDI inputs found", false);

    juce::PopupMenu menu;
    menu.addItem (1, "MIDI learn", true, learnMode);
    menu.addSubMenu ("Listening to", inputs);
    menu.addSeparator();
    menu.addSubMenu ("Send MIDI clock to", clockOut);
    menu.addItem (2, "Follow incoming MIDI clock", true, midi.isFollowingClockIn());
    menu.addSeparator();
    menu.addItem (3, "Save mappings as template...");
    menu.addItem (4, "Load mapping template...");
    menu.addItem (5, "Clear all mappings (" + juce::String (midi.mappingCount()) + ")", midi.mappingCount() > 0);

    juce::Component::SafePointer<MainComponent> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&midiButton), [safe, outputs] (int r)
    {
        if (safe == nullptr || r == 0)
            return;

        auto& m = safe->midi;

        if (r == 1) safe->setLearnMode (! safe->learnMode);
        if (r == 2) m.setFollowClockIn (! m.isFollowingClockIn());
        if (r == 5) { m.clearMappings(); safe->showMessage ("All MIDI mappings cleared"); }
        if (r == 1000) m.setClockOutDevice ({});
        if (r > 1000 && r - 1001 < outputs.size())
        {
            m.setClockOutDevice (outputs[r - 1001].identifier);
            safe->showMessage ("Sending MIDI clock to " + outputs[r - 1001].name);
        }

        if (r == 3 || r == 4)
        {
            const auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
            safe->chooser = std::make_unique<juce::FileChooser> (r == 3 ? "Save MIDI mappings" : "Load MIDI mappings",
                                                                 folder.getChildFile ("F13LD controller.f13ldmidi"), "*.f13ldmidi");
            const int chooserFlags = r == 3 ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting
                                     : juce::FileBrowserComponent::openMode;

            safe->chooser->launchAsync (chooserFlags | juce::FileBrowserComponent::canSelectFiles, [safe, r] (const juce::FileChooser& fc)
            {
                if (safe == nullptr || fc.getResult() == juce::File())
                    return;

                const auto file = fc.getResult().withFileExtension (".f13ldmidi");
                const bool ok = r == 3 ? safe->midi.exportMappings (file) : safe->midi.importMappings (file);
                safe->showMessage ((ok ? (r == 3 ? "Saved " : "Loaded ") : "Could not read ") + file.getFileName());
            });
        }
    });
}

void MainComponent::updateSyncState()
{
    // Tempo shown follows whoever leads: Link, MIDI clock in, or the slider.
    const bool external = link.isEnabled() || midi.clockInActive();
    tempoSlider.setEnabled (! midi.clockInActive());

    if (external)
    {
        const double bpm = engine.currentTempo();
        if (std::abs (bpm - tempoSlider.getValue()) > 0.05)
        {
            tempoSlider.setValue (bpm, juce::dontSendNotification);
            if (std::abs (bpm - field.getTempo()) > 0.05)
                field.setTempo (bpm); // keeps sessions and RND in step
        }
    }

    linkButton.setToggleState (link.isEnabled(), juce::dontSendNotification);
    linkButton.setButtonText (link.isEnabled() ? "LINK " + juce::String (link.peers()) : juce::String ("LINK"));
}
