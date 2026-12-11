#include "core/encoding.h"
#include "core/utf8.h"

#include <stdlib.h>
#include <string.h>

/* Test seam: the allocation after `n` successful ones fails once, then the
 * counter disables itself. -1 keeps the normal allocator. Tests use this to
 * reach the converter's out-of-memory branches. */
static int g_alloc_fail_after = -1;

void yamd_encoding_test_fail_alloc_after(int n) { g_alloc_fail_after = n; }

static int test_alloc_fails(void) {
    if (g_alloc_fail_after < 0) return 0;
    if (g_alloc_fail_after == 0) {
        g_alloc_fail_after = -1;
        return 1;
    }
    g_alloc_fail_after--;
    return 0;
}

static void *enc_malloc(size_t n) { return test_alloc_fails() ? NULL : malloc(n); }

const char *yamd_encoding_name(yamd_encoding encoding) {
    switch (encoding) {
    case YAMD_ENC_GB18030: return "GB18030";
    case YAMD_ENC_BIG5: return "Big5";
    case YAMD_ENC_SHIFT_JIS: return "Shift_JIS";
    default: return "UTF-8";
    }
}

static int copy_utf8(const char *in, size_t in_len, char **out, size_t *out_len) {
    char *copy;
    if (!yamd_utf8_valid(in, in_len)) return 0;
    copy = (char *)enc_malloc(in_len + 1);
    if (!copy) return 0;
    if (in_len) memcpy(copy, in, in_len);
    copy[in_len] = '\0';
    *out = copy;
    *out_len = in_len;
    return 1;
}

#if defined(_WIN32)

#include <limits.h>
#include <windows.h>

/* Test seam for the Win32 conversion calls: the call after `n` successful
 * ones returns 0 once. This reaches the second-call and empty-result cleanup
 * branches that valid input cannot reach. -1 keeps the real API. */
static int g_winapi_fail_after = -1;

void yamd_encoding_test_fail_winapi_after(int n) { g_winapi_fail_after = n; }

static int test_winapi_fails(void) {
    if (g_winapi_fail_after < 0) return 0;
    if (g_winapi_fail_after == 0) {
        g_winapi_fail_after = -1;
        return 1;
    }
    g_winapi_fail_after--;
    return 0;
}

static int test_mb_to_wc(UINT cp, DWORD flags, const char *in, int in_len,
                         wchar_t *out, int out_len) {
    if (test_winapi_fails()) return 0;
    return MultiByteToWideChar(cp, flags, in, in_len, out, out_len);
}

static int test_wc_to_mb(UINT cp, DWORD flags, const wchar_t *in, int in_len,
                         char *out, int out_len, const char *def, BOOL *used) {
    if (test_winapi_fails()) return 0;
    return WideCharToMultiByte(cp, flags, in, in_len, out, out_len, def, used);
}

static UINT code_page(yamd_encoding encoding) {
    switch (encoding) {
    case YAMD_ENC_GB18030: return 54936;
    case YAMD_ENC_BIG5: return 950;
    case YAMD_ENC_SHIFT_JIS: return 932;
    default: return CP_UTF8;
    }
}

static int win_decode(UINT cp, const char *in, size_t in_len, char **out, size_t *out_len) {
    int wlen, ulen;
    wchar_t *wide;
    char *utf8;

    if (in_len > (size_t)INT_MAX) return 0;
    if (in_len == 0) {
        utf8 = (char *)enc_malloc(1);
        if (!utf8) return 0;
        utf8[0] = '\0';
        *out = utf8;
        *out_len = 0;
        return 1;
    }
    wlen = test_mb_to_wc(cp, MB_ERR_INVALID_CHARS, in, (int)in_len, NULL, 0);
    if (wlen <= 0) return 0;
    wide = (wchar_t *)enc_malloc((size_t)wlen * sizeof *wide);
    if (!wide) return 0;
    if (test_mb_to_wc(cp, MB_ERR_INVALID_CHARS, in, (int)in_len, wide, wlen) != wlen) {
        free(wide);
        return 0;
    }
    ulen = test_wc_to_mb(CP_UTF8, 0, wide, wlen, NULL, 0, NULL, NULL);
    if (ulen <= 0) {
        free(wide);
        return 0;
    }
    utf8 = (char *)enc_malloc((size_t)ulen + 1);
    if (!utf8) {
        free(wide);
        return 0;
    }
    if (test_wc_to_mb(CP_UTF8, 0, wide, wlen, utf8, ulen, NULL, NULL) != ulen) {
        free(wide);
        free(utf8);
        return 0;
    }
    utf8[ulen] = '\0';
    free(wide);
    *out = utf8;
    *out_len = (size_t)ulen;
    return 1;
}

static int win_encode(UINT cp, const char *utf8, size_t len, char **out, size_t *out_len) {
    int wlen, blen;
    wchar_t *wide;
    char *bytes, *back = NULL;
    size_t back_len = 0;

    if (len > (size_t)INT_MAX) return 0;
    if (len == 0) {
        bytes = (char *)enc_malloc(1);
        if (!bytes) return 0;
        bytes[0] = '\0';
        *out = bytes;
        *out_len = 0;
        return 1;
    }
    wlen = test_mb_to_wc(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, (int)len, NULL, 0);
    if (wlen <= 0) return 0;
    wide = (wchar_t *)enc_malloc((size_t)wlen * sizeof *wide);
    if (!wide) return 0;
    if (test_mb_to_wc(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, (int)len, wide, wlen) != wlen) {
        free(wide);
        return 0;
    }
    /* WC_NO_BEST_FIT_CHARS is rejected for GB18030 (ERROR_INVALID_FLAGS), so
     * convert normally and prove the mapping by decoding the result again. */
    blen = test_wc_to_mb(cp, 0, wide, wlen, NULL, 0, NULL, NULL);
    if (blen <= 0) {
        free(wide);
        return 0;
    }
    bytes = (char *)enc_malloc((size_t)blen + 1);
    if (!bytes) {
        free(wide);
        return 0;
    }
    if (test_wc_to_mb(cp, 0, wide, wlen, bytes, blen, NULL, NULL) != blen) {
        free(wide);
        free(bytes);
        return 0;
    }
    free(wide);
    bytes[blen] = '\0';
    if (!win_decode(cp, bytes, (size_t)blen, &back, &back_len) ||
        back_len != len || memcmp(back, utf8, len) != 0) {
        free(back);
        free(bytes);
        return 0;
    }
    free(back);
    *out = bytes;
    *out_len = (size_t)blen;
    return 1;
}

int yamd_encoding_decode(yamd_encoding encoding, const char *in, size_t in_len,
                         char **out, size_t *out_len) {
    if (!out || !out_len) return 0;
    *out = NULL;
    *out_len = 0;
    if (!in && in_len) return 0;
    if (encoding == YAMD_ENC_UTF8) return copy_utf8(in, in_len, out, out_len);
    return win_decode(code_page(encoding), in, in_len, out, out_len);
}

int yamd_encoding_encode(yamd_encoding encoding, const char *utf8, size_t len,
                         char **out, size_t *out_len) {
    if (!out || !out_len) return 0;
    *out = NULL;
    *out_len = 0;
    if (!utf8 && len) return 0;
    if (encoding == YAMD_ENC_UTF8) return copy_utf8(utf8, len, out, out_len);
    return win_encode(code_page(encoding), utf8, len, out, out_len);
}

#else /* POSIX: iconv */

#include <errno.h>
#include <iconv.h>

static void *enc_realloc(void *ptr, size_t n) {
    return test_alloc_fails() ? NULL : realloc(ptr, n);
}

static const char *iconv_name(yamd_encoding encoding) {
    switch (encoding) {
    case YAMD_ENC_GB18030: return "GB18030";
    case YAMD_ENC_BIG5: return "BIG5";
    case YAMD_ENC_SHIFT_JIS: return "SHIFT_JIS";
    default: return "UTF-8";
    }
}

static int grow_buffer(char **buf, size_t *cap, char **outp, size_t *out_left) {
    size_t used = (size_t)(*outp - *buf);
    size_t next = *cap * 2;
    char *grown = (char *)enc_realloc(*buf, next);
    if (!grown) return 0;
    *buf = grown;
    *cap = next;
    *outp = grown + used;
    *out_left = next - used;
    return 1;
}

static int iconv_convert(const char *to, const char *from, const char *in, size_t in_len,
                         char **out, size_t *out_len) {
    iconv_t cd = iconv_open(to, from);
    size_t cap, out_left, in_left;
    char *buf, *inp, *outp;

    if (cd == (iconv_t)-1) return 0;
    cap = in_len ? in_len * 4 + 16 : 16;
    buf = (char *)enc_malloc(cap);
    if (!buf) {
        iconv_close(cd);
        return 0;
    }
    inp = (char *)in;
    in_left = in_len;
    outp = buf;
    out_left = cap;

    while (in_left) {
        size_t r = iconv(cd, &inp, &in_left, &outp, &out_left);
        if (r != (size_t)-1) continue;
        if (errno != E2BIG) {
            free(buf);
            iconv_close(cd);
            return 0;
        }
        if (!grow_buffer(&buf, &cap, &outp, &out_left)) {
            free(buf);
            iconv_close(cd);
            return 0;
        }
    }
    for (;;) {
        size_t r = iconv(cd, NULL, NULL, &outp, &out_left);
        if (r != (size_t)-1) break;
        if (errno != E2BIG) {
            free(buf);
            iconv_close(cd);
            return 0;
        }
        if (!grow_buffer(&buf, &cap, &outp, &out_left)) {
            free(buf);
            iconv_close(cd);
            return 0;
        }
    }
    if (out_left == 0 && !grow_buffer(&buf, &cap, &outp, &out_left)) {
        free(buf);
        iconv_close(cd);
        return 0;
    }
    *outp = '\0';
    *out = buf;
    *out_len = (size_t)(outp - buf);
    iconv_close(cd);
    return 1;
}

int yamd_encoding_decode(yamd_encoding encoding, const char *in, size_t in_len,
                         char **out, size_t *out_len) {
    if (!out || !out_len) return 0;
    *out = NULL;
    *out_len = 0;
    if (!in && in_len) return 0;
    if (encoding == YAMD_ENC_UTF8) return copy_utf8(in, in_len, out, out_len);
    return iconv_convert("UTF-8", iconv_name(encoding), in, in_len, out, out_len);
}

int yamd_encoding_encode(yamd_encoding encoding, const char *utf8, size_t len,
                         char **out, size_t *out_len) {
    if (!out || !out_len) return 0;
    *out = NULL;
    *out_len = 0;
    if (!utf8 && len) return 0;
    if (encoding == YAMD_ENC_UTF8) return copy_utf8(utf8, len, out, out_len);
    return iconv_convert(iconv_name(encoding), "UTF-8", utf8, len, out, out_len);
}

#endif
