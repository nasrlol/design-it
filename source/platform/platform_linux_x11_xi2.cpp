//- smooth scrolling on X11 (XInput 2.1 scroll valuators)
// NOTE: the core protocol only has wheel buttons 4-7, one press per notch: a touchpad scrolls in
// jumps. XInput 2.1 reports scrolling as valuators with fractional values. libXi is loaded at
// runtime (like vulkan) so the binary never needs it, and the few XI2 types used are declared here:
// the ABI is fixed since 2011 (sizes and offsets were checked against the real XInput2.h).
// without libXi or XI 2.1 the core wheel buttons keep working as before.

#define X11_XI_ALL_DEVICES        0
#define X11_XI_ALL_MASTER_DEVICES 1
#define X11_XI_DEVICE_CHANGED     1
#define X11_XI_MOTION             6
#define X11_XI_ENTER              7
#define X11_XI_SCROLL_CLASS       3
#define X11_XI_SCROLL_VERTICAL    1
#define X11_XI_SCROLL_HORIZONTAL  2

typedef struct X11XIEventMask      { int deviceid; int mask_len; unsigned char *mask; } X11XIEventMask;
typedef struct X11XIAnyClassInfo   { int type; int sourceid; } X11XIAnyClassInfo;
typedef struct X11XIScrollClassInfo { int type; int sourceid; int number; int scroll_type; double increment; int flags; } X11XIScrollClassInfo;
typedef struct X11XIDeviceInfo     { int deviceid; char *name; int use; int attachment; Bool enabled; int num_classes; X11XIAnyClassInfo **classes; } X11XIDeviceInfo;
typedef struct X11XIValuatorState  { int mask_len; unsigned char *mask; double *values; } X11XIValuatorState;
typedef struct X11XIButtonState    { int mask_len; unsigned char *mask; } X11XIButtonState;
typedef struct X11XIModifierState  { int base; int latched; int locked; int effective; } X11XIModifierState;
typedef struct X11XIDeviceEvent {
	int                type;
	unsigned long      serial;
	Bool               send_event;
	Display           *display;
	int                extension;
	int                evtype;
	Time               time;
	int                deviceid;
	int                sourceid;
	int                detail;
	Window             root;
	Window             event;
	Window             child;
	double             root_x, root_y, event_x, event_y;
	int                flags;
	X11XIButtonState   buttons;
	X11XIValuatorState valuators;
	X11XIModifierState mods;
	X11XIModifierState group;
} X11XIDeviceEvent;
typedef struct X11XIDeviceChangedEvent {
	int           type;
	unsigned long serial;
	Bool          send_event;
	Display      *display;
	int           extension;
	int           evtype;
	Time          time;
	int           deviceid;
	int           sourceid;
	int           reason;
	int           num_classes;
	X11XIAnyClassInfo **classes;
} X11XIDeviceChangedEvent;

typedef Status           X11XIQueryVersionFn(Display *display, int *major, int *minor);
typedef int              X11XISelectEventsFn(Display *display, Window window, X11XIEventMask *masks, int count);
typedef X11XIDeviceInfo *X11XIQueryDeviceFn(Display *display, int deviceid, int *count);
typedef void             X11XIFreeDeviceInfoFn(X11XIDeviceInfo *info);

global_variable X11XIQueryDeviceFn    *x11_xi_query_device;
global_variable X11XIFreeDeviceInfoFn *x11_xi_free_device_info;

// NOTE: what counts as a touchpad: pixel-precise scrolling (1:1 panning, see scroll_px). a wheel
// mouse also reports valuators, one increment per notch
internal b32 x11_xi2_name_is_touchpad(const char *name)
{
	return name && (strcasestr(name, "touchpad") || strcasestr(name, "trackpad") || strcasestr(name, "synaptics") || strcasestr(name, "elan"));
}

internal void x11_xi2_add_classes(X11State *state, int deviceid, const char *name, X11XIAnyClassInfo **classes, int count)
{
	X11Xi2 *xi = &state->xi2;
	for(int c = 0; c < count; ++c) {
		if(classes[c]->type != X11_XI_SCROLL_CLASS) continue;
		X11XIScrollClassInfo *sc = (X11XIScrollClassInfo *)classes[c];
		X11ScrollValuator    *v  = NULL;
		for(u32 i = 0; i < xi->count; ++i) if(xi->valuators[i].deviceid == deviceid && xi->valuators[i].number == sc->number) v = &xi->valuators[i];
		if(!v && xi->count < ArrayCount(xi->valuators)) v = &xi->valuators[xi->count++];
		if(!v) continue;
		v->deviceid   = deviceid;
		v->number     = sc->number;
		v->vertical   = sc->scroll_type == X11_XI_SCROLL_VERTICAL;
		v->increment  = (sc->increment != 0.0) ? sc->increment : 1.0;
		v->touchpad   = x11_xi2_name_is_touchpad(name);
		v->have_last  = false;
	}
}

internal void x11_xi2_query(X11State *state)
{
	if(!x11_xi_query_device) return;
	int count = 0;
	X11XIDeviceInfo *info = x11_xi_query_device(state->display, X11_XI_ALL_DEVICES, &count);
	if(!info) return;
	state->xi2.count = 0;
	for(int d = 0; d < count; ++d) x11_xi2_add_classes(state, info[d].deviceid, info[d].name, info[d].classes, info[d].num_classes);
	x11_xi_free_device_info(info);
}

internal void x11_xi2_init(X11State *state)
{
	X11Xi2 *xi = &state->xi2;
	int event = 0, error = 0;
	if(!XQueryExtension(state->display, "XInputExtension", &xi->opcode, &event, &error)) return;
	void *lib = dlopen("libXi.so.6", RTLD_NOW | RTLD_LOCAL);
	if(!lib) return;
	X11XIQueryVersionFn *query_version = (X11XIQueryVersionFn *)dlsym(lib, "XIQueryVersion");
	X11XISelectEventsFn *select_events = (X11XISelectEventsFn *)dlsym(lib, "XISelectEvents");
	x11_xi_query_device     = (X11XIQueryDeviceFn *)dlsym(lib, "XIQueryDevice");
	x11_xi_free_device_info = (X11XIFreeDeviceInfoFn *)dlsym(lib, "XIFreeDeviceInfo");
	if(!query_version || !select_events || !x11_xi_query_device || !x11_xi_free_device_info) return;
	int major = 2, minor = 1; // scroll valuators came with 2.1
	if(query_version(state->display, &major, &minor) != Success || major < 2 || (major == 2 && minor < 1)) return;

	unsigned char bits[4] = {};
	bits[X11_XI_MOTION >> 3]         |= (unsigned char)(1 << (X11_XI_MOTION & 7));
	bits[X11_XI_ENTER >> 3]          |= (unsigned char)(1 << (X11_XI_ENTER & 7));
	bits[X11_XI_DEVICE_CHANGED >> 3] |= (unsigned char)(1 << (X11_XI_DEVICE_CHANGED & 7));
	X11XIEventMask mask = {X11_XI_ALL_MASTER_DEVICES, (int)sizeof(bits), bits};
	select_events(state->display, state->window, &mask, 1);
	x11_xi2_query(state);
	xi->enabled = xi->count > 0;
}

// NOTE: a scroll valuator moved: the change, in notches (scroll_x/y) and for a touchpad in pixels
internal void x11_xi2_motion(X11State *state, X11XIDeviceEvent *ev)
{
	X11Xi2         *xi    = &state->xi2;
	PlatformInput  *input = &state->input;
	const double   *value = ev->valuators.values;
	for(int bit = 0; bit < ev->valuators.mask_len * 8; ++bit) {
		if(!(ev->valuators.mask[bit >> 3] & (1 << (bit & 7)))) continue;
		double now = *value++;
		for(u32 i = 0; i < xi->count; ++i) {
			X11ScrollValuator *v = &xi->valuators[i];
			if(v->deviceid != ev->sourceid || v->number != bit) continue;
			if(v->have_last) {
				f32 delta = (f32)((now - v->last) / v->increment);
				if(v->vertical) input->scroll_y += delta; else input->scroll_x += delta;
				// a touchpad pans 1:1: libinput's x11 driver reports about a pixel per unit
				if(v->touchpad) {
					f32 px = (f32)(now - v->last) / (f32)state->scale;
					if(v->vertical) input->scroll_px_y += px; else input->scroll_px_x += px;
				}
				if(delta != 0.0f) { input->changed = true; xi->smooth_seen = true; }
			}
			v->last      = now;
			v->have_last = true;
		}
	}
}

// NOTE: XI2 events arrive as GenericEvent cookies. true = it was ours
internal b32 x11_xi2_event(X11State *state, XEvent *event)
{
	X11Xi2 *xi = &state->xi2;
	if(!xi->enabled || event->type != GenericEvent || event->xcookie.extension != xi->opcode) return false;
	if(!XGetEventData(state->display, &event->xcookie)) return true;
	switch(event->xcookie.evtype) {
		case X11_XI_MOTION: x11_xi2_motion(state, (X11XIDeviceEvent *)event->xcookie.data); break;
		// the valuators jumped while we weren't looking: the next value is a new baseline
		case X11_XI_ENTER: for(u32 i = 0; i < xi->count; ++i) xi->valuators[i].have_last = false; break;
		case X11_XI_DEVICE_CHANGED: x11_xi2_query(state); break;
	}
	XFreeEventData(state->display, &event->xcookie);
	return true;
}
