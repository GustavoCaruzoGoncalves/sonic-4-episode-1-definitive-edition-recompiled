#include "nx_pads.h"
#include <stdio.h>
#include <string.h>
#include <switch.h>
enum { TAKE_OVER_MS = 700, LOOK_AGAIN_MS = 1000 };
static struct { u32 style; int kind; uint64_t looked; pad_view seen; } s_known[NX_PADS];
static int s_active = -1;                       /* index of s_known */
static uint64_t s_gone_ms, s_joined_ms;

/* Tests from the PC only (dev/nx_virtual_pads.c): the console drops SL and SR of its virtual controllers. */
extern volatile uint32_t nx_virtual_rail;

static HidNpadIdType id_of(int i) { return i == 8 ? HidNpadIdType_Handheld : (HidNpadIdType)(HidNpadIdType_No1 + i); }
void nx_pads_start(void)
{
    const u32 more = HidNpadStyleTag_NpadGc | HidNpadStyleTag_NpadLark | HidNpadStyleTag_NpadHandheldLark | HidNpadStyleTag_NpadLucia | HidNpadStyleTag_NpadLagon | HidNpadStyleTag_NpadLager;
    padConfigureInput(8, HidNpadStyleSet_NpadStandard);
    const Result r = hidSetSupportedNpadStyleSet(HidNpadStyleSet_NpadStandard | more);
    if (R_FAILED(r)) hidSetSupportedNpadStyleSet(HidNpadStyleSet_NpadStandard);
    const Result h = hidSetNpadJoyHoldType(HidNpadJoyHoldType_Horizontal);
    fprintf(stderr, "[switch-pads] ready; other styles: %x, hold: %x\n", r, h);
    memset(s_known, 0, sizeof s_known);
    s_active = -1;
}

/* Which halves are there: 1 left, 2 right. The handheld ones say it only by the type. */
static int halves(HidNpadIdType id, u32 attributes)
{
    const u32 type = hidGetNpadDeviceType(id);
    return ((attributes & HidNpadAttribute_IsLeftConnected) || type & (HidDeviceTypeBits_HandheldLeft | HidDeviceTypeBits_JoyLeft)) |
           ((attributes & HidNpadAttribute_IsRightConnected) || type & (HidDeviceTypeBits_HandheldRight | HidDeviceTypeBits_JoyRight)) << 1;
}
static int kind_of(HidNpadIdType id, u32 style, u32 attributes)
{
    if (style & (HidNpadStyleTag_NpadHandheld | HidNpadStyleTag_NpadHandheldLark)) return PAD_HANDHELD;
    if (style & HidNpadStyleTag_NpadFullKey) return PAD_PRO;
    if (style & HidNpadStyleTag_NpadJoyDual) {
        const int h = halves(id, attributes);
        return h == 1 ? PAD_ONLY_LEFT : h == 2 ? PAD_ONLY_RIGHT : PAD_PAIR;
    }
    return style & HidNpadStyleTag_NpadJoyLeft ? PAD_ONLY_LEFT : style & HidNpadStyleTag_NpadJoyRight ? PAD_ONLY_RIGHT : PAD_OTHER;
}
static int state_of(HidNpadIdType id, u32 style, HidNpadCommonState* s)
{
    if (style & HidNpadStyleTag_NpadHandheld) return (int)hidGetNpadStatesHandheld(id, s, 1);
    if (style & HidNpadStyleTag_NpadJoyDual) return (int)hidGetNpadStatesJoyDual(id, s, 1);
    if (style & HidNpadStyleTag_NpadJoyLeft) return (int)hidGetNpadStatesJoyLeft(id, s, 1);
    if (style & HidNpadStyleTag_NpadJoyRight) return (int)hidGetNpadStatesJoyRight(id, s, 1);
    if (style & HidNpadStyleTag_NpadLager) return (int)hidGetNpadStatesLager(id, s, 1);
    if (style & HidNpadStyleTag_NpadHandheldLark) return (int)hidGetNpadStatesHandheld(id, s, 1);
    return (int)hidGetNpadStatesFullKey(id, s, 1);      /* the others share its state */
}
static uint32_t buttons_of(u64 b)
{
    static const struct { u64 from; int to; } map[] = {
        {HidNpadButton_A, PAD_A}, {HidNpadButton_B, PAD_B}, {HidNpadButton_X, PAD_X}, {HidNpadButton_Y, PAD_Y}, {HidNpadButton_StickL, PAD_L3}, {HidNpadButton_StickR, PAD_R3},
        {HidNpadButton_L, PAD_L}, {HidNpadButton_R, PAD_R}, {HidNpadButton_ZL, PAD_ZL}, {HidNpadButton_ZR, PAD_ZR}, {HidNpadButton_Plus, PAD_PLUS}, {HidNpadButton_Minus, PAD_MINUS},
        {HidNpadButton_Left, PAD_LEFT}, {HidNpadButton_Up, PAD_UP}, {HidNpadButton_Right, PAD_RIGHT}, {HidNpadButton_Down, PAD_DOWN},
        {HidNpadButton_LeftSL | HidNpadButton_RightSL, PAD_SL}, {HidNpadButton_LeftSR | HidNpadButton_RightSR, PAD_SR} };
    uint32_t out = 0;
    for (size_t i = 0; i < sizeof map / sizeof *map; ++i) if (b & map[i].from) out |= PAD_BIT(map[i].to);
    return out;
}
static unsigned rgb(u32 c) { return (c & 255) << 16 | (c & 0xFF00) | (c >> 16 & 255); }
/* What changes rarely: asked when it appears and once a second. */
static void look(HidNpadIdType id, u32 style, pad_view* v)
{
    HidNpadControllerColor a = {0}, b = {0};
    const int two = (style & (HidNpadStyleTag_NpadHandheld | HidNpadStyleTag_NpadJoyDual)) != 0;
    u8 via = 0;
    if (R_FAILED(two ? hidGetNpadControllerColorSplit(id, &a, &b) : hidGetNpadControllerColorSingle(id, &a))) a.main = b.main = 0;
    if (!two) b = a;
    v->body[0] = a.main ? rgb(a.main) : 0x3A3F4B; v->body[1] = b.main ? rgb(b.main) : 0x3A3F4B;
    v->keys[0] = a.sub ? rgb(a.sub) : 0x2A2E38; v->keys[1] = b.sub ? rgb(b.sub) : 0x2A2E38;
    if (R_FAILED(hidGetNpadInterfaceType(id, &via))) via = 0;
    v->via = v->kind == PAD_HANDHELD ? PAD_VIA_RAIL : via == HidNpadInterfaceType_Bluetooth ? PAD_VIA_BLUETOOTH : via == HidNpadInterfaceType_USB ? PAD_VIA_USB : via == HidNpadInterfaceType_Rail ? PAD_VIA_RAIL : PAD_VIA_UNKNOWN;
    HidPowerInfo l = {0}, r = {0};
    if (two) hidGetNpadPowerInfoSplit(id, &l, &r); else hidGetNpadPowerInfoSingle(id, &l);
    const int left = (int)l.battery_level, right = (int)r.battery_level;
    v->battery = !two || v->kind == PAD_ONLY_LEFT ? left : v->kind == PAD_ONLY_RIGHT ? right : left < right ? left : right;
    if (v->battery > 4) v->battery = -1;
}
static int in_use(const pad_view* v)
{
    enum { MOVED = 9000 };
    int moved = 0;
    for (int i = 0; i < 2; ++i) moved |= v->raw.x[i] > MOVED || v->raw.x[i] < -MOVED || v->raw.y[i] > MOVED || v->raw.y[i] < -MOVED;
    return moved || v->raw.buttons;
}
/* Two Joy-Con on their own become a pair, or the pair is taken apart. */
static void join_or_part(int join, uint64_t ms)
{
    int left = -1, right = -1;
    if (ms - s_joined_ms < LOOK_AGAIN_MS) return;
    for (int i = 0; i < 8; ++i) if (s_known[i].style) {
        if (s_known[i].kind == PAD_ONLY_LEFT && left < 0) left = i;
        if (s_known[i].kind == PAD_ONLY_RIGHT && right < 0) right = i;
        if (!join && s_known[i].kind == PAD_PAIR) {
            s_joined_ms = ms;
            fprintf(stderr, "[switch-pads] pair %d taken apart: %x\n", i + 1, hidSetNpadJoyAssignmentModeSingleByDefault(id_of(i)));
        }
    }
    if (!join || left < 0 || right < 0) return;
    s_joined_ms = ms;
    /* the one that plays keeps its place */
    const int first = s_active == right ? right : left, second = first == left ? right : left;
    hidSetNpadJoyAssignmentModeDual(id_of(first)); hidSetNpadJoyAssignmentModeDual(id_of(second));
    fprintf(stderr, "[switch-pads] players %d and %d joined: %x\n", first + 1, second + 1, hidMergeSingleJoyAsDualJoy(id_of(first), id_of(second)));
}

int nx_pads_read(nx_pads* p, int join, uint64_t ms)
{
    int did = 0, used = -1, arrived = -1;
    int at[NX_PADS];
    const int was = s_active;
    const int was_kind = was >= 0 ? s_known[was].kind : -1;
    p->count = 0;
    for (int i = 0; i < NX_PADS; ++i) {
        const HidNpadIdType id = id_of(i);
        HidNpadCommonState s;
        u32 style = hidGetNpadStyleSet(id);
        at[i] = -1;
        if (style && (!state_of(id, style, &s) || !(s.attributes & HidNpadAttribute_IsConnected))) style = 0;
        if (!style) {
            if (s_known[i].style) fprintf(stderr, "[switch-pads] player %d gone: %s\n", i + 1, pad_kind_name[s_known[i].kind]);
            s_known[i].style = 0;
            continue;
        }
        pad_view* v = &s_known[i].seen;
        const int kind = kind_of(id, style, s.attributes);
        const int other = !s_known[i].style || s_known[i].kind != kind;
        if (other || ms - s_known[i].looked >= LOOK_AGAIN_MS) {
            v->id = (int)id; v->kind = kind;
            look(id, style, v);
            s_known[i].looked = ms;
        }
        if (other) {
            fprintf(stderr, "[switch-pads] player %d: %s (style %x, device %x, via %d, attributes %x)\n", i + 1, pad_kind_name[kind], style, hidGetNpadDeviceType(id), v->via, s.attributes);
            if (!s_known[i].style) arrived = i;
        }
        s_known[i].style = style; s_known[i].kind = kind;
        v->missing = kind == PAD_HANDHELD ? ~halves(id, s.attributes) & 3 : 0;
        v->raw = (pad_raw){ buttons_of(s.buttons | (kind == PAD_ONLY_LEFT || kind == PAD_ONLY_RIGHT || kind == PAD_PAIR ? nx_virtual_rail : 0)), { s.analog_stick_l.x, s.analog_stick_r.x }, { s.analog_stick_l.y, s.analog_stick_r.y } };
        at[i] = p->count;
        p->pad[p->count++] = *v;
        if (used < 0 && i != s_active && in_use(v)) used = i;
    }
    /* The one last used plays. It keeps playing while anything on it is held. */
    if (s_active >= 0 && at[s_active] < 0) { s_active = -1; s_gone_ms = ms ? ms : 1; }
    if (s_active < 0) {
        if (used >= 0) s_active = used;
        else if (arrived >= 0) s_active = arrived;
        else if (s_gone_ms && ms - s_gone_ms >= TAKE_OVER_MS) {
            for (int i = NX_PADS - 1; i >= 0; --i) if (at[i] >= 0) s_active = i;
            s_gone_ms = 0;
            did |= NX_PADS_LOST;
        } else if (!s_gone_ms) for (int i = NX_PADS - 1; i >= 0; --i) if (at[i] >= 0) s_active = i;
        if (s_active >= 0) s_gone_ms = 0;
    } else if (used >= 0 && !in_use(&p->pad[at[s_active]])) s_active = used;
    if (s_active >= 0 && (s_active != was || s_known[s_active].kind != was_kind)) {
        did |= NX_PADS_NEW;
        /* half of a pair went away */
        if (join && s_active == was && was_kind == PAD_PAIR) did |= NX_PADS_LOST;
        fprintf(stderr, "[switch-pads] playing: %s, player %d\n", pad_kind_name[s_known[s_active].kind], s_active + 1);
    }
    p->active = s_active >= 0 ? at[s_active] : -1;
    join_or_part(join, ms);
    return did;
}

void nx_pads_vibrate(const nx_pads* p, float low, float high, uint64_t ms)
{
    static HidVibrationDeviceHandle motor[2];
    static int motors, was_id = -1, was_kind = -1;
    static float was_low, was_high;
    static uint64_t sent;
    HidVibrationValue v[2];
    const pad_view* now = p->active >= 0 ? &p->pad[p->active] : NULL;
    const int id = now ? now->id : -1, kind = now ? now->kind : -1;
    if (id != was_id || kind != was_kind) {
        for (int i = 0; i < 2; ++i) v[i] = (HidVibrationValue){ 0, 160, 0, 320 };
        if (motors) hidSendVibrationValues(motor, v, motors);
        motors = 0; was_id = id; was_kind = kind; was_low = was_high = -1;
        if (now) {
            const u32 style = hidGetNpadStyleSet((HidNpadIdType)id) & HidNpadStyleSet_NpadStandard;
            const int n = style & (HidNpadStyleTag_NpadJoyLeft | HidNpadStyleTag_NpadJoyRight) ? 1 : 2;
            if (style && R_SUCCEEDED(hidInitializeVibrationDevices(motor, n, (HidNpadIdType)id, (HidNpadStyleTag)style))) motors = n;
        }
    }
    /* The same again now and then, in case the controller came back from sleep. */
    if (!motors || (low == was_low && high == was_high && ((!low && !high) || ms - sent < 500))) return;
    for (int i = 0; i < 2; ++i) v[i] = (HidVibrationValue){ low, 160, high, 320 };
    hidSendVibrationValues(motor, v, motors);
    was_low = low; was_high = high; sent = ms;
}
