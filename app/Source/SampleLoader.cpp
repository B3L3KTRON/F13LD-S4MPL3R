#include "SampleLoader.h"

#include <f13ld/Analysis.h>

SampleLoader::SampleLoader (juce::AudioFormatManager& f) : formats (f) {}

SampleLoader::~SampleLoader()
{
    *alive = false;
    threads.removeAllJobs (true, 10000);
}

void SampleLoader::load (const Request& request, Done onDone)
{
    ++pendingJobs;

    threads.addJob ([this, request, onDone = std::move (onDone), guard = alive]
    {
        juce::String error;
        auto samples = decode (formats, request, error);

        juce::MessageManager::callAsync ([this, guard, onDone, samples = std::move (samples), error]
        {
            if (! *guard)
                return;
            --pendingJobs;
            onDone (samples, error);
        });
    });
}

std::vector<f13ld::SampleRef> SampleLoader::decode (juce::AudioFormatManager& formats, const Request& r, juce::String& error)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (r.file));

    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
    {
        error = "Cannot read " + r.file.getFileName();
        return {};
    }

    const double rate = reader->sampleRate;
    const bool region = r.sliceEnd > r.sliceStart;
    const auto first = region ? static_cast<juce::int64> (r.sliceStart * rate) : juce::int64 (0);
    const auto last = region ? juce::jmin (reader->lengthInSamples, static_cast<juce::int64> (r.sliceEnd * rate)) : reader->lengthInSamples;
    const auto frames = static_cast<int> (juce::jmin<juce::int64> (last - first, static_cast<juce::int64> (rate * maxSeconds)));

    if (frames <= 0)
    {
        error = "Empty region in " + r.file.getFileName();
        return {};
    }

    const int channels = juce::jmin (2, static_cast<int> (reader->numChannels));
    juce::AudioBuffer<float> buffer (channels, frames);
    reader->read (&buffer, 0, frames, first, true, channels > 1);

    const float* left = buffer.getReadPointer (0);
    const float* right = buffer.getReadPointer (channels > 1 ? 1 : 0);

    std::vector<float> mono (static_cast<std::size_t> (frames));
    for (int i = 0; i < frames; ++i)
        mono[static_cast<std::size_t> (i)] = 0.5f * (left[i] + right[i]);

    const auto name = r.file.getFileNameWithoutExtension().toStdString();
    const auto path = r.file.getFullPathName().toStdString();
    const double offsetSeconds = static_cast<double> (first) / rate;

    auto make = [&] (std::size_t from, std::size_t to, const std::string& label, bool isSlice)
    {
        std::vector<float> l (left + from, left + to), rr;
        if (channels > 1)
            rr.assign (right + from, right + to);

        auto data = std::make_shared<f13ld::SampleData> (*f13ld::SampleData::fromChannels (std::move (l), std::move (rr), rate, label, path));
        const auto features = f13ld::analyse (mono.data() + from, to - from, rate);
        data->brightnessHz = features.brightnessHz;
        data->loudnessDb = features.loudnessDb;
        data->noisiness = features.noisiness;

        // A slice remembers where it came from, so sessions can load it again.
        if (isSlice || region)
        {
            data->sliceStart = offsetSeconds + static_cast<double> (from) / rate;
            data->sliceEnd = offsetSeconds + static_cast<double> (to) / rate;
        }

        return f13ld::SampleRef (data);
    };

    std::vector<f13ld::SampleRef> out;

    if (r.slice)
    {
        const auto slices = f13ld::sliceAtOnsets (mono.data(), mono.size(), rate, r.sensitivity);

        if (slices.size() > 1)
        {
            int number = 1;
            for (const auto& s : slices)
                out.push_back (make (s.start, s.end, name + " " + juce::String (number++).paddedLeft ('0', 2).toStdString(), true));
            return out;
        }
    }

    out.push_back (make (0, static_cast<std::size_t> (frames), name, false));
    return out;
}
