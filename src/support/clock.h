/* Support code the whole application shares: the clock, the frame arena, the
 * trace points and the log. Each is small enough to live in one file and has
 * no dependency on CUI or on the window.
 */
#ifndef YAMD_SUPPORT_CLOCK_H
#define YAMD_SUPPORT_CLOCK_H

#include <stdint.h>

/* A monotonic clock in seconds. Tests replace it with one they advance by hand
 * (docs/06 §6.3.2 "可推进的时钟"), so nothing outside this interface reads the
 * system time. */
typedef double (*yamd_now_fn)(void *user);

void yamd_clock_set(yamd_now_fn fn, void *user);
double yamd_clock_now(void);

/* The system's monotonic clock, in seconds. */
double yamd_clock_system(void);

#endif /* YAMD_SUPPORT_CLOCK_H */
