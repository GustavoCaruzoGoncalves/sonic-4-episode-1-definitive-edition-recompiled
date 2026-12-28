#pragma once
#define SYS_gettid 178
#ifdef __cplusplus
extern "C"
#endif
/* The graphics driver brings a syscall() of its own for its Rust parts. */
long nx_syscall(long number, ...);
#define syscall nx_syscall
