#include "shell/doc_view.h"
#include "support/path.h"

#include "core/doc.h"
#include "core/font.h"
#include "core/glyph_cache.h"
#include "core/grapheme.h"
#include "core/utf8.h"
#include "core/lazy.h"
#include "core/md.h"
#include "core/model.h"
#include "core/render.h"
#include "core/syntax.h"
#include "service/image.h"
#include "service/image_manage.h"
#include "service/spell.h"
#include "service/settings.h"
#include "service/task.h"
#include "service/theme.h"
#include "support/clock.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#if defined(_WIN32)
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0600
#  endif
#  include <windows.h>
#endif

/* The page margin inside the canvas, on both sides. The document's own width is
 * the canvas width minus twice this; a reading view with no margin would put
 * the text against the window frame and every code block against the edge. */
#define DOC_VIEW_PADDING 24.0
/* Below this the column would be nonsense (a very narrow window); the content
 * keeps this width and overflows the rect rather than collapsing. */
#define DOC_VIEW_MIN_CONTENT 48.0

/* ---- code highlighting cache and background jobs ----------------------- */

/* Defined beside the caret helpers: reserves the height of the blank lines
 * after the last block in the layout index (see doc_view_tail_of). */
static void doc_view_sync_tail(yamd_doc_view *view);

#define DOC_VIEW_SYNTAX_MAX_PATH 16
#define DOC_VIEW_HL_CHUNK_LINES 256
#define DOC_VIEW_HL_SYNC_LIMIT 20000

typedef struct doc_view_hl_job doc_view_hl_job;

/* One cache entry per highlighted fenced code block: the containing top-level
 * block index, the child-ordinal path from it to the code block (empty for a
 * top-level block), the language definition, and either a ready session or an
 * in-flight background job. The path is the stable identity: yamd_md_update
 * gives every node in the re-parsed region a new node id, while the block's
 * place in the tree stays the same across an edit inside its code text. */
typedef struct doc_view_syntax_entry {
    int top_index;
    int path[DOC_VIEW_SYNTAX_MAX_PATH];
    int path_len;
    const yamd_syntax_definition *lang;
    yamd_syntax_session *session; /* NULL while pending */
    doc_view_hl_job *job;         /* in flight while pending */
    int pending;
} doc_view_syntax_entry;

struct doc_view_hl_job {
    unsigned long long generation;
    int top_index;
    int path[DOC_VIEW_SYNTAX_MAX_PATH];
    int path_len;
    const yamd_syntax_definition *def;
    char *text;
    size_t len;
    yamd_syntax_session *session; /* filled by the worker, adopted by the UI */
    volatile int cancel;
    int cancelled;
    int chunks;
    double ms;
};

#if defined(_WIN32)
static void hl_cancel_set(volatile int *flag) {
    (void)InterlockedExchange((volatile LONG *)(void *)flag, 1);
}
static int hl_cancel_get(volatile int *flag) {
    return InterlockedCompareExchange((volatile LONG *)(void *)flag, 0, 0) != 0;
}
#else
static void hl_cancel_set(volatile int *flag) { __atomic_store_n(flag, 1, __ATOMIC_RELEASE); }
static int hl_cancel_get(volatile int *flag) { return __atomic_load_n(flag, __ATOMIC_ACQUIRE) != 0; }
#endif

/* The top-level block holding `node` and, when collected, the child ordinals
 * from that block down to `node`. Returns NULL when `node` is not under the
 * document root or the path is deeper than a table cell's inline tree allows. */
static const yamd_md_node *doc_view_top_ancestor(const yamd_doc_view *view,
                                                const yamd_md_node *node, int *path,
                                                int *path_len) {
    const yamd_md_node *cur = node, *root;
    int rev[DOC_VIEW_SYNTAX_MAX_PATH];
    int n = 0, i;
    if (!view || !view->md || !node) return NULL;
    root = yamd_md_root(view->md);
    if (!root) return NULL;
    while (cur && cur->parent != root) {
        const yamd_md_node *p = cur->parent, *s;
        int ord = 0;
        if (!p || n >= DOC_VIEW_SYNTAX_MAX_PATH) return NULL;
        for (s = p->first_child; s && s != cur; s = s->next) ord++;
        if (!s) return NULL;
        rev[n++] = ord;
        cur = p;
    }
    if (!cur || cur->parent != root) return NULL;
    if (path) {
        for (i = 0; i < n; i++) path[i] = rev[n - 1 - i];
    }
    if (path_len) *path_len = n;
    return cur;
}

/* Resolves a cached entry's place back to the current node after a re-parse.
 * `out_top` receives the containing top-level block's current index. */
static const yamd_md_node *doc_view_resolve_path(yamd_doc_view *view, int top_index,
                                                 const int *path, int path_len, int *out_top) {
    const yamd_md_node *node, *root;
    size_t s = 0, e = 0;
    int i;
    if (!view || !view->md || top_index < 0 || path_len < 0 ||
        path_len > DOC_VIEW_SYNTAX_MAX_PATH)
        return NULL;
    node = yamd_md_block_peek(view->md, top_index, &s, &e);
    if (!node) return NULL;
    for (i = 0; i < path_len; i++) {
        int ord = path[i];
        const yamd_md_node *child = node->first_child;
        if (ord < 0) return NULL;
        while (child && ord > 0) {
            child = child->next;
            ord--;
        }
        if (!child) return NULL;
        node = child;
    }
    root = yamd_md_root(view->md);
    if (out_top) {
        const yamd_md_node *t = node;
        while (t && t->parent != root) t = t->parent;
        if (!t) return NULL;
        *out_top = t->top_index;
    }
    return node;
}

static const yamd_syntax_definition *doc_view_node_lang(const yamd_md_node *node) {
    const yamd_syntax_definition *lang;
    if (!node || node->type != YAMD_MD_CODE_BLOCK || !node->fenced) return NULL;
    if (!node->info || !node->info_len) return NULL;
    lang = yamd_syntax_lookup(node->info, node->info_len);
    if (lang && yamd_syntax_is_plain(lang)) return NULL;
    return lang;
}

static int doc_view_find_syntax(const yamd_doc_view *view, int top_index, const int *path,
                                int path_len) {
    int i;
    if (!view || !view->syntax_entries) return -1;
    for (i = 0; i < view->syntax_count; i++) {
        const doc_view_syntax_entry *entry = &view->syntax_entries[i];
        if (entry->top_index == top_index && entry->path_len == path_len &&
            (path_len == 0 || memcmp(entry->path, path, (size_t)path_len * sizeof *path) == 0))
            return i;
    }
    return -1;
}

static void doc_view_hl_free(doc_view_hl_job *job) {
    if (!job) return;
    yamd_syntax_session_free(job->session);
    free(job->text);
    free(job);
}

/* Stops a pending job and gives up its pointer. A job still queued is removed
 * and freed here; a running one is asked to stop (it checks the flag between
 * chunks), the cancel call waits for that return, and poll reaps and frees it
 * because no entry points at it any more. */
static void doc_view_syntax_release_pending(yamd_doc_view *view, doc_view_hl_job *job) {
    if (!job) return;
    hl_cancel_set(&job->cancel);
    if (!view || !view->syntax_tasks) {
        doc_view_hl_free(job);
        return;
    }
    if (yamd_task_queue_cancel(view->syntax_tasks, job)) doc_view_hl_free(job);
}

static void doc_view_syntax_drop_index(yamd_doc_view *view, int index) {
    doc_view_syntax_entry *entry;
    if (!view || index < 0 || index >= view->syntax_count) return;
    entry = &view->syntax_entries[index];
    yamd_syntax_session_free(entry->session);
    if (entry->pending && entry->job) doc_view_syntax_release_pending(view, entry->job);
    entry->session = NULL;
    entry->job = NULL;
    if (index != view->syntax_count - 1)
        view->syntax_entries[index] = view->syntax_entries[view->syntax_count - 1];
    view->syntax_count--;
}

static void doc_view_syntax_clear(yamd_doc_view *view) {
    int i;
    if (!view) return;
    for (i = 0; i < view->syntax_count; i++) {
        doc_view_syntax_entry *entry = &view->syntax_entries[i];
        yamd_syntax_session_free(entry->session);
        entry->session = NULL;
        if (entry->pending && entry->job) doc_view_syntax_release_pending(view, entry->job);
        entry->job = NULL;
    }
    view->syntax_count = 0;
    view->syntax_gen++;
    view->syntax_rescanned = -1;
    view->syntax_updates = 0;
    view->syntax_last_ms = 0.0;
    view->syntax_chunks = 0;
}

/* The worker: creates the session on its first run, then scans a bounded
 * number of lines per iteration so the cancellation flag is checked promptly
 * and one huge block cannot monopolise the worker for its whole scan. */
static void doc_view_hl_run(void *user) {
    doc_view_hl_job *job = (doc_view_hl_job *)user;
    double t0 = yamd_clock_system();
    if (!job->session) {
        job->session = yamd_syntax_session_new(job->def);
        if (!job->session ||
            yamd_syntax_session_begin(job->session, job->text, job->len) != 0) {
            yamd_syntax_session_free(job->session);
            job->session = NULL;
            job->ms += (yamd_clock_system() - t0) * 1000.0;
            return;
        }
    }
    while (!yamd_syntax_session_complete(job->session)) {
        if (hl_cancel_get(&job->cancel)) {
            job->cancelled = 1;
            break;
        }
        if (yamd_syntax_session_scan_some(job->session, DOC_VIEW_HL_CHUNK_LINES, NULL) != 0) {
            yamd_syntax_session_free(job->session);
            job->session = NULL;
            break;
        }
        job->chunks++;
    }
    job->ms += (yamd_clock_system() - t0) * 1000.0;
}

static int doc_view_count_lines(const char *s, size_t len) {
    size_t i;
    int lines = 1;
    if (!s || len == 0) return 0;
    for (i = 0; i < len; i++) {
        if (s[i] == '\n' || (s[i] == '\r' && (i + 1 >= len || s[i + 1] != '\n'))) lines++;
    }
    return lines;
}

/* The layout's cached-session callback. A fenced code block in a known
 * language - top level or nested in a quote or list - either has a ready
 * session (use it), a pending job (null session: lay out plain text now), or
 * gets a job submitted here. Non-code blocks, plain/unknown languages and
 * paths deeper than the limit return 0 so the layout scans inline. */
static int doc_view_code_session(void *ctx, const yamd_md_node *node,
                                 const yamd_syntax_session **session) {
    yamd_doc_view *view = (yamd_doc_view *)ctx;
    const yamd_md_node *top;
    const yamd_syntax_definition *lang;
    const char *text;
    size_t len;
    int path[DOC_VIEW_SYNTAX_MAX_PATH], path_len = 0, top_index, ei, i;
    size_t s = 0, e = 0;
    doc_view_syntax_entry *entry;
    doc_view_hl_job *job;

    if (session) *session = NULL;
    if (!view || !node || !session || !view->md) return 0;
    lang = doc_view_node_lang(node);
    if (!lang) return 0;
    top = doc_view_top_ancestor(view, node, path, &path_len);
    if (!top) return 0;
    top_index = top->top_index;
    if (top_index < 0) return 0;
    if (yamd_md_block_peek(view->md, top_index, &s, &e) != top) return 0;
    text = node->literal ? node->literal : "";
    len = node->literal ? node->literal_len : 0;

    ei = doc_view_find_syntax(view, top_index, path, path_len);
    if (ei >= 0) {
        entry = &view->syntax_entries[ei];
        if (entry->lang == lang && entry->session) {
            if (yamd_syntax_session_matches(entry->session, lang, text, len)) {
                *session = entry->session;
                return 1;
            }
        } else if (entry->lang == lang && entry->pending && entry->job) {
            if (entry->job->len == len &&
                (len == 0 || (entry->job->text && memcmp(entry->job->text, text, len) == 0)))
                return 1; /* still pending: plain for this layout pass */
        }
        /* Language changed, text moved on without an on_edit visit, or a
         * stale cache: drop it and submit afresh. */
        doc_view_syntax_drop_index(view, ei);
    }

    if (view->syntax_count < 0) view->syntax_count = 0;
    if (view->syntax_cap < view->syntax_count) view->syntax_cap = view->syntax_count;
    if (view->syntax_count == view->syntax_cap) {
        int nc = view->syntax_cap > 0 ? view->syntax_cap * 2 : 8;
        doc_view_syntax_entry *grown;
        if (nc <= view->syntax_count) nc = view->syntax_count + 1;
        if (nc <= view->syntax_count) return 1;
        grown = (doc_view_syntax_entry *)realloc(view->syntax_entries,
                                                 (size_t)nc * sizeof *grown);
        if (!grown) return 1;
        view->syntax_entries = grown;
        view->syntax_cap = nc;
    }
    if (!view->syntax_entries || view->syntax_count < 0 ||
        view->syntax_count >= view->syntax_cap)
        return 1;
    entry = &view->syntax_entries[view->syntax_count++];
    memset(entry, 0, sizeof *entry);
    entry->top_index = top_index;
    entry->path_len = path_len;
    for (i = 0; i < path_len; i++) entry->path[i] = path[i];
    entry->lang = lang;

    job = (doc_view_hl_job *)calloc(1, sizeof *job);
    if (job) job->text = (char *)malloc(len + 1);
    if (job && job->text) {
        if (len) memcpy(job->text, text, len);
        job->text[len] = '\0';
        job->len = len;
        job->def = lang;
        job->top_index = top_index;
        job->path_len = path_len;
        for (i = 0; i < path_len; i++) job->path[i] = path[i];
        job->generation = view->syntax_gen;
        if (!view->syntax_tasks) view->syntax_tasks = yamd_task_queue_new();
        if (view->syntax_tasks &&
            yamd_task_queue_submit(view->syntax_tasks, doc_view_hl_run, job)) {
            entry->job = job;
            entry->pending = 1;
            return 1; /* plain until the worker's session is adopted */
        }
        free(job->text);
        free(job);
    } else if (job) {
        free(job->text);
        free(job);
    }
    /* No worker available: highlight now so the block still gets colour. */
    {
        yamd_syntax_session *sync = yamd_syntax_session_new(lang);
        if (sync && yamd_syntax_session_set_text(sync, text, len) == 0) {
            entry->session = sync;
            entry->pending = 0;
            *session = sync;
            return 1;
        }
        yamd_syntax_session_free(sync);
        doc_view_syntax_drop_index(view, view->syntax_count - 1);
        return 1;
    }
}

/* Handles one finished job: adopts its complete session into the matching
 * pending entry, invalidating that block so the next update lays it out
 * coloured; frees a stale, cancelled or failed job. */
static void doc_view_syntax_process_job(yamd_doc_view *view, doc_view_hl_job *job) {
    int adopted = 0, i, ei = -1;
    view->syntax_chunks += job->chunks;
    if (job->generation == view->syntax_gen) {
        for (i = 0; i < view->syntax_count; i++) {
            if (view->syntax_entries[i].pending && view->syntax_entries[i].job == job) {
                ei = i;
                break;
            }
        }
    }
    if (ei >= 0) {
        doc_view_syntax_entry *entry = &view->syntax_entries[ei];
        int ok = job->session && !job->cancelled &&
                 yamd_syntax_session_complete(job->session);
        entry->job = NULL;
        entry->pending = 0;
        if (ok) {
            entry->session = job->session;
            job->session = NULL;
            view->syntax_last_ms = job->ms;
            if (view->lazy) yamd_lazy_invalidate_block(view->lazy, entry->top_index);
            adopted = 1;
        } else {
            if (ei != view->syntax_count - 1)
                view->syntax_entries[ei] = view->syntax_entries[view->syntax_count - 1];
            view->syntax_count--;
        }
    }
    if (!adopted) yamd_syntax_session_free(job->session);
    free(job->text);
    free(job);
}

/* Drains finished background jobs, adopting their sessions and invalidating
 * the laid-out block so the next update re-lays it with colour. */
static void doc_view_syntax_poll(yamd_doc_view *view) {
    void *user;
    if (!view || !view->syntax_tasks) return;
    while (yamd_task_queue_poll(view->syntax_tasks, &user))
        doc_view_syntax_process_job(view, (doc_view_hl_job *)user);
}

static int doc_view_syntax_line_of(const char *s, size_t len, size_t off) {
    size_t i = 0;
    int line = 0;
    if (off > len) off = len;
    if (!s || off == 0) return 0;
    while (i < off) {
        if (s[i] == '\r') {
            line++;
            i++;
            if (i < off && s[i] == '\n') i++;
        } else if (s[i] == '\n') {
            line++;
            i++;
        } else {
            i++;
        }
    }
    return line;
}

/* Maps a source edit offset inside a code block's content to the 0-based line
 * of its literal: top-level blocks map 1:1, quoted or listed code blocks strip
 * their per-line prefixes so the raw offset comes from the parser's segment
 * map. Returns 1 with *changed_line filled, 0 when the edit is outside the
 * block's content. */
static int doc_view_edit_changed_line(const yamd_md_node *node, const char *lit, size_t len,
                                      size_t edit_start, int *changed_line) {
    size_t raw;
    if (!node || edit_start < node->content_start || edit_start > node->content_end)
        return 0;
    raw = yamd_md_source_to_raw(node, edit_start);
    if (raw == (size_t)-1) return 0;
    if (raw > len) raw = len;
    *changed_line = doc_view_syntax_line_of(lit, len, raw);
    return 1;
}

/* Resolves a pending entry whose block text changed while its job was still
 * running: stops the job, takes whatever session it built (complete or a
 * scanned prefix), applies the edit to it from the changed line and adopts it
 * immediately. If the block is too large to finish in a synchronous pass, the
 * entry is dropped so the next layout submits a fresh background job. Returns
 * 1 when the entry is ready at `index`, 0 when it was dropped (the caller
 * keeps looking at the same index). */
static int doc_view_syntax_pending_edit(yamd_doc_view *view, int index,
                                        const yamd_syntax_definition *lang,
                                        const yamd_md_node *node, size_t edit_start) {
    doc_view_syntax_entry *entry = &view->syntax_entries[index];
    doc_view_hl_job *job = entry->job;
    yamd_syntax_session *session = NULL;
    const char *lit = node->literal ? node->literal : "";
    size_t len = node->literal ? node->literal_len : 0;
    int rescanned = 0, changed_line = 0, line_count;
    int removed_from_queue = 0;

    if (!job) return 0;
    hl_cancel_set(&job->cancel);
    if (view->syntax_tasks &&
        yamd_task_queue_cancel(view->syntax_tasks, job)) {
        /* Still queued: it never ran, so there is no prefix to reuse. */
        removed_from_queue = 1;
        view->syntax_chunks += job->chunks;
        free(job->text);
        free(job);
        entry->job = NULL;
        entry->pending = 0;
    } else {
        void *user;
        int found = 0;
        while (view->syntax_tasks && yamd_task_queue_poll(view->syntax_tasks, &user)) {
            doc_view_hl_job *j = (doc_view_hl_job *)user;
            if (j == job) {
                found = 1;
                break;
            }
            doc_view_syntax_process_job(view, j);
        }
        if (!found) {
            entry->job = NULL;
            entry->pending = 0;
            doc_view_syntax_drop_index(view, index);
            return 0;
        }
        session = job->session;
        job->session = NULL;
        view->syntax_chunks += job->chunks;
        view->syntax_last_ms = job->ms;
        free(job->text);
        free(job);
        entry->job = NULL;
        entry->pending = 0;
    }

    line_count = doc_view_count_lines(lit, len);
    (void)doc_view_edit_changed_line(node, lit, len, edit_start, &changed_line);
    if (session && yamd_syntax_session_matches(session, lang, lit, len)) {
        entry->session = session;
        entry->lang = lang;
        return 1;
    }
    if (session && !removed_from_queue && line_count <= DOC_VIEW_HL_SYNC_LIMIT &&
        yamd_syntax_session_update(session, lit, len, changed_line, &rescanned) == 0) {
        entry->session = session;
        entry->lang = lang;
        view->syntax_rescanned = rescanned;
        view->syntax_updates++;
        return 1;
    }
    yamd_syntax_session_free(session);
    if (removed_from_queue && line_count <= DOC_VIEW_HL_SYNC_LIMIT) {
        /* The job had not started; scan the block synchronously so the edit
         * still lands in a ready session on this frame. */
        yamd_syntax_session *sync = yamd_syntax_session_new(lang);
        if (sync && yamd_syntax_session_set_text(sync, lit, len) == 0) {
            entry->session = sync;
            entry->lang = lang;
            view->syntax_rescanned = line_count;
            view->syntax_updates++;
            return 1;
        }
        yamd_syntax_session_free(sync);
    }
    doc_view_syntax_drop_index(view, index);
    return 0;
}

/* Applies the single incremental edit that yamd_md_update just applied to the
 * parse: entries before the edited region keep their index, suffix entries
 * shift with the block count, and entries inside the re-parsed region are
 * resolved through their path and either kept (unchanged text), updated from
 * the changed line (FR-CODE-009), or dropped. A full re-parse still clears the
 * cache because every identity is gone. */
static void doc_view_syntax_on_edit(yamd_doc_view *view, size_t edit_start) {
    int old_first = 0, old_count = 0, new_count = 0, old_end, index_shift, i = 0;

    if (!view || !view->md) return;
    yamd_md_last_change(view->md, &old_first, &old_count, &new_count);
    if (yamd_md_last_update_full(view->md)) {
        doc_view_syntax_clear(view);
        return;
    }
    old_end = old_first + old_count;
    index_shift = new_count - old_count;
    while (i < view->syntax_count) {
        doc_view_syntax_entry *entry = &view->syntax_entries[i];
        const yamd_md_node *node;
        const yamd_syntax_definition *lang;
        const char *lit;
        size_t len;
        int top_ix = entry->top_index;

        if (entry->top_index >= old_end) {
            entry->top_index += index_shift;
            i++;
            continue;
        }
        if (entry->top_index < old_first) {
            i++;
            continue;
        }
        /* Inside the re-parsed top-level region. */
        if (entry->top_index >= old_first + new_count) {
            doc_view_syntax_drop_index(view, i);
            continue;
        }
        node = doc_view_resolve_path(view, entry->top_index, entry->path, entry->path_len,
                                     &top_ix);
        lang = doc_view_node_lang(node);
        if (!node || !lang || lang != entry->lang) {
            doc_view_syntax_drop_index(view, i);
            continue;
        }
        entry->top_index = top_ix;
        lit = node->literal ? node->literal : "";
        len = node->literal ? node->literal_len : 0;
        if (entry->session) {
            if (yamd_syntax_session_matches(entry->session, lang, lit, len)) {
                i++;
                continue;
            }
            {
                int changed_line = 0, rescanned = 0;
                if (doc_view_edit_changed_line(node, lit, len, edit_start, &changed_line) &&
                    yamd_syntax_session_update(entry->session, lit, len, changed_line,
                                               &rescanned) == 0) {
                    view->syntax_rescanned = rescanned;
                    view->syntax_updates++;
                    i++;
                    continue;
                }
            }
            doc_view_syntax_drop_index(view, i);
            continue;
        }
        if (entry->pending) {
            if (entry->job && entry->job->len == len &&
                (len == 0 || (entry->job->text && memcmp(entry->job->text, lit, len) == 0))) {
                i++;
                continue;
            }
            {
                int changed_line = 0;
                if (doc_view_edit_changed_line(node, lit, len, edit_start, &changed_line)) {
                    if (doc_view_syntax_pending_edit(view, i, lang, node, edit_start)) i++;
                    continue;
                }
            }
            doc_view_syntax_drop_index(view, i);
            continue;
        }
        doc_view_syntax_drop_index(view, i);
    }
}

/* Drops cache entries whose top-level block no longer holds a laid-out box
 * (beyond the lazy index's kept range around the viewport), so scrolling
 * through a large document does not keep every visited block's session alive;
 * the block is highlighted again in the background when it comes back. */
static void doc_view_syntax_evict(yamd_doc_view *view, int lo, int hi) {
    int i = 0;
    if (!view || !view->syntax_count) return;
    if (hi <= lo) {
        lo = 0;
        hi = yamd_lazy_block_count(view->lazy);
    }
    while (i < view->syntax_count) {
        int top = view->syntax_entries[i].top_index;
        if (top < lo || top >= hi) {
            view->syntax_evictions++;
            doc_view_syntax_drop_index(view, i);
        } else {
            i++;
        }
    }
}

static void doc_view_syntax_free(yamd_doc_view *view) {
    void *user;
    if (!view) return;
    doc_view_syntax_clear(view);
    if (view->syntax_tasks) {
        (void)yamd_task_queue_wait_idle(view->syntax_tasks);
        while (yamd_task_queue_poll(view->syntax_tasks, &user))
            doc_view_syntax_process_job(view, (doc_view_hl_job *)user);
        yamd_task_queue_free(view->syntax_tasks);
        view->syntax_tasks = NULL;
    }
    free(view->syntax_entries);
    view->syntax_entries = NULL;
    view->syntax_count = 0;
    view->syntax_cap = 0;
}

void yamd_doc_view_init(yamd_doc_view *view) {
    memset(view, 0, sizeof *view);
    view->preferred_width = YAMD_CONTENT_WIDTH_DEFAULT;
    view->col_left = DOC_VIEW_PADDING;
    yamd_layout_options_init(&view->layout);
    view->layout.code_session = doc_view_code_session;
    view->layout.code_session_ctx = view;
    view->syntax_rescanned = -1;
    /* A picture with no readable bytes still gets the alt-text label instead
     * of a blank; readable PNG bytes (local or cached remote) replace it. */
    view->layout.image_label_fallback = 1;
    view->md_inline_math = 1;
    view->md_math_paren = 0;
    view->images = yamd_image_cache_new();
    yamd_theme_init(&view->theme, YAMD_THEME_LIGHT);
    view->image = YAMD_UI_IMAGE_NONE;
    view->code_chrome_block = -1;
}

void yamd_doc_view_free(yamd_doc_view *view) {
    if (!view) return;
    doc_view_syntax_free(view);
    if (view->image != YAMD_UI_IMAGE_NONE && view->image_ui &&
        yamd_ui_is_registered(view->image_ui))
        yamd_ui_image_destroy(view->image_ui, view->image);
    yamd_glyph_cache_free(view->glyphs);
    yamd_canvas_free(&view->canvas);
    yamd_image_cache_free(view->images);
    view->images = NULL;
    yamd_lazy_free(view->lazy);
    yamd_md_free(view->md);
    free(view->source);
    free(view->spell_spans);
    memset(view, 0, sizeof *view);
    view->image = YAMD_UI_IMAGE_NONE;
}

/* `keep_copy` is the difference between the two callers: a caller that hands
 * over a string of its own may drop it the moment this returns, while the shell
 * hands over the document's own buffer - stable between edits, and the parse
 * copies out of it anyway. The second case does not keep a second copy: on the
 * 10 MB document that is another 10 MB allocation held for as long as the view
 * lives (TC-LAY-014).
 *
 * Without a copy, `source` is NULL and the "is it the same text?" check below
 * is skipped: the shell's caller tracks the document's revision instead, and a
 * NULL source is exactly "no copy to compare against". */
static void doc_view_set_image_base(yamd_doc_view *view, const char *doc_path,
                                    const char *text, size_t len);

static int doc_view_parse(yamd_doc_view *view, const char *markdown, size_t len, int keep_copy) {
    yamd_md_options md_options;
    yamd_md_document *md;
    char *copy = NULL;

    if (!markdown) {
        markdown = "";
        len = 0;
    }
    doc_view_set_image_base(view, view->doc ? view->doc->path : NULL, markdown, len);
    if (view->source && view->source_len == len && memcmp(view->source, markdown, len) == 0)
        return 0;
    if (keep_copy) {
        copy = (char *)malloc(len + 1);
        if (!copy) return -1;
        memcpy(copy, markdown, len);
        copy[len] = '\0';
    }
    yamd_md_options_typora(&md_options);
    md_options.strict = view->md_strict ? 1 : 0;
    md_options.inline_math = (view->md_strict || !view->md_inline_math) ? 0 : 1;
    md_options.math_paren = (view->md_strict || !view->md_math_paren) ? 0 : 1;
    /* Blocks now, their inlines when a box needs them: on the 10 MB document
     * the inlines are two thirds of a parse and all but a hundredth of them are
     * for paragraphs nobody has looked at (TC-LAY-014). */
    md_options.defer_inlines = 1;
    {
        double t0 = yamd_clock_system();
        md = yamd_md_parse(copy ? copy : markdown, len, &md_options);
        view->parse_ms = (yamd_clock_system() - t0) * 1000.0;
    }
    if (!md) {
        free(copy);
        return -1;
    }
    /* The old tree points into the old buffer: free it before the buffer. */
    yamd_md_free(view->md);
    free(view->source);
    view->source = copy;
    view->source_len = len;
    view->md = md;
    yamd_lazy_free(view->lazy);
    view->lazy = NULL;
    view->have_index = 0;
    view->requested_scroll = 0.0;
    view->scroll_y = 0.0;
    view->total_height = 0.0;
    view->blocks = 0;
    view->laid = 0;
    view->expand_sig = 0;
    view->spell_cache_valid = 0;
    doc_view_syntax_clear(view);
    return 0;
}

int yamd_doc_view_set_source(yamd_doc_view *view, const char *markdown, size_t len) {
    if (!view) return -1;
    view->synced_edit_valid = 0;
    return doc_view_parse(view, markdown, len, 1);
}

/* Sets the directory relative image paths resolve against: the document's own
 * folder, extended by `typora-root-url` from its front matter when present
 * (FR-IMG-006). An untitled document with no root resolves against the process
 * working directory (NULL base). Returns nothing; the cache reports whether
 * the directory actually changed so the height index is only dropped then. */
static void doc_view_set_image_base(yamd_doc_view *view, const char *doc_path,
                                    const char *text, size_t len) {
    char root[1024], base[2048];
    int changed;

    if (!view || !view->images) return;
    root[0] = '\0';
    if (text && len) (void)yamd_image_root_url(text, len, root, sizeof root);
    if (yamd_image_base_dir(doc_path, root, base, sizeof base))
        changed = yamd_image_cache_set_base_dir(view->images, base);
    else
        changed = yamd_image_cache_set_base_dir(view->images, NULL);
    if (changed && view->lazy) {
        yamd_lazy_free(view->lazy);
        view->lazy = NULL;
        view->have_index = 0;
    }
}

static void doc_view_stats(yamd_doc_view *view);

int yamd_doc_view_sync(yamd_doc_view *view, const struct yamd_doc *doc) {
    const struct yamd_doc *previous;
    const char *current_text;
    int same_doc;
    double keep;
    int rc;

    if (!view || !doc) return -1;
    /* Two documents can share a revision number (both fresh, both one edit in):
     * the identity of the parsed source is the document, not just its counter.
     * Switching tabs must re-parse even when the numbers happen to match. */
    previous = view->doc;
    same_doc = previous == doc;
    view->doc = doc;
    /* The root URL may change without changing the document path; compute the
     * base from the current text before the revision short-circuit. */
    current_text = yamd_doc_text(doc);
    doc_view_set_image_base(view, doc->path, current_text, doc->len);
    if (view->have_revision && same_doc && view->source_revision == doc->revision) return 0;
    if (!same_doc) {
        view->expand_have_caret = 0;
        view->expand_sig = 0;
        view->have_followed = 0;
        view->tw_active = 0;
        view->goal_valid = 0;
    }
    /* An edit keeps the reader where they were: the scroll offset belongs to
     * the person, not to the text. A different document starts at its own top;
     * the tab's saved offset is applied by the caller after this sync. */
    keep = same_doc ? view->requested_scroll : 0.0;
    /* One incremental edit since the parse we hold: patch the tree and the
     * height index in place. The check is deliberately strict - only the very
     * next serial, only a single-range replacement whose old length matches
     * the source we parsed - so an undo with several edits, a paste that
     * spans several transactions or a whole-file replacement re-parses. */
    if (same_doc && view->have_revision && view->md && view->synced_edit_valid &&
        doc->edit_incremental &&
        doc->edit_serial == view->synced_edit_serial + 1 &&
        doc->edit_end_old <= view->source_len &&
        doc->edit_start <= doc->edit_end_old &&
        view->source_len - (doc->edit_end_old - doc->edit_start) +
                (doc->edit_new_end - doc->edit_start) ==
            doc->len) {
        const char *text = yamd_doc_text(doc);
        if (text &&
            yamd_md_update(view->md, text, doc->len, doc->edit_start, doc->edit_end_old)) {
            view->source_len = doc->len;
            view->source_revision = doc->revision;
            view->synced_edit_serial = doc->edit_serial;
            view->spell_cache_valid = 0;
            view->requested_scroll = keep;
            doc_view_syntax_on_edit(view, doc->edit_start);
            if (view->lazy && view->have_index) {
                if (yamd_md_last_update_full(view->md) ||
                    yamd_lazy_sync_edit(view->lazy, doc->edit_start, doc->edit_end_old,
                                        doc->edit_new_end) != 0) {
                    yamd_lazy_free(view->lazy);
                    view->lazy = NULL;
                    view->have_index = 0;
                } else {
                    doc_view_sync_tail(view);
                    doc_view_stats(view);
                    view->requested_scroll = view->scroll_y;
                }
            }
            return 0;
        }
    }
    rc = doc_view_parse(view, yamd_doc_text(doc), doc->len, 0);
    view->source_revision = doc->revision;
    view->have_revision = 1;
    view->synced_edit_serial = doc->edit_serial;
    view->synced_edit_valid = 1;
    view->requested_scroll = keep;
    return rc;
}

void yamd_doc_view_invalidate(yamd_doc_view *view) {
    if (!view) return;
    view->doc = NULL;
    view->have_revision = 0;
    view->synced_edit_valid = 0;
    view->expand_have_caret = 0;
    view->expand_sig = 0;
    view->have_followed = 0;
    view->tw_active = 0;
    view->goal_valid = 0;
    doc_view_syntax_clear(view);
}

void yamd_doc_view_set_image_base_dir(yamd_doc_view *view, const char *dir) {
    if (!view || !view->images) return;
    if (yamd_image_cache_set_base_dir(view->images, dir) && view->lazy) {
        yamd_lazy_free(view->lazy);
        view->lazy = NULL;
        view->have_index = 0;
    }
}

void yamd_doc_view_set_image_cache_dir(yamd_doc_view *view, const char *dir) {
    if (!view || !view->images) return;
    yamd_image_cache_set_cache_dir(view->images, dir);
    if (view->lazy) {
        yamd_lazy_free(view->lazy);
        view->lazy = NULL;
        view->have_index = 0;
    }
}

void yamd_doc_view_set_remote_images(yamd_doc_view *view, int allowed) {
    if (!view || !view->images) return;
    yamd_image_cache_set_remote(view->images, allowed);
}

struct yamd_image_cache *yamd_doc_view_image_cache(yamd_doc_view *view) {
    return view ? view->images : NULL;
}

void yamd_doc_view_set_fonts(yamd_doc_view *view, const struct yamd_font_chain *fonts) {
    if (!view || view->fonts == fonts) return;
    view->fonts = fonts;
    view->layout.fonts = fonts;
    /* Every measurement is a measurement *with these faces*: the index has to go. */
    yamd_lazy_free(view->lazy);
    view->lazy = NULL;
    view->have_index = 0;
}

/* The explicit theme name for a mode, or NULL to use the built-in default
 * ("github" / "night"). */
static const char *doc_view_theme_name_for(const yamd_doc_view *view, yamd_theme_kind kind) {
    const char *name = kind == YAMD_THEME_DARK ? view->theme_name_dark : view->theme_name_light;
    return name[0] ? name : NULL;
}

static void doc_view_stamp_file(const char *path, unsigned long long *hash) {
    yamd_path_stat_info st;
    if (yamd_path_stat(path, &st) == 0) {
        *hash ^= (unsigned long long)st.mtime * 1099511628211ull;
        *hash = (*hash << 7) | (*hash >> 57);
        *hash ^= (unsigned long long)st.size * 1469598103934665603ull;
    }
}

/* Hash of the three cascade files' mtimes and sizes for the current mode:
 * an external edit changes the stamp and triggers a reload. */
static unsigned long long doc_view_theme_stamp(const yamd_doc_view *view,
                                               yamd_theme_kind kind) {
    char path[1400];
    unsigned long long hash = 1469598103934665603ull;
    const char *name;
    if (!view || !view->theme_dir[0]) return 0;
    {
        yamd_path_stat_info dir_st;
        /* Missing theme folder means all three cascade file stats fail too;
         * return the unchanged hash after one stat instead of four. */
        if (yamd_path_stat(view->theme_dir, &dir_st) != 0) return hash;
    }
    name = doc_view_theme_name_for(view, kind);
    if (!name) name = yamd_theme_default_name(kind);
    snprintf(path, sizeof path, "%s/%s.css", view->theme_dir, name);
    doc_view_stamp_file(path, &hash);
    snprintf(path, sizeof path, "%s/base.user.css", view->theme_dir);
    doc_view_stamp_file(path, &hash);
    snprintf(path, sizeof path, "%s/%s.user.css", view->theme_dir, name);
    doc_view_stamp_file(path, &hash);
    return hash;
}

void yamd_doc_view_set_theme(yamd_doc_view *view, yamd_theme_kind kind) {
    unsigned long long stamp;
    if (!view) return;
    if (view->theme.kind == kind && !view->theme_dirty) {
        stamp = doc_view_theme_stamp(view, kind);
        if (stamp == view->theme_stamp) return;
    }
    {
        const char *name = doc_view_theme_name_for(view, kind);
        if (!name || !yamd_theme_init_named(&view->theme, name))
            yamd_theme_init(&view->theme, kind);
        view->theme.kind = kind;
    }
    if (view->theme_dir[0])
        (void)yamd_theme_load_cascade(&view->theme, view->theme_dir,
                                      doc_view_theme_name_for(view, kind));
    view->theme_stamp = doc_view_theme_stamp(view, kind);
    view->theme_dirty = 0;
}

void yamd_doc_view_set_theme_files(yamd_doc_view *view, const char *themes_dir,
                                   const char *light_name, const char *dark_name) {
    if (!view) return;
    snprintf(view->theme_dir, sizeof view->theme_dir, "%s", themes_dir ? themes_dir : "");
    snprintf(view->theme_name_light, sizeof view->theme_name_light, "%s",
             light_name ? light_name : "");
    snprintf(view->theme_name_dark, sizeof view->theme_name_dark, "%s",
             dark_name ? dark_name : "");
    view->theme_dirty = 1;
    yamd_doc_view_set_theme(view, view->theme.kind);
}

void yamd_doc_view_set_font_size(yamd_doc_view *view, double size) {
    if (!view || !(size > 0.0) || view->layout.font_size == size) return;
    view->layout.font_size = size;
    /* Every measured height changes with the size: the index has to go. */
    yamd_lazy_free(view->lazy);
    view->lazy = NULL;
    view->have_index = 0;
}

double yamd_doc_view_font_size(const yamd_doc_view *view) {
    return view ? view->layout.font_size : 0.0;
}

void yamd_doc_view_set_content_width(yamd_doc_view *view, double width) {
    if (!view || !(width > 0.0)) return;
    if (view->preferred_width == width) return;
    view->preferred_width = width;
    /* Column width wraps text differently: rebuild the layout index on next
     * paint (doc_view_build_index frees the previous lazy index). */
    view->have_index = 0;
}

double yamd_doc_view_preferred_width(const yamd_doc_view *view) {
    return (view && view->preferred_width > 0.0) ? view->preferred_width
                                                : (double)YAMD_CONTENT_WIDTH_DEFAULT;
}

static double doc_view_col_left(const yamd_doc_view *view) {
    return (view && view->col_left > 0.0) ? view->col_left : DOC_VIEW_PADDING;
}

double yamd_doc_view_column_left(const yamd_doc_view *view) {
    return doc_view_col_left(view);
}

void yamd_doc_view_set_code_highlight(yamd_doc_view *view, int on) {
    if (!view) return;
    on = on ? 1 : 0;
    if (view->layout.highlight_code == on) return;
    view->layout.highlight_code = on;
    /* Cached sessions are tied to the highlighting that produced them. */
    doc_view_syntax_clear(view);
    yamd_lazy_free(view->lazy);
    view->lazy = NULL;
    view->have_index = 0;
}

void yamd_doc_view_set_code_line_numbers(yamd_doc_view *view, int on) {
    if (!view) return;
    on = on ? 1 : 0;
    if (view->layout.code_line_numbers == on) return;
    view->layout.code_line_numbers = on;
    /* The gutter changes every code row's width and the index's heights. */
    yamd_lazy_free(view->lazy);
    view->lazy = NULL;
    view->have_index = 0;
}

void yamd_doc_view_set_code_wrap(yamd_doc_view *view, int on) {
    if (!view) return;
    on = on ? 1 : 0;
    if (view->layout.code_wrap == on) return;
    view->layout.code_wrap = on;
    /* Wrapping splits source lines into more visual rows. */
    yamd_lazy_free(view->lazy);
    view->lazy = NULL;
    view->have_index = 0;
}

void yamd_doc_view_set_markdown_strict(yamd_doc_view *view, int on) {
    if (!view) return;
    on = on ? 1 : 0;
    if (view->md_strict == on) return;
    view->md_strict = on;
    /* Another dialect is another tree: forget the parse identity and the kept
     * source so the next sync parses again (doc_view_parse skips equal
     * sources). */
    view->have_revision = 0;
    view->synced_edit_valid = 0;
    free(view->source);
    view->source = NULL;
    view->source_len = 0;
    yamd_lazy_free(view->lazy);
    view->lazy = NULL;
    view->have_index = 0;
    doc_view_syntax_clear(view);
}

void yamd_doc_view_set_md_math(yamd_doc_view *view, int inline_math, int math_paren) {
    inline_math = inline_math ? 1 : 0;
    math_paren = math_paren ? 1 : 0;
    if (!view) return;
    if (view->md_inline_math == inline_math && view->md_math_paren == math_paren) return;
    view->md_inline_math = inline_math;
    view->md_math_paren = math_paren;
    view->have_revision = 0;
    view->synced_edit_valid = 0;
    free(view->source);
    view->source = NULL;
    view->source_len = 0;
    yamd_lazy_free(view->lazy);
    view->lazy = NULL;
    view->have_index = 0;
    doc_view_syntax_clear(view);
}

void yamd_doc_view_set_preserve_breaks_spaces(yamd_doc_view *view, int preserve_softbreak,
                                              int preserve_spaces) {
    int sb, sp;
    if (!view) return;
    sb = preserve_softbreak ? 1 : 0;
    sp = preserve_spaces ? 1 : 0;
    if (view->layout.preserve_softbreak == sb && view->layout.preserve_spaces == sp) return;
    view->layout.preserve_softbreak = sb;
    view->layout.preserve_spaces = sp;
    yamd_lazy_free(view->lazy);
    view->lazy = NULL;
    view->have_index = 0;
}

double yamd_doc_view_scroll_y(const yamd_doc_view *view) {
    return view ? view->scroll_y : 0.0;
}

double yamd_doc_view_total_height(const yamd_doc_view *view) {
    return view ? view->total_height : 0.0;
}

int yamd_doc_view_block_count(const yamd_doc_view *view) { return view ? view->blocks : 0; }

int yamd_doc_view_laid_count(const yamd_doc_view *view) { return view ? view->laid : 0; }

double yamd_doc_view_block_top(const yamd_doc_view *view, int index) {
    if (!view || !view->lazy || index < 0) return 0.0;
    return yamd_lazy_block_top(view->lazy, index);
}

const yamd_canvas *yamd_doc_view_canvas(const yamd_doc_view *view) {
    if (!view || !view->canvas.pixels) return NULL;
    return &view->canvas;
}

double yamd_doc_view_parse_ms(const yamd_doc_view *view) { return view ? view->parse_ms : 0.0; }

double yamd_doc_view_index_ms(const yamd_doc_view *view) { return view ? view->index_ms : 0.0; }

int yamd_doc_view_visited(const yamd_doc_view *view) {
    return view ? view->visited : 0;
}

int yamd_doc_view_glyph_misses(const yamd_doc_view *view) {
    if (!view) return 0;
    return yamd_glyph_cache_misses(view->glyphs);
}

void yamd_doc_view_syntax_wait(yamd_doc_view *view) {
    if (!view) return;
    if (view->syntax_tasks) (void)yamd_task_queue_wait_idle(view->syntax_tasks);
    doc_view_syntax_poll(view);
}

int yamd_doc_view_syntax_pending(const yamd_doc_view *view) {
    int i, n = 0;
    if (!view) return 0;
    for (i = 0; i < view->syntax_count; i++)
        if (view->syntax_entries[i].pending) n++;
    return n;
}

int yamd_doc_view_syntax_rescanned(const yamd_doc_view *view) {
    return view ? view->syntax_rescanned : -1;
}

int yamd_doc_view_syntax_updates(const yamd_doc_view *view) {
    return view ? view->syntax_updates : 0;
}

double yamd_doc_view_syntax_last_ms(const yamd_doc_view *view) {
    return view ? view->syntax_last_ms : 0.0;
}

int yamd_doc_view_syntax_cached(const yamd_doc_view *view) {
    return view ? view->syntax_count : 0;
}

int yamd_doc_view_syntax_chunks(const yamd_doc_view *view) {
    return view ? view->syntax_chunks : 0;
}

int yamd_doc_view_syntax_evictions(const yamd_doc_view *view) {
    return view ? view->syntax_evictions : 0;
}

/* Builds the index for the current source at this content width. The width is
 * part of the key because a paragraph wraps differently at another width, and
 * every measured height would be a lie. */
static int doc_view_build_index(yamd_doc_view *view, double content, double viewport) {
    yamd_layout_options options = view->layout;
    yamd_lazy_doc *lazy;

    if (!view->md) return -1;
    options.width = content;
    options.image_size = yamd_image_cache_size;
    options.image_ctx = view->images;
    {
        double t0 = yamd_clock_system();
        lazy = yamd_lazy_new(view->md, &options, viewport);
        view->index_ms = (yamd_clock_system() - t0) * 1000.0;
    }
    if (!lazy) return -1;
    yamd_lazy_free(view->lazy);
    view->lazy = lazy;
    view->content_width = content;
    view->viewport = viewport;
    view->have_index = 1;
    doc_view_sync_tail(view);
    return 0;
}

/* The numbers a caller may read between paints. Scrolling can measure blocks
 * and therefore change the document height, so the stats cannot wait for the
 * next paint to be true. */
static void doc_view_stats(yamd_doc_view *view) {
    if (!view->lazy) return;
    view->scroll_y = yamd_lazy_scroll_y(view->lazy);
    view->total_height = yamd_lazy_total_height(view->lazy);
    view->blocks = yamd_lazy_block_count(view->lazy);
    view->laid = yamd_lazy_laid_count(view->lazy);
}

const yamd_box *yamd_doc_view_block_box(const yamd_doc_view *view, int index) {
    if (!view || !view->lazy) return NULL;
    return yamd_lazy_block_box(view->lazy, index);
}

int yamd_doc_view_block_range(const yamd_doc_view *view, int index, size_t *start, size_t *end) {
    if (!view || !view->md) return -1;
    if (!yamd_md_block_at(view->md, index, start, end)) return -1;
    return 0;
}

int yamd_doc_view_visible_range(const yamd_doc_view *view, size_t *start, size_t *end) {
    int count, lo, hi, first, last, i, have = 0;
    double band_top, band_bottom;
    size_t s = 0, e = 0;

    if (!view || !view->md || !view->lazy) return 0;
    count = yamd_lazy_block_count(view->lazy);
    if (count <= 0) return 0;
    band_top = view->scroll_y;
    band_bottom = band_top + (view->viewport > 0.0 ? view->viewport : 0.0);
    if (!(band_bottom > band_top)) return 0;
    /* First block whose bottom is below the viewport top. */
    lo = 0;
    hi = count;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        double top = yamd_lazy_block_top(view->lazy, mid);
        double h = yamd_lazy_block_height(view->lazy, mid);
        if (top + h <= band_top)
            lo = mid + 1;
        else
            hi = mid;
    }
    first = lo;
    /* One past the last block whose top is above the viewport bottom. */
    lo = first;
    hi = count;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        if (yamd_lazy_block_top(view->lazy, mid) < band_bottom)
            lo = mid + 1;
        else
            hi = mid;
    }
    last = lo;
    for (i = first; i < last; i++) {
        size_t bs = 0, be = 0;
        if (!yamd_md_block_at(view->md, i, &bs, &be)) continue;
        if (!have || bs < s) s = bs;
        if (!have || be > e) e = be;
        have = 1;
    }
    if (!have || e <= s) return 0;
    if (start) *start = s;
    if (end) *end = e;
    return 1;
}

int yamd_doc_view_start_offset(yamd_doc_view *view, size_t *out) {
    int i, blocks;
    if (!view || !out) return 0;
    blocks = yamd_lazy_block_count(view->lazy);
    for (i = 0; i < blocks; i++) {
        const yamd_box *b = yamd_lazy_block_box(view->lazy, i);
        double y = yamd_lazy_block_top(view->lazy, i) + 2.0;
        if (!b) continue;
        if (yamd_doc_view_hit(view, doc_view_col_left(view) + 2.0, y, out) == 0) return 1;
    }
    return 0;
}

int yamd_doc_view_block_at(const yamd_doc_view *view, size_t offset) {
    int lo = 0, hi, blocks;

    if (!view || !view->md) return -1;
    /* `view->blocks` is the lazy index's count, filled on the first paint; the
     * parse already knows how many blocks there are, and a key that runs
     * between an edit and the next paint still needs the answer. */
    blocks = view->blocks > 0 ? view->blocks : yamd_md_block_count(view->md);
    if (blocks <= 0) return -1;
    hi = blocks;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        size_t start = 0, end = 0;
        if (yamd_doc_view_block_range(view, mid, &start, &end) != 0) return -1;
        if (offset < start) hi = mid;
        else if (offset >= end && mid + 1 < blocks) lo = mid + 1;
        else return mid;
    }
    return lo < blocks ? lo : blocks - 1;
}

/* The run holding `offset`, and where it sits relative to the block. The walk
 * accumulates each box's own x/y, so a run nested in a line in a cell in a row
 * lands where the renderer put it - one geometry, not two. */
static const yamd_box *caret_find_run_walk(const yamd_box *box, double ox, double oy,
                                            size_t offset, int half_open, double *out_x,
                                            double *out_y, double *out_h) {
    const yamd_box *child;
    double ax, ay;

    if (!box) return NULL;
    ax = ox + box->x;
    ay = oy + box->y;
    if (box->type == YAMD_BOX_RUN) {
        if (box->src_end > box->src_start) {
            if (offset >= box->src_start &&
                (half_open ? offset < box->src_end : offset <= box->src_end)) {
                *out_x = ax;
                *out_y = ay;
                *out_h = box->h;
                return box;
            }
        } else if (box->src_start == offset && (!box->text || box->text[0] == '\0')) {
            /* An empty source line (a code block's blank line, an empty
             * paragraph) lays out a zero-width run of its own. It has no bytes
             * to bracket, but it is where the caret on that line belongs - the
             * runs around it would put the caret back on the previous line. */
            *out_x = ax;
            *out_y = ay;
            *out_h = box->h;
            return box;
        }
        return NULL;
    }
    for (child = box->first_child; child; child = child->next) {
        const yamd_box *hit =
            caret_find_run_walk(child, ax, ay, offset, half_open, out_x, out_y, out_h);
        if (hit) return hit;
    }
    return NULL;
}

/* The run holding `offset`. A byte at a run boundary belongs to the run that
 * *starts* there: at a wrap, that is the next display line - the caret at the
 * end of a line and the caret at the start of the next are the same byte but
 * not the same place, and Down from the end of a line must move, not stand
 * still. The inclusive end is only the fallback for a byte past every run's
 * start (the end of the block). */
static const yamd_box *caret_find_run(const yamd_box *box, double ox, double oy, size_t offset,
                                      double *out_x, double *out_y, double *out_h) {
    const yamd_box *hit = caret_find_run_walk(box, ox, oy, offset, 1, out_x, out_y, out_h);
    if (hit) return hit;
    return caret_find_run_walk(box, ox, oy, offset, 0, out_x, out_y, out_h);
}

/* The advance of the first `at` bytes of a run's text, summed the way the
 * layout summed it: one character advance per cluster, from the cluster's first
 * code point. Both directions of the mapping go through this function, which is
 * what makes "click here, get this caret" and "caret here, draw there" agree to
 * the point rather than approximately. */
static double run_advance(const yamd_doc_view *view, const yamd_box *run, size_t at) {
    size_t len = run->text ? strlen(run->text) : 0;
    size_t i = 0;
    double size = run->size > 0.0 ? run->size : run->h;
    double sum = 0.0;
    while (i < at && i < len) {
        size_t next = yamd_grapheme_next(run->text, len, i);
        uint32_t cp = 0;
        if (next <= i) next = i + 1;
        if (yamd_utf8_decode(run->text, len, i, &cp) <= 0) cp = 0xFFFD;
        sum += yamd_font_char_advance(view->fonts, cp, run->style, size);
        i = next;
    }
    return sum;
}

/* Whitespace typed on a line that has no text runs (an empty document, a
 * blank line after the last block, or a paragraph of spaces only) is trimmed
 * from the layout, but the caret still advances by the width of those spaces. */
static double doc_view_line_space_advance(const yamd_doc_view *view, const char *src, size_t len,
                                          size_t offset, double fs) {
    size_t start, i;
    double sum = 0.0;
    if (!src || len == 0) return 0.0;
    if (offset > len) offset = len;
    start = offset;
    while (start > 0 && src[start - 1] != '\n' && src[start - 1] != '\r') start--;
    for (i = start; i < offset; i++)
        if (src[i] == ' ' || src[i] == '\t')
            sum += yamd_font_char_advance(view->fonts, src[i] == '\t' ? '\t' : ' ', 0, fs);
    return sum;
}

/* The run whose range is closest to `offset`: what a caret gets when it steps
 * into a marker, which has no run of its own. */
static const yamd_box *caret_nearest_run(const yamd_box *box, double ox, double oy, size_t offset,
                                         const yamd_box **best, size_t *distance, double *out_x,
                                         double *out_y, double *out_h) {
    const yamd_box *child;
    double ax, ay;

    if (!box) return NULL;
    ax = ox + box->x;
    ay = oy + box->y;
    if (box->type == YAMD_BOX_RUN && box->src_end > box->src_start) {
        size_t d = 0;
        if (offset < box->src_start) d = box->src_start - offset;
        else if (offset > box->src_end) d = offset - box->src_end;
        if (!*best || d < *distance) {
            *best = box;
            *distance = d;
            *out_x = ax;
            *out_y = ay;
            *out_h = box->h;
        }
        return NULL;
    }
    for (child = box->first_child; child; child = child->next)
        caret_nearest_run(child, ax, ay, offset, best, distance, out_x, out_y, out_h);
    return NULL;
}

/* ---- Blank lines after the last block ------------------------------------
 *
 * Enter at the end of a heading or a paragraph writes a blank line after it
 * ("# Title\n\n"), and the block parser makes no block for blank lines. The
 * caret after that Enter is at the document's end, on a line no box owns:
 * without a place for it the view drew it at the end of the last block's
 * line, so pressing Enter looked like it did nothing and the next keystroke
 * made a paragraph appear out of nowhere. The helpers below give the trailing
 * blank lines a virtual line each, directly below the last block, with the
 * body metrics a real paragraph would lay out with. */
typedef struct doc_view_tail {
    size_t start;     /* the last block's end: first byte of the blank region */
    int lines;        /* how many blank lines follow the block */
    double top;       /* the top of the first of them */
    double line_h;    /* one line box (font_size * line_height) */
    double content_h; /* ascent + descent: the caret's height */
    double leading;   /* half the line box minus half the text */
    double height;    /* total reserved below the last block */
} doc_view_tail;

/* Fills `t` and returns 1 when the document ends with blank line(s) after its
 * last block; 0 otherwise (including an empty document, which has no block to
 * hang them below). */
static int doc_view_tail_of(const yamd_doc_view *view, doc_view_tail *t) {
    const char *text;
    const yamd_box *box;
    size_t doc_len, bs = 0, be = 0, i;
    int blocks, lines = 0;
    double fs, lh, gap;
    yamd_font_metrics vertical;

    if (!view || !view->lazy || !view->md || !t) return 0;
    memset(t, 0, sizeof *t);
    blocks = yamd_lazy_block_count(view->lazy);
    if (blocks <= 0) return 0;
    if (!yamd_md_block_at(view->md, blocks - 1, &bs, &be)) return 0;
    (void)bs;
    text = view->doc ? yamd_doc_text(view->doc) : view->source;
    doc_len = view->doc ? view->doc->len : view->source_len;
    if (!text || doc_len <= be) return 0;
    for (i = be; i < doc_len; i++) {
        if (text[i] == '\r') {
            lines++;
            if (i + 1 < doc_len && text[i + 1] == '\n') i++;
        } else if (text[i] == '\n') {
            lines++;
        }
    }
    /* A whitespace-only last line with no break after it is still a line. */
    if (doc_len > be && text[doc_len - 1] != '\n' && text[doc_len - 1] != '\r') lines++;
    if (lines <= 0) return 0;
    box = yamd_lazy_block_box(view->lazy, blocks - 1);
    gap = box && box->margin_bottom > 0.0 ? box->margin_bottom : 12.0;
    fs = view->layout.font_size > 0.0 ? view->layout.font_size : 16.0;
    lh = view->layout.line_height > 0.0 ? view->layout.line_height : 1.6;
    vertical = yamd_font_vertical(view->fonts, fs);
    t->start = be;
    t->lines = lines;
    t->line_h = lh * fs;
    t->content_h = vertical.ascent + vertical.descent;
    t->leading = t->line_h - t->content_h;
    if (t->leading < 0.0) t->leading = 0.0;
    t->top = yamd_lazy_block_top(view->lazy, blocks - 1) +
             yamd_lazy_block_height(view->lazy, blocks - 1) + gap;
    t->height = gap + (double)lines * t->line_h;
    return 1;
}

/* Which virtual line an offset in the trailing region sits on: the first
 * blank line starts at `start`, and the document's end belongs to the last. */
static int doc_view_tail_line(const doc_view_tail *t, size_t offset) {
    size_t k = offset > t->start ? offset - t->start : 0;
    if (k >= (size_t)t->lines) k = (size_t)t->lines - 1;
    return (int)k;
}

/* First and last offsets of virtual line `k` (k in [0, lines)). */
static size_t doc_view_tail_line_start(const doc_view_tail *t, int k) {
    return t->start + (size_t)k;
}
static size_t doc_view_tail_line_end(const doc_view_tail *t, int k, size_t doc_len) {
    if (k >= t->lines - 1) return doc_len;
    return t->start + (size_t)k + 1;
}

/* Keeps the index's reserved tail in step with the document: the blank lines
 * have no block of their own, so their height is told to the index here. */
static void doc_view_sync_tail(yamd_doc_view *view) {
    doc_view_tail tail;
    double h = 0.0;
    if (!view || !view->lazy) return;
    if (doc_view_tail_of(view, &tail)) h = tail.height;
    yamd_lazy_set_tail(view->lazy, h);
}

static int doc_view_table_cell_caret(const yamd_doc_view *view, int index, size_t offset,
                                     double *x, double *y, double *h);

int yamd_doc_view_caret(const yamd_doc_view *view, size_t offset, double *x, double *y, double *h) {
    int index;
    const yamd_box *box, *run;
    const yamd_box *best = NULL;
    size_t distance = 0;
    double rx = 0.0, ry = 0.0, rh = 0.0;
    double advance, size;
    size_t prefix, len, at;
    const char *src;
    size_t src_len;

    if (!view || !view->lazy || !view->md) return -1;
    src = view->doc ? yamd_doc_text(view->doc) : view->source;
    src_len = view->doc ? view->doc->len : view->source_len;
    if (!src) src_len = 0;
    index = yamd_doc_view_block_at(view, offset);
    if (index < 0) {
        /* An empty document has no block box to measure against, but the
         * caret still belongs at the start of its first line: a new file has
         * to show a blinking caret before the first character is typed. */
        yamd_font_metrics vertical;
        double fs, lh, content_h, leading, line_px;
        int line = 0;
        const char *etext = view->doc ? yamd_doc_text(view->doc) : view->source;
        size_t elen = view->doc ? view->doc->len : view->source_len, ei;
        if (yamd_md_block_count(view->md) != 0) return -1;
        fs = view->layout.font_size > 0.0 ? view->layout.font_size : 16.0;
        lh = view->layout.line_height > 0.0 ? view->layout.line_height : 1.6;
        vertical = yamd_font_vertical(view->fonts, fs);
        content_h = vertical.ascent + vertical.descent;
        line_px = lh * fs;
        leading = line_px - content_h;
        if (leading < 0.0) leading = 0.0;
        /* A form feed of Enter on a new document leaves only newlines: each one
         * is another empty line the caret can have moved down to. */
        if (etext) {
            size_t upto = offset < elen ? offset : elen;
            for (ei = 0; ei < upto; ei++) {
                if (etext[ei] == '\r') {
                    line++;
                    if (ei + 1 < upto && etext[ei + 1] == '\n') ei++;
                } else if (etext[ei] == '\n') {
                    line++;
                }
            }
        }
        if (x)
            *x = doc_view_col_left(view) +
                 doc_view_line_space_advance(view, etext, elen, offset, fs);
        if (y) *y = (double)line * line_px + leading * 0.5;
        if (h) *h = content_h;
        return 0;
    }
    box = yamd_lazy_block_box(view->lazy, index);
    /* No box: the block is a number, not a measurement, and where its text sits
     * inside it is not known yet. The caller scrolls it into view first. */
    if (!box) return 1;
    {
        doc_view_tail tail;
        if (index == yamd_lazy_block_count(view->lazy) - 1 && doc_view_tail_of(view, &tail) &&
            offset >= tail.start) {
            /* A blank line after the last block: Enter at the end of a heading or
             * paragraph put the caret here, on a line the parser made no block
             * for. Draw it below the block, where typing will put the new
             * paragraph. */
            int k = doc_view_tail_line(&tail, offset);
            const char *etext = view->doc ? yamd_doc_text(view->doc) : view->source;
            size_t elen = view->doc ? view->doc->len : view->source_len;
            double fs = view->layout.font_size > 0.0 ? view->layout.font_size : 16.0;
            if (x)
                *x = doc_view_col_left(view) +
                     doc_view_line_space_advance(view, etext, elen, offset, fs);
            if (y) *y = tail.top + (double)k * tail.line_h + tail.leading * 0.5;
            if (h) *h = tail.content_h;
            return 0;
        }
    }
    {
        size_t doc_len = view->doc ? view->doc->len : view->source_len;
        int blocks = yamd_lazy_block_count(view->lazy);
        if (box->role == YAMD_BOX_ROLE_CODE && index == blocks - 1 && doc_len > 0 &&
            offset >= doc_len) {
            /* The caret after a trailing code card is a paragraph waiting to
             * exist below it: drawing it inside the last code row would look
             * like the caret never left the block (and clicking the blank area
             * under the card puts it exactly here). */
            yamd_font_metrics vertical;
            double fs, lh, content_h, leading, gap;
            fs = view->layout.font_size > 0.0 ? view->layout.font_size : 16.0;
            lh = view->layout.line_height > 0.0 ? view->layout.line_height : 1.6;
            vertical = yamd_font_vertical(view->fonts, fs);
            content_h = vertical.ascent + vertical.descent;
            leading = lh * fs - content_h;
            if (leading < 0.0) leading = 0.0;
            gap = box->margin_bottom > 0.0 ? box->margin_bottom : 12.0;
            if (x) *x = doc_view_col_left(view);
            if (y)
                *y = yamd_lazy_block_top(view->lazy, index) +
                     yamd_lazy_block_height(view->lazy, index) + gap + leading * 0.5;
            if (h) *h = content_h;
            return 0;
        }
    }
    if (doc_view_table_cell_caret(view, index, offset, x, y, h)) return 0;
    run = caret_find_run(box, 0.0, 0.0, offset, &rx, &ry, &rh);
    if (!run) {
        caret_nearest_run(box, 0.0, 0.0, offset, &best, &distance, &rx, &ry, &rh);
        run = best;
    }
    if (!run) {
        /* An empty block (no runs at all): its first line is still where the
         * caret goes, with the same leading the layout would give a run. */
        yamd_font_metrics vertical;
        double fs, lh, content_h, leading;
        fs = view->layout.font_size > 0.0 ? view->layout.font_size : 16.0;
        lh = view->layout.line_height > 0.0 ? view->layout.line_height : 1.6;
        vertical = yamd_font_vertical(view->fonts, fs);
        content_h = vertical.ascent + vertical.descent;
        leading = lh * fs - content_h;
        if (leading < 0.0) leading = 0.0;
        if (x)
            *x = doc_view_col_left(view) +
                 doc_view_line_space_advance(view, src, src_len, offset, fs);
        if (y) *y = yamd_lazy_block_top(view->lazy, index) + leading * 0.5;
        if (h) *h = content_h;
        return 0;
    }

    len = run->text ? strlen(run->text) : 0;
    prefix = offset > run->src_start ? offset - run->src_start : 0;
    if (prefix > len) prefix = len;
    /* The cut has to land on a character boundary: half a UTF-8 sequence is not
     * a width, it is a glyph the font cannot name. */
    at = 0;
    while (at < prefix) {
        size_t next = yamd_grapheme_next(run->text, len, at);
        if (next <= at || next > prefix) break;
        at = next;
    }
    size = run->size > 0.0 ? run->size : run->h;
    (void)size;
    advance = run_advance(view, run, at);
    /* Trailing spaces and tabs hang off the end of a display line (the layout
     * trims them from the run), but the caret after typing them still has to
     * move: otherwise pressing Space at the end of a line leaves the caret
     * visibly stuck until the next non-space character arrives. Table cell
     * text is trimmed the same way before its padding and pipe, so a table
     * block counts as a line end too. Count only whitespace immediately
     * before that boundary so hidden markers keep their old geometry. */
    if (src && offset > run->src_end && offset <= src_len) {
        int hang = 0;
        if (offset == src_len || src[offset] == '\n' || src[offset] == '\r') {
            hang = 1;
        } else if (src[offset] == ' ' || src[offset] == '\t' || src[offset] == '|') {
            size_t hbs = 0, hbe = 0;
            const yamd_md_node *hnode = yamd_md_block_at(view->md, index, &hbs, &hbe);
            if (hnode && hnode->type == YAMD_MD_TABLE) hang = 1;
        }
        if (hang) {
            size_t k = offset;
            while (k > run->src_end && (src[k - 1] == ' ' || src[k - 1] == '\t')) k--;
            for (; k < offset; k++)
                advance += yamd_font_char_advance(
                    view->fonts, src[k] == '\t' ? '\t' : ' ', run->style, size);
        }
    }
    /* Canvas points from the canvas' left edge: the renderer draws every block
     * at doc_view_col_left(view), so a caret that did not add it would sit in
     * the margin. Y needs no such term - the block's own top is already absolute. */
    if (x) {
        *x = doc_view_col_left(view) + rx + advance;
        if (box && box->role == YAMD_BOX_ROLE_CODE && view->content_width > 0.0) {
            double rim_x = doc_view_col_left(view) + view->content_width - 4.0;
            if (*x > rim_x) *x = rim_x;
        }
    }
    /* Not `top + ry`: a lazy box already carries its document top in `y` (the
     * index writes it there, and the renderer subtracts it back out), so adding
     * the block's top here would move every caret down by the block's own
     * offset - twice the document height at the end of a long one. */
    if (y) *y = ry;
    if (h) *h = rh;
    return 0;
}

/* FR-WYS-024: the inverse of yamd_doc_view_caret along one source line. See
 * the header for the contract; nothing in the view is written here. */
int yamd_doc_view_column_offset(const yamd_doc_view *view, int line_1based, double target_x,
                                size_t *out_offset) {
    const char *src;
    size_t len, start, end, at, best = 0, next;
    double best_d = 0.0;
    int found = 0;
    double ref_y = 0.0, ref_h = 0.0;
    int have_ref = 0;

    if (!view || !out_offset || line_1based < 1) return -1;
    if (!view->lazy || !view->md) return -1;
    src = view->doc ? yamd_doc_text(view->doc) : view->source;
    len = view->doc ? view->doc->len : view->source_len;
    if (!src) len = 0;
    if (view->doc) {
        int count = yamd_doc_line_count(view->doc);
        if (count < 1 || line_1based > count) return 1;
        start = yamd_doc_line_start(view->doc, line_1based);
        end = line_1based < count ? yamd_doc_line_start(view->doc, line_1based + 1) : len;
    } else {
        int cur = 1;
        start = 0;
        end = len;
        {
            size_t i;
            for (i = 0; i < len; i++) {
                if (src[i] == '\n') {
                    if (cur == line_1based) {
                        end = i + 1;
                        break;
                    }
                    cur++;
                    if (cur == line_1based) start = i + 1;
                }
            }
            if (cur < line_1based) return 1;
        }
    }
    if (end > len) end = len;
    if (end > start && src[end - 1] == '\n') end--;
    if (end > start && src[end - 1] == '\r') end--;
    if (start > end) start = end;

    /* The y of the line's last boundary anchors which visual line this is.
     * Marker bytes at the start of a block (a list "- " or a heading "# ")
     * can map to the previous block's end through doc_view_caret; those
     * candidates belong to another line and must not win a nearest-x race
     * on a short line. */
    {
        double rx = 0.0, ry = 0.0, rh = 0.0;
        if (yamd_doc_view_caret(view, end, &rx, &ry, &rh) == 0) {
            ref_y = ry;
            ref_h = rh > 0.0 ? rh : 1.0;
            have_ref = 1;
        }
    }
    at = start;
    for (;;) {
        double cx = 0.0, cy = 0.0, ch = 0.0;
        if (yamd_doc_view_caret(view, at, &cx, &cy, &ch) == 0) {
            double d = fabs(cx - target_x);
            int on_line = !have_ref || (cy >= ref_y - ref_h * 0.6 && cy <= ref_y + ref_h * 1.1);
            if (on_line && (!found || d < best_d)) {
                found = 1;
                best = at;
                best_d = d;
            }
        }
        if (at >= end) break;
        next = yamd_grapheme_next(src, end, at);
        if (next <= at || next > end) next = end;
        at = next;
    }
    if (!found) {
        /* No boundary measured as this line (an empty trailing line whose
         * marker bytes live on the previous block): fall back to the end. */
        *out_offset = end;
        return 0;
    }
    *out_offset = best;
    return 0;
}

/* The run nearest a point, and how far away it was. The vertical distance is
 * measured to the *line* the run sits on, not to the run's own box: a click in
 * the leading above a line still means that line, and a run on the next line is
 * a clear loser. */
typedef struct hit_best {
    const yamd_box *run;
    double ax;
    double distance;
    int found;
} hit_best;

static void hit_walk(const yamd_box *box, double ox, double oy, double x, double y, double line_top,
                     double line_h, hit_best *best) {
    const yamd_box *child;
    double ax, ay;

    if (!box) return;
    ax = ox + box->x;
    ay = oy + box->y;
    if (box->type == YAMD_BOX_LINE) {
        line_top = ay;
        line_h = box->h;
    }
    if (box->type == YAMD_BOX_RUN && box->text &&
        (box->src_end > box->src_start || box->text[0] == '\0')) {
        double dx = 0.0, dy = 0.0, d;
        if (x < ax) dx = ax - x;
        else if (x > ax + box->w) dx = x - (ax + box->w);
        if (y < line_top) dy = line_top - y;
        else if (y > line_top + line_h) dy = y - (line_top + line_h);
        /* A line away is worth more than any horizontal miss: without the
         * weight, a click past the end of a short line would land on the long
         * line below it. */
        d = dy * 1000.0 + dx;
        if (!best->found || d < best->distance) {
            best->run = box;
            best->ax = ax;
            best->distance = d;
            best->found = 1;
        }
        return;
    }
    for (child = box->first_child; child; child = child->next)
        hit_walk(child, ax, ay, x, y, line_top, line_h, best);
}

static int checkbox_walk(const yamd_box *box, double ox, double oy, double x, double y,
                         size_t *start) {
    const yamd_box *child;
    double ax, ay;

    if (!box) return 0;
    ax = ox + box->x;
    ay = oy + box->y;
    if (box->type == YAMD_BOX_CHECKBOX && x >= ax - 2.0 && x <= ax + box->w + 2.0 &&
        y >= ay - 2.0 && y <= ay + box->h + 2.0) {
        *start = box->src_start;
        return 1;
    }
    for (child = box->first_child; child; child = child->next) {
        if (checkbox_walk(child, ax, ay, x, y, start)) return 1;
    }
    return 0;
}

int yamd_doc_view_checkbox_at(const yamd_doc_view *view, double x, double y,
                              size_t *marker_start) {
    int lo = 0, hi = 0, i;
    double local;

    if (!view || !view->lazy || !marker_start) return 0;
    yamd_lazy_visible_range(view->lazy, &lo, &hi);
    if (hi <= lo) {
        lo = 0;
        hi = yamd_lazy_block_count(view->lazy);
    }
    local = x - doc_view_col_left(view);
    for (i = lo; i < hi; i++) {
        const yamd_box *box = yamd_lazy_block_box(view->lazy, i);
        if (box && checkbox_walk(box, 0.0, 0.0, local, y, marker_start)) return 1;
    }
    return 0;
}

static void doc_view_table_cell_hit(yamd_doc_view *view, int index, double x, double y,
                                    size_t start, size_t end, size_t *offset);

int yamd_doc_view_hit(yamd_doc_view *view, double x, double y, size_t *offset) {
    int lo = 0, hi = 0, index = -1, i;
    size_t start = 0, end = 0;
    const yamd_box *box;
    hit_best best;
    double local;

    if (!view || !view->lazy || !offset) return -1;
    memset(&best, 0, sizeof best);

    /* The blocks the reader can see, which is what a click can reach. Their
     * heights are measured (the visible range is laid out), so this is exact
     * geometry - a binary search over estimates would not be. */
    yamd_lazy_visible_range(view->lazy, &lo, &hi);
    if (hi <= lo) {
        lo = 0;
        hi = yamd_lazy_block_count(view->lazy);
    }
    for (i = lo; i < hi; i++) {
        double top = yamd_lazy_block_top(view->lazy, i);
        double h = yamd_lazy_block_height(view->lazy, i);
        double d = 0.0;
        if (y < top) d = top - y;
        else if (y > top + h) d = y - (top + h);
        if (index < 0 || d < best.distance) {
            index = i;
            best.distance = d;
            if (d == 0.0) break;
        }
    }
    if (index < 0) return -1;
    /* The block's own start is what a click that lands nowhere better means. */
    if (yamd_doc_view_block_range(view, index, &start, &end) != 0) return -1;
    *offset = start;
    box = yamd_lazy_block_box(view->lazy, index);
    if (!box) return 0;
    {
        size_t doc_len = view->doc ? view->doc->len : view->source_len;
        doc_view_tail tail;
        double bottom = yamd_lazy_block_top(view->lazy, index) + yamd_lazy_block_height(view->lazy, index);
        if (index == yamd_lazy_block_count(view->lazy) - 1 && doc_view_tail_of(view, &tail) &&
            y >= bottom) {
            /* The blank lines below the last block. A click there lands on the
             * line under the pointer (none of them has a box); the last of them
             * ends at the document's end, which is where Enter leaves the caret. */
            int k = 0;
            if (y > tail.top) k = (int)floor((y - tail.top) / tail.line_h);
            if (k < 0) k = 0;
            if (k >= tail.lines) k = tail.lines - 1;
            *offset = doc_view_tail_line_end(&tail, k, doc_len);
            return 0;
        }
    }
    /* Blank space below a trailing code card is where the next normal
     * paragraph belongs. Without this the nearest block is always the code
     * card, so every click under it snaps the caret back into its last code
     * row and a document that is only a code block never lets the caret out. */
    if (box->role == YAMD_BOX_ROLE_CODE &&
        index == yamd_lazy_block_count(view->lazy) - 1 &&
        y > yamd_lazy_block_top(view->lazy, index) +
                yamd_lazy_block_height(view->lazy, index)) {
        *offset = view->doc ? view->doc->len : view->source_len;
        return 0;
    }

    best.distance = 0.0;
    best.found = 0;
    local = x - doc_view_col_left(view);
    hit_walk(box, 0.0, 0.0, local, y, 0.0, 0.0, &best);
    if (best.found && best.run) {
        /* The character boundary nearest the click, in the run's own text: half
         * a character to the right belongs to the next one, which is the rule
         * every text field uses. */
        const yamd_box *run = best.run;
        size_t len = strlen(run->text);
        size_t at = 0, boundary = 0;
        double prev = 0.0, rel = local - best.ax;
        while (at < len) {
            size_t next = yamd_grapheme_next(run->text, len, at);
            double here;
            if (next <= at) next = at + 1;
            here = run_advance(view, run, next);
            if (rel < (prev + here) / 2.0) break;
            prev = here;
            at = next;
            boundary = next;
        }
        *offset = run->src_start + boundary;
        if (*offset > run->src_end) *offset = run->src_end;
        if (*offset < start) *offset = start;
        if (*offset > end) *offset = end;
    }
    if (!best.found && view->md) {
        const yamd_md_node *vnode = yamd_md_block_at(view->md, index, NULL, NULL);
        if (vnode && (vnode->type == YAMD_MD_MATH_BLOCK ||
                      vnode->type == YAMD_MD_DIAGRAM_BLOCK)) {
            /* A click on a collapsed formula/diagram preview enters its body
             * source, where the expanded source card places the caret. */
            *offset = vnode->content_start;
            if (*offset < start) *offset = start;
            if (*offset > end) *offset = end;
        }
    }
    doc_view_table_cell_hit(view, index, x, y, start, end, offset);
    return 0;
}

static const yamd_md_node *doc_view_find_link(const yamd_md_node *node, size_t offset) {
    const yamd_md_node *child;
    if (!node) return NULL;
    if (node->type == YAMD_MD_LINK && offset >= node->start && offset <= node->end)
        return node;
    for (child = node->first_child; child; child = child->next) {
        const yamd_md_node *found = doc_view_find_link(child, offset);
        if (found) return found;
    }
    return NULL;
}

int yamd_doc_view_link_at(const yamd_doc_view *view, double x, double y, char *out,
                          size_t cap) {
    yamd_doc_view *mutable_view = (yamd_doc_view *)view;
    yamd_md_node *block;
    const yamd_md_node *link;
    size_t offset = 0, start = 0, end = 0;
    int index;

    if (!view || !view->md || !out || cap == 0) return 0;
    if (yamd_doc_view_hit(mutable_view, x, y, &offset) != 0) return 0;
    index = yamd_doc_view_block_at(mutable_view, offset);
    if (index < 0) return 0;
    block = yamd_md_block_at(view->md, index, &start, &end);
    if (!block) return 0;
    (void)yamd_md_ensure_inlines(view->md, block);
    link = doc_view_find_link(block, offset);
    if (!link) return 0;
    if (link->url) snprintf(out, cap, "%s", link->url);
    else out[0] = '\0';
    return 1;
}

/* The top of the line box holding `y`, or the nearest one. Lines carry the
 * leading and the runs inside them do not, so "which line is this" is asked of
 * the line boxes, never of the run the caret happens to sit in. */
static void line_top_at(const yamd_box *box, double ox, double oy, double y, double *best,
                        double *best_d, int *found) {
    const yamd_box *child;
    double ax, ay;

    if (!box) return;
    ax = ox + box->x;
    ay = oy + box->y;
    if (box->type == YAMD_BOX_LINE) {
        double d = 0.0;
        if (y < ay) d = ay - y;
        else if (y > ay + box->h) d = y - (ay + box->h);
        if (!*found || d < *best_d) {
            *best = ay;
            *best_d = d;
            *found = 1;
        }
        return;
    }
    for (child = box->first_child; child; child = child->next)
        line_top_at(child, ax, ay, y, best, best_d, found);
}

/* The next line box in document order past `cur` (`dir` > 0) or before it.
 *
 * A line, not a number of points: blocks carry margins, so "one line height
 * down" from the last line of a paragraph lands in that paragraph's own bottom
 * margin and the move goes nowhere. Walking the line boxes is also what makes a
 * heading one step and a wrapped line one step. */
static void next_line_top(const yamd_box *box, double ox, double oy, double cur, int dir,
                          double *best, int *found) {
    const yamd_box *child;
    double ax, ay;

    if (!box) return;
    ax = ox + box->x;
    ay = oy + box->y;
    if (box->type == YAMD_BOX_LINE) {
        if (dir > 0 ? ay > cur : ay < cur) {
            if (!*found || (dir > 0 ? ay < *best : ay > *best)) {
                *best = ay;
                *found = 1;
            }
        }
        return;
    }
    for (child = box->first_child; child; child = child->next)
        next_line_top(child, ax, ay, cur, dir, best, found);
}

int yamd_doc_view_move_line(yamd_doc_view *view, size_t caret, int dir, size_t *out) {
    int index, first = 0, last = 0, i, found = 0, at_doc_end = 0;
    int has_tail = 0, in_tail = 0, tail_line = 0;
    doc_view_tail tail;
    const yamd_box *box;
    double x = 0.0, y = 0.0, h = 0.0;
    double cur = 0.0, cur_d = 0.0, target = 0.0;
    int have_cur = 0;
    size_t at = caret;
    size_t doc_len;

    if (!view || !view->lazy || !out || dir == 0) return -1;
    index = yamd_doc_view_block_at(view, caret);
    if (index < 0) return -1;
    box = yamd_lazy_block_box(view->lazy, index);
    if (!box) {
        /* Caret sits in a measured block with no layout box (front matter,
         * center-div tag). Step to the nearest laid-out block above or below
         * instead of leaving keyboard movement stuck at the document start. */
        int count = yamd_lazy_block_count(view->lazy), j;
        double gx = view->goal_valid ? view->goal_x : doc_view_col_left(view) + 2.0;
        for (j = index + dir; j >= 0 && j < count; j += dir) {
            const yamd_box *nb = yamd_lazy_block_box(view->lazy, j);
            double top, hy;
            size_t out_at = 0;
            if (!nb) continue;
            top = yamd_lazy_block_top(view->lazy, j);
            hy = dir > 0 ? top + 2.0 : top + nb->h - 2.0;
            if (yamd_doc_view_hit(view, gx, hy, &out_at) == 0) {
                *out = out_at;
                view->goal_caret = out_at;
                view->goal_valid = 1;
                return 0;
            }
        }
        return -1;
    }
    doc_len = view->doc ? view->doc->len : view->source_len;
    has_tail = doc_view_tail_of(view, &tail);
    if (has_tail && index == yamd_lazy_block_count(view->lazy) - 1 && caret >= tail.start) {
        in_tail = 1;
        tail_line = doc_view_tail_line(&tail, caret);
    }
    if (box->role == YAMD_BOX_ROLE_CODE &&
        index == yamd_lazy_block_count(view->lazy) - 1 && doc_len > 0 && caret >= doc_len)
        at_doc_end = 1;
    if (in_tail) at_doc_end = 1;
    if (yamd_doc_view_caret(view, caret, &x, &y, &h) != 0) {
        /* The line has no run - a paragraph that is only a picture. Its block is
         * still a line of the layout to step over, and the column it keeps is
         * the left edge. Without this the caret would stick above every image. */
        y = yamd_lazy_block_top(view->lazy, index);
        x = doc_view_col_left(view);
    }
    if (!view->goal_valid || view->goal_caret != caret) {
        view->goal_x = x;
        view->goal_caret = caret;
        view->goal_valid = 1;
    }
    /* Among the virtual lines below the last block a step is simply the next or
     * the previous one: no box exists for them, so the line walk below cannot
     * see them. Leaving the first line upward falls through to the real lines
     * of the last block; the last line downward is the document's end. */
    if (in_tail && dir < 0 && tail_line > 0) {
        *out = doc_view_tail_line_start(&tail, tail_line - 1);
        view->goal_caret = *out;
        return 0;
    }
    if (in_tail && dir > 0) {
        if (tail_line >= tail.lines - 1) return 1;
        *out = doc_view_tail_line_start(&tail, tail_line + 1);
        view->goal_caret = *out;
        return 0;
    }

    /* Which line the caret is on, then which line is one step from it - across
     * blocks, because the step is a line of the document, not of this block.
     * After a trailing code card the caret sits on the empty paragraph below
     * it, which is not a line box yet; measuring it as the card's last code
     * line would make Up skip that line completely. */
    if (at_doc_end) {
        cur = y;
        have_cur = 1;
    } else {
        line_top_at(box, 0.0, 0.0, y, &cur, &cur_d, &have_cur);
    }
    if (!have_cur) cur = y;
    yamd_lazy_visible_range(view->lazy, &first, &last);
    for (i = first; i < last; i++) {
        const yamd_box *b = yamd_lazy_block_box(view->lazy, i);
        if (!b) continue;
        /* No early break: the nearest line above may be in the last block that
         * has one, and stopping at the first would jump to the top of the
         * screen - which is exactly the "up goes to the first line" symptom. */
        next_line_top(b, 0.0, 0.0, cur, dir, &target, &found);
    }
    if (!found) {
        /* Down from the last line of the document steps onto the blank line(s)
         * after the last block, the same place Enter leaves the caret and a
         * click under the block lands. */
        if (dir > 0 && index == yamd_lazy_block_count(view->lazy) - 1) {
            if (has_tail && !in_tail) {
                *out = doc_len;
                view->goal_caret = doc_len;
                return 0;
            }
            if (box->role == YAMD_BOX_ROLE_CODE && doc_len > caret) {
                *out = doc_len;
                view->goal_caret = doc_len;
                return 0;
            }
        }
        return 1; /* an end of the document: there is no line that way */
    }
    if (yamd_doc_view_hit(view, view->goal_x, target + 0.5, &at) != 0) return -1;
    /* The next line box exists, so `hit` lands in it: the offsets it can answer
     * with are that line's, and the one it came from is on another line. An
     * offset that did not move means the line has nothing to stand on - a
     * paragraph of nothing but a picture - and then the caret stays. */
    if (at == caret) return 1;
    *out = at;
    view->goal_caret = at;
    return 0;
}

/* The smallest run start greater than `offset`, or the largest run end smaller
 * than it - across every block in the visible range, because a step from the
 * last run of one block goes to the first run of the next. */
static void step_walk(const yamd_box *box, size_t offset, int dir, size_t *best, int *found) {
    const yamd_box *child;
    size_t at;

    if (!box) return;
    if (box->type == YAMD_BOX_RUN && box->text && box->src_end > box->src_start) {
        at = dir > 0 ? box->src_start : box->src_end;
        if (dir > 0 ? at > offset : at < offset) {
            if (!*found || (dir > 0 ? at < *best : at > *best)) {
                *best = at;
                *found = 1;
            }
        }
    }
    for (child = box->first_child; child; child = child->next)
        step_walk(child, offset, dir, best, found);
}

/* The run whose source range ends exactly at `offset` (the nearest to it in
 * tree order), for stepping left into a run the caret is sitting in front of. */
static const yamd_box *prev_run_ending_at(const yamd_box *box, double ox, double oy, size_t offset) {
    const yamd_box *child;
    double ax, ay;

    if (!box) return NULL;
    ax = ox + box->x;
    ay = oy + box->y;
    if (box->type == YAMD_BOX_RUN && box->text && box->src_end == offset &&
        box->src_end > box->src_start)
        return box;
    for (child = box->first_child; child; child = child->next) {
        const yamd_box *hit = prev_run_ending_at(child, ax, ay, offset);
        if (hit) return hit;
    }
    return NULL;
}

int yamd_doc_view_step(yamd_doc_view *view, size_t offset, int dir, size_t *out) {
    int first = 0, last = 0, i, found = 0;
    size_t best = 0;
    int index;
    const yamd_box *box;

    if (!view || !view->lazy || !out || dir == 0) return -1;
    /* Inside a run the step is a character: the run's text is the decoding of
     * its bytes, so one grapheme in is one grapheme's worth of source. */
    index = yamd_doc_view_block_at(view, offset);
    if (index >= 0) {
        box = yamd_lazy_block_box(view->lazy, index);
        if (box) {
            double rx = 0.0, ry = 0.0, rh = 0.0;
            const yamd_box *run = caret_find_run(box, 0.0, 0.0, offset, &rx, &ry, &rh);
            if (run) {
                size_t len = strlen(run->text);
                size_t at = offset > run->src_start ? offset - run->src_start : 0;
                if (at < len) {
                    size_t next = dir > 0 ? yamd_grapheme_next(run->text, len, at)
                                          : yamd_grapheme_prev(run->text, len, at);
                    if (dir > 0 ? next > at : next < at) {
                        *out = run->src_start + next;
                        if (*out > run->src_end) *out = run->src_end;
                        return 0;
                    }
                }
            }
        }
    }
    /* Left from the start of a run: if the run before it ends exactly here (a
     * shown marker, `**` before the word), the previous position is the last
     * character of that run - not the run before it. Without this, a caret in
     * front of a shown marker's text would skip the marker instead of stepping
     * into it, and the marker could be seen but never reached. */
    if (dir < 0) {
        yamd_lazy_visible_range(view->lazy, &first, &last);
        for (i = first; i < last; i++) {
            const yamd_box *b = yamd_lazy_block_box(view->lazy, i);
            const yamd_box *run;
            if (!b) continue;
            run = prev_run_ending_at(b, 0.0, 0.0, offset);
            if (run) {
                size_t len = run->text ? strlen(run->text) : 0;
                if (len > 0) {
                    size_t prev = yamd_grapheme_prev(run->text, len, len);
                    *out = run->src_start + prev;
                    return 0;
                }
            }
        }
    }
    /* Otherwise the step is the next run's edge: this is what skips the markers
     * the reader cannot see. */
    yamd_lazy_visible_range(view->lazy, &first, &last);
    for (i = first; i < last; i++) {
        const yamd_box *b = yamd_lazy_block_box(view->lazy, i);
        if (b) step_walk(b, offset, dir, &best, &found);
    }
    if (!found) return 1;
    *out = best;
    return 0;
}

/* HOME and END: the ends of the display line the caret is on. The line is the
 * one its box is in - the same line box the vertical moves enumerate - and its
 * ends are found by the click's own arithmetic: the left edge is the leftmost
 * place a caret can sit on that line, and a point far past the right edge is the
 * rightmost. That is what keeps both ends past the markers the rendered state
 * hides, instead of one press per `**`. */
int yamd_doc_view_move_to(yamd_doc_view *view, size_t caret, int to_end, size_t *out) {
    int index, found = 0;
    const yamd_box *box;
    double x = 0.0, y = 0.0, h = 0.0, cur = 0.0, d = 0.0;
    size_t at = caret;

    if (!view || !view->lazy || !out) return -1;
    index = yamd_doc_view_block_at(view, caret);
    if (index < 0) return -1;
    box = yamd_lazy_block_box(view->lazy, index);
    if (!box) return -1;
    {
        doc_view_tail tail;
        if (index == yamd_lazy_block_count(view->lazy) - 1 && doc_view_tail_of(view, &tail) &&
            caret >= tail.start) {
            /* On a trailing blank line there is nothing to go to an end of: the
             * line has no text, and the line box the walk below would find is the
             * last block's own line - which would pull the caret back up into
             * the heading that Enter just left. */
            view->goal_valid = 0;
            return 1;
        }
    }
    if (yamd_doc_view_caret(view, caret, &x, &y, &h) != 0) {
        /* A line with no run of its own - a paragraph that is only a picture.
         * Its block top is where that line is, the same fallback the vertical
         * move uses. */
        y = yamd_lazy_block_top(view->lazy, index);
    }
    line_top_at(box, 0.0, 0.0, y, &cur, &d, &found);
    if (!found) cur = y;
    if (yamd_doc_view_hit(view, to_end ? 1.0e9 : doc_view_col_left(view), cur + 0.5, &at) != 0) return -1;
    /* The column belongs to the key that was pressed, not to the vertical move
     * before it. */
    view->goal_valid = 0;
    if (at == caret) return 1;
    *out = at;
    return 0;
}

/* A page down (`dir` > 0) or up is one screenful of display lines less one, so
 * the top line of the old view is still on screen. It is the vertical move
 * repeated, not a second way of counting lines: a heading, a wrapped line and a
 * table row are each one step, and the column is kept between them. */
int yamd_doc_view_page(yamd_doc_view *view, size_t caret, int dir, size_t *out) {
    int lines, i, moved = 0;
    double step, height;
    size_t at = caret;

    if (!view || !view->lazy || !out || dir == 0) return -1;
    step = (double)view->layout.font_size * (double)view->layout.line_height;
    if (!(step > 0.0)) step = 1.0;
    height = view->height > 0.0 ? view->height : 0.0;
    lines = (int)floor(height / step) - 1;
    if (lines < 1) lines = 1;
    for (i = 0; i < lines; i++) {
        size_t before = at;
        if (yamd_doc_view_move_line(view, at, dir, &at) != 0) break;
        if (at == before) break;
        moved = 1;
    }
    if (!moved) return 1;
    *out = at;
    return 0;
}

/* The rendered view's half of `yamd_editor_reveal`: the follow usually runs
 * only when the caret changed, and this forgets that it already ran for the
 * caret, so the next paint brings it back into the viewport. */
/* The cells of a table read from its source, in document order. A cell's box
 * carries no source range and an empty cell has no run to borrow one from, so
 * the cells come from the bytes: the segments between pipes of every line
 * except the delimiter row (line two), which GFM gives no cells. Each cell
 * keeps the raw segment (where the caret can sit) and the trimmed content (the
 * first visible character, where Tab lands). */
#define TABLE_MAX_CELLS 256
typedef struct table_cells {
    size_t seg_start[TABLE_MAX_CELLS];
    size_t seg_end[TABLE_MAX_CELLS];
    size_t content_start[TABLE_MAX_CELLS];
    size_t content_end[TABLE_MAX_CELLS];
    int count;
} table_cells;

static void table_add_cell(table_cells *cells, const char *text, size_t a, size_t b) {
    size_t cs = a, ce = b;
    if (cells->count >= TABLE_MAX_CELLS) return;
    while (cs < ce && (text[cs] == ' ' || text[cs] == '\t')) cs++;
    while (ce > cs && (text[ce - 1] == ' ' || text[ce - 1] == '\t')) ce--;
    cells->seg_start[cells->count] = a;
    cells->seg_end[cells->count] = b;
    cells->content_start[cells->count] = cs;
    cells->content_end[cells->count] = ce;
    cells->count++;
}

static void table_source_cells(const char *text, size_t len, size_t start, size_t end,
                               table_cells *cells) {
    size_t pos = start;
    int line = 0;

    while (pos < end && pos < len) {
        size_t line_end = pos, p;
        while (line_end < end && line_end < len && text[line_end] != '\n' &&
               text[line_end] != '\r')
            line_end++;
        if (line != 1) {
            p = pos;
            if (p < line_end && text[p] == '|') p++;
            {
                size_t seg = p;
                for (; p <= line_end; p++) {
                    if (p < line_end && text[p] == '\\' && p + 1 < line_end) {
                        p++;
                        continue;
                    }
                    if (p == line_end || text[p] == '|') {
                        if (!(p == line_end && seg == p)) table_add_cell(cells, text, seg, p);
                        seg = p + 1;
                    }
                }
            }
        }
        line++;
        pos = line_end;
        while (pos < end && pos < len && (text[pos] == '\n' || text[pos] == '\r')) pos++;
    }
}

/* Where a caret may sit in cell `i` when the cell has no visible text: after
 * the leading pad inside a whitespace-only cell, or directly between two
 * adjacent pipes. Clamping to the segment keeps `||` from stepping past its
 * closing pipe. */
static size_t table_cell_typing_offset(const table_cells *cells, int i, int forward) {
    size_t a = cells->seg_start[i], b = cells->seg_end[i];
    if (forward) {
        if (cells->content_start[i] < b) return cells->content_start[i];
        return b > a ? a + 1 : a;
    }
    if (cells->content_end[i] > a) return cells->content_end[i];
    return b > a ? a + 1 : a;
}

/* An empty (or whitespace-only) table cell lays out a line with no runs, so
 * the run-based caret walk has nothing to anchor to inside it and falls back
 * to a run in the neighbouring cell. Draw the caret at the cell's own line
 * origin instead, using the same row/cell offsets the renderer accumulates. */
static int doc_view_table_cell_caret(const yamd_doc_view *view, int index, size_t offset,
                                     double *x, double *y, double *h) {
    const yamd_md_node *node;
    const char *text;
    size_t doc_len, bs = 0, be = 0;
    int ci, row, col, r, c;
    const yamd_box *box, *rb, *cell_box, *content, *line;
    table_cells cells;
    yamd_font_metrics vertical;
    double fs, top;

    if (!view || !view->lazy || !view->md) return 0;
    node = yamd_md_block_at(view->md, index, &bs, &be);
    if (!node || node->type != YAMD_MD_TABLE || node->columns <= 0) return 0;
    text = view->doc ? yamd_doc_text(view->doc) : view->source;
    doc_len = view->doc ? view->doc->len : view->source_len;
    if (!text) return 0;
    memset(&cells, 0, sizeof cells);
    table_source_cells(text, doc_len, bs, be, &cells);
    for (ci = 0; ci < cells.count; ci++)
        if (offset >= cells.seg_start[ci] && offset <= cells.seg_end[ci]) break;
    if (ci >= cells.count) return 0;
    if (cells.content_start[ci] < cells.content_end[ci]) return 0;
    row = ci / node->columns;
    col = ci % node->columns;
    box = yamd_lazy_block_box(view->lazy, index);
    if (!box || box->role != YAMD_BOX_ROLE_TABLE) return 0;
    for (rb = box->first_child, r = 0; rb && r < row; rb = rb->next, r++) {
    }
    if (!rb) return 0;
    for (cell_box = rb->first_child, c = 0; cell_box && c < col; cell_box = cell_box->next, c++) {
    }
    if (!cell_box) return 0;
    content = cell_box->first_child;
    line = content ? content->first_child : NULL;
    fs = view->layout.font_size > 0.0 ? view->layout.font_size : 16.0;
    vertical = yamd_font_vertical(view->fonts, fs);
    top = yamd_lazy_block_top(view->lazy, index) + rb->y + cell_box->y +
          (content ? content->y : 0.0);
    if (x) {
        size_t base = cells.seg_start[ci], end = cells.seg_end[ci], k;
        double hang = 0.0;
        /* A two-space empty cell has one pad on each side; the caret starts
         * after the leading pad. In a tight/single-space cell the first space
         * is the content the caret just typed, so it advances from the pipe. */
        if (end > base + 1) base++;
        for (k = base; k < offset && k < end; k++)
            if (text[k] == ' ' || text[k] == '\t')
                hang += yamd_font_char_advance(view->fonts, text[k] == '\t' ? '\t' : ' ', 0, fs);
        *x = doc_view_col_left(view) + box->x + rb->x + cell_box->x + (content ? content->x : 0.0) +
             (line ? line->x : 0.0) + hang;
    }
    if (y) {
        double rel = line ? line->y + line->baseline - vertical.ascent : 0.0;
        *y = top + rel;
    }
    if (h) *h = vertical.ascent + vertical.descent;
    return 1;
}

/* The caret a click inside a table cell means. A cell with text has run boxes
 * and the nearest-run walk already lands inside it; an empty cell has none (its
 * line box is zero wide), so that walk finds the nearest run in the row - the
 * cell beside it - and the reader could never click an empty cell to type in
 * it. The table hit test names the row and column, table_source_cells names
 * the bytes between that cell's pipes, and an offset outside those bytes is
 * pulled back to the cell's first typing position (the same spot Tab lands
 * on). */
static void doc_view_table_cell_hit(yamd_doc_view *view, int index, double x, double y,
                                    size_t start, size_t end, size_t *offset) {
    const yamd_md_node *node;
    const char *text;
    size_t doc_len, bs = 0, be = 0;
    int tindex = -1, row = -1, col = -1, ci;
    table_cells cells;

    if (!view || !view->md || !offset) return;
    if (!yamd_doc_view_table_hit(view, x, y, &tindex, &row, &col, NULL, NULL, NULL, NULL)) return;
    if (tindex != index) return;
    node = yamd_md_block_at(view->md, index, &bs, &be);
    if (!node || node->type != YAMD_MD_TABLE || node->columns <= 0) return;
    text = view->doc ? yamd_doc_text(view->doc) : view->source;
    doc_len = view->doc ? view->doc->len : view->source_len;
    if (!text) return;
    memset(&cells, 0, sizeof cells);
    table_source_cells(text, doc_len, start, end, &cells);
    ci = row * node->columns + col;
    if (ci < 0 || ci >= cells.count) return;
    if (*offset >= cells.seg_start[ci] && *offset <= cells.seg_end[ci]) return;
    *offset = table_cell_typing_offset(&cells, ci, 1);
    if (*offset > doc_len) *offset = doc_len;
}

/* One step between the cells of the table the caret is in: the start of the
 * next cell's text (`dir` > 0), or the end of the previous one. Returns 0 with
 * *out filled; 2 when there is no such cell (Tab's "add a row" is the caller's
 * to do, because it edits the document); 1 when the caret is not in a table. */
int yamd_doc_view_table_next_cell(yamd_doc_view *view, const struct yamd_doc *doc, size_t caret,
                                  int dir, size_t *out) {
    int index, i, here = -1;
    size_t bs = 0, be = 0;
    const char *text;
    table_cells cells;

    if (!view || !doc || !view->md || !out || dir == 0) return -1;
    index = yamd_doc_view_block_at(view, caret);
    if (index < 0) return 1;
    /* The block's node, not its box: the box belongs to the lazy index, which
     * is rebuilt on the next paint after an edit - and the Tab that just added
     * a row runs before that paint. */
    {
        const yamd_md_node *node = yamd_md_block_at(view->md, index, &bs, &be);
        if (!node || node->type != YAMD_MD_TABLE) return 1;
    }
    /* The view's own `source` is NULL on the shell's path (it does not keep a
     * second copy of a 10 MB document): the bytes come from the document. */
    text = yamd_doc_text(doc);
    if (!text) return 1;
    memset(&cells, 0, sizeof cells);
    table_source_cells(text, doc->len, bs, be, &cells);
    for (i = 0; i < cells.count; i++)
        if (caret >= cells.seg_start[i] && caret <= cells.seg_end[i]) here = i;
    if (here < 0) return 1;
    i = here + dir;
    if (i < 0 || i >= cells.count) return 2;
    if (dir > 0)
        *out = table_cell_typing_offset(&cells, i, 1);
    else
        *out = table_cell_typing_offset(&cells, i, 0);
    if (*out > doc->len) *out = doc->len;
    view->goal_valid = 0;
    return 0;
}

typedef struct doc_view_image_probe {
    double x, doc_y;       /* query point for hit testing */
    double left, top, w, h; /* found rect in canvas-local viewport points */
    size_t src_start, src_end;
    int hit;
    int have_range;
} doc_view_image_probe;

/* Walks one box subtree accumulating the renderer's child offsets: the top
 * block's effective origin is (doc_view_col_left(view), block top) and each child adds
 * its own x/y, exactly what core/render.c does. */
static void doc_view_image_walk(const yamd_doc_view *view, const yamd_box *box, double ax,
                                double ay, doc_view_image_probe *p) {
    const yamd_box *child;
    if (!box || p->hit) return;
    if (box->type == YAMD_BOX_IMAGE) {
        if (p->have_range) {
            if (box->src_start == p->src_start && box->src_end == p->src_end) {
                p->left = ax;
                p->top = ay - view->scroll_y;
                p->w = box->w;
                p->h = box->h;
                p->hit = 1;
                return;
            }
        } else if (p->x >= ax && p->x <= ax + box->w && p->doc_y >= ay &&
                   p->doc_y <= ay + box->h) {
            p->left = ax;
            p->top = ay - view->scroll_y;
            p->w = box->w;
            p->h = box->h;
            p->src_start = box->src_start;
            p->src_end = box->src_end;
            p->hit = 1;
            return;
        }
    }
    for (child = box->first_child; child; child = child->next)
        doc_view_image_walk(view, child, ax + child->x, ay + child->y, p);
}

static int doc_view_image_find(const yamd_doc_view *view, int by_point, double x, double doc_y,
                               size_t src_start, size_t src_end, doc_view_image_probe *out) {
    int lo = 0, hi = 0, i;
    doc_view_image_probe p;
    memset(&p, 0, sizeof p);
    p.x = x;
    p.doc_y = doc_y;
    p.src_start = src_start;
    p.src_end = src_end;
    p.have_range = !by_point;
    if (!view || !view->lazy) return 0;
    yamd_lazy_visible_range(view->lazy, &lo, &hi);
    if (hi <= lo) {
        lo = 0;
        hi = yamd_lazy_block_count(view->lazy);
    }
    for (i = lo; i < hi && !p.hit; i++) {
        const yamd_box *box = yamd_lazy_block_box(view->lazy, i);
        double top;
        if (!box) continue;
        top = yamd_lazy_block_top(view->lazy, i);
        doc_view_image_walk(view, box, doc_view_col_left(view), top, &p);
    }
    if (!p.hit) return 0;
    if (out) *out = p;
    return 1;
}

static const yamd_box *doc_view_diagram_canvas_rel(const yamd_box *b, double *dx, double *dy) {
    const yamd_box *c;
    if (!b) return NULL;
    for (c = b->first_child; c; c = c->next) {
        double ox = *dx + c->x, oy = *dy + c->y;
        if (c->type == YAMD_BOX_CANVAS) {
            *dx = ox;
            *dy = oy;
            return c;
        }
        {
            double cx = ox, cy = oy;
            const yamd_box *hit = doc_view_diagram_canvas_rel(c, &cx, &cy);
            if (hit) {
                *dx = cx;
                *dy = cy;
                return hit;
            }
        }
    }
    return NULL;
}

int yamd_doc_view_diagram_previews(const yamd_doc_view *view,
                                   yamd_doc_view_diagram_preview *out, int max_out) {
    int lo = 0, hi = 0, i, n = 0;
    if (!view || !view->lazy || !view->md || !out || max_out <= 0) return 0;
    yamd_lazy_visible_range(view->lazy, &lo, &hi);
    if (hi <= lo) {
        lo = 0;
        hi = yamd_lazy_block_count(view->lazy);
    }
    for (i = lo; i < hi && n < max_out; i++) {
        size_t bs = 0, be = 0;
        const yamd_md_node *vnode = yamd_md_block_at(view->md, i, &bs, &be);
        const yamd_box *box, *canvas;
        double dx = 0.0, dy = 0.0;
        if (!vnode || vnode->type != YAMD_MD_DIAGRAM_BLOCK) continue;
        box = yamd_lazy_block_box(view->lazy, i);
        if (!box) continue;
        dx = box->x;
        canvas = doc_view_diagram_canvas_rel(box, &dx, &dy);
        if (!canvas || canvas->w <= 0.0 || canvas->h <= 0.0) continue;
        out[n].index = i;
        out[n].src_start = bs;
        out[n].src_end = be;
        out[n].left = doc_view_col_left(view) + box->x;
        out[n].top = yamd_lazy_block_top(view->lazy, i) + dy;
        out[n].width = box->w;
        out[n].height = canvas->h;
        n++;
    }
    return n;
}

const yamd_box *yamd_doc_view_diagram_canvas_box(const yamd_doc_view *view, int index) {
    const yamd_box *box;
    double dx = 0.0, dy = 0.0;
    if (!view || !view->lazy || index < 0) return NULL;
    box = yamd_lazy_block_box(view->lazy, index);
    if (!box) return NULL;
    dx = box->x;
    dy = box->y;
    return doc_view_diagram_canvas_rel(box, &dx, &dy);
}

int yamd_doc_view_diagram_is_sequence(const yamd_doc_view *view, int index) {
    const yamd_box *canvas = yamd_doc_view_diagram_canvas_box(view, index), *c;
    if (!canvas) return 0;
    for (c = canvas->first_child; c; c = c->next) {
        if (c->type == YAMD_BOX_DIAGRAM_ACTOR || c->type == YAMD_BOX_DIAGRAM_MESSAGE)
            return 1;
    }
    return 0;
}

static const yamd_box *doc_view_find_image_box_range(const yamd_box *b, size_t ss, size_t se) {
    const yamd_box *c, *hit;
    if (!b) return NULL;
    if (b->type == YAMD_BOX_IMAGE && b->src_start == ss && b->src_end == se) return b;
    for (c = b->first_child; c; c = c->next) {
        hit = doc_view_find_image_box_range(c, ss, se);
        if (hit) return hit;
    }
    return NULL;
}

int yamd_doc_view_image_native_pixels(const yamd_doc_view *view, size_t src_start,
                                      size_t src_end, const unsigned char **rgba,
                                      int *width, int *height) {
    const yamd_box *img = NULL;
    int i, count;
    if (!view || !view->lazy || !view->images || !rgba || !width || !height) return 0;
    count = yamd_lazy_block_count(view->lazy);
    for (i = 0; i < count && !img; i++) {
        img = doc_view_find_image_box_range(yamd_lazy_block_box(view->lazy, i), src_start,
                                            src_end);
    }
    if (!img || !img->text) return 0;
    return yamd_image_cache_pixels(view->images, img->text, strlen(img->text), rgba, width,
                                   height) == 0;
}

static double doc_view_code_card_width(const yamd_doc_view *view, const yamd_box *box) {
    /* The code card always spans the configured column width; overlong lines
     * are clipped inside the card (or wrapped when code_wrap is enabled) so the
     * card never overflows the body column. */
    if (view && view->content_width > 0.0) return view->content_width;
    return box->w;
}

int yamd_doc_view_code_block_box(const yamd_doc_view *view, int index, double *left,
                                 double *top, double *width, double *height) {
    const yamd_box *box;
    if (!view || !view->lazy || index < 0 || index >= yamd_lazy_block_count(view->lazy))
        return 0;
    box = yamd_lazy_block_box(view->lazy, index);
    if (!box || box->role != YAMD_BOX_ROLE_CODE) return 0;
    if (left) *left = doc_view_col_left(view) + box->x;
    if (top) *top = yamd_lazy_block_top(view->lazy, index);
    if (width) *width = doc_view_code_card_width(view, box);
    if (height) *height = box->h;
    return 1;
}

int yamd_doc_view_code_block_at(const yamd_doc_view *view, double x, double doc_y, int *index,
                                double *left, double *top, double *width, double *height) {
    int lo = 0, hi = 0, i;
    if (!view || !view->lazy) return 0;
    yamd_lazy_visible_range(view->lazy, &lo, &hi);
    if (hi <= lo) {
        lo = 0;
        hi = yamd_lazy_block_count(view->lazy);
    }
    for (i = lo; i < hi; i++) {
        double top_doc = yamd_lazy_block_top(view->lazy, i);
        double h = yamd_lazy_block_height(view->lazy, i);
        const yamd_box *box;
        double x0;
        if (doc_y < top_doc || doc_y > top_doc + h) continue;
        box = yamd_lazy_block_box(view->lazy, i);
        if (!box || box->role != YAMD_BOX_ROLE_CODE) continue;
        x0 = doc_view_col_left(view) + box->x;
        if (x < x0 || x > x0 + doc_view_code_card_width(view, box)) continue;
        if (index) *index = i;
        if (left) *left = x0;
        if (top) *top = top_doc;
        if (width) *width = doc_view_code_card_width(view, box);
        if (height) *height = box->h;
        return 1;
    }
    return 0;
}

int yamd_doc_view_image_at(const yamd_doc_view *view, double x, double doc_y, double *left,
                           double *top, double *width, double *height, size_t *src_start,
                           size_t *src_end) {
    doc_view_image_probe p;
    if (!doc_view_image_find(view, 1, x, doc_y, 0, 0, &p)) return 0;
    if (left) *left = p.left;
    if (top) *top = p.top;
    if (width) *width = p.w;
    if (height) *height = p.h;
    if (src_start) *src_start = p.src_start;
    if (src_end) *src_end = p.src_end;
    return 1;
}

int yamd_doc_view_image_rect(const yamd_doc_view *view, size_t src_start, size_t src_end,
                             double *left, double *top, double *width, double *height) {
    doc_view_image_probe p;
    if (!doc_view_image_find(view, 0, 0.0, 0.0, src_start, src_end, &p)) return 0;
    if (left) *left = p.left;
    if (top) *top = p.top;
    if (width) *width = p.w;
    if (height) *height = p.h;
    return 1;
}

int yamd_doc_view_table_boundary(const yamd_doc_view *view, double x, double doc_y,
                                 double tolerance, int *index, int *column, double *width,
                                 double *boundary_x) {
    int lo = 0, hi = 0, i;

    if (!view || !view->lazy || tolerance < 0.0) return 0;
    yamd_lazy_visible_range(view->lazy, &lo, &hi);
    if (hi <= lo) {
        lo = 0;
        hi = yamd_lazy_block_count(view->lazy);
    }
    for (i = lo; i < hi; i++) {
        double top = yamd_lazy_block_top(view->lazy, i);
        double h = yamd_lazy_block_height(view->lazy, i);
        const yamd_box *box, *row, *cell;
        double best = 0.0, bx = 0.0;
        int c = 0, hit = -1;

        if (doc_y < top || doc_y > top + h) continue;
        box = yamd_lazy_block_box(view->lazy, i);
        if (!box || box->role != YAMD_BOX_ROLE_TABLE) continue;
        row = box->first_child;
        if (!row || !row->first_child) continue;
        for (cell = row->first_child; cell; cell = cell->next, c++) {
            double edge, d;
            if (!cell->next) break; /* the last column's right edge is not a boundary */
            /* cell->x carries its cumulative offset inside the row, so its
             * right edge is the boundary after this column, in canvas points. */
            edge = doc_view_col_left(view) + box->x + row->x + cell->x + cell->w;
            d = fabs(x - edge);
            if (d <= tolerance && (hit < 0 || d < best)) {
                hit = c;
                best = d;
                bx = edge;
            }
        }
        if (hit >= 0) {
            if (index) *index = i;
            if (column) *column = hit;
            if (width) *width = box->w > 0.0 ? box->w : 1.0;
            if (boundary_x) *boundary_x = bx;
            return 1;
        }
    }
    return 0;
}

int yamd_doc_view_table_cell_rect(const yamd_doc_view *view, int index, int row, int col,
                                  double *left, double *top, double *width, double *height) {
    const yamd_box *box, *rb, *cell;
    int i;
    if (!view || !view->lazy || index < 0 || row < 0 || col < 0 ||
        index >= yamd_lazy_block_count(view->lazy))
        return 0;
    box = yamd_lazy_block_box(view->lazy, index);
    if (!box || box->role != YAMD_BOX_ROLE_TABLE) return 0;
    for (rb = box->first_child, i = 0; rb && i < row; rb = rb->next, i++) {
    }
    if (!rb) return 0;
    for (cell = rb->first_child, i = 0; cell && i < col; cell = cell->next, i++) {
    }
    if (!cell) return 0;
    if (left) *left = doc_view_col_left(view) + box->x + rb->x + cell->x;
    if (top) *top = yamd_lazy_block_top(view->lazy, index) + rb->y - view->scroll_y;
    if (width) *width = cell->w;
    if (height) *height = rb->h;
    return 1;
}

int yamd_doc_view_table_rect(const yamd_doc_view *view, int index, double *left, double *top,
                             double *width, double *height) {
    const yamd_box *box;
    if (!view || !view->lazy || index < 0 || index >= yamd_lazy_block_count(view->lazy))
        return 0;
    box = yamd_lazy_block_box(view->lazy, index);
    if (!box || box->role != YAMD_BOX_ROLE_TABLE) return 0;
    if (left) *left = doc_view_col_left(view) + box->x;
    if (top) *top = yamd_lazy_block_top(view->lazy, index) - view->scroll_y;
    if (width) *width = box->w;
    if (height) *height = box->h;
    return 1;
}

int yamd_doc_view_table_hit(const yamd_doc_view *view, double x, double doc_y, int *index,
                            int *row, int *col, double *left, double *top, double *width,
                            double *height) {
    int lo = 0, hi = 0, i;

    if (!view || !view->lazy) return 0;
    yamd_lazy_visible_range(view->lazy, &lo, &hi);
    if (hi <= lo) {
        lo = 0;
        hi = yamd_lazy_block_count(view->lazy);
    }
    for (i = lo; i < hi; i++) {
        double top_doc = yamd_lazy_block_top(view->lazy, i);
        double h = yamd_lazy_block_height(view->lazy, i);
        const yamd_box *box, *rb, *cell;
        double x0, x1, rel;
        int r = 0, c = 0, hit_row = -1, hit_col = -1;

        if (doc_y < top_doc || doc_y > top_doc + h) continue;
        box = yamd_lazy_block_box(view->lazy, i);
        if (!box || box->role != YAMD_BOX_ROLE_TABLE) continue;
        x0 = doc_view_col_left(view) + box->x;
        x1 = x0 + box->w;
        if (x < x0 || x > x1) continue;
        rel = x - x0;
        for (rb = box->first_child; rb; rb = rb->next, r++) {
            if (doc_y < top_doc + rb->y || doc_y > top_doc + rb->y + rb->h) continue;
            hit_row = r;
            for (cell = rb->first_child; cell; cell = cell->next, c++) {
                if (rel >= cell->x && rel <= cell->x + cell->w) {
                    hit_col = c;
                    break;
                }
            }
            if (hit_col < 0) {
                /* In the last pixel past a cell edge: take the last column. */
                hit_col = c > 0 ? c - 1 : 0;
            }
            break;
        }
        if (hit_row < 0) continue;
        if (index) *index = i;
        if (row) *row = hit_row;
        if (col) *col = hit_col;
        if (left) *left = x0;
        if (top) *top = top_doc - view->scroll_y;
        if (width) *width = box->w;
        if (height) *height = box->h;
        return 1;
    }
    return 0;
}

void yamd_doc_view_reveal(yamd_doc_view *view) {
    if (view) view->have_followed = 0;
}

int yamd_doc_view_scroll_to(yamd_doc_view *view, double y) {
    if (!view) return -1;
    view->requested_scroll = y;
    if (view->lazy) {
        if (yamd_lazy_scroll(view->lazy, y) != 0) return -1;
        doc_view_stats(view);
        /* Clamping is the index's answer, not a suggestion: keep the number it
         * settled on, so scrolling up at the top does not bank an offset. */
        view->requested_scroll = view->scroll_y;
    }
    return 0;
}

int yamd_doc_view_scroll_by(yamd_doc_view *view, double dy) {
    if (!view) return -1;
    return yamd_doc_view_scroll_to(view, view->requested_scroll + dy);
}

int yamd_doc_view_scroll_to_offset(yamd_doc_view *view, size_t offset) {
    int index;
    if (!view) return -1;
    index = yamd_doc_view_block_at(view, offset);
    if (index < 0 || !view->lazy) return -1;
    return yamd_doc_view_scroll_to(view, yamd_lazy_block_top(view->lazy, index));
}

/* Brings the caret into the viewport, once per caret movement. Scrolling does
 * not move the caret, so a wheel notch is never undone; moving it does, which is
 * when the reader expects the view to follow. Returns 1 when the offset moved. */
/* How far the view has to move for the caret to be inside it. Returns 1 with
 * *want filled when it is outside, 0 when the caret is where the reader can see
 * it. The caret's own line is what counts: a paragraph of forty wrapped lines is
 * one block, and a reader walking down it needs the view to follow line by line.
 * The block is the fallback for a caret whose box does not exist yet - it is
 * outside the range the index keeps, so the whole block has to come in first. */
static int caret_out_of_view(const yamd_doc_view *view, double *want) {
    double x = 0.0, y = 0.0, h = 0.0, top, height;
    int index;

    if (yamd_doc_view_caret(view, view->caret, &x, &y, &h) == 0) {
        if (y < view->scroll_y) {
            *want = y;
            return 1;
        }
        if (y + h > view->scroll_y + view->height) {
            *want = y + h - view->height;
            return 1;
        }
        return 0;
    }
    index = yamd_doc_view_block_at(view, view->caret);
    if (index < 0) return 0;
    top = yamd_lazy_block_top(view->lazy, index);
    height = yamd_lazy_block_height(view->lazy, index);
    if (top < view->scroll_y) {
        *want = top;
        return 1;
    }
    if (top + height > view->scroll_y + view->height) {
        *want = top + height - view->height;
        return 1;
    }
    return 0;
}

/* Which markers are shown: every MARK atom whose owner's range contains the
 * caret (the layout applies that rule per atom). The view only has to know when
 * the answer changed, because the index caches the boxes of each block. The
 * signature is a hash over the owners that contain the caret in the caret's own
 * block: moving inside one node keeps it, entering or leaving a node changes
 * it. */
/* The same rule as the layout's `lay_mark_is_break`: a seam that is only line
 * breaks is structure, not a marker. */
static int mark_is_break(const char *text, size_t len, const yamd_atom *a) {
    size_t k;
    if (!text) return 0;
    for (k = a->start; k < a->end && k < len; k++)
        if (text[k] != '\n' && text[k] != '\r') return 0;
    return 1;
}

static unsigned long long expand_signature(yamd_doc_view *view, size_t caret) {
    unsigned long long h = 1469598103934665603ull;
    yamd_atoms atoms;
    const char *text = view->doc ? yamd_doc_text(view->doc) : view->source;
    size_t doc_len = view->doc ? view->doc->len : view->source_len;
    yamd_md_node *block;
    int index, i;
    size_t s = 0, e = 0;

    if (!view->md) return 0;
    index = yamd_doc_view_block_at(view, caret);
    if (index < 0) return 0;
    block = yamd_md_block_at(view->md, index, &s, &e);
    if (!block) return 0;
    if (block->type == YAMD_MD_MATH_BLOCK || block->type == YAMD_MD_DIAGRAM_BLOCK) {
        h ^= (unsigned long long)(uintptr_t)block;
        h *= 1099511628211ull;
    }
    (void)yamd_md_ensure_inlines(view->md, block);
    yamd_atoms_init(&atoms);
    if (yamd_model_block(view->md, block, &atoms) == 0) {
        for (i = 0; i < atoms.count; i++) {
            const yamd_atom *a = &atoms.items[i];
            if (a->kind == YAMD_ATOM_MARK && a->text == NULL && a->node &&
                a->node->type != YAMD_MD_LINEBREAK && !mark_is_break(text, doc_len, a) &&
                caret >= a->node->start && caret <= a->node->end) {
                h ^= (unsigned long long)(uintptr_t)a->node;
                h *= 1099511628211ull;
            } else if (a->kind == YAMD_ATOM_WIDGET && a->node &&
                       (a->node->type == YAMD_MD_MATH_INLINE ||
                        a->node->type == YAMD_MD_FOOTNOTE_REF) &&
                       caret >= a->node->start && caret <= a->node->end) {
                h ^= (unsigned long long)(uintptr_t)a->node;
                h *= 1099511628211ull;
            }
        }
        /* <u> and <kbd> pairs expand their tags while the caret is anywhere in
         * the span; mix the matched span's range into the signature. */
        for (i = 0; i < atoms.count; i++) {
            const yamd_atom *a = &atoms.items[i];
            const char *t;
            size_t tl, k = 1;
            int kind = 0, j, depth;
            if (!a->node || a->node->type != YAMD_MD_HTML_INLINE || !a->text) continue;
            t = a->text;
            tl = a->text_len;
            if (tl < 3 || t[0] != '<' || t[1] == '/') continue;
            if ((t[k] == 'u' || t[k] == 'U') &&
                (k + 1 >= tl || t[k + 1] == '>' || t[k + 1] == ' ' || t[k + 1] == '\t'))
                kind = 1;
            else if (k + 3 <= tl && (t[k] | 0x20) == 'k' && (t[k + 1] | 0x20) == 'b' &&
                     (t[k + 2] | 0x20) == 'd' &&
                     (k + 3 >= tl || t[k + 3] == '>' || t[k + 3] == ' ' || t[k + 3] == '\t'))
                kind = 2;
            if (!kind || (tl >= 2 && t[tl - 2] == '/')) continue;
            depth = 1;
            for (j = i + 1; j < atoms.count; j++) {
                const yamd_atom *b = &atoms.items[j];
                const char *bt;
                size_t btl;
                int bkind = 0;
                if (!b->node || b->node->type != YAMD_MD_HTML_INLINE || !b->text) continue;
                bt = b->text;
                btl = b->text_len;
                if (btl < 3 || bt[0] != '<') continue;
                if ((bt[1] == 'u' || bt[1] == 'U') &&
                    (2 >= btl || bt[2] == '>' || bt[2] == ' ' || bt[2] == '\t'))
                    bkind = 1;
                else if (1 + 3 <= btl && (bt[1] | 0x20) == 'k' &&
                         (bt[2] | 0x20) == 'b' && (bt[3] | 0x20) == 'd' &&
                         (4 >= btl || bt[4] == '>' || bt[4] == ' ' || bt[4] == '\t'))
                    bkind = 2;
                if (bkind != kind) continue;
                if (btl >= 2 && bt[1] == '/') {
                    depth--;
                    if (depth == 0) break;
                } else if (!(btl >= 2 && bt[btl - 2] == '/')) {
                    depth++;
                }
            }
            if (j < atoms.count && caret >= a->node->start &&
                caret <= atoms.items[j].end) {
                h ^= (unsigned long long)(uintptr_t)atoms.items[j].node;
                h *= 1099511628211ull;
            }
        }
    }
    yamd_atoms_free(&atoms);
    return h ? h : 1;
}

static int doc_view_follow_caret(yamd_doc_view *view) {
    double want;
    int pass, moved = 0;

    if (!view->follow || !view->lazy) return 0;
    if (!view->have_followed || view->followed_caret != view->caret) {
        view->have_followed = 1;
        view->followed_caret = view->caret;
        /* Two passes, because the index's total height is an estimate until the
         * blocks it scrolls over are measured, and the clamp uses that total. */
        for (pass = 0; pass < 2; pass++) {
            if (!caret_out_of_view(view, &want)) break;
            if (yamd_lazy_scroll(view->lazy, want) != 0) break;
            doc_view_stats(view);
            moved = 1;
        }
    }

    /* Typewriter mode (FR-WYS-005): keep the current line's centre at the
     * middle of the viewport when the caret moves (and after wheel scrolls in
     * strict centre-keeping mode). Default mode lets wheel scrolling stay put
     * while the caret is stationary. */
    if (!view->typewriter) {
        view->tw_active = 0;
        return moved;
    }
    {
        int want_center = !view->tw_active || view->tw_last_caret != view->caret;
        for (pass = 0; pass < 3; pass++) {
            double x = 0.0, y = 0.0, h = 0.0, target;
            if (!want_center && !view->typewriter_strict) break;
            if (yamd_doc_view_caret(view, view->caret, &x, &y, &h) != 0) {
                int bi = yamd_doc_view_block_at(view, view->caret);
                if (bi < 0) break;
                if (yamd_lazy_scroll(view->lazy, yamd_lazy_block_top(view->lazy, bi)) != 0)
                    break;
                doc_view_stats(view);
                view->requested_scroll = view->scroll_y;
                moved = 1;
                continue;
            }
            target = y - view->height * 0.5 + h * 0.5;
            if (!want_center && view->typewriter_strict &&
                target - view->scroll_y < 4.0 && view->scroll_y - target < 4.0) {
                break;
            }
            if (yamd_lazy_scroll(view->lazy, target) != 0) break;
            doc_view_stats(view);
            view->requested_scroll = view->scroll_y;
            moved = 1;
            break;
        }
        view->tw_active = 1;
        view->tw_last_caret = view->caret;
    }
    return moved;
}

void yamd_doc_view_set_spell_checker(yamd_doc_view *view, const struct yamd_spell *spell,
                                     int enabled) {
    if (!view) return;
    if (view->spell != spell || view->spell_enabled != (enabled ? 1 : 0)) {
        view->spell = spell;
        view->spell_enabled = enabled ? 1 : 0;
        view->spell_cache_valid = 0;
    }
}

void yamd_doc_view_refresh_spell(yamd_doc_view *view) {
    if (view) view->spell_cache_valid = 0;
}

static void doc_view_spell_update(yamd_doc_view *view) {
    const char *text;
    size_t len;
    yamd_spell_ranges ranges;
    size_t i;

    if (!view) return;
    if (!view->spell_enabled || !view->spell || !yamd_spell_loaded(view->spell) ||
        !view->md) {
        free(view->spell_spans);
        view->spell_spans = NULL;
        view->spell_count = 0;
        view->spell_cache_valid = 1;
        return;
    }
    if (view->spell_cache_valid && view->spell_cache_checker == view->spell &&
        view->spell_cache_revision == view->source_revision &&
        view->spell_cache_md == view->md)
        return;
    text = view->doc ? yamd_doc_text(view->doc) : view->source;
    len = view->doc ? view->doc->len : view->source_len;
    free(view->spell_spans);
    view->spell_spans = NULL;
    view->spell_count = 0;
    if (text && yamd_spell_check_markdown(view->spell, view->md, text, len, &ranges) &&
        ranges.count > 0) {
        view->spell_spans =
            (yamd_spell_span *)malloc(ranges.count * sizeof *view->spell_spans);
        if (view->spell_spans) {
            for (i = 0; i < ranges.count; i++) {
                view->spell_spans[i].start = ranges.items[i].start;
                view->spell_spans[i].end = ranges.items[i].end;
            }
            view->spell_count = ranges.count;
        }
    }
    yamd_spell_ranges_free(&ranges);
    view->spell_cache_valid = 1;
    view->spell_cache_checker = view->spell;
    view->spell_cache_revision = view->source_revision;
    view->spell_cache_md = view->md;
}

int yamd_doc_view_misspelled_at(const yamd_doc_view *view, double x, double y, char *word,
                                size_t cap, size_t *start, size_t *end) {
    yamd_doc_view *mutable_view = (yamd_doc_view *)view;
    const char *text;
    size_t len, offset = 0, i;

    if (!view || !word || cap == 0) return 0;
    word[0] = '\0';
    if (!view->spell_enabled || !view->spell_count || !view->doc) return 0;
    if (yamd_doc_view_hit(mutable_view, x, y, &offset) != 0) return 0;
    for (i = 0; i < view->spell_count; i++) {
        const yamd_spell_span *sp = &view->spell_spans[i];
        size_t n;
        if (offset < sp->start || offset > sp->end) continue;
        text = yamd_doc_text(view->doc);
        len = view->doc->len;
        if (!text || sp->end > len) return 0;
        n = sp->end - sp->start;
        if (n >= cap) n = cap - 1;
        memcpy(word, text + sp->start, n);
        word[n] = '\0';
        if (start) *start = sp->start;
        if (end) *end = sp->end;
        return 1;
    }
    return 0;
}

/* 64-bit FNV-1a over 8-byte words (~0.5 ms for a 10 MB canvas), used only to
 * find which horizontal bands changed since the last texture upload. */
static uint64_t doc_view_bytes_hash(const unsigned char *p, size_t n) {
    uint64_t h = 14695981039346656037ULL;
    size_t words = n / 8u, i;
    for (i = 0; i < words; i++) {
        uint64_t v;
        memcpy(&v, p + i * 8u, 8);
        h ^= v;
        h *= 1099511628211ULL;
    }
    for (i = words * 8u; i < n; i++) {
        h ^= p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

int yamd_doc_view_paint(yamd_doc_view *view, yamd_ui *ui, float x, float y, float w, float h) {
    yamd_render_options ropts;
    double scale, content;
    int pw, ph, i, first = 0, last = 0;

    if (!view || !ui) return -1;
    if (!(w > 0.0f) || !(h > 0.0f)) return -1;
    doc_view_syntax_poll(view);
    view->frames++;
    view->width = w;
    view->height = h;
    scale = (double)yamd_ui_scale(ui);
    if (!(scale > 0.0)) scale = 1.0;

    /* The expanded state follows the caret when the view is an editing one
     * (an overlay follows the caret): the marker around the caret is shown so
     * it can be edited. A reading view has no caret and shows none. */
    view->layout.expand_show = view->follow ? 1 : 0;
    view->layout.expand_caret = view->caret;
    if (view->have_index && view->lazy)
        yamd_lazy_set_expand(view->lazy, view->caret, view->follow ? 1 : 0);
    if (view->follow) {
        unsigned long long sig = expand_signature(view, view->caret);
        if (sig != view->expand_sig) {
            if (view->have_index && view->lazy) {
                if (view->expand_have_caret) {
                    int oi = yamd_doc_view_block_at(view, view->expand_last_caret);
                    if (oi >= 0) yamd_lazy_invalidate_block(view->lazy, oi);
                }
                {
                    int ni = yamd_doc_view_block_at(view, view->caret);
                    if (ni >= 0) yamd_lazy_invalidate_block(view->lazy, ni);
                }
                view->expand_last_caret = view->caret;
                view->expand_have_caret = 1;
            } else {
                view->expand_last_caret = view->caret;
                view->expand_have_caret = 1;
            }
            view->expand_sig = sig;
        } else if (!view->expand_have_caret) {
            view->expand_last_caret = view->caret;
            view->expand_have_caret = 1;
        }
    }

    /* Body column: up to preferred_width (default 760pt recommended) centered
     * on wide canvases, falling back to full width with 24pt margins on narrow
     * windows so columns and margins never overlap. */
    content = (double)w - 2.0 * DOC_VIEW_PADDING;
    if (view->preferred_width > 0.0 && content > view->preferred_width)
        content = view->preferred_width;
    if (content < DOC_VIEW_MIN_CONTENT) content = DOC_VIEW_MIN_CONTENT;
    view->col_left = ((double)w - content) * 0.5;
    if (view->col_left < DOC_VIEW_PADDING) view->col_left = DOC_VIEW_PADDING;
    if (!view->have_index || content != view->content_width) {
        if (doc_view_build_index(view, content, (double)h) != 0) return -1;
    } else if ((double)h != view->viewport) {
        if (yamd_lazy_set_viewport(view->lazy, (double)h) != 0) return -1;
        view->viewport = (double)h;
    }

    /* Scroll first: the index decides where the reader actually is, and the
     * number it returns is the only one the pixels may use. */
    doc_view_sync_tail(view);
    if (yamd_lazy_scroll(view->lazy, view->requested_scroll) != 0) return -1;
    doc_view_stats(view);
    view->requested_scroll = view->scroll_y;
    /* The first measurement of the last block says how far its margin reaches;
     * the virtual lines below it start after that margin. */
    doc_view_sync_tail(view);
    doc_view_stats(view);
    /* After the scroll the reader asked for, so a jump to the caret wins over a
     * stale offset - and before the visible range is taken, so the blocks the
     * caret needs are the ones that get laid out. */
    if (doc_view_follow_caret(view)) {
        doc_view_stats(view);
        view->requested_scroll = view->scroll_y;
    }
    {
        int vlo = 0, vhi = 0;
        yamd_lazy_visible_range(view->lazy, &vlo, &vhi);
        doc_view_syntax_evict(view, vlo, vhi);
    }

    pw = (int)floor((double)w * scale + 0.5);
    ph = (int)floor((double)h * scale + 0.5);
    if (pw <= 0 || ph <= 0) return -1;
    if (view->canvas.width != pw || view->canvas.height != ph) {
        if (view->image != YAMD_UI_IMAGE_NONE && view->image_ui == ui) {
            yamd_ui_image_destroy(view->image_ui, view->image);
            view->image = YAMD_UI_IMAGE_NONE;
        }
        yamd_canvas_free(&view->canvas);
        if (yamd_canvas_init(&view->canvas, pw, ph) != 0) return -1;
    }
    if (yamd_render_fill_page(&view->theme, &view->canvas) != 0) return -1;

    doc_view_spell_update(view);
    yamd_render_options_init(&ropts);
    ropts.scale = scale;
    ropts.width = content;
    ropts.origin_y = view->scroll_y;
    ropts.viewport = (double)h;
    ropts.sel_start = view->sel_start;
    ropts.sel_end = view->sel_end;
    ropts.spell_spans = view->spell_spans;
    ropts.spell_count = view->spell_count;
    ropts.match_spans = view->match_spans;
    ropts.match_count = view->match_count;
    ropts.image_pixels = yamd_image_cache_pixels;
    ropts.image_ctx = view->images;
    /* Created on the first paint, not in init: a view that is never painted
     * (a window that closed, a test that only reads boxes) pays nothing. */
    if (!view->glyphs) view->glyphs = yamd_glyph_cache_new(0);
    ropts.glyph_cache = view->glyphs;
    /* Only the range that holds boxes: asking every block of a 10 MB document
     * whether it has one is 118,000 calls to paint 39 blocks (TC-LAY-013). */
    yamd_lazy_visible_range(view->lazy, &first, &last);
    view->visited = 0;
    {
        int active_bi = view->focus_mode ? yamd_doc_view_block_at(view, view->caret) : -1;
        for (i = first; i < last; i++) {
            view->visited++;
            const yamd_box *box = yamd_lazy_block_box(view->lazy, i);
            if (!box) continue;
            /* The block's top is in document space and `origin_y` is the scroll
             * offset: render subtracts one from the other, which is the same
             * arithmetic the visibility test uses. */
            ropts.hide_code_header = (i == view->code_chrome_block);
            ropts.text_opacity = (view->focus_mode && i != active_bi) ? 0.22 : 1.0;
        if (yamd_render_block(&view->theme, box, view->col_left, yamd_lazy_block_top(view->lazy, i),
                              view->fonts, &ropts, &view->canvas) != 0) {
                return -1;
            }
        }
    }

    /* The overlay draws into the same pixels the blocks did, before they are
     * handed to the window: an editing view's caret belongs to this scroll
     * offset, not to a second drawing pass that could disagree about it. */
    if (view->overlay) view->overlay(view->overlay_user, &view->canvas, scale, view->scroll_y);

    if (view->image != YAMD_UI_IMAGE_NONE && view->image_ui != ui) {
        /* The old context is gone (or a different one is painting): the handle
         * means nothing here. Dropping it leaks nothing in this process - the
         * context's destruction took its textures with it. */
        view->image = YAMD_UI_IMAGE_NONE;
        view->upload_band_valid = 0;
    }
    if (view->image == YAMD_UI_IMAGE_NONE || view->image_w != pw || view->image_h != ph) {
        int b;
        view->image = yamd_ui_image_create(ui, pw, ph, view->canvas.pixels);
        view->image_ui = ui;
        view->image_w = pw;
        view->image_h = ph;
        if (view->image == YAMD_UI_IMAGE_NONE) return -1;
        /* Creation already uploaded the whole canvas. */
        for (b = 0; b < YAMD_DOC_VIEW_UPLOAD_BANDS; b++) {
            int y0 = (int)((long long)b * ph / YAMD_DOC_VIEW_UPLOAD_BANDS);
            int y1 = (int)((long long)(b + 1) * ph / YAMD_DOC_VIEW_UPLOAD_BANDS);
            view->upload_band_hash[b] = y1 > y0
                ? doc_view_bytes_hash(view->canvas.pixels + (size_t)y0 * (size_t)pw * 4u,
                                      (size_t)(y1 - y0) * (size_t)pw * 4u)
                : 0;
        }
        view->upload_band_ph = ph;
        view->upload_serial = yamd_ui_present_serial(ui);
        view->upload_band_valid = 1;
    } else {
        uint64_t hashes[YAMD_DOC_VIEW_UPLOAD_BANDS];
        unsigned serial = yamd_ui_present_serial(ui);
        int b;
        for (b = 0; b < YAMD_DOC_VIEW_UPLOAD_BANDS; b++) {
            int y0 = (int)((long long)b * ph / YAMD_DOC_VIEW_UPLOAD_BANDS);
            int y1 = (int)((long long)(b + 1) * ph / YAMD_DOC_VIEW_UPLOAD_BANDS);
            hashes[b] = y1 > y0
                ? doc_view_bytes_hash(view->canvas.pixels + (size_t)y0 * (size_t)pw * 4u,
                                      (size_t)(y1 - y0) * (size_t)pw * 4u)
                : 0;
        }
        if (!view->upload_band_valid || view->upload_band_ph != ph || view->upload_serial != serial) {
            yamd_ui_image_update(ui, view->image, pw, ph, view->canvas.pixels);
        } else {
            b = 0;
            while (b < YAMD_DOC_VIEW_UPLOAD_BANDS) {
                int start, y0, y1;
                if (hashes[b] == view->upload_band_hash[b]) { b++; continue; }
                start = b;
                while (b < YAMD_DOC_VIEW_UPLOAD_BANDS && hashes[b] != view->upload_band_hash[b]) b++;
                y0 = (int)((long long)start * ph / YAMD_DOC_VIEW_UPLOAD_BANDS);
                y1 = (int)((long long)b * ph / YAMD_DOC_VIEW_UPLOAD_BANDS);
                if (y1 > y0)
                    yamd_ui_image_update_rows(ui, view->image, y0, y1 - y0, pw, ph, view->canvas.pixels);
            }
        }
        memcpy(view->upload_band_hash, hashes, sizeof hashes);
        view->upload_band_ph = ph;
        view->upload_serial = serial;
        view->upload_band_valid = 1;
    }
    /* Paint one texture pixel per screen pixel. CUI maps this logical rect
     * through the same display scale, so snapping its origin to whole device
     * pixels and deriving its size from pw/ph keeps the rectangle exactly
     * texture-sized: a fractional origin or size makes the bilinear sampler
     * blend every glyph with its neighbour, which reads as blurry text on
     * scaled displays (and on fractional canvas rects at 100%). */
    {
        float sx = (float)scale;
        float px0 = floorf(x * sx + 0.5f);
        float py0 = floorf(y * sx + 0.5f);
        yamd_ui_image_paint(ui, view->image, px0 / sx, py0 / sx, (float)pw / sx,
                            (float)ph / sx);
    }
    return 0;
}
