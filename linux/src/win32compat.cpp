// Win32 stand-ins for plugins: files, timers and the message pump (see sdk/include).
// Window and menu stand-ins are in plugins.cpp, next to the views and plugin menus they act on.
#include "app.h"
#include "windows.h"
#include "shlwapi.h"
#include <glib/gstdio.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <map>

static_assert(sizeof(wchar_t) == 4, "wchar_t is assumed to be UCS-4");

// wide path -> UTF-8 file name, '\' separators accepted
static std::string fs_path(LPCWSTR w)
{
	if (!w) return {};
	gchar* s = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(w), -1, nullptr, nullptr, nullptr);
	std::string r = s ? s : "";
	g_free(s);
	for (char& c : r)
		if (c == '\\') c = '/';
	return r;
}

// ---------------------------------------------------------------- files
// A HANDLE is the file descriptor + 1, so that descriptor 0 is not mistaken for NULL
static int fd_of(HANDLE h) { return (int)(intptr_t)h - 1; }

extern "C" HANDLE CreateFileW(LPCWSTR path, DWORD access, DWORD, SECURITY_ATTRIBUTES*, DWORD disposition, DWORD, HANDLE)
{
	int flags = (access & GENERIC_WRITE) ? ((access & GENERIC_READ) ? O_RDWR : O_WRONLY) : O_RDONLY;
	switch (disposition) {
	case CREATE_NEW: flags |= O_CREAT | O_EXCL; break;
	case CREATE_ALWAYS: flags |= O_CREAT | O_TRUNC; break;
	case OPEN_ALWAYS: flags |= O_CREAT; break;
	case TRUNCATE_EXISTING: flags |= O_TRUNC; break;
	default: break;   // OPEN_EXISTING
	}
	int fd = g_open(fs_path(path).c_str(), flags | O_CLOEXEC, 0644);
	return fd < 0 ? INVALID_HANDLE_VALUE : (HANDLE)(intptr_t)(fd + 1);
}

extern "C" BOOL ReadFile(HANDLE h, LPVOID buf, DWORD n, LPDWORD readCount, LPVOID)
{
	ssize_t r = read(fd_of(h), buf, n);
	if (readCount) *readCount = r > 0 ? (DWORD)r : 0;
	return r >= 0;
}

extern "C" BOOL WriteFile(HANDLE h, LPCVOID buf, DWORD n, LPDWORD written, LPVOID)
{
	size_t done = 0;
	while (done < n) {
		ssize_t r = write(fd_of(h), static_cast<const char*>(buf) + done, n - done);
		if (r <= 0) break;
		done += (size_t)r;
	}
	if (written) *written = (DWORD)done;
	return done == n;
}

extern "C" BOOL CloseHandle(HANDLE h)
{
	return h && h != INVALID_HANDLE_VALUE && close(fd_of(h)) == 0;
}

extern "C" BOOL GetFileSizeEx(HANDLE h, LARGE_INTEGER* size)
{
	struct stat st;
	if (fstat(fd_of(h), &st) != 0) return FALSE;
	if (size) size->QuadPart = st.st_size;
	return TRUE;
}

extern "C" BOOL DeleteFileW(LPCWSTR path) { return g_unlink(fs_path(path).c_str()) == 0; }

extern "C" BOOL CopyFileW(LPCWSTR from, LPCWSTR to, BOOL failIfExists)
{
	std::string dst = fs_path(to);
	if (failIfExists && g_file_test(dst.c_str(), G_FILE_TEST_EXISTS)) return FALSE;
	gchar* buf = nullptr;
	gsize len = 0;
	if (!g_file_get_contents(fs_path(from).c_str(), &buf, &len, nullptr)) return FALSE;
	gboolean ok = g_file_set_contents(dst.c_str(), buf, (gssize)len, nullptr);
	g_free(buf);
	return ok;
}

extern "C" BOOL CreateDirectoryW(LPCWSTR path, SECURITY_ATTRIBUTES*) { return g_mkdir(fs_path(path).c_str(), 0755) == 0; }

extern "C" BOOL SetFileAttributesW(LPCWSTR path, DWORD attrs)
{
	std::string p = fs_path(path);
	struct stat st;
	if (g_stat(p.c_str(), &st) != 0) return FALSE;
	mode_t m = st.st_mode;
	if (attrs & FILE_ATTRIBUTE_READONLY) m &= ~(mode_t)(S_IWUSR | S_IWGRP | S_IWOTH);
	else m |= S_IWUSR;
	return g_chmod(p.c_str(), (int)(m & 07777)) == 0;
}

extern "C" int _wfopen_s(FILE** f, const wchar_t* path, const wchar_t* mode)
{
	if (!f) return EINVAL;
	std::string m = fs_path(mode);
	m.erase(std::remove(m.begin(), m.end(), ','), m.end());
	if (size_t ccs = m.find("ccs="); ccs != std::string::npos) m.erase(ccs);   // encodings: plugins pass UTF-8 bytes
	*f = g_fopen(fs_path(path).c_str(), m.c_str());
	return *f ? 0 : errno;
}

extern "C" BOOL PathFileExistsW(LPCWSTR p) { return p && g_file_test(fs_path(p).c_str(), G_FILE_TEST_EXISTS); }
extern "C" BOOL PathIsDirectoryW(LPCWSTR p) { return p && g_file_test(fs_path(p).c_str(), G_FILE_TEST_IS_DIR); }

// ---------------------------------------------------------------- timers
struct TimerInfo { HWND hwnd; UINT_PTR id; TIMERPROC proc; guint source; };
static std::map<std::pair<HWND, UINT_PTR>, TimerInfo*> g_timers;
static UINT_PTR g_nextTimerId = 0x7000;

static gboolean timer_fired(gpointer p)
{
	auto* t = static_cast<TimerInfo*>(p);
	HWND h = t->hwnd;
	UINT_PTR id = t->id;
	TIMERPROC proc = t->proc;
	if (proc) proc(h, WM_TIMER, id, (DWORD)(g_get_monotonic_time() / 1000));
	// the callback may have killed (and freed) this timer
	return g_timers.count({h, id}) ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
}

extern "C" BOOL KillTimer(HWND hwnd, UINT_PTR id)
{
	auto it = g_timers.find({hwnd, id});
	if (it == g_timers.end()) return FALSE;
	g_source_remove(it->second->source);
	delete it->second;
	g_timers.erase(it);
	return TRUE;
}

extern "C" UINT_PTR SetTimer(HWND hwnd, UINT_PTR id, UINT ms, TIMERPROC proc)
{
	if (!hwnd) id = ++g_nextTimerId;   // as on Windows, a window-less timer gets a new id
	else KillTimer(hwnd, id);          // re-setting an existing timer replaces it
	auto* t = new TimerInfo{hwnd, id, proc, 0};
	t->source = g_timeout_add(ms ? ms : 1, timer_fired, t);
	g_timers[{hwnd, id}] = t;
	return id;
}

// ---------------------------------------------------------------- message pump
extern "C" BOOL PeekMessageW(MSG* msg, HWND, UINT, UINT, UINT)
{
	// run pending GTK events so the window stays responsive during long plugin work
	for (int i = 0; i < 100 && gtk_events_pending(); ++i) gtk_main_iteration_do(FALSE);
	if (msg) memset(msg, 0, sizeof *msg);
	return FALSE;
}
