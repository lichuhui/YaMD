#include "support/path.h"

#include <ctype.h>
#include <wchar.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0600
#  endif
#  include <windows.h>
#  include <aclapi.h>
#  include <direct.h>
#  include <fcntl.h>
#  include <io.h>
#  include <sys/stat.h>
#else
#  include <fcntl.h>
#  include <sys/types.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

#if defined(_WIN32)
static wchar_t *path_wide(const char *s) {
    int n;
    wchar_t *w;
    if (!s) { errno = EINVAL; return NULL; }
    n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    if (n <= 0) n = MultiByteToWideChar(CP_ACP, 0, s, -1, NULL, 0);
    if (n <= 0) { errno = EINVAL; return NULL; }
    w = (wchar_t *)malloc((size_t)n * sizeof *w);
    if (!w) { errno = ENOMEM; return NULL; }
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n) != n &&
        MultiByteToWideChar(CP_ACP, 0, s, -1, w, n) != n) {
        free(w);
        errno = EINVAL;
        return NULL;
    }
    return w;
}

static wchar_t *path_wide_mode(const char *s) {
    size_t i, n = s ? strlen(s) : 0;
    wchar_t *w = (wchar_t *)malloc((n + 1) * sizeof *w);
    if (!w) { errno = ENOMEM; return NULL; }
    for (i = 0; i < n; i++) w[i] = (wchar_t)(unsigned char)s[i];
    w[n] = 0;
    return w;
}

static int path_set_errno(DWORD code) {
    switch (code) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
    case ERROR_INVALID_NAME:
    case ERROR_BAD_PATHNAME:
        errno = ENOENT;
        break;
    case ERROR_ACCESS_DENIED:
    case ERROR_SHARING_VIOLATION:
    case ERROR_LOCK_VIOLATION:
        errno = EACCES;
        break;
    case ERROR_FILE_EXISTS:
    case ERROR_ALREADY_EXISTS:
        errno = EEXIST;
        break;
    case ERROR_DISK_FULL:
    case ERROR_HANDLE_DISK_FULL:
        errno = ENOSPC;
        break;
    default:
        errno = EIO;
        break;
    }
    return -1;
}

FILE *yamd_path_fopen(const char *path, const char *mode) {
    wchar_t *wp = path_wide(path), *wm = path_wide_mode(mode);
    FILE *f = NULL;
    if (wp && wm) f = _wfopen(wp, wm);
    free(wp);
    free(wm);
    return f;
}

int yamd_path_remove(const char *path) {
    wchar_t *w = path_wide(path);
    int rc;
    if (!w) return -1;
    rc = _wremove(w);
    free(w);
    return rc;
}

int yamd_path_replace(const char *from, const char *to) {
    wchar_t *wf = path_wide(from), *wt = path_wide(to);
    int rc = -1;
    if (wf && wt) {
        if (MoveFileExW(wf, wt, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) rc = 0;
        else path_set_errno(GetLastError());
    }
    free(wf);
    free(wt);
    return rc;
}

int yamd_path_move(const char *from, const char *to) {
    wchar_t *wf = path_wide(from), *wt = path_wide(to);
    int rc = -1;
    if (wf && wt) {
        if (MoveFileExW(wf, wt, MOVEFILE_WRITE_THROUGH | MOVEFILE_COPY_ALLOWED)) rc = 0;
        else path_set_errno(GetLastError());
    }
    free(wf);
    free(wt);
    return rc;
}

int yamd_path_mkdir(const char *path) {
    wchar_t *w = path_wide(path);
    int rc;
    if (!w) return -1;
    rc = _wmkdir(w);
    free(w);
    return rc;
}

int yamd_path_rmdir(const char *path) {
    wchar_t *w = path_wide(path);
    int rc;
    if (!w) return -1;
    rc = _wrmdir(w);
    free(w);
    return rc;
}

int yamd_path_create_new(const char *path) {
    wchar_t *w = path_wide(path);
    HANDLE h;
    if (!w) return -1;
    h = CreateFileW(w, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    free(w);
    if (h != INVALID_HANDLE_VALUE) {
        CloseHandle(h);
        return 0;
    }
    return path_set_errno(GetLastError());
}

int yamd_path_exists(const char *path) {
    wchar_t *w = path_wide(path);
    DWORD a;
    if (!w) return 0;
    a = GetFileAttributesW(w);
    free(w);
    return a != INVALID_FILE_ATTRIBUTES;
}

int yamd_path_is_dir(const char *path) {
    wchar_t *w = path_wide(path);
    DWORD a;
    if (!w) return 0;
    a = GetFileAttributesW(w);
    free(w);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

int yamd_path_readonly(const char *path) {
    wchar_t *w = path_wide(path);
    DWORD a;
    if (!w) return 0;
    a = GetFileAttributesW(w);
    free(w);
    if (a == INVALID_FILE_ATTRIBUTES) return 0;
    return (a & FILE_ATTRIBUTE_READONLY) != 0;
}

int yamd_path_stat(const char *path, yamd_path_stat_info *out) {
    wchar_t *w = path_wide(path);
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!w) return -1;
    if (!GetFileAttributesExW(w, GetFileExInfoStandard, &d)) {
        DWORD code = GetLastError();
        free(w);
        return path_set_errno(code);
    }
    free(w);
    if (out) {
        out->size = ((uint64_t)d.nFileSizeHigh << 32) | (uint64_t)d.nFileSizeLow;
        out->mtime = ((int64_t)d.ftLastWriteTime.dwHighDateTime << 32) |
                     (int64_t)d.ftLastWriteTime.dwLowDateTime;
        out->is_dir = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    }
    return 0;
}

typedef struct path_find {
    HANDLE h;
    WIN32_FIND_DATAW data;
} path_find;

static int path_copy_name(const wchar_t *src, char *out, size_t cap, int *is_dir, DWORD attrs) {
    int n;
    if (!out || cap == 0) return 0;
    n = WideCharToMultiByte(CP_UTF8, 0, src, -1, out, (int)cap, NULL, NULL);
    if (n <= 0) {
        out[0] = '\0';
        return 0;
    }
    if (is_dir) *is_dir = (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
    return 1;
}

void *yamd_path_find_first(const char *pattern, char *name, size_t name_cap, int *is_dir) {
    wchar_t *wp = path_wide(pattern);
    path_find *f;
    if (!wp) return NULL;
    f = (path_find *)calloc(1, sizeof *f);
    if (!f) { free(wp); return NULL; }
    f->h = FindFirstFileW(wp, &f->data);
    free(wp);
    if (f->h == INVALID_HANDLE_VALUE) {
        free(f);
        return NULL;
    }
    if (!path_copy_name(f->data.cFileName, name, name_cap, is_dir, f->data.dwFileAttributes)) {
        FindClose(f->h);
        free(f);
        return NULL;
    }
    return f;
}

int yamd_path_find_next(void *handle, char *name, size_t name_cap, int *is_dir) {
    path_find *f = (path_find *)handle;
    if (!f) return 0;
    if (!FindNextFileW(f->h, &f->data)) return 0;
    return path_copy_name(f->data.cFileName, name, name_cap, is_dir, f->data.dwFileAttributes);
}

static double path_filetime_seconds(const FILETIME *ft) {
    ULARGE_INTEGER u;
    u.LowPart = ft->dwLowDateTime;
    u.HighPart = ft->dwHighDateTime;
    return ((double)u.QuadPart - 116444736000000000.0) / 10000000.0;
}

void yamd_path_find_info(void *handle, int *is_dir, int *hidden, uint64_t *size,
                         double *mtime, double *ctime) {
    path_find *f = (path_find *)handle;
    if (!f) return;
    if (is_dir) *is_dir = (f->data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    if (hidden) *hidden = (f->data.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0;
    if (size) *size = ((uint64_t)f->data.nFileSizeHigh << 32) | (uint64_t)f->data.nFileSizeLow;
    if (mtime) *mtime = path_filetime_seconds(&f->data.ftLastWriteTime);
    if (ctime) *ctime = path_filetime_seconds(&f->data.ftCreationTime);
}

void yamd_path_find_close(void *handle) {
    path_find *f = (path_find *)handle;
    if (!f) return;
    if (f->h != INVALID_HANDLE_VALUE) FindClose(f->h);
    free(f);
}
#else
FILE *yamd_path_fopen(const char *path, const char *mode) { return fopen(path, mode); }
int yamd_path_remove(const char *path) { return remove(path); }
int yamd_path_replace(const char *from, const char *to) { return rename(from, to); }
int yamd_path_move(const char *from, const char *to) { return rename(from, to); }
int yamd_path_mkdir(const char *path) { return mkdir(path, 0700); }
int yamd_path_rmdir(const char *path) { return rmdir(path); }
int yamd_path_exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0;
}
int yamd_path_is_dir(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}
int yamd_path_readonly(const char *path) {
    struct stat st;
    if (stat(path, &st) != 0) return 0;
    return (st.st_mode & (S_IWUSR | S_IWGRP | S_IWOTH)) == 0;
}
int yamd_path_create_new(const char *path) {
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (fd < 0) return -1;
    close(fd);
    return 0;
}
int yamd_path_stat(const char *path, yamd_path_stat_info *out) {
    struct stat st;
    if (stat(path, &st) != 0) return -1;
    if (out) {
        out->size = (uint64_t)st.st_size;
#if defined(__APPLE__)
        out->mtime = (int64_t)st.st_mtimespec.tv_sec * 1000000000LL + (int64_t)st.st_mtimespec.tv_nsec;
#else
        out->mtime = (int64_t)st.st_mtim.tv_sec * 1000000000LL + (int64_t)st.st_mtim.tv_nsec;
#endif
        out->is_dir = S_ISDIR(st.st_mode);
    }
    return 0;
}
#endif

int yamd_path_copy_permissions(const char *src, const char *dst) {
    if (!src || !dst) return 0;
#if defined(_WIN32)
    {
        wchar_t *ws = path_wide(src), *wd = path_wide(dst);
        PSECURITY_DESCRIPTOR sd = NULL;
        PACL dacl = NULL;
        SECURITY_DESCRIPTOR_CONTROL control = 0;
        DWORD rev = 0, rc, flags = DACL_SECURITY_INFORMATION;
        int ok;

        if (!ws || !wd) {
            free(ws);
            free(wd);
            if (sd) LocalFree(sd);
            return 0;
        }
        rc = GetNamedSecurityInfoW(ws, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                                   NULL, NULL, &dacl, NULL, &sd);
        if (rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND) {
            free(ws);
            free(wd);
            if (sd) LocalFree(sd);
            return 1;
        }
        if (rc != ERROR_SUCCESS || !sd) {
            free(ws);
            free(wd);
            if (sd) LocalFree(sd);
            return 0;
        }
        GetSecurityDescriptorControl(sd, &control, &rev);
        if (control & SE_DACL_PROTECTED) flags |= PROTECTED_DACL_SECURITY_INFORMATION;
        rc = SetNamedSecurityInfoW(wd, SE_FILE_OBJECT, flags, NULL, NULL, dacl, NULL);
        free(ws);
        free(wd);
        LocalFree(sd);
        ok = (rc == ERROR_SUCCESS);
        return ok;
    }
#else
    {
        struct stat st;
        if (stat(src, &st) != 0) return errno == ENOENT;
        return chmod(dst, st.st_mode & 07777) == 0;
    }
#endif
}

int yamd_path_restrict_user_only(const char *path) {
    if (!path || !path[0]) return 0;
#if defined(_WIN32)
    {
        HANDLE tok = NULL;
        DWORD len = 0, acl_size, rc = ERROR_INVALID_PARAMETER;
        char token_buf[512];
        TOKEN_USER *tu;
        ACL *acl;
        wchar_t *w;
        int ok = 0;

        if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) {
            if (GetTokenInformation(tok, TokenUser, token_buf, (DWORD)sizeof token_buf, &len)) {
                tu = (TOKEN_USER *)token_buf;
                acl_size = (DWORD)sizeof(ACL) + (DWORD)sizeof(ACCESS_ALLOWED_ACE) - 1u +
                           GetLengthSid(tu->User.Sid);
                acl = (ACL *)malloc(acl_size);
                if (acl && InitializeAcl(acl, acl_size, ACL_REVISION) &&
                    AddAccessAllowedAce(acl, ACL_REVISION, FILE_ALL_ACCESS, tu->User.Sid)) {
                    w = path_wide(path);
                    if (w) {
                        rc = SetNamedSecurityInfoW(
                            w, SE_FILE_OBJECT,
                            DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                            NULL, NULL, acl, NULL);
                        free(w);
                        ok = (rc == ERROR_SUCCESS);
                    }
                }
                free(acl);
            }
            CloseHandle(tok);
        }
        return ok;
    }
#else
    return chmod(path, 0600) == 0;
#endif
}

/* ---- UTF-8 path normalization, relative paths and dirname (FR-MD-026) ---- */

#if defined(_WIN32)
static wchar_t *path_utf8_to_wide_strict(const char *s) {
    int n;
    wchar_t *w;
    if (!s) return NULL;
    n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    if (n <= 0) return NULL;
    w = (wchar_t *)malloc((size_t)n * sizeof *w);
    if (!w) return NULL;
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n) != n) {
        free(w);
        return NULL;
    }
    return w;
}

static char *path_wide_to_utf8_alloc(const wchar_t *w) {
    int n;
    char *s;
    if (!w) return NULL;
    n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return NULL;
    s = (char *)malloc((size_t)n);
    if (!s) return NULL;
    if (WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL) != n) {
        free(s);
        return NULL;
    }
    return s;
}

static char *path_slashes_forward(char *s) {
    char *p;
    if (!s) return s;
    for (p = s; *p; p++) {
        if (*p == '\\') *p = '/';
    }
    return s;
}
#endif

static char *path_dup(const char *s, size_t n) {
    char *p = (char *)malloc(n + 1);
    if (!p) return NULL;
    if (n) memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

#if defined(_WIN32)
int yamd_path_resolve_full_utf8(const char *base_dir, const char *path_utf8, char **out_abs) {
    wchar_t *wpath = NULL, *wbase = NULL, *wcombo = NULL, *wfull = NULL;
    size_t cap = 512;
    int ok = 0, absolute;
    if (!out_abs) return 0;
    *out_abs = NULL;
    if (!path_utf8) return 0;
    wpath = path_utf8_to_wide_strict(path_utf8);
    if (!wpath) goto done;
    absolute = (wpath[0] == L'/' || wpath[0] == L'\\' ||
                (((wpath[0] >= L'A' && wpath[0] <= L'Z') ||
                  (wpath[0] >= L'a' && wpath[0] <= L'z')) && wpath[1] == L':'));
    if (!absolute && base_dir && base_dir[0]) {
        wbase = path_utf8_to_wide_strict(base_dir);
        if (!wbase) goto done;
    }
    {
        size_t clen = wcslen(wpath) + (wbase ? wcslen(wbase) + 1 : 0) + 1;
        wcombo = (wchar_t *)malloc(clen * sizeof *wcombo);
        if (!wcombo) goto done;
        if (wbase) {
            _snwprintf(wcombo, clen, L"%ls\\%ls", wbase, wpath);
        } else {
            wmemcpy(wcombo, wpath, wcslen(wpath) + 1);
        }
    }
    for (;;) {
        DWORD n;
        wfull = (wchar_t *)malloc(cap * sizeof *wfull);
        if (!wfull) goto done;
        n = GetFullPathNameW(wcombo, (DWORD)cap, wfull, NULL);
        if (n == 0) goto done;
        if (n < cap) break;
        free(wfull);
        wfull = NULL;
        cap = (size_t)n + 1;
        if (cap > (1u << 20)) goto done;
    }
    *out_abs = path_wide_to_utf8_alloc(wfull);
    if (*out_abs) {
        path_slashes_forward(*out_abs);
        ok = 1;
    }
done:
    free(wpath);
    free(wbase);
    free(wcombo);
    free(wfull);
    return ok;
}
#else
static char *path_normalize_posix(const char *input) {
    size_t len = strlen(input);
    char *out = (char *)malloc(len + 2);
    size_t *seg = NULL;
    size_t nseg = 0, i = 0, olen = 0;
    if (!out) return NULL;
    seg = (size_t *)malloc((len + 1) * sizeof *seg);
    if (!seg) { free(out); return NULL; }
    if (input[0] == '/') out[olen++] = '/';
    while (i < len) {
        size_t start = i, slen;
        while (i < len && input[i] == '/') i++;
        start = i;
        while (i < len && input[i] != '/') i++;
        slen = i - start;
        if (slen == 0 || (slen == 1 && input[start] == '.')) continue;
        if (slen == 2 && input[start] == '.' && input[start + 1] == '.') {
            if (nseg > 0) olen = seg[--nseg];
            continue;
        }
        seg[nseg++] = olen;
        if (olen > 0 && out[olen - 1] != '/') out[olen++] = '/';
        memcpy(out + olen, input + start, slen);
        olen += slen;
    }
    if (olen == 0) out[olen++] = '.';
    out[olen] = '\0';
    free(seg);
    return out;
}

int yamd_path_resolve_full_utf8(const char *base_dir, const char *path_utf8, char **out_abs) {
    char *joined;
    size_t blen, plen;
    if (!out_abs) return 0;
    *out_abs = NULL;
    if (!path_utf8) return 0;
    if (path_utf8[0] == '/') {
        *out_abs = path_normalize_posix(path_utf8);
        return *out_abs != NULL;
    }
    if (base_dir && base_dir[0]) {
        blen = strlen(base_dir);
        plen = strlen(path_utf8);
        joined = (char *)malloc(blen + plen + 2);
        if (!joined) return 0;
        memcpy(joined, base_dir, blen);
        joined[blen] = '/';
        memcpy(joined + blen + 1, path_utf8, plen + 1);
    } else {
        char cwd[4096];
        if (!getcwd(cwd, sizeof cwd)) return 0;
        blen = strlen(cwd);
        plen = strlen(path_utf8);
        joined = (char *)malloc(blen + plen + 2);
        if (!joined) return 0;
        memcpy(joined, cwd, blen);
        joined[blen] = '/';
        memcpy(joined + blen + 1, path_utf8, plen + 1);
    }
    {
        char *abs = path_normalize_posix(joined);
        int rooted = abs && abs[0] == '/';
        if (abs && !rooted) {
            char cwd[4096];
            if (getcwd(cwd, sizeof cwd)) {
                size_t cl = strlen(cwd), al = strlen(abs);
                char *r = (char *)malloc(cl + al + 2);
                if (r) {
                    memcpy(r, cwd, cl);
                    r[cl] = '/';
                    memcpy(r + cl + 1, abs, al + 1);
                    free(abs);
                    abs = path_normalize_posix(r);
                    free(r);
                }
            }
        }
        free(joined);
        *out_abs = abs;
        return *out_abs != NULL;
    }
}
#endif

int yamd_path_same_file_utf8(const char *a, const char *b) {
    char *ra = NULL, *rb = NULL;
    int same = 0;
    if (!a || !b) return a == b;
    if (yamd_path_resolve_full_utf8(NULL, a, &ra) && yamd_path_resolve_full_utf8(NULL, b, &rb)) {
#if defined(_WIN32)
        same = _stricmp(ra, rb) == 0;
#else
        same = strcmp(ra, rb) == 0;
#endif
    } else {
        const unsigned char *p = (const unsigned char *)a, *q = (const unsigned char *)b;
        for (;; p++, q++) {
            int ca = *p, cb = *q;
            if (ca == '\\') ca = '/';
            if (cb == '\\') cb = '/';
#if defined(_WIN32)
            if (ca >= 'A' && ca <= 'Z') ca += 32;
            if (cb >= 'A' && cb <= 'Z') cb += 32;
#endif
            if (ca != cb) { same = 0; break; }
            if (!ca) { same = 1; break; }
        }
    }
    free(ra);
    free(rb);
    return same;
}

char *yamd_path_relative_to_utf8(const char *base_dir_abs, const char *target_abs) {
    char *base = NULL, *target = NULL;
    char *out;
    size_t *bs = NULL, *ts = NULL;
    size_t bn = 0, tn = 0, i = 0, j, common = 0, olen = 0;
    if (!target_abs) return NULL;
    if (!yamd_path_resolve_full_utf8(base_dir_abs, target_abs, &target)) return NULL;
    if (!base_dir_abs || !base_dir_abs[0] ||
        !yamd_path_resolve_full_utf8(NULL, base_dir_abs, &base)) {
        return target;
    }
#if defined(_WIN32)
    {
        int drive_diff = 0;
        if ((base[0] && target[0] && base[1] == ':' && target[1] == ':')) {
            drive_diff = tolower((unsigned char)base[0]) != tolower((unsigned char)target[0]);
        } else if ((base[0] == '/') != (target[0] == '/')) {
            drive_diff = 1;
        }
        if (drive_diff) {
            free(base);
            return target;
        }
    }
#endif
    bs = (size_t *)malloc((strlen(base) + 1) * sizeof *bs);
    ts = (size_t *)malloc((strlen(target) + 1) * sizeof *ts);
    out = (char *)malloc(strlen(base) + strlen(target) + 8);
    if (!bs || !ts || !out) {
        free(base); free(target); free(bs); free(ts); free(out);
        return NULL;
    }
    for (i = 0; base[i];) {
        while (base[i] == '/') i++;
        if (!base[i]) break;
        bs[bn++] = i;
        while (base[i] && base[i] != '/') i++;
    }
    for (i = 0; target[i];) {
        while (target[i] == '/') i++;
        if (!target[i]) break;
        ts[tn++] = i;
        while (target[i] && target[i] != '/') i++;
    }
    while (common < bn && common < tn) {
        size_t bl = 0, tl = 0;
        while (base[bs[common] + bl] && base[bs[common] + bl] != '/') bl++;
        while (target[ts[common] + tl] && target[ts[common] + tl] != '/') tl++;
        if (bl != tl) break;
#if defined(_WIN32)
        if (_strnicmp(base + bs[common], target + ts[common], bl) != 0) break;
#else
        if (memcmp(base + bs[common], target + ts[common], bl) != 0) break;
#endif
        common++;
    }
    for (j = common; j < bn; j++) {
        memcpy(out + olen, "../", 3);
        olen += 3;
    }
    for (j = common; j < tn; j++) {
        size_t tl = 0;
        if (olen > 0 && out[olen - 1] != '/') out[olen++] = '/';
        while (target[ts[j] + tl] && target[ts[j] + tl] != '/') tl++;
        memcpy(out + olen, target + ts[j], tl);
        olen += tl;
    }
    if (olen == 0) out[olen++] = '.';
    out[olen] = '\0';
    free(base);
    free(target);
    free(bs);
    free(ts);
    return out;
}

char *yamd_path_dirname_utf8(const char *file_path) {
    char *s;
    size_t n, i;
    if (!file_path || !file_path[0]) return path_dup(".", 1);
    n = strlen(file_path);
    s = path_dup(file_path, n);
    if (!s) return NULL;
    for (i = 0; i < n; i++) {
        if (s[i] == '\\') s[i] = '/';
    }
    while (n > 1 && s[n - 1] == '/') n--;
    s[n] = '\0';
    /* Root "/" stays "/". */
    if (n == 1 && s[0] == '/') return s;
    while (n > 0 && s[n - 1] != '/') n--;
    if (n == 0) {
        free(s);
        return path_dup(".", 1);
    }
    /* Root "/" or "C:/" keeps its slash. */
    if (n == 1) { s[n] = '\0'; return s; }
    if (n == 3 && s[1] == ':') { s[n] = '\0'; return s; }
    while (n > 1 && s[n - 1] == '/') n--;
    s[n] = '\0';
    return s;
}
