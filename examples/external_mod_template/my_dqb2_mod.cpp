// Minimal External Plugin Template for DQB2 Mod Manager
// Build into a 64-bit DLL alongside manifest.json in <DQB2>\mods\ExampleCommunity\
//
// The manifest is discovered without executing native code. The player must
// explicitly enable trusted plugins; loose DLL files are ignored.

#include <Windows.h>
#include <cstdint>

struct ExternalModInfo {
    const char* id;
    const char* name;
    const char* author;
    const char* version;
    const char* description;
};

namespace {

ExternalModInfo g_info = {
    "example_community_mod",
    "Example Community Plugin",
    "YourName",
    "1.0.0",
    "Sample external C++ DLL plugin, explicitly enabled from a manifest."
};

bool g_enabled = false;

} // namespace

extern "C" {

__declspec(dllexport) const ExternalModInfo* DQB2Mod_GetInfo() {
    return &g_info;
}

__declspec(dllexport) void DQB2Mod_OnEnable() {
    g_enabled = true;
    // Install hooks or apply safe, reversible runtime patches here!
}

__declspec(dllexport) void DQB2Mod_OnDisable() {
    if (!g_enabled) return;
    g_enabled = false;
    // ALWAYS unhook or restore original bytes cleanly when disabled!
}

__declspec(dllexport) void DQB2Mod_OnTick(
    float dt,
    uintptr_t worldBase,
    uintptr_t npcTableBase,
    uint32_t npcStride) {
    (void)dt;
    (void)npcTableBase;
    (void)npcStride;
    if (!g_enabled || worldBase == 0) return;

    // Example (read-only): read current TimeOfDay (0.0f .. 1200.0f) at WorldBase + 0x7E57C8
    // Always wrap raw game memory reads in a tiny __try/__except helper!
}

} // extern "C"

BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hInst);
    }
    return TRUE;
}
