# VSTi track integration

This revision connects the existing JUCE `InstrumentProcessor` to the native audio engine.

## Changes

- `ash::InstrumentRenderer` is the JUCE-independent instrument contract used by `Engine.hpp`.
- Each `ash::Track` can own an instrument processor plus plugin description, display name and opaque state.
- `Engine::render` schedules each MIDI clip against its pattern in quarter-note beat time, renders the VSTi, and adds its stereo output before the track insert chain.
- `InstrumentProcessor` converts `MidiPattern::notes` into JUCE MIDI note-on/note-off events, processes the plugin and returns stereo audio.
- Track context menu and Library > Instruments can load scanned VST instruments and open their native editor.
- `prepareToPlay`, transport reset, project snapshot, undo/redo, duplicate-track and project restore paths include instruments.
- Native project format v11 stores instrument description/name/state. Readers for v1-v10 remain supported.
- `tests/instrument_integration.cpp` verifies MIDI-to-track rendering and v11 instrument state persistence without requiring JUCE or an installed plugin.

## Validation

The dependency-free test suite passes 16/16. Full JUCE application compilation and live VST3 validation remain to be run on the target Windows/Visual Studio environment (or a Linux host with JUCE's X11, ALSA, FreeType, Fontconfig and OpenGL development dependencies installed).
