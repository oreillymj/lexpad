// tchar.h stand-in for Notepad++ for Linux plugins: TCHAR is wchar_t (UNICODE build).
#pragma once
#include "windows.h"
#define _T(s) __TEXT(s)
#define _TEXT(s) __TEXT(s)
#define _tcslen    wcslen
#define _tcscpy    wcscpy
#define _tcsncpy   wcsncpy
#define _tcscat    wcscat
#define _tcscmp    wcscmp
#define _tcsncmp   wcsncmp
#define _tcsicmp   wcscasecmp
#define _tcsnicmp  wcsncasecmp
#define _tcschr    wcschr
#define _tcsrchr   wcsrchr
#define _tcsstr    wcsstr
#define _tcstol    wcstol
#define _tcstoul   wcstoul
#define _ttoi(s)   ((int)wcstol((s), NULL, 10))
#define _stprintf  swprintf
#define _sntprintf swprintf
#define _tcscpy_s  wcscpy_s
#define _tcscat_s  wcscat_s
#define _istspace  iswspace
#define _istdigit  iswdigit
#define _istalpha  iswalpha
#define _totlower  towlower
#define _totupper  towupper
