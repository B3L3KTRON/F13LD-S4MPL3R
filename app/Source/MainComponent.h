#pragma once

#include "FieldView.h"
#include "LinkSync.h"
#include "MidiSync.h"
#include "SampleShelf.h"
#include "Session.h"
#include "SnapshotBar.h"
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

    /** Opens files or folders from the command line or Finder, around the field centre.
        A session file (.f13ld) is loaded as a session. */
    void openFiles (const juce::StringArray& paths);

    bool keyPressed (const juce::KeyPress& key) override;
    void mouseUp (const juce::MouseEvent& e) override;

    /** Writes the "last session" file and removes the crash autosave. Call on quit. */
    void saveOnQuit();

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

    // Sessions, undo, snapshots (MainSession.cpp) ------------------------------
    void pushUndo (bool coalesce = false);
    void undo();
    void redo();
    void afterFieldChange();   // sliders and views follow the field after undo, recall, load

    void storeSnapshot (int slot);
    void recallSnapshot (int slot);
    void clearSnapshot (int slot);
    void advanceMorph();

    SessionData buildSession() const;
    bool applySession (const SessionData& session, const juce::File& sessionFile);
    bool writeSession (const juce::File& file);
    bool readSession (const juce::File& file);
    void saveSession (bool askForFile);
    void openSessionDialog();
    void autosaveIfChanged();
    void offerCrashRestore();

    static juce::File appDataFolder();
    static juce::File autosaveFile() { return appDataFolder().getChildFile ("autosave.f13ld"); }
    static juce::File lastSessionFile() { return appDataFolder().getChildFile ("last session.f13ld"); }

    // MIDI and sync (MainMidi.cpp) ------------------------------------------------
    class LearnOverlay;
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> learnTargets() const;
    void setLearnMode (bool on);
    void handleMidiControl (const juce::String& target, float value, bool press);
    void showMidiMenu();
    void updateSyncState();

    /** Loads a file (or a region of it, in seconds) into the pool. Returns the slot or -1. */
    int loadIntoPool (const juce::File& file, double sliceStart, double sliceEnd);

    f13ld::Engine engine;
    f13ld::SamplePool pool;
    f13ld::FieldModel field { engine, static_cast<std::uint64_t> (juce::Time::currentTimeMillis()) };

    f13ld::Recorder recorder { 180.0, 8.0 }; // 3 min retro buffer, 8 s disk FIFO
    f13ld::StemRecorder stems;

    juce::AudioFormatManager formats;

    std::vector<float> scratchL, scratchR;

    FieldView fieldView { field, engine, pool };
    SampleShelf shelf { pool };

    TapeDeck tapeDeck { recorder, stems };
    juce::TooltipWindow tooltips { this, 600 };

    SnapshotBar snapshotBar;

    MidiSync midi;
    LinkSync link;
    std::unique_ptr<LearnOverlay> learnOverlay;
    bool learnMode = false;
    double outputLatencySeconds = 0.0;

    juce::TextButton playButton { "ON" }, clearButton { "CLR" }, randomButton { "RND" }, audioButton { "AUDIO" },
                     saveButton { "SAVE" }, loadButton { "LOAD" }, midiButton { "MIDI" }, linkButton { "LINK" };
    juce::ComboBox themeBox;
    juce::Slider tempoSlider, loopSlider, volumeSlider;
    juce::Label tempoLabel, loopLabel, volumeLabel, statusLabel;

    juce::String message;
    juce::int64 messageUntil = 0;

    int themeIndex = 1;
    bool playing = false;

    std::vector<f13ld::FieldModel::State> undoStack, redoStack;
    juce::int64 lastCoalescedEdit = 0;
    static constexpr std::size_t maxUndo = 200;

    std::array<std::optional<f13ld::FieldModel::State>, SnapshotBar::slots> snapshots;
    f13ld::FieldModel::State morphFrom, morphTo;
    juce::int64 morphStart = 0;
    bool morphing = false;

    juce::File currentSessionFile;
    std::optional<f13ld::FieldModel::State> lastAutosaved;
    int autosaveCountdown = 0;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
