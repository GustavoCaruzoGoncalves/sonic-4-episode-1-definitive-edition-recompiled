/* online_ranking.c -- loads the online client and puts it behind sceNpScore.
 *
 * SONIC4_ONLINE_LIB, SONIC4_ONLINE_DIR and SONIC4_ONLINE_API come from the launcher. Without
 * a server there is only the panel of the title screen, with the saved games. Without the others,
 * or when the library cannot be loaded, nothing is installed and the game is the offline one. Loading and opening the session happen on a thread of their own.
 */
#include "online_ranking.h"
#include "np_ranking.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __SWITCH__
void nx_online_begin(void);      /* runtime/switch/online */
#endif
#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#else
#  include <dlfcn.h>
#  include <pthread.h>
#  include <unistd.h>
#endif

#define ERROR_NOT_BEST   ((int32_t)0x8002A415u)
#define ERROR_NO_ENTRY   ((int32_t)0x8002A412u)
#define ERROR_NO_SERVER  ((int32_t)0x8002A1A1u)

static struct {
    uint32_t (*abi)(void);
    int  (*start)(const char*, const char*, const char*, const char*);
    int  (*name)(char*, uint32_t);
    void (*act_result)(const s4on_result*);
    int  (*upload)(const s4on_result*);
    int  (*ranking)(uint32_t, uint32_t, uint32_t);
    int  (*own_entry)(uint32_t);
    int  (*poll)(int, s4on_answer*);
    void (*drop)(int);
    int  (*friends_ranking)(uint32_t);
    uint32_t (*friend_count)(void);
    int  (*friend_name)(uint32_t, char*, uint32_t);
    void (*stage)(int);
} api;
static online_panel_api panel;

/* Published last, read from any thread. */
static volatile int g_ready, g_panel;

#ifndef __SWITCH__
static void* library_symbol(void* lib, const char* name)
{
#ifdef _WIN32
    return (void*)GetProcAddress((HMODULE)lib, name);
#else
    return dlsym(lib, name);
#endif
}

static void* library_open(const char* path)
{
#ifdef _WIN32
    wchar_t wide[1024];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, 1024)) return NULL;
    return (void*)LoadLibraryW(wide);
#else
    void* lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) fprintf(stderr, "[online] %s\n", dlerror());
    return lib;
#endif
}
#endif

/* The handle holds 16 characters and an account name up to 20. The own name must be the one
 * GetNpId gives; another player's that shortens to the same is told apart. */
static void online_id(char out[17], const char* name, int mine)
{
    char own[24] = {0};
    snprintf(out, 17, "%.16s", name);
    if (!mine && api.name(own, sizeof own) && !strncmp(out, own, 16)) out[strlen(out) - 1] = '~';
}

static int svc_signed_in(void) { char name[24]; return api.name(name, sizeof name); }

static const char* svc_online_id(void)
{
    static char id[17];
    char name[24] = "";
    if (api.name(name, sizeof name)) snprintf(id, sizeof id, "%.16s", name);
    return id;
}

static const char* unranked_file(void)
{
    static char path[1024];
    const char* root = getenv("PS3_GAMEDATA_ROOT");
    if (!root || !*root) return NULL;
    snprintf(path, sizeof path, "%s/unranked_records.txt", root);
    return path;
}

#define REQUEST_KEPT_OUT 0x7FFFFFF0      /* answered here: nothing was sent */

static int svc_record(uint32_t board, int64_t score, const uint32_t info[2])
{
    s4on_result r;
    if (score < 0 || score > 0x7FFFFFFF || !online_board(board, info[1], &r)) return 0;
    r.value = (uint32_t)score;
    const char* unranked = unranked_file();
    if (unranked && online_kept_out(unranked, &r)) {
        fprintf(stderr, "[online] a record made with other physics is not sent\n");
        return REQUEST_KEPT_OUT;
    }
    r.tag = info[0] & 0xFFu;
    return api.upload(&r);
}

static int svc_poll(int request, np_ranking_reply* reply)
{
    if (request == REQUEST_KEPT_OUT) {
        memset(reply, 0, sizeof *reply);
        reply->error = ERROR_NOT_BEST;
        return 1;
    }
    s4on_answer* a = (s4on_answer*)malloc(sizeof *a);
    if (!a) return 0;
    const int done = api.poll(request, a);
    if (done) {
        memset(reply, 0, sizeof *reply);
        reply->error = a->status == S4ON_OK ? 0 : a->status == S4ON_NOT_BEST ? ERROR_NOT_BEST : ERROR_NO_SERVER;
        reply->rank = a->rank;
        reply->total = a->players;
        reply->count = a->count;
        for (uint32_t i = 0; i < a->count && i < NP_RANKING_ROWS; i++) {
            const s4on_row* from = &a->rows[i];
            np_ranking_row* to = &reply->rows[i];
            online_id(to->online_id, from->name, from->mine != 0);
            to->position = from->position;
            to->rank = from->rank;
            to->score = from->value;
            to->info[0] = from->tag;
            to->info[1] = from->super_sonic;
            to->recorded_unix_ms = from->achieved_ms;
        }
    }
    free(a);
    return done;
}

static int svc_range(uint32_t board, uint32_t start, uint32_t count) { return api.ranking(board, start, count); }
static int svc_own(uint32_t board) { return api.own_entry(board); }
static int svc_friends(uint32_t board) { return api.friends_ranking(board); }
static void svc_drop(int request) { if (request != REQUEST_KEPT_OUT) api.drop(request); }
static uint32_t svc_friend_count(void) { return api.friend_count(); }
static int svc_friend_id(uint32_t index, char out[17])
{
    char name[24];
    if (!api.friend_name(index, name, sizeof name)) return 0;
    online_id(out, name, 0);
    return 1;
}

static const np_ranking_service service = {
    svc_signed_in, svc_online_id, svc_record, svc_range, svc_own, svc_friends, svc_poll, svc_drop,
    svc_friend_count, svc_friend_id,
};

static void load(void)
{
    const char* path = getenv("SONIC4_ONLINE_LIB");
    const char* dir = getenv("SONIC4_ONLINE_DIR");
    const char* server = getenv("SONIC4_ONLINE_API");
    const int online = server && *server;
    const char* version = getenv("SONIC4_GAME_VERSION");
    int whole = 1;
#ifdef __SWITCH__
    /* No shared libraries there: the client is part of the program. */
    nx_online_begin();
#define GET(field) (api.field = s4on_##field)
#else
    void* lib = library_open(path);
    if (!lib) { fprintf(stderr, "[online] %s not loaded; playing offline\n", path); return; }
#define GET(field) (*(void**)&api.field = library_symbol(lib, "s4on_" #field), whole = whole && api.field)
#endif
    GET(abi); GET(start); GET(name); GET(act_result); GET(upload);
    GET(ranking); GET(own_entry); GET(poll); GET(drop);
    GET(friends_ranking); GET(friend_count); GET(friend_name); GET(stage);
#undef GET
#ifdef __SWITCH__
#define GET(field) (panel.field = s4on_##field)
#else
#define GET(field) (*(void**)&panel.field = library_symbol(lib, "s4on_" #field), whole = whole && panel.field)
#endif
    GET(profile); GET(save_path); GET(unlocked); GET(panel_start); GET(panel_open); GET(panel_key);
    GET(panel_text); GET(panel_field); GET(panel_state); GET(panel_icon); GET(badge_width); GET(sheet);
#undef GET
    if (!whole || api.abi() != S4ON_ABI) {
        fprintf(stderr, "[online] %s does not match this game; playing offline\n", path);
        return;
    }
    const char* gamedata = getenv("PS3_GAMEDATA_ROOT");
    const int signed_in = api.start(dir, online ? server : "", version ? version : "", gamedata ? gamedata : "");
    fprintf(stderr, "[online] ready, %s\n", !online ? "no server" : signed_in ? "signed in" : "nobody signed in");
    if (online) np_ranking = &service;
    /* 0 only leaves the game's own Rankings screen; the player turned the rest off. */
    const char* automatic = getenv("SONIC4_ONLINE_AUTO");
    g_ready = online && (!automatic || strcmp(automatic, "0"));
    const char* description = getenv("SONIC4_ACCOUNTS_FILE");
    if (description && *description && gamedata && *gamedata) {
        panel.panel_start(description);
        g_panel = 1;
    }
    /* What friends may see. The library decides whether anything of it is sent. */
    for (;;) {
#ifdef _WIN32
        Sleep(1000);
#else
        sleep(1);
#endif
        api.stage(online_stage_now());
    }
}

#ifdef _WIN32
static DWORD WINAPI load_thread(LPVOID unused) { (void)unused; load(); return 0; }
#else
static void* load_thread(void* unused) { (void)unused; load(); return NULL; }
#endif

static void startup(void)
{
    const char* names[] = { "SONIC4_ONLINE_LIB", "SONIC4_ONLINE_DIR" };
    for (int i = 0; i < 2; i++) {
        const char* v = getenv(names[i]);
        if (!v || !*v) return;
    }
#ifdef _WIN32
    HANDLE t = CreateThread(NULL, 0, load_thread, NULL, 0, NULL);
    if (t) CloseHandle(t);
#else
    pthread_t t;
    if (!pthread_create(&t, NULL, load_thread, NULL)) pthread_detach(t);
#endif
}

void online_ranking_install(void) { np_ranking_startup = startup; }

const online_panel_api* online_panel(void) { return g_panel ? &panel : NULL; }
int online_panel_types(void) { return g_panel && panel.panel_state() & S4ON_PANEL_TYPING; }
int online_panel_typed(const char* utf8)
{
    if (!g_panel) return 0;
    const uint32_t state = panel.panel_state();
    if (!(state & S4ON_PANEL_TYPING) && !(state & S4ON_PANEL_OPEN && utf8[0] == 0x1b)) return 0;
    panel.panel_text(utf8);
    return 1;
}

void online_ranking_act_unranked(const online_act_end* end)
{
    s4on_result r;
    const char* file = unranked_file();
    if (file && online_result_of(end, &r)) online_keep_out(file, &r);
}

void online_ranking_act_end(const online_act_end* end)
{
    s4on_result r;
    if (g_ready && online_result_of(end, &r)) api.act_result(&r);   /* only leaves a message */
}
