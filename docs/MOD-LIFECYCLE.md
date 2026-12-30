# Mod lifecycle and dependency roadmap

## Upstream findings (original source import)

- `.dqb2mod` scans JSON for an ID but registers only the four built-in implementations in fixed order: `villager_life_sim`, `villager_quests`, `time_and_clock`, `skill_tree`. It is not a general archive or dependency system.
- External DLL discovery enumerates filesystem order, calls `LoadLibraryW` (which already invokes DllMain), then obtains five metadata strings through `DQB2Mod_GetInfo`. The legacy ABI has no dependency, version range, conflicts, load phase, or restart metadata.
- It calls `OnInit` and default `OnEnable` before reading saved configuration, then enables/disables again. A saved-disabled mod can execute `OnEnable` transiently; legacy DLL `DllMain` executes even if disabled. This must be corrected independently of visual sorting.
- The title window auto-fits the complete list; the full window has a scrollable child but creates one tab per enabled mod. Neither scales well to dozens of mods.

## UI design

- Small title widget: bounded scrollable list, fixed heading and footer/open button; omit long descriptions for many mods. The large manager uses a searchable scrollable table with the current runtime activation index and separates startup packages from runtime mods. Fixed tabs: Mods, Mod details (select one mod), Settings, Diagnostics. Visual filter does not change runtime order. Legacy order is explicitly labelled current activation order, not a solved dependency graph.
- Show actual active state separately from desired next-launch state. For startup packages show restart required only when requested state differs from active state, and display verification failures. For future blocked mods show a specific reason: missing dependency, version, conflict, cycle or invalid package.

## Proposed versioned manifest and resolver (not yet implemented)

1. Discover and validate manifest metadata without invoking DLLs. A package declares a stable ID, version, type (`localization`, `framework`, `plugin`, `content`), lifecycle (`startup`, `runtime`), entry point (if any), supported game fingerprint/API versions, `requires` (hard ID + version range), `optional` (present compatible mods), `before`/`after` (ordering only) and `conflicts`. Unknown/malformed descriptors are disabled with reason. Reject duplicate IDs; do not resolve by scan order. Existing built-in registrations have an explicit compatibility profile; unmanaged legacy DLLs must be identified as legacy because inspecting their exports requires loading them.
2. Read desired activation/configuration before any enable callback. Separate discovery, resolution, initialization and activation. Build an acyclic directed graph from required dependencies and compatible ordering constraints. Missing requirements disable dependent nodes, and cycles/conflicts block the affected group with a diagnostic. For otherwise-ready nodes sort deterministically by lifecycle phase, explicit user priority within constraints, then stable ID. Do not allow an early/startup node to depend on a later/runtime node. Disable in reverse dependency order, not alphabetical order. A user priority never overrides required ordering.
3. Early startup loads the selected approved localization cache (and future resource overrides) before game archive opens. Exactly one active base-game localization; incompatible resource owners must fail or be explicitly merged rather than silently overwrite. A toggle writes desired configuration and requires restart. The current cache POC is proven only for the verified Bulgarian pair and EU executable; a general deterministic builder remains separate.
4. A locale service reports actual selected/effective locale, independently of arbitrary mod IDs, with optional separate manager UI locale. A runtime plugin with `modId` calls a versioned host lookup `Tr(modId, key, defaultEnglish)`; JSON packs follow the existing `*.bg.json` convention, keyed by stable mod ID and locale (`locales/villager_life_sim.bg.json`, `locales/villager_life_sim.en.json`) with per-key fallback to English and then default. Unknown keys or missing translation files must never disable a mod. Localized UI does not inherently depend on the Bulgarian game pack, but a plugin that actually requires a particular language/resource pack declares that requirement. The selected active locale and fallback are observable, not inferred from filename or desired checkbox.
5. Preserve the existing five-string legacy C ABI. Introduce a new versioned host table/manifest instead of reading beyond its struct or passing ImGui objects across DLL runtime boundaries. Publish documentation for mod authors, with explicit safe hot-enable/hot-disable callbacks, restart-only flag and compatibility matrix.

Test matrix: 0/1/20/50/100 mods at 720p and 1080p plus high DPI; long names and descriptions, filters and selection, keyboard/controller navigation; missing dependency, duplicate ID, cycles, priority conflicts, version mismatch, phase inversion, saved-disabled never initialized/enabled prematurely, deterministic repeated starts; localization active/inactive and restart transitions, unsupported locale and per-key fallback. No real game-derived files in the repository or distributed packages.

Offline layout probe passed for 0, 2, 20, 50 and 100 synthetic mods at 720p and 1080p. The actual shared title-list helper capped child height at 288 or 360 px; 50/100 entries produced positive vertical scrolling in both the compact list and the 660-pixel manager table. The 0/2 cases did not need scrollbars. In-game interaction remains to be checked.

Runtime test 011: user reported a crash clicking the Enabled only checkbox in the full manager. No Windows error report available; loader log stopped after F1 opened. The offline interaction probe then replayed actual mouse down/up on the same filter helper twice at 2 and 50 mods and confirmed row counts and no ImGui assertion. The next diagnostic build explicitly swallows title-screen mouse/key presses for the full F1 manager (compact panel remains nonmodal), retains paired mouse releases, logs full-manager mouse events and filter value changes, and logs the exact ImGui assertion before terminating. Existing in-world DirectInput capture is unchanged. The root cause is not yet proven and the runtime retest is required.

Test 012 confirmed the user's observation: the full-manager filter changed to ON immediately before the game exited, with no assertion or crash dump; the game's Quit row lies directly beneath the checkbox. This is input fallthrough, not a reproduced ImGui failure. Test 013 treats the full manager as a modal on the title screen as well as in-world, gates the exact game PE import for PeekMessageA so removed mouse button/wheel messages are queued to ImGui and neutralized before game dispatch, preserves paired releases, and suppresses raw mouse/keyboard dispatch while the full manager is open. DirectInput capture/release now follows the full window on the title screen, with no synthetic title-screen mouse releases or cursor centering. Verify closing the manager restores normal title input. The compact title list remains nonmodal.

Upstream Life Sim Complete archive inspected: manifests for `villager_life_sim`, `villager_quests` and `time_and_clock`, with their implementations built into the original SDK. Long-term separation: core owns loader, input/render, configuration, diagnostics, resource/locale services and dependency lifecycle, not gameplay functionality. Migrate these implementations into separate packages through a versioned host API and preserve legacy compatibility during the transition; no claim of verified world compatibility until tested on a protected test save.

## First separated module: World Clock 1.0.0 / managed ABI v1

- `packages/WorldClock` contains the original clock behavior ported into its own native DLL. The core build no longer links time_qol_mod.obj; Life Sim's optional frozen-time check now asks the mod by ID and capability flag instead of referencing its concrete class. Old clock source is retained as reference only.
- `manifest.json` is recognized for the explicit v1 runtime-only managed package profile; discovery reads metadata without invoking the DLL. Duplicate managed IDs are rejected, unsupported dependency declarations are refused (not ignored), legacy plugins remain backwards-compatible. Saved settings and enabled preferences are read before any enable callbacks. A managed DLL is loaded only when enabled, and on disable it receives no tick/HUD callbacks; unload remains process-shutdown only. Legacy DLL metadata still requires loading the DLL; full dependency/phase resolver remains future work.
- The C ABI transfers only fixed-size POD, function pointers and borrowed UTF-8 strings. The host owns ImGui and memory access; UI calls are scoped to the render callback, time writes to active game callbacks. The clock DLL does not link ImGui or dinput8. A generic capability query preserves Life Sim's frozen-clock behavior.
- `locales/time_and_clock.bg.json` and `mods/locales/mod_manager.bg.json` use the shared catalog. The actual active startup locale drives lookup, not the pending marker; missing/invalid key falls back to English catalog/default. First pass localizes the clock and main manager controls, not all legacy dialogs/diagnostics. No game files are distributed with these modules.
- Offline `world_clock_plugin_probe.cpp` passed independent LoadLibrary, wrong ABI rejection, host stub time control, frozen flag, HUD, JSON config, Bulgarian and English lookup/fallback. dumpbin reported only KERNEL32.dll dependency. Actual in-game title/HUD/controls still require verification. Life Sim and Quests are still legacy built-ins pending a broader native NPC/service interface.

Runtime test 014 passed on EU: user verified the independent World Clock HUD, time slider, dawn/noon/dusk/night buttons, freeze and time changes. Main manager and Clock used Bulgarian JSON. User identified long text clipping in title panel, missing bullet glyph and English island label; test 015 wraps title copy and mod names, uses a font-safe hyphen, and uses canonical resource-172 island names via the shared catalog. Killing Machine exists in the translation ledger as the Bulgarian equivalent; observed English display may be a saved custom NPC name and needs context, not a blanket replacement.

Non-EU: DQB2.exe (Japanese), DQB2_AS.exe (Asia) and DQB2_EU.exe are distinct executable profiles. User observed different UI scale with the alternate EXE; Windows high DPI compatibility overrides are per executable. Document this, do not alter user settings. The GUI can fall back, but the verified localization/asset and memory write profiles are EU-only; show unavailable package reason on other editions and refuse managed clock memory access until independently verified.

## Offline dependency resolver foundation

`src/dependency_resolver.*` is pure, not wired into game initialization yet. `tests/dependency_resolver_probe.cpp` passed hard/optional requirements, versions (numeric dotted minimum inclusive / maximum exclusive), missing and disabled requirements, genuine strongly connected cycles and dependent propagation, duplicate IDs, symmetric conflicts, phase inversion, dependency-before-priority, and 100-node plans with 50 shuffled discovery orders. Ready nodes are chosen by phase, priority, then stable ID. Real cycles are isolated; ordering-only successors of blocked nodes may still load. Future integration must apply the plan to actual enable/disable callbacks and prevent UI toggles bypassing it; no lifecycle claim from the offline test.

## Runtime resolver integration (test 016)

The pure planner is now connected to `ModManager` activation, not merely visual sorting. Supported managed runtime manifests accept requirements with min/max version, optional dependencies, before/after, conflicts and bounded priority. Legacy discovery order is deterministic by filename; legacy nonnumeric versions remain usable without ranged requirements. Known existing Life Sim/Quests optional capabilities order after Clock/Life Sim when present. Saved desired state is separate from actual active state; every settings load finishes before callbacks, activation follows topological order, shutdown follows reverse order. The UI queues requests until outside rendering, displays blocked reason and refuses single toggles that would silently deactivate other active mods. Quick-panel enable also uses the same request path. Missing dependencies remain requested but blocked until available. A failed activation blocks required dependents. Startup localization is currently a separate early phase with its own verified cache guards; general startup manifests remain future work.

Offline `mod_activation_probe.cpp` linked the real manager and injected mock modules without invoking game code: activation order, refusal to disable a provider, requested-but-blocked dependency, recovery and provider callback failure all passed. The pure resolver probe also passed 100 mods and 50 shuffled discovery orders. Real game launch is still required.


## Independent upstream companion packages (experimental)
Life Sim 3.5.2 and Quests 1.3.1 now compile into separate DLLs in their own
manifest directories. The manager does not link their gameplay implementations.
They are discovered without executing DLL code and are disabled by default.
Both retain their existing state-file names under mods/ and use the one host
memory bridge, input and ImGui context. The legacy .dqb2mod metadata-only
manifests no longer instantiate either built-in implementation.

The existing public C ABI v1 for ordinary plugins (including World Clock)
remains unchanged. These two ports use a **private same-SDK C++ companion ABI**
(api 2, sdk companion-cpp-v1), not a stable third-party SDK. All C++ modules use
the same x64 MSVC toolset, release STL and dynamic CRT (/MD). Factory/destroy
exports keep instance allocation in its owning module. The handshake checks
compiler, STL mode, object sizes and generated SDK-header/build fingerprint.
Do not mix companion DLLs from different builds. A future stable C ABI can
replace this compatibility bridge incrementally. Game-specific operations are
restricted to the tested EU executable; other editions are unsupported.
Quests optionally uses Life Sim for character context, and Life Sim optionally
uses World Clock for its frozen-time flag. Both work independently; no fake
hard dependency is imposed. Existing portrait assets, if needed, must come
from the player's own authorized local files; none ship in the source repo.

The initial Bulgarian catalogs localize package names/descriptions only.
Gameplay dialogue and detailed controls still require a separate localization
pass. In-game verification must use a backed-up test save because these mods
can alter NPC progression and inventory during gameplay.

## Public pages and version information

Runtime manifests may declare optional `homepage` and `updatesPage` strings
for official Nexus, GitHub or GitLab pages. The mod details show the author,
version, and a button for each valid URL. Unsupported schemes, spoofed hosts,
encoded controls, and non-allowlisted pages are ignored; they do not block an
otherwise valid mod. No URI is opened until the player explicitly clicks.
The loader does not query release services, auto-update, install downloads,
or send logs or save information to any provider.

A future opt-in update checker should use versioned provider metadata and
a bounded, HTTPS-only release metadata request, compare compatible semantic
versions (including prereleases), and present a link without downloading or
executing code. Nexus and GitHub have different versioning semantics; a
website button does not pretend to compare versions.


## Declare save impact in runtime manifests

Every new runtime plugin should declare its saveImpact in its data-only
manifest. The declaration is not an OS sandbox: native code must be trusted and
authors must describe any persistent effects honestly.

| Value | Meaning | Examples / obligations |
| --- | --- | --- |
| none | No persistent native save changes or mod-owned world state | UI-only overlay or transient camera controls. |
| native | Changes can be serialized by the game, but there is no manager-owned revision state | Inventory, NPC or world edits. Document irreversible effects and instruct players to make pre-mod backups. |
| persistent | Mod-owned world state must be coupled to the exact native save revision, and gameplay can also make native changes | Life Sim, Quests. Requires the verified revision adapter, not just a manifest field. |

The current experimental persistent adapter is restricted to the explicitly
supported same-SDK companions. Arbitrary third-party persistent DLLs remain
blocked until a public revision API is implemented. A manifest never authorizes
code execution, claims consent, or makes a save writable. The user can opt in
for one verified world, or remember consent for the same local save account and
exact manifest/DLL identity across verified loads. A changed package requires
new consent. Disabling removes the current account's remembered choice. A fresh
state is separate from exact restoration and requires explicit permission.

The loader creates a private local backup of the selected native slot and
existing revision catalog before the first persistent activation in a verified
world, and refuses activation if it cannot verify the copy. The backup service
is a loader capability, not a dependent plugin. A future public API may expose
a bounded request for a verified backup, but no such public callback is yet
available. A backup is not automatic rollback and must never be uploaded as
part of a mod release. Keep independent offline backups as well.
