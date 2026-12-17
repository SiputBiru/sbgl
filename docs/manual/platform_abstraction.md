# Platform Abstraction Layer

SBgl separates the core API from operating-system window and input code through internal interfaces in `src/core/sbgl_platform.h` and `src/core/sbgl_input.h`. The platform layer owns native window handles, event polling, input translation, cursor behavior, and timing functions.

## Window-creation interface

The current internal interface reports a result and writes the window handle through an output pointer:

```c
sbgl_platform_Result sbgl_os_CreateWindow(
  struct SblArena* arena,
  sbgl_InputState* input,
  int width,
  int height,
  const char* title,
  sbgl_Window** outWindow
);
```

`sbgl_os_PollEvents` dispatches operating-system events and updates the input state associated with the window. The public API exposes platform-independent operations through `sbgl_Context`.

## Current platform source status

| Platform path | Source present | Current status |
| :--- | :--- | :--- |
| Linux Wayland | Yes | Window creation uses the current result-plus-output interface. Build and runtime behavior still depend on local Wayland and Vulkan dependencies. |
| Linux X11 | Yes | Window creation retains an older signature that conflicts with the current HAL declaration. Not a verified build target until reconciled and compiled. |
| Windows Win32 | Yes | Window creation retains an older signature that conflicts with the current HAL declaration. The input mapper also references `SBGL_SCANCODE_SCROLLLOCK`, which is absent from the public scancode enum. Not a verified build target until corrected and compiled. |
| macOS | Yes | Cocoa and `VK_EXT_metal_surface` paths are present. Window, triangle, input examples, and GPU tests have been exercised on an Apple M1 Pro with KosmicKrisp. Other configurations remain unverified. |

The Linux and Windows entries describe source inspection rather than runtime verification. CMake selects Wayland by default on non-Apple Unix systems and selects X11 when `SBGL_USE_WAYLAND=OFF`; the presence of a selection option does not establish that the selected source compiles.

## Window lifecycle

Applications poll `sbgl_WindowShouldClose(ctx)` in their main loop and call `sbgl_Shutdown(ctx)` after leaving it. Event polling is initiated by the frame lifecycle when `sbgl_BeginDrawing` or `sbgl_BeginCompute` starts a frame.

The platform implementation translates native key and pointer events into `sbgl_InputState`. Pressed-key state is cleared by `sbgl_EndDrawing`; applications using compute-started frames should account for the same frame lifecycle and inspect the actual event behavior of their platform backend.

## Native surface integration

The Vulkan backend creates surfaces for Wayland, Xlib, Win32, or macOS according to compile-time platform selection.

On Apple platforms the visible surface is created from a `CAMetalLayer` through the `VK_EXT_metal_surface` extension. The platform layer returns the layer as the native window handle, the backend requests that instance extension at instance creation, and surface creation passes the layer to `vkCreateMetalSurfaceEXT`. The `VK_MVK_macos_surface` extension is marked obsolete and is not used.

KosmicKrisp provides a conformant Vulkan 1.4 implementation built on Metal for Apple Silicon running macOS 26 or later, and is included in the Vulkan SDK for macOS. The backend currently requests a fixed set of Vulkan features and does not select devices based on a complete capability check. MoltenVK is not verified; its portability-enumeration and device-extension requirements are not implemented by the renderer.

The Cocoa layer reports drawable dimensions in pixels and returns zero dimensions while minimized. Swapchain recreation is deferred until a drawable is available. Application loops must still call `sbgl_EndDrawing` after a skipped or failed frame. Cocoa window operations must run on the main thread.

## References

- [Win32 API documentation](https://learn.microsoft.com/en-us/windows/win32/desktop-programming)
- [Wayland documentation](https://wayland.freedesktop.org/docs/html/)
- [X.Org documentation](https://www.x.org/wiki/Development/)
- [Vulkan window-system integration](https://docs.vulkan.org/spec/latest/chapters/VK_KHR_surface/wsi.html)
- [Metal surface extension](https://registry.khronos.org/vulkan/specs/latest/man/html/VkMetalSurfaceCreateInfoEXT.html)
