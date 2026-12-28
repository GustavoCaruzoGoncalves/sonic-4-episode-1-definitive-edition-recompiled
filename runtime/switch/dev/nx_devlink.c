/* See nx_devlink.h. Plain sockets and stdio, so the PC can test it (tests/). */
#include "nx_devlink.h"
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include <zlib.h>

#define CHUNK 0x20000
static const nx_devlink_app* s_app;
static int  s_tcp = -1, s_udp = -1;
static char s_token[65];
static unsigned char s_buffer[0x80000];
static int (*s_stop)(void);

static int send_all(int fd, const void* data, size_t size)
{
    const char* p = data;
    while (size) {
        const ssize_t n = send(fd, p, size > CHUNK ? CHUNK : size, 0);
        if (n <= 0) return 0;
        p += n; size -= (size_t)n;
    }
    return 1;
}
static void reply(int fd, const char* note, const void* data, size_t size)
{
    char head[160];
    const int n = snprintf(head, sizeof head, "OK %zu %s\n", size, note);
    if (send_all(fd, head, (size_t)n) && size) send_all(fd, data, size);
}
static void fail(int fd, const char* why)
{
    char head[160];
    const int n = snprintf(head, sizeof head, "ERR %s\n", why);
    send_all(fd, head, (size_t)n);
}

/* A path below the root. Anything that could leave it is refused. */
static int locate(char* out, size_t size, const char* path)
{
    if (!path || path[0] == '/' || strstr(path, "..") || strpbrk(path, ":\\")) return 0;
    if (!*path || !strcmp(path, ".")) return snprintf(out, size, "%s", s_app->root) < (int)size;
    return snprintf(out, size, "%s/%s", s_app->root, path) < (int)size;
}
/* The first prototype, its report and the token stay as they are. */
static int is_protected(const char* path)
{
    return !strcasecmp(path, "sonic4-probe.nro") || !strcasecmp(path, "report.txt") || !strcasecmp(path, "dev.token");
}

static void put(int fd, char* arg)
{
    /* put <size> <crc32> <path> */
    unsigned long long size = 0; unsigned long want = 0; int at = 0;
    char path[512], part[520], prev[520];
    if (sscanf(arg, "%llu %lx %n", &size, &want, &at) < 2 || !at || !arg[at] || !strcmp(arg + at, ".")) { fail(fd, "usage: put size crc path"); return; }
    if (is_protected(arg + at) || !locate(path, sizeof path - 8, arg + at)) { fail(fd, "path refused"); return; }
    for (char* p = path + strlen(s_app->root) + 1; (p = strchr(p, '/')); ++p) { *p = 0; mkdir(path, 0777); *p = '/'; }
    snprintf(part, sizeof part, "%s.part", path);
    snprintf(prev, sizeof prev, "%s.prev", path);
    const int file = open(part, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (file < 0) { fail(fd, "cannot create the file"); return; }
    unsigned long crc = crc32(0, NULL, 0);
    int ok = 1;
    size_t have = 0;
    while (size || have) {
        /* whole buffers: the SD card is slow with small writes */
        const size_t room = sizeof s_buffer - have, ask = size < room ? (size_t)size : room;
        const ssize_t n = ask ? recv(fd, s_buffer + have, ask, 0) : 0;
        if (ask && n <= 0) { ok = 0; break; }
        have += (size_t)n; size -= (unsigned long long)n;
        if (have == sizeof s_buffer || !size) {
            crc = crc32(crc, s_buffer, (uInt)have);
            for (size_t done = 0; done < have && ok;) {
                const ssize_t w = write(file, s_buffer + done, have - done);
                if (w <= 0) ok = 0; else done += (size_t)w;
            }
            have = 0;
            if (!ok) break;
        }
    }
    if (fsync(file) && errno != ENOSYS && errno != EINVAL) ok = 0;
    if (close(file)) ok = 0;
    if (!ok || crc != want) { unlink(part); fail(fd, ok ? "checksum differs" : "transfer or write failed"); return; }
    struct stat st;
    if (!stat(path, &st)) {                      /* keep the one being replaced */
        unlink(prev);
        if (rename(path, prev)) { fail(fd, "cannot keep the previous file"); return; }
    }
    if (rename(part, path)) { rename(prev, path); fail(fd, "cannot rename"); return; }
    reply(fd, "stored", NULL, 0);
}

static void get(int fd, const char* arg)
{
    char path[512];
    struct stat st;
    if (!strcasecmp(arg, "dev.token") || !locate(path, sizeof path, arg)) { fail(fd, "path refused"); return; }
    const int file = open(path, O_RDONLY);
    if (file < 0 || fstat(file, &st) || S_ISDIR(st.st_mode)) { if (file >= 0) close(file); fail(fd, "cannot open"); return; }
    char head[64];
    unsigned long long left = (unsigned long long)st.st_size;
    snprintf(head, sizeof head, "OK %llu file\n", left);
    int ok = send_all(fd, head, strlen(head));
    while (ok && left) {
        const ssize_t n = read(file, s_buffer, left < sizeof s_buffer ? (size_t)left : sizeof s_buffer);
        if (n <= 0) break;
        ok = send_all(fd, s_buffer, (size_t)n);
        left -= (unsigned long long)n;
    }
    close(file);
}

static void list(int fd, const char* arg)
{
    char path[512], item[1024];
    DIR* dir = locate(path, sizeof path, arg) ? opendir(path) : NULL;
    if (!dir) { fail(fd, "cannot list"); return; }
    size_t used = 0;
    for (struct dirent* e; (e = readdir(dir));) {
        struct stat st;
        if (e->d_name[0] == '.' && (!e->d_name[1] || e->d_name[1] == '.')) continue;
        snprintf(item, sizeof item, "%s/%s", path, e->d_name);
        if (stat(item, &st)) continue;
        const int n = snprintf((char*)s_buffer + used, sizeof s_buffer - used, "%c %lld %s\n",
                               S_ISDIR(st.st_mode) ? 'd' : 'f', (long long)st.st_size, e->d_name);
        if (n < 0 || used + (size_t)n >= sizeof s_buffer) break;
        used += (size_t)n;
    }
    closedir(dir);
    reply(fd, "list", s_buffer, used);
}

static void serve(int fd)
{
    char line[1024];
    size_t n = 0;
    while (n < sizeof line - 1) {
        if (recv(fd, line + n, 1, 0) != 1) return;
        if (line[n] == '\n') break;
        ++n;
    }
    line[n] = 0;
    char* verb = strchr(line, ' ');
    if (!verb) return;
    *verb++ = 0;
    unsigned diff = (unsigned)(strlen(line) ^ strlen(s_token));
    for (size_t i = 0; line[i] && s_token[i]; ++i) diff |= (unsigned)(line[i] ^ s_token[i]);
    if (diff) { fail(fd, "wrong token"); return; }
    char* arg = strchr(verb, ' ');
    if (arg) *arg++ = 0; else arg = verb + strlen(verb);

    if (!strcmp(verb, "info")) reply(fd, s_app->name, s_buffer, s_app->info((char*)s_buffer, sizeof s_buffer));
    else if (!strcmp(verb, "ls")) list(fd, arg);
    else if (!strcmp(verb, "get")) get(fd, arg);
    else if (!strcmp(verb, "put")) put(fd, arg);
    else if (!strcmp(verb, "shot")) {
        const size_t size = s_app->screenshot(s_buffer, sizeof s_buffer);
        if (size) reply(fd, "jpeg", s_buffer, size); else fail(fd, "no screenshot");
    } else if (!strcmp(verb, "log") && s_app->log) {
        uint64_t cursor = strtoull(arg, NULL, 10);
        const size_t size = s_app->log(&cursor, (char*)s_buffer, sizeof s_buffer);
        char note[32];
        snprintf(note, sizeof note, "%llu", (unsigned long long)cursor);
        reply(fd, note, s_buffer, size);
    } else if (!strcmp(verb, "key") && s_app->key) {
        unsigned b = 0, x = 128, y = 128, ms = 100;
        if (sscanf(arg, "%x %u %u %u", &b, &x, &y, &ms) < 1 || s_app->key(b, x, y, ms)) fail(fd, "key refused");
        else reply(fd, "key", NULL, 0);
    } else if (!strcmp(verb, "pad") && s_app->pad) {
        char note[64] = "";
        if (s_app->pad(arg, note, sizeof note)) fail(fd, note); else reply(fd, note, NULL, 0);
    } else if (!strcmp(verb, "touch") && s_app->touch) {
        float path[16][4];
        int n = 0, used = 0;
        unsigned ms = 0;
        int good = sscanf(arg, "%u%n", &ms, &used) == 1 && ms <= 60000;
        for (arg += used; good && *arg && n < 16; ++n) {
            float* p = path[n];
            good = sscanf(arg, " %f:%f:%f:%f%n", &p[0], &p[1], &p[2], &p[3], &used) == 4;
            for (int i = 0; good && i < 4; ++i) good = p[i] >= 0 && p[i] <= 1280;
            arg += used;
        }
        if (!good || !n || *arg || s_app->touch(ms, (const float (*)[4])path, n)) fail(fd, "touch refused");
        else reply(fd, "touch", NULL, 0);
    } else if (!strcmp(verb, "run") && s_app->run) {
        char path[512];
        struct stat st;
        char* args = strchr(arg, ' ');
        if (args) *args++ = 0;
        if (!locate(path, sizeof path, arg) || stat(path, &st) || S_ISDIR(st.st_mode) || s_app->run(path, args ? args : "")) fail(fd, "cannot run");
        else reply(fd, "starting", NULL, 0);
    } else if (!strcmp(verb, "stop")) { reply(fd, "stopping", NULL, 0); s_stop = s_app->stop; }
    else fail(fd, "unknown command");
}

void nx_devlink_close(void)
{
    if (s_tcp >= 0) close(s_tcp);
    if (s_udp >= 0) close(s_udp);
    s_tcp = s_udp = -1;
}

int nx_devlink_open(const nx_devlink_app* app)
{
    char path[512];
    s_app = app;
    snprintf(path, sizeof path, "%s/dev.token", app->root);
    FILE* f = fopen(path, "r");
    if (!f) return 0;
    s_token[0] = 0;
    if (!fgets(s_token, sizeof s_token, f)) s_token[0] = 0;
    fclose(f);
    s_token[strcspn(s_token, "\r\n ")] = 0;
    if (strlen(s_token) < 16) return 0;
    struct sockaddr_in at = { .sin_family = AF_INET, .sin_port = htons(NX_DEVLINK_PORT), .sin_addr.s_addr = htonl(INADDR_ANY) };
    const int one = 1;
    s_tcp = socket(AF_INET, SOCK_STREAM, 0);
    s_udp = socket(AF_INET, SOCK_DGRAM, 0);
    if (s_tcp >= 0) setsockopt(s_tcp, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (s_tcp < 0 || s_udp < 0 || bind(s_tcp, (struct sockaddr*)&at, sizeof at) || listen(s_tcp, 4) ||
        bind(s_udp, (struct sockaddr*)&at, sizeof at)) { nx_devlink_close(); return 0; }
    return 1;
}

int nx_devlink_poll(int timeout_ms)
{
    struct pollfd p[2] = {{ s_tcp, POLLIN, 0 }, { s_udp, POLLIN, 0 }};
    if (s_tcp < 0) return -1;
    if (poll(p, 2, timeout_ms) < 0 || ((p[0].revents | p[1].revents) & (POLLERR | POLLNVAL | POLLHUP))) return -1;
    if (p[1].revents & POLLIN) {
        char text[32];
        struct sockaddr_in from;
        socklen_t size = sizeof from;
        const ssize_t n = recvfrom(s_udp, text, sizeof text, 0, (struct sockaddr*)&from, &size);
        if (n == 11 && !memcmp(text, "sonic4-dev?", 11)) {
            const int k = snprintf(text, sizeof text, "sonic4-dev %s", s_app->name);
            sendto(s_udp, text, (size_t)k, 0, (struct sockaddr*)&from, size);
        }
    }
    if (p[0].revents & POLLIN) {
        const int fd = accept(s_tcp, NULL, NULL);
        if (fd < 0) return -1;
        const struct timeval limit = { .tv_sec = 8 };       /* a stalled client must not hold the console */
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
        serve(fd);
        shutdown(fd, SHUT_RDWR);
        close(fd);
        if (s_stop) { int (*stop)(void) = s_stop; s_stop = NULL; stop(); }
        return 1;
    }
    return 0;
}
