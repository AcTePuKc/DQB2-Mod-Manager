# Save compatibility and removal

**Status: persistent gameplay activation is blocked in the development
preview.** Loading a game revision can be distinguished reliably on the
tested EU profile, but the native save-start boundary is still unverified.
Do not advertise safe uninstallation, reversible native world changes, or
automatic migration of legacy sidecars.

## Upstream findings

- Quests 1.3.1 used one global sidecar. Completed quests consume native
  inventory and grant actual rewards; disabling a plugin does not undo them.
- Life Sim 3.5.2 used one global sidecar and a Builder-name heuristic. A
  name is not a save identity (same-name slots, copies, deleted/recreated
  slots are distinct). It changes NPCs, families, appearance and progression.
- JSON backups prevent some corruption but do not ensure correspondence to
  a particular native save revision.
- The old shared memory bridge also performed gameplay-specific mutations
  even when the Life Sim package was off. The preview excludes these
  gameplay detours and native record-cleanup paths. The World Clock
  retains its explicitly requested, exact-profile native time operation.
- Never automatically delete legacy sidecars or promise that removing JSON
  restores prior world state. Recovery requires a verified pre-mod backup.

## Native save protocol observed by read-only tracing

The EU installation has three slot directories (B00 through B02) within an
SD root. Manual revisions consist of CMNDAT.BIN and an island-specific
STGDATnn.BIN; automatic revisions use AUTOCMNDAT.BIN and AUTOSTGDAT.BIN.
A title preview reads a prefix of 174592 bytes, not a selected full revision.
Do not infer selection from character name, filesystem timestamps or preview
reads. Native root/account identity is distinct from the slot number.

Ordinary completed manual and automatic saves exhibit an ordered sequence:
full common-file create/write/close, full stage-file create/write/close,
then a 64-byte common header update. Merely observing an automatic common
write during island travel does **not** establish an autosave. Mixed,
partial, failed, overlapped, copied or deleted revisions are refused.

Actual manual and automatic selections were both observed as a full common
read followed by a full stage read on the same verified worker/root/slot,
then independent live-world entry. Test 023 confirmed exact zero-offset
digests and directory identity for a manual world entry. Native write-open
stacks contain a file worker, not verified earlier snapshot initiation.
The on-disk executable's code view is not sufficient to establish that
earlier boundary.

Real diagnostic timings, player state, file sizes, private identities and
trace logs are kept locally and are deliberately absent from this public
document and source preview. All test data is synthetic, aside from the
fixed protocol constants above.

## Implemented source components

- save_revision_tracker.h: ordered save candidates; a candidate alone is
  never proof of durability or an authorized mod snapshot.
- save_load_tracker.h and save_load_identity.h: exact native read shape,
  bounded event stream, stable root digest, paired content digest, separate
  manual/auto kind and independent world confirmation. Manual stage must
  agree with the observed live island. Unknown evidence fails closed.
- archive_trace.cpp: diagnostic native read/write/close observation; hashes
  complete read/write buffers before returning them to the game. A fully
  observed write pair is reopened read-only and verified against the original
  common body, final header and stage digests; no native save redirection,
  writes or logged private digests.
- save_revision_catalog.h: opaque root and slot scope, explicit fresh
  lineages, exact paired revision fingerprints, immutable snapshots and
  rollback; unknown copies and prior lineages refuse adoption.
- save_revision_catalog_file.h: cooperative exclusive writer, strict JSON,
  bounded local file I/O, atomic publication, no stale-backup fallback.
- save_session_coordinator.h: owner-bound preparation/submission/written-pair
  transaction, explicit baseline, immutable capture and atomic publish callback;
  rejects overlapping, stale or cross-thread evidence. Synthetic tests passed.
- revision_state_interface.h: owner-thread, one-shot preparation on a fresh
  same-SDK companion instance, explicit fresh-state vs exact restored state,
  no legacy global sidecar reads/writes in revision mode. Failed restore or
  disable retires the object; cross-thread capture is refused.
- The live observer gives ModManager a verified load identity but does not
  activate a persistent mod or write the catalog. The upstream persistent
  companions are blocked before DLL loading until the native save-start
  and coherent snapshot coordinator are proven.

## Required next integration and verification

1. Locate and validate the native save-initiation boundary on the correct
   simulation/owner-thread handoff. Freeze or capture coherent mod state at
   that point, before the native snapshot can advance independently.
2. Bind to a verified native pair and explicit lineage, never an inferred
   player name. Commit joint sidecar state only after a completed coherent
   native transaction and verified final pair fingerprints. Do not guess
   on unusual travel, interrupted writes, event loss or concurrent state.
3. Test with disposable, independently backed-up copies, not original
   completion saves. A copied game install alone is not save isolation.
   Verify cloud/sync isolation and exact native + sidecar backups first.
4. Test manual and automatic load/save/load, reverting to an earlier
   revision, same-name slots, copying/deleting/recreating a slot, interrupted
   transactions and island transitions. Verify independently disabled
   Quests/Life Sim and both enabled; no duplicate rewards or stale data.
5. Test full removal separately (unmodded game with a disposable modified
   save). Native NPC/reward changes may remain even if mod state is restored;
   only the exact tested combinations warrant compatibility claims.
6. No publication of real logs, native game saves, private catalog files,
   original archives or locally built translation caches.

Run tests/run_loader_probes.ps1 after a matching Windows MSVC build.
All synthetic save-tracker/catalog, read-identity, trace and isolated
companion probes passed. Final in-game regression and persistent save
coordinator are unfinished; a source preview is not a public beta installer.

## Development-only save-start validation

Native tests 027 and 028 confirmed the manual save submission and its
earlier preparation on the mod owner/Present thread. Submission was
nested under that preparation and returned success before the separate
file worker wrote the common data, stage data and final common header.
The initial candidate in test 026 did not run for a manual save.
A naturally triggered autosave in test 028 subsequently used the same
owner thread and nested submission, with a distinct preparation mode,
and completed the automatic common/stage/header write sequence.

Build with both -RedirectArchives and -TraceSaveStart for an explicit
diagnostic build. It checks the exact executable and runtime signatures,
forwards the original arguments/returns, and records only sequence
numbers, thread, ticks, image-relative callsites and numeric parameters.
The ordinary build does not install these diagnostic hooks.

The current diagnostic shadow session connects the early owner-thread
capture, successful submission, and verified written-pair fingerprint
using a synthetic in-memory snapshot. It never activates either
persistent companion or publishes a sidecar. Test 029 validated the complete manual shadow session in the game,
including the independently verified final on-disk pair. Both ordinary
manual and automatic preparation modes now have native evidence; unusual travel,
other modes and modified gameplay state remain unverified.
Synthetic wrapper, coordinator and written-pair verification tests cover
argument/return preservation, last error, immutable snapshot selection,
failure, stale/overlapping events, foreign threads and changed disk bytes.


## Explicit, slot-limited persistent preview

The internal PersistentPreview build requires both diagnostic switches and
an explicit PersistentPreviewSlot (native indices 0 through 2). The
ordinary build does not authorize persistent package loading. In the preview,
only the specified verified world may activate the known same-SDK Life Sim
and Quests companions, and only upon a player toggle. Saved settings and
manifests cannot activate them automatically. Selecting a different slot
or returning to title retires the instances.

A separate manager-owned revision-preview/catalog.json stores only exact
native revision identities and versioned mod state. The prior shared
lifesim_state.json and quests_state.json are never loaded or written in
revision mode. A fresh state is created only by the explicit activation
action when there is no exact matching snapshot. Existing snapshots are
immutable. Failure or overlap invalidates the session and revokes packages
on the owner update, never unloading a DLL on a native callback stack.
A disabled mod is omitted from new saved revisions and cannot be reactivated
in the same world without a reload.

This is not a release configuration. Use an independently hash-verified
backup and a designated test save. Actual native modifications (reward
items, NPC progression and other game state) are not rolled back merely
by disabling the mod. Validate actual companion save/reload/removal and
unusual world transitions before promoting the preview.

## Persistent beta candidate

The optional -PersistentBeta build enables the same guarded companion
protocol for any independently verified native save slot, not simply the
development test slot. It does not require archive redirection.
The ordinary build remains conservative and does not authorize persistent
packages. -PersistentPreview remains available for isolated development.

First activation in a world requires an explicit backup acknowledgement and
an independent, unchecked-by-default choice to create fresh mod state if an
exact snapshot is missing. Do not check the latter to recover existing state.
If the catalog is corrupt, the package version is incompatible, or the
native load is not independently verified, activation is refused. No native
save is edited by the host; mods themselves may change gameplay that the game
then saves. Disabling them cannot undo those changes. Back up both the native
save directory and the manager-owned revision-preview folder together while
the game is closed. Never share the private sidecar as part of a mod archive.

Native test 031 verified both real companions enabled, captured before
manual preparation, persisted against the completed native file pair, and
restored on the exact reload without a fresh lineage. Disabling Quests alone
then saved a new revision containing only Life Sim while the previous
revision remained intact. The engine's preparation argument is not a physical
slot identifier: capture uses the verified loaded world, and the actual
completed write must independently match the same root, epoch, slot and kind.
The real automatic-save boundary was verified in test 028, not yet with
activated companions; live cross-slot and compound travel behavior remain
limited beta coverage. No claim of lossless mod removal or full platform
compatibility is made. Native stateful packages are EU-only.

This candidate reuses its bounded diagnostic ring after each drain; genuine
overflow still fails closed. The catalog is capped at 64 MiB; this is a
known beta limitation, not an unbounded history or a replacement for backups.


## Experimental account consent and local backup service (beta.4)

Before first persistent activation in a verified loaded world, the loader
copies the known native files in that exact slot and the existing private
revision catalog. Files are reopened and rehashed; source identity, the
selected revision and absence of concurrent writes are checked. One verified
backup is shared by subsequent persistent activations in the same world.
Failure refuses activation. Remembered authorization is bound to the private
save account and the exact manifest/DLL identity and may also authorize fresh
mod state explicitly. It is separate from ordinary enabled flags.

Backups are private under mods/save-backups, with a completion receipt and
per-file hashes; .partial directories are not restore points. Do not remove
old completed snapshots automatically. A changed or non-matching native pair
requires reloading before activation. This is not a full-account backup.

**Experimental offline recovery (synthetic and disposable real-format copy tests):** the read-only save_recovery_plan.h validates the completion receipt, account, slot, every native digest and catalog, and constructs a scope-only catalog merge. Synthetic tests confirm other slots remain unchanged. The separate offline recovery prototype runs
with the game closed; validate the entire chosen snapshot, resolve the same
private account and slot, take an undo backup of the current slot and current
catalog, stage the replacement, and publish only that slot's native files and
its catalog scope. Do not wholesale replace the global catalog: doing so would
roll back other slots or accounts without restoring their native files.
Reject corrupt, mismatched, partial or concurrent inputs, preserve all other
slot files and sidecar scopes, and make the undo backup independently
recoverable. Restoring a pre-mod snapshot may require disabling remembered
persistent mods before the next launch. The offline tool has local confirmation, an Undo copy, transaction journal and synthetic failure tests. Byte-exact restoration and Undo also passed on disposable copies of real-format save files. Live recovery remains untested; no actual player save was restored. No automatic restore or public mod backup API is claimed by this beta.
