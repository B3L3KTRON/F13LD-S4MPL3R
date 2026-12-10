#pragma once

#include "WavWriter.h"

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace f13ld
{

/** Receives the engine's tracks on the audio thread, block by block. */
class StemSink
{
public:
    virtual ~StemSink() = default;
    virtual void pushTrack (int track, const float* left, const float* right, int numFrames) noexcept = 0;
    /** Called once per engine block after all tracks: fills tracks that sent nothing with silence. */
    virtual void endBlock (int numFrames) noexcept = 0;
};

/** Records every player as its own stereo WAV, plus the effect returns and
    the master, all starting at the same sample and the same length.

    Track numbers: 0..63 players, 64 = returns (delay + reverb), 65 = master.
    A player's file is only written if it ever made a sound; leading silence
    is filled in so every file stays aligned.

    Threads: push/endBlock on the audio thread (lock-free, never waits).
    start/stop/setTrackName on the message thread. A writer thread drains
    to disk. */
class StemRecorder : public StemSink
{
public:
    static constexpr int playerTracks = 64;
    static constexpr int returnsTrack = 64;
    static constexpr int masterTrack = 65;
    static constexpr int trackCount = 66;

    explicit StemRecorder (double fifoSeconds = 3.0);
    ~StemRecorder() override;

    /** Message thread. Creates the folder's files as tracks become audible. */
    bool start (const std::string& folder, double sampleRate);
    void stop();
    bool isRecording() const noexcept { return armed.load (std::memory_order_acquire); }

    /** Name used in a player track's file name (set before it first sounds). */
    void setTrackName (int track, const std::string& name);

    double recordedSeconds() const noexcept;
    std::uint64_t droppedFrames() const noexcept { return dropped.load (std::memory_order_relaxed); }
    int filesWritten() const noexcept { return filesOpened.load (std::memory_order_relaxed); }

    // StemSink (audio thread)
    void pushTrack (int track, const float* left, const float* right, int numFrames) noexcept override;
    void endBlock (int numFrames) noexcept override;

private:
    struct Track
    {
        std::vector<float> fifo;                  // interleaved stereo
        std::atomic<std::uint64_t> write { 0 }, read { 0 };
        bool pushedThisBlock = false;             // audio thread only
        WavWriter wav;                            // writer thread only
        std::uint64_t framesConsumed = 0;         // writer thread only
        std::string name;                         // guarded by nameLock
    };

    void writerLoop();
    void drain (Track& t, int index);
    std::string fileNameFor (int index);
    void waitForAudioThread() const;

    double fifoSeconds;
    double rate = 48000.0;
    std::size_t fifoFrames = 0;
    std::array<Track, trackCount> tracks;

    std::atomic<bool> armed { false };
    std::atomic<int> pushing { 0 };
    std::atomic<bool> writerRunning { false };
    std::atomic<std::uint64_t> dropped { 0 }, frames { 0 };
    std::atomic<int> filesOpened { 0 };

    std::unique_ptr<std::thread> writer;
    std::mutex nameLock;
    std::string folderPath;
    std::vector<float> chunk, zeros;
};

} // namespace f13ld
