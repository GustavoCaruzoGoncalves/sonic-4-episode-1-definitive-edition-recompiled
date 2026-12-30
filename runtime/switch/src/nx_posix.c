/* POSIX calls the runtime uses and devkitA64 leaves out, and the ones whose behaviour
 * differs on the SD card. */
#include "nx_platform.h"
#include "nx_compat.h"
#include <dlfcn.h>
#include <switch.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

/* ---- ending ------------------------------------------------------------------------
 * The runtime ends from any thread while the others run. Returning to the Homebrew Menu
 * would unmap the code under them, so the process ends instead. */
int nx_dev_mode;
int nx_restart;
void nx_audio_report(void);             /* nx_audio.c */
void nx_virtual_pads_close(void);       /* dev/nx_virtual_pads.c */
/* The launcher opens next, for the same user of the console (platform/console_user.rs). A game
 * closed from the HOME menu does not come here, and then the launcher asks. The time is the
 * console's own, since it was switched on: its clock may never have been set. */
static void say_back(void)
{
    char text[24];
    const int n = snprintf(text, sizeof text, "%llu", (unsigned long long)(armTicksToNs(armGetSystemTick()) / 1000000000u));
    const int f = open(NX_APP_ROOT "/game/Config/Online/console-user.back", O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (f < 0) return;
    if (write(f, text, (size_t)n) != n) fprintf(stderr, "[switch] who played was not kept\n");
    close(f);
}
void nx_exit(int code)
{
    static int once;
    if (__atomic_exchange_n(&once, 1, __ATOMIC_ACQ_REL)) for (;;) svcSleepThread(1000000000);
    fprintf(stderr, "[switch] exit code=%d\n", code);
    nx_dock_clocks_end();
    nx_wake_cost_report();
    nx_frames_save();
    nx_train_save();
    nx_profile_save();
    nx_memory_report();
    nx_audio_report();
    nx_virtual_pads_close();        /* the system still holds its memory */
    nx_log_flush();
    if (nx_restart) say_back();
    /* Under development the application starts again, which brings sonic4-dev.nro back.
     * On success this call does not return. */
    if (nx_dev_mode || nx_restart) appletRestartProgram(NULL, 0);
    svcExitProcess();
    __builtin_unreachable();
}
void __wrap_exit(int code)   { nx_exit(code); }
void __wrap__exit(int code)  { nx_exit(code); }
void __wrap__Exit(int code)  { nx_exit(code); }
void __wrap_abort(void)
{
    fprintf(stderr, "[switch] abort() from +0x%llX\n",
            (unsigned long long)((uintptr_t)__builtin_return_address(0) - (uintptr_t)envGetOwnProcessHandle));
    nx_exit(134);
}

/* ---- replacing a file --------------------------------------------------------------
 * rename() onto an existing file fails on the SD card. The old file is moved aside
 * first; if power is lost between the steps, nx_recover_file finds it again. */
int __real_rename(const char*, const char*);
static int aside_name(char* out, size_t size, const char* path) { return snprintf(out, size, "%s.nxold", path) < (int)size; }

int nx_recover_file(const char* path)
{
    struct stat st;
    char aside[1024];
    if (!aside_name(aside, sizeof aside, path) || stat(aside, &st)) return 0;
    if (!stat(path, &st)) return unlink(aside);
    return __real_rename(aside, path) ? -1 : 1;
}

int __wrap_rename(const char* from, const char* to)
{
    struct stat st;
    char aside[1024];
    if (stat(from, &st)) return -1;
    if (stat(to, &st) || S_ISDIR(st.st_mode)) return __real_rename(from, to);
    if (!aside_name(aside, sizeof aside, to)) { errno = ENAMETOOLONG; return -1; }
    unlink(aside);
    if (__real_rename(to, aside)) return -1;
    if (__real_rename(from, to)) {
        const int error = errno;
        __real_rename(aside, to);
        errno = error;
        return -1;
    }
    unlink(aside);
    return 0;
}

long syscall(long number, ...)
{
    if (number == SYS_gettid) return gettid();
    if (number == SYS_renameat2) {
        va_list a;
        va_start(a, number);
        (void)va_arg(a, int); const char* from = va_arg(a, const char*);
        (void)va_arg(a, int); const char* to = va_arg(a, const char*);
        va_end(a);
        struct stat st;
        if (!stat(to, &st)) { errno = EEXIST; return -1; }
        return __real_rename(from, to);
    }
    errno = ENOSYS;
    return -1;
}

/* ---- threads and time --------------------------------------------------------------*/
int gettid(void)
{
    static __thread int id;
    static int next;
    if (!id) id = __atomic_add_fetch(&next, 1, __ATOMIC_RELAXED);
    return id;
}
int setpriority(int which, id_t who, int value) { (void)which; (void)who; (void)value; return 0; }
int pthread_setname_np(pthread_t t, const char* name) { (void)t; (void)name; return 0; }
int pthread_kill(pthread_t t, int sig) { (void)t; (void)sig; return ENOSYS; }

int pthread_mutex_timedlock(pthread_mutex_t* m, const struct timespec* until)
{
    for (;;) {
        const int rc = pthread_mutex_trylock(m);
        if (rc != EBUSY) return rc;
        struct timespec now;
        clock_gettime(CLOCK_REALTIME, &now);
        if (now.tv_sec > until->tv_sec || (now.tv_sec == until->tv_sec && now.tv_nsec >= until->tv_nsec)) return ETIMEDOUT;
        svcSleepThread(200000);
    }
}

int clock_nanosleep(clockid_t clock, int flags, const struct timespec* t, struct timespec* left)
{
    if (left) left->tv_sec = left->tv_nsec = 0;
    s64 ns = (s64)t->tv_sec * 1000000000 + t->tv_nsec;
    if (flags) {                                     /* TIMER_ABSTIME */
        struct timespec now;
        clock_gettime(clock, &now);
        ns -= (s64)now.tv_sec * 1000000000 + now.tv_nsec;
    }
    if (ns > 0) svcSleepThread(ns);
    return 0;
}

int nx_usleep(unsigned us) { svcSleepThread((s64)us * 1000); return 0; }

time_t timegm(struct tm* t)
{
    int y = t->tm_year + 1900, m = t->tm_mon + 1;
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400;
    const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + t->tm_mday - 1;
    const long long days = era * 146097LL + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
    return (time_t)(days * 86400 + t->tm_hour * 3600 + t->tm_min * 60 + t->tm_sec);
}

int getpagesize(void) { return 0x1000; }
int timespec_get(struct timespec* t, int base) { return clock_gettime(CLOCK_REALTIME, t) ? 0 : base; }

long sysconf(int name)
{
    switch (name) {
    case _SC_PAGESIZE:         return 0x1000;
    case _SC_NPROCESSORS_CONF:
    case _SC_NPROCESSORS_ONLN: return 3;
    case _SC_CLK_TCK:          return 100;
    default: errno = EINVAL;   return -1;
    }
}

/* ---- things that do not exist here -------------------------------------------------*/
int   pipe(int fd[2]) { (void)fd; errno = ENOSYS; return -1; }
/* Except the Vulkan driver, which is linked into the program with the renderer. */
extern void vkGetInstanceProcAddr(void) __attribute__((weak));
void* dlopen(const char* n, int f) { (void)f; return vkGetInstanceProcAddr && n && strstr(n, "libvulkan") ? (void*)&vkGetInstanceProcAddr : NULL; }
void* dlsym(void* h, const char* n) { return h && n && !strcmp(n, "vkGetInstanceProcAddr") ? h : NULL; }
int   dlclose(void* h) { (void)h; return 0; }
char* dlerror(void) { return (char*)"no shared libraries on this system"; }
int   dladdr(const void* a, Dl_info* i) { (void)a; (void)i; return 0; }
