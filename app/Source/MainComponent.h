#pragma once

#include "FieldView.h"
#include "SampleShelf.h"
#include "TapeDeck.h"
#include "Theme.h"

#include <f13ld/Engine.h>
#include <f13ld/FieldModel.h>
#include <f13ld/Recorder.h>
#include <f13ld/SampleData.h>

#include <juce_audio_utils/juce_audio_utils.h>

#include <vector>

class MainComponent : public juce::AudioAppComponent,
                      public juce::FileDragAndDropTarget,
                      public juce::DragAndDropContainer,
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
    void randomiseField();
    void removeSample (int slot);
    /** Loads files and folders into the pool. Returns the new slots. */
    std::vector<int> loadFiles (const juce::StringArray& paths);
    void showMessage (const juce::String& text);
    void showAudioSettings();
    void setupSlider (juce::Slider& s, juce::Label& l, const juce::String& name);

    f13ld::Engine engine;
    f13ld::SamplePool pool;
    f13ld::FieldModel field { engine, static_cast<std::uint64_t> (juce::Time::currentTimeMillis()) };

    f13ld::Recorder recorder { 180.0, 8.0 }; // 3 min retro buffer, 8 s disk FIFO

    juce::AudioFormatManager formats;

    std::vector<float> scratchL, scratchR;

    FieldView fieldView { field, engine, pool };
    SampleShelf shelf { pool };

    TapeDeck tapeDeck { recorder };
    juce::TooltipWindow tooltips { this, 600 };

    juce::TextButton playButton { "ON" }, clearButton { "CLR" }, randomButton { "RND" }, audioButton { "AUDIO" };
    juce::ComboBox themeBox;
    juce::Slider tempoSlider, loopSlider, volumeSlider;
    juce::Label tempoLabel, loopLabel, volumeLabel, statusLabel;

    juce::String message;
    juce::int64 messageUntil = 0;

    int themeIndex = 1;
    bool playing = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
