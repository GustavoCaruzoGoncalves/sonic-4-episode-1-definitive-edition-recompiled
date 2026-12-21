/*
 * ps3_native_rsxaudio -- RSX audio emulation backend
 *
 * Provides the cellAudio interface for PS3 games on Linux.
 * Uses SDL2 audio for low-latency PCM output.
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <atomic>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <SDL2/SDL.h>

#include "ps3emu/ps3types.h"
#include "ps3emu/error_codes.h"

#define AUDIO_SAMPLE_RATE 48000
#define AUDIO_CHANNELS 2
#define AUDIO_BUFFER_SAMPLES 2048

/* PS3 cellAudio error codes (not defined in ps3recomp headers). */
#ifndef CELL_AUDIO_ERROR_NOT_INITIALIZED
#define CELL_AUDIO_ERROR_NOT_INITIALIZED  0x80029521u
#endif

struct audio_stream {
    uint32_t id;
    uint32_t channels;
    uint32_t sample_rate;
    uint32_t buffer_size;
    uint32_t read_index;
    uint32_t write_index;
    bool playing;
    int16_t* buffer;

    // Non-copyable, movable
    audio_stream() = default;
    ~audio_stream() { if (buffer) free(buffer); }
    audio_stream(const audio_stream&) = delete;
    audio_stream& operator=(const audio_stream&) = delete;
    audio_stream(audio_stream&& o) noexcept
        : id(o.id), channels(o.channels), sample_rate(o.sample_rate),
          buffer_size(o.buffer_size), read_index(o.read_index),
          write_index(o.write_index), playing(o.playing), buffer(o.buffer) {
        o.buffer = nullptr;
        o.playing = false;
    }
    audio_stream& operator=(audio_stream&& o) noexcept {
        if (this != &o) {
            if (buffer) free(buffer);
            id = o.id; channels = o.channels; sample_rate = o.sample_rate;
            buffer_size = o.buffer_size; read_index = o.read_index;
            write_index = o.write_index; playing = o.playing; buffer = o.buffer;
            o.buffer = nullptr; o.playing = false;
        }
        return *this;
    }
};

static std::vector<audio_stream> g_streams;
static SDL_AudioDeviceID g_audio_dev = 0;
static std::mutex g_audio_lock;
static bool g_audio_initialized = false;

static void audio_callback(void* userdata, uint8_t* stream, int len)
{
    (void)userdata;
    memset(stream, 0, len);

    std::lock_guard<std::mutex> lk(g_audio_lock);
    int samples = len / (AUDIO_CHANNELS * sizeof(int16_t));
    int16_t* out = (int16_t*)stream;

    for (auto& s : g_streams) {
        if (!s.playing) continue;
        for (int i = 0; i < samples; i++) {
            int idx = (s.read_index + i) % (s.buffer_size / sizeof(int16_t));
            if (s.channels >= 2) {
                out[i * 2] = s.buffer[idx * 2];
                out[i * 2 + 1] = s.buffer[idx * 2 + 1];
            }
        }
        s.read_index = (s.read_index + samples) % (s.buffer_size / sizeof(int16_t));
    }
}

extern "C" {

int32_t ps3_native_rsxaudio_init(void)
{
    if (g_audio_initialized) return CELL_OK;

    SDL_InitSubSystem(SDL_INIT_AUDIO);

    SDL_AudioSpec want = {}, have;
    want.freq = AUDIO_SAMPLE_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = AUDIO_CHANNELS;
    want.samples = AUDIO_BUFFER_SAMPLES;
    want.callback = audio_callback;
    want.userdata = nullptr;

    g_audio_dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (g_audio_dev == 0) {
        fprintf(stderr, "[audio] SDL_OpenAudioDevice failed: %s\n", SDL_GetError());
        return CELL_AUDIO_ERROR_NOT_INITIALIZED;
    }

    SDL_PauseAudioDevice(g_audio_dev, 0);
    g_audio_initialized = true;
    fprintf(stderr, "[audio] initialized: %d Hz, %d channels\n", have.freq, have.channels);
    return CELL_OK;
}

int32_t ps3_native_rsxaudio_create_port(uint32_t* port, uint32_t channels,
                                          uint32_t sample_rate, uint32_t buf_size)
{
    std::lock_guard<std::mutex> lk(g_audio_lock);

    audio_stream s;
    s.id = (uint32_t)g_streams.size();
    s.channels = channels;
    s.sample_rate = sample_rate;
    s.buffer_size = buf_size;
    s.read_index = 0;
    s.write_index = 0;
    s.playing = false;
    s.buffer = (int16_t*)calloc(buf_size, 1);

    g_streams.push_back(std::move(s));
    *port = s.id;
    return CELL_OK;
}

int32_t ps3_native_rsxaudio_remove_port(uint32_t port)
{
    std::lock_guard<std::mutex> lk(g_audio_lock);
    if (port >= g_streams.size()) return CELL_AUDIO_ERROR_PORT_NOT_OPEN;

    free(g_streams[port].buffer);
    g_streams.erase(g_streams.begin() + port);
    return CELL_OK;
}

int32_t ps3_native_rsxaudio_write(uint32_t port, void* data, uint32_t size)
{
    std::lock_guard<std::mutex> lk(g_audio_lock);
    if (port >= g_streams.size()) return CELL_AUDIO_ERROR_PORT_NOT_OPEN;

    audio_stream& s = g_streams[port];

    int16_t* src = (int16_t*)data;
    int samples = size / (s.channels * sizeof(int16_t));
    int buf_samples = s.buffer_size / sizeof(int16_t);

    for (int i = 0; i < samples; i++) {
        int idx = (s.write_index + i) % buf_samples;
        s.buffer[idx * 2] = src[i * 2];
        s.buffer[idx * 2 + 1] = src[i * 2 + 1];
    }
    s.write_index = (s.write_index + samples) % buf_samples;

    return CELL_OK;
}

int32_t ps3_native_rsxaudio_start(uint32_t port)
{
    std::lock_guard<std::mutex> lk(g_audio_lock);
    if (port >= g_streams.size()) return CELL_AUDIO_ERROR_PORT_NOT_OPEN;
    g_streams[port].playing = true;
    return CELL_OK;
}

int32_t ps3_native_rsxaudio_stop(uint32_t port)
{
    std::lock_guard<std::mutex> lk(g_audio_lock);
    if (port >= g_streams.size()) return CELL_AUDIO_ERROR_PORT_NOT_OPEN;
    g_streams[port].playing = false;
    return CELL_OK;
}

void ps3_native_rsxaudio_shutdown(void)
{
    std::lock_guard<std::mutex> lk(g_audio_lock);
    for (auto& s : g_streams) {
        free(s.buffer);
    }
    g_streams.clear();

    if (g_audio_dev) {
        SDL_PauseAudioDevice(g_audio_dev, 1);
        SDL_CloseAudioDevice(g_audio_dev);
        g_audio_dev = 0;
    }

    g_audio_initialized = false;
    fprintf(stderr, "[audio] shut down\n");
}

} /* extern "C" */
