// Sonic 4 Recompiled - Nintendo Switch homebrew probe.
//
// Isolated from the game: no recompiled code, no game data. It answers what the
// port needs to know about a console and exercises each platform service once:
// screen, controllers, vibration, audio, files, threads, guest memory and exit.
//
// It only writes sdmc:/switch/sonic4-probe/. It never reads the serial number,
// keys or accounts, and it changes no system setting or clock.
#include <switch.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <pthread.h>
#include <stdexcept>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {
constexpr const char* kDir = "sdmc:/switch/sonic4-probe";
constexpr u64 kMiB = 1024 * 1024;
std::vector<std::string> g_lines;

void say(const char* format, ...) __attribute__((format(printf, 1, 2)));
void say(const char* format, ...)
{
    char text[256];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    g_lines.emplace_back(text);
    printf("%s\n", text);  // reaches the PC when started with nxlink -s
}

u64 info(InfoType type)
{
    u64 value = 0;
    return R_SUCCEEDED(svcGetInfo(&value, type, CUR_PROCESS_HANDLE, 0)) ? value : 0;
}

const char* applet_type()
{
    switch (appletGetAppletType()) {
        case AppletType_Application: return "application (full memory)";
        case AppletType_SystemApplication: return "system application (full memory)";
        case AppletType_LibraryApplet: return "library applet (LIMITED memory)";
        default: return "other applet (limited memory)";
    }
}

const char* model_name(SetSysProductModel model)
{
    switch (model) {
        case SetSysProductModel_Nx: return "Switch V1 (Erista)";
        case SetSysProductModel_Iowa: return "Switch V2 (Mariko)";
        case SetSysProductModel_Hoag: return "Switch Lite (Mariko)";
        case SetSysProductModel_Aula: return "Switch OLED (Mariko)";
        default: return "unknown";
    }
}

// Dependent one-cycle additions: the CPU clock as the application gets it.
double cpu_mhz()
{
    u64 value = 1;
    const u64 begin = armGetSystemTick();
    for (u32 i = 0; i < 20000000; ++i)
        asm volatile("add %0,%0,#1\nadd %0,%0,#1\nadd %0,%0,#1\nadd %0,%0,#1\n" : "+r"(value));
    const u64 ns = armTicksToNs(armGetSystemTick() - begin);
    return ns ? 80000000.0 * 1000.0 / double(ns) : 0.0;  // slightly low: the loop itself is not counted
}

void report_console()
{
    say("[console]");
    if (R_SUCCEEDED(setsysInitialize())) {
        SetSysProductModel model = SetSysProductModel_Invalid;
        SetSysFirmwareVersion firmware{};
        if (R_SUCCEEDED(setsysGetProductModel(&model))) say("model: %s", model_name(model));
        if (R_SUCCEEDED(setsysGetFirmwareVersion(&firmware))) say("firmware: %s", firmware.display_version);
        setsysExit();
    }
    if (hosversionIsAtmosphere() && R_SUCCEEDED(splInitialize())) {
        u64 version = 0, emummc = 0;
        // Atmosphere's own configuration items: exosphere API version and emuMMC state.
        if (R_SUCCEEDED(splGetConfig((SplConfigItem)65000, &version)))
            say("Atmosphere: %u.%u.%u", unsigned(version >> 56) & 0xFF, unsigned(version >> 48) & 0xFF,
                unsigned(version >> 40) & 0xFF);
        if (R_SUCCEEDED(splGetConfig((SplConfigItem)65007, &emummc)))
            say("running from: %s", emummc ? "emuMMC" : "sysMMC (internal storage)");
        splExit();
    } else {
        say("Atmosphere: not detected");
    }
    say("started as: %s", applet_type());
    say("mode: %s", appletGetOperationMode() == AppletOperationMode_Console ? "docked" : "handheld");
    say("cpu: about %.0f MHz, cores mask 0x%llX", cpu_mhz(), (unsigned long long)info(InfoType_CoreMask));
    say("memory: %llu MiB for the process, %llu MiB used", (unsigned long long)(info(InfoType_TotalMemorySize) / kMiB),
        (unsigned long long)(info(InfoType_UsedMemorySize) / kMiB));
}

// The runtime finds a guest address by truncating a host pointer to 32 bits, so
// the 4 GiB window must start at a multiple of 4 GiB. Horizon has no demand
// paging: only the regions the game uses get memory (sizes measured on Linux).
void test_guest_window()
{
    say("[guest memory]");
    struct Region { u32 start; u32 size; const char* name; };
    constexpr Region regions[] = {
        {0x00000000, 0x00800000, "image"},
        {0x10000000, 0x0C000000, "main"},
        {0xC0000000, 0x10000000, "video"},
        {0xD0000000, 0x01000000, "stacks"},
    };
    constexpr u64 window = 0x100000000ull;
    virtmemLock();
    void* found = virtmemFindAslr(window * 2, 0x10000);
    u8* base = found ? (u8*)(((u64)found + window - 1) & ~(window - 1)) : nullptr;
    VirtmemReservation* reservation = base ? virtmemAddReservation(base, window) : nullptr;
    virtmemUnlock();
    if (!reservation) { say("FAIL: no aligned 4 GiB window"); return; }
    say("window at %p, aligned to 4 GiB", (void*)base);

    struct Mapped { Handle handle; void* source; u8* at; u64 size; };
    std::vector<Mapped> mapped;
    bool ok = true;
    for (const Region& region : regions) {
        void* source = memalign(0x200000, region.size);
        if (!source) { say("FAIL %s: out of memory (%u MiB)", region.name, region.size >> 20); ok = false; break; }
        Handle handle = INVALID_HANDLE;
        Result rc = svcCreateCodeMemory(&handle, source, region.size);
        if (R_FAILED(rc)) { say("FAIL %s: create 0x%X", region.name, rc); free(source); ok = false; break; }
        virtmemLock();
        rc = svcControlCodeMemory(handle, CodeMapOperation_MapOwner, base + region.start, region.size, Perm_Rw);
        virtmemUnlock();
        if (R_FAILED(rc)) {
            say("FAIL %s: map 0x%X", region.name, rc);
            svcCloseHandle(handle); free(source); ok = false; break;
        }
        mapped.push_back({handle, source, base + region.start, region.size});
        for (u64 at = 0; at < region.size; at += 0x1000) *(volatile u32*)(base + region.start + at) = u32(at) ^ region.start;
        for (u64 at = 0; at < region.size && ok; at += 0x1000)
            if (*(volatile u32*)(base + region.start + at) != (u32(at) ^ region.start)) ok = false;
        say("%s %s: %u MiB at %08X", ok ? "ok" : "FAIL", region.name, region.size >> 20, region.start);
    }
    for (auto it = mapped.rbegin(); it != mapped.rend(); ++it) {
        const Result rc = svcControlCodeMemory(it->handle, CodeMapOperation_UnmapOwner, it->at, it->size, 0);
        svcCloseHandle(it->handle);
        if (R_SUCCEEDED(rc)) free(it->source);  // still borrowed by the kernel otherwise
        else say("unmap failed: 0x%X", rc);
    }
    virtmemLock();
    virtmemRemoveReservation(reservation);
    virtmemUnlock();
    say("guest window: %s", ok ? "OK" : "FAIL");
}

thread_local int t_value = 0;
struct Job { int id; bool ok; u64 tpidr; };
void* thread_job(void* argument)
{
    Job* job = (Job*)argument;
    // Clang reads thread-locals through TPIDR_EL0, libnx keeps its own pointer:
    // check that the kernel preserves the register for this thread.
    const u64 mark = 0x5340000ull + job->id;
    asm volatile("msr tpidr_el0, %0" : : "r"(mark));
    t_value = job->id;
    try {
        for (int i = 0; i < 20; ++i) svcSleepThread(1000000);
        throw std::runtime_error("unwind");
    } catch (const std::exception&) {
        asm volatile("mrs %0, tpidr_el0" : "=r"(job->tpidr));
        job->ok = t_value == job->id && job->tpidr == mark;
    }
    return nullptr;
}

void test_threads()
{
    say("[threads]");
    constexpr int count = 28;  // the game runs with 29
    pthread_t threads[count];
    Job jobs[count]{};
    int started = 0, good = 0;
    for (; started < count; ++started) {
        jobs[started].id = started + 1;
        pthread_attr_t attributes;
        pthread_attr_init(&attributes);
        pthread_attr_setstacksize(&attributes, 1024 * 1024);
        const int rc = pthread_create(&threads[started], &attributes, thread_job, &jobs[started]);
        pthread_attr_destroy(&attributes);
        if (rc) { say("thread %d: error %d", started, rc); break; }
    }
    for (int i = 0; i < started; ++i) { pthread_join(threads[i], nullptr); good += jobs[i].ok; }
    say("%s: %d of %d threads (1 MiB stack, TLS, exceptions, TPIDR_EL0)", good == count ? "OK" : "FAIL", good, count);
}

void test_files()
{
    say("[files]");
    const std::string temporary = std::string(kDir) + "/write.tmp", final = std::string(kDir) + "/write.bin";
    std::vector<u8> data(8 * kMiB), back(8 * kMiB);
    for (size_t i = 0; i < data.size(); ++i) data[i] = u8(i * 31 + (i >> 12));
    u64 tick = armGetSystemTick();
    FILE* file = fopen(temporary.c_str(), "wb");
    bool ok = file && fwrite(data.data(), 1, data.size(), file) == data.size();
    if (file) ok = (fclose(file) == 0) && ok;
    const double write_ms = armTicksToNs(armGetSystemTick() - tick) / 1e6;
    ok = ok && rename(temporary.c_str(), final.c_str()) == 0;
    tick = armGetSystemTick();
    file = fopen(final.c_str(), "rb");
    ok = file && fread(back.data(), 1, back.size(), file) == back.size() && ok && back == data;
    if (file) fclose(file);
    const double read_ms = armTicksToNs(armGetSystemTick() - tick) / 1e6;
    // Saves replace a file with rename(): does that work when the target exists?
    file = fopen(temporary.c_str(), "wb");
    if (file) fclose(file);
    const bool replaces = rename(temporary.c_str(), final.c_str()) == 0;
    remove(temporary.c_str());
    remove(final.c_str());
    say("%s: 8 MiB write %.0f ms, read %.0f ms", ok ? "OK" : "FAIL", write_ms, read_ms);
    say("rename over an existing file: %s", replaces ? "yes" : "no (save code must delete first)");
}

void save_report()
{
    const std::string path = std::string(kDir) + "/report.txt";
    FILE* file = fopen(path.c_str(), "w");
    if (!file) { say("cannot write %s", path.c_str()); return; }
    for (const std::string& line : g_lines) fprintf(file, "%s\n", line.c_str());
    fclose(file);
    say("report: %s", path.c_str());
}

// ---------------------------------------------------------------- audio
constexpr int kRate = 48000, kFrames = 1024, kBuffers = 4;
struct Audio {
    AudioOutBuffer buffers[kBuffers]{};
    s16* samples[kBuffers]{};
    double phase = 0, gain = 0;
    bool open = false;

    void fill(int index, bool tone)
    {
        for (int i = 0; i < kFrames; ++i) {
            gain += ((tone ? 1.0 : 0.0) - gain) * 0.002;  // no clicks
            const s16 value = s16(std::sin(phase) * 5000.0 * gain);
            phase = std::fmod(phase + 2 * M_PI * 440.0 / kRate, 2 * M_PI);
            samples[index][2 * i] = samples[index][2 * i + 1] = value;
        }
        armDCacheFlush(samples[index], 0x1000);
        audoutAppendAudioOutBuffer(&buffers[index]);
    }
    void start()
    {
        if (R_FAILED(audoutInitialize())) { say("audio: FAIL (audout)"); return; }
        for (int i = 0; i < kBuffers; ++i) {
            samples[i] = (s16*)memalign(0x1000, 0x1000);
            if (!samples[i]) { say("audio: FAIL (memory)"); stop(); return; }
            buffers[i].buffer = samples[i];
            buffers[i].buffer_size = 0x1000;
            buffers[i].data_size = kFrames * 2 * sizeof(s16);
        }
        if (R_FAILED(audoutStartAudioOut())) { say("audio: FAIL (start)"); stop(); return; }
        open = true;
        for (int i = 0; i < kBuffers; ++i) fill(i, false);
        say("audio: %u Hz, %u channels", audoutGetSampleRate(), audoutGetChannelCount());
    }
    void update(bool tone)
    {
        while (open) {
            AudioOutBuffer* released = nullptr;
            u32 count = 0;
            if (R_FAILED(audoutGetReleasedAudioOutBuffer(&released, &count)) || !count || !released) return;
            fill(int(released - buffers), tone);
        }
    }
    void stop()
    {
        if (open) audoutStopAudioOut();
        open = false;
        audoutExit();
        for (s16*& sample : samples) { free(sample); sample = nullptr; }
    }
};

// ---------------------------------------------------------------- screen
constexpr int kWidth = 1280, kHeight = 720;
struct Canvas {
    u32* pixels;
    u32 stride;
    void box(int x, int y, int w, int h, u32 color)
    {
        for (int row = std::max(y, 0); row < std::min(y + h, kHeight); ++row)
            for (int column = std::max(x, 0); column < std::min(x + w, kWidth); ++column)
                pixels[row * stride + column] = color;
    }
    void text(int x, int y, const char* string, u32 color)
    {
        const ConsoleFont& font = consoleGetDefault()->font;  // 16x16, one bit per pixel
        for (; *string; ++string, x += 16) {
            const int glyph = (unsigned char)*string - font.asciiOffset;
            if (glyph < 0 || glyph >= font.numChars || x + 16 > kWidth || y + 16 > kHeight) continue;
            const u16* rows = (const u16*)font.gfx + 16 * glyph;
            for (int row = 0; row < 16; ++row)
                for (int column = 0; column < 16; ++column)
                    if (rows[row] & (1u << (15 - column))) pixels[(y + row) * stride + x + column] = color;
        }
    }
};
}  // namespace

int main(int, char**)
{
    const bool network = R_SUCCEEDED(socketInitializeDefault());
    const int link = network ? nxlinkStdio() : -1;
    mkdir("sdmc:/switch", 0777);
    mkdir(kDir, 0777);

    say("Sonic 4 Recompiled - Switch probe 1");
    report_console();
    test_guest_window();
    test_threads();
    test_files();
    Audio audio;
    audio.start();
    save_report();

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    HidVibrationDeviceHandle rumble[2][2]{};
    const bool rumble_ok =
        R_SUCCEEDED(hidInitializeVibrationDevices(rumble[0], 2, HidNpadIdType_Handheld, HidNpadStyleTag_NpadHandheld)) &&
        R_SUCCEEDED(hidInitializeVibrationDevices(rumble[1], 2, HidNpadIdType_No1, HidNpadStyleTag_NpadJoyDual));

    Framebuffer frame;
    if (R_SUCCEEDED(framebufferCreate(&frame, nwindowGetDefault(), kWidth, kHeight, PIXEL_FORMAT_RGBA_8888, 2))) {
        framebufferMakeLinear(&frame);
        double x = 1080, y = 500;
        bool rumbling = false;
        u64 previous = armGetSystemTick();
        double fps = 0;
        while (appletMainLoop()) {
            padUpdate(&pad);
            const u64 held = padGetButtons(&pad);
            if (padGetButtonsDown(&pad) & HidNpadButton_Plus) break;
            const HidAnalogStickState left = padGetStickPos(&pad, 0), right = padGetStickPos(&pad, 1);
            x = std::clamp(x + left.x / 32767.0 * 9, 900.0, 1240.0);
            y = std::clamp(y - left.y / 32767.0 * 9, 380.0, 680.0);
            const bool want = held & HidNpadButton_B;
            if (rumble_ok && want != rumbling) {
                rumbling = want;
                HidVibrationValue value{want ? 0.3f : 0.0f, 160.0f, want ? 0.3f : 0.0f, 320.0f};
                const HidVibrationValue values[2] = {value, value};
                hidSendVibrationValues(rumble[padIsHandheld(&pad) ? 0 : 1], values, 2);
            }
            audio.update(held & HidNpadButton_A);

            const u64 now = armGetSystemTick();
            fps = fps * 0.95 + 0.05 * 1e9 / double(std::max<u64>(1, armTicksToNs(now - previous)));
            previous = now;
            u32 stride = 0;
            Canvas canvas{(u32*)framebufferBegin(&frame, &stride), 0};
            canvas.stride = stride / sizeof(u32);
            canvas.box(0, 0, kWidth, kHeight, RGBA8_MAXALPHA(16, 24, 56));
            int row = 12;
            for (const std::string& line : g_lines) {
                const bool bad = line.find("FAIL") != std::string::npos || line.find("LIMITED") != std::string::npos;
                canvas.text(16, row, line.c_str(), bad ? RGBA8_MAXALPHA(255, 120, 100) : RGBA8_MAXALPHA(230, 235, 255));
                row += 18;
            }
            char status[160];
            snprintf(status, sizeof status, "A tone  B rumble  + exit   %.0f fps  buttons %08llX  R %d,%d%s", fps,
                     (unsigned long long)held, right.x, right.y, link >= 0 ? "  nxlink" : "");
            canvas.text(16, 696, status, RGBA8_MAXALPHA(255, 220, 90));
            canvas.box(int(x) - 14, int(y) - 14, 28, 28,
                       held & HidNpadButton_A ? RGBA8_MAXALPHA(255, 220, 90) : RGBA8_MAXALPHA(60, 140, 255));
            framebufferEnd(&frame);
        }
        if (rumbling) {
            const HidVibrationValue off[2] = {{0, 160, 0, 320}, {0, 160, 0, 320}};
            for (auto& handles : rumble) hidSendVibrationValues(handles, off, 2);
        }
        framebufferClose(&frame);
    }
    audio.stop();
    printf("clean exit\n");
    if (link >= 0) close(link);
    if (network) socketExit();
    return 0;
}
