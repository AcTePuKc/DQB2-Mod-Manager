# Verified `DQB2_EU.exe` Engine Reverse-Engineering Reference

Every address, offset, and structure below has been **live-verified against the Steam PC `DQB2_EU.exe`** (`21,840,376` bytes, `ImageBase = 0x140000000`) and is actively used in `src/dqb2_memory.h` and `src/dqb2_memory.cpp`.

All RVAs are relative to `moduleBase = (uintptr_t)GetModuleHandleW(nullptr)`. Always verify signatures before patching in case a future Steam update shifts RVAs!

---

## 1. Archive, File Loader & Language Tables (`.rdata`)

| Symbol / Table | `.rdata` RVA | Notes |
|---|---|---|
| `LINKDATA.BIN` | `0xF2E570` | Main game archive (preceded by `%s/DLC/` and `/binary/`) |
| `LINKDATA.IDX` | `0xF2E588` | 32-byte/entry index table (`offset`, `uncompSize`, `compSize`, `isComp`) |
| `LINKDATA_PATCH.BIN` | `0xF2E598` | Built-in patch archive name referenced by `FileThread` / `CZlibDecoderTask::Exec` |
| `LINKDATA_PATCH.IDX` | `0xF2E5B0` | Built-in patch index name |
| Steam Language Table | `0xF30B98` | `japanese`, `english`, `german`, `french`, `spanish`, `latam`, `italian`, `tchinese`, `koreana`, `schinese` |
| Codepage Table | `0xE77C80` | `english_usa`/`CODEPAGE_ENG`, `french_fra`/`CODEPAGE_FRA`, `italian_ita`/`CODEPAGE_ITA`, `german_deu`/`CODEPAGE_GER`, `spanish_esp`/`CODEPAGE_SPA` |
| Save Filenames | `0xEB14A0` | `CMNDAT.BIN`, `STGDAT%02d.BIN`, `AUTOCMNDAT.BIN`, `GUESTCMNDAT.BIN` |
| Debug Perf Strings | `0x1140918` | `FPS %2.2f(%4.2f)`, `V WAIT %6d`, `DRAW CALL 2D[%d] 3D[%d]` |

---

## 2. Core World & Save State (`WorldBase`)

`WorldBase` is resolved dynamically via signature scan in `dqb2_memory.cpp` (`WorldPtr = *(uintptr_t*)(moduleBase + worldPtrRva)`, `WorldBase = *(uintptr_t*)(WorldPtr + 0x60)`).

| Field | Offset from `WorldBase` | Type | Notes |
|---|---|---|---|
| `BuilderSexFlag9C` | `0x00009C` | `uint8_t` | Bit `0x02` SET = Male, CLEAR = Female |
| `BuilderName` | `0x0000A5` | `char[30]` | UTF-8 Builder name |
| `BuilderHairColor` | `0x0954A0` | `uint16_t` | Universal `color.txt` ID (`800..847`) |
| `BuilderEyeColor` | `0x0954A2` | `uint16_t` | Universal `color.txt` ID (`848..895`) |
| `BuilderSkinColor` | `0x0954A4` | `uint16_t` | Builder range `896..919` (maps to NPC `134..157`) |
| `PlayerPos` | `0x0954B0` | `float[4]` | `X, Y, Z, W` world coordinates |
| `PlayerYaw` | `0x0954C0` | `float` | Facing yaw (radians) |
| `BuilderMaxHp` / `BuilderHp` | `0x0954C4` / `0x0954C6` | `uint16_t` | Live HP |
| `BuilderHungerRaw` | `0x0954CA` | `uint16_t` | `10000` = 100% fullness |
| `BuilderExpRaw` / `LevelRaw` | `0x0954CC` / `0x0954CE` | `uint16_t` | Builder EXP & Level |
| `BuilderStamina` | `0x0954D4` | `float` | `100.0f` max |
| `BuilderSexRaw` | `0x095525` | `uint8_t` | `0` = Male, `1`/`2` = Female |
| `NpcRecordBase` | `0x095630` | `NpcRecord[1376]` | Stride `0x270` (`624` bytes). Slot `0` = Builder, `1..1023` = Story, `1024..1375` = Generic |
| `BuilderHeart` | `0x7E5744` | `int32_t` | Gratitude Hearts |
| `TimeOfDay` | `0x7E57C8` | `float` | `0.0f .. 1200.0f` (~20m08s real-time full day) |
| `Inventory` (Hotbar) | `0xB88650` | `15 x {u16 id, u16 qty}` | 15 hotbar slots |
| `Bag` | `0xB8DF74` | `420 x {u16 id, u16 qty}` | 420 bag slots |
| `EquippedArmor` | `0xB8E634` | `{u16 itemId, u16 qty}` | Live equipped armor/outfit |

---

## 3. `NpcRecord` Layout (`WorldBase + 0x095630 + slot * 0x270`)

| Field | Offset | Type | Notes |
|---|---|---|---|
| `Name` | `0x080` | `char[30]` | UTF-8 custom name (active when bit `0x80` set in `NameAndActive`) |
| `CoordX/Y/Z/W` | `0x0E0..0x0EC` | `float[4]` | Saved world coordinates |
| `Angle` | `0x110` | `float` | Facing angle |
| `CharType` | `0x114` | `uint16_t` | Row index into `E=422 NpcParam` |
| `HP` | `0x116` | `uint16_t` | Current/max HP |
| `Weapon` / `Armor` | `0x14C` / `0x154` | `uint16_t` | Equipped item IDs |
| `Island` | `0x164` | `uint8_t` | `1`=IoA, `2`=Furrowfield, `3`=Khrumbul-Dun, `4`=Moonbrooke, `5`=Malhalla, etc. |
| `IsAllocated` | `0x167` | `uint8_t` | `1` if slot is in use |
| `FaceModel` / `HairModel` / `BodyModel` | `0x16A` / `0x16C` / `0x16E` | `uint16_t` | 3D mesh part IDs |
| `EyeColor` / `HairColor` / `SkinColor` | `0x170` / `0x172` / `0x174` | `uint16_t` | Color palette IDs |
| `Sex` | `0x187` | `uint8_t` | `1` = Male, `2` = Female |
| `MessageType` / `VoiceType` | `0x18F` / `0x190` | `uint8_t` | Vanilla dialogue tone & voice pitch IDs |
| `Job` / `JobOverride` | `0x194` / `0x195` | `uint8_t` | Villager profession (JobOverride wins if `1..127`) |
| `NameAndActive` | `0x1B2` | `uint8_t` | `0x80` = custom name, `0x01` = active resident on island |
| `LockFlags` | `0x1B3` | `uint8_t` | `0x10` = custom appearance unlocked |
| `HiddenFlags` | `0x1B8` | `uint8_t` | `0x08` = hidden |
| `Place` | `0x1C9` | `uint8_t` | IoA region (`1`=Green Gardens, `2`=Scarlet Sands, `3`=Cerulean Steppe) |

---

## 4. In-Memory `DataTableMgr` Tables (`LINKDATA.BIN` Loaded in RAM)

Resolved from `NpcParamLoadSig` at RVA `0x2CDC28` (`GameDataMgr** -> +0x58` = `DataTableMgr*`):

| LINKDATA Entry | Table | `DataTableMgr` Offsets (count / base / ptr) | Stride | Purpose |
|---|---|---|---|---|
| `E=422` | `NpcParam` | `+0x810` / `+0x818` / `+0x820` | `0x48` (72 B) | Per-`charType` NPC defaults & model indices (`+0x10`, `+0x12`) |
| `E=431` | `CharaModelParam` | `+0x8E8` / `+0x8F0` / `+0x8F8` | `0x84` (132 B) | Skeleton/scale/default face (`+0x72`); `606..611` = customizable Elder/Adult/Child |
| `E=507` | `FaceParam` | `+0x1008` / `+0x1010` / `+0x1018` | `0x74` (116 B) | Maps `faceId` (`1..34`) -> 6 facial expression G2A animation IDs (`+0x14..+0x1E`) |

---

## 5. Verified Engine Function RVAs (`DQB2_EU.exe`)

| Function | RVA | Signature / Usage |
|---|---|---|
| `FindLiveActor` | `0x294280` | `void* (actorMgr, charType, engineSlot)` |
| `SpawnLiveNpc` | `0x783B70` | `void* (spawnerMgr, charType, posVec4, angle, engineSlot, initParams, flags)` |
| `DespawnLiveNpc` | `0x516E90` | `void (despawnMgr, charType, engineSlot, immediate)` |
| `NpcActorInit` | `0x2CD7E0` | Initializes spawned NPC actor & appearance |
| `LivePoolUpdate` | `0x754E80` | Game-thread simulation tick (safe place to run queued actor/table mutations!) |
| `RebuildModel3D` | `0x3871C0` | Two-pass live 3D model unload/rebuild state machine for Builder & NPCs |
| `ApplySkinHairEye` | `0x344ED0` | `void (actor, skinColor, hairColor, eyeColor, 0)` |
| `DressingSwap` | `0x345070` | `void (playerActor)` — native Male/Female body & outfit refresh |
| `PlayEffect3DMatrix` | `0xB4DDC0` | `uint32_t* (effMgr, effectId, mat4x4, speedOrScale, flags)` (`g_effectMgr` at `0x152A6B8`) |
| `PlaySoundSimpleThunk` | `0x2C89` | `void (soundId, 0, 0, 0)` |
| `PlaySound3DThunk` | `0x3FC97` | `void (soundMgr, soundId, pos4, optHnd, vol, pitch, minD, maxD, prio60)` |

See `src/dqb2_memory.cpp` for exact calling conventions, signature verification helpers, and safe game-thread queuing patterns.
