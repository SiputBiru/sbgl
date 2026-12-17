#include "core/sbl_arena.h"
#include "platform/macos/macos_internal.h"
#include <stdio.h>

int main(void) {
  @autoreleasepool {
    SblArena arena;
    if (!sbl_arena_init(&arena, 4096)) return 1;
    sbgl_InputState input = { 0 };
    sbgl_Window* window = NULL;
    if (sbgl_os_CreateWindow(&arena, &input, 400, 300, "SBgl resize test", &window) !=
        SBGL_PLATFORM_SUCCESS) {
      sbl_arena_free(&arena);
      return 1;
    }

    [window->nativeWindow setContentSize:NSMakeSize(520, 360)];
    sbgl_os_PollEvents(window);

    NSSize viewSize = window->view.bounds.size;
    NSSize drawableSize = [window->view convertSizeToBacking:viewSize];
    CAMetalLayer* layer = (CAMetalLayer*)window->view.layer;
    int width = 0;
    int height = 0;
    sbgl_os_GetWindowSize(window, &width, &height);
    bool ok = viewSize.width == 520 && viewSize.height == 360 &&
              width == (int)drawableSize.width && height == (int)drawableSize.height &&
              layer.drawableSize.width == width && layer.drawableSize.height == height &&
              sbgl_os_WasWindowResized(window);
    if (!ok) {
      fprintf(stderr, "Resize mismatch: view %.0fx%.0f, drawable %.0fx%.0f, HAL %dx%d\n",
              viewSize.width, viewSize.height, layer.drawableSize.width,
              layer.drawableSize.height, width, height);
    }

    sbgl_os_DestroyWindow(window);
    sbl_arena_free(&arena);
    return ok ? 0 : 1;
  }
}
