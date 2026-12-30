/* Switch platform layer: what the pieces in this folder share. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* memory (nx_memory.c) */
int   nx_guest_fault(uint64_t address);        /* 1: the page is there now, retry */
void  nx_memory_report(void);
/* log (nx_log.c): stdout and stderr go to memory, a thread writes them to the SD card */
int   nx_log_open(const char* path);
void  nx_log_flush(void);
void  nx_log_crash(const char* text, size_t size);  /* usable from the crash handler */
/* threads (nx_threads.c) */
void  nx_thread_pointer(void);                 /* main thread; pthread_create does it for the others */
void  nx_thread_register(const char* name);
void  nx_threads_report(unsigned frames);
uint64_t nx_threads_cpu_ns(void);
void  nx_profile_start(void);                  /* nx_profile.c */
void  nx_profile_save(void);
uint64_t nx_now_ns(void);
size_t nx_log_read(uint64_t* cursor, char* out, size_t size);   /* bytes after *cursor still in memory */
extern int nx_dev_mode;                        /* started by sonic4-dev.nro: ending restarts the application */
#ifndef NX_APP_ROOT                             /* a release has its own folder */
#define NX_APP_ROOT "/switch/sonic4-probe"
#endif
extern int nx_restart;                         /* ending starts the home screen entry again: back to its launcher */
void  nx_wake_cost_report(void);
void  nx_threads_dump(void);
void  nx_train_save(void);                     /* nx_train.c */
void  nx_threads_named(const char* const* names, uint64_t* out, uint64_t* waits, unsigned n);
void  nx_frames_save(void);                    /* bench/rsx_count_backend.c */
void  nx_record_save(void);                    /* bench/rsx_count_backend.c */
void  nx_vmx_test(void);                       /* nx_vmx_test.cpp */
void  nx_dock_clocks_start(void);              /* nx_dock_test.c: measuring only */
void  nx_dock_clocks_end(void);
/* end the application (nx_posix.c) */
void  nx_exit(int code) __attribute__((noreturn));
/* files (nx_posix.c): bring back a file whose replacement was cut short. 1: brought back */
int   nx_recover_file(const char* path);
#ifdef __cplusplus
}
#endif
