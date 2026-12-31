# Changelog

## 0.1.0-beta.6

- Schema 3 language packs may include a data-only localized animated battle-start banner. The loader verifies the exact EU executable, selected manifest, archive pair, replacement data length and SHA-256; only the known native texture with all twelve matching mip fingerprints is substituted. No game executable or original archives are modified.
- Schema 1 and 2 language packs retain existing behavior. If a banner hook is unavailable, the original banner remains intact.
- The GitHub loader uses the same archive-redirect beta profile. Install the matching companion DLLs from this release if desired; gameplay mod versions are unchanged.
- The Bulgarian battle animation was validated in game with the private predecessor; synthetic regression checks and the local graphics readback verify the same data contract. A language author supplies the actual replacement separately.

## 0.1.0-beta.5

- Language packs can supply grammatical forms for four sizes and five ambience labels on verified Steam EU 1.7.3d. Existing schema 1 packs keep the original prefixes.
- Packs may optionally specify the grammatical gender of the generic Field. Room, Plaza and Pen selectors remain unverified.
- The loader checks the schema 2 manifest digest and both archives before applying labels. Changing a form requires a new selection. See the [author guide](docs/ROOM-LABELS.md).
- The GitHub loader ZIP uses the archive-redirect beta profile. Standard source builds omit this feature. Use companion binaries from the same release or build them together. The gameplay mod versions are unchanged.

Players confirmed schema 1 fallback and schema 2 masculine, feminine and neuter labels on the full beta loader with no gameplay mods installed. This check did not cover every generic category, every word form, or persistent gameplay combinations.

Original SDK and gameplay mods including World Clock by jerue963410Ai. Community maintenance and standalone Save Recovery by AcTePuKc. MIT and third-party notices are included.
