#pragma once
#include "../revision_state_interface.h"

#include "../mod_manager.h"
#include "villager_quest_catalog.h"
#include <cstdint>
#include <map>
#include <random>
#include <string>
#include <string_view>
#include <vector>

struct AvailableNpcRequest {
    uint32_t                     giverSlot = 0;
    uint16_t                     giverCharType = 0;
    uint8_t                      giverIsland = 1;
    std::string                  giverName;
    std::string                  giverJobName;
    uint8_t                      giverAmbiance = 0;
    VillagerQuests::GeneratedQuest quest;
};

struct ActiveQuestEntry {
    uint32_t                     uid = 0;
    uint32_t                     giverSlot = 0;
    uint16_t                     giverCharType = 0;
    uint8_t                      island = 1;
    std::string                  giverName;
    std::string                  giverJobName;
    VillagerQuests::GeneratedQuest quest;

    // Live progress tracking
    int                          currentAmount = 0;
    float                        patrolAccumulated = 0.0f;
    float                        startPlayerY = 0.0f;
    float                        maxHeightDelta = 0.0f;
    int32_t                      heartsAccumulated = 0;
    bool                         objectiveComplete = false;
    bool                         notifiedReady = false;
};

struct CompletedQuestRecord {
    std::string title;
    std::string giverName;
    std::string correlationTag;
    int32_t     heartsAwarded = 0;
    std::string itemRewardText;
};

struct ActiveQuestOfferPopup {
    bool                 active = false;
    AvailableNpcRequest  offer;
    float                elapsedSec = 0.0f;
    float                remainingSec = 0.0f;
};

struct ActiveQuestSpeechBanner {
    bool        active = false;
    uint32_t    speakerSlot = 0;
    uint16_t    speakerCharType = 0;
    std::string speakerName;
    std::string badge;
    std::string questTitle;
    std::string text;
    std::string rewardLine;
    bool        isCompletion = false;
    float       elapsedSec = 0.0f;
    float       remainingSec = 0.0f;
};

class IQuestInteractions {
public:
    struct NearbyQuestInfo {
        uint32_t    slot = 0;
        std::string npcName;
        std::string actionLabel; // e.g., "[Q] Turn In Quest!" / "[Q] Village Request (!)"
    };
    virtual bool IsEnabled() const=0;
    virtual bool HasActivePopup() const=0;
    virtual void DismissPopups()=0;
    virtual bool GetActiveInteractionNpc(uint32_t&,uint16_t&) const=0;
    virtual const NearbyQuestInfo& GetNearbyQuestInfo() const=0;
};
inline IQuestInteractions* QuestInterface(IDQB2Mod* mod){
    return mod?static_cast<IQuestInteractions*>(mod->QueryInterface("quests.interactions.v1")):nullptr;
}

class VillagerQuestsMod : public IDQB2Mod, public IQuestInteractions, public IRevisionState {
public:
    bool IsEnabled() const override {return IDQB2Mod::IsEnabled();}
    void* QueryInterface(const char* key) override {
        if(!key)return nullptr;
        if(std::string_view(key)=="save.revision-state.v1")return static_cast<IRevisionState*>(this);
        return std::string_view(key)=="quests.interactions.v1"&&m_revisionState.CanRun()?static_cast<IQuestInteractions*>(this):nullptr;
    }
    bool SelectRevisionMode() override {return !IsEnabled()&&m_revisionState.Select();}
    bool PrepareRevision(const nlohmann::json* snapshot) override;
    bool CaptureRevision(nlohmann::json& snapshot) const override;
    std::string GetId() const override { return "villager_quests"; }
    std::string GetName() const override { return "Villager Quests & Requests"; }
    std::string GetAuthor() const override { return "DQB2 Mod Loader"; }
    std::string GetVersion() const override { return "1.3.1"; }
    std::string GetDescription() const override {
        return "NPCs offer background-correlated quests (story, job, room ambiance, personality & family)! Press [Q] near any villager to view, accept, or turn in quests for real Hearts & item rewards!";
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

    // Popup coordination & unified nearby-NPC key hint bridge
    bool HasActivePopup() const { return m_offerPopup.active || m_speechBanner.active; }
    void DismissPopups() { m_offerPopup.active = false; m_speechBanner.active = false; }
    bool GetActiveInteractionNpc(uint32_t& outSlot, uint16_t& outCharType) const;

    const NearbyQuestInfo& GetNearbyQuestInfo() const { return m_nearbyQuestInfo; }

private:
    void SyncResidentsAndOffers(DQB2Mem::MemoryBridge& mem, bool forceRefresh = false);
    void UpdateActiveQuestsProgress(float dt, DQB2Mem::MemoryBridge& mem);
    void HandleNpcTalkAndPromptInputs(float dt, DQB2Mem::MemoryBridge& mem);

    bool AcceptOffer(const AvailableNpcRequest& offer, DQB2Mem::MemoryBridge& mem);
    bool CompleteQuest(size_t activeIdx, DQB2Mem::MemoryBridge& mem, bool bypassItemConsume = false);
    void AbandonQuest(uint32_t uid);
    void ShowQuestSpeech(const std::string& speaker, const std::string& badge,
                         const std::string& title, const std::string& text,
                         const std::string& rewardLine, bool isCompletion, float durationSec = 45.0f,
                         uint32_t speakerSlot = 0, uint16_t speakerCharType = 0);

    void RenderQuestTrackerHud(const DQB2Mem::MemoryBridge& mem);
    void RenderQuestOfferPopup(const DQB2Mem::MemoryBridge& mem);
    void RenderQuestSpeechBanner();

    bool GetResidentPos(const DQB2Mem::MemoryBridge& mem, uint32_t slot, uint16_t charType,
                        float& outX, float& outY, float& outZ) const;
    std::string FormatObjectiveText(const ActiveQuestEntry& aq) const;
    std::string FormatOfferObjectiveText(const VillagerQuests::GeneratedQuest& q) const;
    bool HasActiveQuestFrom(uint32_t giverSlot) const;

    // Snapshot codec only. Restore is for a fresh, isolated instance;
    // malformed data may throw and the instance must be discarded.
    // The legacy file wrappers remain unchanged until lifecycle integration.
    nlohmann::json CaptureStateSnapshot() const;
    void RestoreStateSnapshot(const nlohmann::json& root);
    void SaveStateFile();
    void LoadStateFile();

    RevisionStateGate m_revisionState;
    std::wstring m_statePath;
    std::mt19937 m_rng{ 0xD0B20E57 };
    uint32_t     m_nextQuestUid = 1;

    // Live cached residents on current island (refreshed every 2s)
    std::vector<DQB2Mem::NpcSnapshot> m_islandResidents;
    float m_syncTimer = 0.0f;
    float m_invPollTimer = 0.0f;
    bool  m_hasSyncedOnce = false;
    uint8_t m_lastIsland = 0;

    // Continuous player tracking for Patrol & EarnHearts quests
    bool    m_hasPrevPos = false;
    float   m_prevPlayerX = 0.0f;
    float   m_prevPlayerY = 0.0f;
    float   m_prevPlayerZ = 0.0f;
    bool    m_hasPrevHearts = false;
    int32_t m_prevHearts = 0;

    // Rising-edge key/gamepad detection (completely separate from DQB2's native [E] talk!)
    bool m_prevQuestKeyDown = false;    // [Q] Open/Accept/Turn-In Quest
    bool m_prevDeclineKeyDown = false;  // [X] Dismiss Quest box
    bool m_prevGamepadXDown = false;    // Gamepad X (0x4000) Quest key
    float m_postAcceptGuardTimer = 0.0f;
    NearbyQuestInfo m_nearbyQuestInfo;

    // Quest collections
    std::vector<AvailableNpcRequest>  m_availableOffers;
    std::vector<ActiveQuestEntry>     m_activeQuests;
    std::vector<CompletedQuestRecord> m_completedHistory;
    std::map<uint32_t, float>         m_npcRefreshCooldowns; // slot -> seconds until new offer
    std::map<uint32_t, std::vector<std::string>> m_recentTemplatesByNpc;

    // Lifetime stats
    int     m_totalCompleted = 0;
    int32_t m_totalHeartsEarned = 0;
    int     m_totalRewardItemsEarned = 0;

    // In-game popups
    ActiveQuestOfferPopup   m_offerPopup;
    ActiveQuestSpeechBanner m_speechBanner;

    // Configurable settings
    bool  m_showQuestTrackerHud = false; // OFF by default — press [J] for scrollable Quests Journal!
    bool  m_showNearbyRequestsOnHud = true;
    int   m_maxActiveQuests = 5;
    int   m_maxAvailableOffers = 10;
    float m_npcCooldownAfterComplete = 25.0f;
    bool  m_allowStoryNpcRequests = true;
    bool  m_allowChildRequests = true;
};
