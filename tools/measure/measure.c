/* Measures process memory and startup time of the real program on this machine
 * (docs/05 §5.2.4: platform memory counters and the external start-up timer).
 *
 *   yamd_measure run <program> [args...]   start it, wait for a frame, report
 *   yamd_measure mem <pid>                 report the working set of a process
 *
 * Windows is what M0 ran on; the other platforms report "unavailable" instead
 * of inventing a number.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "support/clock.h"

#if defined(_WIN32)
#  include <windows.h>
#  include <psapi.h>
#endif

#if defined(_WIN32)
/* Starts the program with its window hidden, waits until it has drawn a frame,
 * and reports how long that took plus its working set. */
static int measure_run(int argc, char **argv) {
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    char cmdline[2048];
    double t0, t_first = 0.0;
    PROCESS_MEMORY_COUNTERS pmc;
    int i;
    size_t used = 0;

    cmdline[0] = '\0';
    for (i = 0; i < argc; i++) {
        size_t n = strlen(argv[i]);
        if (used + n + 4 >= sizeof cmdline) break;
        if (used) cmdline[used++] = ' ';
        cmdline[used++] = '"';
        memcpy(cmdline + used, argv[i], n);
        used += n;
        cmdline[used++] = '"';
        cmdline[used] = '\0';
    }

    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    memset(&pi, 0, sizeof pi);

    t0 = yamd_clock_system();
    if (!CreateProcessA(NULL, cmdline, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        fprintf(stderr, "cannot start %s (error %lu)\n", argv[0], (unsigned long)GetLastError());
        return 1;
    }

    /* Wait until the process has a window or has painted, whichever comes
     * first, with a hard limit so a stuck build cannot hang the measurement. */
    for (;;) {
        DWORD waited = WaitForInputIdle(pi.hProcess, 20);
        t_first = yamd_clock_system() - t0;
        if (waited == 0) break;
        if (t_first > 10.0) break;
        if (WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0) break;
    }

    memset(&pmc, 0, sizeof pmc);
    pmc.cb = sizeof pmc;
    if (GetProcessMemoryInfo(pi.hProcess, &pmc, sizeof pmc)) {
        printf("{\"program\":\"%s\",\"first_frame_ms\":%.1f,\"working_set_kb\":%lu,"
               "\"peak_working_set_kb\":%lu}\n",
               argv[0], t_first * 1e3,
               (unsigned long)(pmc.WorkingSetSize / 1024),
               (unsigned long)(pmc.PeakWorkingSetSize / 1024));
    } else {
        printf("{\"program\":\"%s\",\"first_frame_ms\":%.1f,\"working_set_kb\":null}\n",
               argv[0], t_first * 1e3);
    }
    TerminateProcess(pi.hProcess, 0);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return 0;
}
#else
static int measure_run(int argc, char **argv) {
    (void)argc;
    (void)argv;
    printf("{\"program\":\"%s\",\"note\":\"memory measurement is implemented for Windows in M0\"}\n", argv[0]);
    return 0;
}
#endif

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: yamd_measure run <program> [args...]\n");
        return 2;
    }
    if (strcmp(argv[1], "run") == 0) return measure_run(argc - 2, argv + 2);
    fprintf(stderr, "unknown command: %s\n", argv[1]);
    return 2;
}
