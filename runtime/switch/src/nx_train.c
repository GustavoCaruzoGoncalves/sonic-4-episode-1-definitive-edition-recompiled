/* Training build (configure.py --train): counts how often every branch is taken and writes the
 * counts at the end, as game/switch.profraw. Clang's own runtime does the work; what it expects
 * from Android's C library is here. */
#ifdef NX_TRAIN
#include "nx_platform.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
int __llvm_profile_runtime;
char __sF[1024];                                       /* bionic's stdin, stdout, stderr */
const char __ehdr_start[64];
int __llvm_write_binary_ids(void* writer) { (void)writer; return 0; }
uint64_t __llvm_profile_get_size_for_buffer(void);
int __llvm_profile_write_buffer(char*);
void nx_train_save(void)
{
    const uint64_t size = __llvm_profile_get_size_for_buffer();
    char* data = malloc(size);
    FILE* f = fopen("/switch/sonic4-probe/game/switch.profraw", "wb");
    int ok = data && f && !__llvm_profile_write_buffer(data) && fwrite(data, 1, size, f) == size;
    if (f) ok &= !fclose(f);
    fprintf(stderr, "[train] %llu bytes: %s\n", (unsigned long long)size, ok ? "ok" : "FAILED");
}
#else
void nx_train_save(void) {}
#endif
