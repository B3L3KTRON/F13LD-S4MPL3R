// Engine tests: no framework, so they build and run anywhere the engine does.

#include "f13ld/Clock.h"
#include "f13ld/Engine.h"
#include "f13ld/Euclid.h"
#include "f13ld/FieldModel.h"
#include "f13ld/SpscQueue.h"

#include <cmath>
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

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILURES", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
