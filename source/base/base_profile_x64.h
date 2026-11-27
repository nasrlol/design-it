#ifndef BASE_PROFILE_X64_H
#define BASE_PROFILE_X64_H

// NOTE: rdtsc. invariant on every x86-64 cpu of the last ~15 years (constant rate, not the core
// clock), the rate has no architectural register so ReadCPUTimerFreq calibrates it once.

internal inline u64 ReadCPUTimer(void);
internal u64        ReadCPUTimerFreq(void);

#endif
