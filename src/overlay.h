#pragma once
#include "companion_exports.h"

#include <Windows.h>
#include <cstdint>
#include <string>
#include <vector>

struct ImFont;
struct ImVec4;

namespace DQB2Proxy {

void OnCaptureInputChanged(bool capturing);
int  GetTrackedDeviceCount();

} // namespace DQB2Proxy

namespace DQB2Overlay {

DQB2_COMPANION_API void RunMainThread(HMODULE selfModule);
DQB2_COMPANION_API void RequestShutdown();
DQB2_COMPANION_API bool EnsureMinHookInitialized();
DQB2_COMPANION_API bool ShouldCaptureGameInput();
DQB2_COMPANION_API bool ShouldSuppressCloseKey();
DQB2_COMPANION_API bool ShouldSuppressTalkKey();
DQB2_COMPANION_API std::wstring GetGameDirectory();
DQB2_COMPANION_API std::wstring GetModsDirectory();

// Official DQB2 portrait atlas, dynamic live-color 3D portraits, & custom camera snapshots (ImTextureID = ID3D11ShaderResourceView*)
DQB2_COMPANION_API void* GetOfficialPortraitAtlasSRV();
DQB2_COMPANION_API void* GetRecoloredPortraitSRV(int tileIdx,
                              uint8_t hairR, uint8_t hairG, uint8_t hairB,
                              uint8_t skinR, uint8_t skinG, uint8_t skinB,
                              bool recolorHair, bool recolorSkin,
                              uint8_t eyeR = 0, uint8_t eyeG = 0, uint8_t eyeB = 0,
                              bool recolorEyes = false,
                              uint8_t outfitR = 0, uint8_t outfitG = 0, uint8_t outfitB = 0,
                              bool recolorOutfit = false);
DQB2_COMPANION_API void* GetCustomPortraitSRV(const std::string& photoKey);
DQB2_COMPANION_API bool  HasCustomPortrait(const std::string& photoKey);
DQB2_COMPANION_API void  DeleteCustomPortrait(const std::string& photoKey);
DQB2_COMPANION_API void  StartLivePhotoCapture(const std::string& photoKey, const std::string& displayName);
DQB2_COMPANION_API bool  IsLivePhotoCaptureActive();

// Native Dragon Quest Builders 2 styled Dialogue Box, Choice Bubble, & Key-Cap Prompt renderer
struct NativeDialogueSpec {
    std::string speakerName;
    std::string speakerTag;
    std::string bodyText;
    std::string accentLine1;
    std::string accentLine2;
    bool        accent1Pink     = false;
    bool        accent2Green    = false;
    bool        showBounceArrow = true;
    bool        hasChoices      = false;
    std::string choice1Key;
    std::string choice1Label;
    std::string choice2Key;
    std::string choice2Label;
    std::string footerKey1;
    std::string footerLabel1;
    std::string footerKey2;
    std::string footerLabel2;
    float       alpha           = 1.0f;
    float       animTime        = 0.0f;
};

struct NativeKeyHintItem {
    std::string keyCap;
    std::string label;
    uint32_t    accentRgba = 0; // IM_COL32(r,g,b,a), or 0 for pure white
};

DQB2_COMPANION_API bool NativeChromeReady();
DQB2_COMPANION_API ImVec4 UiColor(unsigned hex, float alpha = 1.0f);
DQB2_COMPANION_API ImFont* GetDialogueFont();
DQB2_COMPANION_API ImFont* GetDialogueSmallFont();
DQB2_COMPANION_API void    RenderNativeDialogueBox(const NativeDialogueSpec& spec);
DQB2_COMPANION_API void    RenderNativeNearbyActionBar(const std::string& focusName,
                                    const std::vector<NativeKeyHintItem>& items,
                                    int anchor = 0,
                                    float offsetX = 0.0f,
                                    float offsetY = 0.0f);

// Live DX11 3D World -> Screen Camera Projection (auto-locked from DQB2's own ViewProj constant buffer!)
DQB2_COMPANION_API void Set3DCameraCaptureEnabled(bool enabled);
DQB2_COMPANION_API bool HasLive3DCamera();
DQB2_COMPANION_API bool ProjectWorldToScreen(float wx, float wy, float wz, float& outSx, float& outSy, float* outDepth = nullptr);
DQB2_COMPANION_API void OpenQuickPanel(int panelId);
DQB2_COMPANION_API int  GetActiveQuickPanel();

} // namespace DQB2Overlay
