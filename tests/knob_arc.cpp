#include <cassert>
#include <cmath>

#include "KnobUtils.hpp"

// Regression test for the Round 3 blue-slash bug: the rotary value arc must
// always start at the slider's start angle and stay inside [start, end],
// growing monotonically with pos. JUCE 8 defaults (verified in
// juce_Slider.cpp) are start = pi*1.2, end = pi*2.8.
int main() {
  const float pi = 3.141592653589793f;
  const float start = pi * 1.2f;  // ~7:30 position, clockwise from top
  const float end = pi * 2.8f;    // ~4:30 position, clockwise from top

  // pos 0 -> empty arc at start; pos 1 -> full arc to end.
  {
    auto a0 = ash::rotaryArcAngles(0.0f, start, end);
    assert(a0.from == start && a0.to == start);
    auto a1 = ash::rotaryArcAngles(1.0f, start, end);
    assert(a1.from == start && a1.to == end);
  }
  // Intermediate values stay inside [start, end] and grow with pos.
  {
    float prev = start;
    for (float pos : {0.09f, 0.33f, 0.5f, 0.75f}) {
      auto a = ash::rotaryArcAngles(pos, start, end);
      assert(a.from == start);
      assert(a.to >= start && a.to <= end);
      assert(a.to >= prev);
      assert(a.to == start + pos * (end - start));
      prev = a.to;
    }
    // Mid value: arc ends at the top (12 o'clock) — the pointer at pos 0.5
    // must point straight up.
    auto mid = ash::rotaryArcAngles(0.5f, start, end);
    assert(std::fabs(mid.to - pi * 2.0f) < 1e-5f);
  }
  // Out-of-range positions clamp instead of sweeping the long way round.
  {
    auto lo = ash::rotaryArcAngles(-0.5f, start, end);
    assert(lo.to == start);
    auto hi = ash::rotaryArcAngles(1.5f, start, end);
    assert(hi.to == end);
  }
  // Reversed start/end is normalised, never inverted.
  {
    auto a = ash::rotaryArcAngles(0.5f, end, start);
    assert(a.from == start && a.to >= start && a.to <= end);
  }
  // Rotary -> Path angle conversion: rotary 0 (top) is Path -pi/2 (top);
  // rotary pi*1.2 (min, ~7:30) is Path 126 deg (lower-left); rotary pi*2.8
  // (max, ~4:30) is Path 54 deg + 360 (lower-right). The track arc therefore
  // sweeps 288 deg through the top, never the 72 deg gap at the bottom.
  {
    const float hp = pi * 0.5f;
    assert(std::fabs(ash::rotaryAngleToPathAngle(0.0f) - (-hp)) < 1e-6f);
    const float fromPath = ash::rotaryAngleToPathAngle(start);
    const float toPath = ash::rotaryAngleToPathAngle(end);
    assert(toPath > fromPath);
    assert(std::fabs((toPath - fromPath) - pi * 1.6f) < 1e-5f);  // 288 deg
    // Mid-point of the sweep is the top of the knob.
    const float midPath = ash::rotaryAngleToPathAngle((start + end) * 0.5f);
    assert(std::fabs(std::sin(midPath) - (-1.0f)) < 1e-5f);  // y = -R (top)
    assert(std::fabs(std::cos(midPath)) < 1e-5f);
  }
  return 0;
}
