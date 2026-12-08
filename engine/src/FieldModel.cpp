#include "f13ld/FieldModel.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace f13ld
{

FieldModel::FieldModel (Engine& e, std::uint64_t sessionSeed) : engine (e), seed (sessionSeed) {}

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

    while (! clocks.empty())
        removeClock (clocks.back().id);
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
    }

    flush();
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
