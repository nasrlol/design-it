#ifndef PLATFORM_IOS_H
#define PLATFORM_IOS_H

// NOTE: iPadOS / iOS UIKit window + touch + Apple Pencil input, same contract as the macOS /
// Wayland / Win32 layers. the Objective-C++ lives in platform_ios.mm, its own translation unit,
// so app.cpp stays plain C++. this header is the interface between them: plain structs and ios_*
// functions with C linkage.
//
// Vulkan renders through MoltenVK (statically linked on iOS) onto a CAMetalLayer-backed UIView.
// iPadOS specifics:
//   - logical pixels are UIKit points, the integer scale is contentScaleFactor (2 on iPad Retina)
//   - Apple Pencil (UITouchTypePencil) drives the primary pointer (mouse[0]) with 240Hz coalesced
//     stroke points, pressure, altitude/azimuth, hover (UIHoverGestureRecognizer), and barrel
//     double-tap (UIPencilInteraction)
//   - finger touches support 1-finger or 2-finger pan, 2-finger pinch zoom, long-press context
//     menu (mouse[1]), 2-finger tap undo ('u'), and 3-finger tap redo (Ctrl+R)
//   - PlatformWindowSetTextInput summons or dismisses the iOS on-screen keyboard / Scribble

typedef struct IOSWindowState IOSWindowState;
struct IOSWindowState {
	PlatformInput input;
	u32           cursor;

	u32 width;  // logical (points)
	u32 height;
	u32 scale;  // backing scale factor
	b32 resized;
	b32 is_layer;
	b32 maximized;
	b32 suspended; // backgrounded
	b32 should_close;
	b32 text_input_active;

	u64 last_frame_done_ns;
	u64 frame_requested_ns;

	PlatformRefreshProc *refresh;
	void                *refresh_user;

	void *metal_layer; // CAMetalLayer, for vk_init
};

struct PlatformWindow {
	IOSWindowState ios;
};

extern "C" {
b32  ios_window_open(PlatformWindow *window, WindowParams params);
b32  ios_window_pump(PlatformWindow *window, PlatformInput *input, s64 timeout_ns, int *extra_fds, u32 extra_count, u32 *ready_mask);
void ios_window_close(PlatformWindow *window);
void ios_window_begin_move(PlatformWindow *window);
void ios_window_toggle_maximized(PlatformWindow *window);
void ios_window_set_cursor(PlatformWindow *window, u32 cursor);
void ios_window_set_title(PlatformWindow *window, const char *title);
void ios_window_set_text_input(PlatformWindow *window, b32 active);
void ios_show_error(const char *title, const char *message);
void ios_clipboard_set(const char *data, u64 size);
u64  ios_clipboard_get(char *out, u64 cap); // bytes written (cap - 1 at most, zero terminated)
void ios_open_url(const char *url);
}

#ifndef PLATFORM_IOS_IMPLEMENTATION
internal PlatformWindow *ios_window_open_arena(Arena *arena, WindowParams params)
{
	PlatformWindow *window = PushStructZero(arena, PlatformWindow);
	return ios_window_open(window, params) ? window : NULL;
}

internal void platform_show_error(const char *title, const char *message)
{
	ios_show_error(title, message);
}

internal void ios_window_size(PlatformWindow *window, u32 *width, u32 *height, u32 *scale)
{
	*width  = window->ios.width;
	*height = window->ios.height;
	*scale  = window->ios.scale;
}

internal b32 ios_window_take_resized(PlatformWindow *window)
{
	b32 resized         = window->ios.resized;
	window->ios.resized = false;
	return resized;
}

internal void ios_window_request_frame(PlatformWindow *window)
{
	u64 now                        = time_now_ns();
	window->ios.frame_requested_ns = now;
	window->ios.last_frame_done_ns = now;
}

internal String8 ios_clipboard_get_arena(Arena *arena)
{
	u64   cap = MiB(1);
	char *out = PushArray(arena, char, cap);
	u64   n   = ios_clipboard_get(out, cap);
	return ToString8Size((u8 *)out, n);
}

#define PlatformClipboardSet(window, data, size)                         ((void)(window), ios_clipboard_set(data, size))
#define PlatformClipboardGet(window, arena)                              ((void)(window), ios_clipboard_get_arena(arena))
#define PlatformWindowOpen(arena, params)                                ios_window_open_arena(arena, params)
#define PlatformWindowPump(window, input, timeout_ns, fds, count, ready) ios_window_pump(window, input, timeout_ns, fds, count, ready)
#define PlatformWindowLastFrameDone(window)                              ((window)->ios.last_frame_done_ns)
#define PlatformWindowFrameRequested(window)                             ((window)->ios.frame_requested_ns)
#define PlatformWindowSize(window, w, h, s)                              ios_window_size(window, w, h, s)
#define PlatformWindowTakeResized(window)                                ios_window_take_resized(window)
#define PlatformWindowClose(window)                                      ios_window_close(window)
#define PlatformWindowBeginMove(window)                                  ios_window_begin_move(window)
#define PlatformWindowToggleMaximized(window)                            ios_window_toggle_maximized(window)
#define PlatformWindowRequestFrame(window)                               ios_window_request_frame(window)
#define PlatformWindowCancelFrame(window)                                ((void)(window))
#define PlatformWindowFrameReady(window)                                 ((void)(window), true)
#define PlatformWindowIsLayer(window)                                    ((window)->ios.is_layer)
#define PlatformWindowSetCursor(window, cursor)                          ios_window_set_cursor(window, (u32)(cursor))
#define PlatformWindowSetTitle(window, title)                            ios_window_set_title(window, title)
#define PlatformWindowSuspended(window)                                  ((window)->ios.suspended)
#define PlatformWindowUiScale(window)                                    ((void)(window), 1.0f)
#define PlatformWindowSurfaceSource(window)                              (VulkanSurfaceSource{VK_SURFACE_SOURCE_METAL, (window)->ios.metal_layer, NULL})
#define PlatformWindowSetRefresh(window, proc, user)                     ((window)->ios.refresh = (proc), (window)->ios.refresh_user = (user))
#define PlatformWindowSetTextInput(window, active)                       ios_window_set_text_input(window, active)
#endif

#endif // PLATFORM_IOS_H
