// Visual styles: GTK themes the plugin UI; nothing to do
#pragma once
#include "windows.h"
static inline HRESULT SetWindowTheme(HWND, LPCWSTR, LPCWSTR) { return 0; }
static inline BOOL IsAppThemed(void) { return TRUE; }
