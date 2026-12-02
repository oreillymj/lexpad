// Windows version checks: report a current Windows (plugins use them to pick modern code paths)
#pragma once
#include "windows.h"
static inline BOOL IsWindowsVistaOrGreater(void) { return TRUE; }
static inline BOOL IsWindows7OrGreater(void) { return TRUE; }
static inline BOOL IsWindows8OrGreater(void) { return TRUE; }
static inline BOOL IsWindows10OrGreater(void) { return TRUE; }
