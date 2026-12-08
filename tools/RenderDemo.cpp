// Offline render: runs the engine without an audio device and writes a WAV file.
// Usage: f13ld_render out.wav [seconds] [sample1.wav sample2.wav ...]
// Without samples it builds a few synthetic ones. Same seed, same result.

#include "f13ld/Engine.h"
#include "f13ld/FieldModel.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

using namespace f13ld;

namespace
{
constexpr double kRate = 48000.0;

template <typename T>
void put (std::ofstream& f, T v) { f.write (reinterpret_cast<const char*> (&v), sizeof (T)); }

bool writeWav (const std::string& path, const std::vector<float>& l, const std::vector<float>& r, double rate)
{
    std::ofstream f (path, std::ios::binary);
    if (! f)
        return false;

    const auto frames = static_cast<std::uint32_t> (l.size());
    const std::uint32_t dataBytes = frames * 2 * 4;

    f.write ("RIFF", 4); put<std::uint32_t> (f, 36 + dataBytes); f.write ("WAVE", 4);
    f.write ("fmt ", 4); put<std::uint32_t> (f, 16);
    put<std::uint16_t> (f, 3); // IEEE float
    put<std::uint16_t> (f, 2);
    put<std::uint32_t> (f, static_cast<std::uint32_t> (rate));
    put<std::uint32_t> (f, static_cast<std::uint32_t> (rate) * 8);
    put<std::uint16_t> (f, 8);
    put<std::uint16_t> (f, 32);
    f.write ("data", 4); put<std::uint32_t> (f, dataBytes);

    for (std::size_t i = 0; i < l.size(); ++i)
    {
        put<float> (f, l[i]);
        put<float> (f, r[i]);
    }
    return true;
}

/** Minimal reader: PCM 16/24/32-bit and float 32-bit, mono or stereo. */
SampleRef readWav (const std::string& path)
{
    std::ifstream f (path, std::ios::binary);
    if (! f)
        return {};

    std::vector<char> bytes ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
    if (bytes.size() < 44 || std::memcmp (bytes.data(), "RIFF", 4) != 0 || std::memcmp (bytes.data() + 8, "WAVE", 4) != 0)
        return {};

    auto u16 = [&] (std::size_t at) { std::uint16_t v; std::memcpy (&v, bytes.data() + at, 2); return v; };
    auto u32 = [&] (std::size_t at) { std::uint32_t v; std::memcpy (&v, bytes.data() + at, 4); return v; };

    int format = 0, channels = 0, bits = 0;
    double rate = 0.0;
    std::size_t pos = 12, dataAt = 0, dataLen = 0;

    while (pos + 8 <= bytes.size())
    {
        const std::uint32_t len = u32 (pos + 4);
        if (std::memcmp (bytes.data() + pos, "fmt ", 4) == 0)
        {
            format = u16 (pos + 8);
            channels = u16 (pos + 10);
            rate = u32 (pos + 12);
            bits = u16 (pos + 22);
            if (format == 0xFFFE && len >= 26)
                format = u16 (pos + 32); // WAVE_FORMAT_EXTENSIBLE sub-format
        }
        else if (std::memcmp (bytes.data() + pos, "data", 4) == 0)
        {
            dataAt = pos + 8;
            dataLen = std::min<std::size_t> (len, bytes.size() - dataAt);
        }
        pos += 8 + len + (len & 1);
    }

    if (dataAt == 0 || channels < 1 || bits < 16)
        return {};

    const std::size_t frameBytes = static_cast<std::size_t> (channels * bits / 8);
    const std::size_t frames = dataLen / frameBytes;
    std::vector<float> l (frames), r (frames);

    auto sampleAt = [&] (std::size_t at) -> float
    {
        const char* p = bytes.data() + at;
        if (format == 3 && bits == 32) { float v; std::memcpy (&v, p, 4); return v; }
        if (bits == 16) { std::int16_t v; std::memcpy (&v, p, 2); return static_cast<float> (v) / 32768.0f; }
        if (bits == 24) { const std::int32_t v = (static_cast<std::uint8_t> (p[0]) << 8) | (static_cast<std::uint8_t> (p[1]) << 16) | (static_cast<std::uint8_t> (p[2]) << 24); return static_cast<float> (v) / 2147483648.0f; }
        if (bits == 32) { std::int32_t v; std::memcpy (&v, p, 4); return static_cast<float> (v) / 2147483648.0f; }
        return 0.0f;
    };

    for (std::size_t i = 0; i < frames; ++i)
    {
        const std::size_t at = dataAt + i * frameBytes;
        l[i] = sampleAt (at);
        r[i] = channels > 1 ? sampleAt (at + static_cast<std::size_t> (bits / 8)) : l[i];
    }

    return SampleData::fromChannels (std::move (l), std::move (r), rate, path);
}

std::vector<SampleRef> syntheticSamples()
{
    std::vector<SampleRef> out;
    Rng rng (2026);

    // 1. Detuned sine pad
    {
        std::vector<float> l (96000), r (96000);
        for (std::size_t i = 0; i < l.size(); ++i)
        {
            const double t = static_cast<double> (i) / kRate;
            l[i] = 0.3f * static_cast<float> (std::sin (2 * M_PI * 196.0 * t) + 0.5 * std::sin (2 * M_PI * 293.7 * t));
            r[i] = 0.3f * static_cast<float> (std::sin (2 * M_PI * 196.6 * t) + 0.5 * std::sin (2 * M_PI * 294.2 * t));
        }
        out.push_back (SampleData::fromChannels (l, r, kRate, "pad"));
    }
    // 2. Filtered noise bursts
    {
        std::vector<float> l (48000);
        float y = 0.0f;
        for (std::size_t i = 0; i < l.size(); ++i)
        {
            const float env = (i % 6000) < 900 ? 1.0f : 0.05f;
            y += 0.2f * (static_cast<float> (rng.range (-1.0, 1.0)) - y);
            l[i] = 0.6f * y * env;
        }
        out.push_back (SampleData::fromChannels (l, {}, kRate, "noise"));
    }
    // 3. Digital blips
    {
        std::vector<float> l (24000);
        for (std::size_t i = 0; i < l.size(); ++i)
        {
            const double t = static_cast<double> (i) / kRate;
            l[i] = (i % 3000) < 400 ? 0.4f * static_cast<float> (std::sin (2 * M_PI * 1760.0 * t) > 0 ? 1 : -1) : 0.0f;
        }
        out.push_back (SampleData::fromChannels (l, {}, kRate, "blips"));
    }
    return out;
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("usage: %s out.wav [seconds] [sample.wav ...]\n", argv[0]);
        return 2;
    }

    const std::string outPath = argv[1];
    const double seconds = argc > 2 ? std::atof (argv[2]) : 20.0;

    std::vector<SampleRef> samples;
    for (int i = 3; i < argc; ++i)
        if (auto s = readWav (argv[i]))
            samples.push_back (s);
        else
            std::printf ("skipped %s (unsupported or unreadable)\n", argv[i]);

    if (samples.empty())
        samples = syntheticSamples();

    Engine engine;
    engine.prepare (kRate, 256);
    SamplePool pool;
    FieldModel field (engine, 1234);

    std::vector<int> slots;
    for (auto& s : samples)
    {
        const int slot = pool.add (s);
        Command c;
        c.type = CommandType::poolSetSlot;
        c.index = slot;
        c.sample = pool.get (slot);
        engine.post (c);
        slots.push_back (slot);
    }

    // A small polyrhythmic field: two clocks, five players.
    field.setTempo (96.0);
    field.setLoopMaxSeconds (0.6);
    field.setPlaying (true);
    field.addClock (0.3, 0.5, 8);
    field.addClock (0.7, 0.5, 16);

    const double xs[] = { 0.2, 0.35, 0.62, 0.75, 0.8 };
    const double ys[] = { 0.45, 0.6, 0.4, 0.55, 0.45 };
    for (int i = 0; i < 5; ++i)
    {
        const int id = *field.addPlayer (xs[i], ys[i], slots[static_cast<std::size_t> (i) % slots.size()]);
        field.setPlayerChangeProbability (id, FieldModel::changeProbabilityFromSlider (0.4));
    }

    const int block = 256;
    const auto total = static_cast<std::size_t> (seconds * kRate);
    std::vector<float> outL, outR, bl (block), br (block);
    outL.reserve (total);
    outR.reserve (total);

    while (outL.size() < total)
    {
        engine.process (bl.data(), br.data(), block);
        outL.insert (outL.end(), bl.begin(), bl.end());
        outR.insert (outR.end(), br.begin(), br.end());
        pool.collectGarbage (engine.processedCommands());
    }

    if (! writeWav (outPath, outL, outR, kRate))
    {
        std::printf ("could not write %s\n", outPath.c_str());
        return 1;
    }

    std::printf ("wrote %s (%.1f s, %zu samples in pool)\n", outPath.c_str(), seconds, samples.size());
    return 0;
}
