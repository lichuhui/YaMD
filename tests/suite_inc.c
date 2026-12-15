/* Incremental parsing cases (docs/06 §6.5.3, TC-MD-008/009).
 *
 * The document used here is deliberately made of top-level paragraphs with
 * blank lines, so an edit has a clear block neighbourhood. The tree
 * comparison ignores node ids; id stability is asserted separately.
 */
#include "test.h"

#include "core/md.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int same_string(const char *a, const char *b) {
    if (!a || !b) return a == b;
    return strcmp(a, b) == 0;
}

static int list_equal(const yamd_md_node *a, const yamd_md_node *b);

static int node_equal(const yamd_md_node *a, const yamd_md_node *b) {
    if (!a || !b) return a == b;
    if (a->type != b->type || a->start != b->start || a->end != b->end ||
        a->content_start != b->content_start || a->content_end != b->content_end) {
        return 0;
    }
    if (a->literal_len != b->literal_len) return 0;
    if (a->literal_len && (!a->literal || !b->literal ||
                           memcmp(a->literal, b->literal, a->literal_len) != 0)) {
        return 0;
    }
    if (!same_string(a->url, b->url) || !same_string(a->title, b->title) ||
        !same_string(a->label, b->label)) {
        return 0;
    }
    if (a->level != b->level || a->list_start != b->list_start || a->ordered != b->ordered ||
        a->tight != b->tight || a->columns != b->columns || a->align != b->align ||
        a->header != b->header || a->fenced != b->fenced || a->html_type != b->html_type ||
        a->admonition != b->admonition || a->task != b->task) {
        return 0;
    }
    return list_equal(a->first_child, b->first_child);
}

static int list_equal(const yamd_md_node *a, const yamd_md_node *b) {
    while (a && b) {
        if (!node_equal(a, b)) return 0;
        a = a->next;
        b = b->next;
    }
    return a == b;
}

static int tree_equal(const yamd_md_node *a, const yamd_md_node *b) {
    return node_equal(a, b) && list_equal(a ? a->next : NULL, b ? b->next : NULL);
}

static uint64_t next_random(uint64_t *state) {
    uint64_t x = *state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *state = x;
    return x * 0x2545F4914F6CDD1Dull;
}

static char *build_document(size_t *len) {
    size_t cap = 16384;
    char *text = (char *)malloc(cap);
    size_t used = 0;
    int i;
    if (!text) return NULL;
    for (i = 0; i < 12; i++) {
        const char *sentence =
            "Paragraph text with words and punctuation, used for an incremental edit.";
        int j;
        for (j = 0; j < 3; j++) {
            size_t n = strlen(sentence);
            if (used + n + 2 >= cap) break;
            memcpy(text + used, sentence, n);
            used += n;
            text[used++] = ' ';
        }
        if (used + 2 >= cap) break;
        text[used++] = '\n';
        text[used++] = '\n';
    }
    text[used] = '\0';
    *len = used;
    return text;
}

static void note_diff_node(const yamd_md_node *a, const yamd_md_node *b, int depth) {
    const yamd_md_node *ca;
    const yamd_md_node *cb;
    if (!a || !b) {
        yamd_test_note("depth %d: one side is null", depth);
        return;
    }
    if (a->type != b->type || a->start != b->start || a->end != b->end ||
        a->content_start != b->content_start || a->content_end != b->content_end ||
        a->literal_len != b->literal_len) {
        yamd_test_note("depth %d: %s[%lu,%lu] content[%lu,%lu] lit=%lu vs %s[%lu,%lu] content[%lu,%lu] lit=%lu",
                       depth, yamd_md_type_name(a->type), (unsigned long)a->start,
                       (unsigned long)a->end, (unsigned long)a->content_start,
                       (unsigned long)a->content_end, (unsigned long)a->literal_len,
                       yamd_md_type_name(b->type), (unsigned long)b->start,
                       (unsigned long)b->end, (unsigned long)b->content_start,
                       (unsigned long)b->content_end, (unsigned long)b->literal_len);
        return;
    }
    ca = a->first_child;
    cb = b->first_child;
    while (ca && cb) {
        if (!node_equal(ca, cb)) {
            note_diff_node(ca, cb, depth + 1);
            return;
        }
        ca = ca->next;
        cb = cb->next;
    }
    if (ca || cb) yamd_test_note("depth %d: child count differs", depth);
}

static void note_tree(const char *what, const yamd_md_document *actual,
                      const yamd_md_document *expected) {
    const yamd_md_node *a = yamd_md_root_const(actual)->first_child;
    const yamd_md_node *b = yamd_md_root_const(expected)->first_child;
    int index = 0;
    while (a && b) {
        if (!node_equal(a, b)) {
            size_t k = 0;
            size_t n = a->literal_len < b->literal_len ? a->literal_len : b->literal_len;
            while (k < n && a->literal && b->literal && a->literal[k] == b->literal[k]) k++;
            yamd_test_note("%s at top-level %d: incremental %s[%lu,%lu] lit=%lu vs full %s[%lu,%lu] lit=%lu, first byte diff %lu",
                           what, index, yamd_md_type_name(a->type), (unsigned long)a->start,
                           (unsigned long)a->end, (unsigned long)a->literal_len,
                           yamd_md_type_name(b->type), (unsigned long)b->start,
                           (unsigned long)b->end, (unsigned long)b->literal_len,
                           (unsigned long)k);
            if (a->literal && b->literal) {
                size_t from = k > 20 ? k - 20 : 0;
                yamd_test_note("inc  ...%.*s...", 40, a->literal + from);
                yamd_test_note("full ...%.*s...", 40, b->literal + from);
            }
            return;
        }
        a = a->next;
        b = b->next;
        index++;
    }
    if (a || b) yamd_test_note("%s: different child count", what);
}

static void case_incremental_equivalence(void) {
    yamd_md_options options;
    size_t len;
    char *text = build_document(&len);
    yamd_md_document *inc;
    uint64_t state = 20261211ull;
    int step;

    YAMD_CHECK(text != NULL);
    if (!text) return;
    yamd_md_options_gfm(&options);
    inc = yamd_md_parse(text, len, &options);
    YAMD_CHECK(inc != NULL);
    if (!inc) {
        free(text);
        return;
    }
    for (step = 0; step < 1000; step++) {
        size_t start;
        char replacement = "abcXYZ .,"[next_random(&state) % 10];
        yamd_md_document *full;
        do {
            start = (size_t)(next_random(&state) % len);
        } while (text[start] == '\n' || text[start] == '\r');
        text[start] = replacement;
        if (!yamd_md_update(inc, text, len, start, start + 1)) {
            YAMD_CHECK(0);
            yamd_test_note("update failed at step %d", step);
            break;
        }
        if (yamd_md_root_const(inc)->end != len) {
            YAMD_CHECK(0);
            yamd_test_note("root end %lu != len %lu after step %d",
                           (unsigned long)yamd_md_root_const(inc)->end, (unsigned long)len, step);
            break;
        }
        full = yamd_md_parse(text, len, &options);
        if (!full) {
            YAMD_CHECK(0);
            yamd_test_note("full parse failed at step %d", step);
            break;
        }
        yamd_md_settle(inc);
        if (!tree_equal(yamd_md_root_const(inc), yamd_md_root_const(full))) {
            YAMD_CHECK(0);
            yamd_test_note("step %d start=%lu", step, (unsigned long)start);
            note_tree("incremental tree differs from full parse", inc, full);
            note_diff_node(yamd_md_root_const(inc), yamd_md_root_const(full), 0);
            yamd_md_free(full);
            break;
        }
        yamd_md_free(full);
    }
    for (step = 0; step < 200; step++) {
        size_t start;
        yamd_md_document *full;
        char replacement = "abcXYZ .,"[next_random(&state) % 10];
        int insert_mode = (int)(next_random(&state) & 1u);
        if (insert_mode) {
            start = (size_t)(next_random(&state) % (len + 1));
            if (len + 1 >= 16000) continue;
            memmove(text + start + 1, text + start, len - start + 1);
            text[start] = replacement;
            len++;
            if (!yamd_md_update(inc, text, len, start, start)) break;
        } else {
            do {
                start = (size_t)(next_random(&state) % len);
            } while (text[start] == '\n' || text[start] == '\r');
            memmove(text + start, text + start + 1, len - start);
            len--;
            if (!yamd_md_update(inc, text, len, start, start + 1)) break;
        }
        full = yamd_md_parse(text, len, &options);
        if (!full) {
            YAMD_CHECK(0);
            break;
        }
        yamd_md_settle(inc);
        if (!tree_equal(yamd_md_root_const(inc), yamd_md_root_const(full))) {
            YAMD_CHECK(0);
            note_tree("mixed edit differs", inc, full);
            note_diff_node(yamd_md_root_const(inc), yamd_md_root_const(full), 0);
            yamd_md_free(full);
            break;
        }
        yamd_md_free(full);
    }
    yamd_md_free(inc);
    free(text);
}

static void case_incremental_ids(void) {
    yamd_md_options options;
    size_t len;
    char *text = build_document(&len);
    yamd_md_document *doc;
    size_t first_id, last_id, middle_id;
    size_t pos;
    int i;

    YAMD_CHECK(text != NULL);
    if (!text) return;
    yamd_md_options_gfm(&options);
    doc = yamd_md_parse(text, len, &options);
    YAMD_CHECK(doc != NULL);
    if (!doc) {
        free(text);
        return;
    }
    {
        const yamd_md_node *first = yamd_md_root_const(doc)->first_child;
        const yamd_md_node *middle = first;
        const yamd_md_node *last;
        for (i = 0; i < 5 && middle; i++) middle = middle->next;
        last = yamd_md_root_const(doc)->last_child;
        YAMD_CHECK(first != NULL && middle != NULL && last != NULL);
        if (!first || !middle || !last) {
            yamd_md_free(doc);
            free(text);
            return;
        }
        first_id = first->id;
        middle_id = middle->id;
        last_id = last->id;
        pos = middle->start + 3;
    }
    text[pos] = (text[pos] == 'x') ? 'y' : 'x';
    YAMD_CHECK(yamd_md_update(doc, text, len, pos, pos + 1));
    {
        const yamd_md_node *first = yamd_md_root_const(doc)->first_child;
        const yamd_md_node *middle = first;
        const yamd_md_node *last = yamd_md_root_const(doc)->last_child;
        for (i = 0; i < 5 && middle; i++) middle = middle->next;
        YAMD_CHECK(first != NULL && middle != NULL && last != NULL);
        if (first) YAMD_CHECK_INT(first->id, first_id);
        if (last) YAMD_CHECK_INT(last->id, last_id);
        if (middle) YAMD_CHECK(middle->id != middle_id);
    }
    yamd_md_free(doc);
    free(text);
}

static const yamd_test_case k_cases[] = {
    { "TC-MD-008", "增量等价：1000 次单字节替换与 200 次插入/删除后与全量解析一致", 2,
      case_incremental_equivalence },
    { "TC-MD-009", "节点编号：修改中部段落后，范围之外的节点编号不变", 1,
      case_incremental_ids }
};

const yamd_test_suite yamd_suite_inc = { "incremental", k_cases,
                                        (int)(sizeof k_cases / sizeof k_cases[0]) };
