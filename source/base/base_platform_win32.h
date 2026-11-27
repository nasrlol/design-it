#ifndef BASE_PLATFORM_WIN32_H
#define BASE_PLATFORM_WIN32_H

// NOTE: mirrors base_platform_linux.h so everything above base sees the same macros:
// FileLoad / FileWrite / FileExists(arena, path) / FileDelete / DirLoadFileNames / ReadSelf,
// LibraryLoad / LibraryProcLoad / LibraryClose, Log / OSExit and ENTRYPOINT(argc, argv).
// paths are utf-8 and get converted to utf-16 for the W apis.

//- posix names the rest of the code uses
#define strcasecmp  _stricmp
#define strncasecmp _strnicmp
#define access      _access
#ifndef F_OK
#define F_OK 0
#endif
#ifndef R_OK
#define R_OK 4
#endif
#ifndef PATH_MAX
#define PATH_MAX MAX_PATH
#endif

//- types

typedef void(LibSym)(void *);

typedef struct SharedLibrary SharedLibrary;
struct SharedLibrary {
	void   *mem; // HMODULE
	cstring name;
};

#define LibraryLoad(arena, path)       win32_load_shared_library(arena, path)
#define LibraryProcLoad(library, name) win32_shared_library_get_proc_from_name(library, name)
#define LibraryClose(library)          win32_shared_library_close(library)

//- shared libraries
internal SharedLibrary win32_load_shared_library(Arena *arena, String8 path);
internal void         *win32_shared_library_get_proc_from_name(SharedLibrary *library, const char *name);
internal int           win32_shared_library_close(SharedLibrary *library);

//- utf-8 <-> utf-16
// NOTE: returns the number of WCHARs written, excluding the terminator. out is always terminated.
internal int win32_utf8_to_wide(const char *utf8, s64 utf8_size, WCHAR *out, int out_count);
internal int win32_wide_to_utf8(const WCHAR *wide, s64 wide_count, char *out, int out_size);

//- file i/o
internal b32          win32_file_write(String8 data, String8 path);
internal String8      win32_file_load(Arena *arena, String8 path);
internal b32          win32_file_exists(Arena *arena, String8 path);
internal b32          win32_delete_file(Arena *arena, String8 path);
internal String8      win32_read_self(Arena *arena);
internal String8List *win32_open_dir(Arena *arena, String8 *path);

internal void win32_os_exit(int code);
internal void win32_log_with_args(const char *format, ...);

#define FileLoad(arena, path)         win32_file_load(arena, path)
#define FileWrite(data, path)         win32_file_write(data, path)
#define FileExists(arena, path)       win32_file_exists(arena, path)
#define DirLoadFileNames(arena, path) win32_open_dir(arena, path)
#define ReadSelf(arena)               win32_read_self(arena)
#define FileDelete(arena, path)       win32_delete_file(arena, path)

#define LogBacktrace ((void)0)

#if DEBUG
#define OSExit(code)     win32_os_exit(code)
#define Log(...)         win32_log_with_args(__VA_ARGS__)
#define LogStr8(message) Log(Str8Fmt, Str8Arg(message))
#else
#define OSExit(code)     Unused(code)
#define Log(...)         ((void)0)
#define LogStr8(message) ((void)0)
#endif

//- entrypoint
// NOTE: always a plain main(). release builds link /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup so
// no console pops up but argc/argv still work. win32_utf8_args swaps argv for utf-8 copies.

internal char **win32_utf8_args(int *argc, char **argv);

#define ENTRYPOINT_1(unused) int main(void)
#define ENTRYPOINT_2(argc, args)                                         \
	internal int win32_main(int argc, char **args);                      \
	int          main(int argc, char **args)                             \
	{                                                                    \
		args = win32_utf8_args(&argc, args);                             \
		return win32_main(argc, args);                                   \
	}                                                                    \
	internal int win32_main(int argc, char **args)

#define ENTRYPOINT_PICK(_1, _2, NAME, ...) NAME
#define ENTRYPOINT(...) ENTRYPOINT_PICK(__VA_ARGS__, ENTRYPOINT_2, ENTRYPOINT_1, )(__VA_ARGS__)

#endif // BASE_PLATFORM_WIN32_H
