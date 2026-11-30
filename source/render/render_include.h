#ifndef RENDER_INCLUDE_H
#define RENDER_INCLUDE_H

// NOTE: sits on top of base + core. doesn't know about the platform layer, vk_init takes the
// native handles in a VulkanSurfaceSource: wl_display / wl_surface, Display / Window (xlib),
// HINSTANCE / HWND, or a CAMetalLayer.

#ifndef VULKAN
#define VULKAN 0
#endif

#if !VULKAN
#error only the vulkan backend is implemented
#endif

// NOTE: no prototypes, everything goes through render_vk_loader (vulkan is loaded at runtime)
#define VK_NO_PROTOTYPES 1
#pragma push_macro("internal")
#undef internal
#if PLATFORM_LINUX
#define VK_USE_PLATFORM_WAYLAND_KHR 1
#define VK_USE_PLATFORM_XLIB_KHR 1
#elif PLATFORM_WINDOWS
#define VK_USE_PLATFORM_WIN32_KHR 1
#elif PLATFORM_APPLE
#define VK_USE_PLATFORM_METAL_EXT 1
#endif
#include <vulkan/vulkan.h>
#pragma pop_macro("internal")
// NOTE: freetype has struct members called `internal`, which base #defines to static
#pragma push_macro("internal")
#undef internal
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include <hb.h>
#include <hb-ft.h>
#pragma pop_macro("internal")

#include "render_surface.h"
#include "render_vk_loader.h"
#include "render_draw.h"
#include "render_font.h"
#include "render_vulkan.h"

#include "render_vk_loader.cpp"
#include "render_draw.cpp"
#include "render_font.cpp"
#include "render_vulkan.cpp"

#endif // RENDER_INCLUDE_H
