#pragma once

#include <cstdint>

namespace f13ld
{

struct SampleData;

/** Every change from the message thread reaches the audio thread as one of these. */
enum class CommandType : std::uint8_t
{
    // Global
    setPlaying,        // a: 0/1
    setTempo,          // value: BPM
    setMasterGain,     // value: linear gain
    setSeed,           // seed

    // Sample pool view on the audio thread
    poolSetSlot,       // index: slot, sample: pointer or nullptr

    // Players
    playerActivate,    // index, seed
    playerDeactivate,  // index
    playerSetSample,   // index, a: pool slot (-1 = none)
    playerSetClock,    // index, a: clock index (-1 = none)
    playerSetPan,      // index, value: -1..1
    playerSetGain,     // index, value: linear gain
    playerSetSpeed,    // index, value: playback rate multiplier
    playerSetChangeProbability, // index, value: 0..1 per trigger
    playerSetLoopMax,  // index, value: seconds
    playerSetDrift,    // index, value: 0..1

    // Clocks
    clockActivate,     // index, seed
    clockDeactivate,   // index
    clockSetDivision,  // index, a: 2, 4, 8, 16 or 32
    clockSetEuclid,    // index, a: steps, b: hits, c: rotation
    clockSetProbability // index, value: 0..1
};

struct Command
{
    CommandType type = CommandType::setPlaying;
    std::int32_t index = -1;
    std::int32_t a = 0;
    std::int32_t b = 0;
    std::int32_t c = 0;
    double value = 0.0;
    std::uint64_t seed = 0;
    const SampleData* sample = nullptr;
};

} // namespace f13ld
