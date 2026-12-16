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
#include "service/file.h"
#include "shell/app.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

/* TC-FILE-006: an unmodified document reloads when the file changes on disk,
 * within the two-second poll; a document with unsaved edits is left alone and
 * waits for the save-time conflict. The first half pins down the identity and
 * digest check on the memory file system, the second runs the poll on a real
 * file and a clock the test advances by hand (fixture clock). */
static void case_external_autoreload(void) {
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
    snprintf(app.settings_path, sizeof app.settings_path, "%s", cfg);
    YAMD_CHECK_INT(yamd_app_start(&app, path), 1);
    YAMD_CHECK_INT(app.doc.eol, YAMD_EOL_CRLF);
    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (ui) {
        file_frame(&app, ui); /* clean: no snapshot yet */
        YAMD_CHECK_FALSE(yamd_recovery_find(recdir, path, &(yamd_recovery_snapshot){0}));
        yamd_doc_to_end(&app.doc);
        YAMD_CHECK(yamd_doc_insert(&app.doc, "A", 1));
        file_frame(&app, ui); /* first dirty frame writes at once */
        YAMD_CHECK(file_snapshot_text(recdir, path, snap_text, sizeof snap_text));
        YAMD_CHECK_STR(snap_text, "one\r\ntwo\r\nA");
        /* More edits inside the 10 s window are not snapshotted yet. */
        YAMD_CHECK(yamd_doc_insert(&app.doc, "B", 1));
        yamd_fixture_clock_advance(5.0);
        file_frame(&app, ui);
        YAMD_CHECK(file_snapshot_text(recdir, path, snap_text, sizeof snap_text));
        YAMD_CHECK_STR(snap_text, "one\r\ntwo\r\nA");
        /* Crossing the 10 s boundary refreshes it with the latest buffer. */
        yamd_fixture_clock_advance(5.1);
        file_frame(&app, ui);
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
    snprintf(app.settings_path, sizeof app.settings_path, "%s", cfg);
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
        snprintf(app.settings_path, sizeof app.settings_path, "%s", untitled_cfg);
        YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
        ui = yamd_ui_create(800, 600, 1.0f);
        if (ui) {
            file_frame(&app, ui);
            YAMD_CHECK(yamd_doc_insert(&app.doc, "untitled draft", 14));
            file_frame(&app, ui);
            YAMD_CHECK(file_snapshot_text(urecdir, "", snap_text, sizeof snap_text));
            YAMD_CHECK_STR(snap_text, "untitled draft");
        }
        yamd_app_free(&app);
        if (ui) yamd_ui_destroy(ui);
        yamd_app_init(&app);
        snprintf(app.settings_path, sizeof app.settings_path, "%s", untitled_cfg);
        YAMD_CHECK_INT(yamd_app_start(&app, NULL), 1);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "untitled draft");
        YAMD_CHECK(app.doc.path == NULL);
        YAMD_CHECK_INT(app.recovered, 1);
        YAMD_CHECK(strstr(yamd_app_title(&app), "Untitled (Recovered)") != NULL);
        yamd_app_free(&app);
        yamd_test_temp_cleanup(udir);
    }

    (void)err;
    yamd_test_temp_cleanup(dir);
}

/* TC-FILE-009: timed autosave writes the open file when the configured
 * interval elapses, resets for the next dirty period, clears the recovery
 * snapshot on success, never overwrites an externally changed file, and an
 * interval of 0 disables it. The clock is advanced by hand. */
static void case_autosave_interval(void) {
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
    snprintf(app.settings_path, sizeof app.settings_path, "%s", cfg);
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
        snprintf(app.settings_path, sizeof app.settings_path, "%s", cfg0);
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
    { "TC-TXT-014-EDGE", "编码边界：空输入、非法字节与不可映射字符都被拒绝", 1, case_encoding_errors },
    { "TC-TXT-014-OOM", "编码分配失败：部分缓冲区释放，输出保持为空", 1, case_encoding_oom },
#if defined(_WIN32)
    { "TC-TXT-014-WINAPI", "Win32 API 失败：第二次转换与空结果错误被清理", 1, case_winapi_failures }
#endif
};

const yamd_test_suite yamd_suite_file = { "file", k_cases, (int)(sizeof k_cases / sizeof k_cases[0]) };
