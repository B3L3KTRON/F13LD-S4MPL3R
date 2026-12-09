#pragma once

#include "WavWriter.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace f13ld
{

/** Records the master output.

    Two paths, both fed by push() on the audio thread:
    - Recording: frames go through a lock-free ring to a writer thread,
      which streams them to a WAV file. The audio thread never waits.
    - Retro buffer: always on. Keeps the last few minutes in memory, so a
      good moment can be kept after it happened (saveRetro).

    Threading: push() on the audio thread only. Everything else on one
    non-audio thread. prepare() only while audio is stopped. */
class Recorder
{
public:
    explicit Recorder (double retroSeconds = 180.0, double fifoSeconds = 8.0);
    ~Recorder();

    /** Allocates the buffers. Call while audio is stopped. */
    void prepare (double sampleRate);

    // Audio thread -----------------------------------------------------------
    void push (const float* left, const float* right, int numFrames) noexcept;

    // Message thread ---------------------------------------------------------
    bool startRecording (const std::string& path);
    /** Stops, writes what is still queued and closes the file. */
    void stopRecording();
    bool isRecording() const noexcept { return recording.load (std::memory_order_acquire); }
    double recordedSeconds() const noexcept;
    const std::string& currentPath() const noexcept { return path; }

    /** Writes the last `seconds` of the retro buffer to a WAV file. */
    bool saveRetro (const std::string& path, double seconds) const;
    double retroAvailableSeconds() const noexcept;
    double retroCapacitySeconds() const noexcept { return retroSeconds; }

    /** Frames the writer could not keep up with (should stay 0). */
    std::uint64_t droppedFrames() const noexcept { return dropped.load (std::memory_order_relaxed); }

    double getSampleRate() const noexcept { return sampleRate; }

private:
    void writerLoop();
    std::size_t drainToFile (bool all);

    double retroSeconds, fifoSeconds;
    double sampleRate = 48000.0;

    // Retro ring: interleaved stereo; totalFrames counts every frame ever pushed.
    std::vector<float> retro;
    std::size_t retroFrames = 0;
    std::atomic<std::uint64_t> totalFrames { 0 };

    // Record FIFO: interleaved stereo, single producer / single consumer.
    std::vector<float> fifo;
    std::size_t fifoFrames = 0;
    std::atomic<std::uint64_t> fifoWrite { 0 }, fifoRead { 0 };

    std::atomic<bool> recording { false };
    std::atomic<bool> writerRunning { false };
    std::atomic<std::uint64_t> dropped { 0 };
    std::atomic<std::uint64_t> recordedFrames { 0 };

    std::unique_ptr<std::thread> writer;
    WavWriter wav;
    std::vector<float> chunk;
    std::string path;
};

} // namespace f13ld
