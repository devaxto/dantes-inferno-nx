#!/usr/bin/env python3
"""Hook the fetched ReXGlue Android runtime to the Quest compositor.

Hell's Gate and ReXGlue are fetched at build time and are not copied into this repo.
This script edits that fetched tree. Safe to run more than once.
"""

import sys
from pathlib import Path

MARKER = "DANTE_QUEST_HOOK"


def insert_once(path: Path, needle: str, addition: str) -> None:
    text = path.read_text()
    if MARKER in text and addition.strip() in text:
        return
    if needle not in text:
        raise SystemExit(f"{path}: expected code was not found")
    if addition.strip() in text:
        return
    path.write_text(text.replace(needle, needle + addition, 1))


def main() -> None:
    if len(sys.argv) != 2:
        raise SystemExit("usage: patch_runtime.py <rexglue-sdk>")
    sdk = Path(sys.argv[1])

    instance = sdk / "src/ui/vulkan/vulkan_instance.cpp"
    insert_once(
        instance,
        '#include <rex/ui/vulkan/presenter.h>\n',
        """
#if defined(__ANDROID__)
#include <dlfcn.h>
// DANTE_QUEST_HOOK
#endif
""",
    )
    insert_once(
        instance,
        "  instance_create_info.ppEnabledExtensionNames = enabled_extensions.data();\n",
        """
#if REX_PLATFORM_ANDROID
  // DANTE_QUEST_HOOK: OpenXR needs its instance extensions before vkCreateInstance.
  std::vector<std::string> dante_quest_instance_ext;
  if (void* quest = dlopen("libdantequest.so", RTLD_NOW)) {
    auto count = reinterpret_cast<uint32_t (*)()>(dlsym(quest, "dante_quest_instance_extension_count"));
    auto name = reinterpret_cast<const char* (*)(uint32_t)>(dlsym(quest, "dante_quest_instance_extension"));
    if (count && name) {
      for (uint32_t i = 0, n = count(); i < n; ++i) {
        const char* ext = name(i);
        if (!ext) continue;
        bool already = false;
        for (const char* have : enabled_extensions) {
          if (std::strcmp(have, ext) == 0) already = true;
        }
        if (!already) dante_quest_instance_ext.emplace_back(ext);
      }
      for (const std::string& ext : dante_quest_instance_ext) enabled_extensions.push_back(ext.c_str());
      instance_create_info.enabledExtensionCount = uint32_t(enabled_extensions.size());
      instance_create_info.ppEnabledExtensionNames = enabled_extensions.data();
    }
  }
#endif
""",
    )
    # The retry block runs after the first create attempt. The extension strings must
    # still be alive, and the retry must put both the count and the pointer list back.
    insert_once(
        instance,
        "    instance_create_info.enabledExtensionCount = uint32_t(enabled_implementation_extension_count);\n",
        """
#if REX_PLATFORM_ANDROID
    // DANTE_QUEST_HOOK: keep the OpenXR extensions if the layer retry runs.
    if (!dante_quest_instance_ext.empty()) {
      instance_create_info.enabledExtensionCount = uint32_t(enabled_extensions.size());
      instance_create_info.ppEnabledExtensionNames = enabled_extensions.data();
    }
#endif
""",
    )

    device = sdk / "src/ui/vulkan/vulkan_device.cpp"
    insert_once(
        device,
        "#include <rex/ui/vulkan/device.h>\n",
        """
#if defined(__ANDROID__)
#include <dlfcn.h>
// DANTE_QUEST_HOOK
#endif
""",
    )
    insert_once(
        device,
        "  device_create_info.ppEnabledExtensionNames = enabled_extensions.data();\n",
        """
#if REX_PLATFORM_ANDROID
  // DANTE_QUEST_HOOK: OpenXR needs its device extensions before vkCreateDevice.
  std::vector<std::string> dante_quest_device_ext;
  if (void* quest = dlopen("libdantequest.so", RTLD_NOW)) {
    auto count = reinterpret_cast<uint32_t (*)(VkInstance)>(
        dlsym(quest, "dante_quest_device_extension_count"));
    auto name = reinterpret_cast<const char* (*)(uint32_t)>(dlsym(quest, "dante_quest_device_extension"));
    if (count && name) {
      VkInstance instance = vulkan_instance->instance();
      for (uint32_t i = 0, n = count(instance); i < n; ++i) {
        const char* ext = name(i);
        if (!ext) continue;
        bool already = false;
        for (const char* have : enabled_extensions) {
          if (std::strcmp(have, ext) == 0) already = true;
        }
        if (!already) dante_quest_device_ext.emplace_back(ext);
      }
      for (const std::string& ext : dante_quest_device_ext) enabled_extensions.push_back(ext.c_str());
      device_create_info.enabledExtensionCount = uint32_t(enabled_extensions.size());
      device_create_info.ppEnabledExtensionNames = enabled_extensions.data();
    }
  }
#endif
""",
    )
    insert_once(
        device,
        "      queue_family.queues[queue_index] = std::make_unique<Queue>(queue);\n    }\n  }\n",
        """
#if REX_PLATFORM_ANDROID
  // DANTE_QUEST_HOOK: bind the OpenXR session to the device the game just created.
  if (void* quest = dlopen("libdantequest.so", RTLD_NOW)) {
    auto bind = reinterpret_cast<void (*)(VkInstance, VkPhysicalDevice, VkDevice, uint32_t)>(
        dlsym(quest, "dante_quest_bind_device"));
    if (bind) {
      bind(vulkan_instance->instance(), physical_device, device->device_,
           device->queue_family_graphics_compute_);
    }
  }
#endif
""",
    )

    provider = sdk / "src/ui/vulkan/vulkan_provider.cpp"
    insert_once(
        provider,
        "#include <rex/ui/vulkan/provider.h>\n",
        """
#if defined(__ANDROID__)
#include <dlfcn.h>
// DANTE_QUEST_HOOK
#endif
""",
    )
    insert_once(
        provider,
        "  provider->vulkan_instance_->EnumeratePhysicalDevices(physical_devices);\n",
        """
#if REX_PLATFORM_ANDROID
  // DANTE_QUEST_HOOK: the session must use the physical device OpenXR selected.
  if (void* quest = dlopen("libdantequest.so", RTLD_NOW)) {
    auto choose = reinterpret_cast<VkPhysicalDevice (*)(VkInstance)>(
        dlsym(quest, "dante_quest_graphics_device"));
    if (choose) {
      VkPhysicalDevice chosen = choose(provider->vulkan_instance_->instance());
      if (chosen) {
        physical_devices.clear();
        physical_devices.push_back(chosen);
      }
    }
  }
#endif
""",
    )

    presenter = sdk / "src/ui/vulkan/vulkan_presenter.cpp"
    insert_once(
        presenter,
        "#include <rex/ui/vulkan/util.h>\n",
        """
#if defined(__ANDROID__)
#include <dlfcn.h>
// DANTE_QUEST_HOOK
#endif
""",
    )
    insert_once(
        presenter,
        """    // Incremented the reference count of the guest output image - safe to leave
    // the consumer critical section now as everything here either will be using
    // the new reference or is exclusively owned by main target painting (and
    // multiple threads can't paint the main target at the same time).
  }

  if (guest_output_image) {
""",
        """
#if REX_PLATFORM_ANDROID
    // DANTE_QUEST_HOOK: copy the 720p guest frame into the Quest compositor.
    if (guest_output_image) {
      if (void* quest = dlopen("libdantequest.so", RTLD_NOW)) {
        auto present = reinterpret_cast<void (*)(VkImage, uint32_t, uint32_t, uint32_t, uint32_t)>(
            dlsym(quest, "dante_quest_present_guest"));
        if (present) {
          const VkExtent2D extent = guest_output_image->extent();
          present(guest_output_image->image(), uint32_t(kGuestOutputFormat), extent.width, extent.height,
                  uint32_t(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL));
        }
      }
    }
#endif
""",
    )
    install = sdk / "cmake/rexglue_install.cmake"
    install_text = install.read_text()
    needle = "install(TARGETS rexglue\n"
    if MARKER not in install_text and needle in install_text:
        install.write_text(
            install_text.replace(
                needle,
                "# DANTE_QUEST_HOOK: Android builds the host CLI separately.\n"
                "if(NOT ANDROID)\n"
                "install(TARGETS rexglue\n",
                1,
            ).replace(
                "    CONFIGURATIONS Release\n)\n",
                "    CONFIGURATIONS Release\n)\nendif()\n",
                1,
            )
        )

    print(f"Quest runtime hooks applied to {sdk}")


if __name__ == "__main__":
    main()
