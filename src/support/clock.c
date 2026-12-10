#include "support/clock.h"

#if defined(_WIN32)
#  include <windows.h>
#else
#  include <time.h>
#endif

double yamd_clock_system(void) {
#if defined(_WIN32)
    static LARGE_INTEGER freq;
    LARGE_INTEGER now;
    if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    return (double)now.QuadPart / (double)freq.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
#endif
}

static yamd_now_fn g_now_fn;
static void *g_now_user;

void yamd_clock_set(yamd_now_fn fn, void *user) {
    g_now_fn = fn;
    g_now_user = user;
}

double yamd_clock_now(void) {
    return g_now_fn ? g_now_fn(g_now_user) : yamd_clock_system();
}
