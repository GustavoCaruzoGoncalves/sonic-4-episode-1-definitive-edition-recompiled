#include "graphics_settings.h"
#include "frame_clock.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#define setenv(k, v, o) _putenv_s(k, v)
#define pause_ms(n) Sleep(n)
#else
#include <time.h>
#define pause_ms(n) nanosleep(&(struct timespec){ (n) / 1000, ((n) % 1000) * 1000000L }, NULL)
#endif

static int checks, failures;
#define CHECK(x) do { checks++; if (!(x)) { failures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static void put(const char* path, const char* text)
{
    FILE* f = fopen(path, "wb");
    if (f) { fputs(text, f); fclose(f); }
}

int main(void)
{
    const char* path = "test_graphics_settings.conf";
    CHECK(gfx_parse(GFX_ANISO, "auto") == 0 && gfx_parse(GFX_ANISO, "8") == 8 && gfx_parse(GFX_ANISO, "99") == 16);
    CHECK(gfx_parse(GFX_NEAREST, "nearest") == 1 && gfx_parse(GFX_NEAREST, "linear") == 0 && gfx_parse(GFX_NEAREST, NULL) == 0);
    CHECK(gfx_parse(GFX_FULL_BARRIER, NULL) == -1 && gfx_parse(GFX_FULL_BARRIER, "0") == 0 && gfx_parse(GFX_FULL_BARRIER, "1") == 1);
    CHECK(gfx_parse(GFX_QUALITY, "ultra") == GFX_QUALITY_ULTRA && gfx_parse(GFX_QUALITY, "auto") == GFX_QUALITY_AUTO);
    CHECK(gfx_parse(GFX_PRESENT_MODE, "mailbox") == GFX_PRESENT_MAILBOX && gfx_parse(GFX_PRESENT_MODE, "x") == GFX_PRESENT_FIFO);
    CHECK(gfx_parse(GFX_FRAME_WAIT, "coarse") == -1 && gfx_parse(GFX_FRAME_WAIT, "7") == 7 && gfx_parse(GFX_FRAME_WAIT, "-3") == 0);

    setenv("PS3RECOMP_VK_MSAA", "auto", 1); CHECK(gfx_msaa() == 1);
    setenv("PS3RECOMP_VK_MSAA", "4", 1);    CHECK(gfx_msaa() == 4);
    setenv("PS3RECOMP_VK_MSAA", "3", 1);    CHECK(gfx_msaa() == 2);
    setenv("PS3RECOMP_VK_SHADER_MODE", "async_mt", 1); CHECK(gfx_shader_async());
    setenv("PS3RECOMP_VK_SHADER_MODE", "sync", 1);     CHECK(!gfx_shader_async());
    CHECK(gfx_shader_workers(8) == 4 && gfx_shader_workers(4) == 2 && gfx_shader_workers(2) == 1);
    setenv("PS3RECOMP_VK_SHADER_WORKERS", "3", 1);  CHECK(gfx_shader_workers(8) == 3);
    setenv("PS3RECOMP_VK_SHADER_WORKERS", "50", 1); CHECK(gfx_shader_workers(8) == GFX_MAX_WORKERS);

    CHECK(!gfx_video_1080());
    setenv("PS3RECOMP_VK_HEIGHT", "1080", 1);       CHECK(gfx_video_1080());
    setenv("PS3_VIDEO_RES", "720p", 1);             CHECK(!gfx_video_1080());
    setenv("PS3_VIDEO_RES", "auto", 1);             CHECK(gfx_video_1080());
    setenv("PS3RECOMP_VK_HEIGHT", "720", 1);        CHECK(!gfx_video_1080());
    setenv("PS3_VIDEO_RES", "1080p", 1);            CHECK(gfx_video_1080());

    setenv("PS3RECOMP_VK_ANISO", "2", 1);
    setenv("PS3RECOMP_FPS_LIMIT", "60", 1);
    setenv("PS3RECOMP_GRAPHICS_CONFIG", path, 1);
    put(path, "PS3RECOMP_VK_ANISO=16\r\nPS3_FRAME_WAIT=5\n");
    gfx_reset();
    CHECK(gfx_live(GFX_ANISO) == 2);
    CHECK(gfx_live_poll() == ((1u << GFX_ANISO) | (1u << GFX_FRAME_WAIT)));
    CHECK(gfx_live(GFX_ANISO) == 16 && gfx_live(GFX_FRAME_WAIT) == 5);
    /* The renderer hears of it too, although the frame loop was told first; and only once. */
    CHECK(gfx_live_changes() == ((1u << GFX_ANISO) | (1u << GFX_FRAME_WAIT)));
    CHECK(gfx_live_changes() == 0);
    put(path, "PS3RECOMP_FPS_LIMIT=30\nPS3RECOMP_VK_ANISO=16\n");
    CHECK(gfx_live_poll() == 0);                         /* too soon to look again */
    pause_ms(600);
    CHECK(gfx_live_poll() == ((1u << GFX_FPS_LIMIT) | (1u << GFX_FRAME_WAIT)));
    CHECK(gfx_live(GFX_FRAME_WAIT) == 0 && frame_clock_present_fps() == 30);
    put(path, "PS3RECOMP_FPS_LIMIT=30\nPS3RECOMP_VK_ANISO=auto\n");     /* and back */
    pause_ms(600);
    gfx_live_poll();
    CHECK(gfx_live_changes() == ((1u << GFX_ANISO) | (1u << GFX_FPS_LIMIT) | (1u << GFX_FRAME_WAIT)) && !gfx_live(GFX_ANISO));
    put(path, "PS3RECOMP_FPS_LIMIT=30\nPS3RECOMP_VK_ANISO=16\n");
    pause_ms(600);
    CHECK(gfx_live_poll() == (1u << GFX_ANISO) && gfx_live_changes() == (1u << GFX_ANISO));
    remove(path);
    pause_ms(600);
    CHECK(gfx_live_poll() == 0 && gfx_live(GFX_ANISO) == 16);   /* a missing file changes nothing */
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
