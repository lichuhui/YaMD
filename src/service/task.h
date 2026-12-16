/* One background worker queue for short file-system jobs (directory scans,
 * search, the quick-open index; docs/04 §4.5.2). The worker runs jobs in
 * submission order; finished jobs wait in a completion queue the UI thread
 * drains with `yamd_task_queue_poll` once per frame. Jobs that were superseded
 * check their own cancellation flag (owned by the subsystem context) and end
 * early; the UI drops results whose context is no longer current. */
#ifndef YAMD_SERVICE_TASK_H
#define YAMD_SERVICE_TASK_H

#include <stddef.h>

typedef struct yamd_task_queue yamd_task_queue;

yamd_task_queue *yamd_task_queue_new(void);
/* Stops the worker. Callers cancel their contexts and wait idle first;
 * queued jobs that never started are discarded. */
void yamd_task_queue_free(yamd_task_queue *q);

/* Queues `run(user)` on the worker. Returns 1 on success, 0 when out of
 * memory. `user` stays owned by the caller; it is returned by poll when the
 * job finishes. */
int yamd_task_queue_submit(yamd_task_queue *q, void (*run)(void *user), void *user);

/* Non-blocking: takes the user pointer of one finished job. Returns 1 when a
 * job was returned, 0 when none has finished. */
int yamd_task_queue_poll(yamd_task_queue *q, void **user);

/* Cancels the job whose user pointer is `user`. A job still waiting in the
 * queue is removed before it ever runs: returns 1 and the caller still owns
 * `user` (it will never be returned by poll). If the job already finished, or
 * is running, this waits for a running job to return and returns 0; the job's
 * result stays in the finished queue for poll. A running job stops early only
 * if its own callback checks a flag the caller set before calling this. */
int yamd_task_queue_cancel(yamd_task_queue *q, void *user);

/* Waits until every queued and running job finished (their completions stay
 * queued for poll). Returns 1. */
int yamd_task_queue_wait_idle(yamd_task_queue *q);

#endif /* YAMD_SERVICE_TASK_H */
