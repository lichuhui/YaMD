/* File cases for M0: reading, the BOM, newline style, and the atomic save that
 * keeps the original intact when a write fails (docs/04 §4.7.2,
 * docs/05 NFR-STAB-009). The recovery snapshot, external-change detection and
 * encodings beyond UTF-8 are M5's (docs/06 §6.5.6).
 */
#include "test.h"

#include "fixtures/fixture_doc.h"
#include "fixtures/fixture_memfs.h"
#include "service/file.h"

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

static const yamd_test_case k_cases[] = {
    { "TC-FILE-M0-001", "往返：打开、不修改、保存后逐字节一致", 1, case_round_trip },
    { "TC-FILE-M0-002", "BOM：读入时剥离，保存时回到原位", 1, case_bom_round_trip },
    { "TC-FILE-M0-003", "不存在的文件：读取失败并给出原因", 1, case_missing_file },
    { "TC-FILE-M0-004", "写入失败：原文件不变，文档保持未保存状态", 1, case_failed_save_keeps_original },
    { "TC-FILE-M0-005", "文件名：从任意路径取出基名", 1, case_base_name },
    { "TC-FILE-M0-006", "替换失败：不留下临时文件，原文件不变", 1, case_failed_replace_cleans_up }
};

const yamd_test_suite yamd_suite_file = { "file", k_cases, (int)(sizeof k_cases / sizeof k_cases[0]) };
