#include "f13ld/StemRecorder.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>

namespace f13ld
{

StemRecorder::StemRecorder (double seconds) : fifoSeconds (seconds) {}

StemRecorder::~StemRecorder()
{
    stop();
}

void StemRecorder::waitForAudioThread() const
{
    // A push that saw `armed` just before it was cleared may still be running.
    while (pushing.load (std::memory_order_acquire) > 0)
        std::this_thread::yield();
}

bool StemRecorder::start (const std::string& folder, double sampleRate)
{
    stop();

    folderPath = folder;
    rate = sampleRate > 0.0 ? sampleRate : 48000.0;
    const auto needed = static_cast<std::size_t> (fifoSeconds * rate);

    // The audio thread does not touch the tracks while not armed: safe to (re)allocate.
    waitForAudioThread();
    if (fifoFrames != needed)
    {
        fifoFrames = needed;
        for (auto& t : tracks)
            t.fifo.assign (fifoFrames * 2, 0.0f);
    }

    for (auto& t : tracks)
    {
        t.write.store (0, std::memory_order_relaxed);
        t.read.store (0, std::memory_order_relaxed);
        t.pushedThisBlock = false;
        t.framesConsumed = 0;
    }

    chunk.assign (4096 * 2, 0.0f);
    zeros.assign (4096 * 2, 0.0f);
    dropped.store (0);
    frames.store (0);
    filesOpened.store (0);

    writerRunning.store (true, std::memory_order_release);
    writer = std::make_unique<std::thread> ([this] { writerLoop(); });
    armed.store (true, std::memory_order_release);
    return true;
}

void StemRecorder::stop()
{
    if (writer == nullptr)
        return;

    armed.store (false, std::memory_order_release);
    waitForAudioThread();

    writerRunning.store (false, std::memory_order_release);
    writer->join();
    writer.reset();

    for (int i = 0; i < trackCount; ++i)
    {
        drain (tracks[static_cast<std::size_t> (i)], i);
        tracks[static_cast<std::size_t> (i)].wav.close();
    }
}

void StemRecorder::setTrackName (int track, const std::string& name)
{
    if (track < 0 || track >= trackCount)
        return;

    std::lock_guard<std::mutex> lock (nameLock);
    tracks[static_cast<std::size_t> (track)].name = name;
}

double StemRecorder::recordedSeconds() const noexcept
{
    return static_cast<double> (frames.load (std::memory_order_relaxed)) / rate;
}

//==============================================================================
void StemRecorder::pushTrack (int track, const float* left, const float* right, int numFrames) noexcept
{
    if (! armed.load (std::memory_order_acquire) || track < 0 || track >= trackCount || numFrames <= 0)
        return;

    pushing.fetch_add (1, std::memory_order_acq_rel);

    if (armed.load (std::memory_order_acquire))
    {
        auto& t = tracks[static_cast<std::size_t> (track)];
        const auto n = static_cast<std::size_t> (numFrames);
        const auto w = t.write.load (std::memory_order_relaxed);
        const auto r = t.read.load (std::memory_order_acquire);
        const std::size_t space = fifoFrames - static_cast<std::size_t> (w - r);

        if (space >= n)
        {
            for (std::size_t i = 0; i < n; ++i)
            {
                const auto at = static_cast<std::size_t> ((w + i) % fifoFrames) * 2;
                t.fifo[at] = left[i];
                t.fifo[at + 1] = right[i];
            }
            t.write.store (w + n, std::memory_order_release);
        }
        else
        {
            // Never block the audio thread: the frames are lost and counted.
            // (With a 3 s FIFO drained every 15 ms this does not happen.)
            dropped.fetch_add (n, std::memory_order_relaxed);
        }

        t.pushedThisBlock = true;
    }

    pushing.fetch_sub (1, std::memory_order_acq_rel);
}

void StemRecorder::endBlock (int numFrames) noexcept
{
    if (! armed.load (std::memory_order_acquire) || numFrames <= 0)
        return;

    pushing.fetch_add (1, std::memory_order_acq_rel);

    if (armed.load (std::memory_order_acquire))
    {
        const auto n = static_cast<std::size_t> (numFrames);

        for (auto& t : tracks)
        {
            if (! t.pushedThisBlock)
            {
                // Silent track this block: zeros keep it in step with the others.
                const auto w = t.write.load (std::memory_order_relaxed);
                const auto r = t.read.load (std::memory_order_acquire);
                if (fifoFrames - static_cast<std::size_t> (w - r) >= n)
                {
                    for (std::size_t i = 0; i < n; ++i)
                    {
                        const auto at = static_cast<std::size_t> ((w + i) % fifoFrames) * 2;
                        t.fifo[at] = 0.0f;
                        t.fifo[at + 1] = 0.0f;
                    }
                    t.write.store (w + n, std::memory_order_release);
                }
                else
                {
                    dropped.fetch_add (n, std::memory_order_relaxed);
                }
            }
            t.pushedThisBlock = false;
        }

        frames.fetch_add (n, std::memory_order_relaxed);
    }

    pushing.fetch_sub (1, std::memory_order_acq_rel);
}

//==============================================================================
std::string StemRecorder::fileNameFor (int index)
{
    if (index == masterTrack)  return "00 master.wav";
    if (index == returnsTrack) return "99 returns (delay + reverb).wav";

    std::string name;
    {
        std::lock_guard<std::mutex> lock (nameLock);
        name = tracks[static_cast<std::size_t> (index)].name;
    }

    // Keep file names portable: letters, digits, space, dot, dash, underscore.
    std::string clean;
    for (char c : name)
        clean += (std::isalnum (static_cast<unsigned char> (c)) || c == ' ' || c == '-' || c == '_' || c == '.') ? c : '_';

    char number[16];
    std::snprintf (number, sizeof (number), "%02d", index + 1);
    return std::string (number) + " player" + (clean.empty() ? "" : " " + clean) + ".wav";
}

void StemRecorder::drain (Track& t, int index)
{
    const auto r = t.read.load (std::memory_order_relaxed);
    const auto w = t.write.load (std::memory_order_acquire);
    std::size_t available = static_cast<std::size_t> (w - r);
    std::size_t done = 0;
    const std::size_t chunkFrames = chunk.size() / 2;

    while (available > 0)
    {
        const std::size_t n = std::min (available, chunkFrames);
        bool sound = false;

        for (std::size_t i = 0; i < n; ++i)
        {
            const auto at = static_cast<std::size_t> ((r + done + i) % fifoFrames) * 2;
            chunk[i * 2] = t.fifo[at];
            chunk[i * 2 + 1] = t.fifo[at + 1];
            sound = sound || chunk[i * 2] != 0.0f || chunk[i * 2 + 1] != 0.0f;
        }

        // Files open on first sound (master and returns always), with the
        // silence before it written out so every stem starts at zero.
        const bool always = index == masterTrack || index == returnsTrack;
        if (! t.wav.isOpen() && (sound || always))
        {
            if (t.wav.open (folderPath + "/" + fileNameFor (index), rate))
            {
                filesOpened.fetch_add (1, std::memory_order_relaxed);
                for (std::uint64_t left = t.framesConsumed; left > 0;)
                {
                    const auto z = static_cast<std::size_t> (std::min<std::uint64_t> (left, zeros.size() / 2));
                    t.wav.writeInterleaved (zeros.data(), z);
                    left -= z;
                }
            }
        }

        if (t.wav.isOpen())
            t.wav.writeInterleaved (chunk.data(), n);

        t.framesConsumed += n;
        done += n;
        available -= n;
    }

    t.read.store (r + done, std::memory_order_release);
}

void StemRecorder::writerLoop()
{
    while (writerRunning.load (std::memory_order_acquire))
    {
        for (int i = 0; i < trackCount; ++i)
            drain (tracks[static_cast<std::size_t> (i)], i);

        std::this_thread::sleep_for (std::chrono::milliseconds (15));
    }
}

} // namespace f13ld
