#pragma once
// Pure (JUCE-free) helpers for export status messages, in PT-BR.
// Round 1 kept a WAV fallback and long English ffmpeg messages because MP3
// export shelled out to ffmpeg. Round 2 encodes MP3 in-process with Shine
// (src/Mp3Encoder.hpp): there is no ffmpeg dependency, no WAV fallback and
// no ffmpeg exit code anymore, so the old ffmpeg helpers were removed.
// Long failure reasons go to an AlertWindow in Main.cpp (exportWav); the
// status bar only ever shows the short message below.
#include <string>
namespace ash {
inline std::string exportWavSuccessMessage(const std::string& name) {
  return "Exportado: " + name;
}
inline std::string exportMp3SuccessMessage(const std::string& name) {
  return "MP3 exportado: " + name;
}
// Short status-bar text for a failed export; the full reason is shown in a
// dialog (see Studio::exportFail in Main.cpp), never truncated in the bar.
inline std::string exportFailedShortMessage() { return "Falha na exportação"; }
}  // namespace ash
