#ifndef PLATFORM_LINUX_H
#define PLATFORM_LINUX_H

// NOTE: one linux binary, two backends picked at runtime: wayland when a compositor is there,
// x11 otherwise (DESIGN_IT_BACKEND=wayland|x11 forces one). everything above the platform
// layer goes through the Platform* macros below, which dispatch on window->backend.

typedef enum LinuxBackend {
	LINUX_BACKEND_WAYLAND,
	LINUX_BACKEND_X11,
} LinuxBackend;

struct PlatformWindow {
	u32          backend; // LinuxBackend
	WaylandState wayland;
	X11State     x11;
	PlatformRefreshProc *refresh; // unused: neither backend blocks during a resize
	void                *refresh_user;
};

// NOTE: text/uri-list -> PlatformInput.drop_paths, shared by wayland and x11 drops
internal void linux_parse_uri_list(PlatformInput *input, const char *text, u64 size);

internal PlatformWindow     *linux_window_open(Arena *arena, WindowParams params);
internal b32                 linux_window_pump(PlatformWindow *window, PlatformInput *input, s64 timeout_ns, int *extra_fds, u32 extra_count, u32 *ready_mask);
internal void                linux_window_size(PlatformWindow *window, u32 *width, u32 *height, u32 *scale);
internal b32                 linux_window_take_resized(PlatformWindow *window);
internal void                linux_window_close(PlatformWindow *window);
internal void                linux_window_begin_move(PlatformWindow *window);
internal void                linux_window_toggle_maximized(PlatformWindow *window);
internal void                linux_window_request_frame(PlatformWindow *window);
internal void                linux_window_cancel_frame(PlatformWindow *window);
internal b32                 linux_window_frame_ready(PlatformWindow *window);
internal void                linux_window_set_cursor(PlatformWindow *window, PlatformCursor cursor);
internal void                linux_window_set_title(PlatformWindow *window, const char *title);
internal u64                 linux_window_last_frame_done(PlatformWindow *window);
internal u64                 linux_window_frame_requested(PlatformWindow *window);
internal b32                 linux_window_is_layer(PlatformWindow *window);
internal b32                 linux_window_suspended(PlatformWindow *window);
internal f32                 linux_window_ui_scale(PlatformWindow *window);
internal VulkanSurfaceSource linux_window_surface_source(PlatformWindow *window);
internal void                linux_clipboard_set(PlatformWindow *window, const char *data, u64 size);
internal String8             linux_clipboard_get(PlatformWindow *window, Arena *arena);

#define PlatformWindowOpen(arena, params)                                linux_window_open(arena, params)
#define PlatformWindowPump(window, input, timeout_ns, fds, count, ready) linux_window_pump(window, input, timeout_ns, fds, count, ready)
#define PlatformWindowLastFrameDone(window)                              linux_window_last_frame_done(window)
#define PlatformWindowFrameRequested(window)                             linux_window_frame_requested(window)
#define PlatformWindowSize(window, w, h, s)                              linux_window_size(window, w, h, s)
#define PlatformWindowTakeResized(window)                                linux_window_take_resized(window)
#define PlatformWindowClose(window)                                      linux_window_close(window)
#define PlatformWindowBeginMove(window)                                  linux_window_begin_move(window)
#define PlatformWindowToggleMaximized(window)                            linux_window_toggle_maximized(window)
#define PlatformWindowRequestFrame(window)                               linux_window_request_frame(window)
#define PlatformWindowCancelFrame(window)                                linux_window_cancel_frame(window)
#define PlatformWindowFrameReady(window)                                 linux_window_frame_ready(window)
#define PlatformWindowIsLayer(window)                                    linux_window_is_layer(window)
#define PlatformWindowSetCursor(window, cursor)                          linux_window_set_cursor(window, cursor)
#define PlatformWindowSetTitle(window, title)                            linux_window_set_title(window, title)
#define PlatformWindowSuspended(window)                                  linux_window_suspended(window)
#define PlatformWindowUiScale(window)                                    linux_window_ui_scale(window)
#define PlatformWindowSurfaceSource(window)                              linux_window_surface_source(window)
#define PlatformClipboardSet(window, data, size)                         linux_clipboard_set(window, data, size)
#define PlatformClipboardGet(window, arena)                              linux_clipboard_get(window, arena)
#define PlatformWindowSetRefresh(window, proc, user)                     ((window)->refresh = (proc), (window)->refresh_user = (user))
#define PlatformWindowSetTextInput(window, active)                       ((void)(window), (void)(active))

#endif // PLATFORM_LINUX_H
