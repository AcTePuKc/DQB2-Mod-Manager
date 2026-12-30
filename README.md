# DQB2 Mod Manager — development preview

A community fork of jerue963410Ai's MIT-licensed DQB2 Mod Manager SDK,
for Dragon Quest Builders 2 on Windows. The proxy supports the three official executable names; native game-specific features require a verified profile (currently Steam EU only).

The goal is a native-looking, dependency-aware manager that does not
overwrite the original game's archives. This is a **source development
preview**, not a public beta installer. It is intended for collaborators
reviewing the code and testing on backed-up disposable saves.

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
- Bulgarian game localization cache uses the player's own files; translated
  gameplay-mod UI is planned separately.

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

To prepare a collaborator source-only ZIP after committing and reviewing all
changes, run `python tools/export_source.py`. The archive contains exactly
the audited tracked tree at HEAD, not Git history, installed game files,
local diagnostics, or compiled binaries. A future public repository should
start from a reviewed sanitized source snapshot rather than publishing the
private development history wholesale.
