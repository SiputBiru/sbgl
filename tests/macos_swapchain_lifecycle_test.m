#include <sbgl.h>
#import <AppKit/AppKit.h>
#include <stdio.h>

static bool draw_frame(sbgl_Context* ctx) {
  sbgl_SetClearColor(ctx, 0.1f, 0.2f, 0.3f, 1.0f);
  sbgl_BeginDrawing(ctx);
  if (ctx->result != SBGL_SUCCESS) return false;
  sbgl_EndDrawing(ctx);
  return ctx->result == SBGL_SUCCESS;
}

int main(void) {
  @autoreleasepool {
    sbgl_InitResult result = sbgl_Init(320, 240, "SBgl swapchain lifecycle test");
    if (result.error != SBGL_SUCCESS || !result.ctx) return 1;
    sbgl_Context* ctx = result.ctx;
    NSWindow* window = nil;
    for (NSWindow* candidate in NSApp.windows) {
      if ([candidate.title isEqualToString:@"SBgl swapchain lifecycle test"]) {
        window = candidate;
        break;
      }
    }
    if (!window || !draw_frame(ctx)) {
      fprintf(stderr, "Initial window or frame failed\n");
      sbgl_Shutdown(ctx);
      return 1;
    }

    for (int cycle = 0; cycle < 3; ++cycle) {
      [window.delegate windowDidMiniaturize:
        [NSNotification notificationWithName:NSWindowDidMiniaturizeNotification object:window]];
      int width = -1, height = -1;
      sbgl_GetWindowSize(ctx, &width, &height);
      if (width != 0 || height != 0) {
        fprintf(stderr, "Minimized drawable must report zero size\n");
        sbgl_Shutdown(ctx);
        return 1;
      }
      for (int frame = 0; frame < 3; ++frame) {
        sbgl_BeginCompute(ctx);
        sbgl_DispatchCompute(ctx, 1, 1, 1);
        sbgl_EndCompute(ctx);
        sbgl_BeginDrawing(ctx);
        sbgl_Draw(ctx, 3, 0, 1);
        sbgl_EndDrawing(ctx);
        if (ctx->result != SBGL_SUCCESS) {
          fprintf(stderr, "Minimized frame failed\n");
          sbgl_Shutdown(ctx);
          return 1;
        }
      }
      [window setContentSize:NSMakeSize(320 + 30 * cycle, 240 + 20 * cycle)];
      [window.delegate windowDidDeminiaturize:
        [NSNotification notificationWithName:NSWindowDidDeminiaturizeNotification object:window]];
      if (!draw_frame(ctx) || !draw_frame(ctx)) {
        fprintf(stderr, "Frame after restore failed\n");
        sbgl_Shutdown(ctx);
        return 1;
      }
    }

    [window.delegate windowDidMiniaturize:
      [NSNotification notificationWithName:NSWindowDidMiniaturizeNotification object:window]];
    [window.delegate windowShouldClose:window];
    if (!sbgl_WindowShouldClose(ctx)) {
      fprintf(stderr, "Close while minimized failed\n");
      sbgl_Shutdown(ctx);
      return 1;
    }
    sbgl_Shutdown(ctx);
    return 0;
  }
}
