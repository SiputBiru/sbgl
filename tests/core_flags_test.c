#include "test_check.h"
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>

#include "sbgl.h"
#include "sbgl_types.h"
#include "core/sbl_arena.h"
#include "core/sbgl_platform.h"
#include "backend/sbgl_graphics_hal.h"
#include "core/sbgl_internal_log.h"

/* Mock implementations for platform HAL. */

sbgl_platform_Result sbgl_os_CreateWindow(struct SblArena* arena, sbgl_InputState* input, int w, int h, const char* title, sbgl_Window** outWindow) {
    (void)arena; (void)input; (void)w; (void)h; (void)title;
    (void)outWindow;
    *outWindow = (sbgl_Window*)0x1;
    return SBGL_PLATFORM_SUCCESS;
}

void sbgl_os_DestroyWindow(sbgl_Window* window) {
    (void)window;
}

bool sbgl_os_WindowShouldClose(sbgl_Window* window) {
    (void)window;
    return false;
}

void sbgl_os_GetWindowSize(sbgl_Window* window, int* w, int* h) {
    (void)window;
    if (w) *w = 800;
    if (h) *h = 600;
}

void sbgl_os_PollEvents(sbgl_Window* window) {
    (void)window;
}

uint64_t sbgl_os_GetPerfCount(sbgl_Window* window) {
    (void)window;
    return 0;
}

uint64_t sbgl_os_GetPerfFreq(sbgl_Window* window) {
    (void)window;
    return 1000000;
}

bool sbgl_os_IsWindowFocused(sbgl_Window* window) {
    (void)window;
    return true;
}

void sbgl_os_SetCursorVisible(sbgl_Window* window, bool visible) {
    (void)window; (void)visible;
}

void sbgl_os_SetCursorLocked(sbgl_Window* window, bool locked) {
    (void)window; (void)locked;
}

/* Mock implementations for graphics HAL. */

static sbgl_GfxFrameResult mockFrameResult = SBGL_GFX_FRAME_READY;
static int mockRecordedCommands;
static int mockFrameEnds;
static sbgl_Result mockBufferResult = SBGL_SUCCESS;

void* sbgl_gfx_MapBuffer(sbgl_GfxContext* ctx, sbgl_Buffer buffer) {
    (void)ctx; (void)buffer;
    return NULL;
}

void sbgl_gfx_UnmapBuffer(sbgl_GfxContext* ctx, sbgl_Buffer buffer) {
    (void)ctx; (void)buffer;
}

sbgl_ComputePipeline sbgl_gfx_CreateComputePipeline(sbgl_GfxContext* ctx, sbgl_Shader shader) {
    (void)ctx; (void)shader;
    return (sbgl_ComputePipeline)0x1;
}

void sbgl_gfx_DestroyComputePipeline(sbgl_GfxContext* ctx, sbgl_ComputePipeline pipeline) {
    (void)ctx; (void)pipeline;
}

void sbgl_gfx_BindComputePipeline(sbgl_GfxContext* ctx, sbgl_ComputePipeline pipeline) {
    (void)ctx; (void)pipeline;
    if (pipeline != SBGL_INVALID_HANDLE) mockRecordedCommands++;
}

void sbgl_gfx_DispatchCompute(sbgl_GfxContext* ctx, uint32_t x, uint32_t y, uint32_t z) {
    (void)ctx; (void)x; (void)y; (void)z;
    mockRecordedCommands++;
}

void sbgl_gfx_MemoryBarrier(sbgl_GfxContext* ctx, sbgl_BarrierType type) {
    (void)ctx; (void)type;
    mockRecordedCommands++;
}

sbgl_GfxContext* sbgl_gfx_Init(sbgl_Window* window, struct SblArena* arena, const sbgl_ResourceLimits* limits, bool enableValidation) {
    (void)window; (void)arena; (void)limits; (void)enableValidation;
    return (sbgl_GfxContext*)0x1;
}

void sbgl_gfx_Shutdown(sbgl_GfxContext* gfx) {
    (void)gfx;
}

sbgl_GfxFrameResult sbgl_gfx_BeginFrame(sbgl_GfxContext* gfx) {
    (void)gfx;
    return mockFrameResult;
}

bool sbgl_gfx_EndFrame(sbgl_GfxContext* gfx) {
    (void)gfx;
    mockFrameEnds++;
    return true;
}

void sbgl_gfx_BeginRenderPass(sbgl_GfxContext* ctx, float r, float g, float b, float a) {
    (void)ctx; (void)r; (void)g; (void)b; (void)a;
    mockRecordedCommands++;
}

void sbgl_gfx_EndRenderPass(sbgl_GfxContext* ctx) {
    (void)ctx;
}

void sbgl_gfx_DeviceWaitIdle(sbgl_GfxContext* gfx) {
    (void)gfx;
}

float sbgl_gfx_GetGpuTime(sbgl_GfxContext* gfx) {
    (void)gfx;
    return 0.5f;
}

int32_t sbgl_gfx_GetLastVkResult(sbgl_GfxContext* ctx) {
    (void)ctx;
    return 0;
}

sbgl_Result sbgl_gfx_GetLastBufferResult(sbgl_GfxContext* ctx) {
    (void)ctx;
    return mockBufferResult;
}

sbgl_Buffer sbgl_gfx_CreateBuffer(sbgl_GfxContext* ctx, sbgl_BufferUsage usage, size_t size, const void* data) {
    (void)ctx; (void)usage; (void)size; (void)data;
    return mockBufferResult == SBGL_SUCCESS ? (sbgl_Buffer)1 : SBGL_INVALID_HANDLE;
}

void sbgl_gfx_DestroyBuffer(sbgl_GfxContext* ctx, sbgl_Buffer buffer) {
    (void)ctx; (void)buffer;
}

void sbgl_gfx_FillBuffer(sbgl_GfxContext* ctx, sbgl_Buffer buffer, size_t offset, size_t size, uint32_t value) {
    (void)ctx; (void)buffer; (void)offset; (void)size; (void)value;
    mockRecordedCommands++;
}

uint32_t sbgl_gfx_GetFrameIndex(sbgl_GfxContext* ctx) {
    (void)ctx;
    return 0;
}

sbgl_Shader sbgl_gfx_LoadShader(sbgl_GfxContext* ctx, sbgl_ShaderStage stage, const uint32_t* bytecode, size_t size) {
    (void)ctx; (void)stage; (void)bytecode; (void)size;
    return (sbgl_Shader)1;
}

void sbgl_gfx_DestroyShader(sbgl_GfxContext* ctx, sbgl_Shader shader) {
    (void)ctx; (void)shader;
}

sbgl_Pipeline sbgl_gfx_CreatePipeline(sbgl_GfxContext* ctx, const sbgl_PipelineConfig* config) {
    (void)ctx; (void)config;
    return (sbgl_Pipeline)1;
}

void sbgl_gfx_DestroyPipeline(sbgl_GfxContext* ctx, sbgl_Pipeline pipeline) {
    (void)ctx; (void)pipeline;
}

void sbgl_gfx_BindPipeline(sbgl_GfxContext* ctx, sbgl_Pipeline pipeline) {
    (void)ctx; (void)pipeline;
    if (pipeline != SBGL_INVALID_HANDLE) mockRecordedCommands++;
}

void sbgl_gfx_BindBuffer(sbgl_GfxContext* ctx, sbgl_Buffer buffer, sbgl_BufferUsage usage) {
    (void)ctx; (void)buffer; (void)usage;
    mockRecordedCommands++;
}

void sbgl_gfx_Draw(sbgl_GfxContext* ctx, uint32_t vertexCount, uint32_t firstVertex, uint32_t instanceCount) {
    (void)ctx; (void)vertexCount; (void)firstVertex; (void)instanceCount;
    mockRecordedCommands++;
}

void sbgl_gfx_DrawIndexed(sbgl_GfxContext* ctx, uint32_t indexCount, uint32_t firstIndex, int32_t vertexOffset, uint32_t instanceCount) {
    (void)ctx; (void)indexCount; (void)firstIndex; (void)vertexOffset; (void)instanceCount;
    mockRecordedCommands++;
}

void sbgl_gfx_DrawIndirect(
	sbgl_GfxContext* ctx,
	sbgl_Buffer buffer,
	size_t offset,
	uint32_t drawCount
) {
	(void)ctx;
	(void)buffer;
	(void)offset;
	(void)drawCount;
	mockRecordedCommands++;
}

sbgl_GfxTransientAllocation
sbgl_gfx_AllocateTransient(sbgl_GfxContext* ctx, size_t size, uint32_t alignment) {
	(void)ctx;
	(void)alignment;
	sbgl_GfxTransientAllocation alloc = { .buffer = (sbgl_Buffer)1,
										  .offset = 0,
										  .size = (uint32_t)size,
										  .mapped = malloc(size),
										  .deviceAddress = 0x2000 };
	return alloc;
}

uint64_t sbgl_gfx_GetBufferDeviceAddress(sbgl_GfxContext* ctx, sbgl_Buffer buffer) {
    (void)ctx; (void)buffer;
    return 0x1000;
}

void sbgl_gfx_DestroyBufferDeferred(sbgl_GfxContext* ctx, sbgl_Buffer buffer) {
    (void)ctx; (void)buffer;
}

void sbgl_gfx_PushConstants(sbgl_GfxContext* ctx, size_t size, const void* data) {
    (void)ctx; (void)size; (void)data;
    mockRecordedCommands++;
}

/* Internal logging mock. */
void sbgl_internal_log_impl(sbgl_LogLevel level, sbgl_LogCategory category, const char* file, int line, const char* function, const char* message) {
    (void)level; (void)category; (void)file; (void)line; (void)function; (void)message;
}

/* We include sort and batcher here instead of mocking them. */
#include "sbgl_sort.c"
#include "sbgl_batcher.c"

/* Include the implementation to test internal state. */
#define SBL_ARENA_IMPLEMENTATION
#include "sbgl_core.c"

static void test_flags_refactor(void) {
    printf("Testing flags refactor...\n");
    
    sbgl_InitResult res = sbgl_Init(800, 600, "Test");
    TEST_CHECK(res.error == SBGL_SUCCESS);
    sbgl_Context* ctx = res.ctx;
    sbgl_InternalContext* inner = (sbgl_InternalContext*)ctx->inner;

    /* Testing initial state */
    if (inner->state.isIdle != 1 || inner->state.isDrawing != 0) {
        printf("Initial state mismatch\n");
        TEST_CHECK(0);
    }
    
    sbgl_BeginDrawing(ctx);
    if (inner->state.isDrawing != 1) {
        printf("Drawing state mismatch after BeginDrawing\n");
        TEST_CHECK(0);
    }
    
    sbgl_EndDrawing(ctx);
    if (inner->state.isDrawing != 0 || inner->state.isIdle != 0) {
        printf("State mismatch after EndDrawing\n");
        TEST_CHECK(0);
    }
    
    sbgl_DeviceWaitIdle(ctx);
    TEST_CHECK(inner->state.isIdle == 1);

    sbgl_Shutdown(ctx);
    printf("PASS: test_flags_refactor\n");
}

static void test_unavailable_frame(void) {
    sbgl_InitResult res = sbgl_Init(800, 600, "Skipped frame test");
    TEST_CHECK(res.error == SBGL_SUCCESS);
    sbgl_Context* ctx = res.ctx;
    sbgl_InternalContext* inner = (sbgl_InternalContext*)ctx->inner;
    mockRecordedCommands = 0;
    mockFrameEnds = 0;
    mockFrameResult = SBGL_GFX_FRAME_SKIPPED;

    sbgl_BeginCompute(ctx);
    TEST_CHECK(ctx->result == SBGL_SUCCESS && inner->state.frameUnavailable);
    sbgl_BindComputePipeline(ctx, 1);
    sbgl_FillBuffer(ctx, 1, 0, 4, 0);
    sbgl_DispatchCompute(ctx, 1, 1, 1);
    sbgl_MemoryBarrier(ctx, SBGL_BARRIER_COMPUTE_TO_COMPUTE);
    sbgl_EndCompute(ctx);
    sbgl_BeginDrawing(ctx);
    sbgl_BindPipeline(ctx, 1);
    sbgl_BindBuffer(ctx, 1, SBGL_BUFFER_USAGE_VERTEX);
    sbgl_PushConstants(ctx, 0, NULL);
    sbgl_Draw(ctx, 3, 0, 1);
    sbgl_DrawIndexed(ctx, 3, 0, 0, 1);
    sbgl_DrawIndirect(ctx, 1, 0, 1);
    sbgl_EndDrawing(ctx);
    TEST_CHECK(!inner->state.frameUnavailable);
    TEST_CHECK(mockRecordedCommands == 0 && mockFrameEnds == 0);

    mockFrameResult = SBGL_GFX_FRAME_ERROR;
    sbgl_BeginDrawing(ctx);
    TEST_CHECK(ctx->result == SBGL_ERROR_SWAPCHAIN_FAILED);
    sbgl_SetClearColor(ctx, 0, 0, 0, 1);
    sbgl_Draw(ctx, 3, 0, 1);
    sbgl_EndDrawing(ctx);
    TEST_CHECK(ctx->result == SBGL_ERROR_SWAPCHAIN_FAILED);
    TEST_CHECK(mockRecordedCommands == 0 && mockFrameEnds == 0);

    mockFrameResult = SBGL_GFX_FRAME_READY;
    sbgl_BeginDrawing(ctx);
    sbgl_Draw(ctx, 3, 0, 1);
    sbgl_EndDrawing(ctx);
    TEST_CHECK(ctx->result == SBGL_SUCCESS);
    TEST_CHECK(mockRecordedCommands == 2 && mockFrameEnds == 1);
    sbgl_Shutdown(ctx);
}

int main(void) {
    test_flags_refactor();
    test_unavailable_frame();

    sbgl_InitResult init = sbgl_Init(800, 600, "Buffer status test");
    TEST_CHECK(init.error == SBGL_SUCCESS);
    mockBufferResult = SBGL_ERROR_OUT_OF_MEMORY;
    TEST_CHECK(sbgl_CreateBuffer(init.ctx, SBGL_BUFFER_USAGE_VERTEX, 1, NULL) == SBGL_INVALID_HANDLE);
    TEST_CHECK(sbgl_GetResult(init.ctx) == SBGL_ERROR_OUT_OF_MEMORY);
    mockBufferResult = SBGL_SUCCESS;
    TEST_CHECK(sbgl_CreateBuffer(init.ctx, SBGL_BUFFER_USAGE_VERTEX, 1, NULL) != SBGL_INVALID_HANDLE);
    TEST_CHECK(sbgl_GetResult(init.ctx) == SBGL_SUCCESS);
    sbgl_Shutdown(init.ctx);
    return 0;
}
