/* The C library that Rust's std expects (target aarch64-unknown-linux-gnu) on top of newlib
 * and libnx. build-switch-launcher.sh renames `open` to `glc_open` and so on inside the Rust
 * archive only, so numbers and structures of Linux never reach the console's functions.
 * Everything here speaks Linux on the outside. glc_symbols.txt is the list of names. */
#include "nxl_glue.h"
#include "nxl_host.h"
#include <switch.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <malloc.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#ifndef NX_APP_ROOT                                  /* a release has its own folder */
#define NX_APP_ROOT "/switch/sonic4-probe"
#endif
#define PROGRAM NX_APP_ROOT "/sonic4-launcher.nro"

/* ---- errno ---------------------------------------------------------------------------- */
static __thread int g_errno;
int* glc___errno_location(void) { return &g_errno; }
static const struct { short nx, linux_; } s_err[] = {
    {EDEADLK, 35}, {ENOLCK, 37}, {ENOSYS, 38}, {ENOTEMPTY, 39}, {ENAMETOOLONG, 36}, {ELOOP, 40}, {EOVERFLOW, 75}, {EILSEQ, 84},
    {ENOTSOCK, 88}, {EDESTADDRREQ, 89}, {EMSGSIZE, 90}, {EPROTOTYPE, 91}, {ENOPROTOOPT, 92}, {EPROTONOSUPPORT, 93}, {EOPNOTSUPP, 95}, {ENOTSUP, 95},
    {EAFNOSUPPORT, 97}, {EADDRINUSE, 98}, {EADDRNOTAVAIL, 99}, {ENETDOWN, 100}, {ENETUNREACH, 101}, {ENETRESET, 102}, {ECONNABORTED, 103},
    {ECONNRESET, 104}, {ENOBUFS, 105}, {EISCONN, 106}, {ENOTCONN, 107}, {ETIMEDOUT, 110}, {ECONNREFUSED, 111}, {EHOSTDOWN, 112}, {EHOSTUNREACH, 113},
    {EALREADY, 114}, {EINPROGRESS, 115}, {ECANCELED, 125}, {EPROTO, 71},
};
#define COUNT(a) (sizeof(a) / sizeof *(a))
static int to_linux(int e)
{
    for (size_t i = 0; i < COUNT(s_err); ++i) if (s_err[i].nx == e) return s_err[i].linux_;
    return e;
}
static int fail(int linux_error) { g_errno = linux_error; return -1; }
static long done(long r) { if (r < 0) g_errno = to_linux(errno); return r; }

/* The file system's own number is lost in EIO, "anything else": keep it in the log. */
static int file_done(const char* what, const char* path, int r)
{
    const int e = errno;
    if (r < 0 && e == EIO) fprintf(stderr, "[launcher] %s %s: I/O error, rc=0x%X\n", what, path, fsdevGetLastResult());
    errno = e;
    return (int)done(r);
}

int glc___xpg_strerror_r(int e, char* out, size_t size)
{
    for (size_t i = 0; i < COUNT(s_err); ++i) if (s_err[i].linux_ == e) { e = s_err[i].nx; break; }
    snprintf(out, size, "%s", strerror(e));
    return 0;
}

/* ---- files ------------------------------------------------------------------------------
 * A folder opened as a file, as std does to empty one safely, is a number from DIR_FD up. */
#define DIR_FD 0x10000
typedef struct { uint64_t ino; int64_t off; uint16_t reclen; uint8_t type; char name[256]; } glc_dirent;
typedef struct { int used; DIR* dir; char path[PATH_MAX]; glc_dirent entry; } folder;
static folder* s_folder[64];
static Mutex s_folders;

static folder* folder_of(int fd) { return fd >= DIR_FD && fd < DIR_FD + (int)COUNT(s_folder) ? s_folder[fd - DIR_FD] : NULL; }
static int folder_new(const char* path, DIR* dir)
{
    folder* f = calloc(1, sizeof *f);
    if (!f) return fail(ENOMEM);
    snprintf(f->path, sizeof f->path, "%s", path);
    f->dir = dir;
    mutexLock(&s_folders);
    for (size_t i = 0; i < COUNT(s_folder); ++i) if (!s_folder[i]) {
        s_folder[i] = f;
        mutexUnlock(&s_folders);
        return DIR_FD + (int)i;
    }
    mutexUnlock(&s_folders);
    free(f);
    return fail(24);                                 /* EMFILE */
}
static int folder_close(int fd)
{
    folder* f = folder_of(fd);
    if (!f) return fail(9);                          /* EBADF */
    mutexLock(&s_folders);
    s_folder[fd - DIR_FD] = NULL;
    mutexUnlock(&s_folders);
    if (f->dir) closedir(f->dir);
    free(f);
    return 0;
}
/* The path of `name` seen from the folder `fd`; NULL when there is no such folder. */
static const char* at(int fd, const char* name, char* out, size_t size)
{
    if (fd == -100 || name[0] == '/' || strchr(name, ':')) return name;
    const folder* f = folder_of(fd);
    if (!f) { g_errno = 9; return NULL; }
    if (snprintf(out, size, "%s/%s", f->path, name) >= (int)size) { g_errno = 36; return NULL; }
    return out;
}

static int open_linux(const char* path, int flags, int mode)
{
    struct stat st;
    const int folder_wanted = flags & 0x4000, access = flags & 3;
    if (access == 0 && !stat(path, &st) && S_ISDIR(st.st_mode)) return folder_new(path, NULL);
    if (folder_wanted) { g_errno = stat(path, &st) ? 2 : 20; return -1; }
    int f = access;                                  /* O_RDONLY, O_WRONLY, O_RDWR agree */
    if (flags & 0x40) f |= O_CREAT;
    if (flags & 0x80) f |= O_EXCL;
    if (flags & 0x200) f |= O_TRUNC;
    if (flags & 0x400) f |= O_APPEND;
    return file_done("open", path, open(path, f, mode));
}
#define MODE(last) int mode = 0; if (flags & 0x40) { va_list a; va_start(a, last); mode = va_arg(a, int); va_end(a); }
int glc_open(const char* path, int flags, ...) { MODE(flags) return open_linux(path, flags, mode); }
int glc_open64(const char* path, int flags, ...) { MODE(flags) return open_linux(path, flags, mode); }
int glc_openat64(int fd, const char* name, int flags, ...)
{
    char full[PATH_MAX];
    MODE(flags)
    const char* path = at(fd, name, full, sizeof full);
    return path ? open_linux(path, flags, mode) : -1;
}
int glc_close(int fd) { return folder_of(fd) ? folder_close(fd) : (int)done(close(fd)); }

typedef struct {
    uint64_t dev, ino; uint32_t mode, nlink, uid, gid; uint64_t rdev, pad; int64_t size; int32_t blksize, pad2;
    int64_t blocks, atime, atime_ns, mtime, mtime_ns, ctime, ctime_ns; int32_t unused[2];
} glc_stat;
_Static_assert(sizeof(glc_stat) == 128, "struct stat of Linux on aarch64");
static int give_stat(int r, const struct stat* s, glc_stat* o)
{
    if (r) return (int)done(-1);
    memset(o, 0, sizeof *o);
    o->dev = s->st_dev; o->ino = s->st_ino; o->mode = s->st_mode; o->nlink = 1;
    o->size = s->st_size; o->blksize = 4096; o->blocks = (s->st_size + 511) / 512;
    o->atime = s->st_atime; o->mtime = s->st_mtime; o->ctime = s->st_ctime;
    return 0;
}
int glc_stat64(const char* p, glc_stat* o) { struct stat s; return give_stat(stat(p, &s), &s, o); }
int glc_lstat64(const char* p, glc_stat* o) { return glc_stat64(p, o); }   /* no links on FAT */
int glc_fstat64(int fd, glc_stat* o)
{
    const folder* f = folder_of(fd);
    if (f) return glc_stat64(f->path, o);
    struct stat s;
    return give_stat(fstat(fd, &s), &s, o);
}
int glc_fstatat64(int fd, const char* name, glc_stat* o, int flags)
{
    char full[PATH_MAX];
    if (!name[0] && (flags & 0x1000)) return glc_fstat64(fd, o);
    const char* path = at(fd, name, full, sizeof full);
    return path ? glc_stat64(path, o) : -1;
}
int glc_statx(int fd, const char* p, int flags, unsigned mask, void* out) { (void)fd; (void)p; (void)flags; (void)mask; (void)out; return fail(38); }

void* glc_opendir(const char* path)
{
    DIR* d = opendir(path);
    if (!d) { done(-1); return NULL; }
    const int fd = folder_new(path, d);
    if (fd < 0) { closedir(d); return NULL; }
    return (void*)(intptr_t)fd;                      /* only ever handed back to this file */
}
void* glc_fdopendir(int fd)
{
    folder* f = folder_of(fd);
    if (!f) { g_errno = 9; return NULL; }
    if (!f->dir && !(f->dir = opendir(f->path))) { done(-1); return NULL; }
    return (void*)(intptr_t)fd;
}
int glc_dirfd(void* dir) { return (int)(intptr_t)dir; }
int glc_closedir(void* dir) { return folder_close((int)(intptr_t)dir); }
glc_dirent* glc_readdir64(void* dir)
{
    folder* f = folder_of((int)(intptr_t)dir);
    if (!f || !f->dir) { g_errno = 9; return NULL; }
    const struct dirent* e = readdir(f->dir);        /* the end leaves errno alone */
    if (!e) return NULL;
    f->entry.ino = 1; f->entry.off += 1; f->entry.reclen = sizeof f->entry;
    f->entry.type = e->d_type == DT_DIR ? 4 : e->d_type == DT_REG ? 8 : 0;
    snprintf(f->entry.name, sizeof f->entry.name, "%s", e->d_name);
    return &f->entry;
}

int glc_mkdir(const char* p, unsigned mode) { return (int)done(mkdir(p, mode)); }
int glc_unlink(const char* p) { return (int)done(unlink(p)); }
int glc_rmdir(const char* p) { return (int)done(rmdir(p)); }
int glc_unlinkat(int fd, const char* name, int flags)
{
    char full[PATH_MAX];
    const char* path = at(fd, name, full, sizeof full);
    return path ? (int)done(flags & 0x200 ? rmdir(path) : unlink(path)) : -1;
}
int glc_rename(const char* a, const char* b) { return file_done("rename", b, rename(a, b)); }
int glc_linkat(int a, const char* b, int c, const char* d, int e) { (void)a; (void)b; (void)c; (void)d; (void)e; return fail(1); }
int glc_chmod(const char* p, unsigned mode) { (void)p; (void)mode; return 0; }   /* FAT has no modes */
int glc_fchmod(int fd, unsigned mode) { (void)fd; (void)mode; return 0; }
int glc_fsync(int fd) { return folder_of(fd) ? 0 : file_done("fsync", "", fsync(fd)); }
long glc_read(int fd, void* p, size_t n) { return done(read(fd, p, n)); }
long glc_write(int fd, const void* p, size_t n) { return done(write(fd, p, n)); }
long glc_lseek64(int fd, long off, int whence) { return done(lseek(fd, off, whence)); }
long glc_readv(int fd, const struct iovec* v, int n)
{
    for (int i = 0; i < n; ++i) if (v[i].iov_len) return glc_read(fd, v[i].iov_base, v[i].iov_len);
    return 0;
}
long glc_writev(int fd, const struct iovec* v, int n)
{
    long total = 0;
    for (int i = 0; i < n; ++i) {
        if (!v[i].iov_len) continue;
        const long r = glc_write(fd, v[i].iov_base, v[i].iov_len);
        if (r < 0) return total ? total : -1;
        total += r;
        if ((size_t)r < v[i].iov_len) break;
    }
    return total;
}
char* glc_getcwd(char* out, size_t size) { char* r = getcwd(out, size); if (!r) done(-1); return r; }
long glc_readlink(const char* p, char* out, size_t size)
{
    if (strcmp(p, "/proc/self/exe")) return fail(22);
    const size_t n = strlen(PROGRAM);
    memcpy(out, PROGRAM, n < size ? n : size);
    return (long)(n < size ? n : size);
}
char* glc_realpath(const char* p, char* out)
{
    struct stat s;
    if (stat(p, &s)) { done(-1); return NULL; }
    if (!out && !(out = malloc(PATH_MAX))) { g_errno = ENOMEM; return NULL; }
    snprintf(out, PATH_MAX, "%s", p);
    return out;
}
typedef struct { uint64_t bsize, frsize, blocks, bfree, bavail, files, ffree, favail, fsid, flag, namemax; int32_t spare[6]; } glc_statvfs_t;
int glc_statvfs(const char* p, glc_statvfs_t* o)
{
    struct statvfs s;
    if (statvfs(p, &s)) return (int)done(-1);
    memset(o, 0, sizeof *o);
    o->bsize = s.f_bsize; o->frsize = s.f_frsize; o->blocks = s.f_blocks; o->bfree = s.f_bfree; o->bavail = s.f_bavail; o->namemax = 255;
    return 0;
}
long glc_sendfile64(int a, int b, void* c, size_t d) { (void)a; (void)b; (void)c; (void)d; return fail(38); }   /* std copies by itself */
long glc_copy_file_range(int a, void* b, int c, void* d, size_t e, unsigned f) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; return fail(38); }

/* Memory: files are read whole, so only private mappings work. That is all std asks for. */
void* glc_mmap64(void* where, size_t size, int prot, int flags, int fd, long off)
{
    (void)where; (void)prot;
    char* p = memalign(0x1000, size);
    if (!p) { g_errno = ENOMEM; return (void*)-1; }
    memset(p, 0, size);
    if (!(flags & 0x20)) {
        lseek(fd, off, SEEK_SET);
        for (size_t n = 0; n < size;) { const ssize_t r = read(fd, p + n, size - n); if (r <= 0) break; n += (size_t)r; }
    }
    return p;
}
int glc_munmap(void* p, size_t size) { (void)size; free(p); return 0; }

int glc_mprotect(void* p, size_t size, int prot) { (void)p; (void)size; (void)prot; return 0; }
int glc_posix_memalign(void** out, size_t align, size_t size) { *out = memalign(align, size); return *out ? 0 : ENOMEM; }
/* std's stack overflow handler: nx_crash.c reports crashes here. */
int glc_sigaltstack(const void* a, void* b) { (void)a; (void)b; return fail(38); }
int glc_pthread_getattr_np(void* t, void* a) { (void)t; (void)a; return 38; }
long glc_splice(int a, void* b, int c, void* d, size_t e, unsigned f) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; return fail(38); }

/* ---- network ------------------------------------------------------------------------------ */
static socklen_t from_linux_addr(struct sockaddr_storage* o, const void* in, socklen_t size)
{
    memset(o, 0, sizeof *o);
    if (size > sizeof *o) size = sizeof *o;
    memcpy(o, in, size);
    const uint16_t family = *(const uint16_t*)in;
    o->ss_len = (uint8_t)size; o->ss_family = family == 10 ? AF_INET6 : (sa_family_t)family;
    return size;
}
static void to_linux_addr(void* p) { const struct sockaddr* s = p; const uint16_t f = s->sa_family == AF_INET6 ? 10 : s->sa_family; memcpy(p, &f, 2); }
static int nonblock(int fd, int on)
{
    const int f = fcntl(fd, F_GETFL, 0);
    return f < 0 ? (int)done(-1) : (int)done(fcntl(fd, F_SETFL, on ? f | O_NONBLOCK : f & ~O_NONBLOCK));
}
int glc_socket(int family, int type, int protocol)
{
    const int fd = (int)done(socket(family == 10 ? AF_INET6 : family, type & 0xF, protocol));
    if (fd >= 0 && (type & 0x800)) nonblock(fd, 1);
    return fd;
}
int glc_connect(int fd, const void* a, socklen_t n) { struct sockaddr_storage s; n = from_linux_addr(&s, a, n); return (int)done(connect(fd, (struct sockaddr*)&s, n)); }
int glc_bind(int fd, const void* a, socklen_t n) { struct sockaddr_storage s; n = from_linux_addr(&s, a, n); return (int)done(bind(fd, (struct sockaddr*)&s, n)); }
int glc_listen(int fd, int n) { return (int)done(listen(fd, n)); }
int glc_accept4(int fd, void* a, socklen_t* n, int flags)
{
    const int c = (int)done(accept(fd, a, n));
    if (c >= 0 && a) to_linux_addr(a);
    if (c >= 0 && (flags & 0x800)) nonblock(c, 1);
    return c;
}
int glc_getpeername(int fd, void* a, socklen_t* n) { const int r = (int)done(getpeername(fd, a, n)); if (!r) to_linux_addr(a); return r; }
int glc_getsockname(int fd, void* a, socklen_t* n) { const int r = (int)done(getsockname(fd, a, n)); if (!r) to_linux_addr(a); return r; }
static int message_flags(int f) { return (f & (1 | 2)) | (f & 0x40 ? MSG_DONTWAIT : 0) | (f & 0x100 ? MSG_WAITALL : 0); }   /* no signals here */
long glc_send(int fd, const void* p, size_t n, int f) { return done(send(fd, p, n, message_flags(f))); }
long glc_recv(int fd, void* p, size_t n, int f) { return done(recv(fd, p, n, message_flags(f))); }
long glc_sendto(int fd, const void* p, size_t n, int f, const void* a, socklen_t size)
{
    struct sockaddr_storage s;
    if (!a) return glc_send(fd, p, n, f);
    size = from_linux_addr(&s, a, size);
    return done(sendto(fd, p, n, message_flags(f), (struct sockaddr*)&s, size));
}
long glc_recvfrom(int fd, void* p, size_t n, int f, void* a, socklen_t* size)
{
    const long r = done(recvfrom(fd, p, n, message_flags(f), a, size));
    if (r >= 0 && a) to_linux_addr(a);
    return r;
}
int glc_shutdown(int fd, int how) { return (int)done(shutdown(fd, how)); }
/* 0: not an option of the console */
static int option(int level, int name)
{
    static const struct { short linux_, nx; } sock[] = {{2, SO_REUSEADDR}, {3, SO_TYPE}, {4, SO_ERROR}, {6, SO_BROADCAST}, {7, SO_SNDBUF}, {8, SO_RCVBUF},
                                                      {9, SO_KEEPALIVE}, {13, SO_LINGER}, {20, SO_RCVTIMEO}, {21, SO_SNDTIMEO}};
    if (level == 1) { for (size_t i = 0; i < COUNT(sock); ++i) if (sock[i].linux_ == name) return sock[i].nx; return 0; }
    return level == IPPROTO_TCP && name == 1 ? 1 /* TCP_NODELAY */ : level == IPPROTO_IPV6 && name == 26 ? IPV6_V6ONLY : 0;
}
int glc_setsockopt(int fd, int level, int name, const void* v, socklen_t n)
{
    const int o = option(level, name);
    return o ? (int)done(setsockopt(fd, level == 1 ? SOL_SOCKET : level, o, v, n)) : 0;
}
int glc_getsockopt(int fd, int level, int name, void* v, socklen_t* n)
{
    /* SO_ERROR may come with the numbers of the console's own BSD sockets. */
    static const struct { short bsd, linux_; } raw[] = {{36, 115}, {37, 114}, {50, 100}, {51, 101}, {53, 103}, {54, 104}, {60, 110}, {61, 111}, {64, 112}, {65, 113}};
    const int o = option(level, name);
    if (!o) return fail(92);
    const int r = (int)done(getsockopt(fd, level == 1 ? SOL_SOCKET : level, o, v, n));
    if (!r && level == 1 && name == 4 && *(int*)v) {
        int e = *(int*)v, found = 0;
        for (size_t i = 0; i < COUNT(raw); ++i) if (raw[i].bsd == e) { e = raw[i].linux_; found = 1; break; }
        *(int*)v = found ? e : to_linux(e);
    }
    return r;
}
int glc_poll(struct pollfd* p, unsigned long n, int ms) { return (int)done(poll(p, (nfds_t)n, ms)); }
int glc_ioctl(int fd, unsigned long what, ...)
{
    va_list a; va_start(a, what); int* v = va_arg(a, int*); va_end(a);
    if (what == 0x5451) return 0;                    /* FIOCLEX */
    if (what == 0x5421) return nonblock(fd, *v);     /* FIONBIO */
    return fail(25);
}
int glc_fcntl(int fd, int what, ...)
{
    va_list a; va_start(a, what); const long v = va_arg(a, long); va_end(a);
    switch (what) {
    case 0: case 1030: {                             /* F_DUPFD, F_DUPFD_CLOEXEC */
        const folder* f = folder_of(fd);
        return f ? folder_new(f->path, NULL) : (int)done(dup(fd));
    }
    case 1: case 2: return 0;                        /* close-on-exec: there is no exec */
    case 3: { const int f = (int)done(fcntl(fd, F_GETFL, 0)); return f < 0 ? f : (f & 3) | (f & O_NONBLOCK ? 0x800 : 0); }
    case 4: return nonblock(fd, (v & 0x800) != 0);
    }
    return fail(22);
}
typedef struct glc_addrinfo { int flags, family, socktype, protocol; socklen_t addrlen; void* addr; char* canon; struct glc_addrinfo* next; } glc_addrinfo;
void glc_freeaddrinfo(glc_addrinfo* a) { while (a) { glc_addrinfo* n = a->next; free(a); a = n; } }
int glc_getaddrinfo(const char* host, const char* service, const glc_addrinfo* hint, glc_addrinfo** out)
{
    struct addrinfo h = {0}, *list = NULL;
    if (hint) {
        h.ai_flags = hint->flags & 7;                /* PASSIVE, CANONNAME, NUMERICHOST agree */
        h.ai_family = hint->family == 10 ? AF_INET6 : hint->family;
        h.ai_socktype = hint->socktype; h.ai_protocol = hint->protocol;
    }
    const int rc = getaddrinfo(host, service, &h, &list);
    if (rc) { g_errno = to_linux(errno); return -rc; }
    glc_addrinfo** next = out;
    *out = NULL;
    for (const struct addrinfo* a = list; a; a = a->ai_next) {
        glc_addrinfo* o = calloc(1, sizeof *o + sizeof(struct sockaddr_storage));
        if (!o) break;
        o->family = a->ai_family == AF_INET6 ? 10 : a->ai_family;
        o->socktype = a->ai_socktype; o->protocol = a->ai_protocol; o->addrlen = a->ai_addrlen;
        o->addr = o + 1;
        memcpy(o->addr, a->ai_addr, a->ai_addrlen);
        to_linux_addr(o->addr);
        *next = o; next = &o->next;
    }
    freeaddrinfo(list);
    return *out ? 0 : -2;
}
const char* glc_gai_strerror(int e) { return gai_strerror(-e); }
int glc___res_init(void) { return 0; }

/* ---- time --------------------------------------------------------------------------------- */
static clockid_t clock_of(int id) { return id == 0 || id == 5 ? CLOCK_REALTIME : CLOCK_MONOTONIC; }
/* A console with a flat or never set clock says 2000, and then no certificate is valid.
 * The launcher asks the network for the time, for itself only: the console's clock stays. */
static volatile int s_asking;
static volatile s64 s_ahead;
static void* ask_time(void* arg)
{
    (void)arg;
    struct addrinfo hint = {.ai_family = AF_INET, .ai_socktype = SOCK_DGRAM}, *to = NULL;
    const int fd = getaddrinfo("pool.ntp.org", "123", &hint, &to) ? -1 : socket(AF_INET, SOCK_DGRAM, 0);
    for (int i = 0; fd >= 0 && i < 3 && !s_ahead; ++i) {
        uint8_t p[48] = {0x23};                      /* version 4, client */
        struct pollfd wait = {.fd = fd, .events = POLLIN};
        if (connect(fd, to->ai_addr, to->ai_addrlen) || send(fd, p, sizeof p, 0) != sizeof p) break;
        if (poll(&wait, 1, 1000) > 0 && recv(fd, p, sizeof p, 0) == sizeof p && (p[0] & 7) == 4 && p[1]) {
            const s64 now = (s64)((uint32_t)p[40] << 24 | p[41] << 16 | p[42] << 8 | p[43]) - 2208988800ll;
            if (now > NXL_BUILT) s_ahead = now - (s64)time(NULL);
        }
    }
    if (fd >= 0) close(fd);
    if (to) freeaddrinfo(to);
    fprintf(stderr, "[launcher] clock was before this build; network time %s\n", s_ahead ? "in use" : "not available");
    s_asking = 0;
    return NULL;
}
int glc_pthread_create(pthread_t* id, const size_t* attr, void* (*fn)(void*), void* arg);
int glc_pthread_detach(pthread_t id);
void nxl_time_check(int network)
{
    pthread_t t;
    if (!network || time(NULL) > NXL_BUILT) return;
    s_asking = 1;
    if (glc_pthread_create(&t, NULL, ask_time, NULL)) s_asking = 0; else glc_pthread_detach(t);
}

int glc_clock_gettime(int id, struct timespec* t)
{
    if (clock_of(id) == CLOCK_REALTIME) {
        /* Work that needs the date waits for it; the interface (core 0) does not. */
        for (int i = 0; s_asking && svcGetCurrentProcessorNumber() && i < 100; ++i) svcSleepThread(50000000);
        const int r = (int)done(clock_gettime(CLOCK_REALTIME, t));
        t->tv_sec += (time_t)s_ahead;
        return r;
    }
    const u64 ns = armTicksToNs(armGetSystemTick());
    t->tv_sec = (time_t)(ns / 1000000000u); t->tv_nsec = (long)(ns % 1000000000u);
    return 0;
}
int glc_clock_nanosleep(int id, int flags, const struct timespec* t, struct timespec* left)
{
    s64 ns = (s64)t->tv_sec * 1000000000 + t->tv_nsec;
    if (flags & 1) { struct timespec now; glc_clock_gettime(id, &now); ns -= (s64)now.tv_sec * 1000000000 + now.tv_nsec; }
    if (ns > 0) svcSleepThread(ns);
    if (left) left->tv_sec = left->tv_nsec = 0;
    return 0;
}

/* ---- system --------------------------------------------------------------------------------- */
long glc_sysconf(int name) { return name == 30 ? 0x1000 : name == 84 || name == 83 ? 3 : -1; }
int glc_sched_getaffinity(int pid, size_t size, void* mask) { (void)pid; memset(mask, 0, size); *(uint8_t*)mask = 7; return 0; }
unsigned long glc_getauxval(unsigned long what)
{
    if (what == 6) return 0x1000;
    return what == 16 ? 0xFB : 0;                    /* fp, asimd, aes, pmull, sha1, sha2, crc32 */
}
const char* glc_gnu_get_libc_version(void) { return "2.36"; }
int glc_pause(void) { svcSleepThread(100000000); return fail(4); }
int glc_dl_iterate_phdr(void* fn, void* data) { (void)fn; (void)data; return 0; }
long glc_getrandom(void* p, size_t n, unsigned flags) { (void)flags; randomGet(p, n); return (long)n; }

/* The getrandom crate asks for its function by name; other questions get "not here". */
void* glc_dlsym(void* library, const char* name)
{
    (void)library;
    return !strcmp(name, "getrandom") ? (void*)glc_getrandom : NULL;
}

/* A futex as Linux has it. The console's own wait does not say how many threads a wake
 * reached, and std's RwLock needs to know. */
typedef struct waiter { struct waiter* next; const int* address; unsigned bits; int woken; CondVar cond; } waiter;
static struct { Mutex lock; waiter* first; } s_bucket[64];
static long futex(int* address, int op, int value, const struct timespec* t, unsigned bits)
{
    const int what = op & 127;
    const size_t b = ((uintptr_t)address >> 2) * 2654435761u >> 7 & 63;
    if (what == 0 || what == 9) {                    /* WAIT: relative time; WAIT_BITSET: absolute */
        s64 end = -1;
        if (t) {
            struct timespec now = {0};
            const s64 ns = (s64)t->tv_sec * 1000000000 + t->tv_nsec;
            if (what == 9 && (op & 256)) {           /* FUTEX_CLOCK_REALTIME */
                glc_clock_gettime(0, &now);
                end = (s64)armTicksToNs(armGetSystemTick()) + ns - ((s64)now.tv_sec * 1000000000 + now.tv_nsec);
            } else end = what == 9 ? ns : (s64)armTicksToNs(armGetSystemTick()) + ns;
        }
        waiter w = {.address = address, .bits = what == 9 ? bits : ~0u};
        condvarInit(&w.cond);
        mutexLock(&s_bucket[b].lock);
        if (__atomic_load_n(address, __ATOMIC_SEQ_CST) != value) { mutexUnlock(&s_bucket[b].lock); return fail(11); }
        waiter** last = &s_bucket[b].first;
        while (*last) last = &(*last)->next;
        *last = &w;
        while (!w.woken) {
            if (!t) { condvarWait(&w.cond, &s_bucket[b].lock); continue; }
            const s64 left = end - (s64)armTicksToNs(armGetSystemTick());
            if (left <= 0) break;
            condvarWaitTimeout(&w.cond, &s_bucket[b].lock, (u64)left);
        }
        if (!w.woken) for (waiter** p = &s_bucket[b].first; *p; p = &(*p)->next) if (*p == &w) { *p = w.next; break; }
        mutexUnlock(&s_bucket[b].lock);
        return w.woken ? 0 : fail(110);
    }
    if (what == 1 || what == 10) {                   /* WAKE, WAKE_BITSET */
        long count = 0;
        mutexLock(&s_bucket[b].lock);
        for (waiter** p = &s_bucket[b].first; *p && count < value;) {
            waiter* w = *p;
            if (w->address != address || (what == 10 && !(w->bits & bits))) { p = &w->next; continue; }
            *p = w->next;
            w->woken = 1;
            condvarWakeOne(&w->cond);                /* its owner needs the lock to go on */
            ++count;
        }
        mutexUnlock(&s_bucket[b].lock);
        return count;
    }
    return fail(38);
}
int gettid(void);                                    /* nx_posix.c */
long glc_syscall(long number, ...)
{
    long v[6];
    va_list a; va_start(a, number); for (int i = 0; i < 6; ++i) v[i] = va_arg(a, long); va_end(a);
    if (number == 98) return futex((int*)v[0], (int)v[1], (int)v[2], (const struct timespec*)v[3], (unsigned)v[5]);
    if (number == 178) return gettid();
    if (number == 278) return glc_getrandom((void*)v[0], (size_t)v[1], 0);
    return fail(38);
}

/* ---- threads -------------------------------------------------------------------------------- */
static int s_threads;
int nxl_threads(void) { return __atomic_load_n(&s_threads, __ATOMIC_ACQUIRE); }
int glc_pthread_attr_init(size_t* a) { a[0] = 512u << 10; return 0; }   /* 64 bytes on Linux; only the size is kept */
int glc_pthread_attr_destroy(size_t* a) { (void)a; return 0; }
int glc_pthread_attr_setstacksize(size_t* a, size_t n) { a[0] = (n + 0xFFF) & ~(size_t)0xFFF; return 0; }
/* libnx cannot detach a thread: its stack stays mapped, and that memory stays locked for the
 * program that is opened next. So detached threads are remembered, and joined when they end. */
typedef struct thread { struct thread* next; pthread_t id; void* (*fn)(void*); void* arg; int done, detached; } thread;
static thread* s_list;
static Mutex s_list_lock;
static void* begin(void* p)
{
    static int turn;
    thread* t = p;
    /* The interface has core 0; the work goes to the other two. */
    const int core = 1 + (__atomic_fetch_add(&turn, 1, __ATOMIC_RELAXED) & 1);
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, core, 7);
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x3B);
    void* r = t->fn(t->arg);
    __atomic_sub_fetch(&s_threads, 1, __ATOMIC_ACQ_REL);
    __atomic_store_n(&t->done, 1, __ATOMIC_RELEASE);  /* from here on it may be joined and freed */
    return r;
}
/* Joins the detached threads that have ended; with `all`, waits for the others as well. */
void nxl_threads_collect(int all)
{
    for (;;) {
        thread* t = NULL;
        mutexLock(&s_list_lock);
        for (thread** p = &s_list; *p; p = &(*p)->next)
            if ((*p)->detached && (all || __atomic_load_n(&(*p)->done, __ATOMIC_ACQUIRE))) { t = *p; *p = t->next; break; }
        mutexUnlock(&s_list_lock);
        if (!t) return;
        pthread_join(t->id, NULL);
        free(t);
    }
}
int glc_pthread_create(pthread_t* id, const size_t* attr, void* (*fn)(void*), void* arg)
{
    pthread_attr_t a;
    nxl_threads_collect(0);
    thread* t = calloc(1, sizeof *t);
    if (!t) return ENOMEM;
    t->fn = fn; t->arg = arg;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, attr ? attr[0] : 512u << 10);
    __atomic_add_fetch(&s_threads, 1, __ATOMIC_ACQ_REL);
    const int rc = pthread_create(&t->id, &a, begin, t);
    pthread_attr_destroy(&a);
    if (rc) { __atomic_sub_fetch(&s_threads, 1, __ATOMIC_ACQ_REL); free(t); return to_linux(rc); }
    *id = t->id;
    mutexLock(&s_list_lock);
    t->next = s_list; s_list = t;
    mutexUnlock(&s_list_lock);
    return 0;
}
int glc_pthread_detach(pthread_t id)
{
    mutexLock(&s_list_lock);
    for (thread* t = s_list; t; t = t->next) if (t->id == id && !t->detached) { t->detached = 1; break; }
    mutexUnlock(&s_list_lock);
    return 0;
}
int glc_pthread_join(pthread_t id, void** result)
{
    thread* t = NULL;
    mutexLock(&s_list_lock);
    for (thread** p = &s_list; *p; p = &(*p)->next) if ((*p)->id == id && !(*p)->detached) { t = *p; *p = t->next; break; }
    mutexUnlock(&s_list_lock);
    const int rc = pthread_join(id, result);
    free(t);
    return to_linux(rc);
}
int glc_pthread_mutex_lock(Mutex* m) { mutexLock(m); return 0; }
int glc_pthread_mutex_unlock(Mutex* m) { mutexUnlock(m); return 0; }
