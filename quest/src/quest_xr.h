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
// Game path: the runtime keeps creating its own Vulkan instance and device, and this only asks
// OpenXR which extensions and physical device that creation must use.
bool begin_attached(JavaVM* vm, jobject activity);
bool started();
bool attached();

uint32_t instance_extension_count();
const char* instance_extension(uint32_t index);
uint32_t device_extension_count(VkInstance instance);
const char* device_extension(uint32_t index);
VkPhysicalDevice graphics_device(VkInstance instance);
bool bind_device(VkInstance instance, VkPhysicalDevice physical, VkDevice device, VkQueue queue,
                 uint32_t queue_family);

VkResult create_vulkan_instance(const VkInstanceCreateInfo& info, VkInstance* instance);
VkPhysicalDevice vulkan_physical_device(VkInstance instance);
VkResult create_vulkan_device(VkPhysicalDevice physical, const VkDeviceCreateInfo& info, VkDevice* device);
bool create_session(VkInstance instance, VkPhysicalDevice physical, VkDevice device, VkQueue queue,
                    uint32_t queue_family);
bool active();

// Render thread. `source` must be in TRANSFER_SRC_OPTIMAL. Copies the frame and hands it to the compositor.
bool present(VkImage source, VkFormat format, uint32_t width, uint32_t height);
// Same copy, starting from the layout the game left the image in. Restores that layout before returning.
bool present_from(VkImage source, VkFormat format, uint32_t width, uint32_t height, VkImageLayout layout);

bool read_pad(dante_vr::Touch& touch);
bool read_head(dante_vr::Pose& head);

void shutdown();

}  // namespace dante_xr
