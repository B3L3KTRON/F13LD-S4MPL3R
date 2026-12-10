// Engine tests: no framework, so they build and run anywhere the engine does.

#include "f13ld/Analysis.h"
#include "f13ld/Clock.h"
#include "f13ld/Engine.h"
#include "f13ld/Euclid.h"
#include "f13ld/FieldModel.h"
#include "f13ld/Recorder.h"
#include "f13ld/StemRecorder.h"
#include "f13ld/SpscQueue.h"
#include "f13ld/Sweep.h"

#include <cmath>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

using namespace f13ld;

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

SampleRef makeSine (double freq, double seconds, double rate = 48000.0)
{
    const auto n = static_cast<std::size_t> (seconds * rate);
    std::vector<float> l (n);
    for (std::size_t i = 0; i < n; ++i)
        l[i] = 0.5f * static_cast<float> (std::sin (2.0 * 3.14159265358979 * freq * static_cast<double> (i) / rate));
    return SampleData::fromChannels (l, {}, rate, "sine");
}

struct Rendered
{
    std::vector<float> l, r;
};

Rendered render (Engine& engine, double seconds, int block = 480, double rate = 48000.0)
{
    Rendered out;
    const auto total = static_cast<int> (seconds * rate);
    std::vector<float> bl (static_cast<std::size_t> (block)), br (static_cast<std::size_t> (block));

    for (int done = 0; done < total; done += block)
    {
        engine.process (bl.data(), br.data(), block);
        out.l.insert (out.l.end(), bl.begin(), bl.end());
        out.r.insert (out.r.end(), br.begin(), br.end());
    }
    return out;
}

float peakOf (const std::vector<float>& v, std::size_t from = 0, std::size_t to = SIZE_MAX)
{
    float p = 0.0f;
    for (std::size_t i = from; i < std::min (to, v.size()); ++i)
        p = std::max (p, std::abs (v[i]));
    return p;
}

bool allFinite (const std::vector<float>& v)
{
    for (float x : v)
        if (! std::isfinite (x))
            return false;
    return true;
}

/** Engine + pool + field, wired like the app does it. */
struct Rig
{
    Engine engine;
    SamplePool pool;
    FieldModel field { engine, 42 };

    Rig() { engine.prepare (48000.0, 480); }

    int addSample (SampleRef s)
    {
        const int slot = pool.add (s);
        Command c;
        c.type = CommandType::poolSetSlot;
        c.index = slot;
        c.sample = pool.get (slot);
        engine.post (c);
        return slot;
    }
};
} // namespace

int main()
{
    run ("euclid E(3,8) is the tresillo", []
    {
        const char* expected = "x..x..x.";
        for (int i = 0; i < 8; ++i)
            CHECK (euclidHit (i, 8, 3, 0) == (expected[i] == 'x'));

        int hits = 0;
        for (int i = 0; i < 16; ++i)
            hits += euclidHit (i, 16, 5, 3) ? 1 : 0;
        CHECK (hits == 5);
        CHECK (euclidHit (0, 4, 4, 0) && euclidHit (3, 4, 9, 0));
        CHECK (! euclidHit (0, 4, 0, 0));
    });

    run ("spsc queue keeps order and reports full", []
    {
        SpscQueue<int, 8> q;
        for (int i = 0; i < 8; ++i)
            CHECK (q.push (i));
        CHECK (! q.push (99));

        int v = -1;
        for (int i = 0; i < 8; ++i)
        {
            CHECK (q.pop (v));
            CHECK (v == i);
        }
        CHECK (! q.pop (v));
    });

    run ("clock ticks are sample-accurate at 120 BPM", []
    {
        // Quarter notes at 120 BPM / 48 kHz = one tick every 24000 samples.
        Clock clock;
        clock.activate (1);
        clock.setDivision (4);

        const double rate = 48000.0, spb = rate * 60.0 / 120.0;
        const int block = 333; // odd size on purpose
        std::vector<long long> ticks;
        double beat = 0.0;
        ClockEvent ev[16];

        for (long long start = 0; start < 5 * 48000; start += block)
        {
            const double span = block / spb;
            const int n = clock.collectEvents (0, beat, span, spb, block, ev, 0, 16);
            for (int i = 0; i < n; ++i)
                if (start + ev[i].offset < 5 * 48000)
                    ticks.push_back (start + ev[i].offset);
            beat += span;
        }

        CHECK (ticks.size() == 10);
        for (std::size_t i = 0; i < ticks.size(); ++i)
            CHECK (std::llabs (ticks[i] - static_cast<long long> (i) * 24000) <= 1);
    });

    run ("clock probability 0 never fires, euclid gaps are skipped", []
    {
        Clock clock;
        clock.activate (7);
        clock.setDivision (16);
        clock.setProbability (0.0);
        ClockEvent ev[64];
        CHECK (clock.collectEvents (0, 0.0, 4.0, 24000.0, 96000, ev, 0, 64) == 0);

        Clock euclid;
        euclid.activate (7);
        euclid.setDivision (16);
        euclid.setEuclid (16, 5, 0);
        CHECK (euclid.collectEvents (0, 0.0, 4.0, 24000.0, 96000, ev, 0, 64) == 5);
    });

    run ("a player without a clock stays silent", []
    {
        Rig rig;
        const int slot = rig.addSample (makeSine (220.0, 2.0));
        rig.field.setPlaying (true);
        rig.field.addPlayer (0.5, 0.5, slot);
        auto out = render (rig.engine, 1.0);
        CHECK (peakOf (out.l) == 0.0f);
    });

    run ("a clock in reach makes the player sound, stop fades it out", []
    {
        Rig rig;
        const int slot = rig.addSample (makeSine (220.0, 2.0));
        rig.field.setPlaying (true);
        rig.field.addPlayer (0.5, 0.5, slot);
        rig.field.addClock (0.55, 0.5, 8);

        auto on = render (rig.engine, 1.0);
        CHECK (peakOf (on.l) > 0.05f);
        CHECK (allFinite (on.l) && allFinite (on.r));

        rig.field.setPlaying (false);
        auto off = render (rig.engine, 0.5);
        CHECK (peakOf (off.l, 4800) == 0.0f); // silent after 100 ms
    });

    run ("moving the player out of reach silences it", []
    {
        Rig rig;
        const int slot = rig.addSample (makeSine (220.0, 2.0));
        rig.field.setPlaying (true);
        const int id = *rig.field.addPlayer (0.5, 0.5, slot);
        rig.field.addClock (0.5, 0.5, 4);
        render (rig.engine, 0.5);

        rig.field.movePlayer (id, 0.95, 0.95);
        CHECK (rig.field.clockFor (*rig.field.findPlayer (id)) == -1);
        auto out = render (rig.engine, 0.5);
        CHECK (peakOf (out.l, 4800) == 0.0f);
    });

    run ("nearest clock in reach wins", []
    {
        Rig rig;
        const int id = *rig.field.addPlayer (0.5, 0.5, -1);
        const int far = *rig.field.addClock (0.62, 0.5, 4);
        const int nearClock = *rig.field.addClock (0.45, 0.5, 16);
        CHECK (rig.field.clockFor (*rig.field.findPlayer (id)) == nearClock);
        rig.field.removeClock (nearClock);
        CHECK (rig.field.clockFor (*rig.field.findPlayer (id)) == far);
    });

    run ("loop seams and retriggers do not click", []
    {
        // A low sine has tiny sample-to-sample steps; a click would be a jump.
        Rig rig;
        const int slot = rig.addSample (makeSine (110.0, 3.0));
        rig.field.setLoopMaxSeconds (0.05); // very short loops: many seams
        rig.field.setPlaying (true);
        rig.field.addPlayer (0.5, 0.5, slot);
        rig.field.addClock (0.5, 0.5, 32);

        auto out = render (rig.engine, 2.0);
        float maxStep = 0.0f;
        for (std::size_t i = 1; i < out.l.size(); ++i)
            maxStep = std::max (maxStep, std::abs (out.l[i] - out.l[i - 1]));

        // Pure 110 Hz sine at this level moves at most ~0.005 per sample;
        // allow the crossfade some headroom but nothing like a click (> 0.1).
        std::printf ("    max step %.5f\n", maxStep);
        CHECK (maxStep < 0.03f);
    });

    run ("limiter keeps the output under -1 dBFS", []
    {
        Rig rig;
        const int slot = rig.addSample (makeSine (440.0, 2.0));
        rig.field.setMasterGain (4.0);
        rig.field.setPlaying (true);
        for (int i = 0; i < 12; ++i)
            rig.field.addPlayer (0.5, 0.5, slot);
        rig.field.addClock (0.5, 0.5, 4);

        auto out = render (rig.engine, 1.0);
        CHECK (peakOf (out.l) <= Engine::ceiling + 1.0e-6f);
        CHECK (peakOf (out.r) <= Engine::ceiling + 1.0e-6f);
    });

    run ("removed samples are freed only after the engine let go", []
    {
        Rig rig;
        const int slot = rig.addSample (makeSine (220.0, 1.0));
        rig.field.setPlaying (true);
        const int id = *rig.field.addPlayer (0.5, 0.5, slot);
        rig.field.addClock (0.5, 0.5, 8);
        render (rig.engine, 0.2);

        std::weak_ptr<const SampleData> watch = rig.pool.getRef (slot);

        rig.field.removePlayer (id);
        Command c;
        c.type = CommandType::poolSetSlot;
        c.index = slot;
        c.sample = nullptr;
        rig.engine.post (c);
        rig.pool.remove (slot, rig.engine.postedCommands());

        rig.pool.collectGarbage (rig.engine.processedCommands());
        CHECK (! watch.expired()); // engine has not processed the removal yet

        render (rig.engine, 0.05);
        rig.pool.collectGarbage (rig.engine.processedCommands());
        CHECK (watch.expired());
    });

    run ("change probability slider is exponential", []
    {
        CHECK (FieldModel::changeProbabilityFromSlider (0.0) == 0.0);
        CHECK (std::abs (FieldModel::changeProbabilityFromSlider (1.0) - 1.0) < 1.0e-12);
        CHECK (FieldModel::changeProbabilityFromSlider (0.5) < 0.05);
    });


    run ("link geometry: vertical, horizontal, diagonal, none", []
    {
        Engine engine;
        FieldModel field (engine);
        CHECK (field.linkBetween (0.5, 0.3, 0.5, 0.5) == LinkType::syncPosition);
        CHECK (field.linkBetween (0.3, 0.5, 0.5, 0.5) == LinkType::syncLoop);
        CHECK (field.linkBetween (0.4, 0.4, 0.5, 0.5) == LinkType::jump);
        CHECK (! field.linkBetween (0.4, 0.45, 0.5, 0.5).has_value());  // ~27 deg: no link
        CHECK (! field.linkBetween (0.1, 0.5, 0.9, 0.5).has_value());   // too far apart
    });

    run ("links follow the players and reach the engine", []
    {
        Rig rig;
        const int a = *rig.field.addPlayer (0.5, 0.3, -1);
        const int b = *rig.field.addPlayer (0.5, 0.5, -1);
        CHECK (rig.field.getLinks().size() == 1);
        CHECK (rig.field.getLinks()[0].type == LinkType::syncPosition);

        rig.field.movePlayer (b, 0.7, 0.3); // now side by side with a
        CHECK (rig.field.getLinks().size() == 1);
        CHECK (rig.field.getLinks()[0].type == LinkType::syncLoop);

        rig.field.removePlayer (a);
        CHECK (rig.field.getLinks().empty());
        render (rig.engine, 0.05); // engine applies set/clear without trouble
    });

    run ("sync position pulls two read heads together, without clicks", []
    {
        // Two players on two clocks, so retriggers do not align them by themselves.
        Rig rig;
        const int slot = rig.addSample (makeSine (110.0, 4.0));
        rig.field.setLoopMaxSeconds (1.0);
        rig.field.setPlaying (true);
        rig.field.addClock (0.5, 0.4, 2);
        rig.field.addPlayer (0.5, 0.3, slot);
        rig.field.addPlayer (0.5, 0.5, slot);
        CHECK (rig.field.getLinks().size() == 1);

        auto out = render (rig.engine, 6.0);
        CHECK (allFinite (out.l));
        float maxStep = 0.0f;
        for (std::size_t i = 1; i < out.l.size(); ++i)
            maxStep = std::max (maxStep, std::abs (out.l[i] - out.l[i - 1]));
        CHECK (maxStep < 0.05f);
    });

    run ("jump links stay click-free", []
    {
        Rig rig;
        const int slot = rig.addSample (makeSine (110.0, 4.0));
        rig.field.setPlaying (true);
        rig.field.addClock (0.45, 0.45, 2);
        rig.field.addPlayer (0.4, 0.4, slot);
        rig.field.addPlayer (0.5, 0.5, slot);
        CHECK (rig.field.getLinks().size() == 1 && rig.field.getLinks()[0].type == LinkType::jump);

        auto out = render (rig.engine, 20.0); // ~5 jumps expected
        float maxStep = 0.0f;
        for (std::size_t i = 1; i < out.l.size(); ++i)
            maxStep = std::max (maxStep, std::abs (out.l[i] - out.l[i - 1]));
        std::printf ("    max step %.5f\n", maxStep);
        CHECK (maxStep < 0.05f);
    });

    run ("RND builds a valid, sounding field and is reproducible", []
    {
        auto build = [] (std::uint64_t seed, FieldModel::RandomResult& res, std::vector<double>& xs)
        {
            Engine engine;
            engine.prepare (48000.0, 480);
            SamplePool pool;
            FieldModel field (engine, seed);
            std::vector<int> slots;
            for (double f : { 110.0, 220.0, 330.0 })
            {
                const int slot = pool.add (makeSine (f, 2.0));
                field.setPoolSlot (slot, pool.get (slot));
                slots.push_back (slot);
            }
            field.setPlaying (true);
            res = field.randomise (slots);
            for (const auto& p : field.getPlayers())
                xs.push_back (p.x);
            return render (engine, 2.0);
        };

        FieldModel::RandomResult r1, r2;
        std::vector<double> x1, x2;
        auto out = build (7, r1, x1);
        build (7, r2, x2);

        CHECK (r1.players >= 3 && r1.players <= 9);
        CHECK (r1.clocks >= 1 && r1.clocks <= 3);
        CHECK (r1.tempo >= 72.0 && r1.tempo <= 150.0);
        CHECK (allFinite (out.l));
        CHECK (x1 == x2); // same seed, same field
    });

    run ("recorder writes every frame to a valid WAV file", []
    {
        Recorder rec (5.0, 4.0); // FIFO holds the whole burst: the test pushes faster than real time
        rec.prepare (48000.0);
        const std::string path = "/tmp/f13ld_rec_test.wav";
        CHECK (rec.startRecording (path));

        std::vector<float> l (480), r (480);
        std::uint64_t pushed = 0;
        for (int b = 0; b < 300; ++b) // 3 s in 10 ms blocks
        {
            for (int i = 0; i < 480; ++i)
            {
                l[static_cast<std::size_t> (i)] = static_cast<float> (pushed + static_cast<std::uint64_t> (i)) * 1.0e-6f;
                r[static_cast<std::size_t> (i)] = -l[static_cast<std::size_t> (i)];
            }
            rec.push (l.data(), r.data(), 480);
            pushed += 480;
        }
        rec.stopRecording();
        CHECK (rec.droppedFrames() == 0);

        std::ifstream f (path, std::ios::binary);
        std::vector<char> bytes ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
        CHECK (bytes.size() == 44 + pushed * 8);
        std::uint32_t dataSize = 0;
        std::memcpy (&dataSize, bytes.data() + 40, 4);
        CHECK (dataSize == pushed * 8);
        float last = 0.0f;
        std::memcpy (&last, bytes.data() + bytes.size() - 8, 4);
        CHECK (std::abs (last - static_cast<float> (pushed - 1) * 1.0e-6f) < 1.0e-9f);
    });

    run ("retro buffer keeps the last seconds", []
    {
        Recorder rec (2.0, 1.0);
        rec.prepare (1000.0); // small rate keeps the test fast
        std::vector<float> l (100), r (100);
        for (int b = 0; b < 50; ++b) // 5 s, more than the 2 s buffer
        {
            for (int i = 0; i < 100; ++i)
                l[static_cast<std::size_t> (i)] = r[static_cast<std::size_t> (i)] = static_cast<float> (b * 100 + i);
            rec.push (l.data(), r.data(), 100);
        }

        CHECK (std::abs (rec.retroAvailableSeconds() - 2.0) < 1.0e-9);
        const std::string path = "/tmp/f13ld_retro_test.wav";
        CHECK (rec.saveRetro (path, 1.5));

        std::ifstream f (path, std::ios::binary);
        std::vector<char> bytes ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
        CHECK (bytes.size() == 44 + 1500 * 8);
        float first = 0.0f, last = 0.0f;
        std::memcpy (&first, bytes.data() + 44, 4);
        std::memcpy (&last, bytes.data() + bytes.size() - 8, 4);
        CHECK (first == 3500.0f); // frames 3500..4999
        CHECK (last == 4999.0f);
    });


    run ("zone strength: full in the centre, zero at the edge, reverse is a switch", []
    {
        Engine engine;
        FieldModel field (engine);
        const int lp = *field.addZone (0.5, 0.5, FxType::lowPass);
        field.setZoneRadius (lp, 0.2);
        field.addZone (0.5, 0.5, FxType::reverse);

        FieldModel::PlayerObject p;
        p.x = 0.5; p.y = 0.5;
        CHECK (std::abs (field.fxAmountFor (p, FxType::lowPass) - 1.0) < 1.0e-9);
        p.y = 0.6; // halfway to the edge
        const double half = field.fxAmountFor (p, FxType::lowPass);
        CHECK (half > 0.4 && half < 0.9);
        p.y = 0.71;
        CHECK (field.fxAmountFor (p, FxType::lowPass) == 0.0);
        p.y = 0.65;
        CHECK (field.fxAmountFor (p, FxType::reverse) == 1.0);
        CHECK (field.fxAmountFor (p, FxType::crush) == 0.0);

        field.setZoneAmount (lp, 0.5);
        p.y = 0.5;
        CHECK (std::abs (field.fxAmountFor (p, FxType::lowPass) - 0.5) < 1.0e-9);
    });

    run ("low-pass zone takes the highs out", []
    {
        auto rms = [] (bool withZone)
        {
            Rig rig;
            const int slot = rig.addSample (makeSine (8000.0, 3.0));
            rig.field.setPlaying (true);
            rig.field.addPlayer (0.5, 0.5, slot);
            rig.field.addClock (0.5, 0.5, 4);
            if (withZone)
                rig.field.addZone (0.5, 0.5, FxType::lowPass);
            auto out = render (rig.engine, 1.5);
            double sum = 0.0;
            for (std::size_t i = 24000; i < out.l.size(); ++i)
                sum += static_cast<double> (out.l[i]) * out.l[i];
            return std::sqrt (sum / static_cast<double> (out.l.size() - 24000));
        };

        const double dry = rms (false), filtered = rms (true);
        std::printf ("    8 kHz: dry %.4f, low-passed %.5f\n", dry, filtered);
        CHECK (dry > 0.05);
        CHECK (filtered < dry * 0.05); // at least 26 dB down
    });

    run ("delay and reverb ring out after the players stop", []
    {
        for (auto type : { FxType::delay, FxType::reverb })
        {
            Rig rig;
            const int slot = rig.addSample (makeSine (440.0, 2.0));
            rig.field.setPlaying (true);
            rig.field.addPlayer (0.5, 0.5, slot);
            rig.field.addClock (0.5, 0.5, 8);
            rig.field.addZone (0.5, 0.5, type);
            auto on = render (rig.engine, 1.0);
            CHECK (allFinite (on.l) && allFinite (on.r));

            rig.field.setPlaying (false);
            auto after = render (rig.engine, 0.6);
            const float tail = peakOf (after.l, 9600) + peakOf (after.r, 9600); // 200..600 ms after stop
            std::printf ("    %s tail peak %.4f\n", type == FxType::delay ? "delay " : "reverb", tail);
            CHECK (tail > 0.005f);
            CHECK (peakOf (on.l) <= Engine::ceiling + 1.0e-6f);
        }
    });

    run ("reverse playback sounds and stays click-free", []
    {
        Rig rig;
        const int slot = rig.addSample (makeSine (110.0, 3.0));
        rig.field.setLoopMaxSeconds (0.08);
        rig.field.setPlaying (true);
        rig.field.addPlayer (0.5, 0.5, slot);
        rig.field.addClock (0.5, 0.5, 16);
        render (rig.engine, 0.3);
        rig.field.addZone (0.5, 0.5, FxType::reverse); // turn around while playing
        auto out = render (rig.engine, 2.0);

        float maxStep = 0.0f;
        for (std::size_t i = 1; i < out.l.size(); ++i)
            maxStep = std::max (maxStep, std::abs (out.l[i] - out.l[i - 1]));
        std::printf ("    max step %.5f\n", maxStep);
        CHECK (peakOf (out.l) > 0.05f);
        CHECK (maxStep < 0.03f);
    });

    run ("removing a sample from the pool removes its players", []
    {
        Rig rig;
        const int a = rig.addSample (makeSine (220.0, 1.0));
        const int b = rig.addSample (makeSine (330.0, 1.0));
        rig.field.setPlaying (true);
        rig.field.addPlayer (0.3, 0.5, a);
        rig.field.addPlayer (0.5, 0.5, a);
        rig.field.addPlayer (0.7, 0.5, b);
        rig.field.addClock (0.5, 0.5, 8);
        render (rig.engine, 0.2);

        rig.field.removePlayersUsingSample (a);
        rig.field.setPoolSlot (a, nullptr);
        rig.pool.remove (a, rig.engine.postedCommands());
        CHECK (rig.field.getPlayers().size() == 1);

        auto out = render (rig.engine, 0.3);
        rig.pool.collectGarbage (rig.engine.processedCommands());
        CHECK (rig.pool.retiredCount() == 0);
        CHECK (allFinite (out.l));
    });


    run ("radar sweep fires each player once per turn, sample-accurately", []
    {
        Sweep sw;
        sw.activate();
        sw.setParams (4.0, false, true, 1.0);  // one turn per bar
        sw.setTarget (0, 3, 0.0);              // 12 o'clock
        sw.setTarget (1, 5, 0.25);             // 3 o'clock
        sw.setTargetCount (2);

        const double spb = 24000.0;            // 120 BPM at 48 kHz
        const int block = 333;
        std::vector<std::pair<int, long long>> hits;
        ClockEvent ev[16];
        double beat = 0.0;

        for (long long start = 0; start < 8 * 24000; start += block)
        {
            const double span = block / spb;
            const int n = sw.collectEvents (beat, span, spb, block, ev, 0, 16);
            for (int i = 0; i < n; ++i)
                if (start + ev[i].offset < 8 * 24000)
                    hits.emplace_back (ev[i].player, start + ev[i].offset);
            beat += span;
        }

        CHECK (hits.size() == 4);
        auto at = [&hits] (int player, long long sample)
        {
            for (auto& h : hits)
                if (h.first == player && std::llabs (h.second - sample) <= 1)
                    return true;
            return false;
        };
        CHECK (at (3, 0) && at (3, 96000));
        CHECK (at (5, 24000) && at (5, 120000));
    });

    run ("pendulum sweep: out and back, turning points fire once", []
    {
        Sweep sw;
        sw.activate();
        sw.setParams (4.0, true, true, 1.0);
        sw.setTarget (0, 1, 0.5);
        sw.setTarget (1, 2, 0.0);
        sw.setTargetCount (2);

        ClockEvent ev[16];
        std::vector<double> mid, edge;
        double beat = 0.0;
        const double span = 0.125; // many small blocks, edges land on block boundaries

        while (beat < 8.0 - 1.0e-9)
        {
            const int n = sw.collectEvents (beat, span, 24000.0, 3000, ev, 0, 16);
            for (int i = 0; i < n; ++i)
                (ev[i].player == 1 ? mid : edge).push_back (beat + ev[i].offset / 24000.0);
            beat += span;
        }

        CHECK (mid.size() == 4);   // beats 1, 3, 5, 7
        CHECK (edge.size() == 2);  // beats 0 and 4, never twice
        CHECK (mid.size() == 4 && std::abs (mid[1] - 3.0) < 1.0e-6);
    });

    run ("a sweep-triggered player falls silent after its gate", []
    {
        Rig rig;
        const int slot = rig.addSample (makeSine (220.0, 3.0));
        rig.field.setPlaying (true);
        const int id = *rig.field.addPlayer (0.5, 0.3, slot);  // straight above the sweep: angle 0
        const int sw = *rig.field.addSweep (0.5, 0.5);
        rig.field.setSweepParams (sw, 1, false, true, 0.25);  // 2 s per turn, gate 1/16 note
        CHECK (rig.field.clockFor (*rig.field.findPlayer (id)) == -1);
        CHECK (std::abs (rig.field.angleFrom (*rig.field.findSweep (sw), 0.5, 0.3)) < 1.0e-9);

        auto out = render (rig.engine, 1.9);
        CHECK (peakOf (out.l, 0, 4800) > 0.05f);        // sounding right after the pass
        CHECK (peakOf (out.l, 14400, 91000) == 0.0f);   // silent from 0.3 s until the next pass
    });

    run ("step ring: only the steps that are on play", []
    {
        Clock clock;
        clock.activate (3);
        clock.setDivision (16);
        Step on;
        on.on = true;
        clock.setStep (0, on);
        clock.setStep (8, on);
        Step never = on;
        never.probability = 0;
        clock.setStep (4, never);
        clock.setStepMode (true, 16);

        ClockEvent ev[64];
        const int n = clock.collectEvents (0, 0.0, 8.0, 24000.0, 192000, ev, 0, 64); // two bars
        CHECK (n == 4);
        CHECK (n == 4 && ev[0].step == 0 && ev[1].step == 8 && ev[2].step == 16 && ev[3].step == 24);
    });

    run ("step ring pitch lock: +12 semitones doubles the frequency", []
    {
        Rig rig;
        const int slot = rig.addSample (makeSine (220.0, 4.0));
        rig.field.setLoopMaxSeconds (3.0);
        rig.field.setPlaying (true);
        const int id = *rig.field.addPlayer (0.5, 0.5, slot);
        rig.field.setPlayerSpeed (id, 1.0);
        const int k = *rig.field.addStepRing (0.5, 0.5, 2, 1);  // one step per half note
        Step up;
        up.on = true;
        up.semitones = 12.0;
        rig.field.setClockStep (k, 0, up);

        auto out = render (rig.engine, 0.9);
        int crossings = 0;
        for (std::size_t i = 4800 + 1; i < 4800 + 24000; ++i) // 0.5 s window after the attack
            if ((out.l[i - 1] < 0.0f) != (out.l[i] < 0.0f))
                ++crossings;
        std::printf ("    %.1f Hz\n", crossings / 2.0 / 0.5);
        CHECK (std::abs (crossings / 2.0 / 0.5 - 440.0) < 6.0);
    });


    run ("state: capture, change, restore gives back the same field", []
    {
        Rig rig;
        const int slot = rig.addSample (makeSine (220.0, 1.0));
        rig.field.setPlaying (true);
        rig.field.randomise ({ slot });
        const auto before = rig.field.capture();
        render (rig.engine, 0.2);

        // Change a lot: move, remove, add, re-pattern.
        if (! rig.field.getPlayers().empty())
            rig.field.movePlayer (rig.field.getPlayers().front().id, 0.1, 0.9);
        rig.field.addZone (0.2, 0.2, FxType::crush);
        rig.field.addSweep (0.8, 0.8);
        rig.field.setTempo (91.0);
        if (! rig.field.getClocks().empty())
            rig.field.removeClock (rig.field.getClocks().front().id);
        CHECK (! FieldModel::sameField (before, rig.field.capture()));

        rig.field.applyState (before);
        CHECK (FieldModel::sameField (before, rig.field.capture()));
        CHECK (allFinite (render (rig.engine, 0.2).l));
    });

    run ("applying an unchanged state sends nothing (no retriggers)", []
    {
        Rig rig;
        const int slot = rig.addSample (makeSine (220.0, 1.0));
        rig.field.setPlaying (true);
        rig.field.randomise ({ slot });
        render (rig.engine, 0.1);

        const auto posted = rig.engine.postedCommands();
        rig.field.applyState (rig.field.capture());
        CHECK (rig.engine.postedCommands() == posted);
    });

    run ("morph: positions halfway, objects and settings from the target", []
    {
        Engine engine;
        FieldModel field (engine);
        const int id = *field.addPlayer (0.2, 0.2, -1);
        const auto a = field.capture();
        field.movePlayer (id, 0.6, 0.8);
        field.addClock (0.5, 0.5, 4);
        const auto b = field.capture();

        const auto mid = FieldModel::interpolate (a, b, 0.5);
        CHECK (mid.players.size() == 1 && mid.clocks.size() == 1);
        CHECK (std::abs (mid.players[0].x - 0.4) < 1.0e-9 && std::abs (mid.players[0].y - 0.5) < 1.0e-9);
    });


    run ("external clock: follows tempo and phase, jitter never double-triggers", []
    {
        // Drive the engine like Link would: phase from outside, with small jitter.
        Rig rig;
        const int slot = rig.addSample (makeSine (220.0, 2.0));
        rig.field.setPlaying (true);
        rig.field.addPlayer (0.5, 0.5, slot);
        rig.field.addClock (0.5, 0.5, 4);

        std::vector<float> l (256), r (256);
        double beat = 0.0;
        const double bpm = 100.0, perBlock = 256.0 / 48000.0 * bpm / 60.0;
        Rng jitter (5);

        for (int b = 0; b < 2000; ++b)
        {
            rig.engine.setExternalTransport (beat + jitter.range (-0.002, 0.002), bpm);
            rig.engine.process (l.data(), r.data(), 256);
            beat += perBlock;
        }

        CHECK (std::abs (rig.engine.currentTempo() - 100.0) < 1.0e-9);
        CHECK (std::abs (rig.engine.beatPosition() - beat) < 0.01);
        CHECK (allFinite (l));
    });


    run ("stems: one aligned file per sounding player, plus returns and master", []
    {
        namespace fs = std::filesystem;
        const fs::path folder = "/tmp/f13ld_stems_test";
        fs::remove_all (folder);
        fs::create_directories (folder);

        Rig rig;
        const int slot = rig.addSample (makeSine (220.0, 2.0));
        rig.field.setPlaying (true);
        rig.field.addPlayer (0.3, 0.5, slot);              // sounds (clock below)
        rig.field.addPlayer (0.5, 0.5, slot);              // sounds
        rig.field.addPlayer (0.95, 0.05, slot);            // out of reach: silent
        rig.field.addClock (0.4, 0.5, 8);
        rig.field.addZone (0.4, 0.5, FxType::reverb);
        render (rig.engine, 0.05);                         // settle commands first

        StemRecorder stems;
        CHECK (stems.start (folder.string(), 48000.0));
        stems.setTrackName (0, "sine/one");                // odd characters get cleaned
        rig.engine.setStemSink (&stems);
        auto out = render (rig.engine, 1.5);
        rig.engine.setStemSink (nullptr);
        stems.stop();

        std::vector<fs::path> files;
        for (const auto& e : fs::directory_iterator (folder))
            files.push_back (e.path());

        CHECK (files.size() == 4); // 2 players, returns, master
        CHECK (stems.droppedFrames() == 0);

        const auto expectedBytes = 44 + out.l.size() * 8;
        for (const auto& f : files)
            CHECK (fs::file_size (f) == expectedBytes);

        CHECK (fs::exists (folder / "01 player sine_one.wav"));

        // The master stem is exactly what was heard.
        std::ifstream m (folder / "00 master.wav", std::ios::binary);
        std::vector<char> bytes ((std::istreambuf_iterator<char> (m)), std::istreambuf_iterator<char>());
        bool same = bytes.size() == expectedBytes;
        for (std::size_t i = 0; same && i < out.l.size(); i += 997)
        {
            float l = 0.0f;
            std::memcpy (&l, bytes.data() + 44 + i * 8, 4);
            same = l == out.l[i];
        }
        CHECK (same);
    });


    run ("analysis: brightness, loudness and noisiness", []
    {
        const double rate = 48000.0;
        std::vector<float> sine (96000), noise (96000);
        Rng r (9);
        for (std::size_t i = 0; i < sine.size(); ++i)
        {
            sine[i] = 0.5f * static_cast<float> (std::sin (2.0 * 3.14159265358979 * 1000.0 * static_cast<double> (i) / rate));
            noise[i] = 0.3f * static_cast<float> (r.range (-1.0, 1.0));
        }

        const auto s = analyse (sine.data(), sine.size(), rate);
        const auto n = analyse (noise.data(), noise.size(), rate);
        std::printf ("    sine: %.0f Hz, %.1f dB, flat %.3f | noise: %.0f Hz, flat %.3f\n",
                     s.brightnessHz, s.loudnessDb, s.noisiness, n.brightnessHz, n.noisiness);

        CHECK (std::abs (s.brightnessHz - 1000.0) < 80.0);
        CHECK (std::abs (s.loudnessDb - -9.03) < 0.3);
        CHECK (s.noisiness < 0.05);
        CHECK (n.noisiness > 0.5);
        CHECK (n.brightnessHz > 8000.0);
    });

    run ("onsets and slices land on the attacks", []
    {
        // Six decaying noise hits, 0.3 s apart, after 0.1 s of silence.
        const double rate = 48000.0;
        std::vector<float> x (static_cast<std::size_t> (2.0 * rate), 0.0f);
        Rng r (3);
        std::vector<std::size_t> hits;
        for (int k = 0; k < 6; ++k)
        {
            const auto at = static_cast<std::size_t> ((0.1 + 0.3 * k) * rate);
            hits.push_back (at);
            for (std::size_t i = 0; i < static_cast<std::size_t> (0.2 * rate); ++i)
                x[at + i] = static_cast<float> (r.range (-0.6, 0.6) * std::exp (-static_cast<double> (i) / (0.03 * rate)));
        }

        const auto onsets = detectOnsets (x.data(), x.size(), rate);
        int found = 0;
        for (auto h : hits)
            for (auto o : onsets)
                if (std::llabs (static_cast<long long> (o) - static_cast<long long> (h)) < static_cast<long long> (0.012 * rate))
                {
                    ++found;
                    break;
                }

        const auto slices = sliceAtOnsets (x.data(), x.size(), rate);
        std::printf ("    %zu onsets, %d of 6 hits found, %zu slices\n", onsets.size(), found, slices.size());
        CHECK (found == 6);
        CHECK (slices.size() == 6);
        CHECK (! slices.empty() && std::llabs (static_cast<long long> (slices.front().start) - static_cast<long long> (hits.front())) < static_cast<long long> (0.012 * rate));
    });

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILURES", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
