# Optional room labels for language packs

Schema 2 lets one selected language pack supply nine short prefixes for the native English room compositor. It requires a manager revision containing this feature, built with `-RedirectArchives` (including the beta profile with that switch). The default build has no archive redirect and the adapter is inert. Older loaders expecting schema 1 reject the new package. Provide a separately tested schema 1 package under another ID if older users need the old behavior. Keep the player's current package until the new one passes QA.

## Author a package

1. Keep editable words in normal Unicode in your translation project. Review the gender of the translated noun, not the source language or the last letter of a word. Prepare the atlas and the name metadata in the same language build. The manager never rewrites resource fields.
2. Convert each form exactly once to the characters supported by your own EU font mapping. Verify the round trip. Capitalize in the source alphabet before conversion. Native case handling may alter a carrier unexpectedly.
3. Start with [the invariant example](room-labels.example.json). Each placeholder repeats across all slots of one row. Replace the placeholders, preserving the final ordinary space inside each JSON string. Use a separate input file outside the player package.
4. Generate the cache locally from verified player-owned files. Once both final files exist, create the manifest using the SDK authoring tool.

```powershell
python tools/make_localization_manifest.py <pack-directory> --name "Sample language" --locale xx --version 1.0 --room-labels docs/room-labels.example.json
```

The command creates only a new manifest. It refuses to overwrite an existing one. Omitting the option keeps the existing schema 1 format. The player chooses one package and restarts. Do not ship a selection file, game binaries, original resources or generated archives.

## Wire contract

The root uses all ten [language manifest fields](LOCALIZATION-PLAN.md), with integer `schema` set to 2 and exactly one additional member `room_labels`. Its value is the complete example object, optionally extended with field_gender. No external paths, executable code, memory locations, raw pointer values or optional extra keys are accepted. Duplicate keys invalidate the document. The existing manifest limit is 32 KiB.

| Member | Required value or keys |
| --- | --- |
| encoding | `eu-carrier-v1` |
| sizes | `tiny`, `small`, `large`, `enormous` |
| ambience | `cute`, `cool`, `natural`, `flamboyant`, `cheeky` |
| Each of the nine rows | `M`, `F`, `N` as three strings |

There is no medium row. The engine chooses the slot. The adapter supplies all 27 forms, including repeated forms for invariant words. The encoding is UTF-8 after font mapping. Supported characters are A–Z, a–z, U+00C0–U+00FF except × and ÷, Œ, œ, ℃, ☆, ♥, ♫, ○ and ordinary U+0020 spaces. Use 1–16 code points before the required single trailing space, at most 31 bytes including that separator. No leading or consecutive spaces, markup, controls or embedded NUL. The host adds termination in a zero-filled 32-byte slot. This allowlist does not guarantee that a carrier has the intended glyph in a particular atlas.

### Optional agreement for the generic Field

Inside `room_labels`, alongside `encoding`, `sizes` and `ambience`, authors may add exactly one optional member, for example `"field_gender": "F"`. Use the grammatical gender of the translated **generic Field** (English resource 154, row 3). Values are the case-sensitive strings `M`, `F` and `N`. Missing means leave the selector untouched. Explicit M verifies the original value without writing. Omit the member for older schema 2 loaders that reject unknown keys. A changed or removed option invalidates the previous selection.

On the verified EU profile only, the worker checks all eight adjacent 32-bit values before applying the label bank. It conditionally exchanges only the Field cell after verifying all 27 pointers. It rechecks ownership while active and conditionally restores the cell before unwinding the labels. A failed check refuses the session. Foreign values are never forcibly reset. As with pointer swaps, an independent writer that replaces a value with the same value cannot be detected. No address or raw numeric selector is accepted from a language pack.

A supervised size-label test confirmed the M to F transition and restoration for one generic Field. Neuter selection is covered by synthetic tests only. Check agreement with both size and ambience in your language. This option has no supported effect on named rooms or other generic categories. It does not change the words in the archive.

### Identity and activation

The outer selection format stays at schema 1. For a schema 2 pack the selected object also binds `manifest_sha256`, the lowercase SHA-256 of the complete parsed manifest serialized as compact UTF-8 JSON with sorted object keys, raw non-ASCII characters and no BOM or trailing newline. For the restricted types used here an independent check is

```python
hashlib.sha256(json.dumps(manifest, sort_keys=True, ensure_ascii=False, separators=(",", ":")).encode("utf-8")).hexdigest()
```

This covers the descriptor, ID, locale, version, display name, profile, restart policy and both file identities. A changed form requires fresh selection. This check detects mismatches and does not authenticate a publisher who controls both local files. The schema 1 identity is unchanged.

Only `steam-eu-1-7-3d` is supported. The existing profile requires DQB2_EU.exe, 21,840,376 bytes, SHA-256 `7d4952a7e020e206836b4a52e31073ddf4480ab7951ac80bd6316d5ffea06d33`. Startup revalidates the selection and manifest, verifies the stock pair, pins both replacement files by size and digest and waits for both redirected opens. A pending choice for the next launch cannot supply forms to the current session. Absent schema 2 data leaves the native table alone. Invalid startup identity fails before redirection. An already exposed pair is never mixed with stock data.

The existing worker checks the loaded PE, data page, original literal bytes and all 27 original pointer values before replacing any. It uses conditional atomic swaps on individual data pointers. The set is not atomic. A reader could see mixed values briefly or cache a label before activation. A failed swap or ownership conflict stops further application and attempts reverse rollback only on pointers still owned. On normal shutdown restoration is attempted again. An inaccessible slot can remain until exit. The fixed 864-byte string bank remains valid until process exit. No new call-site hook, gameplay plugin, save handler, executable edit or game-file write is required by the adapter. Existing host features are governed separately by their own build switches.

Check for **Room labels active (27)** in startup status. A table refusal after archive activation leaves that pair loaded, with native or partially restored prefixes. Exit completely and select a known-good package for the next launch. Never hot-swap the pair or compete with another table editor.

## Language QA

- On the tested EU profile a controlled change of resource 136 field 0 from N to F changed the size slot for a named room. Field 12 identifies reviewed display names. Treat row IDs as version-specific. Require a matching original value and a hash of the current canonical name before updating metadata. Recheck every localized name after compilation.
- Resource 154 has one string field for generic categories. IDs 1–2, 3, 4 and 5 cover room, field, plaza and pen. There is no independent gender column here. Only Field has a confirmed independent selector. Room, Plaza and Pen remain unverified and have no override.
- The table supports neither plural agreement nor a per-noun exception. Prefer an editor-approved singular name or use invariant wording across all three slots when necessary. There is no spare plural slot. The native order is size, ambience, name. An ambience alone and the same ambience after a size share one value.
- Check all gender slots, high-byte initials, both single and combined prefixes, overall pixel width, clipping and re-entry after restart. Validate the longest combined string in game. The adapter bounds are policy limits, not proof of native buffer capacity or display width.

Run `python tests/room_manifest_test.py` and, after each standard or beta build, `tests/run_loader_probes.ps1`. Synthetic tests cover both schemas, identity changes, rejected descriptors, startup readiness, ownership conflicts and rollback. They cannot certify rendering or undocumented grammar paths.
