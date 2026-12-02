// Minimal Win32 stand-in for building Notepad++ plugins against Notepad++ for Linux.
//
// Plugins talk to the editor the same way they do on Windows: SendMessage() to the Notepad++
// handle (NPPM_* messages) or to a Scintilla handle (SCI_* messages), and notifications arrive
// through beNotified(). This header provides the Win32 types and the small set of API calls that
// plugin code typically uses; the calls are implemented by the editor executable.
//
// HWND is an opaque handle. nppData._nppHandle is the editor's GtkWindow*, so a plugin's own GTK
// code can use GTK_WINDOW(nppData._nppHandle) as a dialog parent. Win32 dialogs/controls are NOT
// emulated: those parts of a plugin are rewritten in GTK (see each plugin's linux/ directory).
//
// (Windows.h / CommCtrl.h spellings are created by plugins/common.sh at build time, because this
// directory may be checked out on a case-insensitive file system.)
#pragma once
#ifndef NPP_LINUX_WINDOWS_H
#define NPP_LINUX_WINDOWS_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <dlfcn.h>

#ifndef _WIN32_LINUX
#define _WIN32_LINUX 1
#endif

#ifdef __cplusplus
#define NPPL_EXTERN_C extern "C"
#else
#define NPPL_EXTERN_C
#endif

// ---------------------------------------------------------------- calling conventions / exports
#define __cdecl
#define __stdcall
#define WINAPI
#define APIENTRY
#define CALLBACK
#define PASCAL
#define FAR
#define NEAR
#define CONST const
#define __declspec(x) __npp_declspec_##x
#define __npp_declspec_dllexport __attribute__((visibility("default")))
#define __npp_declspec_dllimport
#define __npp_declspec_noinline __attribute__((noinline))
#define __npp_declspec_selectany __attribute__((weak))
#define UNREFERENCED_PARAMETER(p) ((void)(p))

// ---------------------------------------------------------------- basic types
typedef void* HWND;
typedef void* HANDLE;
typedef void* HINSTANCE;
typedef void* HMODULE;
typedef void* HMENU;
typedef void* HICON;
typedef void* HBITMAP;
typedef void* HCURSOR;
typedef void* HFONT;
typedef void* HBRUSH;
typedef void* HDC;
typedef void* HGLOBAL;
typedef void* LPVOID;
typedef const void* LPCVOID;
typedef int BOOL;
typedef unsigned char BYTE;
typedef unsigned char UCHAR;
typedef unsigned short WORD;
typedef unsigned short USHORT;
typedef unsigned int UINT;
typedef unsigned int DWORD;   // 32-bit, as on Windows
typedef int INT;
typedef long LONG;
typedef unsigned long ULONG;
typedef int64_t LONGLONG;
typedef uint64_t ULONGLONG;
typedef intptr_t INT_PTR;
typedef uintptr_t UINT_PTR;
typedef intptr_t LONG_PTR;
typedef uintptr_t ULONG_PTR;
typedef uintptr_t DWORD_PTR;
typedef size_t SIZE_T;
typedef uintptr_t WPARAM;
typedef intptr_t LPARAM;
typedef intptr_t LRESULT;
typedef DWORD COLORREF;
typedef char CHAR;
typedef wchar_t WCHAR;
typedef wchar_t TCHAR;
typedef char* LPSTR;
typedef const char* LPCSTR;
typedef wchar_t* LPWSTR;
typedef const wchar_t* LPCWSTR;
typedef wchar_t* LPTSTR;
typedef const wchar_t* LPCTSTR;
typedef DWORD* LPDWORD;
typedef BOOL* LPBOOL;
typedef BYTE* LPBYTE;
typedef long HRESULT;

typedef struct tagRECT { LONG left, top, right, bottom; } RECT, *LPRECT;
typedef struct tagPOINT { LONG x, y; } POINT, *LPPOINT;
typedef struct tagSIZE { LONG cx, cy; } SIZE;

#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif
#ifndef NULL
#define NULL 0
#endif
#define MAX_PATH 260
#define _MAX_PATH 260
#define MAX_PATH_LEN 260

// two steps, as Windows does, so TEXT(SOME_MACRO) widens the macro's value
#define __TEXT(s) L##s
#define TEXT(s) __TEXT(s)
#define LOWORD(l) ((WORD)(((DWORD_PTR)(l)) & 0xffff))
#define HIWORD(l) ((WORD)((((DWORD_PTR)(l)) >> 16) & 0xffff))
#define LOBYTE(w) ((BYTE)(((DWORD_PTR)(w)) & 0xff))
#define HIBYTE(w) ((BYTE)((((DWORD_PTR)(w)) >> 8) & 0xff))
#define MAKELONG(a, b) ((LONG)(((WORD)(((DWORD_PTR)(a)) & 0xffff)) | ((DWORD)((WORD)(((DWORD_PTR)(b)) & 0xffff))) << 16))
#define MAKEWPARAM(l, h) ((WPARAM)(DWORD)MAKELONG(l, h))
#define MAKELPARAM(l, h) ((LPARAM)(DWORD)MAKELONG(l, h))
#define RGB(r, g, b) ((COLORREF)(((BYTE)(r) | ((WORD)((BYTE)(g)) << 8)) | (((DWORD)(BYTE)(b)) << 16)))
#define GetRValue(rgb) ((BYTE)(rgb))
#define GetGValue(rgb) ((BYTE)(((WORD)(rgb)) >> 8))
#define GetBValue(rgb) ((BYTE)((rgb) >> 16))

// ---------------------------------------------------------------- messages
#define WM_USER     0x0400
#define WM_COMMAND  0x0111
#define WM_NOTIFY   0x004E
#define WM_CLOSE    0x0010
#define WM_SETTEXT  0x000C

typedef struct tagNMHDR { HWND hwndFrom; UINT_PTR idFrom; UINT code; } NMHDR;

// Send a message to the Notepad++ handle (NPPM_*) or a Scintilla handle (SCI_*).
NPPL_EXTERN_C LRESULT SendMessageW(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
// Queued variant: delivered from the GTK main loop.
NPPL_EXTERN_C BOOL PostMessageW(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
#define SendMessage SendMessageW
#define SendMessageA SendMessageW
#define PostMessage PostMessageW

// ---------------------------------------------------------------- message boxes
#define MB_OK                0x00000000
#define MB_OKCANCEL          0x00000001
#define MB_ABORTRETRYIGNORE  0x00000002
#define MB_YESNOCANCEL       0x00000003
#define MB_YESNO             0x00000004
#define MB_RETRYCANCEL       0x00000005
#define MB_CANCELTRYCONTINUE 0x00000006
#define MB_ICONHAND          0x00000010
#define MB_ICONQUESTION      0x00000020
#define MB_ICONEXCLAMATION   0x00000030
#define MB_ICONASTERISK      0x00000040
#define MB_ICONERROR         MB_ICONHAND
#define MB_ICONSTOP          MB_ICONHAND
#define MB_ICONWARNING       MB_ICONEXCLAMATION
#define MB_ICONINFORMATION   MB_ICONASTERISK
#define MB_DEFBUTTON2        0x00000100
#define MB_APPLMODAL         0x00000000
#define MB_TASKMODAL         0x00002000
#define MB_SETFOREGROUND     0x00010000
#define MB_TOPMOST           0x00040000
#define IDOK     1
#define IDCANCEL 2
#define IDABORT  3
#define IDRETRY  4
#define IDIGNORE 5
#define IDTRYAGAIN 10
#define IDCONTINUE 11
#define IDYES    6
#define IDNO     7

NPPL_EXTERN_C int MessageBoxW(HWND parent, LPCWSTR text, LPCWSTR caption, UINT type);
NPPL_EXTERN_C int MessageBoxA(HWND parent, LPCSTR text, LPCSTR caption, UINT type);   // UTF-8 text
#define MessageBox MessageBoxW

// ---------------------------------------------------------------- strings (UTF-8 <-> wchar_t)
#define CP_ACP        0
#define CP_THREAD_ACP 3
#define CP_UTF8       65001
// Linux has no ANSI code page here: CP_ACP / CP_THREAD_ACP are treated as UTF-8.
NPPL_EXTERN_C int MultiByteToWideChar(UINT cp, DWORD flags, LPCSTR src, int srcLen, LPWSTR dst, int dstLen);
NPPL_EXTERN_C int WideCharToMultiByte(UINT cp, DWORD flags, LPCWSTR src, int srcLen, LPSTR dst, int dstLen, LPCSTR defChar, LPBOOL usedDef);

static inline LPWSTR lstrcpyW(LPWSTR d, LPCWSTR s) { return wcscpy(d, s); }
static inline LPWSTR lstrcpynW(LPWSTR d, LPCWSTR s, int n) { if (n <= 0) return d; wcsncpy(d, s, (size_t)n - 1); d[n - 1] = 0; return d; }
static inline LPWSTR lstrcatW(LPWSTR d, LPCWSTR s) { return wcscat(d, s); }
static inline int lstrlenW(LPCWSTR s) { return s ? (int)wcslen(s) : 0; }
static inline int lstrcmpW(LPCWSTR a, LPCWSTR b) { return wcscmp(a, b); }
static inline int lstrcmpiW(LPCWSTR a, LPCWSTR b) { return wcscasecmp(a, b); }
#define lstrcpy  lstrcpyW
#define lstrcpyn lstrcpynW
#define lstrcat  lstrcatW
#define lstrlen  lstrlenW
#define lstrcmp  lstrcmpW
#define lstrcmpi lstrcmpiW
#define _wcsicmp  wcscasecmp
#define _wcsnicmp wcsncasecmp
#define _stricmp  strcasecmp
#define _strnicmp strncasecmp
#define _wtoi(s)  ((int)wcstol((s), NULL, 10))
#define _itow(v, buf, radix) (swprintf((buf), 33, (radix) == 16 ? L"%x" : L"%d", (v)), (buf))
#define _itoa(v, buf, radix) (snprintf((buf), 33, (radix) == 16 ? "%x" : "%d", (v)), (buf))
#define _TRUNCATE ((size_t)-1)

// MSVC "secure" string functions (copy, always NUL-terminate, truncate when needed)
static inline int npp_wcsncpy_s(wchar_t* d, size_t n, const wchar_t* s, size_t count)
{
	if (!d || n == 0) return 22;
	size_t len = s ? wcslen(s) : 0;
	if (count != _TRUNCATE && count < len) len = count;
	if (len > n - 1) len = n - 1;
	if (len) wmemcpy(d, s, len);
	d[len] = 0;
	return 0;
}
static inline int npp_strncpy_s(char* d, size_t n, const char* s, size_t count)
{
	if (!d || n == 0) return 22;
	size_t len = s ? strlen(s) : 0;
	if (count != _TRUNCATE && count < len) len = count;
	if (len > n - 1) len = n - 1;
	if (len) memcpy(d, s, len);
	d[len] = 0;
	return 0;
}
#ifdef __cplusplus
static inline int wcscpy_s(wchar_t* d, size_t n, const wchar_t* s) { return npp_wcsncpy_s(d, n, s, _TRUNCATE); }
template <size_t N> static inline int wcscpy_s(wchar_t (&d)[N], const wchar_t* s) { return npp_wcsncpy_s(d, N, s, _TRUNCATE); }
static inline int wcsncpy_s(wchar_t* d, size_t n, const wchar_t* s, size_t c) { return npp_wcsncpy_s(d, n, s, c); }
template <size_t N> static inline int wcsncpy_s(wchar_t (&d)[N], const wchar_t* s, size_t c) { return npp_wcsncpy_s(d, N, s, c); }
static inline int wcscat_s(wchar_t* d, size_t n, const wchar_t* s) { size_t l = wcslen(d); return l < n ? npp_wcsncpy_s(d + l, n - l, s, _TRUNCATE) : 34; }
template <size_t N> static inline int wcscat_s(wchar_t (&d)[N], const wchar_t* s) { return wcscat_s(d, N, s); }
static inline int strcpy_s(char* d, size_t n, const char* s) { return npp_strncpy_s(d, n, s, _TRUNCATE); }
template <size_t N> static inline int strcpy_s(char (&d)[N], const char* s) { return npp_strncpy_s(d, N, s, _TRUNCATE); }
static inline int strncpy_s(char* d, size_t n, const char* s, size_t c) { return npp_strncpy_s(d, n, s, c); }
template <size_t N> static inline int strncpy_s(char (&d)[N], const char* s, size_t c) { return npp_strncpy_s(d, N, s, c); }
#else
#define wcscpy_s(d, n, s) npp_wcsncpy_s((d), (n), (s), _TRUNCATE)
#define wcsncpy_s(d, n, s, c) npp_wcsncpy_s((d), (n), (s), (c))
#define strcpy_s(d, n, s) npp_strncpy_s((d), (n), (s), _TRUNCATE)
#endif

// ---------------------------------------------------------------- .ini files
// Notepad++-style plugin settings files, via GLib key files. Paths may use '\' separators.
NPPL_EXTERN_C DWORD GetPrivateProfileStringW(LPCWSTR section, LPCWSTR key, LPCWSTR def, LPWSTR out, DWORD size, LPCWSTR file);
NPPL_EXTERN_C UINT GetPrivateProfileIntW(LPCWSTR section, LPCWSTR key, int def, LPCWSTR file);
NPPL_EXTERN_C BOOL WritePrivateProfileStringW(LPCWSTR section, LPCWSTR key, LPCWSTR value, LPCWSTR file);
#define GetPrivateProfileString GetPrivateProfileStringW
#define GetPrivateProfileInt GetPrivateProfileIntW
#define WritePrivateProfileString WritePrivateProfileStringW

// ---------------------------------------------------------------- misc
static inline DWORD GetTickCount(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (DWORD)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000); }
static inline ULONGLONG GetTickCount64(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (ULONGLONG)ts.tv_sec * 1000 + ts.tv_nsec / 1000000; }
static inline void Sleep(DWORD ms) { usleep((useconds_t)ms * 1000); }
static inline BOOL IsWindowUnicode(HWND) { return TRUE; }
static inline BOOL IsWindow(HWND h) { return h != NULL; }

// Cursors: a busy cursor is shown on the editor window while a plugin works.
#define IDC_ARROW ((LPCWSTR)32512)
#define IDC_WAIT  ((LPCWSTR)32514)
NPPL_EXTERN_C HCURSOR LoadCursorW(HINSTANCE, LPCWSTR id);
NPPL_EXTERN_C HCURSOR SetCursor(HCURSOR c);
#define LoadCursor LoadCursorW

// Window subclassing is not supported (plugins only see messages through beNotified/messageProc).
typedef LRESULT (CALLBACK* WNDPROC)(HWND, UINT, WPARAM, LPARAM);
#define GWLP_WNDPROC (-4)
#define GWL_WNDPROC  (-4)
static inline LONG_PTR SetWindowLongPtrW(HWND, int, LONG_PTR) { return 0; }
static inline LONG_PTR GetWindowLongPtrW(HWND, int) { return 0; }
static inline LRESULT CallWindowProcW(WNDPROC p, HWND h, UINT m, WPARAM w, LPARAM l) { return p ? p(h, m, w, l) : 0; }
#define SetWindowLongPtr SetWindowLongPtrW
#define GetWindowLongPtr GetWindowLongPtrW
#define CallWindowProc CallWindowProcW

// ---------------------------------------------------------------- modules, shell
// DllMain: sdk/src/dllmain.cpp (linked into every plugin) calls it with DLL_PROCESS_ATTACH
// when the .so is loaded and DLL_PROCESS_DETACH when it is unloaded, as Windows does.
#define DLL_PROCESS_DETACH 0
#define DLL_PROCESS_ATTACH 1
#define DLL_THREAD_ATTACH  2
#define DLL_THREAD_DETACH  3
// hModule may be the handle passed to DllMain or NULL (the editor executable).
NPPL_EXTERN_C DWORD GetModuleFileNameW(HMODULE hModule, LPWSTR buf, DWORD size);
#define GetModuleFileName GetModuleFileNameW

#define SW_HIDE 0
#define SW_SHOWNORMAL 1
#define SW_NORMAL 1
#define SW_SHOW 5
// Opens a URL, file or folder with the desktop's default application ("open" verb only).
NPPL_EXTERN_C HINSTANCE ShellExecuteW(HWND, LPCWSTR verb, LPCWSTR file, LPCWSTR params, LPCWSTR dir, int show);
#define ShellExecute ShellExecuteW

static inline HMENU GetMenu(HWND) { return NULL; }
static inline BOOL DisableThreadLibraryCalls(HMODULE) { return TRUE; }

// Shared libraries: LoadLibrary = dlopen of a .so path (or soname), GetProcAddress = dlsym.
typedef void (*FARPROC)(void);
static inline HMODULE LoadLibraryA(LPCSTR path) { return path ? dlopen(path, RTLD_NOW | RTLD_LOCAL) : NULL; }
static inline HMODULE LoadLibraryW(LPCWSTR path)
{
	if (!path) return NULL;
	char buf[4096];
	size_t n = wcstombs(buf, path, sizeof(buf) - 1);   // the editor runs with a UTF-8 locale
	if (n == (size_t)-1) return NULL;
	buf[n] = 0;
	return LoadLibraryA(buf);
}
static inline FARPROC GetProcAddress(HMODULE h, LPCSTR name) { return h ? (FARPROC)dlsym(h, name) : NULL; }
static inline BOOL FreeLibrary(HMODULE h) { return h && dlclose(h) == 0; }
#define LoadLibrary LoadLibraryW

// ---------------------------------------------------------------- files (paths may use '\')
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#define FILE_ATTRIBUTE_READONLY  0x00000001
#define FILE_ATTRIBUTE_HIDDEN    0x00000002
#define FILE_ATTRIBUTE_DIRECTORY 0x00000010
#define FILE_ATTRIBUTE_NORMAL    0x00000080
#define FILE_ATTRIBUTE_TEMPORARY 0x00000100
NPPL_EXTERN_C DWORD GetFileAttributesW(LPCWSTR path);
// The temporary directory with a trailing '/'; returns its length.
NPPL_EXTERN_C DWORD GetTempPathW(DWORD size, LPWSTR buf);
#define GetFileAttributes GetFileAttributesW
#define GetTempPath GetTempPathW

// File handles: CreateFileW/ReadFile/WriteFile/CloseHandle on POSIX file descriptors.
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define GENERIC_READ  0x80000000u
#define GENERIC_WRITE 0x40000000u
#define FILE_SHARE_READ   0x00000001
#define FILE_SHARE_WRITE  0x00000002
#define FILE_SHARE_DELETE 0x00000004
#define CREATE_NEW        1
#define CREATE_ALWAYS     2
#define OPEN_EXISTING     3
#define OPEN_ALWAYS       4
#define TRUNCATE_EXISTING 5
typedef union _LARGE_INTEGER { struct { DWORD LowPart; LONG HighPart; }; LONGLONG QuadPart; } LARGE_INTEGER;
typedef struct _SECURITY_ATTRIBUTES { DWORD nLength; LPVOID lpSecurityDescriptor; BOOL bInheritHandle; } SECURITY_ATTRIBUTES;
NPPL_EXTERN_C HANDLE CreateFileW(LPCWSTR path, DWORD access, DWORD share, SECURITY_ATTRIBUTES*, DWORD disposition, DWORD flags, HANDLE tmpl);
NPPL_EXTERN_C BOOL ReadFile(HANDLE h, LPVOID buf, DWORD n, LPDWORD read, LPVOID overlapped);
NPPL_EXTERN_C BOOL WriteFile(HANDLE h, LPCVOID buf, DWORD n, LPDWORD written, LPVOID overlapped);
NPPL_EXTERN_C BOOL CloseHandle(HANDLE h);
NPPL_EXTERN_C BOOL GetFileSizeEx(HANDLE h, LARGE_INTEGER* size);
NPPL_EXTERN_C BOOL DeleteFileW(LPCWSTR path);
NPPL_EXTERN_C BOOL CopyFileW(LPCWSTR from, LPCWSTR to, BOOL failIfExists);
NPPL_EXTERN_C BOOL CreateDirectoryW(LPCWSTR path, SECURITY_ATTRIBUTES*);
NPPL_EXTERN_C BOOL SetFileAttributesW(LPCWSTR path, DWORD attrs);   // READONLY -> chmod a-w
// MSVC _wfopen_s: UTF-8 path conversion, '\' separators accepted
NPPL_EXTERN_C int _wfopen_s(FILE** f, const wchar_t* path, const wchar_t* mode);
#define CreateFile CreateFileW
#define DeleteFile DeleteFileW
#define CopyFile CopyFileW
#define CreateDirectory CreateDirectoryW
#define SetFileAttributes SetFileAttributesW

// ---------------------------------------------------------------- timers
// SetTimer with a TIMERPROC (hwnd may be NULL): runs from the GTK main loop. Timers repeat
// until KillTimer, as on Windows.
#define WM_TIMER 0x0113
typedef void (CALLBACK* TIMERPROC)(HWND, UINT, UINT_PTR, DWORD);
NPPL_EXTERN_C UINT_PTR SetTimer(HWND hwnd, UINT_PTR id, UINT ms, TIMERPROC proc);
NPPL_EXTERN_C BOOL KillTimer(HWND hwnd, UINT_PTR id);

// Lets the GTK main loop run (plugins call this to keep the UI alive during long work); always
// reports that no Win32 message is waiting.
typedef struct tagMSG { HWND hwnd; UINT message; WPARAM wParam; LPARAM lParam; DWORD time; POINT pt; } MSG;
#define PM_NOREMOVE 0
#define PM_REMOVE   1
NPPL_EXTERN_C BOOL PeekMessageW(MSG* msg, HWND hwnd, UINT min, UINT max, UINT remove);
#define PeekMessage PeekMessageW

// ---------------------------------------------------------------- menus (by command id)
// HMENU values from NPPM_GETMENUHANDLE are accepted; items are found by command id (the plugin's
// FuncItem._cmdID or a Notepad++ IDM_* id). MF_BYPOSITION is not supported.
#define MF_BYCOMMAND  0x00000000
#define MF_BYPOSITION 0x00000400
#define MF_ENABLED    0x00000000
#define MF_GRAYED     0x00000001
#define MF_DISABLED   0x00000002
#define MF_UNCHECKED  0x00000000
#define MF_CHECKED    0x00000008
#define MF_STRING     0x00000000
#define MF_POPUP      0x00000010
#define MF_SEPARATOR  0x00000800
#define MFS_GRAYED    0x00000003
#define MFS_DISABLED  MFS_GRAYED
#define MFS_CHECKED   MF_CHECKED
#define MFS_ENABLED   MF_ENABLED
#define MIIM_STATE    0x00000001
#define MIIM_ID       0x00000002
#define MIIM_SUBMENU  0x00000004
#define MIIM_STRING   0x00000040
#define MIIM_FTYPE    0x00000100
typedef struct tagMENUITEMINFOW {
	UINT cbSize, fMask, fType, fState, wID;
	HMENU hSubMenu;
	HBITMAP hbmpChecked, hbmpUnchecked;
	ULONG_PTR dwItemData;
	LPWSTR dwTypeData;
	UINT cch;
	HBITMAP hbmpItem;
} MENUITEMINFOW, *LPMENUITEMINFOW;
NPPL_EXTERN_C BOOL EnableMenuItem(HMENU m, UINT id, UINT flags);
NPPL_EXTERN_C DWORD CheckMenuItem(HMENU m, UINT id, UINT flags);
NPPL_EXTERN_C UINT GetMenuState(HMENU m, UINT id, UINT flags);
NPPL_EXTERN_C BOOL GetMenuItemInfoW(HMENU m, UINT id, BOOL byPos, LPMENUITEMINFOW mi);
NPPL_EXTERN_C BOOL SetMenuItemInfoW(HMENU m, UINT id, BOOL byPos, const MENUITEMINFOW* mi);
static inline BOOL DrawMenuBar(HWND) { return TRUE; }
#define GetMenuItemInfo GetMenuItemInfoW
#define SetMenuItemInfo SetMenuItemInfoW

// ---------------------------------------------------------------- windows
// Scintilla handles and the Notepad++ handle are real; other Win32 windows don't exist.
NPPL_EXTERN_C BOOL IsWindowVisible(HWND h);
NPPL_EXTERN_C HWND SetFocus(HWND h);
NPPL_EXTERN_C BOOL GetWindowRect(HWND h, LPRECT r);   // screen coordinates
NPPL_EXTERN_C BOOL GetClientRect(HWND h, LPRECT r);
#define WM_APP          0x8000
#define WM_ERASEBKGND   0x0014
#define GWL_STYLE       (-16)
#define GWL_EXSTYLE     (-20)
#define GWLP_USERDATA   (-21)
#define WS_EX_LAYOUTRTL 0x00400000
#define SWP_NOSIZE      0x0001
#define SWP_NOMOVE      0x0002
#define SWP_NOZORDER    0x0004
#define SWP_FRAMECHANGED 0x0020
#define SWP_SHOWWINDOW  0x0040
#define SWP_HIDEWINDOW  0x0080
#define RDW_INVALIDATE  0x0001
#define RDW_UPDATENOW   0x0100
#define SM_SWAPBUTTON   23
#define LOGPIXELSX      88
#define LOGPIXELSY      90
#define MB_DEFBUTTON1   0x00000000
#define MB_DEFBUTTON3   0x00000200
#define MB_RTLREADING   0x00100000
#define BST_UNCHECKED   0
#define BST_CHECKED     1
#define BM_GETCHECK     0x00F0
#define BM_SETCHECK     0x00F1
#define VK_BACK   0x08
#define VK_TAB    0x09
#define VK_RETURN 0x0D
#define VK_SHIFT  0x10
#define VK_CONTROL 0x11
#define VK_MENU   0x12
#define VK_ESCAPE 0x1B
#define VK_SPACE  0x20
#define VK_PRIOR  0x21
#define VK_NEXT   0x22
#define VK_END    0x23
#define VK_HOME   0x24
#define VK_LEFT   0x25
#define VK_UP     0x26
#define VK_RIGHT  0x27
#define VK_DOWN   0x28
#define VK_INSERT 0x2D
#define VK_DELETE 0x2E
#define VK_F1     0x70
#define VK_ADD      0x6B
#define VK_SUBTRACT 0x6D
#define VK_OEM_PLUS  0xBB
#define VK_OEM_MINUS 0xBD
typedef void* HHOOK;
typedef NMHDR* LPNMHDR;
static inline BOOL UpdateWindow(HWND) { return TRUE; }
static inline BOOL InvalidateRect(HWND, const RECT*, BOOL) { return TRUE; }
static inline BOOL RedrawWindow(HWND, const RECT*, void*, UINT) { return TRUE; }
static inline BOOL ShowWindow(HWND, int) { return TRUE; }
static inline BOOL MoveWindow(HWND, int, int, int, int, BOOL) { return TRUE; }
static inline BOOL SetWindowPos(HWND, HWND, int, int, int, int, UINT) { return TRUE; }
static inline BOOL DestroyWindow(HWND) { return TRUE; }
static inline HWND GetDlgItem(HWND, int) { return NULL; }
static inline LRESULT SendDlgItemMessage(HWND, int, UINT, WPARAM, LPARAM) { return 0; }
static inline int GetWindowTextW(HWND, LPWSTR s, int n) { if (s && n > 0) s[0] = 0; return 0; }
static inline BOOL SetWindowTextW(HWND, LPCWSTR) { return TRUE; }
static inline int GetClassNameW(HWND, LPWSTR s, int n) { if (s && n > 0) s[0] = 0; return 0; }
typedef BOOL (CALLBACK* WNDENUMPROC)(HWND, LPARAM);
static inline BOOL EnumChildWindows(HWND, WNDENUMPROC, LPARAM) { return FALSE; }   // Notepad++'s Win32 children don't exist
#define GetWindowText GetWindowTextW
#define SetWindowText SetWindowTextW
#define GetClassName GetClassNameW

// Flashing, synthesised input: not done
typedef struct { UINT cbSize; HWND hwnd; DWORD dwFlags; UINT uCount; DWORD dwTimeout; } FLASHWINFO;
#define FLASHW_ALL 3
static inline BOOL FlashWindowEx(FLASHWINFO*) { return TRUE; }
#define INPUT_MOUSE 0
#define MOUSEEVENTF_LEFTUP  0x0004
#define MOUSEEVENTF_RIGHTUP 0x0010
typedef struct { LONG dx, dy; DWORD mouseData, dwFlags, time; ULONG_PTR dwExtraInfo; } MOUSEINPUT;
typedef struct { DWORD type; union { MOUSEINPUT mi; }; } INPUT;
static inline UINT SendInput(UINT, INPUT*, int) { return 0; }

// GDI: plugins only use these for DPI scaling and icons; a 96-dpi screen and no icons
static inline HDC GetDC(HWND) { return NULL; }
static inline int ReleaseDC(HWND, HDC) { return 1; }
static inline int GetDeviceCaps(HDC, int) { return 96; }
static inline int GetSystemMetrics(int) { return 0; }
static inline int MulDiv(int a, int b, int c) { return c ? (int)(((long long)a * b + (c > 0 ? c / 2 : -c / 2)) / c) : -1; }
static inline BOOL DeleteObject(void*) { return TRUE; }
static inline BOOL DestroyIcon(HICON) { return TRUE; }
static inline HBRUSH CreateSolidBrush(COLORREF) { return NULL; }
static inline int FillRect(HDC, const RECT*, HBRUSH) { return 1; }
#define IMAGE_BITMAP 0
#define IMAGE_ICON   1
#define LR_DEFAULTCOLOR     0x0000
#define LR_LOADTRANSPARENT  0x0020
#define LR_LOADMAP3DCOLORS  0x1000
#define MAKEINTRESOURCEW(i) ((LPWSTR)(ULONG_PTR)((WORD)(i)))
#define MAKEINTRESOURCE MAKEINTRESOURCEW
static inline HANDLE LoadImageW(HINSTANCE, LPCWSTR, UINT, int, int, UINT) { return NULL; }   // no Win32 resources
#define LoadImage LoadImageW

// GetModuleHandleExW(FROM_ADDRESS): the handle is an address inside the module (see GetModuleFileNameW)
#define GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT 0x00000002
#define GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS       0x00000004
static inline BOOL GetModuleHandleExW(DWORD, LPCWSTR addr, HMODULE* h) { if (h) *h = (HMODULE)addr; return TRUE; }

// ---------------------------------------------------------------- C runtime / string helpers
#define VOID void
#define ZeroMemory(p, n) memset((p), 0, (n))
#define _countof(a) (sizeof(a) / sizeof((a)[0]))
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define _wtol(s) wcstol((s), NULL, 10)
#define _snwprintf_s(buf, size, count, ...) swprintf((buf), (size), __VA_ARGS__)
#define _itow_s(v, buf, size, radix) (swprintf((buf), (size), (radix) == 16 ? L"%x" : L"%d", (v)), 0)
static inline LPWSTR CharLowerW(LPWSTR s)
{
	if ((ULONG_PTR)s < 0x10000) return (LPWSTR)(ULONG_PTR)towlower((wint_t)(ULONG_PTR)s);   // single character form
	for (wchar_t* p = s; *p; ++p) *p = (wchar_t)towlower(*p);
	return s;
}
static inline LPWSTR CharUpperW(LPWSTR s)
{
	if ((ULONG_PTR)s < 0x10000) return (LPWSTR)(ULONG_PTR)towupper((wint_t)(ULONG_PTR)s);
	for (wchar_t* p = s; *p; ++p) *p = (wchar_t)towupper(*p);
	return s;
}
static inline BOOL IsCharAlphaNumericW(WCHAR c) { return iswalnum((wint_t)c) != 0; }
static inline BOOL IsCharAlphaW(WCHAR c) { return iswalpha((wint_t)c) != 0; }
#define CharLower CharLowerW
#define CharUpper CharUpperW
#endif
