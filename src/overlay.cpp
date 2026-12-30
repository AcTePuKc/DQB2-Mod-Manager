#include "overlay.h"
#include "logger.h"
#include "mod_manager.h"
#include "native_chrome.h"
#include "archive_trace.h"
#include "save_start_probe.h"

#include <Windows.h>
#include <windowsx.h>
#include <array>
#include <d3d11.h>
#include <dxgi.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "MinHook.h"
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace DQB2Overlay {

namespace {

using Present_t            = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using ResizeBuffers_t      = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
using CtxMap_t             = HRESULT(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT, D3D11_MAP, UINT, D3D11_MAPPED_SUBRESOURCE*);
using CtxUnmap_t           = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT);
using CtxUpdateSubres_t    = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11Resource*, UINT, const D3D11_BOX*, const void*, UINT, UINT);
using SetCursorPos_t       = BOOL(WINAPI*)(int, int);
using ClipCursor_t         = BOOL(WINAPI*)(const RECT*);

Present_t         g_oPresent       = nullptr;
ResizeBuffers_t   g_oResizeBuffers = nullptr;
CtxMap_t          g_oCtxMap        = nullptr;
CtxUnmap_t        g_oCtxUnmap      = nullptr;
CtxUpdateSubres_t g_oCtxUpdateSub  = nullptr;
SetCursorPos_t    g_oSetCursorPos  = nullptr;
ClipCursor_t      g_oClipCursor    = nullptr;

// Live DX11 Camera ViewProj Matrix auto-capture (zero draw-call overhead, 100% SEH-safe!)
std::atomic<bool> g_camCaptureEnabled{ false };
std::atomic<bool> g_inImGuiRender{ false };
std::atomic<bool> g_camSearchThisFrame{ false };
std::atomic<bool> g_camMatrixReady{ false };
std::atomic<bool> g_loggedCamLock{ false };
std::mutex        g_camMutex;
float             g_camViewProj[16] = {};
bool              g_camRowMajor     = false;
ID3D11Resource*   g_lockedCamRes    = nullptr;
size_t            g_lockedCamOff    = 0;
bool              g_lockedCamRowMaj = false;
int               g_camMissFrames   = 0;
float             g_camRefPx = 0.0f, g_camRefPy = 0.0f, g_camRefPz = 0.0f;
bool              g_camRefValid = false;

struct MappedCbTrack {
    ID3D11Resource* res = nullptr;
    void*           data = nullptr;
    size_t          byteWidth = 0;
};
constexpr int kMaxMappedCb = 8;
thread_local MappedCbTrack g_tlsMappedCbs[kMaxMappedCb] = {};

ID3D11Device*           g_device  = nullptr;
ID3D11DeviceContext*    g_context = nullptr;
ID3D11RenderTargetView* g_mainRTV = nullptr;
std::atomic<bool> g_uiSrgbTarget{false};
HWND                    g_hwnd    = nullptr;
WNDPROC                 g_oWndProc = nullptr;
bool                    g_isUnicodeWindow = false;

INIT_ONCE g_mhInitOnce = INIT_ONCE_STATIC_INIT;
bool      g_mhInitOk   = false;

std::atomic<bool> g_shutdownRequested{ false };
std::atomic<bool> g_captureGameInput{ false };
std::atomic<bool> g_suppressCloseKeyUntilUp{ false };
std::atomic<bool> g_suppressTalkKeyUntilUp{ false };
std::atomic<bool> g_hasDismissableOverlay{ false };
std::atomic<bool> g_hasTalkTargetNow{ false };
std::atomic<bool> g_typingTextNow{ false };
std::atomic<bool> g_imguiReady{ false };
std::atomic<bool> g_inputInteractive{ false };
std::atomic<bool> g_inputFullMenu{ false };
std::atomic<bool> g_inputCaptureMouse{ false };
std::atomic<bool> g_inputCaptureKeyboard{ false };
std::atomic<DWORD> g_presentThreadId{ 0 };
UINT g_bbWidth = 0;
UINT g_bbHeight = 0;
std::atomic<bool> g_loggedFirstClick{ false };
std::atomic<bool> g_loggedFirstDrainedClick{ false };

// The Win32 window thread must never mutate ImGui's event vector or read
// mutable ImGui/ModManager state while the Present thread is rendering.
struct QueuedInput {
    HWND hwnd = nullptr;
    UINT msg = 0;
    WPARAM wParam = 0;
    LPARAM lParam = 0;
    ImGuiMouseSource mouseSource = ImGuiMouseSource_Mouse;
};
constexpr size_t kInputQueueCapacity = 4096;
std::mutex g_inputMutex;
std::array<QueuedInput, kInputQueueCapacity> g_inputQueue{};
size_t g_inputCount = 0;
bool g_inputOverflow = false;
thread_local unsigned g_swallowedTitleMouseButtons = 0;

int MouseButtonIndex(UINT msg, WPARAM wp) {
    switch (msg) {
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK: return 0;
    case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK: return 1;
    case WM_MBUTTONDOWN: case WM_MBUTTONUP: case WM_MBUTTONDBLCLK: return 2;
    case WM_XBUTTONDOWN: case WM_XBUTTONUP: case WM_XBUTTONDBLCLK:
        return GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? 3 : 4;
    default: return -1;
    }
}

bool IsMouseButtonRelease(UINT msg) {
    return msg == WM_LBUTTONUP || msg == WM_RBUTTONUP || msg == WM_MBUTTONUP || msg == WM_XBUTTONUP;
}

void QueueWindowInput(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    const int button = MouseButtonIndex(msg, wp);
    const bool move = msg == WM_MOUSEMOVE || msg == WM_NCMOUSEMOVE;
    switch (msg) {
    case WM_MOUSEMOVE: case WM_NCMOUSEMOVE: case WM_MOUSELEAVE: case WM_NCMOUSELEAVE:
    case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL:
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDOWN: case WM_MBUTTONUP: case WM_MBUTTONDBLCLK:
    case WM_XBUTTONDOWN: case WM_XBUTTONUP: case WM_XBUTTONDBLCLK:
    case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_SYSKEYUP:
    case WM_SETFOCUS: case WM_KILLFOCUS: case WM_CHAR: case WM_INPUTLANGCHANGE:
    case WM_DEVICECHANGE: break;
    default: return; // Never retain pointer-backed WM_INPUT or other unrelated messages.
    }
    ImGuiMouseSource source = ImGuiMouseSource_Mouse;
    if (move || button >= 0) {
        const LPARAM extra = GetMessageExtraInfo();
        if ((extra & 0xFFFFFF80) == 0xFF515700) source = ImGuiMouseSource_Pen;
        else if ((extra & 0xFFFFFF80) == 0xFF515780) source = ImGuiMouseSource_TouchScreen;
    }
    if (msg == WM_DEVICECHANGE) lp = 0; // Backend consumes only wParam.
    std::lock_guard<std::mutex> guard(g_inputMutex);
    const QueuedInput event{hwnd, msg, wp, lp, source};
    if (move && g_inputCount && g_inputQueue[g_inputCount - 1].msg == msg) {
        g_inputQueue[g_inputCount - 1] = event; // Coalesce motion, never button edges.
        return;
    }
    if (g_inputCount == kInputQueueCapacity) {
        g_inputCount = 0;
        g_inputOverflow = true; // Render thread resets state rather than leaving held buttons.
    }
    g_inputQueue[g_inputCount++] = event;
}

// DQB2 can inspect mouse messages in its own PeekMessageA loop before
// dispatching to our WndProc. Remove only full-manager clicks from that view,
// while forwarding those same scalar events to ImGui's render-owner queue.
using PeekMessageA_t = BOOL(WINAPI*)(LPMSG,HWND,UINT,UINT,UINT);
PeekMessageA_t g_originalGamePeek=nullptr;
thread_local unsigned g_maskedPumpButtons=0;
BOOL WINAPI GamePeekGate(LPMSG msg,HWND hwnd,UINT lo,UINT hi,UINT remove){
    const BOOL found=g_originalGamePeek(msg,hwnd,lo,hi,remove);
    const DWORD err=GetLastError();
    if(found&&msg&&msg->hwnd==g_hwnd){
        if(msg->message==WM_KILLFOCUS && (remove&PM_REMOVE))g_maskedPumpButtons=0;
        const int button=MouseButtonIndex(msg->message,msg->wParam);
        const bool release=button>=0&&IsMouseButtonRelease(msg->message);
        const bool paired=release&&(g_maskedPumpButtons&(1u<<button));
        const bool wheel=msg->message==WM_MOUSEWHEEL||msg->message==WM_MOUSEHWHEEL;
        if((button>=0||wheel)&&(g_inputFullMenu.load()||paired)){
            if(remove&PM_REMOVE){
                QueueWindowInput(msg->hwnd,msg->message,msg->wParam,msg->lParam);
                if(button>=0){if(release)g_maskedPumpButtons&=~(1u<<button);else g_maskedPumpButtons|=1u<<button;}
                DQB2Log::Write("Overlay: game message pump gated mouse event=0x%X",msg->message);
            }
            // Preserve a successful PeekMessage return and message ordering.
            // No WM_QUIT, unrelated messages, keys or window operations changed.
            msg->message=WM_NULL;msg->wParam=0;msg->lParam=0;
        }
    }
    SetLastError(err);return found;
}
void InstallGamePeekGate(){
    if(g_originalGamePeek)return;
    auto* base=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));if(!base)return;
    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE||dos->e_lfanew!=0x190)return;
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
    if(nt->Signature!=IMAGE_NT_SIGNATURE||nt->FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64||nt->FileHeader.TimeDateStamp!=0x66a30163||nt->OptionalHeader.SizeOfImage!=0x169f000)return;
    constexpr size_t Slot=0x15f2c98,Thunk=0x15f41a0,Name=0x15f5014;
    const auto* thunk=reinterpret_cast<const IMAGE_THUNK_DATA64*>(base+Thunk);
    if(thunk->u1.AddressOfData!=Name||std::memcmp(base+Name+2,"PeekMessageA",13)!=0)return;
    const auto expected=reinterpret_cast<PeekMessageA_t>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"PeekMessageA"));
    auto* slot=reinterpret_cast<PVOID volatile*>(base+Slot);
    if(!expected||*slot!=reinterpret_cast<PVOID>(expected)){DQB2Log::Write("Overlay: game PeekMessageA import already occupied or unresolved");return;}
    DWORD old=0;if(!VirtualProtect(const_cast<PVOID*>(slot),sizeof(PVOID),PAGE_READWRITE,&old))return;
    g_originalGamePeek=expected;
    const auto prior=InterlockedCompareExchangePointer(slot,reinterpret_cast<PVOID>(&GamePeekGate),reinterpret_cast<PVOID>(expected));
    DWORD unused=0;const BOOL restored=VirtualProtect(const_cast<PVOID*>(slot),sizeof(PVOID),old,&unused);
    if(prior==reinterpret_cast<PVOID>(expected))DQB2Log::Write("Overlay: main game PeekMessageA mouse gate active, protection restored=%d",restored?1:0);
    else {g_originalGamePeek=nullptr;DQB2Log::Write("Overlay: game PeekMessageA changed; gate skipped");}
}

void DrainWindowInput() {
    std::array<QueuedInput, kInputQueueCapacity> batch;
    size_t count = 0;
    bool overflow = false;
    {
        std::lock_guard<std::mutex> guard(g_inputMutex);
        count = g_inputCount;
        std::copy_n(g_inputQueue.begin(), count, batch.begin());
        g_inputCount = 0;
        overflow = g_inputOverflow;
        g_inputOverflow = false;
    }
    ImGuiIO& io = ImGui::GetIO();
    if (overflow) {
        io.AddFocusEvent(false);
        io.AddFocusEvent(GetForegroundWindow() == g_hwnd);
        DQB2Log::Write("Overlay: input queue overflow, reset input state.");
    }
    for (size_t i = 0; i < count; ++i) {
        const auto& e = batch[i];
        const int button = MouseButtonIndex(e.msg, e.wParam);
        if (button >= 0 || e.msg == WM_MOUSEMOVE || e.msg == WM_NCMOUSEMOVE) {
            POINT pos{GET_X_LPARAM(e.lParam), GET_Y_LPARAM(e.lParam)};
            if (e.msg == WM_NCMOUSEMOVE && !ScreenToClient(e.hwnd, &pos)) continue;
            RECT client{};
            float x = static_cast<float>(pos.x), y = static_cast<float>(pos.y);
            if (GetClientRect(e.hwnd, &client) && client.right > 0 && client.bottom > 0 && g_bbWidth > 0 && g_bbHeight > 0) {
                x *= static_cast<float>(g_bbWidth) / client.right;
                y *= static_cast<float>(g_bbHeight) / client.bottom;
            }
            io.AddMouseSourceEvent(e.mouseSource);
            io.AddMousePosEvent(x, y);
            if (button >= 0) {
                io.AddMouseButtonEvent(button, !IsMouseButtonRelease(e.msg));
                if (!g_loggedFirstDrainedClick.exchange(true)) DQB2Log::Write("Overlay: first click dequeued on Present thread %lu.", GetCurrentThreadId());
            }
        } else if (e.msg == WM_MOUSELEAVE || e.msg == WM_NCMOUSELEAVE) {
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        } else if (e.msg == WM_MOUSEWHEEL || e.msg == WM_MOUSEHWHEEL) {
            const float delta = static_cast<float>(GET_WHEEL_DELTA_WPARAM(e.wParam)) / WHEEL_DELTA;
            io.AddMouseWheelEvent(e.msg == WM_MOUSEHWHEEL ? -delta : 0.0f, e.msg == WM_MOUSEWHEEL ? delta : 0.0f);
        } else {
            // Only scalar key/focus/character messages reach the backend here.
            ImGui_ImplWin32_WndProcHandler(e.hwnd, e.msg, e.wParam, e.lParam);
        }
    }
}
bool g_fullMenuOpen = false;
bool g_titlePanelMinimized = true;
int  g_quickPanel = 0; // 0 = None, 1 = Villagers & Life Sim [H], 2 = Villager Quests [J], 3 = Skill Tree [L]
bool g_prevCaptureState = false;
float g_wndProcCheckTimer = 0.0f;

// Rising-edge key latches polled reliably on Present thread (same proven path as [T]/[G]/[Q]!)
bool g_prevF1Down        = false;
bool g_prevInsertDown    = false;
bool g_prevCloseDown     = false;
bool g_prevVillagersDown = false;
bool g_prevQuestsDown    = false;
bool g_prevSkillsDown    = false;
std::atomic<bool> g_loggedFirstWndProcMsg{ false };
bool g_loggedModalDiag       = false;
bool g_setCursorHookOk       = false;
bool g_clipCursorHookOk      = false;


// Modal mouse button fallback tracking (guarantees clicking works even if WM_LBUTTONDOWN is ever blocked!)
std::atomic<bool> g_wndProcSawModalLBtn{ false };
std::atomic<bool> g_wndProcSawModalRBtn{ false };
bool  g_fallbackLBtnDown = false;
bool  g_fallbackRBtnDown = false;
float g_liveCursorX      = -1.0f;
float g_liveCursorY      = -1.0f;
bool  g_hasLiveCursor    = false;

// Official DQB2 portrait atlas, dynamic recolored 3D portraits, & custom live-snapped portrait textures
struct RecolorPortraitKey {
    int     tile = 0;
    uint8_t flags = 0;
    uint8_t hR = 0, hG = 0, hB = 0;
    uint8_t sR = 0, sG = 0, sB = 0;
    uint8_t eR = 0, eG = 0, eB = 0;
    uint8_t oR = 0, oG = 0, oB = 0;
    bool operator<(const RecolorPortraitKey& o) const {
        if (tile != o.tile) return tile < o.tile;
        if (flags != o.flags) return flags < o.flags;
        const uint8_t a[12] = { hR, hG, hB, sR, sG, sB, eR, eG, eB, oR, oG, oB };
        const uint8_t b[12] = { o.hR, o.hG, o.hB, o.sR, o.sG, o.sB, o.eR, o.eG, o.eB, o.oR, o.oG, o.oB };
        return std::memcmp(a, b, 12) < 0;
    }
};
ID3D11ShaderResourceView* g_officialPortraitAtlasSRV = nullptr;
bool g_triedLoadOfficialAtlas = false;
bool g_hasAtlasMask = false;
bool g_atlasIsV3 = false;
uint8_t g_atlasTileRefs[64][4] = {};
std::vector<unsigned char> g_atlasRgba;
std::vector<unsigned char> g_atlasMask;
std::map<RecolorPortraitKey, ID3D11ShaderResourceView*> g_recoloredPortraitSRVs;
std::map<std::string, ID3D11ShaderResourceView*> g_customPortraitSRVs; // nullptr entry = checked disk, not present

// Live in-game camera viewfinder photo capture ([P] to snap, [X] to cancel)
bool        g_photoCaptureActive = false;
bool        g_photoSnapRequested = false;
bool        g_prevPhotoKeyPDown  = false;
int         g_photoReturnQuickPanel = 1;
std::string g_photoTargetKey;
std::string g_photoTargetName;

// Dedicated native DQB2-style rounded bold fonts for in-game dialogue bubbles (Arial Rounded MT Bold)
ImFont*     g_dialogueFont      = nullptr;
ImFont*     g_dialogueSmallFont = nullptr;

std::wstring g_gameDir;
std::wstring g_modsDir;
std::chrono::steady_clock::time_point g_lastFrameTime;

void ApplyDragonQuestTheme() {
    // Native DQB2 menus use translucent charcoal panels, ivory text and a
    // restrained yellow selection cue. Cyan/green is reserved for success.
    // This is our own theme, not a packaged copy of the game's artwork.
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding    = 6.0f;
    s.ChildRounding     = 4.0f;
    s.FrameRounding     = 4.0f;
    s.PopupRounding     = 5.0f;
    s.ScrollbarRounding = 4.0f;
    s.GrabRounding      = 3.0f;
    s.TabRounding       = 0.0f;
    s.WindowBorderSize  = 2.5f;
    s.ChildBorderSize   = 1.0f;
    s.PopupBorderSize   = 1.0f;
    s.FrameBorderSize   = 1.0f;
    s.TabBorderSize     = 0.0f;
    s.WindowTitleAlign  = ImVec2(0.5f, 0.5f);
    s.WindowPadding     = ImVec2(18.0f, 14.0f);
    s.FramePadding      = ImVec2(10.0f, 6.0f);
    s.ItemSpacing       = ImVec2(10.0f, 8.0f);
    s.ItemInnerSpacing  = ImVec2(8.0f, 6.0f);
    s.ScrollbarSize     = 16.0f;
    s.GrabMinSize       = 12.0f;

    const auto rgb = [](unsigned hex, float alpha = 1.0f) { return UiColor(hex, alpha); };
    const ImVec4 ink = rgb(0xF5F1E5);
    const ImVec4 paper = rgb(0xFFF0B6);
    const ImVec4 gold = rgb(0xFFCB36);
    const ImVec4 cyan = rgb(0x58E6DF);
    ImVec4* c = s.Colors;
    c[ImGuiCol_Text]                 = ink;
    c[ImGuiCol_TextDisabled]         = rgb(0xAEAFAE);
    c[ImGuiCol_WindowBg]             = rgb(0x08080A, 0.985f);
    c[ImGuiCol_ChildBg]              = rgb(0x0A0A0C, 0.35f);
    c[ImGuiCol_PopupBg]              = rgb(0x17181B, 0.99f);
    c[ImGuiCol_Border]               = rgb(0x9B9A92, 0.82f);
    c[ImGuiCol_BorderShadow]         = rgb(0x000000, 0.35f);
    c[ImGuiCol_FrameBg]              = rgb(0x2D2E31);
    c[ImGuiCol_FrameBgHovered]       = rgb(0x5C4726);
    c[ImGuiCol_FrameBgActive]        = rgb(0x70501C);
    c[ImGuiCol_TitleBg]              = rgb(0x101114);
    c[ImGuiCol_TitleBgActive]        = rgb(0x222124);
    c[ImGuiCol_TitleBgCollapsed]     = rgb(0x101114, 0.92f);
    c[ImGuiCol_MenuBarBg]            = rgb(0x232426);
    c[ImGuiCol_CheckMark]            = cyan;
    c[ImGuiCol_SliderGrab]           = gold;
    c[ImGuiCol_SliderGrabActive]     = paper;
    c[ImGuiCol_Button]               = rgb(0x24252C);
    c[ImGuiCol_ButtonHovered]        = rgb(0x764412);
    c[ImGuiCol_ButtonActive]         = rgb(0x8A5B20);
    c[ImGuiCol_Header]               = rgb(0x393A3C);
    c[ImGuiCol_HeaderHovered]        = rgb(0x5C4726);
    c[ImGuiCol_HeaderActive]         = rgb(0x70501C);
    c[ImGuiCol_Separator]            = rgb(0x74736B, 0.60f);
    c[ImGuiCol_SeparatorHovered]     = gold;
    c[ImGuiCol_SeparatorActive]      = gold;
    c[ImGuiCol_ScrollbarBg]          = rgb(0x151619, 0.92f);
    c[ImGuiCol_ScrollbarGrab]        = rgb(0x656661);
    c[ImGuiCol_ScrollbarGrabHovered] = rgb(0x929186);
    c[ImGuiCol_ScrollbarGrabActive]  = gold;
    c[ImGuiCol_ResizeGrip]           = rgb(0xAAA79F, 0.45f);
    c[ImGuiCol_ResizeGripHovered]    = gold;
    c[ImGuiCol_ResizeGripActive]     = paper;
    c[ImGuiCol_Tab]                  = rgb(0x28292B);
    c[ImGuiCol_TabHovered]           = rgb(0x754312);
    c[ImGuiCol_TabSelected]          = rgb(0x945310);
    c[ImGuiCol_TabSelectedOverline]  = gold;
    c[ImGuiCol_TabDimmed]            = rgb(0x252629);
    c[ImGuiCol_TabDimmedSelected]    = rgb(0x5A3512);
    c[ImGuiCol_TabDimmedSelectedOverline] = rgb(0xCBA95A);
    c[ImGuiCol_TableHeaderBg]        = rgb(0x333438);
    c[ImGuiCol_TableBorderStrong]    = rgb(0x77766F, 0.70f);
    c[ImGuiCol_TableBorderLight]     = rgb(0x77766F, 0.30f);
    c[ImGuiCol_TableRowBg]           = rgb(0x161719, 0.0f);
    c[ImGuiCol_TableRowBgAlt]        = rgb(0x38393A, 0.28f);
    c[ImGuiCol_TextSelectedBg]       = rgb(0x86601C, 0.65f);
    c[ImGuiCol_TextLink]             = cyan;
    c[ImGuiCol_NavCursor]            = gold;
    c[ImGuiCol_DragDropTarget]       = gold;
    c[ImGuiCol_PlotLines]            = cyan;
    c[ImGuiCol_PlotHistogram]        = gold;
}

void CreateRenderTarget(IDXGISwapChain* pSwapChain) {
    if (g_mainRTV) {
        g_mainRTV->Release();
        g_mainRTV = nullptr;
    }
    ID3D11Texture2D* pBackBuffer = nullptr;
    if (SUCCEEDED(pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer))) && pBackBuffer) {
        g_device->CreateRenderTargetView(pBackBuffer, nullptr, &g_mainRTV);
        pBackBuffer->Release();
        if (g_mainRTV) {
            D3D11_RENDER_TARGET_VIEW_DESC desc{};
            g_mainRTV->GetDesc(&desc);
            const bool srgb = desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB ||
                              desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB ||
                              desc.Format == DXGI_FORMAT_B8G8R8X8_UNORM_SRGB;
            g_uiSrgbTarget.store(srgb);
            DQB2Log::Write("Overlay: UI render target format=%u, sRGB=%d", (unsigned)desc.Format, srgb ? 1 : 0);
        }
    }
}

void CleanupRenderTarget() {
    if (g_mainRTV) {
        g_mainRTV->Release();
        g_mainRTV = nullptr;
    }
}

std::wstring BuildPortraitFilePath(const std::string& filename) {
    std::wstring dir = g_modsDir + L"\\portraits";
    CreateDirectoryW(dir.c_str(), nullptr);
    std::wstring wname(filename.begin(), filename.end());
    return dir + L"\\" + wname;
}

ID3D11ShaderResourceView* CreateSRVFromRGBA8(const unsigned char* rgba, uint32_t w, uint32_t h) {
    if (!g_device || !rgba || w == 0 || h == 0 || w > 4096 || h > 4096) return nullptr;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = w;
    desc.Height = h;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA initData{};
    initData.pSysMem = rgba;
    initData.SysMemPitch = w * 4;

    ID3D11Texture2D* tex = nullptr;
    if (FAILED(g_device->CreateTexture2D(&desc, &initData, &tex)) || !tex) return nullptr;

    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = desc.Format;
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels = 1;

    ID3D11ShaderResourceView* srv = nullptr;
    HRESULT hr = g_device->CreateShaderResourceView(tex, &srvDesc, &srv);
    tex->Release();
    return SUCCEEDED(hr) ? srv : nullptr;
}

ID3D11ShaderResourceView* LoadRawPortraitFile(const std::wstring& path, const char* expectedMagic8) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return nullptr;
    char magic[8] = {};
    uint32_t w = 0, h = 0;
    in.read(magic, 8);
    in.read(reinterpret_cast<char*>(&w), 4);
    in.read(reinterpret_cast<char*>(&h), 4);
    if (!in.good() || std::memcmp(magic, expectedMagic8, 8) != 0) return nullptr;
    if (w == 0 || h == 0 || w > 2048 || h > 2048) return nullptr;
    size_t byteCount = static_cast<size_t>(w) * static_cast<size_t>(h) * 4;
    std::vector<unsigned char> buf(byteCount);
    in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(byteCount));
    if (!in.good()) return nullptr;
    return CreateSRVFromRGBA8(buf.data(), w, h);
}

bool CaptureLivePhotoFromSwapChain(IDXGISwapChain* pSwapChain, const std::string& photoKey, const std::string& displayName) {
    if (!pSwapChain || !g_device || !g_context || photoKey.empty()) return false;
    ID3D11Texture2D* backBuf = nullptr;
    if (FAILED(pSwapChain->GetBuffer(0, IID_PPV_ARGS(&backBuf))) || !backBuf) return false;

    D3D11_TEXTURE2D_DESC bbDesc{};
    backBuf->GetDesc(&bbDesc);
    if (bbDesc.SampleDesc.Count != 1 || bbDesc.Width < 64 || bbDesc.Height < 64) {
        backBuf->Release();
        return false;
    }

    D3D11_TEXTURE2D_DESC stgDesc = bbDesc;
    stgDesc.Usage = D3D11_USAGE_STAGING;
    stgDesc.BindFlags = 0;
    stgDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    stgDesc.MiscFlags = 0;

    ID3D11Texture2D* staging = nullptr;
    if (FAILED(g_device->CreateTexture2D(&stgDesc, nullptr, &staging)) || !staging) {
        backBuf->Release();
        return false;
    }

    g_context->CopyResource(staging, backBuf);
    backBuf->Release();

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(g_context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) {
        staging->Release();
        return false;
    }

    const bool isBGRA = (bbDesc.Format == DXGI_FORMAT_B8G8R8A8_UNORM ||
                         bbDesc.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB ||
                         bbDesc.Format == DXGI_FORMAT_B8G8R8X8_UNORM);

    // Match the exact centered square viewfinder box (34% of the shorter backbuffer edge!)
    const int fullW = static_cast<int>(bbDesc.Width);
    const int fullH = static_cast<int>(bbDesc.Height);
    const int boxSz = (std::max)(64, static_cast<int>((std::min)(fullW, fullH) * 0.34f));
    const int x0 = (fullW - boxSz) / 2;
    const int y0 = (fullH - boxSz) / 2;

    constexpr uint32_t kOutDim = 128;
    std::vector<unsigned char> outRgba(kOutDim * kOutDim * 4, 255);
    const unsigned char* srcBase = static_cast<const unsigned char*>(mapped.pData);

    for (uint32_t oy = 0; oy < kOutDim; ++oy) {
        int sy0 = y0 + static_cast<int>((oy * static_cast<uint32_t>(boxSz)) / kOutDim);
        int sy1 = y0 + static_cast<int>(((oy + 1) * static_cast<uint32_t>(boxSz)) / kOutDim);
        if (sy1 <= sy0) sy1 = sy0 + 1;
        sy0 = (std::max)(0, (std::min)(fullH - 1, sy0));
        sy1 = (std::max)(sy0 + 1, (std::min)(fullH, sy1));
        for (uint32_t ox = 0; ox < kOutDim; ++ox) {
            int sx0 = x0 + static_cast<int>((ox * static_cast<uint32_t>(boxSz)) / kOutDim);
            int sx1 = x0 + static_cast<int>(((ox + 1) * static_cast<uint32_t>(boxSz)) / kOutDim);
            if (sx1 <= sx0) sx1 = sx0 + 1;
            sx0 = (std::max)(0, (std::min)(fullW - 1, sx0));
            sx1 = (std::max)(sx0 + 1, (std::min)(fullW, sx1));

            uint32_t rSum = 0, gSum = 0, bSum = 0, cnt = 0;
            for (int sy = sy0; sy < sy1; ++sy) {
                const unsigned char* row = srcBase + static_cast<size_t>(sy) * mapped.RowPitch;
                for (int sx = sx0; sx < sx1; ++sx) {
                    const unsigned char* px = row + sx * 4;
                    if (isBGRA) {
                        bSum += px[0]; gSum += px[1]; rSum += px[2];
                    } else {
                        rSum += px[0]; gSum += px[1]; bSum += px[2];
                    }
                    cnt++;
                }
            }
            if (cnt == 0) cnt = 1;
            size_t di = (static_cast<size_t>(oy) * kOutDim + ox) * 4;
            outRgba[di + 0] = static_cast<unsigned char>(rSum / cnt);
            outRgba[di + 1] = static_cast<unsigned char>(gSum / cnt);
            outRgba[di + 2] = static_cast<unsigned char>(bSum / cnt);
            outRgba[di + 3] = 255;
        }
    }

    g_context->Unmap(staging, 0);
    staging->Release();

    // Persist atomically to mods\portraits\photo_<key>.bin
    std::wstring path = BuildPortraitFilePath("photo_" + photoKey + ".bin");
    std::wstring tmpPath = path + L".tmp";
    {
        std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return false;
        const char magic[8] = { 'D','Q','B','2','P','H','O','T' };
        uint32_t w = kOutDim, h = kOutDim;
        out.write(magic, 8);
        out.write(reinterpret_cast<const char*>(&w), 4);
        out.write(reinterpret_cast<const char*>(&h), 4);
        out.write(reinterpret_cast<const char*>(outRgba.data()), static_cast<std::streamsize>(outRgba.size()));
        out.flush();
        if (!out.good()) return false;
    }
    MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);

    // Replace live SRV immediately so the new photo shows right away!
    auto it = g_customPortraitSRVs.find(photoKey);
    if (it != g_customPortraitSRVs.end() && it->second) {
        it->second->Release();
        it->second = nullptr;
    }
    ID3D11ShaderResourceView* newSrv = CreateSRVFromRGBA8(outRgba.data(), kOutDim, kOutDim);
    g_customPortraitSRVs[photoKey] = newSrv;

    DQB2Log::Write("Overlay: Captured live in-game photo for '%s' (key=%s, crop=%dx%d -> 128x128)",
                   displayName.c_str(), photoKey.c_str(), boxSz, boxSz);
    ModManager::Instance().PushToast("Portrait Photo Saved!",
        "Saved a live photo of " + displayName + " to their Family Tree & Profile!", 4.5f);
    return (newSrv != nullptr);
}

void RenderLivePhotoViewfinder() {
    if (!g_photoCaptureActive) return;
    ImGuiIO& io = ImGui::GetIO();
    const float W = io.DisplaySize.x;
    const float H = io.DisplaySize.y;
    const float boxSz = (std::max)(120.0f, (std::min)(W, H) * 0.34f);
    const float x0 = (W - boxSz) * 0.5f;
    const float y0 = (H - boxSz) * 0.5f;
    const float x1 = x0 + boxSz;
    const float y1 = y0 + boxSz;

    ImDrawList* dl = ImGui::GetForegroundDrawList();
    // Subtle dark vignette outside the viewfinder so framing is effortless
    const ImU32 shade = IM_COL32(8, 12, 24, 105);
    dl->AddRectFilled(ImVec2(0, 0),  ImVec2(W, y0), shade);
    dl->AddRectFilled(ImVec2(0, y1), ImVec2(W, H),  shade);
    dl->AddRectFilled(ImVec2(0, y0), ImVec2(x0, y1), shade);
    dl->AddRectFilled(ImVec2(x1, y0), ImVec2(W, y1), shade);

    // Crisp golden camera corner brackets
    const float corner = 30.0f;
    const ImU32 gold = IM_COL32(252, 214, 86, 255);
    dl->AddRect(ImVec2(x0, y0), ImVec2(x1, y1), IM_COL32(255, 240, 175, 110), 4.0f, 0, 1.5f);
    // Top-left
    dl->AddLine(ImVec2(x0, y0), ImVec2(x0 + corner, y0), gold, 4.0f);
    dl->AddLine(ImVec2(x0, y0), ImVec2(x0, y0 + corner), gold, 4.0f);
    // Top-right
    dl->AddLine(ImVec2(x1, y0), ImVec2(x1 - corner, y0), gold, 4.0f);
    dl->AddLine(ImVec2(x1, y0), ImVec2(x1, y0 + corner), gold, 4.0f);
    // Bottom-left
    dl->AddLine(ImVec2(x0, y1), ImVec2(x0 + corner, y1), gold, 4.0f);
    dl->AddLine(ImVec2(x0, y1), ImVec2(x0, y1 - corner), gold, 4.0f);
    // Bottom-right
    dl->AddLine(ImVec2(x1, y1), ImVec2(x1 - corner, y1), gold, 4.0f);
    dl->AddLine(ImVec2(x1, y1), ImVec2(x1, y1 - corner), gold, 4.0f);

    // Clean instruction pill below the viewfinder
    char cap[160];
    snprintf(cap, sizeof(cap), "Frame %s inside the square  |  Press [P] to Snap Photo  |  [X] Cancel",
             g_photoTargetName.c_str());
    ImVec2 tsz = ImGui::CalcTextSize(cap);
    float px = (W - tsz.x) * 0.5f;
    float py = y1 + 18.0f;
    dl->AddRectFilled(ImVec2(px - 18.0f, py - 8.0f), ImVec2(px + tsz.x + 18.0f, py + tsz.y + 8.0f),
                      IM_COL32(14, 22, 44, 232), 10.0f);
    dl->AddRect(ImVec2(px - 18.0f, py - 8.0f), ImVec2(px + tsz.x + 18.0f, py + tsz.y + 8.0f),
                gold, 10.0f, 0, 2.0f);
    dl->AddText(ImVec2(px, py), IM_COL32(252, 246, 224, 255), cap);
}

bool IsGameWindowFocused() {
    if (!g_hwnd) return false;
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    return (fg == g_hwnd) || (GetAncestor(fg, GA_ROOT) == g_hwnd);
}

bool IsOverlayInteractive() {
    if (g_fullMenuOpen) return true;
    if (g_quickPanel != 0 && !ModManager::Instance().IsOnTitleScreen()) return true;
    if (!ModManager::Instance().IsOnTitleScreen() && ModManager::Instance().WantsModalCursor()) return true;
    if (ModManager::Instance().IsOnTitleScreen() && !g_titlePanelMinimized) return true;
    return false;
}

BOOL WINAPI hkSetCursorPos(int x, int y) {
    // Only stop DQB2's mouse-look center snap while an interactive mod window is open in-game!
    if (g_captureGameInput.load()) {
        return TRUE;
    }
    return g_oSetCursorPos ? g_oSetCursorPos(x, y) : TRUE;
}

BOOL WINAPI hkClipCursor(const RECT* lpRect) {
    // Allow unclipping (nullptr), but stop DQB2 from re-trapping the cursor while a mod window is open in-game!
    if (g_captureGameInput.load() && lpRect != nullptr) {
        return TRUE;
    }
    return g_oClipCursor ? g_oClipCursor(lpRect) : TRUE;
}

LRESULT CallOriginalWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (!g_oWndProc) return DefWindowProcA(hWnd, msg, wParam, lParam);
    return g_isUnicodeWindow
        ? CallWindowProcW(g_oWndProc, hWnd, msg, wParam, lParam)
        : CallWindowProcA(g_oWndProc, hWnd, msg, wParam, lParam);
}

LRESULT CALLBACK hkWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

void AttachWndProcHook(const char* reason) {
    if (!g_hwnd) return;
    g_isUnicodeWindow = (IsWindowUnicode(g_hwnd) != FALSE);
    LONG_PTR cur = g_isUnicodeWindow
        ? GetWindowLongPtrW(g_hwnd, GWLP_WNDPROC)
        : GetWindowLongPtrA(g_hwnd, GWLP_WNDPROC);
    if (cur == reinterpret_cast<LONG_PTR>(hkWndProc)) return;

    LONG_PTR prev = g_isUnicodeWindow
        ? SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(hkWndProc))
        : SetWindowLongPtrA(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(hkWndProc));
    if (prev != 0) {
        g_oWndProc = reinterpret_cast<WNDPROC>(prev);
        DQB2Log::Write("Overlay: WndProc attached (%s, %s window, prev=0x%p)",
                       reason, g_isUnicodeWindow ? "Unicode" : "ANSI", g_oWndProc);
    }
}

LRESULT CALLBACK hkWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (((msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || msg == WM_KEYDOWN) && !g_loggedFirstWndProcMsg.exchange(true)) {
        DQB2Log::Write("Overlay: hkWndProc receiving input (first msg=0x%X, thread=%lu, Present=%lu).", msg, GetCurrentThreadId(), g_presentThreadId.load());
    }

    if (g_imguiReady) {
        const bool modalInGame = g_captureGameInput.load();
        const bool fullMenu = g_inputFullMenu.load();
        if (modalInGame) {
            if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_LBUTTONDBLCLK) {
                g_wndProcSawModalLBtn.store(true);
            } else if (msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP || msg == WM_RBUTTONDBLCLK) {
                g_wndProcSawModalRBtn.store(true);
            }
        }

        QueueWindowInput(hWnd, msg, wParam, lParam);
        const int titleButton = MouseButtonIndex(msg, wParam);
        if (titleButton >= 0 && !g_loggedFirstClick.exchange(true)) {
            DQB2Log::Write("Overlay: first mouse button event 0x%X queued on window thread %lu.", msg, GetCurrentThreadId());
        }
        if (fullMenu && titleButton >= 0) {
            DQB2Log::Write("Overlay: full-manager mouse event=0x%X button=%d capture=%d",msg,titleButton,g_inputCaptureMouse.load()?1:0);
        }
        if (msg == WM_KILLFOCUS) g_swallowedTitleMouseButtons = 0;
        if(fullMenu&&titleButton>=0&&!IsMouseButtonRelease(msg))g_swallowedTitleMouseButtons|=1u<<titleButton;
        if (titleButton >= 0 && IsMouseButtonRelease(msg) && (g_swallowedTitleMouseButtons & (1u << titleButton))) {
            g_swallowedTitleMouseButtons &= ~(1u << titleButton);
            return TRUE; // The matching title-screen press was never sent to the game.
        }

        if(fullMenu && msg==WM_INPUT){
            RAWINPUTHEADER header{}; UINT bytes=sizeof(header);
            if(GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam),RID_HEADER,&header,&bytes,sizeof(RAWINPUTHEADER))!=UINT(-1) &&
              (header.dwType==RIM_TYPEMOUSE||header.dwType==RIM_TYPEKEYBOARD))
                return g_isUnicodeWindow?DefWindowProcW(hWnd,msg,wParam,lParam):DefWindowProcA(hWnd,msg,wParam,lParam);
        }
        // Suppress [X] (Close) and [T] (Talk - prevents DQB2 Emotes menu when interacting with an NPC/grave!)
        // Never suppresses while typing inside an ImGui text input field!
        if (!g_typingTextNow.load()) {
            const bool suppressX = ShouldSuppressCloseKey();
            const bool suppressT = ShouldSuppressTalkKey();
            if (suppressX || suppressT) {
                if (msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) {
                    if ((suppressX && wParam == 'X') || (suppressT && wParam == 'T')) {
                        return TRUE;
                    }
                } else if (msg == WM_CHAR) {
                    if ((suppressX && (wParam == 'x' || wParam == 'X')) ||
                        (suppressT && (wParam == 't' || wParam == 'T'))) {
                        return TRUE;
                    }
                } else if (msg == WM_INPUT) {
                    UINT sz = 0;
                    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, nullptr, &sz, sizeof(RAWINPUTHEADER)) == 0 &&
                        sz > 0 && sz <= 128) {
                        BYTE rawBuf[128];
                        if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, rawBuf, &sz, sizeof(RAWINPUTHEADER)) == sz) {
                            const RAWINPUT* ri = reinterpret_cast<const RAWINPUT*>(rawBuf);
                            if (ri->header.dwType == RIM_TYPEKEYBOARD) {
                                const USHORT vk = ri->data.keyboard.VKey;
                                if ((suppressX && vk == 'X') || (suppressT && vk == 'T')) {
                                    return 0;
                                }
                            }
                        }
                    }
                }
            }
        }

        // When [H] Villagers, [J] Quests, [F1] Mod Manager, or Succession Modal is open in-game, absorb
        // mouse/key PRESSES cleanly so clicks, scrolling, and typing NEVER fall through into DQB2 —
        // but NEVER swallow KEYUP / BUTTONUP release messages so movement keys (WASD) can NEVER get stuck!
        if (modalInGame || fullMenu || g_inputInteractive.load()) {
            const bool isReleaseMsg = (msg == WM_KEYUP || msg == WM_SYSKEYUP ||
                                       msg == WM_LBUTTONUP || msg == WM_RBUTTONUP ||
                                       msg == WM_MBUTTONUP || msg == WM_XBUTTONUP);
            if (!isReleaseMsg) {
                bool isMouseMsg = (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || msg == WM_SETCURSOR;
                bool isKeyMsg   = (msg >= WM_KEYFIRST && msg <= WM_KEYLAST) || msg == WM_CHAR;
                if (modalInGame) {
                    if (isMouseMsg || isKeyMsg) return TRUE;
                } else {
                    if ((isMouseMsg && (fullMenu || g_inputCaptureMouse.load())) || (isKeyMsg && (fullMenu || g_inputCaptureKeyboard.load()))) {
                        if (titleButton >= 0 && !IsMouseButtonRelease(msg)) g_swallowedTitleMouseButtons |= 1u << titleButton;
                        return TRUE;
                    }
                }
            }
        }
    }

    return CallOriginalWndProc(hWnd, msg, wParam, lParam);
}

void SyncDismissableOverlayState() {
    const bool typingText = (g_imguiReady && ImGui::GetIO().WantTextInput);
    const bool anyOpen = g_photoCaptureActive || g_quickPanel != 0 || g_fullMenuOpen ||
                         ModManager::Instance().WantsModalCursor() ||
                         ModManager::Instance().HasAnyWorldPopupOpen();
    const bool hasTalkTarget = ModManager::Instance().HasNearbyTalkTarget();
    g_typingTextNow.store(typingText);
    g_hasDismissableOverlay.store(anyOpen);
    g_hasTalkTargetNow.store(hasTalkTarget);
}

void PollOverlayHotkeys() {
    const bool focused = IsGameWindowFocused();
    const int vkVillagers = ModManager::Instance().GetVillagersHotkey();
    const int vkQuests    = ModManager::Instance().GetQuestsHotkey();
    const int vkSkills    = ModManager::Instance().GetSkillTreeHotkey();

    const bool f1Down    = focused && ((GetAsyncKeyState(VK_F1) & 0x8000) != 0);
    const bool insDown   = focused && ((GetAsyncKeyState(VK_INSERT) & 0x8000) != 0);
    const bool closeDown = focused && ((GetAsyncKeyState('X') & 0x8000) != 0);
    const bool talkDown  = focused && ((GetAsyncKeyState('T') & 0x8000) != 0);
    const bool vilDown   = focused && (vkVillagers != 0) && ((GetAsyncKeyState(vkVillagers) & 0x8000) != 0);
    const bool qstDown   = focused && (vkQuests != 0)    && ((GetAsyncKeyState(vkQuests) & 0x8000) != 0);
    const bool sklDown   = focused && (vkSkills != 0)    && ((GetAsyncKeyState(vkSkills) & 0x8000) != 0);
    const bool pKeyDown  = focused && ((GetAsyncKeyState('P') & 0x8000) != 0);

    const bool f1Pressed    = f1Down    && !g_prevF1Down;
    const bool insPressed   = insDown   && !g_prevInsertDown;
    const bool closePressed = closeDown && !g_prevCloseDown;
    const bool vilPressed   = vilDown   && !g_prevVillagersDown;
    const bool qstPressed   = qstDown   && !g_prevQuestsDown;
    const bool sklPressed   = sklDown   && !g_prevSkillsDown;
    const bool pKeyPressed  = pKeyDown  && !g_prevPhotoKeyPDown;

    g_prevF1Down        = f1Down;
    g_prevInsertDown    = insDown;
    g_prevCloseDown     = closeDown;
    g_prevVillagersDown = vilDown;
    g_prevQuestsDown    = qstDown;
    g_prevSkillsDown    = sklDown;
    g_prevPhotoKeyPDown = pKeyDown;

    // Once [X] or [T] is physically released after our mod consumed it, allow DQB2 to see it normally again!
    if (g_suppressCloseKeyUntilUp.load() && !closeDown) {
        g_suppressCloseKeyUntilUp.store(false);
    }
    if (g_suppressTalkKeyUntilUp.load() && !talkDown) {
        g_suppressTalkKeyUntilUp.store(false);
    }

    SyncDismissableOverlayState();
    if (talkDown && !g_typingTextNow.load() && g_hasTalkTargetNow.load()) {
        g_suppressTalkKeyUntilUp.store(true);
    }
    if (!focused) return;

    const bool typingText = (g_imguiReady && ImGui::GetIO().WantTextInput);
    const bool modHeld = ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0) ||
                         ((GetAsyncKeyState(VK_MENU) & 0x8000) != 0);

    // Live camera photo viewfinder mode: [P] snaps clean backbuffer photo, [X] cancels and returns to [H]!
    if (g_photoCaptureActive) {
        if (pKeyPressed) {
            g_photoSnapRequested = true;
            return;
        }
        if (closePressed && !modHeld) {
            g_photoCaptureActive = false;
            g_photoSnapRequested = false;
            g_suppressCloseKeyUntilUp.store(true);
            g_quickPanel = g_photoReturnQuickPanel;
            SyncDismissableOverlayState();
            return;
        }
        return;
    }

    if (f1Pressed || insPressed) {
        g_quickPanel = 0;
        g_fullMenuOpen = !g_fullMenuOpen;
        SyncDismissableOverlayState();
        DQB2Log::Write("Overlay: Hotkey [F1/INS] -> Mod Manager %s", g_fullMenuOpen ? "OPENED" : "CLOSED");
        return;
    }

    // Universal [X] Close key for ALL mod menus, modals, and chat/quest/grave popups (never fights DQB2's [Esc] menu!)
    if (closePressed && !typingText && !modHeld) {
        if (ModManager::Instance().WantsModalCursor()) {
            ModManager::Instance().CloseModalPopups();
            g_suppressCloseKeyUntilUp.store(true);
            SyncDismissableOverlayState();
            DQB2Log::Write("Overlay: Hotkey [X] -> Closed modal popup cleanly");
            return;
        }
        if (g_quickPanel != 0 || g_fullMenuOpen) {
            g_quickPanel = 0;
            g_fullMenuOpen = false;
            g_suppressCloseKeyUntilUp.store(true);
            SyncDismissableOverlayState();
            DQB2Log::Write("Overlay: Hotkey [X] -> Closed overlay window cleanly");
            return;
        }
        if (ModManager::Instance().HasAnyWorldPopupOpen()) {
            ModManager::Instance().DismissAllWorldPopups();
            g_suppressCloseKeyUntilUp.store(true);
            SyncDismissableOverlayState();
            DQB2Log::Write("Overlay: Hotkey [X] -> Dismissed in-world chat/quest/grave popup cleanly");
            return;
        }
    }

    if (!typingText && !modHeld && !ModManager::Instance().IsOnTitleScreen()) {
        if (vilPressed) {
            g_fullMenuOpen = false;
            g_quickPanel = (g_quickPanel == 1) ? 0 : 1;
            SyncDismissableOverlayState();
            DQB2Log::Write("Overlay: Hotkey [%s] -> Villagers & Life Sim %s",
                           ModManager::GetKeyName(vkVillagers), g_quickPanel == 1 ? "OPENED" : "CLOSED");
            return;
        }
        if (qstPressed) {
            g_fullMenuOpen = false;
            g_quickPanel = (g_quickPanel == 2) ? 0 : 2;
            SyncDismissableOverlayState();
            DQB2Log::Write("Overlay: Hotkey [%s] -> Villager Quests %s",
                           ModManager::GetKeyName(vkQuests), g_quickPanel == 2 ? "OPENED" : "CLOSED");
            return;
        }
        if (sklPressed) {
            g_fullMenuOpen = false;
            g_quickPanel = (g_quickPanel == 3) ? 0 : 3;
            SyncDismissableOverlayState();
            DQB2Log::Write("Overlay: Hotkey [%s] -> Skill Tree %s",
                           ModManager::GetKeyName(vkSkills), g_quickPanel == 3 ? "OPENED" : "CLOSED");
            return;
        }
    }
}

namespace {

bool TestViewProjMatrix(const float* m, bool rowVec, float px, float py, float pz) {
    for (int i = 0; i < 16; ++i) {
        if (!std::isfinite(m[i]) || std::fabs(m[i]) > 1.0e6f) return false;
    }
    auto mul = [&](float x, float y, float z, float& ox, float& oy, float& oz, float& ow) {
        if (rowVec) {
            ox = x * m[0] + y * m[4] + z * m[8]  + m[12];
            oy = x * m[1] + y * m[5] + z * m[9]  + m[13];
            oz = x * m[2] + y * m[6] + z * m[10] + m[14];
            ow = x * m[3] + y * m[7] + z * m[11] + m[15];
        } else {
            ox = m[0] * x + m[1] * y + m[2]  * z + m[3];
            oy = m[4] * x + m[5] * y + m[6]  * z + m[7];
            oz = m[8] * x + m[9] * y + m[10] * z + m[11];
            ow = m[12]* x + m[13]* y + m[14] * z + m[15];
        }
    };

    float cx0, cy0, cz0, cw0;
    mul(px, py + 1.0f, pz, cx0, cy0, cz0, cw0);
    if (cw0 < 1.2f || cw0 > 70.0f) return false;
    float nx0 = cx0 / cw0, ny0 = cy0 / cw0, nz0 = cz0 / cw0;
    if (std::fabs(nx0) > 0.35f || ny0 < -0.55f || ny0 > 0.40f || nz0 <= 0.0005f || nz0 >= 0.9999f) return false;

    // Head point (+1.8 blocks up) MUST project strictly higher on screen (larger NDC Y)!
    float cx1, cy1, cz1, cw1;
    mul(px, py + 2.8f, pz, cx1, cy1, cz1, cw1);
    if (cw1 < 0.8f || cw1 > 75.0f) return false;
    float nx1 = cx1 / cw1, ny1 = cy1 / cw1;
    float dyNdc = ny1 - ny0;
    if (dyNdc < 0.03f || dyNdc > 0.65f || std::fabs(nx1 - nx0) > 0.22f) return false;

    // Confirm genuine 3D perspective (not an ortho HUD/shadow matrix!): cw must vary with horizontal world motion
    float cxa, cya, cza, cwa, cxb, cyb, czb, cwb;
    mul(px + 2.0f, py + 1.0f, pz, cxa, cya, cza, cwa);
    mul(px, py + 1.0f, pz + 2.0f, cxb, cyb, czb, cwb);
    if (cwa < 0.5f || cwb < 0.5f) return false;
    if ((std::fabs(cwa - cw0) + std::fabs(cwb - cw0)) < 0.30f) return false;
    float nxa = cxa / cwa, nya = cya / cwa;
    float nxb = cxb / cwb, nyb = cyb / cwb;
    float da = std::hypot(nxa - nx0, nya - ny0);
    float db = std::hypot(nxb - nx0, nyb - ny0);
    if (da < 0.01f || da > 0.70f || db < 0.01f || db > 0.70f) return false;
    return true;
}

bool SehReadMat64(const void* base, size_t off, float outMat[16]) {
    __try {
        std::memcpy(outMat, reinterpret_cast<const uint8_t*>(base) + off, 64);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void InspectCameraBufferCPU(ID3D11Resource* res, const void* data, size_t byteWidth) {
    if (!res || !data || byteWidth < 64 || byteWidth > 8192) return;
    if (!g_camCaptureEnabled.load() || g_inImGuiRender.load() || !g_camRefValid) return;

    // Fast path: already locked onto DQB2's ViewProj constant buffer!
    if (res == g_lockedCamRes && g_lockedCamOff + 64 <= byteWidth) {
        float m[16];
        if (SehReadMat64(data, g_lockedCamOff, m) &&
            TestViewProjMatrix(m, g_lockedCamRowMaj, g_camRefPx, g_camRefPy, g_camRefPz)) {
            std::lock_guard<std::mutex> lk(g_camMutex);
            std::memcpy(g_camViewProj, m, 64);
            g_camRowMajor = g_lockedCamRowMaj;
            g_camMatrixReady.store(true);
            g_camMissFrames = 0;
            return;
        }
    }

    // Discovery scan (runs ONLY once per frame while unlocked!)
    if (!g_camSearchThisFrame.load()) return;

    for (size_t off = 0; off + 64 <= byteWidth; off += 16) {
        float m[16];
        if (!SehReadMat64(data, off, m)) return;
        bool hitRow = TestViewProjMatrix(m, true,  g_camRefPx, g_camRefPy, g_camRefPz);
        bool hitCol = !hitRow && TestViewProjMatrix(m, false, g_camRefPx, g_camRefPy, g_camRefPz);
        if (hitRow || hitCol) {
            std::lock_guard<std::mutex> lk(g_camMutex);
            g_lockedCamRes    = res;
            g_lockedCamOff    = off;
            g_lockedCamRowMaj = hitRow;
            std::memcpy(g_camViewProj, m, 64);
            g_camRowMajor = hitRow;
            g_camMatrixReady.store(true);
            g_camSearchThisFrame.store(false);
            g_camMissFrames = 0;
            if (!g_loggedCamLock.exchange(true)) {
                DQB2Log::Write("Overlay: LOCKED ON live 3D Camera ViewProj matrix (res=0x%p, off=0x%zX, %s)!",
                               res, off, hitRow ? "rowVec" : "colVec");
            }
            return;
        }
    }
}

size_t GetConstBufferSizeIfEligible(ID3D11Resource* res) {
    if (!res) return 0;
    D3D11_RESOURCE_DIMENSION dim = D3D11_RESOURCE_DIMENSION_UNKNOWN;
    res->GetType(&dim);
    if (dim != D3D11_RESOURCE_DIMENSION_BUFFER) return 0;
    D3D11_BUFFER_DESC desc{};
    reinterpret_cast<ID3D11Buffer*>(res)->GetDesc(&desc);
    if ((desc.BindFlags & D3D11_BIND_CONSTANT_BUFFER) == 0) return 0;
    return (desc.ByteWidth >= 64 && desc.ByteWidth <= 8192) ? desc.ByteWidth : 0;
}

HRESULT STDMETHODCALLTYPE hkCtxMap(
    ID3D11DeviceContext* ctx, ID3D11Resource* res, UINT subres, D3D11_MAP mapType,
    UINT mapFlags, D3D11_MAPPED_SUBRESOURCE* pMapped) {
    HRESULT hr = g_oCtxMap(ctx, res, subres, mapType, mapFlags, pMapped);
    if (SUCCEEDED(hr) && pMapped && pMapped->pData && g_camCaptureEnabled.load() && !g_inImGuiRender.load()) {
        if (res == g_lockedCamRes || g_camSearchThisFrame.load()) {
            size_t bw = (res == g_lockedCamRes) ? (g_lockedCamOff + 64) : GetConstBufferSizeIfEligible(res);
            if (bw >= 64) {
                for (int i = 0; i < kMaxMappedCb; ++i) {
                    if (g_tlsMappedCbs[i].res == nullptr || g_tlsMappedCbs[i].res == res) {
                        g_tlsMappedCbs[i] = { res, pMapped->pData, bw };
                        break;
                    }
                }
            }
        }
    }
    return hr;
}

void STDMETHODCALLTYPE hkCtxUnmap(ID3D11DeviceContext* ctx, ID3D11Resource* res, UINT subres) {
    if (g_camCaptureEnabled.load() && !g_inImGuiRender.load()) {
        for (int i = 0; i < kMaxMappedCb; ++i) {
            if (g_tlsMappedCbs[i].res == res) {
                void* pData = g_tlsMappedCbs[i].data;
                size_t bw   = g_tlsMappedCbs[i].byteWidth;
                g_tlsMappedCbs[i].res = nullptr;
                InspectCameraBufferCPU(res, pData, bw);
                break;
            }
        }
    }
    g_oCtxUnmap(ctx, res, subres);
}

void STDMETHODCALLTYPE hkCtxUpdateSubresource(
    ID3D11DeviceContext* ctx, ID3D11Resource* res, UINT subres,
    const D3D11_BOX* pBox, const void* pSrcData, UINT srcRowPitch, UINT srcDepthPitch) {
    if (pSrcData && pBox == nullptr && g_camCaptureEnabled.load() && !g_inImGuiRender.load()) {
        if (res == g_lockedCamRes) {
            InspectCameraBufferCPU(res, pSrcData, g_lockedCamOff + 64);
        } else if (g_camSearchThisFrame.load()) {
            size_t bw = GetConstBufferSizeIfEligible(res);
            if (bw >= 64) {
                InspectCameraBufferCPU(res, pSrcData, bw);
            }
        }
    }
    g_oCtxUpdateSub(ctx, res, subres, pBox, pSrcData, srcRowPitch, srcDepthPitch);
}

} // namespace

bool InitImGuiFromSwapChain(IDXGISwapChain* pSwapChain) {
    if (FAILED(pSwapChain->GetDevice(IID_PPV_ARGS(&g_device))) || !g_device) {
        return false;
    }
    g_device->GetImmediateContext(&g_context);

    DXGI_SWAP_CHAIN_DESC sd{};
    pSwapChain->GetDesc(&sd);
    g_hwnd = sd.OutputWindow;
    g_bbWidth  = sd.BufferDesc.Width;
    g_bbHeight = sd.BufferDesc.Height;

    CreateRenderTarget(pSwapChain);
    InstallGamePeekGate();

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange; // Never fight DQB2's Win32 SetCursor!
    io.MouseDrawCursor = false;
    io.IniFilename = nullptr; // keep game dir clean

    // Use local Windows fonts only; never ship a game font or Windows font.
    // Keep the glyph range alive until every font atlas build is complete.
    static ImVector<ImWchar> glyphRanges;
    ImFontGlyphRangesBuilder glyphBuilder;
    glyphBuilder.AddRanges(io.Fonts->GetGlyphRangesDefault());
    glyphBuilder.AddRanges(io.Fonts->GetGlyphRangesCyrillic());
    glyphBuilder.AddChar(0x040D); // Ѝ
    glyphBuilder.AddChar(0x045D); // ѝ
    glyphBuilder.AddChar(0x2116); // №
    glyphRanges.clear();
    glyphBuilder.BuildRanges(&glyphRanges);
    const char* uiFontPath = "C:\\Windows\\Fonts\\seguisb.ttf";
    if (GetFileAttributesA(uiFontPath) == INVALID_FILE_ATTRIBUTES) uiFontPath = "C:\\Windows\\Fonts\\segoeui.ttf";
    if (GetFileAttributesA(uiFontPath) != INVALID_FILE_ATTRIBUTES) {
        io.FontDefault = io.Fonts->AddFontFromFileTTF(uiFontPath, 21.0f, nullptr, glyphRanges.Data);
    }
    // A rounded Latin-only face cannot serve Bulgarian. Segoe UI Bold keeps
    // the same readable Cyrillic glyph coverage for both dialogue sizes.
    const char* dlgFontPath = "C:\\Windows\\Fonts\\segoeuib.ttf";
    if (GetFileAttributesA(dlgFontPath) != INVALID_FILE_ATTRIBUTES) {
        g_dialogueFont = io.Fonts->AddFontFromFileTTF(dlgFontPath, 28.0f, nullptr, glyphRanges.Data);
        g_dialogueSmallFont = io.Fonts->AddFontFromFileTTF(dlgFontPath, 21.0f, nullptr, glyphRanges.Data);
    }

    ApplyDragonQuestTheme();
    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX11_Init(g_device, g_context);

    AttachWndProcHook("Init");

    g_lastFrameTime = std::chrono::steady_clock::now();
    g_presentThreadId.store(GetCurrentThreadId());
    g_imguiReady.store(true);
    DQB2Log::Write("Overlay: first ImGui owner thread=%lu; queued Win32 input active.", GetCurrentThreadId());

    DQB2Log::Write("Overlay: ImGui DX11 initialized (hwnd=0x%p, %ux%u)",
                   g_hwnd, sd.BufferDesc.Width, sd.BufferDesc.Height);
    return true;
}

HRESULT STDMETHODCALLTYPE hkPresent(IDXGISwapChain* pSwapChain, UINT SyncInterval, UINT Flags) {
    if (!g_shutdownRequested.load()) {
        const DWORD owner = g_presentThreadId.load();
        if (owner && owner != GetCurrentThreadId()) return g_oPresent(pSwapChain, SyncInterval, Flags);
        if (!g_imguiReady) {
            InitImGuiFromSwapChain(pSwapChain);
        }
        if (g_imguiReady) {
            if (!g_mainRTV) {
                CreateRenderTarget(pSwapChain);
            }

            auto now = std::chrono::steady_clock::now();
            float dt = std::chrono::duration<float>(now - g_lastFrameTime).count();
            g_lastFrameTime = now;
            if (dt < 0.0f || dt > 0.25f) dt = 0.016f;

            if (ModManager::Instance().IsOnTitleScreen()) {
                g_quickPanel = 0;
                g_photoCaptureActive = false;
                g_photoSnapRequested = false;
            }

            // Re-verify WndProc chain once per second in case DQB2 or Steam Overlay re-subclassed the window!
            g_wndProcCheckTimer += dt;
            if (g_wndProcCheckTimer >= 1.0f) {
                g_wndProcCheckTimer = 0.0f;
                AttachWndProcHook("Reattach");
            }

            // Poll [H] Villagers, [J] Quests, [F1]/[Insert], [X] Close, and Live Photo [P] reliably every frame!
            PollOverlayHotkeys();
            g_inputFullMenu.store(g_fullMenuOpen);

            // If user pressed [P] in live photo viewfinder, grab the clean 3D game frame BEFORE ImGui renders!
            if (g_photoCaptureActive && g_photoSnapRequested) {
                g_photoSnapRequested = false;
                g_photoCaptureActive = false;
                CaptureLivePhotoFromSwapChain(pSwapChain, g_photoTargetKey, g_photoTargetName);
                g_quickPanel = g_photoReturnQuickPanel;
            }

            // Capture game mouse/keyboard ONLY when a mod window ([H]/[J]/[F1]) or [K] Bestow Title modal is open in-game!
            const bool modalWanted = (!ModManager::Instance().IsOnTitleScreen()) && ModManager::Instance().WantsModalCursor();
            const bool titleScreen=ModManager::Instance().IsOnTitleScreen();
            const bool captureNow = g_fullMenuOpen || (!titleScreen && (g_quickPanel != 0 || modalWanted));
            g_captureGameInput.store(captureNow);
            if (captureNow != g_prevCaptureState) {
                DQB2Proxy::OnCaptureInputChanged(captureNow);
                DQB2Log::Write("Overlay: game input capture %s (title=%d, tracked DI devices=%d)",captureNow?"on":"off",titleScreen?1:0,DQB2Proxy::GetTrackedDeviceCount());
                // Flush clean WM_KEYUP for movement/camera/action keys on BOTH modal open (unconditional, stops walking!)
                // and modal close (for any key not physically held) so DQB2 NEVER gets stuck walking in one direction!
                if (g_hwnd && !titleScreen) {
                    static constexpr UINT kMoveAndActionVks[] = {
                        'W', 'A', 'S', 'D', 'Q', 'E', 'R', 'F', 'C', 'V', 'Z', VK_SPACE,
                        VK_SHIFT, VK_LSHIFT, VK_RSHIFT, VK_CONTROL, VK_LCONTROL, VK_RCONTROL,
                        VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT
                    };
                    for (UINT vk : kMoveAndActionVks) {
                        if (captureNow || ((GetAsyncKeyState(static_cast<int>(vk)) & 0x8000) == 0)) {
                            UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) & 0xFFu;
                            LPARAM lUp = static_cast<LPARAM>(0xC0000001u | (scan << 16));
                            PostMessageW(g_hwnd, WM_KEYUP, static_cast<WPARAM>(vk), lUp);
                        }
                    }
                    if (captureNow) {
                        PostMessageW(g_hwnd, WM_LBUTTONUP, 0, 0);
                        PostMessageW(g_hwnd, WM_RBUTTONUP, 0, 0);
                    }
                }
                if (captureNow) {
                    if (g_oClipCursor) g_oClipCursor(nullptr);
                    else ClipCursor(nullptr);

                    g_wndProcSawModalLBtn.store(false);
                    g_wndProcSawModalRBtn.store(false);
                    g_fallbackLBtnDown = false;
                    g_fallbackRBtnDown = false;

                    // Start the cursor right in the center of the game window so it's immediately visible over [H]/[J]!
                    RECT rc{};
                    if (!titleScreen && g_hwnd && GetClientRect(g_hwnd, &rc)) {
                        int cw = rc.right - rc.left;
                        int ch = rc.bottom - rc.top;
                        POINT mid = { cw / 2, ch / 2 };
                        if (ClientToScreen(g_hwnd, &mid)) {
                            if (g_oSetCursorPos) g_oSetCursorPos(mid.x, mid.y);
                            else SetCursorPos(mid.x, mid.y);
                        }
                        if (!g_loggedModalDiag) {
                            g_loggedModalDiag = true;
                            DQB2Log::Write("Overlay: Modal cursor unlocked (diDevices=%d, setCurHook=%d, clipHook=%d, client=%dx%d, bb=%ux%u)",
                                           DQB2Proxy::GetTrackedDeviceCount(),
                                           g_setCursorHookOk ? 1 : 0, g_clipCursorHookOk ? 1 : 0,
                                           cw, ch, g_bbWidth, g_bbHeight);
                        }
                    }
                }
            }
            g_prevCaptureState = captureNow;

            ModManager::Instance().SetInteractiveOverlayOpen(IsOverlayInteractive());
            ModManager::Instance().Update(dt);
            SyncDismissableOverlayState();
            ModManager::Instance().Memory().ProcessPendingSpawnsOnPresentThread();

            // Update live reference player position for 3D camera ViewProj capture
            {
                const auto& gs = ModManager::Instance().Memory().GetSnapshot();
                if (gs.inGame && g_camCaptureEnabled.load()) {
                    g_camRefPx = gs.playerX;
                    g_camRefPy = gs.playerY;
                    g_camRefPz = gs.playerZ;
                    g_camRefValid = true;
                    if (!g_camMatrixReady.load()) {
                        g_camSearchThisFrame.store(true);
                    } else {
                        g_camMissFrames++;
                        if (g_camMissFrames > 45) {
                            g_lockedCamRes = nullptr;
                            g_camMatrixReady.store(false);
                            g_camSearchThisFrame.store(true);
                            g_camMissFrames = 0;
                        }
                    }
                } else {
                    g_camRefValid = false;
                    g_camMatrixReady.store(false);
                    g_camSearchThisFrame.store(false);
                    g_lockedCamRes = nullptr;
                }
            }

            DrainWindowInput();
            ImGui_ImplDX11_NewFrame();
            ImGui_ImplWin32_NewFrame();

            // Keep ImGui DisplaySize matched to DX11 backbuffer and map client mouse coordinates 1:1
            {
                ImGuiIO& io = ImGui::GetIO();
                float clientW = io.DisplaySize.x;
                float clientH = io.DisplaySize.y;
                float scaleX = 1.0f;
                float scaleY = 1.0f;
                if (g_bbWidth > 0 && g_bbHeight > 0 && clientW > 0.0f && clientH > 0.0f) {
                    io.DisplaySize = ImVec2(static_cast<float>(g_bbWidth), static_cast<float>(g_bbHeight));
                    scaleX = static_cast<float>(g_bbWidth)  / clientW;
                    scaleY = static_cast<float>(g_bbHeight) / clientH;
                }

                // Always feed live OS cursor position & button fallback while interactive so the cursor NEVER freezes!
                if (IsOverlayInteractive() && g_hwnd && IsGameWindowFocused()) {
                    POINT pt{};
                    if (GetCursorPos(&pt) && ScreenToClient(g_hwnd, &pt)) {
                        g_liveCursorX = static_cast<float>(pt.x) * scaleX;
                        g_liveCursorY = static_cast<float>(pt.y) * scaleY;
                        g_hasLiveCursor = true;
                        io.AddMousePosEvent(g_liveCursorX, g_liveCursorY);
                    }
                    if (captureNow) {
                        if (!g_wndProcSawModalLBtn.load()) {
                            bool lDown = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
                            if (lDown != g_fallbackLBtnDown) {
                                g_fallbackLBtnDown = lDown;
                                io.AddMouseButtonEvent(0, lDown);
                            }
                        }
                        if (!g_wndProcSawModalRBtn.load()) {
                            bool rDown = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
                            if (rDown != g_fallbackRBtnDown) {
                                g_fallbackRBtnDown = rDown;
                                io.AddMouseButtonEvent(1, rDown);
                            }
                        }
                    }
                }
            }

            ImGui::NewFrame();

            ModManager::Instance().Render(g_fullMenuOpen, g_titlePanelMinimized, g_quickPanel);

            // Render clean viewfinder brackets when live photo capture is active
            if (g_photoCaptureActive) {
                RenderLivePhotoViewfinder();
            }

            // Sync capture & close-key suppression immediately if user clicked the window X button or switched menus this frame
            SyncDismissableOverlayState();
            const bool modalAfter = (!ModManager::Instance().IsOnTitleScreen()) && ModManager::Instance().WantsModalCursor();
            const bool captureAfter = g_fullMenuOpen || ((!ModManager::Instance().IsOnTitleScreen()) && (g_quickPanel != 0 || modalAfter));
            if (captureAfter != g_prevCaptureState) {
                g_captureGameInput.store(captureAfter);
                DQB2Proxy::OnCaptureInputChanged(captureAfter);
                g_prevCaptureState = captureAfter;
            }

            // Draw our fallback software arrow ONLY if Windows is NOT already showing the OS cursor
            // (prevents two overlapping cursors while still guaranteeing 1 visible cursor in exclusive fullscreen!)
            if (IsOverlayInteractive()) {
                CURSORINFO ci{};
                ci.cbSize = sizeof(ci);
                const bool osCursorVisible = (GetCursorInfo(&ci) != FALSE) &&
                                             ((ci.flags & CURSOR_SHOWING) != 0) &&
                                             (ci.hCursor != nullptr);
                if (!osCursorVisible) {
                    ImVec2 mp = ImGui::GetIO().MousePos;
                    if ((mp.x < 0.0f || mp.y < 0.0f) && g_hasLiveCursor) {
                        mp = ImVec2(g_liveCursorX, g_liveCursorY);
                    }
                    if (mp.x >= 0.0f && mp.y >= 0.0f) {
                        ImDrawList* dl = ImGui::GetForegroundDrawList();
                        ImVec2 p0 = mp;
                        ImVec2 p1(mp.x,         mp.y + 23.0f);
                        ImVec2 p2(mp.x + 6.5f,  mp.y + 17.0f);
                        ImVec2 p3(mp.x + 16.5f, mp.y + 16.5f);
                        ImVec2 s0(p0.x + 1.5f, p0.y + 1.5f), s1(p1.x + 1.5f, p1.y + 1.5f),
                               s2(p2.x + 1.5f, p2.y + 1.5f), s3(p3.x + 1.5f, p3.y + 1.5f);
                        dl->AddTriangleFilled(s0, s1, s2, IM_COL32(0, 0, 0, 130));
                        dl->AddTriangleFilled(s0, s2, s3, IM_COL32(0, 0, 0, 130));
                        dl->AddTriangleFilled(p0, p1, p2, IM_COL32(255, 224, 96, 255));
                        dl->AddTriangleFilled(p0, p2, p3, IM_COL32(255, 240, 165, 255));
                        ImVec2 outline[5] = { p0, p1, p2, p3, p0 };
                        dl->AddPolyline(outline, 5, IM_COL32(14, 18, 36, 255), 0, 2.0f);
                    }
                }
            }

            ImGui::Render();
            g_inputFullMenu.store(g_fullMenuOpen);
            g_inputInteractive.store(IsOverlayInteractive());
            g_inputCaptureMouse.store(ImGui::GetIO().WantCaptureMouse);
            g_inputCaptureKeyboard.store(ImGui::GetIO().WantCaptureKeyboard);
            g_typingTextNow.store(ImGui::GetIO().WantTextInput);

            if (g_mainRTV && g_context) {
                g_inImGuiRender.store(true);
                ID3D11RenderTargetView* prevRTV = nullptr;
                ID3D11DepthStencilView* prevDSV = nullptr;
                g_context->OMGetRenderTargets(1, &prevRTV, &prevDSV);

                g_context->OMSetRenderTargets(1, &g_mainRTV, nullptr);
                ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

                g_context->OMSetRenderTargets(1, &prevRTV, prevDSV);
                if (prevRTV) prevRTV->Release();
                if (prevDSV) prevDSV->Release();
                g_inImGuiRender.store(false);
            }
        }
    }

    return g_oPresent(pSwapChain, SyncInterval, Flags);
}

HRESULT STDMETHODCALLTYPE hkResizeBuffers(
    IDXGISwapChain* pSwapChain,
    UINT BufferCount,
    UINT Width,
    UINT Height,
    DXGI_FORMAT NewFormat,
    UINT SwapChainFlags) {
    CleanupRenderTarget();
    HRESULT hr = g_oResizeBuffers(pSwapChain, BufferCount, Width, Height, NewFormat, SwapChainFlags);
    if (SUCCEEDED(hr) && g_imguiReady) {
        g_bbWidth  = Width;
        g_bbHeight = Height;
        CreateRenderTarget(pSwapChain);
    }
    return hr;
}

bool GetSwapChainVTable(void** outPresent, void** outResizeBuffers,
                        void** outCtxMap = nullptr, void** outCtxUnmap = nullptr, void** outCtxUpdateSub = nullptr) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"DQB2ModLoaderDummyDX11";
    RegisterClassExW(&wc);

    HWND dummyHwnd = CreateWindowExW(
        0, wc.lpszClassName, L"Dummy", WS_OVERLAPPEDWINDOW,
        0, 0, 100, 100, nullptr, nullptr, wc.hInstance, nullptr);
    if (!dummyHwnd) {
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return false;
    }

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 1;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = dummyHwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    IDXGISwapChain* pSwap = nullptr;
    ID3D11Device* pDev = nullptr;
    ID3D11DeviceContext* pCtx = nullptr;
    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;

    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
        &fl, 1, D3D11_SDK_VERSION, &sd, &pSwap, &pDev, nullptr, &pCtx);

    if (FAILED(hr)) {
        hr = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
            &fl, 1, D3D11_SDK_VERSION, &sd, &pSwap, &pDev, nullptr, &pCtx);
    }

    bool ok = false;
    if (SUCCEEDED(hr) && pSwap) {
        void** vtable = *reinterpret_cast<void***>(pSwap);
        *outPresent       = vtable[8];
        *outResizeBuffers = vtable[13];
        if (pCtx) {
            void** ctxVt = *reinterpret_cast<void***>(pCtx);
            if (outCtxMap)       *outCtxMap       = ctxVt[14];
            if (outCtxUnmap)     *outCtxUnmap     = ctxVt[15];
            if (outCtxUpdateSub) *outCtxUpdateSub = ctxVt[48];
        }
        ok = true;
    }

    if (pSwap) pSwap->Release();
    if (pDev)  pDev->Release();
    if (pCtx)  pCtx->Release();
    DestroyWindow(dummyHwnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    return ok;
}

void ResolveDirectories(HMODULE selfModule) {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(selfModule, path, MAX_PATH);
    std::wstring full(path);
    size_t slash = full.find_last_of(L"\\/");
    g_gameDir = (slash == std::wstring::npos) ? L"." : full.substr(0, slash);
    g_modsDir = g_gameDir + L"\\mods";
    CreateDirectoryW(g_modsDir.c_str(), nullptr);
}

} // namespace

std::wstring GetGameDirectory() { return g_gameDir; }
std::wstring GetModsDirectory() { return g_modsDir; }

BOOL CALLBACK InitMinHookCallback(PINIT_ONCE, PVOID, PVOID*) {
    MH_STATUS st = MH_Initialize();
    g_mhInitOk = (st == MH_OK || st == MH_ERROR_ALREADY_INITIALIZED);
    return g_mhInitOk ? TRUE : FALSE;
}

bool EnsureMinHookInitialized() {
    InitOnceExecuteOnce(&g_mhInitOnce, InitMinHookCallback, nullptr, nullptr);
    return g_mhInitOk;
}

bool ShouldCaptureGameInput() {
    return g_captureGameInput.load();
}

bool ShouldSuppressCloseKey() {
    if (g_suppressCloseKeyUntilUp.load()) return true;
    return !g_typingTextNow.load() && g_hasDismissableOverlay.load();
}

bool ShouldSuppressTalkKey() {
    if (g_suppressTalkKeyUntilUp.load()) return true;
    return !g_typingTextNow.load() && g_hasTalkTargetNow.load();
}

void RequestShutdown() {
    g_shutdownRequested.store(true);
}

void* GetOfficialPortraitAtlasSRV() {
    if (!g_officialPortraitAtlasSRV && !g_triedLoadOfficialAtlas && g_device) {
        g_triedLoadOfficialAtlas = true;
        std::wstring path = BuildPortraitFilePath("dqb2_portraits.bin");
        std::ifstream in(path, std::ios::binary);
        if (!in.is_open()) {
            std::wstring alt1 = g_modsDir + L"\\mods\\portraits\\dqb2_portraits.bin";
            in.open(alt1, std::ios::binary);
        }
        if (!in.is_open()) {
            std::wstring alt2 = g_modsDir + L"\\dqb2_portraits.bin";
            in.open(alt2, std::ios::binary);
        }
        if (in.is_open()) {
            char magic[8] = {};
            uint32_t w = 0, h = 0;
            in.read(magic, 8);
            in.read(reinterpret_cast<char*>(&w), 4);
            in.read(reinterpret_cast<char*>(&h), 4);
            bool isV3 = (std::memcmp(magic, "DQB2PRT3", 8) == 0);
            bool isV2 = (std::memcmp(magic, "DQB2PRT2", 8) == 0);
            bool isV1 = (std::memcmp(magic, "DQB2PORT", 8) == 0);
            if (in.good() && (isV3 || isV2 || isV1) && w == 1024 && h == 1024) {
                if (isV3) {
                    in.read(reinterpret_cast<char*>(g_atlasTileRefs), sizeof(g_atlasTileRefs));
                }
                const size_t planeBytes = static_cast<size_t>(w) * static_cast<size_t>(h) * 4;
                g_atlasRgba.resize(planeBytes);
                in.read(reinterpret_cast<char*>(g_atlasRgba.data()), static_cast<std::streamsize>(planeBytes));
                if (in.good()) {
                    g_officialPortraitAtlasSRV = CreateSRVFromRGBA8(g_atlasRgba.data(), w, h);
                    if (isV3 || isV2) {
                        g_atlasMask.resize(planeBytes);
                        in.read(reinterpret_cast<char*>(g_atlasMask.data()), static_cast<std::streamsize>(planeBytes));
                        g_hasAtlasMask = in.good();
                        g_atlasIsV3 = (isV3 && g_hasAtlasMask);
                        if (!g_hasAtlasMask) g_atlasMask.clear();
                    }
                } else {
                    g_atlasRgba.clear();
                }
            }
        }
        DQB2Log::Write("Overlay: Official DQB2 portrait atlas %s",
                       g_officialPortraitAtlasSRV
                           ? (g_atlasIsV3 ? "LOADED v3 (1024x1024, 64 portraits + 4-channel hair/skin/eye/outfit masks)!"
                                          : (g_hasAtlasMask ? "LOADED v2 (1024x1024, 64 portraits + dynamic hair/skin masks)!"
                                                            : "LOADED v1 (1024x1024, 64 real portraits)!"))
                           : "not found in mods\\portraits\\");
    }
    return reinterpret_cast<void*>(g_officialPortraitAtlasSRV);
}

void* GetRecoloredPortraitSRV(int tileIdx,
                              uint8_t hairR, uint8_t hairG, uint8_t hairB,
                              uint8_t skinR, uint8_t skinG, uint8_t skinB,
                              bool recolorHair, bool recolorSkin,
                              uint8_t eyeR, uint8_t eyeG, uint8_t eyeB,
                              bool recolorEyes,
                              uint8_t outfitR, uint8_t outfitG, uint8_t outfitB,
                              bool recolorOutfit) {
    if (!GetOfficialPortraitAtlasSRV() || !g_hasAtlasMask || !g_device) return nullptr;
    const bool doEyes   = (g_atlasIsV3 && recolorEyes);
    const bool doOutfit = (g_atlasIsV3 && recolorOutfit);
    if (tileIdx < 0 || tileIdx >= 64 || (!recolorHair && !recolorSkin && !doEyes && !doOutfit)) return nullptr;

    RecolorPortraitKey key;
    key.tile  = tileIdx;
    key.flags = (recolorHair ? 1 : 0) | (recolorSkin ? 2 : 0) | (doEyes ? 4 : 0) | (doOutfit ? 8 : 0);
    if (recolorHair) { key.hR = hairR;   key.hG = hairG;   key.hB = hairB; }
    if (recolorSkin) { key.sR = skinR;   key.sG = skinG;   key.sB = skinB; }
    if (doEyes)      { key.eR = eyeR;    key.eG = eyeG;    key.eB = eyeB; }
    if (doOutfit)    { key.oR = outfitR; key.oG = outfitG; key.oB = outfitB; }

    auto it = g_recoloredPortraitSRVs.find(key);
    if (it != g_recoloredPortraitSRVs.end()) {
        return reinterpret_cast<void*>(it->second);
    }

    // Cap cached dynamic textures cleanly so VRAM usage stays tiny even across huge multi-island villages
    if (g_recoloredPortraitSRVs.size() >= 384) {
        for (auto& kv : g_recoloredPortraitSRVs) {
            if (kv.second) kv.second->Release();
        }
        g_recoloredPortraitSRVs.clear();
    }

    constexpr int kTileDim = 128;
    const int tileCol = tileIdx % 8;
    const int tileRow = tileIdx / 8;
    const int srcX0 = tileCol * kTileDim;
    const int srcY0 = tileRow * kTileDim;

    const float thr = static_cast<float>(hairR);
    const float thg = static_cast<float>(hairG);
    const float thb = static_cast<float>(hairB);
    const float srT = 0.44f + 0.56f * (static_cast<float>(skinR) / 255.0f);
    const float sgT = 0.44f + 0.56f * (static_cast<float>(skinG) / 255.0f);
    const float sbT = 0.44f + 0.56f * (static_cast<float>(skinB) / 255.0f);
    const float ter = static_cast<float>(eyeR);
    const float teg = static_cast<float>(eyeG);
    const float teb = static_cast<float>(eyeB);
    const float tor = static_cast<float>(outfitR);
    const float tog = static_cast<float>(outfitG);
    const float tob = static_cast<float>(outfitB);

    const float v3AvgHL = g_atlasIsV3 ? (std::max)(0.18f, static_cast<float>(g_atlasTileRefs[tileIdx][0]) / 255.0f) : 0.50f;
    const float v3AvgSL = g_atlasIsV3 ? (std::max)(0.45f, static_cast<float>(g_atlasTileRefs[tileIdx][1]) / 255.0f) : 0.78f;
    const float v3AvgEL = g_atlasIsV3 ? (std::max)(0.22f, static_cast<float>(g_atlasTileRefs[tileIdx][2]) / 255.0f) : 0.36f;
    const float v3AvgOL = g_atlasIsV3 ? (std::max)(0.22f, static_cast<float>(g_atlasTileRefs[tileIdx][3]) / 255.0f) : 0.45f;

    std::vector<unsigned char> out(kTileDim * kTileDim * 4);
    for (int y = 0; y < kTileDim; ++y) {
        const size_t atlasRowOff = (static_cast<size_t>(srcY0 + y) * 1024 + static_cast<size_t>(srcX0)) * 4;
        const size_t dstRowOff   = static_cast<size_t>(y) * kTileDim * 4;
        for (int x = 0; x < kTileDim; ++x) {
            const size_t si = atlasRowOff + static_cast<size_t>(x) * 4;
            const size_t di = dstRowOff   + static_cast<size_t>(x) * 4;
            const unsigned char a = g_atlasRgba[si + 3];
            out[di + 3] = a;
            if (a < 10) {
                out[di + 0] = g_atlasRgba[si + 0];
                out[di + 1] = g_atlasRgba[si + 1];
                out[di + 2] = g_atlasRgba[si + 2];
                continue;
            }
            float r = static_cast<float>(g_atlasRgba[si + 0]);
            float g = static_cast<float>(g_atlasRgba[si + 1]);
            float b = static_cast<float>(g_atlasRgba[si + 2]);
            const float wh = recolorHair ? (static_cast<float>(g_atlasMask[si + 0]) / 255.0f) : 0.0f;
            const float ws = recolorSkin ? (static_cast<float>(g_atlasMask[si + 1]) / 255.0f) : 0.0f;
            const float we = doEyes      ? (static_cast<float>(g_atlasMask[si + 2]) / 255.0f) : 0.0f;
            const float wo = doOutfit    ? (static_cast<float>(g_atlasMask[si + 3]) / 255.0f) : 0.0f;
            const float avgSL = g_atlasIsV3 ? v3AvgSL
                : ((g_atlasMask[si + 2] >= 64) ? (static_cast<float>(g_atlasMask[si + 2]) / 255.0f) : 0.78f);
            const float avgHL = g_atlasIsV3 ? v3AvgHL
                : (std::max)(0.18f, static_cast<float>(g_atlasMask[si + 3]) / 255.0f);

            if (wh > 0.01f) {
                const float luma  = (0.299f * r + 0.587f * g + 0.114f * b) / 255.0f;
                const float ratio = luma / avgHL;
                float nr, ng, nb;
                if (ratio > 1.15f) {
                    const float spec = (std::min)(0.58f, (ratio - 1.15f) * 0.48f);
                    nr = thr * 1.15f + (255.0f - thr * 1.15f) * spec;
                    ng = thg * 1.15f + (255.0f - thg * 1.15f) * spec;
                    nb = thb * 1.15f + (255.0f - thb * 1.15f) * spec;
                } else {
                    const float sh = std::pow((std::max)(0.0f, ratio), 1.04f);
                    nr = thr * sh;
                    ng = thg * sh;
                    nb = thb * sh;
                }
                nr = (std::max)(0.0f, (std::min)(255.0f, nr));
                ng = (std::max)(0.0f, (std::min)(255.0f, ng));
                nb = (std::max)(0.0f, (std::min)(255.0f, nb));
                r = r * (1.0f - wh) + nr * wh;
                g = g * (1.0f - wh) + ng * wh;
                b = b * (1.0f - wh) + nb * wh;
            }
            if (ws > 0.01f) {
                const float norm = (std::max)(0.92f, (std::min)(1.22f, 0.78f / (std::max)(0.45f, avgSL)));
                float nr = r * norm * srT;
                float ng = g * norm * sgT;
                float nb = b * norm * sbT;
                const float mx = (std::max)(nr, (std::max)(ng, nb));
                if (mx > 255.0f) {
                    const float sc = 255.0f / mx;
                    nr *= sc; ng *= sc; nb *= sc;
                }
                r = r * (1.0f - ws) + (std::max)(0.0f, nr) * ws;
                g = g * (1.0f - ws) + (std::max)(0.0f, ng) * ws;
                b = b * (1.0f - ws) + (std::max)(0.0f, nb) * ws;
            }
            if (we > 0.01f) {
                const float luma  = (0.299f * r + 0.587f * g + 0.114f * b) / 255.0f;
                const float ratio = (std::max)(0.32f, (std::min)(1.38f, luma / v3AvgEL));
                const float nr = (std::max)(0.0f, (std::min)(255.0f, ter * ratio));
                const float ng = (std::max)(0.0f, (std::min)(255.0f, teg * ratio));
                const float nb = (std::max)(0.0f, (std::min)(255.0f, teb * ratio));
                r = r * (1.0f - we) + nr * we;
                g = g * (1.0f - we) + ng * we;
                b = b * (1.0f - we) + nb * we;
            }
            if (wo > 0.01f) {
                const float luma  = (0.299f * r + 0.587f * g + 0.114f * b) / 255.0f;
                const float ratio = (std::max)(0.28f, (std::min)(1.42f, luma / v3AvgOL));
                const float nr = (std::max)(0.0f, (std::min)(255.0f, tor * ratio));
                const float ng = (std::max)(0.0f, (std::min)(255.0f, tog * ratio));
                const float nb = (std::max)(0.0f, (std::min)(255.0f, tob * ratio));
                r = r * (1.0f - wo) + nr * wo;
                g = g * (1.0f - wo) + ng * wo;
                b = b * (1.0f - wo) + nb * wo;
            }
            out[di + 0] = static_cast<unsigned char>((std::max)(0.0f, (std::min)(255.0f, std::round(r))));
            out[di + 1] = static_cast<unsigned char>((std::max)(0.0f, (std::min)(255.0f, std::round(g))));
            out[di + 2] = static_cast<unsigned char>((std::max)(0.0f, (std::min)(255.0f, std::round(b))));
        }
    }

    ID3D11ShaderResourceView* srv = CreateSRVFromRGBA8(out.data(), kTileDim, kTileDim);
    g_recoloredPortraitSRVs[key] = srv;
    return reinterpret_cast<void*>(srv);
}

void* GetCustomPortraitSRV(const std::string& photoKey) {
    if (photoKey.empty() || !g_device) return nullptr;
    auto it = g_customPortraitSRVs.find(photoKey);
    if (it != g_customPortraitSRVs.end()) {
        return reinterpret_cast<void*>(it->second);
    }
    std::wstring path = BuildPortraitFilePath("photo_" + photoKey + ".bin");
    ID3D11ShaderResourceView* srv = LoadRawPortraitFile(path, "DQB2PHOT");
    g_customPortraitSRVs[photoKey] = srv; // cache nullptr too so we never spam disk I/O every frame!
    return reinterpret_cast<void*>(srv);
}

bool HasCustomPortrait(const std::string& photoKey) {
    return GetCustomPortraitSRV(photoKey) != nullptr;
}

void DeleteCustomPortrait(const std::string& photoKey) {
    if (photoKey.empty()) return;
    auto it = g_customPortraitSRVs.find(photoKey);
    if (it != g_customPortraitSRVs.end()) {
        if (it->second) it->second->Release();
        it->second = nullptr;
    }
    std::wstring path = BuildPortraitFilePath("photo_" + photoKey + ".bin");
    DeleteFileW(path.c_str());
}

void StartLivePhotoCapture(const std::string& photoKey, const std::string& displayName) {
    if (photoKey.empty() || ModManager::Instance().IsOnTitleScreen()) return;
    g_photoTargetKey = photoKey;
    g_photoTargetName = displayName.empty() ? "Villager" : displayName;
    g_photoReturnQuickPanel = (g_quickPanel != 0) ? g_quickPanel : 1;
    g_fullMenuOpen = false;
    g_quickPanel = 0;
    g_photoCaptureActive = true;
    g_photoSnapRequested = false;
}

bool IsLivePhotoCaptureActive() {
    return g_photoCaptureActive;
}

bool NativeChromeReady() { return NativeChrome::Ready(g_device, g_uiSrgbTarget.load()); }

ImVec4 UiColor(unsigned hex, float alpha) {
    // ImGui supplies vertex colors in the render target's working space.
    // Convert display-referred palette values for an sRGB render target.
    const bool srgb = g_uiSrgbTarget.load();
    const auto channel = [srgb](unsigned v) {
        const float x = (v & 255u) / 255.0f;
        return !srgb ? x : (x <= 0.04045f ? x / 12.92f : std::pow((x + 0.055f) / 1.055f, 2.4f));
    };
    return ImVec4(channel(hex >> 16), channel(hex >> 8), channel(hex), alpha);
}

ImFont* GetDialogueFont() {
    return g_dialogueFont ? g_dialogueFont : ImGui::GetFont();
}

ImFont* GetDialogueSmallFont() {
    return g_dialogueSmallFont ? g_dialogueSmallFont : ImGui::GetFont();
}

namespace {

// Builds a smooth rounded organic comic-bubble polygon matching DQB2's native black-and-white dialogue bubbles!
void BuildDqb2BubblePoly(ImVec2 pMin, ImVec2 pMax, float radius, float taperX, float tiltY, std::vector<ImVec2>& pts) {
    pts.clear();
    const float w = pMax.x - pMin.x;
    const float h = pMax.y - pMin.y;
    const float r = (std::min)(radius, (std::min)(w, h) * 0.42f);

    // 4 slightly organic corner centers (subtle playful DQB2 comic silhouette: top-left rises slightly, bottom tucks subtly)
    const ImVec2 cTL(pMin.x + r,          pMin.y + r - tiltY);
    const ImVec2 cTR(pMax.x - r,          pMin.y + r + tiltY * 0.6f);
    const ImVec2 cBR(pMax.x - r - taperX, pMax.y - r);
    const ImVec2 cBL(pMin.x + r + taperX, pMax.y - r + tiltY * 0.35f);

    constexpr int kArcSteps = 8;
    constexpr float kPi = 3.14159265f;
    auto pushArc = [&](ImVec2 c, float a0, float a1) {
        for (int i = 0; i <= kArcSteps; ++i) {
            float a = a0 + (a1 - a0) * (static_cast<float>(i) / static_cast<float>(kArcSteps));
            pts.push_back(ImVec2(c.x + std::cos(a) * r, c.y + std::sin(a) * r));
        }
    };

    pushArc(cTL, kPi,          kPi * 1.5f);
    pushArc(cTR, kPi * 1.5f,   kPi * 2.0f);
    pushArc(cBR, 0.0f,         kPi * 0.5f);
    pushArc(cBL, kPi * 0.5f,   kPi);
}

void DrawDqb2BubbleShape(ImDrawList* dl, ImVec2 pMin, ImVec2 pMax, float radius, float taperX, float tiltY,
                         float borderThick, float alpha) {
    const int aFill   = static_cast<int>(238.0f * alpha);
    const int aBorder = static_cast<int>(252.0f * alpha);
    const int aShad   = static_cast<int>(115.0f * alpha);

    std::vector<ImVec2> shadowPts;
    BuildDqb2BubblePoly(ImVec2(pMin.x + 4.0f, pMin.y + 6.0f), ImVec2(pMax.x + 4.0f, pMax.y + 6.0f),
                        radius, taperX, tiltY, shadowPts);
    dl->AddConvexPolyFilled(shadowPts.data(), static_cast<int>(shadowPts.size()), IM_COL32(0, 0, 0, aShad));

    std::vector<ImVec2> pts;
    BuildDqb2BubblePoly(pMin, pMax, radius, taperX, tiltY, pts);
    dl->AddConvexPolyFilled(pts.data(), static_cast<int>(pts.size()), IM_COL32(7, 8, 12, aFill));
    dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), IM_COL32(255, 255, 255, aBorder),
                    ImDrawFlags_Closed, borderThick);
}

void DrawShadowedText(ImDrawList* dl, ImFont* font, float fontSize, ImVec2 pos, ImU32 col,
                      const char* text, float wrapWidth = 0.0f, float alpha = 1.0f) {
    if (!text || !text[0]) return;
    const int aShad = static_cast<int>(190.0f * alpha);
    dl->AddText(font, fontSize, ImVec2(pos.x + 2.0f, pos.y + 2.0f), IM_COL32(0, 0, 0, aShad), text, nullptr, wrapWidth);
    dl->AddText(font, fontSize, pos, col, text, nullptr, wrapWidth);
}

float MeasureKeyCapWidth(ImFont* font, float fontSize, const std::string& keyText) {
    ImVec2 ts = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, keyText.c_str());
    return (std::max)(fontSize + 8.0f, ts.x + 14.0f);
}

// Draws DQB2's signature crisp white rounded key-cap square with bold dark key letter (matching [C] / [R] in-game!)
float DrawNativeKeyCap(ImDrawList* dl, ImFont* font, float fontSize, ImVec2 pos, const std::string& keyText, float alpha) {
    ImVec2 ts = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, keyText.c_str());
    const float capH = fontSize + 5.0f;
    const float capW = (std::max)(capH, ts.x + 14.0f);
    const ImVec2 cMin(pos.x, pos.y);
    const ImVec2 cMax(pos.x + capW, pos.y + capH);
    const int aSolid = static_cast<int>(250.0f * alpha);

    dl->AddRectFilled(ImVec2(cMin.x + 1.5f, cMin.y + 2.0f), ImVec2(cMax.x + 1.5f, cMax.y + 2.0f),
                      IM_COL32(0, 0, 0, static_cast<int>(140.0f * alpha)), 6.0f);
    dl->AddRectFilled(cMin, cMax, IM_COL32(250, 250, 248, aSolid), 6.0f);
    dl->AddRect(cMin, cMax, IM_COL32(24, 26, 34, aSolid), 6.0f, 0, 1.8f);
    ImVec2 textPos(cMin.x + (capW - ts.x) * 0.5f, cMin.y + (capH - ts.y) * 0.5f - 0.5f);
    dl->AddText(font, fontSize, textPos, IM_COL32(14, 16, 22, aSolid), keyText.c_str());
    return capW;
}

} // namespace

void RenderNativeDialogueBox(const NativeDialogueSpec& spec) {
    const float alpha = (std::max)(0.0f, (std::min)(1.0f, spec.alpha));
    if (alpha <= 0.01f) return;

    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    ImFont* mainFont  = GetDialogueFont();
    ImFont* smallFont = GetDialogueSmallFont();
    if (!mainFont) mainFont = ImGui::GetFont();
    if (!smallFont) smallFont = mainFont;

    const float mainSz  = mainFont->FontSize;
    const float smallSz = smallFont->FontSize;

    const float screenW = io.DisplaySize.x;
    const float screenH = io.DisplaySize.y;
    const float boxW = (std::min)(940.0f, (std::max)(560.0f, screenW - 140.0f));
    const float padX = 36.0f;
    const float padTop = 32.0f;
    const float padBot = (!spec.footerKey1.empty() || !spec.footerKey2.empty()) ? 48.0f : 36.0f;
    const float wrapW = boxW - padX * 2.0f;

    ImVec2 bodySz = spec.bodyText.empty()
        ? ImVec2(0.0f, mainSz)
        : mainFont->CalcTextSizeA(mainSz, FLT_MAX, wrapW, spec.bodyText.c_str());
    ImVec2 acc1Sz = spec.accentLine1.empty()
        ? ImVec2(0.0f, 0.0f)
        : smallFont->CalcTextSizeA(smallSz, FLT_MAX, wrapW, spec.accentLine1.c_str());
    ImVec2 acc2Sz = spec.accentLine2.empty()
        ? ImVec2(0.0f, 0.0f)
        : smallFont->CalcTextSizeA(smallSz, FLT_MAX, wrapW, spec.accentLine2.c_str());

    float contentH = (std::max)(mainSz * 1.4f, bodySz.y);
    if (!spec.accentLine1.empty()) contentH += 12.0f + acc1Sz.y;
    if (!spec.accentLine2.empty()) contentH += 7.0f  + acc2Sz.y;

    const float boxH = (std::max)(132.0f, padTop + contentH + padBot);
    const float boxX = (screenW - boxW) * 0.5f;
    const float boxY = screenH - boxH - 36.0f;
    const ImVec2 bMin(boxX, boxY);
    const ImVec2 bMax(boxX + boxW, boxY + boxH);

    // 1) Main DQB2 Black-and-White Organic Dialogue Box
    DrawDqb2BubbleShape(dl, bMin, bMax, 24.0f, 6.0f, 3.5f, 3.8f, alpha);

    // 2) Speaker Nameplate straddling the top-left edge (authentic DQB2 yellow rounded name!)
    if (!spec.speakerName.empty()) {
        ImVec2 nameSz = mainFont->CalcTextSizeA(mainSz, FLT_MAX, 0.0f, spec.speakerName.c_str());
        ImVec2 tagSz  = spec.speakerTag.empty()
            ? ImVec2(0.0f, 0.0f)
            : smallFont->CalcTextSizeA(smallSz, FLT_MAX, 0.0f, spec.speakerTag.c_str());
        const float tagGap = spec.speakerTag.empty() ? 0.0f : 14.0f;
        const float pillW = nameSz.x + tagGap + tagSz.x + 38.0f;
        const float pillH = mainSz + 14.0f;
        const ImVec2 pMin(boxX + 26.0f, boxY - pillH * 0.62f);
        const ImVec2 pMax(pMin.x + pillW, pMin.y + pillH);

        DrawDqb2BubbleShape(dl, pMin, pMax, 15.0f, 3.0f, 1.5f, 3.2f, alpha);

        const int aTxt = static_cast<int>(255.0f * alpha);
        ImVec2 nPos(pMin.x + 19.0f, pMin.y + (pillH - nameSz.y) * 0.5f - 1.0f);
        DrawShadowedText(dl, mainFont, mainSz, nPos, IM_COL32(255, 220, 74, aTxt), spec.speakerName.c_str(), 0.0f, alpha);
        if (!spec.speakerTag.empty()) {
            ImVec2 tPos(nPos.x + nameSz.x + tagGap, pMin.y + (pillH - tagSz.y) * 0.5f);
            DrawShadowedText(dl, smallFont, smallSz, tPos, IM_COL32(204, 214, 232, static_cast<int>(235.0f * alpha)),
                             spec.speakerTag.c_str(), 0.0f, alpha);
        }
    }

    // 3) Spoken Dialogue Body (pure bright white rounded bold text — NO quotation marks!)
    const int aTxt = static_cast<int>(255.0f * alpha);
    float curY = boxY + padTop;
    if (!spec.bodyText.empty()) {
        DrawShadowedText(dl, mainFont, mainSz, ImVec2(boxX + padX, curY),
                         IM_COL32(255, 255, 255, aTxt), spec.bodyText.c_str(), wrapW, alpha);
        curY += bodySz.y;
    }

    // 4) Optional Objective / Reward / Family highlight lines in exact DQB2 palette
    if (!spec.accentLine1.empty()) {
        curY += 12.0f;
        ImU32 col1 = spec.accent1Pink ? IM_COL32(255, 160, 200, aTxt) : IM_COL32(102, 228, 255, aTxt);
        DrawShadowedText(dl, smallFont, smallSz, ImVec2(boxX + padX, curY), col1,
                         spec.accentLine1.c_str(), wrapW, alpha);
        curY += acc1Sz.y;
    }
    if (!spec.accentLine2.empty()) {
        curY += 7.0f;
        ImU32 col2 = spec.accent2Green ? IM_COL32(118, 245, 152, aTxt) : IM_COL32(255, 220, 74, aTxt);
        DrawShadowedText(dl, smallFont, smallSz, ImVec2(boxX + padX, curY), col2,
                         spec.accentLine2.c_str(), wrapW, alpha);
    }

    // 5) Iconic Dragon Quest bouncing confirm arrow at bottom-center
    if (spec.showBounceArrow && !spec.hasChoices) {
        const float bob = std::sin(spec.animTime * 6.8f) * 3.5f;
        const float cx = boxX + boxW * 0.5f;
        const float cy = bMax.y - 16.0f + bob;
        ImVec2 t0(cx - 9.0f, cy - 5.0f);
        ImVec2 t1(cx + 9.0f, cy - 5.0f);
        ImVec2 t2(cx,        cy + 7.0f);
        dl->AddTriangleFilled(ImVec2(t0.x + 1.5f, t0.y + 2.0f), ImVec2(t1.x + 1.5f, t1.y + 2.0f),
                              ImVec2(t2.x + 1.5f, t2.y + 2.0f), IM_COL32(0, 0, 0, static_cast<int>(160.0f * alpha)));
        dl->AddTriangleFilled(t0, t1, t2, IM_COL32(255, 226, 86, aTxt));
    }

    // 6) Subtle native white key-cap controls tucked cleanly at the bottom-right corner
    if (!spec.footerKey1.empty() || !spec.footerKey2.empty()) {
        const float kSz = smallSz - 3.0f;
        float totalW = 0.0f;
        if (!spec.footerKey1.empty()) {
            totalW += MeasureKeyCapWidth(smallFont, kSz, spec.footerKey1) + 6.0f +
                      smallFont->CalcTextSizeA(kSz, FLT_MAX, 0.0f, spec.footerLabel1.c_str()).x;
        }
        if (!spec.footerKey2.empty()) {
            if (totalW > 0.0f) totalW += 18.0f;
            totalW += MeasureKeyCapWidth(smallFont, kSz, spec.footerKey2) + 6.0f +
                      smallFont->CalcTextSizeA(kSz, FLT_MAX, 0.0f, spec.footerLabel2.c_str()).x;
        }
        float fx = bMax.x - 28.0f - totalW;
        const float fy = bMax.y - kSz - 12.0f;
        const ImU32 lblCol = IM_COL32(215, 222, 236, static_cast<int>(230.0f * alpha));
        if (!spec.footerKey1.empty()) {
            fx += DrawNativeKeyCap(dl, smallFont, kSz, ImVec2(fx, fy), spec.footerKey1, alpha) + 6.0f;
            DrawShadowedText(dl, smallFont, kSz, ImVec2(fx, fy + 2.0f), lblCol, spec.footerLabel1.c_str(), 0.0f, alpha);
            fx += smallFont->CalcTextSizeA(kSz, FLT_MAX, 0.0f, spec.footerLabel1.c_str()).x + 18.0f;
        }
        if (!spec.footerKey2.empty()) {
            fx += DrawNativeKeyCap(dl, smallFont, kSz, ImVec2(fx, fy), spec.footerKey2, alpha) + 6.0f;
            DrawShadowedText(dl, smallFont, kSz, ImVec2(fx, fy + 2.0f), lblCol, spec.footerLabel2.c_str(), 0.0f, alpha);
        }
    }

    // 7) Authentic DQB2 Tilted Choice Bubble floating right above the top-right edge (exact "Yes / No" menu bubble!)
    if (spec.hasChoices && !spec.choice1Label.empty()) {
        const float cFontSz = mainSz - 2.0f;
        const float kSz     = smallSz - 2.0f;
        const float k1W = spec.choice1Key.empty() ? 0.0f : (MeasureKeyCapWidth(smallFont, kSz, spec.choice1Key) + 10.0f);
        const float k2W = spec.choice2Key.empty() ? 0.0f : (MeasureKeyCapWidth(smallFont, kSz, spec.choice2Key) + 10.0f);
        ImVec2 c1Sz = mainFont->CalcTextSizeA(cFontSz, FLT_MAX, 0.0f, spec.choice1Label.c_str());
        ImVec2 c2Sz = spec.choice2Label.empty()
            ? ImVec2(0.0f, 0.0f)
            : mainFont->CalcTextSizeA(cFontSz, FLT_MAX, 0.0f, spec.choice2Label.c_str());

        const float row1W = 24.0f + k1W + c1Sz.x;
        const float row2W = 24.0f + k2W + c2Sz.x;
        const float cbW = (std::max)(220.0f, (std::max)(row1W, row2W) + 44.0f);
        const float rowH = cFontSz + 10.0f;
        const float cbH = spec.choice2Label.empty() ? (rowH + 28.0f) : (rowH * 2.0f + 34.0f);

        const ImVec2 cbMax(bMax.x - 14.0f, bMin.y - 12.0f);
        const ImVec2 cbMin(cbMax.x - cbW, cbMax.y - cbH);

        DrawDqb2BubbleShape(dl, cbMin, cbMax, 20.0f, 8.0f, 5.0f, 3.6f, alpha);

        // Option 1 (highlighted in DQB2 bright yellow with gently bobbing white pointer arrow!)
        const float xStart = cbMin.x + 22.0f;
        const float y1 = cbMin.y + 15.0f;
        const float ptrBob = std::sin(spec.animTime * 7.5f) * 2.5f;
        const float py = y1 + cFontSz * 0.5f;
        dl->AddTriangleFilled(ImVec2(xStart + ptrBob,        py - 7.0f),
                              ImVec2(xStart + ptrBob,        py + 7.0f),
                              ImVec2(xStart + ptrBob + 11.0f, py),
                              IM_COL32(255, 224, 78, aTxt));
        float x1 = xStart + 20.0f;
        if (!spec.choice1Key.empty()) {
            x1 += DrawNativeKeyCap(dl, smallFont, kSz, ImVec2(x1, y1 + 1.0f), spec.choice1Key, alpha) + 10.0f;
        }
        DrawShadowedText(dl, mainFont, cFontSz, ImVec2(x1, y1 - 1.0f), IM_COL32(255, 220, 74, aTxt),
                         spec.choice1Label.c_str(), 0.0f, alpha);

        // Option 2 (crisp pure white)
        if (!spec.choice2Label.empty()) {
            const float y2 = y1 + rowH + 6.0f;
            float x2 = xStart + 20.0f;
            if (!spec.choice2Key.empty()) {
                x2 += DrawNativeKeyCap(dl, smallFont, kSz, ImVec2(x2, y2 + 1.0f), spec.choice2Key, alpha) + 10.0f;
            }
            DrawShadowedText(dl, mainFont, cFontSz, ImVec2(x2, y2 - 1.0f), IM_COL32(250, 250, 250, aTxt),
                             spec.choice2Label.c_str(), 0.0f, alpha);
        }
    }
}

void RenderNativeNearbyActionBar(const std::string& focusName,
                                 const std::vector<NativeKeyHintItem>& items,
                                 int anchor,
                                 float offsetX,
                                 float offsetY) {
    if (items.empty() || anchor == 4) return;
    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    ImFont* font = GetDialogueSmallFont();
    if (!font) font = ImGui::GetFont();

    // Compact responsive sizing so even a 5-hint bar stays sleek and fits cleanly between HP/Hunger and the Sun Clock/Minimap!
    const float targetFSz = (std::max)(14.0f, (std::min)(17.5f, io.DisplaySize.y * 0.021f));
    float fSz = (std::min)(font->FontSize, targetFSz);
    float padX = 14.0f;
    float nameGap = 10.0f;
    float itemGap = 12.0f;
    float keyLabelGap = 5.0f;

    std::string namePrefix = focusName.empty() ? "" : (focusName + ":");
    auto measureBar = [&](float testFSz, float& outKSz, ImVec2& outNameSz) -> float {
        outKSz = (std::max)(12.0f, testFSz - 2.0f);
        float w = 0.0f;
        outNameSz = namePrefix.empty() ? ImVec2(0.0f, 0.0f)
                                       : font->CalcTextSizeA(testFSz, FLT_MAX, 0.0f, namePrefix.c_str());
        if (!namePrefix.empty()) w += outNameSz.x + nameGap;
        for (size_t i = 0; i < items.size(); ++i) {
            if (i > 0) w += itemGap;
            w += MeasureKeyCapWidth(font, outKSz, items[i].keyCap) + keyLabelGap;
            w += font->CalcTextSizeA(testFSz, FLT_MAX, 0.0f, items[i].label.c_str()).x;
        }
        return w + padX * 2.0f;
    };

    float kSz = 13.0f;
    ImVec2 nameSz(0.0f, 0.0f);
    float pillW = measureBar(fSz, kSz, nameSz);
    const float maxSafeCenterW = io.DisplaySize.x * 0.48f;
    if (anchor == 0 && pillW > maxSafeCenterW && pillW > 1.0f) {
        const float shrink = (std::max)(0.80f, maxSafeCenterW / pillW);
        fSz = (std::max)(12.5f, fSz * shrink);
        itemGap = 9.0f;
        padX = 11.0f;
        pillW = measureBar(fSz, kSz, nameSz);
    }

    const float pillH = fSz + 13.0f;

    float x0 = (io.DisplaySize.x - pillW) * 0.5f;
    float y0 = (std::max)(88.0f, io.DisplaySize.y * 0.135f);
    switch (anchor) {
        case 1: // Top-Left (below HP/Hearts bar)
            x0 = 18.0f;
            y0 = (std::max)(156.0f, io.DisplaySize.y * 0.225f);
            break;
        case 2: // Top-Right (below Minimap)
            x0 = io.DisplaySize.x - pillW - 18.0f;
            y0 = (std::max)(235.0f, io.DisplaySize.y * 0.41f);
            break;
        case 3: // Bottom-Center (above inventory bar)
            x0 = (io.DisplaySize.x - pillW) * 0.5f;
            y0 = io.DisplaySize.y - 138.0f - pillH;
            break;
        case 0:
        default: // Top-Center (below HP/EXP/Hunger bar & cleanly between Hearts and Sun Clock/Minimap!)
            x0 = (io.DisplaySize.x - pillW) * 0.5f;
            y0 = (std::max)(88.0f, io.DisplaySize.y * 0.135f);
            break;
    }
    x0 += offsetX;
    y0 += offsetY;
    const float maxX = (std::max)(10.0f, io.DisplaySize.x - pillW - 10.0f);
    const float maxY = (std::max)(10.0f, io.DisplaySize.y - pillH - 10.0f);
    x0 = (std::max)(10.0f, (std::min)(maxX, x0));
    y0 = (std::max)(10.0f, (std::min)(maxY, y0));

    DrawDqb2BubbleShape(dl, ImVec2(x0, y0), ImVec2(x0 + pillW, y0 + pillH), 14.0f, 2.5f, 1.5f, 2.5f, 0.94f);

    float cx = x0 + padX;
    const float ty = y0 + (pillH - fSz) * 0.5f;
    if (!namePrefix.empty()) {
        DrawShadowedText(dl, font, fSz, ImVec2(cx, ty), IM_COL32(255, 222, 78, 255), namePrefix.c_str(), 0.0f, 1.0f);
        cx += nameSz.x + nameGap;
    }
    for (size_t i = 0; i < items.size(); ++i) {
        if (i > 0) cx += itemGap;
        cx += DrawNativeKeyCap(dl, font, kSz, ImVec2(cx, y0 + (pillH - (kSz + 5.0f)) * 0.5f), items[i].keyCap, 1.0f) + keyLabelGap;
        ImU32 col = items[i].accentRgba ? items[i].accentRgba : IM_COL32(255, 255, 255, 255);
        DrawShadowedText(dl, font, fSz, ImVec2(cx, ty), col, items[i].label.c_str(), 0.0f, 1.0f);
        cx += font->CalcTextSizeA(fSz, FLT_MAX, 0.0f, items[i].label.c_str()).x;
    }
}

namespace {

struct WindowFinder {
    DWORD pid = 0;
    HWND  found = nullptr;
};

BOOL CALLBACK EnumFindMainWindow(HWND hwnd, LPARAM lParam) {
    auto* wf = reinterpret_cast<WindowFinder*>(lParam);
    DWORD wpid = 0;
    GetWindowThreadProcessId(hwnd, &wpid);
    if (wpid == wf->pid && IsWindowVisible(hwnd) && GetWindow(hwnd, GW_OWNER) == nullptr) {
        RECT r{};
        if (GetWindowRect(hwnd, &r) && (r.right - r.left) >= 320 && (r.bottom - r.top) >= 240) {
            wf->found = hwnd;
            return FALSE;
        }
    }
    return TRUE;
}

HWND WaitForGameWindow(int maxWaitMs) {
    DWORD pid = GetCurrentProcessId();
    int elapsed = 0;
    while (elapsed < maxWaitMs && !g_shutdownRequested.load()) {
        WindowFinder wf{ pid, nullptr };
        EnumWindows(EnumFindMainWindow, reinterpret_cast<LPARAM>(&wf));
        if (wf.found) return wf.found;
        Sleep(100);
        elapsed += 100;
    }
    return nullptr;
}

} // namespace

void RunMainThread(HMODULE selfModule) {
    ResolveDirectories(selfModule);
    DQB2Log::Init(g_modsDir + L"\\DQB2ModLoader.log");
    DQB2Log::Write("=== DQB2 Mod Loader v1.0 starting ===");
    ArchiveTrace::Mark("logger initialized");
    ArchiveTrace::Flush();
    std::string nativeError;
    wchar_t runningExe[MAX_PATH]{};
    const DWORD runningLen = GetModuleFileNameW(nullptr,runningExe,MAX_PATH);
    const wchar_t* basename = wcsrchr(runningExe,L'\\');
    if (!runningLen || runningLen >= MAX_PATH || !basename || _wcsicmp(basename+1,L"DQB2_EU.exe") != 0)
        DQB2Log::Write("Native chrome: fallback (unsupported running executable)");
    else if (GetFileAttributesW((g_modsDir + L"\\disable_native_chrome").c_str()) != INVALID_FILE_ATTRIBUTES)
        DQB2Log::Write("Native chrome: disabled by local opt-out");
    else if (NativeChrome::Prepare(g_gameDir,nativeError))
        DQB2Log::Write("Native chrome: 5 sprite fingerprints verified from local LINKDATA.");
    else DQB2Log::Write("Native chrome: fallback (%s)",nativeError.c_str());

    // Wait for SteamStub (.bind) unpacking, D3D11 init, and the main DQB2 window
    // so overlays (Steam / NVIDIA) finish initializing before we chain our DX11 hook.
    HWND gameWin = WaitForGameWindow(20000);
    if (gameWin) {
        DQB2Log::Write("Overlay: Detected DQB2 main window (hwnd=0x%p).", gameWin);
    } else {
        DQB2Log::Write("Overlay: Timed out waiting for main window; continuing hook setup anyway.");
    }
    Sleep(500);

    ArchiveTrace::Mark("ModManager initialization");
    ArchiveTrace::Flush();
    ModManager::Instance().Initialize(g_modsDir);

    DQB2Log::Write("Overlay: Resolving DXGI SwapChain vtable...");
    void* targetPresent = nullptr;
    void* targetResize = nullptr;
    void* targetCtxMap = nullptr;
    void* targetCtxUnmap = nullptr;
    void* targetCtxUpdateSub = nullptr;
    if (!GetSwapChainVTable(&targetPresent, &targetResize, &targetCtxMap, &targetCtxUnmap, &targetCtxUpdateSub)) {
        DQB2Log::Write("ERROR: Failed to obtain DXGI SwapChain vtable!");
        return;
    }

    DQB2Log::Write("Overlay: SwapChain Present=0x%p, ResizeBuffers=0x%p", targetPresent, targetResize);

    if (!EnsureMinHookInitialized()) {
        DQB2Log::Write("ERROR: MH_Initialize failed!");
        return;
    }
    if (MH_CreateHook(targetPresent, &hkPresent, reinterpret_cast<void**>(&g_oPresent)) != MH_OK) {
        DQB2Log::Write("ERROR: MH_CreateHook(Present) failed!");
        return;
    }
    if (MH_CreateHook(targetResize, &hkResizeBuffers, reinterpret_cast<void**>(&g_oResizeBuffers)) != MH_OK) {
        DQB2Log::Write("ERROR: MH_CreateHook(ResizeBuffers) failed!");
        return;
    }
    if (targetCtxMap && targetCtxUnmap && targetCtxUpdateSub) {
        if (MH_CreateHook(targetCtxMap, &hkCtxMap, reinterpret_cast<void**>(&g_oCtxMap)) == MH_OK &&
            MH_CreateHook(targetCtxUnmap, &hkCtxUnmap, reinterpret_cast<void**>(&g_oCtxUnmap)) == MH_OK &&
            MH_CreateHook(targetCtxUpdateSub, &hkCtxUpdateSubresource, reinterpret_cast<void**>(&g_oCtxUpdateSub)) == MH_OK) {
            DQB2Log::Write("Overlay: DX11 3D Camera ViewProj hooks ready (Map/Unmap/UpdateSubresource)!");
        }
    }

    // Hook SetCursorPos & ClipCursor (with win32u.dll fallback on Win11!) so the cursor moves freely when [H]/[J]/[F1] is open!
    auto hookWinApiWithWin32uFallback = [](const char* userFn, const char* ntFn, void* detour, void** orig) -> bool {
        if (HMODULE hUser32 = GetModuleHandleW(L"user32.dll")) {
            if (void* p = reinterpret_cast<void*>(GetProcAddress(hUser32, userFn))) {
                if (MH_CreateHook(p, detour, orig) == MH_OK) return true;
            }
        }
        if (HMODULE hWin32u = GetModuleHandleW(L"win32u.dll")) {
            if (void* p = reinterpret_cast<void*>(GetProcAddress(hWin32u, ntFn))) {
                if (MH_CreateHook(p, detour, orig) == MH_OK) return true;
            }
        }
        return false;
    };
    g_setCursorHookOk  = hookWinApiWithWin32uFallback("SetCursorPos", "NtUserSetCursorPos", &hkSetCursorPos, reinterpret_cast<void**>(&g_oSetCursorPos));
    g_clipCursorHookOk = hookWinApiWithWin32uFallback("ClipCursor",   "NtUserClipCursor",   &hkClipCursor,   reinterpret_cast<void**>(&g_oClipCursor));

    // Install native DQB2 engine hooks (SpawnLiveNpc, NpcActorInit, SimTick) before enabling all hooks!
    ModManager::Instance().Memory().InstallEngineHooks();
    SaveStartProbe::Install();

    if (MH_EnableHook(MH_ALL_HOOKS) != MH_OK) {
        DQB2Log::Write("ERROR: MH_EnableHook failed!");
        return;
    }

    DQB2Log::Write("Overlay: DX11 + Cursor hooks installed (setCur=%d, clip=%d, diDevices=%d)! Keys: [%s] Villagers, [%s] Quests, [%s] Skill Tree, [F1/INS] Mod Manager.",
                   g_setCursorHookOk ? 1 : 0, g_clipCursorHookOk ? 1 : 0, DQB2Proxy::GetTrackedDeviceCount(),
                   ModManager::GetKeyName(ModManager::Instance().GetVillagersHotkey()),
                   ModManager::GetKeyName(ModManager::Instance().GetQuestsHotkey()),
                   ModManager::GetKeyName(ModManager::Instance().GetSkillTreeHotkey()));

    while (!g_shutdownRequested.load()) {
        ArchiveTrace::Flush();
        ArchiveTrace::ServiceRooms(false);
        Sleep(100);
    }
    ArchiveTrace::Flush();

    ArchiveTrace::ServiceRooms(true);
    ModManager::Instance().Shutdown();
    MH_DisableHook(MH_ALL_HOOKS);
    MH_Uninitialize();
    DQB2Log::Shutdown();
}

void Set3DCameraCaptureEnabled(bool enabled) {
    g_camCaptureEnabled.store(enabled);
}

bool HasLive3DCamera() {
    return g_camMatrixReady.load();
}

bool ProjectWorldToScreen(float wx, float wy, float wz, float& outSx, float& outSy, float* outDepth) {
    if (!g_camMatrixReady.load()) return false;
    float m[16];
    bool rowVec = false;
    {
        std::lock_guard<std::mutex> lk(g_camMutex);
        std::memcpy(m, g_camViewProj, 64);
        rowVec = g_camRowMajor;
    }
    float cx, cy, cz, cw;
    if (rowVec) {
        cx = wx * m[0] + wy * m[4] + wz * m[8]  + m[12];
        cy = wx * m[1] + wy * m[5] + wz * m[9]  + m[13];
        cz = wx * m[2] + wy * m[6] + wz * m[10] + m[14];
        cw = wx * m[3] + wy * m[7] + wz * m[11] + m[15];
    } else {
        cx = m[0] * wx + m[1] * wy + m[2]  * wz + m[3];
        cy = m[4] * wx + m[5] * wy + m[6]  * wz + m[7];
        cz = m[8] * wx + m[9] * wy + m[10] * wz + m[11];
        cw = m[12]* wx + m[13]* wy + m[14] * wz + m[15];
    }
    if (cw <= 0.1f) return false;
    float nx = cx / cw;
    float ny = cy / cw;
    float nz = cz / cw;
    if (nz < 0.0f || nz > 1.0f) return false;
    ImGuiIO& io = ImGui::GetIO();
    outSx = (nx * 0.5f + 0.5f) * io.DisplaySize.x;
    outSy = (0.5f - ny * 0.5f) * io.DisplaySize.y;
    if (outDepth) *outDepth = cw;
    return std::isfinite(outSx) && std::isfinite(outSy);
}

void OpenQuickPanel(int panelId) {
    g_fullMenuOpen = false;
    g_quickPanel = panelId;
}

int GetActiveQuickPanel() {
    return g_quickPanel;
}

} // namespace DQB2Overlay
