/* Built-in iPic upload bridge (FR-IMG-008): iPic has no command-line program,
 * but it exposes a URL-scheme upload service:
 *
 *   iPic:///upload?filePath=<path>&callback=<url>
 *
 * and calls `callback` back with `...?filePath=<path>&url=<address>` once the
 * upload finishes. This bridge listens on an ephemeral 127.0.0.1 HTTP socket,
 * launches the iPic URL (macOS `open -g`), waits for the callback request,
 * answers it with a tiny HTML page and returns the decoded address. On
 * non-macOS systems the default launcher reports that iPic is unavailable; a
 * launcher seam lets tests exercise the whole loopback protocol everywhere. */
#ifndef YAMD_SERVICE_IPIC_H
#define YAMD_SERVICE_IPIC_H

#include <stddef.h>

#include "service/process.h"

/* Percent-encodes a filesystem path for the `filePath` query value (slashes
 * and unreserved characters stay readable). Returns 1 on success. */
int yamd_ipic_urlencode(const char *path, char *out, size_t cap);

/* Builds `iPic:///upload?filePath=<encoded path>&callback=<callback_url>`.
 * The callback URL is inserted as given (it contains no `&`). Returns 1 when
 * the result fits. */
int yamd_ipic_build_url(const char *path, const char *callback_url, char *out, size_t cap);

/* True on macOS, where the default launcher can open iPic's URL scheme. */
int yamd_ipic_available(void);

/* Replaces the platform launcher for tests. `fn` receives the complete
 * iPic:///upload URL and returns 0 when the scheme was handed to iPic. */
typedef int (*yamd_ipic_launch_fn)(void *user, const char *url, char *err, size_t err_cap);
void yamd_ipic_set_launcher(yamd_ipic_launch_fn fn, void *user);

/* Uploads `file_path` through the iPic URL scheme and puts the returned image
 * address in `out`. Waits up to `timeout_ms` for the callback; `cancelled` is
 * polled while waiting and when it returns non-zero the bridge stops with
 * "iPic upload cancelled". Returns 0 on success, -1 with `err` filled when
 * iPic cannot be started, the callback omits `url`, or the wait times out. */
int yamd_ipic_upload(const char *file_path, char *out, size_t out_cap, char *err, size_t err_cap,
                     int timeout_ms, yamd_process_cancel_fn cancelled, void *cancel_user);

#endif /* YAMD_SERVICE_IPIC_H */
