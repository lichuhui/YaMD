/* FR-FILE-018 recent files core tests: MRU order/dedup, pinning, clearing,
 * capacity eviction, save_history opt-out, JSON round-trip and atomic errors. */
#include "test.h"

#include "service/recent_files.h"

#include <stdio.h>
#include <string.h>

static int index_of_exact(const yamd_recent_files *rf, const char *path) {
    int i, n = rf ? rf->count : 0;
    for (i = 0; i < n; i++) {
        const char *p = yamd_recent_files_path_at(rf, i);
        if (p && strcmp(p, path) == 0) return i;
    }
    return -1;
}

static void check_paths(const yamd_recent_files *rf, const char *const *expected, int count) {
    int i;
    YAMD_CHECK_INT(rf ? rf->count : -1, count);
    for (i = 0; i < count; i++) {
        YAMD_CHECK_STR(yamd_recent_files_path_at(rf, i), expected[i]);
    }
}

static void check_pinned_flags(const yamd_recent_files *rf, const int *expected, int count) {
    int i;
    for (i = 0; i < count; i++) {
        YAMD_CHECK_INT(yamd_recent_files_pinned_at(rf, i), expected[i]);
    }
}

static int grouped_pinned_first(const yamd_recent_files *rf) {
    int i, seen_unpinned = 0, n = rf ? rf->count : 0;
    for (i = 0; i < n; i++) {
        int p = yamd_recent_files_pinned_at(rf, i);
        if (p != 0 && p != 1) return 0;
        if (p) {
            if (seen_unpinned) return 0;
        } else {
            seen_unpinned = 1;
        }
    }
    return 1;
}

static void case_mru_add_and_dedup(void) {
    /* FR-FILE-018 */
    yamd_recent_files rf, before;
    static const char *const k_mru[] = { "c.md", "b.md", "a.md" };
    static const char *const k_mru2[] = { "b.md", "c.md", "a.md" };
    char max_ok[YAMD_RECENT_PATH_MAX];
    char too_long[YAMD_RECENT_PATH_MAX + 1];
    char much_longer[YAMD_RECENT_PATH_MAX + 64];

    yamd_recent_files_init(NULL);
    yamd_recent_files_init(&rf);
    YAMD_CHECK_INT(rf.count, 0);
    YAMD_CHECK_INT(rf.save_history, 1);
    YAMD_CHECK(yamd_recent_files_path_at(&rf, 0) == NULL);

    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "a.md"), 1);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "b.md"), 1);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "c.md"), 1);
    check_paths(&rf, k_mru, 3);

    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "b.md"), 1);
    YAMD_CHECK_INT(rf.count, 3);
    check_paths(&rf, k_mru2, 3);

    /* ASCII case-insensitive identity, first stored spelling kept. */
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "/Docs/Note.md"), 1);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "/docs/note.md"), 1);
    YAMD_CHECK_INT(rf.count, 4);
    YAMD_CHECK_STR(yamd_recent_files_path_at(&rf, 0), "/Docs/Note.md");

    /* Separators are not normalized; non-ASCII UTF-8 bytes compare exactly. */
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "dir/file.md"), 1);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "dir\\file.md"), 1);
    YAMD_CHECK(yamd_recent_files_path_at(&rf, 0) != NULL);
    YAMD_CHECK(yamd_recent_files_path_at(&rf, 1) != NULL);
    YAMD_CHECK(yamd_recent_files_path_at(&rf, 0) != NULL &&
               yamd_recent_files_path_at(&rf, 1) != NULL &&
               strcmp(yamd_recent_files_path_at(&rf, 0),
                      yamd_recent_files_path_at(&rf, 1)) != 0);
    {
        int n0 = rf.count;
        YAMD_CHECK_INT(yamd_recent_files_add(&rf, "/tmp/\xC3\xA4.md"), 1); /* U+00E4 */
        YAMD_CHECK_INT(yamd_recent_files_add(&rf, "/tmp/\xC3\x84.md"), 1); /* U+00C4 */
        YAMD_CHECK_INT(rf.count, n0 + 2);
    }

    memcpy(&before, &rf, sizeof rf);
    YAMD_CHECK_INT(yamd_recent_files_add(NULL, "x.md"), 0);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, NULL), 0);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, ""), 0);
    YAMD_CHECK_MEM(&rf, &before, sizeof rf);

    /* Length YAMD_RECENT_PATH_MAX - 1 fits with NUL; >= MAX is rejected whole. */
    memset(max_ok, 'm', YAMD_RECENT_PATH_MAX - 1);
    max_ok[YAMD_RECENT_PATH_MAX - 1] = '\0';
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, max_ok), 1);
    YAMD_CHECK(yamd_recent_files_path_at(&rf, 0) != NULL);
    if (yamd_recent_files_path_at(&rf, 0)) {
        YAMD_CHECK_INT((long long)strlen(yamd_recent_files_path_at(&rf, 0)),
                       YAMD_RECENT_PATH_MAX - 1);
        YAMD_CHECK_STR(yamd_recent_files_path_at(&rf, 0), max_ok);
    }

    memcpy(&before, &rf, sizeof rf);
    memset(too_long, 'x', YAMD_RECENT_PATH_MAX);
    too_long[YAMD_RECENT_PATH_MAX] = '\0';
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, too_long), 0);
    memset(much_longer, 'y', sizeof much_longer - 1);
    much_longer[sizeof much_longer - 1] = '\0';
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, much_longer), 0);
    YAMD_CHECK_MEM(&rf, &before, sizeof rf);
}

static void case_pin_and_clear(void) {
    /* FR-FILE-018 */
    yamd_recent_files rf;
    static const char *const k_p1[] = { "b", "c", "a" };
    static const int k_pf1[] = { 1, 0, 0 };
    static const char *const k_p2[] = { "c", "b", "a" };
    static const int k_pf2[] = { 1, 1, 0 };
    static const char *const k_p3[] = { "b", "c", "d", "a" };
    static const int k_pf3[] = { 1, 1, 0, 0 };
    static const char *const k_p4[] = { "c", "b", "d", "a" };
    static const int k_pf4[] = { 1, 0, 0, 0 };
    static const char *const k_c1[] = { "c" };

    yamd_recent_files_init(&rf);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "a"), 1);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "b"), 1);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "c"), 1);

    YAMD_CHECK_INT(yamd_recent_files_pin(&rf, "b", 1), 1);
    check_paths(&rf, k_p1, 3);
    check_pinned_flags(&rf, k_pf1, 3);

    YAMD_CHECK_INT(yamd_recent_files_pin(&rf, "c", 1), 1);
    check_paths(&rf, k_p2, 3);
    check_pinned_flags(&rf, k_pf2, 3);

    /* New unpinned goes after pinned group; re-adding pinned b moves to pin head. */
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "d"), 1);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "b"), 1);
    check_paths(&rf, k_p3, 4);
    check_pinned_flags(&rf, k_pf3, 4);
    YAMD_CHECK(grouped_pinned_first(&rf));

    YAMD_CHECK_INT(yamd_recent_files_pin(&rf, "b", 7), 1);
    YAMD_CHECK_INT(yamd_recent_files_pinned_at(&rf, 0), 1);
    check_paths(&rf, k_p3, 4);

    YAMD_CHECK_INT(yamd_recent_files_pin(&rf, "b", 0), 1);
    check_paths(&rf, k_p4, 4);
    check_pinned_flags(&rf, k_pf4, 4);

    /* Clear unpinned only: returns removed count and preserves pinned. */
    YAMD_CHECK_INT(yamd_recent_files_clear(&rf, 0), 3);
    check_paths(&rf, k_c1, 1);
    check_pinned_flags(&rf, k_pf1, 1);
    YAMD_CHECK_INT(yamd_recent_files_clear(&rf, 0), 0);
    check_paths(&rf, k_c1, 1);

    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "y"), 1);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "z"), 1);
    YAMD_CHECK_INT(rf.count, 3);
    YAMD_CHECK(grouped_pinned_first(&rf));
    YAMD_CHECK_INT(yamd_recent_files_clear(&rf, 1), 3);
    YAMD_CHECK_INT(rf.count, 0);
    YAMD_CHECK(yamd_recent_files_path_at(&rf, 0) == NULL);
    YAMD_CHECK_INT(yamd_recent_files_clear(&rf, 1), 0);

    /* Not found, NULL arguments, and remove compaction. */
    YAMD_CHECK_INT(yamd_recent_files_pin(&rf, "missing", 1), 0);
    YAMD_CHECK_INT(yamd_recent_files_pin(&rf, "missing", 0), 0);
    YAMD_CHECK_INT(yamd_recent_files_remove(&rf, "missing"), 0);
    YAMD_CHECK_INT(yamd_recent_files_pin(&rf, NULL, 1), 0);
    YAMD_CHECK_INT(yamd_recent_files_remove(&rf, NULL), 0);
    YAMD_CHECK_INT(yamd_recent_files_pin(NULL, "a", 1), 0);
    YAMD_CHECK_INT(yamd_recent_files_remove(NULL, "a"), 0);
    YAMD_CHECK_INT(yamd_recent_files_clear(NULL, 0), 0);
    YAMD_CHECK_INT(yamd_recent_files_clear(NULL, 1), 0);

    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "a"), 1);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "b"), 1);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "c"), 1);
    YAMD_CHECK_INT(yamd_recent_files_remove(&rf, "b"), 1);
    {
        static const char *const k_r1[] = { "c", "a" };
        check_paths(&rf, k_r1, 2);
    }
    /* Remove also matches with ASCII case folding. */
    YAMD_CHECK_INT(yamd_recent_files_remove(&rf, "C"), 1);
    {
        static const char *const k_r2[] = { "a" };
        check_paths(&rf, k_r2, 1);
    }
    YAMD_CHECK_INT(yamd_recent_files_remove(&rf, "a"), 1);
    YAMD_CHECK_INT(rf.count, 0);
}

static void case_capacity_and_eviction(void) {
    /* FR-FILE-018 */
    yamd_recent_files rf, before;
    char path[64], expected[64];
    int i;

    /* 1) Pure MRU overflow: oldest non-pinned entries are evicted. */
    yamd_recent_files_init(&rf);
    for (i = 0; i < YAMD_RECENT_MAX + 10; i++) {
        snprintf(path, sizeof path, "path-%03d.md", i);
        YAMD_CHECK_INT(yamd_recent_files_add(&rf, path), 1);
        if (i + 1 > YAMD_RECENT_MAX) YAMD_CHECK_INT(rf.count, YAMD_RECENT_MAX);
    }
    YAMD_CHECK_INT(rf.count, YAMD_RECENT_MAX);
    snprintf(expected, sizeof expected, "path-%03d.md", YAMD_RECENT_MAX + 9);
    YAMD_CHECK_STR(yamd_recent_files_path_at(&rf, 0), expected);
    snprintf(expected, sizeof expected, "path-%03d.md", 10);
    YAMD_CHECK_STR(yamd_recent_files_path_at(&rf, YAMD_RECENT_MAX - 1), expected);
    YAMD_CHECK_INT(index_of_exact(&rf, "path-000.md"), -1);
    YAMD_CHECK_INT(index_of_exact(&rf, "path-009.md"), -1);

    /* 2) Full list with pinned head: overflow evicts tail unpinned, keeps pins. */
    yamd_recent_files_init(&rf);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "pin-a.md"), 1);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "pin-b.md"), 1);
    YAMD_CHECK_INT(yamd_recent_files_pin(&rf, "pin-a.md", 1), 1);
    YAMD_CHECK_INT(yamd_recent_files_pin(&rf, "pin-b.md", 1), 1);
    for (i = 0; i < YAMD_RECENT_MAX - 2; i++) {
        snprintf(path, sizeof path, "n-%03d.md", i);
        YAMD_CHECK_INT(yamd_recent_files_add(&rf, path), 1);
    }
    YAMD_CHECK_INT(rf.count, YAMD_RECENT_MAX);
    YAMD_CHECK_STR(yamd_recent_files_path_at(&rf, 0), "pin-b.md");
    YAMD_CHECK_STR(yamd_recent_files_path_at(&rf, 1), "pin-a.md");
    YAMD_CHECK_STR(yamd_recent_files_path_at(&rf, YAMD_RECENT_MAX - 1), "n-000.md");

    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "new-over-full.md"), 1);
    YAMD_CHECK_INT(rf.count, YAMD_RECENT_MAX);
    YAMD_CHECK(grouped_pinned_first(&rf));
    YAMD_CHECK_STR(yamd_recent_files_path_at(&rf, 0), "pin-b.md");
    YAMD_CHECK_STR(yamd_recent_files_path_at(&rf, 1), "pin-a.md");
    YAMD_CHECK_STR(yamd_recent_files_path_at(&rf, 2), "new-over-full.md");
    YAMD_CHECK_STR(yamd_recent_files_path_at(&rf, 3), "n-061.md");
    YAMD_CHECK_INT(index_of_exact(&rf, "n-000.md"), -1);
    YAMD_CHECK_INT(yamd_recent_files_pinned_at(&rf, 0), 1);
    YAMD_CHECK_INT(yamd_recent_files_pinned_at(&rf, 1), 1);
    YAMD_CHECK_INT(yamd_recent_files_pinned_at(&rf, 2), 0);

    /* Re-adding an existing pinned entry when full does not evict anything. */
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "pin-a.md"), 1);
    YAMD_CHECK_INT(rf.count, YAMD_RECENT_MAX);
    YAMD_CHECK_STR(yamd_recent_files_path_at(&rf, 0), "pin-a.md");
    YAMD_CHECK_STR(yamd_recent_files_path_at(&rf, 1), "pin-b.md");
    YAMD_CHECK_STR(yamd_recent_files_path_at(&rf, 2), "new-over-full.md");
    YAMD_CHECK_STR(yamd_recent_files_path_at(&rf, 3), "n-061.md");

    /* 3) All-64-pinned full list refuses new entries and stays byte-identical. */
    yamd_recent_files_init(&rf);
    for (i = 0; i < YAMD_RECENT_MAX; i++) {
        snprintf(path, sizeof path, "ap-%02d.md", i);
        YAMD_CHECK_INT(yamd_recent_files_add(&rf, path), 1);
    }
    for (i = 0; i < YAMD_RECENT_MAX; i++) {
        snprintf(path, sizeof path, "ap-%02d.md", i);
        YAMD_CHECK_INT(yamd_recent_files_pin(&rf, path, 1), 1);
    }
    YAMD_CHECK_INT(rf.count, YAMD_RECENT_MAX);
    YAMD_CHECK(grouped_pinned_first(&rf));
    memcpy(&before, &rf, sizeof rf);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "cannot-evict-pinned.md"), 0);
    YAMD_CHECK_MEM(&rf, &before, sizeof rf);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "ap-00.md"), 1);
    YAMD_CHECK_INT(rf.count, YAMD_RECENT_MAX);
    YAMD_CHECK_STR(yamd_recent_files_path_at(&rf, 0), "ap-00.md");
    YAMD_CHECK(yamd_recent_files_pinned_at(&rf, 0) == 1);

    /* 4) Early pin survives heavy unpinned churn and stays at the front. */
    yamd_recent_files_init(&rf);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "early-pinned.md"), 1);
    YAMD_CHECK_INT(yamd_recent_files_pin(&rf, "early-pinned.md", 1), 1);
    for (i = 0; i < YAMD_RECENT_MAX + 20; i++) {
        snprintf(path, sizeof path, "churn-%03d.md", i);
        YAMD_CHECK_INT(yamd_recent_files_add(&rf, path), 1);
    }
    YAMD_CHECK_INT(rf.count, YAMD_RECENT_MAX);
    YAMD_CHECK_STR(yamd_recent_files_path_at(&rf, 0), "early-pinned.md");
    YAMD_CHECK_INT(yamd_recent_files_pinned_at(&rf, 0), 1);
    YAMD_CHECK(grouped_pinned_first(&rf));
}

static void case_save_history_switch(void) {
    /* FR-FILE-018 */
    yamd_recent_files rf, restored, before;
    char buf[1024], tiny_ok[3], tiny_bad[4];

    yamd_recent_files_init(&rf);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "a"), 1);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "b"), 1);

    YAMD_CHECK_INT(yamd_recent_files_set_save_history(NULL, 1), 0);
    YAMD_CHECK_INT(yamd_recent_files_set_save_history(&rf, 7), 1);
    YAMD_CHECK_INT(rf.save_history, 1);
    YAMD_CHECK_INT(yamd_recent_files_set_save_history(&rf, 0), 1);
    YAMD_CHECK_INT(rf.save_history, 0);

    memcpy(&before, &rf, sizeof rf);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "c"), 0);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "a"), 0);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "new-file.md"), 0);
    YAMD_CHECK_MEM(&rf, &before, sizeof rf);
    YAMD_CHECK_INT(rf.count, 2);

    YAMD_CHECK_INT(yamd_recent_files_serialize(&rf, buf, sizeof buf), 1);
    YAMD_CHECK_STR(buf, "[]");
    YAMD_CHECK_INT(yamd_recent_files_serialize(&rf, tiny_ok, sizeof tiny_ok), 1);
    YAMD_CHECK_STR(tiny_ok, "[]");

    memset(tiny_bad, 'Q', sizeof tiny_bad);
    YAMD_CHECK_INT(yamd_recent_files_serialize(&rf, tiny_bad, 2), 0);
    YAMD_CHECK_INT(tiny_bad[0], 0);
    YAMD_CHECK_INT((unsigned char)tiny_bad[2], 'Q');
    YAMD_CHECK_INT(yamd_recent_files_serialize(&rf, tiny_bad, 0), 0);

    /* Re-enabling resumes recording and serialization of stored items. */
    YAMD_CHECK_INT(yamd_recent_files_set_save_history(&rf, 99), 1);
    YAMD_CHECK_INT(rf.save_history, 1);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "c"), 1);
    {
        static const char *const k_expected[] = { "c", "b", "a" };
        check_paths(&rf, k_expected, 3);
    }
    YAMD_CHECK_INT(yamd_recent_files_serialize(&rf, buf, sizeof buf), 1);
    YAMD_CHECK(strstr(buf, "\"c\"") != NULL);
    yamd_recent_files_init(&restored);
    YAMD_CHECK_INT(yamd_recent_files_deserialize(&restored, buf), 1);
    {
        static const char *const k_expected[] = { "c", "b", "a" };
        check_paths(&restored, k_expected, 3);
    }

    /* save_history stays independent of deserialize in both directions. */
    YAMD_CHECK_INT(yamd_recent_files_set_save_history(&restored, 0), 1);
    YAMD_CHECK_INT(yamd_recent_files_deserialize(&restored, "[\"kept.md\"]"), 1);
    YAMD_CHECK_INT(restored.count, 1);
    YAMD_CHECK_INT(restored.save_history, 0);
    YAMD_CHECK_INT(yamd_recent_files_serialize(&restored, buf, sizeof buf), 1);
    YAMD_CHECK_STR(buf, "[]");
    YAMD_CHECK_INT(yamd_recent_files_deserialize(&restored, "[]"), 1);
    YAMD_CHECK_INT(restored.count, 0);
    YAMD_CHECK_INT(restored.save_history, 0);
    YAMD_CHECK_INT(yamd_recent_files_set_save_history(&restored, 0), 1);
    YAMD_CHECK_INT(restored.save_history, 0);
    YAMD_CHECK_INT(yamd_recent_files_set_save_history(&restored, -3), 1);
    YAMD_CHECK_INT(restored.save_history, 1);
}

static void case_json_roundtrip(void) {
    /* FR-FILE-018 */
    yamd_recent_files rf, rt;
    const char *special[5];
    char json[8192];
    int i;

    special[0] = "C:\\docs\\a\"b.md";
    special[1] = "D:\\目录\\第一行\n第二行\t制表.md";
    special[2] = "/home/用户/控制\001字符.md";
    special[3] = "/tmp/emoji-\xF0\x9F\x98\x80.md"; /* U+1F600 */
    special[4] = "\\\\server\\share\\file.md";

    yamd_recent_files_init(&rf);
    for (i = 0; i < 5; i++) {
        YAMD_CHECK_INT(yamd_recent_files_add(&rf, special[i]), 1);
    }
    YAMD_CHECK_INT(yamd_recent_files_pin(&rf, special[2], 1), 1);
    YAMD_CHECK_INT(yamd_recent_files_pin(&rf, special[0], 1), 1);
    YAMD_CHECK_INT(rf.count, 5);

    YAMD_CHECK_INT(yamd_recent_files_serialize(&rf, json, sizeof json), 1);
    YAMD_CHECK(strstr(json, "\\\"") != NULL);
    YAMD_CHECK(strstr(json, "\\\\") != NULL);
    YAMD_CHECK(strstr(json, "\\u000A") != NULL);
    YAMD_CHECK(strstr(json, "\\u0009") != NULL);
    YAMD_CHECK(strstr(json, "\\u0001") != NULL);
    YAMD_CHECK(strstr(json, "目录") != NULL);
    YAMD_CHECK(strstr(json, "用户") != NULL);
    YAMD_CHECK(strchr(json, '\n') == NULL);

    yamd_recent_files_init(&rt);
    YAMD_CHECK_INT(yamd_recent_files_deserialize(&rt, json), 1);
    YAMD_CHECK_INT(rt.count, rf.count);
    for (i = 0; i < rf.count; i++) {
        const char *a = yamd_recent_files_path_at(&rf, i);
        const char *b = yamd_recent_files_path_at(&rt, i);
        YAMD_CHECK(a != NULL && b != NULL);
        if (a && b) YAMD_CHECK_STR(b, a);
        YAMD_CHECK_INT(yamd_recent_files_pinned_at(&rt, i),
                       yamd_recent_files_pinned_at(&rf, i));
    }
    YAMD_CHECK(grouped_pinned_first(&rt));

    /* Exact compact element format. */
    yamd_recent_files_init(&rf);
    YAMD_CHECK_INT(yamd_recent_files_add(&rf, "a.md"), 1);
    YAMD_CHECK_INT(yamd_recent_files_serialize(&rf, json, sizeof json), 1);
    YAMD_CHECK_STR(json, "[{\"path\":\"a.md\",\"pinned\":false}]");
    YAMD_CHECK_INT(yamd_recent_files_pin(&rf, "a.md", 1), 1);
    YAMD_CHECK_INT(yamd_recent_files_serialize(&rf, json, sizeof json), 1);
    YAMD_CHECK_STR(json, "[{\"path\":\"a.md\",\"pinned\":true}]");

    /* String-array form, field order, optional pinned, all escape forms. */
    {
        const char *mixed_json =
            "[\"z.md\",\"a/b.md\","
            "\"\\u4E2D\\u6587\","
            "\"a\\/b\\\\c\\\"d\","
            "\"\\uD83D\\uDE00.md\"]";
        const char expected_esc[] = { 'a', '/', 'b', '\\', 'c', '"', 'd', '\0' };
        yamd_recent_files_init(&rt);
        YAMD_CHECK_INT(yamd_recent_files_deserialize(&rt, mixed_json), 1);
        YAMD_CHECK_INT(rt.count, 5);
        YAMD_CHECK_STR(yamd_recent_files_path_at(&rt, 0), "z.md");
        YAMD_CHECK_STR(yamd_recent_files_path_at(&rt, 1), "a/b.md");
        YAMD_CHECK_STR(yamd_recent_files_path_at(&rt, 2), "中文");
        YAMD_CHECK_STR(yamd_recent_files_path_at(&rt, 3), expected_esc);
        YAMD_CHECK_STR(yamd_recent_files_path_at(&rt, 4), "\xF0\x9F\x98\x80.md");
        for (i = 0; i < 5; i++) YAMD_CHECK_INT(yamd_recent_files_pinned_at(&rt, i), 0);

        YAMD_CHECK_INT(yamd_recent_files_deserialize(
                           &rt, " [ { \"pinned\" : true , \"path\" : \"o.md\" } ] \r\n"), 1);
        YAMD_CHECK_INT(rt.count, 1);
        YAMD_CHECK_STR(yamd_recent_files_path_at(&rt, 0), "o.md");
        YAMD_CHECK_INT(yamd_recent_files_pinned_at(&rt, 0), 1);
    }

    /* Empty array clears items on success. */
    YAMD_CHECK_INT(yamd_recent_files_deserialize(&rt, "  [  ]  "), 1);
    YAMD_CHECK_INT(rt.count, 0);
}

static void case_json_atomic_and_limits(void) {
    /* FR-FILE-018 */
    static const char *const k_bad[] = {
        "",
        "   \t\r\n ",
        "null",
        "{}",
        "{\"path\":\"x\",\"pinned\":true}",
        "[",
        "[\"unterminated]",
        "[\"\\uZZZZ\"]",
        "[\"\\u123\"]",
        "[\"bad\\xesc\"]",
        "[\"raw\nnewline\"]",
        "[\"\\uD800\"]",
        "[\"\\uDC00\"]",
        "[\"\\uD800\\u0041\"]",
        "[\"\\uD800x\"]",
        "[\"a\",]",
        "[{\"pinned\":true}]",
        "[{}]",
        "[{\"path\":123}]",
        "[{\"path\":\"a\",\"pinned\":1}]",
        "[{\"path\":\"a\",\"pinned\":true,\"extra\":0}]",
        "[{\"path\":\"a\",\"path\":\"b\"}]",
        "[{\"path\":\"a\",}]",
        "[\"a\"] trailing",
        "[tru]",
        "[{\"path\":\"a\",\"pinned\":tru}]",
        "[1]"
    };
    yamd_recent_files rf, before, rt;
    size_t bad_count = sizeof k_bad / sizeof k_bad[0];
    size_t k;
    int mode, i;

    for (mode = 0; mode < 2; mode++) {
        yamd_recent_files_init(&rf);
        YAMD_CHECK_INT(yamd_recent_files_add(&rf, "first.md"), 1);
        YAMD_CHECK_INT(yamd_recent_files_add(&rf, "第二.md"), 1);
        YAMD_CHECK_INT(yamd_recent_files_pin(&rf, "first.md", 1), 1);
        YAMD_CHECK_INT(yamd_recent_files_set_save_history(&rf, mode), 1);
        memcpy(&before, &rf, sizeof rf);

        YAMD_CHECK_INT(yamd_recent_files_deserialize(NULL, "[]"), 0);
        YAMD_CHECK_INT(yamd_recent_files_deserialize(&rf, NULL), 0);
        YAMD_CHECK_MEM(&rf, &before, sizeof rf);

        for (k = 0; k < bad_count; k++) {
            YAMD_CHECK_INT(yamd_recent_files_deserialize(&rf, k_bad[k]), 0);
            YAMD_CHECK_MEM(&rf, &before, sizeof rf);
        }
    }

    /* Overlong (>= 1024 bytes), empty and embedded-NUL entries are skipped. */
    yamd_recent_files_init(&rt);
    YAMD_CHECK_INT(yamd_recent_files_add(&rt, "old.md"), 1);
    YAMD_CHECK_INT(yamd_recent_files_deserialize(&rt, "[\"\",\"\\u0000abc\",\"ok.md\"]"), 1);
    YAMD_CHECK_INT(rt.count, 1);
    YAMD_CHECK_STR(yamd_recent_files_path_at(&rt, 0), "ok.md");

    {
        char long_json[2048];
        const char *prefix = "[{\"path\":\"";
        const char *suffix = "\",\"pinned\":true},\"after-long.md\"]";
        const char *bad_suffix = "\",\"pinned\":true},\"unterminated";
        size_t plen = strlen(prefix);
        size_t slen = strlen(suffix);

        memcpy(long_json, prefix, plen);
        memset(long_json + plen, 'L', YAMD_RECENT_PATH_MAX);
        memcpy(long_json + plen + (size_t)YAMD_RECENT_PATH_MAX, suffix, slen + 1);
        YAMD_CHECK_INT(yamd_recent_files_deserialize(&rt, long_json), 1);
        YAMD_CHECK_INT(rt.count, 1);
        YAMD_CHECK_STR(yamd_recent_files_path_at(&rt, 0), "after-long.md");
        YAMD_CHECK_INT(yamd_recent_files_pinned_at(&rt, 0), 0);

        /* Skipped overlong item is still fully validated for JSON syntax. */
        memcpy(long_json, prefix, plen);
        memset(long_json + plen, 'L', YAMD_RECENT_PATH_MAX);
        memcpy(long_json + plen + (size_t)YAMD_RECENT_PATH_MAX,
               bad_suffix, strlen(bad_suffix) + 1);
        memcpy(&before, &rt, sizeof rt);
        YAMD_CHECK_INT(yamd_recent_files_deserialize(&rt, long_json), 0);
        YAMD_CHECK_MEM(&rt, &before, sizeof rt);
    }

    /* More than MAX entries: keep first MAX valid entries, ignore excess. */
    {
        char many[16384];
        const char *tail = ",{\"path\":\"late-pinned.md\",\"pinned\":true}]";
        size_t used = 1;
        many[0] = '[';
        for (i = 0; i < YAMD_RECENT_MAX + 5; i++) {
            int w = snprintf(many + used, sizeof many - used, "%s\"s%d.md\"",
                             i > 0 ? "," : "", i);
            YAMD_CHECK(w > 0 && (size_t)w < sizeof many - used);
            if (w <= 0 || (size_t)w >= sizeof many - used) return;
            used += (size_t)w;
        }
        YAMD_CHECK(used + strlen(tail) + 1 <= sizeof many);
        memcpy(many + used, tail, strlen(tail) + 1);
        YAMD_CHECK_INT(yamd_recent_files_deserialize(&rt, many), 1);
        YAMD_CHECK_INT(rt.count, YAMD_RECENT_MAX);
        YAMD_CHECK_STR(yamd_recent_files_path_at(&rt, 0), "s0.md");
        {
            char expected_last[64];
            snprintf(expected_last, sizeof expected_last, "s%d.md", YAMD_RECENT_MAX - 1);
            YAMD_CHECK_STR(yamd_recent_files_path_at(&rt, YAMD_RECENT_MAX - 1), expected_last);
        }
        YAMD_CHECK_INT(index_of_exact(&rt, "s64.md"), -1);
        YAMD_CHECK_INT(index_of_exact(&rt, "late-pinned.md"), -1);
    }

    /* Small serialization buffer: no OOB writes and buf[0] cleared. */
    {
        struct {
            char area[16];
            unsigned char tail[4];
        } guard16;
        struct {
            char area[8192];
            unsigned char tail[4];
        } exact_box;
        char full[8192];
        size_t len, j;

        yamd_recent_files_init(&rf);
        YAMD_CHECK_INT(yamd_recent_files_add(&rf, "item-one.md"), 1);
        YAMD_CHECK_INT(yamd_recent_files_add(&rf, "item-two.md"), 1);
        YAMD_CHECK_INT(yamd_recent_files_serialize(&rf, full, sizeof full), 1);
        len = strlen(full);

        memset(&guard16, 0x5A, sizeof guard16);
        memset(guard16.tail, 0xAA, sizeof guard16.tail);
        YAMD_CHECK_INT(yamd_recent_files_serialize(&rf, guard16.area,
                                                   sizeof guard16.area), 0);
        YAMD_CHECK_INT(guard16.area[0], 0);
        for (j = 0; j < sizeof guard16.tail; j++) {
            YAMD_CHECK_INT(guard16.tail[j], 0xAA);
        }

        YAMD_CHECK_INT(yamd_recent_files_serialize(NULL, guard16.area, 16), 0);
        YAMD_CHECK_INT(guard16.area[0], 0);
        YAMD_CHECK_INT(yamd_recent_files_serialize(&rf, NULL, 16), 0);

        memset(&exact_box, 0xCC, sizeof exact_box);
        /* One byte short (cap == strlen(full)) must fail cleanly. */
        YAMD_CHECK_INT(yamd_recent_files_serialize(&rf, exact_box.area, len), 0);
        YAMD_CHECK_INT(exact_box.area[0], 0);
        YAMD_CHECK_INT((unsigned char)exact_box.area[len], 0xCC);
        for (j = 0; j < sizeof exact_box.tail; j++) {
            YAMD_CHECK_INT(exact_box.tail[j], 0xCC);
        }
        /* Exact fit (cap == strlen + 1) succeeds. */
        YAMD_CHECK_INT(yamd_recent_files_serialize(&rf, exact_box.area, len + 1), 1);
        YAMD_CHECK_STR(exact_box.area, full);
    }
}

static void case_accessor_and_load_order_edges(void) {
    /* FR-FILE-018 */
    yamd_recent_files rf;
    char path[64];
    int i;

    yamd_recent_files_init(&rf);
    YAMD_CHECK(yamd_recent_files_path_at(NULL, 0) == NULL);
    YAMD_CHECK(yamd_recent_files_path_at(&rf, -1) == NULL);
    YAMD_CHECK(yamd_recent_files_path_at(&rf, 0) == NULL);
    YAMD_CHECK(yamd_recent_files_path_at(&rf, YAMD_RECENT_MAX) == NULL);
    YAMD_CHECK_INT(yamd_recent_files_pinned_at(NULL, 0), 0);
    YAMD_CHECK_INT(yamd_recent_files_pinned_at(&rf, -1), 0);
    YAMD_CHECK_INT(yamd_recent_files_pinned_at(&rf, 0), 0);

    for (i = 0; i < YAMD_RECENT_MAX; i++) {
        snprintf(path, sizeof path, "edge-%02d.md", i);
        YAMD_CHECK_INT(yamd_recent_files_add(&rf, path), 1);
    }
    for (i = 0; i < 7; i++) {
        snprintf(path, sizeof path, "edge-%02d.md", i);
        YAMD_CHECK_INT(yamd_recent_files_pin(&rf, path, 1), 1);
    }
    YAMD_CHECK_INT(rf.count, YAMD_RECENT_MAX);
    for (i = 0; i < YAMD_RECENT_MAX; i++) {
        const char *p = yamd_recent_files_path_at(&rf, i);
        YAMD_CHECK(p != NULL);
        if (p) YAMD_CHECK(strlen(p) != 0);
        YAMD_CHECK_INT(yamd_recent_files_pinned_at(&rf, i), i < 7 ? 1 : 0);
    }
    YAMD_CHECK(yamd_recent_files_path_at(&rf, YAMD_RECENT_MAX) == NULL);
    YAMD_CHECK(yamd_recent_files_path_at(&rf, YAMD_RECENT_MAX + 100) == NULL);
    YAMD_CHECK(yamd_recent_files_path_at(&rf, -100) == NULL);
    YAMD_CHECK_INT(yamd_recent_files_pinned_at(&rf, YAMD_RECENT_MAX), 0);
    YAMD_CHECK_INT(yamd_recent_files_pinned_at(&rf, YAMD_RECENT_MAX + 100), 0);

    /* Deserialize groups pinned entries before unpinned, preserving each group's
     * input relative order; save_history is not reset. */
    YAMD_CHECK_INT(yamd_recent_files_set_save_history(&rf, 0), 1);
    YAMD_CHECK_INT(yamd_recent_files_deserialize(
                       &rf,
                       "[{\"path\":\"u1\",\"pinned\":false},"
                       "{\"pinned\":true,\"path\":\"p1\"},"
                       "{\"path\":\"u2\"},"
                       "{\"pinned\":true,\"path\":\"p2\"},"
                       "{\"path\":\"u3\"}]"), 1);
    {
        static const char *const k_order[] = { "p1", "p2", "u1", "u2", "u3" };
        static const int k_pins[] = { 1, 1, 0, 0, 0 };
        check_paths(&rf, k_order, 5);
        check_pinned_flags(&rf, k_pins, 5);
    }
    YAMD_CHECK(grouped_pinned_first(&rf));
    YAMD_CHECK_INT(rf.save_history, 0);
}

static const yamd_test_case k_cases[] = {
    { "TC-M11R-001", "最近文件 MRU 添加去重：ASCII 大小写规则、分隔符不归一、无效参数与路径长度边界", 2,
      case_mru_add_and_dedup },
    { "TC-M11R-002", "最近文件置顶/取消置顶分组顺序与清除：仅清未置顶保留置顶、全清与压实", 2,
      case_pin_and_clear },
    { "TC-M11R-003", "最近文件容量上限淘汰：满员淘汰最旧非置顶、保留置顶、全置顶满员拒绝新增", 2,
      case_capacity_and_eviction },
    { "TC-M11R-004", "最近文件不保存记录开关：关闭不新增不清空已有且序列化为空数组，开启恢复", 2,
      case_save_history_switch },
    { "TC-M11R-005", "最近文件 JSON 序列化往返：引号反斜杠控制字符中文转义精确与紧凑格式", 2,
      case_json_roundtrip },
    { "TC-M11R-006", "最近文件 JSON 畸形输入原子拒绝不变、超长与超量截断跳过及小缓冲哨兵保护", 2,
      case_json_atomic_and_limits },
    { "TC-M11R-007", "最近文件访问器越界/NULL 边界、满容量 pinned 标志与反序列化置顶分组顺序", 2,
      case_accessor_and_load_order_edges }
};

const yamd_test_suite yamd_suite_m11_recent = {
    "m11_recent", k_cases, (int)(sizeof k_cases / sizeof k_cases[0])
};
