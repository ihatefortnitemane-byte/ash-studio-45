# ASH VocalTune integration

This patch exposes the existing native `ash::FX::PitchCorrection` processor as a first-class insert named **ASH VocalTune**.

## What changed

- The Insert Effects popup now has a direct **ASH VocalTune — Pitch Correction** item at the top level, instead of hiding the processor in a submenu that was not visible in the user's installed build.
- Selecting the item inserts `ash::FX::PitchCorrection` through the existing native insert assignment path, so it is processed by the DAW engine and saved as a native insert (not a VST).
- The insert list and effect window use the name **ASH VocalTune**.
- The response control is labelled **Retune Speed** and the root-note control is labelled **Key**.

## Build on Windows

The ZIP contains source code, not a rebuilt Windows executable. Build the application after extracting it:

1. Install Visual Studio 2022 with the **Desktop development with C++** workload and install CMake.
2. Open PowerShell in this folder (the folder containing `CMakeLists.txt`).
3. Run:

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --target ASH45
```

CMake downloads JUCE 8.0.10 using FetchContent on the first configure, so an internet connection is required unless `JUCE_DIR` is set to a local JUCE checkout.

The executable is normally produced under:

```text
build\ASH45_artefacts\Release\ASH Studio 45 Native.exe
```

Open the rebuilt application, select a track, open an empty Insert Effects slot, and choose **ASH VocalTune — Pitch Correction**. The plugin window title should read **ASH VocalTune**.

## Validation

The dependency-free native DSP test suite was configured and run with `ASH_CORE_ONLY=ON`: 13/13 tests passed, including `native_pitch_artifacts`. The JUCE GUI target was not compiled in this environment; compile it on Windows using the steps above.
