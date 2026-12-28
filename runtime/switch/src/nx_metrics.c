/* The performance panel's readings on this console, in place of perf_metrics.c's /proc and
 * /sys. The GPU's load is not offered by the system; the panel then uses the renderer's
 * own timestamps. */
#include "nx_platform.h"
#include "perf_metrics.h"
#include "perf_panel.h"
#include <malloc.h>
#include <switch.h>

const char* perf_metrics_root = "";
static u64 s_cpu, s_at;
void perf_metrics_set_gpu(uint32_t vendor, uint32_t device) { (void)vendor; (void)device; }
void perf_metrics_restart(void) { s_cpu = nx_threads_cpu_ns(); s_at = nx_now_ns(); }
void perf_metrics_sample(perf_metrics* m)
{
    const u64 cpu = nx_threads_cpu_ns(), now = nx_now_ns();
    m->cpu = now - s_at > 100000000 ? (float)((double)(cpu - s_cpu) * 100.0 / (3.0 * (double)(now - s_at))) : PERF_PENDING;   /* of the three cores a game has */
    if (m->cpu > 100.0f) m->cpu = 100.0f;
    m->gpu = m->gpu_c = m->cpu_c = PERF_NA;
    m->ram_mb = (float)(mallinfo().uordblks / 1048576.0);
    static TsSession session;
    static int ready = -1;
    if (ready < 0) ready = R_SUCCEEDED(tsInitialize()) && R_SUCCEEDED(tsOpenSession(&session, TsDeviceCode_LocationExternal));
    float c;
    if (ready && R_SUCCEEDED(tsSessionGetTemperature(&session, &c))) m->cpu_c = c;      /* processor and GPU are one chip */
    s_cpu = cpu; s_at = now;
}
