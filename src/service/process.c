#include "service/process.h"
#include "service/i18n.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <windows.h>
#  include <tlhelp32.h>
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

int yamd_process_format_external(const char *command, const char *input, const char *output,
                                 const char *dir, char *out, size_t cap) {
    size_t used = 0;
    const char *p = command ? command : "";
    if (!out || cap == 0 || !command || !command[0]) return 0;
    out[0] = '\0';
    while (*p) {
        if (strncmp(p, "{input}", 7) == 0) {
            if (!input || !process_append_quoted(out, cap, &used, input)) return 0;
            p += 7;
        } else if (strncmp(p, "{output}", 8) == 0) {
            if (!output || !process_append_quoted(out, cap, &used, output)) return 0;
            p += 8;
        } else if (strncmp(p, "{dir}", 5) == 0) {
            if (!dir || !process_append_quoted(out, cap, &used, dir)) return 0;
            p += 5;
        } else if (!process_append(out, cap, &used, p++, 1)) {
            return 0;
        }
    }
    return 1;
}

int yamd_process_is_forwardable_launch(int argc, char *const argv[]) {
    if (argc != 2 || !argv || !argv[1] || !argv[1][0] || argv[1][0] == '-') return 0;
    return 1;
}

size_t yamd_process_pack_open_paths(const char *const *paths, int count, char *out, size_t cap) {
    size_t need = 1, pos = 0;
    int i;
    if (!paths || count <= 0 || count > YAMD_OPEN_MAX_FILES || !out || cap == 0) return 0;
    for (i = 0; i < count; i++) {
        size_t n;
        if (!paths[i] || !paths[i][0]) return 0;
        n = strlen(paths[i]);
        if (n >= YAMD_OPEN_MAX_PATH) return 0;
        need += n + 1;
        if (need > cap) return 0;
    }
    for (i = 0; i < count; i++) {
        size_t n = strlen(paths[i]);
        memcpy(out + pos, paths[i], n + 1);
        pos += n + 1;
    }
    out[pos] = '\0';
    return pos + 1;
}

int yamd_process_parse_open_paths(const void *data, size_t bytes,
                                  char (*out)[YAMD_OPEN_MAX_PATH], int max_paths) {
    const char *p = (const char *)data;
    size_t pos = 0;
    int count = 0;
    if (!p || !out || max_paths <= 0 || bytes < 3 || bytes > 65536) return 0;
    for (;;) {
        size_t end = pos, slen;
        while (end < bytes && p[end] != '\0') end++;
        if (end >= bytes) return 0;   /* unterminated string */
        if (end == pos) {
            /* The empty string is the terminator and must be the last byte. */
            if (end != bytes - 1 || count == 0) return 0;
            return count;
        }
        if (count >= max_paths) return 0;
        slen = end - pos;
        if (slen >= YAMD_OPEN_MAX_PATH) return 0;
        memcpy(out[count], p + pos, slen);
        out[count][slen] = '\0';
        count++;
        pos = end + 1;
    }
}

#if defined(_WIN32)

#define YAMD_SI_PROP L"YaMD.SingleInstance.Main.v1"
#define YAMD_SI_MAGIC ((HANDLE)(LONG_PTR)0x594D44)
#define YAMD_SI_DWD (0x594D4401u)

static HWND yamd_si_hwnd;
static WNDPROC yamd_si_prev;
static char yamd_si_queue[YAMD_OPEN_MAX_FILES][YAMD_OPEN_MAX_PATH];
static int yamd_si_queued;

static LRESULT CALLBACK yamd_si_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_COPYDATA) {
        const COPYDATASTRUCT *cds = (const COPYDATASTRUCT *)lp;
        if (cds && cds->dwData == YAMD_SI_DWD) {
            static char parsed[YAMD_OPEN_MAX_FILES][YAMD_OPEN_MAX_PATH];
            int n = yamd_process_parse_open_paths(cds->lpData, (size_t)cds->cbData,
                                                  parsed, YAMD_OPEN_MAX_FILES);
            int i;
            for (i = 0; i < n && yamd_si_queued < YAMD_OPEN_MAX_FILES; i++)
                memcpy(yamd_si_queue[yamd_si_queued++], parsed[i], strlen(parsed[i]) + 1);
            return (LRESULT)TRUE;
        }
    }
    if (msg == WM_NCDESTROY && hwnd == yamd_si_hwnd) {
        WNDPROC prev = yamd_si_prev;
        RemovePropW(hwnd, YAMD_SI_PROP);
        yamd_si_hwnd = NULL;
        yamd_si_prev = NULL;
        SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)prev);
        return CallWindowProcW(prev, hwnd, msg, wp, lp);
    }
    return CallWindowProcW(yamd_si_prev, hwnd, msg, wp, lp);
}

typedef struct yamd_si_search {
    HWND exclude;
    HWND found;
    int all;
} yamd_si_search;

static BOOL CALLBACK yamd_si_enum_cb(HWND hwnd, LPARAM lp) {
    yamd_si_search *s = (yamd_si_search *)lp;
    DWORD pid = 0;
    if (hwnd == s->exclude || !IsWindowVisible(hwnd)) return TRUE;
    if (GetPropW(hwnd, YAMD_SI_PROP) != YAMD_SI_MAGIC) return TRUE;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == GetCurrentProcessId() && !s->all) return TRUE;
    s->found = hwnd;
    return FALSE;
}

void yamd_process_single_instance_register(void *hwnd_p) {
    HWND hwnd = (HWND)hwnd_p;
    yamd_si_search search;
    if (!hwnd || !IsWindow(hwnd)) return;
    if (yamd_si_hwnd == hwnd) return;
    if (yamd_si_hwnd) yamd_process_single_instance_unregister(yamd_si_hwnd);
    memset(&search, 0, sizeof search);
    search.exclude = hwnd;
    EnumWindows(yamd_si_enum_cb, (LPARAM)&search);
    if (search.found) return;   /* another primary already serves opens */
    if (!SetPropW(hwnd, YAMD_SI_PROP, YAMD_SI_MAGIC)) return;
    yamd_si_prev = (WNDPROC)(LONG_PTR)SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)yamd_si_proc);
    if (!yamd_si_prev) {
        RemovePropW(hwnd, YAMD_SI_PROP);
        return;
    }
    yamd_si_hwnd = hwnd;
}

void yamd_process_single_instance_unregister(void *hwnd_p) {
    HWND hwnd = (HWND)hwnd_p;
    if (hwnd && hwnd == yamd_si_hwnd) {
        if (yamd_si_prev && IsWindow(hwnd))
            SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)yamd_si_prev);
        if (IsWindow(hwnd)) RemovePropW(hwnd, YAMD_SI_PROP);
        yamd_si_hwnd = NULL;
        yamd_si_prev = NULL;
    }
}

int yamd_process_single_instance_take(char (*out)[YAMD_OPEN_MAX_PATH], int max_paths) {
    int n, i;
    if (!out || max_paths <= 0 || yamd_si_queued <= 0) return 0;
    n = yamd_si_queued < max_paths ? yamd_si_queued : max_paths;
    for (i = 0; i < n; i++)
        memcpy(out[i], yamd_si_queue[i], strlen(yamd_si_queue[i]) + 1);
    for (i = n; i < yamd_si_queued; i++)
        memcpy(yamd_si_queue[i - n], yamd_si_queue[i], strlen(yamd_si_queue[i]) + 1);
    yamd_si_queued -= n;
    return n;
}

void yamd_process_bring_window_front(void *hwnd_p) {
    HWND hwnd = (HWND)hwnd_p;
    DWORD ftid = 0, ctid;
    HWND fg;
    if (!hwnd || !IsWindow(hwnd)) return;
    fg = GetForegroundWindow();
    if (fg && fg != hwnd) ftid = GetWindowThreadProcessId(fg, NULL);
    ctid = GetCurrentThreadId();
    if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
    if (ftid && ftid != ctid) AttachThreadInput(ftid, ctid, TRUE);
    BringWindowToTop(hwnd);
    SetForegroundWindow(hwnd);
    SetActiveWindow(hwnd);
    if (ftid && ftid != ctid) AttachThreadInput(ftid, ctid, FALSE);
}

int yamd_process_forward_open_to_running(const char *path) {
    WCHAR wpath[4096], full[4096];
    char u8[8192], buf[YAMD_OPEN_MAX_PATH + 2];
    int wn, ulen;
    DWORD full_len;
    HWND target = NULL;
    yamd_si_search search;
    COPYDATASTRUCT cds;
    DWORD_PTR res = 0;
    DWORD pid = 0;
    size_t plen;

    if (!path || !path[0]) return 0;
    wn = MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, (int)(sizeof wpath / sizeof wpath[0]));
    if (wn <= 0) return 0;
    full_len = GetFullPathNameW(wpath, (DWORD)(sizeof full / sizeof full[0]), full, NULL);
    if (full_len == 0 || full_len >= (DWORD)(sizeof full / sizeof full[0])) return 0;
    ulen = WideCharToMultiByte(CP_UTF8, 0, full, -1, u8, (int)sizeof u8, NULL, NULL);
    if (ulen <= 1) return 0;
    plen = (size_t)ulen - 1;
    if (plen + 2 > sizeof buf) return 0;
    memcpy(buf, u8, plen + 1);
    buf[plen + 1] = '\0';

    memset(&search, 0, sizeof search);
    EnumWindows(yamd_si_enum_cb, (LPARAM)&search);
    target = search.found;
    if (!target) return 0;

    GetWindowThreadProcessId(target, &pid);
    if (pid && pid != GetCurrentProcessId()) AllowSetForegroundWindow(pid);
    cds.dwData = YAMD_SI_DWD;
    cds.cbData = (DWORD)(plen + 2);
    cds.lpData = buf;
    if (!SendMessageTimeoutW(target, WM_COPYDATA, 0, (LPARAM)&cds,
                             SMTO_ABORTIFHUNG | SMTO_BLOCK, 5000, &res) || res != (DWORD_PTR)TRUE)
        return 0;
    return 1;
}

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
        if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("cannot find the YaMD executable"));
        return 0;
    }
    if (path && path[0])
        len = snprintf(cmd, sizeof cmd, "\"%s\" --new-window \"%s\"", exe, path);
    else
        len = snprintf(cmd, sizeof cmd, "\"%s\" --new-window", exe);
    if (len < 0 || (size_t)len >= sizeof cmd) {
        if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("the executable path is too long"));
        return 0;
    }
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    memset(&pi, 0, sizeof pi);
    if (!CreateProcessA(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        if (err && err_cap)
            snprintf(err, err_cap, YAMD_T("cannot start a new window (error %lu)"),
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
        if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("no file selected"));
        return 0;
    }
    len = snprintf(cmd, sizeof cmd, "explorer.exe /select,\"%s\"", path);
    if (len < 0 || (size_t)len >= sizeof cmd) {
        if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("the path is too long"));
        return 0;
    }
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    memset(&pi, 0, sizeof pi);
    if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        if (err && err_cap)
            snprintf(err, err_cap, YAMD_T("cannot open the file manager (error %lu)"),
                     (unsigned long)GetLastError());
        return 0;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 1;
}

static int g_process_win_job_object = 1;
static DWORD g_process_win_test_deny_pid = 0;
static int g_process_win_test_deny_retried = 0;

int yamd_process_set_job_object(int enabled) {
    int old = g_process_win_job_object;
    g_process_win_job_object = enabled ? 1 : 0;
    return old;
}

int yamd_process_set_deny_open_once(unsigned long pid) {
    DWORD old = g_process_win_test_deny_pid;
    g_process_win_test_deny_pid = (DWORD)pid;
    g_process_win_test_deny_retried = 0;
    return (int)old;
}

/* Enables SeDebugPrivilege on our own token when the account has it (elevated
 * administrators). It lets OpenProcess terminate children whose integrity
 * level or ACL would otherwise deny PROCESS_TERMINATE. Returns 1 only when the
 * privilege is actually enabled; failure is harmless (the caller retries once
 * and leaves the process alone if access is still denied). */
static int process_win_enable_debug_privilege(void) {
    HANDLE token = NULL;
    LUID luid;
    TOKEN_PRIVILEGES tp;
    DWORD adjusted = 0;
    int ok = 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return 0;
    if (LookupPrivilegeValueA(NULL, SE_DEBUG_NAME, &luid)) {
        memset(&tp, 0, sizeof tp);
        tp.PrivilegeCount = 1;
        tp.Privileges[0].Luid = luid;
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        SetLastError(ERROR_SUCCESS);
        adjusted = AdjustTokenPrivileges(token, FALSE, &tp, (DWORD)sizeof tp, NULL, NULL);
        ok = adjusted && GetLastError() == ERROR_SUCCESS;
    }
    CloseHandle(token);
    return ok;
}

/* Opens a process for termination. A denied attempt enables SeDebugPrivilege
 * and retries once; higher-integrity children of an unelevated account remain
 * protected by Windows and are left alone after the retry fails. */
static HANDLE process_win_open_terminate(DWORD pid) {
    HANDLE h;
    if (g_process_win_test_deny_pid == pid && !g_process_win_test_deny_retried) {
        SetLastError(ERROR_ACCESS_DENIED);
        h = NULL;
    } else {
        h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
    }
    if (!h && GetLastError() == ERROR_ACCESS_DENIED) {
        (void)process_win_enable_debug_privilege();
        h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
        if (h && g_process_win_test_deny_pid == pid) g_process_win_test_deny_retried = 1;
    }
    return h;
}

static int process_win_kill_pid(DWORD pid) {
    HANDLE h = process_win_open_terminate(pid);
    if (!h) return 0;
    (void)TerminateProcess(h, 1);
    (void)WaitForSingleObject(h, 200);
    CloseHandle(h);
    return 1;
}

/* ---- per-command environment tag (Windows) ----
 *
 * A descendant can leave the Job and forge its parent PID with
 * PROC_THREAD_ATTRIBUTE_PARENT_PROCESS, so neither Job membership nor the
 * Toolhelp32 parent chain is a complete identity. The root process is started
 * with a unique YAMD_UPLOAD_TAG variable in its environment; ordinary children
 * inherit the creator's environment even when they spoof their parent, so the
 * cancellation sweep can kill processes carrying this command's tag. */

#define YAMD_UPLOAD_TAG_NAME "YAMD_UPLOAD_TAG"

static void process_win_make_tag(char *out, size_t cap) {
    static LONG seq = 0;
    LONG n = InterlockedIncrement(&seq);
    if (!out || cap == 0) return;
    snprintf(out, cap, "%lu-%lu-%ld", (unsigned long)GetCurrentProcessId(),
             (unsigned long)GetTickCount(), (long)n);
}

static int process_win_env_name_cmp(const char *a, const char *b) {
    size_t i = 0;
    for (;;) {
        unsigned char ca = (unsigned char)a[i];
        unsigned char cb = (unsigned char)b[i];
        if (ca == '=' || ca == '\0') ca = '=';
        if (cb == '=' || cb == '\0') cb = '=';
        if (ca >= 'a' && ca <= 'z') ca = (unsigned char)(ca - 'a' + 'A');
        if (cb >= 'a' && cb <= 'z') cb = (unsigned char)(cb - 'a' + 'A');
        if (ca != cb) return ca < cb ? -1 : 1;
        if (ca == '=') return 0;
        i++;
    }
}

/* Builds an ANSI environment block equal to the current environment plus a
 * unique tag entry (existing entries with the same name are replaced) in
 * case-insensitive sorted order. Returns NULL on allocation failure. */
static char *process_win_env_with_tag(const char *tag_value) {
    char tag_line[160];
    char *src;
    char *out, *q;
    const char *p;
    size_t total, len;
    int inserted = 0;

    snprintf(tag_line, sizeof tag_line, "%s=%s", YAMD_UPLOAD_TAG_NAME, tag_value);
    src = GetEnvironmentStringsA();
    if (!src) return NULL;
    total = strlen(tag_line) + 2; /* entry NUL + block NUL */
    for (p = src; *p; p += strlen(p) + 1) {
        if (process_win_env_name_cmp(p, tag_line) == 0) continue;
        total += strlen(p) + 1;
    }
    out = (char *)malloc(total);
    if (!out) {
        FreeEnvironmentStringsA(src);
        return NULL;
    }
    q = out;
    for (p = src; *p; p += strlen(p) + 1) {
        if (process_win_env_name_cmp(p, tag_line) == 0) continue;
        if (!inserted && process_win_env_name_cmp(p, tag_line) > 0) {
            len = strlen(tag_line);
            memcpy(q, tag_line, len + 1);
            q += len + 1;
            inserted = 1;
        }
        len = strlen(p);
        memcpy(q, p, len + 1);
        q += len + 1;
    }
    if (!inserted) {
        len = strlen(tag_line);
        memcpy(q, tag_line, len + 1);
        q += len + 1;
    }
    *q = '\0';
    FreeEnvironmentStringsA(src);
    return out;
}

/* Builds the wide "NAME=value" needle once for the snapshot sweep. */
static size_t process_win_build_wtag(const char *tag_value, WCHAR *out, size_t cap) {
    const char *prefix = YAMD_UPLOAD_TAG_NAME "=";
    size_t n = 0;
    if (!out || cap < 2) return 0;
    while (*prefix && n + 1 < cap) out[n++] = (WCHAR)(unsigned char)*prefix++;
    while (tag_value && *tag_value && n + 1 < cap)
        out[n++] = (WCHAR)(unsigned char)*tag_value++;
    out[n] = 0;
    return n;
}

typedef LONG (NTAPI *process_ntquery_fn)(HANDLE, ULONG, PVOID, ULONG, PULONG);

typedef struct process_win_pbi {
    LONG ExitStatus;
    PVOID PebBaseAddress;
    ULONG_PTR AffinityMask;
    LONG BasePriority;
    ULONG_PTR UniqueProcessId;
    ULONG_PTR InheritedFromUniqueProcessId;
} process_win_pbi;

/* Reads another process's environment block (via its PEB) and checks whether
 * the exact YAMD_UPLOAD_TAG entry is present. Only same-user, same-integrity
 * processes can be read; higher-integrity processes are skipped. */
static int process_win_has_tag(DWORD pid, const WCHAR *wtag, size_t wtag_len) {
    HMODULE ntdll = GetModuleHandleA("ntdll.dll");
    process_ntquery_fn query;
    process_win_pbi pbi;
    HANDLE h;
    ULONG ret = 0;
    ULONG_PTR params = 0, env_addr = 0;
    size_t ptr_size, params_off, env_off;
    WCHAR *env = NULL;
    SIZE_T used = 0, cap_bytes, read_bytes;
    int match = 0;
#if defined(_WIN64)
    BOOL wow = FALSE;
#else
    int target32 = 1;
#endif

    if (!wtag || !wtag_len || !ntdll) return 0;
    query = (process_ntquery_fn)(void *)GetProcAddress(ntdll, "NtQueryInformationProcess");
    if (!query) return 0;
    h = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!h) return 0;
    memset(&pbi, 0, sizeof pbi);
    if (query(h, 0, &pbi, (ULONG)sizeof pbi, &ret) < 0 || !pbi.PebBaseAddress) {
        CloseHandle(h);
        return 0;
    }
#if defined(_WIN64)
    ptr_size = sizeof(void *);
    params_off = 0x20;
    env_off = 0x80;
    if (pid != 0 && IsWow64Process(h, &wow) && wow) {
        ptr_size = 4;
        params_off = 0x10;
        env_off = 0x48;
    }
#else
    ptr_size = 4;
    params_off = 0x10;
    env_off = 0x48;
    (void)target32;
#endif
    if (!ReadProcessMemory(h, (char *)pbi.PebBaseAddress + params_off, &params, ptr_size, NULL) ||
        !params) {
        CloseHandle(h);
        return 0;
    }
    if (!ReadProcessMemory(h, (char *)params + env_off, &env_addr, ptr_size, NULL) ||
        !env_addr) {
        CloseHandle(h);
        return 0;
    }
    cap_bytes = 32768 * sizeof(WCHAR);
    env = (WCHAR *)malloc(cap_bytes);
    if (!env) {
        CloseHandle(h);
        return 0;
    }
    memset(env, 0, cap_bytes);
    while (used + sizeof(WCHAR) < cap_bytes) {
        size_t check_from = used >= sizeof(WCHAR) ? (used / sizeof(WCHAR)) - 1 : 0;
        size_t i, count;
        MEMORY_BASIC_INFORMATION mbi;
        read_bytes = 1024;
        if (VirtualQueryEx(h, (char *)env_addr + used, &mbi, sizeof mbi) == sizeof mbi &&
            mbi.RegionSize > 0) {
            SIZE_T remain = (SIZE_T)(((char *)mbi.BaseAddress + mbi.RegionSize) -
                                     ((char *)env_addr + used));
            if (remain < read_bytes) read_bytes = remain;
        }
        if (used + read_bytes >= cap_bytes) read_bytes = cap_bytes - used - sizeof(WCHAR);
        if (read_bytes == 0) break;
        if (!ReadProcessMemory(h, (char *)env_addr + used, (char *)env + used,
                               read_bytes, &read_bytes) ||
            read_bytes == 0)
            break;
        used += read_bytes;
        count = used / sizeof(WCHAR);
        for (i = check_from; i + 1 < count; i++) {
            if (env[i] == 0 && env[i + 1] == 0) {
                used = (i + 2) * sizeof(WCHAR);
                goto scanned;
            }
        }
    }
scanned:
    {
        size_t count = used / sizeof(WCHAR), i;
        for (i = 0; i + 1 < count; i++) {
            size_t j;
            if (i > 0 && env[i - 1] != 0) continue;
            for (j = 0; j < wtag_len && i + j < count; j++)
                if (env[i + j] != wtag[j]) break;
            if (j == wtag_len && i + wtag_len < count && env[i + wtag_len] == 0) {
                match = 1;
                break;
            }
            if (env[i] == 0 && env[i + 1] == 0) break;
        }
    }
    free(env);
    CloseHandle(h);
    return match;
}

/* Terminates tagged processes outside the snapshot tree (parent PID spoofed
 * and/or Job escaped). Stops once a pass finds none left. */
static void process_win_kill_tagged(const WCHAR *wtag, size_t wtag_len, DWORD root) {
    int pass;
    if (!wtag || !wtag_len) return;
    for (pass = 0; pass < 4; pass++) {
        HANDLE snap;
        PROCESSENTRY32 pe;
        int any = 0;
        snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) return;
        memset(&pe, 0, sizeof pe);
        pe.dwSize = (DWORD)sizeof pe;
        if (Process32First(snap, &pe)) {
            do {
                DWORD pid = pe.th32ProcessID;
                if (pid == 0 || pid == 4 || pid == root || pid == GetCurrentProcessId()) continue;
                if (process_win_has_tag(pid, wtag, wtag_len)) {
                    any = 1;
                    (void)process_win_kill_pid(pid);
                }
            } while (Process32Next(snap, &pe));
        }
        CloseHandle(snap);
        if (!any) break;
    }
}

static int process_win_in_list(const DWORD *pids, size_t count, DWORD pid) {
    size_t i;
    for (i = 0; i < count; i++)
        if (pids[i] == pid) return 1;
    return 0;
}

static int process_win_add_pid(DWORD **pids, size_t *count, size_t *cap, DWORD pid) {
    if (*count == *cap) {
        size_t next = *cap ? *cap * 2 : 16;
        DWORD *grown = (DWORD *)realloc(*pids, next * sizeof **pids);
        if (!grown) return 0;
        *pids = grown;
        *cap = next;
    }
    (*pids)[(*count)++] = pid;
    return 1;
}

/* Collects the descendant tree of `root` through parent PIDs from a
 * Toolhelp32 snapshot (descendants survive reparenting semantics because
 * Windows keeps the creator's PID as the parent PID, including processes
 * that broke away from a Job). Returns a malloc'd list with root first. */
static int process_win_collect_tree(DWORD root, DWORD **out, size_t *count_out) {
    DWORD *pids = NULL;
    size_t count = 0, cap = 0;
    int pass;
    if (!out || !count_out) return 0;
    *out = NULL;
    *count_out = 0;
    if (!process_win_add_pid(&pids, &count, &cap, root)) return 0;
    for (pass = 0; pass < 8; pass++) {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        PROCESSENTRY32 pe;
        int added = 0;
        if (snap == INVALID_HANDLE_VALUE) break;
        memset(&pe, 0, sizeof pe);
        pe.dwSize = (DWORD)sizeof pe;
        if (Process32First(snap, &pe)) {
            do {
                if (pe.th32ProcessID == 0 || pe.th32ProcessID == root ||
                    process_win_in_list(pids, count, pe.th32ProcessID))
                    continue;
                if (process_win_in_list(pids, count, pe.th32ParentProcessID)) {
                    if (!process_win_add_pid(&pids, &count, &cap, pe.th32ProcessID)) break;
                    added = 1;
                }
            } while (Process32Next(snap, &pe));
        }
        CloseHandle(snap);
        if (!added) break;
    }
    *out = pids;
    *count_out = count;
    return 1;
}

/* Fallback tree termination through process snapshots plus the per-command
 * environment tag: covers a failed Job creation/assignment and descendants
 * that escaped the Job or spoofed their parent PID. Repeats so children
 * spawned while the first snapshot is being killed are also caught. */
static void process_win_kill_descendants(DWORD root, const WCHAR *wtag, size_t wtag_len) {
    int pass;
    for (pass = 0; pass < 4; pass++) {
        DWORD *pids = NULL;
        size_t count = 0, i;
        process_win_kill_tagged(wtag, wtag_len, root);
        if (!process_win_collect_tree(root, &pids, &count)) return;
        for (i = count; i > 1; i--) (void)process_win_kill_pid(pids[i - 1]);
        free(pids);
    }
}

static void process_win_kill_tree(HANDLE *job, HANDLE process, DWORD root_pid,
                                  const WCHAR *wtag, size_t wtag_len) {
    /* Snapshot/tag kill first (captures any process that escaped the Job or
     * spoofed its parent PID), then terminate the Job and the direct child,
     * then sweep again for anything spawned before the root died. Works with
     * or without a Job. */
    process_win_kill_descendants(root_pid, wtag, wtag_len);
    if (*job) {
        (void)TerminateJobObject(*job, 1);
        (void)CloseHandle(*job);
        *job = NULL;
    }
    (void)TerminateProcess(process, 1);
    process_win_kill_descendants(root_pid, wtag, wtag_len);
    (void)WaitForSingleObject(process, 1000);
}

static int process_capture_line(const char *cmdline, const char *label, char *out,
                                size_t out_cap, char *err, size_t err_cap, int timeout_ms,
                                yamd_process_cancel_fn cancelled, void *cancel_user) {
    SECURITY_ATTRIBUTES sa;
    HANDLE rd = NULL, wr = NULL, job = NULL;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    DWORD exit_code = 1, start_tick, now;
    int ok = 0, finished = 0, cleaned = 0;
    size_t used = 0;
    char *mutable_cmdline;
    char *env_block = NULL;
    char tag_value[96];
    WCHAR wtag[160];
    size_t wtag_len = 0;

    if (out && out_cap) out[0] = '\0';
    if (err && err_cap) err[0] = '\0';
    mutable_cmdline = (char *)malloc(strlen(cmdline) + 1);
    if (!mutable_cmdline) {
        if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("out of memory"));
        return -1;
    }
    memcpy(mutable_cmdline, cmdline, strlen(cmdline) + 1);
    memset(&sa, 0, sizeof sa);
    sa.nLength = sizeof sa;
    sa.bInheritHandle = TRUE;
    if (!CreatePipe(&rd, &wr, &sa, 0)) {
        if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("cannot create the command pipe"));
        free(mutable_cmdline);
        return -1;
    }
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    /* A Job Object with KILL_ON_JOB_CLOSE lets Cancel/timeout terminate the
     * whole child process tree on Windows; breakaway stays disallowed because
     * only KILL_ON_JOB_CLOSE is set. When a Job cannot be created or assigned
     * the snapshot-based descendant sweep is the fallback. */
    if (g_process_win_job_object) job = CreateJobObjectA(NULL, NULL);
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
    process_win_make_tag(tag_value, sizeof tag_value);
    wtag_len = process_win_build_wtag(tag_value, wtag, sizeof wtag / sizeof wtag[0]);
    env_block = process_win_env_with_tag(tag_value);
    memset(&pi, 0, sizeof pi);
    if (!CreateProcessA(NULL, mutable_cmdline, NULL, NULL, TRUE,
                        CREATE_NO_WINDOW | CREATE_SUSPENDED, env_block, NULL, &si, &pi)) {
        if (err && err_cap)
            snprintf(err, err_cap, YAMD_T("cannot start the %s command (error %lu)"), YAMD_T(label),
                     (unsigned long)GetLastError());
        if (job) CloseHandle(job);
        free(env_block);
        CloseHandle(rd);
        CloseHandle(wr);
        free(mutable_cmdline);
        return -1;
    }
    free(env_block);
    env_block = NULL;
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
            process_win_kill_tree(&job, pi.hProcess, pi.dwProcessId, wtag, wtag_len);
            cleaned = 1;
            if (err && err_cap) snprintf(err, err_cap, YAMD_T("the %s command was cancelled"), YAMD_T(label));
            break;
        }
        if (PeekNamedPipe(rd, NULL, 0, NULL, &avail, NULL) && avail > 0) {
            char buf[512];
            DWORD want = avail < (DWORD)sizeof buf ? avail : (DWORD)sizeof buf;
            DWORD got = 0;
            if (!ReadFile(rd, buf, want, &got, NULL) || got == 0) break;
            if (out && used + 1 < out_cap) {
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
                        if (out && used + 1 < out_cap) {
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
                process_win_kill_tree(&job, pi.hProcess, pi.dwProcessId, wtag, wtag_len);
                cleaned = 1;
                if (err && err_cap) snprintf(err, err_cap, YAMD_T("the %s command timed out"), YAMD_T(label));
                break;
            }
        }
    }
    if (finished) {
        if (GetExitCodeProcess(pi.hProcess, &exit_code) && exit_code == 0)
            ok = 1;
        else if (err && err_cap)
            snprintf(err, err_cap, YAMD_T("the %s command failed (exit code %lu)"), YAMD_T(label),
                     (unsigned long)exit_code);
    } else if (!(err && err_cap && err[0])) {
        if (err && err_cap) snprintf(err, err_cap, YAMD_T("the %s command failed"), YAMD_T(label));
    }
    if (out && out_cap) {
        out[used] = '\0';
        while (used > 0 && (out[used - 1] == '\r' || out[used - 1] == '\n' ||
                            out[used - 1] == ' ' || out[used - 1] == '\t'))
            out[--used] = '\0';
    }
    if (job) CloseHandle(job);
    if (!cleaned) process_win_kill_tagged(wtag, wtag_len, 0);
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
        if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("cannot find the YaMD executable"));
        return 0;
    }
    pid = fork();
    if (pid < 0) {
        if (err && err_cap)
            snprintf(err, err_cap, YAMD_T("cannot start a new window: %s"), strerror(errno));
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
        if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("no file selected"));
        return 0;
    }
    for (p = path; *p; p++)
        if (*p == '/') slash = p;
    if (slash) {
        n = slash == path ? 1 : (size_t)(slash - path);
        if (n >= sizeof dir) {
            if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("the path is too long"));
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
            snprintf(err, err_cap, YAMD_T("cannot open the file manager: %s"), strerror(errno));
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

static int process_capture_line(const char *cmdline, const char *label, char *out,
                                size_t out_cap, char *err, size_t err_cap, int timeout_ms,
                                yamd_process_cancel_fn cancelled, void *cancel_user) {
    int fds[2];
    pid_t pid;
    size_t used = 0;
    int status = 0, ok = 0, finished = 0, timed_out = 0, was_cancelled = 0, eof = 0;
    long start_ms;

    if (out && out_cap) out[0] = '\0';
    if (err && err_cap) err[0] = '\0';
    if (pipe(fds) != 0) {
        if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("cannot create the command pipe"));
        return -1;
    }
    pid = fork();
    if (pid < 0) {
        if (err && err_cap)
            snprintf(err, err_cap, YAMD_T("cannot start the %s command: %s"), YAMD_T(label), strerror(errno));
        close(fds[0]);
        close(fds[1]);
        return -1;
    }
    if (pid == 0) {
        (void)setpgid(0, 0);
        close(fds[0]);
        if (dup2(fds[1], STDOUT_FILENO) < 0 || dup2(fds[1], STDERR_FILENO) < 0) _exit(127);
        if (fds[1] > STDERR_FILENO) close(fds[1]);
        execl("/bin/sh", "sh", "-c", cmdline, (char *)NULL);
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
        else if (err && err_cap) {
            if (WIFEXITED(status))
                snprintf(err, err_cap, YAMD_T("the %s command failed (exit code %lu)"),
                         YAMD_T(label), (unsigned long)WEXITSTATUS(status));
            else
                snprintf(err, err_cap, YAMD_T("the %s command failed"), YAMD_T(label));
        }
    } else if (was_cancelled) {
        if (err && err_cap) snprintf(err, err_cap, YAMD_T("the %s command was cancelled"), YAMD_T(label));
    } else if (timed_out) {
        if (err && err_cap) snprintf(err, err_cap, YAMD_T("the %s command timed out"), YAMD_T(label));
    } else if (err && err_cap && !err[0]) {
        snprintf(err, err_cap, YAMD_T("the %s command failed"), YAMD_T(label));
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

int yamd_process_capture_ex(const char *command, const char *argument, char *out, size_t out_cap,
                            char *err, size_t err_cap, int timeout_ms,
                            yamd_process_cancel_fn cancelled, void *cancel_user) {
    char cmdline[4096];
    if (out && out_cap) out[0] = '\0';
    if (err && err_cap) err[0] = '\0';
    if (!command || !command[0]) {
        if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("no upload command configured"));
        return -1;
    }
    if (!yamd_process_format_command(command, argument, cmdline, sizeof cmdline)) {
        if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("the upload command is too long"));
        return -1;
    }
    return process_capture_line(cmdline, "upload", out, out_cap, err, err_cap, timeout_ms,
                                cancelled, cancel_user);
}

int yamd_process_run_line(const char *cmdline, char *out, size_t out_cap, char *err,
                          size_t err_cap, int timeout_ms, yamd_process_cancel_fn cancelled,
                          void *cancel_user) {
    if (out && out_cap) out[0] = '\0';
    if (err && err_cap) err[0] = '\0';
    if (!cmdline || !cmdline[0]) {
        if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("no external command configured"));
        return -1;
    }
    return process_capture_line(cmdline, "external", out, out_cap, err, err_cap, timeout_ms,
                                cancelled, cancel_user);
}

int yamd_process_capture(const char *command, const char *argument, char *out, size_t out_cap,
                         char *err, size_t err_cap, int timeout_ms) {
    return yamd_process_capture_ex(command, argument, out, out_cap, err, err_cap, timeout_ms, NULL,
                                   NULL);
}

#if !defined(_WIN32)
int yamd_process_set_job_object(int enabled) {
    (void)enabled;
    return 1;
}

int yamd_process_set_deny_open_once(unsigned long pid) {
    (void)pid;
    return 0;
}

/* Single-instance handoff is Windows-only; other platforms open their own
 * window as before and never queue forwarded paths. */
void yamd_process_single_instance_register(void *hwnd_p) {
    (void)hwnd_p;
}

void yamd_process_single_instance_unregister(void *hwnd_p) {
    (void)hwnd_p;
}

int yamd_process_single_instance_take(char (*out)[YAMD_OPEN_MAX_PATH], int max_paths) {
    (void)out;
    (void)max_paths;
    return 0;
}

void yamd_process_bring_window_front(void *hwnd_p) {
    (void)hwnd_p;
}
#endif
