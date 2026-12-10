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
    playerSetFx,       // index, a: FxType, value: amount 0..1

    // Clocks
    clockActivate,     // index, seed
    clockDeactivate,   // index
    clockSetDivision,  // index, a: 2, 4, 8, 16 or 32
    clockSetEuclid,    // index, a: steps, b: hits, c: rotation
    clockSetProbability, // index, value: 0..1
    clockSetStepMode,  // index, a: 0/1, b: step count (1..32)
    clockSetStep,      // index, a: step, b: on 0/1, c: probability %, value: semitones, value2: level 0..1

    // Radar sweeps
    sweepActivate,     // index, seed
    sweepDeactivate,   // index
    sweepSetParams,    // index, value: beats per turn, a: pendulum 0/1, b: clockwise 0/1, value2: gate beats
    sweepSetTarget,    // index, a: target slot, b: player, value: angle 0..1
    sweepSetTargetCount, // index, a: count

    // Links between players
    linkSet,           // index: link slot, a: player A, b: player B, c: LinkType
    linkClear          // index: link slot
};

/** How two players influence each other, decided by their geometry. */
enum class LinkType : std::int32_t
{
    syncPosition = 0, // one above the other: read positions converge
    syncLoop = 1,     // side by side: loop windows converge
    jump = 2          // on a diagonal: positions swap now and then
};

struct Command
{
    CommandType type = CommandType::setPlaying;
    std::int32_t index = -1;
    std::int32_t a = 0;
    std::int32_t b = 0;
    std::int32_t c = 0;
    double value = 0.0;
    double value2 = 0.0;
    std::uint64_t seed = 0;
    const SampleData* sample = nullptr;
};

} // namespace f13ld
