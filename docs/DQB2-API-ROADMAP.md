# DQB2 API roadmap

The current stable starting point is the C ABI in src/dqb2_plugin_api.h.
It exposes a small owner-thread clock/UI/configuration contract and explicitly
checks the game profile. The two same-build C++ companions intentionally use a
private SDK; their C++/STL/ImGui contract is not a portable plugin ABI.

For community mods, expand the C ABI additively, with explicit size/version
checks, capability flags and versioned interfaces. Do not expose raw pointers,
hard-coded game offsets, arbitrary memory writes or private save fingerprints.
Keep all native writes on validated game profiles and the verified owner thread;
a third-party native DLL itself is never sandboxed.

Suggested phases:
1. Public read-only current world/island, time and supported profile.
2. Verified load and title lifecycle events, then save preparation and verified
   save completion events; never claim a failed or unknown native operation
   succeeded.
3. Scoped mod persistence with explicit schema/version and per-save ownership,
   without allowing the plugin to modify native save files through the API.
4. Validated higher-level game operations only after each is independently
   tested against supported executable profiles.

A separate Save & Exit convenience mod must invoke the game's own ordinary save
action on a validated profile, wait for its successful complete write and any
mod-state publication, and only then request graceful game shutdown. Do not
force-kill the process, infer successful saves from a timer, or implement a
native save trigger before its semantics have been independently verified.
A title-only close-game button for startup package changes is a simpler
future option, and can use the normal window close request after checking
that no world or save is active.


### Verified backup service
A future stable host API should allow a trusted, enabled mod to request a
verified backup of the current bound slot, not arbitrary paths. The host
must own consent, deduplication across requests, copy verification and
error reporting. No DLL is executed to discover backup requirements.
The private beta.4 backup path runs before persistent activation; it is
not a publicly callable plugin API. Offline restore and undo require
a separate, tested transaction outside the running game.
