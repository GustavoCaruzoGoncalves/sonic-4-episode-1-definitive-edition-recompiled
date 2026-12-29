/* What the console needs before the online client linked into the game can run: the network, the
 * date and a thread that never goes before the game's own. Called on that thread. */
#include "nx_devlink.h"
#include <switch.h>
#include <stdio.h>

void nxl_time_check(int network);                    /* launcher/switch/native/glc_abi.c */

void nx_online_begin(void)
{
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x3B);
    const int network = nx_dev_sockets();
    nxl_time_check(network);
    fprintf(stderr, "[online] network: %s\n", network ? "open" : "not available");
}
