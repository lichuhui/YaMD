/* Workspace backlink index (FR-FILE-024, Step 05). */
#include "service/backlink_index.h"

#include "core/md.h"
#include "core/md_link.h"
#include "service/task.h"
#include "service/workspace.h"
#include "support/path.h"
#include "core/utf8.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *bl_strdup(const char *s) {
    size_t n;
    char *p;
    if (!s) return NULL;
    n = strlen(s) + 1;
    p = (char *)malloc(n);
    if (p) memcpy(p, s, n);
    return p;
}

static void bl_entry_free(yamd_backlink_file_entry *e) {
    size_t i;
    if (!e) return;
    free(e->abs_path);
    for (i = 0; i < e->link_count; i++) {
        free(e->links[i].target_abs);
        free(e->links[i].fragment_decoded);
        free(e->links[i].link_text);
    }
    free(e->links);
    memset(e, 0, sizeof *e);
}

void yamd_backlink_file_entry_free(yamd_backlink_file_entry *entry) {
    bl_entry_free(entry);
}

static void bl_result_free(yamd_backlink_result *out) {
    size_t i;
    if (!out) return;
    for (i = 0; i < out->count; i++) {
        free(out->items[i].source_abs_path);
        free(out->items[i].link_text);
        free(out->items[i].target_fragment);
    }
    free(out->items);
    memset(out, 0, sizeof *out);
}

void yamd_backlink_result_free(yamd_backlink_result *out) { bl_result_free(out); }

static void bl_snapshot_free(yamd_backlink_snapshot *s) {
    size_t i;
    if (!s) return;
    for (i = 0; i < s->file_count; i++) bl_entry_free(&s->files[i]);
    free(s->files);
    free(s);
}

static int bl_entry_clone(const yamd_backlink_file_entry *src, yamd_backlink_file_entry *dst) {
    size_t i;
    memset(dst, 0, sizeof *dst);
    dst->abs_path = bl_strdup(src->abs_path);
    dst->mtime = src->mtime;
    dst->size = src->size;
    dst->mtime_valid = src->mtime_valid;
    dst->is_override = src->is_override;
    if (!dst->abs_path) return 0;
    if (src->link_count) {
        dst->links = (yamd_backlink_source_link *)calloc(src->link_count, sizeof *dst->links);
        if (!dst->links) { bl_entry_free(dst); return 0; }
        for (i = 0; i < src->link_count; i++) {
            const yamd_backlink_source_link *sl = &src->links[i];
            yamd_backlink_source_link *dl = &dst->links[i];
            dst->link_count = i + 1;
            dl->offset = sl->offset;
            dl->line_number = sl->line_number;
            dl->target_abs = bl_strdup(sl->target_abs);
            dl->fragment_decoded = bl_strdup(sl->fragment_decoded ? sl->fragment_decoded : "");
            dl->link_text = bl_strdup(sl->link_text ? sl->link_text : "");
            if (!dl->target_abs || !dl->fragment_decoded || !dl->link_text) {
                bl_entry_free(dst);
                return 0;
            }
        }
    }
    return 1;
}

static int bl_push_link(yamd_backlink_file_entry *e, size_t *cap,
                        const yamd_backlink_source_link *link) {
    if (e->link_count == *cap) {
        size_t nc = *cap ? *cap * 2 : 4;
        yamd_backlink_source_link *p = (yamd_backlink_source_link *)realloc(
            e->links, nc * sizeof *p);
        if (!p) return 0;
        e->links = p;
        *cap = nc;
    }
    e->links[e->link_count++] = *link;
    return 1;
}

int yamd_backlink_parse_text(const char *source_abs_path, const char *text, size_t len,
                             yamd_backlink_file_entry *out) {
    yamd_md_options opt;
    yamd_md_document *md;
    yamd_md_link_ref_list refs;
    char *src_dir = NULL;
    size_t i, cap = 0;
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (!source_abs_path || !text) return 0;
    out->abs_path = bl_strdup(source_abs_path);
    if (!out->abs_path) return 0;
    yamd_md_options_typora(&opt);
    opt.defer_inlines = 0;
    md = yamd_md_parse(text, len, &opt);
    if (!md) return 1;
    memset(&refs, 0, sizeof refs);
    yamd_md_link_refs_extract(md, text, len, 1, &refs);
    src_dir = yamd_path_dirname_utf8(source_abs_path);
    for (i = 0; i < refs.count; i++) {
        const yamd_md_link_ref *ref = &refs.items[i];
        const char *url = ref->url ? ref->url : "";
        const char *hash = strchr(url, '#');
        size_t plen = hash ? (size_t)(hash - url) : strlen(url);
        char *decoded_path = NULL, *target = NULL, *frag = NULL, *link_text = NULL;
        yamd_backlink_source_link link;
        size_t j, line = 1;
        if (plen > 0) {
            if (!yamd_md_percent_decode(url, plen, &decoded_path)) continue;
            if (!decoded_path[0] ||
                !(src_dir ? yamd_path_resolve_full_utf8(src_dir, decoded_path, &target) : 0))
                target = bl_strdup(source_abs_path);
        } else {
            target = bl_strdup(source_abs_path);
        }
        free(decoded_path);
        if (!target) continue;
        if (hash) {
            if (!yamd_md_percent_decode(hash + 1, strlen(hash + 1), &frag)) {
                free(target);
                continue;
            }
        } else {
            frag = bl_strdup("");
        }
        link_text = bl_strdup(ref->text ? ref->text : "");
        if (!frag || !link_text) {
            free(target); free(frag); free(link_text);
            continue;
        }
        for (j = 0; j < ref->start && j < len; j++)
            if (text[j] == '\n') line++;
        memset(&link, 0, sizeof link);
        link.target_abs = target;
        link.fragment_decoded = frag;
        link.offset = ref->start;
        link.line_number = line;
        link.link_text = link_text;
        if (!bl_push_link(out, &cap, &link)) {
            free(target); free(frag); free(link_text);
            break;
        }
    }
    yamd_md_link_ref_list_free(&refs);
    yamd_md_free(md);
    free(src_dir);
    return 1;
}

typedef struct bl_job {
    char *root;
    unsigned generation;
    int cancelled;
    yamd_backlink_file_entry *old_entries;
    size_t old_count;
    yamd_backlink_snapshot *result;
    unsigned long long parsed, skipped, scanned;
    yamd_backlink_index *index;
} bl_job;

static long long bl_file_size(FILE *f) {
    long long sz;
    if (fseek(f, 0, SEEK_END) != 0) return -1;
    sz = (long long)ftell(f);
    if (fseek(f, 0, SEEK_SET) != 0) return -1;
    return sz;
}

static int bl_find_old(const bl_job *job, const char *abs, const yamd_backlink_file_entry **out) {
    size_t i;
    for (i = 0; i < job->old_count; i++) {
        if (yamd_path_same_file_utf8(job->old_entries[i].abs_path, abs)) {
            *out = &job->old_entries[i];
            return 1;
        }
    }
    return 0;
}

static int bl_visit(void *user, const char *path, const char *rel) {
    bl_job *job = (bl_job *)user;
    char *abs = NULL;
    const yamd_backlink_file_entry *old = NULL;
    yamd_backlink_file_entry entry;
    yamd_path_stat_info st;
    FILE *f = NULL;
    char *buf = NULL;
    long long size = 0;
    int have_stat;
    size_t got;
    if (job->cancelled) return 0;
    if (!yamd_path_resolve_full_utf8(job->root, rel && rel[0] ? rel : path, &abs)) {
        if (!yamd_path_resolve_full_utf8(NULL, path, &abs)) {
            job->skipped++;
            return 1;
        }
    }
    job->scanned++;
    memset(&st, 0, sizeof st);
    have_stat = yamd_path_stat(abs, &st) == 0;
    if (bl_find_old(job, abs, &old) && old->mtime_valid && have_stat &&
        old->mtime == (long long)st.mtime && old->size == (long long)st.size) {
        {
            if (!bl_entry_clone(old, &entry)) { fclose(f); free(abs); return 1; }
            /* clone copied old abs path spelling; keep stable canonical abs */
            free(entry.abs_path);
            entry.abs_path = abs;
            abs = NULL;
            if (!job->result->files) {
                job->result->files = (yamd_backlink_file_entry *)malloc(sizeof *job->result->files);
                if (!job->result->files) { bl_entry_free(&entry); fclose(f); free(abs); return 1; }
            } else {
                yamd_backlink_file_entry *p = (yamd_backlink_file_entry *)realloc(
                    job->result->files, (job->result->file_count + 1) * sizeof *p);
                if (!p) { bl_entry_free(&entry); fclose(f); free(abs); return 1; }
                job->result->files = p;
            }
            job->result->files[job->result->file_count++] = entry;
            job->result->total_scanned++;
            return 1;
        }
    }
    f = yamd_path_fopen(abs, "rb");
    if (!f) { job->skipped++; free(abs); return 1; }
    size = bl_file_size(f);
    if (size < 0 || size > 16LL * 1024 * 1024) {
        job->skipped++; fclose(f); free(abs); return 1;
    }
    buf = (char *)malloc((size_t)size + 1);
    if (!buf) { job->skipped++; fclose(f); free(abs); return 1; }
    got = fread(buf, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size || !yamd_utf8_valid(buf, (size_t)size)) {
        job->skipped++; free(buf); free(abs); return 1;
    }
    buf[size] = '\0';
    if (!yamd_backlink_parse_text(abs, buf, (size_t)size, &entry)) {
        job->skipped++; free(buf); free(abs); return 1;
    }
    job->parsed++;
    entry.mtime_valid = have_stat;
    entry.mtime = have_stat ? (long long)st.mtime : 0;
    entry.size = have_stat ? (long long)st.size : size;
    {
        if (!job->result->files) {
            job->result->files = (yamd_backlink_file_entry *)malloc(sizeof *job->result->files);
            if (!job->result->files) { bl_entry_free(&entry); free(buf); free(abs); return 1; }
        } else {
            yamd_backlink_file_entry *p = (yamd_backlink_file_entry *)realloc(
                job->result->files, (job->result->file_count + 1) * sizeof *p);
            if (!p) { bl_entry_free(&entry); free(buf); free(abs); return 1; }
            job->result->files = p;
        }
        job->result->files[job->result->file_count++] = entry;
        job->result->total_scanned++;
    }
    free(buf);
    free(abs);
    return 1;
}

static void bl_job_run(void *user) {
    bl_job *job = (bl_job *)user;
    yamd_backlink_snapshot *snap = (yamd_backlink_snapshot *)calloc(1, sizeof *snap);
    if (!snap) return;
    job->result = snap;
    if (!job->root || !job->root[0]) return;
    (void)yamd_workspace_walk_markdown(job->root, bl_visit, job);
    if (job->cancelled) {
        bl_snapshot_free(job->result);
        job->result = NULL;
    }
}

static void bl_job_free(bl_job *job) {
    size_t i;
    if (!job) return;
    free(job->root);
    for (i = 0; i < job->old_count; i++) bl_entry_free(&job->old_entries[i]);
    free(job->old_entries);
    if (job->result) bl_snapshot_free(job->result);
    free(job);
}

static void bl_submit(yamd_backlink_index *index, const char *root) {
    bl_job *job;
    size_t i;
    if (!index) return;
    job = (bl_job *)calloc(1, sizeof *job);
    if (!job) return;
    job->root = bl_strdup(root ? root : "");
    job->generation = ++index->generation;
    index->latest_generation = job->generation;
    job->index = index;
    if (index->cur && index->cur->file_count) {
        job->old_entries = (yamd_backlink_file_entry *)calloc(index->cur->file_count,
                                                             sizeof *job->old_entries);
        if (job->old_entries) {
            for (i = 0; i < index->cur->file_count; i++) {
                if (!bl_entry_clone(&index->cur->files[i], &job->old_entries[job->old_count]))
                    break;
                job->old_count++;
            }
        }
    }
    if (!job->root || !yamd_task_queue_submit(index->tasks, bl_job_run, job)) {
        bl_job_free(job);
        return;
    }
    index->active_job = job;
    index->loading = 1;
}

yamd_backlink_index *yamd_backlink_index_create(void) {
    yamd_backlink_index *index = (yamd_backlink_index *)calloc(1, sizeof *index);
    if (!index) return NULL;
    index->tasks = yamd_task_queue_new();
    if (!index->tasks) {
        free(index);
        return NULL;
    }
    return index;
}

void yamd_backlink_index_destroy(yamd_backlink_index *index) {
    size_t i;
    void *user;
    if (!index) return;
    if (index->active_job) {
        ((bl_job *)index->active_job)->cancelled = 1;
        (void)yamd_task_queue_cancel(index->tasks, index->active_job);
    }
    (void)yamd_task_queue_wait_idle(index->tasks);
    while (yamd_task_queue_poll(index->tasks, &user)) {
        if (user) bl_job_free((bl_job *)user);
    }
    if (index->active_job) bl_job_free((bl_job *)index->active_job);
    yamd_task_queue_free(index->tasks);
    bl_snapshot_free(index->cur);
    free(index->root);
    for (i = 0; i < index->override_count; i++) {
        free(index->overrides[i].abs_path);
        bl_entry_free(&index->overrides[i].entry);
    }
    free(index->overrides);
    free(index);
}

void yamd_backlink_index_request(yamd_backlink_index *index, const char *root_abs, int force) {
    (void)force;
    if (!index) return;
    if (index->active_job) {
        if ((index->root && root_abs && strcmp(index->root, root_abs) == 0) ||
            (!index->root && !root_abs))
            return;
        index->refresh_pending = 1;
        free(index->root);
        index->root = bl_strdup(root_abs ? root_abs : "");
        return;
    }
    free(index->root);
    index->root = bl_strdup(root_abs ? root_abs : "");
    bl_submit(index, index->root);
}

int yamd_backlink_index_poll(yamd_backlink_index *index) {
    void *user;
    int changed = 0;
    if (!index || !index->tasks) return 0;
    while (yamd_task_queue_poll(index->tasks, &user)) {
        bl_job *job = (bl_job *)user;
        if (!job) continue;
        if (index->active_job == job) index->active_job = NULL;
        if (!job->cancelled && job->generation == index->latest_generation &&
            job->result && strcmp(job->root ? job->root : "", index->root ? index->root : "") == 0) {
            bl_snapshot_free(index->cur);
            index->cur = job->result;
            job->result = NULL;
            index->parsed_files_total += job->parsed;
            index->skipped_files_total += job->skipped;
            index->scanned_files_total += job->scanned;
            index->change_serial++;
            changed = 1;
        }
        bl_job_free(job);
    }
    index->loading = index->active_job != NULL;
    if (index->refresh_pending && !index->active_job) {
        index->refresh_pending = 0;
        bl_submit(index, index->root);
    }
    return changed;
}

void yamd_backlink_index_flush(yamd_backlink_index *index) {
    if (!index) return;
    for (;;) {
        if (index->tasks) (void)yamd_task_queue_wait_idle(index->tasks);
        (void)yamd_backlink_index_poll(index);
        if (!index->active_job && !index->refresh_pending) break;
    }
}

static yamd_backlink_override *bl_find_override(yamd_backlink_index *index, const char *abs) {
    size_t i;
    for (i = 0; i < index->override_count; i++) {
        if (strcmp(index->overrides[i].abs_path, abs) == 0 ||
            yamd_path_same_file_utf8(index->overrides[i].abs_path, abs))
            return &index->overrides[i];
    }
    return NULL;
}

void yamd_backlink_index_set_doc_override(yamd_backlink_index *index, const char *abs_path,
                                          const char *text, size_t len,
                                          unsigned long long revision) {
    yamd_backlink_override *ov;
    yamd_backlink_file_entry parsed;
    if (!index || !abs_path || !abs_path[0] || !text) return;
    ov = bl_find_override(index, abs_path);
    if (ov && ov->revision == revision) return;
    if (!yamd_backlink_parse_text(abs_path, text, len, &parsed)) return;
    parsed.is_override = 1;
    if (!ov) {
        if (index->override_count == index->override_cap) {
            size_t nc = index->override_cap ? index->override_cap * 2 : 4;
            yamd_backlink_override *p = (yamd_backlink_override *)realloc(
                index->overrides, nc * sizeof *p);
            if (!p) { bl_entry_free(&parsed); return; }
            index->overrides = p;
            index->override_cap = nc;
        }
        ov = &index->overrides[index->override_count++];
        memset(ov, 0, sizeof *ov);
        ov->abs_path = bl_strdup(abs_path);
        if (!ov->abs_path) { index->override_count--; bl_entry_free(&parsed); return; }
    } else {
        bl_entry_free(&ov->entry);
    }
    ov->revision = revision;
    ov->entry = parsed;
    index->change_serial++;
}

void yamd_backlink_index_clear_doc_override(yamd_backlink_index *index, const char *abs_path) {
    size_t i;
    if (!index || !abs_path) return;
    for (i = 0; i < index->override_count; i++) {
        if (yamd_path_same_file_utf8(index->overrides[i].abs_path, abs_path)) {
            free(index->overrides[i].abs_path);
            bl_entry_free(&index->overrides[i].entry);
            index->overrides[i] = index->overrides[--index->override_count];
            index->change_serial++;
            return;
        }
    }
}

static int bl_item_cmp(const void *pa, const void *pb) {
    const yamd_backlink_item *a = (const yamd_backlink_item *)pa;
    const yamd_backlink_item *b = (const yamd_backlink_item *)pb;
    int c = strcmp(a->source_abs_path ? a->source_abs_path : "",
                   b->source_abs_path ? b->source_abs_path : "");
    if (c) return c;
    if (a->source_offset < b->source_offset) return -1;
    if (a->source_offset > b->source_offset) return 1;
    return 0;
}

static int bl_collect_entry(const yamd_backlink_file_entry *e, const char *target,
                            yamd_backlink_result *out, size_t *cap) {
    size_t i;
    for (i = 0; i < e->link_count; i++) {
        const yamd_backlink_source_link *l = &e->links[i];
        yamd_backlink_item *it;
        if (yamd_path_same_file_utf8(e->abs_path, target)) continue;
        if (!l->target_abs || !yamd_path_same_file_utf8(l->target_abs, target)) continue;
        out->total_count++;
        if (out->count >= YAMD_BACKLINK_MAX_RESULTS) continue;
        if (out->count == *cap) {
            size_t nc = *cap ? *cap * 2 : 16;
            if (nc > YAMD_BACKLINK_MAX_RESULTS) nc = YAMD_BACKLINK_MAX_RESULTS;
            yamd_backlink_item *p = (yamd_backlink_item *)realloc(
                out->items, nc * sizeof *p);
            if (!p) return 0;
            out->items = p;
            *cap = nc;
        }
        it = &out->items[out->count];
        memset(it, 0, sizeof *it);
        it->source_abs_path = bl_strdup(e->abs_path);
        it->link_text = bl_strdup(l->link_text ? l->link_text : "");
        it->target_fragment = bl_strdup(l->fragment_decoded ? l->fragment_decoded : "");
        it->source_offset = l->offset;
        it->line_number = l->line_number;
        if (!it->source_abs_path || !it->link_text || !it->target_fragment) {
            free(it->source_abs_path); free(it->link_text); free(it->target_fragment);
            return 0;
        }
        out->count++;
    }
    return 1;
}

int yamd_backlink_index_query(const yamd_backlink_index *index, const char *target_doc_abs_path,
                              yamd_backlink_result *out) {
    size_t i, cap = 0;
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (!index || !target_doc_abs_path || !target_doc_abs_path[0]) return 1;
    if (index->cur) {
        for (i = 0; i < index->cur->file_count; i++) {
            const yamd_backlink_file_entry *e = &index->cur->files[i];
            if (bl_find_override((yamd_backlink_index *)index, e->abs_path)) continue;
            if (!bl_collect_entry(e, target_doc_abs_path, out, &cap)) {
                bl_result_free(out);
                return 0;
            }
        }
    }
    for (i = 0; i < index->override_count; i++)
        if (!bl_collect_entry(&index->overrides[i].entry, target_doc_abs_path, out, &cap)) {
            bl_result_free(out);
            return 0;
        }
    if (out->count > 1) qsort(out->items, out->count, sizeof *out->items, bl_item_cmp);
    return 1;
}
