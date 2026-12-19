/* bard - tiny localhost HTTP backend for the BAR Installer BB10 app.
 * Runs as root; lists .bar files and submits install jobs to the BB10 installer PPS.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <time.h>
#include <ctype.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define LISTEN_PORT 8765
#define MAX_REQ 8192
#define MAX_RESP (256 * 1024)

static const char *scan_dirs[] = {
    "/accounts/1000/shared/downloads",
    "/accounts/1000/shared/misc",
    "/accounts/1000/shared/documents",
    "/accounts/1000/removable/sdcard",
    "/var/rootdata",
    NULL
};

static int has_suffix(const char *s, const char *suf) {
    size_t a = strlen(s), b = strlen(suf);
    return a >= b && strcasecmp(s + a - b, suf) == 0;
}

static int path_is_allowed(const char *p) {
    static const char *prefixes[] = {
        "/accounts/1000/shared/",
        "/accounts/1000/removable/",
        "/var/rootdata/",
        "/sdcard/",
        NULL
    };
    int ok = 0;
    for (int i = 0; prefixes[i]; i++) {
        if (strncmp(p, prefixes[i], strlen(prefixes[i])) == 0) { ok = 1; break; }
    }
    if (!ok) return 0;
    if (strstr(p, "..")) return 0;
    if (!has_suffix(p, ".bar")) return 0;
    return 1;
}

static void url_decode(const char *src, char *dst, size_t dstlen) {
    size_t o = 0;
    for (size_t i = 0; src[i] && o + 1 < dstlen; i++) {
        if (src[i] == '%' && src[i+1] && src[i+2]) {
            int hi = src[i+1], lo = src[i+2];
            int vh = (hi >= '0' && hi <= '9') ? hi - '0' : (tolower(hi) - 'a' + 10);
            int vl = (lo >= '0' && lo <= '9') ? lo - '0' : (tolower(lo) - 'a' + 10);
            if (vh >= 0 && vh < 16 && vl >= 0 && vl < 16) {
                dst[o++] = (char)((vh << 4) | vl);
                i += 2;
                continue;
            }
        }
        if (src[i] == '+') dst[o++] = ' ';
        else dst[o++] = src[i];
    }
    dst[o] = 0;
}

static void log_line(const char *msg) {
    int fd = open("/var/rootdata/bard.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd >= 0) {
        write(fd, msg, strlen(msg));
        write(fd, "\n", 1);
        close(fd);
    }
}

static void send_all(int fd, const char *buf, size_t len) {
    while (len > 0) {
        ssize_t n = write(fd, buf, len);
        if (n <= 0) break;
        buf += n; len -= (size_t)n;
    }
}

static void send_response(int fd, int code, const char *status, const char *body) {
    char hdr[512];
    size_t blen = strlen(body);
    int n = snprintf(hdr, sizeof(hdr),
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: text/plain; charset=utf-8\r\n"
        "Content-Length: %zu\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Connection: close\r\n\r\n", code, status, blen);
    send_all(fd, hdr, (size_t)n);
    send_all(fd, body, blen);
}

static void handle_list(int fd) {
    char *body = malloc(MAX_RESP);
    if (!body) { send_response(fd, 500, "Internal Server Error", "oom"); return; }
    size_t used = 0;
    body[0] = 0;
    int count = 0;
    for (int di = 0; scan_dirs[di] && count < 300; di++) {
        DIR *d = opendir(scan_dirs[di]);
        if (!d) continue;
        struct dirent *de;
        while ((de = readdir(d)) != NULL && count < 300) {
            if (de->d_name[0] == '.') continue;
            if (!has_suffix(de->d_name, ".bar")) continue;
            char full[1024];
            snprintf(full, sizeof(full), "%s/%s", scan_dirs[di], de->d_name);
            struct stat st;
            if (stat(full, &st) != 0 || !S_ISREG(st.st_mode)) continue;
            /* avoid duplicate paths */
            if (strstr(body, full)) continue;
            int n = snprintf(body + used, MAX_RESP - used, "%s\t%s\t%lld\n",
                             full, de->d_name, (long long)st.st_size);
            if (n <= 0 || (size_t)n >= MAX_RESP - used) break;
            used += (size_t)n;
            count++;
        }
        closedir(d);
    }
    send_response(fd, 200, "OK", body);
    free(body);
}

static int write_pps_job(const char *job, const char *barpath) {
    char content[1500];
    int clen = snprintf(content, sizeof(content),
        "action::install\npackage_location::%s\nextras::\n", barpath);
    int fd = open(job, O_WRONLY | O_CREAT | O_TRUNC, 0660);
    if (fd < 0) return -1;
    /* shell does: print "" > job, then print content >> job */
    write(fd, "", 0);
    close(fd);
    fd = open(job, O_WRONLY | O_APPEND | O_CREAT, 0660);
    if (fd < 0) return -1;
    ssize_t n = write(fd, content, (size_t)clen);
    close(fd);
    chown(job, 0, 88);
    chmod(job, 0660);
    return (n == clen) ? 0 : -1;
}

static void handle_install(int fd, const char *query) {
    char qcopy[2048];
    char rawpath[1024];
    char path[1024];
    char body[2048];
    strncpy(qcopy, query ? query : "", sizeof(qcopy) - 1);
    qcopy[sizeof(qcopy) - 1] = 0;
    rawpath[0] = 0;
    char *p = strstr(qcopy, "path=");
    if (p) {
        p += 5;
        char *amp = strchr(p, '&');
        if (amp) *amp = 0;
        strncpy(rawpath, p, sizeof(rawpath) - 1);
        rawpath[sizeof(rawpath) - 1] = 0;
    }
    url_decode(rawpath, path, sizeof(path));
    if (!path[0]) {
        send_response(fd, 400, "Bad Request", "FAIL missing path");
        return;
    }
    if (!path_is_allowed(path)) {
        snprintf(body, sizeof(body), "FAIL path not allowed: %s", path);
        send_response(fd, 403, "Forbidden", body);
        return;
    }
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
        snprintf(body, sizeof(body), "FAIL file not found: %s", path);
        send_response(fd, 404, "Not Found", body);
        return;
    }
    /* copy to a world-readable temp file under /var/rootdata */
    static int seq = 0;
    int mypid = (int)getpid();
    char tmp[256];
    snprintf(tmp, sizeof(tmp), "/var/rootdata/bard_%d_%d.bar", mypid, ++seq);
    int in = open(path, O_RDONLY);
    if (in < 0) {
        snprintf(body, sizeof(body), "FAIL cannot open %s (%s)", path, strerror(errno));
        send_response(fd, 500, "Internal Server Error", body);
        return;
    }
    int out = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (out < 0) {
        close(in);
        snprintf(body, sizeof(body), "FAIL cannot create temp (%s)", strerror(errno));
        send_response(fd, 500, "Internal Server Error", body);
        return;
    }
    char buf[65536];
    ssize_t r;
    int copy_ok = 1;
    while ((r = read(in, buf, sizeof(buf))) > 0) {
        ssize_t off = 0;
        while (off < r) {
            ssize_t w = write(out, buf + off, (size_t)(r - off));
            if (w <= 0) { copy_ok = 0; break; }
            off += w;
        }
        if (!copy_ok) break;
    }
    if (r < 0) copy_ok = 0;
    close(in);
    close(out);
    chmod(tmp, 0666);
    if (!copy_ok) {
        unlink(tmp);
        send_response(fd, 500, "Internal Server Error", "FAIL copy failed");
        return;
    }
    char job[256];
    snprintf(job, sizeof(job), "/pps/system/installer/upd/current/job.bard_%d_%d.bar", mypid, seq);
    if (write_pps_job(job, tmp) != 0) {
        unlink(tmp);
        snprintf(body, sizeof(body), "FAIL cannot submit install job (%s)", strerror(errno));
        send_response(fd, 500, "Internal Server Error", body);
        return;
    }
    char result[512];
    result[0] = 0;
    int waited = 0;
    int done = 0;
    while (waited < 120) {
        sleep(1);
        waited++;
        int jf = open(job, O_RDONLY);
        if (jf >= 0) {
            char jbuf[8192];
            ssize_t n = read(jf, jbuf, sizeof(jbuf) - 1);
            close(jf);
            if (n > 0) {
                jbuf[n] = 0;
                char *ls = strstr(jbuf, "result::");
                if (ls) {
                    ls += 8;
                    char *nl = strchr(ls, '\n');
                    size_t len = nl ? (size_t)(nl - ls) : strlen(ls);
                    if (len >= sizeof(result)) len = sizeof(result) - 1;
                    memcpy(result, ls, len);
                    result[len] = 0;
                    /* trim CR */
                    while (len > 0 && (result[len-1] == '\r' || result[len-1] == ' ')) result[--len] = 0;
                    done = 1;
                    break;
                }
            }
        }
    }
    unlink(job);
    unlink(tmp);
    if (!done) {
        send_response(fd, 200, "OK", "FAIL timeout waiting for installer");
    } else if (strncmp(result, "success", 7) == 0) {
        char *base = strrchr(path, '/');
        snprintf(body, sizeof(body), "OK installed %s", base ? base + 1 : path);
        send_response(fd, 200, "OK", body);
    } else {
        snprintf(body, sizeof(body), "FAIL %s", result);
        send_response(fd, 200, "OK", body);
    }
}

static void handle_client(int cfd) {
    char req[MAX_REQ];
    size_t used = 0;
    while (used + 1 < sizeof(req)) {
        ssize_t n = read(cfd, req + used, sizeof(req) - 1 - used);
        if (n <= 0) break;
        used += (size_t)n;
        req[used] = 0;
        if (strstr(req, "\r\n\r\n") || strstr(req, "\n\n")) break;
    }
    req[used] = 0;
    if (used == 0) return;
    char method[16] = {0}, target[4096] = {0};
    if (sscanf(req, "%15s %4095s", method, target) != 2) {
        send_response(cfd, 400, "Bad Request", "bad request");
        return;
    }
    char *path = target;
    log_line(path);
    char *query = strchr(target, '?');
    if (query) { *query++ = 0; }
    if (strcmp(path, "/list") == 0) {
        handle_list(cfd);
    } else if (strcmp(path, "/install") == 0) {
        handle_install(cfd, query);
    } else if (strcmp(path, "/ping") == 0) {
        send_response(cfd, 200, "OK", "OK");
    } else if (strcmp(path, "/") == 0) {
        send_response(cfd, 200, "OK", "bard: use /list or /install?path=...");
    } else {
        send_response(cfd, 404, "Not Found", "not found");
    }
}

int main(int argc, char **argv) {
    int port = LISTEN_PORT;
    if (argc > 1) port = atoi(argv[1]);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGCHLD, SIG_IGN);
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) { perror("socket"); return 1; }
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(s, (struct sockaddr *)&addr, sizeof(addr)) < 0) { perror("bind"); return 1; }
    if (listen(s, 8) < 0) { perror("listen"); return 1; }
    for (;;) {
        int c = accept(s, NULL, NULL);
        if (c < 0) { if (errno == EINTR) continue; perror("accept"); sleep(1); continue; }
        pid_t pid = fork();
        if (pid == 0) {
            close(s);
            handle_client(c);
            close(c);
            _exit(0);
        }
        close(c);
    }
    return 0;
}
