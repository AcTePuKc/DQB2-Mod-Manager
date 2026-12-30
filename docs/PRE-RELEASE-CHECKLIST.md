# Pre-release gate

## Verified so far

- Exact EU executable and original archive verification for the local cache.
- Actual manual and automatic native-load boundaries; test 023 verified
  exact private fingerprints, matching root and world entry for a manual
  save. Three native write operations were observed: full common, full
  stage, then a 64-byte common header. This is **not** proof of the earlier
  native snapshot-initiation point.
- Laboratory save revision, load identity, catalog, native trace, companion
  isolation, and local JSON store tests. Separate companion ABI compatibility.
- Native plugin discovery refuses loose DLLs and auto-enablement from
  package metadata. Synthetic legacy DLL proves DllMain runs only after
  explicit activation; persistent companions are blocked before DLL load.
- Source/history hygiene check: no shipped game binaries or private runtime
  data; no non-noreply commit emails. Repeat for final release commit.
- Configuration uses unique exclusive temporary files, validated JSON,
  preserved valid backup, and reparse/hardlink refusal for local settings.

## Still required before public beta

1. Test the newly hardened build in-game with only the loader and clock;
   verify startup/title/F1, input capture, settings persistence and clean
   shutdown; confirm original archives remain unchanged. Verify non-EU refusals
   and run clean installation/removal on a disposable installation.
2. Identify and verify native save-start boundary before enabling persistent
   companions. Bind mod snapshots to the correct native manual/auto revision
   on the owner thread; no silent fallback to global JSON. Exercise save
   failure, rollback, same-name slots, copy/delete/recreate, island travel,
   interrupted exit and independent removal using isolated test saves.
3. Keep Life Sim/Quests blocked in any source preview until item 2 passes.
   A developer may work on these separate projects independently; no claim
   of complete or safe removal for existing saves.
4. Complete installer/uninstaller for ordinary players: no scripts or Python
   requirements, verify target game/proxy compatibility, backup and rollback;
   never redistribute game data, locally built cache, logs, personal records
   or old backups. A developer source-only archive is separate from binaries.
5. Review current first-party code for remaining correctness and security
   issues, especially native memory hooks and trusted plugin/dependency
   loading. Native mods run with the game's permissions; there is no sandbox.
6. Run release-hygiene script and inspect the actual archive (including
   metadata), licenses, release notes, versioning and compatibility. Do not
   publish incomplete or mislabeled stateful packages. Publish only after
   explicit release approval.

## Loader-only separation

The upstream core contained gameplay hooks which could clean up saved NPC
records even while Life Sim was disabled. The preview now excludes all
experimental gameplay detours and pending-spawn processing, leaves the
world observer read-only, and does not read the Builder profile/inventory
for unnecessary diagnostics. The clock's explicit memory write is limited
to an exact on-disk executable SHA-256, verified world pointer signature,
live world and verified NPC table. Localization redirection also requires
the exact executable fingerprint. The full in-game regression is pending.

Test 024 passed normal EU startup, Bulgarian archive redirection, exact
manual world recognition, loading the clock and navigation of manager tabs.
The logs confirm that the experimental gameplay hooks were not installed
and the loose native DLL was not executed. An in-game time adjustment and
other executable editions still need separate smoke tests. The loader proxy
recognizes DQB2.exe, DQB2_EU.exe and DQB2_AS.exe; the manifest gameProfile
field disables only incompatible native features, not the manager.

Test 025: the Japanese DQB2.exe and Asian DQB2_AS.exe both started
the same loader proxy, manager and DX11 overlay successfully. The installed
mod list was visible and the EU-only packages were blocked. The native
bridge was disabled for both unsupported profiles. Neither test loaded a
player save. This verifies the loader menu and compatibility gating across
all three official executable names, not native game feature parity.

## Consolidated candidate evidence (tests 031–033)

- Actual native owner-thread manual capture, durable separate mod-state
  publication, exact reload, and disabling Quests while preserving Life Sim
  all verified in-game. The native autosave boundary is verified separately;
  actual companion autosaves and unusual travel remain limitations.
- Exact EU-only runtime packages, known profile refusal on other editions,
  and real clean loader startup with no mods folder were tested. Both title
  and in-world F1 worked without any native gameplay package or translation.
- Tested gameplay packages without the Bulgarian game cache, including
  exact Life Sim restoration with no fresh-state permission. The opposite
  isolation also passed: only the independently installed language manifest,
  no gameplay DLLs, explicit selection in the manager and restart. Both
  translated archives loaded only after verification.
- Generic language manifests and UI locale catalogs have separate safety
  probes; fourteen loader checks now pass. New source archives must still
  be sanitized and package payloads inspected before release.
- Distribution candidate: separate loader, clock, Life Sim, Quests and
  optional Bulgarian UI catalog ZIPs. No installed game data or ready-made
  LINKDATA cache is included. The loader ZIP is deliberately manual extract
  and removal for beta reviewers; a universal one-click installer and
  end-user local language-cache builder remain distinct follow-up work.
- Public release still requires approval. Do not present this candidate as
  production-tested for all saves or platforms.
