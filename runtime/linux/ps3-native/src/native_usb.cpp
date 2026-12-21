/*
 * ps3_native_usb -- USB device emulation for PS3 games
 *
 * Minimal USB device support. Most games don't need real USB access
 * in practice; this provides stubs that return success.
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ps3emu/ps3types.h"
#include "ps3emu/error_codes.h"

extern "C" {

int32_t ps3_native_usb_init(void)
{
    fprintf(stderr, "[usb] USB subsystem initialized (stub)\n");
    return CELL_OK;
}

int32_t ps3_native_usb_get_device_list(uint32_t* count, void* list, uint32_t max_devices)
{
    *count = 0;
    (void)list;
    (void)max_devices;
    return CELL_OK;
}

int32_t ps3_native_usb_open(uint32_t* handle, uint32_t device_id)
{
    (void)device_id;
    *handle = 0;
    return CELL_ENODEV;
}

int32_t ps3_native_usb_close(uint32_t handle)
{
    (void)handle;
    return CELL_OK;
}

int32_t ps3_native_usb_control_transfer(uint32_t handle, void* setup, void* data,
                                         uint32_t size, uint32_t* transferred)
{
    (void)handle; (void)setup; (void)data; (void)size;
    *transferred = 0;
    return CELL_ENODEV;
}

int32_t ps3_native_usb_bulk_transfer(uint32_t handle, uint32_t endpoint,
                                      void* data, uint32_t size, uint32_t* transferred)
{
    (void)handle; (void)endpoint; (void)data; (void)size;
    *transferred = 0;
    return CELL_ENODEV;
}

void ps3_native_usb_shutdown(void)
{
    fprintf(stderr, "[usb] USB subsystem shut down\n");
}

} /* extern "C" */
