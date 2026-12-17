/* Test fixture for canceling a process tree on Windows (TC-IMG-111).
 *
 *   yamd_upload_tree --parent <started> <done>
 *
 * starts itself as `--child`, which writes <started>, waits about two seconds
 * and writes <done>. The parent waits for the child. Cancelling the parent's
 * Job Object must terminate both; without tree termination the child survives
 * and writes <done> after the parent is gone.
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

int main(int argc, char **argv) {
    if (argc >= 4 && strcmp(argv[1], "--child") == 0) {
        if (!write_marker(argv[2])) return 2;
        sleep_ms(2000);
        if (!write_marker(argv[3])) return 3;
        return 0;
    }
    if (argc >= 4 && strcmp(argv[1], "--parent") == 0) {
#if defined(_WIN32)
        char cmdline[4096];
        STARTUPINFOA si;
        PROCESS_INFORMATION pi;
        if (snprintf(cmdline, sizeof cmdline, "\"%s\" --child \"%s\" \"%s\"", argv[0],
                     argv[2], argv[3]) >= (int)sizeof cmdline)
            return 2;
        memset(&si, 0, sizeof si);
        si.cb = sizeof si;
        memset(&pi, 0, sizeof pi);
        if (!CreateProcessA(argv[0], cmdline, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL,
                            &si, &pi))
            return 4;
        (void)WaitForSingleObject(pi.hProcess, INFINITE);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 0;
#else
        pid_t pid = fork();
        if (pid < 0) return 4;
        if (pid == 0) {
            execl(argv[0], argv[0], "--child", argv[2], argv[3], (char *)NULL);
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
    return 2;
}
