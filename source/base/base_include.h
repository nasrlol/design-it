#ifndef BASE_INCLUDE_H
#define BASE_INCLUDE_H

// NOTE: glibc >= 2.38 redirects strtol & co to __isoc23_* when _GNU_SOURCE is on (g++ always
// turns it on), which makes the binary refuse to start on any older glibc. opt out so release
// builds run on glibc 2.35+ (ubuntu 22.04, debian 12).
#if defined(__linux__)
#include <features.h>
#undef __GLIBC_USE_C2X_STRTOL
#define __GLIBC_USE_C2X_STRTOL 0
#undef __GLIBC_USE_C23_STRTOL
#define __GLIBC_USE_C23_STRTOL 0
#endif

#if defined(__APPLE__)
#define PLATFORM_APPLE 1
#include <TargetConditionals.h>
#if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
#define PLATFORM_IOS 1
#endif
#elif defined(__linux__)
#define PLATFORM_LINUX 1
#elif defined(_WIN32)
#define PLATFORM_WINDOWS 1
#else
#error Unsupported platform
#endif // platform definitions

#ifndef PLATFORM_APPLE
#define PLATFORM_APPLE 0
#endif
#ifndef PLATFORM_IOS
#define PLATFORM_IOS 0
#endif
#ifndef PLATFORM_LINUX
#define PLATFORM_LINUX 0
#endif
#ifndef PLATFORM_WINDOWS
#define PLATFORM_WINDOWS 0
#endif
#ifndef DEBUG
#define DEBUG 0
#endif

#if PLATFORM_LINUX || PLATFORM_APPLE
#include <unistd.h>
#include <dirent.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <fcntl.h>
#include <dlfcn.h>
#include <signal.h>
#if PLATFORM_LINUX
#include <link.h>
#endif
#include <execinfo.h>
#include <pthread.h>
#include <stdlib.h>
#include <limits.h>
#if PLATFORM_APPLE
#include <mach-o/dyld.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <libkern/OSByteOrder.h>
extern char **environ;
#endif

#elif PLATFORM_WINDOWS
// NOTE: windows 10+. WaitOnAddress (futex), high resolution waitable timers, per monitor dpi v2
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <io.h>
#include <direct.h>
#include <process.h>
#include <sys/stat.h>
#include <stdlib.h>
#undef interface
#endif // PLATFORM_LINUX - PLATFORM_WINDOWS

//-
#include <time.h>
#include <string.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <errno.h>
#include <math.h>

//-
#include "base_core.h"
#include "base_embed.h"
#include "base_memory.h"

#include "base_arena.h"
#include "base_stack.h"
#include "base_string.h"
#include "base_thread.h"
#include "base_math.h"
#include "base_profile.h"

// NOTE: the *_linux files are plain posix (mmap, pthreads, open/read), macos uses them too
#if PLATFORM_LINUX || PLATFORM_APPLE
#include "base_arena_linux.h"
#include "base_stack_linux.h"
#include "base_thread_linux.h"
#include "base_platform_linux.h"
#elif PLATFORM_WINDOWS
#include "base_arena_win32.h"
#include "base_stack_win32.h"
#include "base_thread_win32.h"
#include "base_platform_win32.h"
#else
#error unsupported platform
#endif

#if ARCH_x86_64
#include "base_profile_x64.h"
#elif ARCH_ARM
#include "base_profile_arm.h"
#endif

#include "base_memory.cpp"
#include "base_arena.cpp"
#include "base_stack.cpp"
#include "base_string.cpp"
#include "base_math.cpp"
#include "base_simd.cpp"

#if PLATFORM_LINUX || PLATFORM_APPLE
#include "base_arena_linux.cpp"
#include "base_stack_linux.cpp"
#include "base_thread_linux.cpp"
#include "base_platform_linux.cpp"
#elif PLATFORM_WINDOWS
#include "base_arena_win32.cpp"
#include "base_stack_win32.cpp"
#include "base_thread_win32.cpp"
#include "base_platform_win32.cpp"
#endif

#if ARCH_x86_64
#include "base_profile_x64.cpp"
#elif ARCH_ARM
#include "base_profile_arm.cpp"
#else
#error platform not supported for profiling
#endif

#include "base_rand.cpp"

#endif // BASE_INCLUDE_H
