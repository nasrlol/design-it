# third_party

- `vulkan/`, `vk_video/`: the Khronos Vulkan C headers (`VK_HEADER_VERSION` 363), Apache-2.0 OR MIT.
  Vendored so building needs no Vulkan SDK; the library itself is loaded at runtime
  (`source/render/render_vk_loader.cpp`).
