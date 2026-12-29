/* What the console says about itself, and its screen. Everything here only reads. */
#include "nx_devlink.h"
#include <switch.h>
#include <stdio.h>

static size_t s_at;
#define ADD(...) do { int k = snprintf(out + s_at, size - s_at, __VA_ARGS__); if (k > 0 && s_at + (size_t)k < size) s_at += (size_t)k; } while (0)

static void clock_of(char* out, size_t size, const char* name, PcvModuleId module)
{
    ClkrstSession s; u32 hz = 0;
    if (R_FAILED(clkrstOpenSession(&s, module, 3))) return;
    if (R_SUCCEEDED(clkrstGetClockRate(&s, &hz))) ADD("%s_mhz=%.1f\n", name, hz / 1e6);
    clkrstCloseSession(&s);
}

size_t nx_dev_info(char* out, size_t size)
{
    s_at = 0;
    const u32 v = hosversionGet();
    ADD("firmware=%u.%u.%u atmosphere=%s\n", HOSVER_MAJOR(v), HOSVER_MINOR(v), HOSVER_MICRO(v), hosversionIsAtmosphere() ? "yes" : "no");
    ADD("applet_type=%d docked=%d process_handle=%d\n", (int)appletGetAppletType(),
        appletGetOperationMode() == AppletOperationMode_Console, envGetOwnProcessHandle() != INVALID_HANDLE);
    u64 used = 0, total = 0, id = 0;
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetProcessId(&id, CUR_PROCESS_HANDLE);
    ADD("process=%llu memory_mib=%llu/%llu uptime_s=%llu\n", (unsigned long long)id, (unsigned long long)(used >> 20),
        (unsigned long long)(total >> 20), (unsigned long long)(armTicksToNs(armGetSystemTick()) / 1000000000));
    if (R_SUCCEEDED(clkrstInitialize())) {
        clock_of(out, size, "cpu", PcvModuleId_CpuBus);
        clock_of(out, size, "gpu", PcvModuleId_GPU);
        clock_of(out, size, "ram", PcvModuleId_EMC);
        clkrstExit();
    }
    if (R_SUCCEEDED(psmInitialize())) {
        u32 percent = 0; PsmChargerType charger = 0;
        if (R_SUCCEEDED(psmGetBatteryChargePercentage(&percent)) && R_SUCCEEDED(psmGetChargerType(&charger)))
            ADD("battery=%u%% charging=%d\n", percent, charger != PsmChargerType_Unconnected);
        psmExit();
    }
    if (R_SUCCEEDED(tsInitialize())) {
        TsSession s; float c = 0;
        if (R_SUCCEEDED(tsOpenSession(&s, TsDeviceCode_LocationExternal))) {
            if (R_SUCCEEDED(tsSessionGetTemperature(&s, &c))) ADD("soc_celsius=%.1f\n", c);
            tsSessionClose(&s);
        }
        tsExit();
    }
    return s_at;
}

size_t nx_dev_screenshot(void* out, size_t size)
{
    u64 got = 0;
    if (R_FAILED(capsscInitialize())) return 0;
    const Result rc = capsscCaptureJpegScreenShot(&got, out, size, ViLayerStack_Screenshot, 1000000000);
    capsscExit();
    return R_SUCCEEDED(rc) ? (size_t)got : 0;
}

int nx_dev_sockets(void)
{
    SocketInitConfig c = *socketGetDefaultInitConfig();
    c.tcp_tx_buf_size = c.tcp_rx_buf_size = 0x20000;
    c.tcp_tx_buf_max_size = c.tcp_rx_buf_max_size = 0x40000;
    const Result rc = socketInitialize(&c);          /* the link and the online client both ask */
    return R_SUCCEEDED(rc) || rc == MAKERESULT(Module_Libnx, LibnxError_AlreadyInitialized);
}
