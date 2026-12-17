#define VK_NO_PROTOTYPES
#include <volk.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool has_extension(VkPhysicalDevice device, const char* name) {
  uint32_t count = 0;
  if (vkEnumerateDeviceExtensionProperties(device, NULL, &count, NULL) != VK_SUCCESS) return false;
  VkExtensionProperties* properties = calloc(count, sizeof(*properties));
  if (!properties) return false;
  bool found = false;
  if (vkEnumerateDeviceExtensionProperties(device, NULL, &count, properties) == VK_SUCCESS) {
    for (uint32_t i = 0; i < count; ++i) {
      if (strcmp(properties[i].extensionName, name) == 0) {
        found = true;
        break;
      }
    }
  }
  free(properties);
  return found;
}

int main(void) {
  VkResult result = volkInitialize();
  if (result != VK_SUCCESS) {
    fprintf(stderr, "Vulkan loader initialization failed: %d\n", result);
    return 1;
  }

  uint32_t loaderVersion = VK_API_VERSION_1_0;
  if (vkEnumerateInstanceVersion) vkEnumerateInstanceVersion(&loaderVersion);
  printf("Loader Vulkan API: %u.%u.%u\n", VK_API_VERSION_MAJOR(loaderVersion),
         VK_API_VERSION_MINOR(loaderVersion), VK_API_VERSION_PATCH(loaderVersion));

  uint32_t extensionCount = 0;
  vkEnumerateInstanceExtensionProperties(NULL, &extensionCount, NULL);
  VkExtensionProperties* extensions = calloc(extensionCount, sizeof(*extensions));
  if (!extensions || vkEnumerateInstanceExtensionProperties(NULL, &extensionCount, extensions) != VK_SUCCESS) {
    fprintf(stderr, "Could not enumerate Vulkan instance extensions\n");
    free(extensions);
    return 1;
  }
  bool hasSurface = false;
  bool hasMetalSurface = false;
  bool portabilityEnumeration = false;
  for (uint32_t i = 0; i < extensionCount; ++i) {
    if (strcmp(extensions[i].extensionName, VK_KHR_SURFACE_EXTENSION_NAME) == 0) hasSurface = true;
    if (strcmp(extensions[i].extensionName, VK_EXT_METAL_SURFACE_EXTENSION_NAME) == 0) hasMetalSurface = true;
    if (strcmp(extensions[i].extensionName, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME) == 0) portabilityEnumeration = true;
  }
  free(extensions);
  printf("VK_KHR_surface: %s\n", hasSurface ? "yes" : "no");
  printf("VK_EXT_metal_surface: %s\n", hasMetalSurface ? "yes" : "no");
  printf("VK_KHR_portability_enumeration: %s\n", portabilityEnumeration ? "yes" : "no");

  VkInstanceCreateInfo instanceInfo = {
    .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
    .pApplicationInfo = &(VkApplicationInfo){
      .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
      .pApplicationName = "SBgl Vulkan Capability Probe",
      .apiVersion = VK_API_VERSION_1_3,
    },
  };
  const char* instanceExtensions[2];
  if (!hasSurface || !hasMetalSurface) {
    fprintf(stderr, "Required surface extensions are unavailable\n");
    return 2;
  }
  instanceExtensions[0] = VK_KHR_SURFACE_EXTENSION_NAME;
  instanceExtensions[1] = VK_EXT_METAL_SURFACE_EXTENSION_NAME;
  instanceInfo.enabledExtensionCount = 2;
  instanceInfo.ppEnabledExtensionNames = instanceExtensions;
  if (portabilityEnumeration) instanceInfo.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;

  VkInstance instance = VK_NULL_HANDLE;
  result = vkCreateInstance(&instanceInfo, NULL, &instance);
  if (result != VK_SUCCESS) {
    fprintf(stderr, "Vulkan instance creation failed: %d\n", result);
    return 1;
  }
  volkLoadInstance(instance);

  uint32_t deviceCount = 0;
  result = vkEnumeratePhysicalDevices(instance, &deviceCount, NULL);
  if (result != VK_SUCCESS || deviceCount == 0) {
    fprintf(stderr, "No Vulkan physical devices found (result %d)\n", result);
    vkDestroyInstance(instance, NULL);
    return 2;
  }
  VkPhysicalDevice* devices = calloc(deviceCount, sizeof(*devices));
  if (!devices || vkEnumeratePhysicalDevices(instance, &deviceCount, devices) != VK_SUCCESS) {
    free(devices);
    vkDestroyInstance(instance, NULL);
    return 1;
  }

  bool anySuitable = false;
  for (uint32_t i = 0; i < deviceCount; ++i) {
    VkPhysicalDeviceProperties properties;
    vkGetPhysicalDeviceProperties(devices[i], &properties);
    VkPhysicalDeviceVulkan11Features features11 = {
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES,
    };
    VkPhysicalDeviceVulkan12Features features12 = {
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
      .pNext = &features11,
    };
    VkPhysicalDeviceDynamicRenderingFeatures dynamicRendering = {
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES,
      .pNext = &features12,
    };
    VkPhysicalDeviceFeatures2 features = {
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
      .pNext = &dynamicRendering,
    };
    vkGetPhysicalDeviceFeatures2(devices[i], &features);
    printf("\nDevice: %s\n", properties.deviceName);
    printf("API: %u.%u.%u\n", VK_API_VERSION_MAJOR(properties.apiVersion),
           VK_API_VERSION_MINOR(properties.apiVersion), VK_API_VERSION_PATCH(properties.apiVersion));
    printf("multiDrawIndirect: %s\n", features.features.multiDrawIndirect ? "yes" : "no");
    printf("shaderInt64: %s\n", features.features.shaderInt64 ? "yes" : "no");
    printf("drawIndirectFirstInstance: %s\n", features.features.drawIndirectFirstInstance ? "yes" : "no");
    printf("shaderDrawParameters: %s\n", features11.shaderDrawParameters ? "yes" : "no");
    printf("bufferDeviceAddress: %s\n", features12.bufferDeviceAddress ? "yes" : "no");
    printf("hostQueryReset: %s\n", features12.hostQueryReset ? "yes" : "no");
    printf("dynamicRendering: %s\n", dynamicRendering.dynamicRendering ? "yes" : "no");
    printf("swapchain extension: %s\n",
           has_extension(devices[i], VK_KHR_SWAPCHAIN_EXTENSION_NAME) ? "yes" : "no");
    printf("timestamp period: %.3f ns\n", properties.limits.timestampPeriod);
    printf("minimum storage-buffer offset alignment: %llu\n",
           (unsigned long long)properties.limits.minStorageBufferOffsetAlignment);

    uint32_t queueCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &queueCount, NULL);
    VkQueueFamilyProperties* queues = calloc(queueCount, sizeof(*queues));
    if (queues) {
      vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &queueCount, queues);
      for (uint32_t q = 0; q < queueCount; ++q) {
        printf("queue family %u timestamp valid bits: %u\n", q, queues[q].timestampValidBits);
      }
      free(queues);
    }

    VkPhysicalDeviceMemoryProperties memory;
    vkGetPhysicalDeviceMemoryProperties(devices[i], &memory);
    printf("memory heaps: %u; memory types: %u\n", memory.memoryHeapCount, memory.memoryTypeCount);
    for (uint32_t m = 0; m < memory.memoryHeapCount; ++m) {
      printf("heap %u size: %llu MiB, flags: 0x%x\n", m,
             (unsigned long long)(memory.memoryHeaps[m].size / (1024 * 1024)),
             memory.memoryHeaps[m].flags);
    }

    bool suitable = features.features.multiDrawIndirect && features.features.shaderInt64 &&
                    features.features.drawIndirectFirstInstance && features11.shaderDrawParameters &&
                    features12.bufferDeviceAddress && features12.hostQueryReset &&
                    dynamicRendering.dynamicRendering &&
                    has_extension(devices[i], VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    anySuitable |= suitable;
    printf("renderer-required features on this device: %s\n", suitable ? "available" : "missing");
    VkPhysicalDevicePortabilitySubsetFeaturesKHR portability = {
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PORTABILITY_SUBSET_FEATURES_KHR,
    };
    if (has_extension(devices[i], VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME)) {
      VkPhysicalDeviceFeatures2 portabilityFeatures = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
        .pNext = &portability,
      };
      vkGetPhysicalDeviceFeatures2(devices[i], &portabilityFeatures);
      printf("portability subset: yes (events: %s, triangleFans: %s)\n",
             portability.events ? "yes" : "no", portability.triangleFans ? "yes" : "no");
    } else {
      printf("portability subset: no\n");
    }
  }
  free(devices);
  vkDestroyInstance(instance, NULL);
  printf("\nRenderer-required feature set: %s\n", anySuitable ? "available" : "not available on any enumerated device");
  return anySuitable ? 0 : 3;
}
