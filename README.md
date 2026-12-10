# F13LD S4MPL3R

フィールド・サンプラー — a generative sample instrument for macOS.

Load your own samples, place them in a field, and let clocks, distance and
probability compose with them. Position is meaning.

> Status: v1 in development. Free.

## What works now

- **Sample shelf** (left): every loaded sample with its sigil
  - drop files or folders on the shelf to park them, drag a tile into the field to play it
  - right-click a tile to remove the sample (and its players)
- **Field**: drop audio files or folders onto the field to park and place them at once
- **Clocks**: double-click for a 1/8 clock, or right-click for 1/2 to 1/32
  - a clock drives every player inside its reach; the nearest clock wins
  - drag the edge of a circle to change its reach (or scroll over it)
  - Euclidean patterns E(3,8), E(5,16), E(7,16), E(11,16) and trigger probability
- **Step ring** (right-click empty space → Add step ring, or turn any clock into one
  via its Pattern menu): 8, 16 or 32 steps around the clock, with locks per step
  - click a step: on / off · drag up / down: pitch (±12 semitones) · Shift-drag: level ·
    Alt-click: probability 100 / 75 / 50 / 25 %
- **Radar sweep** (right-click → Add radar sweep): a line turns around its centre and plays
  every player it passes. Angle = time: move a player around the sweep to move its note
  - one turn = 1, 2, 3, 4 or 8 bars; turn or pendulum; clockwise or counter-clockwise
  - note length short (1/16), medium (1/4) or long (1 bar)
- **Players**: crossfaded loop windows that drift on every trigger, speed 1/4x to 2x,
  random sample swaps (never / rarely / sometimes / often)
- **Engine**: sample-accurate clock ticks, click-free loop seams (equal-power
  crossfades over 4 read heads), soft limiter at -1 dBFS
- **Themes**: Sigils, Instrument panel, Thermal map
- **Audio**: device selection, tempo 60 to 180 BPM, loop max, volume up to +8 dB

## Build

Requirements: CMake 3.22+, a C++20 compiler, Xcode 15+ on macOS.
JUCE 8.0.4 is fetched automatically.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j
ctest --test-dir build -C Release        # engine tests
open "build/app/F13LD_S4MPL3R_artefacts/Release/F13LD S4MPL3R.app"
```

Engine only (no JUCE, any platform):

```bash
cmake -S . -B build -DF13LD_BUILD_APP=OFF
cmake --build build -j && ./build/f13ld_tests
./build/f13ld_render out.wav 30 my_sample.wav other.wav   # offline render
```

Every push builds a universal macOS app on GitHub Actions (`macos-15`);
download it from the run's artifacts.

## Layout

```
engine/     real-time core, plain C++20, no JUCE
  include/f13ld/Engine.h      audio thread: players, clocks, scheduler, limiter
  include/f13ld/FieldModel.h  message thread: positions, reach, links
  include/f13ld/Player.h      looping voice
  include/f13ld/Clock.h       divisions, Euclid, probability, step patterns with locks
  include/f13ld/Sweep.h       radar sweep: angle to time, turn and pendulum
  include/f13ld/SpscQueue.h   lock-free command queue
app/        JUCE application (UI, audio device, file loading)
tests/      engine tests
tools/      offline renderer
```

## Real-time rules

The audio thread never allocates, locks, logs or touches files.
All changes reach it as commands through a lock-free queue. Samples
removed from the pool are freed only after the engine has processed
every command posted before the removal.

## Roadmap

See the product spec. Next for v1: background loader with slicing and
timbre analysis, the sample pool strip, geometry links (sync position,
sync loop, jump), effect zones, multitrack and retrospective recording,
MIDI learn with UC-33 / US-428 templates, Ableton Link, sessions, undo,
snapshots.
