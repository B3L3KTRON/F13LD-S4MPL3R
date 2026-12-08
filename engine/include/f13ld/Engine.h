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

    SpscQueue<Command, 4096> queue;
    std::uint64_t posted = 0;
    std::atomic<std::uint64_t> processed { 0 };

    std::array<Player, maxPlayers> players;
    std::array<Clock, maxClocks> clocks;
    std::array<const SampleData*, maxPoolSlots> poolSlots {};
    int poolCount = 0;

    std::array<ClockEvent, maxEventsPerBlock> events {};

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
