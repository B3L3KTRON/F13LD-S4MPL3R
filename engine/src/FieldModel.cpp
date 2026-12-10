#include "f13ld/FieldModel.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace f13ld
{

FieldModel::FieldModel (Engine& e, std::uint64_t sessionSeed)
    : engine (e), seed (sessionSeed), random (deriveSeed (sessionSeed, 0xF1E1D))
{
    for (auto& l : sentLinks)
        l.a = l.b = -1;
}

void FieldModel::send (const Command& c)
{
    pending.push_back (c);
    flush();
}

void FieldModel::flush()
{
    std::size_t sent = 0;

    while (sent < pending.size() && engine.post (pending[sent]))
        ++sent;

    pending.erase (pending.begin(), pending.begin() + static_cast<std::ptrdiff_t> (sent));
}

int FieldModel::freePlayerSlot() const noexcept
{
    for (int slot = 0; slot < Engine::maxPlayers; ++slot)
        if (findPlayer (slot) == nullptr)
            return slot;

    return -1;
}

int FieldModel::freeClockSlot() const noexcept
{
    for (int slot = 0; slot < Engine::maxClocks; ++slot)
        if (findClock (slot) == nullptr)
            return slot;

    return -1;
}

std::optional<int> FieldModel::addPlayer (double x, double y, int sampleSlot)
{
    const int id = freePlayerSlot();
    if (id < 0)
        return std::nullopt;

    PlayerObject p;
    p.id = id;
    p.x = std::clamp (x, 0.0, 1.0);
    p.y = std::clamp (y, 0.0, 1.0);
    p.sampleSlot = sampleSlot;
    players.push_back (p);

    Command c;
    c.index = id;

    c.type = CommandType::playerActivate;
    c.seed = deriveSeed (seed, ++objectCounter);
    send (c);

    c = {}; c.index = id; c.type = CommandType::playerSetSample; c.a = sampleSlot; send (c);
    c = {}; c.index = id; c.type = CommandType::playerSetGain; c.value = p.gain; send (c);
    c = {}; c.index = id; c.type = CommandType::playerSetSpeed; c.value = p.speed; send (c);
    c = {}; c.index = id; c.type = CommandType::playerSetChangeProbability; c.value = p.changeProbability; send (c);
    c = {}; c.index = id; c.type = CommandType::playerSetLoopMax; c.value = loopMaxSeconds; send (c);

    sync();
    return id;
}

std::optional<int> FieldModel::addClock (double x, double y, int division)
{
    const int id = freeClockSlot();
    if (id < 0)
        return std::nullopt;

    ClockObject k;
    k.id = id;
    k.x = std::clamp (x, 0.0, 1.0);
    k.y = std::clamp (y, 0.0, 1.0);
    k.division = division;
    clocks.push_back (k);

    Command c;
    c.type = CommandType::clockActivate;
    c.index = id;
    c.a = division;
    c.seed = deriveSeed (seed, ++objectCounter);
    send (c);

    sync();
    return id;
}

void FieldModel::removePlayer (int id)
{
    const auto it = std::find_if (players.begin(), players.end(), [id] (const PlayerObject& p) { return p.id == id; });
    if (it == players.end())
        return;

    Command c;
    c.type = CommandType::playerDeactivate;
    c.index = id;
    send (c);

    players.erase (it);
    sync();
}

void FieldModel::removeClock (int id)
{
    const auto it = std::find_if (clocks.begin(), clocks.end(), [id] (const ClockObject& k) { return k.id == id; });
    if (it == clocks.end())
        return;

    Command c;
    c.type = CommandType::clockDeactivate;
    c.index = id;
    send (c);

    clocks.erase (it);
    sync();
}

void FieldModel::clear()
{
    while (! players.empty())
        removePlayer (players.back().id);

    zones.clear();

    while (! sweeps.empty())
        removeSweep (sweeps.back().id);

    while (! clocks.empty())
        removeClock (clocks.back().id);
}

std::optional<int> FieldModel::addStepRing (double x, double y, int division, int stepCount)
{
    auto id = addClock (x, y, division);
    if (! id)
        return id;

    auto* k = findClockMutable (*id);
    for (int i = 0; i < Clock::maxSteps; ++i)
        k->pattern[static_cast<std::size_t> (i)].on = (i % 4 == 0);

    setClockStepMode (*id, true, stepCount);
    return id;
}

void FieldModel::sendClockPattern (const ClockObject& k)
{
    Command c;
    c.type = CommandType::clockSetStepMode;
    c.index = k.id;
    c.a = k.stepMode ? 1 : 0;
    c.b = k.stepCount;
    send (c);

    if (! k.stepMode)
        return;

    for (int i = 0; i < Clock::maxSteps; ++i)
    {
        const auto& st = k.pattern[static_cast<std::size_t> (i)];
        Command s;
        s.type = CommandType::clockSetStep;
        s.index = k.id;
        s.a = i;
        s.b = st.on ? 1 : 0;
        s.c = st.probability;
        s.value = st.semitones;
        s.value2 = st.level;
        send (s);
    }
}

void FieldModel::setClockStepMode (int id, bool enabled, int stepCount)
{
    if (auto* k = findClockMutable (id))
    {
        k->stepMode = enabled;
        k->stepCount = std::clamp (stepCount, 1, Clock::maxSteps);
        sendClockPattern (*k);
    }
}

void FieldModel::setClockStep (int id, int index, const Step& step)
{
    auto* k = findClockMutable (id);
    if (k == nullptr || index < 0 || index >= Clock::maxSteps)
        return;

    k->pattern[static_cast<std::size_t> (index)] = step;

    Command c;
    c.type = CommandType::clockSetStep;
    c.index = id;
    c.a = index;
    c.b = step.on ? 1 : 0;
    c.c = step.probability;
    c.value = step.semitones;
    c.value2 = step.level;
    send (c);
}

std::optional<int> FieldModel::addSweep (double x, double y)
{
    int id = -1;
    for (int slot = 0; slot < maxSweeps && id < 0; ++slot)
        if (findSweep (slot) == nullptr)
            id = slot;

    if (id < 0)
        return std::nullopt;

    SweepObject sw;
    sw.id = id;
    sw.x = std::clamp (x, 0.0, 1.0);
    sw.y = std::clamp (y, 0.0, 1.0);
    sweeps.push_back (sw);

    Command c;
    c.type = CommandType::sweepActivate;
    c.index = id;
    send (c);
    sendSweepParams (sweeps.back());
    sync();
    return id;
}

void FieldModel::removeSweep (int id)
{
    const auto it = std::find_if (sweeps.begin(), sweeps.end(), [id] (const SweepObject& s) { return s.id == id; });
    if (it == sweeps.end())
        return;

    Command c;
    c.type = CommandType::sweepDeactivate;
    c.index = id;
    send (c);
    sweeps.erase (it);
    flush();
}

void FieldModel::moveSweep (int id, double x, double y)
{
    if (auto* s = findSweepMutable (id))
    {
        s->x = std::clamp (x, 0.0, 1.0);
        s->y = std::clamp (y, 0.0, 1.0);
        sync();
    }
}

void FieldModel::setSweepRadius (int id, double radius)
{
    if (auto* s = findSweepMutable (id))
    {
        s->radius = std::clamp (radius, 0.06, 0.8);
        sync();
    }
}

void FieldModel::setSweepParams (int id, int bars, bool pendulum, bool clockwise, double gateBeats)
{
    if (auto* s = findSweepMutable (id))
    {
        s->bars = std::clamp (bars, 1, 16);
        s->pendulum = pendulum;
        s->clockwise = clockwise;
        s->gateBeats = gateBeats;
        sendSweepParams (*s);
        flush();
    }
}

void FieldModel::sendSweepParams (const SweepObject& sw)
{
    Command c;
    c.type = CommandType::sweepSetParams;
    c.index = sw.id;
    c.value = sw.bars * 4.0;
    c.a = sw.pendulum ? 1 : 0;
    c.b = sw.clockwise ? 1 : 0;
    c.value2 = sw.gateBeats;
    send (c);
}

const FieldModel::SweepObject* FieldModel::findSweep (int id) const noexcept
{
    for (const auto& s : sweeps)
        if (s.id == id)
            return &s;
    return nullptr;
}

FieldModel::SweepObject* FieldModel::findSweepMutable (int id) noexcept
{
    return const_cast<SweepObject*> (findSweep (id));
}

double FieldModel::angleFrom (const SweepObject& sw, double x, double y) const noexcept
{
    const double dx = (x - sw.x) * aspect;
    const double dy = y - sw.y; // screen y grows downwards
    double a = std::atan2 (dx, -dy) / 6.283185307179586;
    return a < 0.0 ? a + 1.0 : a;
}

bool FieldModel::inSweepReach (const SweepObject& sw, const PlayerObject& p) const noexcept
{
    const double d = std::hypot ((p.x - sw.x) * aspect, p.y - sw.y);
    return d > 0.02 && d <= sw.radius;
}

void FieldModel::syncSweeps()
{
    for (auto& sw : sweeps)
    {
        std::vector<std::pair<int, double>> targets;
        for (const auto& p : players)
            if (inSweepReach (sw, p) && static_cast<int> (targets.size()) < Sweep::maxTargets)
                targets.emplace_back (p.id, angleFrom (sw, p.x, p.y));

        bool same = targets.size() == sw.sentTargets.size();
        for (std::size_t i = 0; same && i < targets.size(); ++i)
            same = targets[i].first == sw.sentTargets[i].first
                   && std::abs (targets[i].second - sw.sentTargets[i].second) < 1.0e-5;

        if (same)
            continue;

        for (std::size_t i = 0; i < targets.size(); ++i)
        {
            Command c;
            c.type = CommandType::sweepSetTarget;
            c.index = sw.id;
            c.a = static_cast<std::int32_t> (i);
            c.b = targets[i].first;
            c.value = targets[i].second;
            send (c);
        }

        Command c;
        c.type = CommandType::sweepSetTargetCount;
        c.index = sw.id;
        c.a = static_cast<std::int32_t> (targets.size());
        send (c);

        sw.sentTargets = std::move (targets);
    }
}

std::optional<int> FieldModel::addZone (double x, double y, FxType type)
{
    int id = -1;
    for (int slot = 0; slot < maxZones && id < 0; ++slot)
        if (findZone (slot) == nullptr)
            id = slot;

    if (id < 0)
        return std::nullopt;

    ZoneObject z;
    z.id = id;
    z.x = std::clamp (x, 0.0, 1.0);
    z.y = std::clamp (y, 0.0, 1.0);
    z.type = type;
    zones.push_back (z);
    sync();
    return id;
}

void FieldModel::removeZone (int id)
{
    zones.erase (std::remove_if (zones.begin(), zones.end(), [id] (const ZoneObject& z) { return z.id == id; }), zones.end());
    sync();
}

void FieldModel::moveZone (int id, double x, double y)
{
    if (auto* z = findZoneMutable (id))
    {
        z->x = std::clamp (x, 0.0, 1.0);
        z->y = std::clamp (y, 0.0, 1.0);
        sync();
    }
}

void FieldModel::setZoneRadius (int id, double radius)
{
    if (auto* z = findZoneMutable (id))
    {
        z->radius = std::clamp (radius, 0.04, 0.6);
        sync();
    }
}

void FieldModel::setZoneAmount (int id, double amount)
{
    if (auto* z = findZoneMutable (id))
    {
        z->amount = std::clamp (amount, 0.0, 1.0);
        sync();
    }
}

void FieldModel::setZoneType (int id, FxType type)
{
    if (auto* z = findZoneMutable (id))
    {
        z->type = type;
        sync();
    }
}

const FieldModel::ZoneObject* FieldModel::findZone (int id) const noexcept
{
    for (const auto& z : zones)
        if (z.id == id)
            return &z;
    return nullptr;
}

FieldModel::ZoneObject* FieldModel::findZoneMutable (int id) noexcept
{
    return const_cast<ZoneObject*> (findZone (id));
}

double FieldModel::fxAmountFor (const PlayerObject& p, FxType type) const noexcept
{
    double best = 0.0;

    for (const auto& z : zones)
    {
        if (z.type != type || z.radius <= 0.0)
            continue;

        const double d = std::hypot ((p.x - z.x) * aspect, p.y - z.y) / z.radius;
        if (d >= 1.0)
            continue;

        // Reverse is a switch; everything else fades out softly toward the edge.
        const double shape = type == FxType::reverse ? 1.0 : std::pow (1.0 - d, 0.6);
        best = std::max (best, z.amount * shape);
    }

    return best;
}

void FieldModel::removePlayersUsingSample (int poolSlot)
{
    std::vector<int> ids;
    for (const auto& p : players)
        if (p.sampleSlot == poolSlot)
            ids.push_back (p.id);

    for (int id : ids)
        removePlayer (id);
}

void FieldModel::movePlayer (int id, double x, double y)
{
    if (auto* p = findPlayerMutable (id))
    {
        p->x = std::clamp (x, 0.0, 1.0);
        p->y = std::clamp (y, 0.0, 1.0);
        sync();
    }
}

void FieldModel::moveClock (int id, double x, double y)
{
    if (auto* k = findClockMutable (id))
    {
        k->x = std::clamp (x, 0.0, 1.0);
        k->y = std::clamp (y, 0.0, 1.0);
        sync();
    }
}

void FieldModel::setClockRadius (int id, double radius)
{
    if (auto* k = findClockMutable (id))
    {
        k->radius = std::clamp (radius, 0.04, 0.6);
        sync();
    }
}

void FieldModel::setClockDivision (int id, int division)
{
    if (auto* k = findClockMutable (id))
    {
        k->division = division;
        Command c;
        c.type = CommandType::clockSetDivision;
        c.index = id;
        c.a = division;
        send (c);
    }
}

void FieldModel::setClockEuclid (int id, int steps, int hits, int rotation)
{
    if (auto* k = findClockMutable (id))
    {
        k->steps = steps;
        k->hits = hits;
        k->rotation = rotation;
        Command c;
        c.type = CommandType::clockSetEuclid;
        c.index = id;
        c.a = steps;
        c.b = hits;
        c.c = rotation;
        send (c);
    }
}

void FieldModel::setClockProbability (int id, double probability)
{
    if (auto* k = findClockMutable (id))
    {
        k->probability = probability;
        Command c;
        c.type = CommandType::clockSetProbability;
        c.index = id;
        c.value = probability;
        send (c);
    }
}

void FieldModel::setPoolSlot (int slot, const SampleData* sample)
{
    Command c;
    c.type = CommandType::poolSetSlot;
    c.index = slot;
    c.sample = sample;
    send (c);
}

void FieldModel::setPlayerSpeed (int id, double speed)
{
    if (auto* p = findPlayerMutable (id))
    {
        p->speed = speed;
        Command c;
        c.type = CommandType::playerSetSpeed;
        c.index = id;
        c.value = speed;
        send (c);
    }
}

void FieldModel::setPlayerChangeProbability (int id, double probability)
{
    if (auto* p = findPlayerMutable (id))
    {
        p->changeProbability = probability;
        Command c;
        c.type = CommandType::playerSetChangeProbability;
        c.index = id;
        c.value = probability;
        send (c);
    }
}

void FieldModel::setPlaying (bool shouldPlay)
{
    Command c;
    c.type = CommandType::setPlaying;
    c.a = shouldPlay ? 1 : 0;
    send (c);

    // Stopping detaches every player in the engine; force a resend on start.
    for (auto& p : players)
        p.sentClock = -2;

    if (shouldPlay)
        sync();
}

void FieldModel::setTempo (double bpm)
{
    tempo = bpm;
    Command c;
    c.type = CommandType::setTempo;
    c.value = bpm;
    send (c);
}

void FieldModel::setMasterGain (double gain)
{
    Command c;
    c.type = CommandType::setMasterGain;
    c.value = gain;
    send (c);
}

void FieldModel::setLoopMaxSeconds (double seconds)
{
    loopMaxSeconds = seconds;

    for (const auto& p : players)
    {
        Command c;
        c.type = CommandType::playerSetLoopMax;
        c.index = p.id;
        c.value = seconds;
        send (c);
    }
}

void FieldModel::setAspectRatio (double widthOverHeight)
{
    const double a = std::clamp (widthOverHeight, 0.2, 5.0);
    if (std::abs (a - aspect) < 1.0e-9)
        return;

    aspect = a;
    sync();
}

int FieldModel::clockFor (const PlayerObject& p) const noexcept
{
    int best = -1;
    double bestDistance = std::numeric_limits<double>::max();

    for (const auto& k : clocks)
    {
        const double d = std::hypot ((p.x - k.x) * aspect, p.y - k.y);

        if (d <= k.radius && d < bestDistance)
        {
            best = k.id;
            bestDistance = d;
        }
    }

    return best;
}

void FieldModel::sync()
{
    for (auto& p : players)
    {
        const int clock = clockFor (p);

        if (clock != p.sentClock)
        {
            Command c;
            c.type = CommandType::playerSetClock;
            c.index = p.id;
            c.a = clock;
            send (c);
            p.sentClock = clock;
        }

        const double pan = p.x * 2.0 - 1.0;

        if (std::abs (pan - p.sentPan) > 1.0e-4)
        {
            Command c;
            c.type = CommandType::playerSetPan;
            c.index = p.id;
            c.value = pan;
            send (c);
            p.sentPan = pan;
        }

        for (int t = 0; t < fxCount; ++t)
        {
            const auto type = static_cast<FxType> (t);
            const double amount = fxAmountFor (p, type);
            auto& sent = p.sentFx[static_cast<std::size_t> (t)];

            if (std::abs (amount - sent) > 0.004)
            {
                Command c;
                c.type = CommandType::playerSetFx;
                c.index = p.id;
                c.a = t;
                c.value = amount;
                send (c);
                sent = amount;
            }
        }
    }

    syncLinks();
    syncSweeps();
    flush();
}

std::optional<LinkType> FieldModel::linkBetween (double ax, double ay, double bx, double by) const noexcept
{
    const double dx = (bx - ax) * aspect;
    const double dy = by - ay;
    const double d = std::hypot (dx, dy);

    if (d < linkRules.minDistance || d > linkRules.maxDistance)
        return std::nullopt;

    // 0 deg = side by side, 90 deg = one above the other
    const double angle = std::atan2 (std::abs (dy), std::abs (dx)) * 180.0 / 3.14159265358979323846;
    const double tol = linkRules.angleToleranceDeg;

    if (angle >= 90.0 - tol)            return LinkType::syncPosition;
    if (angle <= tol)                   return LinkType::syncLoop;
    if (std::abs (angle - 45.0) <= tol) return LinkType::jump;
    return std::nullopt;
}

void FieldModel::syncLinks()
{
    links.clear();

    for (std::size_t i = 0; i < players.size(); ++i)
        for (std::size_t j = i + 1; j < players.size(); ++j)
        {
            const auto& p = players[i];
            const auto& q = players[j];

            if (auto type = linkBetween (p.x, p.y, q.x, q.y))
            {
                Link l { std::min (p.id, q.id), std::max (p.id, q.id), *type };
                if (links.size() < static_cast<std::size_t> (Engine::maxLinks))
                    links.push_back (l);
            }
        }

    // Keep links that still exist in their slot; fill freed slots with new ones.
    std::array<bool, Engine::maxLinks> keep {};
    std::vector<Link> fresh;

    for (const auto& l : links)
    {
        bool found = false;
        for (std::size_t s = 0; s < sentLinks.size(); ++s)
            if (sentLinks[s].a >= 0 && sentLinks[s] == l)
            {
                keep[s] = true;
                found = true;
                break;
            }

        if (! found)
            fresh.push_back (l);
    }

    for (std::size_t s = 0; s < sentLinks.size(); ++s)
        if (sentLinks[s].a >= 0 && ! keep[s])
        {
            Command c;
            c.type = CommandType::linkClear;
            c.index = static_cast<std::int32_t> (s);
            send (c);
            sentLinks[s] = { -1, -1, LinkType::syncPosition };
        }

    std::size_t slot = 0;
    for (const auto& l : fresh)
    {
        while (slot < sentLinks.size() && sentLinks[slot].a >= 0)
            ++slot;
        if (slot >= sentLinks.size())
            break;

        Command c;
        c.type = CommandType::linkSet;
        c.index = static_cast<std::int32_t> (slot);
        c.a = l.a;
        c.b = l.b;
        c.c = static_cast<std::int32_t> (l.type);
        send (c);
        sentLinks[slot] = l;
    }
}

FieldModel::RandomResult FieldModel::randomise (const std::vector<int>& poolSlots)
{
    RandomResult result;
    clear();

    if (poolSlots.empty())
        return result;

    auto& r = random;
    auto pick = [&r] (std::initializer_list<int> values, std::initializer_list<double> weights)
    {
        double total = 0.0;
        for (double w : weights) total += w;
        double x = r.uniform() * total;
        auto v = values.begin();
        for (double w : weights)
        {
            if (x < w) return *v;
            x -= w;
            ++v;
        }
        return *(values.end() - 1);
    };

    // Tempo and loop length: musical ranges, loop length on a log scale.
    result.tempo = std::round (r.range (72.0, 150.0));
    result.loopMaxSeconds = std::exp (r.range (std::log (0.08), std::log (2.0)));
    setTempo (result.tempo);
    setLoopMaxSeconds (result.loopMaxSeconds);

    // Clocks
    const int clockCount = pick ({ 1, 2, 3 }, { 0.35, 0.45, 0.2 });
    std::vector<int> clockIds;

    for (int i = 0; i < clockCount; ++i)
    {
        const double x = r.range (0.15, 0.85), y = r.range (0.2, 0.8);
        const int division = pick ({ 2, 4, 8, 16, 32 }, { 0.05, 0.2, 0.35, 0.3, 0.1 });

        if (auto id = addClock (x, y, division))
        {
            clockIds.push_back (*id);
            setClockRadius (*id, r.range (0.16, 0.34));

            if (r.chance (0.4))
            {
                const int preset = r.below (4);
                const int patterns[4][2] { { 8, 3 }, { 16, 5 }, { 16, 7 }, { 16, 11 } };
                setClockEuclid (*id, patterns[preset][0], patterns[preset][1], r.below (4));
            }

            if (r.chance (0.35))
                setClockProbability (*id, r.range (0.5, 0.95));
        }
    }

    // Players: spread over all clocks, never on top of each other; about half
    // are aligned with the previous player so that links form.
    const int playerCount = std::min (Engine::maxPlayers, 3 + r.below (7));
    constexpr double minSpacing = 0.11; // in units of the field height
    bool havePrevious = false;
    double prevX = 0.0, prevY = 0.0;
    std::vector<int> perClock (clockIds.size(), 0);

    auto freeSpot = [this] (double x, double y)
    {
        if (x < 0.04 || x > 0.96 || y < 0.06 || y > 0.94)
            return false;
        for (const auto& p : players)
            if (std::hypot ((p.x - x) * aspect, p.y - y) < minSpacing)
                return false;
        return true;
    };

    for (int i = 0; i < playerCount; ++i)
    {
        const auto clockIndex = static_cast<std::size_t> (i) % clockIds.size();
        const auto* k = findClock (clockIds.at (clockIndex));
        double x = k->x, y = k->y;
        bool placed = false;

        // A clock's first player always sits in its reach; later ones may align with the previous.
        const bool mayAlign = havePrevious && perClock.at (clockIndex) > 0;

        for (int attempt = 0; attempt < 24 && ! placed; ++attempt)
        {
            if (mayAlign && attempt < 12 && r.chance (0.5))
            {
                const double d = r.range (0.12, 0.22);
                const double sign = r.chance (0.5) ? 1.0 : -1.0;

                switch (r.below (3))
                {
                    case 0:  x = prevX; y = prevY + sign * d; break;                                   // vertical
                    case 1:  x = prevX + sign * d / aspect; y = prevY; break;                          // horizontal
                    default: x = prevX + sign * d / aspect / std::sqrt (2.0);                          // diagonal
                             y = prevY + (r.chance (0.5) ? 1.0 : -1.0) * d / std::sqrt (2.0); break;
                }
            }
            else
            {
                const double angle = r.range (0.0, 6.283185307179586);
                const double dist = k->radius * r.range (0.3, 0.85);
                x = k->x + dist * std::cos (angle) / aspect;
                y = k->y + dist * std::sin (angle);
            }

            placed = freeSpot (x, y);
        }

        if (! placed)
            continue;

        const int slot = poolSlots.at (static_cast<std::size_t> (r.below (static_cast<int> (poolSlots.size()))));

        if (auto id = addPlayer (x, y, slot))
        {
            const int speedPick = pick ({ 100, 50, 200, 25 }, { 0.6, 0.2, 0.15, 0.05 });
            if (speedPick != 100)
                setPlayerSpeed (*id, speedPick / 100.0);

            if (r.chance (0.5))
                setPlayerChangeProbability (*id, changeProbabilityFromSlider (r.range (0.1, 0.7)));

            prevX = x;
            prevY = y;
            havePrevious = true;
            ++perClock.at (clockIndex);
            ++result.players;
        }
    }

    // Sequencers: sometimes a clock becomes a step ring with a random pattern...
    if (! clockIds.empty() && r.chance (0.35))
    {
        const int id = clockIds.front();
        const int count = pick ({ 8, 16, 16, 32 }, { 0.25, 0.25, 0.25, 0.25 });
        auto* k = findClockMutable (id);
        const double density = r.range (0.25, 0.55);
        const double pitches[] { 0.0, 0.0, 0.0, 12.0, -12.0, 7.0, -5.0, 5.0 };

        for (int i = 0; i < Clock::maxSteps; ++i)
        {
            auto& st = k->pattern[static_cast<std::size_t> (i)];
            st.on = i == 0 || r.chance (density);
            st.probability = r.chance (0.25) ? 50 + 10 * r.below (5) : 100;
            st.semitones = r.chance (0.3) ? pitches[r.below (8)] : 0.0;
            st.level = r.chance (0.25) ? r.range (0.4, 0.9) : 1.0;
        }

        setClockStepMode (id, true, count);
        ++result.stepRings;
    }

    // ...and sometimes a radar sweep turns over the middle of the players.
    if (! players.empty() && r.chance (0.35))
    {
        double cx = 0.0, cy = 0.0;
        for (const auto& p : players) { cx += p.x; cy += p.y; }
        cx /= static_cast<double> (players.size());
        cy /= static_cast<double> (players.size());

        if (auto id = addSweep (cx, cy))
        {
            setSweepRadius (*id, r.range (0.25, 0.45));
            setSweepParams (*id, pick ({ 1, 2, 3, 4 }, { 0.35, 0.3, 0.15, 0.2 }), r.chance (0.25), r.chance (0.75),
                            pick ({ 25, 100, 400 }, { 0.35, 0.45, 0.2 }) / 100.0);
            ++result.sweeps;
        }
    }

    // Zones: none, one or two, placed over the players so they are heard.
    const int zoneCount = pick ({ 0, 1, 2 }, { 0.35, 0.45, 0.2 });
    for (int i = 0; i < zoneCount && ! players.empty(); ++i)
    {
        const auto& p = players.at (static_cast<std::size_t> (r.below (static_cast<int> (players.size()))));
        const auto type = static_cast<FxType> (pick ({ 0, 1, 2, 3, 4, 5 }, { 0.22, 0.12, 0.14, 0.12, 0.22, 0.18 }));

        // Centre a little off the player, so its marker stays visible; reach covers the player.
        const double angle = r.range (0.0, 6.283185307179586);
        const double offset = r.range (0.07, 0.12);

        if (auto id = addZone (p.x + offset * std::cos (angle) / aspect, p.y + offset * std::sin (angle), type))
        {
            setZoneRadius (*id, offset + r.range (0.06, 0.18));
            setZoneAmount (*id, r.range (0.5, 1.0));
            ++result.zones;
        }
    }

    result.clocks = static_cast<int> (clocks.size());
    sync();
    return result;
}

double FieldModel::changeProbabilityFromSlider (double slider01) noexcept
{
    const double s = std::clamp (slider01, 0.0, 1.0);
    return (std::pow (1000.0, s) - 1.0) / 999.0;
}

const FieldModel::PlayerObject* FieldModel::findPlayer (int id) const noexcept
{
    for (const auto& p : players)
        if (p.id == id)
            return &p;

    return nullptr;
}

const FieldModel::ClockObject* FieldModel::findClock (int id) const noexcept
{
    for (const auto& k : clocks)
        if (k.id == id)
            return &k;

    return nullptr;
}

FieldModel::PlayerObject* FieldModel::findPlayerMutable (int id) noexcept
{
    return const_cast<PlayerObject*> (findPlayer (id));
}

FieldModel::ClockObject* FieldModel::findClockMutable (int id) noexcept
{
    return const_cast<ClockObject*> (findClock (id));
}

} // namespace f13ld
