/* FR-SYS-006 run log export and crash notes: ring retention, export while the
 * run log is open, crash note section, secret redaction, atomic/error paths
 * and UTF-8 line integrity at the ring wrap boundary. */
#include "test.h"

#include "support/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *read_file_all(const char *path, long *out_size) {
    FILE *f;
    long size;
    char *buf;
    if (out_size) *out_size = -1;
    f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    if (size > 32L * 1024L * 1024L) {
        fclose(f);
        return NULL;
    }
    buf = (char *)malloc((size_t)size + 1u);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    if (size > 0 && fread(buf, 1, (size_t)size, f) != (size_t)size) {
        free(buf);
        fclose(f);
        return NULL;
    }
    buf[size] = '\0';
    fclose(f);
    if (out_size) *out_size = size;
    return buf;
}

static int count_substr(const char *hay, const char *needle) {
    int count = 0;
    size_t nlen = strlen(needle);
    const char *p = hay;
    if (!hay || !needle || nlen == 0) return 0;
    while ((p = strstr(p, needle)) != NULL) {
        count++;
        p += nlen;
    }
    return count;
}

static int is_cont(unsigned char c) { return (c & 0xC0u) == 0x80u; }

static int valid_utf8_span(const char *s, size_t len) {
    size_t i = 0;
    while (i < len) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x80u) {
            i++;
        } else if (c >= 0xC2u && c <= 0xDFu) {
            if (i + 1 >= len || !is_cont((unsigned char)s[i + 1])) return 0;
            i += 2;
        } else if (c >= 0xE0u && c <= 0xEFu) {
            if (i + 2 >= len || !is_cont((unsigned char)s[i + 1]) || !is_cont((unsigned char)s[i + 2])) return 0;
            if (c == 0xE0u && (unsigned char)s[i + 1] < 0xA0u) return 0;
            if (c == 0xEDu && (unsigned char)s[i + 1] >= 0xA0u) return 0;
            i += 3;
        } else if (c >= 0xF0u && c <= 0xF4u) {
            if (i + 3 >= len || !is_cont((unsigned char)s[i + 1]) ||
                !is_cont((unsigned char)s[i + 2]) || !is_cont((unsigned char)s[i + 3])) return 0;
            if (c == 0xF0u && (unsigned char)s[i + 1] < 0x90u) return 0;
            if (c == 0xF4u && (unsigned char)s[i + 1] >= 0x90u) return 0;
            i += 4;
        } else {
            return 0;
        }
    }
    return 1;
}

static void case_export_after_close(void) {
    /* FR-SYS-006 */
    char dir[1024], loga[1600], out1[1600], err[256];
    char *text;
    FILE *f;

    yamd_log_close();
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    (void)snprintf(loga, sizeof loga, "%s/logA.log", dir);
    (void)snprintf(out1, sizeof out1, "%s/out1.log", dir);

    YAMD_CHECK_INT(yamd_log_open(loga), 1);
    yamd_log_write(YAMD_LOG_INFO, "startup checkpoint %s", "M11L_T1_INFO_7A31");
    yamd_log_write(YAMD_LOG_WARN, "recovery slow %s", "M11L_T1_WARN_4C82");
    yamd_log_write(YAMD_LOG_ERROR, "save failed %s", "M11L_T1_ERR_9D05");
    yamd_log_close();

    /* Pre-existing content in the destination must be replaced atomically. */
    f = fopen(out1, "wb");
    YAMD_CHECK(f != NULL);
    if (f) {
        fputs("STALE_EXPORT_CONTENT M11L_T1_INFO_7A31\n", f);
        fclose(f);
    }

    (void)snprintf(err, sizeof err, "untouched");
    YAMD_CHECK_INT(yamd_log_export(out1, err, sizeof err), 1);
    YAMD_CHECK_STR(err, "");

    text = read_file_all(out1, NULL);
    YAMD_CHECK(text != NULL);
    if (text) {
        YAMD_CHECK_INT(count_substr(text, "M11L_T1_INFO_7A31"), 1);
        YAMD_CHECK_INT(count_substr(text, "M11L_T1_WARN_4C82"), 1);
        YAMD_CHECK_INT(count_substr(text, "M11L_T1_ERR_9D05"), 1);
        YAMD_CHECK(strstr(text, "STALE_EXPORT_CONTENT") == NULL);
        free(text);
    }

    yamd_log_close();
    yamd_test_temp_cleanup(dir);
}

static void case_export_while_open(void) {
    /* FR-SYS-006 */
    char dir[1024], logb[1600], out2[1600], err[128];
    char *text, *log_text;
    FILE *f;

    yamd_log_close();
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    (void)snprintf(logb, sizeof logb, "%s/logB.log", dir);
    (void)snprintf(out2, sizeof out2, "%s/out2.log", dir);

    YAMD_CHECK_INT(yamd_log_open(logb), 1);
    yamd_log_write(YAMD_LOG_INFO, "live session line %s", "M11L_T2_OPEN_51B8");
    yamd_log_write(YAMD_LOG_WARN, "open handle warning %s", "M11L_T2_OPEN_WARN_62C4");

    YAMD_CHECK_INT(yamd_log_export(out2, err, sizeof err), 1);
    YAMD_CHECK_STR(err, "");

    text = read_file_all(out2, NULL);
    YAMD_CHECK(text != NULL);
    if (text) {
        const char *nl = strchr(text, '\n');
        size_t header_len = nl ? (size_t)(nl - text) : strlen(text);
        YAMD_CHECK(header_len > 0);
        YAMD_CHECK_INT(count_substr(text, "M11L_T2_OPEN_51B8"), 1);
        YAMD_CHECK_INT(count_substr(text, "M11L_T2_OPEN_WARN_62C4"), 1);
        YAMD_CHECK(strstr(text, "version") != NULL || strstr(text, "Version") != NULL ||
                   strstr(text, "platform") != NULL || strstr(text, "Platform") != NULL);
        free(text);
    }

    /* Export must neither close nor truncate the active log file. */
    yamd_log_write(YAMD_LOG_INFO, "after export %s", "M11L_T2_AFTER_73D6");
    yamd_log_close();

    log_text = read_file_all(logb, NULL);
    YAMD_CHECK(log_text != NULL);
    if (log_text) {
        YAMD_CHECK(strstr(log_text, "M11L_T2_OPEN_51B8") != NULL);
        YAMD_CHECK(strstr(log_text, "M11L_T2_AFTER_73D6") != NULL);
        free(log_text);
    }

    f = fopen(out2, "rb");
    YAMD_CHECK(f != NULL);
    if (f) fclose(f);

    yamd_log_close();
    yamd_test_temp_cleanup(dir);
}

static void case_crash_notes_and_redaction(void) {
    /* FR-SYS-006 */
    char dir[1024], log3[1600], out3[1600], err[128];
    char *text, *log_text;

    yamd_log_close();
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    (void)snprintf(log3, sizeof log3, "%s/log3.log", dir);
    (void)snprintf(out3, sizeof out3, "%s/out3.log", dir);

    YAMD_CHECK_INT(yamd_log_open(log3), 1);
    yamd_log_crash_note("save", "disk full");
    yamd_log_crash_note("export", "failed with token=crashTok999 secret=crashSec777");
    yamd_log_write(YAMD_LOG_INFO, "url https://x.test/?token=secret123&a=1 password=hunter2");

    YAMD_CHECK_INT(yamd_log_export(out3, err, sizeof err), 1);
    yamd_log_close();

    text = read_file_all(out3, NULL);
    YAMD_CHECK(text != NULL);
    if (text) {
        YAMD_CHECK(strstr(text, "disk full") != NULL);
        YAMD_CHECK(strstr(text, "save") != NULL);
        YAMD_CHECK(strstr(text, "--- Crash notes ---") != NULL);
        YAMD_CHECK(strstr(text, "token=***") != NULL);
        YAMD_CHECK(strstr(text, "token=***&a=1") != NULL);
        YAMD_CHECK(strstr(text, "password=***") != NULL);
        YAMD_CHECK(strstr(text, "secret=***") != NULL);
        YAMD_CHECK(strstr(text, "secret123") == NULL);
        YAMD_CHECK(strstr(text, "hunter2") == NULL);
        YAMD_CHECK(strstr(text, "crashTok999") == NULL);
        YAMD_CHECK(strstr(text, "crashSec777") == NULL);
        free(text);
    }

    log_text = read_file_all(log3, NULL);
    YAMD_CHECK(log_text != NULL);
    if (log_text) {
        YAMD_CHECK(strstr(log_text, "crash: version=") != NULL);
        YAMD_CHECK(strstr(log_text, "secret123") == NULL);
        YAMD_CHECK(strstr(log_text, "hunter2") == NULL);
        YAMD_CHECK(strstr(log_text, "crashTok999") == NULL);
        free(log_text);
    }

    yamd_log_close();
    yamd_test_temp_cleanup(dir);
}

static void case_error_paths_and_small_err(void) {
    /* FR-SYS-006 */
    struct {
        unsigned char pre[4];
        char tiny[12];
        unsigned char post[4];
    } guard;
    char dir[1024], bad[1600], out4[1600], ok_check[1600], e[128];
    FILE *f;
    int i;

    yamd_log_close();
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    (void)snprintf(bad, sizeof bad, "%s/no_such_subdir_xyz/out.log", dir);
    (void)snprintf(out4, sizeof out4, "%s/out4.log", dir);

    memset(e, 0x7F, sizeof e);
    YAMD_CHECK_INT(yamd_log_export(NULL, e, sizeof e), 0);
    YAMD_CHECK(e[0] != '\0');
    YAMD_CHECK(memchr(e, '\0', sizeof e) != NULL);

    memset(e, 0x7F, sizeof e);
    YAMD_CHECK_INT(yamd_log_export("", e, sizeof e), 0);
    YAMD_CHECK(e[0] != '\0');
    YAMD_CHECK(memchr(e, '\0', sizeof e) != NULL);

    memset(e, 0x7F, sizeof e);
    YAMD_CHECK_INT(yamd_log_export(bad, e, sizeof e), 0);
    YAMD_CHECK(e[0] != '\0');
    YAMD_CHECK(memchr(e, '\0', sizeof e) != NULL);
    f = fopen(bad, "rb");
    YAMD_CHECK(f == NULL);
    if (f) fclose(f);

    /* Adjacent unsigned char arrays forbid padding: post[i] is right after tiny. */
    memset(guard.pre, 0x5A, sizeof guard.pre);
    memset(guard.post, 0xA5, sizeof guard.post);
    memset(guard.tiny, 0x7F, sizeof guard.tiny);
    YAMD_CHECK_INT(yamd_log_export(NULL, guard.tiny, sizeof guard.tiny), 0);
    for (i = 0; i < 4; i++) {
        YAMD_CHECK_INT(guard.pre[i], 0x5A);
        YAMD_CHECK_INT(guard.post[i], 0xA5);
    }
    YAMD_CHECK_INT((unsigned char)guard.tiny[11], 0);
    YAMD_CHECK(guard.tiny[0] != '\0');
    YAMD_CHECK(memchr(guard.tiny, '\0', sizeof guard.tiny) != NULL);

    YAMD_CHECK_INT(yamd_log_export(bad, guard.tiny, sizeof guard.tiny), 0);
    for (i = 0; i < 4; i++) YAMD_CHECK_INT(guard.post[i], 0xA5);
    YAMD_CHECK_INT((unsigned char)guard.tiny[11], 0);

    /* Success with a tiny buffer clears err[0]; NULL err is allowed. */
    YAMD_CHECK_INT(yamd_log_export(out4, guard.tiny, sizeof guard.tiny), 1);
    YAMD_CHECK_INT((unsigned char)guard.tiny[0], 0);
    for (i = 0; i < 4; i++) YAMD_CHECK_INT(guard.post[i], 0xA5);
    YAMD_CHECK_INT(yamd_log_export(NULL, NULL, 0), 0);
    YAMD_CHECK_INT(yamd_log_export(out4, NULL, 0), 1);

    (void)snprintf(ok_check, sizeof ok_check, "%s", out4);
    f = fopen(ok_check, "rb");
    YAMD_CHECK(f != NULL);
    if (f) fclose(f);

    yamd_log_close();
    yamd_test_temp_cleanup(dir);
}

static void case_ring_bounded_keeps_newest(void) {
    /* FR-SYS-006 */
    char dir[1024], log5[1600], out5[1600], err[128];
    char *text;
    long size = 0;
    int i;

    yamd_log_close();
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    (void)snprintf(log5, sizeof log5, "%s/log5.log", dir);
    (void)snprintf(out5, sizeof out5, "%s/out5.log", dir);

    YAMD_CHECK_INT(yamd_log_open(log5), 1);
    for (i = 0; i < 5000; i++) {
        yamd_log_write(YAMD_LOG_INFO, "seq entry number %d", i);
    }
    YAMD_CHECK_INT(yamd_log_export(out5, err, sizeof err), 1);
    yamd_log_close();

    text = read_file_all(out5, &size);
    YAMD_CHECK(text != NULL);
    YAMD_CHECK(size > 0 && size < 4L * 1024L * 1024L);
    if (text) {
        YAMD_CHECK(strstr(text, "seq entry number 4999") != NULL);
        YAMD_CHECK(strstr(text, "seq entry number 4998\n") != NULL);
        YAMD_CHECK(strstr(text, "seq entry number 0\n") == NULL);
        YAMD_CHECK(strstr(text, "seq entry number 10\n") == NULL);
        free(text);
    }

    yamd_log_close();
    yamd_test_temp_cleanup(dir);
}

static void case_redaction_keys_and_reopen(void) {
    /* FR-SYS-006 */
    char dir[1024], log6a[1600], log6b[1600], out6[1600], err[128];
    char *text, *a_text, *b_text;
    const char *sec;
    int i;

    yamd_log_close();
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    (void)snprintf(log6a, sizeof log6a, "%s/log6a.log", dir);
    (void)snprintf(log6b, sizeof log6b, "%s/log6b.log", dir);
    (void)snprintf(out6, sizeof out6, "%s/out6.log", dir);

    YAMD_CHECK_INT(yamd_log_open(log6a), 1);
    yamd_log_write(YAMD_LOG_INFO, "first handle %s", "M11L_FIRST_HANDLE");
    YAMD_CHECK_INT(yamd_log_open(log6b), 1);
    yamd_log_write(YAMD_LOG_WARN, "second handle %s", "M11L_REOPEN_OK");
    yamd_log_write(YAMD_LOG_INFO,
                   "keys: TOKEN=tokABC99&x=1 Password=pwXYZ77 secret=secQWE55#frag "
                   "Authorization: Bearer hdrTok333 hdr2=Authorization: plainTok444#tail "
                   "quoted secret=\"quotedPw66\"");
    for (i = 0; i < 10; i++) {
        char tag[64];
        (void)snprintf(tag, sizeof tag, "crash_note_idx_%d", i);
        yamd_log_crash_note("worker", tag);
    }

    YAMD_CHECK_INT(yamd_log_export(out6, err, sizeof err), 1);
    yamd_log_close();

    text = read_file_all(out6, NULL);
    a_text = read_file_all(log6a, NULL);
    b_text = read_file_all(log6b, NULL);
    YAMD_CHECK(text != NULL && a_text != NULL && b_text != NULL);

    if (a_text) {
        YAMD_CHECK(strstr(a_text, "M11L_FIRST_HANDLE") != NULL);
        YAMD_CHECK(strstr(a_text, "M11L_REOPEN_OK") == NULL);
        free(a_text);
    }
    if (b_text) {
        YAMD_CHECK(strstr(b_text, "M11L_REOPEN_OK") != NULL);
        YAMD_CHECK(strstr(b_text, "tokABC99") == NULL);
        YAMD_CHECK(strstr(b_text, "pwXYZ77") == NULL);
        free(b_text);
    }
    if (text) {
        static const char *const secrets[] = {
            "tokABC99", "pwXYZ77", "secQWE55", "hdrTok333", "plainTok444", "quotedPw66"
        };
        size_t s;
        for (s = 0; s < sizeof secrets / sizeof secrets[0]; s++) {
            YAMD_CHECK(strstr(text, secrets[s]) == NULL);
        }
        YAMD_CHECK(strstr(text, "TOKEN=***&x=1") != NULL);
        YAMD_CHECK(strstr(text, "Password=***") != NULL);
        YAMD_CHECK(strstr(text, "secret=***#frag") != NULL);
        YAMD_CHECK(strstr(text, "secret=\"***\"") != NULL);
        YAMD_CHECK(strstr(text, "Authorization: *** ***") != NULL);
        YAMD_CHECK(strstr(text, "Authorization: ***#tail") != NULL);

        sec = strstr(text, "--- Crash notes ---\n");
        YAMD_CHECK(sec != NULL);
        if (sec) {
            sec += strlen("--- Crash notes ---\n");
            YAMD_CHECK(strstr(sec, "crash_note_idx_9") != NULL);
            YAMD_CHECK(strstr(sec, "crash_note_idx_2") != NULL);
            YAMD_CHECK(strstr(sec, "crash_note_idx_0") == NULL);
            YAMD_CHECK(strstr(sec, "crash_note_idx_1") == NULL);
        }
        free(text);
    }

    yamd_log_close();
    yamd_test_temp_cleanup(dir);
}

static void case_ring_utf8_boundary_on_wrap(void) {
    /* FR-SYS-006 */
    char dir[1024], log7[1600], out7[1600], err[128];
    char *text;
    int i;

    yamd_log_close();
    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    (void)snprintf(log7, sizeof log7, "%s/log7.log", dir);
    (void)snprintf(out7, sizeof out7, "%s/out7.log", dir);

    YAMD_CHECK_INT(yamd_log_open(log7), 1);
    for (i = 0; i < 1500; i++) {
        yamd_log_write(YAMD_LOG_INFO, "utf8行%04d 一二三四五六七八九十 甲乙丙丁戊己庚辛壬癸", i);
    }
    yamd_log_close();

    YAMD_CHECK_INT(yamd_log_export(out7, err, sizeof err), 1);
    text = read_file_all(out7, NULL);
    YAMD_CHECK(text != NULL);
    if (text) {
        const char *run = strstr(text, "--- Run log ---\n");
        YAMD_CHECK(run != NULL);
        YAMD_CHECK(strstr(text, "utf8行1499") != NULL);
        if (run) {
            const char *p, *end;
            int lines = 0, bad_utf8 = 0, bad_prefix = 0;
            run += strlen("--- Run log ---\n");
            end = strstr(run, "--- Crash notes ---");
            if (!end) end = run + strlen(run);
            YAMD_CHECK(end > run && end[-1] == '\n');
            p = run;
            while (p < end) {
                const char *nl = (const char *)memchr(p, '\n', (size_t)(end - p));
                size_t llen = nl ? (size_t)(nl - p) : (size_t)(end - p);
                if (llen == 0 || !valid_utf8_span(p, llen)) bad_utf8++;
                if (p[0] != '#') bad_prefix++;
                lines++;
                if (!nl) break;
                p = nl + 1;
            }
            YAMD_CHECK(lines > 100);
            YAMD_CHECK_INT(bad_utf8, 0);
            YAMD_CHECK_INT(bad_prefix, 0);
        }
        free(text);
    }

    yamd_log_close();
    yamd_test_temp_cleanup(dir);
}

static const yamd_test_case k_cases[] = {
    { "TC-M11L-001", "运行日志导出：关闭后导出含三条级别特征行各一次且覆盖旧目标", 1, case_export_after_close },
    { "TC-M11L-002", "运行日志导出：文件句柄未关闭时导出成功且不影响当前日志写入", 1, case_export_while_open },
    { "TC-M11L-003", "崩溃备注与脱敏：crash notes 小节及 token/password 脱敏且不泄原值", 1, case_crash_notes_and_redaction },
    { "TC-M11L-004", "参数与错误路径安全：NULL/空串/不存在目录/小 err 缓冲哨兵保护", 1, case_error_paths_and_small_err },
    { "TC-M11L-005", "有界环形缓冲：写 5000 条仅保留最新尾部、挤出第 0 条且导出小于 4MB", 1, case_ring_bounded_keeps_newest },
    { "TC-M11L-006", "多键名大小写分隔符脱敏、open 重入切句柄与最近 8 条崩溃备注", 1, case_redaction_keys_and_reopen },
    { "TC-M11L-007", "环形回绕对齐：多字节 UTF-8 日志回绕导出每行完整且编码合法", 1, case_ring_utf8_boundary_on_wrap }
};

const yamd_test_suite yamd_suite_m11_log = {
    "m11_log", k_cases, (int)(sizeof k_cases / sizeof k_cases[0])
};
