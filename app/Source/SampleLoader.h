#pragma once

#include <f13ld/SampleData.h>

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

/** Loads samples on background threads: decodes, analyses the timbre and,
    when asked, cuts the file at its attacks. Results come back on the
    message thread. The UI never waits for a file. */
class SampleLoader
{
public:
    struct Request
    {
        juce::File file;
        double sliceStart = 0.0, sliceEnd = 0.0; // load only this region (seconds); both 0 = whole file
        bool slice = false;                      // cut at attacks into several samples
        double sensitivity = 0.5;
    };

    using Done = std::function<void (std::vector<f13ld::SampleRef> samples, const juce::String& error)>;

    explicit SampleLoader (juce::AudioFormatManager& formats);
    ~SampleLoader();

    void load (const Request& request, Done onDone);
    int pending() const noexcept { return pendingJobs.load(); }

    static constexpr double maxSeconds = 600.0;

private:
    static std::vector<f13ld::SampleRef> decode (juce::AudioFormatManager& formats, const Request& r, juce::String& error);

    juce::AudioFormatManager& formats;
    juce::ThreadPool threads { 2 };
    std::atomic<int> pendingJobs { 0 };
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
};
