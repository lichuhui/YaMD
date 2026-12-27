#include "service/recent_files.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static unsigned char ascii_fold(unsigned char c) {
    if (c >= (unsigned char)'A' && c <= (unsigned char)'Z') {
        return (unsigned char)(c + ('a' - 'A'));
    }
    return c;
}

static int path_equal(const char *a, const char *b) {
    size_t i;
    if (!a || !b) return 0;
    for (i = 0; i < (size_t)YAMD_RECENT_PATH_MAX; i++) {
        unsigned char ca = (unsigned char)a[i];
        unsigned char cb = (unsigned char)b[i];
        if (ascii_fold(ca) != ascii_fold(cb)) return 0;
        if (ca == 0) return 1;
    }
    return 0;
}

static int clamped_count(const yamd_recent_files *rf) {
    int n;
    if (!rf) return 0;
    n = rf->count;
    if (n < 0) return 0;
    if (n > YAMD_RECENT_MAX) return YAMD_RECENT_MAX;
    return n;
}

static void make_entry(yamd_recent_entry *e, const char *path, size_t len, int pinned) {
    memset(e, 0, sizeof *e);
    if (len != 0) memcpy(e->path, path, len);
    e->path[len] = '\0';
    e->pinned = pinned ? 1 : 0;
}

static void move_to_group_front(yamd_recent_files *rf, int index, int pinned_flag) {
    yamd_recent_entry saved = rf->items[index];
    int i, pos;
    for (i = index; i < rf->count - 1; i++) rf->items[i] = rf->items[i + 1];
    rf->count--;
    if (pinned_flag) {
        pos = 0;
    } else {
        pos = 0;
        while (pos < rf->count && rf->items[pos].pinned) pos++;
    }
    for (i = rf->count; i > pos; i--) rf->items[i] = rf->items[i - 1];
    saved.pinned = pinned_flag ? 1 : 0;
    rf->items[pos] = saved;
    rf->count++;
}

void yamd_recent_files_init(yamd_recent_files *rf) {
    if (!rf) return;
    memset(rf, 0, sizeof *rf);
    rf->save_history = 1;
}

int yamd_recent_files_add(yamd_recent_files *rf, const char *path) {
    size_t len = 0;
    int count, i, pos;
    if (!rf || !path) return 0;
    while (len < (size_t)YAMD_RECENT_PATH_MAX && path[len] != '\0') len++;
    if (len == 0 || len >= (size_t)YAMD_RECENT_PATH_MAX) return 0;
    if (rf->save_history == 0) return 0;

    count = clamped_count(rf);
    rf->count = count;
    for (i = 0; i < count; i++) {
        if (path_equal(rf->items[i].path, path)) {
            move_to_group_front(rf, i, rf->items[i].pinned);
            return 1;
        }
    }

    if (count == YAMD_RECENT_MAX) {
        int victim = -1;
        for (i = count - 1; i >= 0; i--) {
            if (!rf->items[i].pinned) {
                victim = i;
                break;
            }
        }
        if (victim < 0) return 0;
        for (i = victim; i < count - 1; i++) rf->items[i] = rf->items[i + 1];
        count--;
        rf->count = count;
    }

    pos = 0;
    while (pos < count && rf->items[pos].pinned) pos++;
    for (i = count; i > pos; i--) rf->items[i] = rf->items[i - 1];
    make_entry(&rf->items[pos], path, len, 0);
    rf->count = count + 1;
    return 1;
}

int yamd_recent_files_remove(yamd_recent_files *rf, const char *path) {
    int count, i, j;
    if (!rf || !path) return 0;
    count = clamped_count(rf);
    rf->count = count;
    for (i = 0; i < count; i++) {
        if (path_equal(rf->items[i].path, path)) {
            for (j = i; j < count - 1; j++) rf->items[j] = rf->items[j + 1];
            memset(&rf->items[count - 1], 0, sizeof rf->items[count - 1]);
            rf->count = count - 1;
            return 1;
        }
    }
    return 0;
}

int yamd_recent_files_pin(yamd_recent_files *rf, const char *path, int pinned) {
    int count, i;
    if (!rf || !path) return 0;
    count = clamped_count(rf);
    rf->count = count;
    for (i = 0; i < count; i++) {
        if (path_equal(rf->items[i].path, path)) {
            move_to_group_front(rf, i, pinned);
            return 1;
        }
    }
    return 0;
}

int yamd_recent_files_clear(yamd_recent_files *rf, int include_pinned) {
    int count, keep, removed, i;
    if (!rf) return 0;
    count = clamped_count(rf);
    if (include_pinned != 0) {
        memset(rf->items, 0, sizeof rf->items);
        rf->count = 0;
        return count;
    }
    keep = 0;
    for (i = 0; i < count; i++) {
        if (rf->items[i].pinned) {
            if (keep != i) rf->items[keep] = rf->items[i];
            keep++;
        }
    }
    removed = count - keep;
    for (i = keep; i < count; i++) {
        memset(&rf->items[i], 0, sizeof rf->items[i]);
    }
    rf->count = keep;
    return removed;
}

int yamd_recent_files_set_save_history(yamd_recent_files *rf, int enabled) {
    if (!rf) return 0;
    rf->save_history = enabled ? 1 : 0;
    return 1;
}

const char *yamd_recent_files_path_at(const yamd_recent_files *rf, int index) {
    if (!rf || index < 0 || index >= rf->count || index >= YAMD_RECENT_MAX) return NULL;
    return rf->items[index].path;
}

int yamd_recent_files_pinned_at(const yamd_recent_files *rf, int index) {
    if (!rf || index < 0 || index >= rf->count || index >= YAMD_RECENT_MAX) return 0;
    return rf->items[index].pinned ? 1 : 0;
}

typedef struct recent_writer {
    char *buf;
    size_t cap;
    size_t len;
    int failed;
} recent_writer;

static void writer_put_bytes(recent_writer *w, const char *s, size_t n) {
    if (w->failed) return;
    if (w->len >= w->cap || n > w->cap - 1 - w->len) {
        w->failed = 1;
        return;
    }
    if (n != 0) memcpy(w->buf + w->len, s, n);
    w->len += n;
    w->buf[w->len] = '\0';
}

static void writer_put_char(recent_writer *w, char c) {
    writer_put_bytes(w, &c, 1);
}

static void writer_put_cstr(recent_writer *w, const char *s) {
    writer_put_bytes(w, s, strlen(s));
}

static void writer_put_json_string(recent_writer *w, const char *s, size_t len) {
    static const char hex[] = "0123456789ABCDEF";
    size_t i;
    writer_put_char(w, '"');
    for (i = 0; i < len && !w->failed; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == (unsigned char)'"') {
            writer_put_cstr(w, "\\\"");
        } else if (c == (unsigned char)'\\') {
            writer_put_cstr(w, "\\\\");
        } else if (c < 0x20u) {
            char esc[6];
            esc[0] = '\\';
            esc[1] = 'u';
            esc[2] = '0';
            esc[3] = '0';
            esc[4] = hex[(c >> 4) & 0x0Fu];
            esc[5] = hex[c & 0x0Fu];
            writer_put_bytes(w, esc, sizeof esc);
        } else {
            writer_put_char(w, (char)c);
        }
    }
    writer_put_char(w, '"');
}

int yamd_recent_files_serialize(const yamd_recent_files *rf, char *buf, size_t cap) {
    recent_writer w;
    int i, count;
    if (!buf || cap == 0) return 0;
    buf[0] = '\0';
    if (!rf) return 0;

    w.buf = buf;
    w.cap = cap;
    w.len = 0;
    w.failed = 0;

    if (rf->save_history == 0) {
        writer_put_cstr(&w, "[]");
        if (w.failed) {
            buf[0] = '\0';
            return 0;
        }
        return 1;
    }

    count = clamped_count(rf);
    writer_put_char(&w, '[');
    for (i = 0; i < count && !w.failed; i++) {
        const char *path = rf->items[i].path;
        size_t len = 0;
        while (len < (size_t)YAMD_RECENT_PATH_MAX && path[len] != '\0') len++;
        if (i > 0) writer_put_char(&w, ',');
        writer_put_cstr(&w, "{\"path\":");
        writer_put_json_string(&w, path, len);
        writer_put_cstr(&w, rf->items[i].pinned ? ",\"pinned\":true}" : ",\"pinned\":false}");
    }
    writer_put_char(&w, ']');
    if (w.failed) {
        buf[0] = '\0';
        return 0;
    }
    buf[w.len] = '\0';
    return 1;
}

static void skip_ws(const char **p) {
    while (**p == ' ' || **p == '\t' || **p == '\n' || **p == '\r') (*p)++;
}

static int match_literal(const char **p, const char *lit) {
    const char *s = *p;
    while (*lit) {
        if (*s != *lit) return 0;
        s++;
        lit++;
    }
    *p = s;
    return 1;
}

static int parse_json_bool(const char **p, int *out) {
    if (match_literal(p, "true")) {
        *out = 1;
        return 1;
    }
    if (match_literal(p, "false")) {
        *out = 0;
        return 1;
    }
    return 0;
}

static int parse_hex4(const char **p, uint32_t *out) {
    uint32_t v = 0;
    int i;
    for (i = 0; i < 4; i++) {
        unsigned char c = (unsigned char)**p;
        uint32_t d;
        if (c >= (unsigned char)'0' && c <= (unsigned char)'9') {
            d = (uint32_t)(c - (unsigned char)'0');
        } else if (c >= (unsigned char)'a' && c <= (unsigned char)'f') {
            d = (uint32_t)(c - (unsigned char)'a') + 10u;
        } else if (c >= (unsigned char)'A' && c <= (unsigned char)'F') {
            d = (uint32_t)(c - (unsigned char)'A') + 10u;
        } else {
            return 0;
        }
        v = (v << 4) | d;
        (*p)++;
    }
    *out = v;
    return 1;
}

static void emit_byte(unsigned char b, char *out, size_t out_cap, size_t *stored, int *too_long) {
    if (out_cap > 1u && *stored < out_cap - 1u) {
        out[*stored] = (char)b;
        (*stored)++;
    } else {
        *too_long = 1;
    }
}

static void emit_utf8(uint32_t cp, char *out, size_t out_cap, size_t *stored, int *too_long) {
    if (cp < 0x80u) {
        emit_byte((unsigned char)cp, out, out_cap, stored, too_long);
    } else if (cp < 0x800u) {
        emit_byte((unsigned char)(0xC0u | (cp >> 6)), out, out_cap, stored, too_long);
        emit_byte((unsigned char)(0x80u | (cp & 0x3Fu)), out, out_cap, stored, too_long);
    } else if (cp < 0x10000u) {
        emit_byte((unsigned char)(0xE0u | (cp >> 12)), out, out_cap, stored, too_long);
        emit_byte((unsigned char)(0x80u | ((cp >> 6) & 0x3Fu)), out, out_cap, stored, too_long);
        emit_byte((unsigned char)(0x80u | (cp & 0x3Fu)), out, out_cap, stored, too_long);
    } else {
        emit_byte((unsigned char)(0xF0u | (cp >> 18)), out, out_cap, stored, too_long);
        emit_byte((unsigned char)(0x80u | ((cp >> 12) & 0x3Fu)), out, out_cap, stored, too_long);
        emit_byte((unsigned char)(0x80u | ((cp >> 6) & 0x3Fu)), out, out_cap, stored, too_long);
        emit_byte((unsigned char)(0x80u | (cp & 0x3Fu)), out, out_cap, stored, too_long);
    }
}

/* Scans one complete JSON string. Syntactically invalid strings return 0 even
 * after the output capacity is exceeded, so overlong entries are still fully
 * validated and can be skipped without corrupting the outer parse. */
static int parse_json_string(const char **p, char *out, size_t out_cap,
                             int *too_long, int *has_nul) {
    size_t stored = 0;
    if (**p != '"') return 0;
    (*p)++;
    *too_long = 0;
    *has_nul = 0;
    for (;;) {
        unsigned char c = (unsigned char)**p;
        if (c < 0x20u) return 0;
        if (c == (unsigned char)'"') {
            (*p)++;
            break;
        }
        if (c != (unsigned char)'\\') {
            emit_byte(c, out, out_cap, &stored, too_long);
            (*p)++;
            continue;
        }
        (*p)++;
        c = (unsigned char)**p;
        if (c == 0) return 0;
        (*p)++;
        switch (c) {
            case '"':
                emit_byte((unsigned char)'"', out, out_cap, &stored, too_long);
                break;
            case '\\':
                emit_byte((unsigned char)'\\', out, out_cap, &stored, too_long);
                break;
            case '/':
                emit_byte((unsigned char)'/', out, out_cap, &stored, too_long);
                break;
            case 'b':
                emit_byte(0x08u, out, out_cap, &stored, too_long);
                break;
            case 'f':
                emit_byte(0x0Cu, out, out_cap, &stored, too_long);
                break;
            case 'n':
                emit_byte(0x0Au, out, out_cap, &stored, too_long);
                break;
            case 'r':
                emit_byte(0x0Du, out, out_cap, &stored, too_long);
                break;
            case 't':
                emit_byte(0x09u, out, out_cap, &stored, too_long);
                break;
            case 'u': {
                uint32_t u1, u2, cp;
                if (!parse_hex4(p, &u1)) return 0;
                if (u1 >= 0xD800u && u1 <= 0xDBFFu) {
                    if ((*p)[0] != '\\' || (*p)[1] != 'u') return 0;
                    *p += 2;
                    if (!parse_hex4(p, &u2)) return 0;
                    if (u2 < 0xDC00u || u2 > 0xDFFFu) return 0;
                    cp = 0x10000u + ((u1 - 0xD800u) << 10) + (u2 - 0xDC00u);
                } else if (u1 >= 0xDC00u && u1 <= 0xDFFFu) {
                    return 0;
                } else {
                    cp = u1;
                }
                if (cp == 0) *has_nul = 1;
                emit_utf8(cp, out, out_cap, &stored, too_long);
                break;
            }
            default:
                return 0;
        }
    }
    if (out_cap != 0) out[stored] = '\0';
    return 1;
}

/* Caller guarantees tmp->count < YAMD_RECENT_MAX and a valid non-empty path.
 * Appends to the end of its group so input order is preserved within groups. */
static void insert_loaded(yamd_recent_files *tmp, int *pinned_count,
                          const char *path, int pinned) {
    size_t len = 0;
    int pos, j;
    while (len < (size_t)(YAMD_RECENT_PATH_MAX - 1) && path[len] != '\0') len++;
    if (pinned) {
        pos = *pinned_count;
        if (pos > tmp->count) pos = tmp->count;
    } else {
        pos = tmp->count;
    }
    for (j = tmp->count; j > pos; j--) tmp->items[j] = tmp->items[j - 1];
    make_entry(&tmp->items[pos], path, len, pinned);
    tmp->count++;
    if (pinned) (*pinned_count)++;
}

int yamd_recent_files_deserialize(yamd_recent_files *rf, const char *json) {
    yamd_recent_files *tmp;
    const char *p;
    int pinned_count = 0;

    if (!rf || !json) return 0;
    tmp = (yamd_recent_files *)malloc(sizeof *tmp);
    if (!tmp) return 0;
    memset(tmp, 0, sizeof *tmp);
    tmp->save_history = rf->save_history;

    p = json;
    skip_ws(&p);
    if (*p != '[') goto fail;
    p++;
    skip_ws(&p);
    if (*p == ']') {
        p++;
    } else {
        for (;;) {
            char path[YAMD_RECENT_PATH_MAX] = { 0 };
            int too_long = 0, has_nul = 0, pinned = 0;
            if (*p == '"') {
                if (!parse_json_string(&p, path, sizeof path, &too_long, &has_nul)) goto fail;
            } else if (*p == '{') {
                int have_path = 0, have_pinned = 0;
                p++;
                skip_ws(&p);
                if (*p == '}') goto fail;
                for (;;) {
                    char key[16] = { 0 };
                    int key_too_long = 0, key_has_nul = 0;
                    if (*p != '"') goto fail;
                    if (!parse_json_string(&p, key, sizeof key, &key_too_long, &key_has_nul)) goto fail;
                    skip_ws(&p);
                    if (*p != ':') goto fail;
                    p++;
                    skip_ws(&p);
                    if (!key_too_long && !key_has_nul && strcmp(key, "path") == 0) {
                        if (have_path) goto fail;
                        have_path = 1;
                        if (!parse_json_string(&p, path, sizeof path, &too_long, &has_nul)) goto fail;
                    } else if (!key_too_long && !key_has_nul && strcmp(key, "pinned") == 0) {
                        if (have_pinned) goto fail;
                        have_pinned = 1;
                        if (!parse_json_bool(&p, &pinned)) goto fail;
                    } else {
                        goto fail;
                    }
                    skip_ws(&p);
                    if (*p == ',') {
                        p++;
                        skip_ws(&p);
                        continue;
                    }
                    if (*p == '}') {
                        p++;
                        break;
                    }
                    goto fail;
                }
                if (!have_path) goto fail;
            } else {
                goto fail;
            }

            if (!too_long && !has_nul && path[0] != '\0' && tmp->count < YAMD_RECENT_MAX) {
                insert_loaded(tmp, &pinned_count, path, pinned);
            }

            skip_ws(&p);
            if (*p == ',') {
                p++;
                skip_ws(&p);
                if (*p == ']') goto fail;
                continue;
            }
            if (*p == ']') {
                p++;
                break;
            }
            goto fail;
        }
    }

    skip_ws(&p);
    if (*p != '\0') goto fail;
    *rf = *tmp;
    free(tmp);
    return 1;

fail:
    free(tmp);
    return 0;
}
