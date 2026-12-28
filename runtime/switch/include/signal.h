/* Horizon has no signals. The runtime installs handlers for its diagnostics; the calls
 * succeed and the handlers never run (faults go to src/nx_exception.s). */
#pragma once
#include_next <signal.h>
#include <pthread.h>
#undef sigemptyset
#undef sigaction
#undef siginfo_t
#undef sa_handler
#undef sa_sigaction
#define siginfo_t nx_siginfo_t
#define sigaction nx_sigaction
typedef struct { int si_signo, si_code; void* si_addr; } nx_siginfo_t;
struct nx_sigaction {
    union { void (*nx_handler)(int); void (*nx_action)(int, nx_siginfo_t*, void*); } nx_u;
    sigset_t sa_mask;
    int sa_flags;
};
#define sa_handler   nx_u.nx_handler
#define sa_sigaction nx_u.nx_action
#undef SA_SIGINFO
#undef SA_RESTART
#undef SA_NODEFER
#define SA_SIGINFO 2
#define SA_RESTART 4
#define SA_NODEFER 8
#ifndef SA_ONSTACK
#define SA_ONSTACK 16
#endif
#define PS3_SUSPEND_SIGNAL 27
#define sigemptyset(s) (*(s) = 0, 0)
static inline int nx_sigaction(int sig, const struct nx_sigaction* act, struct nx_sigaction* old)
{
    (void)sig; (void)act;
    if (old) { struct nx_sigaction none = {0}; *old = none; }
    return 0;
}
#ifndef SIGBUS
#define SIGBUS 10
#endif
#ifndef SIGPROF
#define SIGPROF 27
#endif
#ifndef SIGPIPE
#define SIGPIPE 13
#endif
enum { BUS_ADRALN = 1, BUS_ADRERR, BUS_OBJERR };
enum { SEGV_MAPERR = 1, SEGV_ACCERR };
enum { ILL_ILLOPC = 1, ILL_PRVOPC = 5, ILL_PRVREG = 6 };
enum { FPE_INTDIV = 1, FPE_INTOVF, FPE_FLTDIV, FPE_FLTOVF, FPE_FLTUND, FPE_FLTRES, FPE_FLTINV, FPE_FLTSUB };
#ifdef __cplusplus
extern "C"
#endif
int pthread_kill(pthread_t, int);
