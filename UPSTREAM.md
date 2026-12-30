# Upstream provenance and scope

Original DQB2 Mod Manager SDK by **jerue963410Ai and DQB2 Mod Loader Contributors**, imported from Nexus Mods mod 9, package published 2026-12-29. Archive SHA-256: `9ab6076931738ece943554eb5bfcd2dabf62e97b897c12cff05a77f6731e4d9b`. See `LICENSE.txt` for the original MIT license and explicit community permission. The initial import preserves all 60 source/documentation files byte-for-byte, excluding the distributed binary.

- Upstream page: https://www.nexusmods.com/dragonquestbuilders2/mods/9 (mod 9; verify site slug before public release).
- Dear ImGui version 1.91.6: [upstream license](https://github.com/ocornut/imgui/blob/v1.91.6/LICENSE.txt), preserved in `vendor/imgui/LICENSE.txt`.
- nlohmann/json version 3.11.3: [upstream license](https://github.com/nlohmann/json/blob/v3.11.3/LICENSE.MIT), preserved in `vendor/json/LICENSE.MIT`.
- MinHook and HDE: copyright headers preserved; [full license notices](https://github.com/TsudaKageyu/minhook/blob/v1.3.4/LICENSE.txt) added in `vendor/minhook/LICENSE.txt`. Vendored exact MinHook version not yet confirmed. Embedded stb notices remain in the original headers.

No original game executable, game archive, game-derived texture, save, compiled DLL, or third-party FPS Unlocker is included. Any future public release must review the source and all notices, keep upstream credits, and distribute only authorized code/assets.

## Planned work, not implemented
- Build and verify the unmodified baseline first. No install or game launch for the build check.
- Introduce versioned host localization service, UTF-8 locale fallback and Cyrillic ImGui glyphs.
- Prototype non-destructive local LINKDATA patch redirection, with explicit ABI/version checks, deterministic conflict handling, and clean fallback to vanilla. Generate any derived game assets locally from the player's installation.
- Keep FPS compatibility research isolated; do not copy a third-party implementation without permission.
- Runtime changes are tested separately from the working translation and existing FPS mod.
