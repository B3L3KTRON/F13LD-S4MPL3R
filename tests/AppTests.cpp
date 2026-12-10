// App-level tests: session files and the background sample loader.
// Built with JUCE (console app), run by CTest and CI.

#include "../app/Source/SampleLoader.h"
#include "../app/Source/Session.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include <cmath>
#include <cstdio>

namespace
{
int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (! (cond)) {                                                          \
            std::printf ("  FAILED %s:%d  %s\n", __FILE__, __LINE__, #cond);    \
            ++failures;                                                          \
        }                                                                        \
    } while (false)

void run (const char* name, const std::function<void()>& test)
{
    const int before = failures;
    test();
    std::printf ("%s %s\n", failures == before ? "[ ok ]" : "[FAIL]", name);
}

/** Writes a WAV with `hits` decaying bursts, 0.35 s apart. */
juce::File writeHits (int hits)
{
    const double rate = 48000.0;
    juce::AudioBuffer<float> buffer (1, static_cast<int> (rate * (0.1 + 0.35 * hits)));
    buffer.clear();
    juce::Random r (4);

    for (int k = 0; k < hits; ++k)
    {
        const int at = static_cast<int> ((0.05 + 0.35 * k) * rate);
        for (int i = 0; i < static_cast<int> (0.25 * rate) && at + i < buffer.getNumSamples(); ++i)
            buffer.setSample (0, at + i, (r.nextFloat() * 2.0f - 1.0f) * 0.7f * std::exp (-static_cast<float> (i) / (0.04f * static_cast<float> (rate))));
    }

    auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("f13ld_hits.wav");
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (new juce::FileOutputStream (file), rate, 1, 24, {}, 0));
    writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    return file;
}

/** Runs the message loop until `done` or a timeout. */
bool waitFor (const std::function<bool()>& done, int ms = 10000)
{
    const auto end = juce::Time::getMillisecondCounter() + static_cast<juce::uint32> (ms);
    while (! done() && juce::Time::getMillisecondCounter() < end)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    return done();
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;

    run ("session JSON keeps the whole field", []
    {
        SessionData s;
        f13ld::FieldModel::PlayerObject p;
        p.id = 3; p.x = 0.25; p.y = 0.75; p.sampleSlot = 1; p.speed = 0.5; p.changeProbability = 0.1;
        s.field.players.push_back (p);

        f13ld::FieldModel::ClockObject k;
        k.id = 2; k.division = 16; k.stepMode = true; k.stepCount = 32; k.radius = 0.3;
        k.pattern[5].on = true; k.pattern[5].semitones = -7.0; k.pattern[5].probability = 50; k.pattern[5].level = 0.4;
        s.field.clocks.push_back (k);

        f13ld::FieldModel::ZoneObject z;
        z.id = 1; z.type = f13ld::FxType::reverb; z.amount = 0.75;
        s.field.zones.push_back (z);

        f13ld::FieldModel::SweepObject sw;
        sw.id = 0; sw.bars = 3; sw.pendulum = true; sw.clockwise = false; sw.gateBeats = 0.25;
        s.field.sweeps.push_back (sw);

        s.field.tempo = 97.5;
        s.samples.push_back ({ 1, "/music/a.wav", "a", 0.5, 1.25 });
        s.snapshots[2] = s.field;
        s.volumeDb = -6.0;
        s.theme = 0;

        juce::String error;
        const auto back = SessionData::fromJson (s.toJson(), error);
        CHECK (back.has_value());
        if (! back)
            return;

        CHECK (f13ld::FieldModel::sameField (back->field, s.field));
        CHECK (back->snapshots[2].has_value() && ! back->snapshots[0].has_value());
        CHECK (back->samples.size() == 1 && std::abs (back->samples[0].sliceEnd - 1.25) < 1.0e-9);
        CHECK (std::abs (back->volumeDb - -6.0) < 1.0e-9 && back->theme == 0);
    });

    run ("broken or newer session files are refused", []
    {
        juce::String error;
        CHECK (! SessionData::fromJson ("{ not json", error).has_value());
        CHECK (! SessionData::fromJson ("{\"version\": 99}", error).has_value());
    });

    run ("loader: whole file with timbre, then sliced at the attacks", []
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        SampleLoader loader (formats);
        const auto file = writeHits (6);

        std::vector<f13ld::SampleRef> whole, slices;
        bool wholeDone = false, slicesDone = false;

        loader.load ({ file, 0.0, 0.0, false }, [&] (std::vector<f13ld::SampleRef> s, const juce::String&) { whole = s; wholeDone = true; });
        loader.load ({ file, 0.0, 0.0, true }, [&] (std::vector<f13ld::SampleRef> s, const juce::String&) { slices = s; slicesDone = true; });

        CHECK (waitFor ([&] { return wholeDone && slicesDone; }));
        CHECK (whole.size() == 1);
        CHECK (slices.size() == 6);
        CHECK (loader.pending() == 0);

        if (whole.size() == 1)
        {
            CHECK (whole[0]->brightnessHz > 3000.0);   // noise bursts are bright
            CHECK (whole[0]->noisiness > 0.3);
            CHECK (whole[0]->path == file.getFullPathName().toStdString());
        }

        // Each slice knows its region, and loading that region gives the same audio.
        if (slices.size() == 6)
        {
            CHECK (std::abs (slices[1]->sliceStart - 0.40) < 0.015);
            std::vector<f13ld::SampleRef> again;
            bool done = false;
            loader.load ({ file, slices[1]->sliceStart, slices[1]->sliceEnd, false },
                         [&] (std::vector<f13ld::SampleRef> s, const juce::String&) { again = s; done = true; });
            CHECK (waitFor ([&] { return done; }));
            CHECK (again.size() == 1 && std::llabs (static_cast<long long> (again[0]->length()) - static_cast<long long> (slices[1]->length())) <= 2);
        }
    });

    run ("loader reports unreadable files", []
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        SampleLoader loader (formats);
        juce::String err;
        bool done = false;
        loader.load ({ juce::File ("/nonexistent/x.wav") }, [&] (std::vector<f13ld::SampleRef> s, const juce::String& e)
        {
            CHECK (s.empty());
            err = e;
            done = true;
        });
        CHECK (waitFor ([&] { return done; }));
        CHECK (err.isNotEmpty());
    });

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILURES", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
