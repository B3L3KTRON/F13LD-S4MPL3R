#pragma once

#include "Clock.h"
#include "Commands.h"
#include "Player.h"
#include "SampleData.h"
#include "SpscQueue.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace f13ld
{

/** The real-time core. Owns a fixed pool of players and clocks.

    Threading contract:
    - post() is called from ONE non-audio thread (the message thread).
    - process() is called from the audio thread only. It never allocates,
      locks, or touches the file system.
    - Meters and counters are atomics that any thread may read. */
class Engine
{
public:
    static constexpr int maxPlayers = 64;
    static constexpr int maxClocks = 16;
    static constexpr int maxPoolSlots = SamplePool::maxSlots;
    static constexpr int maxEventsPerBlock = 512;
    static constexpr int maxLinks = 128;

    // Link behaviour
    static constexpr double syncPositionGain = 0.12;   // rate bend per unit phase error
    static constexpr double syncPositionMaxBend = 0.04;
    static constexpr double syncLoopSeconds = 3.0;     // time constant of the loop pull
    static constexpr double jumpMeanSeconds = 4.0;     // average time between jumps

    Engine();

    /** Call before audio starts, or while it is stopped. */
    void prepare (double sampleRate, int maxBlockSize);

    /** Queues a command. Returns false if the queue is full (retry next tick). */
    bool post (const Command& command) noexcept;

    /** Number of commands posted so far (message thread). */
    std::uint64_t postedCommands() const noexcept { return posted; }

    /** Number of commands the audio thread has applied. */
    std::uint64_t processedCommands() const noexcept { return processed.load (std::memory_order_acquire); }

    /** Renders one block. Output buffers are overwritten. */
    void process (float* outL, float* outR, int numSamples) noexcept;

    // Meters for the UI ------------------------------------------------------
    float playerPeak (int index) const noexcept { return playerPeaks[static_cast<std::size_t> (index)].load (std::memory_order_relaxed); }
    float masterPeak() const noexcept { return masterPeakValue.load (std::memory_order_relaxed); }
    double beatPosition() const noexcept { return beatPos.load (std::memory_order_relaxed); }
    bool isPlaying() const noexcept { return playingFlag.load (std::memory_order_relaxed); }

    /** Output ceiling of the soft limiter, linear (-1 dBFS). */
    static constexpr float ceiling = 0.891250938f;

private:
    void applyCommand (const Command& c) noexcept;
    void renderSegment (float* outL, float* outR, int start, int n) noexcept;
    void applyLinks (double blockSeconds) noexcept;

    struct Link
    {
        bool active = false;
        int a = -1, b = -1;
        LinkType type = LinkType::syncPosition;
    };

    SpscQueue<Command, 4096> queue;
    std::uint64_t posted = 0;
    std::atomic<std::uint64_t> processed { 0 };

    std::array<Player, maxPlayers> players;
    std::array<Clock, maxClocks> clocks;
    std::array<const SampleData*, maxPoolSlots> poolSlots {};
    int poolCount = 0;

    std::array<ClockEvent, maxEventsPerBlock> events {};
    std::array<Link, maxLinks> links {};
    std::array<double, maxPlayers> phaseError {};
    Rng linkRng { 0x5EEDull };

    double sampleRate = 48000.0;
    double bpm = 120.0;
    double beat = 0.0;
    bool playing = false;

    double masterGain = 0.8, masterGainSmoothed = 0.8, smoothCoeff = 0.0;

    std::array<std::atomic<float>, maxPlayers> playerPeaks {};
    std::atomic<float> masterPeakValue { 0.0f };
    std::atomic<double> beatPos { 0.0 };
    std::atomic<bool> playingFlag { false };
};

} // namespace f13ld
