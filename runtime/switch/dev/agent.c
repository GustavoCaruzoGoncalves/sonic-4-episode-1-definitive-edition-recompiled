/* sonic4-dev.nro: waits for the PC (scripts/switch_dev.py), stores what it sends and
 * starts it. A test ends by restarting the application, which brings this back. */
#include "nx_devlink.h"
#include <switch.h>
#include <arpa/inet.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define ROOT "/switch/sonic4-probe"
static int s_leave;
static int run(const char* path, const char* args)
{
    static char full[600], argv[1200];
    snprintf(full, sizeof full, "sdmc:%s", path);
    snprintf(argv, sizeof argv, "\"%s\" --dev %s", full, args);
    if (R_FAILED(envSetNextLoad(full, argv))) return -1;
    s_leave = 1;
    return 0;
}
static int stop(void) { return 0; }                    /* nothing is running */
static const nx_devlink_app app = { "agent", ROOT, nx_dev_info, nx_dev_screenshot, NULL, run, stop, NULL };

int main(void)
{
    consoleInit(NULL);
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad; padInitializeDefault(&pad);
    appletSetMediaPlaybackState(true);                 /* the console stays awake while this waits */
    const int net = nx_dev_sockets();
    printf("\n  Sonic 4 - ferramenta de desenvolvimento\n\n  Deixe esta tela aberta. O PC faz o resto.\n  Aperte + para sair.\n");
    int open = 0; unsigned served = 0; u32 shown = 1;
    while (appletMainLoop() && !s_leave) {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus) break;
        if (net && !open) open = nx_devlink_open(&app);
        if (open) {
            const int r = nx_devlink_poll(30);
            if (r > 0) ++served;
            if (r < 0) { nx_devlink_close(); open = 0; }
        } else svcSleepThread(200000000);
        struct in_addr a = { (in_addr_t)gethostid() };
        if (a.s_addr != shown || served) {
            shown = a.s_addr; served = 0;
            printf("\x1b[9;1H  Endereco: %-18s %-24s", inet_ntoa(a), open ? "pronto" : net ? "sem dev.token" : "sem rede");
        }
        consoleUpdate(NULL);
    }
    nx_devlink_close();
    if (net) socketExit();
    appletSetMediaPlaybackState(false);
    consoleExit(NULL);
    return 0;
}
