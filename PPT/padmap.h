// SPDX-License-Identifier: MIT
/*
 * padmap.h - virtual gamepad (ViGEm Xbox 360 / DualShock 4) mapping helpers for morejoy.c
 *
 * Pure C, no Windows or ViGEm dependencies, so it can be unit-tested on any host
 * (see test/padmap_test.c). The report structs below have exactly the memory layout of the
 * ViGEmClient XUSB_REPORT and DS4_REPORT (checked by the static asserts), so they can be handed
 * to vigem_target_x360_update / vigem_target_ds4_update by value without including the ViGEm headers.
 *
 * Conventions
 *   - Analog values arrive as -1..1 in GlovePIE / DirectInput orientation: Y up = -1, trigger rest = -1.
 *   - Sticks:    Xbox 360 report is Y-up-positive, so Y is flipped (invertY=1, the default).
 *                DualShock 4 report is 0 = up, which already matches, so no flip.
 *   - Triggers:  -1..1 -> 0..255.
 */
#ifndef PADMAP_H
#define PADMAP_H

#include <stdint.h>
#include <string.h>

/* pad axes */
enum { PA_NONE = 0, PA_LX, PA_LY, PA_RX, PA_RY, PA_LT, PA_RT, PA_COUNT };

/* pad buttons (bit index in PM_STATE.btn) */
enum { PB_NONE = -1,
       PB_A = 0, PB_B, PB_X, PB_Y, PB_LB, PB_RB, PB_BACK, PB_START, PB_LS, PB_RS, PB_GUIDE,
       PB_UP, PB_DOWN, PB_LEFT, PB_RIGHT, PB_TOUCHPAD, PB_COUNT };

/* pad device kinds (config) */
enum { PAD_OFF = 0, PAD_X360 = 1, PAD_DS4 = 2 };

typedef struct {
    double   axis[PA_COUNT];     /* index PA_*; sticks -1..1, triggers -1..1 (rest = -1) */
    uint32_t btn;                /* bit (1u << PB_*) */
} PM_STATE;

/* == XUSB_REPORT (ViGEm/Common.h) == */
typedef struct {
    uint16_t wButtons;
    uint8_t  bLeftTrigger;
    uint8_t  bRightTrigger;
    int16_t  sThumbLX;
    int16_t  sThumbLY;
    int16_t  sThumbRX;
    int16_t  sThumbRY;
} PM_XUSB;

/* == DS4_REPORT (ViGEm/Common.h), natural alignment, 10 bytes == */
typedef struct {
    uint8_t  bThumbLX;
    uint8_t  bThumbLY;
    uint8_t  bThumbRX;
    uint8_t  bThumbRY;
    uint16_t wButtons;
    uint8_t  bSpecial;
    uint8_t  bTriggerL;
    uint8_t  bTriggerR;
} PM_DS4;

_Static_assert(sizeof(PM_XUSB) == 12, "XUSB_REPORT must be 12 bytes");
_Static_assert(sizeof(PM_DS4) == 10, "DS4_REPORT must be 10 bytes");

/* ---- token parsing (case-insensitive) ---- */
static int pm_ieq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y) return 0;
    }
    return *a == 0 && *b == 0;
}

/* returns PA_NONE for "none" and for anything unknown; *known = 0 for unknown text */
static int pm_parse_axis(const char *s, int *known)
{
    static const struct { const char *n; int v; } t[] = {
        { "LX", PA_LX }, { "LY", PA_LY }, { "RX", PA_RX }, { "RY", PA_RY },
        { "LT", PA_LT }, { "RT", PA_RT }, { "L2", PA_LT }, { "R2", PA_RT },
        { "none", PA_NONE }, { "off", PA_NONE }, { "", PA_NONE }, { 0, 0 } };
    int i;
    if (known) *known = 1;
    for (i = 0; t[i].n; i++) if (pm_ieq(s, t[i].n)) return t[i].v;
    if (known) *known = 0;
    return PA_NONE;
}

/* returns PB_NONE for "none" and for anything unknown; *known = 0 for unknown text.
 * Xbox names and DualShock 4 names are interchangeable. */
static int pm_parse_button(const char *s, int *known)
{
    static const struct { const char *n; int v; } t[] = {
        { "A", PB_A },   { "B", PB_B },   { "X", PB_X },   { "Y", PB_Y },
        { "CROSS", PB_A }, { "CIRCLE", PB_B }, { "SQUARE", PB_X }, { "TRIANGLE", PB_Y },
        { "LB", PB_LB }, { "RB", PB_RB }, { "L1", PB_LB }, { "R1", PB_RB },
        { "BACK", PB_BACK }, { "SELECT", PB_BACK }, { "SHARE", PB_BACK },
        { "START", PB_START }, { "OPTIONS", PB_START },
        { "LS", PB_LS }, { "RS", PB_RS }, { "L3", PB_LS }, { "R3", PB_RS },
        { "LEFTTHUMB", PB_LS }, { "RIGHTTHUMB", PB_RS },
        { "GUIDE", PB_GUIDE }, { "HOME", PB_GUIDE }, { "PS", PB_GUIDE },
        { "UP", PB_UP }, { "DOWN", PB_DOWN }, { "LEFT", PB_LEFT }, { "RIGHT", PB_RIGHT },
        { "DPADUP", PB_UP }, { "DPADDOWN", PB_DOWN }, { "DPADLEFT", PB_LEFT }, { "DPADRIGHT", PB_RIGHT },
        { "TOUCHPAD", PB_TOUCHPAD }, { "TOUCH", PB_TOUCHPAD },
        { "none", PB_NONE }, { "off", PB_NONE }, { "", PB_NONE }, { 0, 0 } };
    int i;
    if (known) *known = 1;
    for (i = 0; t[i].n; i++) if (pm_ieq(s, t[i].n)) return t[i].v;
    if (known) *known = 0;
    return PB_NONE;
}

/* parse a PPJoyN value of the [Devices] section: any mix of  1..16 (vJoy id), x360, ds4, none,
 * separated by + , space or ;-comment.  e.g. "1", "x360", "ds4", "1+x360".
 * Returns 1 if every token was understood. Outputs are only written for tokens that appear. */
static int pm_parse_device(const char *s, int *vjoyId, int *padType)
{
    char tok[32];
    int ok = 1;
    *vjoyId = 0; *padType = PAD_OFF;
    while (*s) {
        size_t n = 0;
        while (*s == ' ' || *s == '\t' || *s == '+' || *s == ',') s++;
        if (*s == ';' || *s == 0) break;
        while (*s && *s != ' ' && *s != '\t' && *s != '+' && *s != ',' && *s != ';' && n < sizeof tok - 1) tok[n++] = *s++;
        tok[n] = 0;
        if (tok[0] >= '0' && tok[0] <= '9') {
            int v = 0; const char *p = tok;
            while (*p >= '0' && *p <= '9' && v < 1000) v = v * 10 + (*p++ - '0');
            *vjoyId = v;
        } else if (pm_ieq(tok, "x360") || pm_ieq(tok, "xbox") || pm_ieq(tok, "xbox360") ||
                   pm_ieq(tok, "xusb") || pm_ieq(tok, "x360pad")) {
            *padType = PAD_X360;
        } else if (pm_ieq(tok, "ds4") || pm_ieq(tok, "dualshock") || pm_ieq(tok, "dualshock4") || pm_ieq(tok, "ps4")) {
            *padType = PAD_DS4;
        } else if (pm_ieq(tok, "none") || pm_ieq(tok, "off")) {
            /* nothing */
        } else {
            ok = 0;
        }
    }
    return ok;
}

/* ---- encoding ---- */
static int pm_round(double v) { return (int)(v < 0 ? v - 0.5 : v + 0.5); }
static double pm_clamp1(double v) { return v < -1.0 ? -1.0 : v > 1.0 ? 1.0 : v; }
static uint8_t pm_u8(double unit) { int v = pm_round((pm_clamp1(unit) + 1.0) * 127.5); return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }
static int16_t pm_s16(double unit) { return (int16_t)pm_round(pm_clamp1(unit) * 32767.0); }

static uint32_t pm_cancel_opposites(uint32_t b)
{
    if ((b & (1u << PB_UP))   && (b & (1u << PB_DOWN))) b &= ~((1u << PB_UP)   | (1u << PB_DOWN));
    if ((b & (1u << PB_LEFT)) && (b & (1u << PB_RIGHT))) b &= ~((1u << PB_LEFT) | (1u << PB_RIGHT));
    return b;
}

static void pm_neutral_state(PM_STATE *s)
{
    memset(s, 0, sizeof *s);
    s->axis[PA_LT] = -1.0;
    s->axis[PA_RT] = -1.0;
}

static void pm_encode_x360(const PM_STATE *s, int invertY, PM_XUSB *r)
{
    uint32_t b = pm_cancel_opposites(s->btn);
    uint16_t w = 0;
    memset(r, 0, sizeof *r);
    if (b & (1u << PB_UP))    w |= 0x0001;
    if (b & (1u << PB_DOWN))  w |= 0x0002;
    if (b & (1u << PB_LEFT))  w |= 0x0004;
    if (b & (1u << PB_RIGHT)) w |= 0x0008;
    if (b & (1u << PB_START)) w |= 0x0010;
    if (b & (1u << PB_BACK))  w |= 0x0020;
    if (b & (1u << PB_LS))    w |= 0x0040;
    if (b & (1u << PB_RS))    w |= 0x0080;
    if (b & (1u << PB_LB))    w |= 0x0100;
    if (b & (1u << PB_RB))    w |= 0x0200;
    if (b & (1u << PB_GUIDE)) w |= 0x0400;
    if (b & (1u << PB_A))     w |= 0x1000;
    if (b & (1u << PB_B))     w |= 0x2000;
    if (b & (1u << PB_X))     w |= 0x4000;
    if (b & (1u << PB_Y))     w |= 0x8000;
    r->wButtons = w;
    r->bLeftTrigger  = pm_u8(s->axis[PA_LT]);
    r->bRightTrigger = pm_u8(s->axis[PA_RT]);
    r->sThumbLX = pm_s16(s->axis[PA_LX]);
    r->sThumbLY = pm_s16(invertY ? -s->axis[PA_LY] : s->axis[PA_LY]);
    r->sThumbRX = pm_s16(s->axis[PA_RX]);
    r->sThumbRY = pm_s16(invertY ? -s->axis[PA_RY] : s->axis[PA_RY]);
}

#define PM_DS4_TRIGGER_DIGITAL 0x80   /* L2/R2 digital bit is set when the analog trigger passes this */

static void pm_neutral_ds4(PM_DS4 *r)
{
    memset(r, 0, sizeof *r);
    r->bThumbLX = r->bThumbLY = r->bThumbRX = r->bThumbRY = 0x80;
    r->wButtons = 0x8;                     /* d-pad released */
}

static void pm_encode_ds4(const PM_STATE *s, PM_DS4 *r)
{
    uint32_t b = pm_cancel_opposites(s->btn);
    uint16_t w;
    int dx = ((b >> PB_RIGHT) & 1) - ((b >> PB_LEFT) & 1);
    int dy = ((b >> PB_UP) & 1) - ((b >> PB_DOWN) & 1);
    /* DS4 hat values: N=0 NE=1 E=2 SE=3 S=4 SW=5 W=6 NW=7 none=8.  Rows: down, centre, up; columns: left, centre, right. */
    static const uint8_t dpad[3][3] = {
        { 5, 4, 3 },
        { 6, 8, 2 },
        { 7, 0, 1 } };
    memset(r, 0, sizeof *r);
    w = dpad[dy + 1][dx + 1];
    if (b & (1u << PB_X))     w |= 1 << 4;       /* Square   */
    if (b & (1u << PB_A))     w |= 1 << 5;       /* Cross    */
    if (b & (1u << PB_B))     w |= 1 << 6;       /* Circle   */
    if (b & (1u << PB_Y))     w |= 1 << 7;       /* Triangle */
    if (b & (1u << PB_LB))    w |= 1 << 8;       /* L1 */
    if (b & (1u << PB_RB))    w |= 1 << 9;       /* R1 */
    r->bTriggerL = pm_u8(s->axis[PA_LT]);
    r->bTriggerR = pm_u8(s->axis[PA_RT]);
    if (r->bTriggerL >= PM_DS4_TRIGGER_DIGITAL) w |= 1 << 10;   /* L2 */
    if (r->bTriggerR >= PM_DS4_TRIGGER_DIGITAL) w |= 1 << 11;   /* R2 */
    if (b & (1u << PB_BACK))  w |= 1 << 12;      /* Share   */
    if (b & (1u << PB_START)) w |= 1 << 13;      /* Options */
    if (b & (1u << PB_LS))    w |= 1 << 14;      /* L3 */
    if (b & (1u << PB_RS))    w |= 1 << 15;      /* R3 */
    r->wButtons = w;
    if (b & (1u << PB_GUIDE))    r->bSpecial |= 1;   /* PS button */
    if (b & (1u << PB_TOUCHPAD)) r->bSpecial |= 2;   /* touchpad click */
    r->bThumbLX = pm_u8(s->axis[PA_LX]);
    r->bThumbLY = pm_u8(s->axis[PA_LY]);         /* DS4: 0 = up, same as the DirectInput convention */
    r->bThumbRX = pm_u8(s->axis[PA_RX]);
    r->bThumbRY = pm_u8(s->axis[PA_RY]);
}

#endif /* PADMAP_H */
