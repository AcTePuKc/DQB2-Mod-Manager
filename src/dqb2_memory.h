#pragma once
#include "companion_exports.h"

#include <Windows.h>
#include <cstdint>
#include <string>
#include <vector>

namespace DQB2Mem {

constexpr uint32_t kNpcStride          = 0x270; // 624 bytes per slot in live WorldBase RAM
constexpr uint32_t kTotalEngineSlots   = 0x560; // 1376 slots (0=Builder, 1..1023=Story, 1024..1375=Generic)
constexpr uint32_t kGenericSlotStart   = 1024;  // First generic resident slot (engineSlot 1024)
constexpr uint32_t kIslandResidentCap        = 60;  // Vanilla DQB2 Resident's Register cap
constexpr uint32_t kMaxSafeIslandResidentCap = 90;  // Safe extended cap inside DQB2's 120 (0x78) live ActorMgr slots

// Exact live RAM offsets inside a 0x270-byte NpcRecord (base = worldBase + 0x095630 + engineSlot * 0x270)
// Every offset verified against live DQB2_EU.exe RAM (npc_probe.log) + disassembly (spawner_disasm.txt)
namespace NpcOff {
    constexpr uint32_t Name          = 0x080; // 30 bytes UTF-8 (verified: 0x7603C4)
    constexpr uint32_t CoordX        = 0x0E0; // float[4] X,Y,Z,W (verified: 0x73EB20)
    constexpr uint32_t CoordY        = 0x0E4; // float
    constexpr uint32_t CoordZ        = 0x0E8; // float
    constexpr uint32_t CoordW        = 0x0EC; // float (1.0f)
    constexpr uint32_t FullnessF     = 0x0F0; // float (100.0f)
    constexpr uint32_t Angle         = 0x110; // float (verified: 0x73EB27)
    constexpr uint32_t CharType      = 0x114; // uint16 (verified: 0x756109, 0x73EB19)
    constexpr uint32_t HP            = 0x116; // uint16 (verified: 0x73EB6A)
    constexpr uint32_t StaminaF      = 0x118; // float (100.0f)
    constexpr uint32_t HungerPct     = 0x11C; // uint8 (100)
    constexpr uint32_t ClothesFlags  = 0x120; // uint8
    constexpr uint32_t Weapon        = 0x14C; // uint16
    constexpr uint32_t Armor         = 0x154; // uint16
    constexpr uint32_t Island        = 0x164; // uint8 (verified: 0x73EAF9, 0x7AA00A)
    constexpr uint32_t IsAllocated   = 0x167; // uint8 (verified: 0x7AA0CB [rbx+0x2F7], 0x75852A)
    constexpr uint32_t ActiveSubFlag = 0x168; // uint8 (1 on active residents)
    constexpr uint32_t FaceModel     = 0x16A; // uint16
    constexpr uint32_t HairModel     = 0x16C; // uint16
    constexpr uint32_t BodyModel     = 0x16E; // uint16
    constexpr uint32_t EyeColor      = 0x170; // uint16
    constexpr uint32_t HairColor     = 0x172; // uint16
    constexpr uint32_t SkinColor     = 0x174; // uint16
    constexpr uint32_t ParentASlot   = 0x178; // uint16 (verified: 0x7AA302)
    constexpr uint32_t ParentBSlot   = 0x17A; // uint16 (verified: 0x7AA324)
    constexpr uint32_t ParentAType   = 0x17C; // uint16 (verified: 0x7AA311)
    constexpr uint32_t ParentBType   = 0x17E; // uint16 (verified: 0x7AA332)
    constexpr uint32_t Sex           = 0x187; // uint8 (1=Male, 2=Female)
    constexpr uint32_t BattleFlags   = 0x188; // uint8
    constexpr uint32_t RoomSize      = 0x18C; // uint8
    constexpr uint32_t RoomFancy     = 0x18D; // uint8
    constexpr uint32_t RoomAmbiance  = 0x18E; // uint8
    constexpr uint32_t MessageType   = 0x18F; // uint8
    constexpr uint32_t VoiceType     = 0x190; // uint8
    constexpr uint32_t Style         = 0x192; // uint8
    constexpr uint32_t Job           = 0x194; // uint8 (verified: 0x7AA000, 0x2CDB60)
    constexpr uint32_t JobOverride   = 0x195; // uint8 (verified: 0x2CDB47 — overrides Job if 1..127!)
    constexpr uint32_t CommonName    = 0x197; // uint8
    constexpr uint32_t NativeHome    = 0x198; // uint8
    constexpr uint32_t NameAndActive = 0x1B2; // uint8 (0x80=custom name [0x7603BB], 0x01=active on island [0x7AA0D4])
    constexpr uint32_t LockFlags     = 0x1B3; // uint8 (0x10=custom appearance unlocked, 0x01=active, clear 0x04 [0x756123])
    constexpr uint32_t BreedFlags    = 0x1B5; // uint8 (clear 0x06 [0x7AA4A0])
    constexpr uint32_t InitFlags     = 0x1B6; // uint8 (0x40=hpInit [0x2CD93B], 0x01=equipInit [0x2CDDD3])
    constexpr uint32_t HiddenFlags   = 0x1B8; // uint8 (0x08=hidden [0x2CDE06], 0x50=preserve Place [0x7AA351, 0x2CDE3A])
    constexpr uint32_t Flags1B9      = 0x1B9; // uint8 (clear 0x08 [0x756119])
    constexpr uint32_t Place         = 0x1C9; // uint8 (verified: 0x7AA002, 0x7AA348)
    constexpr uint32_t HomePosX      = 0x224; // float[3] home/saved coordinates
    constexpr uint32_t HomePosY      = 0x228; // float
    constexpr uint32_t HomePosZ      = 0x22C; // float
} // namespace NpcOff

// Known verified offsets inside WorldBase (*(*(module + rva) + 0x60))
namespace WorldOff {
    constexpr uintptr_t BuilderSexFlag9C = 0x00009C; // uint8 (bit 0x02 SET = Male, CLEAR = Female; verified +0x27AE41)
    constexpr uintptr_t BuilderName      = 0x0000A5; // UTF-8 builder name (12-30 bytes)
    constexpr uintptr_t BuilderHairColor = 0x0954A0; // uint16 (universal DQB2 color.txt ID)
    constexpr uintptr_t BuilderEyeColor  = 0x0954A2; // uint16 (universal DQB2 color.txt ID)
    constexpr uintptr_t BuilderSkinColor = 0x0954A4; // uint16 (Builder range 896..919 -> NPC 134..157)
    constexpr uintptr_t PlayerPos        = 0x0954B0; // float[4] X,Y,Z,W
    constexpr uintptr_t PlayerYaw        = 0x0954C0; // float yaw (radians)
    constexpr uintptr_t BuilderMaxHp     = 0x0954C4; // uint16
    constexpr uintptr_t BuilderHp        = 0x0954C6; // uint16
    constexpr uintptr_t BuilderHungerRaw = 0x0954CA; // uint16 (10000 = 100%, verified from +0x2B42B0/+0x2CD000)
    constexpr uintptr_t BuilderExpRaw    = 0x0954CC; // uint16 EXP tracker
    constexpr uintptr_t BuilderLevelRaw  = 0x0954CE; // uint16 Builder Level
    constexpr uintptr_t BuilderStamina   = 0x0954D4; // float (100.0f)
    constexpr uintptr_t BuilderSexRaw    = 0x095525; // uint8 (0 = Male, 1/2 = Female)
    constexpr uintptr_t NpcArrayBase     = 0x0954A0; // Container base (entry + 0x190 = NpcRecord)
    constexpr uintptr_t NpcRecordBase    = 0x095630; // WorldBase + 0x0954A0 + 0x190 -> slot 0 = Builder, slot 1 = Malroth
    constexpr uintptr_t BluePrint0       = 0x167030; // 8 * 0x30008
    constexpr uintptr_t BuilderHeart     = 0x7E5744; // int32
    constexpr uintptr_t TimeOfDay        = 0x7E57C8; // float 0..1200
    constexpr uintptr_t Inventory        = 0xB88650; // 15 * 4
    constexpr uintptr_t Bag              = 0xB8DF74; // 420 * 4
    constexpr uintptr_t EquippedArmor    = 0xB8E634; // { uint16 itemId, uint16 qty=1 } verified from DressingSwap +0x34512F & CMNDAT!
} // namespace WorldOff

constexpr uint8_t kBuilderJobId = 250; // Synthetic job ID for Builder parent metadata & dialogue

// Verified DQB2 Placeable Wardrobe / Dressing Table Item IDs (from LINKDATA.BIN E=418 + E=91)
namespace WardrobeId {
    constexpr uint16_t ItemDressingTable = 1289; // "Dressing Table" — lets you alter hair/colors/body/outfit in-game!
    constexpr uint16_t ItemWardrobe      = 1303; // "Wardrobe"
}

// Verified DQB2 Coffin & Grave IDs (Inventory ItemIDs from CMNDAT info/item.txt; Placed FurnitureIDs from Cat 2047)
namespace BurialId {
    constexpr uint16_t ItemCoffin         = 2408; // Inventory/Bag: Coffin
    constexpr uint16_t ItemGravestone     = 1246; // Inventory/Bag: Gravestone
    constexpr uint16_t ItemWoodenMemorial = 1245; // Inventory/Bag: Wooden Memorial
    constexpr uint16_t ItemMetalMemorial  = 1243; // Inventory/Bag: Metal Memorial

    constexpr uint16_t FurnCoffin         = 1363; // Placed World Furniture: Coffin
    constexpr uint16_t FurnGravestone     = 46;   // Placed World Furniture: Gravestone
    constexpr uint16_t FurnGravestoneAlt  = 311;  // Placed World Furniture: Gravestone (variant)
    constexpr uint16_t FurnWoodenMemorial = 45;   // Placed World Furniture: Wooden Memorial
    constexpr uint16_t FurnMetalMemorial  = 43;   // Placed World Furniture: Metal Memorial
}

struct PlacedBurialSite {
    uint16_t    furnId = 0;
    float       x = 0.0f, y = 0.0f, z = 0.0f;
    int         rawX = 0, rawY = 0, rawZ = 0;
    const char* label = "Gravestone";
};

struct NpcSnapshot {
    uint32_t slot = 0;         // Native DQB2 engineSlot (1..1023 Story, 1024..1375 Generic)
    bool     isStory = false;
    std::string name;
    float    x = 0.0f, y = 0.0f, z = 0.0f;
    float    angle = 0.0f;
    uint16_t charType = 0;
    uint16_t hp = 0;
    uint8_t  island = 0;
    uint8_t  place = 0;
    uint8_t  sex = 0;          // 1 = Male, 2 = Female
    uint8_t  job = 0;
    uint8_t  style = 0;
    uint8_t  messageType = 0;
    uint8_t  voiceType = 0;
    uint8_t  nativeHome = 0;
    uint8_t  roomSize = 0;
    uint8_t  roomFancy = 0;
    uint8_t  roomAmbiance = 0; // 1=Cute, 2=Cool, 3=Natural, 4=Flamboyant, 5=Cheeky, 6=Normal
    uint16_t faceModel = 0;
    uint16_t hairModel = 0;
    uint16_t bodyModel = 0;
    uint16_t eyeColor = 0;
    uint16_t hairColor = 0;
    uint16_t skinColor = 0;
    uint16_t armor = 0;
    uint8_t  clothesFlags = 0;
    uint16_t parentASlot = 0;
    uint16_t parentBSlot = 0;
    uint16_t parentAType = 0;
    uint16_t parentBType = 0;
    bool     isAllocated = false;
    bool     activeOnIsland = false;
    bool     useCustomName = false;
    bool     appearanceUnlocked = false;
    bool     isHidden = false;
    bool     isStoryProxy = false; // Temporary live visual stand-in slot (>=1024) for an aged/replaced Story NPC

    bool IsValidResident() const {
        return slot > 0 && isAllocated && charType != 0 && island != 0 && !isHidden && !isStoryProxy;
    }
    // True ONLY for NPCs actually recruited & living in the settlement (bit 0x01 of NameAndActive).
    // Excludes unrecruited Story NPCs waiting out in the wilderness (e.g., Clayton/Britney/Saffron before meeting them!).
    bool IsRecruitedResident() const {
        return IsValidResident() && activeOnIsland;
    }
    DQB2_COMPANION_API bool IsHumanJob() const;
    DQB2_COMPANION_API std::string DisplayName() const;
};

struct GameSnapshot {
    std::string exeName;
    uintptr_t   moduleBase = 0;
    uintptr_t   worldPtrRva = 0;
    uintptr_t   worldPtr = 0;
    uintptr_t   worldBase = 0;
    void*       actorMgr = nullptr;
    void*       spawnerMgr = nullptr;
    void*       despawnMgr = nullptr;
    void*       furnMgr = nullptr;
    uintptr_t   npcRecordBase = 0;
    uint32_t    npcStride = kNpcStride;
    bool        npcTableFound = false;
    bool        liveSpawnerReady = false;
    bool        inGame = false;
    float       playerX = 0.0f, playerY = 0.0f, playerZ = 0.0f;
    float       timeOfDay = 0.0f;
    int32_t     builderHearts = 0;
    uint8_t     currentIsland = 1;

    // Live Player (Builder) profile & combat stats read directly from WorldBase RAM / PlayerActor*
    std::string builderName = "Builder";
    uint8_t     builderSexRaw = 0;      // Raw byte at WorldBase+0x095525 (0=Male, 1/2=Female)
    uint8_t     builderSex = 1;         // Normalized to NPC convention: 1 = Male, 2 = Female
    uint16_t    builderHairColor = 806;
    uint16_t    builderEyeColor  = 848;
    uint16_t    builderSkinColor = 136; // Normalized NPC-safe skin color ID
    uint16_t    builderSkinColorRaw = 912;
    uint16_t    builderHairModel = 0;   // Live 3D hair mesh on PlayerActor (+0xD8A)
    uint16_t    builderFaceModel = 0;   // Live 3D face mesh on PlayerActor (+0xD8C)
    uint16_t    builderBodyModel = 0;   // Live 3D body/outfit mesh on PlayerActor (+0xD8E)
    uint16_t    builderArmorItemId = 0; // Live equipped armor item ID at WorldBase + 0xB8E634
    float       playerYaw = 0.0f;
    uint16_t    playerHp = 0;
    uint16_t    playerMaxHp = 0;
    float       playerStamina = 100.0f;
    uint16_t    playerLevel = 1;
    uint32_t    playerExp = 0;
    bool        hasLivePlayerActor = false;
    int         liveMonsterCount = 0;
};

struct LiveMonsterInfo {
    uintptr_t actorPtr   = 0;
    uint16_t  monsterId  = 0;
    uint16_t  curHp      = 0;
    uint16_t  maxHp      = 0;
    uint16_t  atk        = 0;
    uint16_t  expReward  = 0;
    float     x = 0.0f, y = 0.0f, z = 0.0f;
    float     angle = 0.0f;
    uint8_t   state = 0;
    bool      stunned = false;
};

struct CombatDamageResult {
    uintptr_t actorPtr   = 0;
    uint16_t  monsterId  = 0;
    int       dealtDmg   = 0;
    uint16_t  hpAfter    = 0;
    uint16_t  expReward  = 0;
    bool      killed     = false;
    bool      isCrit     = false;
    float     x = 0.0f, y = 0.0f, z = 0.0f;
    uint32_t  tagColor   = 0;
    std::string tagText;
};

struct TrackedActorQuery {
    uint32_t engineSlot = 0;
    uint16_t charType = 0;
};

struct CompletedTransform {
    uint32_t oldSlot = 0;
    uint32_t newSlot = 0;
    uint16_t finalCharType = 0;
    bool     success = false;
};

struct CompletedSpawn {
    uint32_t slot = 0;
    uint16_t finalCharType = 0;
    bool     success = false;
};

struct CompletedBurial {
    uint32_t slot = 0;
    float    x = 0.0f, y = 0.0f, z = 0.0f;
};

struct Native3DEffectSpec {
    uint32_t effectId       = 0;        // Primary DQB2 3D effect ID (1..1999)
    uint32_t fallbackId     = 0;        // Optional fallback DQB2 3D effect ID if primary isn't loaded on this island
    uint32_t fallback2Id    = 0;        // Optional 2nd guaranteed-global fallback ID
    uint32_t soundId        = 0;        // Optional native DQB2 sound ID (played via PlaySound3D / PlaySoundSimple)
    float    x = 0.0f, y = 0.0f, z = 0.0f;
    float    vx = 0.0f, vy = 0.0f, vz = 0.0f; // Velocity (blocks/sec) for moving LP 3D projectiles/waves
    float    yaw            = 0.0f;     // Facing angle (radians)
    float    scale          = 1.0f;     // 3D scale multiplier (0.25..4.0)
    float    durationSec    = 1.2f;     // Auto-stop LP effect gracefully after durationSec (0 = natural one-shot)
    bool     followPlayer   = false;    // Attach LP effect to live Builder position
    float    followOffsetY  = 0.0f;     // Vertical offset when following Builder
    uint64_t tagId          = 0;        // Optional caller tag so SkillTreeMod can move/stop LP projectile cleanly
};

struct NativeEffectMeta {
    bool    loaded      = false; // [effMgr + 0x10F0 + id*8] != nullptr
    bool    valid       = false; // E=91505 meta[id*10 + 1] != 255
    bool    oneShot     = false; // (E=91505 meta[id*10 + 0] & 1) != 0 -> PlayEffectAtMat (1S) vs PlayEffect3DMatrix (LP)
    bool    blockDebris = false; // E=91505 meta[id*10 + 3] != 255 -> terrain/block-break smoke & rock puff
    uint8_t b0          = 0;
    uint8_t b1          = 255;
    uint8_t b3          = 255;
};

class MemoryBridge {
public:
    DQB2_COMPANION_API void Initialize(const std::wstring& modsDir = L"");
    DQB2_COMPANION_API void InstallEngineHooks(); // Call after MH_Initialize(), before MH_EnableHook(MH_ALL_HOOKS)
    DQB2_COMPANION_API void Update();

    const GameSnapshot& GetSnapshot() const { return m_snap; }
    const std::wstring& GetModsDir() const { return m_modsDir; }
    bool IsInGame() const { return m_snap.inGame; }
    bool HasNpcTable() const { return m_snap.npcTableFound && m_snap.npcRecordBase != 0; }
    bool IsLiveSpawnerReady() const { return m_snap.liveSpawnerReady; }

    DQB2_COMPANION_API bool ScanForNpcTable();

    // Live 3D Actor bridge (real-time walking coordinates + automatic live 3D spawning & live model swap!)
    DQB2_COMPANION_API void SetLivePositionWatchList(const std::vector<TrackedActorQuery>& queries);
    DQB2_COMPANION_API bool GetLiveActorPosition(uint16_t charType, uint32_t engineSlot, float& outX, float& outY, float& outZ) const;
    DQB2_COMPANION_API void SetConversationHoldNpc(uint32_t engineSlot, uint16_t charType);
    DQB2_COMPANION_API void ClearConversationHoldNpc();
    DQB2_COMPANION_API bool QueueLive3DSpawn(uint32_t engineSlot);
    DQB2_COMPANION_API bool QueueLive3DTransform(uint32_t engineSlot, uint16_t oldCharType, const NpcSnapshot& newNpc);
    DQB2_COMPANION_API bool QueueLive3DStorySwap(uint32_t storySlot, uint16_t storyCharType, const NpcSnapshot& newNpc,
                              uint16_t overrideModelParamIdx,
                              uint32_t retireOldHeirSlot = 0, uint16_t retireOldHeirCharType = 0,
                              bool stepAsideFromCorpse = false);
    // Spawns (or detaches) a dying Story Elder's real visible buriable Deceased Elder corpse right where they stood!
    DQB2_COMPANION_API bool SpawnBuriableStoryElderCorpse(uint32_t storySlot, uint16_t storyCharType, const NpcSnapshot& elderVisual,
                                       uint32_t& outCorpseSlot, uint16_t& outCorpseCharType,
                                       float& outX, float& outY, float& outZ);
    DQB2_COMPANION_API bool HasPendingTransform(uint32_t engineSlot) const;
    DQB2_COMPANION_API std::vector<CompletedTransform> ConsumeCompletedTransforms();
    DQB2_COMPANION_API std::vector<CompletedSpawn>     ConsumeCompletedSpawns();
    DQB2_COMPANION_API void ProcessPendingSpawnsOnPresentThread();

    // Picks a guaranteed-unique, non-colliding DQB2 human charType for live spawning/aging
    // stage: 0 = Child (native Size=0.60 types + dynamically 0.60-scaled generic human types via NpcParam!), 1 = Adult, 2 = Elder
    DQB2_COMPANION_API uint16_t PickUniqueHumanCharType(uint8_t stage, uint8_t sex, uint16_t preferredCharType, uint8_t island) const;
    DQB2_COMPANION_API bool     HasFreeChildCharType(uint8_t island) const;
    DQB2_COMPANION_API bool     IsUnlimitedChildScaleActive() const;

    // Live 3D Player (Builder) Appearance, Sex, Name & Recovery Bridge (SimThread-only, 100% SEH-protected!)
    struct BuilderAppearanceRequest {
        bool        changeName = false;
        std::string newName;
        bool        changeColors = false;
        uint16_t    hairColor = 806;    // 800..847 (800 = Elder Silver-White!)
        uint16_t    eyeColor  = 848;    // 848..895
        uint16_t    skinColor = 136;    // NPC 134..157 (auto-converted +762 -> Builder 896..919!)
        bool        changeSex = false;
        uint8_t     newSex    = 1;      // 1 = Male, 2 = Female
        bool        changeHairModel = false;
        uint16_t    newHairModel = 0;   // 3D hair mesh ID (M: 41/17/16/14/15, F: 42/39/20/23/21/18/19)
        bool        changeFaceModel = false;
        uint16_t    newFaceModel = 0;   // Unique 3D face mesh ID (M: 1/12/13/14/15, F: 2/16/17/18/19)
        bool        changeBodyModel = false;
        uint16_t    newBodyModel = 0;   // Clothed 3D body/outfit mesh ID from E=385 (NEVER 29/30 underwear!)
        uint16_t    newArmorItemId = 0; // Optional matching E=418 armor item ID synced into WorldBase+0xB8E634!
        bool        restoreFullHp = false;
    };
    DQB2_COMPANION_API void     QueueBuilderAppearanceUpdate(const BuilderAppearanceRequest& req);
    DQB2_COMPANION_API bool     IsBuilderLiveAppearanceReady() const;
    DQB2_COMPANION_API bool     IsNativeWardrobeOrMenuOpen() const;

    // Native DQB2 Deceased Elder Watcher (uses DQB2's own HP=0 KO, native Carry & native Coffin — ZERO teleport/key hijacking!)
    DQB2_COMPANION_API bool CollapseElderNaturally(uint32_t engineSlot, uint16_t charType, float x, float y, float z);
    DQB2_COMPANION_API bool RegisterEntombedCorpse(uint32_t engineSlot, uint16_t charType, float x, float y, float z);
    DQB2_COMPANION_API bool RetireCorpseSlot(uint32_t engineSlot, uint16_t charType, float x, float y, float z);
    DQB2_COMPANION_API bool IsCorpseRegistered(uint32_t engineSlot) const;
    DQB2_COMPANION_API bool IsSlotEntombed(uint32_t engineSlot) const;
    DQB2_COMPANION_API uint32_t GetCarriedCorpseSlot() const;
    DQB2_COMPANION_API std::vector<CompletedBurial> ConsumeLaidToRestCorpses();

    // Live Placed Coffin / Gravestone / Memorial Scanner ([WorldPtr + 0xC8] StageFurnitureMgr)
    DQB2_COMPANION_API std::vector<PlacedBurialSite> FindPlacedBurialSites() const;

    // Live Monster Scanner & Combat Action Bridge (for Skill Tree Mod — executed safely on SimThread!)
    DQB2_COMPANION_API void SetMonsterScanEnabled(bool enabled);
    DQB2_COMPANION_API std::vector<LiveMonsterInfo> GetLiveMonsters() const;
    DQB2_COMPANION_API void QueueMonsterDamage(uintptr_t actorPtr, int damage, float knockDirX, float knockDirZ,
                            float knockBlocks, float stunSeconds, bool isCrit,
                            uint32_t tagColor = 0, const std::string& tagText = "");
    DQB2_COMPANION_API void QueuePlayerHeal(int hpAmount, bool restoreFullStamina);
    DQB2_COMPANION_API void QueueHealNearbyAllies(float radius, bool reviveKnockedOut);
    DQB2_COMPANION_API void QueuePlayerSpeedNudge(float dx, float dz);
    DQB2_COMPANION_API std::vector<CombatDamageResult> ConsumeCombatResults();
    static DQB2_COMPANION_API const char* GetMonsterName(uint16_t monsterId);

    // Native DQB2 3D Effect & Sound Engine Bridge (SimThread-only, 100% SEH-protected!)
    DQB2_COMPANION_API uint64_t QueueSpawnNative3DEffect(const Native3DEffectSpec& spec);
    DQB2_COMPANION_API void     QueueUpdateNative3DEffectPos(uint64_t tagId, float x, float y, float z, float yaw);
    DQB2_COMPANION_API void     QueueStopNative3DEffect(uint64_t tagId, bool immediate = false);
    DQB2_COMPANION_API void     QueuePlayNativeSound(uint32_t soundId);
    DQB2_COMPANION_API bool     IsNative3DEffectEngineReady() const;
    DQB2_COMPANION_API bool     GetLastNativeEffectStatus(uint32_t& outReqId, uint32_t& outUsedId, uint32_t& outHandle,
                                       bool* outIsOneShot = nullptr) const;
    DQB2_COMPANION_API bool     QueryNativeEffectMeta(uint32_t effectId, NativeEffectMeta& out) const;
    DQB2_COMPANION_API float    GetNativeEffectBaseScale() const;
    DQB2_COMPANION_API std::vector<uint32_t> GetLoadedNativeEffectIds(bool nonBlockOnly = true) const;

    // Safe NpcRecord read/write (0x270 bytes at worldBase + 0x095630 + engineSlot * 0x270)
    DQB2_COMPANION_API uintptr_t GetNpcRecordAddress(uint32_t engineSlot) const;
    DQB2_COMPANION_API bool ReadNpc(uint32_t engineSlot, NpcSnapshot& out) const;
    DQB2_COMPANION_API bool ReadRawNpc(uint32_t engineSlot, uint8_t* outBuf, size_t len) const;
    DQB2_COMPANION_API bool WriteRawNpc(uint32_t engineSlot, const uint8_t* buf, size_t len) const;
    DQB2_COMPANION_API bool WriteNpcFields(const NpcSnapshot& npc, bool isNewborn = false) const;
    DQB2_COMPANION_API bool WriteStoryNpcAppearance(const NpcSnapshot& npc, uint16_t overrideModelParamIdx) const;
    DQB2_COMPANION_API bool RetireNpcSlot(uint32_t engineSlot) const;
    DQB2_COMPANION_API bool ClearNpcSlot(uint32_t engineSlot) const;

    DQB2_COMPANION_API std::vector<NpcSnapshot> ReadActiveResidents(uint8_t islandFilter = 0) const;
    DQB2_COMPANION_API int CountResidentsOnIsland(uint8_t island) const;
    DQB2_COMPANION_API int FindEmptyGenericSlot() const;
    DQB2_COMPANION_API int FindTemplateHumanSlot(uint8_t preferIsland = 0) const;

    DQB2_COMPANION_API bool SetTimeOfDay(float value) const;
    DQB2_COMPANION_API bool SetBuilderHearts(int32_t value) const;
    DQB2_COMPANION_API bool AddBuilderHearts(int32_t delta) const;

    // Live Inventory (15 hotbar slots) & Bag (420 slots) bridge for real item quests & rewards!
    DQB2_COMPANION_API int  CountItemOwned(uint16_t itemId) const;
    DQB2_COMPANION_API int  CountAnyItemsOwned(const std::vector<uint16_t>& itemIds) const;
    DQB2_COMPANION_API bool ConsumeItem(uint16_t itemId, int quantity) const;
    DQB2_COMPANION_API bool ConsumeAnyItems(const std::vector<uint16_t>& itemIds, int quantity) const;
    DQB2_COMPANION_API bool GiveItemReward(uint16_t itemId, uint16_t quantity) const;

    static DQB2_COMPANION_API const char* GetIslandName(uint8_t island);
    static DQB2_COMPANION_API const char* GetPlaceName(uint8_t place);
    static DQB2_COMPANION_API const char* GetJobName(uint8_t job);
    static DQB2_COMPANION_API const char* GetAmbianceName(uint8_t ambiance);
    static DQB2_COMPANION_API const char* GetStoryCharName(uint16_t charType);

private:
    uintptr_t ScanWorldPtrRvaInText() const;
    bool VerifyNpcTableAt(uintptr_t recordBase) const;

    std::wstring m_modsDir;
    GameSnapshot m_snap;
    bool         m_hooksInstalled = false;
};

} // namespace DQB2Mem
