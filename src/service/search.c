#include "service/search.h"
#include "support/path.h"
#include "service/workspace.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int ascii_lower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

static int is_word_byte(unsigned char c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           c == '_';
}

void yamd_search_results_init(yamd_search_results *results) {
    if (results) memset(results, 0, sizeof *results);
}

void yamd_search_results_free(yamd_search_results *results) {
    int i, j;
    if (!results) return;
    for (i = 0; i < results->file_count; i++) {
        yamd_search_file *f = &results->files[i];
        free(f->path);
        free(f->rel);
        for (j = 0; j < f->count; j++) free(f->matches[j].line_text);
        free(f->matches);
    }
    free(results->files);
    memset(results, 0, sizeof *results);
}

static char *dup_text(const char *s) {
    size_t n = strlen(s);
    char *copy = (char *)malloc(n + 1);
    if (copy) memcpy(copy, s, n + 1);
    return copy;
}

/* The line's text with surrounding blanks trimmed and at most 160 bytes kept
 * on a UTF-8 boundary; a truncated line ends with "...". */
static char *snippet_copy(const char *text, size_t start, size_t end) {
    size_t a = start, b = end, cap = 160, n;
    char *out;
    while (a < b && (text[a] == ' ' || text[a] == '\t' || text[a] == '\r')) a++;
    while (b > a && (text[b - 1] == ' ' || text[b - 1] == '\t' || text[b - 1] == '\r')) b--;
    n = b - a;
    if (n > cap) {
        while (cap > 0 && ((unsigned char)text[a + cap] & 0xC0) == 0x80) cap--;
        n = cap;
    }
    out = (char *)malloc(n + 4);
    if (!out) return NULL;
    memcpy(out, text + a, n);
    if (b - a > n) {
        memcpy(out + n, "...", 4);
    } else {
        out[n] = '\0';
    }
    return out;
}

static int append_match(yamd_search_file *file, int line, size_t offset, char *snippet) {
    if (file->count >= file->cap) {
        int nc = file->cap ? file->cap * 2 : 8;
        yamd_search_match *nm =
            (yamd_search_match *)realloc(file->matches, sizeof *nm * (size_t)nc);
        if (!nm) {
            free(snippet);
            return 0;
        }
        file->matches = nm;
        file->cap = nc;
    }
    file->matches[file->count].line = line;
    file->matches[file->count].offset = offset;
    file->matches[file->count].line_text = snippet;
    file->count++;
    return 1;
}

static yamd_search_file *results_add_file(yamd_search_results *out, const char *path,
                                          const char *rel) {
    yamd_search_file *f;
    if (out->file_count >= out->file_cap) {
        int nc = out->file_cap ? out->file_cap * 2 : 8;
        yamd_search_file *nf =
            (yamd_search_file *)realloc(out->files, sizeof *nf * (size_t)nc);
        if (!nf) return NULL;
        out->files = nf;
        out->file_cap = nc;
    }
    f = &out->files[out->file_count];
    memset(f, 0, sizeof *f);
    f->path = dup_text(path);
    f->rel = dup_text(rel);
    if (!f->path || !f->rel) {
        free(f->path);
        free(f->rel);
        memset(f, 0, sizeof *f);
        return NULL;
    }
    out->file_count++;
    return f;
}

typedef struct search_ctx {
    const char *query;
    int qlen;
    int case_sensitive;
    int whole_word;
    yamd_search_results *out;
    const volatile int *cancel;
} search_ctx;

static int match_at(const char *text, size_t at, const search_ctx *ctx) {
    int i;
    for (i = 0; i < ctx->qlen; i++) {
        unsigned char a = (unsigned char)text[at + (size_t)i];
        unsigned char b = (unsigned char)ctx->query[i];
        if (!ctx->case_sensitive) {
            a = (unsigned char)ascii_lower(a);
            b = (unsigned char)ascii_lower(b);
        }
        if (a != b) return 0;
    }
    return 1;
}

static int search_file(void *user, const char *path, const char *rel) {
    search_ctx *ctx = (search_ctx *)user;
    FILE *f;
    if (ctx->cancel && *ctx->cancel) return 0;
    long size;
    char *data = NULL;
    size_t len, pos;
    int line_no = 1;
    yamd_search_file *file = NULL;

    f = yamd_path_fopen(path, "rb");
    if (!f) return 1;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return 1; }
    size = ftell(f);
    if (size < 0 || size > 16 * 1024 * 1024) { fclose(f); return 1; }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return 1; }
    data = (char *)malloc((size_t)size + 1);
    if (!data) { fclose(f); return 1; }
    len = fread(data, 1, (size_t)size, f);
    fclose(f);
    data[len] = '\0';

    pos = 0;
    while (pos <= len) {
        size_t line_start = pos, line_end = pos, content_end;
        if (ctx->cancel && *ctx->cancel) {
            free(data);
            return 0;
        }
        while (line_end < len && data[line_end] != '\n') line_end++;
        content_end = line_end;
        if (content_end > line_start && data[content_end - 1] == '\r') content_end--;
        if ((size_t)ctx->qlen <= content_end - line_start) {
            size_t at = line_start;
            while (at + (size_t)ctx->qlen <= content_end) {
                size_t i;
                int found = 0;
                for (i = at; i + (size_t)ctx->qlen <= content_end; i++) {
                    if (match_at(data, i, ctx)) {
                        found = 1;
                        break;
                    }
                }
                if (!found) break;
                {
                    int accept = 1;
                    if (ctx->whole_word) {
                        if (i > line_start && is_word_byte((unsigned char)data[i - 1]))
                            accept = 0;
                        if (i + (size_t)ctx->qlen < content_end &&
                            is_word_byte((unsigned char)data[i + (size_t)ctx->qlen]))
                            accept = 0;
                    }
                    if (accept) {
                        char *snippet;
                        if (!file) file = results_add_file(ctx->out, path, rel);
                        if (!file) goto done;
                        snippet = snippet_copy(data, line_start, content_end);
                        if (!snippet || !append_match(file, line_no, i, snippet)) goto done;
                        ctx->out->total++;
                        if (ctx->out->total >= YAMD_SEARCH_MAX_MATCHES) {
                            ctx->out->truncated = 1;
                            goto done;
                        }
                    }
                }
                at = i + (size_t)ctx->qlen;
            }
        }
        if (line_end >= len) break;
        pos = line_end + 1;
        line_no++;
    }
done:
    free(data);
    return ctx->out->truncated ? 0 : 1;
}

int yamd_search_run_interruptible(const char *root, const char *query, int case_sensitive,
                                  int whole_word, yamd_search_results *out,
                                  const volatile int *cancel) {
    search_ctx ctx;
    if (!out) return 0;
    yamd_search_results_free(out);
    if (!root || !root[0] || !query || !query[0]) return 1;
    if (strlen(query) >= 1024) return 1;
    memset(&ctx, 0, sizeof ctx);
    ctx.query = query;
    ctx.qlen = (int)strlen(query);
    ctx.case_sensitive = case_sensitive ? 1 : 0;
    ctx.whole_word = whole_word ? 1 : 0;
    ctx.out = out;
    ctx.cancel = cancel;
    (void)yamd_workspace_walk_markdown(root, search_file, &ctx);
    return cancel && *cancel ? 0 : 1;
}

int yamd_search_run(const char *root, const char *query, int case_sensitive,
                    int whole_word, yamd_search_results *out) {
    return yamd_search_run_interruptible(root, query, case_sensitive, whole_word, out, NULL);
}

int yamd_search_text_find(const char *text, size_t len, const char *query,
                          int case_sensitive, int whole_word,
                          yamd_text_span **out) {
    search_ctx ctx;
    yamd_text_span *items = NULL;
    size_t count = 0, cap = 0, pos = 0;
    if (out) *out = NULL;
    if (!out || !query || !query[0] || !text) return 0;
    memset(&ctx, 0, sizeof ctx);
    ctx.query = query;
    ctx.qlen = (int)strlen(query);
    ctx.case_sensitive = case_sensitive ? 1 : 0;
    ctx.whole_word = whole_word ? 1 : 0;
    while (pos + (size_t)ctx.qlen <= len) {
        size_t at;
        int found = 0;
        for (at = pos; at + (size_t)ctx.qlen <= len; at++) {
            if (!match_at(text, at, &ctx)) continue;
            if (ctx.whole_word) {
                if (at > 0 && is_word_byte((unsigned char)text[at - 1])) continue;
                if (at + (size_t)ctx.qlen < len &&
                    is_word_byte((unsigned char)text[at + (size_t)ctx.qlen]))
                    continue;
            }
            if (count == cap) {
                size_t nc = cap ? cap * 2 : 32;
                yamd_text_span *ni = (yamd_text_span *)realloc(items, sizeof *ni * nc);
                if (!ni) {
                    free(items);
                    return -1;
                }
                items = ni;
                cap = nc;
            }
            items[count].start = at;
            items[count].end = at + (size_t)ctx.qlen;
            count++;
            pos = at + (size_t)ctx.qlen;
            found = 1;
            break;
        }
        if (!found) break;
    }
    if (!count) {
        free(items);
        *out = NULL;
        return 0;
    }
    *out = items;
    return count > 0x7fffffff ? 0x7fffffff : (int)count;
}
