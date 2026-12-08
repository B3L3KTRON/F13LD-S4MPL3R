#pragma once

#include "FieldView.h"
#include "Theme.h"

#include <f13ld/Engine.h>
#include <f13ld/FieldModel.h>
#include <f13ld/SampleData.h>

#include <juce_audio_utils/juce_audio_utils.h>

#include <vector>

class MainComponent : public juce::AudioAppComponent,
                      public juce::FileDragAndDropTarget,
                      private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    // Audio
    void prepareToPlay (int samplesPerBlockExpected, double sampleRate) override;
    void getNextAudioBlock (const juce::AudioSourceChannelInfo& info) override;
    void releaseResources() override;

    // UI
    void paint (juce::Graphics& g) override;
    void resized() override;

    // Drag and drop of audio files
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    /** Opens files or folders from the command line or Finder, around the field centre. */
    void openFiles (const juce::StringArray& paths);

private:
    void timerCallback() override;
    void placeFiles (const juce::StringArray& paths, juce::Point<double> centre);

    /** Reads a file into the pool on the message thread. Returns the slot or -1.
        v1 skeleton: a background loader thread with slicing and analysis follows. */
    int loadIntoPool (const juce::File& file);

    void applyTheme (int index);
    void showAudioSettings();
    void setupSlider (juce::Slider& s, juce::Label& l, const juce::String& name);

    f13ld::Engine engine;
    f13ld::SamplePool pool;
    f13ld::FieldModel field { engine, static_cast<std::uint64_t> (juce::Time::currentTimeMillis()) };

    juce::AudioFormatManager formats;

    std::vector<float> scratchL, scratchR;

    FieldView fieldView { field, engine, pool };

    juce::TextButton playButton { "ON" }, clearButton { "CLR" }, audioButton { "AUDIO" };
    juce::ComboBox themeBox;
    juce::Slider tempoSlider, loopSlider, volumeSlider;
    juce::Label tempoLabel, loopLabel, volumeLabel, statusLabel;

    int themeIndex = 1;
    bool playing = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
