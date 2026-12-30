// Toggleable Byte-Patch External Plugin Skeleton (e.g., for converting an Unlock FPS mod)
// Build as a 64-bit DLL and drop into: <DQB2>\mods\UnlockFPS.dll
//
// Why this pattern is safe & community-friendly:
//  1. Never conflicts with dinput8.dll (loaded as a plugin BY DQB2 Mod Manager!).
//  2. Verifies exact expected vanilla bytes before patching (never blind-patches!).
//  3. Saves original bytes and cleanly restores them in DQB2Mod_OnDisable() so players
//     can toggle the mod ON/OFF right from the Title Screen or [F1] Mod Manager!
//
// NOTE: Fill in the verified DQB2_EU.exe RVA / signature + patch bytes from your
//       chosen FPS unlock research (with the original author's permission if porting).
//       For DXGI VSync SyncInterval=0, see Part 4 of MODDING_AND_LOCALIZATION_GUIDE.md.

#include <Windows.h>
#include <cstdint>
#include <cstring>
#include <vector>

struct ExternalModInfo {
    const char* id;
    const char* name;
    const char* author;
    const char* version;
    const char* description;
};

namespace {

ExternalModInfo g_info = {
    "unlock_fps_community",
    "Unlock FPS (Template)",
    "Community",
    "1.0.0",
    "Toggleable external plugin skeleton demonstrating safe OnEnable/OnDisable memory patch & restore."
};

struct BytePatch {
    uintptr_t            rva = 0;          // Offset from DQB2_EU.exe module base
    std::vector<uint8_t> expectedOriginal; // Verified vanilla bytes (checked before patching!)
    std::vector<uint8_t> patchedBytes;     // Replacement bytes when enabled
    std::vector<uint8_t> savedBackup;      // Captured original bytes for clean restore
    bool                 applied = false;
};

// TODO: Populate with verified RVA + expected vanilla bytes + replacement bytes
std::vector<BytePatch> g_patches = {
    // Example entry (disabled while rva == 0):
    // { 0x0000000, { 0x90, 0x90 }, { 0x90, 0x90 }, {}, false },
};

bool SafeReadBytes(uintptr_t addr, void* dst, size_t len) {
    __try {
        std::memcpy(dst, reinterpret_cast<const void*>(addr), len);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SafeWritePatch(uintptr_t addr, const uint8_t* src, size_t len) {
    DWORD oldProt = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(addr), len, PAGE_EXECUTE_READWRITE, &oldProt)) {
        return false;
    }
    bool ok = false;
    __try {
        std::memcpy(reinterpret_cast<void*>(addr), src, len);
        FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(addr), len);
        ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }
    DWORD dummy = 0;
    VirtualProtect(reinterpret_cast<void*>(addr), len, oldProt, &dummy);
    return ok;
}

} // namespace

extern "C" {

__declspec(dllexport) const ExternalModInfo* DQB2Mod_GetInfo() {
    return &g_info;
}

__declspec(dllexport) void DQB2Mod_OnEnable() {
    const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!base) return;

    for (auto& p : g_patches) {
        if (p.applied || p.rva == 0 || p.expectedOriginal.empty() ||
            p.expectedOriginal.size() != p.patchedBytes.size()) {
            continue;
        }
        const uintptr_t addr = base + p.rva;
        std::vector<uint8_t> live(p.expectedOriginal.size());
        if (!SafeReadBytes(addr, live.data(), live.size())) continue;
        if (live != p.expectedOriginal) continue; // Safety guard: signature mismatch -> skip!

        p.savedBackup = live;
        if (SafeWritePatch(addr, p.patchedBytes.data(), p.patchedBytes.size())) {
            p.applied = true;
        }
    }
}

__declspec(dllexport) void DQB2Mod_OnDisable() {
    const uintptr_t base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!base) return;

    for (auto& p : g_patches) {
        if (!p.applied || p.savedBackup.empty()) continue;
        if (SafeWritePatch(base + p.rva, p.savedBackup.data(), p.savedBackup.size())) {
            p.applied = false;
        }
    }
}

} // extern "C"

BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hInst);
    }
    return TRUE;
}
