# Revision 0.3.13-dev — Piano Roll length, Drum Kit library, and DSP validation

- Increased Piano Roll pattern capacity from 64 to 16,384 steps (up to 512 bars in 4/4 at 1/32 resolution).
- Added project format `ASH45N12`; older project versions remain readable with their original 64-step MIDI pattern limit.
- MIDI pattern lengths beyond 64 steps now survive save/reopen. The fixed 64-step Channel Rack safely displays/edits its first 64 steps and points users to the Piano Roll for the full pattern.
- Added a Drum Kit library location under the user's application data folder. The Drums library menu can import `.zip` / `.ashkit` archives and open the library folder. No pads, sampler, or sample editor were added.
- Added a dedicated per-effect DSP regression test for all 31 native effects: finite output, bounded output, non-silence, and audible change against the dry test signal.
- MIDI round-trip test now covers patterns longer than 64 steps and the 16,384-step maximum.

Validation: 18/18 dependency-free native tests pass. Full JUCE GUI build could not be run in this Linux environment because the system X11 development header `X11/extensions/Xrandr.h` (and other JUCE desktop development dependencies) is unavailable; compile/runtime verification on Windows remains required.

# Revision 0.3.12-dev — MIDI editor lock-scope reduction

## Piano Roll / Channel Rack (`src/Main.cpp`, `src/Engine.hpp`)
- `MidiWorkspace::paint()` now obtains a value snapshot of the active MIDI pattern and playhead through `Engine::copyMidiPattern()`.
- The shared `Engine::mutex` is released before drawing the rack, piano grid, notes, velocity lane and playhead. Previously the lock remained held for the complete GUI paint operation, directly competing with the audio callback.
- Added a regression check proving the snapshot contains the expected pattern/playhead and releases the engine mutex before returning.

## Validation
- Dependency-free CMake build: passed.
- CTest: 16/16 tests passed after the change.
- Full JUCE GUI configuration could not be completed in this Linux environment because `X11/extensions/Xrandr.h` is missing. The Windows/MSVC GUI build and actual playback still need to be verified on the target machine.

## Remaining real-time limitation
- This reduces one significant source of lock contention in the Piano Roll; it does **not** yet remove the shared mutex from the audio callback. The callback still has its 250 µs bounded wait and can count a missed block if another UI operation holds the lock too long. A lock-free command/snapshot architecture remains necessary for the complete fix.

---

# Revision "phase 2" (piano roll + engine fixes merged)

## Piano roll (`src/Main.cpp`, class `MidiWorkspace`; zoom/scroll maths in `src/PianoView.hpp`)
- **Readable grid:** darker background, black-key rows darker than white-key rows, a bright separator at every octave (C), and vertical lines that distinguish bar (thick), beat (medium) and subdivision (faint). Subdivisions appear as you zoom in. Everything after the end of the pattern is dimmed.
- **Bar ruler** with bar numbers, beat ticks and a playhead marker.
- **Moving playhead (red):** follows the transport and wraps on the pattern length. With **Follow** on, the view pages to the playhead's bar.
- **Choose the bar:** `<` / `>` page bar by bar; the label shows "Bar x / n". `+ Bar` / `- Bar` change the pattern length by one bar (maximum 64 steps = 4 bars in 4/4; `- Bar` refuses if notes would be cut). Bar size follows the time signature.
- **Zoom:** Ctrl + wheel = horizontal zoom around the mouse; Ctrl + Shift + wheel = vertical zoom; `+` / `-` / `Fit` buttons. Shift + wheel (or sideways wheel) scrolls in time; plain wheel scrolls pitch. The full MIDI range (0-127) is reachable.
- **Notes:** click empty grid to add (drag right away to set the length), click a note to remove it, drag its right edge to resize. Snap follows the zoom (1/16, 1/8 or 1 beat).
- The garbled `C3-B5` text was a UTF-8 dash read with the wrong code page. The text is now ASCII and `/utf-8` is passed to MSVC.
- The Channel Rack (step sequencer) is unchanged.

## Engine (`src/Engine.hpp`)
- The phase-1 fixes were missing from the Engine.hpp that was sent; they are re-applied on top of it (your `midiPatterns` data is preserved). See the phase-1 notes below.

## Tests
- New `tests/pianoview.cpp` (zoom anchoring, clamping, bar paging, follow, pitch/y mapping). All 14 engine tests pass with these sources.

## Known limits
- The engine does not play MIDI notes yet (patterns are stored and edited, not rendered to sound).
- The transport stops when the last audio clip ends. In a project with no audio, turn the metronome on to keep the playhead running.
- A pattern is limited to 64 steps (4 bars in 4/4) by the existing `StepCell[64]` format.
- Not compiled with MSVC or run here: only a syntax check against the JUCE headers plus the unit tests. Please build with `build.bat` and send a screenshot.

---

# Revision "phase 1" (engine safety + housekeeping)

## Engine (`src/Engine.hpp`)
- **Audio callback no longer drops a block on short UI locks.** It now waits up to 250 µs for the engine lock (brief spin) before giving up. Skipped blocks are counted in `Engine::missedBlocks`. This is a mitigation, not a lock-free design: a long lock (e.g. loading a project) still produces a silent block.
- **~262 KB of per-call stack arrays moved to heap scratch memory** allocated once with the engine (`Engine::scratch`). No allocation happens inside `render()`.
- **EQ/filter coefficients are cached** and recomputed only when hz/gain/Q/type/sample rate change (`Band::k*`).
- **Clips are tested once per block** instead of being scanned for every sample.
- **Bug fixes:** out-of-bounds read when a clip's right channel was shorter than its left; division by zero / NaN when a clip had sample rate 0 (`duration()`, `sample()`).

## Tests
- `tests/hosting.cpp` fixed (mock plug-in still used `float*` after the double-precision refactor).
- New `tests/realtime.cpp`: coefficient cache, malformed clips, block-boundary rendering, long and short lock contention. Also passes under AddressSanitizer, UBSan and ThreadSanitizer.
- CMake: duplicated blocks removed, tests defined in one loop, `Threads::Threads` linked.

## Windows
- `tests/hosting.cpp` and `tests/recording.cpp` wrote to `/tmp/...`, which does not exist on Windows; they now use the system temp folder.
- `build.bat` rewritten: CRLF line endings, no trailing-backslash paths (they break quoted CMake arguments), and `build.bat tests`.
- The short-lock test is tolerant of OS scheduling (Windows can pause a thread while it holds the lock).
- Checked: no GCC-only extensions in the engine headers (`-pedantic`), no POSIX-only APIs; the plug-in scanner already has Windows search paths. NOT compiled with MSVC here.

## Project housekeeping
- `build.sh`, `launch.sh` (Linux), `build.bat` (Windows), `.gitignore` added. Backup files (`*.bak`, `*.recovery_copy`, `Main.cpp.v030-backup`) are not included; keep them in Git history instead.

## Verified here / not verified
- Verified: all 13 engine tests; `Main.cpp` passes a syntax-only compile against the JUCE 8 headers.
- NOT verified: full JUCE link, running the GUI, real audio hardware, Windows/MSVC build (please run `build.bat tests` then `build.bat`). Please build on your machine and send any errors.
- Measured: no significant speed-up in a 16-track/20-clip/EQ+compressor benchmark (≈0.4 ms per 5.3 ms block before and after; run-to-run noise is larger than the difference). The gains are robustness and stack usage, not CPU.

## Next steps (not done yet)
1. Lock-free command queue / immutable snapshot so the audio thread never waits.
2. Split `Main.cpp` (112 KB) into UI / transport / mixer / project files and one file per effect.
3. MIDI tracks + piano roll, instrument hosting, then CLAP.
