#include "glyph_pad_map.h"
#include <string.h>

static uint8_t icon_of(int button, int kind, int vertical, int printed)
{
    /* PAD_*: A B X Y L3 R3 L R ZL ZR + - left up right down SL SR, then the sticks. */
    static const uint8_t plain[PAD_BUTTONS] = {
        GLYPH_EAST, GLYPH_SOUTH, GLYPH_NORTH, GLYPH_WEST, GLYPH_L3, GLYPH_R3, GLYPH_L1, GLYPH_R1, GLYPH_L2, GLYPH_R2, GLYPH_START,
        GLYPH_SELECT, GLYPH_LEFT, GLYPH_UP, GLYPH_RIGHT, GLYPH_DOWN, GLYPH_SL, GLYPH_SR,
        GLYPH_STICK, GLYPH_STICK, GLYPH_STICK, GLYPH_STICK_DOWN, GLYPH_RSTICK, GLYPH_RSTICK, GLYPH_RSTICK, GLYPH_RSTICK_DOWN,
    };
    const int side = (kind == PAD_ONLY_LEFT || kind == PAD_ONLY_RIGHT) && !vertical;
    if (kind == PAD_ONLY_RIGHT && button >= PAD_LS_LEFT && button <= PAD_LS_DOWN)
        return button == PAD_LS_DOWN ? GLYPH_RSTICK_DOWN : GLYPH_RSTICK;    /* its only stick says R */
    if (side && kind == PAD_ONLY_LEFT && button >= PAD_LEFT && button <= PAD_DOWN) {
        /* Turned with the rail up, the arrow printed left points down. */
        static const uint8_t arrow[4] = { GLYPH_DOWN, GLYPH_LEFT, GLYPH_UP, GLYPH_RIGHT };
        static const uint8_t place[4] = { GLYPH_SOUTH, GLYPH_WEST, GLYPH_NORTH, GLYPH_EAST };
        return printed ? arrow[button - PAD_LEFT] : place[button - PAD_LEFT];
    }
    if (!printed && (button == PAD_SL || button == PAD_SR)) return button == PAD_SL ? GLYPH_L1 : GLYPH_R1;
    if (side && kind == PAD_ONLY_RIGHT && !printed && button <= PAD_Y) {
        static const uint8_t place[4] = { GLYPH_SOUTH, GLYPH_WEST, GLYPH_EAST, GLYPH_NORTH };
        return place[button];
    }
    return plain[button];
}

int glyph_set_of_kind(int kind, int lite)
{
    return kind == PAD_PRO || kind == PAD_OTHER || (kind == PAD_HANDHELD && lite) ? GSET_SWITCH : GSET_JOYCON;
}

int glyph_map_of_profile(const pad_profile* p, int kind, int printed, glyph_map out)
{
    static const uint8_t action[ACT_MENU] = {
        GLYPH_SOUTH, GLYPH_WEST, GLYPH_EAST, GLYPH_NORTH, GLYPH_START, GLYPH_SELECT, GLYPH_UP, GLYPH_DOWN, GLYPH_LEFT, GLYPH_RIGHT,
        GLYPH_L1, GLYPH_R1, GLYPH_L2, GLYPH_R2, GLYPH_L3, GLYPH_R3,
    };
    const int single = kind == PAD_ONLY_LEFT || kind == PAD_ONLY_RIGHT;
    const uint32_t have = pad_available(kind);
    memset(out, GLYPH_NONE, sizeof(glyph_map));
    for (int a = 0; a < ACT_MENU; a++)
        for (int s = 0; s < 2; s++) {
            const uint32_t want = p->map[a][s];
            if (!want || (want & ~have)) continue;
            int n = 0;
            for (int b = 0; b < PAD_BUTTONS && n < 3; b++)
                if (want & PAD_BIT(b)) out[action[a]][n++] = icon_of(b, kind, p->vertical, printed);
            break;                              /* the first way that this controller can do */
        }
    const int right = kind == PAD_ONLY_RIGHT || (!single && p->stick == STICK_RIGHT);
    out[GLYPH_STICK][0] = right ? GLYPH_RSTICK : GLYPH_STICK;
    out[GLYPH_STICK_DOWN][0] = right ? GLYPH_RSTICK_DOWN : GLYPH_STICK_DOWN;
    if (!single) {
        out[GLYPH_RSTICK][0] = GLYPH_RSTICK;
        out[GLYPH_RSTICK_DOWN][0] = GLYPH_RSTICK_DOWN;
    }
    /* The whole d-pad, while its four directions are where it is; otherwise the stick does it. */
    const int whole = p->map[ACT_UP][0] == PAD_BIT(PAD_UP) && p->map[ACT_DOWN][0] == PAD_BIT(PAD_DOWN) &&
                      p->map[ACT_LEFT][0] == PAD_BIT(PAD_LEFT) && p->map[ACT_RIGHT][0] == PAD_BIT(PAD_RIGHT) && !single;
    out[GLYPH_DPAD][0] = whole ? GLYPH_DPAD : out[GLYPH_STICK][0];
    if (whole) out[GLYPH_LEFTRIGHT][0] = GLYPH_LEFTRIGHT;
    else if (out[GLYPH_LEFT][0] != GLYPH_NONE && out[GLYPH_LEFT][1] == GLYPH_NONE && out[GLYPH_RIGHT][0] != GLYPH_NONE) {
        out[GLYPH_LEFTRIGHT][0] = out[GLYPH_LEFT][0];
        out[GLYPH_LEFTRIGHT][1] = out[GLYPH_RIGHT][0];
    } else out[GLYPH_LEFTRIGHT][0] = out[GLYPH_STICK][0];
    if (out[GLYPH_DOWN][0] == GLYPH_NONE) out[GLYPH_DOWN][0] = out[GLYPH_STICK_DOWN][0];
    for (int g = GLYPH_UP; g <= GLYPH_RIGHT; g++)
        if (out[g][0] == GLYPH_NONE) out[g][0] = out[GLYPH_STICK][0];
    return single ? GBODY_JOYCON : -1;
}
