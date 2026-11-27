internal inline u64 ReadCPUTimer(void)
{
#if COMPILER_MSVC
	return (u64)_ReadStatusReg(ARM64_SYSREG(3, 3, 14, 0, 2)); // CNTVCT_EL0
#else
	u64 value;
	__asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(value)::"memory");
	return value;
#endif
}

internal inline u64 ReadCPUTimerFreq(void)
{
#if COMPILER_MSVC
	return (u64)_ReadStatusReg(ARM64_SYSREG(3, 3, 14, 0, 0)); // CNTFRQ_EL0
#else
	u64 value;
	__asm__ volatile("mrs %0, cntfrq_el0" : "=r"(value));
	return value;
#endif
}
