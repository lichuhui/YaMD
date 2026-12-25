#include "support/path.h"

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
