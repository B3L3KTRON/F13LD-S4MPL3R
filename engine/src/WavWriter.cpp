#include "f13ld/WavWriter.h"

#include <algorithm>
#include <cstring>

namespace f13ld
{

namespace
{
    void put16 (std::FILE* f, std::uint16_t v) { std::fwrite (&v, 2, 1, f); }
    void put32 (std::FILE* f, std::uint32_t v) { std::fwrite (&v, 4, 1, f); }
}

bool WavWriter::open (const std::string& path, double sampleRate)
{
    close();
    file = std::fopen (path.c_str(), "wb");

    if (file == nullptr)
        return false;

    rate = static_cast<std::uint32_t> (sampleRate > 0.0 ? sampleRate : 48000.0);
    frames = 0;
    writeHeader (0);
    return true;
}

void WavWriter::writeHeader (std::uint64_t dataBytes)
{
    // RIFF sizes are 32-bit: cap at 4 GB (about 3.1 hours at 48 kHz stereo float).
    const auto data = static_cast<std::uint32_t> (std::min<std::uint64_t> (dataBytes, 0xFFFFFFFFull - 36));

    std::fseek (file, 0, SEEK_SET);
    std::fwrite ("RIFF", 1, 4, file);
    put32 (file, 36 + data);
    std::fwrite ("WAVEfmt ", 1, 8, file);
    put32 (file, 16);
    put16 (file, 3);            // IEEE float
    put16 (file, 2);            // stereo
    put32 (file, rate);
    put32 (file, rate * 8);     // bytes per second
    put16 (file, 8);            // block align
    put16 (file, 32);           // bits per sample
    std::fwrite ("data", 1, 4, file);
    put32 (file, data);
}

bool WavWriter::writeInterleaved (const float* interleaved, std::size_t numFrames)
{
    if (file == nullptr)
        return false;

    std::fseek (file, 0, SEEK_END);
    const auto written = std::fwrite (interleaved, sizeof (float) * 2, numFrames, file);
    frames += written;
    return written == numFrames;
}

void WavWriter::close()
{
    if (file == nullptr)
        return;

    writeHeader (frames * 8);
    std::fclose (file);
    file = nullptr;
}

} // namespace f13ld
