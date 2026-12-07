// ============================================================================
//  dllmain.cpp - module entry points (DllMain, InitDll, ExitDll,
//  GetPluginFactory)
// ============================================================================
#include "shell.h"

#include <windows.h>

HMODULE gModule = nullptr;

extern "C" __declspec(dllexport)
bool InitDll() {
    return GetShellPluginFactory() != nullptr;
}

extern "C" __declspec(dllexport)
void ExitDll() {
    ReleaseShellFactory();
}

// Standard VST3 entry: the host obtains the factory from here.
extern "C" __declspec(dllexport)
IPluginFactory *GetPluginFactory() {
    return GetShellPluginFactory();
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID /*reserved*/) {
    if (reason == DLL_PROCESS_ATTACH) {
        gModule = hModule;
        DisableThreadLibraryCalls(hModule);
    }
    return TRUE;
}
