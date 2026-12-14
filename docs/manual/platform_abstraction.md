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

| Platform path | Source present | Current status from source inspection |
| :--- | :--- | :--- |
| Linux Wayland | Yes | Window creation uses the current result-plus-output interface. Build and runtime behavior still depend on local Wayland and Vulkan dependencies. |
| Linux X11 | Yes | Window creation retains an older signature that conflicts with the current HAL declaration. Not a verified build target until reconciled and compiled. |
| Windows Win32 | Yes | Window creation retains an older signature that conflicts with the current HAL declaration. The input mapper also references `SBGL_SCANCODE_SCROLLLOCK`, which is absent from the public scancode enum. Not a verified build target until corrected and compiled. |
| macOS | No | No Cocoa window implementation or Apple Vulkan surface integration is present in the current CMake and backend paths. A macOS build requires a Cocoa platform layer and a Vulkan surface path based on `VK_EXT_metal_surface`. |

These entries describe source inspection, not results from building or running each operating system. CMake selects Wayland by default on non-Apple Unix systems and selects X11 when `SBGL_USE_WAYLAND=OFF`; the presence of a selection option does not establish that the selected source compiles.

## Window lifecycle

Applications poll `sbgl_WindowShouldClose(ctx)` in their main loop and call `sbgl_Shutdown(ctx)` after leaving it. Event polling is initiated by the frame lifecycle when `sbgl_BeginDrawing` or `sbgl_BeginCompute` starts a frame.

The platform implementation translates native key and pointer events into `sbgl_InputState`. Pressed-key state is cleared by `sbgl_EndDrawing`; applications using compute-started frames should account for the same frame lifecycle and inspect the actual event behavior of their platform backend.

## Native surface integration

The Vulkan backend currently creates surfaces for Wayland, Xlib, or Win32 according to compile-time platform selection. No Apple surface branch is defined. macOS support therefore needs both a native window implementation and corresponding Vulkan instance-extension and surface-creation handling.

On Apple platforms the visible surface is created from a `CAMetalLayer` through the `VK_EXT_metal_surface` extension. The platform layer returns the layer as the native window handle, the backend requests that instance extension at instance creation, and surface creation passes the layer to `vkCreateMetalSurfaceEXT`. The `VK_MVK_macos_surface` extension is marked obsolete and is not used.

Two Vulkan implementations are available for that surface path. MoltenVK provides portability support across Apple Silicon, macOS, and iOS. KosmicKrisp provides a conformant Vulkan 1.4 implementation built on Metal for Apple Silicon running macOS 26 or later, and is included in the Vulkan SDK for macOS. The two expose different instance extension sets, so extension availability is queried at runtime rather than assumed, and unsupported devices are rejected during selection.

## References

- [Win32 API documentation](https://learn.microsoft.com/en-us/windows/win32/desktop-programming)
- [Wayland documentation](https://wayland.freedesktop.org/docs/html/)
- [X.Org documentation](https://www.x.org/wiki/Development/)
- [Vulkan window-system integration](https://docs.vulkan.org/spec/latest/chapters/VK_KHR_surface/wsi.html)
- [Metal surface extension](https://registry.khronos.org/vulkan/specs/latest/man/html/VkMetalSurfaceCreateInfoEXT.html)
