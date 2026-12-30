================================================================================
  DQB2 MOD MANAGER v1.0.0  (Required Base + Open-Source Modding SDK - Steam PC)
================================================================================

DISCLAIMER
----------
This mod loader was built with AI assistance, extensive playtesting, and hands-on
DQB2 knowledge. Please back up your save files and use at your own discretion.
It is actively tested and may continue receiving updates based on community play.

WHAT THIS IS
------------
A lightweight native DirectX 11 Mod Loader and In-Game Mod Manager (dinput8.dll)
for the Steam PC version of Dragon Quest Builders 2 (DQB2_EU.exe).
None of your original game files are modified or overwritten.

FEATURES
--------
- Title Screen Mods Panel: Automatically appears on the Title Screen so you can
  enable or disable installed mods before loading your save.
- Full In-Game Mod Manager: Press [F1] or [INSERT] anytime to manage mods,
  customize hotkeys, adjust NPC interaction range, and view live Diagnostics.
- Universal [X] Close Key: Closes mod menus, popups, and dialogue boxes cleanly
  without fighting DQB2's [ESC] pause menu.
- Safe Config Persistence: Saves your toggles and settings atomically in
  <DQB2>\mods\mod_config.json with automatic .bak backup recovery.
- Modular Package & Plugin Loader: Automatically loads any .dqb2mod packages
  and third-party C++ .dll plugins placed in <DQB2>\mods\.

INSTALLATION (PLAYERS - STEAM PC)
---------------------------------
1. Open your Dragon Quest Builders 2 Steam folder (where DQB2_EU.exe lives):
   Usually:
   C:\Program Files (x86)\Steam\steamapps\common\DRAGON QUEST BUILDERS 2\
   (Tip: In Steam, right-click Dragon Quest Builders 2 -> Manage -> Browse local files)
2. Extract dinput8.dll directly into that main game folder next to DQB2_EU.exe.
   (You do NOT need to extract DQB2_Mod_Manager_SDK\ into the game folder to play,
   though leaving it there is completely harmless.)
3. Install any DQB2 mod ZIPs you want (such as Villager Life Sim Complete) by
   extracting them into that exact same main game folder so their files land
   inside the mods\ subfolder.
4. Launch Dragon Quest Builders 2 through Steam as normal!

DEFAULT CONTROLS
----------------
- [F1] or [INSERT] : Open / close the Full Mod Manager
- [H]              : Quick-open Villagers & Life Sim window (if installed)
- [J]              : Quick-open Villager Quests Journal (if installed)
- [L]              : Quick-open Builder Skill Tree (if installed)
- [X]              : Close any open mod window, dialogue box, or popup

UNINSTALLATION
--------------
Simply delete dinput8.dll from your Dragon Quest Builders 2 folder.
Your vanilla save files remain completely intact.

FOR MODDERS, TRANSLATORS & CONTRIBUTORS (OPEN SOURCE!)
------------------------------------------------------
The full C++17 source code, one-command build script, verified DQB2_EU.exe
reverse-engineering reference, localization/language-pack guide (including
Cyrillic/Unicode fonts & non-destructive LINKDATA override notes), and external
.dll plugin templates (including a toggleable Unlock FPS plugin skeleton) are
included right inside:

    DQB2_Mod_Manager_SDK\
      - LICENSE.txt                        (MIT License — 100% open permission!)
      - README_DEVELOPERS.md               (Architecture & 1-command build guide)
      - MODDING_AND_LOCALIZATION_GUIDE.md  (External DLLs, Localization API, FPS mod)
      - ENGINE_REFERENCE.md                (Verified DQB2_EU.exe RVAs & RAM layouts)
      - build.ps1                          (Portable MSVC build script)
      - src\ & vendor\                     (Complete C++17 source + vendored libs)
      - examples\                          (External DLL & Unlock FPS starter templates)

Community forks, translations, external .dll plugins, converted mods (with
original authors' permission), and improved re-uploads are 100% welcome!
