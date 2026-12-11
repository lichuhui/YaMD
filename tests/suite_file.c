/* File cases: reading, the BOM, newline style, the atomic save that keeps the
 * original intact when a write fails (docs/04 §4.7.2, docs/05 NFR-STAB-009),
 * and the M1 encoding round trip (TC-TXT-014, NFR-COMPAT-008). Recovery
 * snapshots and external-change detection are M5's.
 */
#include "test.h"

#include "fixtures/fixture_doc.h"
#include "fixtures/fixture_memfs.h"
#include "service/file.h"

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
    { "TC-TXT-014-EDGE", "编码边界：空输入、非法字节与不可映射字符都被拒绝", 1, case_encoding_errors },
    { "TC-TXT-014-OOM", "编码分配失败：部分缓冲区释放，输出保持为空", 1, case_encoding_oom },
#if defined(_WIN32)
    { "TC-TXT-014-WINAPI", "Win32 API 失败：第二次转换与空结果错误被清理", 1, case_winapi_failures }
#endif
};

const yamd_test_suite yamd_suite_file = { "file", k_cases, (int)(sizeof k_cases / sizeof k_cases[0]) };
