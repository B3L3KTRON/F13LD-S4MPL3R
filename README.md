# F13LD S4MPL3R

フィールド・サンプラー — a generative sample instrument for macOS.

Load your own samples, place them in a field, and let clocks, sweeps, distance and
probability compose with them. Position is meaning.

> Status: v1. Free.

## The field

- **Sample shelf** (left): every loaded sample with its sigil, a glyph drawn from its sound
  - drop files or folders on the shelf to park them; drag a tile into the field to play it
  - right-click the shelf: **Add samples...**; right-click a tile: remove the sample and its players
  - **SLICE**: files are cut at their attacks into separate samples (onset detection)
  - **A-Z / TONE**: sort by name, or by tone from dark to bright; tooltips show brightness,
    loudness and how noisy a sample is
  - loading, slicing and analysis run in the background
- **Players**: crossfaded loop windows that drift on every trigger, speed 1/4x to 2x,
  random sample swaps (never / rarely / sometimes / often). Drag a player off the field to remove it.
- **Clocks** (double-click, or right-click → Add clock): 1/2 to 1/32; a clock drives every
  player in its reach, the nearest clock wins. Euclidean patterns and trigger probability.
- **Step rings** (right-click → Add step ring, or a clock's Pattern menu): 8, 16 or 32 steps
  around the clock. Click a step: on/off · drag up/down: pitch ±12 semitones ·
  Shift-drag: level · Alt-click: probability 100/75/50/25 %
- **Radar sweeps** (right-click → Add radar sweep): a line turns in tempo and plays every
  player it passes; the angle around the sweep is the time of the note. One turn = 1-8 bars,
  turn or pendulum, either direction, note length 1/16, 1/4 or 1 bar.
- **Links** form by geometry between players:
  - one above the other: **sync position** (read heads pulled together by a slight rate bend)
  - side by side: **sync loop** (loop windows converge)
  - on a diagonal: **jump** (positions swap now and then, crossfaded)
- **Effect zones** (right-click → Add effect zone): low-pass, high-pass, crush, reverse, delay,
  reverb. Full depth in the centre, fading to the edge. Delay (dotted eighth, ping-pong) and
  reverb are shared sends, so their tails ring out.
- Drag the **edge of any circle** to change its reach (or scroll over it).
- **RND**: a new field from your samples: clocks, step rings, sweeps, players, alignments,
  zones, tempo, loop length.

## Sessions, undo, snapshots

- **SAVE / LOAD** (Cmd+S, Cmd+Shift+S, Cmd+O): `.f13ld` session files (JSON with sample paths
  and slice regions). A moved session folder is searched by file name.
- Autosave every 30 s; after a crash the app offers to restore the field.
- **Undo / redo** for every edit: Cmd+Z, Cmd+Shift+Z.
- **Snapshots 1-8** (bottom bar, keys 1-8): click empty = store, click = recall,
  Shift-click = overwrite, Alt-click = clear. Right-click: morph time (0-16 s), mutate on recall.

## MIDI and sync

- **MIDI** button: click for learn mode (click a control, then move a knob or press a pad;
  right-click removes). Learnable: ON, CLR, RND, tempo, loop, volume, REC, KEEP, snapshots.
- Right-click **MIDI**: send MIDI clock to a device, follow incoming MIDI clock (tempo and
  start/stop), save and load mapping templates (`.f13ldmidi`), e.g. one for the M-Audio UC-33
  and one for the Tascam US-428.
- **LINK**: Ableton Link, shares tempo and phase with other apps on the network.

## Recording (the cassette)

- **REC** records the master output to a 32-bit float WAV.
- Right-click **REC** → stems: every player after its effects, the effect returns and the
  master, as separate sample-aligned WAVs in one folder (players that never sound get no file).
- **KEEP** saves the last 30 s, 1 min or 3 min from an always-running retro buffer.
- Click the cassette to open `~/Music/F13LD S4MPL3R`.

## Themes

Sigils (manuscript grid), Instrument panel (oscilloscope), Thermal map (activity heat).

## Build

Requirements: CMake 3.22+, a C++20 compiler, Xcode 15+ on macOS.
JUCE 8.0.4 and Ableton Link 4.1.1 are fetched automatically.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j
ctest --test-dir build -C Release        # engine and app tests
open "build/app/F13LD_S4MPL3R_artefacts/Release/F13LD S4MPL3R.app"
```

Engine only (no JUCE, any platform):

```bash
cmake -S . -B build -DF13LD_BUILD_APP=OFF
cmake --build build -j && ./build/f13ld_tests
./build/f13ld_render out.wav 30 my_sample.wav other.wav   # offline render
```

Every push builds a universal macOS app (Intel and Apple Silicon; macOS 10.13+ on Intel,
11+ on Apple Silicon) on GitHub Actions; download it from the run's artifacts.

## Layout

```
engine/     real-time core, plain C++20, no JUCE
  include/f13ld/Engine.h        audio thread: players, clocks, sweeps, effects, limiter
  include/f13ld/FieldModel.h    message thread: the field, links, zones, state for undo/snapshots
  include/f13ld/Player.h        looping voice
  include/f13ld/Clock.h         divisions, Euclid, probability, step patterns with locks
  include/f13ld/Sweep.h         radar sweep: angle to time, turn and pendulum
  include/f13ld/Effects.h       SVF filters, crush, ping-pong delay, reverb
  include/f13ld/Recorder.h      master recorder and retro buffer
  include/f13ld/StemRecorder.h  per-player stems, returns, master
  include/f13ld/Analysis.h      timbre features, onset detection, slicing
  include/f13ld/SpscQueue.h     lock-free command queue
app/        JUCE application: UI, audio device, loader, sessions, MIDI, Link
tests/      engine tests (no JUCE) and app tests (sessions, loader)
tools/      offline renderer
```

## Real-time rules

The audio thread never allocates, locks, logs or touches files. All changes reach it as
commands through a lock-free queue. Samples removed from the pool are freed only after the
engine has processed every command posted before the removal. Recorders take audio through
lock-free FIFOs drained by their own threads.

## Licence note: Ableton Link

Ableton Link is dual-licensed: GPLv2+ or a proprietary licence from Ableton. Builds with Link
(the default, `-DF13LD_WITH_LINK=ON`) fall under the GPLv2+ when distributed. For a
closed-source paid edition, request Ableton's proprietary licence or build with
`-DF13LD_WITH_LINK=OFF`.

## Next (v2)

Live input as a field source, resample to pool, modulator objects, spectral zones,
OSC with an iPad field view.
