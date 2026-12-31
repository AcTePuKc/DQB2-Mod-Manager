# Non-destructive localization roadmap

## Verified baseline
- Original import `fc81451`: all 60 source/documentation files, upstream MIT license, no shipped DLL.
- Dependency notices `df86bc4`: full official ImGui, nlohmann/json and MinHook/HDE notices.
- Build fix `39cee39`: one include path to match flattened MinHook vendor directory. Upstream build otherwise unchanged.
- `build.ps1` (without `-Install`) compiled all C/C++ files and linked x64 `dinput8.dll` on Visual Studio 2022; DirectInput8Create export checked by the build script. SHA-256 5bef8d9f3f384badd2b78bb8e27e44abe81e8422b1763fbc51ec4153d35efcd8. No runtime or binary equivalence claim.

## Implementation sequence
1. Keep original game files and existing FPS DLL intact. Develop against isolated test folders, never install until game is closed and a test is approved.
2. Confirm file-open ordering using a narrowly scoped diagnostic. Current proxy starts a background thread in DllMain; ModManager initialization happens in overlay startup. It may be too late for archive redirection, so establish timing before proposing a hook. Never wait for a background thread under loader lock.
3. Add independent cache builder: verify clean local source archives and executable fingerprint, merge enabled resource overrides in deterministic priority order, reject conflicting entry ownership rather than silently overwrite, and validate paired BIN/IDX. Generate locally from player-owned resources; no original or modified game archives in the released package.
4. Prototype startup-only redirection to the verified cache pair, limited to exact game paths and version. On failure or disable, fall back to vanilla; avoid hot switching until archive lifetime is understood. Test on a clean baseline and compare hashes before/after.
5. Introduce a versioned host ABI for UTF-8 locale lookup and optional language selection; fallback to en and default string. Independently extend ImGui fonts for Bulgarian Unicode including Ѝ/ѝ. This does not replace the game font atlas work.
6. Integrate the existing Bulgarian localization output and keyboard helper only after stable startup redirection; test language on/off across restart, saves, menus, dialogue and textures.
7. FPS Unlocker research is separate and may provide a clean independent plugin; do not bundle legacy mod code without its author's permission. Verify both together only after isolated tests.

## Non-goals
Do not claim a new native game language slot or safe hot-reload; no modifications to game files on disk, no original game files in Git. Source publishing requires review of provenance, third-party notices, and private data.

## Runtime baseline after input fixes — 2026-12-29
- Initial manager loaded AuditOnly external plugin, but mouse interaction with the full manager repeatedly closed the game. The unused Nearby Villager settings guard (`bbe7a7b`) did not resolve the click crash.
- `a25cbef`: queue scalar Win32 input to the Present callback; use atomic capture snapshots; pair consumed title-screen mouse presses/releases. Compiled and installed locally. User confirmed title and in-game F1 interaction and world transition; log confirms queue delivery and repeated opens/closes. Window and Present thread IDs matched in this run, so underlying thread-race hypothesis is unproven. Retest with real mods and controller/drag gestures before release.
- Current game still uses QA006-r8 Bulgarian archive, existing FPS proxy backed up, audit plugin read-only. No FPS claim yet.

## Startup trace prototype (diagnostic only)

The exact verified EU executable imports `CreateFileW` and contains all four LINKDATA names. The optional build switch `-TraceArchives` swaps only that executable's verified `CreateFileW` import slot, from the loader worker or the first DirectInput8Create export (whichever reaches startup first), outside DllMain. It checks PE identity, import-name/thunk and expected unmodified OS function pointer. It observes requests/returns for the four archive basenames, records order, tick, access, disposition, and success/error, preserves the original arguments, result and last-error, and excludes the manager's own native atlas reads and all other paths. A bounded preallocated ring is flushed by the worker to the existing local log. No archive path is redirected and no game data is written. The ordinary build compiles no-op stubs.

A successful trace establishes the observed game archive opens relative to loader initialization. No events (or only some archives) cannot prove the hook was early enough or captured other modules; use an independent startup trace before drawing a conclusion. No archive redirection until startup order and pair consistency are verified.

Runtime test 008 observed all four requested archive opens: startup observation installed at tick 1394698890; first base IDX open at 1394700468 (+1578 ms); patch IDX, base BIN and patch BIN all followed before ModManager initialization. All returned success and used read-only access. The game remained on the previously installed Bulgarian archives.

The separate opt-in `-RedirectArchives` test will use a local cache of the previously built Bulgarian pair, only with the clean stock pair restored, exact known hashes, an explicit cache marker, observed base IDX then patch IDX ordering, exact game paths, read-only shared opens, and both cache handles pinned against replacement. Missing/disabled/mismatched cache before selection keeps the stock pair; unexpected failure after selecting it refuses a mixed pair. Runtime OFF/ON proof is required. This POC is not a general pack builder or publishable archive.

**Runtime test 009 passed.** With the original stock patch hashes on disk and the cache marker absent, the player confirmed the title menu was English. After creating only the marker, the player confirmed the title menu was Bulgarian. Trace: verified both local cache fingerprints at tick 1395695515, redirected PATCH.IDX at that tick and PATCH.BIN at 1395695812. Both succeeded. Original BIN/IDX and EU executable hashes remained exactly stock. Cache validation took 219 ms. This proves early startup redirection, not hot switching or distribution readiness.

The next UI pass exposes the installed Bulgarian startup package independently of live IDQB2Mod plugins. The checkbox edits only its marker for the next launch; status reflects both actual archive redirects, not the marker itself. A mismatch is explicitly labelled Restart required. Failure to write the marker is reported; the current archive handles remain unchanged. A general pack manifest and deterministic installer/cache builder remain later work.

## Independent language manifests (beta candidate)

The startup cache router no longer names a particular translation or carries
its output hashes. Any locally generated pair for the verified Steam EU
profile can be described in its own directory:

```text
mods/localization-cache/<pack-id>/
  manifest.json
  LINKDATA_PATCH.IDX
  LINKDATA_PATCH.BIN
```

The directory name must equal the manifest ID. IDs and locale codes use
lowercase ASCII letters, digits and hyphens; the locale is independent of
the mod ID (for example, `tr` or `pt-br`). Both pairs are built from the
player's legitimately installed game; do not distribute original or rebuilt
game archives. For optional size and ambience labels see the
[schema 2 author guide](ROOM-LABELS.md); for a localized animated battle banner see
[the schema 3 author guide](BATTLE-BANNER.md). The original schema 1 example follows.

```json
{
  "schema": 1,
  "type": "language",
  "id": "my-language",
  "name": "My language",
  "locale": "tr",
  "version": "0.1.0",
  "profile": "steam-eu-1-7-3d",
  "restart_required": true,
  "idx": {"size": 2941184, "sha256": "<64 lower-case hex digits>"},
  "bin": {"size": 123456789, "sha256": "<64 lower-case hex digits>"}
}
```

Use the actual sizes and SHA-256 digests of your locally generated pair.
Translation authors can generate the manifest without editing it manually:

```powershell
python tools/make_localization_manifest.py <pack-directory> --name "My language" --locale tr --version 0.1.0
```

This is an authoring utility, not a dependency for players. It generates only
manifest.json and never activates the package.
The manager lists valid manifests without activating any. A player can choose
one startup package for the next launch; the choice is stored separately
in `mods/localization-cache/selection.json` bound to the exact manifest
identity and both pair hashes. Never distribute that selection file. A marker
named enabled in a packaged directory is ignored. Changed or missing packs,
invalid manifests, conflicting IDs, unsupported profiles and failed hash
verification use the untouched original game pair. Once a replacement pair
has been exposed, the loader refuses an inconsistent mixed pair.

For the manager and other mods, `<mod-id>.<locale>.json` catalogs in their
respective locales directories are optional. The active language code
selects the catalog, falling back to the English catalog or built-in English
per key. The current overlay font covers Latin and Cyrillic; additional
scripts may require separate font coverage. No translated UI catalog is a
dependency of a native mod.
