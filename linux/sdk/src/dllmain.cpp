// Calls the plugin's DllMain when the shared object is loaded/unloaded, as Windows does for a DLL.
// Linked into plugins that define DllMain (see plugins/common.sh: build_plugin ... DLLMAIN=1).
#include <windows.h>

BOOL APIENTRY DllMain(HANDLE hModule, DWORD reason, LPVOID reserved);

// Any address inside this .so identifies it (GetModuleFileName resolves it with dladdr).
static char s_moduleAnchor;

__attribute__((constructor)) static void npp_linux_dll_attach()
{
	DllMain((HANDLE)&s_moduleAnchor, DLL_PROCESS_ATTACH, NULL);
}

__attribute__((destructor)) static void npp_linux_dll_detach()
{
	DllMain((HANDLE)&s_moduleAnchor, DLL_PROCESS_DETACH, NULL);
}
