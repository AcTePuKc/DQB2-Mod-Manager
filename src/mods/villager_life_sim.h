#pragma once
#include "../revision_state_interface.h"

#include "../mod_manager.h"
#include "villager_dialogue.h"
#include "villager_relationships.h"
#include <cstdint>
#include <map>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <vector>

enum class LifeStage : int {
    Child    = 0,
    Adult    = 1,
    Elder    = 2,
    Deceased = 3, // Passed away of old age; 3D body lies on the ground awaiting burial
    Passed   = 4  // Laid to rest in a Coffin/Grave (permanent Memorial record)
};

struct NpcRelationRecord {
    uint32_t    otherSlot = 0;
    std::string otherName;
    int         score = 0;       // -100..+100
    std::string reason;          // Why they like, love, or dislike each other
    int         lastDay = 0;
};

struct NpcMemoryRecord {
    int         day = 1;
    std::string otherName;
    int         sentiment = 0;   // +1 positive, 0 neutral, -1 negative
    std::string text;
};

struct VillagerRecord {
    uint32_t    slot = 0;
    uint16_t    charType = 0;
    bool        isStory = false;
    std::string name;
    uint8_t     sex = 1;       // 1 = Male, 2 = Female
    uint8_t     island = 1;
    uint8_t     place = 1;
    uint8_t     job = 2;
    LifeStage   stage = LifeStage::Adult;
    int         ageDays = 10;
    float       stageElapsedSeconds = 0.0f; // Real-time seconds in current stage (for 20s fast aging!)
    int         generation = 1;

    // Random personality & dialogue memory
    LifeSimDialogue::Personality personality = LifeSimDialogue::Personality::Curious;
    std::vector<uint32_t>        recentDialogueHashes;

    // Appearance genetics & adult/elder destiny (stored so aging preserves hair/skin/eye heritage)
    uint16_t    baseHairColor = 806;
    uint16_t    skinColor = 136;
    uint16_t    eyeColor = 848;
    uint16_t    liveBody = 0;         // Live RAM bodyModel (synced for exact 3D outfit recognition!)
    uint16_t    liveHair = 0;         // Live RAM hairModel (synced for exact 3D hairstyle/headwear recognition!)
    uint16_t    liveFace = 0;         // Live RAM faceModel (synced for bearded/glasses/elder face recognition!)
    uint16_t    liveArmor = 0;        // Live RAM equipped armor/clothes ID (Dressing Table!)
    bool        hasCustomDressingLook = false; // True when a Story NPC was customized at a Dressing Table!
    uint16_t    adultCharType = 462;
    uint16_t    adultBody = 75;
    uint16_t    adultFace = 14;
    uint16_t    adultHair = 16;
    uint8_t     adultJob = 2;
    uint8_t     adultVoice = 77;
    uint16_t    elderCharType = 67;
    uint16_t    elderBody = 115;
    uint16_t    elderFace = 24;
    uint16_t    elderHair = 32;
    uint8_t     elderJob = 56;
    uint8_t     elderVoice = 88;

    // Class, Nobility / Royal Title & Custom Calling (optional backwards-compatible fields)
    int         socialClass = -1;     // -1 = auto-infer from job/story charType; else LifeSimDialogue::SocialClass
    std::string nobleTitle;           // e.g., "Duke", "Duchess", "King", "Sir", "Lady"
    std::string callingTitle;         // e.g., "Baker", "Royal Chef", "Court Bard", "Botanist"
    std::string estateName;           // e.g., "Furrowfield", "Green Gardens"
    std::string classHeritage;        // e.g., "Noble scion with Baker roots"
    bool        titleGrantedByBuilder = false;

    // Default Story NPC aging & seamless in-place succession metadata
    bool        isStoryReplaced = false; // True once a child heir or newcomer replaced this Story slot's appearance/name
    bool        isStoryNewcomer = false; // True specifically when a random Adult newcomer moved in from afar
    std::string storyRoleLegacy;         // Original departed Story NPC's name (e.g. "Rosie", "Bonanzo")
    std::string newcomerOrigin;          // Where the newcomer moved from (e.g. "a sunlit coastal village across the sea")

    // Family & Relationships (-1 = none)
    int         partnerSlot = -1;
    int         partneredDay = -1; // In-game day this NPC became partners with partnerSlot
    int         firstMetDay = 1;   // In-game day this villager was first tracked (prevents instant Day-1 romance!)
    int         parentASlot = -1;
    int         parentBSlot = -1;
    std::string parentAName;
    std::string parentBName;
    uint8_t     parentASex = 0;       // 1 = Male, 2 = Female, 0 = auto-infer from live/story records
    uint8_t     parentBSex = 0;
    uint8_t     parentAJob = 2;
    uint8_t     parentBJob = 2;
    uint16_t    parentACharType = 0;  // Preserved for Monster-parent & Story heritage detection
    uint16_t    parentBCharType = 0;
    int         dominantParent = 0;   // 0 = balanced/shared, 1 = takes more after Parent A, 2 = takes more after Parent B
    std::string callingSummary;       // Human-readable profession inheritance note (e.g., "Takes more after Perry (Farmer)")
    std::string monsterHeritage;      // Empty for pure human lineage; e.g., "Half-Magus", "Magus-Touched Lineage"
    std::vector<std::string> childrenNames;
    int         childrenCount = 0;
    int         desiredMaxChildren = 0; // Individual NPC family goal: 3, 4, or 5 children (rolled from personality!)
    int         lastChildDay = -999;
    int         birthDay = 0;
    int         passedDay = -1;
    int         elderLifespanDays = 0; // Rolled randomly in [elderMinDays, elderMaxDays] (default 6..30 days)
    bool        isAlive = true;
    std::string traitHeritage; // Human-readable summary of inherited traits (e.g., "Cosette's hair, Perry's eyes")

    // Corpse coordinates & carry state while LifeStage::Deceased
    float       corpseX = 0.0f, corpseY = 0.0f, corpseZ = 0.0f;
    float       corpseAngle = 0.0f;
    bool        isCarried = false;

    // v2.6.0 Player <-> NPC Hearts, Marriage, Hidden->Discovered Gifts, NPC Relations & Storyline Memories
    int         playerAffinity = 0;          // -100..+100 (10 pts = 1 Heart; 80+ = 8 Hearts Sweetheart / Marriage eligible!)
    bool        isMarriedToBuilder = false;
    int         marriedToBuilderDay = -1;
    int         lastMarriageChildDay = -999; // 6-day childbirth cadence while married!
    int         lastPlayerChatDay = -999;
    int         playerChatsToday = 0;
    int         lastPlayerGiftDay = -999;
    int         playerGiftsToday = 0;
    int         lastChoiceScenarioId = 0;
    bool        giftProfileReady = false;
    std::vector<uint16_t> lovedGifts;        // 3 Loved DQB2 item IDs
    std::vector<uint16_t> likedGifts;        // 3 Liked DQB2 item IDs
    std::vector<uint16_t> dislikedGifts;     // 3 Disliked DQB2 item IDs
    std::vector<uint16_t> discoveredGifts;   // Item IDs revealed through gifting or [T] chat hints
    std::vector<NpcRelationRecord> npcRelations;
    std::vector<NpcMemoryRecord>   memories;

    // v3.4.0 Daily Mood system (changes naturally each new in-game day!)
    LifeSimDialogue::DailyMood     dailyMood = LifeSimDialogue::DailyMood::Sunny;
    int                            moodDay = -1;
    std::string                    moodReason;
};

struct BuriedGraveRecord {
    uint32_t    slot = 0;
    uint16_t    charType = 0;
    std::string name;
    uint8_t     sex = 1;
    int         generation = 2;
    uint8_t     job = 56;
    LifeSimDialogue::Personality personality = LifeSimDialogue::Personality::Gentle;
    std::string parentAName;
    std::string parentBName;
    std::string traitHeritage;
    uint8_t     island = 1;
    float       x = 0.0f, y = 0.0f, z = 0.0f;
    std::string siteLabel = "Coffin";
    int         birthDay = 1;
    int         passedDay = 1;
    int         lastPaidRespectsDay = -999;
    bool        entombedInLiveSlot = true; // True for native [E] Coffin burials (NpcRecord stays in save); false for [B] retired Gravestone burials
};

struct GraveInspectionBox {
    bool        active = false;
    std::string name;
    std::string siteLabel;
    std::string summaryLine;
    std::string parentsLine;
    std::string epitaphLine;
    std::string respectsNote;
    float       graveX = 0.0f, graveY = 0.0f, graveZ = 0.0f;
    float       elapsedSec = 0.0f;
    float       remainingSec = 0.0f;
};

struct ChronicleEntry {
    int         day = 0;
    std::string text;
};

struct ProximityPairStatus {
    uint32_t    maleSlot = 0;
    uint32_t    femaleSlot = 0;
    std::string maleName;
    std::string femaleName;
    float       distanceBlocks = 999.0f;
    float       secondsTogether = 0.0f;
    float       targetSeconds = 30.0f;
    float       cooldownRemaining = 0.0f;
};

struct ActiveDialogueBox {
    bool        active = false;
    uint32_t    speakerSlot = 0;
    int         speakerStage = 0;
    std::string speakerName;
    std::string stageBadge;
    std::string personalityBadge;
    std::string familySubtitle;
    std::string text;
    std::string accentLine1;
    std::string accentLine2;
    bool        accent1Pink = false;
    bool        accent2Green = false;
    bool        hasChoice = false;
    bool        isNpcProposal = false;
    int         choiceScenarioId = 0;
    std::string choiceALabel;
    std::string choiceBLabel;
    float       elapsedSec = 0.0f;
    float       remainingSec = 0.0f;
    bool        playerVeryClose = false;
};

struct BuilderFamilyPrompt {
    bool        active = false;
    bool        isMarriageProposal = true;
    uint32_t    targetSlot = 0;
    uint16_t    targetCharType = 0;
    uint8_t     targetJob = 2;
    std::string targetName;
    std::string targetJobName;
    uint8_t     targetSex = 1;
    float       elapsedSec = 0.0f;
    float       remainingSec = 0.0f;
};

struct BuilderProfile {
    LifeStage   stage = LifeStage::Adult; // Adult -> Elder -> Passing / Succession (never Child!)
    int         ageDays = 15;
    float       stageElapsedSeconds = 0.0f;
    int         elderLifespanDays = 0;
    int         generation = 1;
    int         birthDay = 1;
    uint16_t    youthHairColor = 0; // Saved pre-Elder hair color (800..847)
    uint16_t    eyeColor = 848;
    uint16_t    skinColor = 136;    // Normalized NPC range 134..157
    uint8_t     sex = 1;            // 1 = Male, 2 = Female
    uint16_t    hairModel = 0;      // Custom 3D hair mesh (0 = vanilla default)
    uint16_t    faceModel = 0;      // Custom 3D face mesh (1/2 = native animated Builder eyes; 12..19 = opt-in NPC style)
    uint16_t    bodyModel = 0;      // Custom clothed 3D outfit mesh (0 = vanilla default)
    bool        customNpcFaceOptIn = false; // True ONLY when the player explicitly picked an NPC face (12..19) in Wardrobe!
    LifeSimDialogue::Personality personality = LifeSimDialogue::Personality::Curious;
    LifeSimDialogue::DailyMood   dailyMood   = LifeSimDialogue::DailyMood::Sunny;
    int         moodDay = 0;
    std::string moodReason;
    LifeSimDialogue::SocialClass socialClass = LifeSimDialogue::SocialClass::Commoner;
    std::string nobleTitle;
    std::string callingTitle = "Master Builder";
    std::string estateName;
    uint8_t     professionJobId = 250; // 250 = Master Builder, or any DQB2 job ID
    int         parentASlot = -1;      // Negative (-ancestorId) for past Builders, positive for NPC slots
    int         parentBSlot = -1;
    std::string parentAName;
    std::string parentBName;
    uint8_t     parentASex = 0;
    uint8_t     parentBSex = 0;
    std::string traitHeritage;
    std::string bio;
};

struct BuilderAncestorRecord {
    int         ancestorId = 1000; // Always >= 1000 so negative slot (-1000, -1001...) NEVER collides with -1 ("no parent")!
    std::string name;
    uint8_t     sex = 1;
    int         generation = 1;
    int         birthDay = 1;
    int         passedDay = 1;
    uint16_t    baseHairColor = 806;
    uint16_t    skinColor = 136;
    uint16_t    eyeColor = 848;
    int         portraitStyle = 0;
    uint16_t    hairModel = 0;
    uint16_t    faceModel = 0;
    uint16_t    bodyModel = 0;
    LifeSimDialogue::Personality personality = LifeSimDialogue::Personality::Curious;
    LifeSimDialogue::SocialClass socialClass = LifeSimDialogue::SocialClass::Commoner;
    std::string nobleTitle;
    std::string callingTitle = "Master Builder";
    std::string estateName;
    std::string spouseName;
    std::vector<std::string> childrenNames;
    int         parentASlot = -1;
    int         parentBSlot = -1;
    std::string parentAName;
    std::string parentBName;
};

struct SuccessionChildOption {
    bool        isAutoTestChild = false; // True when auto-created on collapse for testing!
    uint32_t    existingNpcSlot = 0;     // >0 if already a live villager slot in m_villagers
    std::string name;
    uint8_t     sex = 1;
    LifeStage   currentStage = LifeStage::Child;
    int         generation = 2;
    uint16_t    hairColor = 806;
    uint16_t    eyeColor  = 848;
    uint16_t    skinColor = 136;
    int         portraitStyle = 0;
    uint16_t    hairModel = 0;
    uint16_t    bodyModel = 0;
    uint16_t    faceModel = 0;
    uint8_t     job = 250;
    LifeSimDialogue::Personality personality = LifeSimDialogue::Personality::Curious;
    LifeSimDialogue::SocialClass socialClass = LifeSimDialogue::SocialClass::Commoner;
    std::string nobleTitle;
    std::string callingTitle = "Master Builder";
    std::string estateName;
    int         otherParentSlot = -1;
    std::string otherParentName;
    uint8_t     otherParentSex = 1;
    std::string traitHeritage;
};

struct SuccessionNewPersonDraft {
    std::string name;
    uint8_t     sex = 1;
    uint16_t    hairColor = 806;
    uint16_t    eyeColor  = 848;
    uint16_t    skinColor = 136;
    int         portraitStyle = 0;
    uint16_t    hairModel = 0;
    uint16_t    faceModel = 0;
    uint16_t    bodyModel = 0;
    LifeSimDialogue::Personality personality = LifeSimDialogue::Personality::Curious;
    std::string callingTitle = "Wandering Builder";
    uint8_t     professionJobId = 250;
};

class ILifeSimInteractions {
public:
    struct VillagerLifeContext {
        bool                         found = false;
        LifeStage                    stage = LifeStage::Adult;
        int                          generation = 1;
        LifeSimDialogue::Personality personality = LifeSimDialogue::Personality::Curious;
        int                          partnerSlot = -1;
        std::string                  partnerName;
        int                          parentASlot = -1;
        int                          parentBSlot = -1;
        std::string                  parentAName;
        std::string                  parentBName;
        uint8_t                      parentASex = 0;
        uint8_t                      parentBSex = 0;
        uint8_t                      parentAJob = 2;
        uint8_t                      parentBJob = 2;
        bool                         hasMonsterParent = false;
        std::string                  monsterHeritage;
        bool                         isBuildersChild = false;
        LifeSimDialogue::SocialClass socialClass = LifeSimDialogue::SocialClass::Commoner;
        std::string                  nobleTitle;
        std::string                  callingTitle;
        std::string                  estateName;
        LifeSimDialogue::StoryAct    storyAct = LifeSimDialogue::StoryAct::Furrowfield;
    };
    struct NearbyActionInfo {
        uint32_t    chatSlot = 0;
        std::string chatName;
        uint32_t    giftSlot = 0;
        std::string giftName;
        uint32_t    familySlot = 0;
        std::string familyName;
        std::string familyActionLabel;
        uint32_t    titleSlot = 0;
        std::string titleName;
        int         graveIndex = -1;
        std::string graveName;
        std::string graveSiteLabel;
        uint32_t    burySlot = 0;
        std::string buryName;
        std::string burySiteLabel;
        bool        burySiteOccupiedHint = false;
        std::string buryOccupiedByName;
    };
    virtual bool IsEnabled() const=0;
    virtual VillagerLifeContext GetVillagerLifeContext(uint32_t slot) const=0;
    virtual bool IsBestowModalOpen() const=0;
    virtual void CloseBestowModal()=0;
    virtual void RenderBestowTitleModal(DQB2Mem::MemoryBridge&)=0;
    virtual bool IsGiftModalOpen() const=0;
    virtual void CloseGiftModal()=0;
    virtual void RenderGiftModal(DQB2Mem::MemoryBridge&)=0;
    virtual bool IsSuccessionModalOpen() const=0;
    virtual void RenderSuccessionModal(DQB2Mem::MemoryBridge&)=0;
    virtual bool HasWorldPopupOpen() const=0;
    virtual void DismissWorldPopups()=0;
    virtual bool HasActivePopup() const=0;
    virtual void DismissPopups()=0;
    virtual bool GetActiveInteractionNpc(uint32_t&,uint16_t&) const=0;
    virtual const NearbyActionInfo& GetNearbyActionInfo() const=0;
};
inline ILifeSimInteractions* LifeSimInterface(IDQB2Mod* mod){
    return mod?static_cast<ILifeSimInteractions*>(mod->QueryInterface("lifesim.interactions.v1")):nullptr;
}

class VillagerLifeSimMod : public IDQB2Mod, public ILifeSimInteractions, public IRevisionState {
public:
    bool IsEnabled() const override {return IDQB2Mod::IsEnabled();}
    void* QueryInterface(const char* key) override {
        if(!key)return nullptr;
        if(std::string_view(key)=="save.revision-state.v1")return static_cast<IRevisionState*>(this);
        return std::string_view(key)=="lifesim.interactions.v1"&&m_revisionState.CanRun()?static_cast<ILifeSimInteractions*>(this):nullptr;
    }
    bool SelectRevisionMode() override {return !IsEnabled()&&m_revisionState.Select();}
    bool PrepareRevision(const nlohmann::json* snapshot) override;
    bool CaptureRevision(nlohmann::json& snapshot) const override;
    std::string GetId() const override { return "villager_life_sim"; }
    std::string GetName() const override { return "Villager Life Sim (Aging & Families)"; }
    std::string GetAuthor() const override { return "DQB2 Mod Loader"; }
    std::string GetVersion() const override { return "3.5.2"; }
    std::string GetDescription() const override {
        return "Full villager life sim: default Story NPC aging & child/newcomer succession, unlimited 0.60-scale children, configurable island cap (60-90), hearts, [T] dialogue choices, gifts [U], marriage & 6-day childbirth, memories, titles [K], genetics & family trees!";
    }
    bool DefaultEnabled() const override { return true; }

    void OnInit(const std::wstring& modsDir) override;
    void OnEnable() override;
    void OnDisable() override;
    void OnTick(float dt, DQB2Mem::MemoryBridge& mem) override;
    void OnRenderTab(DQB2Mem::MemoryBridge& mem) override;
    void OnRenderHud(DQB2Mem::MemoryBridge& mem) override;
    void LoadConfig(const nlohmann::json& j) override;
    nlohmann::json SaveConfig() const override;

    // Read-only Life Sim context for sibling mods (e.g., VillagerQuestsMod correlating quests with personality/family!)

    VillagerLifeContext GetVillagerLifeContext(uint32_t slot) const;
    LifeSimDialogue::StoryAct GetCurrentStoryAct() const { return m_currentStoryAct; }

    // Interactive [K] Bestow Title & Profession Modal + [U] Give Gift Modal
    bool IsBestowModalOpen() const { return m_bestowModalOpen; }
    void CloseBestowModal() { m_bestowModalOpen = false; }
    void OpenBestowModal(uint32_t slot, DQB2Mem::MemoryBridge& mem);
    void RenderBestowTitleModal(DQB2Mem::MemoryBridge& mem);

    bool IsGiftModalOpen() const { return m_giftModalOpen; }
    void CloseGiftModal() { m_giftModalOpen = false; }
    void OpenGiftModal(uint32_t slot, DQB2Mem::MemoryBridge& mem);
    void RenderGiftModal(DQB2Mem::MemoryBridge& mem);

    // Interactive Player Dynasty Succession Modal (Become Your Child / Become a New Person!)
    bool IsSuccessionModalOpen() const { return m_successionModalOpen; }
    void RenderSuccessionModal(DQB2Mem::MemoryBridge& mem);

    // Popup coordination & unified nearby-NPC key hint bridge
    bool HasWorldPopupOpen() const { return m_dialogueBox.active || m_familyPrompt.active || m_graveBox.active; }
    void DismissWorldPopups() { m_dialogueBox.active = false; m_familyPrompt.active = false; m_graveBox.active = false; }
    bool HasActivePopup() const { return HasWorldPopupOpen() || m_bestowModalOpen || m_giftModalOpen || m_successionModalOpen; }
    void DismissPopups() { DismissWorldPopups(); m_bestowModalOpen = false; m_giftModalOpen = false; }
    bool GetActiveInteractionNpc(uint32_t& outSlot, uint16_t& outCharType) const;

    const NearbyActionInfo& GetNearbyActionInfo() const { return m_nearbyInfo; }

private:
    enum class DialogueEvent { Ambient, Birth, GrewUp, BecameElder, TitleBestowed };

    void SyncFromGameMemory(DQB2Mem::MemoryBridge& mem);
    bool ReconcileLineageAndRelations(DQB2Mem::MemoryBridge& mem);
    void ApplyCompletedSpawns(DQB2Mem::MemoryBridge& mem);
    void ApplyCompletedTransforms(DQB2Mem::MemoryBridge& mem);
    void ProcessProximityBirths(float dt, DQB2Mem::MemoryBridge& mem);
    void ProcessFastRealTimeAging(float dt, DQB2Mem::MemoryBridge& mem);
    void SyncBuilderProfileFromRam(const DQB2Mem::MemoryBridge& mem);
    void UpdatePlayerAgingAndCollapse(float dt, DQB2Mem::MemoryBridge& mem);
    void TriggerPlayerElderTransition(DQB2Mem::MemoryBridge& mem);
    void TriggerPlayerCollapse(DQB2Mem::MemoryBridge& mem);
    void OpenPlayerSuccessionModal(DQB2Mem::MemoryBridge& mem);
    SuccessionChildOption BuildAutoTestChildForPlayer(const DQB2Mem::MemoryBridge& mem);
    void RollRandomNewPersonDraft();
    int  ArchiveDepartingBuilder(const DQB2Mem::MemoryBridge& mem, const std::string& extraChildName);
    void ApplySuccessionAsChild(DQB2Mem::MemoryBridge& mem, const SuccessionChildOption& opt);
    void ApplySuccessionAsNewPerson(DQB2Mem::MemoryBridge& mem);
    void RestorePlayerToYouth(DQB2Mem::MemoryBridge& mem);
    void RenderMyProfileTab(DQB2Mem::MemoryBridge& mem);
    void RenderPlayerAgingHudAndCollapse(const DQB2Mem::MemoryBridge& mem);
    void UpdateDialogueSystem(float dt, DQB2Mem::MemoryBridge& mem);
    void UpdateBurialAndGraveSystem(float dt, DQB2Mem::MemoryBridge& mem);
    void EnsureBurialSupplies(DQB2Mem::MemoryBridge& mem);
    void RenderDialogueBox(const DQB2Mem::MemoryBridge& mem);
    void RenderBuilderFamilyPrompt(const DQB2Mem::MemoryBridge& mem);
    void RenderGraveInspectionBox(const DQB2Mem::MemoryBridge& mem);
    void RenderFamilyTreeTab(DQB2Mem::MemoryBridge& mem);
    void TriggerVillagerDialogue(VillagerRecord& v, DQB2Mem::MemoryBridge& mem, DialogueEvent ev, float durationSec = 45.0f);
    LifeSimRelations::NpcDialogueProfile BuildRelationProfile(const VillagerRecord& v, const DQB2Mem::MemoryBridge& mem) const;

    bool PassAwayIntoCorpse(DQB2Mem::MemoryBridge& mem, VillagerRecord& v);
    bool FinalizeBuriedMemorial(DQB2Mem::MemoryBridge& mem, uint32_t slot, float gx, float gy, float gz, const std::string& siteLabel, bool alsoRetireActor);
    void OpenGraveInspection(int graveIndex, DQB2Mem::MemoryBridge& mem);

    uint8_t GetEffectiveBuilderSex(const DQB2Mem::MemoryBridge& mem) const;
    bool    IsEligibleBuilderPartner(const VillagerRecord& v, uint8_t builderSex, uint8_t curIsland) const;
    bool    IsEligibleBuilderRomance(const VillagerRecord& v, uint8_t builderSex, uint8_t curIsland, bool checkIsland = true) const;
    int     GetBuilderChildCooldownDaysLeft() const;
    int     GetNpcChildCooldownDaysLeft(const VillagerRecord& v) const;
    int     CountTotalBuilderChildren() const;
    int     CountNpcTotalChildren(const VillagerRecord& v) const;
    int     GetDaysUntilMarriedChild(const VillagerRecord& spouse) const;
    bool    SpawnChildWithBuilder(
        DQB2Mem::MemoryBridge& mem,
        VillagerRecord& npcParent,
        const std::string& customName = "",
        bool skipCooldownCheck = false);

    // Relationships, Gifts, Interactive Choices, Marriage & NPC-to-NPC Memories
    void    EnsureGiftProfile(VillagerRecord& v);
    void    EnsureDesiredMaxChildren(VillagerRecord& v);
    void    EnsureDailyMood(VillagerRecord& v, bool forceRoll = false);
    int     GetNpcEffectiveMaxChildren(const VillagerRecord& v) const;
    void    RevealGiftPreference(VillagerRecord& v, uint16_t itemId);
    void    AddNpcMemory(VillagerRecord& v, const std::string& otherName, int sentiment, const std::string& text);
    void    AdjustPlayerAffinity(VillagerRecord& v, int delta);
    void    AdjustNpcPairRelation(VillagerRecord& a, VillagerRecord& b, int delta,
                                  const std::string& reasonA, const std::string& reasonB,
                                  const std::string& memA, const std::string& memB);
    bool    MarryNpcToBuilder(DQB2Mem::MemoryBridge& mem, VillagerRecord& v, bool npcProposed);
    void    DivorceBuilderSpouse(DQB2Mem::MemoryBridge& mem, VillagerRecord& v);
    bool    GiveGiftToNpc(DQB2Mem::MemoryBridge& mem, VillagerRecord& v, uint16_t itemId);
    void    ProcessMarriedChildbirth(DQB2Mem::MemoryBridge& mem);
    void    ProcessNpcSocialProximity(float dt, DQB2Mem::MemoryBridge& mem);
    void    SeedInitialNpcRelationships(DQB2Mem::MemoryBridge& mem);
    bool    IsTutorialBeachRomancePaused(uint8_t island) const;
    void    BreakUpNpcCouple(uint32_t slotA);
    void    ResetSingleNpcRelationships(uint32_t slot);
    bool    DeleteModNpc(DQB2Mem::MemoryBridge& mem, uint32_t slot);
    void    ResetAllRelationshipsAndMarriages();
    void    DeleteAllModNpcsAndFullReset(DQB2Mem::MemoryBridge& mem);
    void    StartInteractiveChatChoice(VillagerRecord& v, DQB2Mem::MemoryBridge& mem, bool isNpcProposal);
    void    ResolveInteractiveChatChoice(bool choseA, DQB2Mem::MemoryBridge& mem);

    void AdvanceOneDay(DQB2Mem::MemoryBridge& mem);
    void ProcessAging(DQB2Mem::MemoryBridge& mem);
    int  RollElderLifespanDays();
    void ProcessRelationships(DQB2Mem::MemoryBridge& mem);
    void ProcessBirths(DQB2Mem::MemoryBridge& mem);

    bool BuildStageSnapshot(DQB2Mem::MemoryBridge& mem, VillagerRecord& v, DQB2Mem::NpcSnapshot& outNpc);
    bool TransformVillagerStageLive(DQB2Mem::MemoryBridge& mem, VillagerRecord& v, LifeStage newStage);
    bool IsStoryAgingEligible(const VillagerRecord& v) const;
    bool SucceedStoryNpcOnPassing(DQB2Mem::MemoryBridge& mem, VillagerRecord& v);
    bool SpawnChildForCouple(
        DQB2Mem::MemoryBridge& mem,
        VillagerRecord& parentA,
        VillagerRecord& parentB,
        const std::string& customName = "",
        bool useMidpointCoords = true);
    void RecordChronicle(const std::string& msg, bool showToast = true, const std::string& toastTitle = "Village Life");

    // Snapshot codec only. Restore is for a fresh, isolated instance;
    // malformed data may throw and the instance must be discarded.
    // The legacy file wrappers remain unchanged until lifecycle integration.
    nlohmann::json CaptureStateSnapshot() const;
    void RestoreStateSnapshot(const nlohmann::json& root);
    void SaveStateFile();
    void LoadStateFile();

    void AssignAdultAndElderDestiny(
        VillagerRecord& rec,
        uint8_t parentAJob, uint16_t parentACharType, const std::string& parentAName,
        uint8_t parentBJob, uint16_t parentBCharType, const std::string& parentBName);
    uint8_t ResolveParentSex(int parentSlot, const std::string& parentName, uint8_t storedSex, uint8_t builderSex) const;
    uint16_t ResolveParentCharType(int parentSlot, const std::string& parentName, uint16_t storedCharType) const;
    std::string GenerateChildName(uint8_t sex);
    uint16_t PickRandomAdultFace(uint8_t sex);
    uint16_t PickRandomAdultHair(uint8_t sex);
    uint16_t PickHairForJobAndBody(uint8_t sex, uint8_t job, uint16_t bodyModel);
    bool     AreDirectlyRelated(const VillagerRecord& a, const VillagerRecord& b) const;
    static const char* StageName(LifeStage s);

    RevisionStateGate m_revisionState;
    std::wstring m_statePath;
    std::mt19937 m_rng{ 0xD0B211FE };
    int          m_lastBuilderHairSource = 0; // Anti-streak genetics balance (0=none, 1=Builder, 2=NPC, 3=Blended)

    // Simulation state
    int   m_currentDay = 1;
    int   m_builderLastChildDay = -999; // Persisted so Builder's 3-day child cooldown survives save/reload!
    float m_prevTimeOfDay = -1.0f;
    float m_syncTimer = 0.0f;
    float m_proximityPollTimer = 0.0f;
    void UpdateStoryProgress(DQB2Mem::MemoryBridge& mem);
    LifeSimDialogue::SocialClass GetEffectiveSocialClass(const VillagerRecord& v) const;
    std::string GetEffectiveNobleTitle(const VillagerRecord& v) const;
    std::string GetEffectiveCallingTitle(const VillagerRecord& v) const;
    void InheritClassAndTitle(VillagerRecord& child, const VillagerRecord& parentA, const VillagerRecord& parentB, bool isBuilderChild, uint8_t builderSex);
    void ApplyGrantedTitleAndJob(DQB2Mem::MemoryBridge& mem, VillagerRecord& v,
                                 LifeSimDialogue::SocialClass newClass,
                                 const std::string& newTitle,
                                 const std::string& newCalling,
                                 const std::string& newEstate,
                                 int nativeJobIdToSync,
                                 bool swapLive3DOutfit);

    bool  m_prevChatKeyDown = false;          // [T] Mod Chat
    bool  m_prevGiftKeyDown = false;          // [U] Give Gift
    bool  m_prevFamilyOpenKeyDown = false;    // [G] Propose Marriage / Spouse / Family
    bool  m_prevTitleOpenKeyDown = false;     // [K] Bestow Title / Change Profession modal
    bool  m_prevBuryKeyDown = false;          // [B] Bury carried/nearby deceased Elder at Gravestone/Memorial/Coffin
    bool  m_prevGamepadLBDown = false;        // Gamepad LB (0x0100) Mod Chat
    bool  m_prevGamepadRBDown = false;        // Gamepad RB (0x0200) Start-a-Family
    bool  m_prevAcceptFamilyKeyDown = false;  // [Y] Confirm have child
    bool  m_prevDismissFamilyKeyDown = false; // [N] Dismiss family prompt
    bool  m_prevGamepadYDown = false;         // Gamepad Y (0x8000) Confirm have child
    bool  m_hasSyncedOnce = false;
    bool  m_giftedStarterCoffins = false;
    ActiveDialogueBox   m_dialogueBox;
    BuilderFamilyPrompt m_familyPrompt;
    GraveInspectionBox  m_graveBox;
    NearbyActionInfo    m_nearbyInfo;
    std::map<uint32_t, float> m_builderPromptCooldowns;

    // Player (Builder) <-> Adult/Elder/Monster NPC Romance & Family settings (any sex for Player!)
    bool  m_enableBuilderFamily = true;
    int   m_builderSexOverride = 0; // 0 = Auto (from live game RAM), 1 = Male, 2 = Female
    int   m_builderPortraitStyle = 0; // 3D hairstyle preset for Builder portrait (live-tinted to RAM colors!)

    // Organic Proximity Bonding settings (spending time nearby deepens memories & affection toward 3-5 day romance!)
    bool  m_enableProximityBirth = true;
    float m_proximityTargetSeconds = 30.0f;
    float m_proximityRadiusBlocks = 8.0f;
    float m_proximityCooldownSeconds = 90.0f;
    bool  m_allowStoryNpcCouples = true; // Lets Story NPCs pair & spawn children (without aging them!)

    // Optional Fast Seconds Test Mode (OFF by default: normal 15d Child / 30d Adult / 6-30d random Elder aging!)
    bool  m_enableFastRealTimeAging = false;
    float m_childRealSeconds = 60.0f;
    float m_adultRealSeconds = 15.0f;
    bool  m_enableElderDeath = true;
    float m_elderRealSeconds = 15.0f;
    bool  m_enableDialogueBox = true;
    bool  m_showLifeEventToasts = false; // Clean screen by default (all events still logged quietly in [H] Chronicle!)

    // Primary In-Game Day Aging & Family settings (1 DQB2 day = ~20m08s real time, or sleeping in a bed)
    int   m_childDays = 15;
    int   m_adultDays = 30;
    int   m_elderMinDays = 6;
    int   m_elderMaxDays = 30;
    int   m_birthChancePct = 60;
    int   m_maxChildrenPerCouple = 5;  // Global NPC ceiling (individual NPCs naturally want 3, 4, or 5 children!)
    int   m_maxBuilderChildren = 15;   // Player (Builder) can have up to 15 children MAX!
    int   m_maxResidentsPerIsland = static_cast<int>(DQB2Mem::kIslandResidentCap); // 60 default (vanilla), configurable up to 90!
    int   m_marriageChildDays = 6;     // Once married, after 6 in-game days the Builder & spouse have their child!
    int   m_marriageHeartThreshold = 80; // 8.0 Hearts required to propose or receive marriage proposal!
    int   m_birthCooldownDays = 2; // NPC couples can welcome a child every 2 in-game days
    int   m_minRomanceDays = 4;    // Minimum full in-game days of bonding before NPCs can fall in love (natural 3-6d pace!)
    int   m_npcChildWaitDays = 2;  // Full in-game days an NPC couple must be together before welcoming a child
    bool  m_pauseTutorialBeachRomance = true; // Pauses autonomous NPC romance on Tutorial Isle of Awakening (just Malroth & Lulu)
    float m_worldLoadedSeconds = 0.0f;
    float m_dayAdvanceDebounceSec = 0.0f;
    int   m_pairDailyGainDay = 0;
    std::map<uint32_t, int> m_pairDailyRelGain;
    std::map<uint32_t, int> m_pairDailyAffGain;
    int   m_builderSpouseSlot = -1;
    bool  m_storyPersonalitiesSeeded = false;
    std::string m_savedBuilderName; // Tracks which Builder save owns lifesim_state.json so switching saves never mixes family trees!
    float m_npcSocialTimer = 0.0f;
    bool  m_protectStoryNpcs = false; // OFF so default Story NPCs age -> Elder -> seamless Child/Newcomer succession!
    bool  m_allowElderPassing = true; // Unified with m_enableElderDeath
    bool  m_showDayBannerHud = false; // OFF by default — press [V] for scrollable Villagers window!

    // Active villagers keyed by NPC slot
    std::map<uint32_t, VillagerRecord> m_villagers;
    std::vector<VillagerRecord> m_memorial;
    std::vector<BuriedGraveRecord> m_buriedGraves;
    std::map<uint32_t, int> m_pairAffinity;
    std::map<uint32_t, float> m_proximityTimers;
    std::map<uint32_t, float> m_proximityCooldowns;
    std::set<uint32_t> m_adultsBondingNow;
    std::vector<ProximityPairStatus> m_activeProximityPairs;
    std::vector<ChronicleEntry> m_chronicle;

    // UI selection state
    int  m_selectedSlot = -1;
    int  m_matchmakerA = -1;
    int  m_matchmakerB = -1;
    char m_renameBuf[32] = {};
    char m_villagerSearchBuf[64] = {};
    int  m_filterIsland = 0; // 0 = Current Island, -1 = All Islands
    int  m_filterStage = -1; // -1 = All, 0 = Child, 1 = Adult, 2 = Elder, 3 = Deceased

    // Graphic Family Tree view state (-1 = unset, 0 = Builder, >0 = NPC slot)
    int         m_familyTreeFocusSlot = -1;
    std::string m_familyTreeFocusName;
    bool        m_switchToFamilyTreeTab = false;
    bool        m_switchToVillagersTab  = false;

    // Story Progression Detection (auto-updates from islands + recruited Story NPCs + endgame flag!)
    LifeSimDialogue::StoryAct m_currentStoryAct = LifeSimDialogue::StoryAct::Furrowfield;
    int  m_storyActOverride = -1; // -1 = Auto-Detect, 0..5 = Manual Story Era override
    bool m_everVisitedFurrowfield = false;
    bool m_everVisitedKhrumbulDun = false;
    bool m_everVisitedMoonbrooke  = false;
    bool m_everVisitedMalhalla    = false;

    // Interactive [K] Bestow Title & Profession Modal state
    bool     m_bestowModalOpen = false;
    uint32_t m_bestowTargetSlot = 0;
    int      m_bestowClassDraft = 0;
    char     m_bestowTitleBuf[48] = {};
    char     m_bestowCallingBuf[48] = {};
    char     m_bestowEstateBuf[48] = {};
    int      m_bestowSyncJobIdx = 0; // 0 = Keep current DQB2 job
    bool     m_bestowSyncNativeJob = true;
    bool     m_bestowSwapOutfit = true;

    // Interactive [U] Give Gift Modal & Profile sub-tab state
    bool     m_giftModalOpen = false;
    uint32_t m_giftTargetSlot = 0;
    int      m_profileSubTab = 0; // 0 = Overview & Family, 1 = Hearts & Gifts, 2 = Relations & Memories

    // Player (Builder) Profile, Aging & Dynasty Succession System
    bool  m_enablePlayerAging         = true;
    bool  m_pausePlayerAging          = false; // Quick pause toggle so you can pause Builder aging anytime!
    bool  m_agingPausedByNativeMenu   = false; // Auto-paused while inside DQB2 Dressing Table / Inventory / Pause Menu!
    float m_lastTodForMenuPause       = -1.0f;
    float m_todUnchangedSec           = 0.0f;
    bool  m_enablePlayerFastAgingTest = false; // OFF by default: Player ages on the exact same in-game days as NPCs (30d Adult -> 6-30d Elder)!
    float m_playerTestAdultSeconds    = 15.0f;
    float m_playerTestElderSeconds    = 15.0f;
    bool  m_playerTestAutoChild       = false; // OFF by default: only real living children appear in Become Your Child!

    BuilderProfile                     m_builderProfile;
    std::vector<BuilderAncestorRecord> m_builderAncestors;
    int                                m_nextBuilderAncestorId = 1000;
    bool                               m_builderProfileInitialized = false;
    bool                               m_builderLookSyncedThisSession = false;
    float                              m_wardrobeSyncGraceSec = 0.0f;
    bool                               m_switchToMyProfileTab = false;

    // Player Profile edit buffers
    char m_builderRenameBuf[32]  = {};
    char m_builderTitleBuf[48]   = {};
    char m_builderCallingBuf[48] = {};
    char m_builderEstateBuf[48]  = {};

    // Player Collapse Vignette & Dynasty Succession Modal state
    bool  m_playerCollapseVignetteActive = false;
    float m_playerCollapseTimerSec       = 0.0f;
    float m_playerElderBannerSec         = 0.0f;
    bool  m_successionModalOpen          = false;
    int   m_successionSelectedChildIdx   = 0;
    bool  m_successionAutoChildCreated   = false;
    std::string m_successionAutoChildNote;
    std::vector<SuccessionChildOption> m_successionChildren;
    SuccessionNewPersonDraft           m_newPersonDraft;
};
