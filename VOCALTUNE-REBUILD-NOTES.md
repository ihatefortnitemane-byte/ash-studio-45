ASH Studio 45 — ASH VocalTune native reconstruction

Base: original ASH45-TESTE.zip supplied by the user.

Safety / scope:
- The original archive was not modified.
- This rebuilt archive is a separate copy of the original archive.
- Only these existing application source files were changed:
  * ASH45-TESTE/src/Engine.hpp
  * ASH45-TESTE/src/Main.cpp
- No project files, audio assets, JUCE sources, build settings, instruments, routing, MIDI, recording, automation, or other effect implementations were intentionally removed or rewritten.
- FX::PitchCorrection keeps its original enum value (23) for project compatibility.

Integration:
- The existing PitchCorrection placeholder is now an in-process native DSP effect.
- It is listed as “ASH VocalTune” in the effect selector and in Insert Effects > Pitch correction.
- Controls: Retune Speed, Mix, Key, Scale (Chromatic / Major / Minor values 0/1/2).
- It uses a monophonic autocorrelation pitch tracker and a dual-head delay-based pitch shifter. This is an independent reconstruction, not extracted proprietary VST3 code and not a phase vocoder.

Validation:
- The project's tests/pitch_artifacts.cpp compiled with g++ C++20 and passed.
- Full application GUI build was not run in this environment; compile with the project's normal Windows Visual Studio/CMake setup before replacing the working executable.
- A broader core-only CMake test build was attempted but stopped in an unrelated pre-existing compile error in tests/extended.cpp (assignment through AudioData::operator[] is read-only). No claim is made that the full suite or Windows GUI build passed.
