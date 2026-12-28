/* mmap for Horizon (src/nx_memory.c). Only what the runtime uses: anonymous
 * private memory, and the 4 GiB guest window. No file mappings. */
#pragma once
#include <stddef.h>
#include <sys/types.h>
#define PROT_NONE 0
#define PROT_READ 1
#define PROT_WRITE 2
#define PROT_EXEC 4
#define MAP_SHARED 1
#define MAP_PRIVATE 2
#define MAP_FIXED 0x10
#define MAP_ANONYMOUS 0x20
#define MAP_ANON MAP_ANONYMOUS
#define MAP_NORESERVE 0x4000
#define MAP_FAILED ((void*)-1)
#define MADV_DONTNEED 4
/* The graphics driver has functions of these names for its own use. */
#define mmap nx_mmap
#define munmap nx_munmap
#define mprotect nx_mprotect
#define madvise nx_madvise
#ifdef __cplusplus
extern "C" {
#endif
void* mmap(void*, size_t, int, int, int, off_t);
int munmap(void*, size_t);
int mprotect(void*, size_t, int);
int madvise(void*, size_t, int);
#ifdef __cplusplus
}
#endif
