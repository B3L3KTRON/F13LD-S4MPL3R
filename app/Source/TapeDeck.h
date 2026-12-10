#pragma once

#include "Theme.h"

#include <f13ld/Recorder.h>
#include <f13ld/StemRecorder.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

/** Recording, drawn as a minimal cassette.

    - REC starts and stops a recording of the master output.
    - KEEP saves the last 30 s, 1 min or 3 min from the retro buffer,
      which is always running: a good moment can be kept after it happened.
    - Click the cassette to show the recordings folder.

    The reels turn while recording; tape moves from the left reel to the
    right one as the take grows. */
class TapeDeck : public juce::Component,
                 public juce::SettableTooltipClient,
                 private juce::Timer
{
public:
    TapeDeck (f13ld::Recorder& recorder, f13ld::StemRecorder& stems);

    /** Stems mode: REC writes every player, the returns and the master into
        one folder. The owner connects and disconnects the engine. */
    std::function<void()> onStemsStarted, onStemsStopping;
    bool isStemsMode() const noexcept { return stemsMode; }
    bool isAnyRecording() const noexcept { return recorder.isRecording() || stems.isRecording(); }
    ~TapeDeck() override;

    void setTheme (const Theme& t);

    /** Short messages for the status line ("Saved ..."). */
    std::function<void (const juce::String&)> onMessage;

    static juce::File recordingsFolder();

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent& e) override;

    /** For MIDI control. */
    void toggleRecording();
    void keepLast (double seconds);
    juce::Rectangle<int> recBounds() const { return recButton.getBounds(); }
    juce::Rectangle<int> keepBounds() const { return keepButton.getBounds(); }

private:
    void timerCallback() override;
    void showKeepMenu();
    void drawCassette (juce::Graphics& g, juce::Rectangle<float> r);
    void drawReel (juce::Graphics& g, juce::Point<float> centre, float hubRadius, float packRadius, float angle);

    static juce::File newFile (const juce::String& kind);
    static juce::String formatTime (double seconds);

    f13ld::Recorder& recorder;
    f13ld::StemRecorder& stems;
    bool stemsMode = false;
    juce::File stemsFolder;
    void showRecMenu();
    Theme theme = allThemes()[0];

    juce::TextButton recButton { "REC" }, keepButton { "KEEP" };
    juce::Rectangle<float> cassetteArea;

    float reelAngle = 0.0f;
    double lastTakeSeconds = 0.0;
    int blink = 0;

    static constexpr double tapeLengthSeconds = 600.0; // one "side": reels full/empty

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TapeDeck)
};
