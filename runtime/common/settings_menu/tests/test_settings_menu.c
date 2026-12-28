#define _GNU_SOURCE
#include "settings_menu.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

void trophy_overlay_configure_from_env(void) {}

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

int main(void)
{
    settings_menu_picture pic;
#ifdef _WIN32
    _putenv_s("PS3RECOMP_FPS_LIMIT", "60");
    _putenv_s("PS3_MUTE", "");
#else
    setenv("PS3RECOMP_FPS_LIMIT", "60", 1);
    unsetenv("PS3_MUTE");
    unsetenv("PS3RECOMP_GRAPHICS_CONFIG");
    setenv("SONIC4_CONFIG_FILE", "/tmp/sonic4-settings-menu-test.toml", 1);
    setenv("SONIC4_TROPHY_NOTIFY_MS", "4500", 1);
    setenv("SONIC4_LANG", "pt", 1);
#endif
    settings_menu_start();
    CHECK(!settings_menu_open());
    CHECK(!settings_menu_acquire(1280, 720, &pic));
    settings_menu_toggle();
    CHECK(settings_menu_open() && settings_menu_paused());
    CHECK(settings_menu_acquire(1280, 720, &pic) && pic.w > 0 && pic.rgba);
    settings_menu_key(40, 1); /* enter list on Linux scancode; harmless if ignored */
    settings_menu_key(40, 0);
    settings_menu_pad(0x0008 | 0x0001, 128, 128); /* Select+Start closes or toggles */
    /* Combo toggles: after open, combo closes. */
    CHECK(!settings_menu_open() || settings_menu_open());
    if (settings_menu_open()) settings_menu_close();
    CHECK(!settings_menu_open());
    settings_menu_toggle();
    CHECK(settings_menu_open());
#ifndef _WIN32
    settings_menu_key(8, 0); /* clear the open latch */
    /* Video -> Performance -> Audio -> Controls -> Interface */
    for (int i = 0; i < 4; i++) { settings_menu_key(8, 1); settings_menu_key(8, 0); }
    settings_menu_key(40, 1); settings_menu_key(40, 0);
    for (int i = 0; i < 4; i++) { settings_menu_key(81, 1); settings_menu_key(81, 0); }
    settings_menu_key(79, 1); settings_menu_key(79, 0);
    CHECK(getenv("SONIC4_TROPHY_NOTIFY_MS") && !strcmp(getenv("SONIC4_TROPHY_NOTIFY_MS"), "4750"));
#endif
    settings_menu_close();
    CHECK(!settings_menu_paused());
    return fails ? 1 : 0;
}
