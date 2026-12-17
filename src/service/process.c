#include "service/process.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <windows.h>
#else
#  include <fcntl.h>
#  include <poll.h>
#  include <signal.h>
#  include <sys/time.h>
#  include <sys/wait.h>
#  include <time.h>
#  include <unistd.h>
#  if defined(__APPLE__)
#    include <mach-o/dyld.h>
#  endif
#endif

/* ---- command line formatting (shared by preview and execution) ---- */

static int process_append(char *out, size_t cap, size_t *used, const char *s, size_t n) {
    if (*used + n + 1 > cap) return 0;
    memcpy(out + *used, s, n);
    *used += n;
    out[*used] = '\0';
    return 1;
}

static int process_append_quoted(char *out, size_t cap, size_t *used, const char *arg) {
    const char *s = arg ? arg : "";
#if defined(_WIN32)
    if (!process_append(out, cap, used, "\"", 1)) return 0;
    for (; *s; s++) {
        if (*s == '"') {
            if (!process_append(out, cap, used, "\\\"", 2)) return 0;
        } else if (!process_append(out, cap, used, s, 1)) {
            return 0;
        }
    }
    return process_append(out, cap, used, "\"", 1);
#else
    if (!process_append(out, cap, used, "'", 1)) return 0;
    for (; *s; s++) {
        if (*s == '\'') {
            if (!process_append(out, cap, used, "'\\''", 4)) return 0;
        } else if (!process_append(out, cap, used, s, 1)) {
            return 0;
        }
    }
    return process_append(out, cap, used, "'", 1);
#endif
}

int yamd_process_format_command(const char *command, const char *argument, char *out, size_t cap) {
    size_t used = 0;
    const char *p = command ? command : "";
    int substituted = 0;
    if (!out || cap == 0) return 0;
    out[0] = '\0';
    while (*p) {
        if (p[0] == '%' && p[1] == 's') {
            if (!process_append_quoted(out, cap, &used, argument)) return 0;
            substituted = 1;
            p += 2;
        } else if (!process_append(out, cap, &used, p++, 1)) {
            return 0;
        }
    }
    if (!substituted && argument && argument[0]) {
        if (!process_append(out, cap, &used, " ", 1)) return 0;
        if (!process_append_quoted(out, cap, &used, argument)) return 0;
    }
    return 1;
}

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

static void process_win_kill_tree(HANDLE *job, HANDLE process) {
    if (*job) {
        (void)TerminateJobObject(*job, 1);
        (void)CloseHandle(*job);
        *job = NULL;
    }
    (void)TerminateProcess(process, 1);
    (void)WaitForSingleObject(process, 1000);
}

int yamd_process_capture_ex(const char *command, const char *argument, char *out, size_t out_cap,
                            char *err, size_t err_cap, int timeout_ms,
                            yamd_process_cancel_fn cancelled, void *cancel_user) {
    char cmdline[4096];
    SECURITY_ATTRIBUTES sa;
    HANDLE rd = NULL, wr = NULL, job = NULL;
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
    if (!yamd_process_format_command(command, argument, cmdline, sizeof cmdline)) {
        if (err && err_cap) snprintf(err, err_cap, "the upload command is too long");
        return -1;
    }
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
    /* A Job Object with KILL_ON_JOB_CLOSE lets Cancel/timeout terminate the
     * whole child process tree on Windows, not only the direct shell. */
    job = CreateJobObjectA(NULL, NULL);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info;
        memset(&info, 0, sizeof info);
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info,
                                     sizeof info)) {
            CloseHandle(job);
            job = NULL;
        }
    }
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = wr;
    si.hStdError = wr;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    memset(&pi, 0, sizeof pi);
    if (!CreateProcessA(NULL, mutable_cmdline, NULL, NULL, TRUE,
                        CREATE_NO_WINDOW | CREATE_SUSPENDED, NULL, NULL, &si, &pi)) {
        if (err && err_cap)
            snprintf(err, err_cap, "cannot start the upload command (error %lu)",
                     (unsigned long)GetLastError());
        if (job) CloseHandle(job);
        CloseHandle(rd);
        CloseHandle(wr);
        free(mutable_cmdline);
        return -1;
    }
    free(mutable_cmdline);
    CloseHandle(wr);
    if (job && !AssignProcessToJobObject(job, pi.hProcess)) {
        CloseHandle(job);
        job = NULL;
    }
    (void)ResumeThread(pi.hThread);
    start_tick = GetTickCount();
    for (;;) {
        DWORD avail = 0;
        if (cancelled && cancelled(cancel_user)) {
            process_win_kill_tree(&job, pi.hProcess);
            if (err && err_cap) snprintf(err, err_cap, "the upload command was cancelled");
            break;
        }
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
                process_win_kill_tree(&job, pi.hProcess);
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
    if (job) CloseHandle(job);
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

static long process_now_ms(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (long)((long long)tv.tv_sec * 1000 + tv.tv_usec / 1000);
}

static void process_copy_out(char *out, size_t out_cap, size_t *used, const char *buf, size_t n) {
    if (!out || out_cap == 0 || *used + 1 >= out_cap) return;
    if (n > out_cap - 1 - *used) n = out_cap - 1 - *used;
    memcpy(out + *used, buf, n);
    *used += n;
}

int yamd_process_capture_ex(const char *command, const char *argument, char *out, size_t out_cap,
                            char *err, size_t err_cap, int timeout_ms,
                            yamd_process_cancel_fn cancelled, void *cancel_user) {
    char cmd[4096];
    int fds[2];
    pid_t pid;
    size_t used = 0;
    int status = 0, ok = 0, finished = 0, timed_out = 0, was_cancelled = 0, eof = 0;
    long start_ms;

    if (out && out_cap) out[0] = '\0';
    if (err && err_cap) err[0] = '\0';
    if (!command || !command[0]) {
        if (err && err_cap) snprintf(err, err_cap, "no upload command configured");
        return -1;
    }
    if (!yamd_process_format_command(command, argument, cmd, sizeof cmd)) {
        if (err && err_cap) snprintf(err, err_cap, "the upload command is too long");
        return -1;
    }
    if (pipe(fds) != 0) {
        if (err && err_cap) snprintf(err, err_cap, "cannot create the command pipe");
        return -1;
    }
    pid = fork();
    if (pid < 0) {
        if (err && err_cap) snprintf(err, err_cap, "cannot start the upload command: %s", strerror(errno));
        close(fds[0]);
        close(fds[1]);
        return -1;
    }
    if (pid == 0) {
        (void)setpgid(0, 0);
        close(fds[0]);
        if (dup2(fds[1], STDOUT_FILENO) < 0 || dup2(fds[1], STDERR_FILENO) < 0) _exit(127);
        if (fds[1] > STDERR_FILENO) close(fds[1]);
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
    (void)setpgid(pid, pid);
    close(fds[1]);
    {
        int flags = fcntl(fds[0], F_GETFL, 0);
        if (flags >= 0) (void)fcntl(fds[0], F_SETFL, flags | O_NONBLOCK);
    }
    start_ms = process_now_ms();
    while (!finished) {
        struct pollfd pfd;
        for (;;) {
            char buf[512];
            ssize_t got;
            if (cancelled && cancelled(cancel_user)) {
                was_cancelled = 1;
                break;
            }
            got = read(fds[0], buf, sizeof buf);
            if (got > 0) {
                process_copy_out(out, out_cap, &used, buf, (size_t)got);
                continue;
            }
            if (got == 0) eof = 1;
            if (got < 0 && errno == EINTR) continue;
            break;
        }
        if (was_cancelled) break;
        if (eof) {
            struct timespec ts;
            ts.tv_sec = 0;
            ts.tv_nsec = 20000000L;
            nanosleep(&ts, NULL);
        } else {
            pfd.fd = fds[0];
            pfd.events = POLLIN;
            pfd.revents = 0;
            (void)poll(&pfd, 1, 20);
        }
        {
            pid_t w = waitpid(pid, &status, WNOHANG);
            if (w == pid) {
                for (;;) {
                    char buf[512];
                    ssize_t got = read(fds[0], buf, sizeof buf);
                    if (got > 0) {
                        process_copy_out(out, out_cap, &used, buf, (size_t)got);
                        continue;
                    }
                    if (got < 0 && errno == EINTR) continue;
                    break;
                }
                finished = 1;
                break;
            }
        }
        if (timeout_ms > 0 && process_now_ms() - start_ms >= timeout_ms) {
            timed_out = 1;
            break;
        }
    }
    if (!finished) {
        (void)kill(-pid, SIGKILL);
        (void)kill(pid, SIGKILL);
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
    }
    close(fds[0]);
    if (finished) {
        if (WIFEXITED(status) && WEXITSTATUS(status) == 0) ok = 1;
        else if (err && err_cap) snprintf(err, err_cap, "the upload command failed");
    } else if (was_cancelled) {
        if (err && err_cap) snprintf(err, err_cap, "the upload command was cancelled");
    } else if (timed_out) {
        if (err && err_cap) snprintf(err, err_cap, "the upload command timed out");
    } else if (err && err_cap && !err[0]) {
        snprintf(err, err_cap, "the upload command failed");
    }
    if (out && out_cap) {
        out[used] = '\0';
        while (used > 0 && (out[used - 1] == '\r' || out[used - 1] == '\n' ||
                            out[used - 1] == ' ' || out[used - 1] == '\t'))
            out[--used] = '\0';
    }
    return ok ? 0 : -1;
}

#endif

int yamd_process_capture(const char *command, const char *argument, char *out, size_t out_cap,
                         char *err, size_t err_cap, int timeout_ms) {
    return yamd_process_capture_ex(command, argument, out, out_cap, err, err_cap, timeout_ms, NULL,
                                   NULL);
}
