#pragma once

#include <jni.h>
#include <vulkan/vulkan.h>

namespace dante_vk {

bool init(JavaVM* vm, jobject activity);
void shutdown();

VkDevice device();
VkQueue queue();
uint32_t queue_family();

// A colour image the probe and, later, the game renderer can present.
struct Image {
  VkImage image = VK_NULL_HANDLE;
  VkDeviceMemory memory = VK_NULL_HANDLE;
  VkFormat format = VK_FORMAT_R8G8B8A8_UNORM;
  uint32_t width = 0, height = 0;
};

bool create_image(Image& image, uint32_t width, uint32_t height);
void destroy_image(Image& image);
bool clear_and_present(Image& image, float r, float g, float b);

}  // namespace dante_vk
