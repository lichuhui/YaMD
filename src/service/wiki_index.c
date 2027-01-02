#include "service/wiki_index.h"

#include "core/md.h"
#include "core/md_link.h"
#include "service/task.h"
#include "service/workspace.h"
#include "support/path.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct wiki_job {
    yamd_wiki_index *index;
    char *root;
    unsigned generation;
    volatile int cancelled;
    yamd_wiki_snapshot *result;
} wiki_job;

static char *wiki_strdup(const char *s) {
    size_t n = s ? strlen(s) : 0;
    char *p = (char *)malloc(n + 1);
    if (!p) return NULL;
    if (n) memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static char *wiki_strndup(const char *s, size_t n) {
    char *p = (char *)malloc(n + 1);
    if (!p) return NULL;
    if (n) memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static void wiki_snapshot_free(yamd_wiki_snapshot *snap) {
    size_t i, j;
    if (!snap) return;
    for (i = 0; i < snap->doc_count; i++) {
        yamd_wiki_doc_entry *d = &snap->docs[i];
        free(d->abs_path);
        free(d->rel_path);
        free(d->name_no_ext);
        for (j = 0; j < d->head_count; j++) {
            free(d->heads[j].title);
            free(d->heads[j].anchor_id);
        }
        free(d->heads);
    }
    free(snap->docs);
    free(snap);
}

static char *wiki_basename_no_ext(const char *path) {
    const char *base = path;
    const char *p;
    char *dot;
    for (p = path; *p; p++) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    dot = strrchr(base, '.');
    if (dot && dot != base) return wiki_strndup(base, (size_t)(dot - base));
    return wiki_strdup(base);
}

static int wiki_read_file(const char *path, char **out, size_t *out_len) {
    FILE *f = yamd_path_fopen(path, "rb");
    long n;
    char *p;
    *out = NULL;
    *out_len = 0;
    if (!f) return 0;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return 0; }
    n = ftell(f);
    if (n < 0 || n > 16 * 1024 * 1024) { fclose(f); return 0; }
    fseek(f, 0, SEEK_SET);
    p = (char *)malloc((size_t)n + 1);
    if (!p) { fclose(f); return 0; }
    if (n > 0 && fread(p, 1, (size_t)n, f) != (size_t)n) {
        free(p);
        fclose(f);
        return 0;
    }
    fclose(f);
    p[n] = '\0';
    *out = p;
    *out_len = (size_t)n;
    return 1;
}

typedef struct wiki_walk_ctx {
    wiki_job *job;
    yamd_wiki_snapshot *snap;
    int failed;
} wiki_walk_ctx;

static int wiki_visit(void *user, const char *abs_path, const char *rel) {
    wiki_walk_ctx *ctx = (wiki_walk_ctx *)user;
    yamd_wiki_snapshot *snap = ctx->snap;
    yamd_wiki_doc_entry *d;
    char *text = NULL;
    size_t len = 0, i;
    yamd_md_options opt;
    yamd_md_document *md;
    yamd_md_anchor_list anchors;

    if (ctx->job->cancelled) return 0;
    if (snap->doc_count >= YAMD_WIKI_MAX_DOCS) {
        snap->truncated = 1;
        return 0;
    }
    d = (yamd_wiki_doc_entry *)realloc(snap->docs, (snap->doc_count + 1) * sizeof *d);
    if (!d) { ctx->failed = 1; return 0; }
    snap->docs = d;
    d = &snap->docs[snap->doc_count];
    memset(d, 0, sizeof *d);
    d->abs_path = wiki_strdup(abs_path);
    d->rel_path = wiki_strdup(rel ? rel : abs_path);
    d->name_no_ext = wiki_basename_no_ext(abs_path);
    if (!d->abs_path || !d->rel_path || !d->name_no_ext) { ctx->failed = 1; return 0; }
    snap->doc_count++;
    if (!wiki_read_file(abs_path, &text, &len)) return 1;
    if (len == 0) { free(text); return 1; }
    yamd_md_options_typora(&opt);
    opt.defer_inlines = 0;
    md = yamd_md_parse(text, len, &opt);
    memset(&anchors, 0, sizeof anchors);
    if (md && yamd_md_heading_anchors_build(md, text, len, &anchors)) {
        size_t take = anchors.count;
        if (take > YAMD_WIKI_MAX_HEADS - snap->head_total) {
            take = YAMD_WIKI_MAX_HEADS - snap->head_total;
            snap->truncated = 1;
        }
        if (take > 0) {
            d->heads = (yamd_wiki_heading_entry *)calloc(take, sizeof *d->heads);
            if (!d->heads) {
                ctx->failed = 1;
            } else {
                for (i = 0; i < take; i++) {
                    d->heads[i].title = wiki_strdup(anchors.items[i].title);
                    d->heads[i].anchor_id = wiki_strdup(anchors.items[i].anchor_id);
                    if (!d->heads[i].title || !d->heads[i].anchor_id) {
                        ctx->failed = 1;
                        break;
                    }
                    d->head_count++;
                    snap->head_total++;
                }
            }
        }
        yamd_md_anchor_list_free(&anchors);
    }
    if (md) yamd_md_free(md);
    free(text);
    return ctx->failed ? 0 : 1;
}

static void wiki_job_work(void *user) {
    wiki_job *job = (wiki_job *)user;
    yamd_wiki_snapshot *snap;
    wiki_walk_ctx ctx;
    if (job->cancelled) return;
    snap = (yamd_wiki_snapshot *)calloc(1, sizeof *snap);
    if (!snap) return;
    ctx.job = job;
    ctx.snap = snap;
    ctx.failed = 0;
    if (job->root && job->root[0] && !job->cancelled) {
        (void)yamd_workspace_walk_markdown(job->root, wiki_visit, &ctx);
    }
    if (job->cancelled || ctx.failed) {
        wiki_snapshot_free(snap);
        return;
    }
    job->result = snap;
}

void yamd_wiki_index_init(yamd_wiki_index *index) {
    if (!index) return;
    memset(index, 0, sizeof *index);
    index->tasks = yamd_task_queue_new();
}

static void wiki_job_release(wiki_job *job, int keep_result, yamd_wiki_index *index) {
    if (!job) return;
    if (index->active_job == job) index->active_job = NULL;
    if (!keep_result && job->result) wiki_snapshot_free(job->result);
    free(job->root);
    free(job);
}

void yamd_wiki_index_free(yamd_wiki_index *index) {
    void *user;
    if (!index) return;
    if (index->active_job) ((wiki_job *)index->active_job)->cancelled = 1;
    if (index->tasks) {
        (void)yamd_task_queue_wait_idle(index->tasks);
        while (yamd_task_queue_poll(index->tasks, &user)) {
            wiki_job *job = (wiki_job *)user;
            if (job) {
                if (job->result) wiki_snapshot_free(job->result);
                free(job->root);
                free(job);
            }
        }
        yamd_task_queue_free(index->tasks);
    }
    index->active_job = NULL;
    index->tasks = NULL;
    wiki_snapshot_free(index->cur);
    free(index->root);
    memset(index, 0, sizeof *index);
}

static void wiki_submit(yamd_wiki_index *index, const char *root) {
    wiki_job *job;
    free(index->root);
    index->root = wiki_strdup(root ? root : "");
    index->generation++;
    index->latest_requested_generation = index->generation;
    if (!index->tasks) index->tasks = yamd_task_queue_new();
    if (!index->tasks) return;
    job = (wiki_job *)calloc(1, sizeof *job);
    if (!job) return;
    job->index = index;
    job->root = wiki_strdup(index->root);
    job->generation = index->generation;
    if (!job->root) { free(job); return; }
    if (!yamd_task_queue_submit(index->tasks, wiki_job_work, job)) {
        free(job->root);
        free(job);
        return;
    }
    index->active_job = job;
    index->loading = 1;
}

void yamd_wiki_index_request(yamd_wiki_index *index, const char *root_abs_dir) {
    if (!index) return;
    if (index->active_job) {
        if ((index->root && root_abs_dir && strcmp(index->root, root_abs_dir) == 0) ||
            (!index->root && !root_abs_dir)) return;
        index->dirty_again = 1;
        free(index->root);
        index->root = wiki_strdup(root_abs_dir ? root_abs_dir : "");
        return;
    }
    wiki_submit(index, root_abs_dir);
}

void yamd_wiki_index_poll(yamd_wiki_index *index) {
    void *user;
    unsigned latest;
    if (!index || !index->tasks) return;
    latest = index->latest_requested_generation;
    while (yamd_task_queue_poll(index->tasks, &user)) {
        wiki_job *job = (wiki_job *)user;
        if (!job) continue;
        if (index->active_job == job) index->active_job = NULL;
        if (!job->cancelled && job->generation == latest && job->result &&
            index->root && job->root && strcmp(job->root, index->root) == 0) {
            wiki_snapshot_free(index->cur);
            index->cur = job->result;
            job->result = NULL;
        }
        if (job->result) wiki_snapshot_free(job->result);
        free(job->root);
        free(job);
    }
    index->loading = index->active_job != NULL;
    if (index->dirty_again && !index->active_job) {
        char *root = index->root;
        index->root = NULL;
        index->dirty_again = 0;
        wiki_submit(index, root);
        free(root);
    }
}

void yamd_wiki_index_flush(yamd_wiki_index *index) {
    if (!index) return;
    for (;;) {
        int pending;
        if (index->tasks) (void)yamd_task_queue_wait_idle(index->tasks);
        yamd_wiki_index_poll(index);
        pending = index->active_job != NULL || index->dirty_again;
        if (!pending) break;
    }
}
