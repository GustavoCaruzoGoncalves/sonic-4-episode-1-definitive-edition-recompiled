// Switch entry. The game's main() runs on a thread of its own; this one keeps the applet
// alive and, in the benchmark, shows the progress.
#include "nx_platform.h"
#include "nx_devlink.h"
#include "nx_input.h"
#include <switch.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <pthread.h>
#include <string>
#include <sys/iosupport.h>
#include <sys/stat.h>
#include <vector>

/* The edition this runtime was compiled for: runtime/regions/Region.cmake. */
#ifndef SONIC4_TITLE_ID
#define SONIC4_TITLE_ID "NPEB00153"
#endif

#ifndef NX_APP_ROOT
#define NX_APP_ROOT "/switch/sonic4-probe"
#endif
#define NX_ROOT NX_APP_ROOT "/game"

int ps3_game_main(int argc, char** argv);      // templates/project/main.cpp
extern "C" volatile unsigned nx_bench_flip, nx_bench_fps10;

// The game's memory comes from the heap in blocks of up to 256 MiB.
extern "C" __attribute__((weak)) int nx_spr_on;               // spu_regions/: the sound program's second set of routines
extern "C" void nx_skip_start(void);                         // nx_skip.cpp
extern "C" u32 __nx_applet_exit_mode;
u32 __nx_applet_exit_mode = 1;

static void fallback(const char* key, const std::string& value)
{
    const char* now = getenv(key);
    if (!now || !*now) setenv(key, value.c_str(), 1);
}

// KEY=VALUE lines, as files/bench.env on Android.
static void load_env(const std::string& path)
{
    FILE* f = fopen(path.c_str(), "r");
    if (!f) return;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char* eq = strchr(line, '=');
        if (line[0] == '#' || !eq || eq == line) continue;
        *eq = 0;
        setenv(line, eq + 1, 1);
        // Players show this log to others; the server's address has no place in it.
        fprintf(stderr, "[switch] env %s=%s\n", line, strcmp(line, "SONIC4_ONLINE_API") ? eq + 1 : "(set)");
    }
    fclose(f);
}

static std::string s_elf;
static void* game(void*)
{
    char name[] = "sonic4";
    char* argv[] = {name, s_elf.data(), nullptr};
    const int rc = ps3_game_main(2, argv);
    nx_exit(rc);
}

static const devoptab_t* s_screen;
static PrintConsole* s_console;
static void show(const std::string& text)
{
#ifdef NX_GPU
    fprintf(stderr, "[switch] %s\n", text.c_str());      // the renderer owns the screen
    return;
#endif
    s_screen->write_r(_REENT, nullptr, text.data(), text.size());
    consoleUpdate(s_console);
}

// ---- development link ----------------------------------------------------------------
static int dev_stop() { fprintf(stderr, "[switch] stopped from the PC\n"); nx_threads_dump(); nx_record_save(); nx_exit(0); }
static int dev_run(const char*, const char*) { return -1; }      // stop first
static const nx_devlink_app s_dev = { "game", NX_APP_ROOT, nx_dev_info, nx_dev_screenshot, nx_log_read, dev_run, dev_stop, nx_input_key, nx_input_touch, nx_virtual_pad };
static void dev_thread(void*)
{
    for (;;) {
        if (nx_devlink_open(&s_dev)) while (nx_devlink_poll(1000) >= 0) {}
        nx_devlink_close();
        svcSleepThread(500000000);
    }
}

static bool s_play;                   // the player has the controls; otherwise a recording has

// A replaced file whose old copy was left aside: power was lost in the middle.
static void recover_saves(const std::string& dir, int depth = 0)
{
    DIR* d = opendir(dir.c_str());
    if (!d) return;
    std::vector<std::string> aside, folders;
    while (const dirent* e = readdir(d)) {
        const std::string name = e->d_name;
        if (name == "." || name == "..") continue;
        if (e->d_type == DT_DIR) folders.push_back(dir + "/" + name);
        else if (name.size() > 6 && name.compare(name.size() - 6, 6, ".nxold") == 0) aside.push_back(dir + "/" + name.substr(0, name.size() - 6));
    }
    closedir(d);
    for (const auto& path : aside) fprintf(stderr, "[switch] recover %s: %d\n", path.c_str(), nx_recover_file(path.c_str()));
    // profiles/<id>/slots/<n>/dev_hdd0/home/00000001/savedata/NPEB00153_0
    if (depth < 10) for (const auto& f : folders) recover_saves(f, depth + 1);
}

// A copy of the save before each game, in Backups/saves/1 to 5 (1 is the newest), when it is not
// the one already there. Starting a new game or a program that ends early can cost a record.
static std::string whole(const std::string& path)
{
    std::string data;
    if (FILE* f = fopen(path.c_str(), "rb")) { char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, f))) data.append(b, n); fclose(f); }
    return data;
}
static void back_up_save(const std::string& root)
{
    const char* const player = getenv("PS3_SAVEDATA_ROOT");
    const std::string save = (player && *player ? std::string(player) : root + "/gamedata/dev_hdd0/home/00000001/savedata") + "/" SONIC4_TITLE_ID "_0";
    // Each player and each of their games has copies of its own: Backups/saves/profiles-<id>-slots-<n>/1
    std::string base = root + "/Backups/saves";
    mkdir((root + "/Backups").c_str(), 0777); mkdir(base.c_str(), 0777);
    const size_t from = save.find("/gamedata/") + 10, end = save.find("/dev_hdd0/");
    if (from >= 10 && end != std::string::npos && end > from) {
        std::string who = save.substr(from, end - from);
        for (char& c : who) if (c == '/') c = '-';
        base += "/" + who;
    }
    const std::string now = whole(save + "/SDATA000.DAT");
    if (now.empty() || now == whole(base + "/1/SDATA000.DAT")) return;
    mkdir(base.c_str(), 0777);
    const char* const files[] = {"SDATA000.DAT", "PARAM.SFO", "PARAM.PFD"};
    for (int i = 5; i > 1; --i)
        for (const char* f : files) {
            const std::string from = base + "/" + std::to_string(i - 1) + "/" + f, to = base + "/" + std::to_string(i) + "/" + f;
            mkdir((base + "/" + std::to_string(i)).c_str(), 0777);
            struct stat st;
            if (!stat(from.c_str(), &st)) rename(from.c_str(), to.c_str());
        }
    mkdir((base + "/1").c_str(), 0777);
    bool ok = true;
    for (const char* f : files) {
        const std::string data = whole(save + "/" + f);
        if (FILE* o = fopen((base + "/1/" + f).c_str(), "wb")) { ok &= fwrite(data.data(), 1, data.size(), o) == data.size(); ok &= !fclose(o); } else ok = false;
    }
    fprintf(stderr, "[switch] save copied to Backups/saves/1: %s\n", ok ? "ok" : "FAILED");
}

int main(int argc, char** argv)
{
    bool play = false;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--dev")) nx_dev_mode = 1;
        if (!strcmp(argv[i], "play")) play = true;
        if (!strcmp(argv[i], "restart")) nx_restart = 1;      // a launcher started the game
    }
#ifdef NX_GPU
    s_play = play || !nx_dev_mode;      // from the home screen it is just the game
#else
    (void)play;
#endif
    nx_thread_pointer();
    const std::string root = NX_ROOT;
#ifndef NX_GPU
    s_console = consoleInit(nullptr);
    s_screen = devoptab_list[STD_OUT];
#endif
    show("Sonic 4 Episode I - teste de processador\n\n");
    if (!nx_log_open((root + "/sonic4.log").c_str())) {
        show("Falta a pasta " + root + " no cartao SD.\nAperte + para sair.\n");
        padConfigureInput(1, HidNpadStyleSet_NpadStandard);
        PadState pad; padInitializeDefault(&pad);
        while (appletMainLoop()) { padUpdate(&pad); if (padGetButtonsDown(&pad) & HidNpadButton_Plus) break; svcSleepThread(16000000); }
        consoleExit(s_console);
        return 0;
    }
    load_env(root + (s_play ? "/play.env" : "/bench.env"));
    fprintf(stderr, "[switch] mode: %s\n", s_play ? "play" : "recording");
    if (nx_dev_mode) {
        static Thread link;
        const bool ok = nx_dev_sockets() && R_SUCCEEDED(threadCreate(&link, dev_thread, nullptr, nullptr, 0x10000, 0x2C, 2)) && R_SUCCEEDED(threadStart(&link));
        fprintf(stderr, "[switch] development link: %s\n", ok ? "on" : "FAILED");
    }
    const AppletType applet = appletGetAppletType();
    fprintf(stderr, "[switch] applet_type=%d docked=%d process_handle=%s\n", (int)applet,
            appletGetOperationMode() == AppletOperationMode_Console, envGetOwnProcessHandle() ? "yes" : "no");
    if (R_SUCCEEDED(clkrstInitialize())) {
        ClkrstSession s; u32 hz = 0;
        if (R_SUCCEEDED(clkrstOpenSession(&s, PcvModuleId_CpuBus, 3))) { clkrstGetClockRate(&s, &hz); clkrstCloseSession(&s); }
        fprintf(stderr, "[switch] cpu_hz=%u\n", hz);
        clkrstExit();
    }
    nx_memory_report();
    if (!s_play) nx_dock_clocks_start();      // measuring only, never in a player's game
    nx_vmx_test();
    nx_profile_start();

    // A recorded run has to start without a save. Each one gets a new folder, and nothing
    // is ever deleted.
    if (getenv("NX_FRESH_GAMEDATA")) {
        for (int n = 1; n < 1000; ++n) {
            const std::string dir = root + "/bench_gamedata_" + std::to_string(n);
            if (!mkdir(dir.c_str(), 0777)) { setenv("PS3_GAMEDATA_ROOT", dir.c_str(), 1); break; }
        }
    }
    static const char* const dirs[] = {"dev_hdd0", "dev_hdd1", "dev_flash2", "dev_flash3", "gamedata"};
    for (const char* d : dirs) mkdir((root + "/" + d).c_str(), 0777);
    fallback("TMPDIR", root);
    fallback("PS3_HDD0_ROOT", root + "/dev_hdd0");
    fallback("PS3_HDD1_ROOT", root + "/dev_hdd1");
    fallback("PS3_FLASH2_ROOT", root + "/dev_flash2");
    fallback("PS3_FLASH3_ROOT", root + "/dev_flash3");
    fallback("PS3_VFS_ROOT", root + "/vfs");
    fallback("PS3_GAMEDATA_ROOT", root + "/gamedata");
    recover_saves(getenv("PS3_GAMEDATA_ROOT"));
    if (s_play) back_up_save(root);
    struct stat st;
    const std::string keys = root + "/platform_runtime.ini";
    if (!stat(keys.c_str(), &st)) fallback("PS3RECOMP_KEYS_FILE", keys);
    fallback("PS3_LANG", "en");
    fallback("PS3_ENTER_BUTTON", "cross");
    fallback("PS3_PRIO_START", "1");
    fallback("PS3_NATIVE_CONTENT_ID", SONIC4_TITLE_ID);
    fallback("PS3_TITLE", "Sonic the Hedgehog 4 Episode I");
    for (const char* t : {"TILES", "TILE5", "TILE7", "TILE9", "TILE10"})
        fallback((std::string("PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_") + t).c_str(), "1");
    fallback("PS3RECOMP_AUDIO_EXPERIMENTAL_DOWNMIXER1", "1");
    fallback("PS3RECOMP_AUDIO_EXPERIMENTAL_SUPPRESS_NOTIFY", "0");
    fallback("PAD_NO_HOST", "1");
    // The command queue in 32 KB pieces, as the console's library hands it out. In one piece of
    // 1 MB, the game stopped for up to 16 ms at every lap until the renderer had read all of it.
    fallback("GCM_FIFO_SEGMENT", "32768");
    fallback("SPU_MFC_LOOKUP_CACHE", "1");               // the engine of a context without taking a lock
    setenv("SPU_FLOAT_RZ", "1", 1);                       // the sound code is compiled for this mode only
#ifdef NX_GPU
    mkdir((root + "/spirv_cache").c_str(), 0777);
    fallback("PS3RECOMP_SPIRV_CACHE", root + "/spirv_cache");
    fallback("PS3RECOMP_VK_PIPELINE_CACHE", root + "/pipeline.cache");
    if (!stat((root + "/pipeline_seed.list").c_str(), &st)) fallback("PS3RECOMP_VK_PIPELINE_SEED", root + "/pipeline_seed.list");
    fallback("PS3RECOMP_OVERLAY_CONFIG", root + "/perf_overlay.conf");
    for (const char* on : {"PS3RECOMP_VK_WINDOW", "PS3RECOMP_VK_GUEST_PROGRAMS", "VK_DRAW_BATCH", "PS3RECOMP_VK_FULLSCREEN",
                           "PS3RECOMP_VK_DIRECT_PRESENT", "PS3RECOMP_RSX_SINGLE_PRESENT"}) fallback(on, "1");
    fallback("PS3RECOMP_VK_FPS", "0");
    fallback("RSX_VK_PRESENT_MODE", "mailbox");
#endif
    // Commands of the 2D objects stay out of the 3D registers. Skipping what is already set (nx_skip.cpp) needs it.
    fallback("PS3RECOMP_SUBCHANNEL_OBJECTS", "1");
    nx_skip_start();
    if (&nx_spr_on) nx_spr_on = getenv("NX_SPR") && atoi(getenv("NX_SPR"));
    s_elf = root + "/self/EU_Retail.ELF";

    appletSetMediaPlaybackState(true);                    // no dimming during a run
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 4u << 20);
    pthread_t thread;
    if (stat(s_elf.c_str(), &st) || pthread_create(&thread, &attr, game, nullptr)) {
        show("Faltam os arquivos do jogo em " + root + "\n");
        svcSleepThread(5000000000);
        nx_exit(2);
    }
    nx_input_start(root.c_str(), s_play);
    PadState pad;
    padInitializeDefault(&pad);
    show("Em andamento. O teste termina sozinho.\nAperte + para interromper.\n");
    for (unsigned n = 0; appletMainLoop(); ++n) {
        if (!s_play) padUpdate(&pad);
        nx_input_update();
        if (n % 512 == 511) nx_record_save();
        if (!s_play && (padGetButtonsDown(&pad) & HidNpadButton_Plus)) { fprintf(stderr, "[switch] stopped by the player\n"); break; }
#ifndef NX_GPU
        if (n % 20 == 0) {
            char text[96];
            snprintf(text, sizeof text, "\x1b[8;1Hquadro %-6u  %u.%u quadros/s   ", nx_bench_flip, nx_bench_fps10 / 10, nx_bench_fps10 % 10);
            show(text);
        }
#endif
        svcSleepThread(s_play || getenv("NX_TOUCH") ? 4000000 : 50000000);
    }
    nx_record_save();
    nx_exit(0);
}

extern "C" void ps3_android_thread_started(const char* name) { nx_thread_register(name); }
extern "C" void ps3_android_tune(int, int) {}
