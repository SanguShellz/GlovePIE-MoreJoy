/* Minimal stand-in for <windows.h>, only so test/shim_test.c can compile and run the REAL PPT/morejoy.c
 * on a non-Windows host. Not for building the DLL. Build with -fshort-wchar. */
#ifndef WINSTUB_H
#define WINSTUB_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <ctype.h>
#include <wchar.h>

typedef unsigned int DWORD, UINT, ULONG; typedef int LONG, BOOL; typedef unsigned char BYTE, UCHAR, BOOLEAN;
typedef unsigned short WORD, WCHAR; typedef void *HANDLE, *HMODULE, *HINSTANCE, *LPVOID; typedef void VOID;
typedef const WCHAR *LPCWSTR; typedef DWORD *LPDWORD; typedef uintptr_t ULONG_PTR;
typedef int (*FARPROC)(void);
typedef struct { int x; } SECURITY_ATTRIBUTES, *LPSECURITY_ATTRIBUTES, OVERLAPPED, *LPOVERLAPPED, CRITICAL_SECTION;
#define WINAPI
#define __cdecl
#define __int64 long long
#define __asm__(...)
#define TRUE 1
#define FALSE 0
#define MAX_PATH 260
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define ERROR_FILE_NOT_FOUND 2
#define DLL_PROCESS_ATTACH 1
#define PAGE_READWRITE 4
#define PAGE_EXECUTE_READWRITE 0x40
#define LOAD_WITH_ALTERED_SEARCH_PATH 8
#define IMAGE_DOS_SIGNATURE 0x5A4D
#define IMAGE_DIRECTORY_ENTRY_IMPORT 1
typedef struct { DWORD VirtualAddress, Size; } IMAGE_DATA_DIRECTORY;
typedef struct { DWORD e_lfanew; } IMAGE_DOS_HEADER;
typedef struct { struct { IMAGE_DATA_DIRECTORY DataDirectory[16]; } OptionalHeader; } IMAGE_NT_HEADERS;
typedef struct { DWORD Name, FirstThunk; } IMAGE_IMPORT_DESCRIPTOR;

#define _stricmp strcasecmp
#define _strnicmp strncasecmp
#define wcslen stub_wcslen
#define _wcsnicmp stub_wcsnicmp
#define _wtoi stub_wtoi
size_t stub_wcslen(const WCHAR *s);
int stub_wcsnicmp(const WCHAR *a, const WCHAR *b, size_t n);
int stub_wtoi(const WCHAR *s);

/* provided by shim_test.c */
void *fake_loadlib(const char *path);
void *fake_getproc(void *mod, const char *name);

static inline void InitializeCriticalSection(CRITICAL_SECTION *c) { (void)c; }
static inline void EnterCriticalSection(CRITICAL_SECTION *c) { (void)c; }
static inline void LeaveCriticalSection(CRITICAL_SECTION *c) { (void)c; }
static inline HMODULE LoadLibraryExA(const char *p, HANDLE f, DWORD fl) { (void)f; (void)fl; return fake_loadlib(p); }
static inline HMODULE LoadLibraryA(const char *p) { return fake_loadlib(p); }
static inline FARPROC GetProcAddress(HMODULE m, const char *n) { return (FARPROC)fake_getproc(m, n); }
static inline BOOL FreeLibrary(HMODULE m) { (void)m; return 1; }
static inline HMODULE GetModuleHandleA(const char *n) { (void)n; return NULL; }
static inline DWORD GetModuleFileNameA(HMODULE m, char *b, DWORD n) { (void)m; strncpy(b, "stub.exe", n); return 8; }
static inline DWORD GetEnvironmentVariableA(const char *n, char *b, DWORD s) { (void)n; (void)b; (void)s; return 0; }
static inline DWORD GetTempPathA(DWORD n, char *b) { (void)n; strcpy(b, "/tmp/"); return 5; }
static inline BOOL VirtualProtect(void *p, size_t s, DWORD n, DWORD *o) { (void)p; (void)s; (void)n; *o = 0; return 1; }
static inline BOOL FlushInstructionCache(HANDLE h, const void *p, size_t s) { (void)h; (void)p; (void)s; return 1; }
static inline HANDLE GetCurrentProcess(void) { return NULL; }
static inline void SetLastError(DWORD e) { (void)e; }
static inline BOOL DisableThreadLibraryCalls(HMODULE m) { (void)m; return 1; }
static inline HANDLE CreateEventW(void *a, BOOL b, BOOL c, LPCWSTR d) { static intptr_t n = 0x100; (void)a; (void)b; (void)c; (void)d; return (HANDLE)(n += 4); }

/* real GetPrivateProfile*A semantics: case-insensitive section/key, value = text after '=' with surrounding
 * blanks trimmed, NO inline-comment stripping, lines starting with ';' are comments. */
static inline DWORD GetPrivateProfileStringA(const char *sec, const char *key, const char *def, char *out, DWORD size, const char *file)
{
    FILE *f = fopen(file, "r"); char line[512], cur[128] = ""; int found = 0;
    if (f) {
        while (fgets(line, sizeof line, f)) {
            char *p = line, *e;
            while (*p == ' ' || *p == '\t') p++;
            e = p + strlen(p); while (e > p && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t')) *--e = 0;
            if (*p == ';' || !*p) continue;
            if (*p == '[') { char *r = strchr(p, ']'); if (r) { *r = 0; strncpy(cur, p + 1, sizeof cur - 1); } continue; }
            if (strcasecmp(cur, sec) == 0) {
                char *eq = strchr(p, '=');
                if (eq) { char *k = eq; while (k > p && (k[-1] == ' ' || k[-1] == '\t')) k--;
                          if ((size_t)(k - p) == strlen(key) && strncasecmp(p, key, k - p) == 0) {
                              char *v = eq + 1; while (*v == ' ' || *v == '\t') v++;
                              strncpy(out, v, size - 1); out[size - 1] = 0; found = 1; }
                }
            }
        }
        fclose(f);
    }
    if (!found) { strncpy(out, def, size - 1); out[size - 1] = 0; }
    return (DWORD)strlen(out);
}
static inline UINT GetPrivateProfileIntA(const char *sec, const char *key, int def, const char *file)
{
    char buf[64], *e; long v;
    GetPrivateProfileStringA(sec, key, "", buf, sizeof buf, file);
    if (!buf[0]) return (UINT)def;
    v = strtol(buf, &e, 10); return (UINT)v;
}
#endif
