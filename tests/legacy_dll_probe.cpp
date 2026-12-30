// Synthetic fixture only; never installed in the game.
#include <Windows.h>
#include <cstdint>
struct Info{const char* id;const char* name;const char* author;const char* version;const char* description;};
extern "C" __declspec(dllexport) const Info* DQB2Mod_GetInfo(){
    static const Info info{"legacy_probe","Legacy probe","Test","1.0.0","Synthetic test"};
    return &info;
}
extern "C" __declspec(dllexport) void DQB2Mod_OnEnable(){SetEnvironmentVariableW(L"DQB2_PROBE_ENABLED",L"yes");}
extern "C" __declspec(dllexport) void DQB2Mod_OnDisable(){SetEnvironmentVariableW(L"DQB2_PROBE_ENABLED",L"no");}
BOOL WINAPI DllMain(HINSTANCE,DWORD reason,LPVOID){
    if(reason==DLL_PROCESS_ATTACH)SetEnvironmentVariableW(L"DQB2_PROBE_ATTACHED",L"yes");
    return TRUE;
}
