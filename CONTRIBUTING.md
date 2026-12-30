# Contributing

This repository is a community development fork of the original MIT-licensed
DQB2 Mod Manager SDK by jerue963410Ai. The original author is welcome to
maintain, modify and reuse all community improvements under the MIT license.
The original Nexus mod remains the author's project; community contributions
should complement, not compete with, the original release.

## Branches and review

- `main`: reviewed, passing integration and release candidates.
- `develop`: integration branch for active work.
- Open focused feature/fix branches from develop, then submit a pull request
  to develop. Promote develop to main through a separate pull request only
  after its checks pass and the relevant behavior has been reviewed.
- Keep the three gameplay packages independent. If their maintainers later
  move them into separate repositories, maintain their manifests and API
  compatibility; the loader should not depend on those packages being installed.
- Source hygiene, standard native build and beta native build are required
  checks. The Windows jobs compile and test synthetic fixtures with no
  installed game, no player saves, and no network release operation.
- Live game behavior is a separate review requirement when changing native
  hooks, persistence or archive routing; green CI alone is not proof of native
  gameplay compatibility.

## Collaboration and security

Repository write access is intended for verified collaborators only, scoped
to this repository. It is not permission to access other repositories,
accounts or secrets. No release/Nexus credentials are needed by CI. Do not
add personal access tokens, private diagnostics or game-derived archives to
the repository. Keep publishing separate and mutually approved. See
[GitHub Actions secure-use guidance](https://docs.github.com/en/actions/reference/security/secure-use).

The CI uses a read-only token, pinned checkout action and ordinary pull
request triggers; it never publishes, installs or uploads native binaries.
Do not disable branch protection to bypass failing checks. Maintainers may
review actual changes to workflow definitions before merging.

## Development

Build on Windows with the Visual Studio x64 C++ toolset:

```powershell
.\build.ps1 -PersistentBeta -RedirectArchives
.\tests\run_loader_probes.ps1
python tools/audit_release.py
python tools/package_beta.py
```

That last command makes local verified ZIPs only. Run the ordinary build
as well when changing the core. Before a public release, review the
[security](SECURITY.md), [save behavior](docs/SAVE-COMPATIBILITY.md) and
[installation](docs/BETA-INSTALL.md) guidance, check the exact binary/source
build match, and audit the actual archive inventory. Do not release game data,
private state, or source history containing personal information.

A public issue is not a place to share full save files or logs. Use a
minimal redacted reproduction. Native DLLs are not sandboxed.
