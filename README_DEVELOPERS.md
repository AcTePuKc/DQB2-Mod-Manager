> **Development fork notice:** Read [README.md](README.md) and [SECURITY.md](SECURITY.md) first. The original SDK description below is historical. Loose DLLs no longer auto-load; persistent companions are currently blocked. The developer installer only copies the proxy and refuses implicit replacement.

# DQB2 Mod Manager — Developer & Architecture Guide

Welcome! This SDK contains the **complete C++17 source code**, **vendored dependencies**, **one-command build script**, **external `.dll` plugin templates**, and **verified `DQB2_EU.exe` reverse-engineering notes** for **DQB2 Mod Manager** (`dinput8.dll`).

Everything here is MIT-licensed (see `LICENSE.txt`) — fork it, put it on GitHub, add localization support, extend the plugin ABI, convert legacy mods, or ship your own mods freely!

---

## 1. Quick Start: Build `dinput8.dll` From Source

### Requirements
- Windows 10/11 (x64)
- **Visual Studio 2022 or newer** (or Visual Studio Build Tools) with the **Desktop development with C++** workload (`cl.exe`, `link.exe`, Windows SDK)
- PowerShell (built into Windows)

### One-Command Build
Open PowerShell inside `DQB2_Mod_Manager_SDK\` and run:

```powershell
.\build.ps1
```

That's it! `build.ps1` automatically locates Visual Studio via `vswhere.exe`, compiles all vendored libraries (`vendor\minhook`, `vendor\imgui`) and Mod Manager sources (`src\`), verifies the `DirectInput8Create` export, and outputs:

```
out\dinput8.dll
```

To build AND copy directly to your Steam game folder:

```powershell
.\build.ps1 -Install
```

*(Never run `-Install` while `DQB2_EU.exe` is running; `build.ps1` checks automatically and aborts safely if the game is open.)*

---

## 2. How DQB2 Mod Manager Works (Architecture Overview)

```
DQB2_EU.exe launches
  │
  ├── Loads local dinput8.dll (our proxy, src/proxy.cpp + src/dinput8.def)
  │     ├── Forwards DirectInput8Create() -> real C:\Windows\System32\dinput8.dll
  │     ├── Hooks DirectInput8 CreateDevice / GetDeviceState / GetDeviceData /
  │     │   SetCooperativeLevel / Acquire so keyboard & mouse pause cleanly while
  │     │   mod menus are open (gamepads remain untouched, native cursor restores)
  │     └── Spawns background init thread -> DQB2Overlay::RunMainThread()
  │
  └── DQB2Overlay (src/overlay.cpp)
        ├── Creates a temporary dummy DX11 swapchain to resolve vtable addresses
        ├── Hooks IDXGISwapChain::Present & ResizeBuffers via MinHook
        ├── Hooks Win32 WndProc, SetCursorPos, ClipCursor for clean modal mouse UI
        ├── Hooks ID3D11DeviceContext Map/Unmap/UpdateSubresource (optional 3D camera)
        ├── Initializes Dear ImGui (DX11 + Win32) + Dragon Quest theme & fonts
        ├── Calls ModManager::Instance().Initialize(<DQB2>\mods\)
        │     ├── Initializes DQB2Mem::MemoryBridge (src/dqb2_memory.cpp)
        │     │     └── Dynamically verifies DQB2_EU.exe signatures & installs safe
        │     │         MinHook detours (live spawner, appearance rebuild, DataTableMgr)
        │     ├── Scans <DQB2>\mods\*.dqb2mod  (built-in toggleable mod packages)
        │     ├── Scans <DQB2>\mods\*.dll      (external community C++ DLL plugins!)
        │     └── Loads <DQB2>\mods\mod_config.json (atomic write + .bak recovery)
        └── Every DX11 Present frame:
              ├── Polls hotkeys ([F1]/[INSERT], [H], [J], [L], [X])
              ├── Calls ModManager::Instance().Update(dt) -> enabled mods OnTick()
              └── Renders Title Screen Mods Panel, [F1] Manager, HUDs, & Toasts
```

---

## 3. Repository File Map

| File | Purpose |
|---|---|
| `src/dinput8.def` | DLL export table (`DirectInput8Create`, COM exports). **Critical:** without `DirectInput8Create`, DQB2 fails to launch. |
| `src/proxy.cpp` | `dinput8.dll` proxy loader + DirectInput8 keyboard/mouse suppression when modals are open (with clean Key-UP synthesis so movement keys never stick!). |
| `src/overlay.h` / `src/overlay.cpp` | DirectX 11 `Present`/`ResizeBuffers` hooks, Win32 `WndProc`, ImGui initialization & font loading (lines 914–930), native DQ dialogue box renderer, portrait atlas texture manager, and live 3D camera ViewProj capture. |
| `src/mod_manager.h` / `src/mod_manager.cpp` | `IDQB2Mod` base interface, `.dqb2mod` manifest discovery, **external `mods\*.dll` plugin loader**, Title Screen panel, `[F1]` Manager UI, Diagnostics tab, customizable hotkeys, and crash-safe atomic JSON config persistence. |
| `src/dqb2_memory.h` / `src/dqb2_memory.cpp` | `DQB2Mem::MemoryBridge` — verified `DQB2_EU.exe` RAM offsets, `WorldBase` pointer scanner, `NpcRecord` (`0x270` stride), `DataTableMgr` (`E=422`, `E=431`, `E=507`), live 3D NPC spawner/despawner, Builder appearance swapper, and native 3D effect/sound callers. |
| `src/logger.h` / `src/logger.cpp` | Thread-safe timestamped logger writing to `<DQB2>\mods\DQB2ModLoader.log`. |
| `src/mods/time_qol_mod.*` | Minimal, super-readable example of a built-in `IDQB2Mod` (World Clock & Time Tweaks — ~120 lines total, great starting point!). |
| `src/mods/villager_life_sim.*` | Full Villager & Player Life Simulation mod (aging, families, portraits, dynasty succession). |
| `src/mods/villager_quests_mod.*` | Villager Quests & Requests mod (shows cross-mod integration via `ModManager::FindModById()`). |
| `src/mods/skill_tree_mod.*` | Native 3D Monster & Combat Skill Tree mod (shows calling DQB2's native particle & sound engines). |
| `vendor/imgui/` | Dear ImGui (DX11 + Win32 backends). |
| `vendor/minhook/` | MinHook x64 hooking library (`hde64`). |
| `vendor/json/` | `nlohmann/json` single-header JSON library. |

---

## 4. Key Design Conventions & Safety Rules

1. **Zero Vanilla File Modification:** Never patch or overwrite files inside the Steam folder on disk. All hooks are in-memory via MinHook and cleanly unhooked/restored on disable or shutdown.
2. **Thread Safety (Game Thread vs. DX11 Render Thread):**
   - `OnTick()` and `OnRenderTab()` / `OnRenderHud()` run on the **DX11 `Present` thread**.
   - Engine functions that mutate live actors, meshes, or `DataTableMgr` MUST run on the **game simulation thread** (queued via mutex and drained inside a hooked game-thread tick such as `hkLivePoolUpdate` — see `dqb2_memory.cpp` for the exact pattern!).
3. **SEH Guards on Raw Game Memory:** Wrap raw pointer dereferences against game structures in `__try / __except` helper functions (never mix C++ destructors and `__try` in the same function).
4. **Atomic Persistence:** Use `ModManager::WriteJsonAtomic()` and `ModManager::ReadJsonWithBackup()` so game crashes never corrupt user config or save state.
5. **Input & Hotkeys:** DQB2 PC uses `E` (talk/interact), `V` (camera), `ESC` (pause), `WASD`/`Space`/`R`/`Tab`. Unused keys like `F1`, `INSERT`, `H`, `J`, `L`, `X` work cleanly without colliding with vanilla gameplay.

---

## 5. Next Reading
- **[MODDING_AND_LOCALIZATION_GUIDE.md](MODDING_AND_LOCALIZATION_GUIDE.md)** — How to write external `.dll` mods, add a shared Localization API + Cyrillic/Bulgarian ImGui fonts, load non-destructive language packs without replacing the vanilla English slot, and convert an **Unlock FPS** mod into a toggleable plugin!
- **[ENGINE_REFERENCE.md](ENGINE_REFERENCE.md)** — Verified `DQB2_EU.exe` memory offsets, RVAs, `DataTableMgr` tables, and string findings to save hours of reverse engineering.
