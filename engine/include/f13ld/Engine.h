#pragma once

#include "Clock.h"
#include "Commands.h"
#include "Effects.h"
#include "Player.h"
#include "Sweep.h"
#include "SampleData.h"
#include "SpscQueue.h"
#include "StemRecorder.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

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
    static constexpr int maxSweeps = 8;
    static constexpr int maxPoolSlots = SamplePool::maxSlots;
    static constexpr int maxEventsPerBlock = 512;
    static constexpr int maxLinks = 128;
    static constexpr int blockSize = 256;   // internal processing block

    // Send buses
    static constexpr double delayBeats = 0.75;   // dotted eighth
    static constexpr float delayFeedback = 0.5f;
    static constexpr float delayWet = 0.6f;
    static constexpr float reverbWet = 0.8f;  // full send: wet about 4 dB under dry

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

    /** Renders one block of any size. Output buffers are overwritten. */
    void process (float* outL, float* outR, int numSamples) noexcept;

    /** Audio thread only, right before process(): follow an external clock
        (Ableton Link, MIDI clock) for this block. Small backward corrections
        are ignored, so nothing triggers twice. */
    void setExternalTransport (double beatAtBlockStart, double bpm) noexcept;

    /** Tracks for stem recording (players after their effects, returns, master).
        Set from any thread; the sink must outlive the engine or be reset first. */
    void setStemSink (StemSink* sink) noexcept { stemSink.store (sink, std::memory_order_release); }

    /** Current tempo of the engine (follows an external clock when one is set). */
    double currentTempo() const noexcept { return tempoValue.load (std::memory_order_relaxed); }

    /** Effect amount a player currently has (smoothed), for the UI. */
    float playerFx (int index, FxType type) const noexcept;

    // Meters for the UI ------------------------------------------------------
    float playerPeak (int index) const noexcept { return playerPeaks[static_cast<std::size_t> (index)].load (std::memory_order_relaxed); }
    float masterPeak() const noexcept { return masterPeakValue.load (std::memory_order_relaxed); }
    double beatPosition() const noexcept { return beatPos.load (std::memory_order_relaxed); }
    bool isPlaying() const noexcept { return playingFlag.load (std::memory_order_relaxed); }

    /** Output ceiling of the soft limiter, linear (-1 dBFS). */
    static constexpr float ceiling = 0.891250938f;

private:
    void applyCommand (const Command& c) noexcept;
    void processBlock (float* outL, float* outR, int n, float& peak) noexcept;
    void renderSegment (int start, int n) noexcept;
    float* bufferL (std::size_t player) noexcept { return playerBuffers.data() + player * 2 * blockSize; }
    float* bufferR (std::size_t player) noexcept { return bufferL (player) + blockSize; }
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
    std::array<Sweep, maxSweeps> sweeps;
    std::array<const SampleData*, maxPoolSlots> poolSlots {};
    int poolCount = 0;

    std::array<ClockEvent, maxEventsPerBlock> events {};
    std::array<Link, maxLinks> links {};
    std::array<PlayerFx, maxPlayers> fx {};
    std::vector<float> playerBuffers;                       // maxPlayers x 2 x blockSize
    std::array<float, blockSize> sendDelayL {}, sendDelayR {}, sendReverbL {}, sendReverbR {};
    std::atomic<StemSink*> stemSink { nullptr };
    std::array<float, blockSize> returnL {}, returnR {};
    PingPongDelay delay;
    Reverb reverb;
    std::array<std::atomic<float>, maxPlayers * fxCount> fxMeters {};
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
    std::atomic<double> tempoValue { 120.0 };
    bool externalPending = false;
    double externalBeat = 0.0, externalBpm = 120.0;
};

} // namespace f13ld
