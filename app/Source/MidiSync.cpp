#include "MidiSync.h"

#include <cmath>

namespace
{
    juce::File settingsFile()
    {
        auto folder = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("F13LD S4MPL3R");
        folder.createDirectory();
        return folder.getChildFile ("midi.json");
    }
}

juce::String MidiSync::Source::describe() const
{
    return (isNote ? "Note " : "CC ") + juce::String (number) + " / ch " + juce::String (channel);
}

MidiSync::MidiSync() : juce::Thread ("F13LD MIDI clock")
{
    load();
    rescanInputs();
    startTimer (3000);
    startThread (juce::Thread::Priority::highest);
}

MidiSync::~MidiSync()
{
    *alive = false;
    stopTimer();
    stopThread (1000);

    for (auto& in : inputs)
        in->stop();
}

//==============================================================================
void MidiSync::rescanInputs()
{
    const auto devices = juce::MidiInput::getAvailableDevices();

    for (const auto& d : devices)
    {
        if (openInputIds.contains (d.identifier))
            continue;

        if (auto in = juce::MidiInput::openDevice (d.identifier, this))
        {
            in->start();
            inputs.push_back (std::move (in));
            openInputIds.add (d.identifier);
        }
    }
}

juce::StringArray MidiSync::inputNames() const
{
    juce::StringArray names;
    for (const auto& in : inputs)
        names.add (in->getName());
    return names;
}

void MidiSync::timerCallback()
{
    rescanInputs();

    // Re-open the clock output if it went away and came back.
    if (clockOutId.isNotEmpty())
    {
        const juce::ScopedLock sl (clockOutLock);
        if (clockOut == nullptr)
            clockOut = juce::MidiOutput::openDevice (clockOutId);
    }
}

//==============================================================================
void MidiSync::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m)
{
    // Clock is handled right here, with atomics: low latency, no allocation.
    if (m.isMidiClock())
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (inPrevTickMs > 0.0)
        {
            const double interval = now - inPrevTickMs;
            if (interval > 2.0 && interval < 100.0) // 25 to 1250 BPM
            {
                inSmoothedInterval = inSmoothedInterval <= 0.0 ? interval : inSmoothedInterval + (interval - inSmoothedInterval) * 0.08;
                inBpm.store (60000.0 / (inSmoothedInterval * 24.0), std::memory_order_relaxed);
            }
        }
        inPrevTickMs = now;
        inLastTickMs.store (now, std::memory_order_relaxed);
        inTicks.fetch_add (1, std::memory_order_relaxed);
        return;
    }

    if (m.isMidiStart())
    {
        inTicks.store (0, std::memory_order_relaxed);
        inPrevTickMs = 0.0;
    }

    if (m.isActiveSense())
        return;

    // Everything else: on the message thread.
    juce::MessageManager::callAsync ([this, m, guard = alive]
    {
        if (*guard)
            handleOnMessageThread (m);
    });
}

void MidiSync::handleOnMessageThread (const juce::MidiMessage& m)
{
    if (m.isMidiStart() || m.isMidiContinue() || m.isMidiStop())
    {
        if (followClockIn && onClockStartStop)
            onClockStartStop (! m.isMidiStop());
        return;
    }

    Source src;
    float value = 0.0f;
    bool press = false;

    if (m.isController())
    {
        src = { m.getChannel(), false, m.getControllerNumber() };
        value = static_cast<float> (m.getControllerValue()) / 127.0f;
    }
    else if (m.isNoteOn())
    {
        src = { m.getChannel(), true, m.getNoteNumber() };
        value = static_cast<float> (m.getVelocity()) / 127.0f;
        press = true;
    }
    else
    {
        return;
    }

    // Learn: the next control that moves gets the armed target.
    if (learnTarget.isNotEmpty())
    {
        for (auto it = mappings.begin(); it != mappings.end();)
            it = it->second == learnTarget ? mappings.erase (it) : std::next (it);

        mappings[src] = learnTarget;
        const auto target = learnTarget;
        learnTarget.clear();
        save();

        if (onLearned)
            onLearned (target, src);
        return;
    }

    const auto it = mappings.find (src);
    if (it == mappings.end() || ! onControl)
        return;

    // A CC acts as a press when it crosses the middle upwards (buttons send 0/127).
    if (! src.isNote)
    {
        const int now = m.getControllerValue();
        const int before = lastValue.count (it->second) ? lastValue[it->second] : 0;
        press = before < 64 && now >= 64;
        lastValue[it->second] = now;
    }

    onControl (it->second, value, press);
}

//==============================================================================
void MidiSync::removeMapping (const juce::String& target)
{
    for (auto it = mappings.begin(); it != mappings.end();)
        it = it->second == target ? mappings.erase (it) : std::next (it);
    save();
}

juce::String MidiSync::sourceFor (const juce::String& target) const
{
    for (const auto& [src, t] : mappings)
        if (t == target)
            return src.describe();
    return {};
}

juce::var MidiSync::mappingsToVar() const
{
    juce::Array<juce::var> list;
    for (const auto& [src, target] : mappings)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("target", target);
        o->setProperty ("channel", src.channel);
        o->setProperty ("type", src.isNote ? "note" : "cc");
        o->setProperty ("number", src.number);
        list.add (o);
    }

    auto* root = new juce::DynamicObject();
    root->setProperty ("format", "F13LD S4MPL3R MIDI mappings");
    root->setProperty ("mappings", list);
    root->setProperty ("clockOut", clockOutId);
    root->setProperty ("followClockIn", followClockIn);
    return juce::var (root);
}

void MidiSync::mappingsFromVar (const juce::var& v)
{
    if (auto* list = v["mappings"].getArray())
    {
        mappings.clear();
        for (const auto& o : *list)
        {
            Source src { static_cast<int> (o["channel"]), o["type"].toString() == "note", static_cast<int> (o["number"]) };
            if (src.channel >= 1 && src.channel <= 16 && src.number >= 0 && src.number <= 127)
                mappings[src] = o["target"].toString();
        }
    }
}

bool MidiSync::exportMappings (const juce::File& file) const
{
    return file.replaceWithText (juce::JSON::toString (mappingsToVar()));
}

bool MidiSync::importMappings (const juce::File& file)
{
    const auto v = juce::JSON::parse (file.loadFileAsString());
    if (! v.isObject() || v["mappings"].getArray() == nullptr)
        return false;

    mappingsFromVar (v);
    save();
    return true;
}

void MidiSync::save() const
{
    settingsFile().replaceWithText (juce::JSON::toString (mappingsToVar()));
}

void MidiSync::load()
{
    const auto file = settingsFile();
    if (! file.existsAsFile())
        return;

    const auto v = juce::JSON::parse (file.loadFileAsString());
    mappingsFromVar (v);
    followClockIn = static_cast<bool> (v.getProperty ("followClockIn", false));
    const auto out = v.getProperty ("clockOut", "").toString();
    if (out.isNotEmpty())
        setClockOutDevice (out);
}

//==============================================================================
// Clock out

void MidiSync::setClockOutDevice (const juce::String& identifier)
{
    {
        const juce::ScopedLock sl (clockOutLock);
        clockOut.reset();
        clockOutId = identifier;
        if (identifier.isNotEmpty())
            clockOut = juce::MidiOutput::openDevice (identifier);
    }
    save();
}

void MidiSync::publishTransport (double beat, double bpm, bool playing) noexcept
{
    pubBeat.store (beat, std::memory_order_relaxed);
    pubBpm.store (bpm, std::memory_order_relaxed);
    pubPlaying.store (playing, std::memory_order_relaxed);
    pubTime.store (juce::Time::getMillisecondCounterHiRes(), std::memory_order_release);
}

void MidiSync::run()
{
    long long sentTick = -1;
    bool wasPlaying = false;

    while (! threadShouldExit())
    {
        juce::Thread::sleep (1);

        const juce::ScopedLock sl (clockOutLock);
        if (clockOut == nullptr)
        {
            wasPlaying = false;
            continue;
        }

        const bool playing = pubPlaying.load (std::memory_order_relaxed);
        const double t = pubTime.load (std::memory_order_acquire);
        const double now = juce::Time::getMillisecondCounterHiRes();

        // Where the engine is now: last published beat, moved on by the tempo.
        const double beat = pubBeat.load (std::memory_order_relaxed)
                            + (now - t) / 60000.0 * pubBpm.load (std::memory_order_relaxed);
        const auto tick = static_cast<long long> (std::floor (beat * 24.0));

        if (playing && ! wasPlaying)
        {
            clockOut->sendMessageNow (juce::MidiMessage::midiStart());
            sentTick = tick - 1;
        }
        else if (! playing && wasPlaying)
        {
            clockOut->sendMessageNow (juce::MidiMessage::midiStop());
        }

        wasPlaying = playing;

        // Ticks run while stopped as well, so receivers can show the tempo.
        if (sentTick < 0 || tick - sentTick > 48 || tick < sentTick)
            sentTick = tick - 1; // jump (start, tempo change): no burst of ticks

        while (sentTick < tick)
        {
            clockOut->sendMessageNow (juce::MidiMessage::midiClock());
            ++sentTick;
        }
    }
}

//==============================================================================
// Clock in

bool MidiSync::clockInActive() const noexcept
{
    const double last = inLastTickMs.load (std::memory_order_relaxed);
    return followClockIn && last > 0.0 && juce::Time::getMillisecondCounterHiRes() - last < 500.0;
}

bool MidiSync::clockInTransport (double& beat, double& bpm) const noexcept
{
    if (! clockInActive())
        return false;

    bpm = inBpm.load (std::memory_order_relaxed);
    const double sinceTick = juce::Time::getMillisecondCounterHiRes() - inLastTickMs.load (std::memory_order_relaxed);
    // Between ticks, move on at the measured tempo, but never past the next tick.
    const double frac = juce::jlimit (0.0, 1.0, sinceTick / (60000.0 / (bpm * 24.0)));
    beat = (static_cast<double> (inTicks.load (std::memory_order_relaxed)) - 1.0 + frac) / 24.0;
    return true;
}
