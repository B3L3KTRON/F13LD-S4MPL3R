#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <vector>

/** MIDI for F13LD S4MPL3R: every input is listened to, controls are mapped
    by MIDI learn, and the transport can send or follow MIDI clock.

    Threads: MIDI callbacks arrive on a MIDI thread. Clock messages are
    handled there with atomics; everything else is passed to the message
    thread. The clock-out thread sends 24 ticks per quarter note, locked to
    the engine's beat. */
class MidiSync : private juce::MidiInputCallback,
                 private juce::Timer,
                 private juce::Thread
{
public:
    /** A controller source: channel 1-16, CC or note, number 0-127. */
    struct Source
    {
        int channel = 1;
        bool isNote = false;
        int number = 0;

        bool operator< (const Source& o) const noexcept
        {
            return std::tie (channel, isNote, number) < std::tie (o.channel, o.isNote, o.number);
        }
        juce::String describe() const;
    };

    MidiSync();
    ~MidiSync() override;

    // Mapping ----------------------------------------------------------------
    /** Called on the message thread: target ID, value 0..1, and whether it is a press. */
    std::function<void (const juce::String& target, float value, bool press)> onControl;
    /** Called when learn mode assigned a source (for a status message). */
    std::function<void (const juce::String& target, const Source& source)> onLearned;

    void setLearnTarget (const juce::String& target) { learnTarget = target; }
    const juce::String& getLearnTarget() const noexcept { return learnTarget; }
    void removeMapping (const juce::String& target);
    void clearMappings() { mappings.clear(); save(); }
    juce::String sourceFor (const juce::String& target) const;
    int mappingCount() const noexcept { return static_cast<int> (mappings.size()); }

    juce::var mappingsToVar() const;
    void mappingsFromVar (const juce::var& v);
    bool exportMappings (const juce::File& file) const;
    bool importMappings (const juce::File& file);

    // Clock ------------------------------------------------------------------
    /** Where the engine is, published by the audio thread (beat, ms timestamp). */
    void publishTransport (double beat, double bpm, bool playing) noexcept;

    void setClockOutDevice (const juce::String& identifier); // empty = off
    juce::String getClockOutDevice() const { return clockOutId; }

    void setFollowClockIn (bool follow) { followClockIn = follow; save(); }
    bool isFollowingClockIn() const noexcept { return followClockIn; }

    /** True while MIDI clock is coming in (and being followed). */
    bool clockInActive() const noexcept;
    /** For the audio thread: beat and tempo from incoming clock, interpolated to now. */
    bool clockInTransport (double& beat, double& bpm) const noexcept;

    /** Start / stop from incoming clock, on the message thread. */
    std::function<void (bool start)> onClockStartStop;

    juce::StringArray inputNames() const;

private:
    void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message) override;
    void timerCallback() override;  // rescans devices
    void run() override;            // clock out
    void handleOnMessageThread (const juce::MidiMessage& m);
    void rescanInputs();
    void save() const;
    void load();

    std::shared_ptr<bool> alive = std::make_shared<bool> (true); // guards async calls after destruction
    std::vector<std::unique_ptr<juce::MidiInput>> inputs;
    juce::StringArray openInputIds;

    std::map<Source, juce::String> mappings;   // source -> target
    std::map<juce::String, int> lastValue;     // for press detection on CCs
    juce::String learnTarget;

    // Clock out
    juce::String clockOutId;
    std::unique_ptr<juce::MidiOutput> clockOut;
    juce::CriticalSection clockOutLock;        // guards clockOut (never taken on the audio thread)
    std::atomic<double> pubBeat { 0.0 }, pubBpm { 120.0 }, pubTime { 0.0 };
    std::atomic<bool> pubPlaying { false };

    // Clock in
    bool followClockIn = false;
    std::atomic<long long> inTicks { 0 };
    std::atomic<double> inLastTickMs { 0.0 }, inBpm { 120.0 };
    double inPrevTickMs = 0.0, inSmoothedInterval = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiSync)
};
