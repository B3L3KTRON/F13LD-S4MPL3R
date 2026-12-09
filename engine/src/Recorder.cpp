#include "f13ld/Recorder.h"

#include <algorithm>
#include <chrono>

namespace f13ld
{

namespace
{
    // Frames at the oldest end of the retro ring that the audio thread may be
    // overwriting while we copy: never saved.
    constexpr double retroSafetySeconds = 1.0;
}

Recorder::Recorder (double retroLength, double fifoLength) : retroSeconds (retroLength), fifoSeconds (fifoLength)
{
    prepare (48000.0);
}

Recorder::~Recorder()
{
    stopRecording();
}

void Recorder::prepare (double newSampleRate)
{
    if (isRecording())
        stopRecording();

    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;

    retroFrames = static_cast<std::size_t> ((retroSeconds + retroSafetySeconds) * sampleRate);
    retro.assign (retroFrames * 2, 0.0f);
    totalFrames.store (0, std::memory_order_release);

    fifoFrames = static_cast<std::size_t> (fifoSeconds * sampleRate);
    fifo.assign (fifoFrames * 2, 0.0f);
    fifoWrite.store (0, std::memory_order_release);
    fifoRead.store (0, std::memory_order_release);

    chunk.assign (8192 * 2, 0.0f);
}

void Recorder::push (const float* left, const float* right, int numFrames) noexcept
{
    if (numFrames <= 0 || retroFrames == 0)
        return;

    const auto n = static_cast<std::size_t> (numFrames);

    // Retro ring: always written.
    const std::uint64_t total = totalFrames.load (std::memory_order_relaxed);
    for (std::size_t i = 0; i < n; ++i)
    {
        const std::size_t at = static_cast<std::size_t> ((total + i) % retroFrames) * 2;
        retro[at] = left[i];
        retro[at + 1] = right[i];
    }
    totalFrames.store (total + n, std::memory_order_release);

    // Record FIFO: only while recording. Never waits: frames that do not fit are counted.
    if (! recording.load (std::memory_order_acquire))
        return;

    const std::uint64_t w = fifoWrite.load (std::memory_order_relaxed);
    const std::uint64_t r = fifoRead.load (std::memory_order_acquire);
    const std::size_t space = fifoFrames - static_cast<std::size_t> (w - r);
    const std::size_t m = std::min (n, space);

    for (std::size_t i = 0; i < m; ++i)
    {
        const std::size_t at = static_cast<std::size_t> ((w + i) % fifoFrames) * 2;
        fifo[at] = left[i];
        fifo[at + 1] = right[i];
    }

    fifoWrite.store (w + m, std::memory_order_release);
    recordedFrames.fetch_add (m, std::memory_order_relaxed);

    if (m < n)
        dropped.fetch_add (n - m, std::memory_order_relaxed);
}

bool Recorder::startRecording (const std::string& newPath)
{
    stopRecording();

    if (! wav.open (newPath, sampleRate))
        return false;

    path = newPath;
    recordedFrames.store (0, std::memory_order_relaxed);
    dropped.store (0, std::memory_order_relaxed);

    // The consumer owns the read index: skip anything left from earlier.
    fifoRead.store (fifoWrite.load (std::memory_order_acquire), std::memory_order_release);

    writerRunning.store (true, std::memory_order_release);
    writer = std::make_unique<std::thread> ([this] { writerLoop(); });
    recording.store (true, std::memory_order_release);
    return true;
}

void Recorder::stopRecording()
{
    if (writer == nullptr)
        return;

    recording.store (false, std::memory_order_release);
    writerRunning.store (false, std::memory_order_release);
    writer->join();
    writer.reset();

    drainToFile (true);
    wav.close();
}

double Recorder::recordedSeconds() const noexcept
{
    return static_cast<double> (recordedFrames.load (std::memory_order_relaxed)) / sampleRate;
}

void Recorder::writerLoop()
{
    while (writerRunning.load (std::memory_order_acquire))
        if (drainToFile (false) == 0)
            std::this_thread::sleep_for (std::chrono::milliseconds (10));
}

std::size_t Recorder::drainToFile (bool /*all*/)
{
    const std::uint64_t r = fifoRead.load (std::memory_order_relaxed);
    const std::uint64_t w = fifoWrite.load (std::memory_order_acquire);
    std::size_t available = static_cast<std::size_t> (w - r);
    std::size_t done = 0;
    const std::size_t chunkFrames = chunk.size() / 2;

    while (available > 0)
    {
        const std::size_t n = std::min (available, chunkFrames);

        for (std::size_t i = 0; i < n; ++i)
        {
            const std::size_t at = static_cast<std::size_t> ((r + done + i) % fifoFrames) * 2;
            chunk[i * 2] = fifo[at];
            chunk[i * 2 + 1] = fifo[at + 1];
        }

        wav.writeInterleaved (chunk.data(), n);
        done += n;
        available -= n;
    }

    fifoRead.store (r + done, std::memory_order_release);
    return done;
}

double Recorder::retroAvailableSeconds() const noexcept
{
    const auto total = totalFrames.load (std::memory_order_acquire);
    const auto usable = static_cast<std::uint64_t> (retroSeconds * sampleRate);
    return static_cast<double> (std::min (total, usable)) / sampleRate;
}

bool Recorder::saveRetro (const std::string& file, double seconds) const
{
    const std::uint64_t total = totalFrames.load (std::memory_order_acquire);
    const auto usable = static_cast<std::uint64_t> (retroSeconds * sampleRate);
    const auto wanted = static_cast<std::uint64_t> (std::max (0.0, seconds) * sampleRate);
    const std::uint64_t frames = std::min ({ total, usable, wanted });

    if (frames == 0)
        return false;

    WavWriter out;
    if (! out.open (file, sampleRate))
        return false;

    std::vector<float> block (8192 * 2);
    const std::uint64_t start = total - frames;

    for (std::uint64_t done = 0; done < frames;)
    {
        const auto n = static_cast<std::size_t> (std::min<std::uint64_t> (8192, frames - done));

        for (std::size_t i = 0; i < n; ++i)
        {
            const std::size_t at = static_cast<std::size_t> ((start + done + i) % retroFrames) * 2;
            block[i * 2] = retro[at];
            block[i * 2 + 1] = retro[at + 1];
        }

        out.writeInterleaved (block.data(), n);
        done += n;
    }

    out.close();
    return true;
}

} // namespace f13ld
