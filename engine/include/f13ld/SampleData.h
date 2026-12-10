#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace f13ld
{

/** Immutable audio of one sample or slice, always stored as two channels.
    Built on a background or message thread, then only read by the audio thread. */
struct SampleData
{
    std::vector<float> left;
    std::vector<float> right;
    double sampleRate = 48000.0;
    std::string name;
    std::string path;      // source file, for sessions
    double sliceStart = 0.0, sliceEnd = 0.0; // seconds in the source file when this is a slice

    // Timbre (see Analysis.h), filled in by the loader
    double brightnessHz = 0.0;
    double loudnessDb = -120.0;
    double noisiness = 0.0;

    std::size_t length() const noexcept { return left.size(); }
    double durationSeconds() const noexcept { return sampleRate > 0.0 ? static_cast<double> (length()) / sampleRate : 0.0; }

    /** Builds stereo data from mono or stereo input. */
    static std::shared_ptr<const SampleData> fromChannels (std::vector<float> l, std::vector<float> r,
                                                           double sampleRate, std::string name,
                                                           std::string path = {});
};

using SampleRef = std::shared_ptr<const SampleData>;

/** Owns every sample on the message thread.
    The audio thread only ever sees raw const pointers. A removed sample is
    retired and freed only after the engine has processed every command that
    was queued before the removal, so the audio thread never reads freed memory. */
class SamplePool
{
public:
    /** Adds a sample and returns its slot index, or -1 when the pool is full. */
    int add (SampleRef sample);

    const SampleData* get (int slot) const noexcept;
    SampleRef getRef (int slot) const;
    int size() const noexcept { return static_cast<int> (slots.size()); }

    /** Takes a sample out of the pool. It is freed once processedCommands
        reaches commandIndexAtRemoval (see collectGarbage). */
    SampleRef remove (int slot, std::uint64_t commandIndexAtRemoval);

    /** Frees retired samples the audio thread can no longer reach. */
    void collectGarbage (std::uint64_t processedCommands);

    std::size_t retiredCount() const noexcept { return retired.size(); }

    static constexpr int maxSlots = 1024;

private:
    struct Retired
    {
        SampleRef sample;
        std::uint64_t freeAfter;
    };

    std::vector<SampleRef> slots;
    std::vector<Retired> retired;
};

} // namespace f13ld
