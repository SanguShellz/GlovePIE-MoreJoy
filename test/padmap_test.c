/* Host-side unit test for PPT/padmap.h.   gcc -std=c11 -Wall -I../PPT padmap_test.c -o padmap_test && ./padmap_test */
#include <stdio.h>
#include <stdlib.h>
#include "padmap.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main(void)
{
    PM_STATE s; PM_XUSB x; PM_DS4 d; int known, v, pad;

    /* --- token parsing --- */
    CHECK(pm_parse_axis("lx", &known) == PA_LX && known);
    CHECK(pm_parse_axis("RT", &known) == PA_RT && known);
    CHECK(pm_parse_axis("L2", &known) == PA_LT && known);
    CHECK(pm_parse_axis("none", &known) == PA_NONE && known);
    CHECK(pm_parse_axis("bogus", &known) == PA_NONE && !known);
    CHECK(pm_parse_button("a", &known) == PB_A && known);
    CHECK(pm_parse_button("Cross", &known) == PB_A && known);
    CHECK(pm_parse_button("TRIANGLE", &known) == PB_Y && known);
    CHECK(pm_parse_button("R3", &known) == PB_RS && known);
    CHECK(pm_parse_button("Options", &known) == PB_START && known);
    CHECK(pm_parse_button("ps", &known) == PB_GUIDE && known);
    CHECK(pm_parse_button("none", &known) == PB_NONE && known);
    CHECK(pm_parse_button("zz", &known) == PB_NONE && !known);

    /* --- [Devices] values --- */
    CHECK(pm_parse_device("1", &v, &pad) && v == 1 && pad == PAD_OFF);
    CHECK(pm_parse_device("0", &v, &pad) && v == 0 && pad == PAD_OFF);
    CHECK(pm_parse_device("x360", &v, &pad) && v == 0 && pad == PAD_X360);
    CHECK(pm_parse_device("DS4", &v, &pad) && v == 0 && pad == PAD_DS4);
    CHECK(pm_parse_device("1+x360", &v, &pad) && v == 1 && pad == PAD_X360);
    CHECK(pm_parse_device("x360, 2", &v, &pad) && v == 2 && pad == PAD_X360);
    CHECK(pm_parse_device("2 ; second device", &v, &pad) && v == 2 && pad == PAD_OFF);
    CHECK(pm_parse_device("none", &v, &pad) && v == 0 && pad == PAD_OFF);
    CHECK(!pm_parse_device("1+wat", &v, &pad) && v == 1);
    CHECK(pm_parse_device("", &v, &pad) && v == 0 && pad == PAD_OFF);

    /* --- Xbox 360 encoding --- */
    pm_neutral_state(&s);
    pm_encode_x360(&s, 1, &x);
    CHECK(x.wButtons == 0 && x.bLeftTrigger == 0 && x.bRightTrigger == 0);
    CHECK(x.sThumbLX == 0 && x.sThumbLY == 0 && x.sThumbRX == 0 && x.sThumbRY == 0);

    s.axis[PA_LX] = 1.0;  s.axis[PA_LY] = -1.0;       /* stick pushed right and UP (DirectInput: up = -1) */
    s.axis[PA_RX] = -0.5; s.axis[PA_RY] = 1.0;        /* right stick half left, DOWN */
    s.axis[PA_LT] = 1.0;  s.axis[PA_RT] = 0.0;
    pm_encode_x360(&s, 1, &x);
    CHECK(x.sThumbLX == 32767);
    CHECK(x.sThumbLY == 32767);                        /* up -> XInput positive */
    CHECK(x.sThumbRX == -16384 || x.sThumbRX == -16383);
    CHECK(x.sThumbRY == -32767);                       /* down -> XInput negative */
    CHECK(x.bLeftTrigger == 255);
    CHECK(x.bRightTrigger == 128 || x.bRightTrigger == 127);
    pm_encode_x360(&s, 0, &x);
    CHECK(x.sThumbLY == -32767 && x.sThumbRY == 32767);  /* InvertY=0 passes through */

    s.axis[PA_LX] = 7.0; s.axis[PA_LT] = -9.0;          /* out of range is clamped */
    pm_encode_x360(&s, 1, &x);
    CHECK(x.sThumbLX == 32767 && x.bLeftTrigger == 0);

    pm_neutral_state(&s);
    s.btn = (1u << PB_A) | (1u << PB_B) | (1u << PB_X) | (1u << PB_Y) | (1u << PB_LB) | (1u << PB_RB) |
            (1u << PB_BACK) | (1u << PB_START) | (1u << PB_LS) | (1u << PB_RS) | (1u << PB_GUIDE) |
            (1u << PB_UP) | (1u << PB_RIGHT);
    pm_encode_x360(&s, 1, &x);
    CHECK(x.wButtons == (0x1000 | 0x2000 | 0x4000 | 0x8000 | 0x0100 | 0x0200 | 0x0020 | 0x0010 | 0x0040 | 0x0080 | 0x0400 | 0x0001 | 0x0008));
    s.btn = (1u << PB_UP) | (1u << PB_DOWN) | (1u << PB_LEFT);
    pm_encode_x360(&s, 1, &x);
    CHECK(x.wButtons == 0x0004);                        /* up+down cancel, left stays */
    s.btn = (1u << PB_TOUCHPAD);
    pm_encode_x360(&s, 1, &x);
    CHECK(x.wButtons == 0);                             /* touchpad does not exist on an Xbox pad */

    /* --- DualShock 4 encoding --- */
    pm_neutral_state(&s);
    pm_encode_ds4(&s, &d);
    CHECK(d.bThumbLX == 128 || d.bThumbLX == 127);
    CHECK(d.bTriggerL == 0 && d.bTriggerR == 0);
    CHECK((d.wButtons & 0xF) == 8 && (d.wButtons >> 4) == 0 && d.bSpecial == 0);
    {   PM_DS4 n; pm_neutral_ds4(&n);
        CHECK(n.bThumbLX == 0x80 && n.wButtons == 8 && n.bTriggerL == 0 && n.bSpecial == 0); }

    s.axis[PA_LY] = -1.0; s.axis[PA_RY] = 1.0; s.axis[PA_LX] = -1.0; s.axis[PA_RX] = 1.0;
    pm_encode_ds4(&s, &d);
    CHECK(d.bThumbLY == 0 && d.bThumbRY == 255 && d.bThumbLX == 0 && d.bThumbRX == 255);   /* up = 0 */

    s.axis[PA_LT] = 1.0; s.axis[PA_RT] = -0.5;
    pm_encode_ds4(&s, &d);
    CHECK(d.bTriggerL == 255 && (d.wButtons & (1 << 10)));    /* L2 digital set */
    CHECK(d.bTriggerR == 64 && !(d.wButtons & (1 << 11)));    /* partly pulled: analog only */

    pm_neutral_state(&s);
    s.btn = 1u << PB_A;      pm_encode_ds4(&s, &d); CHECK(d.wButtons == (8 | (1 << 5)));      /* Cross  */
    s.btn = 1u << PB_B;      pm_encode_ds4(&s, &d); CHECK(d.wButtons == (8 | (1 << 6)));      /* Circle */
    s.btn = 1u << PB_X;      pm_encode_ds4(&s, &d); CHECK(d.wButtons == (8 | (1 << 4)));      /* Square */
    s.btn = 1u << PB_Y;      pm_encode_ds4(&s, &d); CHECK(d.wButtons == (8 | (1 << 7)));      /* Triangle */
    s.btn = 1u << PB_LB;     pm_encode_ds4(&s, &d); CHECK(d.wButtons == (8 | (1 << 8)));
    s.btn = 1u << PB_RB;     pm_encode_ds4(&s, &d); CHECK(d.wButtons == (8 | (1 << 9)));
    s.btn = 1u << PB_BACK;   pm_encode_ds4(&s, &d); CHECK(d.wButtons == (8 | (1 << 12)));     /* Share */
    s.btn = 1u << PB_START;  pm_encode_ds4(&s, &d); CHECK(d.wButtons == (8 | (1 << 13)));     /* Options */
    s.btn = 1u << PB_LS;     pm_encode_ds4(&s, &d); CHECK(d.wButtons == (8 | (1 << 14)));
    s.btn = 1u << PB_RS;     pm_encode_ds4(&s, &d); CHECK(d.wButtons == (8 | (1 << 15)));
    s.btn = 1u << PB_GUIDE;  pm_encode_ds4(&s, &d); CHECK(d.bSpecial == 1);
    s.btn = 1u << PB_TOUCHPAD; pm_encode_ds4(&s, &d); CHECK(d.bSpecial == 2);

    /* d-pad: all 9 states */
    {
        struct { uint32_t b; int hat; } t[] = {
            { 1u << PB_UP, 0 }, { (1u << PB_UP) | (1u << PB_RIGHT), 1 }, { 1u << PB_RIGHT, 2 },
            { (1u << PB_DOWN) | (1u << PB_RIGHT), 3 }, { 1u << PB_DOWN, 4 }, { (1u << PB_DOWN) | (1u << PB_LEFT), 5 },
            { 1u << PB_LEFT, 6 }, { (1u << PB_UP) | (1u << PB_LEFT), 7 }, { 0, 8 },
            { (1u << PB_UP) | (1u << PB_DOWN), 8 }, { (1u << PB_LEFT) | (1u << PB_RIGHT), 8 } };
        size_t i;
        for (i = 0; i < sizeof t / sizeof t[0]; i++) {
            pm_neutral_state(&s); s.btn = t[i].b; pm_encode_ds4(&s, &d);
            if ((d.wButtons & 0xF) != t[i].hat) { printf("  dpad case %u: got %d want %d\n", (unsigned)i, d.wButtons & 0xF, t[i].hat); }
            CHECK((d.wButtons & 0xF) == t[i].hat);
        }
    }

    /* equal states must produce byte-identical reports (the shim memcmp's them to skip redundant updates) */
    {   PM_DS4 a, b; pm_neutral_state(&s); s.btn = 1u << PB_A;
        memset(&a, 0xAA, sizeof a); memset(&b, 0x55, sizeof b);
        pm_encode_ds4(&s, &a); pm_encode_ds4(&s, &b);
        CHECK(memcmp(&a, &b, sizeof a) == 0); }

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
