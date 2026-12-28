/* Included ahead of every runtime source (-include): POSIX the toolchain leaves out. */
#pragma once
#ifndef __ASSEMBLER__
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#ifdef __cplusplus
extern "C" {
#endif
int pthread_mutex_timedlock(pthread_mutex_t*, const struct timespec*);
int pthread_setname_np(pthread_t, const char*);
time_t timegm(struct tm*);
int gettid(void);
int clock_nanosleep(clockid_t, int, const struct timespec*, struct timespec*);
int setpriority(int, id_t, int);
#ifdef __cplusplus
}
#endif
#include <setjmp.h>
#define _setjmp setjmp
#define _longjmp longjmp
#ifndef PTHREAD_STACK_MIN
#define PTHREAD_STACK_MIN 0x4000
#endif
#ifndef TIMER_ABSTIME
#define TIMER_ABSTIME 4
#endif
#ifndef PRIO_PROCESS
#define PRIO_PROCESS 0
#endif
#ifndef RENAME_NOREPLACE
#define RENAME_NOREPLACE 1
#endif
#ifndef SYS_renameat2
#define SYS_renameat2 276
#endif
#ifndef CLOCK_MONOTONIC
#define CLOCK_MONOTONIC ((clockid_t)4)
#endif
#ifndef CLOCK_THREAD_CPUTIME_ID
#define CLOCK_THREAD_CPUTIME_ID ((clockid_t)3)
#endif
#endif
