#include "nx_quick_menu.h"
#include "pad_text.h"
#include "quick_menu.h"
#include <pthread.h>
#include <string.h>
enum { ROOM = 400 };
#define ROW_H 66.0f
#define HEAD 92.0f
#define FOOT 70.0f
#define WIDE 700.0f
static nx_touch_sprite s_list[ROOM], s_shown[ROOM];
static int s_count;
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;

int nx_quick_menu_sprites(nx_touch_sprite* out, int room)
{
    pthread_mutex_lock(&s_lock);
    const int n = s_count < room ? s_count : room;
    memcpy(out, s_shown, (size_t)n * sizeof *out);
    pthread_mutex_unlock(&s_lock);
    return n;
}
static void publish(int count)
{
    pthread_mutex_lock(&s_lock);
    memcpy(s_shown, s_list, (size_t)count * sizeof *s_list);
    s_count = count;
    pthread_mutex_unlock(&s_lock);
}
static const char* name(int item, int panel)
{
    return pad_text[item == QM_CONTROLLERS ? T_TITLE : item == QM_TOUCH ? T_TOUCH : item == QM_OVERLAY ? (panel ? T_PANEL_HIDE : T_PANEL_SHOW)
                    : item == QM_LAUNCHER ? T_LAUNCHER : T_RESUME];
}
static int inside(nx_area a, float x, float y) { return x >= a.x && x < a.x + a.w && y >= a.y && y < a.y + a.h; }

void nx_quick_menu(const nx_finger* finger, int fingers, int docked, int panel)
{
    static const int all[] = { QM_CONTINUE, QM_CONTROLLERS, QM_OVERLAY, QM_LAUNCHER }, handheld[] = { QM_CONTINUE, QM_CONTROLLERS, QM_TOUCH, QM_OVERLAY, QM_LAUNCHER };
    static int was, down, from;
    static float x, y;
    if (docked) quick_menu_set(all, 4); else quick_menu_set(handheld, 5);
    if (!quick_menu_is_open()) { down = 0; if (was) publish(0); was = 0; return; }
    was = 1;
    const int rows = quick_menu_count();
    const float h = HEAD + ROW_H * (float)rows + FOOT;
    const nx_area box = { 640 - WIDE / 2, 360 - h / 2, WIDE, h };
    int under = -1;
    if (fingers) { x = finger[0].x; y = finger[0].y; }
    for (int i = 0; i < rows; ++i) if (inside((nx_area){ box.x + 20, box.y + HEAD + ROW_H * (float)i, WIDE - 40, ROW_H }, x, y)) under = i;
    /* A finger chooses where it is lifted, if it began there. */
    if (fingers && !down) { down = 1; from = inside(box, x, y) ? under : -2; }
    else if (!fingers && down) {
        down = 0;
        if (from == -2 && !inside(box, x, y)) quick_menu_tap(QM_NONE);
        else if (under >= 0 && under == from) quick_menu_tap(quick_menu_item(under));
    }
    const int lit = down && under >= 0 && under == from ? under : quick_menu_row();
    nx_draw d = { s_list, 0, ROOM };
    nx_draw_box(&d, (nx_area){ 0, 0, 1280, 720 }, 0, 0, 130);
    nx_draw_box(&d, (nx_area){ box.x - 2, box.y - 2, box.w + 4, box.h + 4 }, 22, 0x78AEFF, 255);
    nx_draw_box(&d, box, 20, 0x090D1A, 255);
    nx_draw_text(&d, "Sonic 4 Recompiled", box.x + 32, box.y + 48, 28, WIDE - 64, 0xF1F4FC);
    for (int i = 0; i < rows; ++i) {
        const nx_area r = { box.x + 20, box.y + HEAD + ROW_H * (float)i + 3, WIDE - 40, ROW_H - 6 };
        nx_draw_box(&d, r, 14, i == lit ? 0x1C5CEC : 0x12192E, 255);
        nx_draw_text(&d, name(quick_menu_item(i), panel), r.x + 24, r.y + r.h / 2, 25, r.w - 48, 0xF1F4FC);
    }
    nx_draw_text(&d, pad_text[T_LEAVING], box.x + 32, box.y + h - 36, 19, WIDE - 64, 0xABB7D4);
    publish(d.count);
}
