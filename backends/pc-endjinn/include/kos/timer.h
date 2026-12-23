#ifndef PC_ENDJINN_KOS_TIMER_H
#define PC_ENDJINN_KOS_TIMER_H

#include <arch/timer.h>

/* KOS's split form: whole seconds and the nanoseconds past them. */
static inline void timer_ns_gettime(uint32_t *secs, uint32_t *nsecs) {
  const uint64_t ns = timer_ns_gettime64();
  if (secs) *secs = (uint32_t)(ns / 1000000000u);
  if (nsecs) *nsecs = (uint32_t)(ns % 1000000000u);
}

#endif
