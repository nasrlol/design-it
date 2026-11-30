#ifndef RENDER_SURFACE_H
#define RENDER_SURFACE_H

// NOTE: what a platform layer hands the renderer to make a VkSurfaceKHR from. its own header so
// platform/ and render/ can both see it without including each other.

typedef enum VulkanSurfaceKind {
	VK_SURFACE_SOURCE_WAYLAND, // a = wl_display, b = wl_surface
	VK_SURFACE_SOURCE_XLIB,    // a = Display,    b = Window (as a pointer sized integer)
	VK_SURFACE_SOURCE_WIN32,   // a = HINSTANCE,  b = HWND
	VK_SURFACE_SOURCE_METAL,   // a = CAMetalLayer
	VK_SURFACE_SOURCE_NONE,    // no window: render into an offscreen image (png export without a display)
} VulkanSurfaceKind;

typedef struct VulkanSurfaceSource VulkanSurfaceSource;
struct VulkanSurfaceSource {
	u32   kind;
	void *a;
	void *b;
};

#endif // RENDER_SURFACE_H
