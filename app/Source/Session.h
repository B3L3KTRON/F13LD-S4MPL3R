#pragma once

#include <f13ld/FieldModel.h>

#include <juce_core/juce_core.h>

#include <array>
#include <optional>
#include <vector>

/** A session file (.f13ld): the field, the samples it uses, snapshots and
    mixer settings, as readable JSON. Samples are stored as file paths, and
    as slices of a file where they were cut. */
struct SessionData
{
    struct SampleEntry
    {
        int slot = -1;
        juce::String path;
        juce::String name;
        double sliceStart = 0.0, sliceEnd = 0.0; // seconds; both 0 = the whole file
    };

    f13ld::FieldModel::State field;
    std::vector<SampleEntry> samples;
    std::array<std::optional<f13ld::FieldModel::State>, 8> snapshots;
    double volumeDb = -3.0;
    int theme = 1;
    double morphSeconds = 2.0;
    bool mutateOnRecall = false;

    static constexpr int formatVersion = 1;
    static constexpr const char* fileExtension = ".f13ld";

    juce::String toJson() const;
    static std::optional<SessionData> fromJson (const juce::String& json, juce::String& error);
};

namespace SessionJson
{
    juce::var stateToVar (const f13ld::FieldModel::State& s);
    f13ld::FieldModel::State stateFromVar (const juce::var& v);
}
