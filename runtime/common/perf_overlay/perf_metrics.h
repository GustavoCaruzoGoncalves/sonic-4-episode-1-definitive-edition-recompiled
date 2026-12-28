/* perf_metrics.h -- CPU, GPU, memory and temperature readings of this machine.
 * Called only from the overlay's own thread, about twice a second. */
#ifndef SONIC4_PERF_METRICS_H
#define SONIC4_PERF_METRICS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float cpu, gpu;        /* percent */
    float cpu_c, gpu_c;    /* degrees Celsius */
    float ram_mb;          /* this process */
} perf_metrics;            /* PERF_NA / PERF_PENDING as in perf_panel.h */

/* PCI ids of the GPU in use, so a machine with two reads the right one. A
 * device of 0 matches any GPU of the vendor; a vendor of 0 matches any. */
void perf_metrics_set_gpu(uint32_t vendor, uint32_t device);
/* Forget the previous counters: the next sample starts a new interval. */
void perf_metrics_restart(void);
void perf_metrics_sample(perf_metrics* m);

/* Prefix for /proc and /sys, for the tests. */
extern const char* perf_metrics_root;

#ifdef __cplusplus
}
#endif
#endif
