// Quest probe: opens an OpenXR session and shows a frame, with no game data.
// Theater mode puts it on a virtual screen. First person (the default) shows it from the head,
// the same presentation SplatQuest uses, until Dante's camera hook renders from the head for real.
#include "quest_vk.h"
#include "quest_xr.h"
#include "vr_view.h"

#include <android/log.h>
#include <android_native_app_glue.h>

#include <chrono>
#include <cstdlib>

namespace {
constexpr char kTag[] = "DanteQuest";

void draw(android_app* app) {
  JavaVM* vm = app->activity->vm;
  jobject activity = app->activity->clazz;
  __android_log_write(ANDROID_LOG_INFO, kTag, "XR_START");
  if (!dante_vk::init(vm, activity) || !dante_xr::active()) {
    __android_log_write(ANDROID_LOG_ERROR, kTag, "XR_INIT_FAILED");
    return;
  }

  dante_vk::Image frame;
  if (!dante_vk::create_image(frame, 1280, 720)) {
    __android_log_write(ANDROID_LOG_ERROR, kTag, "XR_IMAGE_FAILED");
    dante_vk::shutdown();
    return;
  }

  const bool first = dante_vr::requested_mode() == dante_vr::ViewMode::FirstPerson;
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
  bool presented = false;
  while (!app->destroyRequested && std::chrono::steady_clock::now() < deadline) {
    int events = 0;
    android_poll_source* source = nullptr;
    while (ALooper_pollOnce(presented ? 0 : 10, nullptr, &events, reinterpret_cast<void**>(&source)) >= 0) {
      if (source) source->process(app, source);
      if (app->destroyRequested) break;
    }
    if (first) {
      dante_vr::Pose head;
      if (dante_xr::read_head(head)) dante_vr::note_rendered_from_head(head, 16.0f / 9.0f, 70.0f);
    }
    // Dark red, the probe colour. The game will present its own 1280x720 frame here.
    if (dante_vk::clear_and_present(frame, 0.45f, 0.04f, 0.06f) && !presented) {
      presented = true;
      __android_log_write(ANDROID_LOG_INFO, kTag, first ? "XR_FRAME_READY first" : "XR_FRAME_READY theater");
    }
    dante_vr::end_frame();
  }

  dante_vk::destroy_image(frame);
  dante_vk::shutdown();
  if (!presented) __android_log_write(ANDROID_LOG_ERROR, kTag, "XR_NO_FRAME");
}

}  // namespace

void android_main(android_app* app) {
  // First person unless the activity, or the player, asks for the theater screen.
  if (!std::getenv("DANTE_VR_VIEW")) setenv("DANTE_VR_VIEW", "first", 1);
  draw(app);
}
