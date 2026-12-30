/*
 * ps3recomp - sceNpTrophy HLE implementation
 *
 * Trophy management with persistent storage.  Unlocked trophies are saved
 * to a JSON file at gamedata/trophies/{commId}.json.
 *
 * JSON format (hand-written, no external dependency):
 * { "trophies": [ { "id": N, "timestamp": T }, ... ] }
 */

#include "sceNpTrophy.h"
#include "trophy_pack.h"
#include "trophy_overlay.h"
#include "../system/cellSysutil.h"
#include "ps3emu/guest_call.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdint.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif
#include "../../runtime/ppu/ppu_memory.h"   /* vm_base (guest mem) */
#include "ps3emu/endian.h"                   /* ps3_bswap64 -- guest is big-endian */
#include "../guest_struct.h"   /* GUEST_EA, guest_struct_load/store */
/* HLE args arrive as guest effective addresses; translate before deref. */
#define GUEST_PTR(p, T) ((T)((p) ? (void*)(vm_base + (uint32_t)(uintptr_t)(p)) : (void*)0))

#ifdef _WIN32
#include <direct.h>
#include <io.h>
#define mkdir_p(path) _mkdir(path)
#define PATH_SEP '\\'
#else
#include <sys/stat.h>
#include <unistd.h>
#define mkdir_p(path) mkdir(path, 0755)
#define PATH_SEP '/'
#endif

/* ---------------------------------------------------------------------------
 * Internal state
 * -----------------------------------------------------------------------*/

static int s_trophy_initialized = 0;
static TrophyPack s_pack;

/* Disk space a trophy set needs before it is installed (typical pack size). */
#define TROPHY_PACK_SIZE ((u64)(1024 * 1024))
static char s_storage_path[512] = "gamedata/trophies";
static int  s_storage_path_set = 0;

/* $PS3_GAMEDATA_ROOT (see cellSaveData.c) moves the default next to the saves;
 * an explicit sceNpTrophySetStoragePath still wins. */
static void trophy_adopt_gamedata_root(void)
{
    static int s_done = 0;
    if (s_done || s_storage_path_set) return;
    s_done = 1;
    const char* own = getenv("PS3_TROPHY_ROOT");
    if (own && *own) {
        snprintf(s_storage_path, sizeof(s_storage_path), "%s", own);
        return;
    }
    const char* env = getenv("PS3_GAMEDATA_ROOT");
    if (env && *env)
        snprintf(s_storage_path, sizeof(s_storage_path), "%s/trophies", env);
}

/* Per-context data */
typedef struct {
    int                      in_use;
    int                      registered;
    SceNpCommunicationId     commId;
    u8                       unlocked[SCE_NP_TROPHY_MAX_NUM_TROPHIES];
    u64                      unlock_time[SCE_NP_TROPHY_MAX_NUM_TROPHIES];
    u32                      total_trophies;
} TrophyContext;

typedef struct {
    int in_use;
} TrophyHandle;

/* ID zero is the firmware invalid sentinel; retain all four usable slots. */
static TrophyContext s_contexts[SCE_NP_TROPHY_MAX_CONTEXTS + 1];
static TrophyHandle  s_handles[SCE_NP_TROPHY_MAX_HANDLES + 1];

/* ---------------------------------------------------------------------------
 * Persistent storage helpers
 * -----------------------------------------------------------------------*/

static void trophy_ensure_dir(void)
{
    char tmp[512];
    char* p;

    trophy_adopt_gamedata_root();
    strncpy(tmp, s_storage_path, sizeof(tmp) - 1);
    tmp[sizeof(tmp) - 1] = '\0';

    /* Create directories recursively */
    for (p = tmp + 1; *p; p++) {
        if (*p == '/' || *p == '\\') {
            *p = '\0';
            mkdir_p(tmp);
            *p = PATH_SEP;
        }
    }
    mkdir_p(tmp);
}

static void trophy_get_filepath(const SceNpCommunicationId* commId,
                                 char* buf, size_t bufsize)
{
    trophy_adopt_gamedata_root();
    snprintf(buf, bufsize, "%s/%s.json", s_storage_path, commId->data);
}

static void trophy_rich_filepath(const SceNpCommunicationId* commId,
                                 char* buf, size_t bufsize)
{
    trophy_adopt_gamedata_root();
    snprintf(buf, bufsize, "%s/%s.achievements.json", s_storage_path, commId->data);
}

static int trophy_replace_file(const char* tmp, const char* dest)
{
#ifdef _WIN32
    return MoveFileExA(tmp, dest, MOVEFILE_REPLACE_EXISTING) ? 0 : -1;
#else
    return rename(tmp, dest);
#endif
}

/* Every writer of these files ends the object with '}', so a file without the
 * trophies array or without that closing brace was cut short. */
static int trophy_file_valid(const char* path)
{
    char buf[16384];
    size_t n;
    FILE* fp = fopen(path, "rb");
    if (!fp) return 0;
    n = fread(buf, 1, sizeof buf - 1, fp);
    fclose(fp);
    buf[n] = 0;
    while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r' ||
                 buf[n - 1] == ' ' || buf[n - 1] == '\t'))
        n--;
    return n > 0 && buf[0] == '{' && buf[n - 1] == '}' &&
           strstr(buf, "\"trophies\"") != NULL;
}

static void trophy_save(TrophyContext* ctx)
{
    char filepath[1024], tmppath[1040], richpath[1024], richtmp[1040];
    FILE* fp;
    int first = 1;
    u32 i;

    trophy_ensure_dir();
    trophy_get_filepath(&ctx->commId, filepath, sizeof(filepath));
    snprintf(tmppath, sizeof(tmppath), "%s.tmp", filepath);

    /* Only a readable save may become the backup. */
    if (trophy_file_valid(filepath)) {
        FILE* old = fopen(filepath, "rb");
        if (old) {
            char bak[1040];
            FILE* out;
            char buf[4096];
            size_t n;
            fclose(old);
            snprintf(bak, sizeof bak, "%s.bak", filepath);
            old = fopen(filepath, "rb");
            out = old ? fopen(bak, "wb") : NULL;
            if (old && out) {
                while ((n = fread(buf, 1, sizeof buf, old)) > 0)
                    fwrite(buf, 1, n, out);
            }
            if (old) fclose(old);
            if (out) fclose(out);
        }
    }

    fp = fopen(tmppath, "w");
    if (!fp) {
        printf("[sceNpTrophy] WARNING: Could not save trophies to %s\n",
               filepath);
        return;
    }

    fprintf(fp, "{\n  \"trophies\": [");
    for (i = 0; i < ctx->total_trophies; i++) {
        if (ctx->unlocked[i]) {
            if (!first) fprintf(fp, ",");
            fprintf(fp, "\n    { \"id\": %u, \"timestamp\": %llu }",
                    i, (unsigned long long)ctx->unlock_time[i]);
            first = 0;
        }
    }
    fprintf(fp, "\n  ]\n}\n");
    fflush(fp);
    if (ferror(fp)) { /* disk full: keep the previous file */
        fclose(fp);
        remove(tmppath);
        printf("[sceNpTrophy] WARNING: Could not write %s\n", tmppath);
        return;
    }
    fclose(fp);
    if (trophy_replace_file(tmppath, filepath) != 0)
        printf("[sceNpTrophy] WARNING: Could not replace %s\n", filepath);

    trophy_rich_filepath(&ctx->commId, richpath, sizeof(richpath));
    snprintf(richtmp, sizeof(richtmp), "%s.tmp", richpath);
    fp = fopen(richtmp, "w");
    if (!fp) return;
    fprintf(fp, "{\n  \"format_version\": 1,\n  \"comm_id\": \"%s\",\n  \"set_version\": \"%s\",\n  \"trophies\": [",
            ctx->commId.data, s_pack.loaded ? s_pack.set_version : "");
    first = 1;
    for (i = 0; i < ctx->total_trophies; i++) {
        if (!ctx->unlocked[i]) continue;
        if (!first) fprintf(fp, ",");
        fprintf(fp,
                "\n    { \"id\": %u, \"unlocked\": true, \"timestamp\": %llu, \"origin\": \"game\" }",
                i, (unsigned long long)ctx->unlock_time[i]);
        first = 0;
    }
    fprintf(fp, "\n  ],\n  \"sync\": { \"retroachievements\": { \"supported\": false } }\n}\n");
    fflush(fp);
    fclose(fp);
    trophy_replace_file(richtmp, richpath);
}

static void trophy_load(TrophyContext* ctx)
{
    char filepath[1024];
    FILE* fp;
    char line[256];

    trophy_get_filepath(&ctx->commId, filepath, sizeof(filepath));

    /* Primary, then the richer copy, then the backup: the same order the
     * launcher reads them. A damaged file falls through to the next one. */
    if (!trophy_file_valid(filepath)) {
        char primary[1024];
        snprintf(primary, sizeof primary, "%s", filepath);
        trophy_rich_filepath(&ctx->commId, filepath, sizeof(filepath));
        if (!trophy_file_valid(filepath)) {
            snprintf(filepath, sizeof filepath, "%.1019s.bak", primary);
            if (!trophy_file_valid(filepath))
                return; /* no saved data, all locked */
        }
        printf("[sceNpTrophy] %s is missing or damaged, using %s\n", primary, filepath);
    }
    fp = fopen(filepath, "r");
    if (!fp) return;

    /*
     * Simple JSON parser -- look for "id": N and "timestamp": T patterns.
     * This avoids any external JSON library dependency.
     */
    while (fgets(line, sizeof(line), fp)) {
        const char* id_pos = strstr(line, "\"id\":");
        if (id_pos) {
            u32 tid = 0;
            u64 ts = 0;
            const char* ts_pos;

            if (sscanf(id_pos, "\"id\": %u", &tid) == 1 &&
                tid < SCE_NP_TROPHY_MAX_NUM_TROPHIES) {
                ts_pos = strstr(line, "\"timestamp\":");
                if (ts_pos)
                    sscanf(ts_pos, "\"timestamp\": %llu",
                           (unsigned long long*)&ts);
                ctx->unlocked[tid] = 1;
                ctx->unlock_time[tid] = ts;
            }
        }
    }
    fclose(fp);

    printf("[sceNpTrophy] Loaded trophy data from %s\n", filepath);
}

/* The saved file doubles as the installed trophy set: firmware installs the
 * set on the first sceNpTrophyRegisterContext and it stays installed. */
static int trophy_installed(const TrophyContext* ctx)
{
    char filepath[1024];
    FILE* fp;

    trophy_get_filepath(&ctx->commId, filepath, sizeof(filepath));
    fp = fopen(filepath, "r");
    if (!fp) return 0;
    fclose(fp);
    return 1;
}

static u32 trophy_count_unlocked(TrophyContext* ctx)
{
    u32 count = 0;
    for (u32 i = 0; i < ctx->total_trophies; i++)
        if (ctx->unlocked[i]) count++;
    return count;
}

/* ---------------------------------------------------------------------------
 * API implementations
 * -----------------------------------------------------------------------*/

void sceNpTrophySetStoragePath(const char* path)
{
    path = GUEST_PTR(path, const char*);
    if (path) {
        strncpy(s_storage_path, path, sizeof(s_storage_path) - 1);
        s_storage_path[sizeof(s_storage_path) - 1] = '\0';
        s_storage_path_set = 1;
    }
}

void np_trophy_switch_storage(const char* path)
{
    trophy_adopt_gamedata_root();
    if (!strcmp(path, s_storage_path)) return;
    snprintf(s_storage_path, sizeof(s_storage_path), "%s", path);
    s_storage_path_set = 1;
    for (int i = 1; i <= SCE_NP_TROPHY_MAX_CONTEXTS; i++) {
        TrophyContext* ctx = &s_contexts[i];
        if (!ctx->in_use || !ctx->registered) continue;
        memset(ctx->unlocked, 0, sizeof ctx->unlocked);
        memset(ctx->unlock_time, 0, sizeof ctx->unlock_time);
        trophy_load(ctx);
        if (!trophy_installed(ctx)) trophy_save(ctx);
    }
}

int np_trophy_adopt(int id, uint64_t unix_time)
{
    int news = 0;
    for (int i = 1; i <= SCE_NP_TROPHY_MAX_CONTEXTS; i++) {
        TrophyContext* ctx = &s_contexts[i];
        if (!ctx->in_use || !ctx->registered || id < 0 || (u32)id >= ctx->total_trophies || ctx->unlocked[id]) continue;
        ctx->unlocked[id] = 1;
        ctx->unlock_time[id] = unix_time;
        trophy_save(ctx);
        news = 1;
    }
    return news;
}

static void trophy_load_pack(void);

s32 sceNpTrophyInit(void* poolPtr, u32 poolSize, u32 containerId, u64 options)
{
    (void)poolPtr; (void)poolSize; (void)containerId; (void)options;

    printf("[sceNpTrophy] Init()\n");

    if (s_trophy_initialized)
        return SCE_NP_TROPHY_ERROR_ALREADY_INITIALIZED;

    memset(s_contexts, 0, sizeof(s_contexts));
    memset(s_handles, 0, sizeof(s_handles));
    s_trophy_initialized = 1;
    trophy_overlay_configure_from_env();
    if (getenv("SONIC4_TROPHY_TEST")) {
        TrophyOverlayNotice notice;
        const TrophyPackEntry* e;
        trophy_load_pack();
        e = trophy_pack_find(&s_pack, 0);
        memset(&notice, 0, sizeof notice);
        notice.trophy_id = 0;
        notice.grade = e ? e->grade : SCE_NP_TROPHY_GRADE_BRONZE;
        snprintf(notice.name, sizeof notice.name, "%s",
                 e ? e->name : "The Story Begins");
        snprintf(notice.detail, sizeof notice.detail, "%s",
                 e ? e->detail : "Clear SPLASH HILL ZONE, ACT 1.");
        if (e) {
            snprintf(notice.name_en, sizeof notice.name_en, "%s", e->name_en);
            snprintf(notice.detail_en, sizeof notice.detail_en, "%s", e->detail_en);
            notice.icon_rgba = e->icon_rgba;
            notice.icon_w = e->icon_w;
            notice.icon_h = e->icon_h;
        }
        trophy_overlay_enqueue(&notice);
    }
    return CELL_OK;
}

static void trophy_load_pack(void)
{
    char trp[1024];
    /* The launcher's language; the second name is the one older launchers set. */
    const char* lang = getenv("SONIC4_LANG");
    if (!lang || !lang[0]) lang = getenv("SONIC4_TROPHY_LANG");
    if (!lang || !lang[0]) lang = getenv("PS3_LANG");
    if (s_pack.loaded) return;
    if (!trophy_pack_find_trp(trp, sizeof trp)) {
        printf("[sceNpTrophy] TROPHY.TRP not found; using fallback metadata\n");
        return;
    }
    if (!trophy_pack_load_trp(trp, lang, &s_pack)) {
        printf("[sceNpTrophy] Failed to parse %s\n", trp);
        return;
    }
    printf("[sceNpTrophy] Loaded %d trophies from %s (%s)\n",
           s_pack.count, trp, s_pack.comm_id);
}

s32 sceNpTrophyTerm(void)
{
    printf("[sceNpTrophy] Term()\n");

    if (!s_trophy_initialized)
        return SCE_NP_TROPHY_ERROR_NOT_INITIALIZED;

    /* Save all registered contexts */
    for (int i = 1; i <= SCE_NP_TROPHY_MAX_CONTEXTS; i++) {
        if (s_contexts[i].in_use && s_contexts[i].registered)
            trophy_save(&s_contexts[i]);
    }

    memset(s_contexts, 0, sizeof(s_contexts));
    memset(s_handles, 0, sizeof(s_handles));
    trophy_pack_free(&s_pack);
    s_trophy_initialized = 0;
    return CELL_OK;
}

s32 sceNpTrophyCreateContext(SceNpTrophyContext* context,
                             const SceNpCommunicationId* commId,
                             const SceNpCommunicationSignature* commSign,
                             u64 options)
{
    (void)commSign; (void)options;

    if (!s_trophy_initialized)
        return SCE_NP_TROPHY_ERROR_NOT_INITIALIZED;

    if (!context || !commId)
        return SCE_NP_TROPHY_ERROR_INVALID_ARGUMENT;
    const SceNpCommunicationId* commId_h = GUEST_PTR(commId, const SceNpCommunicationId*);

    for (s32 i = 1; i <= SCE_NP_TROPHY_MAX_CONTEXTS; i++) {
        if (!s_contexts[i].in_use) {
            memset(&s_contexts[i], 0, sizeof(TrophyContext));
            s_contexts[i].in_use = 1;
            s_contexts[i].commId = *commId_h;
            trophy_load_pack();
            s_contexts[i].total_trophies = s_pack.loaded ? (u32)s_pack.count
                                                         : SCE_NP_TROPHY_MAX_NUM_TROPHIES;
            vm_write32(GUEST_EA(context), (u32)i);
            printf("[sceNpTrophy] CreateContext(commId=\"%s\") -> ctx=%d\n",
                   commId_h->data, i);
            return CELL_OK;
        }
    }

    return SCE_NP_TROPHY_ERROR_OUT_OF_MEMORY;
}

s32 sceNpTrophyDestroyContext(SceNpTrophyContext context)
{
    if (!s_trophy_initialized)
        return SCE_NP_TROPHY_ERROR_NOT_INITIALIZED;

    if (context <= 0 || context > SCE_NP_TROPHY_MAX_CONTEXTS ||
        !s_contexts[context].in_use)
        return SCE_NP_TROPHY_ERROR_INVALID_CONTEXT;

    if (s_contexts[context].registered)
        trophy_save(&s_contexts[context]);

    s_contexts[context].in_use = 0;
    printf("[sceNpTrophy] DestroyContext(ctx=%d)\n", context);
    return CELL_OK;
}

s32 sceNpTrophyCreateHandle(SceNpTrophyHandle* handle)
{
    if (!s_trophy_initialized)
        return SCE_NP_TROPHY_ERROR_NOT_INITIALIZED;

    if (!handle)
        return SCE_NP_TROPHY_ERROR_INVALID_ARGUMENT;

    for (s32 i = 1; i <= SCE_NP_TROPHY_MAX_HANDLES; i++) {
        if (!s_handles[i].in_use) {
            s_handles[i].in_use = 1;
            vm_write32(GUEST_EA(handle), (u32)i);
            printf("[sceNpTrophy] CreateHandle() -> handle=%d\n", i);
            return CELL_OK;
        }
    }

    return SCE_NP_TROPHY_ERROR_OUT_OF_MEMORY;
}

s32 sceNpTrophyDestroyHandle(SceNpTrophyHandle handle)
{
    if (!s_trophy_initialized)
        return SCE_NP_TROPHY_ERROR_NOT_INITIALIZED;

    if (handle <= 0 || handle > SCE_NP_TROPHY_MAX_HANDLES ||
        !s_handles[handle].in_use)
        return SCE_NP_TROPHY_ERROR_INVALID_HANDLE;

    s_handles[handle].in_use = 0;
    printf("[sceNpTrophy] DestroyHandle(handle=%d)\n", handle);
    return CELL_OK;
}

s32 sceNpTrophyRegisterContext(SceNpTrophyContext context,
                               SceNpTrophyHandle handle,
                               u32 statusCb,
                               u32 arg,
                               u64 options)
{
    (void)options;

    if (!s_trophy_initialized)
        return SCE_NP_TROPHY_ERROR_NOT_INITIALIZED;

    if (context <= 0 || context > SCE_NP_TROPHY_MAX_CONTEXTS ||
        !s_contexts[context].in_use)
        return SCE_NP_TROPHY_ERROR_INVALID_CONTEXT;

    if (handle <= 0 || handle > SCE_NP_TROPHY_MAX_HANDLES ||
        !s_handles[handle].in_use)
        return SCE_NP_TROPHY_ERROR_INVALID_HANDLE;

    if (s_contexts[context].registered)
        return SCE_NP_TROPHY_ERROR_CONTEXT_ALREADY_REG;

    if (!statusCb) return SCE_NP_TROPHY_ERROR_INVALID_ARGUMENT;
    if (!g_ps3_guest_caller) return SCE_NP_TROPHY_ERROR_UNKNOWN;

    /* Load any previously saved trophy data */
    trophy_load_pack();
    if (s_pack.loaded)
        s_contexts[context].total_trophies = (u32)s_pack.count;
    trophy_load(&s_contexts[context]);
    s_contexts[context].registered = 1;
    /* Registration installs the set; record it so the next boot's
     * sceNpTrophyGetRequiredDiskSpace reports nothing left to install. */
    if (!trophy_installed(&s_contexts[context]))
        trophy_save(&s_contexts[context]);

    printf("[sceNpTrophy] RegisterContext(ctx=%d, handle=%d, statusCb=0x%08X, "
           "arg=0x%08X) -> loaded saved data\n", context, handle, statusCb, arg);

    /* Use the runner's OPD bridge, not the optional code/TOC scaffold entry
     * point. Registration status is synchronous; its terminal notification is
     * delivered through sysutil polling, after the HLE storage load completes.
     * Intermediate firmware installation progress is not simulated here. */
    g_ps3_guest_caller(statusCb, (u32)context, SCE_NP_TROPHY_STATUS_INSTALLED,
                       0, 0, arg, 0, 0, 0);
    if (!s_trophy_initialized) return SCE_NP_TROPHY_ERROR_NOT_INITIALIZED;
    if (!s_contexts[context].in_use) return SCE_NP_TROPHY_ERROR_INVALID_CONTEXT;
    if (!s_handles[handle].in_use) return SCE_NP_TROPHY_ERROR_INVALID_HANDLE;
    const u64 completion[8] = {(u32)context, SCE_NP_TROPHY_STATUS_PROCESSING_COMPLETE,
                               0, 0, arg, 0, 0, 0};
    if (cellSysutilQueueGuestCallbackArgs(statusCb, completion) != CELL_OK) {
        s_contexts[context].registered = 0;
        return SCE_NP_TROPHY_ERROR_OUT_OF_MEMORY;
    }

    return CELL_OK;
}

s32 sceNpTrophyGetRequiredDiskSpace(SceNpTrophyContext context,
                                    SceNpTrophyHandle handle,
                                    u64* reqSpace, u64 options)
{
    (void)handle; (void)options;

    if (!s_trophy_initialized)
        return SCE_NP_TROPHY_ERROR_NOT_INITIALIZED;

    if (context <= 0 || context > SCE_NP_TROPHY_MAX_CONTEXTS ||
        !s_contexts[context].in_use)
        return SCE_NP_TROPHY_ERROR_INVALID_CONTEXT;

    if (!reqSpace)
        return SCE_NP_TROPHY_ERROR_INVALID_ARGUMENT;
    reqSpace = GUEST_PTR(reqSpace, u64*);

    /* The guest is big-endian and reads this u64
     * back in BE order, so the value MUST be byte-swapped on write -- otherwise
     * a host-LE 0x100000 is read as 0x0010000000000000 (2^44). LBP feeds this
     * "required disk space" straight into its save-data free-space accounting
     * (sub_379EC0: errB = budget - usedKB - reqSpaceKB); a garbage 2^44 makes
     * errB underflow negative -> cellGame GameData check returns ERROR-B ->
     * boot bails. (Same LE-write class as the cellUserInfo fix.) */
    /* Once the set is installed nothing more is required. Resistance 3 reads
     * a non-zero answer as "trophies not installed" and puts up its install
     * prompt and install pass on every boot. */
    u64 required = trophy_installed(&s_contexts[context]) ? 0 : TROPHY_PACK_SIZE;
    *reqSpace = ps3_bswap64(required); /* big-endian */
    printf("[sceNpTrophy] GetRequiredDiskSpace(ctx=%d) -> %llu bytes\n",
           context, (unsigned long long)required);
    return CELL_OK;
}

s32 sceNpTrophyGetGameInfo(SceNpTrophyContext context,
                           SceNpTrophyHandle handle,
                           SceNpTrophyGameDetails* details,
                           SceNpTrophyGameData* data)
{
    (void)handle;

    if (!s_trophy_initialized)
        return SCE_NP_TROPHY_ERROR_NOT_INITIALIZED;

    if (context <= 0 || context > SCE_NP_TROPHY_MAX_CONTEXTS ||
        !s_contexts[context].in_use)
        return SCE_NP_TROPHY_ERROR_INVALID_CONTEXT;

    if (!s_contexts[context].registered)
        return SCE_NP_TROPHY_ERROR_CONTEXT_NOT_REGISTERED;
    details = GUEST_PTR(details, SceNpTrophyGameDetails*);
    data = GUEST_PTR(data, SceNpTrophyGameData*);

    if (details) {
        memset(details, 0, sizeof(SceNpTrophyGameDetails));
        if (s_pack.loaded) {
            details->numTrophies = (u32)s_pack.count;
            details->numPlatinum = (u32)s_pack.platinum;
            details->numGold     = (u32)s_pack.gold;
            details->numSilver   = (u32)s_pack.silver;
            details->numBronze   = (u32)s_pack.bronze;
            strncpy(details->title, s_pack.title, SCE_NP_TROPHY_GAME_TITLE_MAX_SIZE - 1);
            strncpy(details->description, s_pack.description, SCE_NP_TROPHY_GAME_DESC_MAX_SIZE - 1);
        } else {
            details->numTrophies = s_contexts[context].total_trophies;
            strncpy(details->title, "PS3 Game",
                    SCE_NP_TROPHY_GAME_TITLE_MAX_SIZE - 1);
            strncpy(details->description, "Trophy set",
                    SCE_NP_TROPHY_GAME_DESC_MAX_SIZE - 1);
        }
    }

    if (data) {
        u32 i;
        memset(data, 0, sizeof(SceNpTrophyGameData));
        data->unlockedTrophies = trophy_count_unlocked(&s_contexts[context]);
        if (s_pack.loaded) {
            for (i = 0; i < s_contexts[context].total_trophies; i++) {
                const TrophyPackEntry* e;
                if (!s_contexts[context].unlocked[i]) continue;
                e = trophy_pack_find(&s_pack, (int)i);
                if (!e) continue;
                if (e->grade == SCE_NP_TROPHY_GRADE_PLATINUM) data->unlockedPlatinum++;
                else if (e->grade == SCE_NP_TROPHY_GRADE_GOLD) data->unlockedGold++;
                else if (e->grade == SCE_NP_TROPHY_GRADE_SILVER) data->unlockedSilver++;
                else data->unlockedBronze++;
            }
        } else {
            data->unlockedBronze = data->unlockedTrophies;
        }
    }

    printf("[sceNpTrophy] GetGameInfo(ctx=%d)\n", context);
    return CELL_OK;
}

s32 sceNpTrophyGetTrophyInfo(SceNpTrophyContext context,
                             SceNpTrophyHandle handle,
                             SceNpTrophyId trophyId,
                             SceNpTrophyDetails* details,
                             SceNpTrophyData* data)
{
    (void)handle;

    if (!s_trophy_initialized)
        return SCE_NP_TROPHY_ERROR_NOT_INITIALIZED;

    if (context <= 0 || context > SCE_NP_TROPHY_MAX_CONTEXTS ||
        !s_contexts[context].in_use)
        return SCE_NP_TROPHY_ERROR_INVALID_CONTEXT;

    if (!s_contexts[context].registered)
        return SCE_NP_TROPHY_ERROR_CONTEXT_NOT_REGISTERED;

    if (trophyId < 0 || (u32)trophyId >= s_contexts[context].total_trophies)
        return SCE_NP_TROPHY_ERROR_INVALID_ARGUMENT;
    details = GUEST_PTR(details, SceNpTrophyDetails*);
    data = GUEST_PTR(data, SceNpTrophyData*);

    if (details) {
        const TrophyPackEntry* e = trophy_pack_find(&s_pack, trophyId);
        memset(details, 0, sizeof(SceNpTrophyDetails));
        details->trophyId = (u32)trophyId;
        if (e) {
            details->trophyGrade = (u32)e->grade;
            strncpy(details->name, e->name, SCE_NP_TROPHY_NAME_MAX_SIZE - 1);
            strncpy(details->description, e->detail, SCE_NP_TROPHY_DESC_MAX_SIZE - 1);
            details->hidden = e->hidden ? 1 : 0;
        } else {
            details->trophyGrade = SCE_NP_TROPHY_GRADE_BRONZE;
            snprintf(details->name, SCE_NP_TROPHY_NAME_MAX_SIZE,
                     "Trophy %d", trophyId);
            snprintf(details->description, SCE_NP_TROPHY_DESC_MAX_SIZE,
                     "Trophy #%d description", trophyId);
            details->hidden = 0;
        }
    }

    if (data) {
        memset(data, 0, sizeof(SceNpTrophyData));
        data->trophyId = (u32)trophyId;
        data->unlocked = s_contexts[context].unlocked[trophyId];
        data->timestamp = s_contexts[context].unlock_time[trophyId];
    }

    return CELL_OK;
}

s32 sceNpTrophyUnlockTrophy(SceNpTrophyContext context,
                            SceNpTrophyHandle handle,
                            SceNpTrophyId trophyId,
                            SceNpTrophyId* platinumId)
{
    (void)handle;

    if (!s_trophy_initialized)
        return SCE_NP_TROPHY_ERROR_NOT_INITIALIZED;

    if (context <= 0 || context > SCE_NP_TROPHY_MAX_CONTEXTS ||
        !s_contexts[context].in_use)
        return SCE_NP_TROPHY_ERROR_INVALID_CONTEXT;

    if (!s_contexts[context].registered)
        return SCE_NP_TROPHY_ERROR_CONTEXT_NOT_REGISTERED;

    if (trophyId < 0 || (u32)trophyId >= s_contexts[context].total_trophies)
        return SCE_NP_TROPHY_ERROR_INVALID_ARGUMENT;

    if (s_contexts[context].unlocked[trophyId])
        return SCE_NP_TROPHY_ERROR_ALREADY_UNLOCKED;

    {
        const TrophyPackEntry* e = trophy_pack_find(&s_pack, trophyId);
        if (e && e->grade == SCE_NP_TROPHY_GRADE_PLATINUM)
            return SCE_NP_TROPHY_ERROR_PLATINUM_CANNOT_UNLOCK;
    }

    /* Unlock the trophy */
    s_contexts[context].unlocked[trophyId] = 1;
    s_contexts[context].unlock_time[trophyId] = (u64)time(NULL);

    printf("[sceNpTrophy] Unlocked trophy #%d (%s)\n",
           trophyId, s_contexts[context].commId.data);

    /* Save immediately */
    trophy_save(&s_contexts[context]);

    {
        TrophyOverlayNotice notice;
        const TrophyPackEntry* e = trophy_pack_find(&s_pack, trophyId);
        memset(&notice, 0, sizeof notice);
        notice.trophy_id = trophyId;
        notice.grade = e ? e->grade : SCE_NP_TROPHY_GRADE_BRONZE;
        snprintf(notice.name, sizeof notice.name, "%s",
                 e ? e->name : "Trophy");
        snprintf(notice.detail, sizeof notice.detail, "%s",
                 e ? e->detail : "");
        if (e) {
            snprintf(notice.name_en, sizeof notice.name_en, "%s", e->name_en);
            snprintf(notice.detail_en, sizeof notice.detail_en, "%s", e->detail_en);
            notice.icon_rgba = e->icon_rgba;
            notice.icon_w = e->icon_w;
            notice.icon_h = e->icon_h;
        }
        trophy_overlay_enqueue(&notice);
    }

    /* Platinum is awarded by firmware only when the pack defines one.
     * Sonic 4 Episode I has no platinum trophy (pid=-1 on every entry). */
    if (platinumId) {
        vm_write32((u32)(uintptr_t)platinumId, (u32)SCE_NP_TROPHY_INVALID_TROPHY_ID);
        if (s_pack.loaded && s_pack.platinum > 0) {
            u32 i;
            int remaining = 0;
            int plat = -1;
            for (i = 0; i < s_contexts[context].total_trophies; i++) {
                const TrophyPackEntry* e = trophy_pack_find(&s_pack, (int)i);
                if (!e) continue;
                if (e->grade == SCE_NP_TROPHY_GRADE_PLATINUM) plat = (int)i;
                else if (!s_contexts[context].unlocked[i]) remaining++;
            }
            if (plat >= 0 && remaining == 0 && !s_contexts[context].unlocked[plat]) {
                s_contexts[context].unlocked[plat] = 1;
                s_contexts[context].unlock_time[plat] = (u64)time(NULL);
                trophy_save(&s_contexts[context]);
                vm_write32((u32)(uintptr_t)platinumId, (u32)plat);
            }
        }
    }

    return CELL_OK;
}

s32 sceNpTrophyGetTrophyUnlockState(SceNpTrophyContext context,
                                    SceNpTrophyHandle handle,
                                    SceNpTrophyFlagArray* flags,
                                    u32* count)
{
    (void)handle;

    if (!s_trophy_initialized)
        return SCE_NP_TROPHY_ERROR_NOT_INITIALIZED;

    if (context <= 0 || context > SCE_NP_TROPHY_MAX_CONTEXTS ||
        !s_contexts[context].in_use)
        return SCE_NP_TROPHY_ERROR_INVALID_CONTEXT;

    if (!s_contexts[context].registered)
        return SCE_NP_TROPHY_ERROR_CONTEXT_NOT_REGISTERED;

    if (!flags || !count)
        return SCE_NP_TROPHY_ERROR_INVALID_ARGUMENT;

    u32 flags_ea = (u32)(uintptr_t)flags;
    for (u32 o = 0; o < sizeof(SceNpTrophyFlagArray); o += 4)
        vm_write32(flags_ea + o, 0);

    for (u32 i = 0; i < s_contexts[context].total_trophies; i++) {
        if (s_contexts[context].unlocked[i])
            {
            u32 word_ea = flags_ea + (i / 32) * 4;
            vm_write32(word_ea, vm_read32(word_ea) | (1u << (i % 32)));
        }
    }

    vm_write32((u32)(uintptr_t)count, (u32)s_contexts[context].total_trophies);
    return CELL_OK;
}

s32 sceNpTrophyGetGameProgress(SceNpTrophyContext context,
                               SceNpTrophyHandle handle,
                               s32* percentage)
{
    (void)handle;

    if (!s_trophy_initialized)
        return SCE_NP_TROPHY_ERROR_NOT_INITIALIZED;

    if (context <= 0 || context > SCE_NP_TROPHY_MAX_CONTEXTS ||
        !s_contexts[context].in_use)
        return SCE_NP_TROPHY_ERROR_INVALID_CONTEXT;

    if (!s_contexts[context].registered)
        return SCE_NP_TROPHY_ERROR_CONTEXT_NOT_REGISTERED;

    if (!percentage)
        return SCE_NP_TROPHY_ERROR_INVALID_ARGUMENT;

    u32 total = s_contexts[context].total_trophies;
    u32 unlocked = trophy_count_unlocked(&s_contexts[context]);

    s32 pct = total > 0 ? (s32)((unlocked * 100) / total) : 0;
    vm_write32(GUEST_EA(percentage), (u32)pct);

    printf("[sceNpTrophy] GetGameProgress(ctx=%d) -> %d%%\n",
           context, pct);
    return CELL_OK;
}
