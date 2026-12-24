/* In-app update service (FR-SYS-005): reads the latest published GitHub
 * Release, compares its semantic version with this build, downloads the
 * Windows installer and verifies its SHA-256 checksum before it is launched.
 *
 * The network goes through a `yamd_update_net` table so tests can drive the
 * whole flow without a socket, while the built-in getter uses WinHTTP (with
 * proxy support and redirects). Nothing here touches the UI or settings. */
#ifndef YAMD_SERVICE_UPDATE_H
#define YAMD_SERVICE_UPDATE_H

#include <stddef.h>

#define YAMD_UPDATE_API_URL "https://api.github.com/repos/lichuhui/YaMD/releases/latest"
#define YAMD_UPDATE_LATEST_WEB_URL "https://github.com/lichuhui/YaMD/releases/latest"
/* Largest release JSON accepted from the API. */
#define YAMD_UPDATE_MAX_JSON (2u * 1024u * 1024u)
/* Largest installer asset accepted. */
#define YAMD_UPDATE_MAX_ASSET (128u * 1024u * 1024u)
#define YAMD_UPDATE_VERSION_MAX 64
#define YAMD_UPDATE_URL_MAX 1024
#define YAMD_UPDATE_NAME_MAX 256
#define YAMD_UPDATE_NOTES_MAX 1024

typedef struct yamd_update_info {
    char version[YAMD_UPDATE_VERSION_MAX]; /* tag without its leading v */
    char tag[YAMD_UPDATE_VERSION_MAX];     /* tag_name as published */
    char release_url[YAMD_UPDATE_URL_MAX]; /* html_url, may be empty */
    char notes[YAMD_UPDATE_NOTES_MAX];     /* release body, truncated */
    char asset_name[YAMD_UPDATE_NAME_MAX];
    char asset_url[YAMD_UPDATE_URL_MAX];
    char asset_sha256[65];                 /* lowercase hex, "" when absent */
    unsigned long long asset_size;         /* 0 when the API omitted it */
    int has_asset;
} yamd_update_info;

/* Returns non-zero to abort a transfer. */
typedef int (*yamd_update_cancel_fn)(void *user);
/* Reports bytes received so far and the total when the server sent a
 * Content-Length (0 when unknown). Returning non-zero aborts the transfer. */
typedef int (*yamd_update_progress_fn)(void *user, unsigned long long received,
                                       unsigned long long total);

/* HTTP(S) GET. On success returns 0 with `*data` malloc'd (`*len` bytes) and
 * the caller frees it; on failure returns -1 with `err` filled. Bodies over
 * `max_bytes` are refused. The cancellation check runs between chunks. */
typedef int (*yamd_update_get_fn)(void *user, const char *url, unsigned long long max_bytes,
                                  yamd_update_progress_fn progress, void *progress_user,
                                  yamd_update_cancel_fn cancelled, void *cancel_user,
                                  unsigned char **data, size_t *len,
                                  char *err, size_t err_cap);

typedef struct yamd_update_net {
    yamd_update_get_fn get; /* NULL uses yamd_update_get_http */
    void *user;
} yamd_update_net;

/* Built-in getter: WinHTTP on Windows (system or environment proxy, follows
 * redirects, 8 s connect and 15 s receive timeouts); reports "updates are not
 * available on this platform" elsewhere. */
int yamd_update_get_http(void *user, const char *url, unsigned long long max_bytes,
                         yamd_update_progress_fn progress, void *progress_user,
                         yamd_update_cancel_fn cancelled, void *cancel_user,
                         unsigned char **data, size_t *len,
                         char *err, size_t err_cap);

/* Compares two versions (optional leading v, major.minor.patch, optional
 * -prerelease; build metadata after + is ignored). Returns -1, 0 or 1. */
int yamd_version_compare(const char *a, const char *b);

/* Parses a GitHub "latest release" JSON object. `version` is the tag without
 * a leading v; the asset is the `*setup.exe` asset if present, else the first
 * `.exe` asset (Windows installer). Returns 1 on success; 0 with `err` set
 * when the payload is not a release object or has no usable tag. */
int yamd_update_parse(const char *json, size_t len, yamd_update_info *out,
                      char *err, size_t err_cap);

/* Parses the HTML of a GitHub release expanded-assets fragment for `tag`.
 * Like yamd_update_parse it prefers `*setup.exe` then the first `.exe`; asset
 * URLs must be release download URLs of github.com under the repository, and
 * the sha256 comes from the adjacent `sha256:<hex>` digest label. `asset_size`
 * is left 0 because the page only prints a rounded size. Returns 1 on a valid
 * tag (even without a matching asset); 0 with `err` set otherwise. */
int yamd_update_parse_assets_html(const char *html, size_t len, const char *tag,
                                  yamd_update_info *out, char *err, size_t err_cap);

/* Fetches YAMD_UPDATE_API_URL through `net` (NULL fields use the built-in
 * getter) and parses it. When the API getter fails with an HTTP 403 (anonymous
 * rate limit or API forbidden on the egress IP), falls back to the non-API web
 * release pages: YAMD_UPDATE_LATEST_WEB_URL to resolve the tag and its
 * expanded_assets fragment for the installer and SHA-256. Does not decide
 * whether it is newer. */
int yamd_update_check(const yamd_update_net *net, yamd_update_info *out,
                      char *err, size_t err_cap);

/* Fetches `info->asset_url`, checks its size and SHA-256 against `info`
 * (a checksum is required), then atomically writes it to `dest`. On cancel
 * or failure `dest` is left untouched and no temporary file remains; the
 * error is "cancelled" for a cancellation. `progress`/`cancelled` are passed
 * to the getter. */
int yamd_update_download(const yamd_update_net *net, const yamd_update_info *info,
                         const char *dest,
                         yamd_update_progress_fn progress, void *progress_user,
                         yamd_update_cancel_fn cancelled, void *cancel_user,
                         char *err, size_t err_cap);

/* Verifies an existing file against `info->asset_size` and
 * `info->asset_sha256`, streaming the file through SHA-256. */
int yamd_update_verify_file(const char *path, const yamd_update_info *info,
                            char *err, size_t err_cap);

/* Builds the download destination for `info`: `<config dir>/updates/<asset
 * name>`, where the asset name is reduced to a safe base name (letters,
 * digits, '.', '_' and '-'). Returns 0 when no path fits or no config path is
 * known. */
int yamd_update_download_path(const char *config_path, const yamd_update_info *info,
                              char *out, size_t cap);

/* Starts the downloaded installer after this process exits: a hidden
 * PowerShell helper waits for this PID, runs the installer silently (/S),
 * reopens the installed YaMD.exe and removes itself. Windows only; returns 1
 * once the helper is started, 0 with `err` set otherwise. */
int yamd_update_apply(const char *installer, char *err, size_t err_cap);

#endif /* YAMD_SERVICE_UPDATE_H */
