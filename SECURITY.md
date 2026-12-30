# Security and privacy

This loader and its plugins run as native code inside DQB2. They are **not
sandboxed**. Install DLLs only from authors and releases you trust. A malicious
DLL can read or change whatever the game process can access, regardless of
the loader's manifest, enable switch or advertised save impact.

## Supported development profile

Windows x64, Steam DQB2 EU, verified executable profile. Other executable
editions are not supported for memory operations. A manifest is read without
loading its DLL; new packages default to disabled regardless of their own
default preference. Loose DLLs and metadata-only legacy Skill Tree packages
are ignored. Legacy C exports can be wrapped in an explicit api-3 manifest
and enabled by the player. See the sample. This is a compatibility adapter,
not a security boundary or plugin signature verification.

The ordinary build blocks persistent Life Sim and Quests. The opt-in beta
candidate supports exact verified manual-save capture and reload, with
explicit backup and fresh-state confirmation. Actual active-companion
autosaves and unusual transitions remain beta coverage, not guarantees.
In-memory gameplay changes can be persisted by the game's own saves;
removing a mod cannot promise to undo those changes. A pre-mod save backup
and the corresponding mod-state directory are required for recovery.

## Privacy

There is no remote diagnostic upload in this project. Local logs may contain
character names, game progress, memory addresses, and diagnostic details.
Do not post full logs, screenshots, config files, sidecars or save files
without reviewing/redacting them. Native save fingerprints and root identities
are private and not emitted to the logs. The loader does not intentionally
modify original game archives. A localization cache is locally built from the
player's own game; it must not be redistributed.

Before sharing a source snapshot:

- Run `python tools/audit_release.py --history` and review every finding.
- Inspect staged/untracked and historical files, commit metadata and the
  final archive contents. Use a tracked-source-only archive, never a ZIP
  of the working directory or installed game.
- Exclude binaries derived from the game, original assets, backups, traces,
  configuration, save-state catalogs, credentials and real user records.
- Keep the original MIT and third-party licenses/attribution.

The audit is a release-hygiene check, not a comprehensive security scanner.
It cannot certify an arbitrary plugin or eliminate all leaks. Report suspected
issues privately to the maintainers with a minimal redacted reproduction;
do not include personal save material or live credentials.
