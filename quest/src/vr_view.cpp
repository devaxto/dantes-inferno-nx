#include "vr_view.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <mutex>

namespace dante_vr {
namespace {

constexpr uint32_t kFreshFrames = 3;

struct State {
  std::mutex lock;
  RenderedView view;
  bool have = false;
  std::atomic<uint32_t> frames_since{kFreshFrames + 1};
};

State& state() {
  static State s;
  return s;
}

}  // namespace

ViewMode requested_mode() {
  const char* value = std::getenv("DANTE_VR_VIEW");
  if (value && std::strcmp(value, "theater") == 0) return ViewMode::Theater;
  return ViewMode::FirstPerson;
}

void note_rendered_from_head(const Pose& head, float aspect, float fovy_degrees) {
  State& s = state();
  std::lock_guard lock(s.lock);
  s.view.head = head;
  s.view.aspect = aspect > 0.1f ? aspect : 16.0f / 9.0f;
  s.view.fovy = fovy_degrees > 1.0f ? fovy_degrees : 70.0f;
  s.have = head.valid;
  s.frames_since.store(0, std::memory_order_relaxed);
}

void end_frame() {
  state().frames_since.fetch_add(1, std::memory_order_relaxed);
}

bool rendered_view(RenderedView& view) {
  if (requested_mode() != ViewMode::FirstPerson) return false;
  State& s = state();
  if (s.frames_since.load(std::memory_order_relaxed) > kFreshFrames) return false;
  std::lock_guard lock(s.lock);
  if (!s.have) return false;
  view = s.view;
  return true;
}

}  // namespace dante_vr
