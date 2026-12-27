/* File cases: reading, the BOM, newline style, the atomic save that keeps the
 * original intact when a write fails (docs/04 §4.7.2, docs/05 NFR-STAB-009),
 * and the M1 encoding round trip (TC-TXT-014, NFR-COMPAT-008). M5 adds the
 * newline majority rule (TC-FILE-001), the three-by-three lossless round trip
 * (TC-FILE-002), a forced kill between temp write and replace (TC-FILE-003),
 * a read-only destination (TC-FILE-004) and a full disk (TC-FILE-005).
 * Recovery snapshots and external-change detection follow in M5.
 */
#include "test.h"

#include "fixtures/fixture_doc.h"
#include "fixtures/fixture_clock.h"
#include "fixtures/fixture_memfs.h"
#include "core/text_util.h"
#include "core/md.h"
#include "service/file.h"
#include "service/fileops.h"
#include "service/search.h"
#include "service/session.h"
#include "service/settings.h"
#include "service/spell.h"
#include "service/task.h"
#include "service/workspace.h"
#include "shell/app.h"
#include "shell/doc_view.h"
#include "shell/ui_cui.h"
#include "support/clock.h"
#include "support/log.h"
#include "support/path.h"

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(_WIN32)
#include <direct.h>
#include <io.h>
#include <process.h>
#include <windows.h>
#include <aclapi.h>
#include <sys/stat.h>
#include <sys/utime.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <utime.h>
#endif

static void case_round_trip(void) {
    yamd_doc doc;
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_memfs_install() != NULL);
    char err[256];
    const char *text;
    size_t len = 0;

    yamd_memfs_put("/a.md", "# t\n\nbody\n", 10);
    YAMD_CHECK(yamd_file_open(&doc, "/a.md", err, sizeof err));
    YAMD_CHECK_INT(doc.len, 10);
    YAMD_CHECK_INT(doc.modified, 0);
    YAMD_CHECK(yamd_file_save(&doc, err, sizeof err));
    text = yamd_memfs_get("/a.md", &len);
    YAMD_CHECK(text != NULL && len == 10);
    if (text) YAMD_CHECK_MEM(text, "# t\n\nbody\n", 10);
    yamd_fixture_doc_dispose(&doc);
    yamd_memfs_reset();
}

static void case_bom_round_trip(void) {
    /* FR-FILE-003 */
    yamd_doc doc;
    yamd_doc_init(&doc);
    char err[256];
    const char *text;
    size_t len = 0;
    static const char kBomFile[] = "\xef\xbb\xbfhello";

    YAMD_CHECK(yamd_memfs_install() != NULL);
    yamd_memfs_put("/bom.md", kBomFile, 8);
    YAMD_CHECK(yamd_file_open(&doc, "/bom.md", err, sizeof err));
    YAMD_CHECK_INT(doc.len, 5);           /* the BOM is not in the buffer */
    YAMD_CHECK_STR(yamd_doc_text(&doc), "hello");
    YAMD_CHECK_INT(doc.bom, 1);
    YAMD_CHECK(yamd_file_save(&doc, err, sizeof err));
    text = yamd_memfs_get("/bom.md", &len);
    YAMD_CHECK(text != NULL && len == 8);
    if (text) YAMD_CHECK_MEM(text, kBomFile, 8);
    yamd_fixture_doc_dispose(&doc);
    yamd_memfs_reset();
}

static void case_missing_file(void) {
    yamd_doc doc;
    yamd_doc_init(&doc);
    char err[256];
    YAMD_CHECK(yamd_memfs_install() != NULL);
    YAMD_CHECK_FALSE(yamd_file_open(&doc, "/nope.md", err, sizeof err));
    YAMD_CHECK(strstr(err, "cannot read") != NULL);
}

static void case_failed_save_keeps_original(void) {
    yamd_doc doc;
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_memfs_install() != NULL);
    char err[256];
    const char *text;
    size_t len = 0;

    yamd_fixture_doc_from(&doc, "original\n");
    yamd_doc_set_path(&doc, "/c.md");
    yamd_memfs_put("/c.md", "original\n", 9);
    /* A real edit, so the document is in the unsaved state a failed save must
     * preserve. */
    yamd_doc_to_end(&doc);
    YAMD_CHECK(yamd_doc_insert(&doc, "!", 1));

    yamd_memfs_fail_next(YAMD_MEMFS_FAULT_WRITE);
    YAMD_CHECK_FALSE(yamd_file_save(&doc, err, sizeof err));
    text = yamd_memfs_get("/c.md", &len);
    YAMD_CHECK(text != NULL && len == 9);
    if (text) YAMD_CHECK_MEM(text, "original\n", 9);
    YAMD_CHECK_INT(doc.modified, 1);

    /* The next save, without the injected failure, succeeds. */
    YAMD_CHECK(yamd_file_save(&doc, err, sizeof err));
    YAMD_CHECK_INT(doc.modified, 0);
    text = yamd_memfs_get("/c.md", &len);
    YAMD_CHECK(text != NULL && len == 10);
    if (text) YAMD_CHECK_MEM(text, "original\n!", 10);

    yamd_fixture_doc_dispose(&doc);
    yamd_memfs_reset();
}

static void case_base_name(void) {
    YAMD_CHECK_STR(yamd_file_base_name("/a/b/c.md"), "c.md");
    YAMD_CHECK_STR(yamd_file_base_name("C:\\dir\\c.md"), "c.md");
    YAMD_CHECK_STR(yamd_file_base_name("c.md"), "c.md");
    YAMD_CHECK_STR(yamd_file_base_name(""), "");
    YAMD_CHECK_STR(yamd_file_base_name(NULL), "");
}

/* Failing at the replace step leaves neither a changed file nor a temporary
 * file behind (docs/06 TC-FILE-005 in miniature). */
static void case_failed_replace_cleans_up(void) {
    yamd_doc doc;
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_memfs_install() != NULL);
    char err[256];

    yamd_fixture_doc_from(&doc, "new\n");
    yamd_doc_set_path(&doc, "/d.md");
    yamd_memfs_put("/d.md", "old\n", 4);
    yamd_memfs_fail_next(YAMD_MEMFS_FAULT_REPLACE);
    YAMD_CHECK_FALSE(yamd_file_save(&doc, err, sizeof err));
    YAMD_CHECK_INT(yamd_memfs_temp_count(), 0);
    YAMD_CHECK_MEM(yamd_memfs_get("/d.md", NULL), "old\n", 4);
    yamd_fixture_doc_dispose(&doc);
    yamd_memfs_reset();
}


static char *read_all_bytes(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    char *buf;
    long size;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    size = ftell(f);
    if (size < 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    buf = (char *)malloc((size_t)size + 1);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)size, f) != (size_t)size) {
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    buf[size] = '\0';
    *out_len = (size_t)size;
    return buf;
}

/* TC-TXT-014: a file in each supported non-UTF-8 encoding opens to the same
 * text and saves back to the same bytes. */
static void case_encoding_roundtrip(void) {
    /* FR-FILE-003 */
    static const struct {
        const char *file;
        yamd_encoding encoding;
        const char *needle;
    } cases[] = {
        { "gb18030.txt", YAMD_ENC_GB18030, "你好" },
        { "big5.txt", YAMD_ENC_BIG5, "測試" },
        { "shift_jis.txt", YAMD_ENC_SHIFT_JIS, "日本語" }
    };
    char dir[512], err[256];
    size_t i;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        char src[1024], dst[1024];
        size_t src_len = 0, saved_len = 0;
        char *src_data, *saved;
        yamd_doc doc;
        FILE *f;

        snprintf(src, sizeof src, "%s/encoding/%s", YAMD_TEST_DATA_DIR, cases[i].file);
        snprintf(dst, sizeof dst, "%s/%s", dir, cases[i].file);
        src_data = read_all_bytes(src, &src_len);
        YAMD_CHECK(src_data != NULL);
        if (!src_data) continue;
        f = fopen(dst, "wb");
        YAMD_CHECK(f != NULL);
        if (!f) {
            free(src_data);
            continue;
        }
        YAMD_CHECK_INT(fwrite(src_data, 1, src_len, f), src_len);
        fclose(f);

        yamd_doc_init(&doc);
        YAMD_CHECK(yamd_file_open_encoding(&doc, dst, cases[i].encoding, err, sizeof err));
        YAMD_CHECK_INT(doc.encoding, cases[i].encoding);
        YAMD_CHECK_INT(doc.bom, 0);
        YAMD_CHECK(doc.len > 0);
        YAMD_CHECK(strstr(yamd_doc_text(&doc), cases[i].needle) != NULL);
        if (!yamd_file_save(&doc, err, sizeof err)) {
            yamd_test_fail(__FILE__, __LINE__, "yamd_file_save", "%s: %s", cases[i].file, err);
            free(src_data);
            yamd_doc_free(&doc);
            continue;
        }
        saved = read_all_bytes(dst, &saved_len);
        YAMD_CHECK(saved != NULL);
        YAMD_CHECK_INT(saved_len, src_len);
        if (saved && saved_len == src_len) YAMD_CHECK_MEM(saved, src_data, src_len);
        free(saved);
        free(src_data);
        yamd_doc_free(&doc);
    }
    yamd_test_temp_cleanup(dir);
}

/* Rewrites LF bytes to the requested newline without touching any other
 * byte. All supported encodings are ASCII-compatible at 0x0A, so the encoded
 * sample keeps its characters and only its line breaks change. */
static char *rewrite_newlines(const char *src, size_t src_len, const char *eol,
                              size_t eol_len, size_t *out_len) {
    size_t breaks = 0, i, at = 0;
    char *out;

    for (i = 0; i < src_len; i++)
        if (src[i] == '\n') breaks++;
    out = (char *)malloc(src_len + breaks * (eol_len - 1) + 1);
    if (!out) return NULL;
    for (i = 0; i < src_len; i++) {
        if (src[i] == '\n') {
            memcpy(out + at, eol, eol_len);
            at += eol_len;
        } else {
            out[at++] = src[i];
        }
    }
    out[at] = '\0';
    *out_len = at;
    return out;
}

/* AC-M1-5: open, save without editing, and compare every byte for each
 * supported encoding and each newline style. */
static void case_eol_roundtrip(void) {
    static const struct {
        yamd_encoding encoding;
        const char *file;      /* NULL means the inline UTF-8 sample */
        const char *needle;
    } encodings[] = {
        { YAMD_ENC_UTF8, NULL, "你好" },
        { YAMD_ENC_GB18030, "gb18030.txt", "你好" },
        { YAMD_ENC_BIG5, "big5.txt", "測試" },
        { YAMD_ENC_SHIFT_JIS, "shift_jis.txt", "日本語" }
    };
    static const struct {
        const char *name;
        const char *bytes;
        size_t len;
        yamd_eol eol;
    } eols[] = {
        { "LF", "\n", 1, YAMD_EOL_LF },
        { "CRLF", "\r\n", 2, YAMD_EOL_CRLF },
        { "CR", "\r", 1, YAMD_EOL_CR }
    };
    static const char kInlineUtf8[] = "YaMD encoding test\nline1: 你好\nline2: 测试\n";
    char dir[512], err[256];
    size_t ei, ni;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    for (ei = 0; ei < sizeof encodings / sizeof encodings[0]; ei++) {
        char *src_data = NULL;
        size_t src_len = 0;

        if (encodings[ei].file) {
            char src[1024];
            snprintf(src, sizeof src, "%s/encoding/%s",
                     YAMD_TEST_DATA_DIR, encodings[ei].file);
            src_data = read_all_bytes(src, &src_len);
        } else {
            src_len = sizeof kInlineUtf8 - 1;
            src_data = (char *)malloc(src_len + 1);
            if (src_data) {
                memcpy(src_data, kInlineUtf8, src_len);
                src_data[src_len] = '\0';
            }
        }
        YAMD_CHECK(src_data != NULL);
        if (!src_data) continue;

        for (ni = 0; ni < sizeof eols / sizeof eols[0]; ni++) {
            char path[600];
            char *variant, *saved;
            size_t variant_len = 0, saved_len = 0;
            yamd_doc doc;
            FILE *f;

            variant = rewrite_newlines(src_data, src_len, eols[ni].bytes,
                                       eols[ni].len, &variant_len);
            YAMD_CHECK(variant != NULL);
            if (!variant) continue;
            snprintf(path, sizeof path, "%s/%s-%s.md", dir,
                     yamd_encoding_name(encodings[ei].encoding), eols[ni].name);
            f = fopen(path, "wb");
            YAMD_CHECK(f != NULL);
            if (!f) {
                free(variant);
                continue;
            }
            YAMD_CHECK_INT(fwrite(variant, 1, variant_len, f), variant_len);
            fclose(f);

            yamd_doc_init(&doc);
            YAMD_CHECK(yamd_file_open_encoding(&doc, path, encodings[ei].encoding,
                                               err, sizeof err));
            YAMD_CHECK_INT(doc.encoding, encodings[ei].encoding);
            YAMD_CHECK_INT(doc.bom, 0);
            YAMD_CHECK_INT(doc.eol, eols[ni].eol);
            YAMD_CHECK_INT(doc.modified, 0);
            YAMD_CHECK(strstr(yamd_doc_text(&doc), encodings[ei].needle) != NULL);
            YAMD_CHECK(yamd_file_save(&doc, err, sizeof err));
            YAMD_CHECK_INT(doc.modified, 0);

            saved = read_all_bytes(path, &saved_len);
            YAMD_CHECK(saved != NULL);
            YAMD_CHECK_INT(saved_len, variant_len);
            if (saved && saved_len == variant_len)
                YAMD_CHECK_MEM(saved, variant, variant_len);
            free(saved);
            yamd_doc_free(&doc);
            free(variant);
        }
        free(src_data);
    }
    yamd_test_temp_cleanup(dir);
}

/* Encoding edges the round-trip case does not need: names, empty input, and
 * the strict failures that keep an unmappable character from being replaced. */
static void case_encoding_errors(void) {
    char *out = NULL;
    size_t len = 0;
    char bad[1];
    char gb[1];
    int e;

    YAMD_CHECK_STR(yamd_encoding_name(YAMD_ENC_UTF8), "UTF-8");
    YAMD_CHECK_STR(yamd_encoding_name(YAMD_ENC_GB18030), "GB18030");
    YAMD_CHECK_STR(yamd_encoding_name(YAMD_ENC_BIG5), "Big5");
    YAMD_CHECK_STR(yamd_encoding_name(YAMD_ENC_SHIFT_JIS), "Shift_JIS");

    for (e = YAMD_ENC_UTF8; e <= YAMD_ENC_SHIFT_JIS; e++) {
        out = NULL;
        len = 0;
        YAMD_CHECK(yamd_encoding_decode((yamd_encoding)e, "", 0, &out, &len));
        YAMD_CHECK_INT(len, 0);
        free(out);
        out = NULL;
        len = 0;
        YAMD_CHECK(yamd_encoding_encode((yamd_encoding)e, "", 0, &out, &len));
        YAMD_CHECK_INT(len, 0);
        free(out);
    }

    bad[0] = (char)-1;
    gb[0] = (char)-127;
    YAMD_CHECK_FALSE(yamd_encoding_decode(YAMD_ENC_UTF8, bad, 1, &out, &len));
    YAMD_CHECK_FALSE(yamd_encoding_decode(YAMD_ENC_GB18030, gb, 1, &out, &len));
    YAMD_CHECK_FALSE(yamd_encoding_decode(YAMD_ENC_BIG5, bad, 1, &out, &len));
    YAMD_CHECK_FALSE(yamd_encoding_decode(YAMD_ENC_SHIFT_JIS, bad, 1, &out, &len));
    YAMD_CHECK_FALSE(yamd_encoding_encode(YAMD_ENC_BIG5, "😀", 4, &out, &len));
    YAMD_CHECK_FALSE(yamd_encoding_encode(YAMD_ENC_SHIFT_JIS, "😀", 4, &out, &len));
    YAMD_CHECK_FALSE(yamd_encoding_encode(YAMD_ENC_GB18030, bad, 1, &out, &len));
    YAMD_CHECK_FALSE(yamd_encoding_decode(YAMD_ENC_GB18030, NULL, 1, &out, &len));
    YAMD_CHECK_FALSE(yamd_encoding_decode(YAMD_ENC_GB18030, "", 0, NULL, NULL));
    YAMD_CHECK_FALSE(yamd_encoding_encode(YAMD_ENC_GB18030, NULL, 1, &out, &len));
    YAMD_CHECK_FALSE(yamd_encoding_encode(YAMD_ENC_GB18030, "", 0, NULL, NULL));

    /* The other half of each NULL check: one output pointer is valid. */
    out = NULL;
    len = 0;
    YAMD_CHECK_FALSE(yamd_encoding_decode(YAMD_ENC_GB18030, "a", 1, NULL, &len));
    YAMD_CHECK_FALSE(yamd_encoding_decode(YAMD_ENC_GB18030, "a", 1, &out, NULL));
    YAMD_CHECK_FALSE(yamd_encoding_encode(YAMD_ENC_GB18030, "a", 1, NULL, &len));
    YAMD_CHECK_FALSE(yamd_encoding_encode(YAMD_ENC_GB18030, "a", 1, &out, NULL));

    /* NULL with zero length is the empty document, not an error. */
    out = NULL;
    len = 1;
    YAMD_CHECK(yamd_encoding_decode(YAMD_ENC_GB18030, NULL, 0, &out, &len));
    YAMD_CHECK_INT(len, 0);
    free(out);
    out = NULL;
    len = 1;
    YAMD_CHECK(yamd_encoding_encode(YAMD_ENC_GB18030, NULL, 0, &out, &len));
    YAMD_CHECK_INT(len, 0);
    free(out);

    /* An unknown enum falls back to UTF-8, like the name table. */
    YAMD_CHECK_STR(yamd_encoding_name((yamd_encoding)99), "UTF-8");
    out = NULL;
    len = 0;
    YAMD_CHECK(yamd_encoding_decode((yamd_encoding)99, "a", 1, &out, &len));
    YAMD_CHECK_STR(out, "a");
    free(out);
    out = NULL;
    len = 0;
    YAMD_CHECK(yamd_encoding_encode((yamd_encoding)99, "a", 1, &out, &len));
    YAMD_CHECK_STR(out, "a");
    free(out);

    /* The converter guards the int-sized Win32 length before reading. */
#if defined(_WIN32) && defined(SIZE_MAX) && SIZE_MAX > UINT_MAX
    out = NULL;
    len = 0;
    YAMD_CHECK_FALSE(yamd_encoding_decode(YAMD_ENC_GB18030, "x",
                                          (size_t)INT_MAX + 1, &out, &len));
    YAMD_CHECK_FALSE(yamd_encoding_encode(YAMD_ENC_GB18030, "x",
                                          (size_t)INT_MAX + 1, &out, &len));
#endif
}

/* Allocation failures in the converter: every partial buffer is released and
 * the output stays empty. */
static void case_encoding_oom(void) {
    char *out = NULL;
    size_t len = 0;
    char gb_text[2];
    int e;

    gb_text[0] = (char)-42;   /* 0xD6 */
    gb_text[1] = (char)-48;   /* 0xD0 */   /* 中 in GB18030 */

    yamd_encoding_test_fail_alloc_after(0);
    YAMD_CHECK_FALSE(yamd_encoding_decode(YAMD_ENC_UTF8, "a", 1, &out, &len));
    YAMD_CHECK(out == NULL);
    YAMD_CHECK_INT(len, 0);
    yamd_encoding_test_fail_alloc_after(0);
    YAMD_CHECK_FALSE(yamd_encoding_encode(YAMD_ENC_UTF8, "a", 1, &out, &len));
    YAMD_CHECK(out == NULL);
    YAMD_CHECK_INT(len, 0);
    yamd_encoding_test_fail_alloc_after(-1);

    for (e = YAMD_ENC_GB18030; e <= YAMD_ENC_SHIFT_JIS; e++) {
        out = NULL;
        len = 0;
        yamd_encoding_test_fail_alloc_after(0);
        YAMD_CHECK_FALSE(yamd_encoding_decode((yamd_encoding)e, "", 0, &out, &len));
        YAMD_CHECK(out == NULL);
        yamd_encoding_test_fail_alloc_after(0);
        YAMD_CHECK_FALSE(yamd_encoding_encode((yamd_encoding)e, "", 0, &out, &len));
        YAMD_CHECK(out == NULL);
        yamd_encoding_test_fail_alloc_after(-1);
    }

    /* Decode: the first allocation is the conversion buffer on both
     * platforms; on Windows the second one is the UTF-8 result. */
    out = NULL;
    len = 0;
    yamd_encoding_test_fail_alloc_after(0);
    YAMD_CHECK_FALSE(yamd_encoding_decode(YAMD_ENC_GB18030, gb_text, 2, &out, &len));
    YAMD_CHECK(out == NULL);
#if defined(_WIN32)
    yamd_encoding_test_fail_alloc_after(1);
    YAMD_CHECK_FALSE(yamd_encoding_decode(YAMD_ENC_GB18030, gb_text, 2, &out, &len));
    YAMD_CHECK(out == NULL);
#endif
    yamd_encoding_test_fail_alloc_after(-1);

    /* Encode: the first allocation is the conversion buffer on both
     * platforms; Windows then allocates the wide and encoded buffers. */
    out = NULL;
    len = 0;
    yamd_encoding_test_fail_alloc_after(0);
    YAMD_CHECK_FALSE(yamd_encoding_encode(YAMD_ENC_GB18030, "中", 3, &out, &len));
    YAMD_CHECK(out == NULL);
#if defined(_WIN32)
    yamd_encoding_test_fail_alloc_after(1);
    YAMD_CHECK_FALSE(yamd_encoding_encode(YAMD_ENC_GB18030, "中", 3, &out, &len));
    YAMD_CHECK(out == NULL);
    yamd_encoding_test_fail_alloc_after(2);
    YAMD_CHECK_FALSE(yamd_encoding_encode(YAMD_ENC_GB18030, "中", 3, &out, &len));
    YAMD_CHECK(out == NULL);
#endif
    yamd_encoding_test_fail_alloc_after(-1);

    /* The clean paths still round-trip after the failures. */
    out = NULL;
    len = 0;
    YAMD_CHECK(yamd_encoding_decode(YAMD_ENC_GB18030, gb_text, 2, &out, &len));
    YAMD_CHECK_INT(len, 3);
    YAMD_CHECK_STR(out, "中");
    free(out);
    out = NULL;
    len = 0;
    YAMD_CHECK(yamd_encoding_encode(YAMD_ENC_GB18030, "中", 3, &out, &len));
    YAMD_CHECK_INT(len, 2);
    YAMD_CHECK_INT((unsigned char)out[0], 0xD6);
    YAMD_CHECK_INT((unsigned char)out[1], 0xD0);
    free(out);
    yamd_encoding_test_fail_alloc_after(-1);
}

#if defined(_WIN32)
/* The Win32 API calls are the only way to reach the second conversion and
 * empty-result cleanup branches. Fail each API call in turn; a successful
 * call after the injected index must still return the right bytes. */
static void case_winapi_failures(void) {
    char gb_text[2];
    char *out;
    size_t len;
    int k, ok;

    gb_text[0] = (char)-42;   /* 0xD6 */
    gb_text[1] = (char)-48;   /* 0xD0 */

    for (k = 0; k < 6; k++) {
        out = NULL;
        len = 0;
        yamd_encoding_test_fail_winapi_after(k);
        ok = yamd_encoding_decode(YAMD_ENC_GB18030, gb_text, 2, &out, &len);
        yamd_encoding_test_fail_winapi_after(-1);
        if (ok) {
            YAMD_CHECK_INT(len, 3);
            YAMD_CHECK_STR(out, "中");
            free(out);
        } else {
            YAMD_CHECK(out == NULL);
            YAMD_CHECK_INT(len, 0);
        }
    }

    for (k = 0; k < 10; k++) {
        out = NULL;
        len = 0;
        yamd_encoding_test_fail_winapi_after(k);
        ok = yamd_encoding_encode(YAMD_ENC_GB18030, "中", 3, &out, &len);
        yamd_encoding_test_fail_winapi_after(-1);
        if (ok) {
            YAMD_CHECK_INT(len, 2);
            YAMD_CHECK_INT((unsigned char)out[0], 0xD6);
            YAMD_CHECK_INT((unsigned char)out[1], 0xD0);
            free(out);
        } else {
            YAMD_CHECK(out == NULL);
            YAMD_CHECK_INT(len, 0);
        }
    }
}
#endif

/* TC-FILE-001: a file with mixed line endings is saved with the style that
 * occurs most often; CRLF is one break, not a CR followed by an LF. */
static void case_eol_majority(void) {
    /* FR-FILE-004 */
    char dir[512], path[600], err[256];
    size_t len = 0;
    char *bytes;
    yamd_doc doc;
    FILE *f;
    static const char kMixed[] = "a\r\nb\r\nc\nd\r\ne"; /* 3 CRLF, 1 LF */
    static const char kTie[] = "a\r\nb\nc";             /* 1 and 1: LF wins */
    static const struct {
        const char *text;
        yamd_eol want;
    } in_memory[] = {
        { "a\r\nb\r\nc\nd\r\ne", YAMD_EOL_CRLF },
        { "a\nb\nc\r\nd\n", YAMD_EOL_LF },
        { "a\rb\rc\r\nd", YAMD_EOL_CR },
        { "a\r\nb\nc", YAMD_EOL_LF },
        { "a\rb\nc\r", YAMD_EOL_CR },
        { "no breaks", YAMD_EOL_LF }
    };
    size_t i;

    for (i = 0; i < sizeof in_memory / sizeof in_memory[0]; i++)
        YAMD_CHECK_INT(yamd_text_detect_eol(in_memory[i].text, strlen(in_memory[i].text)),
                       in_memory[i].want);

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(path, sizeof path, "%s/mixed.md", dir);
    f = fopen(path, "wb");
    YAMD_CHECK(f != NULL);
    if (!f) return;
    YAMD_CHECK_INT(fwrite(kMixed, 1, sizeof kMixed - 1, f), sizeof kMixed - 1);
    fclose(f);
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_file_open(&doc, path, err, sizeof err));
    YAMD_CHECK_INT(doc.eol, YAMD_EOL_CRLF);
    /* The mixed bytes stay in the buffer verbatim, so saving without edits is
     * still a lossless round trip. */
    YAMD_CHECK_INT(doc.len, sizeof kMixed - 1);
    YAMD_CHECK_MEM(yamd_doc_text(&doc), kMixed, sizeof kMixed - 1);
    YAMD_CHECK(yamd_file_save(&doc, err, sizeof err));
    bytes = read_all_bytes(path, &len);
    YAMD_CHECK(bytes != NULL);
    if (bytes) {
        YAMD_CHECK_INT(len, sizeof kMixed - 1);
        YAMD_CHECK_MEM(bytes, kMixed, sizeof kMixed - 1);
        free(bytes);
    }
    yamd_doc_free(&doc);

    /* A tie between two styles resolves to LF deterministically, and the
     * majority is counted over the encoded bytes of a non-UTF-8 file too. */
    {
        char *encoded = NULL;
        size_t elen = 0;
        static const char kGb[] = "标题\r\n第一行\r\n第二行\n第三行";
        YAMD_CHECK(yamd_encoding_encode(YAMD_ENC_GB18030, kGb, strlen(kGb), &encoded, &elen));
        snprintf(path, sizeof path, "%s/mixed-gb.md", dir);
        f = fopen(path, "wb");
        YAMD_CHECK(f != NULL);
        if (f) {
            YAMD_CHECK_INT(fwrite(encoded, 1, elen, f), elen);
            fclose(f);
        }
        free(encoded);
        yamd_doc_init(&doc);
        YAMD_CHECK(yamd_file_open_encoding(&doc, path, YAMD_ENC_GB18030, err, sizeof err));
        YAMD_CHECK_INT(doc.eol, YAMD_EOL_CRLF);
        YAMD_CHECK(strstr(yamd_doc_text(&doc), "第一行") != NULL);
        yamd_doc_free(&doc);
    }
    /* Tie through a file: open records LF. */
    snprintf(path, sizeof path, "%s/tie.md", dir);
    f = fopen(path, "wb");
    YAMD_CHECK(f != NULL);
    if (f) {
        YAMD_CHECK_INT(fwrite(kTie, 1, sizeof kTie - 1, f), sizeof kTie - 1);
        fclose(f);
    }
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_file_open(&doc, path, err, sizeof err));
    YAMD_CHECK_INT(doc.eol, YAMD_EOL_LF);
    yamd_doc_free(&doc);
    yamd_test_temp_cleanup(dir);
}

/* TC-FILE-002: open, do not modify, save: the file is byte-identical for
 * three encodings times three newline styles (NFR-PERF-036, NFR-STAB-012). */
static void case_lossless_matrix(void) {
    /* FR-FILE-003, FR-FILE-004 */
    static const struct {
        yamd_encoding encoding;
        const char *text;
        const char *needle;
    } encodings[] = {
        { YAMD_ENC_UTF8, "# 标题\n\nline1: 你好\nline2: 测试\n", "你好" },
        { YAMD_ENC_GB18030, "# 标题\n\nline1: 你好\nline2: 测试\n", "你好" },
        { YAMD_ENC_BIG5, "# 標題\n\nline1: 你好\nline2: 測試\n", "測試" }
    };
    static const struct {
        const char *name;
        const char *bytes;
        size_t len;
        yamd_eol eol;
    } eols[] = {
        { "LF", "\n", 1, YAMD_EOL_LF },
        { "CRLF", "\r\n", 2, YAMD_EOL_CRLF },
        { "CR", "\r", 1, YAMD_EOL_CR }
    };
    char dir[512], err[256];
    size_t ei, ni;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    for (ei = 0; ei < sizeof encodings / sizeof encodings[0]; ei++) {
        char *encoded = NULL;
        size_t encoded_len = 0;

        YAMD_CHECK(yamd_encoding_encode(encodings[ei].encoding, encodings[ei].text,
                                        strlen(encodings[ei].text), &encoded, &encoded_len));
        if (!encoded) continue;
        for (ni = 0; ni < sizeof eols / sizeof eols[0]; ni++) {
            char *variant, *saved;
            size_t variant_len = 0, saved_len = 0;
            char path[600];
            yamd_doc doc;
            FILE *f;

            variant = rewrite_newlines(encoded, encoded_len, eols[ni].bytes, eols[ni].len,
                                       &variant_len);
            YAMD_CHECK(variant != NULL);
            if (!variant) continue;
            snprintf(path, sizeof path, "%s/%s-%s.md", dir,
                     yamd_encoding_name(encodings[ei].encoding), eols[ni].name);
            f = fopen(path, "wb");
            YAMD_CHECK(f != NULL);
            if (!f) {
                free(variant);
                continue;
            }
            YAMD_CHECK_INT(fwrite(variant, 1, variant_len, f), variant_len);
            fclose(f);

            yamd_doc_init(&doc);
            if (encodings[ei].encoding == YAMD_ENC_UTF8)
                YAMD_CHECK(yamd_file_open(&doc, path, err, sizeof err));
            else
                YAMD_CHECK(yamd_file_open_encoding(&doc, path, encodings[ei].encoding,
                                                   err, sizeof err));
            YAMD_CHECK_INT(doc.encoding, encodings[ei].encoding);
            YAMD_CHECK_INT(doc.bom, 0);
            YAMD_CHECK_INT(doc.eol, eols[ni].eol);
            YAMD_CHECK_INT(doc.modified, 0);
            YAMD_CHECK(strstr(yamd_doc_text(&doc), encodings[ei].needle) != NULL);
            YAMD_CHECK(yamd_file_save(&doc, err, sizeof err));
            YAMD_CHECK_INT(doc.modified, 0);
            saved = read_all_bytes(path, &saved_len);
            YAMD_CHECK(saved != NULL);
            YAMD_CHECK_INT(saved_len, variant_len);
            if (saved && saved_len == variant_len) YAMD_CHECK_MEM(saved, variant, variant_len);
            free(saved);
            free(variant);
            yamd_doc_free(&doc);
        }
        free(encoded);
    }
    yamd_test_temp_cleanup(dir);
}

#if defined(YAMD_SAVE_CRASH_PATH)
static int file_equals(const char *path, const char *expected, size_t expected_len) {
    size_t len = 0;
    char *bytes = read_all_bytes(path, &len);
    int same = bytes != NULL && len == expected_len &&
               (expected_len == 0 || memcmp(bytes, expected, expected_len) == 0);
    free(bytes);
    return same;
}

static int temp_exists(const char *path) {
    char temp[700];
    FILE *f;
    snprintf(temp, sizeof temp, "%s.yamd-tmp", path);
    f = fopen(temp, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}
#endif

/* TC-FILE-003: a process killed after the temporary file is written (or while
 * it is half written) must leave the original file intact; the next save over
 * the leftover temporary file succeeds. */
static void case_save_killed_process(void) {
#if defined(YAMD_SAVE_CRASH_PATH)
    char dir[512], path[600], err[256];
    static const char kOriginal[] = "original\n";
    static const char kExpected[] = "original\nchanged";
    const char *argv[5];
    int rc;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);

    /* Injection point 1: temporary file complete, process dies before the
     * replace step. The original must be untouched and the temp holds the new
     * bytes, proving the kill happened where the helper was told to. */
    snprintf(path, sizeof path, "%s/after-temp.md", dir);
    {
        FILE *f = fopen(path, "wb");
        YAMD_CHECK(f != NULL);
        if (!f) return;
        YAMD_CHECK_INT(fwrite(kOriginal, 1, sizeof kOriginal - 1, f), sizeof kOriginal - 1);
        fclose(f);
    }
    argv[0] = YAMD_SAVE_CRASH_PATH;
    argv[1] = path;
    argv[2] = "temp";
    argv[3] = "changed";
    argv[4] = NULL;
    rc = yamd_test_run_process(argv, NULL, 0);
    YAMD_CHECK(rc == 77);
    YAMD_CHECK(file_equals(path, kOriginal, sizeof kOriginal - 1));
    YAMD_CHECK(temp_exists(path));
    /* A later save removes the leftover temporary file and succeeds. */
    argv[2] = "normal";
    rc = yamd_test_run_process(argv, NULL, 0);
    YAMD_CHECK_INT(rc, 0);
    YAMD_CHECK(file_equals(path, kExpected, sizeof kExpected - 1));
    YAMD_CHECK_FALSE(temp_exists(path));

    /* Injection point 2: the process dies while the temporary file is only
     * half written. Again the original is intact, and the truncated temp does
     * not reach it; a normal save over it succeeds. */
    snprintf(path, sizeof path, "%s/mid-write.md", dir);
    {
        FILE *f = fopen(path, "wb");
        YAMD_CHECK(f != NULL);
        if (!f) return;
        YAMD_CHECK_INT(fwrite(kOriginal, 1, sizeof kOriginal - 1, f), sizeof kOriginal - 1);
        fclose(f);
    }
    argv[0] = YAMD_SAVE_CRASH_PATH;
    argv[1] = path;
    argv[2] = "partial";
    argv[3] = "changed";
    argv[4] = NULL;
    rc = yamd_test_run_process(argv, NULL, 0);
    YAMD_CHECK(rc == 77);
    YAMD_CHECK(file_equals(path, kOriginal, sizeof kOriginal - 1));
    YAMD_CHECK(temp_exists(path));
    {
        /* The temporary file is a strict prefix of the new contents, not the
         * new contents itself: the kill really happened mid-write. */
        char temp[700];
        size_t tlen = 0;
        char *tbytes;
        snprintf(temp, sizeof temp, "%s.yamd-tmp", path);
        tbytes = read_all_bytes(temp, &tlen);
        YAMD_CHECK(tbytes != NULL);
        if (tbytes) {
            YAMD_CHECK(tlen > 0 && tlen < sizeof kExpected - 1);
            YAMD_CHECK_MEM(tbytes, kExpected, tlen);
            free(tbytes);
        }
    }
    argv[2] = "normal";
    rc = yamd_test_run_process(argv, NULL, 0);
    YAMD_CHECK_INT(rc, 0);
    YAMD_CHECK(file_equals(path, kExpected, sizeof kExpected - 1));
    YAMD_CHECK_FALSE(temp_exists(path));

    (void)err;
    yamd_test_temp_cleanup(dir);
#else
    YAMD_CHECK(0);
#endif
}

/* TC-FILE-004: the destination directory is read-only. The save fails with a
 * message, the original stays as it was, and the document stays modified so a
 * retry after fixing permissions can still save it. */
static void case_readonly_destination(void) {
    char err[256];
    const char *text;
    size_t len = 0;
    yamd_doc doc;

    YAMD_CHECK(yamd_memfs_install() != NULL);
    yamd_memfs_put("/ro.md", "original\n", 9);
    yamd_fixture_doc_from(&doc, "original\n");
    YAMD_CHECK(yamd_doc_set_path(&doc, "/ro.md"));
    yamd_doc_to_end(&doc);
    YAMD_CHECK(yamd_doc_insert(&doc, "!", 1));

    yamd_memfs_fail_next(YAMD_MEMFS_FAULT_ACCESS);
    err[0] = '\0';
    YAMD_CHECK_FALSE(yamd_file_save(&doc, err, sizeof err));
    YAMD_CHECK(strstr(err, "access denied") != NULL);
    YAMD_CHECK_INT(doc.modified, 1);
    YAMD_CHECK_INT(yamd_memfs_temp_count(), 0);
    text = yamd_memfs_get("/ro.md", &len);
    YAMD_CHECK(text != NULL && len == 9);
    if (text) YAMD_CHECK_MEM(text, "original\n", 9);

    /* After the permissions are fixed the same document saves cleanly. */
    YAMD_CHECK(yamd_file_save(&doc, err, sizeof err));
    YAMD_CHECK_INT(doc.modified, 0);
    text = yamd_memfs_get("/ro.md", &len);
    YAMD_CHECK(text != NULL && len == 10);
    if (text) YAMD_CHECK_MEM(text, "original\n!", 10);
    yamd_fixture_doc_dispose(&doc);

    /* Through the application command the failure is surfaced as a status
     * message and the window title keeps its modified mark. */
    {
        yamd_app app;
        yamd_app_init(&app);
        YAMD_CHECK(yamd_doc_set_text(&app.doc, "original\n", 9));
        YAMD_CHECK(yamd_doc_set_path(&app.doc, "/ro.md"));
        yamd_doc_to_end(&app.doc);
        YAMD_CHECK(yamd_doc_insert(&app.doc, "!", 1));
        yamd_memfs_fail_next(YAMD_MEMFS_FAULT_ACCESS);
        YAMD_CHECK_FALSE(yamd_app_command(&app, YAMD_CMD_SAVE));
                YAMD_CHECK(strstr(app.message, "access denied") != NULL);
        YAMD_CHECK_INT(app.doc.modified, 1);
        YAMD_CHECK(strstr(yamd_app_title(&app), " *") != NULL);
        YAMD_CHECK_INT(yamd_memfs_temp_count(), 0);
        yamd_app_free(&app);
    }
    yamd_memfs_reset();
}

/* TC-FILE-005: the disk fills while the temporary file is being written. The
 * save fails, no temporary file is left behind, and the original is intact. */
static void case_disk_full(void) {
    char err[256];
    const char *text;
    size_t len = 0;
    yamd_doc doc;

    YAMD_CHECK(yamd_memfs_install() != NULL);
    yamd_memfs_put("/full.md", "original\n", 9);
    yamd_fixture_doc_from(&doc, "original\n");
    YAMD_CHECK(yamd_doc_set_path(&doc, "/full.md"));
    yamd_doc_to_end(&doc);
    YAMD_CHECK(yamd_doc_insert(&doc, " more text", 10));

    yamd_memfs_fail_next(YAMD_MEMFS_FAULT_PARTIAL);
    err[0] = '\0';
    YAMD_CHECK_FALSE(yamd_file_save(&doc, err, sizeof err));
    YAMD_CHECK(strstr(err, "no space") != NULL);
    YAMD_CHECK_INT(doc.modified, 1);
    /* The stand-in really did create a half-written temporary file: the save
     * path has to remove it (the old code did not call discard here). */
    YAMD_CHECK_INT(yamd_memfs_writes(), 1);
    YAMD_CHECK_INT(yamd_memfs_temp_count(), 0);
    text = yamd_memfs_get("/full.md", &len);
    YAMD_CHECK(text != NULL && len == 9);
    if (text) YAMD_CHECK_MEM(text, "original\n", 9);
    YAMD_CHECK_FALSE(yamd_memfs_exists("/full.md.yamd-tmp"));

    YAMD_CHECK(yamd_file_save(&doc, err, sizeof err));
    YAMD_CHECK_INT(doc.modified, 0);
    text = yamd_memfs_get("/full.md", &len);
    YAMD_CHECK(text != NULL && len == 19);
    if (text) YAMD_CHECK_MEM(text, "original\n more text", 19);
    yamd_fixture_doc_dispose(&doc);
    yamd_memfs_reset();
}

/* ---- external-change detection and conflict handling (TC-FILE-006/007) ---- */

static void file_write_text(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    YAMD_CHECK(f != NULL);
    if (!f) return;
    YAMD_CHECK_INT(fwrite(text, 1, strlen(text), f), strlen(text));
    fclose(f);
}

static int file_has_text(const char *path, const char *expected) {
    size_t len = 0, want = strlen(expected);
    char *bytes = read_all_bytes(path, &len);
    int same = bytes != NULL && len == want && (want == 0 || memcmp(bytes, expected, want) == 0);
    free(bytes);
    return same;
}

static void file_frame(yamd_app *app, yamd_ui *ui) {
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(app, ui);
    yamd_ui_end(ui);
}

static void file_key(yamd_ui *ui, cui_key key) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_key(ctx, key, true, 0);
    cui_input_key(ctx, key, false, 0);
}

static void file_key_mods(yamd_ui *ui, cui_key key, int mods) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_key(ctx, key, true, mods);
    cui_input_key(ctx, key, false, mods);
}

/* A platform releases the modifier after a shortcut (key NONE with mods 0);
 * the test driver has to send that release too, otherwise the next text typed
 * into a CUI field is treated as Ctrl+text. */
static void file_release_mods(yamd_ui *ui) {
    cui_input_key(yamd_ui_ctx(ui), CUI_KEY_NONE, false, 0);
}

static void file_frame_n(yamd_app *app, yamd_ui *ui, int n) {
    int i;
    for (i = 0; i < n; i++) file_frame(app, ui);
}

/* Waits for background tasks (workspace scan, search, quick-open index) and
 * runs two frames so the shell renders their results. */
static void file_settle(yamd_app *app, yamd_ui *ui) {
    yamd_app_flush_tasks(app);
    file_frame_n(app, ui, 2);
}

/* TC-FILE-006: an unmodified document reloads when the file changes on disk,
 * within the two-second poll; a document with unsaved edits is left alone and
 * waits for the save-time conflict. The first half pins down the identity and
 * digest check on the memory file system, the second runs the poll on a real
 * file and a clock the test advances by hand (fixture clock). */
static void case_external_autoreload(void) {
    /* FR-FILE-007 */
    char dir[512], path[600], err[256];
    yamd_doc doc;
    yamd_app app;
    yamd_ui *ui;
    int changed;

    /* Identity: same content rewritten (mtime moved) is not a change; changed
     * bytes are; a normal save refuses to overwrite the external version. */
    YAMD_CHECK(yamd_memfs_install() != NULL);
    yamd_memfs_put("/id.md", "alpha\n", 6);
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_file_open(&doc, "/id.md", err, sizeof err));
    YAMD_CHECK_INT(doc.identity.valid, 1);
    YAMD_CHECK_INT(doc.identity.size, 6);
    changed = -1;
    YAMD_CHECK_INT(yamd_file_check_external(&doc, &changed), 0);
    YAMD_CHECK_INT(changed, 0);
    yamd_memfs_put("/id.md", "alpha\n", 6); /* mtime moves, bytes do not */
    changed = 99;
    YAMD_CHECK_INT(yamd_file_check_external(&doc, &changed), 0);
    YAMD_CHECK_INT(changed, 0);
    yamd_memfs_put("/id.md", "beta!\n", 6);
    changed = 0;
    YAMD_CHECK_INT(yamd_file_check_external(&doc, &changed), 0);
    YAMD_CHECK_INT(changed, 1);
    yamd_doc_to_end(&doc);
    YAMD_CHECK(yamd_doc_insert(&doc, "X", 1));
    err[0] = '\0';
    YAMD_CHECK_FALSE(yamd_file_save(&doc, err, sizeof err));
    YAMD_CHECK(strstr(err, "changed on disk") != NULL);
    YAMD_CHECK_MEM(yamd_memfs_get("/id.md", NULL), "beta!\n", 6);
    YAMD_CHECK_INT(doc.modified, 1);
    YAMD_CHECK(yamd_file_reload(&doc, err, sizeof err));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "beta!\n");
    YAMD_CHECK_INT(doc.modified, 0);
    YAMD_CHECK_FALSE(yamd_doc_can_undo(&doc));
    changed = 99;
    YAMD_CHECK_INT(yamd_file_check_external(&doc, &changed), 0);
    YAMD_CHECK_INT(changed, 0);
    yamd_doc_free(&doc);
    yamd_memfs_reset();

    /* Poll on a real file with a hand-advanced clock. */
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(path, sizeof path, "%s/poll.md", dir);
    file_write_text(path, "first\n");
    yamd_fixture_clock_install();
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, path), 1);
    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_fixture_clock_uninstall();
        yamd_test_temp_cleanup(dir);
        return;
    }
    file_frame(&app, ui); /* t = 0: arms the 2 s poll */
    file_write_text(path, "second version\n");
    yamd_fixture_clock_advance(1.0);
    file_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "first\n");
    YAMD_CHECK_INT(app.doc.modified, 0);
    yamd_fixture_clock_advance(1.01);
    file_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "second version\n");
    YAMD_CHECK_INT(app.doc.modified, 0);
    YAMD_CHECK(strstr(app.message, "reload") != NULL);
    YAMD_CHECK(strstr(yamd_app_title(&app), " *") == NULL);

    /* The identity recorded by the reload is the new file state. */
    file_write_text(path, "third\n different length\n");
    app.message[0] = '\0';
    yamd_fixture_clock_advance(1.0);
    file_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "second version\n");
    yamd_fixture_clock_advance(1.1);
    file_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "third\n different length\n");
    YAMD_CHECK(strstr(app.message, "reload") != NULL);

    /* With unsaved edits the poll must not reload: the user's text wins until
     * they decide at save time. */
    yamd_doc_to_end(&app.doc);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "mine", 4));
    file_frame(&app, ui);
    file_write_text(path, "external while dirty\n");
    yamd_fixture_clock_advance(2.1);
    file_frame(&app, ui);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "mine") != NULL);
    YAMD_CHECK_INT(app.doc.modified, 1);
    YAMD_CHECK(file_has_text(path, "external while dirty\n"));

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_fixture_clock_uninstall();
    yamd_test_temp_cleanup(dir);
}

/* Prepares an app whose file has unsaved edits and was then changed on disk. */
static int file_conflict_setup(yamd_app *app, yamd_ui **ui_out, const char *path,
                               const char *base, const char *mine, const char *external) {
    file_write_text(path, base);
    yamd_app_init(app);
    app->settings_path[0] = '\0';
    if (!yamd_app_start(app, path)) return 0;
    *ui_out = yamd_ui_create(800, 600, 1.0f);
    if (!*ui_out) return 0;
    file_frame(app, *ui_out);
    yamd_doc_to_end(&app->doc);
    if (!yamd_doc_insert(&app->doc, mine, strlen(mine))) return 0;
    file_frame(app, *ui_out);
    file_write_text(path, external);
    return 1;
}

static void file_conflict_choose(yamd_app *app, yamd_ui *ui, int button_index) {
    int i;
    for (i = 0; i <= button_index; i++) {
        file_key(ui, CUI_KEY_TAB);
        file_frame(app, ui);
    }
    file_key(ui, CUI_KEY_ENTER);
    file_frame(app, ui);
}

/* TC-FILE-007: with unsaved edits and an externally changed file, Save opens a
 * dialog with three choices and writes nothing before one is chosen. Escape
 * cancels; each of the three choices does what it says; a save never silently
 * overwrites the external version. */
static void case_external_conflict(void) {
    /* FR-FILE-007 */
    char dir[512], path[600];
    yamd_app app;
    yamd_ui *ui;

    static const char kBase[] = "base\n";
    static const char kMine[] = "base\nMINE";
    static const char kExternal[] = "EXTERNAL VERSION\n";

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);

    /* Escape cancels the dialog; disk and document stay as they were, and a
     * second Save asks again. */
    snprintf(path, sizeof path, "%s/escape.md", dir);
    if (file_conflict_setup(&app, &ui, path, kBase, "MINE", kExternal)) {
        YAMD_CHECK_FALSE(yamd_app_command(&app, YAMD_CMD_SAVE));
        YAMD_CHECK(app.shell.conflict_open);
        YAMD_CHECK_INT(app.shell.conflict_choice, YAMD_CONFLICT_NONE);
        YAMD_CHECK(file_has_text(path, kExternal));
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), kMine);
        YAMD_CHECK_INT(app.doc.modified, 1);
        file_frame(&app, ui);
        YAMD_CHECK(app.shell.conflict_open);
        file_key(ui, CUI_KEY_ESCAPE);
        file_frame(&app, ui);
        YAMD_CHECK_FALSE(app.shell.conflict_open);
        YAMD_CHECK_INT(app.shell.conflict_choice, YAMD_CONFLICT_NONE);
        YAMD_CHECK(file_has_text(path, kExternal));
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), kMine);
        YAMD_CHECK_INT(app.doc.modified, 1);
        yamd_app_free(&app);
        yamd_ui_destroy(ui);
    } else {
        YAMD_CHECK(0);
    }

    /* Choice 1: keep my edits and overwrite the file. */
    snprintf(path, sizeof path, "%s/keep.md", dir);
    if (file_conflict_setup(&app, &ui, path, kBase, "MINE", kExternal)) {
        int changed = 0;
        YAMD_CHECK_FALSE(yamd_app_command(&app, YAMD_CMD_SAVE));
        YAMD_CHECK(app.shell.conflict_open);
        file_frame(&app, ui);
        YAMD_CHECK(file_has_text(path, kExternal)); /* nothing written yet */
        file_conflict_choose(&app, ui, 0);
        YAMD_CHECK_FALSE(app.shell.conflict_open);
        YAMD_CHECK_INT(app.shell.conflict_choice, YAMD_CONFLICT_NONE);
        YAMD_CHECK_INT(app.doc.modified, 0);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), kMine);
        YAMD_CHECK(file_has_text(path, kMine));
        YAMD_CHECK(strstr(yamd_app_title(&app), " *") == NULL);
        YAMD_CHECK(strstr(app.message, "overwrit") != NULL);
        YAMD_CHECK_INT(yamd_file_check_external(&app.doc, &changed), 0);
        YAMD_CHECK_INT(changed, 0);
        yamd_app_free(&app);
        yamd_ui_destroy(ui);
    } else {
        YAMD_CHECK(0);
    }

    /* Choice 2: discard my edits and reload the disk version. */
    snprintf(path, sizeof path, "%s/reload.md", dir);
    if (file_conflict_setup(&app, &ui, path, kBase, "MINE", kExternal)) {
        YAMD_CHECK_FALSE(yamd_app_command(&app, YAMD_CMD_SAVE));
        YAMD_CHECK(app.shell.conflict_open);
        file_frame(&app, ui);
        YAMD_CHECK(file_has_text(path, kExternal));
        file_conflict_choose(&app, ui, 1);
        YAMD_CHECK_FALSE(app.shell.conflict_open);
        YAMD_CHECK_INT(app.shell.conflict_choice, YAMD_CONFLICT_NONE);
        YAMD_CHECK_INT(app.doc.modified, 0);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), kExternal);
        YAMD_CHECK(file_has_text(path, kExternal));
        YAMD_CHECK_FALSE(yamd_doc_can_undo(&app.doc));
        YAMD_CHECK(strstr(yamd_app_title(&app), " *") == NULL);
        yamd_app_free(&app);
        yamd_ui_destroy(ui);
    } else {
        YAMD_CHECK(0);
    }

    /* Choice 3: save my edits as a copy; the original file stays external. */
    snprintf(path, sizeof path, "%s/notes.md", dir);
    if (file_conflict_setup(&app, &ui, path, kBase, "MINE", kExternal)) {
        char copy[700];
        YAMD_CHECK_FALSE(yamd_app_command(&app, YAMD_CMD_SAVE));
        YAMD_CHECK(app.shell.conflict_open);
        file_frame(&app, ui);
        YAMD_CHECK(file_has_text(path, kExternal));
        file_conflict_choose(&app, ui, 2);
        YAMD_CHECK_FALSE(app.shell.conflict_open);
        YAMD_CHECK_INT(app.shell.conflict_choice, YAMD_CONFLICT_NONE);
        YAMD_CHECK(file_has_text(path, kExternal));
        YAMD_CHECK_INT(app.doc.modified, 1);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), kMine);
        YAMD_CHECK_STR(app.doc.path, path);
        snprintf(copy, sizeof copy, "%s/notes (copy).md", dir);
        YAMD_CHECK(file_has_text(copy, kMine));
        YAMD_CHECK(strstr(app.message, "copy") != NULL);
        /* A second copy gets the next free name. */
        {
            char expect[700];
            YAMD_CHECK_INT(yamd_file_copy_path(path, copy, sizeof copy), 1);
            snprintf(expect, sizeof expect, "%s/notes (copy 2).md", dir);
            YAMD_CHECK_STR(copy, expect);
        }
        yamd_app_free(&app);
        yamd_ui_destroy(ui);
    } else {
        YAMD_CHECK(0);
    }

    yamd_test_temp_cleanup(dir);
}

/* ---- recovery snapshots and timed autosave (TC-FILE-008/009) ---- */

static int file_snapshot_text(const char *recovery_dir, const char *path, char *out,
                              size_t out_cap) {
    yamd_recovery_snapshot snap;
    if (!yamd_recovery_find(recovery_dir, path, &snap)) return 0;
    snprintf(out, out_cap, "%s", snap.text ? snap.text : "");
    yamd_recovery_snapshot_free(&snap);
    return 1;
}

/* TC-FILE-008: unsaved edits go into a recovery snapshot (immediately on the
 * first dirty frame and refreshed every 10 seconds), a forced child kill leaves
 * the user's file untouched, and a fresh start recovers the snapshot, marks it
 * recovered, and clears it once the user saves. Drafts with no path recover too. */
static void case_recovery_snapshot(void) {
    /* FR-FILE-005, FR-FILE-006 */
    char dir[512], cfg[600], path[600], recdir[700], err[256];
    char snap_text[512];
    yamd_app app;
    yamd_ui *ui;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(path, sizeof path, "%s/draft.md", dir);
    file_write_text(cfg, "{\n  \"auto_save_interval\": 0\n}\n");
    YAMD_CHECK_INT(yamd_recovery_dir_from_config(cfg, recdir, sizeof recdir), 1);
    YAMD_CHECK(strstr(recdir, "recovery") != NULL);
    file_write_text(path, "one\r\ntwo\r\n");

    yamd_fixture_clock_install();
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, path), 1);
    YAMD_CHECK_INT(app.doc.eol, YAMD_EOL_CRLF);
    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (ui) {
        file_frame(&app, ui); /* clean: no snapshot yet */
        YAMD_CHECK_FALSE(yamd_recovery_find(recdir, path, &(yamd_recovery_snapshot){0}));
        yamd_doc_to_end(&app.doc);
        YAMD_CHECK(yamd_doc_insert(&app.doc, "A", 1));
        file_frame(&app, ui); /* first dirty frame schedules the snapshot */
        YAMD_CHECK_INT(yamd_app_flush_recovery_writes(&app), 1);
        YAMD_CHECK(file_snapshot_text(recdir, path, snap_text, sizeof snap_text));
        YAMD_CHECK_STR(snap_text, "one\r\ntwo\r\nA");
        /* More edits inside the 10 s window are not snapshotted yet. */
        YAMD_CHECK(yamd_doc_insert(&app.doc, "B", 1));
        yamd_fixture_clock_advance(5.0);
        file_frame(&app, ui);
        YAMD_CHECK_INT(yamd_app_flush_recovery_writes(&app), 1);
        YAMD_CHECK(file_snapshot_text(recdir, path, snap_text, sizeof snap_text));
        YAMD_CHECK_STR(snap_text, "one\r\ntwo\r\nA");
        /* Crossing the 10 s boundary refreshes it with the latest buffer. */
        yamd_fixture_clock_advance(5.1);
        file_frame(&app, ui);
        YAMD_CHECK_INT(yamd_app_flush_recovery_writes(&app), 1);
        YAMD_CHECK(file_snapshot_text(recdir, path, snap_text, sizeof snap_text));
        YAMD_CHECK_STR(snap_text, "one\r\ntwo\r\nAB");
    }
    yamd_app_free(&app);
    if (ui) yamd_ui_destroy(ui);
    yamd_fixture_clock_uninstall();

    /* Real forced termination: the child writes the snapshot via its frame and
     * dies with _exit(77). The user's file stays as it was on disk. */
    snprintf(path, sizeof path, "%s/crash.md", dir);
    file_write_text(path, "base\n");
    {
        const char *argv[5];
        int rc;
        argv[0] = YAMD_RECOVERY_CRASH_PATH;
        argv[1] = cfg;
        argv[2] = path;
        argv[3] = " RECOVERED";
        argv[4] = NULL;
        rc = yamd_test_run_process(argv, NULL, 0);
        YAMD_CHECK_INT(rc, 77);
    }
    YAMD_CHECK(file_has_text(path, "base\n"));
    YAMD_CHECK(file_snapshot_text(recdir, path, snap_text, sizeof snap_text));
    YAMD_CHECK_STR(snap_text, "base\n RECOVERED");

    /* Fresh start finds the snapshot for the same path and opens it as a
     * recovered, modified document; the title says so and the disk is still
     * untouched until the user saves. */
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, path), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "base\n RECOVERED");
    YAMD_CHECK_INT(app.doc.modified, 1);
    YAMD_CHECK_INT(app.recovered, 1);
    YAMD_CHECK(strstr(app.message, "Recovered") != NULL);
    YAMD_CHECK(strstr(yamd_app_title(&app), "(Recovered)") != NULL);
    YAMD_CHECK(strstr(yamd_app_title(&app), " *") != NULL);
    YAMD_CHECK(file_has_text(path, "base\n"));
    ui = yamd_ui_create(800, 600, 1.0f);
    if (ui) {
        file_frame(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "base\n RECOVERED");
    }
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SAVE), 1);
    YAMD_CHECK_INT(app.doc.modified, 0);
    YAMD_CHECK_INT(app.recovered, 0);
    YAMD_CHECK(strstr(yamd_app_title(&app), "(Recovered)") == NULL);
    YAMD_CHECK(file_has_text(path, "base\n RECOVERED"));
    YAMD_CHECK_FALSE(file_snapshot_text(recdir, path, snap_text, sizeof snap_text));
    yamd_app_free(&app);
    if (ui) yamd_ui_destroy(ui);

    /* An untitled draft with no CLI path is recovered when starting empty
     * (in its own config/recovery directory, so no other draft is in scan). */
    {
        char udir[512], untitled_cfg[600], urecdir[700];
        YAMD_CHECK_INT(yamd_test_temp_dir(udir, sizeof udir), 0);
        snprintf(untitled_cfg, sizeof untitled_cfg, "%s/config.jsonc", udir);
        file_write_text(untitled_cfg, "{\n  \"auto_save_interval\": 0\n}\n");
        YAMD_CHECK_INT(yamd_recovery_dir_from_config(untitled_cfg, urecdir, sizeof urecdir), 1);
        yamd_app_init(&app);
        do { char *dst_p = app.settings_path; size_t mn = strlen(untitled_cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, untitled_cfg, mn); dst_p[mn] = '\0'; } while (0);
        YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
        ui = yamd_ui_create(800, 600, 1.0f);
        if (ui) {
            file_frame(&app, ui);
            YAMD_CHECK(yamd_doc_insert(&app.doc, "untitled draft", 14));
            file_frame(&app, ui);
            YAMD_CHECK_INT(yamd_app_flush_recovery_writes(&app), 1);
            YAMD_CHECK(file_snapshot_text(urecdir, "", snap_text, sizeof snap_text));
            YAMD_CHECK_STR(snap_text, "untitled draft");
        }
        yamd_app_free(&app);
        if (ui) yamd_ui_destroy(ui);
        yamd_app_init(&app);
        do { char *dst_p = app.settings_path; size_t mn = strlen(untitled_cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, untitled_cfg, mn); dst_p[mn] = '\0'; } while (0);
        YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "untitled draft");
        YAMD_CHECK(app.doc.path == NULL);
        YAMD_CHECK_INT(app.recovered, 1);
        YAMD_CHECK(strstr(yamd_app_title(&app), "Untitled (Recovered)") != NULL);
        yamd_app_free(&app);
        yamd_test_temp_cleanup(udir);
    }

    /* An untitled draft must also come back when the saved session restores
     * named tabs: the draft has no path of its own, so it is discovered from
     * the recovery directory and appended as a recovered tab. */
    {
        char sdir[512], scfg[600], named[700];

        YAMD_CHECK_INT(yamd_test_temp_dir(sdir, sizeof sdir), 0);
        snprintf(scfg, sizeof scfg, "%s/config.jsonc", sdir);
        file_write_text(scfg,
                        "{\n  \"auto_save_interval\": 0,\n"
                        "  \"restore_session\": true\n}\n");
        snprintf(named, sizeof named, "%s/named.md", sdir);
        file_write_text(named, "named seed\n");
        yamd_app_init(&app);
        do { char *dst_p = app.settings_path; size_t mn = strlen(scfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, scfg, mn); dst_p[mn] = '\0'; } while (0);
        YAMD_CHECK_INT(yamd_app_start(&app, named), 1);
        YAMD_CHECK_INT(yamd_app_open(&app, NULL), 1);
        ui = yamd_ui_create(800, 600, 1.0f);
        if (ui) {
            file_frame(&app, ui);
            YAMD_CHECK(yamd_doc_insert(&app.doc, "untitled with session", 21));
            file_frame(&app, ui);
            YAMD_CHECK_INT(yamd_app_flush_recovery_writes(&app), 1);
            YAMD_CHECK_INT(yamd_app_save_session(&app), 1);
        }
        yamd_app_free(&app);
        if (ui) yamd_ui_destroy(ui);

        yamd_app_init(&app);
        do { char *dst_p = app.settings_path; size_t mn = strlen(scfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, scfg, mn); dst_p[mn] = '\0'; } while (0);
        YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
        YAMD_CHECK_INT(yamd_app_tab_count(&app), 2);
        YAMD_CHECK_INT(yamd_app_active_tab(&app), 1);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "untitled with session");
        YAMD_CHECK(app.doc.path == NULL);
        YAMD_CHECK_INT(app.recovered, 1);
        YAMD_CHECK(strstr(yamd_app_title(&app), "(Recovered)") != NULL);
        YAMD_CHECK_INT(yamd_app_select_tab(&app, 0), 1);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "named seed\n");
        yamd_app_free(&app);
        yamd_test_temp_cleanup(sdir);
    }

    (void)err;
    yamd_test_temp_cleanup(dir);
}

/* TC-FILE-009: timed autosave writes the open file when the configured
 * interval elapses, resets for the next dirty period, clears the recovery
 * snapshot on success, never overwrites an externally changed file, and an
 * interval of 0 disables it. The clock is advanced by hand. */
static void case_autosave_interval(void) {
    /* FR-FILE-005 */
    char dir[512], cfg[600], path[600], recdir[700], snap_text[512];
    yamd_app app;
    yamd_ui *ui;
    yamd_settings defaults;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    yamd_settings_defaults(&defaults);
    YAMD_CHECK_INT(defaults.auto_save_interval, 300);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    file_write_text(cfg, "{\n  \"auto_save_interval\": 4\n}\n");
    YAMD_CHECK_INT(yamd_recovery_dir_from_config(cfg, recdir, sizeof recdir), 1);
    snprintf(path, sizeof path, "%s/autosave.md", dir);
    file_write_text(path, "base\n");

    yamd_fixture_clock_install();
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, path), 1);
    YAMD_CHECK_INT(app.settings.auto_save_interval, 4);
    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (ui) {
        file_frame(&app, ui); /* clean at t = 0 */
        yamd_doc_to_end(&app.doc);
        YAMD_CHECK(yamd_doc_insert(&app.doc, " EDIT", 5));
        file_frame(&app, ui); /* dirty at t = 0: snapshot now, autosave at t = 4 */
        YAMD_CHECK_INT(app.doc.modified, 1);
        YAMD_CHECK(file_has_text(path, "base\n"));
        YAMD_CHECK_INT(yamd_app_flush_recovery_writes(&app), 1);
        YAMD_CHECK(file_snapshot_text(recdir, path, snap_text, sizeof snap_text));
        YAMD_CHECK_STR(snap_text, "base\n EDIT");

        yamd_fixture_clock_advance(3.9);
        file_frame(&app, ui);
        YAMD_CHECK(file_has_text(path, "base\n")); /* interval not reached */
        YAMD_CHECK_INT(app.doc.modified, 1);

        yamd_fixture_clock_advance(0.2);
        file_frame(&app, ui);
        YAMD_CHECK(file_has_text(path, "base\n EDIT"));
        YAMD_CHECK_INT(app.doc.modified, 0);
        YAMD_CHECK(strstr(app.message, "Autosaved") != NULL);
        YAMD_CHECK(strstr(yamd_app_title(&app), " *") == NULL);
        YAMD_CHECK_FALSE(file_snapshot_text(recdir, path, snap_text, sizeof snap_text));

        /* A clean stretch resets the schedule; the next dirty period waits the
         * full interval again. */
        yamd_fixture_clock_advance(2.0);
        file_frame(&app, ui);
        yamd_doc_to_end(&app.doc);
        YAMD_CHECK(yamd_doc_insert(&app.doc, "2", 1));
        file_frame(&app, ui);
        yamd_fixture_clock_advance(3.9);
        file_frame(&app, ui);
        YAMD_CHECK(file_has_text(path, "base\n EDIT"));
        yamd_fixture_clock_advance(0.2);
        file_frame(&app, ui);
        YAMD_CHECK(file_has_text(path, "base\n EDIT2"));
        YAMD_CHECK_INT(app.doc.modified, 0);

        /* Autosave must not overwrite an externally changed file: it skips,
         * keeps the edits modified and does not pop the conflict dialog. */
        yamd_doc_to_end(&app.doc);
        YAMD_CHECK(yamd_doc_insert(&app.doc, "3", 1));
        file_frame(&app, ui);
        file_write_text(path, "EXTERNAL\n");
        yamd_fixture_clock_advance(4.1);
        file_frame(&app, ui);
        YAMD_CHECK(file_has_text(path, "EXTERNAL\n"));
        YAMD_CHECK_INT(app.doc.modified, 1);
        YAMD_CHECK_FALSE(app.shell.conflict_open);
        YAMD_CHECK(strstr(app.message, "changed on disk") != NULL ||
                       strstr(app.message, "Autosave") != NULL);
    }
    yamd_app_free(&app);
    if (ui) yamd_ui_destroy(ui);

    /* Setting the interval to 0 disables timed autosave entirely. */
    {
        char cfg0[600], path0[600];
        snprintf(cfg0, sizeof cfg0, "%s/off.jsonc", dir);
        file_write_text(cfg0, "{\n  \"auto_save_interval\": 0\n}\n");
        snprintf(path0, sizeof path0, "%s/off.md", dir);
        file_write_text(path0, "base\n");
        yamd_app_init(&app);
        do { char *dst_p = app.settings_path; size_t mn = strlen(cfg0); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg0, mn); dst_p[mn] = '\0'; } while (0);
        YAMD_CHECK_INT(yamd_app_start(&app, path0), 1);
        YAMD_CHECK_INT(app.settings.auto_save_interval, 0);
        ui = yamd_ui_create(800, 600, 1.0f);
        if (ui) {
            file_frame(&app, ui);
            yamd_doc_to_end(&app.doc);
            YAMD_CHECK(yamd_doc_insert(&app.doc, "X", 1));
            file_frame(&app, ui);
            yamd_fixture_clock_advance(1000.0);
            file_frame(&app, ui);
            YAMD_CHECK(file_has_text(path0, "base\n"));
            YAMD_CHECK_INT(app.doc.modified, 1);
        }
        yamd_app_free(&app);
        if (ui) yamd_ui_destroy(ui);
    }
    yamd_fixture_clock_uninstall();
    yamd_test_temp_cleanup(dir);
}

/* ---- tabs and the session (TC-FILE-010/011) ---- */

/* TC-FILE-010: opening two files makes two tabs; switching keeps each tab's
 * document and is driven through the real tab strip (Ctrl+Tab / Ctrl+Shift+Tab
 * go to CUI and come back as a selection result). Closing a clean tab happens
 * at once; closing a tab with unsaved edits opens the three-choice prompt and
 * leaves both the tab and the disk unchanged until a choice is made: Esc
 * cancels, Don't Save closes without writing, Save writes and closes. Closing
 * the last tab leaves a fresh untitled one. */
static void case_tabs(void) {
    /* FR-FILE-001, FR-FILE-015 */
    char dir[512], dir2[512], a[600], b[600], c[600], n1[600], n2[600];
    yamd_app app;
    yamd_ui *ui;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(a, sizeof a, "%s/a.md", dir);
    snprintf(b, sizeof b, "%s/b.md", dir);
    snprintf(c, sizeof c, "%s/c.md", dir);
    file_write_text(a, "alpha line\n");
    file_write_text(b, "beta line\n");
    file_write_text(c, "gamma line\n");

    yamd_app_init(&app);
    app.settings_path[0] = '\0'; /* no session/recovery writes in this case */
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "alpha line\n");
    YAMD_CHECK_STR(yamd_app_title(&app), "a.md - YaMD");

    /* A second document becomes a second tab and the active one. */
    YAMD_CHECK_INT(yamd_app_open(&app, b), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 2);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "beta line\n");
    YAMD_CHECK_STR(app.doc.path, b);
    YAMD_CHECK_STR(yamd_app_title(&app), "b.md - YaMD");
    /* The reading view re-parsed too: two files opened fresh can share a
     * revision counter, so the tab switch must not reuse the old tree. */
    YAMD_CHECK_INT((int)app.shell.view.source_len, (int)app.doc.len);

    /* Opening a path that is already open switches to its tab, not a third. */
    YAMD_CHECK_INT(yamd_app_open(&app, a), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 2);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "alpha line\n");

    /* Ctrl+Tab and Ctrl+Shift+Tab are the tab strip's shortcuts: the canvas
     * lets them through to CUI and the returned selection switches tabs. */
    file_key_mods(ui, CUI_KEY_TAB, CUI_MOD_CTRL);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "beta line\n");
    YAMD_CHECK_INT((int)app.shell.view.source_len, (int)app.doc.len);
    file_key_mods(ui, CUI_KEY_TAB, CUI_MOD_CTRL | CUI_MOD_SHIFT);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "alpha line\n");
    YAMD_CHECK_INT((int)app.shell.view.source_len, (int)app.doc.len);

    /* Closing a clean tab with Ctrl+W closes it at once, no prompt. */
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 1), 1);
    file_frame_n(&app, ui, 2);
    file_key_mods(ui, CUI_KEY_W, CUI_MOD_PRIMARY);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "alpha line\n");
    YAMD_CHECK_FALSE(app.shell.close_prompt_open);

    /* Unsaved edits: closing asks first. Ctrl+W on a dirty tab opens the
     * prompt; nothing closes and nothing is written while it is up. */
    yamd_doc_to_end(&app.doc);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "MINE", 4));
    file_frame_n(&app, ui, 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "alpha line\nMINE");
    file_key_mods(ui, CUI_KEY_W, CUI_MOD_PRIMARY);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK(app.shell.close_prompt_open);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "alpha line\nMINE");
    YAMD_CHECK_INT(app.doc.modified, 1);
    YAMD_CHECK(file_has_text(a, "alpha line\n"));

    /* Esc cancels: the tab and its edits stay, disk untouched. */
    file_key(ui, CUI_KEY_ESCAPE);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.close_prompt_open);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "alpha line\nMINE");
    YAMD_CHECK_INT(app.doc.modified, 1);
    YAMD_CHECK(file_has_text(a, "alpha line\n"));

    /* Add a clean second tab so closing the dirty one leaves it active. */
    YAMD_CHECK_INT(yamd_app_open(&app, b), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 0), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "alpha line\nMINE");

    /* Don't Save (second button): the tab closes, disk keeps the old text. */
    file_key_mods(ui, CUI_KEY_W, CUI_MOD_PRIMARY);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK(app.shell.close_prompt_open);
    file_conflict_choose(&app, ui, 1);
    YAMD_CHECK_FALSE(app.shell.close_prompt_open);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "beta line\n");
    YAMD_CHECK_STR(app.doc.path, b);
    YAMD_CHECK(file_has_text(a, "alpha line\n"));

    /* Save (first button): the dirty tab is written and then closed. */
    yamd_doc_to_end(&app.doc);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "SAVED", 5));
    YAMD_CHECK_INT(yamd_app_open(&app, c), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 0), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "beta line\nSAVED");
    file_key_mods(ui, CUI_KEY_W, CUI_MOD_PRIMARY);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK(app.shell.close_prompt_open);
    file_conflict_choose(&app, ui, 0);
    YAMD_CHECK_FALSE(app.shell.close_prompt_open);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "gamma line\n");
    YAMD_CHECK_STR(app.doc.path, c);
    YAMD_CHECK(file_has_text(b, "beta line\nSAVED"));
    YAMD_CHECK(strstr(yamd_app_title(&app), " *") == NULL);

    /* Closing the last (clean) tab leaves one fresh untitled tab. */
    YAMD_CHECK_INT(yamd_app_request_close_tab(&app, 0), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 0);
    YAMD_CHECK_INT((int)app.doc.len, 0);
    YAMD_CHECK(app.doc.path == NULL);
    YAMD_CHECK_STR(yamd_app_title(&app), "Untitled - YaMD");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "");

    /* Two documents with the same base name still get two distinct tabs:
     * the caption is the same, the hidden ##tab<id> key and contents differ. */
    YAMD_CHECK_INT(yamd_test_temp_dir(dir2, sizeof dir2), 0);
    snprintf(n1, sizeof n1, "%s/note.md", dir);
    snprintf(n2, sizeof n2, "%s/note.md", dir2);
    file_write_text(n1, "first note\n");
    file_write_text(n2, "second note\n");
    YAMD_CHECK_INT(yamd_app_open(&app, n1), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_open(&app, n2), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 3);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "second note\n");
    YAMD_CHECK_STR(yamd_app_title(&app), "note.md - YaMD");
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 1), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "first note\n");
    YAMD_CHECK_STR(yamd_app_title(&app), "note.md - YaMD");
    YAMD_CHECK_INT((int)app.shell.view.source_len, (int)app.doc.len);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
    yamd_test_temp_cleanup(dir2);
}

static void file_write_long(const char *path, const char *tag, int paragraphs);

/* Returns the CUI rect of a tab by its full title ("caption##tab<id>"). The
 * strip is built under the pushed id "tabs", which is part of the id hash. */
static cui_rect tab_rect_for(yamd_ui *ui, const char *title) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_id id;
    cui_push_id(ctx, "tabs");
    id = cui_make_id(ctx, title);
    cui_pop_id(ctx);
    return cui_get_rect(ctx, id);
}

/* A real pointer drag across the tab strip: hover the source tab, press,
 * move to the target tab while held, release, and let the frame carry the
 * move result back to the app. */
static void file_drag_tab(yamd_app *app, yamd_ui *ui, const char *from_title,
                          const char *to_title) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect rf = tab_rect_for(ui, from_title);
    cui_rect rt = tab_rect_for(ui, to_title);
    float fx, fy, tx, ty;

    YAMD_CHECK(rf.w > 0.0f && rf.h > 0.0f);
    YAMD_CHECK(rt.w > 0.0f && rt.h > 0.0f);
    fx = rf.x + rf.w * 0.5f;
    fy = rf.y + rf.h * 0.5f;
    tx = rt.x + rt.w * 0.5f;
    ty = rt.y + rt.h * 0.5f;
    cui_input_mouse_move(ctx, fx, fy);
    file_frame(app, ui); /* hover the tab */
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    file_frame(app, ui); /* press: selects the tab and arms a drag */
    cui_input_mouse_move(ctx, tx, ty);
    file_frame(app, ui); /* crossing the threshold starts the drag */
    file_frame(app, ui); /* pose settles over the target slot */
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    file_frame(app, ui); /* drop: CUI reports move_from/move_to */
    file_frame_n(app, ui, 2);
}

/* TC-FILE-010b: tabs can be dragged to another slot. The real pointer drag
 * goes through CUI's tab strip: pressing a tab selects it, the drop reports
 * move_from/move_to plus the selection in the new order, and the app moves the
 * slot with its document, per-tab state and scroll offset. The dragged tab is
 * active in its new position while its old selection and every other tab keep
 * their own scroll offsets. The direct API also moves the active slot and an
 * inactive slot across the active one. */
static void case_tab_drag_reorder(void) {
    /* FR-FILE-015 */
    char dir[512], a[600], b[600], c[600];
    yamd_app app;
    yamd_ui *ui;
    double sa, sb, sc;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(a, sizeof a, "%s/a.md", dir);
    snprintf(b, sizeof b, "%s/b.md", dir);
    snprintf(c, sizeof c, "%s/c.md", dir);
    file_write_long(a, "ALPHA", 50);
    file_write_long(b, "BETA", 50);
    file_write_long(c, "GAMMA", 50);

    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_open(&app, b), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_open(&app, c), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 3);

    /* Each tab gets its own scroll offset. */
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 0), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_doc_view_scroll_to(&app.shell.view, 100.0), 0);
    file_frame_n(&app, ui, 2);
    sa = yamd_doc_view_scroll_y(&app.shell.view);
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 1), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_doc_view_scroll_to(&app.shell.view, 200.0), 0);
    file_frame_n(&app, ui, 2);
    sb = yamd_doc_view_scroll_y(&app.shell.view);
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 2), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_doc_view_scroll_to(&app.shell.view, 300.0), 0);
    file_frame_n(&app, ui, 2);
    sc = yamd_doc_view_scroll_y(&app.shell.view);
    YAMD_CHECK(sa > 10.0 && sb > 10.0 && sc > 10.0);
    YAMD_CHECK(fabs(sa - sb) > 1.0 && fabs(sb - sc) > 1.0);

    /* Drag A (first) past C (last): order becomes B, C, A and the dragged tab
     * is active at index 2 with its own scroll offset. */
    file_drag_tab(&app, ui, "a.md##tab1", "c.md##tab3");
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 3);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 2);
    YAMD_CHECK_STR(app.doc.path, a);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "ALPHA 000") != NULL);
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), sa, 1.0);

    YAMD_CHECK_INT(yamd_app_select_tab(&app, 0), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.doc.path, b);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "BETA 000") != NULL);
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), sb, 1.0);
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 1), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.doc.path, c);
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), sc, 1.0);
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 2), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.doc.path, a);
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), sa, 1.0);

    /* Drag C (middle) onto B (first): order becomes C, B, A. */
    file_drag_tab(&app, ui, "c.md##tab3", "b.md##tab2");
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 0);
    YAMD_CHECK_STR(app.doc.path, c);
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), sc, 1.0);
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 1), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.doc.path, b);
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), sb, 1.0);
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 2), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.doc.path, a);
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), sa, 1.0);

    /* Direct API: invalid indices fail, same index succeeds without changing
     * the order or selection, and moving A past the active C slot leaves C
     * active by identity at its shifted index. */
    YAMD_CHECK_INT(yamd_app_move_tab(&app, -1, 0), 0);
    YAMD_CHECK_INT(yamd_app_move_tab(&app, 0, 3), 0);
    YAMD_CHECK_INT(yamd_app_move_tab(&app, 2, 2), 1);
    YAMD_CHECK_STR(app.doc.path, a);
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 0), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.doc.path, c);
    YAMD_CHECK_INT(yamd_app_move_tab(&app, 2, 0), 1);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 1);
    YAMD_CHECK_STR(app.doc.path, c);
    YAMD_CHECK_STR(yamd_app_title(&app), "c.md - YaMD");
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), sc, 1.0);
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 0), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.doc.path, a);
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), sa, 1.0);
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 2), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.doc.path, b);
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), sb, 1.0);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* Writes a document tall enough to scroll through a small window. */
static void file_write_long(const char *path, const char *tag, int paragraphs) {
    FILE *f = fopen(path, "wb");
    int i;
    YAMD_CHECK(f != NULL);
    if (!f) return;
    for (i = 0; i < paragraphs; i++)
        fprintf(f, "# %s %03d\n\nparagraph %03d of the %s document with enough words to wrap.\n\n",
                tag, i, i, tag);
    fclose(f);
}

static char *file_dup_str(const char *s) {
    size_t n = strlen(s);
    char *out = (char *)malloc(n + 1);
    if (out) memcpy(out, s, n + 1);
    return out;
}

static void file_put_u32(unsigned char *p, unsigned int v) {
    p[0] = (unsigned char)(v & 0xffu);
    p[1] = (unsigned char)((v >> 8) & 0xffu);
    p[2] = (unsigned char)((v >> 16) & 0xffu);
    p[3] = (unsigned char)((v >> 24) & 0xffu);
}

static void file_put_u64(unsigned char *p, unsigned long long v) {
    int i;
    for (i = 0; i < 8; i++) p[i] = (unsigned char)((v >> (8 * i)) & 0xffull);
}

static int file_exists_path(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

static int path_exists_dir(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && (st.st_mode & S_IFMT) == S_IFDIR;
}

/* TC-FILE-011: the session container round-trips paths and scroll offsets;
 * after three documents are opened, scrolled to different places, one is left
 * active and the app exits, a fresh start with no path restores the three
 * tabs, the active one and each view's scroll. A corrupt/truncated session is
 * ignored; starting with a path opens that path and does not restore the old
 * session. */
static void case_session_restore(void) {
    /* FR-FILE-019 */
    char dir[512], cfg[600], sesspath[700];
    char p1[600], p2[600], p3[600], other[600];
    char err[256], scratch[700];
    yamd_app app;
    yamd_ui *ui;
    yamd_settings defaults;
    double s0, s1, s2;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    file_write_text(cfg, "{\n  \"auto_save_interval\": 0\n}\n");
    YAMD_CHECK_INT(yamd_session_path_from_config(cfg, sesspath, sizeof sesspath), 1);
    YAMD_CHECK(strstr(sesspath, "session") != NULL);
    YAMD_CHECK_INT(yamd_session_path_from_config("config.jsonc", scratch, sizeof scratch), 1);
    YAMD_CHECK_STR(scratch, "./session");
    YAMD_CHECK_INT(yamd_session_path_from_config("", scratch, sizeof scratch), 0);
    YAMD_CHECK_INT(yamd_session_path_from_config(cfg, scratch, 8), 0);
    YAMD_CHECK_INT(yamd_settings_default_path(scratch, sizeof scratch), 1);
    YAMD_CHECK_INT(yamd_session_path_default(scratch, 8), 0);

    /* Session container: paths with spaces and non-ASCII bytes survive,
     * offsets are exact, and active is kept. */
    snprintf(scratch, sizeof scratch, "%s/container.bin", dir);
    {
        yamd_session s, r;
        memset(&s, 0, sizeof s);
        memset(&r, 0, sizeof r);
        s.tabs = (yamd_session_tab *)calloc(2, sizeof *s.tabs);
        YAMD_CHECK(s.tabs != NULL);
        if (s.tabs) {
            s.tabs[0].path = file_dup_str("/tmp/one.md");
            s.tabs[0].view_scroll = 123.5;
            s.tabs[0].editor_scroll = 45.25f;
            s.tabs[1].path = file_dup_str("C:/dir with space/\xe6\x96\x87\xe6\xa1\xa3.md");
            s.tabs[1].view_scroll = 0.0;
            s.tabs[1].editor_scroll = 0.0f;
            s.tab_count = 2;
            s.active = 1;
            s.window.valid = 1;
            s.window.x = 140;
            s.window.y = -24;
            s.window.width = 1280;
            s.window.height = 800;
            s.window.maximized = 1;
            s.window.has_position = 1;
            s.sidebar.visible = 0;
            s.sidebar.ratio = 0.375f;
            s.sidebar.panel = 2;
            s.sidebar.outline_flat = 1;
            YAMD_CHECK_INT(yamd_session_write(scratch, &s, err, sizeof err), 1);
            YAMD_CHECK_INT(yamd_session_read(scratch, &r), 1);
            YAMD_CHECK_INT(r.tab_count, 2);
            YAMD_CHECK_INT(r.active, 1);
            YAMD_CHECK_STR(r.tabs[0].path, "/tmp/one.md");
            YAMD_CHECK_STR(r.tabs[1].path,
                            "C:/dir with space/\xe6\x96\x87\xe6\xa1\xa3.md");
            YAMD_CHECK_NEAR(r.tabs[0].view_scroll, 123.5, 1e-9);
            YAMD_CHECK_NEAR((double)r.tabs[0].editor_scroll, 45.25, 1e-5);
            YAMD_CHECK_INT(r.window.valid, 1);
            YAMD_CHECK_INT(r.window.x, 140);
            YAMD_CHECK_INT(r.window.y, -24);
            YAMD_CHECK_INT(r.window.width, 1280);
            YAMD_CHECK_INT(r.window.height, 800);
            YAMD_CHECK_INT(r.window.maximized, 1);
            YAMD_CHECK_INT(r.window.has_position, 1);
            YAMD_CHECK_INT(r.sidebar.visible, 0);
            YAMD_CHECK_NEAR((double)r.sidebar.ratio, 0.375, 1e-6);
            YAMD_CHECK_INT(r.sidebar.panel, 2);
            YAMD_CHECK_INT(r.sidebar.outline_flat, 1);
            yamd_session_free(&r);
            yamd_session_free(&s);

            /* Truncated file, wrong magic and wrong version are all refused
             * and leave the destination zeroed. */
            {
                size_t len = 0;
                char *bytes = read_all_bytes(scratch, &len);
                YAMD_CHECK(bytes != NULL && len > 40);
                if (bytes) {
                    FILE *f = fopen(scratch, "wb");
                    YAMD_CHECK(f != NULL);
                    if (f) {
                        fwrite(bytes, 1, len / 2, f);
                        fclose(f);
                    }
                    YAMD_CHECK_INT(yamd_session_read(scratch, &r), 0);
                    YAMD_CHECK_INT(r.tab_count, 0);
                    YAMD_CHECK(r.tabs == NULL);
                    f = fopen(scratch, "wb");
                    YAMD_CHECK(f != NULL);
                    if (f) {
                        bytes[8] = 9;
                        fwrite(bytes, 1, len, f);
                        fclose(f);
                    }
                    YAMD_CHECK_INT(yamd_session_read(scratch, &r), 0);
                    YAMD_CHECK_INT(r.tab_count, 0);
                    /* Right version, wrong magic is refused too. */
                    f = fopen(scratch, "wb");
                    YAMD_CHECK(f != NULL);
                    if (f) {
                        bytes[8] = 1;
                        bytes[4] = 'X';
                        fwrite(bytes, 1, len, f);
                        fclose(f);
                    }
                    YAMD_CHECK_INT(yamd_session_read(scratch, &r), 0);
                    YAMD_CHECK_INT(r.tab_count, 0);
                    free(bytes);
                }
            }
            /* A version-1 session (24-byte header, no window/sidebar fields)
             * is still read, with defaults for the missing layout state. */
            {
                static const char v1path[] = "/tmp/v1.md";
                unsigned char v1[24 + 32 + sizeof v1path];
                unsigned long long vbits = 0;
                unsigned int ebits = 0;
                double view = 42.5;
                float ed = 1.25f;
                FILE *f;
                size_t n = sizeof v1;
                memcpy(&vbits, &view, sizeof vbits);
                memcpy(&ebits, &ed, sizeof ebits);
                memset(v1, 0, sizeof v1);
                memcpy(v1, "YAMDSES1", 8);
                file_put_u32(v1 + 8, 1u);
                file_put_u32(v1 + 12, 1u);
                file_put_u32(v1 + 16, 0u);
                file_put_u32(v1 + 24, (unsigned)(sizeof v1path - 1));
                file_put_u32(v1 + 28, 0u);
                file_put_u64(v1 + 32, vbits);
                file_put_u32(v1 + 40, ebits);
                file_put_u32(v1 + 44, 0u);
                file_put_u64(v1 + 48, 0ull);
                memcpy(v1 + 56, v1path, sizeof v1path - 1);
                f = fopen(scratch, "wb");
                YAMD_CHECK(f != NULL);
                if (f) {
                    YAMD_CHECK_INT((int)fwrite(v1, 1, n, f), (int)n);
                    fclose(f);
                }
                YAMD_CHECK_INT(yamd_session_read(scratch, &r), 1);
                YAMD_CHECK_INT(r.tab_count, 1);
                YAMD_CHECK_INT(r.active, 0);
                if (r.tab_count == 1) {
                    YAMD_CHECK_STR(r.tabs[0].path, v1path);
                    YAMD_CHECK_NEAR(r.tabs[0].view_scroll, 42.5, 1e-9);
                    YAMD_CHECK_NEAR((double)r.tabs[0].editor_scroll, 1.25, 1e-5);
                }
                YAMD_CHECK_INT(r.window.valid, 0);
                YAMD_CHECK_INT(r.sidebar.visible, 1);
                YAMD_CHECK_NEAR((double)r.sidebar.ratio, 0.25, 1e-6);
                YAMD_CHECK_INT(r.sidebar.panel, 0);
                YAMD_CHECK_INT(r.sidebar.outline_flat, 0);
                yamd_session_free(&r);
            }
        }
        yamd_session_free(&s);
    }

    snprintf(p1, sizeof p1, "%s/one.md", dir);
    snprintf(p2, sizeof p2, "%s/two.md", dir);
    snprintf(p3, sizeof p3, "%s/three docs.md", dir);
    snprintf(other, sizeof other, "%s/other.md", dir);
    file_write_long(p1, "ONE", 50);
    file_write_long(p2, "TWO", 50);
    file_write_long(p3, "THREE", 50);
    file_write_text(other, "other\n");

    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, p1), 1);
    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_open(&app, p2), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_open(&app, p3), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 3);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 2);
    YAMD_CHECK_STR(app.doc.path, p3);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "THREE 000") != NULL);

    /* Give each tab a distinct scroll offset through the real view. */
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 0), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_doc_view_scroll_to(&app.shell.view, 120.0), 0);
    file_frame_n(&app, ui, 2);
    s0 = yamd_doc_view_scroll_y(&app.shell.view);
    YAMD_CHECK(s0 > 10.0);
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 1), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_doc_view_scroll_to(&app.shell.view, 210.0), 0);
    file_frame_n(&app, ui, 2);
    s1 = yamd_doc_view_scroll_y(&app.shell.view);
    YAMD_CHECK(s1 > 10.0);
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 2), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_doc_view_scroll_to(&app.shell.view, 300.0), 0);
    file_frame_n(&app, ui, 2);
    s2 = yamd_doc_view_scroll_y(&app.shell.view);
    YAMD_CHECK(s2 > 10.0);
    YAMD_CHECK(fabs(s0 - s1) > 1.0 && fabs(s1 - s2) > 1.0 && fabs(s0 - s2) > 1.0);

    /* Switching within the session restores each tab's place before exit. */
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 0), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), s0, 1.0);
    YAMD_CHECK_STR(app.doc.path, p1);
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 1), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), s1, 1.0);
    YAMD_CHECK_STR(app.doc.path, p2);
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 2), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), s2, 1.0);

    /* Exit on the middle tab; the session file has all three docs and places. */
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 1), 1);
    file_frame_n(&app, ui, 2);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);

    {
        yamd_session saved;
        memset(&saved, 0, sizeof saved);
        YAMD_CHECK_INT(yamd_session_read(sesspath, &saved), 1);
        YAMD_CHECK_INT(saved.tab_count, 3);
        YAMD_CHECK_INT(saved.active, 1);
        if (saved.tab_count == 3) {
            YAMD_CHECK_STR(saved.tabs[0].path, p1);
            YAMD_CHECK_STR(saved.tabs[1].path, p2);
            YAMD_CHECK_STR(saved.tabs[2].path, p3);
            YAMD_CHECK_NEAR(saved.tabs[0].view_scroll, s0, 1.0);
            YAMD_CHECK_NEAR(saved.tabs[1].view_scroll, s1, 1.0);
            YAMD_CHECK_NEAR(saved.tabs[2].view_scroll, s2, 1.0);
        }
        yamd_session_free(&saved);
    }

    /* A fresh start with no path restores the three documents, the active
     * middle tab, its content and each tab's scroll offset. */
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 3);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 1);
    YAMD_CHECK_STR(app.doc.path, p2);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "TWO 000") != NULL);
    YAMD_CHECK_STR(yamd_app_title(&app), "two.md - YaMD");
    YAMD_CHECK_INT(app.recovered, 0);
    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (ui) {
        file_frame_n(&app, ui, 2);
        YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), s1, 1.0);
        YAMD_CHECK_INT(yamd_app_select_tab(&app, 0), 1);
        file_frame_n(&app, ui, 2);
        YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), s0, 1.0);
        YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "ONE 000") != NULL);
        YAMD_CHECK_INT(yamd_app_select_tab(&app, 2), 1);
        file_frame_n(&app, ui, 2);
        YAMD_CHECK_NEAR(yamd_doc_view_scroll_y(&app.shell.view), s2, 1.0);
        YAMD_CHECK_STR(app.doc.path, p3);
        YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "THREE 000") != NULL);
    }
    yamd_app_free(&app);
    if (ui) yamd_ui_destroy(ui);

    /* Starting with a path ignores the saved session and opens just that file. */
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, other), 1);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 0);
    YAMD_CHECK_STR(app.doc.path, other);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "other\n");
    yamd_app_free(&app);

    /* A damaged session file is ignored: the app opens as a fresh untitled. */
    file_write_text(sesspath, "YAMDSES1\x01\x00\x00\x00\xff\xff\xff\xff");
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 0);
    YAMD_CHECK(app.doc.path == NULL);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "");
    yamd_app_free(&app);

    /* The default session path helper is exercised too; settings defaults
     * keep the documented autosave interval independent of sessions. */
    yamd_settings_defaults(&defaults);
    YAMD_CHECK_INT(defaults.auto_save_interval, 300);
    (void)scratch;
    (void)defaults;
    yamd_test_temp_cleanup(dir);
}

/* TC-FILE-011b: session changes are written after a two-second quiet period
 * through the background writer, not at exit only. The fixture clock makes the
 * debounce deterministic: no file before the due time, a second change resets
 * the delay, the background flush completes the write, a later change is
 * debounced again, and exit still writes the final state synchronously.
 * Window placement and sidebar state round-trip through the session and are
 * restored on the next start. The writer API's remove job is exercised too. */
static void case_session_delayed_write(void) {
    char dir[512], cfg[600], sesspath[700], a[600], b[600], scratch[700];
    char err[256], werr[256];
    yamd_app app;
    yamd_ui *ui;
    yamd_window_geometry wg, got;
    const yamd_sidebar_state *side;
    yamd_session saved;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    file_write_text(cfg, "{\n  \"auto_save_interval\": 0\n}\n");
    YAMD_CHECK_INT(yamd_session_path_from_config(cfg, sesspath, sizeof sesspath), 1);
    snprintf(a, sizeof a, "%s/delay-a.md", dir);
    snprintf(b, sizeof b, "%s/delay-b.md", dir);
    file_write_text(a, "alpha\n");
    file_write_text(b, "beta\n");

    /* The background writer can be driven directly (including removal). */
    {
        yamd_session_writer *w = yamd_session_writer_new();
        yamd_session one;
        memset(&one, 0, sizeof one);
        snprintf(scratch, sizeof scratch, "%s/writer-unit.bin", dir);
        YAMD_CHECK(w != NULL);
        if (w) {
            YAMD_CHECK_INT(yamd_session_writer_submit(w, scratch, &one, err, sizeof err), 1);
            YAMD_CHECK_INT(yamd_session_writer_flush(w), 1);
            YAMD_CHECK(file_exists_path(scratch));
            YAMD_CHECK_INT(yamd_session_writer_submit(w, scratch, NULL, err, sizeof err), 1);
            YAMD_CHECK_INT(yamd_session_writer_flush(w), 1);
            YAMD_CHECK_FALSE(file_exists_path(scratch));
            YAMD_CHECK_FALSE(yamd_session_writer_take_error(w, werr, sizeof werr));
            yamd_session_writer_free(w);
        }
    }

    yamd_fixture_clock_install();
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_fixture_clock_uninstall();
        yamd_test_temp_cleanup(dir);
        return;
    }
    file_frame_n(&app, ui, 1);
    YAMD_CHECK_FALSE(file_exists_path(sesspath));

    /* A tab change at t=0 schedules the write for t=2; at t=1 it is not due. */
    YAMD_CHECK_INT(yamd_app_open(&app, b), 1);
    file_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.session_dirty, 1);
    YAMD_CHECK_NEAR(app.session_due_at, 2.0, 1e-9);
    YAMD_CHECK_FALSE(file_exists_path(sesspath));
    yamd_fixture_clock_advance(1.0);
    file_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.session_dirty, 1);
    YAMD_CHECK_FALSE(file_exists_path(sesspath));

    /* A window/sidebar change at t=1 restarts the two seconds (due t=3). */
    memset(&wg, 0, sizeof wg);
    wg.valid = 1;
    wg.x = 120;
    wg.y = 80;
    wg.width = 1200;
    wg.height = 760;
    wg.maximized = 1;
    wg.has_position = 1;
    yamd_app_set_window_geometry(&app, &wg);
    yamd_app_set_sidebar(&app, 0, 0.3125f, YAMD_SIDEBAR_TREE);
    file_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.session_dirty, 1);
    YAMD_CHECK_NEAR(app.session_due_at, 3.0, 1e-9);
    yamd_fixture_clock_advance(1.9);
    file_frame_n(&app, ui, 1); /* t=2.9: still before t=3.0 */
    YAMD_CHECK_INT(app.session_dirty, 1);
    YAMD_CHECK_FALSE(file_exists_path(sesspath));
    yamd_fixture_clock_advance(0.2); /* t=3.1: due */
    file_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.session_dirty, 0);
    YAMD_CHECK_INT(yamd_app_flush_session_writes(&app), 1);
    YAMD_CHECK(file_exists_path(sesspath));
    memset(&saved, 0, sizeof saved);
    YAMD_CHECK_INT(yamd_session_read(sesspath, &saved), 1);
    YAMD_CHECK_INT(saved.tab_count, 2);
    YAMD_CHECK_INT(saved.active, 1);
    if (saved.tab_count == 2) {
        YAMD_CHECK_STR(saved.tabs[0].path, a);
        YAMD_CHECK_STR(saved.tabs[1].path, b);
    }
    YAMD_CHECK_INT(saved.window.valid, 1);
    YAMD_CHECK_INT(saved.window.x, 120);
    YAMD_CHECK_INT(saved.window.y, 80);
    YAMD_CHECK_INT(saved.window.width, 1200);
    YAMD_CHECK_INT(saved.window.height, 760);
    YAMD_CHECK_INT(saved.window.maximized, 1);
    YAMD_CHECK_INT(saved.window.has_position, 1);
    YAMD_CHECK_INT(saved.sidebar.visible, 0);
    YAMD_CHECK_NEAR((double)saved.sidebar.ratio, 0.3125, 1e-6);
    YAMD_CHECK_INT(saved.sidebar.panel, YAMD_SIDEBAR_TREE);
    yamd_session_free(&saved);

    /* Another change at t=3.1 (active tab + sidebar) restarts the delay to
     * t=5.1; at t=5.0 the file still holds the previous state. */
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 0), 1);
    yamd_app_set_sidebar(&app, 1, 0.4f, YAMD_SIDEBAR_FILES);
    app.shell.outline_flat = 1;
    file_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(app.sidebar.outline_flat, 1);
    yamd_fixture_clock_advance(1.9);
    file_frame_n(&app, ui, 1); /* t=5.0 */
    memset(&saved, 0, sizeof saved);
    YAMD_CHECK_INT(yamd_session_read(sesspath, &saved), 1);
    YAMD_CHECK_INT(saved.active, 1);
    YAMD_CHECK_INT(saved.sidebar.panel, YAMD_SIDEBAR_TREE);
    yamd_session_free(&saved);
    yamd_fixture_clock_advance(0.2); /* t=5.2: due */
    file_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(yamd_app_flush_session_writes(&app), 1);
    memset(&saved, 0, sizeof saved);
    YAMD_CHECK_INT(yamd_session_read(sesspath, &saved), 1);
    YAMD_CHECK_INT(saved.active, 0);
    YAMD_CHECK_INT(saved.sidebar.visible, 1);
    YAMD_CHECK_NEAR((double)saved.sidebar.ratio, 0.4, 1e-6);
    YAMD_CHECK_INT(saved.sidebar.panel, YAMD_SIDEBAR_FILES);
    YAMD_CHECK_INT(saved.sidebar.outline_flat, 1);
    yamd_session_free(&saved);

    /* A final change still inside the delay is written by exit. */
    yamd_app_set_sidebar(&app, 1, 0.4f, YAMD_SIDEBAR_SEARCH);
    file_frame_n(&app, ui, 1);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_fixture_clock_uninstall();

    memset(&saved, 0, sizeof saved);
    YAMD_CHECK_INT(yamd_session_read(sesspath, &saved), 1);
    YAMD_CHECK_INT(saved.sidebar.panel, YAMD_SIDEBAR_SEARCH);
    YAMD_CHECK_INT(saved.sidebar.outline_flat, 1);
    yamd_session_free(&saved);

    /* A fresh start restores the tabs, active tab, window placement and
     * sidebar state together. */
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 2);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 0);
    YAMD_CHECK_STR(app.doc.path, a);
    memset(&got, 0, sizeof got);
    YAMD_CHECK_INT(yamd_app_window_geometry(&app, &got), 1);
    YAMD_CHECK_INT(got.x, 120);
    YAMD_CHECK_INT(got.y, 80);
    YAMD_CHECK_INT(got.width, 1200);
    YAMD_CHECK_INT(got.height, 760);
    YAMD_CHECK_INT(got.maximized, 1);
    YAMD_CHECK_INT(got.has_position, 1);
    side = yamd_app_sidebar(&app);
    YAMD_CHECK(side != NULL);
    if (side) {
        YAMD_CHECK_INT(side->visible, 1);
        YAMD_CHECK_NEAR((double)side->ratio, 0.4, 1e-6);
        YAMD_CHECK_INT(side->panel, YAMD_SIDEBAR_SEARCH);
        YAMD_CHECK_INT(side->outline_flat, 1);
    }
    YAMD_CHECK_INT(app.shell.outline_flat, 1);
    yamd_app_free(&app);
    yamd_test_temp_cleanup(dir);
}

/* ---- sidebar control (TC-FILE-011c) ---- */

static yamd_shell_command file_frame_cmd(yamd_app *app, yamd_ui *ui) {
    yamd_shell_command cmd;
    yamd_ui_begin(ui, 1.0f / 60.0f);
    cmd = yamd_app_frame(app, ui);
    yamd_ui_end(ui);
    return cmd;
}

/* A click through CUI's real pointer path: hover, press, release, with a frame
 * between each so the hit list from the previous layout is current. */
static void file_click_at(yamd_app *app, yamd_ui *ui, float x, float y) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_mouse_move(ctx, x, y);
    file_frame(app, ui);
    file_frame(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    file_frame(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    file_frame(app, ui);
    file_frame(app, ui);
}

static cui_rect sidebar_nav_rect(yamd_ui *ui, const char *label) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_id id = cui_make_id(ctx, label) ^ 0x4A570005u;
    return cui_get_rect(ctx, id);
}

static cui_rect sidebar_box_rect(yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    return cui_get_rect(ctx, cui_make_id(ctx, "sidebar"));
}

static void file_write_sections(const char *path) {
    FILE *f = fopen(path, "wb");
    int i;
    YAMD_CHECK(f != NULL);
    if (!f) return;
    for (i = 0; i < 30; i++)
        fprintf(f, "## Section %02d\n\nbody line %02d with enough words to click into.\n\n", i, i);
    fclose(f);
}

/* TC-FILE-011c: the sidebar control. With a wide window, Ctrl+Shift+L shows
 * the sidebar as a left pane on CUI's split: the canvas narrows and starts to
 * its right, clicking a nav item switches panels, Ctrl+Shift+3/F switch panels
 * from the keyboard, dragging the divider changes the saved width ratio, and
 * the state written on exit is restored on the next start. In a narrow window
 * the sidebar overlays the canvas (canvas keeps the full width): nav clicks
 * work, blank sidebar area swallows clicks that would otherwise move the
 * caret, clicks beside the sidebar still reach the canvas, and toggling the
 * sidebar off restores the canvas width. */
static void case_sidebar_controls(void) {
    /* FR-FILE-011, FR-FIND-003 */
    char dir[512], cfg[600], sesspath[700], path[600];
    yamd_app app;
    yamd_ui *ui;
    yamd_shell_command cmd;
    cui_ctx *ctx;
    cui_rect sb, cr, nr, handle;
    float full_w, ratio_before, saved_ratio;
    int saved_panel;
    yamd_session saved;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    file_write_text(cfg, "{\n  \"auto_save_interval\": 0\n}\n");
    YAMD_CHECK_INT(yamd_session_path_from_config(cfg, sesspath, sizeof sesspath), 1);
    snprintf(path, sizeof path, "%s/side.md", dir);
    file_write_sections(path);

    /* ---- wide window: split sidebar ---- */
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, path), 1);
    ui = yamd_ui_create(1200, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    ctx = yamd_ui_ctx(ui);
    file_frame_n(&app, ui, 3);
    /* Default: the sidebar starts hidden; the canvas takes the window width. */
    YAMD_CHECK_INT(app.sidebar.visible, 0);
    YAMD_CHECK_INT(app.shell.sidebar_visible, 0);
    YAMD_CHECK_NEAR((double)app.sidebar.ratio, 0.25, 1e-6);
    full_w = app.shell.canvas_w;
    YAMD_CHECK(full_w > 1000.0f);
    YAMD_CHECK(app.shell.canvas_x <= 1.0f);

    /* Ctrl+Shift+L shows it through the real accelerator path. */
    file_key_mods(ui, CUI_KEY_L, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    cmd = file_frame_cmd(&app, ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_SIDEBAR_TOGGLE);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    file_frame_n(&app, ui, 4);
    YAMD_CHECK_INT(app.sidebar.visible, 1);
    YAMD_CHECK_INT(app.shell.sidebar_visible, 1);
    YAMD_CHECK_INT(app.sidebar.panel, YAMD_SIDEBAR_OUTLINE);

    sb = sidebar_box_rect(ui);
    cr = cui_get_rect(ctx, (cui_id)app.shell.canvas_id);
    YAMD_CHECK(sb.w > 150.0f && sb.h > 150.0f);
    YAMD_CHECK(sb.x + sb.w <= cr.x + 1.5f);      /* sidebar left of canvas */
    YAMD_CHECK_NEAR((double)sb.w / 1200.0, (double)app.sidebar.ratio, 0.03);
    YAMD_CHECK(app.shell.canvas_w < full_w - 100.0f);
    YAMD_CHECK(app.shell.canvas_x > 150.0f);

    /* Clicking "File list" in the nav strip selects that panel. */
    nr = sidebar_nav_rect(ui, "File list");
    YAMD_CHECK(nr.w > 0.0f && nr.h > 0.0f);
    file_click_at(&app, ui, nr.x + nr.w * 0.5f, nr.y + nr.h * 0.5f);
    YAMD_CHECK_INT(app.sidebar.panel, YAMD_SIDEBAR_FILES);
    YAMD_CHECK_INT(app.sidebar.visible, 1);
    YAMD_CHECK_INT(app.shell.sidebar_panel, YAMD_SIDEBAR_FILES);

    /* Panel shortcuts from the keyboard: Ctrl+Shift+3 -> File tree,
     * Ctrl+Shift+F -> Search, Ctrl+Shift+1 -> Outline. */
    file_key_mods(ui, CUI_KEY_3, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    cmd = file_frame_cmd(&app, ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_SIDEBAR_TREE);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.sidebar.panel, YAMD_SIDEBAR_TREE);
    file_key_mods(ui, CUI_KEY_F, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    cmd = file_frame_cmd(&app, ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_SIDEBAR_SEARCH);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.sidebar.panel, YAMD_SIDEBAR_SEARCH);
    file_key_mods(ui, CUI_KEY_1, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    cmd = file_frame_cmd(&app, ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_SIDEBAR_OUTLINE);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.sidebar.panel, YAMD_SIDEBAR_OUTLINE);

    /* Drag the divider right: the ratio belongs to the app and the pane grows. */
    ratio_before = app.sidebar.ratio;
    handle = cui_get_rect(ctx, cui_make_id(ctx, "sidebar-split") ^ 0x77u);
    YAMD_CHECK(handle.w >= 1.0f && handle.h > 100.0f);
    {
        float hx = handle.x + handle.w * 0.5f;
        float hy = handle.y + handle.h * 0.5f;
        float target = 430.0f;
        cui_input_mouse_move(ctx, hx, hy);
        file_frame(&app, ui);
        file_frame(&app, ui);
        cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
        file_frame(&app, ui);
        cui_input_mouse_move(ctx, target, hy);
        file_frame(&app, ui);
        file_frame(&app, ui);
        cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
        file_frame(&app, ui);
    }
    file_frame_n(&app, ui, 2);
    YAMD_CHECK(fabs(app.sidebar.ratio - ratio_before) > 0.05f);
    YAMD_CHECK(app.sidebar.ratio > 0.3f && app.sidebar.ratio < 0.65f);
    sb = sidebar_box_rect(ui);
    YAMD_CHECK(sb.w > 380.0f && sb.w < 480.0f);
    YAMD_CHECK(app.shell.canvas_x > 380.0f);

    /* Exit writes the sidebar state into the session; the next start restores
     * it. */
    saved_ratio = app.sidebar.ratio;
    saved_panel = app.sidebar.panel;
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    memset(&saved, 0, sizeof saved);
    YAMD_CHECK_INT(yamd_session_read(sesspath, &saved), 1);
    YAMD_CHECK_INT(saved.sidebar.visible, 1);
    YAMD_CHECK_INT(saved.sidebar.panel, saved_panel);
    YAMD_CHECK_NEAR((double)saved.sidebar.ratio, (double)saved_ratio, 1e-5);
    yamd_session_free(&saved);

    /* ---- narrow window: sidebar overlays the canvas ---- */
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    /* With no path on the command line the start restores the session: the
     * document, its tab and the sidebar state. */
    YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_STR(app.doc.path, path);
    YAMD_CHECK_INT(app.sidebar.visible, 1);       /* restored from the session */
    YAMD_CHECK_INT(app.sidebar.panel, saved_panel);
    YAMD_CHECK_NEAR((double)app.sidebar.ratio, (double)saved_ratio, 1e-5);
    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    ctx = yamd_ui_ctx(ui);
    file_frame_n(&app, ui, 4);
    YAMD_CHECK_INT(app.shell.sidebar_visible, 1);
    full_w = app.shell.canvas_w;
    YAMD_CHECK(full_w > 760.0f);                  /* canvas keeps the full width */
    YAMD_CHECK(app.shell.canvas_x <= 1.0f);
    sb = sidebar_box_rect(ui);
    cr = cui_get_rect(ctx, (cui_id)app.shell.canvas_id);
    YAMD_CHECK(sb.w > 150.0f && sb.h > 150.0f);
    YAMD_CHECK(sb.x <= 1.5f);
    YAMD_CHECK(sb.x + sb.w < 800.0f);
    YAMD_CHECK_NEAR((double)cr.h, (double)app.shell.canvas_h, 1.5);

    /* A nav click inside the overlay switches the panel. */
    nr = sidebar_nav_rect(ui, "File tree");
    YAMD_CHECK(nr.w > 0.0f && nr.h > 0.0f);
    file_click_at(&app, ui, nr.x + nr.w * 0.5f, nr.y + nr.h * 0.5f);
    YAMD_CHECK_INT(app.sidebar.panel, YAMD_SIDEBAR_TREE);
    YAMD_CHECK_INT(app.sidebar.visible, 1);

    /* The divider is draggable in the overlay too: widen the sidebar and the
     * canvas still keeps the window width. */
    {
        float before = app.sidebar.ratio;
        float old_w = sb.w;
        handle = cui_get_rect(ctx, cui_make_id(ctx, "sidebar-overlay-split") ^ 0x77u);
        YAMD_CHECK(handle.w >= 1.0f && handle.h > 100.0f);
        {
            float hx = handle.x + handle.w * 0.5f;
            float hy = handle.y + handle.h * 0.5f;
            cui_input_mouse_move(ctx, hx, hy);
            file_frame(&app, ui);
            file_frame(&app, ui);
            cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
            file_frame(&app, ui);
            cui_input_mouse_move(ctx, 380.0f, hy);
            file_frame(&app, ui);
            file_frame(&app, ui);
            cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
            file_frame(&app, ui);
        }
        file_frame_n(&app, ui, 2);
        YAMD_CHECK(app.sidebar.ratio > before + 0.02f);
        sb = sidebar_box_rect(ui);
        YAMD_CHECK(sb.w > old_w + 15.0f);
        YAMD_CHECK(app.shell.canvas_w > 760.0f);
        YAMD_CHECK(app.shell.canvas_x <= 1.0f);
    }

    /* A click on the blank part of the sidebar stays with the overlay: the
     * caret does not move. */
    app.doc.caret = app.doc.anchor = 0;
    file_frame_n(&app, ui, 2);
    {
        float bx = sb.x + sb.w - 15.0f;
        float by = sb.y + sb.h - 15.0f;
        YAMD_CHECK(by > nr.y + nr.h + 40.0f);
        file_click_at(&app, ui, bx, by);
        YAMD_CHECK_INT((int)app.doc.caret, 0);
        YAMD_CHECK_INT((int)app.doc.anchor, 0);
    }
    /* A click beside the sidebar reaches the canvas below it. */
    {
        float cx = sb.x + sb.w + 50.0f;
        float cy = app.shell.canvas_y + app.shell.canvas_h * 0.35f;
        if (cx > 780.0f) cx = 780.0f;
        file_click_at(&app, ui, cx, cy);
        YAMD_CHECK(app.doc.caret != 0);
    }
    /* Hiding the sidebar removes the overlay; the canvas stays full width. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SIDEBAR_TOGGLE), 1);
    file_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.sidebar.visible, 0);
    YAMD_CHECK_INT(app.shell.sidebar_visible, 0);
    YAMD_CHECK(app.shell.canvas_x <= 1.0f);
    YAMD_CHECK(app.shell.canvas_w > 760.0f);
    /* Choosing a panel while the sidebar is hidden brings it back. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SIDEBAR_OUTLINE), 1);
    file_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.sidebar.visible, 1);
    YAMD_CHECK_INT(app.sidebar.panel, YAMD_SIDEBAR_OUTLINE);
    YAMD_CHECK_INT(app.shell.sidebar_visible, 1);
    YAMD_CHECK(app.shell.canvas_w > 760.0f);
    sb = sidebar_box_rect(ui);
    YAMD_CHECK(sb.w > 150.0f);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* ---- sidebar panel content: file tree/list, outline, search (loops 12–15) ---- */

static void file_mkdir(const char *path) {
#if defined(_WIN32)
    int r = _mkdir(path);
#else
    int r = mkdir(path, 0700);
#endif
    YAMD_CHECK(r == 0 || errno == EEXIST);
}

static void file_set_mtime(const char *path, time_t when) {
#if defined(_WIN32)
    struct _utimbuf ub;
    ub.actime = when;
    ub.modtime = when;
    YAMD_CHECK(_utime(path, &ub) == 0);
#else
    struct utimbuf ub;
    ub.actime = when;
    ub.modtime = when;
    YAMD_CHECK(utime(path, &ub) == 0);
#endif
}

static int ws_index(const yamd_workspace *ws, const char *rel) {
    int i;
    for (i = 0; i < ws->count; i++)
        if (strcmp(ws->entries[i].rel, rel) == 0) return i;
    return -1;
}

typedef struct walk_counter {
    int count;
    int saw_sub;
    int saw_hidden;
} walk_counter;

static int walk_count_visitor(void *user, const char *path, const char *rel) {
    walk_counter *c = (walk_counter *)user;
    (void)path;
    c->count++;
    if (strcmp(rel, "sub/deep/deep.md") == 0) c->saw_sub = 1;
    if (strstr(rel, ".hidden") != NULL) c->saw_hidden = 1;
    return 1;
}

static cui_rect sidebar_tree_rect(yamd_ui *ui, const char *parent_label, const char *label) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_id id;
    cui_rect r;
    if (parent_label) cui_push_id(ctx, parent_label);
    id = cui_make_id(ctx, label) ^ 0x7EEE0007u;
    r = cui_get_rect(ctx, id);
    if (parent_label) cui_pop_id(ctx);
    return r;
}

static cui_rect sidebar_check_rect(yamd_ui *ui, const char *label) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    return cui_get_rect(ctx, cui_make_id(ctx, label) ^ 0xC0EC0001u);
}

/* TC-FILE-012: the workspace scan behind the file tree and file list, and the
 * real file panel controls. The scan keeps folders first, prunes folders with
 * no visible file, sorts by natural/name/modified time, hides dot files and
 * non-Markdown files unless asked, filters by wildcard, and keeps a folder's
 * expansion across rescans. The UI lists the tree, opens a file on click,
 * expands a folder, opens a file inside it, switches to the flat file list,
 * toggles Hidden, and filters by typing into the filter field. */
static void case_workspace_tree(void) {
    /* FR-FILE-002, FR-FILE-012, FR-FILE-013, FR-FILE-021 */
    char dir[512], sub[600], deep[600], empty[600], nm[600], p[700];
    yamd_workspace ws;
    yamd_app app;
    yamd_ui *ui;
    cui_ctx *ctx;
    cui_rect r;
    int i;
    const char *expected_natural[8] = {
        "sub", "deep", "deep.md", "inner.md",
        "alpha.md", "beta.md", "file2.md", "file10.md"
    };
    const char *expected_name_files[4] = { "alpha.md", "beta.md", "file10.md", "file2.md" };
    const char *expected_modified_files[4] = { "beta.md", "file10.md", "file2.md", "alpha.md" };
    static const char kAlpha[] = "# Alpha\n\nfirst file\n";
    static const char kBeta[] = "# Beta\n\nsecond file\n";

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(sub, sizeof sub, "%s/sub", dir);
    snprintf(deep, sizeof deep, "%s/sub/deep", dir);
    snprintf(empty, sizeof empty, "%s/empty", dir);
    snprintf(nm, sizeof nm, "%s/nm", dir);
    file_mkdir(sub);
    file_mkdir(deep);
    file_mkdir(empty);
    file_mkdir(nm);
    snprintf(p, sizeof p, "%s/alpha.md", dir); file_write_text(p, kAlpha);
    snprintf(p, sizeof p, "%s/beta.md", dir); file_write_text(p, kBeta);
    snprintf(p, sizeof p, "%s/file2.md", dir); file_write_text(p, "# two\n");
    snprintf(p, sizeof p, "%s/file10.md", dir); file_write_text(p, "# ten\n");
    snprintf(p, sizeof p, "%s/note.txt", dir); file_write_text(p, "plain\n");
    snprintf(p, sizeof p, "%s/.hidden.md", dir); file_write_text(p, "# hidden\n");
    snprintf(p, sizeof p, "%s/sub/inner.md", dir); file_write_text(p, "# inner\n");
    snprintf(p, sizeof p, "%s/sub/deep/deep.md", dir); file_write_text(p, "# deep\n");
    snprintf(p, sizeof p, "%s/readme.txt", dir); file_write_text(p, "txt\n");
    snprintf(p, sizeof p, "%s/empty/readme.txt", dir); file_write_text(p, "txt\n");
    snprintf(p, sizeof p, "%s/nm/readme.txt", dir); file_write_text(p, "txt\n");

    /* Path and extension helpers. */
    YAMD_CHECK_INT(yamd_workspace_root_from_document("/a/b/c.md", p, sizeof p), 1);
    YAMD_CHECK_STR(p, "/a/b");
    YAMD_CHECK_INT(yamd_workspace_root_from_document("c.md", p, sizeof p), 1);
    YAMD_CHECK_STR(p, ".");
    YAMD_CHECK_INT(yamd_workspace_root_from_document(NULL, p, sizeof p), 0);
    YAMD_CHECK_INT(yamd_workspace_is_markdown_name("a.md"), 1);
    YAMD_CHECK_INT(yamd_workspace_is_markdown_name("a.MARKDOWN"), 1);
    YAMD_CHECK_INT(yamd_workspace_is_markdown_name("a.qmd"), 1);
    YAMD_CHECK_INT(yamd_workspace_is_markdown_name("a.txt"), 0);
    YAMD_CHECK_INT(yamd_workspace_is_markdown_name("md"), 0);

    yamd_workspace_init(&ws);
    yamd_workspace_set_root(&ws, dir);
    YAMD_CHECK_INT(yamd_workspace_refresh(&ws), 1);
    YAMD_CHECK_INT(ws.count, 8);
    for (i = 0; i < 8 && i < ws.count; i++) YAMD_CHECK_STR(ws.entries[i].name, expected_natural[i]);
    if (ws.count == 8) {
        YAMD_CHECK_STR(ws.entries[0].rel, "sub");
        YAMD_CHECK_INT(ws.entries[0].is_dir, 1);
        YAMD_CHECK_INT(ws.entries[0].depth, 0);
        YAMD_CHECK_INT(ws.entries[0].subtree_end, 4);
        YAMD_CHECK_INT(ws.entries[1].depth, 1);
        YAMD_CHECK_INT(ws.entries[2].depth, 2);
        YAMD_CHECK_STR(ws.entries[2].rel, "sub/deep/deep.md");
        YAMD_CHECK_INT(ws.entries[3].subtree_end, 4);
    }
    YAMD_CHECK_INT(ws_index(&ws, "note.txt"), -1);
    YAMD_CHECK_INT(ws_index(&ws, ".hidden.md"), -1);

    /* Syntax extensions and name order: lexicographic file10 before file2. */
    YAMD_CHECK_INT(yamd_workspace_is_markdown_name("A.MD"), 1);
    yamd_workspace_set_sort(&ws, YAMD_WS_SORT_NAME);
    YAMD_CHECK_INT(yamd_workspace_refresh(&ws), 1);
    {
        int n = 0;
        for (i = 0; i < ws.count; i++)
            if (ws.entries[i].depth == 0 && !ws.entries[i].is_dir) {
                if (n < 4) YAMD_CHECK_STR(ws.entries[i].name, expected_name_files[n]);
                n++;
            }
        YAMD_CHECK_INT(n, 4);
    }

    /* Modified order: newest first. */
    snprintf(p, sizeof p, "%s/alpha.md", dir); file_set_mtime(p, (time_t)1000);
    snprintf(p, sizeof p, "%s/beta.md", dir); file_set_mtime(p, (time_t)4000);
    snprintf(p, sizeof p, "%s/file2.md", dir); file_set_mtime(p, (time_t)2000);
    snprintf(p, sizeof p, "%s/file10.md", dir); file_set_mtime(p, (time_t)3000);
    yamd_workspace_set_sort(&ws, YAMD_WS_SORT_MODIFIED);
    YAMD_CHECK_INT(yamd_workspace_refresh(&ws), 1);
    {
        int n = 0;
        for (i = 0; i < ws.count; i++)
            if (ws.entries[i].depth == 0 && !ws.entries[i].is_dir) {
                if (n < 4) YAMD_CHECK_STR(ws.entries[i].name, expected_modified_files[n]);
                n++;
            }
        YAMD_CHECK_INT(n, 4);
    }
    /* Created order is accepted and keeps every visible entry. */
    yamd_workspace_set_sort(&ws, YAMD_WS_SORT_CREATED);
    YAMD_CHECK_INT(yamd_workspace_refresh(&ws), 1);
    YAMD_CHECK_INT(ws.count, 8);

    /* Wildcard filter and folder pruning. */
    yamd_workspace_set_sort(&ws, YAMD_WS_SORT_NATURAL);
    yamd_workspace_set_filter(&ws, "file*.md");
    YAMD_CHECK_INT(yamd_workspace_refresh(&ws), 1);
    YAMD_CHECK_INT(ws.count, 2);
    if (ws.count >= 2) {
        YAMD_CHECK_STR(ws.entries[0].rel, "file2.md");
        YAMD_CHECK_STR(ws.entries[1].rel, "file10.md");
    }
    yamd_workspace_set_filter(&ws, "inner*");
    YAMD_CHECK_INT(yamd_workspace_refresh(&ws), 1);
    YAMD_CHECK_INT(ws.count, 2);
    if (ws.count >= 2) {
        YAMD_CHECK_STR(ws.entries[0].rel, "sub");
        YAMD_CHECK_STR(ws.entries[1].rel, "sub/inner.md");
    }
    yamd_workspace_set_filter(&ws, "");

    /* Hidden files and non-Markdown files. */
    yamd_workspace_set_show_hidden(&ws, 1);
    YAMD_CHECK_INT(yamd_workspace_refresh(&ws), 1);
    YAMD_CHECK(ws_index(&ws, ".hidden.md") >= 0);
    yamd_workspace_set_show_hidden(&ws, 0);
    yamd_workspace_set_show_non_markdown(&ws, 1);
    YAMD_CHECK_INT(yamd_workspace_refresh(&ws), 1);
    YAMD_CHECK(ws_index(&ws, "note.txt") >= 0);
    YAMD_CHECK(ws_index(&ws, "empty/readme.txt") >= 0);
    YAMD_CHECK(ws_index(&ws, "nm/readme.txt") >= 0);
    yamd_workspace_set_show_non_markdown(&ws, 0);

    /* Expansion survives a rescan by relative path. */
    yamd_workspace_set_expanded(&ws, "sub", 1);
    YAMD_CHECK_INT(yamd_workspace_refresh(&ws), 1);
    i = ws_index(&ws, "sub");
    YAMD_CHECK(i >= 0);
    if (i >= 0) YAMD_CHECK_INT(ws.entries[i].expanded, 1);
    yamd_workspace_set_expanded(&ws, "sub", 0);
    YAMD_CHECK_INT(yamd_workspace_refresh(&ws), 1);
    i = ws_index(&ws, "sub");
    if (i >= 0) YAMD_CHECK_INT(ws.entries[i].expanded, 0);

    /* The Markdown walk used by search returns every visible Markdown file. */
    {
        walk_counter wc;
        memset(&wc, 0, sizeof wc);
        YAMD_CHECK_INT(yamd_workspace_walk_markdown(dir, walk_count_visitor, &wc), 6);
        YAMD_CHECK_INT(wc.count, 6);
        YAMD_CHECK_INT(wc.saw_sub, 1);
        YAMD_CHECK_INT(wc.saw_hidden, 0);
    }
    yamd_workspace_free(&ws);

    /* ---- UI: real tree/list panel through an app frame ---- */
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, (snprintf(p, sizeof p, "%s/alpha.md", dir), p)), 1);
    yamd_app_set_sidebar(&app, 1, 0.32f, YAMD_SIDEBAR_TREE);
    ui = yamd_ui_create(1200, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    ctx = yamd_ui_ctx(ui);
    file_frame_n(&app, ui, 4);
    file_settle(&app, ui);
    YAMD_CHECK_STR(app.workspace.root, dir);
    YAMD_CHECK(app.workspace.scanned);
    YAMD_CHECK(ws_index(&app.workspace, "alpha.md") >= 0);
    YAMD_CHECK(ws_index(&app.workspace, ".hidden.md") < 0);

    /* Clicking beta.md opens it in a second tab. */
    r = sidebar_tree_rect(ui, NULL, "beta.md##tbeta.md");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 2);
    YAMD_CHECK_STR(yamd_app_title(&app), "beta.md - YaMD");
    YAMD_CHECK(strstr(app.doc.path ? app.doc.path : "", "beta.md") != NULL);

    /* Expanding "sub" with a click shows its children; clicking inner.md opens
     * it in a third tab. */
    r = sidebar_tree_rect(ui, NULL, "sub##tsub");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK_INT(yamd_workspace_is_expanded(&app.workspace, "sub"), 1);
    file_frame_n(&app, ui, 2);
    r = sidebar_tree_rect(ui, "sub##tsub", "inner.md##tsub/inner.md");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 3);
    YAMD_CHECK_STR(yamd_app_title(&app), "inner.md - YaMD");
    /* Opening a nested file keeps the workspace root (it is inside the open
     * folder); opening a file outside it would load that file's folder. */
    YAMD_CHECK_STR(app.workspace.root, dir);

    /* The flat file list shares the workspace; Hidden and the filter field
     * change what it shows through the real controls. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SIDEBAR_FILES), 1);
    file_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.sidebar.panel, YAMD_SIDEBAR_FILES);
    /* The sort select is a real CUI select: open it, move to Name, enter. */
    r = cui_get_rect(ctx, cui_make_id(ctx, "sidebar-sort"));
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_key(ui, CUI_KEY_DOWN);
    file_frame_n(&app, ui, 2);
    file_key(ui, CUI_KEY_ENTER);
    file_frame_n(&app, ui, 2);
    file_settle(&app, ui);
    YAMD_CHECK_INT((int)app.workspace.sort, YAMD_WS_SORT_NAME);
    r = sidebar_check_rect(ui, "Hidden");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.workspace.show_hidden, 1);
    YAMD_CHECK(ws_index(&app.workspace, ".hidden.md") >= 0);
    r = cui_get_rect(ctx, cui_make_id(ctx, "sidebar-filter"));
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    cui_input_text(ctx, "file*");
    file_frame_n(&app, ui, 3);
    file_settle(&app, ui);
    YAMD_CHECK_STR(app.workspace.filter, "file*");
    YAMD_CHECK_INT(app.workspace.count, 2);
    YAMD_CHECK(ws_index(&app.workspace, "file2.md") >= 0);
    YAMD_CHECK(ws_index(&app.workspace, "file10.md") >= 0);
    YAMD_CHECK_INT(ws_index(&app.workspace, "alpha.md"), -1);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-FILE-012b: while a file panel is visible the workspace rescans on the
 * shared clock every two seconds: a file created meanwhile appears in the tree
 * after the next due frame (not before), a deleted one disappears, and an
 * expanded folder stays expanded across the refresh. */
static void case_workspace_change_refresh(void) {
    char dir[512], p[700], sub[600];
    yamd_app app;
    yamd_ui *ui;
    cui_rect r;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(p, sizeof p, "%s/a.md", dir);
    file_write_text(p, "# A\n");
    snprintf(sub, sizeof sub, "%s/sub", dir);
    file_mkdir(sub);
    snprintf(p, sizeof p, "%s/sub/inner.md", dir);
    file_write_text(p, "# inner\n");

    yamd_fixture_clock_install();
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, (snprintf(p, sizeof p, "%s/a.md", dir), p)), 1);
    yamd_app_set_sidebar(&app, 1, 0.32f, YAMD_SIDEBAR_TREE);
    ui = yamd_ui_create(1200, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_fixture_clock_uninstall();
        yamd_test_temp_cleanup(dir);
        return;
    }
    file_frame_n(&app, ui, 3);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.workspace.scanned, 1);
    YAMD_CHECK(ws_index(&app.workspace, "a.md") >= 0);
    YAMD_CHECK_INT(ws_index(&app.workspace, "new.md"), -1);

    /* Expand the folder first so the refresh has state to preserve. */
    r = sidebar_tree_rect(ui, NULL, "sub##tsub");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK_INT(yamd_workspace_is_expanded(&app.workspace, "sub"), 1);

    /* New file: not there before the 2-second tick, there at the tick. */
    snprintf(p, sizeof p, "%s/new.md", dir);
    file_write_text(p, "# new\n");
    file_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(ws_index(&app.workspace, "new.md"), -1);
    yamd_fixture_clock_advance(1.9);
    file_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(ws_index(&app.workspace, "new.md"), -1);
    yamd_fixture_clock_advance(0.3);
    file_frame_n(&app, ui, 2);
    file_settle(&app, ui);
    YAMD_CHECK(ws_index(&app.workspace, "new.md") >= 0);
    YAMD_CHECK_INT(yamd_workspace_is_expanded(&app.workspace, "sub"), 1);
    r = sidebar_tree_rect(ui, NULL, "new.md##tnew.md");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);

    /* Deleted file disappears on the next tick. */
    remove(p);
    yamd_fixture_clock_advance(2.1);
    file_frame_n(&app, ui, 2);
    file_settle(&app, ui);
    YAMD_CHECK_INT(ws_index(&app.workspace, "new.md"), -1);
    YAMD_CHECK_INT(yamd_workspace_is_expanded(&app.workspace, "sub"), 1);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_fixture_clock_uninstall();
    yamd_test_temp_cleanup(dir);
}

static void file_write_outline_doc(const char *path) {
    FILE *f = fopen(path, "wb");
    int i, s;
    YAMD_CHECK(f != NULL);
    if (!f) return;
    for (s = 0; s < 5; s++) {
        static const char *const kHeads[5] = { "# Alpha", "## Beta", "### Gamma",
                                               "## Delta", "# Omega" };
        fprintf(f, "%s\n\n", kHeads[s]);
        for (i = 0; i < 18; i++) fprintf(f, "paragraph %d of section %d with several words.\n\n", i, s);
    }
    fclose(f);
}

/* TC-FILE-013: the outline panel lists every heading (hierarchical indent via
 * level), clicking an item moves the caret there and scrolls the reading view
 * so the heading is at the top; editing the document adds a heading on the
 * next frame; the same jump works in source mode (scrolls the source line). */
static void case_outline_panel(void) {
    /* FR-FILE-023 */
    char dir[512], path[600];
    yamd_app app;
    yamd_ui *ui;
    cui_rect r;
    const char *text;
    size_t delta_off = 0, eps_off = 0;
    double scroll_before, scroll_after, top;
    int bi;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(path, sizeof path, "%s/outline.md", dir);
    file_write_outline_doc(path);

    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, path), 1);
    yamd_app_set_sidebar(&app, 1, 0.32f, YAMD_SIDEBAR_OUTLINE);
    ui = yamd_ui_create(1200, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    file_frame_n(&app, ui, 3);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.shell.outline_count, 5);
    scroll_before = yamd_doc_view_scroll_y(&app.shell.view);
    YAMD_CHECK_NEAR(scroll_before, 0.0, 1.0);
    {
        /* Heading levels are indented: h3 starts further right than h2. */
        cui_rect rb = sidebar_nav_rect(ui, "Beta##o1");
        cui_rect rg = sidebar_nav_rect(ui, "Gamma##o2");
        YAMD_CHECK(rb.w > 0.0f && rg.w > 0.0f);
        YAMD_CHECK(rg.x > rb.x + 5.0f);
    }

    /* Click the fourth heading (Delta at outline index 3). */
    r = sidebar_nav_rect(ui, "Delta##o3");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_frame_n(&app, ui, 3);
    text = yamd_doc_text(&app.doc);
    {
        const char *hit = strstr(text + 1, "Delta");
        YAMD_CHECK(hit != NULL);
        if (hit) delta_off = (size_t)(hit - text);
    }
    YAMD_CHECK_INT((int)app.doc.caret, (int)delta_off);
    scroll_after = yamd_doc_view_scroll_y(&app.shell.view);
    YAMD_CHECK(scroll_after > 100.0);
    bi = yamd_doc_view_block_at(&app.shell.view, delta_off);
    YAMD_CHECK(bi >= 0);
    top = yamd_doc_view_block_top(&app.shell.view, bi);
    YAMD_CHECK(fabs(top - scroll_after) < 60.0);

    /* Append a new heading: the outline updates on the next frame. */
    yamd_doc_to_end(&app.doc);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "\n## Epsilon\n\nlast paragraph of the document.\n", 44));
    file_frame_n(&app, ui, 3);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.shell.outline_count, 6);
    r = sidebar_nav_rect(ui, "Epsilon##o5");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.3f);
    file_frame_n(&app, ui, 2);
    {
        const char *hit = strstr(yamd_doc_text(&app.doc), "Epsilon");
        YAMD_CHECK(hit != NULL);
        if (hit) eps_off = (size_t)(hit - yamd_doc_text(&app.doc));
    }
    YAMD_CHECK_INT((int)app.doc.caret, (int)eps_off);
    YAMD_CHECK(yamd_doc_view_scroll_y(&app.shell.view) > scroll_after);

    /* Source mode: the outline stays available and a jump scrolls the line. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SOURCE_MODE), 1);
    file_frame_n(&app, ui, 3);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.shell.outline_count, 6);
    {
        double src_scroll = (double)app.shell.editor.scroll_y;
        r = sidebar_nav_rect(ui, "Beta##o1");
        YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
        file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        file_frame_n(&app, ui, 2);
        YAMD_CHECK(app.shell.editor.scroll_y >= 0.0f);
        YAMD_CHECK(app.shell.editor.scroll_y != (float)src_scroll ||
                   (strstr(yamd_doc_text(&app.doc) + app.doc.caret, "Beta") != NULL));
        YAMD_CHECK(app.shell.editor.scroll_y > 0.0f);
    }
    /* Editing in source mode still refreshes the outline (the view is synced
     * for the outline even though the canvas is the plain source view). */
    yamd_doc_to_end(&app.doc);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "\n## Zeta\n\nzeta body.\n", 22));
    file_frame_n(&app, ui, 3);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.shell.outline_count, 7);
    r = sidebar_nav_rect(ui, "Zeta##o6");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc) + app.doc.caret, "Zeta") != NULL);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-FILE-017: the search panel runs a literal cross-file search over the
 * workspace with Case sensitive and Whole word options, reports the match and
 * file counts, and clicking a result opens/switches to the file and places the
 * caret at the match. The service caps results and marks truncation. */
static void case_search_panel(void) {
    /* FR-FIND-003 */
    char dir[512], sdir[512], path[600], p[700], label[512];
    yamd_app app;
    yamd_ui *ui;
    cui_ctx *ctx;
    cui_rect r;
    yamd_search_results res;
    FILE *f;
    int i;
    size_t match_at = 0;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(path, sizeof path, "%s/one.md", dir);
    file_write_text(path, "First needle here\nsecond Needle here\nneedleman\n");
    snprintf(p, sizeof p, "%s/two.md", dir);
    {
        /* A long second file so jumping to its match also scrolls the newly
         * opened tab (the scroll waits for its first paint). */
        FILE *tf = fopen(p, "wb");
        long mark_at = 0;
        YAMD_CHECK(tf != NULL);
        if (tf) {
            for (i = 0; i < 80; i++) fprintf(tf, "filler paragraph %d for scrolling.\n\n", i);
            mark_at = ftell(tf);
            fputs("prefix another needle end\n", tf);
            fclose(tf);
        }
        match_at = (size_t)mark_at + 7;
    }
    snprintf(p, sizeof p, "%s/sub", dir);
    file_mkdir(p);
    snprintf(p, sizeof p, "%s/sub/three.md", dir);
    file_write_text(p, "NO NEEDLE\n");
    snprintf(p, sizeof p, "%s/ignored.txt", dir);
    file_write_text(p, "needle in text\n");

    /* Service cap and truncation flag. */
    YAMD_CHECK_INT(yamd_test_temp_dir(sdir, sizeof sdir), 0);
    snprintf(p, sizeof p, "%s/many.md", sdir);
    f = fopen(p, "wb");
    YAMD_CHECK(f != NULL);
    if (f) {
        for (i = 0; i < 600; i++) fputs("needle\n", f);
        fclose(f);
    }
    yamd_search_results_init(&res);
    YAMD_CHECK_INT(yamd_search_run(sdir, "needle", 0, 0, &res), 1);
    YAMD_CHECK_INT(res.total, YAMD_SEARCH_MAX_MATCHES);
    YAMD_CHECK_INT(res.file_count, 1);
    YAMD_CHECK_INT(res.truncated, 1);
    yamd_search_results_free(&res);
    yamd_test_temp_cleanup(sdir);

    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, (snprintf(p, sizeof p, "%s/one.md", dir), p)), 1);
    yamd_app_set_sidebar(&app, 1, 0.32f, YAMD_SIDEBAR_SEARCH);
    ui = yamd_ui_create(1200, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    ctx = yamd_ui_ctx(ui);
    file_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.search_matches, 0);

    /* Type "needle" into the real search field. */
    r = cui_get_rect(ctx, cui_make_id(ctx, "sidebar-search"));
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    cui_input_text(ctx, "needle");
    file_frame_n(&app, ui, 3);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.shell.search_matches, 5);
    YAMD_CHECK_INT(app.shell.search_files, 3);

    /* Case sensitive: three lowercase matches in two files. */
    r = sidebar_check_rect(ui, "Case sensitive");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_frame_n(&app, ui, 2);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.shell.search_matches, 3);
    YAMD_CHECK_INT(app.shell.search_files, 2);

    /* Whole word with case sensitive: "needleman" drops out. */
    r = sidebar_check_rect(ui, "Whole word");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_frame_n(&app, ui, 2);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.shell.search_matches, 2);
    YAMD_CHECK_INT(app.shell.search_files, 2);

    /* Case sensitive off with whole word: "Needle"/"NEEDLE" join, "needleman" stays out. */
    r = sidebar_check_rect(ui, "Case sensitive");
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_frame_n(&app, ui, 2);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.shell.search_matches, 4);
    YAMD_CHECK_INT(app.shell.search_files, 3);

    /* Replace the query with "another": one result in two.md; clicking it
     * opens two.md and moves the caret to the match offset (7). The checkbox
     * clicks moved the focus, so click the field again before editing it. */
    r = cui_get_rect(ctx, cui_make_id(ctx, "sidebar-search"));
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    file_frame(&app, ui);
    file_key(ui, CUI_KEY_BACKSPACE);
    file_frame_n(&app, ui, 2);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.shell.search_matches, 0);
    cui_input_text(ctx, "another");
    file_frame_n(&app, ui, 3);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.shell.search_matches, 1);
    YAMD_CHECK_INT(app.shell.search_files, 1);
    snprintf(label, sizeof label, "%s##m0_0", "prefix another needle end");
    r = cui_get_rect(ctx, cui_make_id(ctx, label) ^ 0x115E0008u);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_frame_n(&app, ui, 4);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 2);
    YAMD_CHECK_STR(yamd_app_title(&app), "two.md - YaMD");
    YAMD_CHECK(strstr(app.doc.path ? app.doc.path : "", "two.md") != NULL);
    YAMD_CHECK_INT((int)app.doc.caret, (int)match_at);
    YAMD_CHECK(yamd_doc_view_scroll_y(&app.shell.view) > 100.0);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* ---- quick open, command line and read-only mode (loops 15–17) ---- */

static void file_chmod_readonly(const char *path, int on) {
#if defined(_WIN32)
    int mode = on ? _S_IREAD : (_S_IREAD | _S_IWRITE);
    YAMD_CHECK(_chmod(path, mode) == 0);
#else
    YAMD_CHECK(chmod(path, on ? 0444 : 0644) == 0);
#endif
}

/* TC-FILE-014: quick open (Ctrl+P). The fuzzy scorer is checked directly
 * (subsequence, case folding, missing letters rejected), then the real modal
 * is driven through the keyboard: Ctrl+P opens it with every Markdown file in
 * the folder, typing narrows the list, Enter opens the selected file in a new
 * tab, Esc closes without opening anything, Down moves the selection, and a
 * click on a result opens that file too. */
static void case_quick_open(void) {
    /* FR-FILE-017 */
    char dir[512], sub[600], alpha[700], notes[700], readme[700], deep[700];
    yamd_app app;
    yamd_ui *ui;
    yamd_shell_command cmd;
    cui_ctx *ctx;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(sub, sizeof sub, "%s/sub", dir);
    file_mkdir(sub);
    snprintf(alpha, sizeof alpha, "%s/alpha.md", dir);
    snprintf(notes, sizeof notes, "%s/notes.md", dir);
    snprintf(readme, sizeof readme, "%s/readme.md", dir);
    snprintf(deep, sizeof deep, "%s/sub/deep.md", dir);
    file_write_text(alpha, "# Alpha\n");
    file_write_text(notes, "# Notes\n");
    file_write_text(readme, "# Readme\n");
    file_write_text(deep, "# Deep\n");

    YAMD_CHECK(yamd_workspace_fuzzy_score("rea", "readme.md") > 0);
    YAMD_CHECK(yamd_workspace_fuzzy_score("REA", "readme.md") > 0);
    YAMD_CHECK(yamd_workspace_fuzzy_score("sub/deep", "sub/deep.md") > 0);
    YAMD_CHECK(yamd_workspace_fuzzy_score("dep", "sub/deep.md") > 0);
    YAMD_CHECK(yamd_workspace_fuzzy_score("xyz", "readme.md") < 0);
    YAMD_CHECK_INT(yamd_workspace_fuzzy_score("", "readme.md"), 0);

    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, alpha), 1);
    ui = yamd_ui_create(1000, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    ctx = yamd_ui_ctx(ui);
    file_frame_n(&app, ui, 3);

    /* Ctrl+P reaches the quick open command through the real accelerator. */
    file_key_mods(ui, CUI_KEY_P, CUI_MOD_PRIMARY);
    cmd = file_frame_cmd(&app, ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_QUICK_OPEN);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    file_frame_n(&app, ui, 4);
    file_release_mods(ui);
    file_settle(&app, ui);
    YAMD_CHECK(app.shell.quick_open_open);
    YAMD_CHECK_INT(app.shell.quick_open_match_count, 4);

    /* Typing narrows the list to readme.md; Enter opens it in a new tab. */
    cui_input_text(ctx, "rea");
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(app.shell.quick_open_query, "rea");
    YAMD_CHECK_INT(app.shell.quick_open_match_count, 1);
    file_key(ui, CUI_KEY_ENTER);
    file_frame_n(&app, ui, 4);
    YAMD_CHECK_FALSE(app.shell.quick_open_open);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 2);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 1);
    YAMD_CHECK_STR(yamd_app_title(&app), "readme.md - YaMD");
    YAMD_CHECK_STR(yamd_file_base_name(app.doc.path), "readme.md");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# Readme\n");

    /* Esc closes the dialog without opening the matched file. */
    file_key_mods(ui, CUI_KEY_P, CUI_MOD_PRIMARY);
    cmd = file_frame_cmd(&app, ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_QUICK_OPEN);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    file_frame_n(&app, ui, 4);
    file_release_mods(ui);
    file_settle(&app, ui);
    YAMD_CHECK(app.shell.quick_open_open);
    YAMD_CHECK_INT(app.shell.quick_open_match_count, 4);
    cui_input_text(ctx, "notes");
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.quick_open_match_count, 1);
    file_key(ui, CUI_KEY_ESCAPE);
    file_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.quick_open_open);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 2);
    YAMD_CHECK_STR(yamd_app_title(&app), "readme.md - YaMD");

    /* Down moves the selection: the empty query lists sub/deep.md first and
     * alpha.md second, so Down + Enter switches to the existing alpha tab. */
    file_key_mods(ui, CUI_KEY_P, CUI_MOD_PRIMARY);
    cmd = file_frame_cmd(&app, ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_QUICK_OPEN);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    file_frame_n(&app, ui, 4);
    file_release_mods(ui);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.shell.quick_open_selected, 0);
    file_key(ui, CUI_KEY_DOWN);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.quick_open_selected, 1);
    file_key(ui, CUI_KEY_ENTER);
    file_frame_n(&app, ui, 4);
    YAMD_CHECK_FALSE(app.shell.quick_open_open);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 2);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 0);
    YAMD_CHECK_STR(yamd_app_title(&app), "alpha.md - YaMD");
    YAMD_CHECK_STR(yamd_file_base_name(app.doc.path), "alpha.md");

    /* A nested path matches too: "sub/deep" opens sub/deep.md in a new tab. */
    file_key_mods(ui, CUI_KEY_P, CUI_MOD_PRIMARY);
    cmd = file_frame_cmd(&app, ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_QUICK_OPEN);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    file_frame_n(&app, ui, 4);
    file_release_mods(ui);
    file_settle(&app, ui);
    cui_input_text(ctx, "sub/deep");
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.quick_open_match_count, 1);
    file_key(ui, CUI_KEY_ENTER);
    file_frame_n(&app, ui, 4);
    YAMD_CHECK_FALSE(app.shell.quick_open_open);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 3);
    YAMD_CHECK_STR(yamd_app_title(&app), "deep.md - YaMD");
    YAMD_CHECK_STR(yamd_file_base_name(app.doc.path), "deep.md");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# Deep\n");

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-FILE-015: command-line startup. An existing path opens its file; a path
 * that does not exist starts a new empty document at that path (saved to it
 * when the user saves). --new starts a fresh untitled document and skips the
 * saved session; --reopen-file reads a named file from disk and ignores a
 * recovery snapshot for it. */
static void case_command_line_start(void) {
    /* FR-FILE-020 */
    char dir[512], cfg[600], rd[700], existing[700], missing[700], re[700], err[256];
    yamd_app app;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    file_write_text(cfg, "{\n  \"auto_save_interval\": 0\n}\n");
    snprintf(existing, sizeof existing, "%s/existing.md", dir);
    snprintf(missing, sizeof missing, "%s/missing.md", dir);
    snprintf(re, sizeof re, "%s/re.md", dir);
    file_write_text(existing, "hello existing\n");
    file_write_text(re, "disk version\n");

    /* An existing path opens its file. */
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, existing), 1);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 0);
    YAMD_CHECK_STR(app.doc.path, existing);
    YAMD_CHECK_STR(yamd_app_title(&app), "existing.md - YaMD");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "hello existing\n");
    YAMD_CHECK_INT(app.doc.modified, 0);
    yamd_app_free(&app); /* writes the session naming existing.md */

    /* With no path the saved session comes back; --new skips it. */
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_STR(app.doc.path, existing);
    yamd_app_free(&app);

    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start_mode(&app, NULL, YAMD_START_NEW), 1);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 0);
    YAMD_CHECK(app.doc.path == NULL);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "");
    YAMD_CHECK_STR(yamd_app_title(&app), "Untitled - YaMD");
    YAMD_CHECK_INT(app.recovered, 0);
    yamd_app_free(&app);

    /* A path that does not exist is a new document at that path: nothing is
     * written until the user saves. */
    YAMD_CHECK_FALSE(file_exists_path(missing));
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, missing), 1);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_STR(app.doc.path, missing);
    YAMD_CHECK_STR(yamd_app_title(&app), "missing.md - YaMD");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "");
    YAMD_CHECK_INT(app.doc.modified, 0);
    YAMD_CHECK_STR(app.message, "");
    YAMD_CHECK_FALSE(file_exists_path(missing));
    YAMD_CHECK(yamd_doc_insert(&app.doc, "fresh content\n", 14));
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SAVE), 1);
    YAMD_CHECK(file_exists_path(missing));
    YAMD_CHECK(file_has_text(missing, "fresh content\n"));
    yamd_app_free(&app);

    /* --reopen-file ignores a recovery snapshot and reads the file on disk. */
    YAMD_CHECK_INT(yamd_recovery_dir_from_config(cfg, rd, sizeof rd), 1);
    {
        yamd_doc draft;
        yamd_doc_init(&draft);
        YAMD_CHECK(yamd_doc_set_text(&draft, "recovered draft\n", 16));
        YAMD_CHECK(yamd_doc_set_path(&draft, re));
        draft.modified = 1;
        YAMD_CHECK_INT(yamd_recovery_write(rd, &draft, 1.0, err, sizeof err), 1);
        yamd_doc_free(&draft);
    }
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, re), 1);
    YAMD_CHECK_INT(app.recovered, 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "recovered draft\n");
    yamd_app_free(&app);
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start_mode(&app, re, YAMD_START_REOPEN), 1);
    YAMD_CHECK_INT(app.recovered, 0);
    YAMD_CHECK_INT(app.doc.modified, 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "disk version\n");
    YAMD_CHECK_STR(yamd_app_title(&app), "re.md - YaMD");
    yamd_app_free(&app);

    yamd_test_temp_cleanup(dir);
}

/* TC-FILE-016: read-only mode. Opening a file that is read-only on disk puts
 * the document in read-only mode: Ctrl+B (and every edit command) does
 * nothing and the menu reports the command unavailable, typing does nothing,
 * the document stays unmodified and the file unchanged; navigation and
 * selection still work. The mode cannot be left while the file is read-only.
 * On a writable document Ctrl+Alt+R turns the mode on (editing is blocked) and
 * off again (typing works). */
static void case_read_only_mode(void) {
    /* FR-FILE-010, FR-WYS-019 */
    char dir[512], ro[700], rw[700];
    yamd_app app;
    yamd_ui *ui;
    yamd_shell_command cmd;
    static const char kRo[] = "# Read only\n\nline two\n";
    static const char kRw[] = "# Writable\n\nbody\n";
    size_t ro_len = strlen(kRo);

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(ro, sizeof ro, "%s/ro.md", dir);
    snprintf(rw, sizeof rw, "%s/rw.md", dir);
    file_write_text(ro, kRo);
    file_write_text(rw, kRw);
    file_chmod_readonly(ro, 1);
    file_chmod_readonly(rw, 0);

    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, ro), 1);
    YAMD_CHECK_INT(app.doc.file_readonly, 1);
    YAMD_CHECK_INT(yamd_doc_readonly(&app.doc), 1);
    YAMD_CHECK_STR(yamd_app_title(&app), "ro.md - YaMD");
    {
        /* Reloading the document passes doc->path back into the open path; the
         * read-only flag must survive that reload. */
        char rerr[128];
        YAMD_CHECK_INT(yamd_file_reload(&app.doc, rerr, sizeof rerr), 1);
        YAMD_CHECK_INT(app.doc.file_readonly, 1);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), kRo);
    }
    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        file_chmod_readonly(ro, 0);
        yamd_test_temp_cleanup(dir);
        return;
    }
    file_frame_n(&app, ui, 3);

    /* Modification commands are unavailable; View toggles stay enabled. */
    YAMD_CHECK_FALSE(yamd_shell_command_enabled(&app.shell, ui, &app.doc, YAMD_CMD_BOLD));
    YAMD_CHECK_FALSE(yamd_shell_command_enabled(&app.shell, ui, &app.doc, YAMD_CMD_HEADING_1));
    YAMD_CHECK_FALSE(yamd_shell_command_enabled(&app.shell, ui, &app.doc, YAMD_CMD_SAVE));
    YAMD_CHECK_FALSE(yamd_shell_command_enabled(&app.shell, ui, &app.doc, YAMD_CMD_SAVE_AS));
    YAMD_CHECK_FALSE(yamd_shell_command_enabled(&app.shell, ui, &app.doc, YAMD_CMD_UNDO));
    YAMD_CHECK(yamd_shell_command_enabled(&app.shell, ui, &app.doc, YAMD_CMD_READ_ONLY));
    YAMD_CHECK(yamd_shell_command_enabled(&app.shell, ui, &app.doc, YAMD_CMD_COPY) ||
               yamd_shell_command_enabled(&app.shell, ui, &app.doc, YAMD_CMD_QUICK_OPEN));

    /* Ctrl+B reaches the command but it refuses to run: no markers, no edit. */
    file_key_mods(ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    cmd = file_frame_cmd(&app, ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_BOLD);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 0);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), kRo);
    YAMD_CHECK_INT(app.doc.modified, 0);
    YAMD_CHECK(strstr(app.message, "Read-only") != NULL);

    /* Typing and editing keys do nothing; navigation and Ctrl+A still work. */
    app.doc.caret = app.doc.anchor = 0;
    yamd_ui_push_text(ui, "X");
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), kRo);
    yamd_ui_push_key(ui, YAMD_UI_KEY_BACKSPACE, 0, 0, 0);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), kRo);
    yamd_ui_push_key(ui, YAMD_UI_KEY_RIGHT, 0, 0, 0);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT((int)app.doc.caret, 1);
    YAMD_CHECK_INT((int)app.doc.anchor, 1);
    yamd_ui_push_key(ui, YAMD_UI_KEY_A, 1, 0, 0);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT((int)app.doc.anchor, 0);
    YAMD_CHECK_INT((int)app.doc.caret, (int)ro_len);
    yamd_ui_push_text(ui, "Y");
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), kRo);
    YAMD_CHECK_INT(app.doc.modified, 0);

    /* Ctrl+Alt+R cannot leave read-only mode while the file itself is not
     * writable; Save refuses and the file is untouched. */
    file_key_mods(ui, CUI_KEY_R, CUI_MOD_PRIMARY | CUI_MOD_ALT);
    cmd = file_frame_cmd(&app, ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_READ_ONLY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 0);
    YAMD_CHECK_INT(yamd_doc_readonly(&app.doc), 1);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SAVE), 0);
    YAMD_CHECK(file_has_text(ro, kRo));

    /* A writable document is editable; Ctrl+Alt+R turns read-only on (typing
     * and Ctrl+B are blocked) and turns it off again (typing works). */
    YAMD_CHECK_INT(yamd_app_open(&app, rw), 1);
    file_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(yamd_doc_readonly(&app.doc), 0);
    YAMD_CHECK(yamd_shell_command_enabled(&app.shell, ui, &app.doc, YAMD_CMD_BOLD));
    file_key_mods(ui, CUI_KEY_R, CUI_MOD_PRIMARY | CUI_MOD_ALT);
    cmd = file_frame_cmd(&app, ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_READ_ONLY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_INT(yamd_doc_readonly(&app.doc), 1);
    YAMD_CHECK_FALSE(yamd_shell_command_enabled(&app.shell, ui, &app.doc, YAMD_CMD_BOLD));
    app.doc.caret = app.doc.anchor = 0;
    yamd_ui_push_text(ui, "Z");
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), kRw);
    YAMD_CHECK_INT(app.doc.modified, 0);
    file_key_mods(ui, CUI_KEY_R, CUI_MOD_PRIMARY | CUI_MOD_ALT);
    cmd = file_frame_cmd(&app, ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_READ_ONLY);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_INT(yamd_doc_readonly(&app.doc), 0);
    YAMD_CHECK(yamd_shell_command_enabled(&app.shell, ui, &app.doc, YAMD_CMD_BOLD));
    yamd_ui_push_text(ui, "Z");
    file_frame_n(&app, ui, 2);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "Z") != NULL);
    YAMD_CHECK_INT(app.doc.modified, 1);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    file_chmod_readonly(ro, 0);
    yamd_test_temp_cleanup(dir);
}

/* TC-FILE-018: Open... and Save As... through the real CUI file picker.
 * Ctrl+O opens the picker in the document's folder, Esc closes it without
 * opening anything; choosing a file in the picker opens it in a new tab.
 * Save As starts with the current file name, saving under a new name writes
 * that file, leaves the original untouched, updates path/title/saved state,
 * and later saves keep writing the new path. */
static void case_open_save_as_dialogs(void) {
    /* FR-FILE-001 */
    char dir[512], a[700], z[700], saved[700];
    yamd_app app;
    yamd_ui *ui;
    cui_ctx *ctx;
    yamd_shell_command cmd;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(a, sizeof a, "%s/a.md", dir);
    snprintf(z, sizeof z, "%s/z.md", dir);
    snprintf(saved, sizeof saved, "%s/saved.md", dir);
    file_write_text(a, "# A\n\nalpha\n");
    file_write_text(z, "# Z\n\nzeta\n");

    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    ui = yamd_ui_create(1000, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    ctx = yamd_ui_ctx(ui);
    file_frame_n(&app, ui, 3);

    /* Ctrl+O opens the picker; Esc closes it and opens nothing. */
    file_key_mods(ui, CUI_KEY_O, CUI_MOD_PRIMARY);
    cmd = file_frame_cmd(&app, ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_OPEN);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    file_frame_n(&app, ui, 4);
    file_release_mods(ui);
    YAMD_CHECK(app.shell.open_picker_open);
    YAMD_CHECK_STR(app.shell.open_picker_start, dir);
    file_key(ui, CUI_KEY_ESCAPE);
    file_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.open_picker_open);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_STR(yamd_app_title(&app), "a.md - YaMD");

    /* Choose z.md (the second row: a.md first, z.md second) and press Enter. */
    file_key_mods(ui, CUI_KEY_O, CUI_MOD_PRIMARY);
    cmd = file_frame_cmd(&app, ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_OPEN);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    file_frame_n(&app, ui, 4);
    file_release_mods(ui);
    YAMD_CHECK(app.shell.open_picker_open);
    file_click_at(&app, ui, 600.0f, 260.0f);
    file_key(ui, CUI_KEY_ENTER);
    file_frame_n(&app, ui, 4);
    YAMD_CHECK_FALSE(app.shell.open_picker_open);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 2);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 1);
    YAMD_CHECK_STR(yamd_app_title(&app), "z.md - YaMD");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# Z\n\nzeta\n");
    YAMD_CHECK_STR(yamd_file_base_name(app.doc.path), "z.md");

    /* Ctrl+Shift+S opens Save As with the current name and folder. */
    yamd_doc_to_end(&app.doc);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "MORE", 4));
    file_frame_n(&app, ui, 1);
    file_key_mods(ui, CUI_KEY_S, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    cmd = file_frame_cmd(&app, ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_SAVE_AS);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    file_frame_n(&app, ui, 4);
    file_release_mods(ui);
    YAMD_CHECK(app.shell.save_as_picker_open);
    YAMD_CHECK_STR(app.shell.save_as_picker_start, dir);
    YAMD_CHECK_STR(app.shell.save_as_picker_name, "z.md");

    /* Focus the name field, replace the name with saved.md and submit. The new
     * file gets the edited text; the original z.md is untouched; the document
     * now names saved.md and is no longer modified. */
    file_click_at(&app, ui, 300.0f, 581.0f);
    file_frame_n(&app, ui, 2);
    file_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    file_frame(&app, ui);
    file_release_mods(ui);
    cui_input_text(ctx, "saved.md");
    file_frame_n(&app, ui, 2);
    file_key(ui, CUI_KEY_ENTER);
    file_frame_n(&app, ui, 4);
    YAMD_CHECK_FALSE(app.shell.save_as_picker_open);
    YAMD_CHECK_FALSE(app.shell.save_as_pending != 0);
    YAMD_CHECK(file_exists_path(saved));
    YAMD_CHECK(file_has_text(saved, "# Z\n\nzeta\nMORE"));
    YAMD_CHECK(file_has_text(z, "# Z\n\nzeta\n"));
    YAMD_CHECK_STR(yamd_app_title(&app), "saved.md - YaMD");
    YAMD_CHECK_STR(yamd_file_base_name(app.doc.path), "saved.md");
    YAMD_CHECK_INT(app.doc.modified, 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# Z\n\nzeta\nMORE");
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 2);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 1);

    /* A later save keeps writing the new path, not the original file. */
    yamd_doc_to_end(&app.doc);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "!", 1));
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SAVE), 1);
    YAMD_CHECK(file_has_text(saved, "# Z\n\nzeta\nMORE!"));
    YAMD_CHECK(file_has_text(z, "# Z\n\nzeta\n"));

    /* Esc cancels a second Save As without changing path or files. */
    file_key_mods(ui, CUI_KEY_S, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    cmd = file_frame_cmd(&app, ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_SAVE_AS);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    file_frame_n(&app, ui, 4);
    file_release_mods(ui);
    YAMD_CHECK(app.shell.save_as_picker_open);
    file_key(ui, CUI_KEY_ESCAPE);
    file_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.save_as_picker_open);
    YAMD_CHECK_STR(yamd_file_base_name(app.doc.path), "saved.md");
    YAMD_CHECK(file_has_text(saved, "# Z\n\nzeta\nMORE!"));

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-FILE-019: Reopen closed tab (Ctrl+Shift+T). Closing a tab remembers its
 * path; the shortcut reopens the most recent one first (LIFO), both for clean
 * tabs and tabs whose unsaved edits were discarded; closing the last tab
 * still keeps its path for reopening; with nothing closed it reports why. */
static void case_reopen_closed_tab(void) {
    char dir[512], a[700], b[700], c[700];
    yamd_app app;
    yamd_ui *ui;
    yamd_shell_command cmd;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(a, sizeof a, "%s/a.md", dir);
    snprintf(b, sizeof b, "%s/b.md", dir);
    snprintf(c, sizeof c, "%s/c.md", dir);
    file_write_text(a, "# A\n");
    file_write_text(b, "# B\n");
    file_write_text(c, "# C\n");

    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    ui = yamd_ui_create(1000, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    file_frame_n(&app, ui, 3);

    /* Nothing closed yet: the command refuses with a reason. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_REOPEN_CLOSED), 0);
    YAMD_CHECK(strstr(app.message, "closed") != NULL);

    /* Open b, close it cleanly, then Ctrl+Shift+T brings it back active. */
    YAMD_CHECK_INT(yamd_app_open(&app, b), 1);
    file_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 2);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 1);
    YAMD_CHECK_INT(yamd_app_request_close_tab(&app, 1), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 0);
    file_key_mods(ui, CUI_KEY_T, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    cmd = file_frame_cmd(&app, ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_REOPEN_CLOSED);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    file_frame_n(&app, ui, 3);
    file_release_mods(ui);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 2);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 1);
    YAMD_CHECK_STR(yamd_app_title(&app), "b.md - YaMD");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# B\n");
    YAMD_CHECK_INT((int)app.closed_count, 0);

    /* Dirty tab discarded on close: reopening loads the disk version. */
    YAMD_CHECK_INT(yamd_app_open(&app, c), 1);
    file_frame_n(&app, ui, 3);
    yamd_doc_to_end(&app.doc);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "EDIT", 4));
    file_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(yamd_app_request_close_tab(&app, 2), 0);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK(app.shell.close_prompt_open);
    file_conflict_choose(&app, ui, 1); /* Don't Save */
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.close_prompt_open);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 2);
    YAMD_CHECK(file_has_text(c, "# C\n"));
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_REOPEN_CLOSED), 1);
    file_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 3);
    YAMD_CHECK_STR(yamd_app_title(&app), "c.md - YaMD");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# C\n");
    YAMD_CHECK_INT(app.doc.modified, 0);

    /* LIFO: close c then b (clean); reopen returns b, then c. */
    YAMD_CHECK_INT(yamd_app_request_close_tab(&app, 2), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 1);
    YAMD_CHECK_STR(yamd_app_title(&app), "b.md - YaMD");
    YAMD_CHECK_INT(yamd_app_request_close_tab(&app, 1), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 0);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_REOPEN_CLOSED), 1);
    file_frame_n(&app, ui, 3);
    YAMD_CHECK_STR(yamd_app_title(&app), "b.md - YaMD");
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_REOPEN_CLOSED), 1);
    file_frame_n(&app, ui, 3);
    YAMD_CHECK_STR(yamd_app_title(&app), "c.md - YaMD");

    /* Closing the last tab (a) leaves a fresh untitled tab but still remembers
     * a.md for reopening. */
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 2);
    {
        /* Close c and b first to reach the single a tab. */
        YAMD_CHECK_INT(yamd_app_request_close_tab(&app, 2), 1);
        file_frame_n(&app, ui, 2);
        YAMD_CHECK_INT(yamd_app_request_close_tab(&app, 1), 1);
        file_frame_n(&app, ui, 2);
    }
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_STR(yamd_app_title(&app), "a.md - YaMD");
    {
        int before = app.closed_count;
        YAMD_CHECK_INT(yamd_app_request_close_tab(&app, 0), 1);
        file_frame_n(&app, ui, 2);
        YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
        YAMD_CHECK_STR(yamd_app_title(&app), "Untitled - YaMD");
        YAMD_CHECK_INT(app.doc.path == NULL, 1);
        YAMD_CHECK_INT(app.closed_count, before + 1);
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_REOPEN_CLOSED), 1);
        file_frame_n(&app, ui, 3);
        YAMD_CHECK_STR(yamd_app_title(&app), "a.md - YaMD");
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# A\n");
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

typedef struct file_spawn_probe {
    int calls;
    int fail;
} file_spawn_probe;

static int file_fake_spawn(void *user, const char *path, char *err, size_t err_cap) {
    file_spawn_probe *p = (file_spawn_probe *)user;
    (void)path;
    p->calls++;
    if (p->fail) {
        snprintf(err, err_cap, "cannot start a window for test");
        return 0;
    }
    return 1;
}

/* TC-FILE-020: New window (Ctrl+Shift+N, FR-FILE-016). The command asks the
 * launcher for another process and reports failure; the current window is
 * untouched. The child window (--new-window) starts fresh and leaves the first
 * window's session file alone. */
static void case_new_window(void) {
    /* FR-FILE-016 */
    char dir[512], a[700], cfg[700], sesspath[800];
    yamd_app app, win;
    yamd_ui *ui, *wui;
    yamd_shell_command cmd;
    const yamd_cmd_entry *entry;
    file_spawn_probe probe;
    size_t before_len = 0, after_len = 0;
    char *before, *after;

    entry = yamd_cmd_find(YAMD_CMD_NEW_WINDOW);
    YAMD_CHECK(entry != NULL);
    if (entry) {
        YAMD_CHECK_STR(entry->label, "New window");
        YAMD_CHECK_STR(entry->shortcut, "Ctrl+Shift+N");
        YAMD_CHECK_INT(entry->menu, YAMD_CMD_MENU_FILE);
        YAMD_CHECK(entry->avail == YAMD_CMD_AVAIL_ALWAYS);
    }
    YAMD_CHECK_INT(yamd_cmd_modifies(YAMD_CMD_NEW_WINDOW), 0);

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    YAMD_CHECK_INT(yamd_session_path_from_config(cfg, sesspath, sizeof sesspath), 1);
    snprintf(a, sizeof a, "%s/a.md", dir);
    file_write_text(a, "# A\n");

    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    /* The first window owns the session; write it so the new window's exit
     * could be seen clobbering it. */
    YAMD_CHECK_INT(yamd_app_save_session(&app), 1);
    ui = yamd_ui_create(1000, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    memset(&probe, 0, sizeof probe);
    yamd_app_set_window_spawner(&app, file_fake_spawn, &probe);
    file_frame_n(&app, ui, 3);

    /* Ctrl+Shift+N asks for a new window: the launcher runs once, the current
     * window and document stay as they were. */
    file_key_mods(ui, CUI_KEY_N, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    cmd = file_frame_cmd(&app, ui);
    file_release_mods(ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_NEW_WINDOW);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    YAMD_CHECK_INT(probe.calls, 1);
    YAMD_CHECK_STR(app.message, "Opened a new window");
    YAMD_CHECK_STR(yamd_app_title(&app), "a.md - YaMD");
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# A\n");

    /* A launcher failure is reported and changes nothing. */
    probe.fail = 1;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_NEW_WINDOW), 0);
    YAMD_CHECK_INT(probe.calls, 2);
    YAMD_CHECK(strstr(app.message, "cannot start a window") != NULL);
    YAMD_CHECK_STR(yamd_app_title(&app), "a.md - YaMD");

    /* New window is not an edit command: read-only mode still allows it. */
    app.doc.readonly_user = 1;
    YAMD_CHECK(yamd_shell_command_enabled(&app.shell, ui, &app.doc, YAMD_CMD_NEW_WINDOW));
    app.doc.readonly_user = 0;

    /* The child window (--new-window) starts fresh: it does not restore the
     * session and its exit leaves the first window's session file alone. */
    before = read_all_bytes(sesspath, &before_len);
    YAMD_CHECK(before != NULL && before_len > 0);
    yamd_app_init(&win);
    do { char *dst_p = win.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof win.settings_path) mn = sizeof win.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start_mode(&win, NULL, YAMD_START_WINDOW), 1);
    YAMD_CHECK_STR(yamd_app_title(&win), "Untitled - YaMD");
    YAMD_CHECK_INT(yamd_app_tab_count(&win), 1);
    YAMD_CHECK_INT(win.doc.path == NULL, 1);
    YAMD_CHECK_STR(yamd_doc_text(&win.doc), "");
    YAMD_CHECK_STR(win.session_path, "");
    wui = yamd_ui_create(1000, 700, 1.0f);
    YAMD_CHECK(wui != NULL);
    if (wui) file_frame_n(&win, wui, 3);
    yamd_app_free(&win);
    if (wui) yamd_ui_destroy(wui);
    after = read_all_bytes(sesspath, &after_len);
    YAMD_CHECK(after != NULL);
    YAMD_CHECK_INT(after_len, before_len);
    if (after && before && after_len == before_len)
        YAMD_CHECK_MEM(after, before, before_len);
    free(after);
    free(before);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

typedef struct file_launch_probe {
    int spawn_calls;
    char spawn_path[1024];
    int reveal_calls;
    char reveal_path[1024];
    int fail;
} file_launch_probe;

static int file_fake_spawn_path(void *user, const char *path, char *err, size_t err_cap) {
    file_launch_probe *p = (file_launch_probe *)user;
    p->spawn_calls++;
    do { char *dst_p = p->spawn_path; size_t mn = strlen(path ? path : ""); if (mn >= sizeof p->spawn_path) mn = sizeof p->spawn_path - 1; memcpy(dst_p, path ? path : "", mn); dst_p[mn] = '\0'; } while (0);
    if (p->fail) {
        snprintf(err, err_cap, "cannot start a window for test");
        return 0;
    }
    return 1;
}

static int file_fake_reveal(void *user, const char *path, char *err, size_t err_cap) {
    file_launch_probe *p = (file_launch_probe *)user;
    p->reveal_calls++;
    do { char *dst_p = p->reveal_path; size_t mn = strlen(path ? path : ""); if (mn >= sizeof p->reveal_path) mn = sizeof p->reveal_path - 1; memcpy(dst_p, path ? path : "", mn); dst_p[mn] = '\0'; } while (0);
    if (p->fail) {
        snprintf(err, err_cap, "cannot open the file manager for test");
        return 0;
    }
    return 1;
}

/* TC-FILE-021: file tree operations (FR-FILE-012). The service creates files
 * and folders, renames, duplicates files and folders, moves to the trash,
 * removes and rejects invalid names and overwrites. The app records the last
 * operation for undo, keeps open documents' paths in step with a rename, hands
 * copy path / reveal / open in new window to the clipboard and launchers, and
 * the real panel buttons and Actions menu drive New file and Undo. */
static void case_file_tree_operations(void) {
    /* FR-FILE-012 */
    char dir[512], cfg[700], a[700], notes[700], renamed[700], copy[700];
    char sub[700], subcopy[700], nested[800], out[800], err[256];
    yamd_app app, win;
    yamd_ui *ui;
    cui_ctx *ctx;
    cui_rect r;
    file_launch_probe probe;
    int i;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(a, sizeof a, "%s/a.md", dir);
    file_write_text(a, "# A\n");
    snprintf(sub, sizeof sub, "%s/sub", dir);
    file_mkdir(sub);
    snprintf(nested, sizeof nested, "%s/sub/inner.md", dir);
    file_write_text(nested, "# Inner\n");

    /* ---- service: create, validate, rename, duplicate, trash, remove ---- */
    {
        char work[600], f[700], g[700], h[700], trash[700];
        snprintf(work, sizeof work, "%s/svc", dir);
        file_mkdir(work);
        snprintf(trash, sizeof trash, "%s/trash", work);
        YAMD_CHECK_INT(yamd_fileop_new_file(work, "one.md", f, sizeof f, err, sizeof err), 1);
        YAMD_CHECK(file_exists_path(f));
        YAMD_CHECK_INT(yamd_fileop_new_file(work, "one.md", g, sizeof g, err, sizeof err), 0);
        YAMD_CHECK(strstr(err, "already exists") != NULL);
        YAMD_CHECK_INT(yamd_fileop_new_file(work, "a/b.md", g, sizeof g, err, sizeof err), 0);
        YAMD_CHECK(strstr(err, "invalid name") != NULL);
        YAMD_CHECK_INT(yamd_fileop_new_file(work, "..", g, sizeof g, err, sizeof err), 0);
        YAMD_CHECK(strstr(err, "invalid name") != NULL);
        YAMD_CHECK_INT(yamd_fileop_new_file("", "x.md", g, sizeof g, err, sizeof err), 0);
        YAMD_CHECK_INT(yamd_fileop_new_folder(work, "sub", h, sizeof h, err, sizeof err), 1);
        YAMD_CHECK(path_exists_dir(h));
        YAMD_CHECK_INT(yamd_fileop_new_folder(work, "sub", g, sizeof g, err, sizeof err), 0);

        file_write_text(f, "hello\n");
        YAMD_CHECK_INT(yamd_fileop_rename(f, "renamed.md", g, sizeof g, err, sizeof err), 1);
        YAMD_CHECK_FALSE(file_exists_path(f));
        YAMD_CHECK(file_has_text(g, "hello\n"));
        YAMD_CHECK_INT(yamd_fileop_new_file(work, "other.md", f, sizeof f, err, sizeof err), 1);
        YAMD_CHECK_INT(yamd_fileop_rename(g, "other.md", h, sizeof h, err, sizeof err), 0);
        YAMD_CHECK(strstr(err, "already exists") != NULL);
        YAMD_CHECK(file_has_text(g, "hello\n"));

        YAMD_CHECK_INT(yamd_fileop_duplicate(g, f, sizeof f, err, sizeof err), 1);
        YAMD_CHECK_STR(yamd_file_base_name(f), "renamed (copy).md");
        YAMD_CHECK(file_has_text(f, "hello\n"));
        YAMD_CHECK_INT(yamd_fileop_duplicate(g, h, sizeof h, err, sizeof err), 1);
        YAMD_CHECK_STR(yamd_file_base_name(h), "renamed (copy 2).md");

        snprintf(nested, sizeof nested, "%s/sub/inner.md", work);
        file_write_text(nested, "# Inner\n");
        YAMD_CHECK_INT(yamd_fileop_duplicate(work, out, sizeof out, err, sizeof err), 1);
        YAMD_CHECK_STR(yamd_file_base_name(out), "svc (copy)");
        YAMD_CHECK(path_exists_dir(out));
        snprintf(subcopy, sizeof subcopy, "%s/svc (copy)/sub/inner.md", dir);
        YAMD_CHECK(file_has_text(subcopy, "# Inner\n"));
        YAMD_CHECK_INT(yamd_fileop_remove(out, err, sizeof err), 1);
        YAMD_CHECK_FALSE(path_exists_dir(out));

        /* Trash: name collision gets a numbered entry; move back restores. */
        YAMD_CHECK_INT(yamd_fileop_trash(g, trash, out, sizeof out, err, sizeof err), 1);
        YAMD_CHECK_FALSE(file_exists_path(g));
        YAMD_CHECK(file_has_text(out, "hello\n"));
        YAMD_CHECK_STR(yamd_file_base_name(out), "renamed.md");
        YAMD_CHECK_INT(yamd_fileop_new_file(work, "renamed.md", g, sizeof g, err, sizeof err), 1);
        YAMD_CHECK_INT(yamd_fileop_trash(g, trash, out, sizeof out, err, sizeof err), 1);
        YAMD_CHECK_STR(yamd_file_base_name(out), "renamed.md.2");
        YAMD_CHECK_INT(yamd_fileop_move(out, g, err, sizeof err), 1);
        YAMD_CHECK(file_exists_path(g));
        /* Folder removal is recursive. */
        snprintf(subcopy, sizeof subcopy, "%s/sub", work);
        YAMD_CHECK_INT(yamd_fileop_remove(subcopy, err, sizeof err), 1);
        YAMD_CHECK_FALSE(path_exists_dir(subcopy));
        YAMD_CHECK_FALSE(file_exists_path(nested));

#if defined(_WIN32)
        /* Cross-volume move (trash lives under %APPDATA% while the document
         * folder may be on another drive): files use the OS copy fallback,
         * folders use the recursive copy + remove fallback. */
        {
            char other_root[8], other_dir[300], moved_file[700], moved_dir[700];
            char srcf[700], srcfolder[700], srcinner[800], inner[800];
            char drive = toupper((unsigned char)dir[0]) == 'D' ? 'C' : 'D';
            snprintf(other_root, sizeof other_root, "%c:\\", drive);
            if (GetDriveTypeA(other_root) != DRIVE_NO_ROOT_DIR) {
                snprintf(other_dir, sizeof other_dir, "%c:\\yamd-cross-%u",
                         drive, (unsigned)_getpid());
                if (_mkdir(other_dir) == 0) {
                    snprintf(srcf, sizeof srcf, "%s/cross.txt", dir);
                    file_write_text(srcf, "cross\n");
                    snprintf(srcfolder, sizeof srcfolder, "%s/crossdir", dir);
                    file_mkdir(srcfolder);
                    snprintf(srcinner, sizeof srcinner, "%s/inner.txt", srcfolder);
                    file_write_text(srcinner, "inner\n");
                    snprintf(moved_file, sizeof moved_file, "%s/cross.txt", other_dir);
                    snprintf(moved_dir, sizeof moved_dir, "%s/crossdir", other_dir);
                    YAMD_CHECK_INT(yamd_fileop_move(srcf, moved_file, err, sizeof err), 1);
                    YAMD_CHECK_FALSE(file_exists_path(srcf));
                    YAMD_CHECK(file_has_text(moved_file, "cross\n"));
                    YAMD_CHECK_INT(yamd_fileop_move(srcfolder, moved_dir, err, sizeof err), 1);
                    YAMD_CHECK_FALSE(path_exists_dir(srcfolder));
                    snprintf(inner, sizeof inner, "%s/inner.txt", moved_dir);
                    YAMD_CHECK(file_has_text(inner, "inner\n"));
                    (void)yamd_fileop_remove(moved_dir, NULL, 0);
                    (void)yamd_fileop_remove(moved_file, NULL, 0);
                    _rmdir(other_dir);
                }
            }
        }
#endif

        YAMD_CHECK_INT(yamd_fileop_trash_dir_from_config("/x/y/config.jsonc", out, sizeof out), 1);
        YAMD_CHECK_STR(out, "/x/y/trash");
        YAMD_CHECK_INT(yamd_fileop_trash_dir_from_config("config.jsonc", out, sizeof out), 1);
        YAMD_CHECK_STR(out, "./trash");
    }

    /* ---- app + real panel ---- */
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    YAMD_CHECK(app.trash_dir[0] != '\0');
    ui = yamd_ui_create(1200, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    ctx = yamd_ui_ctx(ui);
    yamd_app_set_sidebar(&app, 1, 0.32f, YAMD_SIDEBAR_TREE);
    file_frame_n(&app, ui, 4);
    YAMD_CHECK_STR(app.workspace.root, dir);
    {
        char want[800];
        YAMD_CHECK_INT(yamd_fileop_trash_dir_from_config(cfg, want, sizeof want), 1);
        YAMD_CHECK_STR(app.trash_dir, want);
    }

    /* Real "New file" button + name prompt: create notes.md in the root. */
    r = cui_get_rect(ctx, cui_make_id(ctx, "New file"));
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK(app.shell.fs_prompt_open);
    YAMD_CHECK_STR(app.shell.fs_prompt_title, "New file");
    file_frame_n(&app, ui, 1);
    cui_input_text(ctx, "notes.md");
    file_frame_n(&app, ui, 1);
    file_key(ui, CUI_KEY_ENTER);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.fs_prompt_open);
    snprintf(notes, sizeof notes, "%s/notes.md", dir);
    YAMD_CHECK(file_exists_path(notes));
    YAMD_CHECK_STR(app.message, "Created notes.md");
    yamd_app_flush_tasks(&app);
    YAMD_CHECK(ws_index(&app.workspace, "notes.md") >= 0);
    YAMD_CHECK_INT(app.fs_undo.valid, 1);

    /* Real Actions menu -> "Undo last file operation" removes the new file. */
    r = cui_get_rect(ctx, cui_make_id(ctx, "Actions"));
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_frame_n(&app, ui, 1);
    for (i = 0; i < 7; i++) {
        file_key(ui, CUI_KEY_DOWN);
        file_frame(&app, ui);
    }
    file_key(ui, CUI_KEY_ENTER);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(file_exists_path(notes));
    YAMD_CHECK(strstr(app.message, "Undid") != NULL);
    YAMD_CHECK_INT(app.fs_undo.valid, 0);
    yamd_app_flush_tasks(&app);
    YAMD_CHECK_INT(ws_index(&app.workspace, "notes.md"), -1);

    /* Esc closes the name prompt without creating anything. */
    r = cui_get_rect(ctx, cui_make_id(ctx, "New file"));
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK(app.shell.fs_prompt_open);
    file_key(ui, CUI_KEY_ESCAPE);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.fs_prompt_open);
    YAMD_CHECK_INT(app.fs_undo.valid, 0);
    YAMD_CHECK_FALSE(file_exists_path(notes));

    /* New folder + undo through the app API. */
    YAMD_CHECK_INT(yamd_app_fs_operation(&app, YAMD_FSOP_NEW_FOLDER, dir, "docs"), 1);
    snprintf(sub, sizeof sub, "%s/docs", dir);
    YAMD_CHECK(path_exists_dir(sub));
    YAMD_CHECK_STR(app.message, "Created docs");
    YAMD_CHECK_INT(yamd_app_fs_undo(&app), 1);
    YAMD_CHECK_FALSE(path_exists_dir(sub));
    YAMD_CHECK_INT(yamd_app_fs_undo(&app), 0);
    YAMD_CHECK(strstr(app.message, "nothing") != NULL);

    /* Rename the open document: its path and title follow, Save writes the new
     * name, undo moves it back. */
    snprintf(notes, sizeof notes, "%s/a.md", dir);
    yamd_doc_to_end(&app.doc);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "EDIT", 4));
    file_frame_n(&app, ui, 1);
    YAMD_CHECK_INT(yamd_app_fs_operation(&app, YAMD_FSOP_RENAME, notes, "renamed.md"), 1);
    snprintf(renamed, sizeof renamed, "%s/renamed.md", dir);
    YAMD_CHECK_FALSE(file_exists_path(notes));
    YAMD_CHECK_STR(yamd_app_title(&app), "renamed.md * - YaMD");
    YAMD_CHECK_STR(app.doc.path, renamed);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SAVE), 1);
    YAMD_CHECK(file_has_text(renamed, "# A\nEDIT"));
    YAMD_CHECK_INT(yamd_app_fs_undo(&app), 1);
    YAMD_CHECK(file_exists_path(notes));
    YAMD_CHECK_FALSE(file_exists_path(renamed));
    YAMD_CHECK_STR(app.doc.path, notes);
    YAMD_CHECK_STR(yamd_app_title(&app), "a.md - YaMD");

    /* Duplicate and undo. */
    YAMD_CHECK_INT(yamd_app_fs_operation(&app, YAMD_FSOP_DUPLICATE, notes, NULL), 1);
    snprintf(copy, sizeof copy, "%s/a (copy).md", dir);
    YAMD_CHECK(file_exists_path(copy));
    YAMD_CHECK_STR(app.message, "Duplicated as a (copy).md");
    YAMD_CHECK_INT(yamd_app_fs_undo(&app), 1);
    YAMD_CHECK_FALSE(file_exists_path(copy));

    /* Trash and undo: the file moves under the config's trash folder. */
    YAMD_CHECK_INT(yamd_app_fs_operation(&app, YAMD_FSOP_TRASH, notes, NULL), 1);
    YAMD_CHECK_FALSE(file_exists_path(notes));
    YAMD_CHECK_STR(app.message, "Moved to Trash");
    {
        char want[800], trashed[900];
        YAMD_CHECK_INT(yamd_fileop_trash_dir_from_config(cfg, want, sizeof want), 1);
        snprintf(trashed, sizeof trashed, "%s/a.md", want);
        YAMD_CHECK(file_exists_path(trashed));
    }
    YAMD_CHECK_INT(yamd_app_fs_undo(&app), 1);
    YAMD_CHECK(file_exists_path(notes));

    /* Copy path to the clipboard (fallback to the active document). */
    YAMD_CHECK_INT(yamd_app_fs_operation(&app, YAMD_FSOP_COPY_PATH, NULL, NULL), 1);
    YAMD_CHECK_STR(app.message, "Copied path");
    YAMD_CHECK_STR(yamd_ui_clipboard(ui), notes);

    /* Reveal and Open in new window go to the launchers with the entry. */
    memset(&probe, 0, sizeof probe);
    yamd_app_set_reveal_launcher(&app, file_fake_reveal, &probe);
    yamd_app_set_window_spawner(&app, file_fake_spawn_path, &probe);
    YAMD_CHECK_INT(yamd_app_fs_operation(&app, YAMD_FSOP_REVEAL, notes, NULL), 1);
    YAMD_CHECK_STR(app.message, "Opened in the file manager");
    YAMD_CHECK_INT(probe.reveal_calls, 1);
    YAMD_CHECK_STR(probe.reveal_path, notes);
    YAMD_CHECK_INT(yamd_app_fs_operation(&app, YAMD_FSOP_NEW_WINDOW, notes, NULL), 1);
    YAMD_CHECK_INT(probe.spawn_calls, 1);
    YAMD_CHECK_STR(probe.spawn_path, notes);
    probe.fail = 1;
    YAMD_CHECK_INT(yamd_app_fs_operation(&app, YAMD_FSOP_REVEAL, notes, NULL), 0);
    YAMD_CHECK(strstr(app.message, "cannot open the file manager") != NULL);
    YAMD_CHECK_INT(yamd_app_fs_operation(&app, YAMD_FSOP_NEW_WINDOW, notes, NULL), 0);
    YAMD_CHECK(strstr(app.message, "cannot start a window") != NULL);

    /* A child window started with a file opens that file and stays off the
     * shared session file. */
    yamd_app_init(&win);
    do { char *dst_p = win.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof win.settings_path) mn = sizeof win.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start_mode(&win, notes, YAMD_START_WINDOW), 1);
    YAMD_CHECK_STR(yamd_app_title(&win), "a.md - YaMD");
    YAMD_CHECK_STR(yamd_doc_text(&win.doc), "# A\nEDIT");
    YAMD_CHECK_STR(win.session_path, "");
    yamd_app_free(&win);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* A control inside a CUI file picker: its id sits under the picker id scope
 * and the modal layer's id (CUI's dialog id from the title). */
static cui_rect picker_rect(yamd_ui *ui, const char *picker, const char *title,
                            const char *id_str, unsigned xor_mask) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id(ctx, picker);
    cui_push_id_int(ctx, (int)(cui_make_id(ctx, title) ^ 0xD1A106u));
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str) ^ (cui_id)xor_mask);
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

/* TC-FILE-022: file picker extras. Open shows an "All files" toggle beside
 * the Markdown filter: checking it lists non-Markdown files so note.txt can
 * be opened. Save As refuses to overwrite an existing file on the first press
 * (the button turns into Replace and the target is untouched); pressing
 * Replace writes it and moves the document there; Esc cancels an armed
 * overwrite without writing. */
static void case_file_dialog_extras(void) {
    char dir[512], a[700], b[700], note[700];
    yamd_app app;
    yamd_ui *ui;
    cui_ctx *ctx;
    cui_rect r;
    yamd_shell_command cmd;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(a, sizeof a, "%s/a.md", dir);
    snprintf(b, sizeof b, "%s/b.md", dir);
    snprintf(note, sizeof note, "%s/note.txt", dir);
    file_write_text(a, "# A\n");
    file_write_text(b, "OLD\n");
    file_write_text(note, "plain\n");

    /* ---- All files toggle in Open ---- */
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    ui = yamd_ui_create(1000, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    ctx = yamd_ui_ctx(ui);
    file_frame_n(&app, ui, 3);
    file_key_mods(ui, CUI_KEY_O, CUI_MOD_PRIMARY);
    cmd = file_frame_cmd(&app, ui);
    file_release_mods(ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_OPEN);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    file_frame_n(&app, ui, 4);
    YAMD_CHECK(app.shell.open_picker_open);
    r = picker_rect(ui, "open-file-picker", "Open", "All files", 0xC0EC0001u);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK(app.shell.open_picker_open);
    /* All files listed: a.md, b.md, note.txt; the third row opens note.txt. */
    file_click_at(&app, ui, 600.0f, 290.0f);
    file_key(ui, CUI_KEY_ENTER);
    file_frame_n(&app, ui, 4);
    YAMD_CHECK_FALSE(app.shell.open_picker_open);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 2);
    YAMD_CHECK_STR(yamd_app_title(&app), "note.txt - YaMD");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "plain\n");
    yamd_app_free(&app);
    yamd_ui_destroy(ui);

    /* ---- Save As overwrite confirmation ---- */
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    ui = yamd_ui_create(1000, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    ctx = yamd_ui_ctx(ui);
    file_frame_n(&app, ui, 3);
    yamd_doc_to_end(&app.doc);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "NEW", 3));
    file_frame_n(&app, ui, 1);
    YAMD_CHECK_STR(yamd_app_title(&app), "a.md * - YaMD");

    file_key_mods(ui, CUI_KEY_S, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    cmd = file_frame_cmd(&app, ui);
    file_release_mods(ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_SAVE_AS);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    file_frame_n(&app, ui, 4);
    YAMD_CHECK(app.shell.save_as_picker_open);
    /* Replace the suggested name with the existing b.md and submit. */
    r = picker_rect(ui, "save-as-picker", "Save As", "name", 0);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_frame_n(&app, ui, 1);
    file_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    file_frame(&app, ui);
    file_release_mods(ui);
    cui_input_text(ctx, "b.md");
    file_frame_n(&app, ui, 2);
    file_key(ui, CUI_KEY_ENTER);
    file_frame_n(&app, ui, 3);
    /* First press only arms the overwrite: nothing written, dialog stays. */
    YAMD_CHECK(app.shell.save_as_picker_open);
    YAMD_CHECK(file_has_text(b, "OLD\n"));
    YAMD_CHECK(file_has_text(a, "# A\n"));
    YAMD_CHECK_STR(yamd_file_base_name(app.doc.path), "a.md");
    r = picker_rect(ui, "save-as-picker", "Save As", "Replace", 0);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_frame_n(&app, ui, 4);
    YAMD_CHECK_FALSE(app.shell.save_as_picker_open);
    YAMD_CHECK(file_has_text(b, "# A\nNEW"));
    YAMD_CHECK(file_has_text(a, "# A\n"));
    YAMD_CHECK_STR(yamd_file_base_name(app.doc.path), "b.md");
    YAMD_CHECK_STR(yamd_app_title(&app), "b.md - YaMD");
    YAMD_CHECK_INT(app.doc.modified, 0);

    /* Reopen Save As (defaults to the existing b.md), submit: armed; Esc
     * cancels and leaves b.md alone. */
    file_key_mods(ui, CUI_KEY_S, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    cmd = file_frame_cmd(&app, ui);
    file_release_mods(ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_SAVE_AS);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    file_frame_n(&app, ui, 4);
    YAMD_CHECK(app.shell.save_as_picker_open);
    r = picker_rect(ui, "save-as-picker", "Save As", "name", 0);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_frame_n(&app, ui, 1);
    file_key(ui, CUI_KEY_ENTER);
    file_frame_n(&app, ui, 3);
    YAMD_CHECK(app.shell.save_as_picker_open);
    YAMD_CHECK(picker_rect(ui, "save-as-picker", "Save As", "Replace", 0).w > 0.0f);
    /* The first Esc leaves the focused name field, the second closes the
     * dialog without writing. */
    file_key(ui, CUI_KEY_ESCAPE);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK(app.shell.save_as_picker_open);
    file_key(ui, CUI_KEY_ESCAPE);
    file_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.save_as_picker_open);
    YAMD_CHECK(file_has_text(b, "# A\nNEW"));

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-FILE-023: New (Ctrl+N) and New tab (Ctrl+Alt+T) open a fresh untitled
 * tab beside the open documents instead of discarding the active one, so
 * unsaved edits in the first tab survive and can be switched back to. */
static void case_new_tab_command(void) {
    /* FR-FILE-001 */
    char dir[512], a[700];
    yamd_app app;
    yamd_ui *ui;
    yamd_shell_command cmd;
    const yamd_cmd_entry *entry;

    entry = yamd_cmd_find(YAMD_CMD_NEW_TAB);
    YAMD_CHECK(entry != NULL);
    if (entry) {
        YAMD_CHECK_STR(entry->label, "New tab");
        YAMD_CHECK_STR(entry->shortcut, "Ctrl+Alt+T");
        YAMD_CHECK_INT(entry->menu, YAMD_CMD_MENU_FILE);
    }
    {
        const yamd_cmd_entry *ne = yamd_cmd_find(YAMD_CMD_NEW);
        YAMD_CHECK(ne != NULL);
        if (ne) YAMD_CHECK_STR(ne->shortcut, "Ctrl+N");
    }

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(a, sizeof a, "%s/a.md", dir);
    file_write_text(a, "# A\n");
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    ui = yamd_ui_create(1000, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    file_frame_n(&app, ui, 3);
    yamd_doc_to_end(&app.doc);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "EDIT", 4));
    file_frame_n(&app, ui, 1);

    /* Ctrl+N adds an untitled tab; the edited a.md stays in the first tab. */
    file_key_mods(ui, CUI_KEY_N, CUI_MOD_PRIMARY);
    cmd = file_frame_cmd(&app, ui);
    file_release_mods(ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_NEW);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 2);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 1);
    YAMD_CHECK_STR(yamd_app_title(&app), "Untitled - YaMD");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "");
    YAMD_CHECK_INT(app.doc.path == NULL, 1);
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 0), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# A\nEDIT");
    YAMD_CHECK_INT(app.doc.modified, 1);
    YAMD_CHECK_STR(yamd_app_title(&app), "a.md * - YaMD");

    /* Ctrl+Alt+T (Cmd+T on macOS) opens another untitled tab. */
#if defined(__APPLE__)
    file_key_mods(ui, CUI_KEY_T, CUI_MOD_PRIMARY);
#else
    file_key_mods(ui, CUI_KEY_T, CUI_MOD_PRIMARY | CUI_MOD_ALT);
#endif
    cmd = file_frame_cmd(&app, ui);
    file_release_mods(ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_NEW_TAB);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 3);
    YAMD_CHECK_INT(yamd_app_active_tab(&app), 2);
    YAMD_CHECK_STR(yamd_app_title(&app), "Untitled - YaMD");
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "");
    /* The document file itself was never overwritten while switching. */
    YAMD_CHECK(file_has_text(a, "# A\n"));

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-FILE-024: the recovery snapshot writer (NFR-PERF-034). Snapshots are
 * serialized in the frame and written by one worker thread: two dirty tabs
 * queue two independent snapshots that land with one flush, a removal waits
 * for the queue then removes the file, and the UI-thread serialization of a
 * D-M-sized (1 MB) document stays within the 2 ms budget. */
static void case_recovery_writer(void) {
    char dir[512], cfg[600], a[700], b[700], recdir[700], snap_text[512];
    char out[800];
    yamd_app app;
    yamd_ui *ui;
    yamd_doc doc;
    unsigned char *payload = NULL;
    size_t payload_len = 0, len = 0;
    yamd_recovery_snapshot snap;
    double samples[21];
    int i, j;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    file_write_text(cfg, "{\n  \"auto_save_interval\": 0\n}\n");
    YAMD_CHECK_INT(yamd_recovery_dir_from_config(cfg, recdir, sizeof recdir), 1);
    snprintf(a, sizeof a, "%s/a.md", dir);
    snprintf(b, sizeof b, "%s/b.md", dir);
    file_write_text(a, "# A\n");
    file_write_text(b, "# B\n");

    /* Serialization and payload path: the bytes decode back identically. */
    yamd_doc_init(&doc);
    YAMD_CHECK_INT(yamd_doc_set_text(&doc, "serialize me\n", 13), 1);
    YAMD_CHECK_INT(yamd_doc_set_path(&doc, a), 1);
    YAMD_CHECK_INT(yamd_recovery_serialize(&doc, 12.5, &payload, &payload_len, out, sizeof out), 1);
    YAMD_CHECK(payload != NULL && payload_len > 13 + 64);
    YAMD_CHECK_INT(yamd_recovery_file_path(recdir, a, out, sizeof out), 1);
    YAMD_CHECK(strstr(out, ".snap") != NULL);
    YAMD_CHECK_INT(yamd_recovery_file_path("", a, out, sizeof out), 0);
    free(payload);
    payload = NULL;
    yamd_doc_free(&doc);

    /* Two dirty tabs: both snapshots are queued by their frames. */
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_fixture_clock_install();
    file_frame(&app, ui);
    yamd_doc_to_end(&app.doc);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "EDIT-A", 6));
    YAMD_CHECK_INT(yamd_app_open(&app, b), 1);
    file_frame(&app, ui);
    yamd_doc_to_end(&app.doc);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "EDIT-B", 6));
    file_frame(&app, ui);
    YAMD_CHECK_INT(yamd_app_flush_recovery_writes(&app), 1);
    YAMD_CHECK(file_snapshot_text(recdir, a, snap_text, sizeof snap_text));
    YAMD_CHECK(strstr(snap_text, "EDIT-A") != NULL);
    YAMD_CHECK(file_snapshot_text(recdir, b, snap_text, sizeof snap_text));
    YAMD_CHECK(strstr(snap_text, "EDIT-B") != NULL);
    yamd_fixture_clock_uninstall();

    /* Saving while a snapshot is still queued: the removal waits for the
     * queued write first, so no late write can recreate the snapshot. */
    yamd_doc_to_end(&app.doc);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "X", 1));
    file_frame(&app, ui);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SAVE), 1);
    YAMD_CHECK(file_has_text(b, "# B\nEDIT-BX"));
    YAMD_CHECK_FALSE(file_snapshot_text(recdir, b, snap_text, sizeof snap_text));
    YAMD_CHECK_INT(yamd_app_flush_recovery_writes(&app), 1);
    YAMD_CHECK_FALSE(file_snapshot_text(recdir, b, snap_text, sizeof snap_text));

    /* A writer removal waits for queued writes and then deletes the file. */
    memset(&snap, 0, sizeof snap);
    YAMD_CHECK_INT(yamd_recovery_find(recdir, a, &snap), 1);
    yamd_recovery_snapshot_free(&snap);
    YAMD_CHECK_INT(yamd_recovery_file_path(recdir, a, out, sizeof out), 1);
    {
        yamd_recovery_writer *w = yamd_recovery_writer_new();
        YAMD_CHECK(w != NULL);
        if (w) {
            unsigned char *data = (unsigned char *)malloc(4);
            YAMD_CHECK(data != NULL);
            if (data) {
                memcpy(data, "abc\n", 4);
                YAMD_CHECK_INT(yamd_recovery_writer_submit(w, out, data, 4, snap_text,
                                                           sizeof snap_text), 1);
                YAMD_CHECK_INT(yamd_recovery_writer_remove(w, out, snap_text, sizeof snap_text), 1);
                YAMD_CHECK_FALSE(file_exists_path(out));
            }
            yamd_recovery_writer_free(w);
        }
    }

    /* D-M-sized serialization stays under the 2 ms UI budget (median of 21
     * runs; gated like the other timing tests). */
    {
        size_t big_len = 1024u * 1024u;
        char *big = (char *)malloc(big_len + 1);
        YAMD_CHECK(big != NULL);
        if (big) {
            for (i = 0; (size_t)i < big_len; i++) big[i] = (i % 79 == 78) ? '\n' : 'a';
            yamd_doc_init(&doc);
            YAMD_CHECK_INT(yamd_doc_set_text(&doc, big, big_len), 1);
            YAMD_CHECK(yamd_doc_text(&doc) != NULL); /* warm the text cache */
            for (i = 0; i < 21; i++) {
                double t0 = yamd_clock_system();
                unsigned char *d2 = NULL;
                YAMD_CHECK_INT(yamd_recovery_serialize(&doc, 1.0, &d2, &payload_len, out,
                                                       sizeof out), 1);
                samples[i] = (yamd_clock_system() - t0) * 1000.0;
                free(d2);
            }
            yamd_doc_free(&doc);
            for (i = 1; i < 21; i++) {
                double v = samples[i];
                for (j = i; j > 0 && samples[j - 1] > v; j--) samples[j] = samples[j - 1];
                samples[j] = v;
            }
            {
                const char *timing = getenv("YAMD_TEST_TIMING");
                if (!timing || strcmp(timing, "0") != 0) YAMD_CHECK(samples[10] <= 2.0);
            }
            free(big);
        }
    }
    (void)len;
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* A file system around the real disk whose replace step can fail with an I/O
 * error, standing in for a network share that goes away between writing the
 * temporary file and replacing the target (AC-M5-2). */
typedef struct fault_fs {
    yamd_fs fs;
    const yamd_fs *disk;
    int fail_replace;
    int replace_calls;
    int discard_calls;
} fault_fs;

static yamd_fs_result fault_read(void *user, const char *path, char **out, size_t *len) {
    fault_fs *f = (fault_fs *)user;
    return f->disk->read_file(f->disk->user, path, out, len);
}
static yamd_fs_result fault_write_temp(void *user, const char *path, const char *data,
                                       size_t len, char *temp, size_t cap) {
    fault_fs *f = (fault_fs *)user;
    return f->disk->write_temp(f->disk->user, path, data, len, temp, cap);
}
static yamd_fs_result fault_replace(void *user, const char *temp, const char *path) {
    fault_fs *f = (fault_fs *)user;
    f->replace_calls++;
    if (f->fail_replace) return YAMD_FS_IO;
    return f->disk->replace(f->disk->user, temp, path);
}
static void fault_discard(void *user, const char *temp) {
    fault_fs *f = (fault_fs *)user;
    f->discard_calls++;
    if (f->disk->discard) f->disk->discard(f->disk->user, temp);
}
static yamd_fs_result fault_stat(void *user, const char *path, uint64_t *size, int64_t *mtime) {
    fault_fs *f = (fault_fs *)user;
    return f->disk->stat_file(f->disk->user, path, size, mtime);
}

/* TC-FILE-025: AC-M5-2 fault matrix, the two remaining scenarios. A save whose
 * replace step fails (a network share disappearing = injected I/O error) and a
 * target locked exclusively by another handle (Windows sharing lock) both fail
 * with a message, keep the original intact, keep the document modified and
 * leave no temporary file; after the fault clears the same document saves. */
static void case_save_fault_lock_and_disconnect(void) {
    char dir[512], path[700], temp[800], err[256];
    yamd_app app;
    fault_fs ff;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(path, sizeof path, "%s/net.md", dir);
    snprintf(temp, sizeof temp, "%s.yamd-tmp", path);
    file_write_text(path, "original\n");

    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, path), 1);
    yamd_doc_to_end(&app.doc);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "EDIT", 4));

    /* Network share disappears at replace: I/O error, original untouched. */
    memset(&ff, 0, sizeof ff);
    ff.disk = yamd_fs_disk();
    ff.fs.user = &ff;
    ff.fs.read_file = fault_read;
    ff.fs.write_temp = fault_write_temp;
    ff.fs.replace = fault_replace;
    ff.fs.discard = fault_discard;
    ff.fs.stat_file = fault_stat;
    ff.fail_replace = 1;
    YAMD_CHECK(yamd_fs_set(&ff.fs) == yamd_fs_disk());
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SAVE), 0);
    YAMD_CHECK_INT(ff.replace_calls, 1);
    YAMD_CHECK_INT(ff.discard_calls, 1);
    YAMD_CHECK(strstr(app.message, "cannot replace") != NULL);
    YAMD_CHECK(strstr(app.message, "I/O error") != NULL);
    YAMD_CHECK(file_has_text(path, "original\n"));
    YAMD_CHECK_FALSE(file_exists_path(temp));
    YAMD_CHECK_INT(app.doc.modified, 1);
    YAMD_CHECK(strstr(yamd_app_title(&app), " *") != NULL);
    YAMD_CHECK_INT(yamd_file_save(&app.doc, err, sizeof err), 0);
    YAMD_CHECK(strstr(err, "cannot replace") != NULL);
    YAMD_CHECK(file_has_text(path, "original\n"));
    YAMD_CHECK_FALSE(file_exists_path(temp));

    /* Fault clears: the next save succeeds and replaces the file. */
    ff.fail_replace = 0;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SAVE), 1);
    YAMD_CHECK_INT(ff.replace_calls, 3);
    YAMD_CHECK(file_has_text(path, "original\nEDIT"));
    YAMD_CHECK_INT(app.doc.modified, 0);
    YAMD_CHECK_FALSE(file_exists_path(temp));
    YAMD_CHECK(yamd_fs_set(NULL) == &ff.fs);

#if defined(_WIN32)
    /* Real exclusive lock: another handle opens the target without sharing. */
    {
        HANDLE lock;
        yamd_doc_to_end(&app.doc);
        YAMD_CHECK(yamd_doc_insert(&app.doc, "LOCK", 4));
        lock = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, NULL);
        YAMD_CHECK(lock != INVALID_HANDLE_VALUE);
        if (lock != INVALID_HANDLE_VALUE) {
            YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SAVE), 0);
            YAMD_CHECK(strstr(app.message, "cannot replace") != NULL);
            YAMD_CHECK_FALSE(file_exists_path(temp));
            YAMD_CHECK_INT(app.doc.modified, 1);
            YAMD_CHECK(strstr(yamd_app_title(&app), " *") != NULL);
            CloseHandle(lock);
            /* The lock blocked reads too; once released the original is intact
             * (without the failed LOCK edit) and the next save writes it. */
            YAMD_CHECK(file_has_text(path, "original\nEDIT"));
            YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SAVE), 1);
            YAMD_CHECK(file_has_text(path, "original\nEDITLOCK"));
            YAMD_CHECK_INT(app.doc.modified, 0);
            YAMD_CHECK_FALSE(file_exists_path(temp));
        }
    }
#endif

    yamd_app_free(&app);
    yamd_test_temp_cleanup(dir);
}

/* TC-FILE-026: AC-M5-4 NFR-STAB-012 one-edit lossless round trip: opening a
 * document, changing one position and saving leaves every other byte (BOM,
 * encoding bytes, CRLF/LF bytes) exactly as it was. */
static void case_one_edit_round_trip(void) {
    /* FR-FILE-004 */
    char dir[512], path[700], err[256];
    yamd_doc doc;
    const char *utf8_src = "# \xE6\xA0\x87\xE9\xA2\x98\r\n\r\n\xE6\xAE\xB5\xE8\x90\xBD\xE4\xB8\x80\r\n\r\n\xE6\xAE\xB5\xE8\x90\xBD\xE4\xBA\x8C\r\n";
    size_t src_len = strlen(utf8_src);
    size_t at_utf8, i;
    char *bytes;
    size_t bytes_len = 0;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(path, sizeof path, "%s/crlf.md", dir);
    file_write_text(path, utf8_src);
    {
        /* Give the file a UTF-8 BOM before opening it so the round trip must
         * keep the BOM ahead of the edited bytes. */
        char *raw = read_all_bytes(path, &bytes_len);
        FILE *f = fopen(path, "wb");
        static const unsigned char bom[3] = { 0xEF, 0xBB, 0xBF };
        YAMD_CHECK(raw != NULL && f != NULL);
        if (raw && f) {
            YAMD_CHECK_INT(fwrite(bom, 1, 3, f), 3);
            YAMD_CHECK_INT(fwrite(raw, 1, bytes_len, f), bytes_len);
        }
        if (f) fclose(f);
        free(raw);
    }
    yamd_doc_init(&doc);
    YAMD_CHECK_INT(yamd_file_open(&doc, path, err, sizeof err), 1);
    YAMD_CHECK_INT(doc.eol, YAMD_EOL_CRLF);
    YAMD_CHECK_INT(doc.encoding, YAMD_ENC_UTF8);
    YAMD_CHECK_INT(doc.bom, 1);
    at_utf8 = (size_t)(strstr(utf8_src, "\xE6\xAE\xB5\xE8\x90\xBD\xE4\xB8\x80") - utf8_src) + 9;
    doc.caret = doc.anchor = at_utf8;
    YAMD_CHECK(yamd_doc_insert(&doc, "X", 1));
    YAMD_CHECK_INT(yamd_file_save(&doc, err, sizeof err), 1);
    bytes = read_all_bytes(path, &bytes_len);
    YAMD_CHECK(bytes != NULL && bytes_len == src_len + 4);
    if (bytes && bytes_len == src_len + 4) {
        static const unsigned char bom[3] = { 0xEF, 0xBB, 0xBF };
        YAMD_CHECK_MEM(bytes, bom, 3);
        YAMD_CHECK_MEM(bytes + 3, utf8_src, at_utf8);
        YAMD_CHECK_INT(bytes[3 + at_utf8], 'X');
        YAMD_CHECK_MEM(bytes + 4 + at_utf8, utf8_src + at_utf8, src_len - at_utf8);
    }
    free(bytes);
    yamd_doc_free(&doc);

    /* GB18030: non-UTF-8 bytes around the edit stay identical, encoding kept. */
    {
        const char *gb_src = "\xE6\xAE\xB5\xE8\x90\xBD\nA\nB\n";
        char *enc = NULL;
        size_t enc_len = 0;
        size_t at_gb;
        yamd_doc_init(&doc);
        YAMD_CHECK_INT(yamd_encoding_encode(YAMD_ENC_GB18030, gb_src, strlen(gb_src), &enc,
                                            &enc_len), 1);
        snprintf(path, sizeof path, "%s/gb.md", dir);
        {
            FILE *f = fopen(path, "wb");
            YAMD_CHECK(f != NULL);
            if (f) {
                YAMD_CHECK_INT(fwrite(enc, 1, enc_len, f), enc_len);
                fclose(f);
            }
        }
        /* "段落" is 4 bytes in GB18030. */
        at_gb = 4;
        YAMD_CHECK_INT(yamd_file_open_encoding(&doc, path, YAMD_ENC_GB18030, err,
                                               sizeof err), 1);
        YAMD_CHECK_INT(doc.encoding, YAMD_ENC_GB18030);
        doc.caret = doc.anchor = 6; /* after the two 3-byte UTF-8 chars */
        YAMD_CHECK(yamd_doc_insert(&doc, "X", 1));
        YAMD_CHECK_INT(yamd_file_save(&doc, err, sizeof err), 1);
        bytes = read_all_bytes(path, &bytes_len);
        YAMD_CHECK(bytes != NULL && bytes_len == enc_len + 1);
        if (bytes && bytes_len == enc_len + 1) {
            YAMD_CHECK_MEM(bytes, enc, at_gb);
            YAMD_CHECK_INT(bytes[at_gb], 'X');
            YAMD_CHECK_MEM(bytes + at_gb + 1, enc + at_gb, enc_len - at_gb);
        }
        free(bytes);
        free(enc);
        yamd_doc_free(&doc);
    }
    (void)i;
    yamd_test_temp_cleanup(dir);
}

/* TC-FILE-027: background save for large documents (NFR-PERF-033). A
 * 200 KB document over the background threshold: Save returns after encoding
 * and submitting, flush writes the file and clears the modified flag and the
 * recovery snapshot; an edit made while the save is in flight stays modified
 * and the next Save writes it; a failed write reports its error asynchronously
 * and keeps everything unsaved; freeing the app flushes a pending save. */
static void case_background_save(void) {
    char dir[512], cfg[600], path[700], recdir[800], temp[800], err[256];
    size_t size = 200u * 1024u, i;
    char *big, *text_after;
    yamd_app app;
    yamd_ui *ui;
    fault_fs ff;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    file_write_text(cfg, "{\n  \"auto_save_interval\": 0\n}\n");
    YAMD_CHECK_INT(yamd_recovery_dir_from_config(cfg, recdir, sizeof recdir), 1);
    snprintf(path, sizeof path, "%s/big.md", dir);
    snprintf(temp, sizeof temp, "%s.yamd-tmp", path);
    big = (char *)malloc(size + 1);
    YAMD_CHECK(big != NULL);
    if (!big) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    for (i = 0; i < size; i++) big[i] = (i % 71 == 70) ? '\n' : (char)('a' + (int)(i % 26));
    big[size] = '\0';
    {
        FILE *f = fopen(path, "wb");
        YAMD_CHECK(f != NULL);
        if (f) {
            YAMD_CHECK_INT(fwrite(big, 1, size, f), size);
            fclose(f);
        }
    }

    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, path), 1);
    ui = yamd_ui_create(900, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        free(big);
        yamd_test_temp_cleanup(dir);
        return;
    }
    file_frame(&app, ui);
    YAMD_CHECK_INT((int)app.doc.len, (int)size);

    /* Save of a large document is asynchronous: command schedules it, flush
     * waits for the worker and applies the result. */
    yamd_doc_to_end(&app.doc);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "EDIT", 4));
    file_frame(&app, ui); /* dirty frame queues a recovery snapshot */
    YAMD_CHECK_INT(yamd_app_flush_recovery_writes(&app), 1);
    YAMD_CHECK(app.recovery_writer != NULL);
    {
        char want[900], snap[64];
        snprintf(want, sizeof want, "%s/big.md", dir);
        YAMD_CHECK(file_snapshot_text(recdir, want, snap, sizeof snap));
    }
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SAVE), 1);
    YAMD_CHECK_INT(app.save_pending.active, 1);
    YAMD_CHECK(strstr(app.message, "Saving") != NULL);
    YAMD_CHECK_INT(app.doc.modified, 1);
    YAMD_CHECK_INT(yamd_app_flush_save_writes(&app), 1);
    YAMD_CHECK_INT(app.save_pending.active, 0);
    YAMD_CHECK_INT(app.doc.modified, 0);
    YAMD_CHECK_STR(app.message, "Saved big.md");
    YAMD_CHECK(strstr(yamd_app_title(&app), " *") == NULL);
    {
        size_t len = 0;
        char *bytes = read_all_bytes(path, &len);
        YAMD_CHECK(bytes != NULL && len == size + 4);
        if (bytes && len == size + 4) {
            YAMD_CHECK_MEM(bytes, big, size);
            YAMD_CHECK_MEM(bytes + size, "EDIT", 4);
        }
        free(bytes);
    }
    YAMD_CHECK_FALSE(file_exists_path(temp));
    YAMD_CHECK_INT(yamd_app_flush_recovery_writes(&app), 1);
    {
        char want[900], snap[64];
        snprintf(want, sizeof want, "%s/big.md", dir);
        YAMD_CHECK_FALSE(file_snapshot_text(recdir, want, snap, sizeof snap));
    }

    /* An edit while the save is in flight is not lost: the disk receives the
     * submitted revision, the document stays modified and the next save writes
     * the newer text. */
    yamd_doc_to_end(&app.doc);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "A", 1));
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SAVE), 1);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "B", 1));
    YAMD_CHECK_INT(yamd_app_flush_save_writes(&app), 1);
    YAMD_CHECK_INT(app.doc.modified, 1);
    YAMD_CHECK(strstr(yamd_app_title(&app), " *") != NULL);
    {
        size_t len = 0;
        char *bytes = read_all_bytes(path, &len);
        YAMD_CHECK(bytes != NULL && len == size + 5);
        if (bytes && len == size + 5) {
            YAMD_CHECK_MEM(bytes + size, "EDITA", 5);
        }
        free(bytes);
    }
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SAVE), 1);
    YAMD_CHECK_INT(yamd_app_flush_save_writes(&app), 1);
    YAMD_CHECK_INT(app.doc.modified, 0);
    YAMD_CHECK(file_has_text(path, "") == 0); /* non-empty sanity */
    {
        size_t len = 0;
        char *bytes = read_all_bytes(path, &len);
        YAMD_CHECK(bytes != NULL && len == size + 6);
        if (bytes && len == size + 6) YAMD_CHECK_MEM(bytes + size, "EDITAB", 6);
        free(bytes);
    }

    /* Failure on the worker thread: error message, original intact, no temp
     * file, document stays modified; saving works once the fault is gone. */
    memset(&ff, 0, sizeof ff);
    ff.disk = yamd_fs_disk();
    ff.fs.user = &ff;
    ff.fs.read_file = fault_read;
    ff.fs.write_temp = fault_write_temp;
    ff.fs.replace = fault_replace;
    ff.fs.discard = fault_discard;
    ff.fs.stat_file = fault_stat;
    ff.fail_replace = 1;
    YAMD_CHECK(yamd_fs_set(&ff.fs) == yamd_fs_disk());
    yamd_doc_to_end(&app.doc);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "F", 1));
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SAVE), 1);
    YAMD_CHECK_INT(yamd_app_flush_save_writes(&app), 0);
    YAMD_CHECK(strstr(app.message, "cannot replace") != NULL);
    YAMD_CHECK_INT(ff.replace_calls, 1);
    YAMD_CHECK_INT(ff.discard_calls, 1);
    YAMD_CHECK_INT(app.doc.modified, 1);
    YAMD_CHECK(strstr(yamd_app_title(&app), " *") != NULL);
    YAMD_CHECK_FALSE(file_exists_path(temp));
    YAMD_CHECK(yamd_fs_set(NULL) == &ff.fs);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SAVE), 1);
    YAMD_CHECK_INT(yamd_app_flush_save_writes(&app), 1);
    YAMD_CHECK_INT(app.doc.modified, 0);
    YAMD_CHECK(file_has_text(path, "") == 0);

    /* app_free flushes a pending background save instead of dropping it. */
    yamd_doc_to_end(&app.doc);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "Z", 1));
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SAVE), 1);
    YAMD_CHECK_INT(app.save_pending.active, 1);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    {
        size_t len = 0;
        char *bytes = read_all_bytes(path, &len);
        YAMD_CHECK(bytes != NULL && len == size + 8);
        if (bytes && len == size + 8) YAMD_CHECK_INT(bytes[len - 1], 'Z');
        free(bytes);
    }
    free(big);
    (void)text_after;
    (void)err;
    yamd_test_temp_cleanup(dir);
}

typedef struct file_task_probe {
    int order[4];
    int count;
    int id;
} file_task_probe;

static void file_task_probe_run(void *user) {
    file_task_probe *p = (file_task_probe *)user;
    if (p->count < 4) p->order[p->count++] = p->id;
}

/* TC-FILE-028: background scanning, search and quick-open index work
 * (docs/04 §4.5.2). The task queue runs jobs in order on one worker and hands
 * results back through poll; the interruptible service entry points stop on
 * their cancel flag; a workspace scan for a folder the document has left is
 * dropped while the new folder's scan lands; a search whose query changed
 * before it finished is discarded and only the latest query's results show. */
static void case_background_tasks(void) {
    char dir[512], da[600], db[600], a[700], b[700], s1[700], s2[700];
    yamd_app app;
    yamd_ui *ui;
    cui_ctx *ctx;
    cui_rect r;
    void *user = NULL;
    yamd_task_queue *q;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(da, sizeof da, "%s/da", dir);
    snprintf(db, sizeof db, "%s/db", dir);
    file_mkdir(da);
    file_mkdir(db);
    snprintf(a, sizeof a, "%s/da/a.md", dir);
    snprintf(b, sizeof b, "%s/db/b.md", dir);
    file_write_text(a, "# A\n");
    file_write_text(b, "# B\n");
    snprintf(s1, sizeof s1, "%s/s1.md", db);
    snprintf(s2, sizeof s2, "%s/s2.md", db);
    file_write_text(s1, "needle here\n");
    file_write_text(s2, "zzz here\n");

    /* Queue order and poll. */
    q = yamd_task_queue_new();
    YAMD_CHECK(q != NULL);
    if (q) {
        file_task_probe p1, p2, p3;
        memset(&p1, 0, sizeof p1);
        memset(&p2, 0, sizeof p2);
        memset(&p3, 0, sizeof p3);
        p1.id = 1;
        p2.id = 2;
        p3.id = 3;
        YAMD_CHECK_INT(yamd_task_queue_submit(q, file_task_probe_run, &p1), 1);
        YAMD_CHECK_INT(yamd_task_queue_submit(q, file_task_probe_run, &p2), 1);
        YAMD_CHECK_INT(yamd_task_queue_submit(q, file_task_probe_run, &p3), 1);
        YAMD_CHECK_INT(yamd_task_queue_wait_idle(q), 1);
        YAMD_CHECK_INT(yamd_task_queue_poll(q, &user), 1);
        YAMD_CHECK(user == &p1);
        YAMD_CHECK_INT(yamd_task_queue_poll(q, &user), 1);
        YAMD_CHECK(user == &p2);
        YAMD_CHECK_INT(yamd_task_queue_poll(q, &user), 1);
        YAMD_CHECK(user == &p3);
        YAMD_CHECK_INT(yamd_task_queue_poll(q, &user), 0);
        YAMD_CHECK_INT(p1.count, 1);
        YAMD_CHECK_INT(p1.order[0], 1);
        YAMD_CHECK_INT(p2.order[0], 2);
        YAMD_CHECK_INT(p3.order[0], 3);
        yamd_task_queue_free(q);
    }

    /* Interruptible service entry points stop on their cancel flag. */
    {
        int cancel = 1;
        yamd_search_results res;
        yamd_workspace ws;
        yamd_search_results_init(&res);
        YAMD_CHECK_INT(yamd_search_run_interruptible(dir, "needle", 0, 0, &res, &cancel), 0);
        YAMD_CHECK_INT(res.total, 0);
        yamd_search_results_free(&res);
        yamd_workspace_init(&ws);
        yamd_workspace_set_root(&ws, dir);
        YAMD_CHECK_INT(yamd_workspace_refresh_interruptible(&ws, &cancel), 0);
        YAMD_CHECK_INT(ws.count, 0);
        cancel = 0;
        YAMD_CHECK_INT(yamd_workspace_refresh_interruptible(&ws, &cancel), 1);
        YAMD_CHECK(ws.count > 0);
        yamd_workspace_free(&ws);
    }

    /* Workspace: the scan for the first folder is dropped when the active
     * document moves to another folder before the result is collected. */
    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    yamd_app_set_sidebar(&app, 1, 0.32f, YAMD_SIDEBAR_TREE);
    ui = yamd_ui_create(1200, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    ctx = yamd_ui_ctx(ui);
    file_frame(&app, ui); /* submits the scan for da */
    YAMD_CHECK_STR(app.workspace.root, da);
    YAMD_CHECK_INT(yamd_app_open(&app, b), 1);
    file_frame(&app, ui); /* root moves to db; the old job is cancelled */
    file_settle(&app, ui);
    YAMD_CHECK_STR(app.workspace.root, db);
    YAMD_CHECK(ws_index(&app.workspace, "b.md") >= 0);
    YAMD_CHECK(ws_index(&app.workspace, "s1.md") >= 0);
    YAMD_CHECK_INT(ws_index(&app.workspace, "a.md"), -1);
    YAMD_CHECK_INT(app.workspace.count, 3);

    /* Search: the first query is superseded before its result is collected;
     * only the second query's results appear and clicking one jumps there. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SIDEBAR_SEARCH), 1);
    file_frame_n(&app, ui, 2);
    r = cui_get_rect(ctx, cui_make_id(ctx, "sidebar-search"));
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    cui_input_text(ctx, "needle");
    file_frame(&app, ui); /* submits the "needle" search */
    file_key_mods(ui, CUI_KEY_A, CUI_MOD_PRIMARY);
    file_frame(&app, ui);
    file_release_mods(ui);
    cui_input_text(ctx, "zzz");
    file_frame(&app, ui); /* cancels "needle", submits "zzz" */
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.shell.search_matches, 1);
    YAMD_CHECK_INT(app.shell.search_files, 1);
    {
        char label[128];
        snprintf(label, sizeof label, "%s##m0_0", "zzz here");
        r = cui_get_rect(ctx, cui_make_id(ctx, label) ^ 0x115E0008u);
        YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
        file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        file_frame_n(&app, ui, 3);
        YAMD_CHECK_STR(yamd_app_title(&app), "s2.md - YaMD");
        YAMD_CHECK(strstr(app.doc.path ? app.doc.path : "", "s2.md") != NULL);
        YAMD_CHECK_INT((int)app.doc.caret, 0);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-FILE-029: the outline rebuild runs on its own background queue. A frame
 * after opening submits the job (the old heading list stays up until it
 * lands); edits while a job is in flight are picked up by the next job so the
 * list converges on the latest text; switching tabs cancels the old tab's job
 * and shows the new tab's headings; source mode refreshes the outline from the
 * worker without syncing the reading view on the UI thread. */
static void case_outline_background(void) {
    char dir[512], a[700], b[700];
    yamd_app app;
    yamd_ui *ui;
    yamd_shell *sh;
    int round;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(a, sizeof a, "%s/a.md", dir);
    snprintf(b, sizeof b, "%s/b.md", dir);
    file_write_text(a, "# One\n\nbody\n\n## Two\n\nmore\n");
    file_write_text(b, "# B only\n\ntext\n");

    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    yamd_app_set_sidebar(&app, 1, 0.32f, YAMD_SIDEBAR_OUTLINE);
    ui = yamd_ui_create(1000, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    sh = &app.shell;

    /* The frame submits the rebuild; the headings arrive after it lands. */
    file_frame(&app, ui);
    YAMD_CHECK(sh->outline_job != NULL);
    YAMD_CHECK_INT(sh->outline_count, 0);
    file_settle(&app, ui);
    YAMD_CHECK(sh->outline_job == NULL);
    YAMD_CHECK_INT(sh->outline_count, 2);
    YAMD_CHECK(sidebar_nav_rect(ui, "One##o0").w > 0.0f);
    YAMD_CHECK(sidebar_nav_rect(ui, "Two##o1").w > 0.0f);

    /* Both fresh documents are at the same revision: the cache is still keyed
     * by tab, so opening b replaces a's two headings with b's one. */
    YAMD_CHECK_INT(yamd_app_open(&app, b), 1);
    file_frame(&app, ui);
    file_settle(&app, ui);
    YAMD_CHECK(sh->outline_job == NULL);
    YAMD_CHECK_INT(sh->outline_count, 1);
    YAMD_CHECK(sidebar_nav_rect(ui, "B only##o0").w > 0.0f);
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 0), 1);
    file_frame(&app, ui);
    file_settle(&app, ui);
    YAMD_CHECK_INT(sh->outline_count, 2);

    /* Two edits before the first rebuild lands: the list ends up matching the
     * latest text (Three and Four both present, in order). */
    yamd_doc_to_end(&app.doc);
    {
        const char *s1 = "\n### Three\n\nx\n";
        YAMD_CHECK(yamd_doc_insert(&app.doc, s1, strlen(s1)));
    }
    file_frame(&app, ui);
    YAMD_CHECK(sh->outline_job != NULL);
    yamd_doc_to_end(&app.doc);
    {
        const char *s2 = "\n## Four\n\ny\n";
        YAMD_CHECK(yamd_doc_insert(&app.doc, s2, strlen(s2)));
    }
    file_frame(&app, ui);
    for (round = 0; round < 4 && (sh->outline_job != NULL || sh->outline_count != 4); round++)
        file_settle(&app, ui);
    YAMD_CHECK(sh->outline_job == NULL);
    YAMD_CHECK_INT(sh->outline_count, 4);
    YAMD_CHECK(sidebar_nav_rect(ui, "Three##o2").w > 0.0f);
    YAMD_CHECK(sidebar_nav_rect(ui, "Four##o3").w > 0.0f);

    /* Switching tabs while a rebuild is in flight cancels it: only the new
     * tab's headings end up in the panel. */
    yamd_doc_to_end(&app.doc);
    {
        const char *s3 = "\n## Five\n\nz\n";
        YAMD_CHECK(yamd_doc_insert(&app.doc, s3, strlen(s3)));
    }
    file_frame(&app, ui);
    YAMD_CHECK(sh->outline_job != NULL);
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 1), 1);
    file_frame(&app, ui);
    file_settle(&app, ui);
    YAMD_CHECK(sh->outline_job == NULL);
    YAMD_CHECK_INT(sh->outline_count, 1);
    YAMD_CHECK(sidebar_nav_rect(ui, "B only##o0").w > 0.0f);

    /* Source mode: the outline still refreshes after an edit, from the
     * background parse, and the reading view is not synced on the UI thread
     * for it (its source revision stays where it was). */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SOURCE_MODE), 1);
    file_frame(&app, ui);
    {
        unsigned before = sh->view.source_revision;
        const char *s4 = "\n## Six\n\nw\n";
        yamd_doc_to_end(&app.doc);
        YAMD_CHECK(yamd_doc_insert(&app.doc, s4, strlen(s4)));
        file_frame(&app, ui);
        YAMD_CHECK(sh->outline_job != NULL);
        YAMD_CHECK_INT(sh->view.source_revision, before);
        file_settle(&app, ui);
        YAMD_CHECK_INT(sh->outline_count, 2);
        YAMD_CHECK(sidebar_nav_rect(ui, "Six##o1").w > 0.0f);
        YAMD_CHECK_INT(sh->view.source_revision, before);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

static cui_rect outline_fold_rect(yamd_ui *ui, int index) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    char key[32];
    snprintf(key, sizeof key, "###fold%d", index);
    return cui_get_rect(ctx, cui_make_id(ctx, key));
}

static cui_rect outline_guide_rect(yamd_ui *ui, int item_index, int slot_index) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    char key[64];
    snprintf(key, sizeof key, "outline-guide-%d-%d", item_index, slot_index);
    return cui_get_rect(ctx, cui_make_id(ctx, key));
}

/* Drags an outline row onto another: press on the centre of `from_label`, move
 * to the upper quarter of `to_label` (drop before) or lower quarter (drop
 * after), release. Frames run between each step like a real pointer. */
static void outline_drag_row(yamd_app *app, yamd_ui *ui, const char *from_label,
                             const char *to_label, int after) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect rf = sidebar_nav_rect(ui, from_label);
    cui_rect rt = sidebar_nav_rect(ui, to_label);
    float fx, fy, tx, ty;

    YAMD_CHECK(rf.w > 0.0f && rf.h > 0.0f);
    YAMD_CHECK(rt.w > 0.0f && rt.h > 0.0f);
    fx = rf.x + rf.w * 0.5f;
    fy = rf.y + rf.h * 0.5f;
    tx = rt.x + rt.w * 0.5f;
    ty = rt.y + rt.h * (after ? 0.75f : 0.25f);
    cui_input_mouse_move(ctx, fx, fy);
    file_frame(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    file_frame(app, ui); /* press arms the row */
    cui_input_mouse_move(ctx, tx, ty);
    file_frame(app, ui); /* crossing the threshold picks the row up */
    file_frame(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    file_frame(app, ui); /* release: the section move is requested and applied */
    file_settle(app, ui);
}

/* TC-FILE-030: the outline's collapsible tree and flat view (FR-FILE-023) and
 * drag-reorder of headings (docs/03 §3.4.1). Collapsing a heading hides its
 * nested headings while keeping the cache count; collapsed state survives a
 * rebuild; the Flat switch shows every heading with no indentation and keeps
 * the collapsed flags for when it is turned off; switching tabs resets them.
 * Dragging a heading before another moves its whole section's source in one
 * undoable edit and places the caret on the moved heading; dropping after
 * another places it after that section; readonly documents refuse the move. */
static void case_outline_collapse_flat_drag(void) {
    /* FR-FILE-023 */
    char dir[512], a[700], b[700], c[700], d[700], e[700], f[700];
    const char *orig = "# Alpha\n\nalpha body line\n\n## Beta\n\nbeta body line\n\n"
                       "### Gamma\n\ngamma body line\n\n## Delta\n\ndelta body line\n\n"
                       "# Omega\n\nomega body line\n";
    const char *expected_cb = "# A\n\na body\n\n## C\n\nc body\n\n## B\n\nb body\n";
    const char *orig_c = "# A\n\na body\n\n## B\n\nb body\n\n## C\n\nc body\n";
    const char *orig_q = "> # Quote A\n>\n> body a\n>\n> ## Quote B\n>\n> body b\n>\n";
    const char *expected_q = "> ## Quote B\n>\n> body b\n>\n> # Quote A\n>\n> body a\n>\n";
    yamd_app app;
    yamd_ui *ui;
    cui_rect r;
    size_t new_c_pos;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(a, sizeof a, "%s/a.md", dir);
    snprintf(b, sizeof b, "%s/b.md", dir);
    snprintf(c, sizeof c, "%s/c.md", dir);
    snprintf(d, sizeof d, "%s/d.md", dir);
    snprintf(e, sizeof e, "%s/e.md", dir);
    file_write_text(a, orig);
    file_write_text(b, "# Alpha\n\n## Beta\n\n### Gamma\n");
    file_write_text(c, orig_c);
    file_write_text(d, "# One\n\nbody\n\n## Two\n\ntwo body\n\n### Three\n\nthree\n\n"
                      "## Four\n\nfour\n");
    file_write_text(e, orig_q);
    snprintf(f, sizeof f, "%s/f.md", dir);
    file_write_text(f, "# Root\n\n### Jump\n\n#### Deep\n\n## Sibling\n");

    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    yamd_app_set_sidebar(&app, 1, 0.32f, YAMD_SIDEBAR_OUTLINE);
    ui = yamd_ui_create(1200, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    file_frame_n(&app, ui, 3);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.shell.outline_count, 5);
    YAMD_CHECK_INT(app.shell.outline_visible, 5);
    {
        /* Parent headings own a disclosure icon button; leaf headings do not.
         * Vertical guide lines sit under the ancestor chevron centres and join
         * continuously between adjacent visible rows. */
        cui_rect fa = outline_fold_rect(ui, 0);
        cui_rect fb = outline_fold_rect(ui, 1);
        cui_rect leaf_fold = outline_fold_rect(ui, 3); /* Delta is a leaf */
        cui_rect gb1 = outline_guide_rect(ui, 1, 0);
        cui_rect gg0 = outline_guide_rect(ui, 2, 0);
        cui_rect gg1 = outline_guide_rect(ui, 2, 1);
        YAMD_CHECK(fa.w > 0.0f && fa.h > 0.0f && fb.w > 0.0f);
        YAMD_CHECK(leaf_fold.w == 0.0f);
        YAMD_CHECK(gb1.w > 0.0f && gb1.w <= 1.5f && gb1.h > 0.0f);
        YAMD_CHECK_NEAR(gb1.x + gb1.w * 0.5, fa.x + fa.w * 0.5, 1.0);
        YAMD_CHECK_NEAR(gg0.x + gg0.w * 0.5, gb1.x + gb1.w * 0.5, 1.0);
        YAMD_CHECK_NEAR(gg1.x + gg1.w * 0.5, fb.x + fb.w * 0.5, 1.0);
        YAMD_CHECK_NEAR(gg0.y, gb1.y + gb1.h, 1.0);
        YAMD_CHECK(gg0.x < outline_fold_rect(ui, 1).x); /* guide left of child chevron */
    }

    /* Fold Beta (index 1): Gamma hides, the cache still holds 5 headings. */
    r = outline_fold_rect(ui, 1);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.outline_visible, 4);
    YAMD_CHECK_INT(app.shell.outline_count, 5);
    /* A rebuild keeps the folded heading folded. */
    yamd_doc_to_end(&app.doc);
    {
        const char *zs = "\n## Zeta\n\nzeta\n";
        YAMD_CHECK(yamd_doc_insert(&app.doc, zs, strlen(zs)));
    }
    file_frame(&app, ui);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.shell.outline_count, 6);
    YAMD_CHECK_INT(app.shell.outline_visible, 5);
    /* Unfold Beta: all six headings show again. */
    r = outline_fold_rect(ui, 1);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.outline_visible, 6);

    /* Fold Alpha (index 0) hides Beta..Zeta (all deeper); Flat shows every
     * heading at the same indentation, and turning Flat off restores folds. */
    r = outline_fold_rect(ui, 0);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.outline_visible, 3); /* Alpha, Omega, Zeta */
    r = sidebar_check_rect(ui, "Flat");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.outline_flat, 1);
    YAMD_CHECK_INT(app.shell.outline_visible, 6);
    {
        cui_rect rb = sidebar_nav_rect(ui, "Beta##o1");
        cui_rect rg = sidebar_nav_rect(ui, "Gamma##o2");
        YAMD_CHECK(rb.w > 0.0f && rg.w > 0.0f);
        cui_rect ra = sidebar_nav_rect(ui, "Alpha##o0");
        YAMD_CHECK(fabs(rg.x - rb.x) < 0.5f);
        YAMD_CHECK(fabs(rb.x - ra.x) < 0.5f); /* no indent/guide columns in Flat */
    }
    r = sidebar_check_rect(ui, "Flat");
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.outline_flat, 0);
    YAMD_CHECK_INT(app.shell.outline_visible, 3);
    r = outline_fold_rect(ui, 0);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.outline_visible, 6);

    /* Switching tabs clears the collapsed flags: b has the same titles as a
     * (Beta was just folded there), so only the reset keeps all three visible. */
    r = outline_fold_rect(ui, 1);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.outline_visible, 5);
    YAMD_CHECK_INT(yamd_app_open(&app, b), 1);
    file_frame(&app, ui);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.shell.outline_count, 3);
    YAMD_CHECK_INT(app.shell.outline_visible, 3);

    /* ---- drag reorder on a fresh document ---- */
    YAMD_CHECK_INT(yamd_app_open(&app, c), 1);
    file_frame(&app, ui);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.shell.outline_count, 3);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), orig_c);

    /* Drag C before B: C's section lands ahead of B's, caret on C. */
    outline_drag_row(&app, ui, "C##o2", "B##o1", 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), expected_cb);
    YAMD_CHECK_INT(app.doc.modified, 1);
    new_c_pos = (size_t)(strstr(expected_cb, "## C") - expected_cb);
    YAMD_CHECK_INT((int)app.doc.caret, (int)new_c_pos);
    YAMD_CHECK_INT(app.shell.outline_count, 3);
    YAMD_CHECK(sidebar_nav_rect(ui, "C##o1").w > 0.0f);
    /* Undo puts the original order back in one step. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_UNDO), 1);
    file_frame(&app, ui);
    file_settle(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), orig_c);

    /* Drag B after C: B's section moves after C's section (lower half drop). */
    outline_drag_row(&app, ui, "B##o1", "C##o2", 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), expected_cb);
    YAMD_CHECK_INT(app.doc.modified, 1);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_UNDO), 1);
    file_frame(&app, ui);
    file_settle(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), orig_c);

    /* Read-only: a drag does nothing and leaves the state as it was. */
    {
        int was_modified = app.doc.modified ? 1 : 0;
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_READ_ONLY), 1);
        file_frame(&app, ui);
        YAMD_CHECK_INT(app.doc.readonly_user, 1);
        outline_drag_row(&app, ui, "C##o2", "B##o1", 0);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), orig_c);
        YAMD_CHECK_INT(app.doc.modified ? 1 : 0, was_modified);
    }
    /* The app also refuses a move request that reaches it directly. */
    app.shell.outline_move_pending = 1;
    app.shell.outline_move_start = (size_t)(strstr(orig_c, "## C") - orig_c);
    app.shell.outline_move_end = app.doc.len;
    app.shell.outline_move_at = (size_t)(strstr(orig_c, "## B") - orig_c);
    file_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), orig_c);
    YAMD_CHECK_INT(app.shell.outline_move_pending, 0);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_READ_ONLY), 1);
    file_frame(&app, ui);
    YAMD_CHECK_INT(app.doc.readonly_user, 0);

    /* Collapse state follows its heading when another heading is inserted
     * before it: Two moves from index 1 to 2 and stays folded (Three hidden). */
    YAMD_CHECK_INT(yamd_app_open(&app, d), 1);
    file_frame(&app, ui);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.shell.outline_count, 4);
    r = outline_fold_rect(ui, 1);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.outline_visible, 3);
    app.doc.caret = 0;
    app.doc.anchor = 0;
    {
        const char *ins = "# Zero\n\nzero body\n\n";
        YAMD_CHECK(yamd_doc_insert(&app.doc, ins, strlen(ins)));
    }
    file_frame(&app, ui);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.shell.outline_count, 5);
    YAMD_CHECK_INT(app.shell.outline_visible, 4); /* Zero, One, Two, Four */
    r = outline_fold_rect(ui, 2);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.outline_visible, 5);

    /* A heading nested in a block quote drags with its container marker: both
     * sections keep their `> ` prefixes and the quoted order swaps exactly. */
    YAMD_CHECK_INT(yamd_app_open(&app, e), 1);
    file_frame(&app, ui);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.shell.outline_count, 2);
    outline_drag_row(&app, ui, "Quote B##o1", "Quote A##o0", 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), expected_q);
    YAMD_CHECK_INT(app.doc.modified, 1);
    YAMD_CHECK_INT((int)app.doc.caret, 0);
    YAMD_CHECK_INT(app.shell.outline_count, 2);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_UNDO), 1);
    file_frame(&app, ui);
    file_settle(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), orig_q);

    /* Skipped heading levels (H1 -> H3 -> H4 -> H2): indentation follows tree
     * depth, sibling levels share guide lines, and folding the H3 hides only
     * its own subtree without disturbing the following H2. */
    YAMD_CHECK_INT(yamd_app_open(&app, f), 1);
    file_frame(&app, ui);
    file_settle(&app, ui);
    YAMD_CHECK_INT(app.shell.outline_count, 4);
    {
        cui_rect f_root = outline_fold_rect(ui, 0);
        cui_rect f_jump = outline_fold_rect(ui, 1);
        cui_rect jg0 = outline_guide_rect(ui, 1, 0);
        cui_rect dg1 = outline_guide_rect(ui, 2, 1);
        cui_rect sg0 = outline_guide_rect(ui, 3, 0);
        YAMD_CHECK(f_root.w > 0.0f && f_jump.w > 0.0f);
        YAMD_CHECK_NEAR(jg0.x + jg0.w * 0.5, f_root.x + f_root.w * 0.5, 1.0);
        YAMD_CHECK_NEAR(dg1.x + dg1.w * 0.5, f_jump.x + f_jump.w * 0.5, 1.0);
        YAMD_CHECK_NEAR(sg0.x + sg0.w * 0.5, f_root.x + f_root.w * 0.5, 1.0);
        YAMD_CHECK(sidebar_nav_rect(ui, "Deep##o2").x > sidebar_nav_rect(ui, "Jump##o1").x + 5.0f);
        YAMD_CHECK_NEAR(sidebar_nav_rect(ui, "Sibling##o3").x,
                        sidebar_nav_rect(ui, "Jump##o1").x, 0.5);
        r = outline_fold_rect(ui, 1);
        file_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        file_frame_n(&app, ui, 2);
        YAMD_CHECK_INT(app.shell.outline_visible, 3); /* Root, Jump, Sibling */
        {
            cui_rect j_row = sidebar_nav_rect(ui, "Jump##o1");
            cui_rect s_row = sidebar_nav_rect(ui, "Sibling##o3");
            cui_rect jg_after = outline_guide_rect(ui, 1, 0);
            cui_rect sg_after = outline_guide_rect(ui, 3, 0);
            YAMD_CHECK(s_row.w > 0.0f && s_row.y > j_row.y);
            YAMD_CHECK_NEAR(s_row.y - j_row.y, 32.0, 1.0); /* Deep skipped between them */
            YAMD_CHECK_NEAR(sg_after.y, jg_after.y + jg_after.h, 1.0); /* guides still continuous */
        }
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-FILE-031: UTF-8 path I/O (FR-IO-001). On Windows the C runtime and narrow
 * Win32 calls use the ANSI code page, so a Chinese path with a real file on
 * disk reported "file not found". The path helpers call the wide APIs; this
 * covers direct file open/save, file operations, directory scanning, and the
 * app opening/saving a document whose folder and name contain Chinese. */
static void case_utf8_paths(void) {
    char dir[1024], sub[1200], file[1500], made[1500], moved[1500], copy[1500], err[256];
    yamd_path_stat_info st;
    yamd_doc doc;
    yamd_app app;
    FILE *f;
    int ok;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(sub, sizeof sub, "%s/中文 子目录", dir);
    YAMD_CHECK_INT(yamd_path_mkdir(sub), 0);
    YAMD_CHECK(yamd_path_is_dir(sub));
    YAMD_CHECK(yamd_path_exists(sub));
    snprintf(file, sizeof file, "%s/基于 Cognee 的测试 文档.md", sub);
    f = yamd_path_fopen(file, "wb");
    YAMD_CHECK(f != NULL);
    if (!f) {
        (void)yamd_fileop_remove(sub, err, sizeof err);
        yamd_test_temp_cleanup(dir);
        return;
    }
    fputs("# 中文路径\n\n文件存在且能打开。\n", f);
    fclose(f);
    YAMD_CHECK(yamd_path_exists(file));
    YAMD_CHECK(!yamd_path_is_dir(file));
    memset(&st, 0, sizeof st);
    YAMD_CHECK_INT(yamd_path_stat(file, &st), 0);
    YAMD_CHECK(st.size > 10u && !st.is_dir && st.mtime != 0);
    YAMD_CHECK(!yamd_path_exists("/no/such/中文 路径.md"));
    YAMD_CHECK_INT(yamd_path_remove(file), 0);
    YAMD_CHECK(!yamd_path_exists(file));
    f = yamd_path_fopen(file, "wb");
    YAMD_CHECK(f != NULL);
    if (f) { fputs("# 中文路径\n\n文件存在且能打开。\n", f); fclose(f); }
#if defined(_WIN32)
    {
        char pattern[1400], name[512];
        int is_dir = -1;
        void *h;
        snprintf(pattern, sizeof pattern, "%s/*.md", sub);
        h = yamd_path_find_first(pattern, name, sizeof name, &is_dir);
        YAMD_CHECK(h != NULL);
        if (h) {
            YAMD_CHECK_STR(name, "基于 Cognee 的测试 文档.md");
            YAMD_CHECK_INT(is_dir, 0);
            YAMD_CHECK_INT(yamd_path_find_next(h, name, sizeof name, &is_dir), 0);
            yamd_path_find_close(h);
        }
    }
#endif
    yamd_doc_init(&doc);
    err[0] = '\0';
    YAMD_CHECK(yamd_file_open(&doc, file, err, sizeof err));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "# 中文路径\n\n文件存在且能打开。\n");
    YAMD_CHECK(yamd_doc_set_text(&doc, "# 改后\n\n保存到中文路径。\n",
                                 strlen("# 改后\n\n保存到中文路径。\n")));
    YAMD_CHECK(yamd_file_save(&doc, err, sizeof err));
    yamd_doc_free(&doc);
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_file_open(&doc, file, err, sizeof err));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "# 改后\n\n保存到中文路径。\n");
    yamd_doc_free(&doc);

    snprintf(copy, sizeof copy, "%s/独占 新建.md", sub);
    YAMD_CHECK_INT(yamd_path_create_new(copy), 0);
    YAMD_CHECK(yamd_path_exists(copy));
    errno = 0;
    YAMD_CHECK_INT(yamd_path_create_new(copy), -1);
    YAMD_CHECK_INT(errno, EEXIST);
    YAMD_CHECK_INT(yamd_path_remove(copy), 0);

    YAMD_CHECK_INT(yamd_fileop_new_file(sub, "新增 文件.txt", made, sizeof made, err,
                                        sizeof err),
                   1);
    snprintf(moved, sizeof moved, "%s/重命名 文件.txt", sub);
    YAMD_CHECK_INT(yamd_fileop_move(made, moved, err, sizeof err), 1);
    YAMD_CHECK(yamd_path_exists(moved));
    YAMD_CHECK(!yamd_path_exists(made));
    YAMD_CHECK_INT(yamd_fileop_remove(moved, err, sizeof err), 1);
    YAMD_CHECK(!yamd_path_exists(moved));

    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    ok = yamd_app_start(&app, file);
    YAMD_CHECK_INT(ok, 1);
    if (ok) {
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# 改后\n\n保存到中文路径。\n");
        snprintf(copy, sizeof copy, "%s/应用 另存 副本.md", sub);
        YAMD_CHECK(yamd_doc_set_text(&app.doc, "# 中文另存\n\n成功。\n",
                                     strlen("# 中文另存\n\n成功。\n")));
        YAMD_CHECK_INT(yamd_app_save_as(&app, copy), 1);
        YAMD_CHECK(yamd_path_exists(copy));
        YAMD_CHECK_STR(app.doc.path, copy);
        YAMD_CHECK(yamd_doc_set_text(&app.doc, "# 再改\n", strlen("# 再改\n")));
        YAMD_CHECK_INT(yamd_file_save(&app.doc, err, sizeof err), 1);
    }
    yamd_app_free(&app);
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_file_open(&doc, copy, err, sizeof err));
    YAMD_CHECK_STR(yamd_doc_text(&doc), "# 再改\n");
    yamd_doc_free(&doc);

    /* Clean the Chinese tree with the same wide-path operations before the
     * framework's ANSI shell cleanup, which cannot see the Chinese folder. */
    YAMD_CHECK_INT(yamd_fileop_remove(sub, err, sizeof err), 1);
    yamd_test_temp_cleanup(dir);
}

/* TC-FILE-032: an open file picker is modal for the keyboard. Ctrl+V aimed at
 * its path or name field must not also paste into the document underneath (a
 * saved file used to end up containing the pasted folder path), and editing
 * shortcuts stay quiet until the picker closes. */
static void case_picker_modal_shortcuts(void) {
    char dir[512], a[700];
    yamd_app app;
    yamd_ui *ui;
    yamd_shell_command cmd;
    bool *flags[5];
    size_t fi;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(a, sizeof a, "%s/a.md", dir);
    file_write_text(a, "# A\n");

    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    YAMD_CHECK_INT(yamd_app_start(&app, a), 1);
    ui = yamd_ui_create(1000, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    file_frame_n(&app, ui, 3);
    yamd_doc_to_end(&app.doc);
    YAMD_CHECK(yamd_doc_insert(&app.doc, "tail", 4));
    file_frame_n(&app, ui, 1);

    /* Open Save As for real. */
    file_key_mods(ui, CUI_KEY_S, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    cmd = file_frame_cmd(&app, ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_SAVE_AS);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    file_frame_n(&app, ui, 4);
    file_release_mods(ui);
    YAMD_CHECK(app.shell.save_as_picker_open);

    /* Ctrl+V with a path on the clipboard: the picker owns the keyboard. */
    yamd_ui_clipboard_set(ui, "D:\\notes\\x.md");
    file_key_mods(ui, CUI_KEY_V, CUI_MOD_PRIMARY);
    cmd = file_frame_cmd(&app, ui);
    file_release_mods(ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_NONE);

    file_key_mods(ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    cmd = file_frame_cmd(&app, ui);
    file_release_mods(ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_NONE);

    file_key_mods(ui, CUI_KEY_Z, CUI_MOD_PRIMARY);
    cmd = file_frame_cmd(&app, ui);
    file_release_mods(ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_NONE);

    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# A\ntail");
    YAMD_CHECK(app.shell.save_as_picker_open);

    /* Esc leaves the name field first, the second closes the picker, and the
     * shortcuts come back with the canvas. */
    file_key(ui, CUI_KEY_ESCAPE);
    file_frame_n(&app, ui, 3);
    file_key(ui, CUI_KEY_ESCAPE);
    file_frame_n(&app, ui, 3);
    YAMD_CHECK_FALSE(app.shell.save_as_picker_open);
    file_key_mods(ui, CUI_KEY_B, CUI_MOD_PRIMARY);
    cmd = file_frame_cmd(&app, ui);
    file_release_mods(ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_BOLD);

    /* Every other picker holds the keyboard the same way. */
    flags[0] = &app.shell.open_picker_open;
    flags[1] = &app.shell.export_picker_open;
    flags[2] = &app.shell.image_picker_open;
    flags[3] = &app.shell.image_ops_folder_picker_open;
    flags[4] = &app.shell.cache_picker_open;
    for (fi = 0; fi < sizeof flags / sizeof flags[0]; fi++) {
        *flags[fi] = true;
        file_frame_n(&app, ui, 3);
        file_key_mods(ui, CUI_KEY_V, CUI_MOD_PRIMARY);
        cmd = file_frame_cmd(&app, ui);
        file_release_mods(ui);
        YAMD_CHECK_INT(cmd, YAMD_CMD_NONE);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "# A\ntail");
        *flags[fi] = false;
        file_frame_n(&app, ui, 2);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-FILE-033: Ctrl+Click links (FR-MD-007). The rendered view reports the
 * link under the pointer; the app asks before opening external URLs and before
 * creating a missing local file, jumps to #headings inside the document,
 * opens an existing relative Markdown file, and honours a #fragment across
 * files. */
static void case_link_click(void) {
    /* FR-MD-007, FR-MD-016 */
    char dir[512], cfg[600], main_md[700], other_md[700], new_md[700];
    char main_text[512], other_text[256];
    char out[2048];
    yamd_app app;
    yamd_ui *ui;
    cui_ctx *ctx;
    cui_rect cr;
    double x, y, lx = 0.0, ly = 0.0;
    int found = 0;
    size_t target;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(main_md, sizeof main_md, "%s/main.md", dir);
    snprintf(other_md, sizeof other_md, "%s/other.md", dir);
    snprintf(new_md, sizeof new_md, "%s/new-note.md", dir);
    file_write_text(cfg, "{\n  \"auto_save_interval\": 0\n}\n");
    snprintf(main_text, sizeof main_text,
             "# Main\n\n## Secondary Heading\n\n[Open Link](https://example.com/x)\n");
    snprintf(other_text, sizeof other_text,
             "# Other\n\nText before.\n\n## Details\ntext after\n");
    file_write_text(main_md, main_text);
    file_write_text(other_md, other_text);

    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, main_md), 1);
    ui = yamd_ui_create(900, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    file_frame(&app, ui);
    file_frame(&app, ui);

    /* Find the rendered link through the same hit-test a click uses. */
    target = (size_t)(strstr(main_text, "Open Link") - main_text) + 3;
    for (y = 8.0; y < 260.0 && !found; y += 4.0) {
        for (x = 8.0; x < 700.0; x += 4.0) {
            size_t off = 0;
            if (yamd_doc_view_hit(&app.shell.view, x, y, &off) == 0 && off == target) {
                out[0] = '\0';
                if (yamd_doc_view_link_at(&app.shell.view, x, y, out, sizeof out)) {
                    found = 1;
                    lx = x;
                    ly = y;
                    break;
                }
            }
        }
    }
    YAMD_CHECK(found);
    YAMD_CHECK_STR(out, "https://example.com/x");

    /* A plain click only moves the caret; Ctrl+Click through CUI's real
     * pointer path reaches the link handler and asks before opening. */
    ctx = yamd_ui_ctx(ui);
    cr = cui_get_rect(ctx, (cui_id)app.shell.canvas_id);
    YAMD_CHECK(cr.w > 100.0f && cr.h > 100.0f);
    file_click_at(&app, ui, cr.x + (float)lx, cr.y + (float)ly);
    YAMD_CHECK_FALSE(app.shell.link_confirm_open);
    cui_input_key(ctx, CUI_KEY_NONE, true, CUI_MOD_CTRL);
    cui_input_mouse_move(ctx, cr.x + (float)lx, cr.y + (float)ly);
    file_frame_n(&app, ui, 2);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    file_frame(&app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    file_frame(&app, ui);
    cui_input_key(ctx, CUI_KEY_NONE, false, 0);
    file_frame(&app, ui);
    YAMD_CHECK(app.shell.link_confirm_open);
    YAMD_CHECK_INT(app.shell.link_confirm_kind, 1);
    YAMD_CHECK_STR(app.shell.link_confirm_url, "https://example.com/x");
    YAMD_CHECK_STR(yamd_ui_opened_url(ui), "");
    file_key(ui, CUI_KEY_ESCAPE);
    file_frame_n(&app, ui, 2);
    YAMD_CHECK_FALSE(app.shell.link_confirm_open);

    /* External URL: a confirmation is required; only accepting opens it. */
    app.shell.link_click_pending = 1;
    do { char *dst_p = app.shell.link_click_target; size_t mn = strlen("https://example.com/path?a=1"); if (mn >= sizeof app.shell.link_click_target) mn = sizeof app.shell.link_click_target - 1; memcpy(dst_p, "https://example.com/path?a=1", mn); dst_p[mn] = '\0'; } while (0);
    app.shell.link_confirm_open = false;
    file_frame(&app, ui);
    YAMD_CHECK(app.shell.link_confirm_open);
    YAMD_CHECK_INT(app.shell.link_confirm_kind, 1);
    YAMD_CHECK_STR(yamd_ui_opened_url(ui), "");
    YAMD_CHECK_STR(app.shell.link_confirm_url, "https://example.com/path?a=1");
    app.shell.link_confirm_open = false;
    app.shell.link_open_pending = 1;
    do { char *dst_p = app.shell.link_open_target; size_t mn = strlen("https://example.com/path?a=1"); if (mn >= sizeof app.shell.link_open_target) mn = sizeof app.shell.link_open_target - 1; memcpy(dst_p, "https://example.com/path?a=1", mn); dst_p[mn] = '\0'; } while (0);
    file_frame(&app, ui);
    YAMD_CHECK_STR(yamd_ui_opened_url(ui), "https://example.com/path?a=1");

    /* #heading anchor jumps within the active document. */
    yamd_doc_to_end(&app.doc);
    app.shell.link_click_pending = 1;
    do { char *dst_p = app.shell.link_click_target; size_t mn = strlen("#secondary-heading"); if (mn >= sizeof app.shell.link_click_target) mn = sizeof app.shell.link_click_target - 1; memcpy(dst_p, "#secondary-heading", mn); dst_p[mn] = '\0'; } while (0);
    file_frame(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret,
                   (int)(strstr(main_text, "## Secondary Heading") - main_text));

    /* Missing relative target asks before creating; accepting opens a new tab
     * at that path with an empty document. */
    app.shell.link_click_pending = 1;
    do { char *dst_p = app.shell.link_click_target; size_t mn = strlen("new-note.md#part"); if (mn >= sizeof app.shell.link_click_target) mn = sizeof app.shell.link_click_target - 1; memcpy(dst_p, "new-note.md#part", mn); dst_p[mn] = '\0'; } while (0);
    file_frame(&app, ui);
    YAMD_CHECK(app.shell.link_confirm_open);
    YAMD_CHECK_INT(app.shell.link_confirm_kind, 2);
    YAMD_CHECK(strstr(app.shell.link_confirm_path, "new-note.md") != NULL);
    app.shell.link_confirm_open = false;
    app.shell.link_create_pending = 1;
    do { char *dst_p = app.shell.link_create_path; size_t mn = strlen(app.shell.link_confirm_path); if (mn >= sizeof app.shell.link_create_path) mn = sizeof app.shell.link_create_path - 1; memcpy(dst_p, app.shell.link_confirm_path, mn); dst_p[mn] = '\0'; } while (0);
    file_frame(&app, ui);
    YAMD_CHECK_INT(yamd_app_tab_count(&app), 2);
    YAMD_CHECK_STR(app.doc.path, new_md);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "");

    /* Existing relative file opens in its own tab and jumps to the fragment. */
    YAMD_CHECK_INT(yamd_app_select_tab(&app, 0), 1);
    app.shell.link_click_pending = 1;
    do { char *dst_p = app.shell.link_click_target; size_t mn = strlen("other.md#details"); if (mn >= sizeof app.shell.link_click_target) mn = sizeof app.shell.link_click_target - 1; memcpy(dst_p, "other.md#details", mn); dst_p[mn] = '\0'; } while (0);
    file_frame(&app, ui);
    YAMD_CHECK_INT(app.tab_count >= 2, 1);
    YAMD_CHECK_STR(app.doc.path, other_md);
    YAMD_CHECK_INT((int)app.doc.caret,
                   (int)(strstr(other_text, "## Details") - other_text));

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* TC-FILE-034: spell checking (FR-FIND-005). Hunspell affix expansion, case
 * folding, suggestions, learned words, Markdown exclusions, settings
 * persistence, and the reading view's underline/replace/learn path. */
static void case_spell_check(void) {
    /* FR-FIND-005 */
    static const char kAff[] =
        "SET UTF-8\n"
        "PFX A Y 1\n"
        "PFX A 0 re .\n"
        "SFX D Y 1\n"
        "SFX D 0 ed .\n"
        "SFX S Y 2\n"
        "SFX S 0 s [^sx]\n"
        "SFX S 0 es [sx]\n";
    static const char kDic[] =
        "4\n"
        "hello\n"
        "walk/ADS\n"
        "box/S\n"
        "play/D\n";
    static const char kMarkdown[] =
        "mispell hello `mispell` $mispell$ <span data-x=\"mispell\"></span> "
        "[x](mispell)\n\n```\nmispell\n```\n\n中文\n";
    char dir[512], aff[600], dic[600], learned[700], md[700], cfg[600], err[256];
    char doc_path[700], missing[700], app_learned[700], word[64];
    char *p;
    size_t bytes_len = 0;
    yamd_spell *sp;
    yamd_spell *sp2;
    yamd_spell_suggestions sug;
    yamd_spell_ranges ranges;
    yamd_md_options mopts;
    yamd_md_document *mdoc;
    yamd_settings st, loaded;
    yamd_app app;
    yamd_ui *ui;
    yamd_shell_command cmd;
    size_t ss = 0, se = 0;
    int i, found, got;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(aff, sizeof aff, "%s/test.aff", dir);
    snprintf(dic, sizeof dic, "%s/test.dic", dir);
    snprintf(learned, sizeof learned, "%s/learned.txt", dir);
    snprintf(md, sizeof md, "%s/doc.md", dir);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(missing, sizeof missing, "%s/missing.dic", dir);
    snprintf(app_learned, sizeof app_learned, "%s/spell-learned.txt", dir);
    file_write_text(aff, kAff);
    file_write_text(dic, kDic);

    sp = yamd_spell_new();
    YAMD_CHECK(sp != NULL);
    err[0] = '\0';
    YAMD_CHECK_INT(yamd_spell_load(sp, dic, learned, err, sizeof err), 1);
    YAMD_CHECK_INT(yamd_spell_loaded(sp), 1);
    YAMD_CHECK_STR(yamd_spell_dictionary_path(sp), dic);
    YAMD_CHECK_INT(yamd_spell_check(sp, "hello", 5), 1);
    YAMD_CHECK_INT(yamd_spell_check(sp, "Hello", 5), 1);
    YAMD_CHECK_INT(yamd_spell_check(sp, "walked", 6), 1);
    YAMD_CHECK_INT(yamd_spell_check(sp, "rewalk", 6), 1);
    YAMD_CHECK_INT(yamd_spell_check(sp, "rewalked", 8), 1);
    YAMD_CHECK_INT(yamd_spell_check(sp, "walks", 5), 1);
    YAMD_CHECK_INT(yamd_spell_check(sp, "boxes", 5), 1);
    YAMD_CHECK_INT(yamd_spell_check(sp, "played", 6), 1);
    YAMD_CHECK_INT(yamd_spell_check(sp, "WALKED", 6), 1);
    YAMD_CHECK_INT(yamd_spell_check(sp, "hello's", 7), 1);
    YAMD_CHECK_INT(yamd_spell_check(sp, "hello\xE2\x80\x99s", 9), 1);
    YAMD_CHECK_INT(yamd_spell_check(sp, "helo", 4), 0);
    YAMD_CHECK_INT(yamd_spell_check(sp, "mispell", 7), 0);
    YAMD_CHECK_INT(yamd_spell_check(sp, "中文", 6), 1);

    memset(&sug, 0, sizeof sug);
    yamd_spell_suggest(sp, "helo", 4, &sug);
    found = 0;
    for (i = 0; i < sug.count; i++)
        if (strcmp(sug.words[i], "hello") == 0) found = 1;
    YAMD_CHECK_INT(found, 1);

    memset(&ranges, 0, sizeof ranges);
    YAMD_CHECK_INT(yamd_spell_check_text(sp, "Hello mispell", 13, &ranges), 1);
    YAMD_CHECK_INT((int)ranges.count, 1);
    if (ranges.count == 1) {
        YAMD_CHECK_INT((int)ranges.items[0].start, 6);
        YAMD_CHECK_INT((int)ranges.items[0].end, 13);
    }
    yamd_spell_ranges_free(&ranges);
    /* Curly punctuation right after a word must not extend the underlined range. */
    memset(&ranges, 0, sizeof ranges);
    YAMD_CHECK_INT(yamd_spell_check_text(sp, "Hello mispell\xE2\x80\x9C", 16, &ranges), 1);
    YAMD_CHECK_INT((int)ranges.count, 1);
    if (ranges.count == 1) {
        YAMD_CHECK_INT((int)ranges.items[0].start, 6);
        YAMD_CHECK_INT((int)ranges.items[0].end, 13);
    }
    yamd_spell_ranges_free(&ranges);
    YAMD_CHECK_INT(yamd_spell_word_at(sp, "Hello mispell", 13, 8, &ss, &se), 1);
    YAMD_CHECK_INT((int)ss, 6);
    YAMD_CHECK_INT((int)se, 13);

    file_write_text(md, kMarkdown);
    yamd_md_options_typora(&mopts);
    mdoc = yamd_md_parse(kMarkdown, strlen(kMarkdown), &mopts);
    YAMD_CHECK(mdoc != NULL);
    memset(&ranges, 0, sizeof ranges);
    YAMD_CHECK_INT(yamd_spell_check_markdown(sp, mdoc, kMarkdown, strlen(kMarkdown), &ranges), 1);
    YAMD_CHECK_INT((int)ranges.count, 1);
    if (ranges.count == 1) {
        YAMD_CHECK_INT((int)ranges.items[0].start, 0);
        YAMD_CHECK_INT((int)ranges.items[0].end, 7);
    }
    yamd_spell_ranges_free(&ranges);
    yamd_md_free(mdoc);

    YAMD_CHECK_INT(yamd_spell_learn(sp, "frobnicate", 10), 1);
    YAMD_CHECK_INT(yamd_spell_check(sp, "frobnicate", 10), 1);
    p = (char *)read_all_bytes(learned, &bytes_len);
    YAMD_CHECK(p != NULL && bytes_len > 0 && strstr(p, "frobnicate") != NULL);
    free(p);
    sp2 = yamd_spell_new();
    YAMD_CHECK(sp2 != NULL);
    YAMD_CHECK_INT(yamd_spell_load(sp2, dic, learned, err, sizeof err), 1);
    YAMD_CHECK_INT(yamd_spell_check(sp2, "frobnicate", 10), 1);
    YAMD_CHECK_INT(yamd_spell_load(sp2, missing, NULL, err, sizeof err), 0);
    YAMD_CHECK_INT(err[0] != '\0', 1);
    YAMD_CHECK_INT(yamd_spell_loaded(sp2), 0);
    yamd_spell_free(sp2);
    yamd_spell_free(sp);
    yamd_settings_defaults(&st);
    st.auto_save_interval = 0;
    st.spell_check = 1;
    do { char *dst_p = st.spell_dictionary; size_t mn = strlen(dic); if (mn >= sizeof st.spell_dictionary) mn = sizeof st.spell_dictionary - 1; memcpy(dst_p, dic, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_settings_save(&st, cfg), 1);
    YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
    YAMD_CHECK_INT(loaded.spell_check, 1);
    YAMD_CHECK_STR(loaded.spell_dictionary, dic);

    snprintf(doc_path, sizeof doc_path, "%s/main.md", dir);
    file_write_text(doc_path, "Hello mispell\n");
    yamd_app_init(&app);
    do { char *dst_p = app.settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app.settings_path) mn = sizeof app.settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(&app, doc_path), 1);
    YAMD_CHECK_INT(app.spell_loaded, 1);
    ui = yamd_ui_create(900, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    file_frame(&app, ui);
    file_frame(&app, ui);
    YAMD_CHECK_INT((int)app.shell.view.spell_count, 1);
    if (app.shell.view.spell_count == 1) {
        YAMD_CHECK_INT((int)app.shell.view.spell_spans[0].start, 6);
        YAMD_CHECK_INT((int)app.shell.view.spell_spans[0].end, 13);
    }

    /* Locate the rendered word through the same hit-test the context menu uses. */
    got = 0;
    for (int iy = 8; iy < 220 && !got; iy += 3) {
        for (int ix = 8; ix < 600 && !got; ix += 3) {
            size_t off = 0;
            if (yamd_doc_view_hit(&app.shell.view, ix, iy, &off) == 0 && off >= 6 && off <= 13) {
                word[0] = '\0';
                if (yamd_doc_view_misspelled_at(&app.shell.view, ix, iy, word, sizeof word, &ss,
                                                &se)) {
                    got = 1;
                    YAMD_CHECK_STR(word, "mispell");
                    YAMD_CHECK_INT((int)ss, 6);
                    YAMD_CHECK_INT((int)se, 13);
                }
            }
        }
    }
    YAMD_CHECK_INT(got, 1);

    /* Replace through the pending request the context menu fills, then undo. */
    do { char *dst_p = app.shell.spell_replace_word; size_t mn = strlen("mispell"); if (mn >= sizeof app.shell.spell_replace_word) mn = sizeof app.shell.spell_replace_word - 1; memcpy(dst_p, "mispell", mn); dst_p[mn] = '\0'; } while (0);
    do { char *dst_p = app.shell.spell_replace_with; size_t mn = strlen("misspell"); if (mn >= sizeof app.shell.spell_replace_with) mn = sizeof app.shell.spell_replace_with - 1; memcpy(dst_p, "misspell", mn); dst_p[mn] = '\0'; } while (0);
    app.shell.spell_replace_start = 6;
    app.shell.spell_replace_end = 13;
    app.shell.spell_replace_pending = 1;
    file_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "Hello misspell\n");
    YAMD_CHECK_INT((int)app.doc.caret, 14);
    file_key_mods(ui, CUI_KEY_Z, CUI_MOD_PRIMARY);
    cmd = file_frame_cmd(&app, ui);
    file_release_mods(ui);
    YAMD_CHECK_INT(cmd, YAMD_CMD_UNDO);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    file_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "Hello mispell\n");

    /* Learn word: persists to the learned file and clears the underline. */
    do { char *dst_p = app.shell.spell_learn_word; size_t mn = strlen("mispell"); if (mn >= sizeof app.shell.spell_learn_word) mn = sizeof app.shell.spell_learn_word - 1; memcpy(dst_p, "mispell", mn); dst_p[mn] = '\0'; } while (0);
    app.shell.spell_learn_pending = 1;
    file_frame(&app, ui);
    file_frame(&app, ui);
    p = (char *)read_all_bytes(app_learned, &bytes_len);
    YAMD_CHECK(p != NULL && strstr(p, "mispell") != NULL);
    free(p);
    YAMD_CHECK_INT((int)app.shell.view.spell_count, 0);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

static void case_window_quit_and_save_p0(void);

#if defined(_WIN32)
static int sec_everyone_sid(unsigned char *buf, DWORD *size) {
    *size = 64;
    return CreateWellKnownSid(WinWorldSid, NULL, buf, size) ? 1 : 0;
}

static int sec_current_user_sid(unsigned char *buf, DWORD *size) {
    HANDLE tok = NULL;
    DWORD len = 0;
    TOKEN_USER *tu;
    BOOL ok = 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return 0;
    GetTokenInformation(tok, TokenUser, NULL, 0, &len);
    if (len >= 512) { CloseHandle(tok); return 0; }
    ok = GetTokenInformation(tok, TokenUser, buf, 512, &len);
    CloseHandle(tok);
    if (!ok) return 0;
    tu = (TOKEN_USER *)buf;
    *size = GetLengthSid(tu->User.Sid);
    if (*size > 512) return 0;
    memmove(buf, tu->User.Sid, *size);
    return 1;
}

static int sec_apply_test_dacl(const char *path, int allow_everyone) {
    unsigned char user_buf[512], everyone_sid[64];
    DWORD user_len = 0, everyone_len = 0, acl_size;
    ACL *acl;
    SIZE_T sid_off;
    wchar_t wpath[1024];
    DWORD rc;
    PSID user_sid = NULL;

    if (!sec_current_user_sid(user_buf, &user_len)) return 0;
    if (!sec_everyone_sid(everyone_sid, &everyone_len)) return 0;
    user_sid = (PSID)user_buf;
    acl_size = (DWORD)sizeof(ACL) + (allow_everyone ? 2u : 1u) * (DWORD)sizeof(ACCESS_ALLOWED_ACE) +
               user_len + everyone_len;
    acl = (ACL *)malloc(acl_size);
    if (!acl || !InitializeAcl(acl, acl_size, ACL_REVISION)) { free(acl); return 0; }
    if (!AddAccessAllowedAceEx(acl, ACL_REVISION,
                               allow_everyone ? (CONTAINER_INHERIT_ACE | OBJECT_INHERIT_ACE) : 0,
                               FILE_ALL_ACCESS, user_sid)) { free(acl); return 0; }
    (void)sid_off;
    if (allow_everyone &&
        !AddAccessAllowedAceEx(acl, ACL_REVISION, CONTAINER_INHERIT_ACE | OBJECT_INHERIT_ACE,
                               GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE, (PSID)everyone_sid)) {
        free(acl);
        return 0;
    }
    MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, 1024);
    rc = SetNamedSecurityInfoW(wpath, SE_FILE_OBJECT,
                               DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                               NULL, NULL, acl, NULL);
    free(acl);
    return rc == ERROR_SUCCESS;
}

static int sec_dacl_allows_everyone(const char *path) {
    unsigned char everyone_sid[64];
    DWORD everyone_len = 0;
    wchar_t wpath[1024];
    PSECURITY_DESCRIPTOR sd = NULL;
    PACL dacl = NULL;
    DWORD rc, i;
    int allows = 1;

    if (!sec_everyone_sid(everyone_sid, &everyone_len)) return 1;
    MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, 1024);
    rc = GetNamedSecurityInfoW(wpath, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                               NULL, NULL, &dacl, NULL, &sd);
    if (rc != ERROR_SUCCESS || dacl == NULL) {
        if (sd) LocalFree(sd);
        return 1;
    }
    allows = 0;
    for (i = 0; i < dacl->AceCount; i++) {
        void *p = NULL;
        ACE_HEADER *hdr;
        if (GetAce(dacl, i, &p) && p) {
            hdr = (ACE_HEADER *)p;
            if (hdr->AceType == ACCESS_ALLOWED_ACE_TYPE) {
                ACCESS_ALLOWED_ACE *aa = (ACCESS_ALLOWED_ACE *)p;
                if (EqualSid((PSID)&aa->SidStart, (PSID)everyone_sid)) { allows = 1; break; }
            }
        }
    }
    LocalFree(sd);
    return allows;
}
#endif

/* TC-SEC-006 (NFR-SEC-006): saving a document preserves its permission bits
 * (POSIX mode / Windows DACL), and conflict backup copies plus recovery
 * snapshots stay readable only by the current user even in a shared folder. */
static void case_sec_file_permissions(void) {
    char dir[512], shared[600], orig[700], copy[700], rec[700], snap[800];
    char err[256];
    yamd_doc doc;
    yamd_doc_init(&doc);
    (void)yamd_fs_set(NULL);
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(shared, sizeof shared, "%s/shared", dir);
    snprintf(orig, sizeof orig, "%s/secret.md", shared);
    snprintf(copy, sizeof copy, "%s/secret (copy).md", shared);
    snprintf(rec, sizeof rec, "%s/shared/recovery", dir);
#if defined(_WIN32)
    YAMD_CHECK_INT(yamd_path_mkdir(shared), 0);
    YAMD_CHECK_INT(sec_apply_test_dacl(shared, 1), 1);
#else
    YAMD_CHECK_INT(mkdir(shared, 0777), 0);
#endif
    file_write_text(orig, "secret body\n");
    YAMD_CHECK_INT(yamd_file_open(&doc, orig, err, sizeof err), 1);
    YAMD_CHECK_INT(yamd_doc_set_text(&doc, "secret body edited\n", 19), 1);

#if defined(_WIN32)
    YAMD_CHECK_INT(sec_apply_test_dacl(orig, 0), 1);
    YAMD_CHECK_INT(sec_dacl_allows_everyone(orig), 0);
    YAMD_CHECK_INT(yamd_file_save(&doc, err, sizeof err), 1);
    YAMD_CHECK_INT(sec_dacl_allows_everyone(orig), 0);
#else
    {
        static const mode_t modes[] = { 0640, 0600, 0755 };
        size_t mi;
        mode_t old_umask = umask(022);
        for (mi = 0; mi < sizeof modes / sizeof modes[0]; mi++) {
            struct stat st;
            YAMD_CHECK_INT(chmod(orig, modes[mi]), 0);
            YAMD_CHECK_INT(yamd_doc_set_text(&doc, "mode preserve body\n", 19), 1);
            YAMD_CHECK_INT(yamd_file_save(&doc, err, sizeof err), 1);
            YAMD_CHECK_INT(stat(orig, &st), 0);
            YAMD_CHECK_INT((int)(st.st_mode & 0777), (int)modes[mi]);
        }
        umask(old_umask);
    }
#endif

    /* Conflict backup copy (save a copy): must be user-only. */
    YAMD_CHECK_INT(yamd_file_save_copy(&doc, copy, err, sizeof err), 1);
#if defined(_WIN32)
    YAMD_CHECK_INT(sec_dacl_allows_everyone(copy), 0);
#else
    {
        struct stat st;
        mode_t old_umask = umask(022);
        YAMD_CHECK_INT(yamd_file_save_copy(&doc, copy, err, sizeof err), 1);
        umask(old_umask);
        YAMD_CHECK_INT(stat(copy, &st), 0);
        YAMD_CHECK_INT((int)(st.st_mode & 077), 0);
    }
#endif

    /* Recovery snapshot: must be user-only. */
    YAMD_CHECK_INT(yamd_recovery_write(rec, &doc, 123.0, err, sizeof err), 1);
    YAMD_CHECK_INT(yamd_recovery_file_path(rec, orig, snap, sizeof snap), 1);
#if defined(_WIN32)
    YAMD_CHECK_INT(sec_dacl_allows_everyone(snap), 0);
#else
    {
        struct stat st;
        YAMD_CHECK_INT(stat(snap, &st), 0);
        YAMD_CHECK_INT((int)(st.st_mode & 077), 0);
    }
#endif

    yamd_fixture_doc_dispose(&doc);
    yamd_test_temp_cleanup(dir);
}

/* TC-SEC-005 (NFR-SEC-005): run logs and crash notes written while opening,
 * editing and opening links in a document never contain body text or link URL
 * strings from the document. */
static void case_sec_log_no_content(void) {
    static const char kBodyCanary[] = "CANARY_BODY_7F3A9C4E";
    static const char kUrlCanary[] = "CANARY_URL_2B8D5F1A";
    static const char kUrl[] = "https://example.invalid/CANARY_URL_2B8D5F1A";
    char dir[512], cfg[600], mdpath[700], logp[700], err[256], *buf = NULL;
    long size = 0;
    FILE *f = NULL;
    yamd_app app;
    yamd_ui *ui = NULL;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    snprintf(mdpath, sizeof mdpath, "%s/note.md", dir);
    snprintf(logp, sizeof logp, "%s/run.log", dir);
    file_write_text(cfg, "{\n  \"auto_save_interval\": 0\n}\n");
    {
        char md[1024];
        snprintf(md, sizeof md, "# Secret\n\n%s private sentence\n\n[go](%s)\n", kBodyCanary, kUrl);
        file_write_text(mdpath, md);
    }

    YAMD_CHECK_INT(yamd_log_open(logp), 1);
    yamd_app_init(&app);
    snprintf(app.settings_path, sizeof app.settings_path, "%s", cfg);
    YAMD_CHECK_INT(yamd_app_start(&app, mdpath), 1);
    ui = yamd_ui_create(900, 700, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (ui) {
        file_frame(&app, ui);
        file_frame(&app, ui);
        app.shell.link_open_pending = 1;
        snprintf(app.shell.link_open_target, sizeof app.shell.link_open_target, "%s", kUrl);
        file_frame(&app, ui);
        YAMD_CHECK_STR(yamd_ui_opened_url(ui), kUrl);
        YAMD_CHECK_STR(app.message, "Opened link");
    }
    yamd_log_write(YAMD_LOG_INFO, "save: duration_ms=3 error=0");
    yamd_log_crash_note("Save", "errno=5");
    yamd_app_free(&app);
    if (ui) yamd_ui_destroy(ui);
    yamd_log_close();

    f = yamd_path_fopen(logp, "rb");
    YAMD_CHECK(f != NULL);
    if (f) {
        fseek(f, 0, SEEK_END);
        size = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (size > 0 && size < 16 * 1024 * 1024) {
            buf = (char *)malloc((size_t)size + 1);
            if (buf && fread(buf, 1, (size_t)size, f) == (size_t)size) {
                buf[size] = '\0';
                YAMD_CHECK(strstr(buf, "link:") != NULL);
                YAMD_CHECK(strstr(buf, "crash: version=") != NULL);
                YAMD_CHECK(strstr(buf, kBodyCanary) == NULL);
                YAMD_CHECK(strstr(buf, kUrlCanary) == NULL);
            } else {
                YAMD_CHECK(0);
            }
        } else {
            YAMD_CHECK(0);
        }
        free(buf);
        fclose(f);
    }
    (void)err;
    yamd_test_temp_cleanup(dir);
}

static const yamd_test_case k_cases[] = {
    { "TC-FILE-M0-001", "往返：打开、不修改、保存后逐字节一致", 1, case_round_trip },
    { "TC-FILE-M0-002", "BOM：读入时剥离，保存时回到原位", 1, case_bom_round_trip },
    /* The M1 number for the same behavior (AC-M1-1); the M0 case above is
     * the implementation, not a second copy. */
    { "TC-TXT-013", "BOM：读入时剥离，保存时回到原位", 1, case_bom_round_trip },
    { "TC-FILE-M0-003", "不存在的文件：读取失败并给出原因", 1, case_missing_file },
    { "TC-FILE-M0-004", "写入失败：原文件不变，文档保持未保存状态", 1, case_failed_save_keeps_original },
    { "TC-FILE-M0-005", "文件名：从任意路径取出基名", 1, case_base_name },
    { "TC-FILE-M0-006", "替换失败：不留下临时文件，原文件不变", 1, case_failed_replace_cleans_up },
    { "TC-TXT-014", "编码往返：GB18030、Big5、Shift_JIS 读入后按原编码保存", 1, case_encoding_roundtrip },
    { "TC-TXT-014-EOL", "无修改往返：四种编码 × LF/CRLF/CR 逐字节一致", 1, case_eol_roundtrip },
    { "TC-FILE-001", "换行符识别：混合换行的文件取占多数的风格，CRLF 算一次", 1, case_eol_majority },
    { "TC-FILE-002", "无修改往返：三种编码 × 三种换行符打开保存逐字节一致", 5, case_lossless_matrix },
    { "TC-FILE-003", "保存中途终止：临时文件写完与写一半时终止进程，原文件完整", 5, case_save_killed_process },
    { "TC-FILE-004", "目录只读：保存失败并提示，原文件不变，文档保持未保存", 5, case_readonly_destination },
    { "TC-FILE-005", "磁盘写满：写临时文件失败后不留残片，原文件不变", 1, case_disk_full },
    { "TC-FILE-006", "外部修改（无冲突）：2 秒内自动重新载入并提示，有未保存修改时不重载", 5, case_external_autoreload },
    { "TC-FILE-007", "外部修改（有冲突）：保存弹出三个选择，选择前文件不变，三种选择各自生效", 5, case_external_conflict },
    { "TC-FILE-008", "恢复快照：未保存修改立即写快照并每 10 秒刷新，强杀子进程后重新启动恢复内容并可保存", 5, case_recovery_snapshot },
    { "TC-FILE-009", "定时自动保存：配置间隔到期写入文件、清除快照、不覆盖外部修改、间隔 0 关闭", 3, case_autosave_interval },
    { "TC-FILE-010", "标签页：打开两文件出现两标签、切换保留文档、关闭有修改的标签先询问（Esc/不保存/保存）", 3, case_tabs },
    { "TC-FILE-010b", "标签拖动排序：真实指针拖拽左右移动、槽位文档与滚动随行、活动标签跟随、API 与原位/非法参数", 3, case_tab_drag_reorder },
    { "TC-FILE-011", "会话恢复：三文档、活动标签与滚动位置退出重开恢复，损坏会话忽略，命令行路径不恢复旧会话", 5, case_session_restore },
    { "TC-FILE-011b", "会话延迟后台写盘：2 秒静默后写、连续变化重置延迟、窗口几何与侧边栏随会话恢复、退出写最终态", 5, case_session_delayed_write },
    { "TC-FILE-011c", "侧边栏控件：宽窗口分栏与拖动改宽、导航点击与快捷键切面板、窄窗口覆盖不挤画布且拦截侧栏内点击、状态随会话恢复", 5, case_sidebar_controls },
    { "TC-FILE-012", "工作区与文件面板：排序/过滤/隐藏/全部文件/展开保持扫描，真实点击树节点打开文件、展开文件夹、过滤输入", 3, case_workspace_tree },
    { "TC-FILE-012b", "文件树变更检查：2 秒内新建文件出现、删除消失、展开状态保持", 3, case_workspace_change_refresh },
    { "TC-FILE-013", "大纲面板：列出全部标题、点击滚动到标题并移动光标、编辑后刷新、源码模式跳转", 3, case_outline_panel },
    { "TC-FILE-017", "搜索面板：跨文件字面搜索、区分大小写/全词选项、数量与截断、点击结果打开文件并定位匹配", 3, case_search_panel },
    { "TC-FILE-014", "快速打开：模糊匹配评分、Ctrl+P 对话框列出文件、输入过滤、回车/下键打开与 Esc 关闭", 3, case_quick_open },
    { "TC-FILE-015", "命令行启动：存在路径打开、不存在路径新建并保存、--new 跳过会话、--reopen-file 跳过恢复快照", 5, case_command_line_start },
    { "TC-FILE-016", "只读模式：只读文件自动禁用修改命令与输入、导航与选区可用、Ctrl+Alt+R 切换", 3, case_read_only_mode },
    { "TC-FILE-018", "打开与另存为对话框：Ctrl+O 选文件打开、Esc 取消、Save As 改名保存并更新路径与保存状态", 3, case_open_save_as_dialogs },
    { "TC-FILE-019", "重新打开已关闭的标签：Ctrl+Shift+T 后进先出重开、丢弃修改后加载磁盘版本、关闭最后标签后仍可重开", 3, case_reopen_closed_tab },
    { "TC-FILE-020", "新建窗口：Ctrl+Shift+N 启动独立进程、失败报告且不改当前窗口、新窗口不读写会话文件", 3, case_new_window },
    { "TC-FILE-021", "文件树操作：新建文件/文件夹、重命名、复制、移到废纸篓、复制路径、文件管理器显示、在新窗口打开与撤销最后一次操作", 3, case_file_tree_operations },
    { "TC-FILE-022", "文件选择器：Open 的 All files 切换可打开非 Markdown 文件；Save As 覆盖需二次确认（Replace），Esc 取消不写", 3, case_file_dialog_extras },
    { "TC-FILE-023", "新建与新建标签页：Ctrl+N / Ctrl+Alt+T 新建未命名标签并保留原标签内容", 3, case_new_tab_command },
    { "TC-FILE-024", "恢复快照后台写线程：多标签快照排队落盘与移除、1 MB 序列化 UI 耗时中位 ≤2 ms", 5, case_recovery_writer },
    { "TC-FILE-025", "故障矩阵：替换阶段网络断开 I/O 失败与目标文件被独占锁定，原文件完整、无临时残留、修改状态保留", 5, case_save_fault_lock_and_disconnect },
    { "TC-FILE-026", "无损往返：UTF-8/CRLF 与 GB18030 文档编辑一处保存后除插入字节外逐字节一致", 5, case_one_edit_round_trip },
    { "TC-FILE-027", "大文档后台保存：命令提交后异步落盘、完成后清修改标记与快照、保存期间新编辑保留、异步失败报告、退出前冲刷", 5, case_background_save },
    { "TC-FILE-028", "后台任务：任务队列顺序与轮询、可取消扫描/搜索、工作区旧根扫描丢弃、搜索旧查询结果丢弃", 3, case_background_tasks },
    { "TC-FILE-029", "大纲后台重建：帧内只提交不解析、连续编辑收敛到最新标题、切标签取消旧任务、源码模式不触发 UI 线程解析", 3, case_outline_background },
    { "TC-FILE-030", "大纲折叠/扁平与拖动重排：折叠隐藏子标题且重建与切换保留规则、Flat 去缩进并保留折叠、拖到前后移动整节源码单步撤销、只读拒绝", 3, case_outline_collapse_flat_drag },
    { "TC-FILE-031", "UTF-8 路径读写：中文目录/文件名存在时打开改保存、独占新建/删除/移动/列表、应用启动打开与另存中文路径、缺失中文路径报不存在", 5, case_utf8_paths },
    { "TC-FILE-032", "文件选择器打开期间键盘属于选择器：Ctrl+V/B/Z 不触发文档命令、保存对话框粘贴不会改写文档，关闭后快捷键恢复", 3, case_picker_modal_shortcuts },
    { "TC-FILE-033", "Ctrl+Click 链接：命中渲染链接、外链确认后打开、#锚点跳转、缺失文件确认创建、相对文件带锚点打开", 3, case_link_click },
    { "TC-FILE-034", "拼写检查：Hunspell 词缀/大小写/建议/学习、Markdown 跳过代码公式HTML链接、设置持久化、视图波浪线与替换撤销", 2, case_spell_check },
    { "TC-FILE-035", "P0 保存与关闭策略：无路径Ctrl+S走另存、写入失败回调留弹窗并报错、窗口关闭逐个询问脏标签且Cancel中止/Don't Save不残留", 3,
      case_window_quit_and_save_p0 },
    { "TC-SEC-006", "安全-权限：保存不改文档权限位/DACL，备份与恢复快照仅当前用户可读（NFR-SEC-006）", 5, case_sec_file_permissions },
    { "TC-SEC-005", "安全-日志：运行日志与崩溃备注不含文档正文或链接 URL 内容（NFR-SEC-005）", 3, case_sec_log_no_content },
    { "TC-TXT-014-EDGE", "编码边界：空输入、非法字节与不可映射字符都被拒绝", 1, case_encoding_errors },
    { "TC-TXT-014-OOM", "编码分配失败：部分缓冲区释放，输出保持为空", 1, case_encoding_oom },
#if defined(_WIN32)
    { "TC-TXT-014-WINAPI", "Win32 API 失败：第二次转换与空结果错误被清理", 1, case_winapi_failures }
#endif
};

static void case_window_quit_and_save_p0(void) {
    char dir[512], a[600], b[600], bad[900];
    char err[512];
    yamd_app app;
    yamd_ui *ui;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(a, sizeof a, "%s/a.md", dir);
    snprintf(b, sizeof b, "%s/b.md", dir);
    snprintf(bad, sizeof bad, "%s/no_such_subdir/file.md", dir);
    file_write_text(a, "alpha\n");
    file_write_text(b, "beta\n");

    yamd_app_init(&app);
    app.settings_path[0] = '\0';
    app.session_path[0] = '\0';
    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }

    /* Pathless Ctrl+S opens Save As instead of failing with a "no path" note. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "untitled body\n", 14), 1);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SAVE), 1);
    YAMD_CHECK_INT(app.shell.save_as_picker_open, 1);
    YAMD_CHECK_STR(app.message, "");

    /* A failed write through the picker's confirm hook returns false and hands
     * an error message back for display inside the dialog; path is unchanged. */
    err[0] = '\0';
    YAMD_CHECK(app.shell.save_as_confirm != NULL);
    if (app.shell.save_as_confirm) {
        int ok = app.shell.save_as_confirm(app.shell.save_as_confirm_user, bad, err,
                                           sizeof err);
        YAMD_CHECK(!ok);
        YAMD_CHECK(err[0] != '\0');
        YAMD_CHECK(app.doc.path == NULL);
    }
    app.shell.save_as_picker_open = false;
    yamd_app_free(&app);
    yamd_ui_destroy(ui);

    /* Two dirty tabs: window quit asks one by one, Cancel keeps everything. */
    {
        yamd_app app2;
        yamd_ui *ui2;

        yamd_app_init(&app2);
        app2.settings_path[0] = '\0';
        app2.session_path[0] = '\0';
        YAMD_CHECK_INT(yamd_app_start(&app2, a), 1);
        ui2 = yamd_ui_create(800, 600, 1.0f);
        YAMD_CHECK(ui2 != NULL);
        if (!ui2) {
            yamd_app_free(&app2);
            yamd_test_temp_cleanup(dir);
            return;
        }
        file_frame_n(&app2, ui2, 2);
        yamd_doc_to_end(&app2.doc);
        YAMD_CHECK(yamd_doc_insert(&app2.doc, " dirty-a", 8));
        YAMD_CHECK_INT(yamd_app_open(&app2, b), 1);
        file_frame_n(&app2, ui2, 2);
        yamd_doc_to_end(&app2.doc);
        YAMD_CHECK(yamd_doc_insert(&app2.doc, " dirty-b", 8));
        YAMD_CHECK_INT(yamd_app_tab_count(&app2), 2);

        YAMD_CHECK_INT(yamd_app_request_quit(&app2), 1);
        YAMD_CHECK_FALSE(app2.quit);
        YAMD_CHECK(app2.shell.close_prompt_open);
        YAMD_CHECK(app2.shell.close_prompt_for_window == 1);
        YAMD_CHECK_INT(app2.close_pending_tab, 0);

        app2.shell.close_choice = YAMD_CLOSE_CANCEL;
        file_frame_n(&app2, ui2, 1);
        YAMD_CHECK_FALSE(app2.quit);
        YAMD_CHECK_FALSE(app2.shell.close_prompt_open);

        /* Quit again, Don't Save on both prompts -> window quits, edits marked
         * clean so closing never leaves a recovery snapshot behind. */
        YAMD_CHECK_INT(yamd_app_request_quit(&app2), 1);
        YAMD_CHECK(app2.shell.close_prompt_open);
        app2.shell.close_choice = YAMD_CLOSE_DISCARD;
        file_frame_n(&app2, ui2, 1);
        YAMD_CHECK_FALSE(app2.quit);
        YAMD_CHECK(app2.shell.close_prompt_open);
        YAMD_CHECK_INT(app2.close_pending_tab, 1);
        app2.shell.close_choice = YAMD_CLOSE_DISCARD;
        file_frame_n(&app2, ui2, 1);
        YAMD_CHECK(app2.quit);
        YAMD_CHECK_FALSE(app2.shell.close_prompt_open);
        YAMD_CHECK_INT(app2.doc.modified, 0);
        YAMD_CHECK(file_has_text(a, "alpha\n"));
        YAMD_CHECK(file_has_text(b, "beta\n"));

        yamd_app_free(&app2);
        yamd_ui_destroy(ui2);
    }
    yamd_test_temp_cleanup(dir);
}

const yamd_test_suite yamd_suite_file = { "file", k_cases, (int)(sizeof k_cases / sizeof k_cases[0]) };
