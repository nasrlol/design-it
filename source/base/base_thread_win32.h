#ifndef BASE_THREAD_WIN32_H
#define BASE_THREAD_WIN32_H

//- os implementations for threading (win32)
// NOTE: same api as base_thread_linux.cpp, the HANDLE lives in Thread.data[0]

internal Thread thread_launch(Arena *arena, ThreadProc *proc, void *param);

#endif // BASE_THREAD_WIN32_H
