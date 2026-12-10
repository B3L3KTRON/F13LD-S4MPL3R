#include "Session.h"

namespace
{
    using Obj = juce::DynamicObject;

    juce::var num (const juce::var& o, const char* key, double fallback)
    {
        return o.hasProperty (key) ? o[key] : juce::var (fallback);
    }

    double d (const juce::var& o, const char* key, double fallback = 0.0)  { return static_cast<double> (num (o, key, fallback)); }
    int    i (const juce::var& o, const char* key, int fallback = 0)       { return static_cast<int> (num (o, key, fallback)); }
    bool   b (const juce::var& o, const char* key, bool fallback = false)  { return o.hasProperty (key) ? static_cast<bool> (o[key]) : fallback; }
}

namespace SessionJson
{
juce::var stateToVar (const f13ld::FieldModel::State& s)
{
    auto* root = new Obj();
    root->setProperty ("tempo", s.tempo);
    root->setProperty ("loopMaxSeconds", s.loopMaxSeconds);

    juce::Array<juce::var> players;
    for (const auto& p : s.players)
    {
        auto* o = new Obj();
        o->setProperty ("id", p.id);
        o->setProperty ("x", p.x);
        o->setProperty ("y", p.y);
        o->setProperty ("sample", p.sampleSlot);
        o->setProperty ("gain", p.gain);
        o->setProperty ("speed", p.speed);
        o->setProperty ("change", p.changeProbability);
        players.add (o);
    }
    root->setProperty ("players", players);

    juce::Array<juce::var> clocks;
    for (const auto& k : s.clocks)
    {
        auto* o = new Obj();
        o->setProperty ("id", k.id);
        o->setProperty ("x", k.x);
        o->setProperty ("y", k.y);
        o->setProperty ("division", k.division);
        o->setProperty ("radius", k.radius);
        o->setProperty ("steps", k.steps);
        o->setProperty ("hits", k.hits);
        o->setProperty ("rotation", k.rotation);
        o->setProperty ("probability", k.probability);
        o->setProperty ("stepMode", k.stepMode);
        o->setProperty ("stepCount", k.stepCount);

        juce::Array<juce::var> pattern;
        for (const auto& st : k.pattern)
        {
            auto* so = new Obj();
            so->setProperty ("on", st.on);
            so->setProperty ("p", st.probability);
            so->setProperty ("semi", st.semitones);
            so->setProperty ("level", st.level);
            pattern.add (so);
        }
        o->setProperty ("pattern", pattern);
        clocks.add (o);
    }
    root->setProperty ("clocks", clocks);

    juce::Array<juce::var> zones;
    for (const auto& z : s.zones)
    {
        auto* o = new Obj();
        o->setProperty ("id", z.id);
        o->setProperty ("x", z.x);
        o->setProperty ("y", z.y);
        o->setProperty ("type", static_cast<int> (z.type));
        o->setProperty ("radius", z.radius);
        o->setProperty ("amount", z.amount);
        zones.add (o);
    }
    root->setProperty ("zones", zones);

    juce::Array<juce::var> sweeps;
    for (const auto& sw : s.sweeps)
    {
        auto* o = new Obj();
        o->setProperty ("id", sw.id);
        o->setProperty ("x", sw.x);
        o->setProperty ("y", sw.y);
        o->setProperty ("radius", sw.radius);
        o->setProperty ("bars", sw.bars);
        o->setProperty ("pendulum", sw.pendulum);
        o->setProperty ("clockwise", sw.clockwise);
        o->setProperty ("gate", sw.gateBeats);
        sweeps.add (o);
    }
    root->setProperty ("sweeps", sweeps);

    return juce::var (root);
}

f13ld::FieldModel::State stateFromVar (const juce::var& v)
{
    f13ld::FieldModel::State s;
    s.tempo = d (v, "tempo", 120.0);
    s.loopMaxSeconds = d (v, "loopMaxSeconds", 1.0);

    if (auto* arr = v["players"].getArray())
        for (const auto& o : *arr)
        {
            f13ld::FieldModel::PlayerObject p;
            p.id = i (o, "id", -1);
            p.x = d (o, "x", 0.5);
            p.y = d (o, "y", 0.5);
            p.sampleSlot = i (o, "sample", -1);
            p.gain = d (o, "gain", 0.8);
            p.speed = d (o, "speed", 1.0);
            p.changeProbability = d (o, "change", 0.0);
            if (p.id >= 0)
                s.players.push_back (p);
        }

    if (auto* arr = v["clocks"].getArray())
        for (const auto& o : *arr)
        {
            f13ld::FieldModel::ClockObject k;
            k.id = i (o, "id", -1);
            k.x = d (o, "x", 0.5);
            k.y = d (o, "y", 0.5);
            k.division = i (o, "division", 8);
            k.radius = d (o, "radius", 0.18);
            k.steps = i (o, "steps", 1);
            k.hits = i (o, "hits", 1);
            k.rotation = i (o, "rotation", 0);
            k.probability = d (o, "probability", 1.0);
            k.stepMode = b (o, "stepMode");
            k.stepCount = i (o, "stepCount", 16);

            if (auto* pat = o["pattern"].getArray())
                for (int n = 0; n < juce::jmin (pat->size(), f13ld::Clock::maxSteps); ++n)
                {
                    const auto& so = pat->getReference (n);
                    auto& st = k.pattern[static_cast<std::size_t> (n)];
                    st.on = b (so, "on");
                    st.probability = i (so, "p", 100);
                    st.semitones = d (so, "semi", 0.0);
                    st.level = d (so, "level", 1.0);
                }

            if (k.id >= 0)
                s.clocks.push_back (k);
        }

    if (auto* arr = v["zones"].getArray())
        for (const auto& o : *arr)
        {
            f13ld::FieldModel::ZoneObject z;
            z.id = i (o, "id", -1);
            z.x = d (o, "x", 0.5);
            z.y = d (o, "y", 0.5);
            z.type = static_cast<f13ld::FxType> (juce::jlimit (0, f13ld::fxCount - 1, i (o, "type", 0)));
            z.radius = d (o, "radius", 0.2);
            z.amount = d (o, "amount", 1.0);
            if (z.id >= 0)
                s.zones.push_back (z);
        }

    if (auto* arr = v["sweeps"].getArray())
        for (const auto& o : *arr)
        {
            f13ld::FieldModel::SweepObject sw;
            sw.id = i (o, "id", -1);
            sw.x = d (o, "x", 0.5);
            sw.y = d (o, "y", 0.5);
            sw.radius = d (o, "radius", 0.32);
            sw.bars = i (o, "bars", 1);
            sw.pendulum = b (o, "pendulum");
            sw.clockwise = b (o, "clockwise", true);
            sw.gateBeats = d (o, "gate", 1.0);
            if (sw.id >= 0)
                s.sweeps.push_back (sw);
        }

    return s;
}
} // namespace SessionJson

juce::String SessionData::toJson() const
{
    auto* root = new Obj();
    root->setProperty ("format", "F13LD S4MPL3R session");
    root->setProperty ("version", formatVersion);
    root->setProperty ("volumeDb", volumeDb);
    root->setProperty ("theme", theme);
    root->setProperty ("morphSeconds", morphSeconds);
    root->setProperty ("mutateOnRecall", mutateOnRecall);

    juce::Array<juce::var> sampleList;
    for (const auto& e : samples)
    {
        auto* o = new Obj();
        o->setProperty ("slot", e.slot);
        o->setProperty ("path", e.path);
        o->setProperty ("name", e.name);
        if (e.sliceEnd > e.sliceStart)
        {
            o->setProperty ("sliceStart", e.sliceStart);
            o->setProperty ("sliceEnd", e.sliceEnd);
        }
        sampleList.add (o);
    }
    root->setProperty ("samples", sampleList);
    root->setProperty ("field", SessionJson::stateToVar (field));

    juce::Array<juce::var> snaps;
    for (const auto& snap : snapshots)
        snaps.add (snap ? SessionJson::stateToVar (*snap) : juce::var());
    root->setProperty ("snapshots", snaps);

    return juce::JSON::toString (juce::var (root));
}

std::optional<SessionData> SessionData::fromJson (const juce::String& json, juce::String& error)
{
    juce::var root;
    const auto result = juce::JSON::parse (json, root);

    if (result.failed() || ! root.isObject())
    {
        error = "Not a valid session file";
        return std::nullopt;
    }

    if (static_cast<int> (root.getProperty ("version", 0)) > formatVersion)
    {
        error = "This session was saved by a newer version";
        return std::nullopt;
    }

    SessionData s;
    s.volumeDb = d (root, "volumeDb", -3.0);
    s.theme = i (root, "theme", 1);
    s.morphSeconds = d (root, "morphSeconds", 2.0);
    s.mutateOnRecall = b (root, "mutateOnRecall");

    if (auto* arr = root["samples"].getArray())
        for (const auto& o : *arr)
        {
            SampleEntry e;
            e.slot = i (o, "slot", -1);
            e.path = o["path"].toString();
            e.name = o["name"].toString();
            e.sliceStart = d (o, "sliceStart", 0.0);
            e.sliceEnd = d (o, "sliceEnd", 0.0);
            s.samples.push_back (e);
        }

    s.field = SessionJson::stateFromVar (root["field"]);

    if (auto* arr = root["snapshots"].getArray())
        for (int n = 0; n < juce::jmin (arr->size(), 8); ++n)
            if (arr->getReference (n).isObject())
                s.snapshots[static_cast<std::size_t> (n)] = SessionJson::stateFromVar (arr->getReference (n));

    return s;
}
