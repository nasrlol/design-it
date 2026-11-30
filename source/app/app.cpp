#include "base/base_include.h"
#if PLATFORM_LINUX
#include <sys/prctl.h>
#include <sys/inotify.h>
#include <dlfcn.h>
#elif PLATFORM_APPLE
#include <dlfcn.h>
#include <sys/event.h>
#elif PLATFORM_WINDOWS
#include <timeapi.h>
#endif
#include "core_include.h"
#include "platform_include.h"
#include "render_include.h"
#include "diagram_include.h"
#include "app.h"
#include "app_settings.h"
#include "app_ui.h"

//- the manual
// NOTE: help.txt at the repo root, baked in (the help view, :help, --manual)
EMBED_FILE(design_help_text, "help.txt");

//- args and paths

internal b32 arg_value(const char *arg, const char *name, const char **value)
{
	u64 length = strlen(name);
	if(strncmp(arg, name, length) != 0) return false;
	if(arg[length] == 0) { *value = NULL; return true; }
	if(arg[length] == '=') { *value = arg + length + 1; return true; }
	return false;
}

internal void app_parse_args(AppArgs *args, int argc, char **argv)
{
	MemSetZero(args, sizeof(*args));
	snprintf(args->anchor, sizeof(args->anchor), "center");

	for(int index = 1; index < argc; ++index) {
		const char *value = NULL;
		const char *arg   = argv[index];
		if(arg_value(arg, "--layer", &value)) {
			args->layer = true;
		} else if(arg_value(arg, "--anchor", &value) && value) {
			snprintf(args->anchor, sizeof(args->anchor), "%s", value);
			args->layer = true;
		} else if(arg_value(arg, "--bench-zoom", &value)) {
			args->bench_zoom = true;
		} else if(arg_value(arg, "--links-report", &value)) {
			args->links_report = true;
		} else if(arg_value(arg, "--input-test", &value)) {
			args->input_test = true;
		} else if(arg_value(arg, "--screenshot", &value) && value) {
			snprintf(args->screenshot, sizeof(args->screenshot), "%s", value);
		} else if(arg_value(arg, "--open", &value) && value) {
			snprintf(args->open_view, sizeof(args->open_view), "%s", value);
		} else if(arg_value(arg, "--template", &value) && value) {
			snprintf(args->template_name, sizeof(args->template_name), "%s", value);
		} else if(arg_value(arg, "--scan", &value) && value) {
			snprintf(args->scan_path, sizeof(args->scan_path), "%s", value);
		} else if(arg_value(arg, "--export-svg", &value) && value) {
			snprintf(args->export_svg, sizeof(args->export_svg), "%s", value);
		} else if(arg_value(arg, "--export-style", &value) && value) {
			snprintf(args->export_arg, sizeof(args->export_arg), "%s", value);
		} else if(arg_value(arg, "--export", &value) && value) {
			snprintf(args->export_any, sizeof(args->export_any), "%s", value);
		} else if(arg_value(arg, "--set", &value) && value) {
			if(args->set_count < ArrayCount(args->sets)) args->sets[args->set_count++] = (char *)value;
		} else if(!strcmp(arg, "--version") || !strcmp(arg, "-v")) {
			printf("design-it %s\n", DESIGN_IT_VERSION);
			exit(0);
		} else if(arg_value(arg, "--manual", &value)) {
			fwrite(design_help_text, 1, (size_t)(design_help_text_end - design_help_text), stdout);
			exit(0);
		} else if(arg[0] != '-') {
			snprintf(args->open_file, sizeof(args->open_file), "%s", arg);
		} else {
			printf("design-it " DESIGN_IT_VERSION "\nusage: design-it [file.dit|file.dit.txt] [options]\n"
			       "  --template=<name>    arch | ecs | microservices | compiler | uml | stress\n"
			       "  --scan=<path>        scan C/C++ headers into a live interactive UML diagram\n"
			       "  --export-svg=<out>   export diagram to themed vector SVG and exit\n"
			       "  --export=<out>       export by extension and exit: .svg .mmd .puml .dit.txt .dit\n"
			       "                       (.png renders in a window: it needs a display)\n"
			       "  --export-style=<s>   mermaid: class | flowchart | sequence, png: scale (2 = 2x)\n"
			       "  --layer              open as an overlay window (no frame, always on top)\n"
			       "  --anchor=<edge>      overlay anchor (implies --layer)\n"
			       "  --open=<view>        focus or open a view at startup (canvas, outline, inspector, frame, ...)\n"
			       "  --set=\"name=value\"   override any setting (e.g. --set=\"color scheme=nord\")\n"
			       "  --screenshot=<ppm>   render a frame to PPM and quit\n"
			       "  --manual             print the full user manual (also: F1 or :help in the app)\n"
			       "\n"
			       "drag a .dit / .dit.txt onto the window to open it, a folder to scan it.\n");
			OSExit(0);
			exit(0);
		}
	}
}

internal void make_directory(const char *path)
{
#if PLATFORM_WINDOWS
	WCHAR wide[MAX_PATH * 2];
	win32_utf8_to_wide(path, -1, wide, ArrayCount(wide));
	CreateDirectoryW(wide, NULL);
#else
	mkdir(path, 0755);
#endif
}

internal void make_directories(const char *path)
{
	char tmp[1024];
	snprintf(tmp, sizeof(tmp), "%s", path);
	for(char *p = tmp + 1; *p; ++p) {
		if(*p == '/' || *p == '\\') {
			char separator = *p;
			// NOTE: "C:" on its own is not a directory to create
			if(p[-1] != ':') {
				*p = 0;
				make_directory(tmp);
				*p = separator;
			}
		}
	}
	make_directory(tmp);
}

internal String8 app_data_dir(Arena *arena)
{
	char buffer[1024];
#if PLATFORM_WINDOWS
	// NOTE: %APPDATA%\design-it (roaming), the utf-16 variable so non ascii user names work
	WCHAR       wide[MAX_PATH * 2];
	DWORD       length = GetEnvironmentVariableW(L"APPDATA", wide, ArrayCount(wide));
	char        appdata[MAX_PATH * 4];
	if(length > 0 && length < ArrayCount(wide)) win32_wide_to_utf8(wide, (s64)length, appdata, sizeof(appdata));
	else snprintf(appdata, sizeof(appdata), ".");
	for(char *at = appdata; *at; ++at) if(*at == '\\') *at = '/';
	snprintf(buffer, sizeof(buffer), "%s/design-it", appdata);
#elif PLATFORM_IOS
	const char *home = getenv("HOME");
	snprintf(buffer, sizeof(buffer), "%s/Documents", home ? home : "/tmp");
#elif PLATFORM_APPLE
	const char *home = getenv("HOME");
	snprintf(buffer, sizeof(buffer), "%s/Library/Application Support/design-it", home ? home : "/tmp");
#else
	const char *xdg  = getenv("XDG_DATA_HOME");
	const char *home = getenv("HOME");
	if(xdg && xdg[0]) snprintf(buffer, sizeof(buffer), "%s/design-it", xdg);
	else              snprintf(buffer, sizeof(buffer), "%s/.local/share/design-it", home ? home : "/tmp");
#endif
	make_directories(buffer);
	String8 view = str8(buffer);
	String8 copy = PushString8(arena, view.size + 1);
	MemCpy(copy.data, view.data, view.size);
	copy.size = view.size;
	return copy;
}

#include "app_settings.cpp"
#include "app_ui.cpp"

//- heap profiling (malloc interposer in host binary only, identical to mp3_player)
// NOTE: glibc only. the ucrt has no __libc_* entry points to forward to, on windows the heap
// counters in the profiler just stay at zero.

#if !defined(DESIGN_UI_DLL) || !DESIGN_UI_DLL
#if PLATFORM_LINUX
extern "C" {
void *__libc_malloc(size_t size);
void *__libc_calloc(size_t count, size_t size);
void *__libc_realloc(void *pointer, size_t size);
void *__libc_memalign(size_t alignment, size_t size);
void  __libc_free(void *pointer);
}

internal inline void profile_heap_alloc(void *pointer)
{
	if(!pointer) return;
	Profiler *profiler = &profiler_instance;
	u64       size     = malloc_usable_size(pointer);
	AtomicAddRelaxed(&profiler->malloc_count, 1ull);
	AtomicAddRelaxed(&profiler->heap_total, size);
	s64 live = AtomicAddRelaxed(&profiler->heap_live, (s64)size);
	if((u64)live > AtomicLoadRelaxed(&profiler->heap_peak)) AtomicStoreRelaxed(&profiler->heap_peak, (u64)live);
}

internal inline void profile_heap_free(void *pointer)
{
	if(!pointer) return;
	Profiler *profiler = &profiler_instance;
	AtomicAddRelaxed(&profiler->free_count, 1ull);
	AtomicAddRelaxed(&profiler->heap_live, -(s64)malloc_usable_size(pointer));
}

extern "C" void *malloc(size_t size) { void *p = __libc_malloc(size); profile_heap_alloc(p); return p; }
extern "C" void *calloc(size_t count, size_t size) { void *p = __libc_calloc(count, size); profile_heap_alloc(p); return p; }
extern "C" void  free(void *pointer) { profile_heap_free(pointer); __libc_free(pointer); }
extern "C" void *realloc(void *pointer, size_t size)
{
	profile_heap_free(pointer);
	void *p = __libc_realloc(pointer, size);
	if(p) profile_heap_alloc(p);
	return p;
}
extern "C" void *memalign(size_t alignment, size_t size) { void *p = __libc_memalign(alignment, size); profile_heap_alloc(p); return p; }
extern "C" void *aligned_alloc(size_t alignment, size_t size) { void *p = __libc_memalign(alignment, size); profile_heap_alloc(p); return p; }
extern "C" int   posix_memalign(void **out, size_t alignment, size_t size)
{
	void *p = __libc_memalign(alignment, size);
	if(!p) return ENOMEM;
	profile_heap_alloc(p);
	*out = p;
	return 0;
}
#endif // PLATFORM_LINUX

//- state persistence (tagged chunks: settings + dockable layout)

#define STATE_MAGIC 0x54534944u // "DIST"
#define CHUNK_SETT  0x54544553u
#define CHUNK_LAYO  0x4F59414Cu

internal void app_save_state(App *app)
{
	ScratchArena sc = ScratchGet();
	char path[1024];
	snprintf(path, sizeof(path), Str8Fmt "/state.bin", Str8Arg(app->data_dir));
	FILE *f = fopen(path, "wb");
	if(!f) { scratch_end(&sc); return; }

	u32 magic = STATE_MAGIC;
	fwrite(&magic, 4, 1, f);

	String8 set_blob = settings_serialize(sc.arena, &app->settings);
	u32 hdr[2] = {CHUNK_SETT, (u32)set_blob.size};
	fwrite(hdr, 8, 1, f);
	fwrite(set_blob.data, 1, set_blob.size, f);

	u32 lhdr[2] = {CHUNK_LAYO, (u32)sizeof(Layout)};
	fwrite(lhdr, 8, 1, f);
	fwrite(&app->layout, sizeof(Layout), 1, f);

	fclose(f);
	scratch_end(&sc);
}

internal void app_load_state(App *app)
{
	ScratchArena sc = ScratchGet();
	char path[1024];
	snprintf(path, sizeof(path), Str8Fmt "/state.bin", Str8Arg(app->data_dir));
	String8 data = FileLoad(sc.arena, str8(path));
	if(data.size < 4) { scratch_end(&sc); return; }
	u32 magic = 0;
	MemCpy(&magic, data.data, 4);
	if(magic != STATE_MAGIC) { scratch_end(&sc); return; }

	u64 at = 4;
	while(at + 8 <= data.size) {
		u32 tag = 0, size = 0;
		MemCpy(&tag, data.data + at, 4);
		MemCpy(&size, data.data + at + 4, 4);
		at += 8;
		if(at + size > data.size) break;
		if(tag == CHUNK_SETT) {
			settings_deserialize(&app->settings, ToString8Size(data.data + at, size));
		} else if(tag == CHUNK_LAYO && size == sizeof(Layout)) {
			Layout loaded;
			MemCpy(&loaded, data.data + at, sizeof(Layout));
			if(layout_valid(&loaded)) app->layout = loaded;
		}
		at += size;
	}
	scratch_end(&sc);
}

//- hot reload (linux: watches build/design_ui.so with inotify, windows: build/design_ui.dll
// with a directory change notification)

typedef struct UiCode UiCode;
struct UiCode {
	void          *handle;
	DesignUiFrame *frame;
	int            watch_fd; // inotify fd, or the change notification HANDLE on windows
	char           so_path[512];
	char           so_dir[512];
	char           copy_path[512];
#if PLATFORM_WINDOWS
	char           loaded_copy[512]; // the live copy can't be deleted while it's mapped
	FILETIME       loaded_time;
#endif
};

#if defined(DESIGN_HOT_RELOAD) && DESIGN_HOT_RELOAD && PLATFORM_WINDOWS
internal b32 ui_code_file_time(const char *path, FILETIME *out)
{
	WIN32_FILE_ATTRIBUTE_DATA data;
	if(!GetFileAttributesExA(path, GetFileExInfoStandard, &data)) return false;
	*out = data.ftLastWriteTime;
	return true;
}

internal void ui_code_load(App *app, UiCode *code)
{
	FILETIME written = {};
	if(!ui_code_file_time(code->so_path, &written)) return;
	// NOTE: load a copy, the original stays writable for the next build
	char temp[MAX_PATH];
	DWORD temp_length = GetTempPathA(sizeof(temp), temp);
	if(temp_length == 0 || temp_length >= sizeof(temp)) snprintf(temp, sizeof(temp), "%s\\", code->so_dir);
	snprintf(code->copy_path, sizeof(code->copy_path), "%sdesign_ui_live_%lu_%u.dll", temp, GetCurrentProcessId(), app->ui_generation + 1);
	if(!CopyFileA(code->so_path, code->copy_path, FALSE)) return; // still being written, the next notification retries

	HMODULE h = LoadLibraryA(code->copy_path);
	if(!h) {
		app_message(app, "reload failed: LoadLibrary error %lu", GetLastError());
		DeleteFileA(code->copy_path);
		return;
	}
	u64 *sig = (u64 *)(void *)GetProcAddress(h, DESIGN_UI_SIZE_SYMBOL);
	DesignUiFrame *fn = (DesignUiFrame *)(void *)GetProcAddress(h, DESIGN_UI_FRAME_SYMBOL);
	if(!sig || *sig != DESIGN_UI_SIGNATURE || !fn) {
		FreeLibrary(h);
		DeleteFileA(code->copy_path);
		code->loaded_time = written; // don't retry this build
		app_message(app, "struct layout changed — restart to apply");
		return;
	}
	if(code->handle) {
		FreeLibrary((HMODULE)code->handle);
		if(code->loaded_copy[0]) DeleteFileA(code->loaded_copy);
	}
	code->handle      = (void *)h;
	code->frame       = fn;
	code->loaded_time = written;
	snprintf(code->loaded_copy, sizeof(code->loaded_copy), "%s", code->copy_path);
	++app->ui_generation;
	app_message(app, "ui reloaded (#%u)", app->ui_generation);
}

internal void ui_code_init(App *app, UiCode *code)
{
	char  exe[512] = {};
	DWORD len      = GetModuleFileNameA(NULL, exe, sizeof(exe));
	if(len == 0 || len >= sizeof(exe)) return;
	char *slash = strrchr(exe, '\\');
	if(!slash) return;
	*slash = 0;

	snprintf(code->so_dir, sizeof(code->so_dir), "%s", exe);
	snprintf(code->so_path, sizeof(code->so_path), "%s\\design_ui.dll", exe);

	HANDLE watch = FindFirstChangeNotificationA(code->so_dir, FALSE, FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_FILE_NAME);
	code->watch_fd = (watch == INVALID_HANDLE_VALUE) ? -1 : (int)(smm)watch;
	ui_code_load(app, code);
}

internal b32 ui_code_poll(App *app, UiCode *code)
{
	if(code->watch_fd == -1) return false;
	HANDLE watch = (HANDLE)(smm)code->watch_fd;
	if(WaitForSingleObject(watch, 0) != WAIT_OBJECT_0) return false;
	FindNextChangeNotification(watch);

	FILETIME written = {};
	if(!ui_code_file_time(code->so_path, &written) || CompareFileTime(&written, &code->loaded_time) == 0) return false;
	u32 generation = app->ui_generation;
	ui_code_load(app, code);
	return app->ui_generation != generation;
}

internal void ui_code_shutdown(UiCode *code)
{
	if(code->handle) FreeLibrary((HMODULE)code->handle);
	if(code->loaded_copy[0]) DeleteFileA(code->loaded_copy);
	if(code->watch_fd != -1) FindCloseChangeNotification((HANDLE)(smm)code->watch_fd);
	code->handle   = NULL;
	code->watch_fd = -1;
}
#elif defined(DESIGN_HOT_RELOAD) && DESIGN_HOT_RELOAD && PLATFORM_APPLE
// NOTE: kqueue watching the build directory, its fd goes into the pump like inotify's does
internal void ui_code_load(App *app, UiCode *code)
{
	if(access(code->so_path, R_OK) != 0) return;
	const char *tmp_dir = getenv("TMPDIR");
	if(!tmp_dir || !tmp_dir[0]) tmp_dir = "/tmp";
	snprintf(code->copy_path, sizeof(code->copy_path), "%s/design_ui_live_%d_%u.dylib", tmp_dir, (int)getpid(), app->ui_generation + 1);
	FILE *in  = fopen(code->so_path, "rb");
	FILE *out = in ? fopen(code->copy_path, "wb") : NULL;
	if(!in || !out) {
		if(in) fclose(in);
		if(out) fclose(out);
		return;
	}
	u8     buf[32768];
	size_t n;
	while((n = fread(buf, 1, sizeof(buf), in)) > 0) fwrite(buf, 1, n, out);
	fclose(in);
	fclose(out);

	void *h = dlopen(code->copy_path, RTLD_NOW | RTLD_LOCAL);
	unlink(code->copy_path);
	if(!h) {
		app_message(app, "reload failed: %s", dlerror());
		return;
	}
	u64 *sig = (u64 *)dlsym(h, DESIGN_UI_SIZE_SYMBOL);
	DesignUiFrame *fn = (DesignUiFrame *)dlsym(h, DESIGN_UI_FRAME_SYMBOL);
	if(!sig || *sig != DESIGN_UI_SIGNATURE || !fn) {
		dlclose(h);
		app_message(app, "struct layout changed — restart to apply");
		return;
	}
	if(code->handle) dlclose(code->handle);
	code->handle = h;
	code->frame  = fn;
	++app->ui_generation;
	app_message(app, "ui reloaded (#%u)", app->ui_generation);
}

internal void ui_code_init(App *app, UiCode *code)
{
	char     exe[512] = {};
	uint32_t size     = sizeof(exe);
	if(_NSGetExecutablePath(exe, &size) != 0) return;
	char *slash = strrchr(exe, '/');
	if(!slash) return;
	*slash = 0;
	snprintf(code->so_dir, sizeof(code->so_dir), "%s", exe);
	snprintf(code->so_path, sizeof(code->so_path), "%s/design_ui.dylib", exe);

	int queue = kqueue();
	int dir   = open(code->so_dir, O_EVTONLY);
	if(queue >= 0 && dir >= 0) {
		struct kevent change;
		EV_SET(&change, (uintptr_t)dir, EVFILT_VNODE, EV_ADD | EV_CLEAR, NOTE_WRITE | NOTE_EXTEND | NOTE_ATTRIB, 0, NULL);
		kevent(queue, &change, 1, NULL, 0, NULL);
		code->watch_fd = queue;
	}
	ui_code_load(app, code);
}

internal b32 ui_code_poll(App *app, UiCode *code)
{
	if(code->watch_fd < 0) return false;
	struct kevent   events[8];
	struct timespec zero    = {};
	int             count   = kevent(code->watch_fd, NULL, 0, events, 8, &zero);
	if(count <= 0) return false;
	u32 generation = app->ui_generation;
	ui_code_load(app, code);
	return app->ui_generation != generation;
}

internal void ui_code_shutdown(UiCode *code) {}
#elif defined(DESIGN_HOT_RELOAD) && DESIGN_HOT_RELOAD
internal void ui_code_load(App *app, UiCode *code)
{
	if(access(code->so_path, R_OK) != 0) return;
	// copy to unique user-writable path so dlopen always loads fresh code even when installed in /usr/local
	const char *tmp_dir = getenv("XDG_RUNTIME_DIR");
	if(!tmp_dir || !tmp_dir[0]) tmp_dir = "/tmp";
	snprintf(code->copy_path, sizeof(code->copy_path), "%s/design_ui_live_%d_%u.so", tmp_dir, (int)getpid(), app->ui_generation + 1);
	FILE *in  = fopen(code->so_path, "rb");
	FILE *out = in ? fopen(code->copy_path, "wb") : NULL;
	if(!in || !out) {
		if(in) fclose(in);
		if(out) fclose(out);
		return;
	}
	u8 buf[32768];
	size_t n;
	while((n = fread(buf, 1, sizeof(buf), in)) > 0) fwrite(buf, 1, n, out);
	fclose(in);
	fclose(out);

	void *h = dlopen(code->copy_path, RTLD_NOW | RTLD_LOCAL);
	unlink(code->copy_path);
	if(!h) {
		app_message(app, "reload failed: %s", dlerror());
		return;
	}
	u64 *sig = (u64 *)dlsym(h, DESIGN_UI_SIZE_SYMBOL);
	DesignUiFrame *fn = (DesignUiFrame *)dlsym(h, DESIGN_UI_FRAME_SYMBOL);
	if(!sig || *sig != DESIGN_UI_SIGNATURE || !fn) {
		dlclose(h);
		app_message(app, "struct layout changed — restart to apply");
		return;
	}
	if(code->handle) dlclose(code->handle);
	code->handle = h;
	code->frame  = fn;
	++app->ui_generation;
	app_message(app, "ui reloaded (#%u)", app->ui_generation);
}

internal void ui_code_init(App *app, UiCode *code)
{
	char exe[512] = {};
	ssize_t len = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
	if(len <= 0) return;
	exe[len] = 0;
	char *slash = strrchr(exe, '/');
	if(!slash) return;
	*slash = 0;

	// Prefer sibling design_ui.so (local build/), else ../lib/design-it/design_ui.so (system install)
	char local_so[512];
	snprintf(local_so, sizeof(local_so), "%s/design_ui.so", exe);
	if(access(local_so, R_OK) == 0) {
		snprintf(code->so_dir, sizeof(code->so_dir), "%s", exe);
		snprintf(code->so_path, sizeof(code->so_path), "%s", local_so);
	} else {
		snprintf(code->so_dir, sizeof(code->so_dir), "%s/../lib/design-it", exe);
		snprintf(code->so_path, sizeof(code->so_path), "%s/../lib/design-it/design_ui.so", exe);
	}

	code->watch_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if(code->watch_fd >= 0) {
		inotify_add_watch(code->watch_fd, code->so_dir, IN_MOVED_TO | IN_CLOSE_WRITE);
	}
	ui_code_load(app, code);
}

internal b32 ui_code_poll(App *app, UiCode *code)
{
	if(code->watch_fd < 0) return false;
	b32 changed = false;
	alignas(8) u8 buf[4096];
	for(;;) {
		ssize_t n = read(code->watch_fd, buf, sizeof(buf));
		if(n <= 0) break;
		for(ssize_t at = 0; at < n;) {
			struct inotify_event *ev = (struct inotify_event *)(buf + at);
			if(ev->len && !strcmp(ev->name, "design_ui.so")) changed = true;
			at += (ssize_t)(sizeof(*ev) + ev->len);
		}
	}
	if(changed) ui_code_load(app, code);
	return changed;
}
internal void ui_code_shutdown(UiCode *code) {}
#endif

//- anchor parser

internal u32 parse_anchor(const char *s)
{
	u32 a = 0;
	if(strstr(s, "top"))    a |= PLATFORM_ANCHOR_TOP;
	if(strstr(s, "bottom")) a |= PLATFORM_ANCHOR_BOTTOM;
	if(strstr(s, "left"))   a |= PLATFORM_ANCHOR_LEFT;
	if(strstr(s, "right"))  a |= PLATFORM_ANCHOR_RIGHT;
	return a;
}

//- live resize
// NOTE: win32 / cocoa call this from inside their modal resize loop, while app_run is blocked in
// the pump. one frame at the new size with the input as it last was (held state, no events).

global_variable UiCode       *app_host_ui_code;
global_variable PlatformInput app_host_last_input;

internal void app_live_refresh(void *user)
{
	App *app = (App *)user;
	if(app->quit || PlatformWindowSuspended(app->window)) return;
	if(PlatformWindowTakeResized(app->window) || app->renderer.swapchain_dirty) {
		PlatformWindowSize(app->window, &app->width, &app->height, &app->scale);
		vk_resize(&app->renderer, app->width * app->scale, app->height * app->scale);
	}
	if(app->width == 0 || app->height == 0) return;

	PlatformInput input = app_host_last_input;
	for(u32 index = 0; index < ArrayCount(input.mouse); ++index) input.mouse[index].half_transition_count = 0;
	input.key_count  = 0;
	input.text_size  = 0;
	input.scroll_x   = 0;
	input.scroll_y   = 0;
	input.scroll_px_x = 0;
	input.scroll_px_y = 0;
	input.scroll_end  = false;
	input.drop_count = 0;
	input.changed    = true;

	u64 now            = time_now_ns();
	app->dt            = Min((f32)((f64)(now - app->last_frame_ns) / 1e9), 0.1f);
	app->last_frame_ns = now;
	app->time         += app->dt;
	app->ui_scale      = PlatformWindowUiScale(app->window);

	DrawInstance *mapped = vk_frame_begin(&app->renderer);
	app->draw.instances  = mapped ? mapped : app->draw.own;
	if(app_host_ui_code && app_host_ui_code->frame) app_host_ui_code->frame(app, &input, wake_main_fd());
	else ui_frame(app, &input);
	u32 clear = PlatformWindowIsLayer(app->window) ? 0x0B0B0B00u : app->settings.colors[UI_COLOR_BG];
	PlatformWindowRequestFrame(app->window);
	if(!vk_render(&app->renderer, &app->draw, &app->fonts, clear)) PlatformWindowCancelFrame(app->window);
}

//- zoom benchmark
// NOTE: --bench-zoom [file]: no window. the canvas pinches from 0.15x to 3x and back, 1.9% a frame
// like a real pinch, twice: cold caches, then warm. prints per frame cpu cost and the font work

internal int bench_cmp_f64(const void *a, const void *b)
{
	f64 x = *(const f64 *)a, y = *(const f64 *)b;
	return (x > y) - (x < y);
}

internal void bench_summary(const char *what, f64 *ms, u32 n)
{
	f64 *sorted = (f64 *)malloc(sizeof(f64) * n);
	MemCpy(sorted, ms, sizeof(f64) * n);
	qsort(sorted, n, sizeof(f64), bench_cmp_f64);
	f64 sum = 0;
	for(u32 i = 0; i < n; ++i) sum += ms[i];
	printf("  %-8s mean %6.2f  p50 %6.2f  p95 %6.2f  max %7.2f ms\n", what, sum / n, sorted[n / 2], sorted[(n * 95) / 100], sorted[n - 1]);
	free(sorted);
}

internal int app_bench_zoom(App *app, Arena *arena)
{
	if(!font_init(arena, &app->fonts)) { printf("font init failed\n"); return 1; }
	draw_init(arena, &app->draw);
	app->width = 1600; app->height = 1000; app->scale = 1; app->ui_scale = 1.0f;
	VulkanSurfaceSource none = {VK_SURFACE_SOURCE_NONE, NULL, NULL};
	if(!vk_init(&app->renderer, none, 1600, 1000)) { printf("offscreen vulkan unavailable: %s\n", vk_loader_error); return 1; }
	View *view = NULL;
	for(u32 i = 0; i < UI_MAX_VIEWS && !view; ++i) if(app->layout.views[i].kind == VIEW_CANVAS) view = &app->layout.views[i];
	if(!view) { printf("no canvas view in the layout\n"); return 1; }

	PlatformInput input = {};
	input.mouse_in_window = false;
	for(u32 i = 0; i < 6; ++i) { // settle: fit, first rasterization at the fit zoom
		{ DrawInstance *mapped = vk_frame_begin(&app->renderer); app->draw.instances = mapped ? mapped : app->draw.own; }
		ui_frame(app, &input);
		vk_render(&app->renderer, &app->draw, &app->fonts, app->settings.colors[UI_COLOR_BG]);
	}
	// NOTE: DESIGN_IT_BENCH_SHOT=<file.ppm> saves this settled frame (the whole window) before the sweeps
	const char *shot = getenv("DESIGN_IT_BENCH_SHOT");
	if(shot && shot[0]) {
		const char *zs = getenv("DESIGN_IT_BENCH_ZOOM");
		if(zs && zs[0]) { view->cam_target_zoom = view->cam_zoom = (f32)atof(zs); }
		for(u32 i = 0; i < 3; ++i) {
			if(i == 2) app->renderer.capture_path = (char *)shot;
			{ DrawInstance *mapped = vk_frame_begin(&app->renderer); app->draw.instances = mapped ? mapped : app->draw.own; }
			ui_frame(app, &input);
			vk_render(&app->renderer, &app->draw, &app->fonts, app->settings.colors[UI_COLOR_BG]);
		}
		app->renderer.capture_path = NULL;
	}
	printf("design-it --bench-zoom: %s, %u nodes, 1600x1000, font %.0f / %.0f px\n", app->diagram->file_path[0] ? app->diagram->file_path : "(no file)",
	       app->diagram->node_count, (f64)UI_FONT, (f64)UI_FONT_SMALL);

	const u32 steps = 160; // 0.15 -> 3.0 is a factor of 20: 1.9% a frame
	const u32 n     = steps * 2;
	f64 *ui_ms = (f64 *)malloc(sizeof(f64) * n), *gpu_ms = (f64 *)malloc(sizeof(f64) * n), *font_ms = (f64 *)malloc(sizeof(f64) * n);
	f32 *zooms = (f32 *)malloc(sizeof(f32) * n);
	FontStats *deltas = (FontStats *)malloc(sizeof(FontStats) * n);
	for(u32 pass = 0; pass < 2; ++pass) {
		FontStats start = app->fonts.stats;
		for(u32 f = 0; f < n; ++f) {
			f32 t = (f < steps) ? (f32)f / (f32)(steps - 1) : 1.0f - (f32)(f - steps) / (f32)(steps - 1);
			f32 z = 0.15f * powf(20.0f, t);
			view->cam_target_zoom = view->cam_zoom = z;
			view->cam_fit_pending = false;
			FontStats before = app->fonts.stats;
			u64 t0 = time_now_ns();
			{ DrawInstance *mapped = vk_frame_begin(&app->renderer); app->draw.instances = mapped ? mapped : app->draw.own; }
			ui_frame(app, &input);
			u64 t1 = time_now_ns();
			vk_render(&app->renderer, &app->draw, &app->fonts, app->settings.colors[UI_COLOR_BG]);
			u64 t2 = time_now_ns();
			FontStats *d = &deltas[f], *a = &app->fonts.stats;
			d->faces_created     = a->faces_created - before.faces_created;
			d->face_drops        = a->face_drops - before.face_drops;
			d->atlas_resets      = a->atlas_resets - before.atlas_resets;
			d->glyphs_rasterized = a->glyphs_rasterized - before.glyphs_rasterized;
			d->runs_shaped       = a->runs_shaped - before.runs_shaped;
			d->ns_faces = a->ns_faces - before.ns_faces; d->ns_raster = a->ns_raster - before.ns_raster; d->ns_shape = a->ns_shape - before.ns_shape;
			ui_ms[f]   = (f64)(t1 - t0) / 1e6;
			gpu_ms[f]  = (f64)(t2 - t1) / 1e6;
			font_ms[f] = (f64)(d->ns_faces + d->ns_raster + d->ns_shape) / 1e6;
			zooms[f]   = z;
		}
		FontStats *a = &app->fonts.stats;
		printf("\npass %u (%s caches), %u frames:\n", pass + 1, pass ? "warm" : "cold", n);
		bench_summary("ui cpu", ui_ms, n);
		bench_summary("font", font_ms, n);
		bench_summary("render", gpu_ms, n);
		printf("  font work: %llu faces created, %llu full wipes, %llu atlas resets, %llu glyphs rasterized, %llu runs shaped\n",
		       (unsigned long long)(a->faces_created - start.faces_created), (unsigned long long)(a->face_drops - start.face_drops),
		       (unsigned long long)(a->atlas_resets - start.atlas_resets), (unsigned long long)(a->glyphs_rasterized - start.glyphs_rasterized),
		       (unsigned long long)(a->runs_shaped - start.runs_shaped));
		printf("  font time: faces %.1f  raster %.1f  shape %.1f ms\n", (f64)(a->ns_faces - start.ns_faces) / 1e6,
		       (f64)(a->ns_raster - start.ns_raster) / 1e6, (f64)(a->ns_shape - start.ns_shape) / 1e6);
		u32 frames_over = 0, frames_font = 0;
		for(u32 f = 0; f < n; ++f) { if(ui_ms[f] + gpu_ms[f] > 6.94) ++frames_over; if(deltas[f].faces_created || deltas[f].glyphs_rasterized) ++frames_font; }
		printf("  %u / %u frames did font work, %u / %u over a 144 Hz budget (6.9 ms)\n", frames_font, n, frames_over, n);
		// the worst frames, and what the font system did in them
		u32 order[8] = {}; u32 got = 0;
		for(u32 f = 0; f < n; ++f) {
			u32 at = got < 8 ? got++ : 7;
			if(got == 8 && at == 7 && ui_ms[f] <= ui_ms[order[7]]) continue;
			while(at > 0 && ui_ms[order[at - 1]] < ui_ms[f]) { order[at] = order[at - 1]; --at; }
			order[at] = f;
		}
		printf("  worst frames:  zoom   ui ms  font ms  faces  glyphs  runs  wipes\n");
		for(u32 i = 0; i < got; ++i) {
			u32 f = order[i];
			printf("               %5.2fx %7.2f  %7.2f  %5llu  %6llu  %4llu  %5llu\n", (f64)zooms[f], ui_ms[f], font_ms[f], (unsigned long long)deltas[f].faces_created,
			       (unsigned long long)deltas[f].glyphs_rasterized, (unsigned long long)deltas[f].runs_shaped, (unsigned long long)deltas[f].face_drops);
		}
	}
	vk_shutdown(&app->renderer);
	return 0;
}

//- auto-link report
// NOTE: --links-report [file]: for every node with a repo, what :clone does (fetch, then scan), with
// the proposals the review list would show. nothing is changed or saved

internal int app_links_report(App *app)
{
	Diagram *dia = app->diagram;
	u32 repos = 0;
	for(u32 i = 0; i < dia->node_count; ++i) {
		DiagramNode *n = &dia->nodes[i];
		if(!n->alive || !n->repo[0]) continue;
		++repos;
		app->active_node = (s32)i;
		app->message[0]  = 0;
		repo_clone(app, NULL);
		printf("\n%s  repo=%s\n  %s\n", n->name, n->repo, app->message);
		if(!repo_job_busy(app)) continue;
		while(__atomic_load_n(&app->job.state, __ATOMIC_ACQUIRE) == JOB_RUNNING) sleep_ns(50000000ull);
		BgJob *job = &app->job;
		app->message[0] = 0;
		repo_job_poll(app);
		app->overlay = UI_OVERLAY_NONE;
		printf("  %s\n  clone: %s\n", app->message, job->root);
		for(u32 p = 0; p < job->count; ++p) {
			LinkProposal *lp = &job->proposals[p];
			if(lp->link[0]) printf("    %s %-34s -> %-44s %s%s\n", lp->checked ? "[x]" : "[ ]", lp->name, lp->link, lp->why, lp->alternatives ? "  (ambiguous)" : "");
			else printf("     -  %-34s    nothing found\n", lp->name);
		}
	}
	if(!repos) printf("no node has a repo= in %s\n", dia->file_path);
	return 0;
}

//- input test
// NOTE: --input-test [file]: no window. synthesized mouse and key input goes through the real ui frame
// by frame. scripted scenarios check what one gesture should do (a right click opens a menu, esc
// closes it and nothing else appears, ...), then a seeded random fuzz checks invariants after every
// frame: one window at a time, valid selection, a sane camera, no crash. exits 1 on any failure

typedef struct InputTest InputTest;
struct InputTest {
	App          *app;
	PlatformInput in;
	View         *view;
	u32           frames;
	u32           failures;
	u32           checks;
	char          log[32][96]; // the last steps, printed with a failure
	u32           log_count;
	const char   *scenario;
};

internal void it_log(InputTest *t, const char *fmt, ...)
{
	va_list args;
	va_start(args, fmt);
	vsnprintf(t->log[t->log_count % 32], sizeof(t->log[0]), fmt, args);
	va_end(args);
	++t->log_count;
}

// NOTE: the card may stay with its own inline edit and its own pick lists. the frame a window opens
// in, the card was already drawn: it goes the next frame, so that frame isn't counted
internal b32 it_one_window_ok(App *app)
{
	b32 other = app->overlay != UI_OVERLAY_NONE && !(app->overlay == UI_OVERLAY_EDIT && app->edit_inline) && !(app->overlay == UI_OVERLAY_MENU && app->menu.from_card);
	return !(other && app->card_visible && !app->overlay_opened);
}

internal void it_fail(InputTest *t, const char *what)
{
	++t->failures;
	printf("  FAIL [%s] %s (frame %u; overlay %d, edit kind %d inline %d, card %d target %u, node %d edge %d)\n", t->scenario, what, t->frames,
	       (int)t->app->overlay, (int)t->app->edit_kind, (int)t->app->edit_inline, (int)t->app->card_visible, t->app->card_target, t->app->active_node, t->app->active_edge);
	u32 first = t->log_count > 12 ? t->log_count - 12 : 0;
	for(u32 i = first; i < t->log_count; ++i) printf("      %s\n", t->log[i % 32]);
}

// NOTE: what must hold after every frame, whatever the input was
internal void it_invariants(InputTest *t)
{
	App     *app = t->app;
	Diagram *dia = app->diagram;
	if(!it_one_window_ok(app)) it_fail(t, "two windows at once: an overlay is open and the floating card shows");
	if(app->active_node < -1 || app->active_node >= (s32)dia->node_count || (app->active_node >= 0 && !dia->nodes[app->active_node].alive)) it_fail(t, "active node out of range or dead");
	if(app->active_edge < -1 || app->active_edge >= (s32)dia->edge_count || (app->active_edge >= 0 && !dia->edges[app->active_edge].alive)) it_fail(t, "active edge out of range or dead");
	View *v = t->view;
	if(!(isfinite(v->cam_x) && isfinite(v->cam_y) && isfinite(v->cam_zoom)) || v->cam_zoom < 0.05f || v->cam_zoom > 5.0f) it_fail(t, "camera went bad");
	if(app->overlay == UI_OVERLAY_MENU && app->menu.count == 0) it_fail(t, "an empty menu is open");
	if(app->input_cursor > app->input_size) it_fail(t, "text cursor past the end of the text");
}

internal void it_frame(InputTest *t)
{
	App *app = t->app;
	t->in.changed = true;
	{ DrawInstance *mapped = vk_frame_begin(&app->renderer); app->draw.instances = mapped ? mapped : app->draw.own; }
	ui_frame(app, &t->in);
	vk_render(&app->renderer, &app->draw, &app->fonts, app->settings.colors[UI_COLOR_BG]);
	++t->frames;
	// per frame input resets, like a platform's pump
	for(u32 b = 0; b < ArrayCount(t->in.mouse); ++b) t->in.mouse[b].half_transition_count = 0;
	t->in.key_count = 0; t->in.text_size = 0;
	t->in.scroll_x = t->in.scroll_y = t->in.scroll_px_x = t->in.scroll_px_y = t->in.pinch = 0.0f;
	t->in.scroll_end = false;
	it_invariants(t);
}

internal void it_move(InputTest *t, f32 x, f32 y) { t->in.mouse_x = x; t->in.mouse_y = y; t->in.mouse_in_window = true; it_frame(t); }
internal void it_button(InputTest *t, u32 b, b32 down)
{
	if(t->in.mouse[b].ended_down != down) { t->in.mouse[b].ended_down = down; t->in.mouse[b].half_transition_count = 1; }
	it_log(t, "%s %s at %.0f,%.0f", b == 0 ? "left" : (b == 1 ? "right" : "middle"), down ? "down" : "up", t->in.mouse_x, t->in.mouse_y);
	it_frame(t);
}
internal void it_click(InputTest *t, u32 b, f32 x, f32 y)
{
	t->app->last_click_ns = 0; // a scripted click is never the second half of a double click
	it_move(t, x, y);
	it_button(t, b, true);
	it_button(t, b, false);
	it_frame(t);
}
internal void it_key(InputTest *t, u32 sym, u32 mods)
{
	t->in.keys[0] = PlatformKeyEvent{sym, mods, false};
	t->in.key_count = 1;
	it_log(t, "key 0x%x%s", sym, mods ? " +mods" : "");
	it_frame(t);
	it_frame(t);
}
internal void it_expect(InputTest *t, b32 ok, const char *what)
{
	++t->checks;
	if(!ok) it_fail(t, what);
}

// NOTE: the canvas camera on a world point at zoom 1, its screen position is the canvas center
internal Vec2f it_look_at(InputTest *t, f32 wx, f32 wy)
{
	View *v = t->view;
	v->cam_x = v->cam_target_x = wx;
	v->cam_y = v->cam_target_y = wy;
	v->cam_zoom = v->cam_target_zoom = 1.0f;
	v->cam_fit_pending = false;
	it_frame(t); it_frame(t);
	Rect r = t->app->canvas_rect;
	return Vec2f{(r.x0 + r.x1) * 0.5f, (r.y0 + r.y1) * 0.5f};
}

internal void it_reset(InputTest *t, const char *name)
{
	App *app = t->app;
	t->scenario = name;
	t->log_count = 0;
	for(u32 i = 0; i < 3 && app->overlay != UI_OVERLAY_NONE; ++i) it_key(t, XKB_KEY_Escape, 0);
	diagram_clear_selection(app->diagram);
	app->active_node = app->active_edge = -1;
	app->card_dismissed = 0;
	app->layout.focused = -1;
	for(s32 p = 0; p < UI_MAX_PANELS; ++p) if(panel_active_view(&app->layout, p) == (s32)(t->view - app->layout.views)) app->layout.focused = p;
	it_frame(t);
}

internal s32 it_pick_node(Diagram *dia)
{
	// a plain box: not a module (its inside is empty canvas), a point, a note or a drawing
	for(u32 i = 0; i < dia->node_count; ++i) {
		DiagramNode *n = &dia->nodes[i];
		if(n->alive && n->kind != NODE_MODULE && n->kind != NODE_POINT && n->kind != NODE_NOTE && !node_kind_is_drawing(n->kind) && !n->collapsed && n->w > 120 && n->h > 60) return (s32)i;
	}
	return -1;
}

internal int app_input_test(App *app, Arena *arena)
{
	if(!font_init(arena, &app->fonts)) { printf("font init failed\n"); return 1; }
	draw_init(arena, &app->draw);
	app->width = 1600; app->height = 1000; app->scale = 1; app->ui_scale = 1.0f;
	VulkanSurfaceSource none = {VK_SURFACE_SOURCE_NONE, NULL, NULL};
	if(!vk_init(&app->renderer, none, 1600, 1000)) { printf("offscreen vulkan unavailable: %s\n", vk_loader_error); return 1; }
	InputTest t = {};
	t.app = app;
	for(u32 i = 0; i < UI_MAX_VIEWS && !t.view; ++i) if(app->layout.views[i].kind == VIEW_CANVAS) t.view = &app->layout.views[i];
	if(!t.view) { printf("no canvas view\n"); return 1; }
	Diagram *dia = app->diagram;
	t.scenario = "startup";
	for(u32 i = 0; i < 6; ++i) it_frame(&t);
	printf("design-it --input-test: %s, %u nodes, %u edges\n", dia->file_path[0] ? dia->file_path : "(no file)", dia->node_count, dia->edge_count);

	s32 node = it_pick_node(dia);
	if(node < 0) { printf("no plain box in the diagram to test with\n"); return 1; }
	DiagramNode *n = &dia->nodes[node];
	f32 ncx = n->x + n->w * 0.5f, ncy = n->y + Min(n->h * 0.5f, n->header_h + 20.0f);
	s32 edge = -1;
	EdgePath ep = {};
	for(u32 e = 0; e < dia->edge_count && edge < 0; ++e) if(dia->edges[e].alive && diagram_edge_route(dia, (s32)e, &ep) && ep.point_count >= 2) edge = (s32)e;
	Rect bounds = diagram_bounds(dia);

	//- right click on a box: its menu, and nothing else
	it_reset(&t, "right click box, esc");
	Vec2f p = it_look_at(&t, ncx, ncy);
	it_move(&t, p.x, p.y);
	it_button(&t, 1, true);
	it_expect(&t, !t.app->card_visible || t.app->card_target != (u32)node + 1, "card appears for the box while the right button is held");
	it_expect(&t, !t.app->connect_live, "connect mode while the right button is held without moving");
	it_button(&t, 1, false); it_frame(&t);
	it_expect(&t, app->overlay == UI_OVERLAY_MENU, "right click on a box opens a menu");
	it_expect(&t, app->active_node == node, "right click selects the box");
	it_key(&t, XKB_KEY_Escape, 0); it_frame(&t);
	it_expect(&t, app->overlay == UI_OVERLAY_NONE, "esc closes the menu");
	it_expect(&t, !app->card_visible, "esc after a right click shows another window (the card)");

	//- the same, when the box's card was already up: it comes back
	it_reset(&t, "left click box, right click it, esc");
	p = it_look_at(&t, ncx, ncy);
	it_click(&t, 0, p.x, p.y);
	b32 card_before = app->card_visible;
	it_expect(&t, app->overlay == UI_OVERLAY_NONE && app->active_node == node, "left click selects the box, no overlay");
	it_click(&t, 1, p.x, p.y);
	it_expect(&t, app->overlay == UI_OVERLAY_MENU, "right click opens the menu");
	it_expect(&t, !app->card_visible, "the card hides while the menu is open");
	it_key(&t, XKB_KEY_Escape, 0); it_frame(&t);
	it_expect(&t, app->overlay == UI_OVERLAY_NONE, "esc closes the menu");
	it_expect(&t, app->card_visible == card_before, "the card that was up before comes back (and only that)");

	//- right click on empty canvas
	it_reset(&t, "right click empty canvas, esc");
	p = it_look_at(&t, bounds.x1 + 600.0f, bounds.y1 + 600.0f);
	it_click(&t, 1, p.x, p.y);
	it_expect(&t, app->overlay == UI_OVERLAY_MENU, "right click on empty canvas opens the canvas menu");
	it_expect(&t, app->active_node < 0 && app->active_edge < 0, "right click on empty canvas selects nothing");
	it_key(&t, XKB_KEY_Escape, 0); it_frame(&t);
	it_expect(&t, app->overlay == UI_OVERLAY_NONE && !app->card_visible, "esc: nothing left open");

	//- right click on a line
	if(edge >= 0) {
		it_reset(&t, "right click line, esc");
		u32   k  = ep.point_count / 2;
		Vec2f a  = ep.points[k - 1], b = ep.points[k];
		p = it_look_at(&t, (a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
		it_click(&t, 1, p.x, p.y);
		b32 on_line = app->active_edge == edge;
		it_expect(&t, app->overlay == UI_OVERLAY_MENU, "right click on a line opens a menu");
		it_key(&t, XKB_KEY_Escape, 0); it_frame(&t);
		it_expect(&t, app->overlay == UI_OVERLAY_NONE, "esc closes it");
		it_expect(&t, !app->card_visible, "esc after right clicking a line shows the card");
		if(!on_line) printf("  note: the line's midpoint hit something else (a label or a box), checked anyway\n");
	}

	//- a click outside an open menu closes it and does nothing else
	it_reset(&t, "menu open, left click elsewhere");
	p = it_look_at(&t, ncx, ncy);
	it_click(&t, 1, p.x, p.y);
	it_click(&t, 0, p.x - 300.0f, p.y + 250.0f);
	it_expect(&t, app->overlay == UI_OVERLAY_NONE, "a click outside closes the menu");
	it_expect(&t, !app->card_visible, "the click that closed the menu also brought up the card");

	//- right drag from a box: a connection, no menu
	it_reset(&t, "right drag from a box");
	p = it_look_at(&t, ncx, ncy);
	it_move(&t, p.x, p.y);
	it_button(&t, 1, true);
	for(u32 i = 1; i <= 6; ++i) it_move(&t, p.x + 25.0f * (f32)i, p.y);
	it_expect(&t, app->connect_live, "dragging with the right button from a box starts a connection");
	it_move(&t, p.x + 1200.0f, p.y + 300.0f);
	it_button(&t, 1, false); it_frame(&t);
	it_expect(&t, app->overlay != UI_OVERLAY_MENU, "a right drag opens the menu on release");
	it_expect(&t, !app->connect_live, "connect mode stays on after the release");
	for(u32 i = 0; i < 3 && app->overlay != UI_OVERLAY_NONE; ++i) it_key(&t, XKB_KEY_Escape, 0);

	//- esc twice, enter on nothing, search open and closed
	it_reset(&t, "keys with nothing open");
	it_key(&t, XKB_KEY_Escape, 0); it_key(&t, XKB_KEY_Escape, 0);
	it_expect(&t, app->overlay == UI_OVERLAY_NONE, "esc with nothing open opens something");
	it_key(&t, XKB_KEY_slash, 0);
	it_expect(&t, app->overlay == UI_OVERLAY_SEARCH, "/ opens search");
	it_key(&t, XKB_KEY_Escape, 0);
	it_expect(&t, app->overlay == UI_OVERLAY_NONE && !app->card_visible, "esc closes search, nothing else");

	u32 scripted_failures = t.failures;
	printf("scripted: %u checks, %u failed\n", t.checks, scripted_failures);

	//- fuzz: random gestures, invariants every frame
	t.scenario = "fuzz";
	u64 seed = 0x9E3779B97F4A7C15ull;
	const char *env_seed = getenv("DESIGN_IT_FUZZ_SEED");
	if(env_seed) seed = strtoull(env_seed, NULL, 0);
	u64 start_seed = seed;
	const char *env_steps = getenv("DESIGN_IT_FUZZ_STEPS");
	u32 steps = env_steps ? (u32)atoi(env_steps) : 3000;
	Rect cr = app->canvas_rect;
	// no q (quit), no ctrl (save writes the file), no text: keys that move, select, open and close
	const u32 keys[] = {XKB_KEY_Escape, XKB_KEY_Escape, XKB_KEY_Return, XKB_KEY_h, XKB_KEY_j, XKB_KEY_k, XKB_KEY_l, XKB_KEY_Up,
	                    XKB_KEY_Down, XKB_KEY_Tab, XKB_KEY_space, XKB_KEY_slash, XKB_KEY_u, XKB_KEY_i, XKB_KEY_Delete, XKB_KEY_f};
	const char *env_wide = getenv("DESIGN_IT_FUZZ_WIDE");
	b32 wide = env_wide && env_wide[0] == '1';
	const u32 wide_keys[] = {XKB_KEY_z, XKB_KEY_r, XKB_KEY_c, XKB_KEY_x, XKB_KEY_v, XKB_KEY_d, XKB_KEY_a, XKB_KEY_Tab, XKB_KEY_w, XKB_KEY_h, XKB_KEY_l,
	                         XKB_KEY_u, XKB_KEY_D, XKB_KEY_H, XKB_KEY_J, XKB_KEY_K, XKB_KEY_L, XKB_KEY_y, XKB_KEY_p, XKB_KEY_P, XKB_KEY_c,
	                         XKB_KEY_s, XKB_KEY_t, XKB_KEY_b, XKB_KEY_I, XKB_KEY_F, XKB_KEY_BackSpace, XKB_KEY_Return, XKB_KEY_q,
	                         XKB_KEY_A, XKB_KEY_m, XKB_KEY_G, XKB_KEY_5, XKB_KEY_Left, XKB_KEY_Right, XKB_KEY_Escape, XKB_KEY_equal, XKB_KEY_minus};
	u32 before = t.failures;
	for(u32 s = 0; s < steps && t.failures - before < 8; ++s) {
		seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17;
		u32 r = (u32)(seed >> 11);
		f32 x = (f32)(r % 1600u), y = (f32)((r >> 11) % 1000u);
		if(r % 5u < 3u) { x = cr.x0 + (f32)(r % (u32)Max(rect_w(cr), 1.0f)); y = cr.y0 + (f32)((r >> 9) % (u32)Max(rect_h(cr), 1.0f)); }
		switch((r >> 20) % (wide ? 14u : 9u)) {
			case 0: case 1: it_log(&t, "move %.0f,%.0f", x, y); it_move(&t, x, y); break;
			case 2: it_click(&t, 0, x, y); break;
			case 3: it_click(&t, 1, x, y); break;
			case 4: { // a drag with some button
				u32 b = (r >> 3) % 3u;
				it_move(&t, x, y); it_button(&t, b, true);
				for(u32 i = 0; i < 4; ++i) it_move(&t, x + (f32)((r >> (i * 4)) % 60u) - 30.0f, y + (f32)((r >> (i * 5)) % 60u) - 30.0f);
				it_button(&t, b, false);
			} break;
			case 5: case 6: it_key(&t, keys[(r >> 6) % ArrayCount(keys)], 0); break;
			case 7: t.in.scroll_y = (f32)((int)((r >> 4) % 5u) - 2); it_log(&t, "wheel %.0f", t.in.scroll_y); it_frame(&t); break;
			case 8: t.in.scroll_px_x = (f32)((int)((r >> 4) % 41u) - 20); t.in.scroll_px_y = (f32)((int)((r >> 9) % 41u) - 20);
			        t.in.scroll_end = ((r >> 15) & 3u) == 0; it_log(&t, "swipe %.0f,%.0f%s", t.in.scroll_px_x, t.in.scroll_px_y, t.in.scroll_end ? " end" : ""); it_frame(&t); break;
			// wide: ctrl / shift shortcuts (undo, redo, copy, paste, duplicate, select all, panels), typed text,
			// double clicks, pinch. never save / open / quit / open links / the command line
			case 9: case 10: it_key(&t, wide_keys[(r >> 6) % ArrayCount(wide_keys)], ((r >> 2) & 1u) ? PLATFORM_MOD_CTRL : 0); break;
			case 11: {
				u32 len = 1 + (r >> 4) % 6u;
				for(u32 i = 0; i < len; ++i) t.in.text[i] = (u8)("abc xyz_09"[(r >> (i * 3)) % 10u]);
				t.in.text_size = len; it_log(&t, "text %.*s", (int)len, (char *)t.in.text); it_frame(&t);
			} break;
			case 12: { // double click
				it_move(&t, x, y); app->last_click_ns = 0;
				it_button(&t, 0, true); it_button(&t, 0, false); it_button(&t, 0, true); it_button(&t, 0, false);
			} break;
			case 13: t.in.pinch = ((f32)((int)((r >> 4) % 21u) - 10)) * 0.05f; it_log(&t, "pinch %.2f", t.in.pinch); it_frame(&t); break;
		}
		// the camera wanders: back to the diagram now and then
		if(s % 200u == 199u) { t.view->cam_fit_pending = true; it_frame(&t); }
	}
	printf("fuzz: %u steps, %u frames, %u failed  (DESIGN_IT_FUZZ_SEED=0x%llx)\n", steps, t.frames, t.failures - before, (unsigned long long)start_seed);
	vk_shutdown(&app->renderer);
	return t.failures ? 1 : 0;
}

//- host main loop

internal int app_run(App *app)
{
	Arena *arena   = app->arena;
	app->scratch   = tls_scratch_arena;
	app->profiler  = global_profiler;
	app->active_node = -1;
	app->active_edge = -1;
	app->drag_view   = -1;
	app->resize_panel = -1;
	app->column_drag_view   = -1;
	app->column_resize_view = -1;
	app->canvas_drag_view   = -1;
	app->canvas_drag_node   = -1;
	app->canvas_hover_node  = -1;
	app->canvas_hover_edge  = -1;
	app->canvas_hover_view  = -1;
	app->shape_tool         = SHAPE_ROUNDED;
	app->line_start_node    = -1;
	app->edit_new_node      = -1;
	app->add_kind           = NODE_STRUCT;
	app->canvas_near_node   = -1;
	app->canvas_hover_marker = -1;
	app->canvas_drag_edge   = -1;
	app->hover      = HoverRef{HOVER_NONE, -1, -1};
	app->hover_next = HoverRef{HOVER_NONE, -1, -1};

	settings_default(&app->settings);
	ui_layout_default(&app->layout);
	app_load_state(app);
	command_history_load(app);

	for(u32 i = 0; i < app->args.set_count; ++i) {
		settings_set(&app->settings, app->args.sets[i]);
	}
	app_apply_settings(app);

	if(app_has_recovery(app)) {
		app->recovery_offered = true;
		app_message(app, "unsaved edits from the last session were kept: :recover brings them back (dropped after a clean exit)");
	}

	if(app->args.open_view[0]) {
		ViewType vt;
		if(view_resolve(app->args.open_view, &vt)) layout_open(&app->layout, (ViewKind)vt.kind, vt.group);
	}

	// Select first non-container node by default so Inspector is immediately populated
	for(u32 i = 0; i < app->diagram->node_count; ++i) {
		if(app->diagram->nodes[i].alive && app->diagram->nodes[i].kind != NODE_MODULE) {
			app->active_node = (s32)i;
			app->diagram->nodes[i].selected = true;
			break;
		}
	}

	// Reset canvas fit pending when loading a fresh diagram from CLI
	for(u32 i = 0; i < UI_MAX_VIEWS; ++i) {
		if(app->layout.views[i].kind == VIEW_CANVAS) app->layout.views[i].cam_fit_pending = true;
	}

	// NOTE: --export=x.png renders offscreen: no window, no display needed (ssh, ci). if the gpu can't do
	// that, the export falls back to a window below
	if(app->args.export_any[0] && path_has_extension(app->args.export_any, ".png") && font_init(arena, &app->fonts)) {
		draw_init(arena, &app->draw);
		app->width = 1024; app->height = 1024; app->scale = 1; app->ui_scale = 1.0f;
		VulkanSurfaceSource none = {VK_SURFACE_SOURCE_NONE, NULL, NULL};
		if(vk_init(&app->renderer, none, 2048, 2048)) {
			png_export_begin(app, app->args.export_any, app->args.export_arg[0] ? (f32)atof(app->args.export_arg) : 2.0f);
			app->png.quit_after = true;
			if(app->png.state == PNG_IDLE) printf("%s\n", app->message);
			PlatformInput none_input = {};
			for(u32 guard = 0; guard < 100000 && !app->quit && app->png.state != PNG_IDLE; ++guard) {
				DrawInstance *mapped = vk_frame_begin(&app->renderer);
				app->draw.instances  = mapped ? mapped : app->draw.own;
				ui_frame(app, &none_input);
				if(!vk_render(&app->renderer, &app->draw, &app->fonts, app->settings.colors[UI_COLOR_BG])) break;
				png_export_collect(app);
			}
			vk_shutdown(&app->renderer);
			return app->png.result[0] && !strncmp(app->png.result, "exported", 8) ? 0 : 1;
		}
		Log("offscreen rendering unavailable (%s), exporting through a window", vk_loader_error);
		MemSetZero(&app->renderer, sizeof(app->renderer));
	}

	if(app->args.bench_zoom) return app_bench_zoom(app, arena);
	if(app->args.links_report) return app_links_report(app);
	if(app->args.input_test) return app_input_test(app, arena);

	WindowParams params = {};
	params.name         = (char *)"design-it";
	params.title        = (char *)"design-it";
	params.width        = UI_WIDTH;
	params.height       = UI_HEIGHT;
	params.min_width    = UI_MIN_WIDTH;
	params.min_height   = UI_MIN_HEIGHT;
	params.layer        = app->args.layer;
	params.anchor       = parse_anchor(app->args.anchor);
	params.margin       = 16;

	app->window = PlatformWindowOpen(arena, params);
	if(!app->window) {
#if PLATFORM_LINUX
		platform_show_error("design-it", "Could not open a window: no Wayland compositor and no X11 display found.");
#else
		platform_show_error("design-it", "Could not open a window.");
#endif
		return 1;
	}
	PlatformWindowSize(app->window, &app->width, &app->height, &app->scale);
	app->ui_scale = PlatformWindowUiScale(app->window);

	if(!font_init(arena, &app->fonts)) {
		platform_show_error("design-it", "Font initialization failed (FreeType could not load the built in font).");
		return 1;
	}
	draw_init(arena, &app->draw);
	profile_arena_register("font run cache", app->fonts.run_arena);

	if(!vk_init(&app->renderer, PlatformWindowSurfaceSource(app->window), app->width * app->scale, app->height * app->scale)) {
		char message[768];
		snprintf(message, sizeof(message), "design-it could not start Vulkan.\n\n%s", vk_loader_error[0] ? vk_loader_error : "vk_init failed");
		platform_show_error("design-it", message);
		PlatformWindowClose(app->window);
		return 1;
	}

	UiCode ui_code   = {};
	ui_code.watch_fd = -1;
#if defined(DESIGN_HOT_RELOAD) && DESIGN_HOT_RELOAD
	ui_code_init(app, &ui_code);
#endif
	app_host_ui_code = &ui_code;
	// NOTE: --export=x.png: draw the tiles, write the file, quit
	b32 png_cli = app->args.export_any[0] && path_has_extension(app->args.export_any, ".png");
	if(!app->message[0]) app_message(app, "F1: help  ·  drop a .dit file onto the window to open it");
	PlatformWindowSetRefresh(app->window, app_live_refresh, app);

	app->last_frame_ns = time_now_ns();
	b32 redraw         = true;
	u32 frame_count    = 0;
	u64 last_render_ns = 0;
	u64 idle_ns        = 0;
	Profiler *profiler = app->profiler;
	u64 next_frame_ns  = 0;

#if PLATFORM_LINUX
	prctl(PR_SET_TIMERSLACK, 1000ul, 0, 0, 0);
#elif PLATFORM_WINDOWS
	timeBeginPeriod(1); // 1ms scheduler granularity for the ms fallback waits
#endif
	u32 fps_count     = 0;
	u64 fps_window_ns = time_now_ns();

	while(!app->quit) {
		++frame_count;
		if(png_cli && frame_count == 4) {
			png_export_begin(app, app->args.export_any, app->args.export_arg[0] ? (f32)atof(app->args.export_arg) : 2.0f);
			app->png.quit_after = true;
			if(app->png.state == PNG_IDLE) { printf("%s\n", app->message); break; }
		}
		if(png_cli) redraw = true;
		const char *shot_frame = getenv("DESIGN_IT_SHOT_FRAME");
		if(app->args.screenshot[0] && frame_count == (shot_frame ? (u32)atoi(shot_frame) : 18u)) {
			app->renderer.capture_path = app->args.screenshot;
		}
		if(app->renderer.captured) break;
		if(app->args.screenshot[0]) redraw = true;

		u64 now_ns   = time_now_ns();
		u32 cap      = app->settings.fps_cap;
		u64 interval = cap ? 1000000000ull / cap : 0;
		b32 visible  = !PlatformWindowSuspended(app->window);
		b32 answered = PlatformWindowFrameReady(app->window);
		b32 hidden   = !answered && now_ns - PlatformWindowFrameRequested(app->window) > 250000000ull;
		b32 ready    = cap ? !hidden : answered;
		s64 timeout  = -1;
		if(visible && ready) {
			if(redraw || app->animating) {
				timeout = (now_ns >= next_frame_ns) ? 0 : (s64)(next_frame_ns - now_ns);
			} else if(app->ticking) {
				u64 tick  = 500000000ull; // 2Hz profiler refresh
				u64 since = now_ns - last_render_ns;
				timeout   = (since >= tick) ? 0 : (s64)(tick - since);
			}
		}

		int           fds[2]    = {wake_main_fd(), ui_code.watch_fd};
		u32           ready_fds = 0;
		PlatformInput input;
		u64           idle_start = time_now_ns();
		if(!PlatformWindowPump(app->window, &input, timeout, fds, 2, &ready_fds)) break;
		idle_ns += time_now_ns() - idle_start;

		profiler->sampling = layout_view_visible(&app->layout, VIEW_PROFILER);
		if(profiler->sampling && time_now_ns() - profiler->sample_ns >= 500000000ull) {
			profile_sample(profiler);
			redraw = true;
		}

		if(time_now_ns() - fps_window_ns >= 1000000000ull) {
			app->fps      = (f32)fps_count * 1e9f / (f32)(time_now_ns() - fps_window_ns);
			fps_count     = 0;
			fps_window_ns = time_now_ns();
		}

		b32 woke = wake_main_drain();
		if(woke || input.changed) redraw = true;
#if defined(DESIGN_HOT_RELOAD) && DESIGN_HOT_RELOAD
		if(ui_code_poll(app, &ui_code)) redraw = true;
#endif
		if(PlatformWindowTakeResized(app->window) || app->renderer.swapchain_dirty) {
			redraw = true;
			PlatformWindowSize(app->window, &app->width, &app->height, &app->scale);
			vk_resize(&app->renderer, app->width * app->scale, app->height * app->scale);
		}

		u64 now            = time_now_ns();
		app->dt            = Min((f32)((f64)(now - app->last_frame_ns) / 1e9), 0.1f);
		app->last_frame_ns = now;
		app->time         += app->dt;

		b32 can_present = ready && visible && time_now_ns() >= next_frame_ns;
		if(!((redraw || app->animating) && can_present) && !input.changed) continue;

		app_host_last_input = input;
		app->ui_scale       = PlatformWindowUiScale(app->window);
		u64           frame_start = time_now_ns();
		DrawInstance *mapped      = can_present ? vk_frame_begin(&app->renderer) : NULL;
		app->draw.instances       = mapped ? mapped : app->draw.own;
		if(ui_code.frame) ui_code.frame(app, &input, wake_main_fd());
		else              ui_frame(app, &input);
		u64 ui_end = time_now_ns();

		redraw = redraw || app->animating;
		if(redraw && can_present) {
			u32 clear = PlatformWindowIsLayer(app->window) ? 0x0B0B0B00u : app->settings.colors[UI_COLOR_BG];
			PlatformWindowRequestFrame(app->window);
			redraw         = false;
			last_render_ns = time_now_ns();
			next_frame_ns  = (last_render_ns - next_frame_ns > interval) ? last_render_ns + interval : next_frame_ns + interval;
			if(!vk_render(&app->renderer, &app->draw, &app->fonts, clear)) {
				PlatformWindowCancelFrame(app->window);
				redraw = true;
			}
			png_export_collect(app);
			u64 frame_end = time_now_ns();
			f32 ms        = (f32)((f64)(frame_end - frame_start) / 1e6);
			app->frame_ms = (app->frame_ms == 0) ? ms : app->frame_ms * 0.95f + ms * 0.05f;
			profile_frame(profiler, ms, (f32)((f64)(ui_end - frame_start) / 1e6), (f32)((f64)(frame_end - ui_end) / 1e6), (f32)((f64)idle_ns / 1e6));
			idle_ns = 0;
			++fps_count;
		}
	}

	// NOTE: closing the window (or :q!) with unsaved edits keeps a copy for :recover, an exit
	// without any drops a copy this run already offered
	if(app->diagram->dirty && !png_cli && !app->args.screenshot[0]) app_write_recovery(app);
	else if(app->recovery_offered) app_drop_recovery(app);
	app_save_state(app);
#if defined(DESIGN_HOT_RELOAD) && DESIGN_HOT_RELOAD
	ui_code_shutdown(&ui_code);
#endif
	vk_shutdown(&app->renderer);
	PlatformWindowClose(app->window);
	return 0;
}

#endif // !DESIGN_UI_DLL

#if defined(DESIGN_UI_DLL) && DESIGN_UI_DLL

#if PLATFORM_WINDOWS
#define DESIGN_UI_EXPORT __declspec(dllexport)
#else
#define DESIGN_UI_EXPORT __attribute__((visibility("default")))
#endif

extern "C" {
DESIGN_UI_EXPORT u64 design_ui_app_size = DESIGN_UI_SIGNATURE;
}

extern "C" DESIGN_UI_EXPORT void design_ui_frame(App *app, PlatformInput *input, int wake_fd)
{
	global_wake_fd    = wake_fd;
	tls_scratch_arena = app->scratch;
	ui_frame(app, input);
}

#else

ENTRYPOINT(argc, argv)
{
	Arena *arena      = ArenaCreate(MiB(64));
	tls_scratch_arena = ArenaCreate(MiB(64));
	profile_arena_register("main", arena);
	profile_thread_register("main (ui)");

	AppArgs args;
	app_parse_args(&args, argc, argv);
	wake_main_init();

	String8  data_dir = app_data_dir(arena);
	Diagram *diagram  = PushStructAligned(arena, Diagram);
	diagram_init(arena, diagram);

	if(args.scan_path[0]) {
		diagram_scan_cpp(diagram, args.scan_path);
	} else if(args.open_file[0]) {
		if(!diagram_load_file(diagram, args.open_file)) {
			fprintf(stderr, "failed to load %s, starting with default template\n", args.open_file);
			diagram_load_template(diagram, "arch");
		}
	} else if(args.template_name[0]) {
		if(!diagram_load_template(diagram, args.template_name)) {
			fprintf(stderr, "unknown template %s, using arch\n", args.template_name);
			diagram_load_template(diagram, "arch");
		}
	} else {
		// NOTE: no arguments: the file open last time, else the showcase
		b32  headless = args.export_any[0] || args.export_svg[0] || args.screenshot[0];
		char last_path[1100], last[1024] = {};
		snprintf(last_path, sizeof(last_path), Str8Fmt "/last_file", Str8Arg(data_dir));
		String8 prev = headless ? str8_zero() : FileLoad(arena, str8(last_path));
		if(prev.size && prev.size < sizeof(last)) MemCpy(last, prev.data, prev.size);
		if(!last[0] || !diagram_load_file(diagram, last)) diagram_load_template(diagram, "arch");
	}

	// Headless exports (no window needed), png renders through the window below
	if(args.export_any[0] && !path_has_extension(args.export_any, ".png")) {
		Settings s;
		settings_default(&s);
		for(u32 i = 0; i < args.set_count; ++i) settings_set(&s, args.sets[i]);
		char message[256];
		b32 ok = diagram_export_by_extension(diagram, args.export_any, args.export_arg, s.colors, message, sizeof(message));
		printf("%s\n", message);
		return ok ? 0 : 1;
	}
	if(args.export_svg[0]) {
		Settings s;
		settings_default(&s);
		for(u32 i = 0; i < args.set_count; ++i) settings_set(&s, args.sets[i]);
		b32 ok = diagram_export_svg(diagram, args.export_svg, s.colors);
		printf("%s %s (%u nodes, %u edges)\n", ok ? "exported" : "failed to export", args.export_svg, diagram->live_nodes, diagram->live_edges);
		return ok ? 0 : 1;
	}

	App *app      = PushStructAligned(arena, App);
	app->arena    = arena;
	app->args     = args;
	app->data_dir = data_dir;
	app->diagram  = diagram;
	return app_run(app);
}

#endif
