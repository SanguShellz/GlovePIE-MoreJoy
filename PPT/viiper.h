// SPDX-License-Identifier: MIT
/*
 * viiper.h - minimal VIIPER (https://github.com/Alia5/VIIPER) client for morejoy.c
 *
 * VIIPER is a userspace virtual-USB server (USB/IP). Its TCP API (default 127.0.0.1:3242) is:
 *   - management requests: one short-lived connection per request, "path [payload]\0", reply is one JSON
 *     line, then the server closes the connection.  e.g.  bus/create\0   bus/1/add {"type":"xbox360"}\0
 *   - device stream: a long-lived connection that starts with "bus/<busId>/<devId>\0", after which fixed-size
 *     binary input reports are written and (optionally) feedback packets are read.
 * Only localhost is supported here (remote connections need VIIPER's password / ChaCha20 handshake).
 *
 * No JSON library: the few reply fields we need ("busId", "devId", "status", "detail") are scanned for.
 * Windows -> Winsock2.  Anything else -> BSD sockets (used by test/viiper_test.c and test/shim_test.c).
 *
 * Report layouts (little-endian), from the VIIPER device docs:
 *   xbox360    20 bytes: u32 buttons, u8 LT, u8 RT, s16 LX LY RX RY, 6 reserved.  Button bits = XUSB bits.
 *   dualshock4 31 bytes: s8 LX LY RX RY, u16 buttons, u8 dpad, u8 L2 R2, 2x(u16 x, u16 y, u8 active),
 *                        s16 gyro xyz, s16 accel xyz.
 */
#ifndef VIIPER_H
#define VIIPER_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "padmap.h"

#ifdef _WIN32
  #ifndef _WINSOCK_DEPRECATED_NO_WARNINGS
  #define _WINSOCK_DEPRECATED_NO_WARNINGS
  #endif
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #ifdef _MSC_VER
    #pragma comment(lib, "ws2_32.lib")
  #endif
  typedef SOCKET vp_sock;
  #define VP_BADSOCK INVALID_SOCKET
  #define vp_close_sock closesocket
  #define VP_SENDFLAGS 0
#else
  #include <sys/types.h>
  #include <sys/socket.h>
  #include <sys/ioctl.h>
  #include <sys/time.h>
  #include <netinet/in.h>
  #include <netinet/tcp.h>
  #include <arpa/inet.h>
  #include <unistd.h>
  typedef int vp_sock;
  #define VP_BADSOCK (-1)
  #define vp_close_sock close
  #ifdef MSG_NOSIGNAL
    #define VP_SENDFLAGS MSG_NOSIGNAL      /* a dead peer must give an error, not SIGPIPE */
  #else
    #define VP_SENDFLAGS 0
  #endif
#endif

#define VP_X360_LEN 20
#define VP_DS4_LEN  31

/* ---------- report encoding (pure, from the same PM_STATE the ViGEm path uses) ---------- */

/* ds4InvertY: VIIPER documents sticks as -128 min .. 127 max; a real DS4 reports 0 = up, i.e. -128 = up,
 * which already matches DirectInput (Y up = -1). Set ds4InvertY=1 if a Windows test shows the DS4 Y reversed. */
static void vp_encode_x360(const PM_STATE *s, int invertY, uint8_t out[VP_X360_LEN])
{
    PM_XUSB r;
    uint32_t b;
    pm_encode_x360(s, invertY, &r);            /* identical bit layout and scaling to XUSB_REPORT */
    b = r.wButtons;
    memset(out, 0, VP_X360_LEN);
    out[0] = (uint8_t)b; out[1] = (uint8_t)(b >> 8); out[2] = (uint8_t)(b >> 16); out[3] = (uint8_t)(b >> 24);
    out[4] = r.bLeftTrigger;
    out[5] = r.bRightTrigger;
    out[6]  = (uint8_t)r.sThumbLX; out[7]  = (uint8_t)((uint16_t)r.sThumbLX >> 8);
    out[8]  = (uint8_t)r.sThumbLY; out[9]  = (uint8_t)((uint16_t)r.sThumbLY >> 8);
    out[10] = (uint8_t)r.sThumbRX; out[11] = (uint8_t)((uint16_t)r.sThumbRX >> 8);
    out[12] = (uint8_t)r.sThumbRY; out[13] = (uint8_t)((uint16_t)r.sThumbRY >> 8);
}

static int8_t vp_s8(double unit)
{
    int v = pm_round(pm_clamp1(unit) * 127.0);
    return (int8_t)(v < -128 ? -128 : v > 127 ? 127 : v);
}

#define VP_ACCEL_FLAT_Z (-8192)    /* controller lying flat, gravity down (VIIPER's own power-on value) */

static void vp_encode_ds4(const PM_STATE *s, int invertY, uint8_t out[VP_DS4_LEN])
{
    uint32_t b = pm_cancel_opposites(s->btn);
    uint16_t w = 0;
    uint8_t dpad = 0, l2, r2;
    memset(out, 0, VP_DS4_LEN);
    if (b & (1u << PB_GUIDE))    w |= 0x0001;
    if (b & (1u << PB_TOUCHPAD)) w |= 0x0002;
    if (b & (1u << PB_X))     w |= 0x0010;       /* Square   */
    if (b & (1u << PB_A))     w |= 0x0020;       /* Cross    */
    if (b & (1u << PB_B))     w |= 0x0040;       /* Circle   */
    if (b & (1u << PB_Y))     w |= 0x0080;       /* Triangle */
    if (b & (1u << PB_LB))    w |= 0x0100;       /* L1 */
    if (b & (1u << PB_RB))    w |= 0x0200;       /* R1 */
    l2 = pm_u8(s->axis[PA_LT]);
    r2 = pm_u8(s->axis[PA_RT]);
    if (l2 >= PM_DS4_TRIGGER_DIGITAL) w |= 0x0400;   /* L2 */
    if (r2 >= PM_DS4_TRIGGER_DIGITAL) w |= 0x0800;   /* R2 */
    if (b & (1u << PB_BACK))  w |= 0x1000;       /* Share   */
    if (b & (1u << PB_START)) w |= 0x2000;       /* Options */
    if (b & (1u << PB_LS))    w |= 0x4000;       /* L3 */
    if (b & (1u << PB_RS))    w |= 0x8000;       /* R3 */
    if (b & (1u << PB_UP))    dpad |= 0x01;      /* VIIPER d-pad is a bitfield, not a hat index */
    if (b & (1u << PB_DOWN))  dpad |= 0x02;
    if (b & (1u << PB_LEFT))  dpad |= 0x04;
    if (b & (1u << PB_RIGHT)) dpad |= 0x08;
    out[0] = (uint8_t)vp_s8(s->axis[PA_LX]);
    out[1] = (uint8_t)vp_s8(invertY ? -s->axis[PA_LY] : s->axis[PA_LY]);
    out[2] = (uint8_t)vp_s8(s->axis[PA_RX]);
    out[3] = (uint8_t)vp_s8(invertY ? -s->axis[PA_RY] : s->axis[PA_RY]);
    out[4] = (uint8_t)w; out[5] = (uint8_t)(w >> 8);
    out[6] = dpad;
    out[7] = l2;
    out[8] = r2;
    /* touch1 (9..13), touch2 (14..18): inactive, zero.  gyro (19..24): zero.  accel (25..30): flat. */
    out[29] = (uint8_t)((uint16_t)VP_ACCEL_FLAT_Z);
    out[30] = (uint8_t)((uint16_t)VP_ACCEL_FLAT_Z >> 8);
}

/* ---------- tiny JSON field scanners ---------- */

/* find  "key"  then ':' and copy the value (number, or the contents of a quoted string) into out */
static int vp_json_get(const char *json, const char *key, char *out, size_t outsz)
{
    char pat[48];
    const char *p;
    size_t n = 0;
    if (strlen(key) > sizeof pat - 3) return 0;
    sprintf(pat, "\"%s\"", key);
    p = strstr(json, pat);
    if (!p) return 0;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t') p++;
    if (*p != ':') return 0;
    p++;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '"') {
        p++;
        while (*p && *p != '"' && n < outsz - 1) out[n++] = *p++;
    } else {
        while (*p && *p != ',' && *p != '}' && *p != ' ' && *p != '\r' && *p != '\n' && n < outsz - 1) out[n++] = *p++;
    }
    out[n] = 0;
    return n > 0;
}

/* ---------- sockets ---------- */

static int vp_net_started;
static void vp_net_init(void)
{
#ifdef _WIN32
    if (!vp_net_started) { WSADATA w; if (WSAStartup(MAKEWORD(2, 2), &w) == 0) vp_net_started = 1; }
#else
    vp_net_started = 1;
#endif
}

static void vp_set_timeouts(vp_sock s, int ms)
{
#ifdef _WIN32
    DWORD t = (DWORD)ms;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&t, sizeof t);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&t, sizeof t);
#else
    struct timeval t; t.tv_sec = ms / 1000; t.tv_usec = (ms % 1000) * 1000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof t);
#endif
}

static vp_sock vp_connect(const char *host, int port, int timeoutMs)
{
    struct sockaddr_in a;
    vp_sock s;
    int one = 1;
    vp_net_init();
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((unsigned short)port);
    a.sin_addr.s_addr = inet_addr(host);
    if (a.sin_addr.s_addr == INADDR_NONE) return VP_BADSOCK;     /* dotted IPv4 only (localhost) */
    s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == VP_BADSOCK) return VP_BADSOCK;
    vp_set_timeouts(s, timeoutMs);
    if (connect(s, (struct sockaddr *)&a, sizeof a) != 0) { vp_close_sock(s); return VP_BADSOCK; }
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof one);
    return s;
}

static int vp_send_all(vp_sock s, const void *buf, int len)
{
    const char *p = (const char *)buf;
    while (len > 0) {
        int n = (int)send(s, p, len, VP_SENDFLAGS);
        if (n <= 0) return 0;
        p += n; len -= n;
    }
    return 1;
}

/* One management request on its own connection. reply gets the JSON text (NUL-terminated).
 * Returns 1 on success (reply is not an error object), 0 on failure; errmsg describes the failure. */
static int vp_request(const char *host, int port, const char *req, char *reply, size_t replysz,
                      char *errmsg, size_t errsz)
{
    vp_sock s = vp_connect(host, port, 2000);
    size_t n = 0;
    char status[16];
    if (s == VP_BADSOCK) { snprintf(errmsg, errsz, "cannot connect to VIIPER server at %s:%d", host, port); return 0; }
    if (!vp_send_all(s, req, (int)strlen(req) + 1)) {          /* request text + terminating NUL */
        vp_close_sock(s); snprintf(errmsg, errsz, "send failed"); return 0; }
    for (;;) {                                                 /* reply ends when the server closes */
        int r = (int)recv(s, reply + n, (int)(replysz - 1 - n), 0);
        if (r <= 0) break;
        n += (size_t)r;
        if (n >= replysz - 1) break;
    }
    reply[n] = 0;
    vp_close_sock(s);
    if (vp_json_get(reply, "status", status, sizeof status) && atoi(status) >= 400) {
        char detail[160] = "";
        vp_json_get(reply, "detail", detail, sizeof detail);
        snprintf(errmsg, errsz, "VIIPER error %s: %s", status, detail);
        return 0;
    }
    return 1;
}

/* ---------- one virtual device ---------- */

typedef struct {
    vp_sock sock;        /* long-lived device stream */
    int     busId;
    int     devId;
    int     ownsBus;     /* we created the bus, so we remove it when the last device goes */
} VP_DEV;

/* Drop any feedback (rumble / LED) the server sent, so its buffer never fills. */
static void vp_drain(vp_sock s)
{
    char buf[256];
    for (;;) {
        int avail = 0;
#ifdef _WIN32
        u_long a = 0; if (ioctlsocket(s, FIONREAD, &a) != 0) return; avail = (int)a;
#else
        if (ioctl(s, FIONREAD, &avail) != 0) return;
#endif
        if (avail <= 0) return;
        if (recv(s, buf, avail > (int)sizeof buf ? (int)sizeof buf : avail, 0) <= 0) return;
    }
}

/* Create the bus (if bus == 0) and add a device of the given type ("xbox360" / "dualshock4"), then open its
 * stream.  The stream must be opened within VIIPER's connect timeout (5 s default), which this does at once. */
static int vp_plug(VP_DEV *d, const char *host, int port, int bus, const char *type, char *errmsg, size_t errsz)
{
    char req[160], rep[1024], v[32];
    memset(d, 0, sizeof *d);
    d->sock = VP_BADSOCK;
    if (bus > 0) {
        d->busId = bus;
        sprintf(req, "bus/create %d", bus);
        if (!vp_request(host, port, req, rep, sizeof rep, errmsg, errsz)) {
            if (!strstr(errmsg, "409")) return 0;      /* already exists: fine, we just use it */
            errmsg[0] = 0;
        }
    } else {
        if (!vp_request(host, port, "bus/create", rep, sizeof rep, errmsg, errsz)) return 0;
        if (!vp_json_get(rep, "busId", v, sizeof v)) { snprintf(errmsg, errsz, "no busId in reply: %.100s", rep); return 0; }
        d->busId = atoi(v);
        d->ownsBus = 1;
    }
    sprintf(req, "bus/%d/add {\"type\":\"%s\"}", d->busId, type);
    if (!vp_request(host, port, req, rep, sizeof rep, errmsg, errsz)) goto fail_bus;
    if (!vp_json_get(rep, "devId", v, sizeof v)) { snprintf(errmsg, errsz, "no devId in reply: %.100s", rep); goto fail_bus; }
    d->devId = atoi(v);
    d->sock = vp_connect(host, port, 2000);
    if (d->sock == VP_BADSOCK) { snprintf(errmsg, errsz, "cannot open the device stream"); goto fail_dev; }
    sprintf(req, "bus/%d/%d", d->busId, d->devId);
    if (!vp_send_all(d->sock, req, (int)strlen(req) + 1)) {
        snprintf(errmsg, errsz, "stream handshake failed");
        vp_close_sock(d->sock); d->sock = VP_BADSOCK; goto fail_dev; }
    return 1;
fail_dev:
    sprintf(req, "bus/%d/remove %d", d->busId, d->devId);
    vp_request(host, port, req, rep, sizeof rep, v, sizeof v);
fail_bus:
    if (d->ownsBus) { sprintf(req, "bus/remove %d", d->busId); vp_request(host, port, req, rep, sizeof rep, v, sizeof v); }
    return 0;
}

static int vp_send_report(VP_DEV *d, const uint8_t *rep, int len)
{
    if (d->sock == VP_BADSOCK) return 0;
    vp_drain(d->sock);
    return vp_send_all(d->sock, rep, len);
}

static void vp_unplug(VP_DEV *d, const char *host, int port)
{
    char req[64], rep[256], err[64];
    if (d->sock != VP_BADSOCK) { vp_close_sock(d->sock); d->sock = VP_BADSOCK; }
    if (d->devId > 0) { sprintf(req, "bus/%d/remove %d", d->busId, d->devId); vp_request(host, port, req, rep, sizeof rep, err, sizeof err); }
    if (d->ownsBus && d->busId > 0) { sprintf(req, "bus/remove %d", d->busId); vp_request(host, port, req, rep, sizeof rep, err, sizeof err); }
    d->devId = 0; d->busId = 0;
}

#endif /* VIIPER_H */
