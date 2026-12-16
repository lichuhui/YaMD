#include "service/task.h"

#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0600
#  endif
#  include <windows.h>
#else
#  include <pthread.h>
#endif

typedef struct task_node {
    void (*run)(void *user);
    void *user;
    struct task_node *next;
} task_node;

struct yamd_task_queue {
#if defined(_WIN32)
    CRITICAL_SECTION lock;
    CONDITION_VARIABLE cv;
    HANDLE thread;
#else
    pthread_mutex_t lock;
    pthread_cond_t cv;
    pthread_t thread;
#endif
    task_node *head;
    task_node *tail;
    void **done;
    size_t done_head, done_count, done_cap;
    int stop;
    int busy;
    void *busy_user;
};

static void tq_lock(yamd_task_queue *q) {
#if defined(_WIN32)
    EnterCriticalSection(&q->lock);
#else
    pthread_mutex_lock(&q->lock);
#endif
}

static void tq_unlock(yamd_task_queue *q) {
#if defined(_WIN32)
    LeaveCriticalSection(&q->lock);
#else
    pthread_mutex_unlock(&q->lock);
#endif
}

static void tq_wait(yamd_task_queue *q) {
#if defined(_WIN32)
    (void)SleepConditionVariableCS(&q->cv, &q->lock, INFINITE);
#else
    (void)pthread_cond_wait(&q->cv, &q->lock);
#endif
}

static void tq_wake_all(yamd_task_queue *q) {
#if defined(_WIN32)
    WakeAllConditionVariable(&q->cv);
#else
    pthread_cond_broadcast(&q->cv);
#endif
}

#if defined(_WIN32)
static DWORD WINAPI task_thread(void *user)
#else
static void *task_thread(void *user)
#endif
{
    yamd_task_queue *q = (yamd_task_queue *)user;
    for (;;) {
        task_node *n;
        void (*run)(void *);
        void *arg;

        tq_lock(q);
        while (!q->head && !q->stop) tq_wait(q);
        if (!q->head && q->stop) {
            tq_unlock(q);
            break;
        }
        n = q->head;
        q->head = n->next;
        if (!q->head) q->tail = NULL;
        run = n->run;
        arg = n->user;
        q->busy = 1;
        q->busy_user = arg;
        tq_unlock(q);
        free(n);

        run(arg);

        tq_lock(q);
        if (q->done_count == q->done_cap) {
            size_t nc = q->done_cap ? q->done_cap * 2 : 16;
            void **nd = (void **)realloc(q->done, nc * sizeof *nd);
            if (nd) {
                q->done = nd;
                q->done_cap = nc;
            }
        }
        if (q->done_count < q->done_cap) q->done[q->done_count++] = arg;
        q->busy = 0;
        q->busy_user = NULL;
        tq_wake_all(q);
        tq_unlock(q);
    }
#if defined(_WIN32)
    return 0;
#else
    return NULL;
#endif
}

yamd_task_queue *yamd_task_queue_new(void) {
    yamd_task_queue *q = (yamd_task_queue *)calloc(1, sizeof *q);
    if (!q) return NULL;
#if defined(_WIN32)
    InitializeCriticalSection(&q->lock);
    InitializeConditionVariable(&q->cv);
    q->thread = CreateThread(NULL, 0, task_thread, q, 0, NULL);
    if (!q->thread) {
        DeleteCriticalSection(&q->lock);
        free(q);
        return NULL;
    }
#else
    if (pthread_mutex_init(&q->lock, NULL) != 0) {
        free(q);
        return NULL;
    }
    if (pthread_cond_init(&q->cv, NULL) != 0) {
        pthread_mutex_destroy(&q->lock);
        free(q);
        return NULL;
    }
    if (pthread_create(&q->thread, NULL, task_thread, q) != 0) {
        pthread_cond_destroy(&q->cv);
        pthread_mutex_destroy(&q->lock);
        free(q);
        return NULL;
    }
#endif
    return q;
}

void yamd_task_queue_free(yamd_task_queue *q) {
    task_node *n;
    if (!q) return;
    tq_lock(q);
    n = q->head;
    while (n) {
        task_node *next = n->next;
        free(n);
        n = next;
    }
    q->head = q->tail = NULL;
    q->stop = 1;
    tq_wake_all(q);
    tq_unlock(q);
#if defined(_WIN32)
    WaitForSingleObject(q->thread, INFINITE);
    CloseHandle(q->thread);
    DeleteCriticalSection(&q->lock);
#else
    (void)pthread_join(q->thread, NULL);
    pthread_cond_destroy(&q->cv);
    pthread_mutex_destroy(&q->lock);
#endif
    free(q->done);
    free(q);
}

int yamd_task_queue_submit(yamd_task_queue *q, void (*run)(void *user), void *user) {
    task_node *n;
    if (!q || !run) return 0;
    n = (task_node *)calloc(1, sizeof *n);
    if (!n) return 0;
    n->run = run;
    n->user = user;
    tq_lock(q);
    if (q->tail) q->tail->next = n;
    else q->head = n;
    q->tail = n;
    tq_wake_all(q);
    tq_unlock(q);
    return 1;
}

int yamd_task_queue_cancel(yamd_task_queue *q, void *user) {
    task_node **pp;
    if (!q || !user) return 0;
    tq_lock(q);
    pp = &q->head;
    while (*pp) {
        if ((*pp)->user == user) {
            task_node *n = *pp;
            *pp = n->next;
            if (!*pp) q->tail = NULL;
            tq_unlock(q);
            free(n);
            return 1;
        }
        pp = &(*pp)->next;
    }
    while (q->busy && q->busy_user == user) tq_wait(q);
    tq_unlock(q);
    return 0;
}

int yamd_task_queue_poll(yamd_task_queue *q, void **user) {
    if (!q || !user) return 0;
    tq_lock(q);
    if (q->done_head >= q->done_count) {
        tq_unlock(q);
        return 0;
    }
    *user = q->done[q->done_head++];
    if (q->done_head == q->done_count) {
        q->done_head = 0;
        q->done_count = 0;
    } else if (q->done_head > 1024) {
        size_t rest = q->done_count - q->done_head;
        memmove(q->done, q->done + q->done_head, rest * sizeof *q->done);
        q->done_head = 0;
        q->done_count = rest;
    }
    tq_unlock(q);
    return 1;
}

int yamd_task_queue_wait_idle(yamd_task_queue *q) {
    if (!q) return 1;
    tq_lock(q);
    while (q->head || q->busy) tq_wait(q);
    tq_unlock(q);
    return 1;
}
