#pragma once
// ASH Studio 45 — rotary-knob arc helpers (dependency-free, no JUCE).
//
// JUCE rotary angles are clockwise from the TOP (Slider::RotaryParameters;
// the JUCE 8 default is start = pi*1.2, end = pi*2.8, verified in
// JUCE/modules/juce_gui_basics/widgets/juce_Slider.cpp). JUCE Path angles
// are clockwise from 3 o'clock, so pathAngle = rotaryAngle - pi/2.
//
// Round 3 bug recap: the old Neon arc called Path::addCentredArc with only
// 7 arguments, so `true` was bound to toRadians (= 1.0) and
// startAsNewSubPath stayed false — JUCE then stroked a straight line from
// the slider's (0,0) corner to the arc start (the blue slash). The helpers
// below and the test in tests/knob_arc.cpp exist so that can never return:
// the arc is always computed from `start`, never from 0, and the caller
// must pass all 8 arguments with startAsNewSubPath = true.
#include <algorithm>
#include <cmath>

namespace ash {

// A rotary value arc: the angles (clockwise from the top) from which the
// coloured arc is drawn. `from` is always the slider's start angle and
// `to` is always inside [start, end] and grows monotonically with pos.
struct RotaryArc {
  float from;
  float to;
};

inline RotaryArc rotaryArcAngles(float pos, float start, float end) {
  if (end < start) std::swap(start, end);
  const float p = std::clamp(pos, 0.0f, 1.0f);
  return {start, start + p * (end - start)};
}

// JUCE rotary angle (clockwise from the top) -> JUCE Path angle
// (clockwise from 3 o'clock, as Path::addCentredArc expects).
inline float rotaryAngleToPathAngle(float a) {
  return a - 1.5707963267948966f;  // -pi/2
}

}  // namespace ash
