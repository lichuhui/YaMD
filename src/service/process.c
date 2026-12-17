#include "service/process.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#  include <windows.h>
#else
#  include <unistd.h>
#  if defined(__APPLE__)
#    include <mach-o/dyld.h>
#  endif
#endif

#if defined(_WIN32)

int yamd_process_spawn_window(const char *path, char *err, size_t err_cap) {
    char exe[1024];
    char cmd[2400];
    DWORD n;
    int len;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;

    if (err && err_cap) err[0] = '\0';
    n = GetModuleFileNameA(NULL, exe, (DWORD)sizeof exe);
    if (n == 0 || n >= (DWORD)sizeof exe) {
        if (err && err_cap) snprintf(err, err_cap, "cannot find the YaMD executable");
        return 0;
    }
    if (path && path[0])
        len = snprintf(cmd, sizeof cmd, "\"%s\" --new-window \"%s\"", exe, path);
    else
        len = snprintf(cmd, sizeof cmd, "\"%s\" --new-window", exe);
    if (len < 0 || (size_t)len >= sizeof cmd) {
        if (err && err_cap) snprintf(err, err_cap, "the executable path is too long");
        return 0;
    }
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    memset(&pi, 0, sizeof pi);
    if (!CreateProcessA(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        if (err && err_cap)
            snprintf(err, err_cap, "cannot start a new window (error %lu)",
                     (unsigned long)GetLastError());
        return 0;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 1;
}

int yamd_process_reveal(const char *path, char *err, size_t err_cap) {
    char cmd[1600];
    int len;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0]) {
        if (err && err_cap) snprintf(err, err_cap, "no file selected");
        return 0;
    }
    len = snprintf(cmd, sizeof cmd, "explorer.exe /select,\"%s\"", path);
    if (len < 0 || (size_t)len >= sizeof cmd) {
        if (err && err_cap) snprintf(err, err_cap, "the path is too long");
        return 0;
    }
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    memset(&pi, 0, sizeof pi);
    if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        if (err && err_cap)
            snprintf(err, err_cap, "cannot open the file manager (error %lu)",
                     (unsigned long)GetLastError());
        return 0;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 1;
}

int yamd_process_capture(const char *command, const char *argument, char *out, size_t out_cap,
                         char *err, size_t err_cap, int timeout_ms) {
    char cmdline[4096];
    SECURITY_ATTRIBUTES sa;
    HANDLE rd = NULL, wr = NULL;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    DWORD exit_code = 1, start_tick, now;
    int ok = 0, finished = 0;
    size_t used = 0;
    char *mutable_cmdline;

    if (out && out_cap) out[0] = '\0';
    if (err && err_cap) err[0] = '\0';
    if (!command || !command[0]) {
        if (err && err_cap) snprintf(err, err_cap, "no upload command configured");
        return -1;
    }
    if (argument && argument[0])
        snprintf(cmdline, sizeof cmdline, "%s \"%s\"", command, argument);
    else
        snprintf(cmdline, sizeof cmdline, "%s", command);
    mutable_cmdline = (char *)malloc(strlen(cmdline) + 1);
    if (!mutable_cmdline) {
        if (err && err_cap) snprintf(err, err_cap, "out of memory");
        return -1;
    }
    memcpy(mutable_cmdline, cmdline, strlen(cmdline) + 1);
    memset(&sa, 0, sizeof sa);
    sa.nLength = sizeof sa;
    sa.bInheritHandle = TRUE;
    if (!CreatePipe(&rd, &wr, &sa, 0)) {
        if (err && err_cap) snprintf(err, err_cap, "cannot create the command pipe");
        free(mutable_cmdline);
        return -1;
    }
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = wr;
    si.hStdError = wr;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    memset(&pi, 0, sizeof pi);
    if (!CreateProcessA(NULL, mutable_cmdline, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL,
                        &si, &pi)) {
        if (err && err_cap)
            snprintf(err, err_cap, "cannot start the upload command (error %lu)",
                     (unsigned long)GetLastError());
        CloseHandle(rd);
        CloseHandle(wr);
        free(mutable_cmdline);
        return -1;
    }
    free(mutable_cmdline);
    CloseHandle(wr);
    start_tick = GetTickCount();
    for (;;) {
        DWORD avail = 0;
        if (PeekNamedPipe(rd, NULL, 0, NULL, &avail, NULL) && avail > 0) {
            char buf[512];
            DWORD want = avail < (DWORD)sizeof buf ? avail : (DWORD)sizeof buf;
            DWORD got = 0;
            if (!ReadFile(rd, buf, want, &got, NULL) || got == 0) break;
            if (used + 1 < out_cap) {
                size_t n = (size_t)got;
                if (n > out_cap - 1 - used) n = out_cap - 1 - used;
                memcpy(out + used, buf, n);
                used += n;
            }
        } else {
            DWORD wait_rc = WaitForSingleObject(pi.hProcess, 5);
            if (wait_rc == WAIT_OBJECT_0) {
                /* Drain whatever remains in the pipe after the child exits. */
                for (;;) {
                    DWORD avail2 = 0;
                    if (!PeekNamedPipe(rd, NULL, 0, NULL, &avail2, NULL) || avail2 == 0) break;
                    {
                        char buf[512];
                        DWORD want = avail2 < (DWORD)sizeof buf ? avail2 : (DWORD)sizeof buf;
                        DWORD got = 0;
                        if (!ReadFile(rd, buf, want, &got, NULL) || got == 0) break;
                        if (used + 1 < out_cap) {
                            size_t n = (size_t)got;
                            if (n > out_cap - 1 - used) n = out_cap - 1 - used;
                            memcpy(out + used, buf, n);
                            used += n;
                        }
                    }
                }
                finished = 1;
                break;
            }
            now = GetTickCount();
            if (timeout_ms > 0 && now - start_tick >= (DWORD)timeout_ms) {
                TerminateProcess(pi.hProcess, 1);
                WaitForSingleObject(pi.hProcess, 1000);
                if (err && err_cap) snprintf(err, err_cap, "the upload command timed out");
                break;
            }
        }
    }
    if (finished) {
        if (GetExitCodeProcess(pi.hProcess, &exit_code) && exit_code == 0)
            ok = 1;
        else if (err && err_cap)
            snprintf(err, err_cap, "the upload command failed (exit code %lu)",
                     (unsigned long)exit_code);
    } else if (!(err && err_cap && err[0])) {
        if (err && err_cap) snprintf(err, err_cap, "the upload command failed");
    }
    if (out && out_cap) {
        out[used] = '\0';
        while (used > 0 && (out[used - 1] == '\r' || out[used - 1] == '\n' ||
                            out[used - 1] == ' ' || out[used - 1] == '\t'))
            out[--used] = '\0';
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(rd);
    return ok ? 0 : -1;
}

#else

#if defined(__APPLE__)
static int self_executable(char *out, size_t cap) {
    uint32_t size = (uint32_t)cap;
    return _NSGetExecutablePath(out, &size) == 0;
}
#else
static int self_executable(char *out, size_t cap) {
    ssize_t n = readlink("/proc/self/exe", out, cap - 1);
    if (n <= 0 || (size_t)n >= cap - 1) return 0;
    out[n] = '\0';
    return 1;
}
#endif

int yamd_process_spawn_window(const char *path, char *err, size_t err_cap) {
    char exe[1024];
    pid_t pid;

    if (err && err_cap) err[0] = '\0';
    if (!self_executable(exe, sizeof exe)) {
        if (err && err_cap) snprintf(err, err_cap, "cannot find the YaMD executable");
        return 0;
    }
    pid = fork();
    if (pid < 0) {
        if (err && err_cap)
            snprintf(err, err_cap, "cannot start a new window: %s", strerror(errno));
        return 0;
    }
    if (pid == 0) {
        if (path && path[0]) execl(exe, exe, "--new-window", path, (char *)NULL);
        else execl(exe, exe, "--new-window", (char *)NULL);
        _exit(127);
    }
    return 1;
}

int yamd_process_reveal(const char *path, char *err, size_t err_cap) {
    char dir[1024];
    pid_t pid;
    const char *slash = NULL, *p;
    size_t n;
    if (err && err_cap) err[0] = '\0';
    if (!path || !path[0]) {
        if (err && err_cap) snprintf(err, err_cap, "no file selected");
        return 0;
    }
    for (p = path; *p; p++)
        if (*p == '/') slash = p;
    if (slash) {
        n = slash == path ? 1 : (size_t)(slash - path);
        if (n >= sizeof dir) {
            if (err && err_cap) snprintf(err, err_cap, "the path is too long");
            return 0;
        }
        memcpy(dir, path, n);
        dir[n] = '\0';
    } else {
        snprintf(dir, sizeof dir, ".");
    }
    pid = fork();
    if (pid < 0) {
        if (err && err_cap)
            snprintf(err, err_cap, "cannot open the file manager: %s", strerror(errno));
        return 0;
    }
    if (pid == 0) {
#if defined(__APPLE__)
        execlp("open", "open", "-R", path, (char *)NULL);
#else
        execlp("xdg-open", "xdg-open", dir, (char *)NULL);
#endif
        _exit(127);
    }
    return 1;
}

int yamd_process_capture(const char *command, const char *argument, char *out, size_t out_cap,
                         char *err, size_t err_cap, int timeout_ms) {
    char cmd[4096];
    FILE *f;
    size_t used = 0;
    int status = 1;
    (void)timeout_ms;
    if (out && out_cap) out[0] = '\0';
    if (err && err_cap) err[0] = '\0';
    if (!command || !command[0]) {
        if (err && err_cap) snprintf(err, err_cap, "no upload command configured");
        return -1;
    }
    if (argument && argument[0])
        snprintf(cmd, sizeof cmd, "%s '%s'", command, argument);
    else
        snprintf(cmd, sizeof cmd, "%s", command);
    f = popen(cmd, "r");
    if (!f) {
        if (err && err_cap) snprintf(err, err_cap, "cannot start the upload command");
        return -1;
    }
    while (used + 1 < out_cap) {
        size_t got = fread(out + used, 1, out_cap - 1 - used, f);
        if (got == 0) break;
        used += got;
    }
    status = pclose(f);
    if (used < out_cap) out[used] = '\0';
    else if (out_cap) out[out_cap - 1] = '\0';
    while (used > 0 && (out[used - 1] == '\r' || out[used - 1] == '\n' ||
                        out[used - 1] == ' ' || out[used - 1] == '\t'))
        out[--used] = '\0';
    if (status == 0) return 0;
    if (err && err_cap) snprintf(err, err_cap, "the upload command failed");
    return -1;
}

#endif
