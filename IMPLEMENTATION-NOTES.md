# A$H Studio 45 — MIDI workspace foundation

This iteration preserves the existing JUCE/CMake application and adds a first MIDI editing foundation.

## Added
- MIDI data structures: patterns, instrument channels, 64-step cells, and MIDI notes (quarter-note beat positions).
- Integrated Rack / Piano / Arrange view tabs in the main window.
- Step sequencer grid with click-to-toggle steps.
- Piano Roll grid (C3–B5) with click-to-add and click-to-remove notes; notes snap to 1/16 beat.
- Pattern navigation and creation, plus instrument-channel creation.
- Native project format `ASH45N09` stores patterns, channels, step states, and note events.
- Older `ASH45N01` through `ASH45N08` projects remain loadable; old projects start with no MIDI patterns.
- MIDI pattern serialization round-trip regression test.

## Current limitation
This is the first editing/data/persistence milestone. The new MIDI patterns are **not yet routed to audible instrument playback**, the Rack channels do not yet load samples, and MIDI note events are not yet rendered by the audio engine. That is the next implementation milestone: sample playback for Rack channels and a basic polyphonic synth voice for Piano Roll notes, scheduled against the engine transport and tempo.

## Validation
- Dependency-free CMake test build: passed.
- CTest: 10/10 tests passed, including the new MIDI serialization test.
- Full JUCE GUI build could not be completed in the current Linux environment because the system is missing the XRandR development header (`X11/extensions/Xrandr.h`). This is an environment dependency, not a confirmed source-code failure. Build the GUI on a machine with JUCE's Linux dependencies installed, or on Windows/macOS.
