#include "test_check.h"

/* Exercise the production backend with controlled Vulkan dispatch and no window. */
#define SBL_ARENA_IMPLEMENTATION
#include "backend/sbgl_backend_vulkan.c"

enum { HEAP_SIZE = 2048, HEAP_TYPE_INDEX = 1, BUFFER_SLOTS = 4 };

static VkMemoryRequirements bufferRequirements;
static VkBool32 requiresDedicated;
static VkResult bindResult;
static uint32_t creates, binds, destroys;
static VkDeviceSize boundOffset;
static uint32_t allocations, mappings, unmaps, frees;
static char staticBytes[HEAP_SIZE], managedBytes[HEAP_SIZE];

bool sbgl_os_WasWindowResized(sbgl_Window* window) {
  (void)window;
  return false;
}

void sbgl_os_GetWindowSize(sbgl_Window* window, int* width, int* height) {
  (void)window;
  *width = *height = 0;
}

void* sbgl_os_GetNativeWindowHandle(sbgl_Window* window) {
  (void)window;
  return NULL;
}

void* sbgl_os_GetNativeDisplayHandle(sbgl_Window* window) {
  (void)window;
  return NULL;
}

void* sbgl_os_GetNativeInstanceHandle(sbgl_Window* window) {
  (void)window;
  return NULL;
}

static VKAPI_ATTR VkResult VKAPI_CALL mock_create_buffer(
  VkDevice device, const VkBufferCreateInfo* info, const VkAllocationCallbacks* allocator, VkBuffer* buffer
) {
  (void)device; (void)allocator;
  TEST_CHECK(info->size > 0);
  *buffer = (VkBuffer)(uintptr_t)++creates;
  return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL mock_get_requirements(
  VkDevice device, const VkBufferMemoryRequirementsInfo2* info, VkMemoryRequirements2* requirements
) {
  (void)device;
  TEST_CHECK(info->buffer != VK_NULL_HANDLE);
  VkMemoryDedicatedRequirements* dedicated = requirements->pNext;
  TEST_CHECK(dedicated->sType == VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS);
  dedicated->requiresDedicatedAllocation = requiresDedicated;
  requirements->memoryRequirements = bufferRequirements;
}

static VKAPI_ATTR VkResult VKAPI_CALL mock_bind_buffer(
  VkDevice device, VkBuffer buffer, VkDeviceMemory memory, VkDeviceSize offset
) {
  (void)device; (void)buffer; (void)memory;
  binds++;
  boundOffset = offset;
  TEST_CHECK(offset % bufferRequirements.alignment == 0);
  TEST_CHECK(offset < HEAP_SIZE && bufferRequirements.size <= HEAP_SIZE - offset);
  return bindResult;
}

static VKAPI_ATTR void VKAPI_CALL mock_destroy_buffer(
  VkDevice device, VkBuffer buffer, const VkAllocationCallbacks* allocator
) {
  (void)device; (void)allocator;
  TEST_CHECK(buffer != VK_NULL_HANDLE);
  destroys++;
}

static void init_buffers(sbgl_GfxContext* ctx, SBGL_VulkanBuffer* buffers, bool* active) {
  *ctx = (sbgl_GfxContext){
    .vk = {
      .vkCreateBuffer = mock_create_buffer,
      .vkGetBufferMemoryRequirements2 = mock_get_requirements,
      .vkBindBufferMemory = mock_bind_buffer,
      .vkDestroyBuffer = mock_destroy_buffer,
    },
    .limits.maxBuffers = BUFFER_SLOTS,
    .buffers = buffers,
    .bufferActive = active,
    .staticHeap.allocation = { (VkDeviceMemory)(uintptr_t)1, staticBytes, HEAP_SIZE, HEAP_TYPE_INDEX },
    .managedHeap = {
      .allocation = { (VkDeviceMemory)(uintptr_t)2, managedBytes, HEAP_SIZE, HEAP_TYPE_INDEX },
      .ranges = { { .size = HEAP_SIZE } },
      .rangeCount = 1,
    },
  };
  bufferRequirements = (VkMemoryRequirements){ 256, 16, 1u << HEAP_TYPE_INDEX };
  bindResult = VK_SUCCESS;
  requiresDedicated = VK_FALSE;
  creates = binds = destroys = 0;
  memset(staticBytes, 0, sizeof(staticBytes));
  memset(managedBytes, 0, sizeof(managedBytes));
}

static void test_bind_failure_and_retry(sbgl_BufferUsage usage, char* bytes) {
  sbgl_GfxContext ctx;
  SBGL_VulkanBuffer buffers[BUFFER_SLOTS] = { 0 };
  bool active[BUFFER_SLOTS] = { 0 };
  init_buffers(&ctx, buffers, active);

  sbgl_Buffer first = sbgl_gfx_CreateBuffer(&ctx, usage, 1, "x");
  TEST_CHECK(first != SBGL_INVALID_HANDLE);
  TEST_CHECK(boundOffset == 0 && bytes[0] == 'x');

  bufferRequirements = (VkMemoryRequirements){ 1024, 1024, 1u << HEAP_TYPE_INDEX };
  bindResult = VK_ERROR_OUT_OF_DEVICE_MEMORY;
  for (uint32_t attempt = 1; attempt <= 2; attempt++) {
    sbgl_Buffer failed = sbgl_gfx_CreateBuffer(&ctx, usage, 1, "y");
    TEST_CHECK(failed == SBGL_INVALID_HANDLE);
    TEST_CHECK(sbgl_gfx_GetLastBufferResult(&ctx) == SBGL_ERROR_OUT_OF_MEMORY);
    TEST_CHECK(sbgl_gfx_GetLastVkResult(&ctx) == VK_ERROR_OUT_OF_DEVICE_MEMORY);
    TEST_CHECK(boundOffset == 1024 && bytes[1024] == 0);
    TEST_CHECK(active[0] && !active[1] && bytes[0] == 'x');
    TEST_CHECK(destroys == attempt);
  }

  bindResult = VK_SUCCESS;
  sbgl_Buffer second = sbgl_gfx_CreateBuffer(&ctx, usage, 1, "z");
  TEST_CHECK(second == 2 && boundOffset == 1024 && bytes[1024] == 'z');
  TEST_CHECK(sbgl_gfx_GetLastBufferResult(&ctx) == SBGL_SUCCESS);
  TEST_CHECK(sbgl_gfx_GetLastVkResult(&ctx) == VK_SUCCESS);

  if (usage == SBGL_BUFFER_USAGE_STORAGE) {
    /* The alignment gap remains available to a smaller allocation. */
    bufferRequirements = (VkMemoryRequirements){ 768, 256, 1u << HEAP_TYPE_INDEX };
    sbgl_Buffer third = sbgl_gfx_CreateBuffer(&ctx, usage, 1, NULL);
    TEST_CHECK(third != SBGL_INVALID_HANDLE && boundOffset == 256);
    sbgl_gfx_DestroyBuffer(&ctx, third);
    sbgl_gfx_DestroyBuffer(&ctx, first);
    sbgl_gfx_DestroyBuffer(&ctx, second);
    TEST_CHECK(ctx.managedHeap.rangeCount == 1);
    TEST_CHECK(ctx.managedHeap.ranges[0].size == HEAP_SIZE && !ctx.managedHeap.ranges[0].used);
  }
}

static void test_rejected_requests(void) {
  sbgl_GfxContext ctx;
  SBGL_VulkanBuffer buffers[BUFFER_SLOTS] = { 0 };
  bool active[BUFFER_SLOTS] = { 0 };
  init_buffers(&ctx, buffers, active);
  sbgl_BufferUsage usage = SBGL_BUFFER_USAGE_STORAGE;

  TEST_CHECK(sbgl_gfx_CreateBuffer(&ctx, usage, 0, NULL) == SBGL_INVALID_HANDLE);
  TEST_CHECK(sbgl_gfx_GetLastBufferResult(&ctx) == SBGL_ERROR_INVALID_ARGUMENT && creates == 0);
  TEST_CHECK(sbgl_gfx_CreateBuffer(&ctx, usage, SIZE_MAX, NULL) == SBGL_INVALID_HANDLE);
  TEST_CHECK(sbgl_gfx_GetLastBufferResult(&ctx) == SBGL_ERROR_OUT_OF_MEMORY && creates == 0);
  bufferRequirements.memoryTypeBits = 1u;
  TEST_CHECK(sbgl_gfx_CreateBuffer(&ctx, usage, 1, NULL) == SBGL_INVALID_HANDLE);
  bufferRequirements.memoryTypeBits = 1u << HEAP_TYPE_INDEX;
  requiresDedicated = VK_TRUE;
  TEST_CHECK(sbgl_gfx_CreateBuffer(&ctx, usage, 1, NULL) == SBGL_INVALID_HANDLE);
  requiresDedicated = VK_FALSE;
  bufferRequirements.size = UINT64_MAX;
  TEST_CHECK(sbgl_gfx_CreateBuffer(&ctx, usage, 1, NULL) == SBGL_INVALID_HANDLE);
  TEST_CHECK(binds == 0 && destroys == 3 && !active[0]);
  TEST_CHECK(ctx.managedHeap.rangeCount == 1 && ctx.managedHeap.ranges[0].size == HEAP_SIZE);

  bufferRequirements.size = 1;
  ctx.managedHeap.rangeCount = SBGL_MANAGED_RANGE_CAPACITY;
  for (uint32_t i = 0; i < SBGL_MANAGED_RANGE_CAPACITY; i++) {
    ctx.managedHeap.ranges[i] = (sbgl_GfxMemoryRange){ .offset = 2 * i, .size = 2, .used = true };
  }
  ctx.managedHeap.ranges[0].used = false;
  TEST_CHECK(sbgl_gfx_CreateBuffer(&ctx, usage, 1, NULL) == SBGL_INVALID_HANDLE);
  TEST_CHECK(binds == 0 && ctx.managedHeap.rangeCount == SBGL_MANAGED_RANGE_CAPACITY);
  bufferRequirements.size = 2;
  TEST_CHECK(sbgl_gfx_CreateBuffer(&ctx, usage, 1, NULL) == 1);
  TEST_CHECK(binds == 1 && boundOffset == 0);
}

static VKAPI_ATTR void VKAPI_CALL mock_memory_properties(
  VkPhysicalDevice device, VkPhysicalDeviceMemoryProperties* properties
) {
  (void)device;
  *properties = (VkPhysicalDeviceMemoryProperties){ .memoryTypeCount = HEAP_TYPE_INDEX + 1 };
  properties->memoryTypes[HEAP_TYPE_INDEX].propertyFlags =
    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
}

static VKAPI_ATTR VkResult VKAPI_CALL mock_allocate(
  VkDevice device, const VkMemoryAllocateInfo* info, const VkAllocationCallbacks* allocator,
  VkDeviceMemory* memory
) {
  (void)device; (void)allocator;
  TEST_CHECK(info->memoryTypeIndex == HEAP_TYPE_INDEX);
  *memory = (VkDeviceMemory)(uintptr_t)++allocations;
  return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL mock_map(
  VkDevice device, VkDeviceMemory memory, VkDeviceSize offset, VkDeviceSize size,
  VkMemoryMapFlags flags, void** data
) {
  (void)device; (void)memory; (void)offset; (void)size; (void)flags;
  if (++mappings == 2)
    return VK_ERROR_MEMORY_MAP_FAILED;
  *data = staticBytes;
  return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL mock_unmap(VkDevice device, VkDeviceMemory memory) {
  (void)device;
  TEST_CHECK(memory == (VkDeviceMemory)(uintptr_t)1);
  unmaps++;
}

static VKAPI_ATTR void VKAPI_CALL mock_free(
  VkDevice device, VkDeviceMemory memory, const VkAllocationCallbacks* allocator
) {
  (void)device; (void)allocator;
  TEST_CHECK(memory == (VkDeviceMemory)(uintptr_t)(2 - frees));
  frees++;
}

static void test_heap_map_failure(void) {
  sbgl_GfxContext ctx = {
    .vk = {
      .vkAllocateMemory = mock_allocate,
      .vkMapMemory = mock_map,
      .vkUnmapMemory = mock_unmap,
      .vkFreeMemory = mock_free,
    },
  };
  vkGetPhysicalDeviceMemoryProperties = mock_memory_properties;
  TEST_CHECK(!create_heaps(&ctx));
  TEST_CHECK(sbgl_gfx_GetLastVkResult(&ctx) == VK_ERROR_MEMORY_MAP_FAILED);
  TEST_CHECK(ctx.dynamicHeap.allocation.mapped == NULL && allocations == 2);
  destroy_heaps(&ctx);
  destroy_heaps(&ctx);
  TEST_CHECK(frees == 2 && unmaps == 1);
}

static uint64_t mockTimestamps[SBGL_TIMESTAMP_QUERIES_PER_FRAME];
static VkResult mockQueryResult;

static VKAPI_ATTR VkResult VKAPI_CALL mock_query_results(
  VkDevice device, VkQueryPool pool, uint32_t first, uint32_t count, size_t size,
  void* data, VkDeviceSize stride, VkQueryResultFlags flags
) {
  (void)device; (void)pool;
  TEST_CHECK(first == SBGL_TIMESTAMP_QUERIES_PER_FRAME);
  TEST_CHECK(count == SBGL_TIMESTAMP_QUERIES_PER_FRAME && size == sizeof(mockTimestamps));
  TEST_CHECK(stride == sizeof(uint64_t) && flags == VK_QUERY_RESULT_64_BIT);
  memcpy(data, mockTimestamps, sizeof(mockTimestamps));
  return mockQueryResult;
}

static void test_timestamp_results(void) {
  sbgl_GfxContext ctx = { .vk.vkGetQueryPoolResults = mock_query_results,
                          .timestampsSupported = true, .timestampValidBits = 4,
                          .timestampPeriod = 1000000.0f };
  sbgl_GfxProfileTimings result;
  uint64_t values[] = { 14, 3, 5, 8, 10, 10 };
  memcpy(mockTimestamps, values, sizeof(values));
  mockQueryResult = VK_SUCCESS;
  TEST_CHECK(sbgl_gfx_ProfileRead(&ctx, 1, &result));
  TEST_CHECK(result.render_valid && result.render_ms == 5.0);
  TEST_CHECK(result.generation_valid && result.generation_ms == 3.0);
  TEST_CHECK(!result.cull_valid);
  mockTimestamps[0] = 0;
  TEST_CHECK(sbgl_gfx_ProfileRead(&ctx, 1, &result) && !result.render_valid);
  mockTimestamps[0] = 0x1f;
  mockTimestamps[1] = 0x2f;
  TEST_CHECK(sbgl_gfx_ProfileRead(&ctx, 1, &result) && !result.render_valid);
  mockQueryResult = VK_NOT_READY;
  TEST_CHECK(!sbgl_gfx_ProfileRead(&ctx, 1, &result));
  ctx.timestampsSupported = false;
  TEST_CHECK(!sbgl_gfx_ProfileRead(&ctx, 1, &result));
  ctx.timestampsSupported = true;
  mockQueryResult = VK_SUCCESS;
  TEST_CHECK(!sbgl_gfx_ProfileRead(&ctx, SBGL_MAX_FRAMES_IN_FLIGHT, &result));
  ctx.timestampValidBits = 64;
  mockTimestamps[0] = UINT64_MAX - 2;
  mockTimestamps[1] = 4;
  TEST_CHECK(sbgl_gfx_ProfileRead(&ctx, 1, &result) && result.render_ms == 7.0);
}

int main(void) {
  test_bind_failure_and_retry(SBGL_BUFFER_USAGE_STORAGE, managedBytes);
  test_bind_failure_and_retry(SBGL_BUFFER_USAGE_VERTEX, staticBytes);
  test_rejected_requests();
  test_heap_map_failure();
  test_timestamp_results();
  return 0;
}
