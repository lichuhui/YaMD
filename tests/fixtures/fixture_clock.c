#include "fixture_clock.h"

#include "support/clock.h"

#include <stddef.h>

static double g_now;

static double fixture_now(void *user) {
    (void)user;
    return g_now;
}

void yamd_fixture_clock_install(void) {
    g_now = 0.0;
    yamd_clock_set(fixture_now, NULL);
}

void yamd_fixture_clock_uninstall(void) {
    yamd_clock_set(NULL, NULL);
}

void yamd_fixture_clock_advance(double seconds) {
    g_now += seconds;
}

void yamd_fixture_clock_set(double seconds) {
    g_now = seconds;
}

double yamd_fixture_clock_value(void) { return g_now; }
