#ifndef PLATFORM_LINUX_X11_H
#define PLATFORM_LINUX_X11_H

// NOTE: the x11 fallback for sessions without a wayland compositor (or DESIGN_IT_BACKEND=x11).
// plain xlib: an input method for text, XkbSetDetectableAutoRepeat for clean key repeats,
// core font cursors, XDND v5 for file drops, Xft.dpi for the scale. vulkan presents through
// VK_KHR_xlib_surface, so like wayland we never touch pixels ourselves.

// NOTE: XInput 2.1 smooth scrolling (platform_linux_x11_xi2.cpp)
typedef struct X11ScrollValuator X11ScrollValuator;
struct X11ScrollValuator {
	int    deviceid; // the physical (slave) device, the events' sourceid
	int    number;   // valuator index
	b32    vertical;
	b32    touchpad;
	double increment; // valuator units per notch
	double last;
	b32    have_last;
};

typedef struct X11Xi2 X11Xi2;
struct X11Xi2 {
	b32               enabled;
	int               opcode;
	b32               smooth_seen;
	X11ScrollValuator valuators[32];
	u32               count;
};

typedef struct X11State X11State;
struct X11State {
	Display *display;
	Window   window;
	Window   root;
	int      screen;
	XIM      im;
	XIC      ic;

	//- atoms
	Atom wm_protocols, wm_delete_window, net_wm_name, net_wm_state, net_wm_state_maximized_vert,
	     net_wm_state_maximized_horz, net_wm_state_above, net_wm_moveresize, net_wm_window_type,
	     net_wm_window_type_utility, motif_wm_hints, utf8_string, net_wm_pid;
	Atom xdnd_aware, xdnd_enter, xdnd_position, xdnd_status, xdnd_leave, xdnd_drop, xdnd_finished,
	     xdnd_selection, xdnd_type_list, xdnd_action_copy, uri_list;
	Atom clipboard, targets, clip_property, text_plain_utf8, incr;

	//- clipboard: we own CLIPBOARD while clip_owned, serving clip_data on SelectionRequest
	char *clip_data;
	u64   clip_size;
	b32   clip_owned;
	b32   clip_pending;
	Time  last_time;

	//- drag and drop
	Window xdnd_source;
	u32    xdnd_version;
	b32    xdnd_accept; // the source offers text/uri-list
	f32    xdnd_x, xdnd_y;

	X11Xi2        xi2;
	PlatformInput input;
	u8            keys_down[32]; // keycode bitset, a press of a held key is a repeat
	u32           cursor;
	Cursor        cursors[8];    // by PlatformCursor

	u32 width;  // logical
	u32 height;
	u32 physical_width;
	u32 physical_height;
	u32 scale;
	f32 dpi;
	b32 resized;
	b32 is_layer;
	b32 maximized;
	b32 suspended;
	b32 should_close;

	u64 last_frame_done_ns;
	u64 frame_requested_ns;
};

internal b32  x11_window_open(PlatformWindow *window, WindowParams params);
internal b32  x11_window_pump(PlatformWindow *window, PlatformInput *input, s64 timeout_ns, int *extra_fds, u32 extra_count, u32 *ready_mask);
internal void x11_window_close(PlatformWindow *window);
internal void x11_window_begin_move(PlatformWindow *window);
internal void x11_window_toggle_maximized(PlatformWindow *window);
internal void x11_window_set_cursor(PlatformWindow *window, PlatformCursor cursor);
internal void x11_window_set_title(PlatformWindow *window, const char *title);
internal void    x11_clipboard_set(PlatformWindow *window, const char *data, u64 size);
internal String8 x11_clipboard_get(PlatformWindow *window, Arena *arena);

#endif // PLATFORM_LINUX_X11_H
