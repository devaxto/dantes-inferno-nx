#include "quest_pad.h"
#include "vr_math.h"
#include "vr_view.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

int g_fails = 0;

void check(bool ok, const char* what) {
  if (!ok) {
    std::fprintf(stderr, "FAIL %s\n", what);
    ++g_fails;
  }
}

bool near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }

}  // namespace

int main() {
  using namespace dante_vr;

  check(near(yaw_of({0, 0, -1}), 0), "yaw ahead");
  check(yaw_of({1, 0, 0}) > 1.5f, "yaw right");

  Pose head;
  head.valid = true;
  head.position = {0, 1.6f, 0};
  ScreenAnchor anchor;
  const Pose screen = theater_screen(anchor, head, 2.2f);
  check(screen.valid && near(screen.position.z, -2.2f) && near(screen.position.y, 1.6f), "theater screen ahead");
  const Pose again = theater_screen(anchor, head, 2.2f);
  check(near(again.position.z, screen.position.z), "theater screen stays put");

  const CameraView cam = head_camera(head, {10, 0, 4}, 1.7f, 1.0f, {0, 1.6f, 0});
  check(cam.valid && near(cam.position.x, 10) && near(cam.position.y, 1.7f) && near(cam.position.z, 4),
        "first person eye at the character");
  check(cam.at.z < cam.position.z, "first person looks ahead");

  Touch touch;
  touch.a = true;
  touch.trigger_r = 1;
  touch.grip_l = 1;
  touch.lx = 1;
  touch.ly = 0;
  const XboxPad pad = map_touch(touch, 0.12f);
  check(pad.buttons & kPadA, "A");
  check(pad.rt == 255, "right trigger");
  check(pad.buttons & kPadLB, "left grip");
  check(pad.lx > 30000, "left stick");

  setenv("DANTE_VR_VIEW", "theater", 1);
  check(requested_mode() == ViewMode::Theater, "theater requested");
  Pose rendered = head;
  note_rendered_from_head(rendered, 16.0f / 9.0f, 70.0f);
  RenderedView view;
  check(!rendered_view(view), "theater ignores a head frame");

  setenv("DANTE_VR_VIEW", "first", 1);
  check(requested_mode() == ViewMode::FirstPerson, "first person requested");
  note_rendered_from_head(rendered, 1.0f, 90.0f);
  check(rendered_view(view) && near(view.fovy, 90), "first person uses the head frame");
  for (int i = 0; i < 4; ++i) end_frame();
  check(!rendered_view(view), "stale head frame falls back to the screen");

  if (g_fails) {
    std::fprintf(stderr, "%d checks failed\n", g_fails);
    return 1;
  }
  std::puts("quest vr checks passed");
  return 0;
}
