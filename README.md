# DQB2 Mod Manager — development preview

A community fork of jerue963410Ai's MIT-licensed DQB2 Mod Manager SDK,
for Dragon Quest Builders 2 on Windows. The proxy supports the three official executable names; native game-specific features require a verified profile (currently Steam EU only).

The goal is a native-looking, dependency-aware manager that does not
overwrite the original game's archives. The [GitHub releases](https://github.com/AcTePuKc/DQB2-Mod-Manager/releases)
contain separate beta packages for the manager, optional mods, translated mod
UI and standalone Save Recovery. Persistent gameplay mods are experimental;
keep independent backups and test on disposable copies.

- Native-style UI using locally available game assets; no bundled game artwork.
- Manifest discovery, deterministic dependency order, optional dependencies,
  conflicts, separate requested and active state, and startup cache support.
- Independent World Clock, Life Sim and Quests packages. Real manual save,
  exact reload and independent disable were verified for the companions.
  The default build still blocks persistent activation; the opt-in
  persistent beta candidate requires explicit backup and world consent.
  Actual companion autosaves and unusual transitions still need beta coverage.
- Game-specific packages declare their required game profile; the manager itself is not EU-only. Menus and generic manifests remain available on other supported executable names.
- Loose DLLs are not executed at discovery. Modern and legacy plugins require
  manifests and explicit activation. Native plugins are not sandboxed.
- Data-only localization caches use the player's own files; the optional
  Bulgarian manager and companion UI catalog is a separate package.
- The optional schema 3 pack contract supports a [localized animated battle banner](docs/BATTLE-BANNER.md) on the verified Steam EU build.
- Verified pre-activation local save snapshots, account-scoped remembered consent,
  and optional offline Save Recovery with a verified Undo copy for one slot.

## Install and recover

See [beta installation](docs/BETA-INSTALL.md) for each package. The standalone
[Save Recovery guide](docs/SAVE-RECOVERY.md) explains restoring a completed
snapshot or Undo copy while the game is closed. It is not a gameplay mod,
needs no installed Python, and does not guarantee undoing every native mod
effect without a pre-mod backup. Restore and Undo were tested on synthetic
and disposable real-format save copies, not on the player's active saves.

## Build for development

Visual Studio 2022 x64 C++ tools and PowerShell:

```powershell
.\build.ps1
```

The default build compiles the core and three independent packages in
`out/` without installing. `-PersistentBeta` is an optional candidate for
the exact Steam EU profile, with separate backup and fresh-state consent.
Do not use it on irreplaceable saves. `-RedirectArchives` enables the experimental generic data-only language router.
It requires locally built matching cache pairs, not a portable
language-pack installer. The developer-only `-Install` copies the proxy
only; it refuses to replace another proxy without explicit
`-ReplaceExistingProxy` and keeps a verified backup. Never combine
companion DLLs from different builds.

See [security and privacy](SECURITY.md),
[save compatibility](docs/SAVE-COMPATIBILITY.md),
[mod lifecycle](docs/MOD-LIFECYCLE.md), and
[pre-release checklist](docs/PRE-RELEASE-CHECKLIST.md).
The upstream SDK documentation is retained for reference; current behavior
is described here and in the development notes.

## Credits

Original SDK and gameplay mods: jerue963410Ai. Community improvements are
made under the original MIT license. Third-party notices are retained.
Standalone Save Recovery and its integrated verified backup/consent system:
AcTePuKc (community development), with the original SDK credit preserved.

To prepare a collaborator source-only ZIP after committing and reviewing all
changes, run `python tools/export_source.py`. The archive contains exactly
the audited tracked tree at HEAD, not Git history, installed game files,
local diagnostics, or compiled binaries. This public repository starts from a reviewed sanitized source snapshot;
private development history and native game assets remain outside it.
