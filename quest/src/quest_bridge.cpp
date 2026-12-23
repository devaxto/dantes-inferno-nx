// JNI and the symbols the patched ReXGlue runtime looks up in libdantequest.so.
#include "quest_input.h"
#include "quest_vk.h"
#include "quest_xr.h"
#include "vr_view.h"

#include <android/log.h>
#include <jni.h>
#include <vulkan/vulkan.h>

#include <cstdlib>
#include <unistd.h>

namespace {
constexpr char kTag[] = "DanteQuest";
JavaVM* s_vm = nullptr;
dante_vk::Image s_status;
bool s_status_ready = false;
}  // namespace

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
  s_vm = vm;
  return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_devaxto_dantequest_DanteQuestActivity_nativeBeginGame(JNIEnv* env, jobject activity) {
  // Theater until a camera hook marks a frame as rendered from the head. Same rule as SplatQuest.
  setenv("DANTE_VR_VIEW", "theater", 1);
  const bool ok = dante_xr::begin_attached(s_vm, activity);
  __android_log_write(ok ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR, kTag,
                      ok ? "XR_GAME_READY" : "XR_GAME_INIT_FAILED");
  return ok ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_devaxto_dantequest_StatusActivity_nativeBeginStatus(JNIEnv*, jobject activity) {
  setenv("DANTE_VR_VIEW", "theater", 1);
  if (!dante_vk::init(s_vm, activity)) return JNI_FALSE;
  s_status_ready = dante_vk::create_image(s_status, 1280, 720);
  return s_status_ready ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL Java_com_devaxto_dantequest_StatusActivity_nativeStatusFrame(JNIEnv*, jobject) {
  if (!s_status_ready) return;
  // Amber: the headset session is up and the game folder is still missing.
  if (!dante_vk::clear_and_present(s_status, 0.35f, 0.16f, 0.04f)) {
    usleep(10000);
  }
}

extern "C" JNIEXPORT void JNICALL Java_com_devaxto_dantequest_StatusActivity_nativeShutdown(JNIEnv*, jobject) {
  if (s_status_ready) {
    dante_vk::destroy_image(s_status);
    s_status_ready = false;
  }
  dante_vk::shutdown();
}

extern "C" uint32_t dante_quest_instance_extension_count() {
  return dante_xr::attached() ? dante_xr::instance_extension_count() : 0;
}
extern "C" const char* dante_quest_instance_extension(uint32_t index) {
  return dante_xr::instance_extension(index);
}
extern "C" uint32_t dante_quest_device_extension_count(VkInstance instance) {
  return dante_xr::device_extension_count(instance);
}
extern "C" const char* dante_quest_device_extension(uint32_t index) { return dante_xr::device_extension(index); }
extern "C" VkPhysicalDevice dante_quest_graphics_device(VkInstance instance) {
  return dante_xr::graphics_device(instance);
}
extern "C" void dante_quest_bind_device(VkInstance instance, VkPhysicalDevice physical, VkDevice device,
                                        uint32_t queue_family) {
  if (!dante_xr::attached() || dante_xr::active()) return;
  VkQueue queue = VK_NULL_HANDLE;
  vkGetDeviceQueue(device, queue_family, 0, &queue);
  if (!queue || !dante_xr::bind_device(instance, physical, device, queue, queue_family)) {
    __android_log_write(ANDROID_LOG_ERROR, kTag, "XR_BIND_FAILED");
    return;
  }
  __android_log_write(ANDROID_LOG_INFO, kTag, "XR_SESSION_BOUND");
}
extern "C" void dante_quest_present_guest(VkImage image, uint32_t format, uint32_t width, uint32_t height,
                                          uint32_t layout) {
  dante_input::pump();
  if (!image || !dante_xr::active()) return;
  // The guest output is left in shader-read after the refresh, which is the layout the presenter samples.
  dante_xr::present_from(image, VkFormat(format), width, height, VkImageLayout(layout));
  dante_vr::end_frame();
}
