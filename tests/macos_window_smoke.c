#include <sbgl.h>
#include <stdio.h>

int main(void) {
  sbgl_InitResult result = sbgl_Init(640, 480, "SBgl macOS smoke test");
  if (result.error != SBGL_SUCCESS || !result.ctx) {
    fprintf(stderr, "Window initialization failed: %d\n", result.error);
    return 1;
  }

  sbgl_Context* ctx = result.ctx;
  int status = 0;
  for (int frame = 0; frame < 30 && !sbgl_WindowShouldClose(ctx); ++frame) {
    sbgl_SetClearColor(ctx, 0.1f, 0.2f, 0.3f, 1.0f);
    sbgl_BeginDrawing(ctx);
    if (ctx->result != SBGL_SUCCESS) {
      fprintf(stderr, "Frame initialization failed: %d\n", ctx->result);
      status = 1;
      break;
    }
    sbgl_EndDrawing(ctx);
    if (ctx->result != SBGL_SUCCESS) {
      fprintf(stderr, "Frame submission failed: %d\n", ctx->result);
      status = 1;
      break;
    }
  }

  sbgl_Shutdown(ctx);
  return status;
}
