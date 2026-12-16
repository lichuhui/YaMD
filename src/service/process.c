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

#endif
