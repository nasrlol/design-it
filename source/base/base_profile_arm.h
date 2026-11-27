#ifndef BASE_PROFILE_ARM_H
#define BASE_PROFILE_ARM_H

// NOTE: the arm generic timer: cntvct_el0 ticks at cntfrq_el0 hz (24 MHz on apple silicon, often
// 19.2 / 25 / 54 MHz elsewhere), readable from user space on linux, macos and windows.

internal inline u64 ReadCPUTimer(void);
internal inline u64 ReadCPUTimerFreq(void);

#endif
