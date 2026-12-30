# Modding, External Localization & Unlock FPS Guide

This guide covers the four main ways community developers and translators can extend **DQB2 Mod Manager**:

1. Creating **standalone external `.dll` plugins** (`<DQB2>\mods\*.dll`) without recompiling `dinput8.dll`
2. Extending the **Plugin ABI** & building a **Shared Localization API** (`mods\lang\<lang>.json`) + **Cyrillic / Unicode ImGui fonts**
3. Loading **non-destructive game translations & asset overrides** (Bulgarian and other community languages without overwriting the vanilla English slot!)
4. Converting **Unlock FPS** (or other legacy `dinput8.dll` / byte-patch mods) into a **toggleable Mod Manager plugin**

---

## Part 1: Creating Standalone External `.dll` Mods (`mods\*.dll`)

DQB2 Mod Manager already scans `<DQB2>\mods\*.dll` at startup (`ModManager::ScanExternalMods()` in `src/mod_manager.cpp`, lines 182–212). Any 64-bit DLL that exports `DQB2Mod_GetInfo` automatically appears on the **Title Screen Mods Panel** and in the **`[F1]` Mod Manager**, with enable/disable persistence in `mod_config.json`!

### Current Exported C ABI (`src/mod_manager.h` & `src/mod_manager.cpp`)

```cpp
struct ExternalModInfo {
    const char* id;          // Unique stable key, e.g. "unlock_fps" or "bg_localization"
    const char* name;        // Display name in Mod Manager
    const char* author;      // Your name / team
    const char* version;     // e.g. "1.0.0"
    const char* description; // Shown in the mod's tab & Title Screen tooltip
};

extern "C" {
    // REQUIRED — returning nullptr or omitting this export skips the DLL
    __declspec(dllexport) const ExternalModInfo* DQB2Mod_GetInfo();

    // OPTIONAL — called when toggled ON in Title Screen / [F1] / startup
    __declspec(dllexport) void DQB2Mod_OnEnable();

    // OPTIONAL — called when toggled OFF or on game shutdown (ALWAYS restore patches here!)
    __declspec(dllexport) void DQB2Mod_OnDisable();

    // OPTIONAL — called every frame while enabled (on the DX11 Present thread)
    __declspec(dllexport) void DQB2Mod_OnTick(
        float dt,
        uintptr_t worldBase,
        uintptr_t npcTableBase,
        uint32_t npcStride);
}
```

See the ready-to-compile template in:
- `examples\external_mod_template\my_dqb2_mod.cpp`
- `examples\external_mod_template\build_plugin.ps1`

### Recommended ABI Extensions for Community Contributors

If you fork/extend `dinput8.dll` (`src/mod_manager.h` + `src/mod_manager.cpp`), here are clean, 100% backwards-compatible optional exports you can add to `ExternalDllMod`:

```cpp
// Proposed v2 Host Services table passed once on load:
struct DQB2HostApiV2 {
    uint32_t       structSize;
    uint32_t       apiVersion;       // 2
    const wchar_t* gameDir;          // <DQB2>\
    const wchar_t* modsDir;          // <DQB2>\mods\
    uintptr_t      exeBase;          // GetModuleHandleW(nullptr)
    const char*    gameLanguageCode; // e.g. "english", "bulgarian", "japanese"
    void (*Log)(const char* fmt, ...);
    // Shared Localization lookup: returns UTF-8 localized string or fallback
    const char* (*Tr)(const char* modId, const char* key, const char* fallback);
    // Optional VFS / LINKDATA override registration (see Part 3!)
    bool (*RegisterLinkDataOverride)(uint32_t entryId, const wchar_t* diskPath);
    // Optional Present SyncInterval override for FPS Unlock mods (see Part 4!)
    void (*SetForceSyncInterval)(int syncInterval); // -1 = vanilla, 0 = unlocked VSync off
};

// Optional exports checked via GetProcAddress() — old plugins keep working unchanged:
//   void DQB2Mod_OnInit(const DQB2HostApiV2* host);
//   void DQB2Mod_OnRenderTab();   // Lets external DLLs render their own ImGui settings!
//   void DQB2Mod_OnShutdown();
```

*(Note on sharing ImGui across DLL boundaries: if external DLLs call `ImGui::*`, either pass `ImGuiContext*` + allocator funcs via `DQB2HostApiV2`, OR expose simple helper callbacks like `host->UiCheckbox` / `host->UiSliderFloat` so external DLLs never depend on matching ImGui versions!)*

---

## Part 2: Shared Localization API & Cyrillic / Bulgarian Font Support

### 2A. Proposed Mod Localization Directory Layout (`mods\lang\`)

To make every mod (built-in and external) effortlessly translatable without modifying source code:

```
<DQB2>\mods\
  └── lang\
        ├── en.json                  # Shared Mod Manager UI strings (English)
        ├── bg.json                  # Shared Mod Manager UI strings (Bulgarian)
        ├── villager_life_sim\
        │     ├── en.json
        │     └── bg.json
        └── villager_quests\
              ├── en.json
              └── bg.json
```

**Language Resolution Order:**
1. Explicit user override in `mods\mod_config.json` (e.g. `"language": "bg"` or `"language": "auto"`).
2. Active Steam / DQB2 language detected automatically:
   - Steam exposes `ISteamApps::GetCurrentGameLanguage()` via `steam_api64.dll` (loaded inside `DQB2_EU.exe`), returning `"english"`, `"french"`, `"german"`, `"spanish"`, `"italian"`, `"japanese"`, `"koreana"`, `"tchinese"`, `"schinese"`, etc.
   - If a community language pack mod (e.g. Bulgarian) is enabled, it can call `host->SetActiveLanguage("bg")` so all mods automatically switch to `bg.json`!
3. Graceful fallback chain: `<mod>/bg.json` -> `<mod>/en.json` -> inline English fallback string.

### 2B. CRITICAL: Enabling Bulgarian / Cyrillic (and Full Unicode) in ImGui (`src/overlay.cpp`)

Right now, `src/overlay.cpp` (lines 914–930) loads fonts using ImGui's default **Basic Latin** glyph range only, AND uses `Arial Rounded MT Bold` (`arlrdbd.ttf`) for dialogue boxes — which does **NOT** contain Cyrillic glyphs (so Bulgarian text would render as `????` until updated!).

To support **Bulgarian Cyrillic** (and European accented Latin characters) across the entire Mod Manager and dialogue boxes, update lines 914–930 in `src/overlay.cpp` like this:

```cpp
// Build a combined Latin + Extended Latin + Cyrillic glyph range (handles EN, FR, DE, ES, IT, BG, RU, etc.)
ImFontGlyphRangesBuilder builder;
builder.AddRanges(io.Fonts->GetGlyphRangesDefault());
builder.AddRanges(io.Fonts->GetGlyphRangesCyrillic());
static ImVector<ImWchar> s_glyphRanges;
s_glyphRanges.clear();
builder.BuildRanges(&s_glyphRanges);

// 1) Main Mod Manager UI font — Segoe UI (built into Windows, full Cyrillic support!)
ImFontConfig uiCfg;
uiCfg.OversampleH = 2;
uiCfg.OversampleV = 2;
if (GetFileAttributesA("C:\\Windows\\Fonts\\segoeui.ttf") != INVALID_FILE_ATTRIBUTES) {
    io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 21.0f, &uiCfg, s_glyphRanges.Data);
}

// 2) Dialogue bubble fonts — check mods\fonts\dialogue.ttf first (so language packs can ship
//    a custom rounded Cyrillic font!), otherwise fall back to Segoe UI Bold (full Cyrillic!)
//    instead of Arial Rounded MT Bold when Cyrillic is needed.
const char* dlgFontPath = "C:\\Windows\\Fonts\\segoeuib.ttf";
if (GetFileAttributesA("mods\\fonts\\dialogue.ttf") != INVALID_FILE_ATTRIBUTES) {
    dlgFontPath = "mods\\fonts\\dialogue.ttf";
}
if (GetFileAttributesA(dlgFontPath) != INVALID_FILE_ATTRIBUTES) {
    g_dialogueFont      = io.Fonts->AddFontFromFileTTF(dlgFontPath, 28.0f, &uiCfg, s_glyphRanges.Data);
    g_dialogueSmallFont = io.Fonts->AddFontFromFileTTF(dlgFontPath, 21.0f, &uiCfg, s_glyphRanges.Data);
}
```

> **Tip for CJK / Japanese / Korean / Chinese translators:** Use `io.Fonts->GetGlyphRangesJapanese()` / `GetGlyphRangesKorean()` / `GetGlyphRangesChineseFull()` with a matching Windows font (`meiryo.ttc`, `malgun.ttf`, `msyh.ttc`) or a mod-supplied TTF in `mods\fonts\`. Always save translation `.json` files as **UTF-8 without BOM**!

---

## Part 3: Non-Destructive In-Game Language Packs (Avoiding Vanilla File Contamination!)

AcTePuKc highlighted one of the most important problems in DQB2 modding:
> *"For now we're replacing the English slot, but that's not how I like my mods to be added as it contaminates the game and might break the game if other mods are installed."*

Here are the verified facts inside `DQB2_EU.exe` and the cleanest architectures to load **external language packs (text, fonts, and localized UI graphics)** purely from `<DQB2>\mods\` without ever modifying `LINKDATA.BIN` or `LINKDATA.IDX` on disk!

### Verified `DQB2_EU.exe` Archive & Language Facts

Scanning `DQB2_EU.exe` (Steam PC, `21,840,376` bytes) confirms:

1. **Native Patch Archive Support Built Into the Engine!**
   At `.rdata` RVA `0xF2E570..0xF2E5C0`, the engine's file loader (`FileThread` + `CZlibDecoderTask::Exec`) contains:
   - `LINKDATA.BIN` (`.rdata` RVA `0xF2E570`)
   - `LINKDATA.IDX` (`.rdata` RVA `0xF2E588`)
   - **`LINKDATA_PATCH.BIN`** (`.rdata` RVA `0xF2E598`)
   - **`LINKDATA_PATCH.IDX`** (`.rdata` RVA `0xF2E5B0`)
   - `%s/DLC/` and `/binary/` right before it.

2. **Built-in Steam Language & Codepage Tables:**
   - Steam language strings at `.rdata` RVA `0xF30B98`:
     `japanese`, `english`, `german`, `french`, `spanish`, `latam`, `italian`, `tchinese`, `koreana`, `schinese`
   - Codepage / locale strings at `.rdata` RVA `0xE77C80`:
     `english_usa` / `CODEPAGE_ENG`, `french_fra` / `CODEPAGE_FRA`, `italian_ita` / `CODEPAGE_ITA`, `german_deu` / `CODEPAGE_GER`, `spanish_esp` / `CODEPAGE_SPA`

### Three Clean Non-Destructive Architecture Options (Ranked Best -> Simplest)

#### Option A (Best — Multi-Mod Virtual LINKDATA Merger / Hook)
Instead of editing `LINKDATA.BIN` on disk, hook DQB2's file/entry read layer inside `dinput8.dll`:
- **How `LINKDATA.IDX` works:** Each entry `E` in `LINKDATA.IDX` is a 32-byte record (`uint64_t offset`, `uint64_t uncompressedSize`, `uint64_t compressedSize`, `uint64_t isCompressed`) pointing into `LINKDATA.BIN` (or `LINKDATA_PATCH.BIN`).
- **Virtual Override Folder Structure:**
  ```
  <DQB2>\mods\BulgarianTranslation\
    ├── manifest.dqb2mod          (declares priority, language="bg", overrides folder)
    └── linkdata\
          ├── 00123.bin           (override for LINKDATA entry E=123 — e.g. font/atlas/text!)
          ├── 00456.bin           (override for LINKDATA entry E=456 — localized UI texture!)
          └── ...
  ```
- **Two clean ways to serve those entries in memory (ZERO disk contamination!):**
  1. **Virtual `LINKDATA_PATCH` Pair (Easiest to prototype!):**
     Hook `CreateFileW` / `CreateFileA` + `ReadFile` + `GetFileSizeEx` + `SetFilePointerEx` (or redirect `LINKDATA_PATCH.IDX` & `LINKDATA_PATCH.BIN` in `CreateFileW` to a dynamically generated cache file `<DQB2>\mods\.cache\merged_patch.idx` + `.bin` built at startup from all enabled mods' `linkdata\` folders!).
     - **Why this is awesome:** Multiple mods can override DIFFERENT `LINKDATA` entries without ever clashing! Disabling or deleting a translation mod simply rebuilds the cache without its entries — vanilla `LINKDATA.BIN` & `LINKDATA.IDX` are **NEVER** touched!
     - **First test for your POC:** Verify whether dropping a valid `LINKDATA_PATCH.IDX` + `LINKDATA_PATCH.BIN` next to `LINKDATA.BIN` is automatically loaded by `DQB2_EU.exe` (or check where `LINKDATA_PATCH.IDX` is opened via a quick `CreateFileW` logger in `dinput8.dll`!).
  2. **Direct In-Memory `FileThread` / `LINKDATA` Entry Hook:**
     Hook DQB2's internal entry-open / entry-read function (the caller of `CZlibDecoderTask::Exec`) and check an `std::unordered_map<uint32_t, std::wstring> g_entryOverrides` first. If entry `E` is overridden by an enabled mod, read directly from `<DQB2>\mods\<mod>\linkdata\<E>.bin` instead of `LINKDATA.BIN`!
     - Supports hot-reloading, zero duplicate disk cache, and clean per-entry conflict logging in `DQB2ModLoader.log`!

#### Option B (Runtime Memory Patching for Small Data Tables)
For structured binary tables already parsed into RAM by `DataTableMgr` (just like `dqb2_memory.cpp` already does for `E=422 NpcParam`, `E=431 ModelParam`, and `E=507 FaceParam`), a mod can patch RAM directly after world/table load and restore originals on disable. *(Best for gameplay tweaks; Option A is much better for large font textures, UI graphics, and full dialogue tables!)*

#### Option C (Dynamic Language Slot Selection Without Replacing English Permanently)
Even if DQB2 only natively indexes 10 language slots (`0..9`), **Option A** solves the "contaminating the English slot" issue cleanly:
- At runtime, when the player enables `BulgarianTranslation` in the Title Screen Mods Panel (or chooses `Bulgarian` in a future Mod Manager Language dropdown), the VFS hook transparently redirects the English text/font/UI `LINKDATA` entry IDs **in memory only** to Bulgarian files inside `mods\BulgarianTranslation\`.
- Vanilla `LINKDATA.BIN` remains 100% untouched on disk!
- Turning off the Bulgarian mod immediately restores pure vanilla English on next launch (or even live on reload) with zero conflict with gameplay mods like Villager Life Sim or Unlock FPS!

---

## Part 4: Converting "Unlock FPS" Into a Toggleable External Mod (`mods\UnlockFPS.dll`)

### Why the Standalone Unlock FPS Mod Conflicts Right Now
Standalone DQB2 FPS unlockers typically ship as their own `dinput8.dll` (or patched `.exe`). Because Windows only loads one `dinput8.dll` from the game directory, players couldn't easily run both Unlock FPS and DQB2 Mod Manager at the same time.

### How to Make Unlock FPS a Clean External Plugin (`<DQB2>\mods\UnlockFPS.dll`)

1. **DXGI VSync Control (`SyncInterval`):**
   `src/overlay.cpp` ALREADY hooks `IDXGISwapChain::Present(IDXGISwapChain* pSwapChain, UINT SyncInterval, UINT Flags)` at line 945 and calls `g_oPresent(pSwapChain, SyncInterval, Flags)` at line 1186!
   - If you expose a tiny setter from `dinput8.dll` (e.g., `SetUnlockVSync(bool)` -> passes `SyncInterval = 0` to `g_oPresent`), DXGI will stop capping Present to 60 Hz VSync.
2. **Engine Frame-Pacing / Timestep Patch (in `UnlockFPS.dll`):**
   Any community-documented `DQB2_EU.exe` frame-cap byte patch or MinHook detour (verify against the exact Steam `DQB2_EU.exe` signature first, never blind-patch without checking original bytes!) can live inside a tiny standalone DLL:
   - **`DQB2Mod_OnEnable()`**: Signature-scans `DQB2_EU.exe`, verifies the expected vanilla bytes, saves the original bytes, applies the patch with `VirtualProtect` (or enables its MinHook detour).
   - **`DQB2Mod_OnDisable()`**: Restores the exact saved original bytes (or disables the MinHook detour) so players can toggle 60 FPS vs. Unlocked FPS right from the Mod Manager!

See the ready-to-adapt starter skeleton in:
- `examples\unlock_fps_skeleton\unlock_fps_mod.cpp`

> **Important Physics/Animation Note for DQB2 FPS Unlocking:** Like many Koei Tecmo / Omega Force titles, double-check cutscenes, jump gravity, water physics, and fast-travel/menu speeds when unlocking above 60 FPS — having a quick toggle in `[F1]` Mod Manager (or auto-capping to 60 FPS during cutscenes) is a huge quality-of-life win for players!
