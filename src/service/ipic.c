#include "service/ipic.h"
#include "service/i18n.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  define WIN32_LEAN_AND_MEAN
#  include <winsock2.h>
#  include <ws2tcpip.h>
#else
#  include <arpa/inet.h>
#  include <netinet/in.h>
#  include <sys/select.h>
#  include <sys/socket.h>
#  include <sys/time.h>
#  include <sys/wait.h>
#  include <time.h>
#  include <unistd.h>
#endif

#if defined(_WIN32)
typedef SOCKET ipic_sock;
#  define IPIC_INVALID INVALID_SOCKET
static void ipic_close(ipic_sock s) {
    if (s != INVALID_SOCKET) (void)closesocket(s);
}
#else
typedef int ipic_sock;
#  define IPIC_INVALID (-1)
static void ipic_close(ipic_sock s) {
    if (s >= 0) (void)close(s);
}
#endif

static yamd_ipic_launch_fn g_ipic_launch;
static void *g_ipic_launch_user;

void yamd_ipic_set_launcher(yamd_ipic_launch_fn fn, void *user) {
    g_ipic_launch = fn;
    g_ipic_launch_user = fn ? user : NULL;
}

int yamd_ipic_available(void) {
#if defined(__APPLE__)
    return 1;
#else
    return 0;
#endif
}

static long ipic_now_ms(void) {
#if defined(_WIN32)
    return (long)GetTickCount();
#else
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (long)((long long)tv.tv_sec * 1000 + tv.tv_usec / 1000);
#endif
}

static int ipic_wsa_ready(char *err, size_t err_cap) {
#if defined(_WIN32)
    static int started = 0;
    if (!started) {
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
            if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("cannot start the local socket service"));
            return 0;
        }
        started = 1;
    }
#else
    (void)err;
    (void)err_cap;
#endif
    return 1;
}

int yamd_ipic_urlencode(const char *path, char *out, size_t cap) {
    static const char kHex[] = "0123456789ABCDEF";
    const unsigned char *p = (const unsigned char *)(path ? path : "");
    size_t used = 0;
    if (!out || cap == 0) return 0;
    out[0] = '\0';
    for (; *p; p++) {
        unsigned char c = *p;
        int keep = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                   c == '-' || c == '.' || c == '_' || c == '~' || c == '/';
        if (keep) {
            if (used + 1 >= cap) return 0;
            out[used++] = (char)c;
        } else {
            if (used + 3 >= cap) return 0;
            out[used++] = '%';
            out[used++] = kHex[(c >> 4) & 0x0F];
            out[used++] = kHex[c & 0x0F];
        }
    }
    out[used] = '\0';
    return 1;
}

int yamd_ipic_build_url(const char *path, const char *callback_url, char *out, size_t cap) {
    char encoded[3072];
    int n;
    if (!out || cap == 0) return 0;
    out[0] = '\0';
    if (!yamd_ipic_urlencode(path, encoded, sizeof encoded)) return 0;
    n = snprintf(out, cap, "iPic:///upload?filePath=%s&callback=%s", encoded,
                 callback_url ? callback_url : "");
    if (n < 0 || (size_t)n >= cap) {
        out[0] = '\0';
        return 0;
    }
    return 1;
}

static int ipic_wait_readable(ipic_sock s, int wait_ms) {
    fd_set rd;
    struct timeval tv;
    int n;
    FD_ZERO(&rd);
    FD_SET(s, &rd);
    tv.tv_sec = wait_ms / 1000;
    tv.tv_usec = (wait_ms % 1000) * 1000;
#if defined(_WIN32)
    n = select(0, &rd, NULL, NULL, &tv);
#else
    n = select(s + 1, &rd, NULL, NULL, &tv);
#endif
    return n > 0;
}

static int ipic_hex(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Extracts the `url` query parameter from the HTTP request line. */
static int ipic_extract_url(const char *request, size_t len, char *out, size_t cap) {
    const char *end = request + len, *p, *line_end, *q;
    size_t used = 0;
    if (!out || cap == 0) return 0;
    out[0] = '\0';
    line_end = request;
    while (line_end < end && *line_end != '\r' && *line_end != '\n') line_end++;
    p = request;
    while (p + 4 <= line_end) {
        if (p[0] == 'u' && p[1] == 'r' && p[2] == 'l' && p[3] == '=' &&
            (p == request || p[-1] == '?' || p[-1] == '&')) {
            p += 4;
            for (q = p; q < line_end && *q != '&' && *q != ' '; q++) {
                unsigned char c = (unsigned char)*q;
                if (c == '%' && q + 2 < line_end) {
                    int hi = ipic_hex((unsigned char)q[1]);
                    int lo = ipic_hex((unsigned char)q[2]);
                    if (hi >= 0 && lo >= 0) {
                        c = (unsigned char)((hi << 4) | lo);
                        q += 2;
                    }
                }
                if (used + 1 >= cap) return 0;
                out[used++] = (char)c;
            }
            out[used] = '\0';
            return used > 0;
        }
        p++;
    }
    return 0;
}

static void ipic_send_response(ipic_sock client) {
    static const char kBody[] =
        "<!doctype html><meta charset=\"utf-8\"><title>iPic upload</title>"
        "<body>iPic upload received. You can close this tab.</body>";
    char response[512];
    int n = snprintf(response, sizeof response,
                     "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n"
                     "Content-Length: %u\r\nConnection: close\r\n\r\n%s",
                     (unsigned)strlen(kBody), kBody);
    if (n > 0) {
        size_t sent = 0, total = (size_t)n;
        while (sent < total) {
#if defined(_WIN32)
            int got = send(client, response + sent, (int)(total - sent), 0);
#else
            ssize_t got = send(client, response + sent, total - sent, 0);
#endif
            if (got <= 0) break;
            sent += (size_t)got;
        }
    }
}

static int ipic_default_launch(const char *url, char *err, size_t err_cap) {
#if defined(__APPLE__)
    pid_t pid = fork();
    int status = 0;
    if (pid < 0) {
        if (err && err_cap) snprintf(err, err_cap, YAMD_T("cannot start iPic: %s"), strerror(errno));
        return -1;
    }
    if (pid == 0) {
        execl("/usr/bin/open", "open", "-g", url, (char *)NULL);
        _exit(127);
    }
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("cannot start iPic"));
            return -1;
        }
    }
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) return 0;
    if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("cannot open the iPic URL scheme"));
    return -1;
#else
    (void)url;
    if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("iPic is only available on macOS"));
    return -1;
#endif
}

int yamd_ipic_upload(const char *file_path, char *out, size_t out_cap, char *err, size_t err_cap,
                     int timeout_ms, yamd_process_cancel_fn cancelled, void *cancel_user) {
    ipic_sock server = IPIC_INVALID, client = IPIC_INVALID;
    struct sockaddr_in addr;
    int port = 0, rc = -1;
    char callback[128], url[4096], request[4096];
    size_t used = 0;
    long start_ms, deadline;
#if defined(_WIN32)
    int addr_len = sizeof addr;
#else
    socklen_t addr_len = sizeof addr;
#endif

    if (out && out_cap) out[0] = '\0';
    if (err && err_cap) err[0] = '\0';
    if (!file_path || !file_path[0]) {
        if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("no image path"));
        return -1;
    }
    if (!ipic_wsa_ready(err, err_cap)) return -1;
    server = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (server == IPIC_INVALID) {
        if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("cannot create the iPic callback socket"));
        return -1;
    }
    {
        int yes = 1;
        (void)setsockopt(server, SOL_SOCKET, SO_REUSEADDR, (const char *)&yes, sizeof yes);
    }
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (bind(server, (struct sockaddr *)&addr, (int)sizeof addr) != 0 || listen(server, 4) != 0 ||
        getsockname(server, (struct sockaddr *)&addr, &addr_len) != 0) {
        if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("cannot listen for the iPic callback"));
        ipic_close(server);
        return -1;
    }
    port = (int)ntohs(addr.sin_port);
    snprintf(callback, sizeof callback, "http://127.0.0.1:%d/ipic-result", port);
    if (!yamd_ipic_build_url(file_path, callback, url, sizeof url)) {
        if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("the image path is too long for iPic"));
        ipic_close(server);
        return -1;
    }
    if (g_ipic_launch) {
        if (g_ipic_launch(g_ipic_launch_user, url, err, err_cap) != 0) {
            if (err && err_cap && !err[0]) snprintf(err, err_cap, "%s", YAMD_T("cannot start iPic"));
            ipic_close(server);
            return -1;
        }
    } else if (ipic_default_launch(url, err, err_cap) != 0) {
        ipic_close(server);
        return -1;
    }

    start_ms = ipic_now_ms();
    deadline = timeout_ms > 0 ? start_ms + timeout_ms : 0;
    for (;;) {
        if (cancelled && cancelled(cancel_user)) {
            if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("iPic upload cancelled"));
            goto done;
        }
        if (ipic_wait_readable(server, 20)) {
            client = accept(server, NULL, NULL);
            if (client != IPIC_INVALID) break;
        }
        if (deadline && ipic_now_ms() >= deadline) {
            if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("iPic upload timed out"));
            goto done;
        }
    }
    ipic_close(server);
    server = IPIC_INVALID;

    while (used + 1 < sizeof request) {
        size_t room;
#if defined(_WIN32)
        int got;
#else
        ssize_t got;
#endif
        if (cancelled && cancelled(cancel_user)) {
            if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("iPic upload cancelled"));
            goto done;
        }
        if (!ipic_wait_readable(client, 20)) {
            if (deadline && ipic_now_ms() >= deadline) {
                if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("iPic upload timed out"));
                goto done;
            }
            continue;
        }
        room = sizeof request - 1 - used;
#if defined(_WIN32)
        got = recv(client, request + used, (int)room, 0);
#else
        got = recv(client, request + used, room, 0);
#endif
        if (got <= 0) break;
        used += (size_t)got;
        request[used] = '\0';
        if (strstr(request, "\r\n\r\n") || strstr(request, "\n\n")) break;
    }
    request[used] = '\0';
    ipic_send_response(client);
    ipic_close(client);
    client = IPIC_INVALID;
    if (!ipic_extract_url(request, used, out, out_cap)) {
        if (out && out_cap) out[0] = '\0';
        if (err && err_cap) snprintf(err, err_cap, "%s", YAMD_T("iPic did not return an image address"));
        goto done;
    }
    rc = 0;
done:
    ipic_close(server);
    ipic_close(client);
    return rc;
}
