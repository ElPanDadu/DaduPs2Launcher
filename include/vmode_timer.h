#ifndef __VMODE_TIMER_H
#define __VMODE_TIMER_H

#include <stdint.h>

// Video mode confirmation timeout (10 seconds) and initial input grace window (350 ms)
#define VMODE_CONFIRM_TIMEOUT_MS 10000U
#define VMODE_CONFIRM_GRACE_MS   350U

static inline uint64_t vmodeTimerElapsedTicks(uint64_t startTicks, uint64_t nowTicks)
{
    return nowTicks - startTicks;
}

static inline int vmodeTimerExpired(uint64_t startTicks, uint64_t nowTicks, uint64_t timeoutTicks)
{
    return vmodeTimerElapsedTicks(startTicks, nowTicks) >= timeoutTicks;
}

static inline int vmodeTimerInGracePeriod(uint64_t startTicks, uint64_t nowTicks, uint64_t graceTicks)
{
    return vmodeTimerElapsedTicks(startTicks, nowTicks) < graceTicks;
}

static inline int vmodeTimerSecondsLeft(uint64_t startTicks, uint64_t nowTicks, uint64_t timeoutTicks, uint64_t ticksPerSec)
{
    uint64_t elapsed;
    uint64_t remaining;

    if (ticksPerSec == 0 || timeoutTicks == 0)
        return 0;

    elapsed = vmodeTimerElapsedTicks(startTicks, nowTicks);
    if (elapsed >= timeoutTicks)
        return 0;

    remaining = timeoutTicks - elapsed;
    return (int)((remaining + ticksPerSec - 1ULL) / ticksPerSec);
}

#endif
