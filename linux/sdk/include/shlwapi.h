// Shell path functions for Notepad++ for Linux plugins. Both '/' and '\' count as separators;
// new separators are written as '/'. Buffers are assumed to be MAX_PATH characters, as on Windows.
#pragma once
#include "windows.h"

static inline BOOL npp_is_sep(wchar_t c) { return c == L'/' || c == L'\\'; }

static inline LPWSTR PathFindFileNameW(LPCWSTR p)
{
	LPCWSTR r = p;
	for (LPCWSTR s = p; s && *s; ++s)
		if (npp_is_sep(*s) && s[1]) r = s + 1;
	return (LPWSTR)r;
}

static inline LPWSTR PathFindExtensionW(LPCWSTR p)
{
	LPCWSTR name = PathFindFileNameW(p);
	LPCWSTR dot = NULL;
	for (LPCWSTR s = name; *s; ++s)
		if (*s == L'.') dot = s;
	return (LPWSTR)(dot ? dot : name + wcslen(name));
}

static inline void PathRemoveExtensionW(LPWSTR p)
{
	LPWSTR e = PathFindExtensionW(p);
	if (e && *e) *e = 0;
}

static inline BOOL PathRemoveFileSpecW(LPWSTR p)
{
	if (!p || !*p) return FALSE;
	LPWSTR last = NULL;
	for (LPWSTR s = p; *s; ++s)
		if (npp_is_sep(*s)) last = s;
	if (!last) { *p = 0; return TRUE; }
	if (last == p) { if (p[1]) { p[1] = 0; return TRUE; } return FALSE; }   // keep the root "/"
	*last = 0;
	return TRUE;
}

static inline BOOL PathRemoveFileSpecA(LPSTR p)
{
	if (!p || !*p) return FALSE;
	LPSTR last = NULL;
	for (LPSTR s = p; *s; ++s)
		if (*s == '/' || *s == '\\') last = s;
	if (!last) { *p = 0; return TRUE; }
	if (last == p) { if (p[1]) { p[1] = 0; return TRUE; } return FALSE; }
	*last = 0;
	return TRUE;
}

static inline BOOL PathIsRelativeW(LPCWSTR p) { return !(p && (npp_is_sep(p[0]) || (p[0] && p[1] == L':'))); }

static inline BOOL PathAppendW(LPWSTR p, LPCWSTR more)
{
	if (!p || !more) return FALSE;
	while (npp_is_sep(*more)) ++more;
	size_t n = wcslen(p);
	if (n && !npp_is_sep(p[n - 1]) && *more) { if (n + 1 >= MAX_PATH) return FALSE; p[n++] = L'/'; p[n] = 0; }
	if (n + wcslen(more) >= MAX_PATH) return FALSE;
	wcscat(p, more);
	return TRUE;
}

static inline LPWSTR PathCombineW(LPWSTR dst, LPCWSTR dir, LPCWSTR file)
{
	if (!dst) return NULL;
	wchar_t tmp[MAX_PATH] = {0};
	if (file && !PathIsRelativeW(file)) wcsncpy(tmp, file, MAX_PATH - 1);
	else {
		if (dir) wcsncpy(tmp, dir, MAX_PATH - 1);
		if (file) PathAppendW(tmp, file);
	}
	wcscpy(dst, tmp);
	return dst;
}

// Resolves "." and ".." segments
static inline BOOL PathCanonicalizeW(LPWSTR dst, LPCWSTR src)
{
	if (!dst || !src) return FALSE;
	wchar_t out[MAX_PATH] = {0};
	size_t len = 0;
	BOOL abs = npp_is_sep(src[0]);
	if (abs) out[len++] = L'/';
	LPCWSTR s = src;
	while (*s) {
		while (npp_is_sep(*s)) ++s;
		LPCWSTR e = s;
		while (*e && !npp_is_sep(*e)) ++e;
		size_t seg = (size_t)(e - s);
		if (seg == 1 && s[0] == L'.') { /* skip */ }
		else if (seg == 2 && s[0] == L'.' && s[1] == L'.') {
			while (len > (abs ? 1u : 0u) && out[len - 1] == L'/') --len;
			while (len > (abs ? 1u : 0u) && out[len - 1] != L'/') --len;
		} else if (seg) {
			if (len && out[len - 1] != L'/') out[len++] = L'/';
			if (len + seg >= MAX_PATH) return FALSE;
			wmemcpy(out + len, s, seg);
			len += seg;
		}
		s = e;
	}
	out[len] = 0;
	wcscpy(dst, len ? out : L"/");
	return TRUE;
}

static inline BOOL PathIsRootW(LPCWSTR p)
{
	if (!p) return FALSE;
	if (npp_is_sep(p[0]) && !p[1]) return TRUE;
	return p[0] && p[1] == L':' && (!p[2] || (npp_is_sep(p[2]) && !p[3]));
}

// These look at the file system (implemented by the editor)
NPPL_EXTERN_C BOOL PathFileExistsW(LPCWSTR p);
NPPL_EXTERN_C BOOL PathIsDirectoryW(LPCWSTR p);

#define PathFindFileName PathFindFileNameW
#define PathFindExtension PathFindExtensionW
#define PathRemoveExtension PathRemoveExtensionW
#define PathRemoveFileSpec PathRemoveFileSpecW
#define PathAppend PathAppendW
#define PathCombine PathCombineW
#define PathCanonicalize PathCanonicalizeW
#define PathIsRoot PathIsRootW
#define PathIsRelative PathIsRelativeW
#define PathFileExists PathFileExistsW
#define PathIsDirectory PathIsDirectoryW
