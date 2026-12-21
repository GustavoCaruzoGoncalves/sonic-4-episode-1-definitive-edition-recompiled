/*
 * ps3_native_system_manager -- System management for PS3 games
 *
 * Provides cellSysutil and system-level functions on Linux.
 */

#define _POSIX_C_SOURCE 200809L
#include <time.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>
#include <sys/utsname.h>

#include "ps3emu/ps3types.h"
#include "ps3emu/error_codes.h"

extern "C" {

int32_t ps3_native_sys_get_sdk_version(uint32_t* version)
{
    *version = 0x03080000u; /* FW 3.80 */
    return CELL_OK;
}

int32_t ps3_native_sys_get_console_snd_info(void* info)
{
    memset(info, 0, 64);
    return CELL_OK;
}

int32_t ps3_native_sys_get_hw_config(uint32_t* config)
{
    *config = 0xFFFFFFFF; /* All hardware available */
    return CELL_OK;
}

int32_t ps3_native_sys_get_random_number(uint64_t* out)
{
    FILE* f = fopen("/dev/urandom", "rb");
    if (!f) {
        *out = (uint64_t)time(nullptr);
        return CELL_OK;
    }
    fread(out, 8, 1, f);
    fclose(f);
    return CELL_OK;
}

int32_t ps3_native_sys_time_get_current_time(uint64_t* time, uint32_t* tz)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    /* Unix epoch to PS3 epoch (2000-01-01 = 946684800 seconds) */
    uint64_t ps3_sec = ts.tv_sec - 946684800ull;
    *time = (uint64_t)ps3_sec * 1000000ull + ts.tv_nsec / 1000;
    *tz = 0;
    return CELL_OK;
}

int32_t ps3_native_sys_process_get_id(uint64_t* pid)
{
    *pid = (uint64_t)getpid();
    return CELL_OK;
}

} /* extern "C" */
