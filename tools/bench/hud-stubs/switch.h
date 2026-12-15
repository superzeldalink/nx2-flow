// Host shims for hud_test.c only. The test clock counts nanoseconds.
#pragma once
#include <stdint.h>
enum { InfoType_TotalMemorySize, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE };
static uint64_t ticks;
static uint16_t tls[129];
static unsigned queries;
static inline void *armGetTls(void) { return tls; }
static inline uint64_t armGetSystemTick(void) { return ticks; }
static inline uint64_t armTicksToNs(uint64_t n) { return n; }
static inline uint64_t armNsToTicks(uint64_t n) { return n; }
static inline int svcGetInfo(uint64_t *v, int which, int handle, int sub) {
    (void)handle;
    (void)sub;
    ++queries;
    *v = (which ? 6000ull : 6869ull) << 20;
    return 0;
}
