/* Test fixture for canceling a process tree on Windows (TC-IMG-111).
 *
 *   yamd_upload_tree --child <started> <done>
 *   yamd_upload_tree --parent <started> <done>
 *   yamd_upload_tree --parent-breakaway <started> <done> <escaped>
 *
 * `--child` writes <started>, waits about 1.2 seconds and writes <done>.
 * `--parent` starts itself as `--child` and waits. `--parent-breakaway` first
 * tries to start the child with CREATE_BREAKAWAY_FROM_JOB: the Job Object must
 * refuse that (no escape marker); if it fails, the parent starts a normal
 * child. When the Job is disabled for the fallback test, the breakaway
 * succeeds (writes <escaped>) and the snapshot tree kill must still terminate
 * the escaped child so <done> never appears.
 */
#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#  include <windows.h>
#else
#  include <sys/wait.h>
#  include <time.h>
#  include <unistd.h>
#endif

static int write_marker(const char *path) {
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    fputs("x\n", f);
    return fclose(f) == 0;
}

static void sleep_ms(int ms) {
#if defined(_WIN32)
    Sleep((DWORD)ms);
#else
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
#endif
}

static int run_parent(const char *exe, const char *started, const char *done,
                      const char *escaped, int try_breakaway) {
#if defined(_WIN32)
    char cmdline[4096];
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    if (snprintf(cmdline, sizeof cmdline, "\"%s\" --child \"%s\" \"%s\"", exe, started, done) >=
        (int)sizeof cmdline)
        return 2;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    memset(&pi, 0, sizeof pi);
    if (try_breakaway) {
        if (CreateProcessA(exe, cmdline, NULL, NULL, FALSE,
                           CREATE_NO_WINDOW | CREATE_BREAKAWAY_FROM_JOB, NULL, NULL, &si, &pi)) {
            if (escaped) (void)write_marker(escaped);
            (void)WaitForSingleObject(pi.hProcess, INFINITE);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            return 0;
        }
    }
    memset(&pi, 0, sizeof pi);
    if (!CreateProcessA(exe, cmdline, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi))
        return 4;
    (void)WaitForSingleObject(pi.hProcess, INFINITE);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
#else
    pid_t pid;
    (void)escaped;
    (void)try_breakaway;
    pid = fork();
    if (pid < 0) return 4;
    if (pid == 0) {
        execl(exe, exe, "--child", started, done, (char *)NULL);
        _exit(127);
    }
    {
        int status = 0;
        while (waitpid(pid, &status, 0) < 0) {
        }
    }
    return 0;
#endif
}

int main(int argc, char **argv) {
    if (argc >= 4 && strcmp(argv[1], "--child") == 0) {
        if (!write_marker(argv[2])) return 2;
        sleep_ms(1200);
        if (!write_marker(argv[3])) return 3;
        return 0;
    }
    if (argc >= 4 && strcmp(argv[1], "--parent") == 0)
        return run_parent(argv[0], argv[2], argv[3], NULL, 0);
    if (argc >= 5 && strcmp(argv[1], "--parent-breakaway") == 0)
        return run_parent(argv[0], argv[2], argv[3], argv[4], 1);
    return 2;
}
