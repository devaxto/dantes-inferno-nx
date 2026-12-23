// OpenXR presentation for Quest. Session, theater screen and first-person projection follow
// SplatQuest's gx2_xr.cpp (cpstest-tech/SplatQuest). This file talks to Vulkan directly.
#include "quest_xr.h"

#include "vr_view.h"

#include <android/log.h>
#include <dlfcn.h>
#include <pthread.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#define XR_NO_PROTOTYPES
#define XR_USE_PLATFORM_ANDROID
#define XR_USE_GRAPHICS_API_VULKAN
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

namespace dante_xr {
namespace {

constexpr char kTag[] = "DanteQuest";

void log_error(const char* what, int code) {
  __android_log_print(ANDROID_LOG_ERROR, kTag, "%s failed (%d)", what, code);
}

bool ok(XrResult result, const char* what) {
  if (XR_SUCCEEDED(result)) return true;
  log_error(what, int(result));
  return false;
}

#define XR_FUNCTIONS(X)                  \
  X(xrEnumerateInstanceExtensionProperties) \
  X(xrCreateInstance)                    \
  X(xrDestroyInstance)                   \
  X(xrGetSystem)                         \
  X(xrGetVulkanGraphicsRequirements2KHR) \
  X(xrCreateVulkanInstanceKHR)           \
  X(xrGetVulkanGraphicsDevice2KHR)       \
  X(xrCreateVulkanDeviceKHR)             \
  X(xrGetVulkanGraphicsRequirementsKHR)  \
  X(xrGetVulkanInstanceExtensionsKHR)    \
  X(xrGetVulkanDeviceExtensionsKHR)      \
  X(xrGetVulkanGraphicsDeviceKHR)        \
  X(xrCreateSession)                     \
  X(xrDestroySession)                    \
  X(xrBeginSession)                      \
  X(xrEndSession)                        \
  X(xrCreateReferenceSpace)              \
  X(xrDestroySpace)                      \
  X(xrPollEvent)                         \
  X(xrWaitFrame)                         \
  X(xrBeginFrame)                        \
  X(xrEndFrame)                          \
  X(xrEnumerateSwapchainFormats)         \
  X(xrCreateSwapchain)                   \
  X(xrDestroySwapchain)                  \
  X(xrEnumerateSwapchainImages)          \
  X(xrAcquireSwapchainImage)             \
  X(xrWaitSwapchainImage)                \
  X(xrReleaseSwapchainImage)             \
  X(xrStringToPath)                      \
  X(xrCreateActionSet)                   \
  X(xrCreateAction)                      \
  X(xrSuggestInteractionProfileBindings) \
  X(xrAttachSessionActionSets)           \
  X(xrSyncActions)                       \
  X(xrGetActionStateBoolean)             \
  X(xrGetActionStateFloat)               \
  X(xrGetActionStateVector2f)            \
  X(xrCreateActionSpace)                 \
  X(xrLocateSpace)                       \
  X(xrLocateViews)

struct Api {
  void* library = nullptr;
  PFN_xrGetInstanceProcAddr xrGetInstanceProcAddr = nullptr;
  PFN_xrInitializeLoaderKHR xrInitializeLoaderKHR = nullptr;
#define DECLARE(name) PFN_##name name = nullptr;
  XR_FUNCTIONS(DECLARE)
#undef DECLARE
} x;

XrInstance s_instance = XR_NULL_HANDLE;
XrSystemId s_system = XR_NULL_SYSTEM_ID;
XrSession s_session = XR_NULL_HANDLE;
XrSpace s_space = XR_NULL_HANDLE;
XrSpace s_view_space = XR_NULL_HANDLE;
XrSessionState s_state = XR_SESSION_STATE_UNKNOWN;
std::atomic<bool> s_running{false}, s_stop{false}, s_rendering{false};
std::thread s_frame_thread;
jobject s_activity = nullptr;

VkDevice s_device = VK_NULL_HANDLE;
VkQueue s_queue = VK_NULL_HANDLE;
VkCommandPool s_pool = VK_NULL_HANDLE;
std::mutex s_queue_mutex;

XrActionSet s_actions = XR_NULL_HANDLE;
XrPath s_hand[2] = {};
XrAction s_bool[7] = {};
XrAction s_trigger[2] = {};
XrAction s_grip[2] = {};
XrAction s_stick[2] = {};

enum BoolAction { kA, kB, kX, kY, kMenu, kStickL, kStickR };

struct Swapchain {
  XrSwapchain handle = XR_NULL_HANDLE;
  std::vector<XrSwapchainImageVulkan2KHR> images;
  VkFormat format = VK_FORMAT_UNDEFINED;
  uint32_t width = 0, height = 0;
};

Swapchain s_screen;
std::mutex s_content_mutex;
bool s_have_frame = false;
bool s_first_person = false;
dante_vr::RenderedView s_view;
dante_vr::ScreenAnchor s_anchor;

std::mutex s_pad_mutex;
dante_vr::Touch s_touch;
dante_vr::Pose s_head;
bool s_pad_valid = false;

bool s_attached = false;
std::vector<std::string> s_instance_extensions;
std::vector<std::string> s_device_extensions;

bool load_loader() {
  x.library = dlopen("libopenxr_loader.so", RTLD_NOW | RTLD_LOCAL);
  if (!x.library) {
    __android_log_print(ANDROID_LOG_ERROR, kTag, "libopenxr_loader.so: %s", dlerror());
    return false;
  }
  x.xrGetInstanceProcAddr =
      reinterpret_cast<PFN_xrGetInstanceProcAddr>(dlsym(x.library, "xrGetInstanceProcAddr"));
  if (!x.xrGetInstanceProcAddr) return false;
  x.xrGetInstanceProcAddr(XR_NULL_HANDLE, "xrInitializeLoaderKHR",
                          reinterpret_cast<PFN_xrVoidFunction*>(&x.xrInitializeLoaderKHR));
  x.xrGetInstanceProcAddr(XR_NULL_HANDLE, "xrEnumerateInstanceExtensionProperties",
                          reinterpret_cast<PFN_xrVoidFunction*>(&x.xrEnumerateInstanceExtensionProperties));
  x.xrGetInstanceProcAddr(XR_NULL_HANDLE, "xrCreateInstance",
                          reinterpret_cast<PFN_xrVoidFunction*>(&x.xrCreateInstance));
  return x.xrInitializeLoaderKHR && x.xrEnumerateInstanceExtensionProperties && x.xrCreateInstance;
}

void load_instance_functions() {
#define LOAD(name) x.xrGetInstanceProcAddr(s_instance, #name, reinterpret_cast<PFN_xrVoidFunction*>(&x.name));
  XR_FUNCTIONS(LOAD)
#undef LOAD
}

XrPath path(const char* text) {
  XrPath p = XR_NULL_PATH;
  x.xrStringToPath(s_instance, text, &p);
  return p;
}

XrAction make_action(XrActionType type, const char* name) {
  XrActionCreateInfo info{XR_TYPE_ACTION_CREATE_INFO};
  info.actionType = type;
  std::strncpy(info.actionName, name, XR_MAX_ACTION_NAME_SIZE - 1);
  std::strncpy(info.localizedActionName, name, XR_MAX_LOCALIZED_ACTION_NAME_SIZE - 1);
  XrAction action = XR_NULL_HANDLE;
  ok(x.xrCreateAction(s_actions, &info, &action), "xrCreateAction");
  return action;
}

bool create_actions() {
  XrActionSetCreateInfo set{XR_TYPE_ACTION_SET_CREATE_INFO};
  std::strcpy(set.actionSetName, "dante");
  std::strcpy(set.localizedActionSetName, "Dante");
  if (!ok(x.xrCreateActionSet(s_instance, &set, &s_actions), "xrCreateActionSet")) return false;
  s_bool[kA] = make_action(XR_ACTION_TYPE_BOOLEAN_INPUT, "a");
  s_bool[kB] = make_action(XR_ACTION_TYPE_BOOLEAN_INPUT, "b");
  s_bool[kX] = make_action(XR_ACTION_TYPE_BOOLEAN_INPUT, "x");
  s_bool[kY] = make_action(XR_ACTION_TYPE_BOOLEAN_INPUT, "y");
  s_bool[kMenu] = make_action(XR_ACTION_TYPE_BOOLEAN_INPUT, "menu");
  s_bool[kStickL] = make_action(XR_ACTION_TYPE_BOOLEAN_INPUT, "stick_l");
  s_bool[kStickR] = make_action(XR_ACTION_TYPE_BOOLEAN_INPUT, "stick_r");
  s_trigger[0] = make_action(XR_ACTION_TYPE_FLOAT_INPUT, "trigger_l");
  s_trigger[1] = make_action(XR_ACTION_TYPE_FLOAT_INPUT, "trigger_r");
  s_grip[0] = make_action(XR_ACTION_TYPE_FLOAT_INPUT, "grip_l");
  s_grip[1] = make_action(XR_ACTION_TYPE_FLOAT_INPUT, "grip_r");
  s_stick[0] = make_action(XR_ACTION_TYPE_VECTOR2F_INPUT, "move");
  s_stick[1] = make_action(XR_ACTION_TYPE_VECTOR2F_INPUT, "dodge");
  const XrActionSuggestedBinding bindings[] = {
      {s_bool[kA], path("/user/hand/right/input/a/click")},
      {s_bool[kB], path("/user/hand/right/input/b/click")},
      {s_bool[kX], path("/user/hand/left/input/x/click")},
      {s_bool[kY], path("/user/hand/left/input/y/click")},
      {s_bool[kMenu], path("/user/hand/left/input/menu/click")},
      {s_bool[kStickL], path("/user/hand/left/input/thumbstick/click")},
      {s_bool[kStickR], path("/user/hand/right/input/thumbstick/click")},
      {s_trigger[0], path("/user/hand/left/input/trigger/value")},
      {s_trigger[1], path("/user/hand/right/input/trigger/value")},
      {s_grip[0], path("/user/hand/left/input/squeeze/value")},
      {s_grip[1], path("/user/hand/right/input/squeeze/value")},
      {s_stick[0], path("/user/hand/left/input/thumbstick")},
      {s_stick[1], path("/user/hand/right/input/thumbstick")},
  };
  XrInteractionProfileSuggestedBinding suggested{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
  suggested.interactionProfile = path("/interaction_profiles/oculus/touch_controller");
  suggested.suggestedBindings = bindings;
  suggested.countSuggestedBindings = uint32_t(std::size(bindings));
  return ok(x.xrSuggestInteractionProfileBindings(s_instance, &suggested), "xrSuggestInteractionProfileBindings");
}

dante_vr::Pose locate_view(XrTime time) {
  dante_vr::Pose pose;
  XrViewLocateInfo info{XR_TYPE_VIEW_LOCATE_INFO};
  info.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
  info.displayTime = time;
  info.space = s_space;
  XrViewState state{XR_TYPE_VIEW_STATE};
  XrView views[2] = {{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
  uint32_t count = 0;
  if (!XR_SUCCEEDED(x.xrLocateViews(s_session, &info, &state, 2, &count, views)) || count < 1) return pose;
  if (!(state.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT)) return pose;
  const XrPosef& p = views[0].pose;
  pose.orientation = {p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w};
  if (state.viewStateFlags & XR_VIEW_STATE_POSITION_VALID_BIT) {
    pose.position = {p.position.x, p.position.y, p.position.z};
  }
  pose.valid = true;
  return pose;
}

void poll_events() {
  XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
  while (x.xrPollEvent(s_instance, &event) == XR_SUCCESS) {
    if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
      const auto& changed = *reinterpret_cast<XrEventDataSessionStateChanged*>(&event);
      s_state = changed.state;
      if (s_state == XR_SESSION_STATE_READY) {
        XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};
        begin.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
        s_running = ok(x.xrBeginSession(s_session, &begin), "xrBeginSession");
      } else if (s_state == XR_SESSION_STATE_STOPPING) {
        s_running = false;
        ok(x.xrEndSession(s_session), "xrEndSession");
      } else if (s_state == XR_SESSION_STATE_EXITING || s_state == XR_SESSION_STATE_LOSS_PENDING) {
        s_running = false;
        s_stop = true;
      }
    }
    event = {XR_TYPE_EVENT_DATA_BUFFER};
  }
}

void update_input(XrTime time) {
  dante_vr::Touch touch;
  dante_vr::Pose head = locate_view(time);
  bool focused = s_state == XR_SESSION_STATE_FOCUSED && s_actions;
  if (focused) {
    XrActiveActionSet active{s_actions, XR_NULL_PATH};
    XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
    sync.countActiveActionSets = 1;
    sync.activeActionSets = &active;
    focused = x.xrSyncActions(s_session, &sync) == XR_SUCCESS;
  }
  if (focused) {
    auto boolean = [](XrAction action) {
      XrActionStateGetInfo info{XR_TYPE_ACTION_STATE_GET_INFO};
      info.action = action;
      XrActionStateBoolean state{XR_TYPE_ACTION_STATE_BOOLEAN};
      return XR_SUCCEEDED(x.xrGetActionStateBoolean(s_session, &info, &state)) && state.isActive && state.currentState;
    };
    auto value = [](XrAction action) {
      XrActionStateGetInfo info{XR_TYPE_ACTION_STATE_GET_INFO};
      info.action = action;
      XrActionStateFloat state{XR_TYPE_ACTION_STATE_FLOAT};
      return XR_SUCCEEDED(x.xrGetActionStateFloat(s_session, &info, &state)) && state.isActive ? state.currentState
                                                                                              : 0.0f;
    };
    auto stick = [](XrAction action) {
      XrActionStateGetInfo info{XR_TYPE_ACTION_STATE_GET_INFO};
      info.action = action;
      XrActionStateVector2f state{XR_TYPE_ACTION_STATE_VECTOR2F};
      return XR_SUCCEEDED(x.xrGetActionStateVector2f(s_session, &info, &state)) && state.isActive ? state.currentState
                                                                                                 : XrVector2f{0, 0};
    };
    touch.a = boolean(s_bool[kA]);
    touch.b = boolean(s_bool[kB]);
    touch.x = boolean(s_bool[kX]);
    touch.y = boolean(s_bool[kY]);
    touch.menu = boolean(s_bool[kMenu]);
    touch.stick_l = boolean(s_bool[kStickL]);
    touch.stick_r = boolean(s_bool[kStickR]);
    touch.trigger_l = value(s_trigger[0]);
    touch.trigger_r = value(s_trigger[1]);
    touch.grip_l = value(s_grip[0]);
    touch.grip_r = value(s_grip[1]);
    const XrVector2f left = stick(s_stick[0]), right = stick(s_stick[1]);
    touch.lx = left.x;
    touch.ly = left.y;
    touch.rx = right.x;
    touch.ry = right.y;
  }
  std::lock_guard lock(s_pad_mutex);
  s_touch = touch;
  s_head = head;
  s_pad_valid = focused;
}

void frame_loop() {
  pthread_setname_np(pthread_self(), "dante-xr");
  while (!s_stop.load()) {
    poll_events();
    if (!s_running.load()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
      continue;
    }
    XrFrameWaitInfo wait{XR_TYPE_FRAME_WAIT_INFO};
    XrFrameState state{XR_TYPE_FRAME_STATE};
    if (!ok(x.xrWaitFrame(s_session, &wait, &state), "xrWaitFrame")) {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
      continue;
    }
    XrFrameBeginInfo begin{XR_TYPE_FRAME_BEGIN_INFO};
    std::lock_guard lock(s_queue_mutex);
    if (!ok(x.xrBeginFrame(s_session, &begin), "xrBeginFrame")) continue;
    s_rendering = state.shouldRender;
    update_input(state.predictedDisplayTime);

    XrCompositionLayerProjectionView views[2] = {};
    XrCompositionLayerProjection projection{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    XrCompositionLayerQuad quad{XR_TYPE_COMPOSITION_LAYER_QUAD};
    const XrCompositionLayerBaseHeader* layers[1] = {};
    uint32_t layer_count = 0;

    bool have = false, first = false;
    dante_vr::RenderedView view;
    uint32_t width = 0, height = 0;
    {
      std::lock_guard content(s_content_mutex);
      have = s_have_frame && s_screen.handle;
      first = s_first_person;
      view = s_view;
      width = s_screen.width;
      height = s_screen.height;
    }

    if (state.shouldRender && have) {
      if (first && view.head.valid) {
        const float half_y = view.fovy * 0.01745329252f * 0.5f;
        const float half_x = std::atan(std::tan(half_y) * view.aspect);
        for (XrCompositionLayerProjectionView& eye : views) {
          eye = {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
          eye.pose.orientation = {view.head.orientation.x, view.head.orientation.y, view.head.orientation.z,
                                  view.head.orientation.w};
          eye.pose.position = {view.head.position.x, view.head.position.y, view.head.position.z};
          eye.fov = {-half_x, half_x, half_y, -half_y};
          eye.subImage.swapchain = s_screen.handle;
          eye.subImage.imageRect = {{0, 0}, {int32_t(width), int32_t(height)}};
        }
        projection.space = s_space;
        projection.viewCount = 2;
        projection.views = views;
        layers[0] = reinterpret_cast<XrCompositionLayerBaseHeader*>(&projection);
        layer_count = 1;
        s_anchor.valid = false;
      } else {
        dante_vr::Pose head;
        {
          std::lock_guard pad(s_pad_mutex);
          head = s_head;
        }
        const dante_vr::Pose screen = dante_vr::theater_screen(s_anchor, head, 2.2f);
        if (screen.valid) {
          quad.space = s_space;
          quad.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
          quad.subImage.swapchain = s_screen.handle;
          quad.subImage.imageRect = {{0, 0}, {int32_t(width), int32_t(height)}};
          quad.pose.orientation = {screen.orientation.x, screen.orientation.y, screen.orientation.z,
                                   screen.orientation.w};
          quad.pose.position = {screen.position.x, screen.position.y, screen.position.z};
          quad.size = {2.4f, 2.4f / (16.0f / 9.0f)};
          layers[0] = reinterpret_cast<XrCompositionLayerBaseHeader*>(&quad);
          layer_count = 1;
        }
      }
    }

    XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
    end.displayTime = state.predictedDisplayTime;
    end.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    end.layerCount = layer_count;
    end.layers = layers;
    ok(x.xrEndFrame(s_session, &end), "xrEndFrame");
  }
}

void destroy_swapchain() {
  if (s_screen.handle) x.xrDestroySwapchain(s_screen.handle);
  s_screen = {};
}

bool ensure_swapchain(VkFormat format, uint32_t width, uint32_t height) {
  if (s_screen.handle && s_screen.format == format && s_screen.width == width && s_screen.height == height) return true;
  destroy_swapchain();
  XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
  info.usageFlags = XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT | XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
  info.format = format;
  info.sampleCount = 1;
  info.width = width;
  info.height = height;
  info.faceCount = 1;
  info.arraySize = 1;
  info.mipCount = 1;
  if (!ok(x.xrCreateSwapchain(s_session, &info, &s_screen.handle), "xrCreateSwapchain")) return false;
  uint32_t count = 0;
  if (!ok(x.xrEnumerateSwapchainImages(s_screen.handle, 0, &count, nullptr), "xrEnumerateSwapchainImages") || !count) {
    destroy_swapchain();
    return false;
  }
  s_screen.images.assign(count, {XR_TYPE_SWAPCHAIN_IMAGE_VULKAN2_KHR});
  if (!ok(x.xrEnumerateSwapchainImages(s_screen.handle, count, &count,
                                       reinterpret_cast<XrSwapchainImageBaseHeader*>(s_screen.images.data())),
          "xrEnumerateSwapchainImages")) {
    destroy_swapchain();
    return false;
  }
  s_screen.format = format;
  s_screen.width = width;
  s_screen.height = height;
  return true;
}

int64_t choose_format(VkFormat source) {
  uint32_t count = 0;
  x.xrEnumerateSwapchainFormats(s_session, 0, &count, nullptr);
  std::vector<int64_t> formats(count);
  x.xrEnumerateSwapchainFormats(s_session, count, &count, formats.data());
  for (int64_t format : formats) {
    if (format == int64_t(source)) return format;
  }
  const int64_t preferred[] = {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_B8G8R8A8_UNORM,
                               VK_FORMAT_B8G8R8A8_SRGB};
  for (int64_t want : preferred) {
    for (int64_t format : formats) {
      if (format == want) return format;
    }
  }
  return formats.empty() ? int64_t(source) : formats.front();
}

void split_extensions(const char* text, std::vector<std::string>& out) {
  out.clear();
  if (!text) return;
  const char* start = text;
  while (*start) {
    while (*start == ' ') ++start;
    if (!*start) break;
    const char* end = start;
    while (*end && *end != ' ') ++end;
    out.emplace_back(start, end);
    start = end;
  }
}

bool load_instance_extensions(std::vector<std::string>& out) {
  uint32_t size = 0;
  if (!ok(x.xrGetVulkanInstanceExtensionsKHR(s_instance, s_system, 0, &size, nullptr),
          "xrGetVulkanInstanceExtensionsKHR"))
    return false;
  std::string text(size, '\0');
  if (!ok(x.xrGetVulkanInstanceExtensionsKHR(s_instance, s_system, size, &size, text.data()),
          "xrGetVulkanInstanceExtensionsKHR"))
    return false;
  split_extensions(text.c_str(), out);
  return true;
}

}  // namespace

bool begin_with(JavaVM* vm, jobject activity, bool attach) {
  if (s_instance) return s_attached == attach;
  if (!vm || !activity || !load_loader()) return false;
  JNIEnv* env = nullptr;
  if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
    if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return false;
  }
  s_activity = env->NewGlobalRef(activity);

  XrLoaderInitInfoAndroidKHR loader{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR};
  loader.applicationVM = vm;
  loader.applicationContext = s_activity;
  if (!ok(x.xrInitializeLoaderKHR(reinterpret_cast<XrLoaderInitInfoBaseHeaderKHR*>(&loader)), "xrInitializeLoaderKHR"))
    return false;

  uint32_t count = 0;
  x.xrEnumerateInstanceExtensionProperties(nullptr, 0, &count, nullptr);
  std::vector<XrExtensionProperties> available(count, {XR_TYPE_EXTENSION_PROPERTIES});
  x.xrEnumerateInstanceExtensionProperties(nullptr, count, &count, available.data());
  bool vulkan = false, android = false;
  const char* vulkan_name = attach ? XR_KHR_VULKAN_ENABLE_EXTENSION_NAME : XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME;
  for (const auto& extension : available) {
    vulkan |= std::strcmp(extension.extensionName, vulkan_name) == 0;
    android |= std::strcmp(extension.extensionName, XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME) == 0;
  }
  if (!vulkan || !android) {
    __android_log_write(ANDROID_LOG_ERROR, kTag, "OpenXR runtime lacks Vulkan or Android instance extensions");
    return false;
  }
  const char* extensions[] = {vulkan_name, XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME};
  XrInstanceCreateInfoAndroidKHR android_info{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};
  android_info.applicationVM = vm;
  android_info.applicationActivity = s_activity;
  XrInstanceCreateInfo info{XR_TYPE_INSTANCE_CREATE_INFO};
  info.next = &android_info;
  std::strcpy(info.applicationInfo.applicationName, "Dante Quest");
  std::strcpy(info.applicationInfo.engineName, "Dante");
  info.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
  info.enabledExtensionCount = 2;
  info.enabledExtensionNames = extensions;
  if (!ok(x.xrCreateInstance(&info, &s_instance), "xrCreateInstance")) return false;
  load_instance_functions();

  XrSystemGetInfo system{XR_TYPE_SYSTEM_GET_INFO};
  system.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
  if (!ok(x.xrGetSystem(s_instance, &system, &s_system), "xrGetSystem")) {
    shutdown();
    return false;
  }
  if (attach) {
    XrGraphicsRequirementsVulkanKHR requirements{XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN_KHR};
    if (!ok(x.xrGetVulkanGraphicsRequirementsKHR(s_instance, s_system, &requirements),
            "xrGetVulkanGraphicsRequirementsKHR") ||
        !load_instance_extensions(s_instance_extensions)) {
      shutdown();
      return false;
    }
  } else {
    XrGraphicsRequirementsVulkan2KHR requirements{XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN2_KHR};
    if (!ok(x.xrGetVulkanGraphicsRequirements2KHR(s_instance, s_system, &requirements),
            "xrGetVulkanGraphicsRequirements2KHR")) {
      shutdown();
      return false;
    }
  }
  s_attached = attach;
  create_actions();
  __android_log_write(ANDROID_LOG_INFO, kTag, attach ? "OpenXR instance ready for the game" : "OpenXR instance ready");
  return true;
}

bool begin(JavaVM* vm, jobject activity) { return begin_with(vm, activity, false); }

bool begin_attached(JavaVM* vm, jobject activity) { return begin_with(vm, activity, true); }

bool started() { return s_instance != XR_NULL_HANDLE; }
bool attached() { return s_attached && s_instance != XR_NULL_HANDLE; }

uint32_t instance_extension_count() { return uint32_t(s_instance_extensions.size()); }
const char* instance_extension(uint32_t index) {
  return index < s_instance_extensions.size() ? s_instance_extensions[index].c_str() : nullptr;
}

uint32_t device_extension_count(VkInstance instance) {
  if (!attached() || !instance || !x.xrGetVulkanDeviceExtensionsKHR) return 0;
  uint32_t size = 0;
  if (!ok(x.xrGetVulkanDeviceExtensionsKHR(s_instance, s_system, 0, &size, nullptr),
          "xrGetVulkanDeviceExtensionsKHR"))
    return 0;
  std::string text(size, '\0');
  if (!ok(x.xrGetVulkanDeviceExtensionsKHR(s_instance, s_system, size, &size, text.data()),
          "xrGetVulkanDeviceExtensionsKHR"))
    return 0;
  split_extensions(text.c_str(), s_device_extensions);
  return uint32_t(s_device_extensions.size());
}

const char* device_extension(uint32_t index) {
  return index < s_device_extensions.size() ? s_device_extensions[index].c_str() : nullptr;
}

VkPhysicalDevice graphics_device(VkInstance instance) {
  if (!attached() || !instance || !x.xrGetVulkanGraphicsDeviceKHR) return VK_NULL_HANDLE;
  VkPhysicalDevice physical = VK_NULL_HANDLE;
  ok(x.xrGetVulkanGraphicsDeviceKHR(s_instance, s_system, instance, &physical), "xrGetVulkanGraphicsDeviceKHR");
  return physical;
}

bool bind_device(VkInstance instance, VkPhysicalDevice physical, VkDevice device, VkQueue queue,
                 uint32_t queue_family) {
  if (!attached() || s_session) return s_session != XR_NULL_HANDLE;
  return create_session(instance, physical, device, queue, queue_family);
}

VkResult create_vulkan_instance(const VkInstanceCreateInfo& info, VkInstance* instance) {
  XrVulkanInstanceCreateInfoKHR create{XR_TYPE_VULKAN_INSTANCE_CREATE_INFO_KHR};
  create.systemId = s_system;
  create.pfnGetInstanceProcAddr = vkGetInstanceProcAddr;
  create.vulkanCreateInfo = &info;
  VkResult result = VK_ERROR_INITIALIZATION_FAILED;
  if (!ok(x.xrCreateVulkanInstanceKHR(s_instance, &create, instance, &result), "xrCreateVulkanInstanceKHR"))
    return VK_ERROR_INITIALIZATION_FAILED;
  return result;
}

VkPhysicalDevice vulkan_physical_device(VkInstance instance) {
  XrVulkanGraphicsDeviceGetInfoKHR get{XR_TYPE_VULKAN_GRAPHICS_DEVICE_GET_INFO_KHR};
  get.systemId = s_system;
  get.vulkanInstance = instance;
  VkPhysicalDevice physical = VK_NULL_HANDLE;
  ok(x.xrGetVulkanGraphicsDevice2KHR(s_instance, &get, &physical), "xrGetVulkanGraphicsDevice2KHR");
  return physical;
}

VkResult create_vulkan_device(VkPhysicalDevice physical, const VkDeviceCreateInfo& info, VkDevice* device) {
  XrVulkanDeviceCreateInfoKHR create{XR_TYPE_VULKAN_DEVICE_CREATE_INFO_KHR};
  create.systemId = s_system;
  create.pfnGetInstanceProcAddr = vkGetInstanceProcAddr;
  create.vulkanPhysicalDevice = physical;
  create.vulkanCreateInfo = &info;
  VkResult result = VK_ERROR_INITIALIZATION_FAILED;
  if (!ok(x.xrCreateVulkanDeviceKHR(s_instance, &create, device, &result), "xrCreateVulkanDeviceKHR"))
    return VK_ERROR_INITIALIZATION_FAILED;
  return result;
}

bool create_session(VkInstance instance, VkPhysicalDevice physical, VkDevice device, VkQueue queue,
                    uint32_t queue_family) {
  if (!s_instance) return false;
  s_device = device;
  s_queue = queue;
  VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  pool.queueFamilyIndex = queue_family;
  if (vkCreateCommandPool(device, &pool, nullptr, &s_pool) != VK_SUCCESS) return false;

  XrGraphicsBindingVulkanKHR binding{s_attached ? XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR
                                               : XR_TYPE_GRAPHICS_BINDING_VULKAN2_KHR};
  binding.instance = instance;
  binding.physicalDevice = physical;
  binding.device = device;
  binding.queueFamilyIndex = queue_family;
  binding.queueIndex = 0;
  XrSessionCreateInfo info{XR_TYPE_SESSION_CREATE_INFO};
  info.next = &binding;
  info.systemId = s_system;
  if (!ok(x.xrCreateSession(s_instance, &info, &s_session), "xrCreateSession")) return false;

  XrReferenceSpaceCreateInfo space{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
  space.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
  space.poseInReferenceSpace.orientation.w = 1.0f;
  if (!ok(x.xrCreateReferenceSpace(s_session, &space, &s_space), "xrCreateReferenceSpace")) return false;
  space.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
  ok(x.xrCreateReferenceSpace(s_session, &space, &s_view_space), "xrCreateReferenceSpace(VIEW)");
  if (s_actions) {
    XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    attach.countActionSets = 1;
    attach.actionSets = &s_actions;
    ok(x.xrAttachSessionActionSets(s_session, &attach), "xrAttachSessionActionSets");
  }
  s_stop = false;
  s_frame_thread = std::thread(frame_loop);
  __android_log_print(ANDROID_LOG_INFO, kTag, "OpenXR session created (%s)",
                      dante_vr::requested_mode() == dante_vr::ViewMode::FirstPerson ? "first person" : "theater");
  return true;
}

bool active() { return s_session != XR_NULL_HANDLE; }

bool present_from(VkImage source, VkFormat format, uint32_t width, uint32_t height, VkImageLayout layout) {
  if (!s_running.load() || !s_rendering.load() || !source || !width || !height) return false;
  dante_vr::RenderedView view;
  const bool first = dante_vr::rendered_view(view);

  std::lock_guard lock(s_queue_mutex);
  if (!s_running.load() || !s_rendering.load()) return false;
  // The game writes this image on the same queue. Finish that work before the copy changes its layout.
  if (layout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL) vkQueueWaitIdle(s_queue);
  const int64_t swap_format = choose_format(format);
  if (!ensure_swapchain(VkFormat(swap_format), width, height)) return false;

  uint32_t index = 0;
  XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
  if (!ok(x.xrAcquireSwapchainImage(s_screen.handle, &acquire, &index), "xrAcquireSwapchainImage")) return false;
  XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
  wait.timeout = XR_INFINITE_DURATION;
  if (!ok(x.xrWaitSwapchainImage(s_screen.handle, &wait), "xrWaitSwapchainImage")) {
    XrSwapchainImageReleaseInfo drop{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    x.xrReleaseSwapchainImage(s_screen.handle, &drop);
    return false;
  }

  VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  alloc.commandPool = s_pool;
  alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  alloc.commandBufferCount = 1;
  VkCommandBuffer cmd = VK_NULL_HANDLE;
  if (vkAllocateCommandBuffers(s_device, &alloc, &cmd) != VK_SUCCESS) {
    XrSwapchainImageReleaseInfo drop{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    x.xrReleaseSwapchainImage(s_screen.handle, &drop);
    return false;
  }
  VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(cmd, &begin);

  VkImage target = s_screen.images[index].image;
  auto barrier = [&](VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags src, VkAccessFlags dst) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = src;
    b.dstAccessMask = dst;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0,
                         nullptr, 1, &b);
  };
  const VkImageLayout restore = layout == VK_IMAGE_LAYOUT_UNDEFINED ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : layout;
  if (layout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL) {
    barrier(source, layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_READ_BIT);
  }
  barrier(target, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
  if (swap_format == int64_t(format)) {
    VkImageCopy copy{};
    copy.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.extent = {width, height, 1};
    vkCmdCopyImage(cmd, source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                   &copy);
  } else {
    VkImageBlit blit{};
    blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.srcOffsets[1] = {int32_t(width), int32_t(height), 1};
    blit.dstOffsets[1] = {int32_t(width), int32_t(height), 1};
    vkCmdBlitImage(cmd, source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                   &blit, VK_FILTER_LINEAR);
  }
  barrier(target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
          VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
  if (layout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL) {
    barrier(source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, restore, VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT);
  }
  vkEndCommandBuffer(cmd);
  VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  submit.commandBufferCount = 1;
  submit.pCommandBuffers = &cmd;
  const bool submitted = vkQueueSubmit(s_queue, 1, &submit, VK_NULL_HANDLE) == VK_SUCCESS;
  vkQueueWaitIdle(s_queue);
  vkFreeCommandBuffers(s_device, s_pool, 1, &cmd);

  XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
  ok(x.xrReleaseSwapchainImage(s_screen.handle, &release), "xrReleaseSwapchainImage");
  if (!submitted) return false;

  std::lock_guard content(s_content_mutex);
  s_have_frame = true;
  s_first_person = first;
  s_view = view;
  return true;
}

bool present(VkImage source, VkFormat format, uint32_t width, uint32_t height) {
  return present_from(source, format, width, height, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
}

bool read_pad(dante_vr::Touch& touch) {
  std::lock_guard lock(s_pad_mutex);
  if (!s_pad_valid) return false;
  touch = s_touch;
  return true;
}

bool read_head(dante_vr::Pose& head) {
  std::lock_guard lock(s_pad_mutex);
  if (!s_head.valid) return false;
  head = s_head;
  return true;
}

void shutdown() {
  s_stop = true;
  if (s_frame_thread.joinable()) s_frame_thread.join();
  destroy_swapchain();
  if (s_pool && s_device) vkDestroyCommandPool(s_device, s_pool, nullptr);
  s_pool = VK_NULL_HANDLE;
  for (XrSpace* space : {&s_view_space, &s_space}) {
    if (*space) x.xrDestroySpace(*space);
    *space = XR_NULL_HANDLE;
  }
  if (s_session) {
    if (s_running) x.xrEndSession(s_session);
    x.xrDestroySession(s_session);
  }
  s_session = XR_NULL_HANDLE;
  s_running = false;
  if (s_instance) x.xrDestroyInstance(s_instance);
  s_instance = XR_NULL_HANDLE;
  s_attached = false;
  s_instance_extensions.clear();
  s_device_extensions.clear();
  s_have_frame = false;
}

}  // namespace dante_xr
