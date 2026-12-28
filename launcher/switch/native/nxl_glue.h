/* Pieces shared with runtime/switch: these names are the ones its files call. */
#pragma once
#include <stddef.h>
#include <stdint.h>
int    nx_log_open(const char* path);
void   nx_log_close(void);                           /* the game's log has no end; this one does */
void   nx_log_flush(void);
void   nx_log_crash(const char* text, size_t size);
size_t nx_log_read(uint64_t* cursor, char* out, size_t size);
void   nx_thread_pointer(void);
void   nx_exit(int code) __attribute__((noreturn));
