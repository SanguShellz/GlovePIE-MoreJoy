// SPDX-License-Identifier: MIT
/*
 * morejoy.c - GlovePIE MoreJoy v1.1.0: PPJoy -> vJoy / ViGEm / VIIPER shim for GlovePIE 0.45 (PIEFree.exe, 32-bit)
 *
 * Built as a proxy for PPT.dll (a DLL GlovePIE imports at startup but that is
 * only needed for parallel-port trackers). When loaded it patches the import
 * table of the host exe so that:
 *
 *   CreateFileW("\\.\PPJoyIOCTL<n>")      -> acquires the configured output(s) (no PPJoy needed)
 *   DeviceIoControl(h, 0x220000, state)   -> forwards axes/buttons/POV to them
 *   CloseHandle(h)                        -> releases them
 *
 * Each PPJoy number can drive a vJoy device, a virtual Xbox 360 / DualShock 4 pad, or both at once
 * (see [Devices] in morejoy.ini). Pads go through ViGEmBus (ViGEmClient.dll, loaded dynamically)
 * or through a running VIIPER server (TCP, see viiper.h); [Pad] Backend= picks which.
 *
 * Everything else passes straight through. The three PPT_* exports GlovePIE
 * actually imports are forwarded to the original DLL, renamed PPT_orig.dll.
 *
 * PPJoy state buffer (110 bytes, packed), confirmed from PIEFree.exe code:
 *   DWORD sig = 'CATS' (0x53544143)
 *   BYTE  numAnalog = 16
 *   LONG  analog[16]       (PPJoy range 1..32767, center 16384)
 *   BYTE  numDigital = 40
 *   BYTE  digital[40]      (0 / non-zero)
 */
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#define MOREJOY_VERSION "1.1.0"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <wchar.h>
#include <math.h>
#include "padmap.h"
#include "viiper.h"

#define PPJ_IOCTL   0x220000
#define PPJ_SIG     0x53544143
#define PPJ_SIZE    110
#define PPJ_MAXDEV  16
#define MAXHANDLES  64

#pragma pack(push, 1)
typedef struct {
    DWORD sig;
    BYTE  nAnalog;
    LONG  analog[16];
    BYTE  nDigital;
    BYTE  digital[40];
} PPJ_STATE;
#pragma pack(pop)
_Static_assert(sizeof(PPJ_STATE) == PPJ_SIZE, "PPJoy state must be 110 bytes");

/* ---- vJoyInterface.dll (loaded dynamically, __cdecl) ---- */
typedef BOOL (__cdecl *fn_vJoyEnabled)(void);
typedef int  (__cdecl *fn_GetVJDStatus)(UINT);
typedef BOOL (__cdecl *fn_AcquireVJD)(UINT);
typedef VOID (__cdecl *fn_RelinquishVJD)(UINT);
typedef BOOL (__cdecl *fn_ResetVJD)(UINT);
typedef BOOL (__cdecl *fn_SetAxis)(LONG, UINT, UINT);
typedef BOOL (__cdecl *fn_SetBtn)(BOOL, UINT, UCHAR);
typedef BOOL (__cdecl *fn_SetDiscPov)(int, UINT, UCHAR);
typedef BOOL (__cdecl *fn_SetContPov)(DWORD, UINT, UCHAR);
typedef BOOL (__cdecl *fn_GetVJDAxisExist)(UINT, UINT);
typedef BOOL (__cdecl *fn_GetVJDAxisMax)(UINT, UINT, LONG *);
typedef BOOL (__cdecl *fn_GetVJDAxisMin)(UINT, UINT, LONG *);
typedef int  (__cdecl *fn_GetVJDButtonNumber)(UINT);
typedef int  (__cdecl *fn_GetVJDContPovNumber)(UINT);
typedef int  (__cdecl *fn_GetVJDDiscPovNumber)(UINT);

enum { VJD_STAT_OWN = 0, VJD_STAT_FREE = 1, VJD_STAT_BUSY = 2, VJD_STAT_MISS = 3 };

static struct {
    HMODULE h;
    fn_vJoyEnabled   vJoyEnabled;
    fn_GetVJDStatus  GetVJDStatus;
    fn_AcquireVJD    AcquireVJD;
    fn_RelinquishVJD RelinquishVJD;
    fn_ResetVJD      ResetVJD;
    fn_SetAxis       SetAxis;
    fn_SetBtn        SetBtn;
    fn_SetDiscPov    SetDiscPov;
    fn_SetContPov    SetContPov;
    fn_GetVJDAxisExist     GetVJDAxisExist;
    fn_GetVJDAxisMax       GetVJDAxisMax;
    fn_GetVJDAxisMin       GetVJDAxisMin;
    fn_GetVJDButtonNumber  GetVJDButtonNumber;
    fn_GetVJDContPovNumber GetVJDContPovNumber;
    fn_GetVJDDiscPovNumber GetVJDDiscPovNumber;
} vj;

/* ---- ViGEmClient.dll (loaded dynamically, __cdecl; the report structs are passed BY VALUE) ----
 * VIGEM_ERROR is a 32-bit enum: 0x20000000 = success, 0xE00000xx = failure. */
#define VG_OK 0x20000000UL
typedef void  *(__cdecl *fn_vigem_alloc)(void);
typedef void   (__cdecl *fn_vigem_free)(void *);
typedef ULONG  (__cdecl *fn_vigem_connect)(void *);
typedef void   (__cdecl *fn_vigem_disconnect)(void *);
typedef void  *(__cdecl *fn_vigem_target_alloc)(void);
typedef void   (__cdecl *fn_vigem_target_free)(void *);
typedef ULONG  (__cdecl *fn_vigem_target_add)(void *, void *);
typedef ULONG  (__cdecl *fn_vigem_target_remove)(void *, void *);
typedef ULONG  (__cdecl *fn_vigem_x360_update)(void *, void *, PM_XUSB);
typedef ULONG  (__cdecl *fn_vigem_ds4_update)(void *, void *, PM_DS4);

static struct {
    HMODULE h;
    int     tried;
    void   *client;                 /* PVIGEM_CLIENT, connected on first use */
    int     pads;                   /* targets currently plugged in */
    fn_vigem_alloc         alloc;
    fn_vigem_free          free_;
    fn_vigem_connect       connect;
    fn_vigem_disconnect    disconnect;
    fn_vigem_target_alloc  x360_alloc, ds4_alloc;
    fn_vigem_target_free   target_free;
    fn_vigem_target_add    target_add;
    fn_vigem_target_remove target_remove;
    fn_vigem_x360_update   x360_update;
    fn_vigem_ds4_update    ds4_update;
} vg;

/* vJoy axis usage codes (HID usages) */
#define AX_NONE  0
#define AX_X     0x30
#define AX_Y     0x31
#define AX_Z     0x32
#define AX_RX    0x33
#define AX_RY    0x34
#define AX_RZ    0x35
#define AX_SL0   0x36
#define AX_SL1   0x37
#define AX_WHEEL 0x38

/* pad backends ([Pad] Backend=) */
enum { BK_VIGEM = 0, BK_VIIPER = 1 };

/* ---- configuration ---- */
static struct {
    int  log;
    int  logRaw;                     /* also log every axis/button change (noisy) */
    int  vjoyId[PPJ_MAXDEV + 1];     /* PPJoy n -> vJoy id (0 = none) */
    int  padType[PPJ_MAXDEV + 1];    /* PPJoy n -> PAD_OFF / PAD_X360 / PAD_DS4 (ViGEmBus) */
    int  padAxis[16];                /* PPJoy analog i -> PA_* pad axis (PA_NONE = unused) */
    int  padBtn[40];                 /* PPJoy digital i -> PB_* pad button (PB_NONE = unused) */
    int  padInvertY;                 /* flip Y of both sticks on an Xbox 360 pad (DirectInput -> XInput) */
    int  padHat;                     /* PovBase digitals also drive the pad d-pad */
    char vigemDllPath[MAX_PATH];
    int  padBackend;                 /* BK_VIGEM / BK_VIIPER (explicit choice, never switched at run time) */
    char viiperHost[64];
    int  viiperPort;
    int  viiperBus;                  /* 0 = create (and later remove) one bus per pad */
    int  ds4InvertY;                 /* VIIPER DualShock 4 only, default 0 */
    int  axis[16];                   /* PPJoy analog i -> vJoy axis usage   */
    int    axXform[16];              /* 1 if any of the options below differ from default */
    int    axInv[16];                /* invert                               */
    double axScale[16];              /* gain, 1.0 = unchanged                */
    double axDead[16];               /* centre deadzone, 0..0.95 of full range */
    double axOff[16];                /* centre offset, -1..1 of full range   */
    int  firstDigital;               /* which PPJoy digital is vJoy button 1 (0 or 1) */
    int  povBase;                    /* first digital of 4-button POV, -1 = off */
    int  povContinuous;
    char vjoyDllPath[MAX_PATH];
} cfg;

static CRITICAL_SECTION cs;
static char  iniPath[MAX_PATH];
static char  logPath[MAX_PATH];
static char  dllDir[MAX_PATH];   /* folder PPT.dll was loaded from, with trailing backslash */
static int   initialized;
static char  aliasResult[160];   /* outcome of PatchScriptAlias(), logged at first use */
static char  readAliasResult[200]; /* outcome of PatchReadAlias(), logged at first use */

static char logUsed[MAX_PATH];   /* the log file that actually opened (beside the DLL, else %TEMP%) */

static FILE *OpenLog(void)
{
    FILE *f = fopen(logPath, "a");
    if (!f) {                               /* e.g. GlovePIE is in Program Files and cannot write there */
        char tmp[MAX_PATH];
        DWORD n = GetTempPathA(MAX_PATH, tmp);
        if (n && n < MAX_PATH - 20) {
            strcat(tmp, "morejoy.log");
            f = fopen(tmp, "a");
            if (f) { if (strcmp(logUsed, tmp)) { strcpy(logUsed, tmp);
                     fprintf(f, "NOTE: could not write %s; logging to %s instead\n", logPath, tmp); } return f; }
        }
        return NULL;
    }
    strcpy(logUsed, logPath);
    return f;
}

static void LogF(const char *fmt, ...)
{
    FILE *f; va_list ap;
    if (!cfg.log) return;
    f = OpenLog();
    if (!f) return;
    va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fputc('\n', f); fclose(f);
}

/* Written from DllMain, before any device is opened, so a log exists as soon as GlovePIE starts
 * (device-related lines only appear once a script touches ppjoy). */
static void LogLoaded(void)
{
    FILE *f;
    char exe[MAX_PATH];
    if (!GetPrivateProfileIntA("General", "Log", 0, iniPath)) return;
    f = OpenLog();
    if (!f) return;
    GetModuleFileNameA(NULL, exe, MAX_PATH);
    fprintf(f, "---- GlovePIE MoreJoy v" MOREJOY_VERSION " (PPT.dll proxy) loaded ----\nbuild: v" MOREJOY_VERSION ", " __DATE__ " " __TIME__ "\nhost: %s\nini: %s\nlog: %s\n", exe, iniPath, logUsed);
    fclose(f);
}

/* ---- device / handle tables ---- */
typedef struct {
    int       valid, vid, refs, first;
    PPJ_STATE prev;
    void     *pad;               /* ViGEm target (NULL = no pad output on this device) */
    int       padKind;           /* PAD_X360 / PAD_DS4 while pad != NULL */
    int       padVia;            /* BK_VIGEM or BK_VIIPER while pad != NULL */
    VP_DEV    vp;                /* VIIPER device (pad == &vp when padVia == BK_VIIPER) */
    uint8_t   lastVP[VP_DS4_LEN];
    int       vpLen;
    int       vpDown, vpWait;    /* stream lost: pushes to skip before the next re-plug attempt */
    int       padSent;           /* a report has been sent (last* are valid) */
    long      padErr;            /* failed updates logged so far */
    PM_XUSB   lastX;
    PM_DS4    lastD;
    int       nCont, nDisc;      /* POV hats configured on the vJoy device */
    long      ioctls;            /* DeviceIoControl calls seen */
    int       aok[9];            /* axis exists on the vJoy device (index = usage - 0x30) */
    LONG      amin[9], amax[9];  /* axis range reported by vJoy */
} DEV;
typedef struct { HANDLE h; int dev; } HENT;

static DEV  devs[PPJ_MAXDEV + 1];
static HENT hents[MAXHANDLES];

static int FindHandle(HANDLE h)
{
    int i;
    for (i = 0; i < MAXHANDLES; i++)
        if (hents[i].h == h && h) return i;
    return -1;
}

/* ---- real function pointers ---- */
typedef HANDLE (WINAPI *PFN_CreateFileW)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef BOOL   (WINAPI *PFN_DeviceIoControl)(HANDLE, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
typedef BOOL   (WINAPI *PFN_CloseHandle)(HANDLE);
static PFN_CreateFileW     real_CreateFileW;
static PFN_DeviceIoControl real_DeviceIoControl;
static PFN_CloseHandle     real_CloseHandle;

/* ---- init (lazy; never from DllMain because of the loader lock) ---- */
static int ParseAxis(const char *s)
{
    if (!_stricmp(s, "X"))     return AX_X;
    if (!_stricmp(s, "Y"))     return AX_Y;
    if (!_stricmp(s, "Z"))     return AX_Z;
    if (!_stricmp(s, "RX"))    return AX_RX;
    if (!_stricmp(s, "RY"))    return AX_RY;
    if (!_stricmp(s, "RZ"))    return AX_RZ;
    if (!_stricmp(s, "SL0") || !_stricmp(s, "SLIDER") || !_stricmp(s, "SLIDER1")) return AX_SL0;
    if (!_stricmp(s, "SL1") || !_stricmp(s, "DIAL")   || !_stricmp(s, "SLIDER2")) return AX_SL1;
    if (!_stricmp(s, "WHEEL")) return AX_WHEEL;
    return AX_NONE;
}

static void LoadConfig(void)
{
    static const int defAxis[16] = { AX_X, AX_Y, AX_Z, AX_RX, AX_RY, AX_RZ, AX_SL0, AX_SL1,
                                     0, 0, 0, 0, 0, 0, 0, 0 };
    char key[32], val[64];
    int i;

    cfg.log = GetPrivateProfileIntA("General", "Log", 0, iniPath);
    cfg.logRaw = GetPrivateProfileIntA("General", "LogRaw", 0, iniPath);
    GetPrivateProfileStringA("General", "vJoyDll", "", cfg.vjoyDllPath, MAX_PATH, iniPath);
    GetPrivateProfileStringA("ViGEm", "Dll", "", cfg.vigemDllPath, MAX_PATH, iniPath);
    {
        char b[32];
        GetPrivateProfileStringA("Pad", "Backend", "vigem", b, sizeof b, iniPath);
        if (!_stricmp(b, "viiper")) cfg.padBackend = BK_VIIPER;
        else { cfg.padBackend = BK_VIGEM;
               if (_stricmp(b, "vigem")) LogF("[Pad] Backend=%s: unknown (use vigem or viiper), using vigem", b); }
        GetPrivateProfileStringA("VIIPER", "Host", "127.0.0.1", cfg.viiperHost, sizeof cfg.viiperHost, iniPath);
        cfg.viiperPort = GetPrivateProfileIntA("VIIPER", "Port", 3242, iniPath);
        cfg.viiperBus = GetPrivateProfileIntA("VIIPER", "Bus", 0, iniPath);
        cfg.ds4InvertY = GetPrivateProfileIntA("VIIPER", "DS4InvertY", 0, iniPath) != 0;
    }
    for (i = 1; i <= PPJ_MAXDEV; i++) {
        char dflt[16], dev[96];
        sprintf(key, "PPJoy%d", i);
        sprintf(dflt, "%d", i);                       /* unlisted PPJoyN -> vJoy device N, as before */
        GetPrivateProfileStringA("Devices", key, dflt, dev, sizeof dev, iniPath);
        if (!pm_parse_device(dev, &cfg.vjoyId[i], &cfg.padType[i]))
            LogF("[Devices] %s=%s: unrecognised word ignored (use a vJoy number, x360, ds4 or none)", key, dev);
    }
    /* ViGEm pad mapping. Axes: GlovePIE AnalogN -> LX LY RX RY LT RT.  Buttons: GlovePIE DigitalN -> pad button
     * (DigitalN is the same N the script writes; FirstDigital does not apply here). Defaults = xbox_full.PIE layout. */
    {
        static const int defPA[16] = { PA_NONE, PA_LX, PA_LY, PA_RX, PA_RY, PA_RT, PA_LT, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        static const int defPB[15] = { PB_NONE, PB_A, PB_B, PB_X, PB_Y, PB_LB, PB_RB, PB_BACK, PB_START, PB_LS, PB_RS,
                                       PB_UP, PB_RIGHT, PB_DOWN, PB_LEFT };
        for (i = 0; i < 16; i++) {
            int known = 1;
            sprintf(key, "Analog%d", i);
            GetPrivateProfileStringA("PadAxes", key, "?", val, sizeof val, iniPath);
            if (val[0] == '?') cfg.padAxis[i] = defPA[i];
            else { cfg.padAxis[i] = pm_parse_axis(val, &known);
                   if (!known) LogF("[PadAxes] %s=%s: unknown pad axis (use LX LY RX RY LT RT none)", key, val); }
        }
        for (i = 0; i < 40; i++) {
            int known = 1;
            sprintf(key, "Digital%d", i);
            GetPrivateProfileStringA("PadButtons", key, "?", val, sizeof val, iniPath);
            if (val[0] == '?') cfg.padBtn[i] = i < 15 ? defPB[i] : PB_NONE;
            else { cfg.padBtn[i] = pm_parse_button(val, &known);
                   if (!known) LogF("[PadButtons] %s=%s: unknown pad button ignored", key, val); }
        }
        cfg.padInvertY = GetPrivateProfileIntA("ViGEm", "InvertY", 1, iniPath) != 0;
        cfg.padHat     = GetPrivateProfileIntA("ViGEm", "Hat", 1, iniPath) != 0;
    }
    for (i = 0; i < 16; i++) {
        sprintf(key, "Analog%d", i);
        sprintf(val, "%s", "");
        GetPrivateProfileStringA("Axes", key, "?", val, sizeof val, iniPath);
        cfg.axis[i] = (val[0] == '?') ? defAxis[i] : ParseAxis(val);

        cfg.axInv[i]   = GetPrivateProfileIntA("AxisOptions", (sprintf(key, "Analog%dInvert", i), key), 0, iniPath) != 0;
        GetPrivateProfileStringA("AxisOptions", (sprintf(key, "Analog%dScale", i), key), "1", val, sizeof val, iniPath);
        cfg.axScale[i] = atof(val);  if (cfg.axScale[i] <= 0.0) cfg.axScale[i] = 1.0;
        GetPrivateProfileStringA("AxisOptions", (sprintf(key, "Analog%dDeadzone", i), key), "0", val, sizeof val, iniPath);
        cfg.axDead[i]  = atof(val);  if (cfg.axDead[i] < 0.0) cfg.axDead[i] = 0.0; if (cfg.axDead[i] > 0.95) cfg.axDead[i] = 0.95;
        GetPrivateProfileStringA("AxisOptions", (sprintf(key, "Analog%dOffset", i), key), "0", val, sizeof val, iniPath);
        cfg.axOff[i]   = atof(val);  if (cfg.axOff[i] < -1.0) cfg.axOff[i] = -1.0; if (cfg.axOff[i] > 1.0) cfg.axOff[i] = 1.0;
        cfg.axXform[i] = cfg.axInv[i] || cfg.axScale[i] != 1.0 || cfg.axDead[i] > 0.0 || cfg.axOff[i] != 0.0;
    }
    cfg.firstDigital = GetPrivateProfileIntA("Buttons", "FirstDigital", 0, iniPath);
    if (cfg.firstDigital < 0) cfg.firstDigital = 0;
    if (cfg.firstDigital > 39) cfg.firstDigital = 39;
    cfg.povBase = GetPrivateProfileIntA("Buttons", "PovBase", -1, iniPath);
    GetPrivateProfileStringA("Buttons", "PovMode", "cont", val, sizeof val, iniPath);
    cfg.povContinuous = _stricmp(val, "disc") != 0;
}

static HMODULE TryLoad(const char *path)
{
    return LoadLibraryExA(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
}

static int LoadVJoy(void)
{
    char p[MAX_PATH], env[MAX_PATH];
    static const char *sub[] = { "\\vJoy\\x86\\vJoyInterface.dll", "\\vJoy\\vJoyInterface.dll",
                                 "\\vJoy\\x64\\vJoyInterface.dll", NULL };
    static const char *envs[] = { "ProgramW6432", "ProgramFiles", "ProgramFiles(x86)", NULL };
    int i, j;

    if (vj.h) return 1;
    if (cfg.vjoyDllPath[0]) vj.h = TryLoad(cfg.vjoyDllPath);
    if (!vj.h) vj.h = TryLoad("vJoyInterface.dll");
    for (i = 0; !vj.h && envs[i]; i++) {
        if (!GetEnvironmentVariableA(envs[i], env, sizeof env)) continue;
        for (j = 0; !vj.h && sub[j]; j++) {
            sprintf(p, "%s%s", env, sub[j]);
            vj.h = TryLoad(p);
        }
    }
    if (!vj.h) { LogF("vJoyInterface.dll not found"); return 0; }

#define LOADFN(name) vj.name = (fn_##name)GetProcAddress(vj.h, #name)
    LOADFN(vJoyEnabled); LOADFN(GetVJDStatus); LOADFN(AcquireVJD); LOADFN(RelinquishVJD);
    LOADFN(ResetVJD);    LOADFN(SetAxis);      LOADFN(SetBtn);
    LOADFN(SetDiscPov);  LOADFN(SetContPov);
    LOADFN(GetVJDAxisExist); LOADFN(GetVJDAxisMax); LOADFN(GetVJDAxisMin);
    LOADFN(GetVJDButtonNumber); LOADFN(GetVJDContPovNumber); LOADFN(GetVJDDiscPovNumber);
#undef LOADFN
    if (!vj.vJoyEnabled || !vj.AcquireVJD || !vj.RelinquishVJD || !vj.SetAxis || !vj.SetBtn) {
        LogF("vJoyInterface.dll is missing required exports");
        FreeLibrary(vj.h); vj.h = NULL; return 0;
    }
    return 1;
}

static const char *VgErr(ULONG e)
{
    switch (e) {
    case 0x20000000UL: return "success";
    case 0xE0000001UL: return "ViGEmBus driver not found (not installed, or not running)";
    case 0xE0000002UL: return "no free slot on the bus";
    case 0xE0000003UL: return "invalid target";
    case 0xE0000005UL: return "already connected";
    case 0xE0000007UL: return "target not plugged in";
    case 0xE0000008UL: return "ViGEmBus driver / ViGEmClient.dll version mismatch";
    case 0xE0000009UL: return "cannot open the bus device (access denied?)";
    case 0xE0000013UL: return "invalid bus handle";
    case 0xE0000015UL: return "invalid parameter";
    case 0xE0000016UL: return "not supported";
    case 0xE0000017UL: return "Windows API error";
    case 0xE0000018UL: return "timed out";
    default:           return "unknown error";
    }
}

/* Loaded on demand, the first time a PPJoy number configured for x360 / ds4 is opened. */
static int LoadViGEm(void)
{
    char p[MAX_PATH];
    if (vg.h) return 1;
    if (vg.tried) return 0;
    vg.tried = 1;
    if (cfg.vigemDllPath[0]) vg.h = TryLoad(cfg.vigemDllPath);
    if (!vg.h) { sprintf(p, "%sViGEmClient.dll", dllDir); vg.h = TryLoad(p); }
    if (!vg.h) vg.h = TryLoad("ViGEmClient.dll");
    if (!vg.h) {
        LogF("ViGEmClient.dll (32-bit) not found: put it next to PPT.dll, or set Dll= in [ViGEm]");
        return 0;
    }
#define LOADVG(field, name) vg.field = (void *)GetProcAddress(vg.h, name)
    LOADVG(alloc, "vigem_alloc");            LOADVG(free_, "vigem_free");
    LOADVG(connect, "vigem_connect");        LOADVG(disconnect, "vigem_disconnect");
    LOADVG(x360_alloc, "vigem_target_x360_alloc"); LOADVG(ds4_alloc, "vigem_target_ds4_alloc");
    LOADVG(target_free, "vigem_target_free");
    LOADVG(target_add, "vigem_target_add");  LOADVG(target_remove, "vigem_target_remove");
    LOADVG(x360_update, "vigem_target_x360_update"); LOADVG(ds4_update, "vigem_target_ds4_update");
#undef LOADVG
    if (!vg.alloc || !vg.free_ || !vg.connect || !vg.disconnect || !vg.x360_alloc || !vg.ds4_alloc ||
        !vg.target_free || !vg.target_add || !vg.target_remove || !vg.x360_update || !vg.ds4_update) {
        LogF("ViGEmClient.dll is missing required exports (wrong file? it must be the 32-bit ViGEmClient.dll)");
        FreeLibrary(vg.h); vg.h = NULL; return 0;
    }
    LogF("ViGEmClient.dll loaded");
    return 1;
}

static void EnsureInit(void)
{
    if (initialized) return;
    initialized = 1;
    LoadConfig();
    LogF("---- MoreJoy shim started ----");
    LogF("config: %s", iniPath);
    LogF("%s", aliasResult[0] ? aliasResult : "script alias: not attempted");
    LogF("%s", readAliasResult[0] ? readAliasResult : "read alias: not attempted");
    {
        int i;
        for (i = 0; i < 16; i++)
            if (cfg.axis[i]) {
                LogF("  Analog%d -> axis usage 0x%x", i, cfg.axis[i]);
                if (cfg.axXform[i])
                    LogF("    options: invert=%d scale=%g deadzone=%g offset=%g", cfg.axInv[i], cfg.axScale[i],
                         cfg.axDead[i], cfg.axOff[i]);
            }
        LogF("  FirstDigital=%d PovBase=%d PovMode=%s", cfg.firstDigital, cfg.povBase,
             cfg.povContinuous ? "cont" : "disc");
        for (i = 1; i <= PPJ_MAXDEV; i++)
            if (cfg.padType[i]) {
                int k;
                if (cfg.vjoyId[i])
                    LogF("  PPJoy%d -> %s pad + vJoy %d", i, cfg.padType[i] == PAD_DS4 ? "DualShock 4" : "Xbox 360", cfg.vjoyId[i]);
                else
                    LogF("  PPJoy%d -> %s pad", i, cfg.padType[i] == PAD_DS4 ? "DualShock 4" : "Xbox 360");
                static const char *an[PA_COUNT] = { "none", "LX", "LY", "RX", "RY", "LT", "RT" };
                static const char *bn[PB_COUNT] = { "A", "B", "X", "Y", "LB", "RB", "Back", "Start", "LS", "RS", "Guide",
                                                    "Up", "Down", "Left", "Right", "Touchpad" };
                for (k = 0; k < 16; k++) if (cfg.padAxis[k]) LogF("    pad: Analog%d -> %s", k, an[cfg.padAxis[k]]);
                for (k = 0; k < 40; k++) if (cfg.padBtn[k] >= 0) LogF("    pad: Digital%d -> %s", k, bn[cfg.padBtn[k]]);
                LogF("    pad: InvertY=%d Hat=%d  backend=%s", cfg.padInvertY, cfg.padHat,
                     cfg.padBackend == BK_VIIPER ? "VIIPER" : "ViGEm");
                if (cfg.padBackend != BK_VIGEM)
                    LogF("    VIIPER server %s:%d  bus=%s  ds4InvertY=%d", cfg.viiperHost, cfg.viiperPort,
                         cfg.viiperBus > 0 ? "fixed" : "auto", cfg.ds4InvertY);
                break;      /* the mapping is shared by all pads, list it once */
            }
    }
    /* vJoyInterface.dll / ViGEmClient.dll are loaded when a device that needs them is first opened. */
}

/* ---- PPJoy path parsing ---- */
static int ParsePPJPath(LPCWSTR name, int *n)
{
    static const WCHAR pfx[] = L"\\\\.\\PPJoyIOCTL";
    size_t len = wcslen(pfx);
    int v;
    if (!name || _wcsnicmp(name, pfx, len) != 0) return 0;
    v = _wtoi(name + len);
    if (v < 1 || v > PPJ_MAXDEV) return 0;
    *n = v;
    return 1;
}

static void QueryDevice(int n)
{
    DEV *d = &devs[n];
    UINT id = (UINT)d->vid;
    int u;
    static const char *nm[9] = { "X", "Y", "Z", "RX", "RY", "RZ", "SL0", "SL1", "WHEEL" };
    for (u = 0; u < 9; u++) {
        d->aok[u] = 1; d->amin[u] = 0; d->amax[u] = 32767;
        if (vj.GetVJDAxisExist) d->aok[u] = vj.GetVJDAxisExist(id, (UINT)(0x30 + u)) ? 1 : 0;
        if (d->aok[u]) {
            LONG lo = 0, hi = 32767;
            if (vj.GetVJDAxisMin && vj.GetVJDAxisMin(id, (UINT)(0x30 + u), &lo)) d->amin[u] = lo;
            if (vj.GetVJDAxisMax && vj.GetVJDAxisMax(id, (UINT)(0x30 + u), &hi)) d->amax[u] = hi;
            if (d->amax[u] <= d->amin[u]) { d->amin[u] = 0; d->amax[u] = 32767; }
        }
        LogF("  vJoy %d axis %-5s exists=%d range=%ld..%ld", d->vid, nm[u], d->aok[u],
             (long)d->amin[u], (long)d->amax[u]);
    }
    d->nCont = vj.GetVJDContPovNumber ? vj.GetVJDContPovNumber(id) : 0;
    d->nDisc = vj.GetVJDDiscPovNumber ? vj.GetVJDDiscPovNumber(id) : 0;
    LogF("  vJoy %d: buttons=%d contPOV=%d discPOV=%d", d->vid,
         vj.GetVJDButtonNumber ? vj.GetVJDButtonNumber(id) : -1,
         vj.GetVJDContPovNumber ? vj.GetVJDContPovNumber(id) : -1,
         vj.GetVJDDiscPovNumber ? vj.GetVJDDiscPovNumber(id) : -1);
}

/* ---- hooks ---- */
/* ---- vJoy sink ---- */
static int AcquireVJoySink(int n)
{
    int vid = cfg.vjoyId[n], st;
    static int tried;
    if (vid <= 0) return 0;
    if (!tried) { tried = 1; LoadVJoy(); LogF("vJoyInterface.dll %s", vj.h ? "loaded" : "NOT loaded"); }
    if (!vj.h || !vj.vJoyEnabled()) { LogF("PPJoy%d: vJoy unavailable", n); return 0; }
    st = vj.GetVJDStatus ? vj.GetVJDStatus((UINT)vid) : VJD_STAT_FREE;
    if (st != VJD_STAT_FREE && st != VJD_STAT_OWN) {
        LogF("PPJoy%d: vJoy device %d not free (status %d)", n, vid, st);
        return 0;
    }
    if (!vj.AcquireVJD((UINT)vid)) { LogF("PPJoy%d: AcquireVJD(%d) failed", n, vid); return 0; }
    if (vj.ResetVJD) vj.ResetVJD((UINT)vid);
    devs[n].vid = vid;
    LogF("PPJoy%d -> vJoy %d acquired", n, vid);
    QueryDevice(n);
    return 1;
}

/* ---- VIIPER sink ---- */
static int signedMode, logCount, logRaw, logPov;   /* logRaw = lines written (cfg.logRaw = enabled) */
static void PushViiper(int n, const PM_STATE *ps);
static void PadSendNeutral(int n);

static int VpPlug(int n, char *err, size_t errsz)
{
    DEV *d = &devs[n];
    return vp_plug(&d->vp, cfg.viiperHost, cfg.viiperPort, cfg.viiperBus,
                   cfg.padType[n] == PAD_DS4 ? "dualshock4" : "xbox360", err, errsz);
}

static int AcquireViiperSink(int n)
{
    DEV *d = &devs[n];
    char err[200];
    const char *nm = cfg.padType[n] == PAD_DS4 ? "DualShock 4" : "Xbox 360";
    if (strcmp(cfg.viiperHost, "127.0.0.1") != 0)
        LogF("VIIPER host %s: only localhost is supported (no authentication); expect a refusal from remote servers", cfg.viiperHost);
    if (!VpPlug(n, err, sizeof err)) {
        LogF("PPJoy%d: VIIPER: %s (is the VIIPER server running, and is usbip-win2 installed?)", n, err);
        return 0;
    }
    d->pad = &d->vp; d->padVia = BK_VIIPER; d->padKind = cfg.padType[n]; d->padSent = 0; d->padErr = 0;
    d->vpDown = 0; d->vpWait = 0; d->vpLen = 0;
    LogF("PPJoy%d -> virtual %s pad plugged in (VIIPER bus %d, device %d)", n, nm, d->vp.busId, d->vp.devId);
    PadSendNeutral(n);
    return 1;
}

static void ReleaseViiperSink(int n)
{
    DEV *d = &devs[n];
    vp_unplug(&d->vp, cfg.viiperHost, cfg.viiperPort);
    d->pad = NULL; d->padSent = 0;
    LogF("PPJoy%d: virtual pad unplugged (VIIPER)", n);
}

static void PushViiper(int n, const PM_STATE *ps)
{
    DEV *d = &devs[n];
    uint8_t buf[VP_DS4_LEN];
    int len;

    if (d->vpDown) {                                  /* the stream broke: try to plug a fresh device now and then */
        char err[200];
        if (--d->vpWait > 0) return;
        vp_unplug(&d->vp, cfg.viiperHost, cfg.viiperPort);
        if (!VpPlug(n, err, sizeof err)) { d->vpWait = 200; if (d->padErr < 20) { d->padErr++; LogF("PPJoy%d: VIIPER re-plug failed: %s", n, err); } return; }
        LogF("PPJoy%d: VIIPER pad re-plugged (bus %d, device %d)", n, d->vp.busId, d->vp.devId);
        d->vpDown = 0; d->padSent = 0;
    }
    if (d->padKind == PAD_DS4) { vp_encode_ds4(ps, cfg.ds4InvertY, buf); len = VP_DS4_LEN; }
    else                       { vp_encode_x360(ps, cfg.padInvertY, buf); len = VP_X360_LEN; }
    if (d->padSent && len == d->vpLen && memcmp(buf, d->lastVP, (size_t)len) == 0) return;
    if (!vp_send_report(&d->vp, buf, len)) {
        if (d->padErr < 20) { d->padErr++; LogF("PPJoy%d: VIIPER stream write failed, will try to re-plug", n); }
        d->vpDown = 1; d->vpWait = 200;                /* about 2 s at 100 frames per second */
        return;
    }
    memcpy(d->lastVP, buf, (size_t)len); d->vpLen = len; d->padSent = 1;
    if (cfg.logRaw && logRaw < 800) {
        int i; char hex[VP_DS4_LEN * 3 + 1];
        logRaw++;
        for (i = 0; i < len; i++) sprintf(hex + i * 3, "%02x ", buf[i]);
        LogF("PPJoy%d pad VIIPER %s: %s", n, d->padKind == PAD_DS4 ? "DS4" : "X360", hex);
    }
}

/* ---- ViGEm sink ---- */
static void PadSendNeutral(int n)
{
    DEV *d = &devs[n];
    if (d->padVia == BK_VIIPER) {
        PM_STATE ps; pm_neutral_state(&ps);
        PushViiper(n, &ps);
        return;
    }
    if (d->padKind == PAD_DS4) { PM_DS4 r; pm_neutral_ds4(&r); vg.ds4_update(vg.client, d->pad, r); d->lastD = r; }
    else { PM_XUSB r; memset(&r, 0, sizeof r); vg.x360_update(vg.client, d->pad, r); d->lastX = r; }
    d->padSent = 1;
}

static void VgDropClientIfIdle(void)
{
    if (vg.client && vg.pads == 0) { vg.disconnect(vg.client); vg.free_(vg.client); vg.client = NULL; }
}

static int AcquirePadSink(int n)
{
    DEV *d = &devs[n];
    int kind = cfg.padType[n];
    void *t;
    ULONG e;
    const char *nm = kind == PAD_DS4 ? "DualShock 4" : "Xbox 360";

    if (kind == PAD_OFF) return 0;
    {
        if (cfg.padBackend == BK_VIIPER) return AcquireViiperSink(n);
    }
    if (!LoadViGEm()) return 0;
    if (!vg.client) {
        vg.client = vg.alloc();
        if (!vg.client) { LogF("PPJoy%d: vigem_alloc failed", n); return 0; }
        e = vg.connect(vg.client);
        if (e != VG_OK) {
            LogF("PPJoy%d: ViGEmBus connect failed: 0x%08lX %s", n, (unsigned long)e, VgErr(e));
            vg.free_(vg.client); vg.client = NULL;
            return 0;
        }
        LogF("ViGEmBus connected");
    }
    t = kind == PAD_DS4 ? vg.ds4_alloc() : vg.x360_alloc();
    if (!t) { LogF("PPJoy%d: could not allocate a %s target", n, nm); VgDropClientIfIdle(); return 0; }
    e = vg.target_add(vg.client, t);              /* returns once Windows has the new pad ready */
    if (e != VG_OK) {
        LogF("PPJoy%d: plugging in the %s pad failed: 0x%08lX %s", n, nm, (unsigned long)e, VgErr(e));
        vg.target_free(t); VgDropClientIfIdle();
        return 0;
    }
    d->pad = t; d->padVia = BK_VIGEM; d->padKind = kind; d->padSent = 0; d->padErr = 0;
    vg.pads++;
    LogF("PPJoy%d -> virtual %s pad plugged in", n, nm);
    PadSendNeutral(n);
    return 1;
}

static void ReleasePadSink(int n)
{
    DEV *d = &devs[n];
    if (!d->pad) return;
    if (d->padVia == BK_VIIPER) { ReleaseViiperSink(n); return; }
    vg.target_remove(vg.client, d->pad);
    vg.target_free(d->pad);
    d->pad = NULL; d->padSent = 0;
    if (vg.pads > 0) vg.pads--;
    VgDropClientIfIdle();
    LogF("PPJoy%d: virtual pad unplugged", n);
}

/* Both sinks are optional; a device opens if at least one of them works. */
static void ReleaseDevice(int n)
{
    DEV *d = &devs[n];
    if (d->vid > 0) { vj.RelinquishVJD((UINT)d->vid); d->vid = 0; }
    ReleasePadSink(n);
    d->valid = 0;
}

static HANDLE OpenVirtual(int n)
{
    HANDLE h; int slot = -1, i;

    EnsureInit();
    EnterCriticalSection(&cs);
    if (!devs[n].valid) {
        int gotV, gotP;
        memset(&devs[n], 0, sizeof devs[n]);
        gotV = AcquireVJoySink(n);
        gotP = AcquirePadSink(n);
        if (!gotV && !gotP) {
            if (cfg.padType[n] == PAD_OFF)
                LogF("PPJoy%d: no output available (vJoy device unavailable or not mapped)", n);
            else if (cfg.padBackend == BK_VIIPER)
                LogF("PPJoy%d: no output available: the virtual pad was not created (VIIPER server not running or refused; see the line above)", n);
            else
                LogF("PPJoy%d: no output available: the virtual pad was not created (ViGEmBus / ViGEmClient.dll problem; see the line above)", n);
            goto fail;
        }
        devs[n].valid = 1; devs[n].refs = 0; devs[n].first = 1;
    }
    for (i = 0; i < MAXHANDLES; i++) if (!hents[i].h) { slot = i; break; }
    h = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (slot < 0 || !h) {
        if (h) real_CloseHandle(h);
        if (devs[n].refs == 0) ReleaseDevice(n);
        goto fail;
    }
    hents[slot].h = h; hents[slot].dev = n; devs[n].refs++;
    LeaveCriticalSection(&cs);
    return h;
fail:
    LeaveCriticalSection(&cs);
    SetLastError(ERROR_FILE_NOT_FOUND);     /* same as PPJoy not installed */
    return INVALID_HANDLE_VALUE;
}

static HANDLE WINAPI hk_CreateFileW(LPCWSTR name, DWORD acc, DWORD share, LPSECURITY_ATTRIBUTES sa,
                                    DWORD disp, DWORD flags, HANDLE tmpl)
{
    int n;
    if (ParsePPJPath(name, &n)) return OpenVirtual(n);
    return real_CreateFileW(name, acc, share, sa, disp, flags, tmpl);
}


/* PPJoy analog (1..32767, or signed once negatives were seen) -> 0..32766, then the [AxisOptions]
 * invert / deadzone / scale / offset. Shared by the vJoy and the pad output. */
static LONG ScaleAnalog(int i, LONG v)
{
    LONG t;
    if (signedMode) {                          /* -32767..32767 -> 0..32766 */
        if (v < -32767) v = -32767; else if (v > 32767) v = 32767;
        t = (LONG)(((__int64)(v + 32767) * 32766) / 65534);
    } else {                                   /* PPJoy range 1..32767 -> 0..32766 */
        if (v < 1) v = 1; else if (v > 32767) v = 32767;
        t = v - 1;
    }
    if (cfg.axXform[i]) {                      /* invert / deadzone / scale / offset, in -1..1 space */
        double nv = ((double)t / 32766.0) * 2.0 - 1.0;
        if (cfg.axInv[i]) nv = -nv;
        if (cfg.axDead[i] > 0.0) {
            double a = fabs(nv);
            nv = (a <= cfg.axDead[i]) ? 0.0 : (nv < 0 ? -1.0 : 1.0) * (a - cfg.axDead[i]) / (1.0 - cfg.axDead[i]);
        }
        nv = nv * cfg.axScale[i] + cfg.axOff[i];
        if (nv < -1.0) nv = -1.0; else if (nv > 1.0) nv = 1.0;
        t = (LONG)((nv + 1.0) * 0.5 * 32766.0 + 0.5);
    }
    return t;
}

/* ---- pad output (ViGEm Xbox 360 / DualShock 4) ---- */
static void PushPad(int n, const PPJ_STATE *s)
{
    DEV *d = &devs[n];
    PM_STATE ps;
    int i, nb;
    ULONG e;
    int changed;

    pm_neutral_state(&ps);
    for (i = 0; i < 16 && i < s->nAnalog; i++) {
        if (s->analog[i] < 0 && !signedMode) { signedMode = 1; LogF("negative analog values seen: switching to signed (-32767..32767) scaling"); }
        if (cfg.padAxis[i] == PA_NONE) continue;
        ps.axis[cfg.padAxis[i]] = (double)ScaleAnalog(i, s->analog[i]) / 32766.0 * 2.0 - 1.0;
    }
    nb = s->nDigital > 40 ? 40 : s->nDigital;
    for (i = 0; i < nb; i++)
        if (s->digital[i] && cfg.padBtn[i] != PB_NONE) ps.btn |= 1u << cfg.padBtn[i];
    if (cfg.padHat && cfg.povBase >= 0 && cfg.povBase + 4 <= nb) {       /* Up, Right, Down, Left */
        const BYTE *p = &s->digital[cfg.povBase];
        if (p[0]) ps.btn |= 1u << PB_UP;
        if (p[1]) ps.btn |= 1u << PB_RIGHT;
        if (p[2]) ps.btn |= 1u << PB_DOWN;
        if (p[3]) ps.btn |= 1u << PB_LEFT;
    }

    if (d->padVia == BK_VIIPER) { PushViiper(n, &ps); return; }
    if (d->padKind == PAD_DS4) {
        PM_DS4 r;
        pm_encode_ds4(&ps, &r);
        changed = !d->padSent || memcmp(&r, &d->lastD, sizeof r) != 0;
        if (!changed) return;
        e = vg.ds4_update(vg.client, d->pad, r);
        d->lastD = r;
    } else {
        PM_XUSB r;
        pm_encode_x360(&ps, cfg.padInvertY, &r);
        changed = !d->padSent || memcmp(&r, &d->lastX, sizeof r) != 0;
        if (!changed) return;
        e = vg.x360_update(vg.client, d->pad, r);
        d->lastX = r;
    }
    d->padSent = 1;
    if (e != VG_OK && d->padErr < 20) {
        d->padErr++;
        LogF("PPJoy%d: pad update failed: 0x%08lX %s", n, (unsigned long)e, VgErr(e));
    }
    if (cfg.logRaw && logRaw < 800) {
        logRaw++;
        if (d->padKind == PAD_DS4)
            LogF("PPJoy%d pad DS4: L %u,%u R %u,%u trig %u,%u buttons 0x%04x special %u", n, d->lastD.bThumbLX,
                 d->lastD.bThumbLY, d->lastD.bThumbRX, d->lastD.bThumbRY, d->lastD.bTriggerL, d->lastD.bTriggerR,
                 d->lastD.wButtons, d->lastD.bSpecial);
        else
            LogF("PPJoy%d pad X360: L %d,%d R %d,%d trig %u,%u buttons 0x%04x", n, d->lastX.sThumbLX,
                 d->lastX.sThumbLY, d->lastX.sThumbRX, d->lastX.sThumbRY, d->lastX.bLeftTrigger,
                 d->lastX.bRightTrigger, d->lastX.wButtons);
    }
}

static void PushVJoy(int n, const PPJ_STATE *s)
{
    DEV *d = &devs[n];
    UINT id = (UINT)d->vid;
    int i, nb;

    for (i = 0; i < 16 && i < s->nAnalog; i++) {
        int  u = cfg.axis[i] - 0x30;
        LONG v = s->analog[i], t, out;
        BOOL ok;
        if (v < 0 && !signedMode) { signedMode = 1; LogF("negative analog values seen: switching to signed (-32767..32767) scaling"); }
        if (!cfg.axis[i]) continue;
        if (!d->first && d->prev.analog[i] == s->analog[i]) continue;
        if (u < 0 || u > 8 || !d->aok[u]) {
            if (d->first) LogF("analog[%d] -> axis 0x%x: axis not present on vJoy device, skipped", i, cfg.axis[i]);
            continue;
        }
        t = ScaleAnalog(i, v);                 /* 0..32766 after [AxisOptions] */
        out = d->amin[u] + (LONG)(((__int64)t * (d->amax[u] - d->amin[u])) / 32766);
        ok = vj.SetAxis(out, id, (UINT)cfg.axis[i]);
        if (cfg.logRaw && logCount < 400) {
            logCount++;
            LogF("PPJoy%d analog[%d]=%ld -> vJoy axis 0x%x = %ld  (SetAxis %s)", n, i, (long)s->analog[i],
                 cfg.axis[i], (long)out, ok ? "ok" : "FAILED");
        }
    }

    nb = s->nDigital > 40 ? 40 : s->nDigital;
    for (i = cfg.firstDigital; i < nb; i++) {
        int inPov = cfg.povBase >= 0 && i >= cfg.povBase && i < cfg.povBase + 4;
        if (inPov) continue;
        if (!d->first && (d->prev.digital[i] != 0) == (s->digital[i] != 0)) continue;
        vj.SetBtn(s->digital[i] ? TRUE : FALSE, id, (UCHAR)(i - cfg.firstDigital + 1));
    }

    if (cfg.povBase >= 0 && cfg.povBase + 4 <= nb) {
        const BYTE *p = &s->digital[cfg.povBase];
        const BYTE *q = &d->prev.digital[cfg.povBase];
        if (d->first || !!p[0] != !!q[0] || !!p[1] != !!q[1] || !!p[2] != !!q[2] || !!p[3] != !!q[3]) {
            int x = (p[1] ? 1 : 0) - (p[3] ? 1 : 0);      /* right - left */
            int y = (p[0] ? 1 : 0) - (p[2] ? 1 : 0);      /* up - down    */
            static const int deg[3][3] = {                /* [y+1][x+1], 100ths of a degree */
                { 22500, 18000, 13500 },
                { 27000,    -1,  9000 },
                { 31500,     0,  4500 } };
            int a = deg[y + 1][x + 1];
            int useCont = cfg.povContinuous;
            BOOL pok = FALSE;
            if (useCont && d->nCont <= 0 && d->nDisc > 0) useCont = 0;   /* device only has a discrete hat */
            if (!useCont && d->nDisc <= 0 && d->nCont > 0) useCont = 1;  /* device only has a continuous hat */
            if (useCont && vj.SetContPov)
                pok = vj.SetContPov((DWORD)a, id, 1);
            else if (vj.SetDiscPov) {
                int disc = (a < 0) ? -1 : (a == 0 || a == 4500 || a == 31500) ? 0
                         : (a == 9000 || a == 13500) ? 1 : (a == 18000 || a == 22500) ? 2 : 3;
                pok = vj.SetDiscPov(disc, id, 1);
            }
            if (cfg.log && logPov < 60) {
                logPov++;
                LogF("PPJoy%d POV x=%d y=%d -> %s angle=%d (%s)%s", n, x, y, useCont ? "cont" : "disc", a,
                     pok ? "ok" : "FAILED",
                     (d->nCont <= 0 && d->nDisc <= 0) ? "  ** vJoy device has NO POV hat configured **" : "");
            }
        }
    }
}

static void Push(int n, const PPJ_STATE *s)
{
    DEV *d = &devs[n];
    int i;

    if (d->first)
        LogF("PPJoy%d first state: nAnalog=%d nDigital=%d analog0..7=%ld %ld %ld %ld %ld %ld %ld %ld", n,
             s->nAnalog, s->nDigital, (long)s->analog[0], (long)s->analog[1], (long)s->analog[2],
             (long)s->analog[3], (long)s->analog[4], (long)s->analog[5], (long)s->analog[6], (long)s->analog[7]);
    d->ioctls++;
    if (cfg.logRaw && !d->first && logRaw < 800) {
        for (i = 0; i < 16; i++)
            if (d->prev.analog[i] != s->analog[i]) {
                logRaw++;
                LogF("RAW PPJoy%d analog[%d]: %ld -> %ld  (mapped to %s)", n, i, (long)d->prev.analog[i],
                     (long)s->analog[i], (cfg.axis[i] && d->vid) || (cfg.padAxis[i] && d->pad) ? "an axis" : "NOTHING");
            }
        for (i = 0; i < 40; i++)
            if ((d->prev.digital[i] != 0) != (s->digital[i] != 0)) {
                logRaw++;
                LogF("RAW PPJoy%d digital[%d]: %d -> %d", n, i, d->prev.digital[i] != 0, s->digital[i] != 0);
            }
    }
    if (d->vid > 0) PushVJoy(n, s);
    if (d->pad)     PushPad(n, s);
    d->prev = *s;
    d->first = 0;
}

static BOOL WINAPI hk_DeviceIoControl(HANDLE h, DWORD code, LPVOID in, DWORD inSize,
                                      LPVOID out, DWORD outSize, LPDWORD ret, LPOVERLAPPED ov)
{
    if (code == PPJ_IOCTL) {
        int i;
        EnterCriticalSection(&cs);
        i = FindHandle(h);
        if (i >= 0) {
            if (in && inSize >= PPJ_SIZE && ((const PPJ_STATE *)in)->sig == PPJ_SIG)
                Push(hents[i].dev, (const PPJ_STATE *)in);
            LeaveCriticalSection(&cs);
            if (ret) *ret = 0;
            return TRUE;
        }
        LeaveCriticalSection(&cs);
    }
    return real_DeviceIoControl(h, code, in, inSize, out, outSize, ret, ov);
}

static BOOL WINAPI hk_CloseHandle(HANDLE h)
{
    int i;
    EnterCriticalSection(&cs);
    i = FindHandle(h);
    if (i >= 0) {
        int n = hents[i].dev;
        hents[i].h = NULL;
        if (devs[n].valid && --devs[n].refs <= 0) {
            LogF("PPJoy%d: released (vJoy %d, pad %s; %ld state updates received)", n, devs[n].vid,
                 devs[n].pad ? "yes" : "no", devs[n].ioctls);
            ReleaseDevice(n);
        }
    }
    LeaveCriticalSection(&cs);
    return real_CloseHandle(h);
}

/* ---- IAT patching: match by resolved address, so it works with any linker ---- */
static void PatchIAT(HMODULE mod, ULONG_PTR target, ULONG_PTR hook)
{
    BYTE *b = (BYTE *)mod;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_DATA_DIRECTORY dd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    IMAGE_IMPORT_DESCRIPTOR *d;

    if (!dd.VirtualAddress || !target) return;
    for (d = (IMAGE_IMPORT_DESCRIPTOR *)(b + dd.VirtualAddress); d->Name; d++) {
        ULONG_PTR *ft = (ULONG_PTR *)(b + d->FirstThunk);
        for (; *ft; ft++) {
            if (*ft == target) {
                DWORD old;
                if (VirtualProtect(ft, sizeof *ft, PAGE_READWRITE, &old)) {
                    *ft = hook;
                    VirtualProtect(ft, sizeof *ft, old, &old);
                }
            }
        }
    }
}


/* ---- optional script alias: lets scripts say  vjoy1.Analog0 = ...  -------------------
 * PIEFree.exe's assignment parser recognises "ppjoy" plus one undocumented alias literal,
 * "FakeJoystick" (two Delphi UnicodeString literals, RVA 0x2B50B0 and 0x2B517C). We rewrite those
 * two literals IN MEMORY (the exe file is never touched) so the alias becomes the configured name.
 * "ppjoy1." keeps working. Both literals are verified byte-for-byte first; any mismatch = do nothing.
 *
 * Delphi UnicodeString literal layout:  WORD codepage(0x04B0) WORD elemSize(2) LONG refcnt(-1)
 *                                       LONG length  WCHAR chars[length] WCHAR 0
 */
#define ALIAS_RVA_A  0x2B50B0u      /* VA 0x6B50B0 - 0x400000: parser literal   */
#define ALIAS_RVA_B  0x2B517Cu      /* VA 0x6B517C - 0x400000: registration     */
#define ALIAS_OLDLEN 12             /* L"FakeJoystick" */

static int AliasLiteralMatches(const BYTE *p)
{
    static const BYTE hdr[12] = { 0xB0,0x04, 0x02,0x00, 0xFF,0xFF,0xFF,0xFF, 12,0,0,0 };
    static const WCHAR old[] = L"FakeJoystick";
    return memcmp(p - 12, hdr, 12) == 0 && memcmp(p, old, sizeof old) == 0;   /* incl. terminator */
}

static void PatchScriptAlias(void)
{
    static const DWORD rvas[2] = { ALIAS_RVA_A, ALIAS_RVA_B };
    char name[32];
    BYTE *b = (BYTE *)GetModuleHandleA(NULL);
    int i, n;

    GetPrivateProfileStringA("General", "ScriptAlias", "vJoy", name, sizeof name, iniPath);
    n = (int)strlen(name);
    if (n == 0) { strcpy(aliasResult, "script alias disabled (ScriptAlias is empty)"); return; }
    if (n > ALIAS_OLDLEN) { strcpy(aliasResult, "script alias NOT applied: ScriptAlias longer than 12 characters"); return; }
    for (i = 0; i < n; i++)
        if (!((name[i] >= 'a' && name[i] <= 'z') || (name[i] >= 'A' && name[i] <= 'Z') || (name[i] >= '0' && name[i] <= '9'))) {
            strcpy(aliasResult, "script alias NOT applied: ScriptAlias must be letters/digits only"); return; }
    if (!b || *(WORD *)b != IMAGE_DOS_SIGNATURE) { strcpy(aliasResult, "script alias NOT applied: no host module"); return; }

    for (i = 0; i < 2; i++)
        if (!AliasLiteralMatches(b + rvas[i])) {
            strcpy(aliasResult, "script alias NOT applied: host is not the expected PIEFree.exe (literal bytes differ)");
            return;
        }
    for (i = 0; i < 2; i++) {
        BYTE *lit = b + rvas[i];
        DWORD old; int k;
        if (!VirtualProtect(lit - 4, 4 + (ALIAS_OLDLEN + 1) * 2, PAGE_EXECUTE_READWRITE, &old)) {
            strcpy(aliasResult, "script alias NOT applied: VirtualProtect failed"); return; }
        *(DWORD *)(lit - 4) = (DWORD)n;                         /* new length          */
        for (k = 0; k < n; k++) ((WCHAR *)lit)[k] = (WCHAR)(BYTE)name[k];
        ((WCHAR *)lit)[n] = 0;                                  /* terminator          */
        VirtualProtect(lit - 4, 4 + (ALIAS_OLDLEN + 1) * 2, old, &old);
        FlushInstructionCache(GetCurrentProcess(), lit - 4, 4 + (ALIAS_OLDLEN + 1) * 2);
    }
    sprintf(aliasResult, "script alias applied: scripts may use %s1.Analog0 etc. (ppjoy1. still works)", name);
}

/* ---- optional read alias: lets scripts READ the vJoy device with  Joystick.vjoy1.X  ----------
 * Stock GlovePIE cannot read ppjoy1.AnalogN back (the PPJoy object is write-only, see documentation.rtf).
 * Reading is done through the Joystick object, which picks the virtual pad with  Joystick.PPJoy1.X
 * by matching the DirectInput *instance name* against "PPJoy Virtual joystick <N>".
 * vJoy's device is named "vJoy Device" (no number), so that selector never finds it.
 *
 * We rewrite, IN MEMORY, the selector literal "ppjoy" (RVA 0x294AB8, max 5 chars) and the three name
 * literals (RVA 0x28FA10, 0x28FAE8, 0x292630) so that
 *     Joystick.vJoy.X   Joystick.vjoy1.X   Joystick.vJoy.Button1 ...
 * resolve to the vJoy device. All vJoy devices share one name, so every number resolves to the FIRST
 * vJoy device found; use Joystick<N> (by DirectInput order) for a second vJoy device.
 * Every literal is verified byte-for-byte first; any mismatch = do nothing.
 */
#define RA_SEL_RVA   0x294AB8u      /* L"ppjoy"                                (len 5)  */
#define RA_NAME1_RVA 0x28FA10u      /* L"PPJoy Virtual joystick " (name prefix) (len 23) */
#define RA_NAME2_RVA 0x28FAE8u      /* L"PPJoy Virtual joystick"  (Real/NotPPJoy) (len 22) */
#define RA_NAME3_RVA 0x292630u      /* L"PPJoy Virtual joystick " (PPJoyNumber)  (len 23) */
/* The PPJoy lookup function (VA 0x68F970: Delphi register call, eax = wanted number, returns the 1-based
 * device index or -1) loops over a list that is empty while a script is compiled, so it can never find a
 * device. We replace it with ResolveVJoy(), which scans the real device list (array at VA 0x81ED0C, element
 * size 0x244 = DIDEVICEINSTANCEW, 8-bit instance name at +0x28) for names starting with ReadDeviceName.
 * Number N means the N-th such device (no number / 0 / 1 = the first). Original prologue is verified first. */
#define RA_FUNC_RVA   0x28F970u
#define RA_DEVLIST_RVA 0x41ED0Cu
static char readDevName[64];
static int  readLog;

static void RLog(const char *fmt, ...)
{
    FILE *f; va_list ap;
    if (!readLog) return;
    f = OpenLog();
    if (!f) return;
    va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fputc('\n', f); fclose(f);
}

int __cdecl ResolveVJoy(int want)
{
    BYTE *b = (BYTE *)GetModuleHandleA(NULL);
    BYTE *arr = *(BYTE **)(b + RA_DEVLIST_RVA);
    int count = arr ? (int)*(DWORD *)(arr - 4) : 0, i, seen = 0, result = -1;
    size_t n = strlen(readDevName);
    for (i = 0; i < count; i++) {
        /* the entries are DIDEVICEINSTANCEA (0x244 bytes): 8-bit instance name at +0x28 */
        const char *nm = (const char *)(arr + (size_t)i * 0x244 + 0x28);
        int hit = _strnicmp(nm, readDevName, n) == 0;
        RLog("read alias: device %d name=\"%.60s\"%s", i + 1, nm, hit ? "  <- match" : "");
        if (hit) {
            seen++;
            if (result < 0) result = i + 1;                 /* first match is the fallback */
            if (want > 0 && seen == want) { result = i + 1; break; }
        }
    }
    RLog("read alias: lookup(%d) over %d devices -> %d", want, count, result);
    return result;
}

#ifdef __GNUC__
__asm__(".text\n.globl _vjoy_resolve_stub\n_vjoy_resolve_stub:\n"
        "  pushl %eax\n  call _ResolveVJoy\n  addl $4,%esp\n  ret\n");
extern void vjoy_resolve_stub(void);
#elif defined(_MSC_VER)
static __declspec(naked) void vjoy_resolve_stub(void)
{
    __asm {
        push eax
        call ResolveVJoy
        add esp, 4
        ret
    }
}
#endif

static int FuncPrologueMatches(const BYTE *p)
{
    static const BYTE pro[9] = { 0x55, 0x8B, 0xEC, 0x83, 0xC4, 0xF8, 0x53, 0x56, 0x57 };
    return memcmp(p, pro, 9) == 0;
}
static int WriteFuncJump(BYTE *p)
{
    DWORD old;
    if (!VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old)) return 0;
    p[0] = 0xE9;
    *(DWORD *)(p + 1) = (DWORD)((BYTE *)&vjoy_resolve_stub - (p + 5));
    VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    return 1;
}

static int ReadLiteralMatches(const BYTE *p, const WCHAR *old, DWORD len)
{
    BYTE hdr[12] = { 0xB0,0x04, 0x02,0x00, 0xFF,0xFF,0xFF,0xFF, 0,0,0,0 };
    *(DWORD *)(hdr + 8) = len;
    return memcmp(p - 12, hdr, 12) == 0 && memcmp(p, old, (len + 1) * 2) == 0;   /* incl. terminator */
}

static int WriteLiteral(BYTE *lit, DWORD oldlen, const char *text)
{
    DWORD old, n = (DWORD)strlen(text), k;
    if (!VirtualProtect(lit - 4, 4 + (oldlen + 1) * 2, PAGE_EXECUTE_READWRITE, &old)) return 0;
    *(DWORD *)(lit - 4) = n;
    for (k = 0; k < n; k++) ((WCHAR *)lit)[k] = (WCHAR)(BYTE)text[k];
    ((WCHAR *)lit)[n] = 0;
    VirtualProtect(lit - 4, 4 + (oldlen + 1) * 2, old, &old);
    FlushInstructionCache(GetCurrentProcess(), lit - 4, 4 + (oldlen + 1) * 2);
    return 1;
}

static void PatchReadAlias(void)
{
    char sel[32], dev[64];
    BYTE *b = (BYTE *)GetModuleHandleA(NULL);
    int i, n, m;

    if (GetPrivateProfileIntA("General", "ReadAlias", 1, iniPath) == 0) {
        strcpy(readAliasResult, "read alias disabled (ReadAlias=0)"); return; }
    GetPrivateProfileStringA("General", "ScriptAlias", "vJoy", sel, sizeof sel, iniPath);
    if (strlen(sel) == 0 || strlen(sel) > 5) strcpy(sel, "vJoy");   /* selector literal only has room for 5 chars */
    GetPrivateProfileStringA("General", "ReadDeviceName", "vJoy Device", dev, sizeof dev, iniPath);
    n = (int)strlen(sel);
    m = (int)strlen(dev);
    if (m == 0 || m > 22) { strcpy(readAliasResult, "read alias NOT applied: ReadDeviceName must be 1..22 characters"); return; }
    for (i = 0; i < n; i++)
        if (!((sel[i] >= 'a' && sel[i] <= 'z') || (sel[i] >= 'A' && sel[i] <= 'Z') || (sel[i] >= '0' && sel[i] <= '9'))) {
            strcpy(readAliasResult, "read alias NOT applied: ScriptAlias must be letters/digits only"); return; }
    for (i = 0; i < m; i++)
        if ((BYTE)dev[i] < 0x20 || (BYTE)dev[i] > 0x7E) {
            strcpy(readAliasResult, "read alias NOT applied: ReadDeviceName must be printable ASCII"); return; }
    if (!b || *(WORD *)b != IMAGE_DOS_SIGNATURE) { strcpy(readAliasResult, "read alias NOT applied: no host module"); return; }

    strcpy(readDevName, dev);
    readLog = GetPrivateProfileIntA("General", "Log", 0, iniPath);
    if (!ReadLiteralMatches(b + RA_SEL_RVA,   L"ppjoy",                  5)  ||
        !ReadLiteralMatches(b + RA_NAME1_RVA, L"PPJoy Virtual joystick ", 23) ||
        !ReadLiteralMatches(b + RA_NAME2_RVA, L"PPJoy Virtual joystick",  22) ||
        !ReadLiteralMatches(b + RA_NAME3_RVA, L"PPJoy Virtual joystick ", 23) ||
        !FuncPrologueMatches(b + RA_FUNC_RVA)) {
        strcpy(readAliasResult, "read alias NOT applied: host is not the expected PIEFree.exe (literal bytes differ)");
        return;
    }
    if (!WriteLiteral(b + RA_SEL_RVA,   5,  sel) || !WriteLiteral(b + RA_NAME1_RVA, 23, dev) ||
        !WriteLiteral(b + RA_NAME2_RVA, 22, dev) || !WriteLiteral(b + RA_NAME3_RVA, 23, dev) ||
        !WriteFuncJump(b + RA_FUNC_RVA)) {
        strcpy(readAliasResult, "read alias NOT applied (or partly): VirtualProtect failed"); return; }
    sprintf(readAliasResult, "read alias applied: Joystick.%s.X / Joystick.%s1.X read the Nth DirectInput device named \"%s\"",
            sel, sel, dev);
}

/* ---- PPT_* exports -------------------------------------------------------
 * GlovePIE imports PPT_Connect / PPT_Disconnect / PPT_GetData from PPT.dll.
 * With MSVC we export tiny trampolines that jump into PPT_orig.dll. A bare
 * "jmp" keeps the stack and arguments untouched, so the calling convention
 * and argument count of those functions don't matter.
 * (MinGW builds use the forwarders in ppt.def instead.)
 */
#ifdef _MSC_VER
#ifndef _M_IX86
#error This shim must be built as 32-bit (x86 / Win32): GlovePIE is a 32-bit program.
#endif
static FARPROC g_orig[4];
#define PPT_STUB(name, off) \
    __declspec(dllexport) __declspec(naked) void __cdecl name(void) { __asm { jmp dword ptr [g_orig + off] } }
PPT_STUB(PPT_Connect,    0)
PPT_STUB(PPT_Disconnect, 4)
PPT_STUB(PPT_GetData,    8)
PPT_STUB(PPT_SendData,   12)
#endif

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        HMODULE k32 = GetModuleHandleA("kernel32.dll");
        char *dot;
        DisableThreadLibraryCalls(inst);
        InitializeCriticalSection(&cs);

        GetModuleFileNameA(inst, iniPath, MAX_PATH);
        dot = strrchr(iniPath, '\\');
        if (dot) { *(dot + 1) = 0; } else { iniPath[0] = 0; }
        strcpy(dllDir, iniPath);
#ifdef _MSC_VER
        {
            char origPath[MAX_PATH];
            HMODULE orig;
            strcpy(origPath, iniPath);
            strcat(origPath, "PPT_orig.dll");
            orig = LoadLibraryA(origPath);
            if (!orig) return FALSE;           /* PPT_orig.dll (the renamed original) is required */
            g_orig[0] = GetProcAddress(orig, "PPT_Connect");
            g_orig[1] = GetProcAddress(orig, "PPT_Disconnect");
            g_orig[2] = GetProcAddress(orig, "PPT_GetData");
            g_orig[3] = GetProcAddress(orig, "PPT_SendData");
        }
#endif
        strcpy(logPath, iniPath);
        strcat(iniPath, "morejoy.ini");
        strcat(logPath, "morejoy.log");

        real_CreateFileW      = (PFN_CreateFileW)    GetProcAddress(k32, "CreateFileW");
        real_DeviceIoControl  = (PFN_DeviceIoControl)GetProcAddress(k32, "DeviceIoControl");
        real_CloseHandle      = (PFN_CloseHandle)    GetProcAddress(k32, "CloseHandle");

        {
            HMODULE exe = GetModuleHandleA(NULL);
            PatchIAT(exe, (ULONG_PTR)real_CreateFileW,     (ULONG_PTR)hk_CreateFileW);
            PatchIAT(exe, (ULONG_PTR)real_DeviceIoControl, (ULONG_PTR)hk_DeviceIoControl);
            PatchIAT(exe, (ULONG_PTR)real_CloseHandle,     (ULONG_PTR)hk_CloseHandle);
        }
        PatchScriptAlias();
        PatchReadAlias();
        LogLoaded();
    }
    return TRUE;
}
