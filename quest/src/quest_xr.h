// OpenXR presentation for Meta Quest 3 and 3S.
//
// Follows SplatQuest's gx2_xr: the runtime creates the Vulkan instance and device, a frame thread
// waits on the headset, and the render thread copies each game frame into the screen swapchain.
// Theater mode puts that frame on a virtual screen. First person shows it as a projection layer
// at the head pose it was rendered from. Both eyes currently receive the same image, as SplatQuest
// does until stereo depth is in.
#pragma once

#include "quest_pad.h"
#include "vr_math.h"

#include <jni.h>
#include <vulkan/vulkan.h>

namespace dante_xr {

bool begin(JavaVM* vm, jobject activity);
bool started();

VkResult create_vulkan_instance(const VkInstanceCreateInfo& info, VkInstance* instance);
VkPhysicalDevice vulkan_physical_device(VkInstance instance);
VkResult create_vulkan_device(VkPhysicalDevice physical, const VkDeviceCreateInfo& info, VkDevice* device);
bool create_session(VkInstance instance, VkPhysicalDevice physical, VkDevice device, VkQueue queue,
                    uint32_t queue_family);
bool active();

// Render thread. `source` must be in TRANSFER_SRC_OPTIMAL. Copies the frame and hands it to the compositor.
bool present(VkImage source, VkFormat format, uint32_t width, uint32_t height);

bool read_pad(dante_vr::Touch& touch);
bool read_head(dante_vr::Pose& head);

void shutdown();

}  // namespace dante_xr
