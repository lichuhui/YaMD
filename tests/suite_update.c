/* In-app updates (FR-SYS-005): SHA-256, version comparison, GitHub release
 * parsing, the injected network transport, atomic verified downloads, the
 * app's background check/download/install flow, the dialog state machine,
 * the General preference switch and its config.jsonc key. */
#include "test.h"

#include "core/version.h"
#include "service/i18n.h"
#include "service/settings.h"
#include "service/sha256.h"
#include "service/update.h"
#include "shell/app.h"
#include "support/path.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0600
#  endif
#  include <windows.h>
#else
#  include <time.h>
#  include <unistd.h>
#endif

static void upd_sleep_ms(int ms) {
#if defined(_WIN32)
    Sleep((DWORD)ms);
#else
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
#endif
}

static void upd_write_file(const char *path, const char *text);

/* ---- fake release feed -------------------------------------------------- */

typedef struct upd_fake {
    int calls;
    char seen_url[1024];
    unsigned long long max_bytes;
    char release_json[8192];
    char asset_url[1024];
    const unsigned char *asset;
    size_t asset_len;
    int fail;         /* fail every request */
    int fail_empty;   /* fail with no message at all */
    int fail_asset;   /* fail only the asset request */
    char err[128];
    int hold_ms;      /* asset request waits this long for cancellation */
    int check_cancel; /* call the cancel callback during the transfer */
    int gave_up;      /* the hold loop saw cancellation */
} upd_fake;

static int upd_fake_get(void *user, const char *url, unsigned long long max_bytes,
                        yamd_update_progress_fn progress, void *progress_user,
                        yamd_update_cancel_fn cancelled, void *cancel_user,
                        unsigned char **data, size_t *len, char *err, size_t err_cap) {
    upd_fake *f = (upd_fake *)user;
    size_t n, off;
    int waited;

    f->calls++;
    do { char *dst_p = f->seen_url; size_t mn = strlen(url ? url : ""); if (mn >= sizeof f->seen_url) mn = sizeof f->seen_url - 1; memcpy(dst_p, url ? url : "", mn); dst_p[mn] = '\0'; } while (0);
    f->max_bytes = max_bytes;
    if (err && err_cap) err[0] = '\0';
    if (f->fail || (f->fail_asset && strcmp(url, f->asset_url) == 0)) {
        if (f->fail_empty && !f->err[0]) return -1;
        if (err && err_cap) snprintf(err, err_cap, "%s", f->err[0] ? f->err : "network down");
        return -1;
    }
    if (strcmp(url, f->asset_url) == 0) {
        if (f->hold_ms > 0) {
            for (waited = 0; waited < f->hold_ms; waited += 2) {
                if (cancelled && cancelled(cancel_user)) {
                    f->gave_up = 1;
                    if (err && err_cap) snprintf(err, err_cap, "cancelled");
                    return -1;
                }
                upd_sleep_ms(2);
            }
        }
        n = f->asset_len;
        if ((unsigned long long)n > max_bytes) {
            if (err && err_cap) snprintf(err, err_cap, "the update download is too large");
            return -1;
        }
        *data = (unsigned char *)malloc(n ? n : 1);
        if (!*data) return -1;
        if (n) memcpy(*data, f->asset, n);
        *len = n;
        for (off = 0; off < n;) {
            off += 17;
            if (off > n) off = n;
            if (progress) (void)progress(progress_user, (unsigned long long)off, (unsigned long long)n);
            if (f->check_cancel && cancelled && cancelled(cancel_user)) {
                free(*data);
                *data = NULL;
                *len = 0;
                if (err && err_cap) snprintf(err, err_cap, "cancelled");
                return -1;
            }
        }
        return 0;
    }
    n = strlen(f->release_json);
    if ((unsigned long long)n > max_bytes) {
        if (err && err_cap) snprintf(err, err_cap, "the update download is too large");
        return -1;
    }
    *data = (unsigned char *)malloc(n ? n : 1);
    if (!*data) return -1;
    if (n) memcpy(*data, f->release_json, n);
    *len = n;
    return 0;
}

static const char k_asset[] = "MZ-fake-installer-payload-0123456789";

static void upd_release_json(char *buf, size_t cap, const char *tag, const char *notes_json,
                             const char *asset_name, const char *asset_url, const char *sha,
                             unsigned long long size, int with_asset, int with_digest) {
    if (!with_asset) {
        snprintf(buf, cap,
                 "{\"tag_name\":\"%s\",\"html_url\":\"https://example.invalid/rel\","
                 "\"body\":\"%s\",\"assets\":[]}",
                 tag, notes_json);
    } else if (with_digest) {
        snprintf(buf, cap,
                 "{\"tag_name\":\"%s\",\"html_url\":\"https://example.invalid/rel\","
                 "\"body\":\"%s\",\"assets\":["
                 "{\"name\":\"readme.txt\",\"browser_download_url\":\"https://example.invalid/readme\","
                 "\"size\":3},"
                 "{\"name\":\"%s\",\"browser_download_url\":\"%s\",\"size\":%llu,"
                 "\"digest\":\"sha256:%s\"}]}",
                 tag, notes_json, asset_name, asset_url, size, sha);
    } else {
        snprintf(buf, cap,
                 "{\"tag_name\":\"%s\",\"html_url\":\"https://example.invalid/rel\","
                 "\"body\":\"%s\",\"assets\":["
                 "{\"name\":\"%s\",\"browser_download_url\":\"%s\",\"size\":%llu}]}",
                 tag, notes_json, asset_name, asset_url, size);
    }
}

static void upd_fake_release(upd_fake *f, const char *tag, const char *asset_name,
                             const char *asset_url, const char *sha, int with_asset,
                             int with_digest) {
    memset(f, 0, sizeof *f);
    f->asset = (const unsigned char *)k_asset;
    f->asset_len = sizeof k_asset - 1;
    do { char *dst_p = f->asset_url; size_t mn = strlen(asset_url ? asset_url : ""); if (mn >= sizeof f->asset_url) mn = sizeof f->asset_url - 1; memcpy(dst_p, asset_url ? asset_url : "", mn); dst_p[mn] = '\0'; } while (0);
    upd_release_json(f->release_json, sizeof f->release_json, tag, "## Changes\\n- Faster\\n- Fixed **bugs**",
                     asset_name ? asset_name : "YaMD-9.9.9-win64-setup.exe",
                     asset_url ? asset_url : "https://example.invalid/setup.exe", sha,
                     (unsigned long long)(sizeof k_asset - 1), with_asset, with_digest);
}

/* ---- case 1: SHA-256 and version comparison ----------------------------- */

static void case_sha_and_version(void) {
    /* FR-SYS-005 */
    yamd_sha256_ctx ctx;
    char hex[65];

    yamd_sha256_hex("", 0, hex);
    YAMD_CHECK_STR(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    yamd_sha256_hex("abc", 3, hex);
    YAMD_CHECK_STR(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    yamd_sha256_hex("The quick brown fox jumps over the lazy dog", 43, hex);
    YAMD_CHECK_STR(hex, "d7a8fbb307d7809469ca9abcb0082e4f8d5651e46d3cdb762d02d0bf37c9e592");
    /* Chunked streaming equals the one-shot hash. */
    yamd_sha256_init(&ctx);
    yamd_sha256_update(&ctx, "ab", 2);
    yamd_sha256_update(&ctx, "c", 1);
    yamd_sha256_final(&ctx, hex);
    YAMD_CHECK_STR(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    /* A block boundary crossing (56 bytes and 64 bytes). */
    yamd_sha256_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, hex);
    YAMD_CHECK_STR(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

    YAMD_CHECK_INT(yamd_version_compare("0.2.0", "0.1.0"), 1);
    YAMD_CHECK_INT(yamd_version_compare("0.1.0", "0.2.0"), -1);
    YAMD_CHECK_INT(yamd_version_compare("v0.2.0", "0.2.0"), 0);
    YAMD_CHECK_INT(yamd_version_compare("v0.9.0", "v0.10.0"), -1);
    YAMD_CHECK_INT(yamd_version_compare("1.0", "1.0.0"), 0);
    YAMD_CHECK_INT(yamd_version_compare("1.0.0-alpha", "1.0.0"), -1);
    YAMD_CHECK_INT(yamd_version_compare("1.0.0-alpha.2", "1.0.0-alpha.10"), -1);
    YAMD_CHECK_INT(yamd_version_compare("1.0.0-beta", "1.0.0-alpha"), 1);
    YAMD_CHECK_INT(yamd_version_compare("1.0.0+build5", "1.0.0"), 0);
    YAMD_CHECK_INT(yamd_version_compare("0.1.0", "0.1.0"), 0);
    YAMD_CHECK_INT(yamd_version_compare("1.0.0-rc1", "1.0.0-rc1"), 0);
    YAMD_CHECK_INT(yamd_version_compare("2", "1.9.9"), 1);
    YAMD_CHECK_INT(yamd_version_compare("0.1.0", "0.1.0.1"), -1);
}

/* ---- case 2: release JSON parsing --------------------------------------- */

static void case_parse_release(void) {
    yamd_update_info info;
    char err[256];
    char json[2048];
    char big[1024];
    const char *bad;
    char sha[65];

    yamd_sha256_hex(k_asset, sizeof k_asset - 1, sha);
    upd_release_json(json, sizeof json, "v0.2.0", "## Changes\\n- Faster\\n- Fixed **bugs**",
                     "YaMD-0.2.0-win64-setup.exe",
                     "https://github.com/lichuhui/YaMD/releases/download/v0.2.0/YaMD-0.2.0-win64-setup.exe",
                     sha, sizeof k_asset - 1, 1, 1);
    memset(&info, 0, sizeof info);
    err[0] = '\0';
    YAMD_CHECK_INT(yamd_update_parse(json, strlen(json), &info, err, sizeof err), 1);
    YAMD_CHECK_STR(info.version, "0.2.0");
    YAMD_CHECK_STR(info.tag, "v0.2.0");
    YAMD_CHECK_STR(info.release_url, "https://example.invalid/rel");
    YAMD_CHECK(strstr(info.notes, "## Changes\n- Faster\n- Fixed **bugs**") != NULL);
    YAMD_CHECK_STR(info.asset_name, "YaMD-0.2.0-win64-setup.exe");
    YAMD_CHECK_STR(info.asset_url,
                   "https://github.com/lichuhui/YaMD/releases/download/v0.2.0/"
                   "YaMD-0.2.0-win64-setup.exe");
    YAMD_CHECK_STR(info.asset_sha256, sha);
    YAMD_CHECK_INT(info.asset_size, sizeof k_asset - 1);
    YAMD_CHECK_INT(info.has_asset, 1);

    /* No digest on the asset: the checksum stays empty (download refuses). */
    upd_release_json(json, sizeof json, "v0.2.0", "notes", "YaMD-0.2.0-win64-setup.exe",
                     "https://example.invalid/setup.exe", "", 12, 1, 0);
    memset(&info, 0, sizeof info);
    YAMD_CHECK_INT(yamd_update_parse(json, strlen(json), &info, err, sizeof err), 1);
    YAMD_CHECK_INT(info.has_asset, 1);
    YAMD_CHECK_STR(info.asset_sha256, "");
    YAMD_CHECK_STR(info.asset_name, "YaMD-0.2.0-win64-setup.exe");

    /* An unknown digest algorithm is ignored like a missing one. */
    snprintf(json, sizeof json,
             "{\"tag_name\":\"v1.2.3\",\"assets\":[{\"name\":\"a-setup.exe\","
             "\"browser_download_url\":\"https://example.invalid/a.exe\","
             "\"digest\":\"sha512:deadbeef\"}]}");
    YAMD_CHECK_INT(yamd_update_parse(json, strlen(json), &info, err, sizeof err), 1);
    YAMD_CHECK_STR(info.asset_sha256, "");
    YAMD_CHECK_STR(info.release_url, "");

    /* No setup.exe: the first .exe asset is the fallback; a zip alone is not. */
    snprintf(json, sizeof json,
             "{\"tag_name\":\"v1.2.3\",\"assets\":["
             "{\"name\":\"YaMD-1.2.3.zip\",\"browser_download_url\":\"https://example.invalid/a.zip\","
             "\"digest\":\"sha256:%s\"},"
             "{\"name\":\"portable.exe\",\"browser_download_url\":\"https://example.invalid/p.exe\","
             "\"digest\":\"sha256:%s\"},"
             "{\"name\":\"YaMD-1.2.3-setup.exe\",\"browser_download_url\":\"https://example.invalid/s.exe\","
             "\"digest\":\"sha256:%s\"}]}",
             sha, sha, sha);
    YAMD_CHECK_INT(yamd_update_parse(json, strlen(json), &info, err, sizeof err), 1);
    YAMD_CHECK_STR(info.asset_name, "YaMD-1.2.3-setup.exe");
    YAMD_CHECK_STR(info.asset_url, "https://example.invalid/s.exe");
    snprintf(json, sizeof json,
             "{\"tag_name\":\"v1.2.3\",\"assets\":["
             "{\"name\":\"YaMD-1.2.3.zip\",\"browser_download_url\":\"https://example.invalid/a.zip\"},"
             "{\"name\":\"portable.exe\",\"browser_download_url\":\"https://example.invalid/p.exe\"}]}");
    YAMD_CHECK_INT(yamd_update_parse(json, strlen(json), &info, err, sizeof err), 1);
    YAMD_CHECK_STR(info.asset_name, "portable.exe");
    YAMD_CHECK_STR(info.asset_url, "https://example.invalid/p.exe");
    snprintf(json, sizeof json,
             "{\"tag_name\":\"v1.2.3\",\"assets\":["
             "{\"name\":\"YaMD-1.2.3.zip\",\"browser_download_url\":\"https://example.invalid/a.zip\"}]}");
    YAMD_CHECK_INT(yamd_update_parse(json, strlen(json), &info, err, sizeof err), 1);
    YAMD_CHECK_INT(info.has_asset, 0);

    /* Non-https asset URLs are not accepted. */
    snprintf(json, sizeof json,
             "{\"tag_name\":\"v1.2.3\",\"assets\":[{\"name\":\"a-setup.exe\","
             "\"browser_download_url\":\"http://example.invalid/a.exe\"}]}");
    YAMD_CHECK_INT(yamd_update_parse(json, strlen(json), &info, err, sizeof err), 1);
    YAMD_CHECK_INT(info.has_asset, 0);

    /* Escapes, unicode code points and surrogate pairs decode to UTF-8. */
    snprintf(json, sizeof json,
             "{\"tag_name\":\"v0.3.0\",\"body\":\"line1\\nline2 \\\"q\\\" \\u4e2d\\u6587 "
             "\\ud83d\\ude00\",\"assets\":[]}");
    YAMD_CHECK_INT(yamd_update_parse(json, strlen(json), &info, err, sizeof err), 1);
    YAMD_CHECK_STR(info.version, "0.3.0");
    YAMD_CHECK(strstr(info.notes, "line1\nline2 \"q\" \xe4\xb8\xad\xe6\x96\x87 \xf0\x9f\x98\x80") !=
               NULL);
    /* A null body is allowed and leaves the notes empty. */
    snprintf(json, sizeof json, "{\"tag_name\":\"v0.3.1\",\"body\":null,\"assets\":[]}");
    YAMD_CHECK_INT(yamd_update_parse(json, strlen(json), &info, err, sizeof err), 1);
    YAMD_CHECK_STR(info.notes, "");

    /* Rejections: non-objects, missing tags, truncation, trailing bytes. */
    bad = "[]";
    err[0] = '\0';
    YAMD_CHECK_INT(yamd_update_parse(bad, strlen(bad), &info, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid update information");
    bad = "{\"assets\":[]}";
    YAMD_CHECK_INT(yamd_update_parse(bad, strlen(bad), &info, err, sizeof err), 0);
    bad = "{\"tag_name\":\"v1.0.0\",\"assets\":[";
    YAMD_CHECK_INT(yamd_update_parse(bad, strlen(bad), &info, err, sizeof err), 0);
    bad = "{\"tag_name\":\"v1.0.0\"} trailing";
    YAMD_CHECK_INT(yamd_update_parse(bad, strlen(bad), &info, err, sizeof err), 0);
    bad = "";
    YAMD_CHECK_INT(yamd_update_parse(bad, 0, &info, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid update information");
    bad = "{\"tag_name\":\"v1.0.0\",\"body\":\"unterminated}";
    YAMD_CHECK_INT(yamd_update_parse(bad, strlen(bad), &info, err, sizeof err), 0);
    /* A tag without a version is unusable. */
    bad = "{\"tag_name\":\"nightly\"}";
    YAMD_CHECK_INT(yamd_update_parse(bad, strlen(bad), &info, err, sizeof err), 0);
    /* Notes are truncated without overflowing the info buffer. */
    memset(big, 'a', sizeof big - 1);
    big[sizeof big - 1] = '\0';
    snprintf(json, sizeof json, "{\"tag_name\":\"v1.0.0\",\"body\":\"%s\",\"assets\":[]}", big);
    YAMD_CHECK_INT(yamd_update_parse(json, strlen(json), &info, err, sizeof err), 1);
    YAMD_CHECK_INT(strlen(info.notes), YAMD_UPDATE_NOTES_MAX - 1);
    /* An oversized API response is refused before parsing. */
    {
        size_t huge_len = (size_t)YAMD_UPDATE_MAX_JSON + 1;
        char *huge = (char *)malloc(huge_len);
        YAMD_CHECK(huge != NULL);
        if (huge) {
            memset(huge, ' ', huge_len);
            err[0] = '\0';
            YAMD_CHECK_INT(yamd_update_parse(huge, huge_len, &info, err, sizeof err), 0);
            YAMD_CHECK_STR(err, "the update response is too large");
            free(huge);
        }
    }

    /* Web fallback parser: expanded-assets HTML fragments. */
    {
        char upper[65], frag[8192];
        size_t i;
        for (i = 0; i < 64; i++) {
            char c = sha[i];
            upper[i] = (c >= 'a' && c <= 'f') ? (char)(c - 'a' + 'A') : c;
        }
        upper[64] = '\0';
        snprintf(frag, sizeof frag,
                 "<ul><li><a href=\"/lichuhui/YaMD/releases/download/v0.3.0/"
                 "YaMD-0.3.0-win64-portable.zip\"><span>YaMD-0.3.0-win64-portable.zip</span></a>"
                 "<span><span>sha256:1111111111111111111111111111111111111111111111111111111111111111</span></span>"
                 "<span>2.4 MB</span></li>"
                 "<li><a href=\"/lichuhui/YaMD/releases/download/v0.3.0/"
                 "YaMD-0.3.0-win64-setup.exe\"><span>YaMD-0.3.0-win64-setup.exe</span></a>"
                 "<span><span>sha256:%s</span></span><span>2.02 MB</span></li>"
                 "<li><a href=\"/lichuhui/YaMD/archive/refs/tags/v0.3.0.zip\">Source code (zip)</a></li></ul>",
                 upper);
        err[0] = '\0';
        YAMD_CHECK_INT(yamd_update_parse_assets_html(frag, strlen(frag), "v0.3.0", &info,
                                                     err, sizeof err), 1);
        YAMD_CHECK_STR(info.version, "0.3.0");
        YAMD_CHECK_STR(info.tag, "v0.3.0");
        YAMD_CHECK_STR(info.release_url, "https://github.com/lichuhui/YaMD/releases/tag/v0.3.0");
        YAMD_CHECK_INT(info.has_asset, 1);
        YAMD_CHECK_STR(info.asset_name, "YaMD-0.3.0-win64-setup.exe");
        YAMD_CHECK_STR(info.asset_url,
                       "https://github.com/lichuhui/YaMD/releases/download/v0.3.0/"
                       "YaMD-0.3.0-win64-setup.exe");
        YAMD_CHECK_STR(info.asset_sha256, sha);
        YAMD_CHECK_INT(info.asset_size, 0);

        /* Only a non-setup .exe: picks the first .exe. */
        snprintf(frag, sizeof frag,
                 "<li><a href=\"https://github.com/lichuhui/YaMD/releases/download/v1.2.3/"
                 "portable.exe\">p</a> sha256:%s</li>",
                 sha);
        YAMD_CHECK_INT(yamd_update_parse_assets_html(frag, strlen(frag), "v1.2.3", &info,
                                                     err, sizeof err), 1);
        YAMD_CHECK_INT(info.has_asset, 1);
        YAMD_CHECK_STR(info.asset_name, "portable.exe");
        YAMD_CHECK_STR(info.asset_url,
                       "https://github.com/lichuhui/YaMD/releases/download/v1.2.3/portable.exe");

        /* Missing digest label leaves asset_sha256 empty. */
        snprintf(frag, sizeof frag,
                 "<li><a href=\"/lichuhui/YaMD/releases/download/v1.2.3/portable.exe\">p</a></li>");
        YAMD_CHECK_INT(yamd_update_parse_assets_html(frag, strlen(frag), "v1.2.3", &info,
                                                     err, sizeof err), 1);
        YAMD_CHECK_INT(info.has_asset, 1);
        YAMD_CHECK_STR(info.asset_sha256, "");

        /* No installer or foreign URLs are ignored; source zip is not an asset. */
        snprintf(frag, sizeof frag,
                 "<li><a href=\"https://evil.example/lichuhui/YaMD/releases/download/v1.2.3/a-setup.exe\">a</a>"
                 " sha256:%s</li>"
                 "<li><a href=\"/lichuhui/YaMD/releases/download/v1.2.3/../evil-setup.exe\">b</a></li>"
                 "<li><a href=\"/lichuhui/YaMD/releases/download/v1.2.3/src.zip\">z</a></li>",
                 sha);
        YAMD_CHECK_INT(yamd_update_parse_assets_html(frag, strlen(frag), "v1.2.3", &info,
                                                     err, sizeof err), 1);
        YAMD_CHECK_INT(info.has_asset, 0);

        /* Bad tags are refused before populating output. */
        YAMD_CHECK_INT(yamd_update_parse_assets_html(frag, strlen(frag), "nightly", &info,
                                                     err, sizeof err), 0);
        YAMD_CHECK_STR(err, "invalid update information");
        YAMD_CHECK_INT(yamd_update_parse_assets_html(frag, strlen(frag), "../x", &info,
                                                     err, sizeof err), 0);
        YAMD_CHECK_STR(err, "invalid update information");
    }
}

/* ---- case 3: HTTP flow through the injected getter ---------------------- */

typedef struct upd_progress_probe {
    int calls;
    unsigned long long last_received, last_total;
} upd_progress_probe;

static int upd_progress_cb(void *user, unsigned long long received, unsigned long long total) {
    upd_progress_probe *p = (upd_progress_probe *)user;
    p->calls++;
    p->last_received = received;
    p->last_total = total;
    return 0;
}

typedef struct upd_cancel_probe {
    int calls;
    int at;
} upd_cancel_probe;

static int upd_cancel_cb(void *user) {
    upd_cancel_probe *p = (upd_cancel_probe *)user;
    p->calls++;
    return p->at > 0 && p->calls >= p->at;
}

static int upd_read_file(const char *path, char *out, size_t cap, size_t *len_out) {
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f) return 0;
    n = fread(out, 1, cap, f);
    fclose(f);
    if (len_out) *len_out = n;
    return 1;
}

typedef struct upd_web_fake {
    int api_calls, latest_calls, assets_calls, download_calls;
    int api_err_403;
    int fail_latest;
    char assets_html[4096];
} upd_web_fake;

static int upd_reply_copy(const unsigned char *src, size_t n, unsigned char **data, size_t *len) {
    unsigned char *p = (unsigned char *)malloc(n ? n : 1);
    if (!p) return -1;
    if (n) memcpy(p, src, n);
    *data = p;
    *len = n;
    return 0;
}

static void upd_web_fake_init(upd_web_fake *w, const char *tag, const char *sha) {
    char name[256], url[512];
    memset(w, 0, sizeof *w);
    w->api_err_403 = 1;
    snprintf(name, sizeof name, "YaMD-%s-win64-setup.exe", tag[0] == 'v' ? tag + 1 : tag);
    snprintf(url, sizeof url, "https://github.com/lichuhui/YaMD/releases/download/%s/%s", tag, name);
    snprintf(w->assets_html, sizeof w->assets_html,
             "<ul><li><a href=\"/lichuhui/YaMD/releases/download/%s/"
             "YaMD-9.9.9-win64-portable.zip\">zip</a> sha256:%s</li>"
             "<li><a href=\"%s\">setup</a><span>sha256:%s</span></li></ul>",
             tag, sha, url, sha);
}

static int upd_web_fake_get(void *user, const char *url, unsigned long long max_bytes,
                            yamd_update_progress_fn progress, void *progress_user,
                            yamd_update_cancel_fn cancelled, void *cancel_user,
                            unsigned char **data, size_t *len, char *err, size_t err_cap) {
    upd_web_fake *w = (upd_web_fake *)user;
    static const char latest_html[] =
        "<html><a href=\"/lichuhui/YaMD/releases/tag/v0.0.1\">old</a>"
        "<include-fragment src=\"https://github.com/lichuhui/YaMD/releases/expanded_assets/v0.9.0\">"
        "</include-fragment></html>";
    (void)progress; (void)progress_user; (void)cancelled; (void)cancel_user;
    (void)max_bytes;
    *data = NULL;
    *len = 0;
    if (err && err_cap) err[0] = '\0';
    if (strcmp(url, YAMD_UPDATE_API_URL) == 0) {
        w->api_calls++;
        if (err && err_cap) {
            snprintf(err, err_cap, "%s",
                     w->api_err_403 ? "GitHub API rate limit exceeded (HTTP 403)"
                                    : "server returned HTTP 500");
        }
        return -1;
    }
    if (strcmp(url, YAMD_UPDATE_LATEST_WEB_URL) == 0) {
        w->latest_calls++;
        if (w->fail_latest) {
            if (err && err_cap) snprintf(err, err_cap, "offline");
            return -1;
        }
        return upd_reply_copy((const unsigned char *)latest_html, sizeof latest_html - 1, data, len);
    }
    if (strcmp(url, "https://github.com/lichuhui/YaMD/releases/expanded_assets/v0.9.0") == 0) {
        w->assets_calls++;
        return upd_reply_copy((const unsigned char *)w->assets_html, strlen(w->assets_html), data, len);
    }
    if (strcmp(url, "https://github.com/lichuhui/YaMD/releases/download/v0.9.0/"
               "YaMD-0.9.0-win64-setup.exe") == 0) {
        w->download_calls++;
        return upd_reply_copy((const unsigned char *)k_asset, sizeof k_asset - 1, data, len);
    }
    if (err && err_cap) snprintf(err, err_cap, "unexpected URL");
    return -1;
}

static void case_check_and_download(void) {
    /* FR-SYS-005 */
    char dir[1024], dest[1200], part[1300], out[512], err[256], sha[65], path_out[1200];
    char json[2048];
    yamd_update_info info, parsed;
    yamd_update_net net;
    upd_fake fake;
    upd_progress_probe prog;
    upd_cancel_probe cancel;
    size_t n = 0;
    FILE *f;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    yamd_sha256_hex(k_asset, sizeof k_asset - 1, sha);
    upd_fake_release(&fake, "v0.2.0", "YaMD-0.2.0-win64-setup.exe",
                     "https://example.invalid/YaMD-0.2.0-win64-setup.exe", sha, 1, 1);
    memset(&net, 0, sizeof net);
    net.get = upd_fake_get;
    net.user = &fake;

    /* Check fetches the API URL with the JSON size bound. */
    err[0] = '\0';
    memset(&info, 0, sizeof info);
    YAMD_CHECK_INT(yamd_update_check(&net, &info, err, sizeof err), 1);
    YAMD_CHECK_INT(fake.calls, 1);
    YAMD_CHECK_STR(fake.seen_url, YAMD_UPDATE_API_URL);
    YAMD_CHECK_INT(fake.max_bytes, YAMD_UPDATE_MAX_JSON);
    YAMD_CHECK_STR(info.version, "0.2.0");

    /* Transport error text is passed through; an empty one gets the default. */
    fake.calls = 0;
    fake.fail = 1;
    snprintf(fake.err, sizeof fake.err, "network down");
    YAMD_CHECK_INT(yamd_update_check(&net, &info, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "network down");
    fake.err[0] = '\0';
    fake.fail_empty = 1;
    YAMD_CHECK_INT(yamd_update_check(&net, &info, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "could not check for updates");
    fake.fail_empty = 0;
    fake.fail = 0;
    snprintf(fake.release_json, sizeof fake.release_json, "not json");
    YAMD_CHECK_INT(yamd_update_check(&net, &info, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "invalid update information");
    upd_fake_release(&fake, "v0.2.0", "YaMD-0.2.0-win64-setup.exe",
                     "https://example.invalid/YaMD-0.2.0-win64-setup.exe", sha, 1, 1);
    net.user = &fake;
    YAMD_CHECK_INT(yamd_update_check(&net, &info, err, sizeof err), 1);

    /* Destination path: config dir/updates/<asset base name>. */
    YAMD_CHECK_INT(yamd_update_download_path("a/b/config.jsonc", &info, path_out,
                                             sizeof path_out),
                   1);
    YAMD_CHECK_STR(path_out, "a/b/updates/YaMD-0.2.0-win64-setup.exe");
    YAMD_CHECK_INT(yamd_update_download_path("C:\\cfg\\config.jsonc", &info, path_out,
                                             sizeof path_out),
                   1);
    YAMD_CHECK_STR(path_out, "C:\\cfg\\updates\\YaMD-0.2.0-win64-setup.exe");
    {
        yamd_update_info weird = info;
        snprintf(weird.asset_name, sizeof weird.asset_name, "../../evil name.exe");
        YAMD_CHECK_INT(yamd_update_download_path("cfg/config.jsonc", &weird, path_out,
                                                 sizeof path_out),
                       1);
        YAMD_CHECK_STR(path_out, "cfg/updates/evilname.exe");
        weird.asset_name[0] = '\0';
        YAMD_CHECK_INT(yamd_update_download_path("cfg/config.jsonc", &weird, path_out,
                                                 sizeof path_out),
                       1);
        YAMD_CHECK(strstr(path_out, "cfg/updates/update-0.2.0.exe") != NULL);
    }
    YAMD_CHECK_INT(yamd_update_download_path("cfg/config.jsonc", &info, path_out, 8), 0);

    /* Successful download: progress reaches the full size, file is written
     * atomically and no .part remains. */
    snprintf(dest, sizeof dest, "%s/updates/setup.exe", dir);
    snprintf(part, sizeof part, "%s.part", dest);
    upd_fake_release(&fake, "v0.2.0", "YaMD-0.2.0-win64-setup.exe",
                     "https://example.invalid/YaMD-0.2.0-win64-setup.exe", sha, 1, 1);
    net.user = &fake;
    fake.calls = 0;
    memset(&prog, 0, sizeof prog);
    err[0] = '\0';
    YAMD_CHECK_INT(yamd_update_download(&net, &info, dest, upd_progress_cb, &prog, NULL, NULL, err,
                                        sizeof err),
                   1);
    YAMD_CHECK_STR(err, "");
    YAMD_CHECK_INT(fake.calls, 1);
    YAMD_CHECK_STR(fake.seen_url, "https://example.invalid/YaMD-0.2.0-win64-setup.exe");
    YAMD_CHECK_INT(fake.max_bytes, YAMD_UPDATE_MAX_ASSET);
    YAMD_CHECK(prog.calls > 0);
    YAMD_CHECK_INT((int)prog.last_received, sizeof k_asset - 1);
    YAMD_CHECK_INT((int)prog.last_total, sizeof k_asset - 1);
    YAMD_CHECK_INT(upd_read_file(dest, out, sizeof out, &n), 1);
    YAMD_CHECK_INT((int)n, sizeof k_asset - 1);
    YAMD_CHECK(memcmp(out, k_asset, sizeof k_asset - 1) == 0);
    YAMD_CHECK_FALSE(yamd_path_exists(part));

    /* A failed download leaves an existing destination untouched and no temp. */
    upd_fake_release(&fake, "v0.2.0", "YaMD-0.2.0-win64-setup.exe",
                     "https://example.invalid/YaMD-0.2.0-win64-setup.exe", sha, 1, 1);
    fake.asset = (const unsigned char *)"MZ-tampered-installer-payload-9876543210";
    fake.asset_len = sizeof k_asset - 1;
    net.user = &fake;
    err[0] = '\0';
    YAMD_CHECK_INT(yamd_update_download(&net, &info, dest, NULL, NULL, NULL, NULL, err,
                                        sizeof err),
                   0);
    YAMD_CHECK_STR(err, "the downloaded update failed verification");
    YAMD_CHECK_INT(upd_read_file(dest, out, sizeof out, &n), 1);
    YAMD_CHECK(memcmp(out, k_asset, sizeof k_asset - 1) == 0);
    YAMD_CHECK_FALSE(yamd_path_exists(part));

    /* Wrong size is refused before hashing. */
    {
        yamd_update_info wrong = info;
        upd_fake_release(&fake, "v0.2.0", "YaMD-0.2.0-win64-setup.exe",
                         "https://example.invalid/YaMD-0.2.0-win64-setup.exe", sha, 1, 0);
        net.user = &fake;
        wrong.asset_size = info.asset_size + 5;
        err[0] = '\0';
        YAMD_CHECK_INT(yamd_update_download(&net, &wrong, dest, NULL, NULL, NULL, NULL, err,
                                            sizeof err),
                       0);
        YAMD_CHECK_STR(err, "the downloaded update has an unexpected size");
    }
    /* Missing checksum and missing asset are refused before touching the net. */
    {
        yamd_update_info nosha = info;
        yamd_update_info noasset;
        nosha.asset_sha256[0] = '\0';
        fake.calls = 0;
        err[0] = '\0';
        YAMD_CHECK_INT(yamd_update_download(&net, &nosha, dest, NULL, NULL, NULL, NULL, err,
                                            sizeof err),
                       0);
        YAMD_CHECK_STR(err, "the update has no checksum");
        memset(&noasset, 0, sizeof noasset);
        err[0] = '\0';
        YAMD_CHECK_INT(yamd_update_download(&net, &noasset, dest, NULL, NULL, NULL, NULL, err,
                                            sizeof err),
                       0);
        YAMD_CHECK_STR(err, "no installer is available for this release");
        YAMD_CHECK_INT(fake.calls, 0);
    }
    /* A transport failure is reported without writing. */
    {
        char fresh[1200];
        snprintf(fresh, sizeof fresh, "%s/updates/fresh.exe", dir);
        upd_fake_release(&fake, "v0.2.0", "YaMD-0.2.0-win64-setup.exe",
                         "https://example.invalid/YaMD-0.2.0-win64-setup.exe", sha, 1, 1);
        fake.fail_asset = 1;
        net.user = &fake;
        err[0] = '\0';
        YAMD_CHECK_INT(yamd_update_download(&net, &info, fresh, NULL, NULL, NULL, NULL, err,
                                            sizeof err),
                       0);
        YAMD_CHECK_STR(err, "network down");
        YAMD_CHECK_FALSE(yamd_path_exists(fresh));
        YAMD_CHECK_FALSE(yamd_path_exists(part));
        fake.fail_asset = 0;
    }
    /* Cancellation during the transfer: "cancelled", nothing written. */
    {
        char fresh[1200];
        snprintf(fresh, sizeof fresh, "%s/updates/cancelled.exe", dir);
        upd_fake_release(&fake, "v0.2.0", "YaMD-0.2.0-win64-setup.exe",
                         "https://example.invalid/YaMD-0.2.0-win64-setup.exe", sha, 1, 1);
        fake.check_cancel = 1;
        memset(&cancel, 0, sizeof cancel);
        cancel.at = 2;
        net.user = &fake;
        err[0] = '\0';
        YAMD_CHECK_INT(yamd_update_download(&net, &info, fresh, NULL, NULL, upd_cancel_cb, &cancel,
                                            err, sizeof err),
                       0);
        YAMD_CHECK_STR(err, "cancelled");
        YAMD_CHECK_FALSE(yamd_path_exists(fresh));
        fake.check_cancel = 0;
    }
    /* A getter reporting "cancelled" maps to the same sentinel. */
    {
        upd_fake_release(&fake, "v0.2.0", "YaMD-0.2.0-win64-setup.exe",
                         "https://example.invalid/YaMD-0.2.0-win64-setup.exe", sha, 1, 1);
        fake.fail_asset = 1;
        snprintf(fake.err, sizeof fake.err, "cancelled");
        net.user = &fake;
        err[0] = '\0';
        YAMD_CHECK_INT(yamd_update_download(&net, &info, dest, NULL, NULL, NULL, NULL, err,
                                            sizeof err),
                       0);
        YAMD_CHECK_STR(err, "cancelled");
        fake.fail_asset = 0;
        fake.err[0] = '\0';
    }

    /* verify_file checks an existing installer against size and checksum. */
    YAMD_CHECK_INT(yamd_update_verify_file(dest, &info, err, sizeof err), 1);
    {
        yamd_update_info wrong = info;
        wrong.asset_size = info.asset_size + 1;
        YAMD_CHECK_INT(yamd_update_verify_file(dest, &wrong, err, sizeof err), 0);
        YAMD_CHECK_STR(err, "the downloaded update has an unexpected size");
        wrong = info;
        wrong.asset_sha256[0] = wrong.asset_sha256[0] == '0' ? '1' : '0';
        YAMD_CHECK_INT(yamd_update_verify_file(dest, &wrong, err, sizeof err), 0);
        YAMD_CHECK_STR(err, "the downloaded update failed verification");
        wrong.asset_sha256[0] = '\0';
        YAMD_CHECK_INT(yamd_update_verify_file(dest, &wrong, err, sizeof err), 0);
        YAMD_CHECK_STR(err, "the update has no checksum");
    }
    err[0] = '\0';
    YAMD_CHECK_INT(yamd_update_verify_file("Z:/definitely/missing.exe", &info, err, sizeof err),
                   0);
    YAMD_CHECK_STR(err, "the update file is missing");
    snprintf(json, sizeof json, "%s/updates", dir);
    err[0] = '\0';
    YAMD_CHECK_INT(yamd_update_verify_file(json, &info, err, sizeof err), 0);
    YAMD_CHECK_STR(err, "the update file is missing");

    /* A release without an installer asset parses but cannot be downloaded. */
    upd_fake_release(&fake, "v0.2.0", NULL, NULL, "", 0, 0);
    net.user = &fake;
    YAMD_CHECK_INT(yamd_update_check(&net, &parsed, err, sizeof err), 1);
    YAMD_CHECK_INT(parsed.has_asset, 0);

    /* Invalid URLs are refused before any socket is opened. */
    {
        unsigned char *udata = NULL;
        size_t ulen = 0;
        err[0] = '\0';
        YAMD_CHECK_INT(yamd_update_get_http(NULL, "ftp://example.invalid/x", 1024, NULL, NULL,
                                            NULL, NULL, &udata, &ulen, err, sizeof err),
                       -1);
        YAMD_CHECK_FALSE(udata != NULL);
    }
#if defined(_WIN32)
    YAMD_CHECK_STR(err, "invalid update information");
#else
    YAMD_CHECK_STR(err, "updates are not available on this platform");
#endif
    /* Starting an installer that is missing or not an .exe fails cleanly. */
    {
        char note[1200];
        err[0] = '\0';
        YAMD_CHECK_INT(yamd_update_apply("Z:/definitely/missing/setup.exe", err, sizeof err), 0);
#if defined(_WIN32)
        YAMD_CHECK_STR(err, "cannot start the update installer");
#else
        YAMD_CHECK_STR(err, "updates are not available on this platform");
#endif
        snprintf(note, sizeof note, "%s/not-an-installer.txt", dir);
        upd_write_file(note, "text");
        err[0] = '\0';
        YAMD_CHECK_INT(yamd_update_apply(note, err, sizeof err), 0);
#if defined(_WIN32)
        YAMD_CHECK_STR(err, "cannot start the update installer");
#else
        YAMD_CHECK_STR(err, "updates are not available on this platform");
#endif
    }

    /* API HTTP 403 rate limit falls back to non-API web pages, then downloads
     * from the release asset URL and still verifies SHA-256. */
    {
        upd_web_fake wf;
        char web_dest[1200], web_buf[512];
        size_t web_n = 0;
        upd_web_fake_init(&wf, "v0.9.0", sha);
        net.get = upd_web_fake_get;
        net.user = &wf;
        err[0] = '\0';
        memset(&info, 0, sizeof info);
        YAMD_CHECK_INT(yamd_update_check(&net, &info, err, sizeof err), 1);
        YAMD_CHECK_STR(err, "");
        YAMD_CHECK_INT(wf.api_calls, 1);
        YAMD_CHECK_INT(wf.latest_calls, 1);
        YAMD_CHECK_INT(wf.assets_calls, 1);
        YAMD_CHECK_STR(info.version, "0.9.0");
        YAMD_CHECK_STR(info.tag, "v0.9.0");
        YAMD_CHECK_INT(info.has_asset, 1);
        YAMD_CHECK_STR(info.asset_sha256, sha);
        YAMD_CHECK_STR(info.asset_url,
                       "https://github.com/lichuhui/YaMD/releases/download/v0.9.0/"
                       "YaMD-0.9.0-win64-setup.exe");
        snprintf(web_dest, sizeof web_dest, "%s/web-setup.exe", dir);
        YAMD_CHECK_INT(yamd_update_download(&net, &info, web_dest, NULL, NULL, NULL, NULL,
                                            err, sizeof err), 1);
        YAMD_CHECK_INT(wf.download_calls, 1);
        YAMD_CHECK_INT(upd_read_file(web_dest, web_buf, sizeof web_buf, &web_n), 1);
        YAMD_CHECK_INT((int)web_n, (int)(sizeof k_asset - 1));
        YAMD_CHECK(memcmp(web_buf, k_asset, sizeof k_asset - 1) == 0);

        /* Non-403 API errors do not fall back. */
        memset(&wf, 0, sizeof wf);
        wf.api_err_403 = 0;
        net.user = &wf;
        err[0] = '\0';
        YAMD_CHECK_INT(yamd_update_check(&net, &info, err, sizeof err), 0);
        YAMD_CHECK_STR(err, "server returned HTTP 500");
        YAMD_CHECK_INT(wf.api_calls, 1);
        YAMD_CHECK_INT(wf.latest_calls, 0);

        /* If the web fallback itself is unreachable, the 403 cause stays. */
        upd_web_fake_init(&wf, "v0.9.0", sha);
        wf.fail_latest = 1;
        net.user = &wf;
        err[0] = '\0';
        YAMD_CHECK_INT(yamd_update_check(&net, &info, err, sizeof err), 0);
        YAMD_CHECK(strstr(err, "HTTP 403") != NULL);
        YAMD_CHECK_INT(wf.assets_calls, 0);

        /* A web release without checksum metadata refuses download. */
        upd_web_fake_init(&wf, "v0.9.0", sha);
        wf.assets_html[0] = '\0';
        snprintf(wf.assets_html, sizeof wf.assets_html,
                 "<li><a href=\"/lichuhui/YaMD/releases/download/v0.9.0/"
                 "YaMD-0.9.0-win64-setup.exe\">s</a></li>");
        net.user = &wf;
        YAMD_CHECK_INT(yamd_update_check(&net, &info, err, sizeof err), 1);
        YAMD_CHECK_STR(info.asset_sha256, "");
        err[0] = '\0';
        YAMD_CHECK_INT(yamd_update_download(&net, &info, web_dest, NULL, NULL, NULL, NULL,
                                            err, sizeof err), 0);
        YAMD_CHECK_STR(err, "the update has no checksum");
        YAMD_CHECK_INT(wf.download_calls, 0);
    }

    (void)f;
    yamd_test_temp_cleanup(dir);
}

/* ---- case 4: app flow, dialog, preference and config -------------------- */

typedef struct upd_apply_probe {
    int calls;
    char installer[1024];
} upd_apply_probe;

static int upd_apply_stub(void *user, const char *installer, char *err, size_t err_cap) {
    upd_apply_probe *p = (upd_apply_probe *)user;
    p->calls++;
    do { char *dst_p = p->installer; size_t mn = strlen(installer ? installer : ""); if (mn >= sizeof p->installer) mn = sizeof p->installer - 1; memcpy(dst_p, installer ? installer : "", mn); dst_p[mn] = '\0'; } while (0);
    if (err && err_cap) err[0] = '\0';
    return 1;
}

static int upd_apply_fail_stub(void *user, const char *installer, char *err, size_t err_cap) {
    upd_apply_probe *p = (upd_apply_probe *)user;
    p->calls++;
    do { char *dst_p = p->installer; size_t mn = strlen(installer ? installer : ""); if (mn >= sizeof p->installer) mn = sizeof p->installer - 1; memcpy(dst_p, installer ? installer : "", mn); dst_p[mn] = '\0'; } while (0);
    if (err && err_cap) snprintf(err, err_cap, "cannot start the update installer");
    return 0;
}

static void upd_frame(yamd_app *app, yamd_ui *ui, int n) {
    int i;
    for (i = 0; i < n; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(app, ui);
        yamd_ui_end(ui);
    }
}

static void upd_click_at(yamd_app *app, yamd_ui *ui, float x, float y) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_mouse_move(ctx, x, y);
    upd_frame(app, ui, 2);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    upd_frame(app, ui, 1);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    upd_frame(app, ui, 1);
}

static cui_rect upd_dialog_rect(yamd_ui *ui, const char *title) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_id dlg = cui_make_id(ctx, title) ^ 0xD1A106u;
    return cui_get_rect(ctx, dlg ^ 0x9A4Eu);
}

static cui_rect upd_control_rect(yamd_ui *ui, const char *title, const char *id_str) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id_int(ctx, (int)(cui_make_id(ctx, title) ^ 0xD1A106u));
    cui_push_id(ctx, "update");
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str));
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

static void upd_click_button(yamd_app *app, yamd_ui *ui, const char *title, const char *label) {
    cui_rect r = upd_control_rect(ui, title, label);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f) upd_click_at(app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
}

/* Preferences dialog helpers (title "Preferences", scope "preferences"). */
static void upd_pref_frame_n(yamd_app *app, yamd_ui *ui, int n) { upd_frame(app, ui, n); }

static cui_rect upd_pref_rect(yamd_ui *ui, const char *id_str, unsigned xor_salt) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id_int(ctx, (int)(cui_make_id(ctx, "Preferences") ^ 0xD1A106u));
    cui_push_id(ctx, "preferences");
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str) ^ xor_salt);
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return r;
}

static void upd_pref_click(yamd_app *app, yamd_ui *ui, const char *id_str, unsigned xor_salt) {
    cui_rect r = upd_pref_rect(ui, id_str, xor_salt);
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f && r.h > 0.0f) upd_click_at(app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
}

static void upd_write_file(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    YAMD_CHECK(f != NULL);
    if (!f) return;
    (void)fwrite(text, 1, strlen(text), f);
    (void)fclose(f);
}

static void upd_app_start(yamd_app *app, const char *cfg) {
    yamd_app_init(app);
    app->shell.render = 0;
    do { char *dst_p = app->settings_path; size_t mn = strlen(cfg); if (mn >= sizeof app->settings_path) mn = sizeof app->settings_path - 1; memcpy(dst_p, cfg, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_app_start(app, NULL), 1);
}

static void case_app_update_flow(void) {
    /* FR-SYS-005 */
    char dir[1024], cfg[1100], sha[65], expected_dest[1200], out[512], text[4096];
    size_t n = 0;
    yamd_ui *ui;
    yamd_app app;
    upd_fake fake;
    upd_apply_probe apply;
    yamd_settings loaded;
    cui_rect panel, btn;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cfg, sizeof cfg, "%s/config.jsonc", dir);
    yamd_sha256_hex(k_asset, sizeof k_asset - 1, sha);
    snprintf(expected_dest, sizeof expected_dest, "%s/updates/YaMD-9.9.9-win64-setup.exe", dir);

    ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (ui) {
        /* Manual check: the startup check is disabled by default. */
        upd_fake_release(&fake, "v9.9.9", "YaMD-9.9.9-win64-setup.exe",
                         "https://example.invalid/YaMD-9.9.9-win64-setup.exe", sha, 1, 1);
        upd_app_start(&app, cfg);
        yamd_app_set_update_net(&app, upd_fake_get, &fake);
        memset(&apply, 0, sizeof apply);
        yamd_app_set_update_apply(&app, upd_apply_stub, &apply);
        YAMD_CHECK_INT(app.settings.auto_update, 0);
        YAMD_CHECK_FALSE(app.shell.update_open);
        upd_frame(&app, ui, 3);
        YAMD_CHECK_INT(fake.calls, 0);

        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_CHECK_UPDATE), 1);
        YAMD_CHECK(app.shell.update_open);
        YAMD_CHECK_INT(app.shell.update_state, YAMD_UPDATE_UI_CHECKING);
        YAMD_CHECK_STR(app.shell.update_message, "Checking for updates...");
        /* The modal blocks the other dialogs and commands. */
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 0);
        YAMD_CHECK_FALSE(app.shell.preferences_open);
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_ABOUT), 0);
        YAMD_CHECK_FALSE(app.shell.about_open);
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_CHECK_UPDATE), 0);

        yamd_app_flush_update(&app);
        YAMD_CHECK_INT(app.shell.update_state, YAMD_UPDATE_UI_AVAILABLE);
        YAMD_CHECK_STR(app.shell.update_version, "9.9.9");
        YAMD_CHECK(strstr(app.shell.update_notes, "## Changes") != NULL);
        YAMD_CHECK(strstr(app.shell.update_notes, "- Fixed **bugs**") != NULL);
        YAMD_CHECK_INT(app.shell.update_can_download, 1);
        YAMD_CHECK_STR(app.shell.update_message, "");
        YAMD_CHECK_INT(app.update_job == NULL, 1);

        /* The dialog renders with the release button and Close. */
        upd_frame(&app, ui, 3);
        panel = upd_dialog_rect(ui, "Check for Updates");
        YAMD_CHECK(panel.w > 0.0f && panel.h > 0.0f);
        YAMD_CHECK_NEAR((double)panel.w, 520.0, 2.0);
        btn = upd_control_rect(ui, "Check for Updates", "Download Update");
        YAMD_CHECK(btn.w > 0.0f && btn.h > 0.0f);
        YAMD_CHECK(upd_control_rect(ui, "Check for Updates", "Close").w > 0.0f);

        /* Download while the server hangs; Cancel returns to the release view
         * with the installer absent. */
        fake.hold_ms = 2000;
        upd_click_button(&app, ui, "Check for Updates", "Download Update");
        YAMD_CHECK_INT(app.shell.update_state, YAMD_UPDATE_UI_DOWNLOADING);
        YAMD_CHECK(app.shell.update_progress >= 0.0);
        upd_frame(&app, ui, 1);
        YAMD_CHECK(upd_control_rect(ui, "Check for Updates", "Cancel").w > 0.0f);
        app.shell.update_cancel_pending = 1;
        upd_frame(&app, ui, 1);
        yamd_app_flush_update(&app);
        YAMD_CHECK_INT(app.shell.update_state, YAMD_UPDATE_UI_AVAILABLE);
        YAMD_CHECK_STR(app.shell.update_message, "The update download was cancelled.");
        YAMD_CHECK_FALSE(yamd_path_exists(expected_dest));
        YAMD_CHECK_INT(fake.gave_up, 1);

        /* Download again, this time completing: the installer is written and
         * verified, and the dialog offers Restart and Install. */
        fake.hold_ms = 0;
        upd_frame(&app, ui, 2);
        upd_click_button(&app, ui, "Check for Updates", "Download Update");
        YAMD_CHECK_INT(app.shell.update_state, YAMD_UPDATE_UI_DOWNLOADING);
        yamd_app_flush_update(&app);
        YAMD_CHECK_INT(app.shell.update_state, YAMD_UPDATE_UI_READY);
        YAMD_CHECK(strstr(app.shell.update_message, "Restart YaMD") != NULL);
        YAMD_CHECK_STR(app.update_installer, expected_dest);
        YAMD_CHECK_INT(upd_read_file(expected_dest, out, sizeof out, &n), 1);
        YAMD_CHECK_INT((int)n, sizeof k_asset - 1);
        YAMD_CHECK(memcmp(out, k_asset, sizeof k_asset - 1) == 0);

        upd_frame(&app, ui, 2);
        YAMD_CHECK(upd_control_rect(ui, "Check for Updates", "Restart and Install").w > 0.0f);
        upd_click_button(&app, ui, "Check for Updates", "Restart and Install");
        YAMD_CHECK_INT(apply.calls, 1);
        YAMD_CHECK_STR(apply.installer, expected_dest);
        YAMD_CHECK_INT(app.quit, 1);
        YAMD_CHECK_FALSE(app.shell.update_open);
        YAMD_CHECK_STR(app.message, "Restarting to install the update...");
        yamd_app_free(&app);

        /* Startup check enabled with an up-to-date feed: silent. */
        upd_write_file(cfg, "{ \"auto_update\": true }\n");
        upd_fake_release(&fake, "v" YAMD_VERSION_STRING, NULL, NULL, "", 0, 0);
        upd_app_start(&app, cfg);
        yamd_app_set_update_net(&app, upd_fake_get, &fake);
        YAMD_CHECK_INT(app.settings.auto_update, 1);
        upd_frame(&app, ui, 1);
        yamd_app_flush_update(&app);
        YAMD_CHECK_INT(fake.calls, 1);
        YAMD_CHECK_FALSE(app.shell.update_open);
        upd_frame(&app, ui, 2);
        YAMD_CHECK_INT(fake.calls, 1); /* checked once per start */
        yamd_app_free(&app);

        /* Startup check with a newer release opens the dialog by itself. */
        upd_fake_release(&fake, "v9.9.9", "YaMD-9.9.9-win64-setup.exe",
                         "https://example.invalid/YaMD-9.9.9-win64-setup.exe", sha, 1, 1);
        upd_app_start(&app, cfg);
        yamd_app_set_update_net(&app, upd_fake_get, &fake);
        upd_frame(&app, ui, 1);
        yamd_app_flush_update(&app);
        YAMD_CHECK_INT(fake.calls, 1);
        upd_frame(&app, ui, 1);
        YAMD_CHECK(app.shell.update_open);
        YAMD_CHECK_INT(app.shell.update_state, YAMD_UPDATE_UI_AVAILABLE);
        YAMD_CHECK_STR(app.shell.update_version, "9.9.9");
        YAMD_CHECK_INT(app.shell.update_can_download, 1);
        yamd_app_free(&app);

        /* Startup check failure stays quiet. */
        upd_fake_release(&fake, "v9.9.9", "YaMD-9.9.9-win64-setup.exe", "", sha, 1, 1);
        fake.fail = 1;
        upd_app_start(&app, cfg);
        yamd_app_set_update_net(&app, upd_fake_get, &fake);
        upd_frame(&app, ui, 1);
        yamd_app_flush_update(&app);
        YAMD_CHECK_FALSE(app.shell.update_open);
        YAMD_CHECK_INT(app.shell.update_state, YAMD_UPDATE_UI_ERROR);
        YAMD_CHECK_STR(app.shell.update_message, "network down");
        /* The failure stayed quiet; a manual check now opens the dialog. */
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_CHECK_UPDATE), 1);
        YAMD_CHECK(app.shell.update_open);
        yamd_app_flush_update(&app);
        YAMD_CHECK_INT(app.shell.update_state, YAMD_UPDATE_UI_ERROR);
        yamd_app_free(&app);

        /* Manual check error → dialog Error state with Try Again. */
        fake.fail = 0;
        snprintf(fake.release_json, sizeof fake.release_json, "{ broken");
        upd_app_start(&app, cfg);
        yamd_app_set_update_net(&app, upd_fake_get, &fake);
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_CHECK_UPDATE), 1);
        yamd_app_flush_update(&app);
        YAMD_CHECK_INT(app.shell.update_state, YAMD_UPDATE_UI_ERROR);
        YAMD_CHECK_STR(app.shell.update_message, "invalid update information");
        upd_frame(&app, ui, 2);
        YAMD_CHECK(upd_control_rect(ui, "Check for Updates", "Try Again").w > 0.0f);
        YAMD_CHECK(upd_control_rect(ui, "Check for Updates", "Close").w > 0.0f);
        yamd_app_free(&app);

        /* Release without a checksum: shown, but Download is not offered. */
        upd_fake_release(&fake, "v9.9.9", "YaMD-9.9.9-win64-setup.exe",
                         "https://example.invalid/YaMD-9.9.9-win64-setup.exe", "", 1, 0);
        upd_write_file(cfg, "{}\n");
        upd_app_start(&app, cfg);
        yamd_app_set_update_net(&app, upd_fake_get, &fake);
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_CHECK_UPDATE), 1);
        yamd_app_flush_update(&app);
        YAMD_CHECK_INT(app.shell.update_state, YAMD_UPDATE_UI_AVAILABLE);
        YAMD_CHECK_INT(app.shell.update_can_download, 0);
        YAMD_CHECK_STR(app.shell.update_message, "the update has no checksum");
        upd_frame(&app, ui, 2);
        YAMD_CHECK(upd_control_rect(ui, "Check for Updates", "Close").w > 0.0f);
        yamd_app_free(&app);

        /* The installer helper can refuse to start: the dialog stays open
         * with the error and the app does not quit. */
        upd_fake_release(&fake, "v9.9.9", "YaMD-9.9.9-win64-setup.exe",
                         "https://example.invalid/YaMD-9.9.9-win64-setup.exe", sha, 1, 1);
        upd_write_file(cfg, "{}\n");
        upd_app_start(&app, cfg);
        yamd_app_set_update_net(&app, upd_fake_get, &fake);
        memset(&apply, 0, sizeof apply);
        yamd_app_set_update_apply(&app, upd_apply_fail_stub, &apply);
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_CHECK_UPDATE), 1);
        yamd_app_flush_update(&app);
        YAMD_CHECK_INT(app.shell.update_state, YAMD_UPDATE_UI_AVAILABLE);
        app.shell.update_download_pending = 1;
        upd_frame(&app, ui, 1);
        yamd_app_flush_update(&app);
        YAMD_CHECK_INT(app.shell.update_state, YAMD_UPDATE_UI_READY);
        app.shell.update_apply_pending = 1;
        upd_frame(&app, ui, 1);
        YAMD_CHECK_INT(apply.calls, 1);
        YAMD_CHECK_INT(app.quit, 0);
        YAMD_CHECK_INT(app.shell.update_state, YAMD_UPDATE_UI_ERROR);
        YAMD_CHECK_STR(app.shell.update_message, "cannot start the update installer");
        YAMD_CHECK(app.shell.update_open);
        yamd_app_free(&app);

        /* Preferences General page: the automatic check switch saves
         * auto_update and writes it to config.jsonc; Close discards it. */
        upd_write_file(cfg, "{}\n");
        upd_fake_release(&fake, "v" YAMD_VERSION_STRING, NULL, NULL, "", 0, 0);
        upd_app_start(&app, cfg);
        yamd_app_set_update_net(&app, upd_fake_get, &fake);
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
        upd_pref_frame_n(&app, ui, 2);
        YAMD_CHECK_FALSE(app.shell.preferences_auto_update);
        YAMD_CHECK(upd_pref_rect(ui, "Check for updates automatically", 0x5D17C002u).w > 0.0f);
        upd_pref_click(&app, ui, "Check for updates automatically", 0x5D17C002u);
        YAMD_CHECK(app.shell.preferences_auto_update);
        upd_pref_click(&app, ui, "Close", 0);
        upd_pref_frame_n(&app, ui, 2);
        YAMD_CHECK_INT(app.settings.auto_update, 0);
        YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_PREFERENCES), 1);
        upd_pref_frame_n(&app, ui, 2);
        YAMD_CHECK_FALSE(app.shell.preferences_auto_update);
        upd_pref_click(&app, ui, "Check for updates automatically", 0x5D17C002u);
        upd_pref_click(&app, ui, "Save", 0);
        upd_pref_frame_n(&app, ui, 2);
        YAMD_CHECK_FALSE(app.shell.preferences_open);
        YAMD_CHECK_INT(app.settings.auto_update, 1);
        YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
        YAMD_CHECK_INT(loaded.auto_update, 1);
        /* Saving switched the automatic check on: the next frame runs it.
         * The check runs on a worker thread; join it before counting calls. */
        upd_frame(&app, ui, 2);
        yamd_app_flush_update(&app);
        YAMD_CHECK_INT(fake.calls, 1);
        YAMD_CHECK_FALSE(app.shell.update_open);
        yamd_app_free(&app);

        /* Settings round trip and defaults for auto_update. */
        yamd_settings_defaults(&loaded);
        YAMD_CHECK_INT(loaded.auto_update, 0);
        snprintf(text, sizeof text, "{ \"auto_update\": true, \"restore_session\": false }\n");
        upd_write_file(cfg, text);
        YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 1);
        YAMD_CHECK_INT(loaded.auto_update, 1);
        YAMD_CHECK_INT(loaded.restore_session, 0);
        YAMD_CHECK_INT(yamd_settings_save(&loaded, cfg), 1);
        YAMD_CHECK_INT(upd_read_file(cfg, text, sizeof text - 1, &n), 1);
        text[n] = '\0';
        YAMD_CHECK(strstr(text, "\"auto_update\": true") != NULL);
        snprintf(text, sizeof text, "{ \"auto_update\": \"yes\" }\n");
        upd_write_file(cfg, text);
        YAMD_CHECK_INT(yamd_settings_load(&loaded, cfg), 0);

        yamd_ui_destroy(ui);
    }
    yamd_test_temp_cleanup(dir);
}

static const yamd_test_case k_cases[] = {
    { "TC-UPD-001", "自动更新：SHA-256 向量（含分块流式）与语义版本比较", 4, case_sha_and_version },
    { "TC-UPD-002", "自动更新：GitHub Release JSON 解析（资产选择/digest/转义/Unicode/非法与超长拒绝）", 4,
      case_parse_release },
    { "TC-UPD-003", "自动更新：注入网络层检查、下载（进度/校验/大小/取消/错误透传）、原子落盘与文件校验", 4,
      case_check_and_download },
    { "TC-UPD-004", "自动更新：设置开关与 config 读写、帮助菜单命令与弹窗状态机（检查/可用/下载/取消/就绪/错误/重试）、重启安装退出、自动检查静默与提醒、偏好设置开关", 4,
      case_app_update_flow }
};

const yamd_test_suite yamd_suite_update = {
    "update", k_cases, (int)(sizeof k_cases / sizeof k_cases[0])
};
