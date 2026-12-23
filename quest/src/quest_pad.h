// Touch controllers mapped to Dante's Inferno's Xbox layout.
// Theater mode keeps the game's own camera, so the right stick stays the dodge.
// First person looks with the head; the right stick still dodges, as on the Xbox pad.
#pragma once

#include "vr_math.h"

#include <cstdint>

namespace dante_vr {

struct Touch {
  bool a = false, b = false, x = false, y = false;
  bool menu = false;
  bool stick_l = false, stick_r = false;
  float trigger_l = 0, trigger_r = 0;
  float grip_l = 0, grip_r = 0;
  float lx = 0, ly = 0, rx = 0, ry = 0;
};

// Xbox 360 pad bits, matching XInput.
enum PadBit : uint32_t {
  kPadUp = 0x0001,
  kPadDown = 0x0002,
  kPadLeft = 0x0004,
  kPadRight = 0x0008,
  kPadStart = 0x0010,
  kPadBack = 0x0020,
  kPadL3 = 0x0040,
  kPadR3 = 0x0080,
  kPadLB = 0x0100,
  kPadRB = 0x0200,
  kPadA = 0x1000,
  kPadB = 0x2000,
  kPadX = 0x4000,
  kPadY = 0x8000,
};

struct XboxPad {
  uint32_t buttons = 0;
  uint8_t lt = 0, rt = 0;
  int16_t lx = 0, ly = 0, rx = 0, ry = 0;
};

inline uint8_t analog_byte(float value) {
  if (value <= 0) return 0;
  if (value >= 1) return 255;
  return uint8_t(value * 255.0f + 0.5f);
}

inline int16_t analog_axis(float value) {
  if (value > 1) value = 1;
  if (value < -1) value = -1;
  return int16_t(value * 32767.0f);
}

// `deadzone` is applied to both sticks. Triggers and grips become the analog bytes the game reads.
inline XboxPad map_touch(Touch touch, float deadzone = 0.12f) {
  radial_deadzone(touch.lx, touch.ly, deadzone);
  radial_deadzone(touch.rx, touch.ry, deadzone);
  XboxPad pad;
  if (touch.a) pad.buttons |= kPadA;
  if (touch.b) pad.buttons |= kPadB;
  if (touch.x) pad.buttons |= kPadX;
  if (touch.y) pad.buttons |= kPadY;
  if (touch.menu) pad.buttons |= kPadStart;
  if (touch.stick_l) pad.buttons |= kPadL3;
  if (touch.stick_r) pad.buttons |= kPadR3;
  if (touch.grip_l >= 0.55f) pad.buttons |= kPadLB;
  if (touch.grip_r >= 0.55f) pad.buttons |= kPadRB;
  pad.lt = analog_byte(touch.trigger_l);
  pad.rt = analog_byte(touch.trigger_r);
  pad.lx = analog_axis(touch.lx);
  pad.ly = analog_axis(touch.ly);
  pad.rx = analog_axis(touch.rx);
  pad.ry = analog_axis(touch.ry);
  return pad;
}

}  // namespace dante_vr
