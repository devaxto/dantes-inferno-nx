#include "quest_vk.h"

#include "quest_xr.h"

#include <android/log.h>

#include <cstring>
#include <vector>

namespace dante_vk {
namespace {

constexpr char kTag[] = "DanteQuest";

VkInstance s_instance = VK_NULL_HANDLE;
VkPhysicalDevice s_physical = VK_NULL_HANDLE;
VkDevice s_device = VK_NULL_HANDLE;
VkQueue s_queue = VK_NULL_HANDLE;
VkCommandPool s_pool = VK_NULL_HANDLE;
uint32_t s_family = 0;

uint32_t find_memory(uint32_t bits, VkMemoryPropertyFlags flags) {
  VkPhysicalDeviceMemoryProperties props{};
  vkGetPhysicalDeviceMemoryProperties(s_physical, &props);
  for (uint32_t i = 0; i < props.memoryTypeCount; ++i) {
    if ((bits & (1u << i)) && (props.memoryTypes[i].propertyFlags & flags) == flags) return i;
  }
  return UINT32_MAX;
}

}  // namespace

bool init(JavaVM* vm, jobject activity) {
  if (!dante_xr::begin(vm, activity)) return false;

  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.pApplicationName = "Dante Quest";
  app.apiVersion = VK_API_VERSION_1_1;
  VkInstanceCreateInfo instance_info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  instance_info.pApplicationInfo = &app;
  if (dante_xr::create_vulkan_instance(instance_info, &s_instance) != VK_SUCCESS) return false;
  s_physical = dante_xr::vulkan_physical_device(s_instance);
  if (!s_physical) return false;

  uint32_t count = 0;
  vkGetPhysicalDeviceQueueFamilyProperties(s_physical, &count, nullptr);
  std::vector<VkQueueFamilyProperties> families(count);
  vkGetPhysicalDeviceQueueFamilyProperties(s_physical, &count, families.data());
  s_family = UINT32_MAX;
  for (uint32_t i = 0; i < count; ++i) {
    if (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
      s_family = i;
      break;
    }
  }
  if (s_family == UINT32_MAX) return false;

  const float priority = 1.0f;
  VkDeviceQueueCreateInfo queue_info{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
  queue_info.queueFamilyIndex = s_family;
  queue_info.queueCount = 1;
  queue_info.pQueuePriorities = &priority;
  VkDeviceCreateInfo device_info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
  device_info.queueCreateInfoCount = 1;
  device_info.pQueueCreateInfos = &queue_info;
  if (dante_xr::create_vulkan_device(s_physical, device_info, &s_device) != VK_SUCCESS) return false;
  vkGetDeviceQueue(s_device, s_family, 0, &s_queue);

  VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  pool.queueFamilyIndex = s_family;
  if (vkCreateCommandPool(s_device, &pool, nullptr, &s_pool) != VK_SUCCESS) return false;
  if (!dante_xr::create_session(s_instance, s_physical, s_device, s_queue, s_family)) return false;
  __android_log_write(ANDROID_LOG_INFO, kTag, "Vulkan device ready");
  return true;
}

void shutdown() {
  dante_xr::shutdown();
  if (s_pool) vkDestroyCommandPool(s_device, s_pool, nullptr);
  if (s_device) vkDestroyDevice(s_device, nullptr);
  if (s_instance) vkDestroyInstance(s_instance, nullptr);
  s_pool = VK_NULL_HANDLE;
  s_device = VK_NULL_HANDLE;
  s_instance = VK_NULL_HANDLE;
  s_queue = VK_NULL_HANDLE;
}

VkDevice device() { return s_device; }
VkQueue queue() { return s_queue; }
uint32_t queue_family() { return s_family; }

bool create_image(Image& image, uint32_t width, uint32_t height) {
  image.width = width;
  image.height = height;
  image.format = VK_FORMAT_R8G8B8A8_UNORM;
  VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  info.imageType = VK_IMAGE_TYPE_2D;
  info.format = image.format;
  info.extent = {width, height, 1};
  info.mipLevels = 1;
  info.arrayLayers = 1;
  info.samples = VK_SAMPLE_COUNT_1_BIT;
  info.tiling = VK_IMAGE_TILING_OPTIMAL;
  info.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  if (vkCreateImage(s_device, &info, nullptr, &image.image) != VK_SUCCESS) return false;
  VkMemoryRequirements req{};
  vkGetImageMemoryRequirements(s_device, image.image, &req);
  const uint32_t type = find_memory(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  if (type == UINT32_MAX) return false;
  VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  alloc.allocationSize = req.size;
  alloc.memoryTypeIndex = type;
  if (vkAllocateMemory(s_device, &alloc, nullptr, &image.memory) != VK_SUCCESS) return false;
  return vkBindImageMemory(s_device, image.image, image.memory, 0) == VK_SUCCESS;
}

void destroy_image(Image& image) {
  if (image.image) vkDestroyImage(s_device, image.image, nullptr);
  if (image.memory) vkFreeMemory(s_device, image.memory, nullptr);
  image = {};
}

bool clear_and_present(Image& image, float r, float g, float b) {
  VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  alloc.commandPool = s_pool;
  alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  alloc.commandBufferCount = 1;
  VkCommandBuffer cmd = VK_NULL_HANDLE;
  if (vkAllocateCommandBuffers(s_device, &alloc, &cmd) != VK_SUCCESS) return false;
  VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(cmd, &begin);
  VkImageMemoryBarrier to_dst{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
  to_dst.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  to_dst.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  to_dst.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  to_dst.srcQueueFamilyIndex = to_dst.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  to_dst.image = image.image;
  to_dst.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr,
                       1, &to_dst);
  VkClearColorValue color{{r, g, b, 1.0f}};
  VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  vkCmdClearColorImage(cmd, image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &color, 1, &range);
  VkImageMemoryBarrier to_src = to_dst;
  to_src.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  to_src.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  to_src.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  to_src.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                       &to_src);
  vkEndCommandBuffer(cmd);
  VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  submit.commandBufferCount = 1;
  submit.pCommandBuffers = &cmd;
  const bool submitted = vkQueueSubmit(s_queue, 1, &submit, VK_NULL_HANDLE) == VK_SUCCESS;
  vkQueueWaitIdle(s_queue);
  vkFreeCommandBuffers(s_device, s_pool, 1, &cmd);
  if (!submitted) return false;
  return dante_xr::present(image.image, image.format, image.width, image.height);
}

}  // namespace dante_vk
