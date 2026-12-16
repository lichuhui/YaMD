/* TC-WYS-019: random keys and commands over the M4 editing model.
 *
 * The fuzzer drives the same entry points the rendered/source key route calls
 * (editor text, block edit rules, format commands, document undo/redo) without
 * building a window frame per operation: a full frame on a tiny canvas still
 * costs CUI's build/paint, which would turn a million keys into minutes. The
 * frame wiring itself is covered by the TC-WYS/TC-SHELL cases.
 *
 * After every operation it checks:
 *
 *   I1  the document text is valid UTF-8;
 *   I3  every block's atoms cover its source range exactly (yamd_model_check);
 *   I8  the caret and selection anchor are grapheme cluster boundaries.
 *
 * Forward operations run in short batches with a clean undo history. At the end
 * of each batch every transaction is undone, the buffer must equal the start of
 * the batch byte for byte (I5), then every transaction is redone and the buffer
 * must equal the end state. Random undo/redo commands are also issued between
 * batches, and are checked for I1/I3/I8 like any other operation.
 */
#include "wys_fuzz.h"

#include "core/display.h"
#include "core/doc.h"
#include "core/edit_rules.h"
#include "core/format.h"
#include "core/grapheme.h"
#include "core/md.h"
#include "core/model.h"
#include "core/utf8.h"
#include "shell/editor_view.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WYS_MAX_DOC 1536u
#define WYS_BUF_CAP 4096u

static uint64_t next_random(uint64_t *state) {
    uint64_t x = *state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *state = x;
    return x * 0x2545F4914F6CDD1Dull;
}

static uint32_t random_below(uint64_t *state, uint32_t n) {
    if (n == 0) return 0;
    return (uint32_t)(next_random(state) % (uint64_t)n);
}

static int random_chance(uint64_t *state, uint32_t numerator, uint32_t denominator) {
    return random_below(state, denominator) < numerator;
}

static char g_last_action[160] = "init";

static int fail(char *err, size_t cap, uint64_t seed, size_t op, const char *fmt, ...) {
    char body[320];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(body, sizeof body, fmt, ap);
    va_end(ap);
    snprintf(err, cap, "op %lu: %s [after %s]", (unsigned long)op, body, g_last_action);
    (void)seed;
    return 1;
}

static const char *const k_base_doc =
    "# Title\n\n"
    "Paragraph with **bold**, *italic*, ~~strike~~, `code`, [link](url), and 中文文字 👍🏽.\n\n"
    "- item one\n"
    "- [ ] task\n"
    "- [x] done\n\n"
    "1. ordered one\n"
    "2. ordered two\n\n"
    "> quote line\n> second line\n\n"
    "```\nint x = 1;\n```\n\n"
    "| a | b |\n| - | - |\n| c | d |\n\n"
    "---\n\n"
    "<div align=\"center\">\ncenter text\n</div>\n\n"
    "H~2~O and X^2^ and $x^2$ and ==hi==\n";

static const char *const k_pieces[] = {
    "word ", "text ", "中文 ", "段落 ", "# head\n", "## sub\n", "\n", "\n\n",
    "- item\n", "1. ordered\n", "> quote\n", "`code` ", "**bold** ", "*italic* ",
    "~~del~~ ", "| a | b |\n", "| - | - |\n", "---\n", "```\ncode\n```\n",
    "[link](url) ", "![alt](a.png) ", "- [ ] task\n", "- [x] done\n",
    "<div align=\"center\">\n", "</div>\n", "$x$ ", "H~2~O ", "X^2^ "
};

static const char *const k_inputs[] = {
    "a", "x", "b", " ", "\n", "\t", "中", "文", "，", "👍🏽", "é",
    "**", "*", "_", "~~", "`", "[", "]", "(", ")", "# ", "- ", "1. ", "> ",
    "---\n", "| a | b |\n", "```", "<div>", "</div>", "[ ]", "[x]", "\\*",
    "&amp;", "$x$"
};

static const size_t k_input_count = sizeof k_inputs / sizeof k_inputs[0];

static void build_random_doc(uint64_t *rng, char *out, size_t cap, size_t *out_len) {
    size_t used = 0;
    size_t pieces;
    if (random_chance(rng, 1, 8)) {
        size_t n = strlen(k_base_doc);
        if (n >= cap) n = cap - 1;
        memcpy(out, k_base_doc, n);
        out[n] = '\0';
        *out_len = n;
        return;
    }
    pieces = (size_t)random_below(rng, 24) + 2;
    while (pieces-- > 0) {
        const char *piece = k_pieces[random_below(rng, (uint32_t)(sizeof k_pieces / sizeof k_pieces[0]))];
        size_t n = strlen(piece);
        if (used + n + 1 > cap) break;
        memcpy(out + used, piece, n);
        used += n;
    }
    out[used] = '\0';
    *out_len = used;
}

static size_t random_boundary(const yamd_doc *doc, uint64_t *rng) {
    const char *text = yamd_doc_text(doc);
    size_t pos;
    if (doc->len == 0) return 0;
    pos = (size_t)random_below(rng, (uint32_t)(doc->len + 1));
    while (pos > 0 && !yamd_grapheme_is_boundary(text, doc->len, pos)) pos--;
    return pos;
}

static int check_i1_i8(yamd_doc *doc, yamd_wys_fuzz_stats *st, char *err, size_t err_cap,
                       size_t op) {
    const char *text = yamd_doc_text(doc);
    if (!text) return fail(err, err_cap, 0, op, "document text is NULL");
    if (!yamd_utf8_valid(text, doc->len))
        return fail(err, err_cap, 0, op, "I1: buffer is not valid UTF-8 (len %lu)", (unsigned long)doc->len);
    st->i1_checks++;
    if (doc->caret > doc->len || doc->anchor > doc->len)
        return fail(err, err_cap, 0, op, "I8: endpoint out of range (caret %lu anchor %lu len %lu)",
                    (unsigned long)doc->caret, (unsigned long)doc->anchor, (unsigned long)doc->len);
    if (!yamd_grapheme_is_boundary(text, doc->len, doc->caret))
        return fail(err, err_cap, 0, op, "I8: caret %lu is not a grapheme boundary",
                    (unsigned long)doc->caret);
    if (!yamd_grapheme_is_boundary(text, doc->len, doc->anchor))
        return fail(err, err_cap, 0, op, "I8: anchor %lu is not a grapheme boundary",
                    (unsigned long)doc->anchor);
    st->i8_checks++;
    return 0;
}

static int check_i3(yamd_doc *doc, yamd_wys_fuzz_stats *st, char *err, size_t err_cap, size_t op) {
    yamd_md_options options;
    yamd_md_document *md;
    yamd_model_violation bad;
    int rc;
    const char *text = yamd_doc_text(doc);

    yamd_md_options_typora(&options);
    options.defer_inlines = 1;
    md = yamd_md_parse(text, doc->len, &options);
    if (!md) return fail(err, err_cap, 0, op, "I3: parse returned NULL (len %lu)", (unsigned long)doc->len);
    memset(&bad, 0, sizeof bad);
    rc = yamd_model_check(md, &bad);
    if (rc != 0) {
        const char *type = bad.block ? yamd_md_type_name(bad.block->type) : "?";
        unsigned long at = (unsigned long)bad.gap.at;
        yamd_md_free(md);
        return fail(err, err_cap, 0, op, "I3: atoms do not cover block %s at %lu (overlap=%d)",
                    type, at, bad.gap.overlap);
    }
    yamd_md_free(md);
    st->i3_checks++;
    return 0;
}

static int check_all(yamd_doc *doc, yamd_wys_fuzz_stats *st, char *err, size_t err_cap, size_t op) {
    int rc = check_i1_i8(doc, st, err, err_cap, op);
    if (rc) return rc;
    return check_i3(doc, st, err, err_cap, op);
}

static int find_task_marker(const char *text, size_t len, uint64_t *rng, size_t *out) {
    size_t start;
    size_t i;
    if (len < 3 || !text) return 0;
    start = (size_t)random_below(rng, (uint32_t)len);
    for (i = 0; i < len; i++) {
        size_t at = start + i;
        if (at >= len) at -= len;
        if (at + 2 >= len) continue;
        if (text[at] == '[' && (text[at + 1] == ' ' || text[at + 1] == 'x' || text[at + 1] == 'X') &&
            text[at + 2] == ']') {
            *out = at;
            return 1;
        }
    }
    return 0;
}

static void move_vertical(yamd_editor_view *editor, yamd_doc *doc, int dir, int shift) {
    size_t anchor = doc->anchor;
    (void)yamd_editor_move_line(editor, doc, dir);
    if (shift) doc->anchor = anchor;
    else doc->anchor = doc->caret;
}

static void move_home_end(yamd_editor_view *editor, yamd_doc *doc, int to_end, int shift) {
    size_t anchor = doc->anchor;
    (void)yamd_editor_move_to(editor, doc, to_end);
    if (shift) doc->anchor = anchor;
    else doc->anchor = doc->caret;
}

static void move_page(yamd_editor_view *editor, yamd_doc *doc, int dir, int shift) {
    size_t anchor = doc->anchor;
    (void)yamd_editor_page(editor, doc, dir);
    if (shift) doc->anchor = anchor;
    else doc->anchor = doc->caret;
}

static void forward_key(yamd_doc *doc, yamd_editor_view *editor, int rendered, uint64_t *rng,
                        yamd_wys_fuzz_stats *st) {
    static const yamd_ui_key k_keys[] = {
        YAMD_UI_KEY_BACKSPACE, YAMD_UI_KEY_DELETE, YAMD_UI_KEY_ENTER, YAMD_UI_KEY_TAB,
        YAMD_UI_KEY_LEFT, YAMD_UI_KEY_RIGHT, YAMD_UI_KEY_UP, YAMD_UI_KEY_DOWN,
        YAMD_UI_KEY_HOME, YAMD_UI_KEY_END, YAMD_UI_KEY_PAGE_UP, YAMD_UI_KEY_PAGE_DOWN
    };
    yamd_ui_key key = k_keys[random_below(rng, (uint32_t)(sizeof k_keys / sizeof k_keys[0]))];
    int shift = random_chance(rng, 1, 4);
    int ctrl = 0;
    int to_end = key == YAMD_UI_KEY_END;

    snprintf(g_last_action, sizeof g_last_action, "key %d shift %d rendered %d", (int)key, shift,
             rendered);
    st->key_ops++;
    if (random_chance(rng, 1, 40)) {
        yamd_doc_select_all(doc);
        return;
    }
    if (key == YAMD_UI_KEY_ENTER || key == YAMD_UI_KEY_BACKSPACE || key == YAMD_UI_KEY_DELETE) {
        if (rendered) {
            if (key == YAMD_UI_KEY_ENTER) (void)yamd_edit_enter(doc, shift);
            else if (key == YAMD_UI_KEY_BACKSPACE) (void)yamd_edit_backspace(doc);
            else (void)yamd_edit_delete(doc);
        } else {
            if (key == YAMD_UI_KEY_ENTER) (void)yamd_editor_key(doc, key, ctrl, shift, 0);
            else if (key == YAMD_UI_KEY_BACKSPACE) (void)yamd_doc_backspace(doc);
            else (void)yamd_doc_delete(doc);
        }
        return;
    }
    if (key == YAMD_UI_KEY_TAB) {
        if (rendered) (void)yamd_edit_tab(doc, shift);
        else (void)yamd_doc_insert(doc, "\t", 1);
        return;
    }
    if (key == YAMD_UI_KEY_LEFT || key == YAMD_UI_KEY_RIGHT) {
        int dir = key == YAMD_UI_KEY_RIGHT ? 1 : -1;
        if (shift) yamd_doc_extend(doc, dir);
        else if (dir > 0) yamd_doc_right(doc);
        else yamd_doc_left(doc);
        return;
    }
    if (key == YAMD_UI_KEY_UP || key == YAMD_UI_KEY_DOWN) {
        move_vertical(editor, doc, key == YAMD_UI_KEY_DOWN ? 1 : -1, shift);
        return;
    }
    if (key == YAMD_UI_KEY_HOME || key == YAMD_UI_KEY_END) {
        if (random_chance(rng, 1, 8)) ctrl = 1;
        if (ctrl) {
            size_t want = to_end ? doc->len : 0;
            if (shift) doc->caret = want;
            else doc->caret = doc->anchor = want;
        } else {
            move_home_end(editor, doc, to_end, shift);
        }
        return;
    }
    if (key == YAMD_UI_KEY_PAGE_UP || key == YAMD_UI_KEY_PAGE_DOWN) {
        move_page(editor, doc, key == YAMD_UI_KEY_PAGE_DOWN ? 1 : -1, shift);
    }
}

static void forward_command(yamd_doc *doc, int *rendered, uint64_t *rng,
                            yamd_wys_fuzz_stats *st) {
    unsigned choice = random_below(rng, 100);
    snprintf(g_last_action, sizeof g_last_action, "command choice %u caret %lu anchor %lu len %lu",
             choice, (unsigned long)doc->caret, (unsigned long)doc->anchor,
             (unsigned long)doc->len);
    st->command_ops++;
    if (choice < 10) {
        static const yamd_format_inline k_inline[] = {
            YAMD_FORMAT_BOLD, YAMD_FORMAT_ITALIC, YAMD_FORMAT_STRIKE, YAMD_FORMAT_CODE
        };
        (void)yamd_format_toggle_inline(
            doc, k_inline[random_below(rng, (uint32_t)(sizeof k_inline / sizeof k_inline[0]))]);
    } else if (choice < 18) {
        (void)yamd_format_link(doc);
    } else if (choice < 32) {
        (void)yamd_format_heading(doc, (int)random_below(rng, 7));
    } else if (choice < 38) {
        size_t at = 0;
        const char *text = yamd_doc_text(doc);
        if (find_task_marker(text, doc->len, rng, &at)) (void)yamd_edit_toggle_task(doc, at);
    } else if (choice < 44) {
        *rendered = !*rendered;
    } else if (choice < 50) {
        size_t at = random_boundary(doc, rng);
        if (random_chance(rng, 1, 2)) {
            doc->caret = doc->anchor = at;
        } else {
            doc->anchor = at;
            doc->caret = random_boundary(doc, rng);
        }
    } else {
        /* The remaining command slots are text edits via the editor path too;
         * keep the command class dominated by the document commands above. */
        (void)yamd_format_toggle_inline(doc, YAMD_FORMAT_BOLD);
    }
}

static void forward_op(yamd_doc *doc, yamd_editor_view *editor, int *rendered, uint64_t *rng,
                       yamd_wys_fuzz_stats *st) {
    unsigned choice = random_below(rng, 100);
    unsigned before = doc->revision;

    if (choice < 34) {
        const char *text = k_inputs[random_below(rng, (uint32_t)k_input_count)];
        snprintf(g_last_action, sizeof g_last_action, "text len %lu caret %lu anchor %lu",
                 (unsigned long)strlen(text), (unsigned long)doc->caret,
                 (unsigned long)doc->anchor);
        (void)yamd_editor_text(doc, text, strlen(text));
        st->text_ops++;
    } else if (choice < 78) {
        forward_key(doc, editor, *rendered, rng, st);
    } else {
        forward_command(doc, rendered, rng, st);
    }
    if (doc->revision != before) {
        st->edit_steps++;
        if (choice >= 78) st->command_edits++;
    }
}

static int text_equals(const yamd_doc *doc, const char *expected, size_t len) {
    const char *text = yamd_doc_text(doc);
    if (!text || doc->len != len) return 0;
    return len == 0 || memcmp(text, expected, len) == 0;
}

int yamd_wys_fuzz_run(size_t iterations, uint64_t seed, yamd_wys_fuzz_stats *stats, char *err,
                      size_t err_cap, int quiet) {
    yamd_doc doc;
    yamd_editor_view editor;
    yamd_wys_fuzz_stats local;
    static char start_buf[WYS_BUF_CAP];
    static char end_buf[WYS_BUF_CAP];
    uint64_t rng = seed ? seed : 0x9E3779B97F4A7C15ull;
    int rendered = 1;
    size_t done = 0;
    size_t generated_len = 0;
    char generated[WYS_BUF_CAP];
    int rc = 0;

    memset(&local, 0, sizeof local);
    if (err && err_cap) err[0] = '\0';
    yamd_doc_init(&doc);
    yamd_editor_init(&editor);
    build_random_doc(&rng, generated, sizeof generated, &generated_len);
    if (!yamd_doc_set_text(&doc, generated, generated_len)) {
        if (err && err_cap) snprintf(err, err_cap, "cannot initialise the document");
        yamd_doc_free(&doc);
        return 1;
    }

    while (done < iterations && rc == 0) {
        /* A random undo/redo command between batches: checked like every other
         * operation. Redo has its own coverage through the I5 redo-all pass. */
        if (random_chance(&rng, 1, 8)) {
            int want_undo = random_chance(&rng, 1, 2);
            snprintf(g_last_action, sizeof g_last_action, "%s cmd caret %lu anchor %lu len %lu",
                     want_undo ? "undo" : "redo", (unsigned long)doc.caret,
                     (unsigned long)doc.anchor, (unsigned long)doc.len);
            if (want_undo) {
                if (yamd_doc_undo(&doc)) local.undo_cmds++;
            } else {
                if (yamd_doc_redo(&doc)) local.redo_cmds++;
            }
            done++;
            rc = check_all(&doc, &local, err, err_cap, done);
            if (rc) break;
            continue;
        }

        if (doc.len > WYS_MAX_DOC || random_chance(&rng, 1, 512)) {
            size_t caret, anchor;
            build_random_doc(&rng, generated, sizeof generated, &generated_len);
            if (!yamd_doc_set_text(&doc, generated, generated_len)) {
                rc = fail(err, err_cap, seed, done, "set_text failed");
                break;
            }
            caret = random_boundary(&doc, &rng);
            anchor = random_boundary(&doc, &rng);
            doc.caret = caret;
            doc.anchor = anchor;
            local.resets++;
            rc = check_all(&doc, &local, err, err_cap, done);
            if (rc) break;
        } else {
            size_t caret = doc.caret, anchor = doc.anchor;
            const char *cur = yamd_doc_text(&doc);
            if (!cur || doc.len >= sizeof start_buf) {
                rc = fail(err, err_cap, seed, done, "document too long (%lu)", (unsigned long)doc.len);
                break;
            }
            if (doc.len) memcpy(start_buf, cur, doc.len);
            start_buf[doc.len] = '\0';
            /* A clean undo history at the start of the batch; the text is kept
             * as it is so the I5 pass compares against this exact buffer. */
            if (!yamd_doc_set_text(&doc, start_buf, doc.len)) {
                rc = fail(err, err_cap, seed, done, "set_text failed at batch start");
                break;
            }
            doc.caret = caret;
            doc.anchor = anchor;
        }

        {
            size_t batch = (size_t)random_below(&rng, 12) + 1;
            size_t start_len = doc.len;
            const char *end_text;
            size_t end_len;
            size_t k;

            if (batch > iterations - done) batch = iterations - done;
            if (start_len >= sizeof start_buf) {
                rc = fail(err, err_cap, seed, done, "batch start length %lu exceeds buffer",
                          (unsigned long)start_len);
                break;
            }
            if (start_len) memcpy(start_buf, yamd_doc_text(&doc), start_len);
            start_buf[start_len] = '\0';

            for (k = 0; k < batch && rc == 0; k++) {
                forward_op(&doc, &editor, &rendered, &rng, &local);
                done++;
                rc = check_all(&doc, &local, err, err_cap, done);
            }
            if (rc) break;

            end_text = yamd_doc_text(&doc);
            end_len = doc.len;
            if (end_len >= sizeof end_buf) {
                rc = fail(err, err_cap, seed, done, "batch end length %lu exceeds buffer",
                          (unsigned long)end_len);
                break;
            }
            if (end_len) memcpy(end_buf, end_text, end_len);
            end_buf[end_len] = '\0';

            /* I5: undo every transaction of the batch; the buffer must return
             * to the batch start byte for byte. */
            while (yamd_doc_can_undo(&doc)) {
                if (!yamd_doc_undo(&doc)) {
                    rc = fail(err, err_cap, seed, done, "I5: undo returned false while can_undo");
                    break;
                }
                local.undo_steps++;
                rc = check_all(&doc, &local, err, err_cap, done);
                if (rc) break;
                if (local.undo_steps > iterations * 64u + 100000u) {
                    rc = fail(err, err_cap, seed, done, "I5: undo did not terminate");
                    break;
                }
            }
            if (rc) break;
            if (!text_equals(&doc, start_buf, start_len)) {
                rc = fail(err, err_cap, seed, done,
                          "I5: buffer after undoing the batch differs (len %lu vs %lu)",
                          (unsigned long)doc.len, (unsigned long)start_len);
                break;
            }
            local.i5_checks++;

            /* Redo every transaction; the buffer must return to the batch end. */
            while (yamd_doc_can_redo(&doc)) {
                if (!yamd_doc_redo(&doc)) {
                    rc = fail(err, err_cap, seed, done, "I5: redo returned false while can_redo");
                    break;
                }
                local.redo_steps++;
                rc = check_all(&doc, &local, err, err_cap, done);
                if (rc) break;
                if (local.redo_steps > iterations * 64u + 100000u) {
                    rc = fail(err, err_cap, seed, done, "I5: redo did not terminate");
                    break;
                }
            }
            if (rc) break;
            if (!text_equals(&doc, end_buf, end_len)) {
                rc = fail(err, err_cap, seed, done,
                          "I5: buffer after redoing the batch differs (len %lu vs %lu)",
                          (unsigned long)doc.len, (unsigned long)end_len);
                break;
            }
        }
    }

    local.iterations = done;
    if (rc != 0 && err && err_cap) {
        FILE *dump = fopen("wys_fuzz_fail.md", "wb");
        if (dump) {
            const char *text = yamd_doc_text(&doc);
            if (text) fwrite(text, 1, doc.len, dump);
            fclose(dump);
            {
                char keep[512];
                snprintf(keep, sizeof keep, "%s (wrote wys_fuzz_fail.md)", err);
                snprintf(err, err_cap, "%s", keep);
            }
        }
    }
    if (stats) *stats = local;
    if (!quiet && rc == 0) {
        printf("wys_fuzz: %lu iterations, seed %llu, text %lu key %lu command %lu (%lu command "
               "edits), i1 %lu i3 %lu i5 %lu i8 %lu, undo %lu/%lu redo %lu/%lu steps/cmds, "
               "resets %lu\n",
               (unsigned long)local.iterations, (unsigned long long)seed,
               (unsigned long)local.text_ops, (unsigned long)local.key_ops,
               (unsigned long)local.command_ops, (unsigned long)local.command_edits,
               (unsigned long)local.i1_checks, (unsigned long)local.i3_checks,
               (unsigned long)local.i5_checks, (unsigned long)local.i8_checks,
               (unsigned long)local.undo_steps, (unsigned long)local.undo_cmds,
               (unsigned long)local.redo_steps, (unsigned long)local.redo_cmds,
               (unsigned long)local.resets);
    }
    yamd_doc_free(&doc);
    return rc;
}
