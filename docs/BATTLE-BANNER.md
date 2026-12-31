# Optional animated battle banner (schema 3)

Beta.6 adds a restricted data-only replacement for the native battle-start
animation on the exact Steam EU 1.7.3d executable. It is not an arbitrary
texture loader or a plugin interface. The loader and all optional companion
DLLs must come from the same release. Older loaders reject schema 3.

## Authoring

Start with a valid [schema 2 room-label pack](ROOM-LABELS.md) and a locally
generated archive pair. The optional replacement is a single file named
`battle_banner.bgra`: 2048 x 2048, BGRA 8-bit channels, twelve contiguous
mip levels (2048 down to 1), tightly packed rows, high-resolution mip first,
no header, exactly 22,369,620 bytes. Supply original or authorized localized
artwork; do not distribute captured stock game textures or game archives.
The game controls timing and animation geometry.

With both archives and the finished banner already present in the package
directory, create the manifest using the authoring tool:

```powershell
python tools/make_localization_manifest.py <pack-directory> --name "Sample language" --locale xx --version 1.0 --room-labels docs/room-labels.example.json --battle-banner
```

This writes only a new manifest. It does not install or activate a language.
Schema 3 extends schema 2 with one exact member:

```json
"battle_banner": {
  "size": 22369620,
  "sha256": "<actual lowercase SHA-256 of battle_banner.bgra>"
}
```

A schema 3 pack still has required `room_labels` and the ordinary archive
identities. Both room and banner metadata are bound to the player's manifest
digest in the schema 1 selection record. Any changed manifest requires a new
explicit choice. File names are fixed, extra manifest fields and linked data
are refused. A checksum is an integrity check, not authentication.

## Runtime and failure behavior

The exact executable fingerprint and known imports are checked before the
startup hooks are attempted. The loader pins and verifies the archive pair,
reads the fixed-size banner into memory, checks the manifest's SHA-256 and
activates replacement only after both translated archives opened. No asset
is executed. Bad banner data refuses the selected archive pair before
redirection. Unsupported profiles are not activated.

Only the exact descriptor and all twelve native mip hashes qualify for
replacement. A mismatched texture remains untouched; an uninstalled/conflicting
graphics hook or a failed replacement retains the original banner. The
replacement does not change the native executable, animation geometry, files,
or saves. Another graphics hook can conflict; exit and remove the conflict
or choose a compatible language pack, then restart. Do not hot-swap data.

The standard source build omits archive redirect and the battle hook. The
GitHub beta includes them. Check the native log for the startup import and
exact atlas replacement messages. Test each visual phase and continue
regular language QA; passing the manifest check does not prove artwork
quality or animation timing.
