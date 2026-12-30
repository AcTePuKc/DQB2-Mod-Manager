# UI theme

Reference: native DQB2 crafting and tutorial panels have a dark translucent body, pale ivory headings, white/gray outlines, bright yellow selection and cyan completion accents. Use these visual cues without sharing game artwork. The theme uses locally installed Windows Segoe UI Semibold/Bold and Cyrillic glyph ranges (including Ѝ/ѝ).

Next: reuse selected native atlas artwork only by reading resources from each player's local installation. Identify specific sprite IDs/regions, decode locally with the existing localization resource research, validate supported game versions and use fallback authored geometry if the assets are unavailable. Never commit or ship original or modified game atlas files, extracted game sprites or Windows fonts. This is a future integration, not part of the palette-only build.

## Second visual pass
User comparison showed washed-out gray panels and desktop-like title bars. The new build records the actual RTV format, converts the authored display palette into linear space on sRGB render targets, darkens the body, reduces nested child background fill, adds ivory outlines and dotted custom headings, shortens the minimized panel and wraps status text. Game artwork is still not shipped. The visual runtime check and native atlas research are separate pending tasks.


## Native chrome prototype (third visual pass)

The previous runtime log confirmed DXGI format 91 (B8G8R8A8_UNORM_SRGB), validating the sRGB palette correction. Local research identified the original sprite directory and the native menu/layout bindings. This pass reads generic sprite IDs 99 (title/compact window frame), 102 (inventory background), 55 (dotted heading strips), 1405 (orange selection) and 60 (arrow) from the player's own LINKDATA archive. The full manager uses the inventory frame; title and minimized panels use the title frame. The title's Open Mod Manager control uses the original hover/focus stripe and arrow. Controls, text and plugin ABI remain manager-owned. The nine-slice cuts are a close reproduction hypothesis, not a claim to have recreated the native renderer.

The CPU reader runs before overlay hooks are installed, checks the actual EU executable and exact supported on-disk EXE SHA-256, validates index and chunk bounds, uses statically linked miniz for bounded zlib inflate, checks the atlas header and all five padded BC3 crop fingerprints, and retains only those compressed blocks in process memory. Effective `LINKDATA_PATCH` takes precedence. No Python at runtime, no exported images, no disk cache of game art, no game executable/archives/saves writes. GPU views are created on the Present owner thread, with BC3 sRGB when the render target is sRGB. A missing, changed or invalid resource falls back to the existing authored theme. For explicit opt-out create an empty file named `disable_native_chrome` in the local `mods` folder, then restart; remove it to re-enable. This profile applies to the verified EU executable only. Other layouts and editions require verification.

Offline preflight: `tests/native_chrome_probe.cpp` confirmed rejection of a missing game, exact installed executable/atlas/crop hashes, creation of all five texture views in both linear and sRGB D3D11 WARP modes, and two ImGui frames with native drawing. Actual gameplay, focus/drag, resize and visual matching remain to be checked.

No game-derived images or full resources are part of the repository or release output; the local game provides the pixels. The miniz dependency is source + MIT license from its official 3.1.0 release, pinned by archive hash.

The third runtime test confirmed all five native views on sRGB format 91. The user confirmed the menu visually matches the game; only the title panel footer touched the inward white rim. The next build uses a scale-aware minimum 24-pixel native title-panel inset and keeps the original fallback layout.
