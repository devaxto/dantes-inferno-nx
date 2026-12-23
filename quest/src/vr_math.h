// Quest VR math. Same space as SplatQuest: OpenXR LOCAL, metres, +Y up, -Z ahead.
#pragma once

#include <cmath>
#include <cstdint>

namespace dante_vr {

struct Vec3 {
  float x = 0, y = 0, z = 0;
};

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float length(Vec3 a) { return std::sqrt(dot(a, a)); }
inline Vec3 normalized(Vec3 a) {
  const float l = length(a);
  return l > 1e-6f ? a * (1.0f / l) : Vec3{0, 0, -1};
}

struct Quat {
  float x = 0, y = 0, z = 0, w = 1;
};

inline Quat operator*(Quat a, Quat b) {
  return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
          a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

inline Vec3 rotate(Quat q, Vec3 v) {
  const Vec3 u{q.x, q.y, q.z};
  const Vec3 t = cross(u, v) * 2.0f;
  return v + t * q.w + cross(u, t);
}

// Yaw of a direction: 0 looks down -Z, turning right increases it.
inline float yaw_of(Vec3 v) { return std::atan2(v.x, -v.z); }
inline float pitch_of(Vec3 v) { return std::atan2(v.y, std::sqrt(v.x * v.x + v.z * v.z)); }

inline Quat yaw_rotation(float yaw) { return {0, std::sin(-yaw * 0.5f), 0, std::cos(-yaw * 0.5f)}; }

struct Pose {
  Vec3 position;
  Quat orientation;
  bool valid = false;

  Vec3 forward() const { return rotate(orientation, {0, 0, -1}); }
  Vec3 up() const { return rotate(orientation, {0, 1, 0}); }
};

// Theater screen: level, in front of the head, yaw only. Width and distance in metres.
struct ScreenAnchor {
  Vec3 position;
  Quat orientation;
  bool valid = false;
};

inline Pose theater_screen(ScreenAnchor& anchor, const Pose& head, float distance) {
  Pose screen;
  if (!head.valid) return screen;
  if (!anchor.valid) {
    const Vec3 forward = head.forward();
    anchor.position = head.position;
    anchor.orientation = yaw_rotation(yaw_of({forward.x, 0, forward.z}));
    anchor.valid = true;
  }
  screen.orientation = anchor.orientation;
  screen.position = anchor.position + rotate(anchor.orientation, {0, 0, -distance});
  screen.valid = true;
  return screen;
}

// First-person camera: eyes at the character, looking where the head looks.
// `player` is the character's feet, in the game's units. `units_per_metre` converts the head offset.
struct CameraView {
  Vec3 position;
  Vec3 at;
  Vec3 up;
  bool valid = false;
};

inline CameraView head_camera(const Pose& head, Vec3 player, float eye_height, float units_per_metre,
                              Vec3 play_centre) {
  CameraView view;
  if (!head.valid || !(units_per_metre > 0)) return view;
  const Vec3 offset = (head.position - play_centre) * units_per_metre;
  view.position = player + Vec3{offset.x, eye_height + offset.y, offset.z};
  view.at = view.position + head.forward();
  view.up = head.up();
  view.valid = true;
  return view;
}

inline void radial_deadzone(float& x, float& y, float deadzone) {
  const float mag = std::sqrt(x * x + y * y);
  if (mag <= deadzone || mag <= 1e-6f) {
    x = y = 0;
    return;
  }
  const float scaled = (mag - deadzone) / (1.0f - deadzone);
  const float gain = (scaled > 1.0f ? 1.0f : scaled) / mag;
  x *= gain;
  y *= gain;
}

}  // namespace dante_vr
