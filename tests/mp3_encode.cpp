#include <cassert>
#include <cmath>
#include <vector>

#include "Mp3Encoder.hpp"

int main() {
  // 44.1 kHz / 320 kbps is a supported Shine configuration; a nonsense
  // bitrate is not.
  assert(ash::mp3ConfigSupported(44100, 320));
  assert(!ash::mp3ConfigSupported(44100, 123));
  ash::Mp3Encoder enc;
  assert(enc.ok());
  assert(enc.samplesPerPass() == 1152);

  // 440 Hz sine, stereo, 4 passes.
  const int frames = 1152 * 4;
  std::vector<float> l(static_cast<std::size_t>(frames)), r(static_cast<std::size_t>(frames));
  for (int i = 0; i < frames; ++i) {
    const float v = static_cast<float>(0.5 * std::sin(2 * 3.14159265358979 * 440 * i / 44100.0));
    l[static_cast<std::size_t>(i)] = v;
    r[static_cast<std::size_t>(i)] = v;
  }
  std::vector<unsigned char> mp3;
  assert(ash::encodeFloatStereoToMp3(l.data(), r.data(), static_cast<std::size_t>(frames), mp3));
  assert(mp3.size() > 3000 && mp3.size() < 30000);
  assert(ash::mp3FrameSync(mp3.data(), mp3.size()));

  // Silence still produces valid MP3 frames.
  std::vector<float> s(static_cast<std::size_t>(frames), 0.f);
  std::vector<unsigned char> mp3s;
  assert(ash::encodeFloatStereoToMp3(s.data(), s.data(), static_cast<std::size_t>(frames), mp3s));
  assert(!mp3s.empty());
  assert(ash::mp3FrameSync(mp3s.data(), mp3s.size()));

  // Out-of-range samples must clamp, never wrap or break the encoder.
  std::vector<float> hot(static_cast<std::size_t>(frames), 5.f);
  std::vector<unsigned char> mp3h;
  assert(ash::encodeFloatStereoToMp3(hot.data(), hot.data(), static_cast<std::size_t>(frames), mp3h));
  assert(ash::mp3FrameSync(mp3h.data(), mp3h.size()));

  // Partial final pass (not a multiple of 1152) is zero-padded and encodes.
  std::vector<unsigned char> mp3p;
  assert(ash::encodeFloatStereoToMp3(l.data(), r.data(), 1000, mp3p));
  assert(ash::mp3FrameSync(mp3p.data(), mp3p.size()));
  return 0;
}
