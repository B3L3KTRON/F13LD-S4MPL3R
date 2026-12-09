#pragma once

#include <cstdint>
#include <cstdio>
#include <string>

namespace f13ld
{

/** Streaming WAV writer: 32-bit float, stereo, interleaved.
    Sizes in the header are patched on close, so a file is valid
    even when it grows for hours. Not for the audio thread. */
class WavWriter
{
public:
    WavWriter() = default;
    ~WavWriter() { close(); }

    WavWriter (const WavWriter&) = delete;
    WavWriter& operator= (const WavWriter&) = delete;

    bool open (const std::string& path, double sampleRate);
    bool writeInterleaved (const float* frames, std::size_t numFrames);
    void close();

    bool isOpen() const noexcept { return file != nullptr; }
    std::uint64_t framesWritten() const noexcept { return frames; }

private:
    void writeHeader (std::uint64_t dataBytes);

    std::FILE* file = nullptr;
    std::uint32_t rate = 48000;
    std::uint64_t frames = 0;
};

} // namespace f13ld
