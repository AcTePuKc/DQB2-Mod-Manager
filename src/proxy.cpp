#include <Windows.h>
#include <unknwn.h>
#include <atomic>
#include <cstring>
#include <string>
#include "MinHook.h"
#include "logger.h"
#include "overlay.h"
#include "archive_trace.h"

namespace {

HMODULE g_realDInput8 = nullptr;

using DirectInput8Create_t = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
using DllCanUnloadNow_t    = HRESULT(WINAPI*)();
using DllGetClassObject_t  = HRESULT(WINAPI*)(REFCLSID, REFIID, LPVOID*);
using DllRegisterServer_t  = HRESULT(WINAPI*)();
using DllUnregisterServer_t = HRESULT(WINAPI*)();

DirectInput8Create_t  g_DirectInput8Create  = nullptr;
DllCanUnloadNow_t     g_DllCanUnloadNow     = nullptr;
DllGetClassObject_t   g_DllGetClassObject   = nullptr;
DllRegisterServer_t   g_DllRegisterServer   = nullptr;
DllUnregisterServer_t g_DllUnregisterServer = nullptr;

INIT_ONCE g_loadOnce = INIT_ONCE_STATIC_INIT;

// Exact DirectInput8 GUIDs for system keyboard & mouse (from Windows SDK dinput.h)
// We NEVER suppress gamepads — ONLY keyboard & mouse while our interactive mod window is open in-game!
static constexpr GUID kGuidSysMouse      = { 0x6F1D2B60, 0xD5A0, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
static constexpr GUID kGuidSysKeyboard   = { 0x6F1D2B61, 0xD5A0, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
static constexpr GUID kGuidSysMouseEm    = { 0x6F1D2B80, 0xD5A0, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
static constexpr GUID kGuidSysKeyboardEm = { 0x6F1D2B82, 0xD5A0, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };

using DI8_CreateDevice_t        = HRESULT(STDMETHODCALLTYPE*)(void*, REFGUID, void**, LPUNKNOWN);
using DIDev8_Acquire_t          = HRESULT(STDMETHODCALLTYPE*)(void*);
using DIDev8_Unacquire_t        = HRESULT(STDMETHODCALLTYPE*)(void*);
using DIDev8_GetState_t         = HRESULT(STDMETHODCALLTYPE*)(void*, DWORD, LPVOID);
using DIDev8_GetData_t          = HRESULT(STDMETHODCALLTYPE*)(void*, DWORD, LPVOID, LPDWORD, DWORD);
using DIDev8_SetCoopLevel_t     = HRESULT(STDMETHODCALLTYPE*)(void*, HWND, DWORD);

DI8_CreateDevice_t    g_oCreateDevice        = nullptr;
DIDev8_Acquire_t      g_oAcquire             = nullptr;
DIDev8_Unacquire_t    g_oUnacquire           = nullptr;
DIDev8_GetState_t     g_oGetDeviceState      = nullptr;
DIDev8_GetData_t      g_oGetDeviceData       = nullptr;
DIDev8_SetCoopLevel_t g_oSetCooperativeLevel = nullptr;

std::atomic<bool> g_diCreateHooked{ false };
std::atomic<bool> g_diDevHooked{ false };

constexpr size_t kMaxTrackedDevices = 32;
struct TrackedDiDevice {
    void* ptr = nullptr;
    bool  isKeyboard = false;
    HWND  savedHwnd = nullptr;
    DWORD savedFlags = 0;
};
TrackedDiDevice g_kbMouseDevices[kMaxTrackedDevices] = {};
std::atomic<size_t> g_kbMouseDeviceCount{ 0 };
// Tracks DirectInput keyboard scan codes delivered as DOWN via buffered GetDeviceData so we can emit clean UP events when modals open!
std::atomic<uint8_t> g_diKbDownSent[256] = {};

void TrackKbMouseDevice(void* dev, bool isKb) {
    if (!dev) return;
    size_t n = g_kbMouseDeviceCount.load();
    for (size_t i = 0; i < n && i < kMaxTrackedDevices; ++i) {
        if (g_kbMouseDevices[i].ptr == dev) {
            g_kbMouseDevices[i].isKeyboard = isKb;
            return;
        }
    }
    if (n < kMaxTrackedDevices) {
        g_kbMouseDevices[n].ptr = dev;
        g_kbMouseDevices[n].isKeyboard = isKb;
        g_kbMouseDevices[n].savedHwnd = nullptr;
        g_kbMouseDevices[n].savedFlags = 0;
        g_kbMouseDeviceCount.store(n + 1);
        DQB2Log::Write("DirectInput: tracked %s device (%zu total)",isKb?"keyboard":"mouse",n+1);
    }
}

TrackedDiDevice* FindTrackedDevice(void* dev) {
    size_t n = g_kbMouseDeviceCount.load();
    for (size_t i = 0; i < n && i < kMaxTrackedDevices; ++i) {
        if (g_kbMouseDevices[i].ptr == dev) {
            return &g_kbMouseDevices[i];
        }
    }
    return nullptr;
}

bool LookupKbMouseDevice(void* dev, bool& outIsKb) {
    TrackedDiDevice* d = FindTrackedDevice(dev);
    if (!d) return false;
    outIsKb = d->isKeyboard;
    return true;
}

void SafeUnacquireDevice(void* dev) {
    if (!dev || !g_oUnacquire) return;
    __try {
        g_oUnacquire(dev);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SafeAcquireDevice(void* dev) {
    if (!dev || !g_oAcquire) return;
    __try {
        g_oAcquire(dev);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void SafeSetCoopLevel(void* dev, HWND hwnd, DWORD flags) {
    if (!dev || !g_oSetCooperativeLevel || !hwnd || flags == 0) return;
    __try {
        g_oSetCooperativeLevel(dev, hwnd, flags);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

HRESULT STDMETHODCALLTYPE hkAcquire(void* self) {
    bool isKb = false;
    if (DQB2Overlay::ShouldCaptureGameInput() && LookupKbMouseDevice(self, isKb) && !isKb) {
        // Keep MOUSE unacquired while [H]/[J]/[F1]/Succession modal is open so cursor stays unlocked!
        // Keep KEYBOARD acquired so DirectInput never loses key-up state!
        return S_OK;
    }
    return g_oAcquire(self);
}

HRESULT STDMETHODCALLTYPE hkSetCooperativeLevel(void* self, HWND hwnd, DWORD dwFlags) {
    if (TrackedDiDevice* d = FindTrackedDevice(self)) {
        // Remember DQB2's exact native cooperative level (e.g. DISCL_EXCLUSIVE | DISCL_FOREGROUND)
        // so normal gameplay hides the cursor 100% natively!
        d->savedHwnd = hwnd;
        d->savedFlags = dwFlags;

        // Only downgrade EXCLUSIVE -> NONEXCLUSIVE on MOUSE while a mod menu is CURRENTLY open!
        if (!d->isKeyboard && DQB2Overlay::ShouldCaptureGameInput() && (dwFlags & 0x01u) != 0) {
            dwFlags = (dwFlags & ~0x01u) | 0x02u;
        }
    }
    return g_oSetCooperativeLevel(self, hwnd, dwFlags);
}

HRESULT STDMETHODCALLTYPE hkGetDeviceState(void* self, DWORD cbData, LPVOID lpvData) {
    bool isKb = false;
    const bool tracked = LookupKbMouseDevice(self, isKb);
    if (tracked && DQB2Overlay::ShouldCaptureGameInput()) {
        if (lpvData && cbData > 0) std::memset(lpvData, 0, cbData);
        return S_OK;
    }
    HRESULT hr = g_oGetDeviceState(self, cbData, lpvData);
    if (SUCCEEDED(hr) && tracked && isKb && cbData == 256 && lpvData) {
        unsigned char* keys = static_cast<unsigned char*>(lpvData);
        // Prevent DIK_X (0x2D) from reaching DQB2 when closing a mod menu/chat box!
        if (DQB2Overlay::ShouldSuppressCloseKey()) keys[0x2D] = 0;
        // Prevent DIK_T (0x14) from opening DQB2's Emotes menu when interacting with a nearby NPC/grave!
        if (DQB2Overlay::ShouldSuppressTalkKey())  keys[0x14] = 0;
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE hkGetDeviceData(void* self, DWORD cbObjectData, LPVOID rgdod, LPDWORD pdwInOut, DWORD dwFlags) {
    bool isKb = false;
    const bool tracked = LookupKbMouseDevice(self, isKb);
    if (tracked && DQB2Overlay::ShouldCaptureGameInput()) {
        // Drain real DirectInput buffer silently so old key presses never replay after the modal closes!
        if (g_oGetDeviceData && isKb) {
            DWORD drainCount = INFINITE;
            g_oGetDeviceData(self, cbObjectData, nullptr, &drainCount, 0);
        }
        // Synthesize clean Key-UP buffered records for any DirectInput keys that were DOWN before the modal opened!
        if (isKb && rgdod && pdwInOut && *pdwInOut > 0 && cbObjectData >= 16) {
            const DWORD cap = *pdwInOut;
            DWORD emitted = 0;
            unsigned char* bytes = static_cast<unsigned char*>(rgdod);
            const DWORD ts = GetTickCount();
            for (DWORD ofs = 0; ofs < 256 && emitted < cap; ++ofs) {
                if (g_diKbDownSent[ofs].exchange(0) != 0) {
                    unsigned char* rec = bytes + static_cast<size_t>(emitted) * cbObjectData;
                    std::memset(rec, 0, cbObjectData);
                    std::memcpy(rec + 0, &ofs, sizeof(DWORD)); // dwOfs = scan code
                    // dwData at +4 stays 0x00 (Key UP!)
                    std::memcpy(rec + 8, &ts, sizeof(DWORD));  // dwTimeStamp
                    emitted++;
                }
            }
            *pdwInOut = emitted;
            return S_OK;
        }
        if (pdwInOut) *pdwInOut = 0;
        return S_OK;
    }
    HRESULT hr = g_oGetDeviceData(self, cbObjectData, rgdod, pdwInOut, dwFlags);
    const bool supX = DQB2Overlay::ShouldSuppressCloseKey();
    const bool supT = DQB2Overlay::ShouldSuppressTalkKey();
    if (SUCCEEDED(hr) && tracked && isKb && rgdod && pdwInOut && *pdwInOut > 0 && cbObjectData >= 8) {
        unsigned char* bytes = static_cast<unsigned char*>(rgdod);
        DWORD count = *pdwInOut;
        DWORD outCount = 0;
        for (DWORD i = 0; i < count; ++i) {
            DWORD dwOfs = 0, dwData = 0;
            std::memcpy(&dwOfs,  bytes + static_cast<size_t>(i) * cbObjectData + 0, sizeof(DWORD));
            std::memcpy(&dwData, bytes + static_cast<size_t>(i) * cbObjectData + 4, sizeof(DWORD));
            if ((supX && dwOfs == 0x2D) || (supT && dwOfs == 0x14)) continue;
            if (dwOfs < 256) {
                g_diKbDownSent[dwOfs].store((dwData & 0x80u) ? 1 : 0);
            }
            if (outCount != i) {
                std::memmove(bytes + static_cast<size_t>(outCount) * cbObjectData,
                             bytes + static_cast<size_t>(i) * cbObjectData,
                             cbObjectData);
            }
            outCount++;
        }
        *pdwInOut = outCount;
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE hkCreateDevice(void* self, REFGUID rguid, void** lplpDirectInputDevice, LPUNKNOWN pUnkOuter) {
    HRESULT hr = g_oCreateDevice(self, rguid, lplpDirectInputDevice, pUnkOuter);
    if (SUCCEEDED(hr) && lplpDirectInputDevice && *lplpDirectInputDevice) {
        const bool isKb = (IsEqualGUID(rguid, kGuidSysKeyboard) || IsEqualGUID(rguid, kGuidSysKeyboardEm));
        const bool isMs = (IsEqualGUID(rguid, kGuidSysMouse)    || IsEqualGUID(rguid, kGuidSysMouseEm));
        if (isKb || isMs) {
            void* dev = *lplpDirectInputDevice;
            TrackKbMouseDevice(dev, isKb);
            if (!g_diDevHooked.exchange(true)) {
                void** devVtbl = *reinterpret_cast<void***>(dev);
                if (devVtbl && DQB2Overlay::EnsureMinHookInitialized()) {
                    g_oUnacquire = reinterpret_cast<DIDev8_Unacquire_t>(devVtbl[8]);
                    if (MH_CreateHook(devVtbl[7], &hkAcquire, reinterpret_cast<void**>(&g_oAcquire)) == MH_OK) {
                        MH_EnableHook(devVtbl[7]);
                    }
                    if (MH_CreateHook(devVtbl[9], &hkGetDeviceState, reinterpret_cast<void**>(&g_oGetDeviceState)) == MH_OK) {
                        MH_EnableHook(devVtbl[9]);
                    }
                    if (MH_CreateHook(devVtbl[10], &hkGetDeviceData, reinterpret_cast<void**>(&g_oGetDeviceData)) == MH_OK) {
                        MH_EnableHook(devVtbl[10]);
                    }
                    if (MH_CreateHook(devVtbl[13], &hkSetCooperativeLevel, reinterpret_cast<void**>(&g_oSetCooperativeLevel)) == MH_OK) {
                        MH_EnableHook(devVtbl[13]);
                    }
                }
            }
        }
    }
    return hr;
}

BOOL CALLBACK LoadRealDInput8Callback(PINIT_ONCE, PVOID, PVOID*) {
    wchar_t sysDir[MAX_PATH] = {};
    UINT len = GetSystemDirectoryW(sysDir, MAX_PATH);
    if (len == 0 || len >= MAX_PATH - 16) return FALSE;

    std::wstring path(sysDir);
    path += L"\\dinput8.dll";
    g_realDInput8 = LoadLibraryW(path.c_str());
    if (!g_realDInput8) return FALSE;

    g_DirectInput8Create  = reinterpret_cast<DirectInput8Create_t>(GetProcAddress(g_realDInput8, "DirectInput8Create"));
    g_DllCanUnloadNow     = reinterpret_cast<DllCanUnloadNow_t>(GetProcAddress(g_realDInput8, "DllCanUnloadNow"));
    g_DllGetClassObject   = reinterpret_cast<DllGetClassObject_t>(GetProcAddress(g_realDInput8, "DllGetClassObject"));
    g_DllRegisterServer   = reinterpret_cast<DllRegisterServer_t>(GetProcAddress(g_realDInput8, "DllRegisterServer"));
    g_DllUnregisterServer = reinterpret_cast<DllUnregisterServer_t>(GetProcAddress(g_realDInput8, "DllUnregisterServer"));
    return TRUE;
}

void EnsureRealLoaded() {
    InitOnceExecuteOnce(&g_loadOnce, LoadRealDInput8Callback, nullptr, nullptr);
}

bool IsTargetDQB2Process() {
    wchar_t exePath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    std::wstring full(exePath);
    size_t slash = full.find_last_of(L"\\/");
    std::wstring name = (slash == std::wstring::npos) ? full : full.substr(slash + 1);
    for (auto& ch : name) ch = towlower(ch);
    return name == L"dqb2.exe" || name == L"dqb2_eu.exe" || name == L"dqb2_as.exe";
}

DWORD WINAPI InitThread(LPVOID param) {
    ArchiveTrace::Mark("loader worker entered");
    ArchiveTrace::Start();
    HMODULE self = static_cast<HMODULE>(param);
    DQB2Overlay::RunMainThread(self);
    return 0;
}

} // namespace

namespace DQB2Proxy {

void OnCaptureInputChanged(bool capturing) {
    size_t n = g_kbMouseDeviceCount.load();
    for (size_t i = 0; i < n && i < kMaxTrackedDevices; ++i) {
        TrackedDiDevice& d = g_kbMouseDevices[i];
        if (!d.ptr || d.isKeyboard) continue; // Only toggle mouse EXCLUSIVE mode; never unacquire keyboard mid-walk!
        if (capturing) {
            // Opening [H]/[J]/[F1]/Succession modal: unacquire mouse & switch to NONEXCLUSIVE so cursor & clicks work!
            SafeUnacquireDevice(d.ptr);
            if (d.savedHwnd && (d.savedFlags & 0x01u) != 0) {
                SafeSetCoopLevel(d.ptr, d.savedHwnd, (d.savedFlags & ~0x01u) | 0x02u);
            }
        } else {
            // Closing modal: restore DQB2's exact EXCLUSIVE mouse mode & re-acquire so the cursor hides immediately!
            SafeUnacquireDevice(d.ptr);
            if (d.savedHwnd && d.savedFlags != 0) {
                SafeSetCoopLevel(d.ptr, d.savedHwnd, d.savedFlags);
            }
            SafeAcquireDevice(d.ptr);
        }
    }
}

int GetTrackedDeviceCount() {
    return static_cast<int>(g_kbMouseDeviceCount.load());
}

} // namespace DQB2Proxy

extern "C" {

HRESULT WINAPI Proxy_DirectInput8Create(HINSTANCE hinst, DWORD dwVersion, REFIID riidltf, LPVOID* ppvOut, LPUNKNOWN punkOuter) {
    ArchiveTrace::Mark("DirectInput8Create entered");
    ArchiveTrace::Start();
    EnsureRealLoaded();
    if (!g_DirectInput8Create) return E_FAIL;
    HRESULT hr = g_DirectInput8Create(hinst, dwVersion, riidltf, ppvOut, punkOuter);
    if (SUCCEEDED(hr) && ppvOut && *ppvOut && IsTargetDQB2Process()) {
        if (!g_diCreateHooked.exchange(true)) {
            void** diVtbl = *reinterpret_cast<void***>(*ppvOut);
            if (diVtbl && DQB2Overlay::EnsureMinHookInitialized()) {
                const auto hookStatus=MH_CreateHook(diVtbl[3], &hkCreateDevice, reinterpret_cast<void**>(&g_oCreateDevice));
                if (hookStatus == MH_OK) {
                    DQB2Log::Write("DirectInput: CreateDevice hook enable status=%d",(int)MH_EnableHook(diVtbl[3]));
                }else DQB2Log::Write("DirectInput: CreateDevice hook status=%d",(int)hookStatus);
            }
        }
    }
    return hr;
}

HRESULT WINAPI Proxy_DllCanUnloadNow() {
    EnsureRealLoaded();
    if (!g_DllCanUnloadNow) return S_FALSE;
    return g_DllCanUnloadNow();
}

HRESULT WINAPI Proxy_DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID* ppv) {
    EnsureRealLoaded();
    if (!g_DllGetClassObject) return CLASS_E_CLASSNOTAVAILABLE;
    return g_DllGetClassObject(rclsid, riid, ppv);
}

HRESULT WINAPI Proxy_DllRegisterServer() {
    EnsureRealLoaded();
    if (!g_DllRegisterServer) return E_FAIL;
    return g_DllRegisterServer();
}

HRESULT WINAPI Proxy_DllUnregisterServer() {
    EnsureRealLoaded();
    if (!g_DllUnregisterServer) return E_FAIL;
    return g_DllUnregisterServer();
}

} // extern "C"

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID) {
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        if (IsTargetDQB2Process()) {
            HANDLE th = CreateThread(nullptr, 0, InitThread, hModule, 0, nullptr);
            if (th) CloseHandle(th);
        }
    } else if (ul_reason_for_call == DLL_PROCESS_DETACH) {
        DQB2Overlay::RequestShutdown();
    }
    return TRUE;
}
