/*
 * GlovePIE MoreJoy - MSRKinectNui.dll shim
 *
 * GlovePIE 0.46 reads the Kinect through the beta Kinect SDK (MSRKinectNui.dll). That SDK is long gone and every
 * other Kinect for Xbox 360 program needs Kinect for Windows SDK 1.8 (Kinect10.dll). This DLL pretends to be the
 * beta library and forwards to Kinect10.dll. PIEFree.exe is not modified. Only SDK 1.8 is supported.
 *
 * What GlovePIE 0.46 uses (found by disassembling PIEFree.exe):
 *   - Flat cdecl exports. Eight must resolve or GlovePIE reports "Kinect SDK not installed":
 *       NuiInitialize, NuiShutdown, MSR_NUIGetDeviceCount, MSR_NuiSetDeviceStatusCallback, MSR_NuiGetPropsBlob,
 *       MSR_NuiGetPropsType, MSR_NuiCreateInstanceByIndex, MSR_NuiDestroyInstance.
 *     Only GetDeviceCount, CreateInstanceByIndex and DestroyInstance are ever called.
 *   - An INuiInstance object: a plain C++ object (not COM) whose methods GlovePIE calls with __thiscall through
 *     vtable slots 0..17 (byte offset = slot * 4). Slots it calls:
 *       1  NuiInitialize(flags)                  flags is always 9 (depth+player index, skeleton)
 *       2  NuiShutdown()
 *       7  NuiCameraElevationSetAngle(LONG)
 *       8  NuiCameraElevationGetAngle(LONG*)
 *       9  NuiSkeletonTrackingEnable(HANDLE, DWORD)     always (0, 0)
 *       10 NuiSkeletonTrackingDisable()
 *       11 NuiSkeletonGetNextFrame(DWORD ms, NUI_SKELETON_FRAME*)
 *       12 NuiTransformSmooth(frame*, params*)          never called, forwarded anyway
 *       15 NuiInstanceName() -> const WCHAR*, the caller does not free it
 *     The other slots are never called and return E_NOTIMPL.
 *   - NUI_SKELETON_FRAME as GlovePIE lays it out (floor plane at +0x10, skeletons at +0x30, 0x1b4 bytes each)
 *     is the SDK 1.x layout, so frames are copied through unchanged.
 *
 * Kinect10.dll's INuiSensor is an ordinary COM (stdcall) interface. The vtable slots used below (SN_*) were
 * written for SDK 1.8's NuiApi.h; Kinect\check_slots.py compares them with a real header.
 *
 * Settings (morejoy.ini, next to this DLL):
 *   [General] Log=1      writes the shim's activity to morejoy.log (same file as PPT.dll), prefixed "Kinect:"
 *   [General] LogRaw=1   also logs every NuiSkeletonGetNextFrame result (otherwise "no data yet" is mostly skipped)
 *   [Kinect]  DepthStream=1   also opens a 320x240 depth+player-index stream (see CONFIGURATION.md)
 *
 * Plain C. Builds with MSVC (x86) and MinGW-w64 (i686). The build must be 32-bit: GlovePIE is a 32-bit process.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <oleauto.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _MSC_VER
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "version.lib")
#define METHOD __fastcall
#else
#define METHOD __attribute__((fastcall))
#endif

#define MOREJOY_KINECT_VERSION "1.1.0"

/* Why __fastcall: __thiscall puts `this` in ECX, the remaining arguments on the stack, and the callee pops them.
 * __fastcall is identical for the stack part and also puts the first two arguments in ECX and EDX, so a method
 * written as (Inst *self, void *edx_unused, <real args...>) receives exactly what a __thiscall caller sends,
 * with the same stack cleanup. This avoids compiler-specific thiscall support for free functions. */

/* ---- INuiSensor (Kinect10.dll, SDK 1.8) vtable slots; IUnknown occupies 0..2 ---- */
enum {
    SN_Release                    = 2,
    SN_NuiInitialize              = 3,
    SN_NuiShutdown                = 4,
    SN_NuiImageStreamOpen         = 6,
    SN_NuiCameraElevationSetAngle = 14,
    SN_NuiCameraElevationGetAngle = 15,
    SN_NuiSkeletonTrackingEnable  = 16,
    SN_NuiSkeletonTrackingDisable = 17,
    SN_NuiSkeletonGetNextFrame    = 19,
    SN_NuiTransformSmooth         = 20,
    SN_NuiDeviceConnectionId      = 23
};

/* SDK 1.x constants */
#define NUI_IMAGE_TYPE_DEPTH_AND_PLAYER_INDEX_V1 3
#define NUI_IMAGE_RESOLUTION_320x240_V1          1
#define NUI_INIT_USES_DEPTH_AND_PLAYER_INDEX     0x1
#define E_NUI_FRAME_NO_DATA_V1                   ((HRESULT)0x83010001L)

/* NUI_SKELETON_FRAME is 0x30 + 6 * 0x1b4 = 2664 bytes in SDK 1.x. The scratch buffer is larger so that a real
 * struct bigger than expected cannot overflow it; GlovePIE gets the first 2664 bytes. */
#define SKEL_FRAME_BYTES 2664
#define SKEL_SCRATCH     8192

typedef struct Inst {
    void **vtbl;            /* must be the first member: GlovePIE reads [object] as the vtable */
    void  *sensor;          /* INuiSensor* */
    void  *depthStream;     /* only with [Kinect] DepthStream=1 */
    int    index;
    WCHAR  name[128];
    unsigned char skel[SKEL_SCRATCH];
} Inst;

/* ------------------------------------------------------------------ settings and log */
static char g_iniPath[MAX_PATH], g_logPath[MAX_PATH];
static int  g_cfgDone, g_log, g_logRaw, g_depth;
static HINSTANCE g_hmod;

static void LogF(const char *fmt, ...)
{
    FILE *f; va_list ap;
    if (!g_log) return;
    f = fopen(g_logPath, "a");
    if (!f) {                               /* folder not writable (e.g. Program Files): fall back to %TEMP% */
        char tmp[MAX_PATH];
        DWORD n = GetTempPathA(MAX_PATH, tmp);
        if (!n || n >= MAX_PATH - 20) return;
        strcat(tmp, "morejoy.log");
        f = fopen(tmp, "a");
        if (!f) return;
    }
    fputs("Kinect: ", f);
    va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static void cfg_init(void)
{
    char *slash;
    if (g_cfgDone) return;
    g_cfgDone = 1;
    GetModuleFileNameA(g_hmod, g_iniPath, MAX_PATH);
    slash = strrchr(g_iniPath, '\\');
    if (slash) slash[1] = 0; else g_iniPath[0] = 0;
    strcpy(g_logPath, g_iniPath);
    strcat(g_logPath, "morejoy.log");
    strcat(g_iniPath, "morejoy.ini");
    g_log    = GetPrivateProfileIntA("General", "Log", 0, g_iniPath) != 0;
    g_logRaw = GetPrivateProfileIntA("General", "LogRaw", 0, g_iniPath) != 0;
    g_depth  = GetPrivateProfileIntA("Kinect", "DepthStream", 0, g_iniPath) != 0;
    LogF("---- GlovePIE MoreJoy v" MOREJOY_KINECT_VERSION " (MSRKinectNui.dll shim for Kinect SDK 1.8) loaded ----");
    LogF("build: " __DATE__ " " __TIME__ "; ini: %s; DepthStream=%d", g_iniPath, g_depth);
}

/* --------------------------------------- calling Kinect10.dll's flat exports
 * These helpers restore ESP after the call, so they are correct whether the export is cdecl or stdcall.
 * (ESI, EDI and EBX are preserved by the callee in both conventions.) */
#ifdef _MSC_VER
static HRESULT call1(void *fn, void *arg1)
{
    HRESULT result;
    __asm {
        mov  eax, fn
        mov  ecx, arg1
        mov  edi, esp
        push ecx
        call eax
        mov  esp, edi
        mov  result, eax
    }
    return result;
}
static HRESULT call2(void *fn, int arg1, void *arg2)
{
    HRESULT result;
    __asm {
        mov  eax, fn
        mov  ecx, arg2
        mov  edx, arg1
        mov  edi, esp
        push ecx
        push edx
        call eax
        mov  esp, edi
        mov  result, eax
    }
    return result;
}
#else
static HRESULT call1(void *fn, void *a)
{
    HRESULT r; DWORD d = 0;
    __asm__ __volatile__(
        "movl %%esp, %%edi\n\t"
        "pushl %3\n\t"
        "call *%2\n\t"
        "movl %%edi, %%esp\n\t"
        : "=a"(r), "+d"(d)
        : "S"(fn), "b"(a)
        : "edi", "ecx", "memory", "cc");
    return r;
}
static HRESULT call2(void *fn, int a, void *b)
{
    HRESULT r;
    __asm__ __volatile__(
        "movl %%esp, %%edi\n\t"
        "pushl %1\n\t"
        "pushl %3\n\t"
        "call *%2\n\t"
        "movl %%edi, %%esp\n\t"
        : "=a"(r), "+c"(b)
        : "S"(fn), "b"(a)
        : "edi", "edx", "memory", "cc");
    return r;
}
#endif

static HMODULE g_kin;
static void   *p_GetSensorCount, *p_CreateSensorByIndex;

static void LogKinectVersion(void)
{
    char path[MAX_PATH]; DWORD h = 0, sz;
    if (!GetModuleFileNameA(g_kin, path, MAX_PATH)) return;
    sz = GetFileVersionInfoSizeA(path, &h);
    if (sz) {
        void *buf = malloc(sz);
        VS_FIXEDFILEINFO *ff = NULL; UINT n = 0;
        if (buf && GetFileVersionInfoA(path, 0, sz, buf) && VerQueryValueA(buf, "\\", (void **)&ff, &n) && ff)
            LogF("%s, file version %u.%u.%u.%u", path, HIWORD(ff->dwFileVersionMS), LOWORD(ff->dwFileVersionMS),
                 HIWORD(ff->dwFileVersionLS), LOWORD(ff->dwFileVersionLS));
        else
            LogF("%s (no version info)", path);
        free(buf);
    }
}

static int kin_load(void)
{
    cfg_init();
    if (g_kin) return p_GetSensorCount && p_CreateSensorByIndex;
    g_kin = LoadLibraryW(L"Kinect10.dll");
    if (!g_kin) {
        LogF("Kinect10.dll not found (error %lu). Install Kinect for Windows SDK 1.8 (32-bit runtime).", GetLastError());
        return 0;
    }
    p_GetSensorCount      = (void *)GetProcAddress(g_kin, "NuiGetSensorCount");
    p_CreateSensorByIndex = (void *)GetProcAddress(g_kin, "NuiCreateSensorByIndex");
    LogKinectVersion();
    LogF("NuiGetSensorCount=%p NuiCreateSensorByIndex=%p", p_GetSensorCount, p_CreateSensorByIndex);
    return p_GetSensorCount && p_CreateSensorByIndex;
}

/* ------------------------------------------------ INuiSensor COM call helpers */
#define VT(s)       (*(void ***)(s))
#define SN(s, slot) (VT(s)[slot])

static HRESULT sn_Initialize(void *s, DWORD f)
{ return ((HRESULT (__stdcall *)(void *, DWORD))SN(s, SN_NuiInitialize))(s, f); }
static void sn_Shutdown(void *s)
{ ((void (__stdcall *)(void *))SN(s, SN_NuiShutdown))(s); }
static HRESULT sn_StreamOpen(void *s, DWORD type, DWORD res, DWORD flags, DWORD limit, HANDLE ev, HANDLE *h)
{ return ((HRESULT (__stdcall *)(void *, DWORD, DWORD, DWORD, DWORD, HANDLE, HANDLE *))SN(s, SN_NuiImageStreamOpen))(s, type, res, flags, limit, ev, h); }
static HRESULT sn_ElevSet(void *s, LONG a)
{ return ((HRESULT (__stdcall *)(void *, LONG))SN(s, SN_NuiCameraElevationSetAngle))(s, a); }
static HRESULT sn_ElevGet(void *s, LONG *a)
{ return ((HRESULT (__stdcall *)(void *, LONG *))SN(s, SN_NuiCameraElevationGetAngle))(s, a); }
static HRESULT sn_SkelEnable(void *s, HANDLE ev, DWORD f)
{ return ((HRESULT (__stdcall *)(void *, HANDLE, DWORD))SN(s, SN_NuiSkeletonTrackingEnable))(s, ev, f); }
static HRESULT sn_SkelDisable(void *s)
{ return ((HRESULT (__stdcall *)(void *))SN(s, SN_NuiSkeletonTrackingDisable))(s); }
static HRESULT sn_SkelNext(void *s, DWORD ms, void *frame)
{ return ((HRESULT (__stdcall *)(void *, DWORD, void *))SN(s, SN_NuiSkeletonGetNextFrame))(s, ms, frame); }
static HRESULT sn_Smooth(void *s, void *frame, const void *params)
{ return ((HRESULT (__stdcall *)(void *, void *, const void *))SN(s, SN_NuiTransformSmooth))(s, frame, params); }
static BSTR sn_ConnId(void *s)
{ return ((BSTR (__stdcall *)(void *))SN(s, SN_NuiDeviceConnectionId))(s); }
static ULONG sn_Release(void *s)
{ return ((ULONG (__stdcall *)(void *))SN(s, SN_Release))(s); }

/* ------------------------------ INuiInstance methods as GlovePIE calls them (see "Why __fastcall") */
static int METHOD I_InstanceIndex(Inst *s) { return s->index; }

static HRESULT METHOD I_NuiInitialize(Inst *s, void *edx_unused, DWORD flags)
{
    HRESULT hr = sn_Initialize(s->sensor, flags);
    (void)edx_unused;
    LogF("NuiInitialize(0x%lx) -> 0x%08lx", (unsigned long)flags, (unsigned long)hr);
    if (SUCCEEDED(hr) && g_depth && (flags & NUI_INIT_USES_DEPTH_AND_PLAYER_INDEX)) {
        HRESULT h2 = sn_StreamOpen(s->sensor, NUI_IMAGE_TYPE_DEPTH_AND_PLAYER_INDEX_V1,
                                   NUI_IMAGE_RESOLUTION_320x240_V1, 0, 2, NULL, &s->depthStream);
        LogF("DepthStream=1: depth+player-index stream open -> 0x%08lx", (unsigned long)h2);
    }
    return hr;
}

static void METHOD I_NuiShutdown(Inst *s)
{
    LogF("NuiShutdown");
    sn_Shutdown(s->sensor);
    s->depthStream = NULL;
}

static HRESULT METHOD I_ElevSet(Inst *s, void *edx_unused, LONG angle)
{
    HRESULT hr = sn_ElevSet(s->sensor, angle);
    (void)edx_unused;
    LogF("NuiCameraElevationSetAngle(%ld) -> 0x%08lx", (long)angle, (unsigned long)hr);
    return hr;
}

static HRESULT METHOD I_ElevGet(Inst *s, void *edx_unused, LONG *angle)
{
    (void)edx_unused;
    return sn_ElevGet(s->sensor, angle);
}

static HRESULT METHOD I_SkelEnable(Inst *s, void *edx_unused, HANDLE ev, DWORD flags)
{
    HRESULT hr = sn_SkelEnable(s->sensor, ev, flags);
    (void)edx_unused;
    LogF("NuiSkeletonTrackingEnable(%p, 0x%lx) -> 0x%08lx", ev, (unsigned long)flags, (unsigned long)hr);
    return hr;
}

static HRESULT METHOD I_SkelDisable(Inst *s)
{
    LogF("NuiSkeletonTrackingDisable");
    return sn_SkelDisable(s->sensor);
}

static HRESULT METHOD I_SkelNext(Inst *s, void *edx_unused, DWORD ms, void *frame)
{
    static unsigned quiet;
    HRESULT hr = sn_SkelNext(s->sensor, ms, s->skel);      /* into the scratch buffer, then copy what GlovePIE expects */
    (void)edx_unused;
    if (SUCCEEDED(hr)) memcpy(frame, s->skel, SKEL_FRAME_BYTES);
    if (g_log && (g_logRaw || hr != E_NUI_FRAME_NO_DATA_V1 || (quiet++ % 500) == 0))
        LogF("NuiSkeletonGetNextFrame(%lu) -> 0x%08lx", (unsigned long)ms, (unsigned long)hr);
    return hr;
}

static HRESULT METHOD I_Smooth(Inst *s, void *edx_unused, void *frame, const void *params)
{
    (void)edx_unused;
    return sn_Smooth(s->sensor, frame, params);
}

static const WCHAR *METHOD I_InstanceName(Inst *s)
{
    BSTR b = sn_ConnId(s->sensor);
    s->name[0] = 0;
    if (b) { lstrcpynW(s->name, b, 128); SysFreeString(b); }
    LogF("NuiInstanceName -> %ls", s->name);
    return s->name;
}

static HRESULT METHOD I_NotImpl(Inst *s) { (void)s; return E_NOTIMPL; }

static void *g_vtbl[18] = {
    (void *)I_InstanceIndex,  /*  0  0x00 */
    (void *)I_NuiInitialize,  /*  1  0x04 */
    (void *)I_NuiShutdown,    /*  2  0x08 */
    (void *)I_NotImpl,        /*  3  0x0c NuiImageStreamOpen */
    (void *)I_NotImpl,        /*  4  0x10 NuiImageStreamGetNextFrame */
    (void *)I_NotImpl,        /*  5  0x14 NuiImageStreamReleaseFrame */
    (void *)I_NotImpl,        /*  6  0x18 NuiImageGetColorPixelCoordinatesFromDepthPixel */
    (void *)I_ElevSet,        /*  7  0x1c */
    (void *)I_ElevGet,        /*  8  0x20 */
    (void *)I_SkelEnable,     /*  9  0x24 */
    (void *)I_SkelDisable,    /* 10  0x28 */
    (void *)I_SkelNext,       /* 11  0x2c */
    (void *)I_Smooth,         /* 12  0x30 */
    (void *)I_NotImpl,        /* 13  0x34 MSR_NuiGetPropsBlob */
    (void *)I_NotImpl,        /* 14  0x38 MSR_NuiGetPropsType */
    (void *)I_InstanceName,   /* 15  0x3c */
    (void *)I_NotImpl,        /* 16  0x40 NuiStatus */
    (void *)I_NotImpl         /* 17  0x44 NuiInitializationFlags */
};

/* ---------------------------------------------------- flat cdecl exports (see msrkinectnui.def) */
HRESULT MSR_NUIGetDeviceCount(int *count)
{
    HRESULT hr; int n = 0;
    if (count) *count = 0;
    if (!kin_load()) return E_FAIL;
    hr = call1(p_GetSensorCount, &n);
    if (count) *count = n;
    LogF("MSR_NUIGetDeviceCount -> %d (0x%08lx)", n, (unsigned long)hr);
    return hr;
}

HRESULT MSR_NuiCreateInstanceByIndex(int index, void **out)
{
    void *sensor = NULL; Inst *i; HRESULT hr;
    if (out) *out = NULL;
    if (!out || !kin_load()) return E_FAIL;
    hr = call2(p_CreateSensorByIndex, index, &sensor);
    LogF("MSR_NuiCreateInstanceByIndex(%d) -> 0x%08lx, sensor %p", index, (unsigned long)hr, sensor);
    if (FAILED(hr) || !sensor) return FAILED(hr) ? hr : E_FAIL;
    i = (Inst *)calloc(1, sizeof *i);
    if (!i) { sn_Release(sensor); return E_OUTOFMEMORY; }
    i->vtbl = g_vtbl; i->sensor = sensor; i->index = index;
    *out = i;
    return S_OK;
}

void MSR_NuiDestroyInstance(Inst *i)
{
    LogF("MSR_NuiDestroyInstance(%p)", (void *)i);
    if (!i) return;
    if (i->sensor) sn_Release(i->sensor);
    free(i);
}

/* These must exist (GlovePIE treats a missing export as "SDK not installed") but GlovePIE 0.46 never calls them. */
HRESULT NuiInitialize(DWORD flags)                       { (void)flags; return E_NOTIMPL; }
void    NuiShutdown(void)                                { }
HRESULT MSR_NuiSetDeviceStatusCallback(void *callback)   { (void)callback; return S_OK; }
int     MSR_NuiGetPropsBlob(int idx, void *blob, DWORD *size) { (void)idx; (void)blob; if (size) *size = 0; return 0; }
int     MSR_NuiGetPropsType(int idx)                     { (void)idx; return 0; }

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_hmod = inst;
        DisableThreadLibraryCalls(inst);
    }
    return TRUE;
}
