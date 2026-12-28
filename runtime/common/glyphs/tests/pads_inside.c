/* Controllers that exist only inside one running game, for tests on a PC where other games are
 * open (virtual_pads.py makes them for the whole system, and every game would see them).
 *   cc -shared -fPIC pads_inside.c -o pads.so $(sdl2-config --cflags) -ldl
 *   LD_PRELOAD=pads.so PADS_FIFO=file game ;  echo "tap ps5 a" > file
 * Commands as in virtual_pads.py, except sleep. SDL sees the vendor and the product; the type it
 * gives them is "virtual", so what SDL itself would call the device is not tested here. */
#define _GNU_SOURCE
#include <SDL.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static const struct { const char* name; Uint16 vid, pid; } models[] = {
    {"xbox360", 0x045E, 0x028E}, {"xboxone", 0x045E, 0x02EA}, {"xboxseries", 0x045E, 0x0B12}, {"ps3", 0x054C, 0x0268},
    {"ps4", 0x054C, 0x09CC}, {"ps5", 0x054C, 0x0CE6}, {"pro", 0x057E, 0x2009}, {"generic", 0x1234, 0x5678}, {"newxbox", 0x045E, 0xFFF1},
};
#define N (int)(sizeof models / sizeof *models)
static const char* const buttons[] = {"a", "b", "x", "y", "select", "mode", "start", "l3", "r3", "lb", "rb", "up", "down", "left", "right"};
static SDL_JoystickID ids[N];
static SDL_Joystick* open_[N];
static struct { Uint32 at; int pad, button; } release[64];

static void set(int p, int b, int on)
{
    if (!open_[p]) return;
    if (b < 15) SDL_JoystickSetVirtualButton(open_[p], b, (Uint8)on);
    else SDL_JoystickSetVirtualAxis(open_[p], b - 15 + 4, on ? 32767 : -32768);
}
static int button_of(const char* s)
{
    for (int i = 0; i < 15; i++) if (!strcmp(s, buttons[i])) return i;
    return !strcmp(s, "lt") ? 15 : !strcmp(s, "rt") ? 16 : -1;
}
static void command(const char* line)
{
    char what[16] = "", name[16] = "", arg[16] = "";
    int more = 0, y = 0;
    const int n = sscanf(line, "%15s %15s %15s %d", what, name, arg, &more);
    int p = 0;
    while (p < N && strcmp(models[p].name, name)) p++;
    if (n < 2 || p == N) return;
    if (!strcmp(what, "add") && !open_[p]) {
        SDL_VirtualJoystickDesc d;
        SDL_zero(d);
        d.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION; d.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
        d.naxes = 6; d.nbuttons = 15; d.vendor_id = models[p].vid; d.product_id = models[p].pid; d.name = models[p].name;
        const int at = SDL_JoystickAttachVirtualEx(&d);
        open_[p] = at < 0 ? NULL : SDL_JoystickOpen(at);
        ids[p] = SDL_JoystickInstanceID(open_[p]);
        set(p, 15, 0); set(p, 16, 0);
        fprintf(stderr, "[pads] add %s: %s\n", name, open_[p] ? "ok" : SDL_GetError());
    } else if (!strcmp(what, "del") && open_[p]) {
        SDL_JoystickClose(open_[p]);
        open_[p] = NULL;
        for (int i = SDL_NumJoysticks(); i-- > 0;) if (SDL_JoystickGetDeviceInstanceID(i) == ids[p]) SDL_JoystickDetachVirtual(i);
    } else if (!strcmp(what, "stick") && open_[p] && sscanf(line, "%*s %*s %d %d", &more, &y) == 2) {
        SDL_JoystickSetVirtualAxis(open_[p], 0, (Sint16)more); SDL_JoystickSetVirtualAxis(open_[p], 1, (Sint16)y);
    } else {
        const int b = button_of(arg);
        if (b < 0) return;
        set(p, b, strcmp(what, "free") != 0);
        if (!strcmp(what, "tap")) for (int i = 0; i < 64; i++) if (!release[i].at) {
            release[i].at = SDL_GetTicks() + (Uint32)(more ? more : 100); release[i].pad = p; release[i].button = b;
            break;
        }
    }
}

void SDL_GameControllerUpdate(void)
{
    static void (*real)(void);
    static int fifo = -2;
    static char line[256];
    static size_t have;
    if (!real) real = (void (*)(void))dlsym(RTLD_NEXT, "SDL_GameControllerUpdate");
    if (fifo == -2) {
        const char* path = getenv("PADS_FIFO");
        if (path) mkfifo(path, 0600);
        fifo = path ? open(path, O_RDWR | O_NONBLOCK) : -1;
    }
    char c;
    while (fifo >= 0 && read(fifo, &c, 1) == 1) {
        if (c != '\n') { if (have < sizeof line - 1) line[have++] = c; continue; }
        line[have] = 0; have = 0;
        command(line);
    }
    for (int i = 0; i < 64; i++) if (release[i].at && SDL_GetTicks() >= release[i].at) { release[i].at = 0; set(release[i].pad, release[i].button, 0); }
    real();
}
