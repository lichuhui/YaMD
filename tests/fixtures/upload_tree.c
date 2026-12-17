/* Test fixture for canceling a process tree on Windows (TC-IMG-111).
 *
 *   yamd_upload_tree --child <started> <done>
 *   yamd_upload_tree --parent <started> <done>
 *   yamd_upload_tree --parent-breakaway <started> <done> <escaped>
 *   yamd_upload_tree --parent-pidfile <started> <done> <pidfile>
 *   yamd_upload_tree --parent-spoof <started> <done> <escaped>
 *
 * `--child` writes <started>, waits about 1.2 seconds and writes <done>.
 * `--parent` starts itself as `--child` and waits. `--parent-breakaway` first
 * tries to start the child with CREATE_BREAKAWAY_FROM_JOB; success writes
 * <escaped> and the snapshot tree kill must still terminate the child so
 * <done> never appears. `--parent-pidfile` writes the child PID to <pidfile>
 * before waiting (used to target the permission-retry path). `--parent-spoof`
 * starts the child with PROC_THREAD_ATTRIBUTE_PARENT_PROCESS pointing at this
 * fixture's own parent (the test process, outside the command tree): success
 * writes <escaped>, the child's parent PID is outside the tree and it inherits
 * the test process's Job, so only the per-command environment tag can find
 * and terminate it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <windows.h>
#  include <tlhelp32.h>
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

static int write_pidfile(const char *path, unsigned long pid) {
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    if (fprintf(f, "%lu\n", pid) < 0) {
        fclose(f);
        return 0;
    }
    return fclose(f) == 0;
}

static int run_parent(const char *exe, const char *started, const char *done,
                      const char *escaped, int try_breakaway, const char *pidfile) {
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
            if (pidfile && !write_pidfile(pidfile, (unsigned long)pi.dwProcessId)) {
                (void)TerminateProcess(pi.hProcess, 1);
                WaitForSingleObject(pi.hProcess, 1000);
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
                return 5;
            }
            (void)WaitForSingleObject(pi.hProcess, INFINITE);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            return 0;
        }
    }
    memset(&pi, 0, sizeof pi);
    if (!CreateProcessA(exe, cmdline, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi))
        return 4;
    if (pidfile && !write_pidfile(pidfile, (unsigned long)pi.dwProcessId)) {
        (void)TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 1000);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return 5;
    }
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
    if (pidfile && !write_pidfile(pidfile, (unsigned long)pid)) return 5;
    {
        int status = 0;
        while (waitpid(pid, &status, 0) < 0) {
        }
    }
    return 0;
#endif
}

#if defined(_WIN32)
static unsigned long own_parent_pid(void) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32 pe;
    unsigned long parent = 0;
    DWORD self = GetCurrentProcessId();
    if (snap == INVALID_HANDLE_VALUE) return 0;
    memset(&pe, 0, sizeof pe);
    pe.dwSize = (DWORD)sizeof pe;
    if (Process32First(snap, &pe)) {
        do {
            if (pe.th32ProcessID == self) {
                parent = (unsigned long)pe.th32ParentProcessID;
                break;
            }
        } while (Process32Next(snap, &pe));
    }
    CloseHandle(snap);
    return parent;
}
#endif

/* Starts the child with PROC_THREAD_ATTRIBUTE_PARENT_PROCESS targeting this
 * fixture's own parent (the test process). The child's PPID is then outside
 * the command tree and it inherits the target's Job instead of the job created
 * for the upload command; the environment still comes from this process. */
static int run_parent_spoof(const char *exe, const char *started, const char *done,
                            const char *escaped) {
#if defined(_WIN32)
    char cmdline[4096];
    HANDLE parent;
    LPPROC_THREAD_ATTRIBUTE_LIST list;
    SIZE_T size = 0;
    STARTUPINFOEXA si;
    PROCESS_INFORMATION pi;
    unsigned long parent_pid = own_parent_pid();
    int rc = 0;
    if (!parent_pid) return 5;
    parent = OpenProcess(PROCESS_CREATE_PROCESS, FALSE, (DWORD)parent_pid);
    if (!parent) return 6;
    InitializeProcThreadAttributeList(NULL, 1, 0, &size);
    list = (LPPROC_THREAD_ATTRIBUTE_LIST)malloc(size);
    if (!list) {
        CloseHandle(parent);
        return 7;
    }
    if (!InitializeProcThreadAttributeList(list, 1, 0, &size) ||
        !UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_PARENT_PROCESS, &parent,
                                   sizeof parent, NULL, NULL)) {
        free(list);
        CloseHandle(parent);
        return 7;
    }
    if (snprintf(cmdline, sizeof cmdline, "\"%s\" --child \"%s\" \"%s\"", exe, started, done) >=
        (int)sizeof cmdline) {
        DeleteProcThreadAttributeList(list);
        free(list);
        CloseHandle(parent);
        return 2;
    }
    memset(&si, 0, sizeof si);
    si.StartupInfo.cb = (DWORD)sizeof si;
    si.lpAttributeList = list;
    memset(&pi, 0, sizeof pi);
    if (CreateProcessA(exe, cmdline, NULL, NULL, FALSE,
                       EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, NULL, NULL,
                       &si.StartupInfo, &pi)) {
        if (escaped) (void)write_marker(escaped);
        (void)WaitForSingleObject(pi.hProcess, INFINITE);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    } else {
        rc = 4;
    }
    DeleteProcThreadAttributeList(list);
    free(list);
    CloseHandle(parent);
    return rc;
#else
    (void)escaped;
    return run_parent(exe, started, done, NULL, 0, NULL);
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
        return run_parent(argv[0], argv[2], argv[3], NULL, 0, NULL);
    if (argc >= 5 && strcmp(argv[1], "--parent-breakaway") == 0)
        return run_parent(argv[0], argv[2], argv[3], argv[4], 1, NULL);
    if (argc >= 5 && strcmp(argv[1], "--parent-pidfile") == 0)
        return run_parent(argv[0], argv[2], argv[3], NULL, 0, argv[4]);
    if (argc >= 5 && strcmp(argv[1], "--parent-spoof") == 0)
        return run_parent_spoof(argv[0], argv[2], argv[3], argv[4]);
    return 2;
}
