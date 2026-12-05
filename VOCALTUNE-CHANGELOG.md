# ASH VocalTune — native pitch-correction update

This update restores the reserved native `FX::PitchCorrection` insert as **ASH VocalTune**.

## Controls
- Correction: correction strength (0–100%).
- Response: retune response time (1–250 ms).
- Root: musical root note (C through B).
- Scale: Chromatic, Major, or Minor.
- Humanize: softens correction around the target note.

## DSP
- Monophonic fundamental-frequency tracking using normalized autocorrelation.
- Longer analysis window and corrected local-peak initialization to avoid false low-lag detections on low notes.
- Note selection against chromatic/major/minor pitch classes.
- Smoothed pitch-ratio changes and dual-head, windowed-grain resampling for pitch correction.
- Smooth dry/wet transition around unity correction to reduce clicks.
- DSP state is preallocated in the insert; the audio callback does not allocate memory for this effect.

## Validation
`tests/pitch_artifacts.cpp` covers unity transparency, 450 Hz tracking and correction, stereo coherence, dropout/RMS behavior, glide-transition clicks, and low-register 82.41 Hz tracking.

The focused test was compiled directly with C++20 and passed in this environment. The full GUI application and full test suite were not built here; the uploaded project is configured primarily for Windows/Visual Studio, and a full platform build still needs validation on the target machine.

This is a monophonic pitch-correction effect. It is not yet a formant-preserving spectral phase-vocoder, and formant preservation / polyphonic correction are not claimed in this version.
