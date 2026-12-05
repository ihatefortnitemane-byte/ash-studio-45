#pragma once
// Built-in MP3 encoder: Shine (LGPL-2.1, https://github.com/toots/shine).
// The DAW used to shell out to ffmpeg for MP3; on machines without ffmpeg
// that failed with a truncated status message and no MP3 at all. MP3 export
// now encodes in-process: 44.1 kHz stereo, 320 kbps CBR, joint stereo.
// No temp WAV, no external process, no ffmpeg. Shine is fetched by CMake
// (see CMakeLists.txt) and linked as the `Shine` static library; its
// licence is the same family as SoundTouch (LGPL-2.1) — keep the licence
// notice when distributing the DAW.
// JUCE-free so the core tests can exercise it without the GUI.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "shine.h"

namespace ash {

// Frame sync of an MPEG-I Layer III frame without CRC: 0xFF 0xFB
// (verified against Shine output at 44.1 kHz / 320 kbps).
inline bool mp3FrameSync(const unsigned char* d, std::size_t n) {
  return n >= 2 && d[0] == 0xFF && d[1] == 0xFB;
}

inline bool mp3ConfigSupported(int sampleRate = 44100, int bitrate = 320) {
  return shine_check_config(sampleRate, bitrate) >= 0;
}

// Thin RAII wrapper over a Shine encoder (stereo, 320 kbps CBR).
class Mp3Encoder {
 public:
  Mp3Encoder(int sampleRate = 44100, int bitrate = 320) : ok_(false) {
    shine_config_t cfg;
    shine_set_config_mpeg_defaults(&cfg.mpeg);
    cfg.wave.channels = 2;
    cfg.wave.samplerate = sampleRate;
    cfg.mpeg.mode = SHINE_JOINT_STEREO;
    cfg.mpeg.bitrate = bitrate;
    cfg.mpeg.quality = 1;
    if (shine_check_config(sampleRate, bitrate) < 0) return;
    enc_ = shine_initialise(&cfg);
    if (enc_) ok_ = true;
  }
  ~Mp3Encoder() {
    if (enc_) shine_close(enc_);
  }
  Mp3Encoder(const Mp3Encoder&) = delete;
  Mp3Encoder& operator=(const Mp3Encoder&) = delete;
  bool ok() const { return ok_; }
  // Frames per channel expected by each encodePass call (1152 at 44.1 kHz).
  int samplesPerPass() const { return ok_ ? shine_samples_per_pass(enc_) : 0; }
  // Feed exactly samplesPerPass() frames of interleaved int16 stereo.
  // Appends the encoded bytes to `out`; false on encoder failure.
  bool encodePass(const int16_t* interleaved, std::vector<unsigned char>& out) {
    if (!ok_) return false;
    int written = 0;
    unsigned char* d = shine_encode_buffer_interleaved(enc_, interleaved, &written);
    if (written < 0) return false;
    if (written > 0) out.insert(out.end(), d, d + written);
    return true;
  }
  // Drain the encoder and append the remaining bytes. Call once, at the end.
  bool flush(std::vector<unsigned char>& out) {
    if (!ok_) return false;
    int written = 0;
    unsigned char* d = shine_flush(enc_, &written);
    if (written < 0) return false;
    if (written > 0) out.insert(out.end(), d, d + written);
    return true;
  }

 private:
  shine_t enc_ = nullptr;
  bool ok_ = false;
};

// Float stereo in [-1,1] -> interleaved int16, clamped (never wraps).
inline void floatStereoToInt16(const float* l, const float* r, std::size_t frames,
                               std::vector<int16_t>& out) {
  out.resize(frames * 2);
  for (std::size_t i = 0; i < frames; ++i) {
    auto conv = [](float v) {
      return static_cast<int16_t>(std::lround(std::clamp(v, -1.f, 1.f) * 32767.f));
    };
    out[2 * i] = conv(l ? l[i] : 0.f);
    out[2 * i + 1] = conv(r ? r[i] : 0.f);
  }
}

// One-shot: encode a whole float stereo buffer to MP3 bytes. The last pass
// is zero-padded (Shine needs full 1152-frame passes); flush adds the
// encoder tail, so the stream is slightly longer than the input, as with
// any MP3 encoder.
inline bool encodeFloatStereoToMp3(const float* l, const float* r, std::size_t frames,
                                   std::vector<unsigned char>& out, int sampleRate = 44100) {
  Mp3Encoder enc(sampleRate, 320);
  if (!enc.ok()) return false;
  const int spp = enc.samplesPerPass();
  if (spp <= 0) return false;
  std::vector<int16_t> pcm;
  std::vector<int16_t> pass(static_cast<std::size_t>(spp) * 2);
  for (std::size_t off = 0; off < frames; off += static_cast<std::size_t>(spp)) {
    const std::size_t n = std::min<std::size_t>(static_cast<std::size_t>(spp), frames - off);
    floatStereoToInt16(l ? l + off : nullptr, r ? r + off : nullptr, n, pcm);
    std::copy(pcm.begin(), pcm.end(), pass.begin());
    std::fill(pass.begin() + static_cast<std::ptrdiff_t>(pcm.size()), pass.end(), 0);
    if (!enc.encodePass(pass.data(), out)) return false;
  }
  return enc.flush(out);
}
}  // namespace ash
