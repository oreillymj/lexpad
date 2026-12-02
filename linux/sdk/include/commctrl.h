// Common controls stand-in. Plugin UIs are rewritten in GTK; what's here lets plugin code that
// pokes at Notepad++'s own Win32 tab bar, toolbar and tooltips compile. Those windows don't
// exist on Linux (EnumChildWindows finds nothing), so the calls do nothing.
#pragma once
#include "windows.h"

// tree view item handle: a port defines struct _TREEITEM for its own tree model
typedef struct _TREEITEM* HTREEITEM;

#define WC_TABCONTROL    L"SysTabControl32"
#define TOOLBARCLASSNAME L"ToolbarWindow32"
#define TCS_MULTILINE    0x0200
#define TCS_VERTICAL     0x0080
#define TCIF_TEXT        0x0001
typedef struct tagTCITEMW { UINT mask; DWORD dwState, dwStateMask; LPWSTR pszText; int cchTextMax, iImage; LPARAM lParam; } TCITEMW, TCITEM;
static inline int TabCtrl_GetItemCount(HWND) { return 0; }
static inline int TabCtrl_GetCurSel(HWND) { return -1; }
static inline BOOL TabCtrl_GetItem(HWND, int, TCITEMW*) { return FALSE; }
static inline BOOL TabCtrl_SetItem(HWND, int, TCITEMW*) { return FALSE; }
static inline void TabCtrl_SetCurFocus(HWND, int) {}

#define TB_ENABLEBUTTON (WM_USER + 1)
#define TB_GETTOOLTIPS  (WM_USER + 35)
#define TTM_GETTOOLINFO (WM_USER + 53)
#define TTM_SETTOOLINFO (WM_USER + 54)
typedef struct tagTOOLINFOW { UINT cbSize, uFlags; HWND hwnd; UINT_PTR uId; RECT rect; HINSTANCE hinst; LPWSTR lpszText; LPARAM lParam; void* lpReserved; } TTTOOLINFOW, TOOLINFOW;
#define PBM_SETRANGE (WM_USER + 1)
#define PBM_SETPOS   (WM_USER + 2)
