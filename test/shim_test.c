/* Runs the REAL PPT/morejoy.c on a non-Windows host against fake vJoy / ViGEm modules.
 * Covers: [Devices] parsing, open/close sequencing, vJoy + pad sinks, report encoding, de-duplication.
 * It cannot cover the Windows loader, the IAT patch or the real drivers (those need a Windows run).
 *   see test/run_tests.sh */
#include "../PPT/morejoy.c"
#include <stdarg.h>
#include <pthread.h>
#include <unistd.h>

size_t stub_wcslen(const WCHAR *s) { size_t n = 0; while (s[n]) n++; return n; }
int stub_wcsnicmp(const WCHAR *a, const WCHAR *b, size_t n) {
    for (; n; n--, a++, b++) { int x = *a, y = *b; if (x < 128) x = tolower(x); if (y < 128) y = tolower(y); if (x != y) return x - y; if (!x) return 0; }
    return 0; }
int stub_wtoi(const WCHAR *s) { int v = 0; while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0'); return v; }
void vjoy_resolve_stub(void) {}

static char ev[65536]; static int vigemAvail = 1, vjoyAvail = 1, connectFails = 0, addFails = 0;
static void EV(const char *f, ...) { va_list a; size_t n = strlen(ev); va_start(a, f); vsnprintf(ev + n, sizeof ev - n - 2, f, a); va_end(a); strcat(ev, "\n"); }

/* ---- fake ViGEmClient.dll ---- */
static int  F_vg_dummy;
static void *F_vigem_alloc(void) { EV("vigem_alloc"); return &F_vg_dummy; }
static void F_vigem_free(void *c) { (void)c; EV("vigem_free"); }
static ULONG F_vigem_connect(void *c) { (void)c; EV("vigem_connect"); return connectFails ? 0xE0000001u : 0x20000000u; }
static void F_vigem_disconnect(void *c) { (void)c; EV("vigem_disconnect"); }
static char tx, td;
static void *F_x360_alloc(void) { EV("x360_alloc"); return &tx; }
static void *F_ds4_alloc(void) { EV("ds4_alloc"); return &td; }
static void F_target_free(void *t) { (void)t; EV("target_free"); }
static ULONG F_target_add(void *c, void *t) { (void)c; (void)t; EV("target_add"); return addFails ? 0xE0000002u : 0x20000000u; }
static ULONG F_target_remove(void *c, void *t) { (void)c; (void)t; EV("target_remove"); return 0x20000000u; }
static ULONG F_x360_update(void *c, void *t, PM_XUSB r) { (void)c; (void)t;
    EV("X360 btn=%04x lt=%u rt=%u L=%d,%d R=%d,%d", r.wButtons, r.bLeftTrigger, r.bRightTrigger, r.sThumbLX, r.sThumbLY, r.sThumbRX, r.sThumbRY); return 0x20000000u; }
static ULONG F_ds4_update(void *c, void *t, PM_DS4 r) { (void)c; (void)t;
    EV("DS4 btn=%04x sp=%u tl=%u tr=%u L=%u,%u R=%u,%u", r.wButtons, r.bSpecial, r.bTriggerL, r.bTriggerR, r.bThumbLX, r.bThumbLY, r.bThumbRX, r.bThumbRY); return 0x20000000u; }

/* ---- fake vJoyInterface.dll ---- */
static BOOL V_en(void) { return 1; }
static int V_st(UINT i) { (void)i; return VJD_STAT_FREE; }
static BOOL V_acq(UINT i) { EV("vJoy Acquire %u", i); return 1; }
static VOID V_rel(UINT i) { EV("vJoy Relinquish %u", i); }
static BOOL V_reset(UINT i) { (void)i; return 1; }
static BOOL V_axis(LONG v, UINT i, UINT a) { EV("vJoy Axis id=%u 0x%x=%d", i, a, v); return 1; }
static BOOL V_btn(BOOL on, UINT i, UCHAR b) { EV("vJoy Btn id=%u %u=%d", i, b, on); return 1; }
static BOOL V_disc(int v, UINT i, UCHAR n) { (void)i; (void)n; EV("vJoy DiscPov %d", v); return 1; }
static BOOL V_cont(DWORD v, UINT i, UCHAR n) { (void)i; (void)n; EV("vJoy ContPov %u", v); return 1; }
static BOOL V_exist(UINT i, UINT a) { (void)i; (void)a; return 1; }
static BOOL V_max(UINT i, UINT a, LONG *m) { (void)i; (void)a; *m = 32767; return 1; }
static BOOL V_min(UINT i, UINT a, LONG *m) { (void)i; (void)a; *m = 0; return 1; }
static int V_nb(UINT i) { (void)i; return 32; }
static int V_ncont(UINT i) { (void)i; return 1; }
static int V_ndisc(UINT i) { (void)i; return 0; }

static int modV, modG;
void *fake_loadlib(const char *p) {
    if (strstr(p, "vJoyInterface")) { EV("LoadLibrary %s -> %s", p, vjoyAvail ? "ok" : "fail"); return vjoyAvail ? &modV : NULL; }
    if (strstr(p, "ViGEmClient"))   { EV("LoadLibrary %s -> %s", p, vigemAvail ? "ok" : "fail"); return vigemAvail ? &modG : NULL; }
    return NULL; }
void *fake_getproc(void *m, const char *n) {
    static const struct { const char *n; void *f; } vg_[] = {
        {"vigem_alloc", F_vigem_alloc}, {"vigem_free", F_vigem_free}, {"vigem_connect", F_vigem_connect}, {"vigem_disconnect", F_vigem_disconnect},
        {"vigem_target_x360_alloc", F_x360_alloc}, {"vigem_target_ds4_alloc", F_ds4_alloc}, {"vigem_target_free", F_target_free},
        {"vigem_target_add", F_target_add}, {"vigem_target_remove", F_target_remove},
        {"vigem_target_x360_update", F_x360_update}, {"vigem_target_ds4_update", F_ds4_update}, {0, 0} };
    static const struct { const char *n; void *f; } vj_[] = {
        {"vJoyEnabled", V_en}, {"GetVJDStatus", V_st}, {"AcquireVJD", V_acq}, {"RelinquishVJD", V_rel}, {"ResetVJD", V_reset},
        {"SetAxis", V_axis}, {"SetBtn", V_btn}, {"SetDiscPov", V_disc}, {"SetContPov", V_cont}, {"GetVJDAxisExist", V_exist},
        {"GetVJDAxisMax", V_max}, {"GetVJDAxisMin", V_min}, {"GetVJDButtonNumber", V_nb}, {"GetVJDContPovNumber", V_ncont},
        {"GetVJDDiscPovNumber", V_ndisc}, {0, 0} };
    int i; const void *t = (m == &modG) ? (const void *)vg_ : (const void *)vj_;
    const struct { const char *n; void *f; } *tab = t;
    for (i = 0; tab[i].n; i++) if (!strcmp(tab[i].n, n)) return tab[i].f;
    return NULL; }


/* ---- fake VIIPER server (real TCP on localhost, so the shim's real socket code is exercised) ---- */
static pthread_mutex_t svm = PTHREAD_MUTEX_INITIALIZER;
static char sv[65536];
static int srvAddErr = 0, srvDropAfter = 0, srvBusSeq = 0, srvDevType[64];   /* 1 = xbox360, 2 = dualshock4 */
#define SRV_PORT 38242
static void SV(const char *f, ...) { va_list a; size_t n; pthread_mutex_lock(&svm); n = strlen(sv);
    va_start(a, f); vsnprintf(sv + n, sizeof sv - n - 2, f, a); va_end(a); strcat(sv, "\n"); pthread_mutex_unlock(&svm); }
static void *srv_conn(void *arg)
{
    int c = (int)(intptr_t)arg, n = 0, b = 0, d = 0, rc;
    char req[512], rep[300], junk;
    while (n < 511) { char ch; if (recv(c, &ch, 1, 0) <= 0) break; if (!ch) break; req[n++] = ch; }
    req[n] = 0;
    if (sscanf(req, "bus/%d/%d%c", &b, &d, &junk) == 2) {                 /* device stream */
        int len = srvDevType[d & 63] == 2 ? 31 : 20, cnt = 0;
        uint8_t buf[64];
        SV("STREAM-OPEN bus=%d dev=%d", b, d);
        for (;;) {
            int got = 0, i; char hex[200];
            while (got < len) { int r = (int)recv(c, buf + got, len - got, 0); if (r <= 0) { SV("STREAM-CLOSED bus=%d dev=%d", b, d); close(c); return NULL; } got += r; }
            for (i = 0; i < len; i++) sprintf(hex + i * 3, "%02x ", buf[i]);
            hex[len * 3 - 1] = 0;
            SV("%s %s", len == 31 ? "DS4" : "X360", hex);
            if (srvDropAfter && ++cnt == srvDropAfter) { SV("STREAM-DROPPED"); close(c); return NULL; }
        }
    }
    SV("REQ %s", req);
    if (!strcmp(req, "ping")) strcpy(rep, "{\"server\":\"VIIPER\",\"version\":\"test\"}");
    else if (!strncmp(req, "bus/create", 10)) { int want = 0; sscanf(req, "bus/create %d", &want); sprintf(rep, "{\"busId\":%d}", want ? want : ++srvBusSeq); }
    else if (strstr(req, "/add ")) {
        sscanf(req, "bus/%d/add", &b);
        if (srvAddErr) strcpy(rep, "{\"status\":500,\"title\":\"Internal Server Error\",\"detail\":\"device add failure\"}");
        else { d = 1; srvDevType[d & 63] = strstr(req, "dualshock4") ? 2 : 1;
               sprintf(rep, "{\"busId\":%d,\"devId\":\"%d\",\"vid\":\"0x045e\",\"pid\":\"0x028e\",\"type\":\"x\"}", b, d); }
    }
    else if (strstr(req, "/remove")) strcpy(rep, "{\"ok\":1}");
    else strcpy(rep, "{\"status\":404,\"title\":\"Not Found\",\"detail\":\"unknown\"}");
    rc = (int)send(c, rep, (int)strlen(rep), 0); (void)rc;
    send(c, "\n", 1, 0);
    close(c);
    return NULL;
}
static void *srv_accept(void *arg)
{
    int ls = (int)(intptr_t)arg;
    for (;;) { int c = accept(ls, NULL, NULL); pthread_t t; if (c < 0) return NULL;
               pthread_create(&t, NULL, srv_conn, (void *)(intptr_t)c); pthread_detach(t); }
}
static void srv_start(void)
{
    struct sockaddr_in a; int ls = socket(AF_INET, SOCK_STREAM, 0), one = 1; pthread_t t;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons(SRV_PORT); a.sin_addr.s_addr = inet_addr("127.0.0.1");
    if (bind(ls, (struct sockaddr *)&a, sizeof a) != 0 || listen(ls, 8) != 0) { printf("fake server could not bind\n"); exit(2); }
    pthread_create(&t, NULL, srv_accept, (void *)(intptr_t)ls); pthread_detach(t);
}
static int shas(const char *s) { int r; pthread_mutex_lock(&svm); r = strstr(sv, s) != NULL; pthread_mutex_unlock(&svm); return r; }
static int scount(const char *s) { int n = 0; const char *p; pthread_mutex_lock(&svm); p = sv; while ((p = strstr(p, s))) { n++; p += strlen(s); } pthread_mutex_unlock(&svm); return n; }

static BOOL real_close_stub(HANDLE h) { (void)h; return 1; }

static int fails, checks;
static void expect(int ok, const char *what) { checks++; if (!ok) { fails++; printf("  FAIL: %s\n", what); } }
static int has(const char *s) { return strstr(ev, s) != NULL; }
static int count(const char *s) { int n = 0; const char *p = ev; while ((p = strstr(p, s))) { n++; p += strlen(s); } return n; }
/* position of the first occurrence, for ordering checks */
static long pos(const char *s) { const char *p = strstr(ev, s); return p ? (long)(p - ev) : -1; }

static HANDLE H;
static void frame(const LONG *a, const int *dig, int nd)
{
    PPJ_STATE s; DWORD ret = 0; int i;
    memset(&s, 0, sizeof s); s.sig = PPJ_SIG; s.nAnalog = 16; s.nDigital = 40;
    for (i = 0; i < 16; i++) s.analog[i] = 16384;
    s.analog[5] = 1; s.analog[6] = 1;
    for (i = 0; a && i < 16; i++) if (a[i]) s.analog[i] = a[i];
    for (i = 0; i < nd; i++) s.digital[dig[i]] = 1;
    hk_DeviceIoControl(H, PPJ_IOCTL, &s, 110, NULL, 0, &ret, NULL);
}
static void run_frames(void)
{
    LONG f1[16] = {0}; int d1[] = { 1, 33 }, d2[] = { 1, 2, 33, 34 };
    frame(NULL, NULL, 0);
    f1[1] = 32767; f1[2] = 1; f1[5] = 32767;
    frame(f1, d1, 2); frame(f1, d1, 2);       /* second is a duplicate */
    frame(NULL, NULL, 0);
    frame(NULL, d2, 4);
}

int main(int argc, char **argv)
{
    const char *ini = argv[1], *sc = argv[2]; int i;
    for (i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "novigem")) vigemAvail = 0;
        if (!strcmp(argv[i], "novjoy")) vjoyAvail = 0;
        if (!strcmp(argv[i], "connectfail")) connectFails = 1;
        if (!strcmp(argv[i], "addfail")) addFails = 1;
        if (!strcmp(argv[i], "srv")) srv_start();
        if (!strcmp(argv[i], "srv_adderr")) { srv_start(); srvAddErr = 1; }
        if (!strcmp(argv[i], "srv_drop")) { srv_start(); srvDropAfter = 2; }
    }
    strcpy(iniPath, ini); strcpy(logPath, "/tmp/claude-0/shim_test.log"); remove(logPath);
    strcpy(dllDir, "C:\\Glove\\");
    real_CloseHandle = real_close_stub;
    InitializeCriticalSection(&cs);

    H = hk_CreateFileW(L"\\\\.\\PPJoyIOCTL1", 0, 0, NULL, 0, 0, NULL);
    if (H != INVALID_HANDLE_VALUE) {
        run_frames();
        if (!strcmp(sc, "viiper_replug")) {                 /* server drops the stream; the shim must notice and re-plug */
            int k; int d2[] = { 1, 2, 33, 34 }, d3[] = { 3 };
            for (k = 0; k < 12; k++) { usleep(5000); frame(NULL, (k & 1) ? d2 : d3, (k & 1) ? 4 : 1); }
            for (k = 0; k < 260; k++) frame(NULL, d2, 4);
            usleep(150000);
            frame(NULL, d3, 1);
        }
        usleep(150000);                                     /* let the fake server's reader threads catch up */
        hk_CloseHandle(H);
        usleep(100000);
    }
    printf("---- scenario %s ----\n%s", sc, ev);
    if (strncmp(sc, "viiper", 6) == 0 ) { pthread_mutex_lock(&svm); printf("-- fake VIIPER server saw:\n%s", sv); pthread_mutex_unlock(&svm); }

    if (!strcmp(sc, "vjoy_only")) {                      /* regression: the confirmed-working path */
        expect(H != INVALID_HANDLE_VALUE, "device opens");
        expect(!has("ViGEmClient"), "ViGEmClient is never loaded for a vJoy-only config");
        expect(has("vJoy Acquire 1") && has("vJoy Relinquish 1"), "vJoy acquired and released");
        expect(has("vJoy Axis id=1 0x30=32767"), "LX full right -> X axis max");
        expect(has("vJoy Axis id=1 0x31=0"), "LY up -> Y axis min (not inverted for vJoy)");
        expect(has("vJoy Btn id=1 1=1"), "Digital1 -> button 1");
        expect(has("vJoy ContPov 0"), "hat up -> POV 0");
        expect(has("vJoy ContPov 4500"), "hat up+right -> POV 45");
        expect(count("vJoy Axis id=1 0x30=") == 3, "X written on change only (3 changes)");
    } else if (!strcmp(sc, "x360")) {
        expect(H != INVALID_HANDLE_VALUE, "device opens");
        expect(!has("vJoy Acquire"), "no vJoy touched");
        expect(!has("LoadLibrary vJoyInterface"), "vJoyInterface.dll not loaded for a pad-only config");
        expect(has("LoadLibrary C:\\Glove\\ViGEmClient.dll -> ok"), "ViGEmClient.dll loaded from the PPT.dll folder");
        expect(pos("vigem_alloc") < pos("vigem_connect") && pos("vigem_connect") < pos("x360_alloc") &&
               pos("x360_alloc") < pos("target_add") && pos("target_add") < pos("X360 "), "alloc, connect, target alloc, add, then reports");
        expect(has("X360 btn=0000 lt=0 rt=0 L=0,0 R=0,0"), "neutral report sent on plug-in");
        expect(has("X360 btn=1001 lt=0 rt=255 L=32767,32767 R=0,0"), "A + hat up, LX right, LY up (inverted to +), RT full");
        expect(has("X360 btn=3009 lt=0 rt=0 L=0,0 R=0,0"), "A + B + hat up + hat right");
        expect(count("X360 ") == 4, "exactly 4 reports: neutral, f1, f3, f4 (duplicate and unchanged frames skipped)");
        expect(pos("target_remove") > pos("X360 btn=3009") && has("target_free") && has("vigem_disconnect") && has("vigem_free"), "unplugged and disconnected on close");
    } else if (!strcmp(sc, "ds4")) {
        expect(H != INVALID_HANDLE_VALUE, "device opens");
        expect(has("ds4_alloc") && !has("x360_alloc"), "DS4 target");
        expect(has("DS4 btn=0008 sp=0 tl=0 tr=0 L=128,128 R=128,128"), "neutral report: sticks centred, d-pad released");
        expect(has("DS4 btn=0820 sp=0 tl=0 tr=255 L=255,0 R=128,128"), "Cross + R2 digital + d-pad N; LX right, LY up (no flip)");
        expect(has("DS4 btn=0061 sp=0 tl=0 tr=0 L=128,128 R=128,128"), "Cross + Circle + d-pad NE");
        expect(count("DS4 ") == 4, "4 reports");
    } else if (!strcmp(sc, "mirror")) {
        expect(H != INVALID_HANDLE_VALUE, "device opens");
        expect(has("vJoy Acquire 1") && has("x360_alloc"), "vJoy and the pad are both acquired");
        expect(has("vJoy Axis id=1 0x30=32767") && has("X360 btn=1001 lt=0 rt=255 L=32767,32767"), "both receive the same frame");
        expect(has("vJoy Relinquish 1") && has("target_remove"), "both released on close");
    } else if (!strcmp(sc, "novigem_fallback")) {        /* 1+x360 with no ViGEmClient.dll: vJoy must still work */
        expect(H != INVALID_HANDLE_VALUE, "device still opens through vJoy");
        expect(has("vJoy Axis id=1 0x30=32767") && !has("X360"), "vJoy output only");
    } else if (!strcmp(sc, "novigem")) {
        expect(H == INVALID_HANDLE_VALUE, "open fails cleanly when ViGEmClient.dll is missing");
    } else if (!strcmp(sc, "connectfail")) {
        expect(H == INVALID_HANDLE_VALUE, "open fails cleanly when ViGEmBus is not installed");
        expect(has("vigem_free") && !has("target_add"), "client freed, nothing plugged");
    } else if (!strcmp(sc, "addfail")) {
        expect(H == INVALID_HANDLE_VALUE, "open fails cleanly when plug-in fails");
        expect(has("target_free") && has("vigem_disconnect") && has("vigem_free"), "target and client released");
    } else if (!strcmp(sc, "viiper_x360")) {
        expect(H != INVALID_HANDLE_VALUE, "device opens through VIIPER");
        expect(!has("LoadLibrary"), "neither ViGEmClient.dll nor vJoyInterface.dll is loaded");
        expect(shas("REQ bus/create") && shas("REQ bus/1/add {\"type\":\"xbox360\"}"), "bus created, xbox360 device added");
        expect(shas("STREAM-OPEN bus=1 dev=1"), "device stream opened with the bus/dev handshake");
        expect(shas("X360 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00"), "neutral report (triggers at rest)");
        expect(shas("X360 01 10 00 00 00 ff ff 7f ff 7f 00 00 00 00 00 00 00 00 00 00"), "A + hat up, RT 255, LX +max, LY up -> +max (InvertY), 20-byte layout");
        expect(shas("X360 09 30 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00"), "A + B + hat up + right");
        expect(scount("X360 ") == 4, "exactly 4 reports (duplicates skipped)");
        expect(shas("REQ bus/1/remove 1") && shas("REQ bus/remove 1"), "device and its bus removed on close");
    } else if (!strcmp(sc, "viiper_ds4")) {
        expect(H != INVALID_HANDLE_VALUE, "device opens through VIIPER");
        expect(shas("REQ bus/1/add {\"type\":\"dualshock4\"}"), "dualshock4 device added");
        expect(shas("DS4 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 e0"), "neutral report layout");
        expect(shas("DS4 7f 81 00 00 20 08 01 00 ff 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 e0"),
               "sticks LX +127 LY up -127 (no flip), Cross + R2 click (0x0820), d-pad Up bit, L2 0 R2 255, flat accel, 31 bytes");
        expect(scount("DS4 ") == 4, "4 reports");
    } else if (!strcmp(sc, "viiper_noserver")) {
        expect(H == INVALID_HANDLE_VALUE, "open fails cleanly when no VIIPER server is listening");
        expect(!has("LoadLibrary"), "ViGEm is not tried as a fallback for an explicit viiper backend");
    } else if (!strcmp(sc, "viiper_adderr")) {
        expect(H == INVALID_HANDLE_VALUE, "open fails cleanly when the device add is rejected");
        expect(shas("REQ bus/remove 1"), "the bus created for it is cleaned up");
    } else if (!strcmp(sc, "viiper_mirror")) {
        expect(H != INVALID_HANDLE_VALUE, "device opens");
        expect(has("vJoy Acquire 1") && shas("STREAM-OPEN"), "vJoy and VIIPER both acquired");
        expect(has("vJoy Axis id=1 0x30=32767") && shas("X360 01 10 00 00 00 ff ff 7f ff 7f"), "both receive the frame");
        expect(!has("ViGEmClient"), "ViGEm not loaded");
    } else if (!strcmp(sc, "viiper_replug")) {
        expect(H != INVALID_HANDLE_VALUE, "device opens");
        expect(shas("STREAM-DROPPED"), "server dropped the stream");
        expect(scount("STREAM-OPEN") >= 2, "shim re-plugged a new device and re-opened the stream");
        expect(scount("REQ bus/create") >= 2, "second bus/create for the re-plug");
        expect(shas("X360 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00") && scount("X360 ") >= 4, "reports keep flowing");
    } else if (!strcmp(sc, "none")) {
        expect(H == INVALID_HANDLE_VALUE, "PPJoy1=none -> unavailable, like PPJoy not installed");
    }
    {   FILE *l = fopen(logPath, "r"); char b[512];
        printf("-- shim log:\n"); if (l) { while (fgets(b, sizeof b, l)) if (!strstr(b, "vJoy 1 axis") && !strstr(b, "-> axis usage")) printf("   %s", b); fclose(l); } }
    printf("%s: %d checks, %d failed\n", sc, checks, fails);
    return fails ? 1 : 0;
}
