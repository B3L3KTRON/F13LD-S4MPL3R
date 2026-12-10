#pragma once

#include "Engine.h"

#include <array>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace f13ld
{

/** The field as the user sees it. Lives on the message thread.

    Positions are normalised: x and y run from 0 to 1. The model decides
    which clock drives which player (the nearest clock whose radius reaches
    the player) and each player's pan (from x), then sends only the changes
    to the engine. */
class FieldModel
{
public:
    struct PlayerObject
    {
        int id = -1;          // stable ID, also the engine slot
        double x = 0.5, y = 0.5;
        int sampleSlot = -1;
        double gain = 0.8;
        double speed = 1.0;
        double changeProbability = 0.0;

        // Last state sent to the engine
        int sentClock = -2;
        double sentPan = 2.0;
        std::array<double, fxCount> sentFx { -1.0, -1.0, -1.0, -1.0, -1.0, -1.0 };
    };

    /** An effect zone: every player in its reach gets the effect,
        full strength in the centre, fading out toward the edge. */
    struct ZoneObject
    {
        int id = -1;
        double x = 0.5, y = 0.5;
        FxType type = FxType::lowPass;
        double radius = 0.2;
        double amount = 1.0; // depth at the centre, 0..1
    };

    static constexpr int maxZones = 16;

    struct ClockObject
    {
        int id = -1;          // stable ID, also the engine slot
        double x = 0.5, y = 0.5;
        int division = 8;
        double radius = 0.18;
        int steps = 1, hits = 1, rotation = 0; // Euclidean pattern; 1/1 = every step
        double probability = 1.0;

        // Step ring: a pattern with per-step locks replaces the Euclidean pattern
        bool stepMode = false;
        int stepCount = 16;
        std::array<Step, Clock::maxSteps> pattern {};
    };

    /** A radar sweep: a line turning around its centre triggers every
        player in its reach as it passes. Angle around the sweep = time. */
    struct SweepObject
    {
        int id = -1;
        double x = 0.5, y = 0.5;
        double radius = 0.32;
        int bars = 1;            // one turn = bars x 4 beats
        bool pendulum = false;   // swing out and back instead of turning
        bool clockwise = true;
        double gateBeats = 1.0;  // how long a triggered player sounds

        std::vector<std::pair<int, double>> sentTargets; // player, angle
    };

    static constexpr int maxSweeps = Engine::maxSweeps;

    struct Link
    {
        int a = -1, b = -1;   // player IDs, a < b
        LinkType type = LinkType::syncPosition;
        bool operator== (const Link& o) const noexcept { return a == o.a && b == o.b && type == o.type; }
    };

    /** Geometry that forms links. Distances in units of the field height. */
    struct LinkRules
    {
        double maxDistance = 0.32;      // players further apart never link
        double minDistance = 0.02;      // stacked on top of each other: no link
        double angleToleranceDeg = 8.0; // how exact an alignment must be
    };

    /** Values chosen by randomise(), so the UI can show them. */
    struct RandomResult
    {
        double tempo = 120.0;
        double loopMaxSeconds = 1.0;
        int players = 0;
        int clocks = 0;
        int zones = 0;
        int sweeps = 0;
        int stepRings = 0;
    };

    explicit FieldModel (Engine& engine, std::uint64_t sessionSeed = 1);

    /** Everything that makes up a field, without engine bookkeeping.
        Used for undo, snapshots, morphing and session files. */
    struct State
    {
        std::vector<PlayerObject> players;
        std::vector<ClockObject> clocks;
        std::vector<ZoneObject> zones;
        std::vector<SweepObject> sweeps;
        double tempo = 120.0;
        double loopMaxSeconds = 1.0;
    };

    State capture() const;

    /** Brings the field to `target` by changing only what differs: objects
        with the same ID are moved and re-set, others added or removed.
        Nothing that stays the same is retriggered. */
    void applyState (const State& target);

    /** Positions and sizes between a and b (t = 0..1) for objects in both;
        the result holds b's objects and settings. */
    static State interpolate (const State& a, const State& b, double t);

    /** True if two states describe the same field. */
    static bool sameField (const State& a, const State& b);

    /** Clears the field and builds a new one from the given pool slots:
        clocks, players, alignments that form links, tempo and loop length. */
    RandomResult randomise (const std::vector<int>& poolSlots);

    const std::vector<Link>& getLinks() const noexcept { return links; }
    void setLinkRules (const LinkRules& r) { linkRules = r; sync(); }
    const LinkRules& getLinkRules() const noexcept { return linkRules; }

    /** Pure geometry: which link (if any) two positions form. */
    std::optional<LinkType> linkBetween (double ax, double ay, double bx, double by) const noexcept;

    double getTempo() const noexcept { return tempo; }
    double getLoopMaxSeconds() const noexcept { return loopMaxSeconds; }

    std::optional<int> addPlayer (double x, double y, int sampleSlot);
    std::optional<int> addClock (double x, double y, int division);
    /** A clock in step-ring mode, with a four-on-the-floor starting pattern. */
    std::optional<int> addStepRing (double x, double y, int division, int stepCount = 16);
    void setClockStepMode (int id, bool enabled, int stepCount);
    void setClockStep (int id, int index, const Step& step);

    std::optional<int> addSweep (double x, double y);
    void removeSweep (int id);
    void moveSweep (int id, double x, double y);
    void setSweepRadius (int id, double radius);
    void setSweepParams (int id, int bars, bool pendulum, bool clockwise, double gateBeats);
    const std::vector<SweepObject>& getSweeps() const noexcept { return sweeps; }
    const SweepObject* findSweep (int id) const noexcept;

    /** Angle (0..1, clockwise from 12 o'clock) of a point seen from a sweep. */
    double angleFrom (const SweepObject& s, double x, double y) const noexcept;
    bool inSweepReach (const SweepObject& s, const PlayerObject& p) const noexcept;

    std::optional<int> addZone (double x, double y, FxType type);
    void removeZone (int id);
    void moveZone (int id, double x, double y);
    void setZoneRadius (int id, double radius);
    void setZoneAmount (int id, double amount);
    void setZoneType (int id, FxType type);
    const std::vector<ZoneObject>& getZones() const noexcept { return zones; }
    const ZoneObject* findZone (int id) const noexcept;

    /** Effect amount a player gets from all zones (strongest zone of each type wins). */
    double fxAmountFor (const PlayerObject& p, FxType type) const noexcept;

    /** Removes every player that plays the given pool slot. */
    void removePlayersUsingSample (int poolSlot);

    void removePlayer (int id);
    void removeClock (int id);
    void clear();

    void movePlayer (int id, double x, double y);
    void moveClock (int id, double x, double y);
    void setClockRadius (int id, double radius);
    void setClockDivision (int id, int division);
    void setClockEuclid (int id, int steps, int hits, int rotation);
    void setClockProbability (int id, double probability);

    /** Publishes a pool slot to the audio thread, in order with every other
        command (so a player never asks for a slot the engine has not seen). */
    void setPoolSlot (int slot, const SampleData* sample);
    void setPlayerSpeed (int id, double speed);
    void setPlayerGain (int id, double gain);
    void setPlayerSample (int id, int poolSlot);
    void setPlayerChangeProbability (int id, double probability);

    void setPlaying (bool shouldPlay);
    void setTempo (double bpm);
    void setMasterGain (double gain);
    void setLoopMaxSeconds (double seconds);

    /** Recomputes clock assignment and pan, and sends what changed. */
    void sync();

    /** Posts commands that did not fit into the engine queue earlier.
        Call regularly, e.g. from a UI timer. */
    void flush();

    std::size_t pendingCommands() const noexcept { return pending.size(); }

    const std::vector<PlayerObject>& getPlayers() const noexcept { return players; }
    const std::vector<ClockObject>& getClocks() const noexcept { return clocks; }

    const PlayerObject* findPlayer (int id) const noexcept;
    const ClockObject* findClock (int id) const noexcept;

    /** Width / height of the field on screen. Distances are measured in
        units of the field height, so a clock's reach is a true circle. */
    void setAspectRatio (double widthOverHeight);
    double getAspectRatio() const noexcept { return aspect; }

    /** Clock that reaches the player, or -1. Nearest wins. */
    int clockFor (const PlayerObject& p) const noexcept;

    /** Maps a 0..1 slider to a change probability on an exponential curve,
        so low settings stay genuinely rare. */
    static double changeProbabilityFromSlider (double slider01) noexcept;

private:
    PlayerObject* findPlayerMutable (int id) noexcept;
    ZoneObject* findZoneMutable (int id) noexcept;
    SweepObject* findSweepMutable (int id) noexcept;
    void sendSweepParams (const SweepObject& s);
    void sendClockPattern (const ClockObject& k);
    void syncSweeps();
    ClockObject* findClockMutable (int id) noexcept;
    int freePlayerSlot() const noexcept;
    std::optional<int> addPlayerWithId (int id, const PlayerObject& p);
    std::optional<int> addClockWithId (int id, const ClockObject& k);
    std::optional<int> addSweepWithId (int id, const SweepObject& sw);
    int freeClockSlot() const noexcept;
    void send (const Command& c);
    void syncLinks();

    Engine& engine;
    std::uint64_t seed;
    std::uint64_t objectCounter = 0;
    double loopMaxSeconds = 1.0;
    double aspect = 1.0;
    double tempo = 120.0;
    LinkRules linkRules;
    Rng random;

    std::vector<PlayerObject> players;
    std::vector<ClockObject> clocks;
    std::vector<ZoneObject> zones;
    std::vector<SweepObject> sweeps;
    std::vector<Command> pending;
    std::vector<Link> links;                          // current links (for the UI)
    std::array<Link, Engine::maxLinks> sentLinks {};  // what the engine holds per slot
};

} // namespace f13ld
