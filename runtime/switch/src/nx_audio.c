/* Sound output through audout, behind the SDL calls cellAudio makes.
 *
 * SDL's Switch driver plays a 48 kHz stream slower than it arrives: the queue, and with it
 * the delay, grew for as long as the game ran. Here every block of 256 frames goes to the
 * system as it is and the queue length is what the system has not given back yet. */
#include <switch.h>
#include <SDL.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>

#define FRAMES  256u
#define BUFFERS 32u             /* 170 ms, the most the system takes: more than the mixer queues with the
                                 * longest buffer of the settings (22 blocks + 6); past it a block is dropped */
#define PAGE    0x1000u

static AudioOutBuffer s_buffers[BUFFERS];
static bool     s_busy[BUFFERS];
static unsigned s_next, s_queued, s_users;
static unsigned long long s_dropped, s_blocks, s_dry;      /* dry: the system had played everything before the next block came */
static Mutex    s_lock;

static void collect(void)       /* s_lock held */
{
    for (;;) {
        AudioOutBuffer* done = NULL;
        u32 count = 0;
        if (R_FAILED(audoutGetReleasedAudioOutBuffer(&done, &count)) || !count || !done) return;
        const size_t i = (size_t)(done - s_buffers);
        if (i < BUFFERS && s_busy[i]) { s_busy[i] = false; --s_queued; }
    }
}

/* Everything but sound and controllers still goes to SDL: nx_input.cpp reads those, and SDL
 * would set the console up for eight of its own. */
#define OURS (SDL_INIT_AUDIO | SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER | SDL_INIT_HAPTIC)
int    __real_SDL_InitSubSystem(Uint32);
Uint32 __real_SDL_WasInit(Uint32);
void   __real_SDL_QuitSubSystem(Uint32);
int    __wrap_SDL_InitSubSystem(Uint32 flags) { flags &= ~OURS; return flags ? __real_SDL_InitSubSystem(flags) : 0; }
Uint32 __wrap_SDL_WasInit(Uint32 flags) { return flags == SDL_INIT_AUDIO ? SDL_INIT_AUDIO : __real_SDL_WasInit(flags); }
void   __wrap_SDL_QuitSubSystem(Uint32 flags) { flags &= ~OURS; if (flags) __real_SDL_QuitSubSystem(flags); }

SDL_AudioDeviceID __wrap_SDL_OpenAudioDevice(const char* name, int capture, const SDL_AudioSpec* want, SDL_AudioSpec* have, int changes)
{
    (void)name; (void)changes;
    if (capture || want->freq != 48000 || want->channels != 2 || want->format != AUDIO_F32SYS) return 0;
    mutexLock(&s_lock);
    if (!s_users) {
        if (!s_buffers[0].buffer) {
            char* memory = memalign(PAGE, BUFFERS * PAGE);
            if (!memory) { mutexUnlock(&s_lock); return 0; }
            for (unsigned i = 0; i < BUFFERS; ++i) {
                s_buffers[i].buffer = memory + i * PAGE;
                s_buffers[i].buffer_size = PAGE;
                s_buffers[i].data_size = FRAMES * 2 * sizeof(s16);
            }
        }
        Result rc = audoutInitialize();
        if (R_SUCCEEDED(rc)) { rc = audoutStartAudioOut(); if (R_FAILED(rc)) audoutExit(); }
        fprintf(stderr, "[switch-audio] audout rc=0x%X rate=%u channels=%u\n", rc, audoutGetSampleRate(), audoutGetChannelCount());
        if (R_FAILED(rc)) { mutexUnlock(&s_lock); return 0; }
        memset(s_busy, 0, sizeof s_busy);
        s_next = s_queued = 0;
    }
    ++s_users;
    mutexUnlock(&s_lock);
    if (have) { *have = *want; have->samples = FRAMES; }
    return 2;
}

void __wrap_SDL_PauseAudioDevice(SDL_AudioDeviceID id, int paused) { (void)id; (void)paused; }

void __wrap_SDL_CloseAudioDevice(SDL_AudioDeviceID id)
{
    (void)id;
    mutexLock(&s_lock);
    if (s_users && !--s_users) { audoutStopAudioOut(); audoutExit(); }
    mutexUnlock(&s_lock);
}

int __wrap_SDL_QueueAudio(SDL_AudioDeviceID id, const void* data, Uint32 bytes)
{
    (void)id;
    if (bytes != FRAMES * 2 * sizeof(float)) return -1;
    mutexLock(&s_lock);
    int rc = s_users ? 0 : -1;
    if (!rc) {
        collect();
        if (s_blocks && !s_queued) ++s_dry;
        AudioOutBuffer* b = &s_buffers[s_next];
        if (s_busy[s_next]) {
            if (!(s_dropped++ & 255)) fprintf(stderr, "[switch-audio] queue full, %llu block(s) dropped\n", s_dropped);
        } else {
            const float* in = data;
            s16* out = b->buffer;
            for (unsigned i = 0; i < FRAMES * 2; ++i) {
                const float v = in[i] * 32767.0f;
                out[i] = (s16)(v > 32767.0f ? 32767.0f : v < -32768.0f ? -32768.0f : v);
            }
            armDCacheFlush(out, FRAMES * 2 * sizeof(s16));
            if (R_SUCCEEDED(audoutAppendAudioOutBuffer(b))) { s_busy[s_next] = true; ++s_queued; ++s_blocks; s_next = (s_next + 1) % BUFFERS; }
            else rc = -1;
        }
    }
    mutexUnlock(&s_lock);
    return rc;
}

void nx_audio_report(void)
{
    fprintf(stderr, "[switch-audio] %llu blocks, %llu dropped, ran dry %llu time(s)\n", s_blocks, s_dropped, s_dry);
}

Uint32 __wrap_SDL_GetQueuedAudioSize(SDL_AudioDeviceID id)
{
    (void)id;
    mutexLock(&s_lock);
    if (s_users) collect();
    const Uint32 bytes = s_queued * FRAMES * 2 * sizeof(float);
    mutexUnlock(&s_lock);
    return bytes;
}
