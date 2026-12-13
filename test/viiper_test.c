/* Unit tests for PPT/viiper.h: report encoders (byte layout against the VIIPER device docs) and the JSON field scanner.
 * The socket / server part is covered by shim_test.c against a fake VIIPER server.   see test/run_tests.sh */
#include <stdio.h>
#include "viiper.h"

static int fails, checks;
static void expect(int ok, const char *what) { checks++; if (!ok) { fails++; printf("  FAIL: %s\n", what); } }

static void hex(const uint8_t *b, int n, char *out) { int i; for (i = 0; i < n; i++) sprintf(out + i * 3, "%02x ", b[i]); out[n * 3 - 1] = 0; }
static int eq(const uint8_t *b, int n, const char *want) { char h[200]; hex(b, n, h); if (strcmp(h, want)) printf("    got  %s\n    want %s\n", h, want); return strcmp(h, want) == 0; }

int main(void)
{
    PM_STATE s;
    uint8_t x[VP_X360_LEN], d[VP_DS4_LEN];
    char v[64];

    /* ---- Xbox 360 ---- */
    pm_neutral_state(&s);
    vp_encode_x360(&s, 1, x);
    expect(eq(x, 20, "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00"), "x360 neutral = 20 zero bytes (triggers released)");

    pm_neutral_state(&s);
    s.btn = (1u << PB_A) | (1u << PB_B) | (1u << PB_X) | (1u << PB_Y);
    vp_encode_x360(&s, 1, x);
    expect(x[0] == 0x00 && x[1] == 0xF0 && x[2] == 0 && x[3] == 0, "face buttons A B X Y = 0xF000 (u32 little-endian)");

    pm_neutral_state(&s);
    s.btn = (1u << PB_UP) | (1u << PB_START) | (1u << PB_BACK) | (1u << PB_LS) | (1u << PB_RS) | (1u << PB_LB) | (1u << PB_RB) | (1u << PB_GUIDE);
    vp_encode_x360(&s, 1, x);
    expect(x[0] == 0xF1 && x[1] == 0x07, "Up, Start, Back, L3, R3, LB, RB, Guide = 0x07F1");

    pm_neutral_state(&s);
    s.axis[PA_LT] = 1.0; s.axis[PA_RT] = 0.0;
    s.axis[PA_LX] = 1.0; s.axis[PA_LY] = -1.0; s.axis[PA_RX] = -1.0; s.axis[PA_RY] = 1.0;
    vp_encode_x360(&s, 1, x);
    expect(x[4] == 255 && (x[5] == 127 || x[5] == 128), "LT full (byte 4), RT half (byte 5); order is LT then RT");
    expect(x[6] == 0xFF && x[7] == 0x7F, "LX +1 -> 32767 LE");
    expect(x[8] == 0xFF && x[9] == 0x7F, "LY -1 (up) with InvertY -> +32767");
    expect(x[10] == 0x01 && x[11] == 0x80, "RX -1 -> -32767 (0x8001) LE");
    expect(x[12] == 0x01 && x[13] == 0x80, "RY +1 (down) with InvertY -> -32767");
    expect(x[14] == 0 && x[15] == 0 && x[16] == 0 && x[17] == 0 && x[18] == 0 && x[19] == 0, "6 reserved bytes stay zero");
    vp_encode_x360(&s, 0, x);
    expect(x[8] == 0x01 && x[9] == 0x80, "InvertY=0: LY -1 stays negative");
    expect(sizeof x == 20, "report is 20 bytes");

    /* ---- DualShock 4 ---- */
    pm_neutral_state(&s);
    vp_encode_ds4(&s, 0, d);
    expect(eq(d, 31, "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 e0"),
           "ds4 neutral: sticks 0, no buttons, accel Z = -8192 (flat), 31 bytes");

    pm_neutral_state(&s);
    s.btn = (1u << PB_X) | (1u << PB_A) | (1u << PB_B) | (1u << PB_Y);
    vp_encode_ds4(&s, 0, d);
    expect(d[4] == 0xF0 && d[5] == 0x00, "Square Cross Circle Triangle = 0x00F0");

    pm_neutral_state(&s);
    s.btn = (1u << PB_LB) | (1u << PB_RB) | (1u << PB_BACK) | (1u << PB_START) | (1u << PB_LS) | (1u << PB_RS) | (1u << PB_GUIDE) | (1u << PB_TOUCHPAD);
    vp_encode_ds4(&s, 0, d);
    expect(d[4] == 0x03 && d[5] == 0xF3, "L1 R1 Share Options L3 R3 + PS + touchpad click = 0xF303");

    pm_neutral_state(&s);
    s.btn = (1u << PB_UP) | (1u << PB_RIGHT);
    vp_encode_ds4(&s, 0, d);
    expect(d[6] == 0x09, "d-pad is a bitfield: Up|Right = 0x09 (not a hat index)");
    s.btn = (1u << PB_UP) | (1u << PB_DOWN) | (1u << PB_LEFT);
    vp_encode_ds4(&s, 0, d);
    expect(d[6] == 0x04, "opposite d-pad directions cancel (Left remains)");

    pm_neutral_state(&s);
    s.axis[PA_LT] = 1.0; s.axis[PA_RT] = -0.2;
    vp_encode_ds4(&s, 0, d);
    expect(d[7] == 255 && d[8] == 102, "L2/R2 analog bytes (LT full, RT -0.2 -> 102)");
    expect((d[4] == 0x00 && d[5] == 0x04), "L2 click set once LT >= half, R2 click not set");

    pm_neutral_state(&s);
    s.axis[PA_LX] = 1.0; s.axis[PA_LY] = -1.0; s.axis[PA_RX] = -1.0; s.axis[PA_RY] = 1.0;
    vp_encode_ds4(&s, 0, d);
    expect((int8_t)d[0] == 127 && (int8_t)d[1] == -127 && (int8_t)d[2] == -127 && (int8_t)d[3] == 127, "sticks as signed bytes, Y up = negative (no flip)");
    vp_encode_ds4(&s, 1, d);
    expect((int8_t)d[1] == 127 && (int8_t)d[3] == -127, "ds4InvertY=1 flips both Y axes");
    expect(d[9] == 0 && d[14] == 0 && d[13] == 0 && d[18] == 0, "touchpad fields inactive");
    expect((int16_t)(d[29] | (d[30] << 8)) == -8192, "accel Z -8192");

    /* ---- JSON scanner ---- */
    expect(vp_json_get("{\"busId\":3}", "busId", v, sizeof v) && !strcmp(v, "3"), "number field");
    expect(vp_json_get("{\"busId\": 12 }", "busId", v, sizeof v) && !strcmp(v, "12"), "number field with spaces");
    expect(vp_json_get("{\"busId\":1,\"devId\":\"7\",\"type\":\"xbox360\"}", "devId", v, sizeof v) && !strcmp(v, "7"), "quoted string field");
    expect(!vp_json_get("{\"busId\":1}", "devId", v, sizeof v), "missing field");
    expect(vp_json_get("{\"status\":409,\"title\":\"Conflict\",\"detail\":\"Bus ID already exists\"}", "detail", v, sizeof v) && !strcmp(v, "Bus ID already exists"), "error detail");

    printf("viiper_test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
