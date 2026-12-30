#pragma once

#include "../mod_manager.h"
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

class SkillTreeMod : public IDQB2Mod {
public:
    std::string GetId() const override { return "skill_tree"; }
    std::string GetName() const override { return "Builder Skill Tree"; }
    std::string GetAuthor() const override { return "Community"; }
    std::string GetVersion() const override { return "2.3.0"; }
    std::string GetDescription() const override {
        return "Authentic DQB2 Monster & Combat Skill Tree powered strictly by DQB2's own native 3D "
               "particle/effect & sound engines (ZERO fake 2D spells!). Unlock & cast real in-game "
               "monster attacks (Spoilspore Acid Bubble, Bubble Slime Poison Cloud, Bodkin Bow Shot, "
               "Chimaera Fireball, Green Dragon Fire Breath, Rockbomb Detonation, Powie Yowie Frost "
               "Breath, Healslime Heal & Multiheal, Golem Ground Slam, Spinning Slice & more!) with "
               "Unlimited SP test mode included.";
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

    int GetAvailableSp() const { return m_unlimitedSp ? 999 : m_skillPoints; }
    int GetSkillLevel() const { return m_skillLevel; }

private:
    enum class BranchId : int {
        SwampMonsters   = 0, // Furrowfield & Swamp Monsters
        FireDragons     = 1, // Fire & Dragon Monsters
        FrostStorm      = 2, // Water, Frost & Storm Monsters
        HealslimeSupport= 3, // Healslime & Support Monsters
        BuilderGolem    = 4, // Builder & Golem Combat Arts
        Count           = 5
    };

    enum class SkillKind : int {
        Active  = 0,
        Passive = 1
    };

    enum class SkillId : int {
        None = 0,

        // Branch 0: Furrowfield & Swamp Monsters
        SpoilsporeAcidBubble,
        BubbleSlimePoisonCloud,
        BodkinBowShot,
        OrcHeavySmash,
        PassMonsterHunter,

        // Branch 1: Fire & Dragon Monsters
        ChimaeraFireball,
        DancingFlameRing,
        DragonFireBreath,
        RockbombDetonation,
        PassDragonHeart,

        // Branch 2: Water, Frost & Storm Monsters
        MerluscBubbleVolley,
        PowieYowieFrostBreath,
        BadboonGaleGust,
        ArchdemonStormStrike,
        PassStormStride,

        // Branch 3: Healslime & Support Monsters
        HealslimeHeal,
        CureslimeMultiheal,
        HealslimeBlessing,
        MuddyHandSnare,
        PassHealslimeGrace,

        // Branch 4: Builder & Golem Combat Arts
        SpinningSlice,
        GolemGroundSlam,
        MagusMagicOrb,
        MalrothFinisherSurge,
        PassBuilderResolve
    };

    struct SkillDef {
        SkillId     id;
        BranchId    branch;
        int         tier;          // 0..4 within branch
        SkillKind   kind;
        const char* name;
        const char* monsterSource; // Which real DQB2 monster/game art this comes from
        const char* desc;
        int         spCost;
        int         mpCost;
        float       cooldown;
        int         basePower;
        float       range;
        SkillId     prereq;
        uint32_t    accentColor;   // IM_COL32 (UI badge color only)
        uint32_t    nativeEffectId;
        uint32_t    fallbackEffectId;
        uint32_t    globalFallbackId; // Guaranteed-loaded non-block fallback on early islands
        uint32_t    impactEffectId;
        uint32_t    nativeSoundId;
        uint32_t    impactSoundId;
        float       effectScale;
    };

    struct TrackedMonster {
        uint16_t monsterId  = 0;
        uint16_t lastHp     = 0;
        uint16_t maxHp      = 0;
        uint16_t expReward  = 0;
        float    x = 0.0f, y = 0.0f, z = 0.0f;
        float    lastSeenSec = 0.0f;
        bool     damagedRecently = false;
        bool     creditedKill    = false;
    };

    struct ActiveDot {
        uintptr_t   actorPtr       = 0;
        float       remaining      = 0.0f;
        float       tickTimer      = 0.0f;
        int         dmgPerTick     = 5;
        uint32_t    color          = 0;
        uint32_t    tickEffectId   = 0;
        std::string label;
    };

    // Tracks hit detection & impact bursts for native 3D DQB2 projectiles spawned via g_effectMgr!
    struct NativeProjectile {
        SkillId   skill          = SkillId::None;
        uint64_t  effectTagId    = 0;     // Linked handle tag inside MemoryBridge's native 3D effect engine
        uintptr_t targetPtr      = 0;     // Optional homing target (e.g. Magus Magic Orb)
        bool      homing         = false;
        bool      piercing       = false;
        float     x = 0.0f, y = 0.0f, z = 0.0f;
        float     vx = 0.0f, vy = 0.0f, vz = 0.0f;
        float     age            = 0.0f;
        float     maxAge         = 1.4f;
        float     hitRadius      = 1.45f;
        float     splashRadius   = 0.0f;
        int       damage         = 10;
        bool      isCrit         = false;
        float     knockBlocks    = 0.0f;
        float     stunSec        = 0.0f;
        bool      applyDot       = false;
        int       dotDmg         = 0;
        float     dotDuration    = 0.0f;
        uint32_t  dotColor       = 0;
        std::string dotLabel;
        uint32_t  impactEffectId = 0;
        uint32_t  impactSoundId  = 0;
        float     impactScale    = 1.1f;
        uint32_t  tagColor       = 0;
        std::string tagText;
        std::set<uintptr_t> hitSet;
    };

    struct DelayedNativeStrike {
        uintptr_t targetPtr      = 0;
        float     fallbackX = 0.0f, fallbackY = 0.0f, fallbackZ = 0.0f;
        float     delay          = 0.0f;
        int       damage         = 20;
        bool      isCrit         = false;
        float     stunSec        = 1.0f;
        uint32_t  effectId       = 0;
        uint32_t  fallbackEffId  = 0;
        uint32_t  soundId        = 0;
        float     effectScale    = 1.25f;
        uint32_t  tagColor       = 0;
        std::string tag;
    };

    struct FloatingDamageText {
        float       x = 0.0f, y = 0.0f, z = 0.0f;
        float       age      = 0.0f;
        float       duration = 1.15f;
        uint32_t    color    = 0;
        bool        large    = false;
        std::string text;
    };

    struct ComputedStats {
        float maxMp          = 60.0f;
        float mpRegenPerSec  = 3.0f;
        float mpCostMult     = 1.0f;
        float skillPowerMult = 1.0f;
        float healMult       = 1.0f;
        float cooldownMult   = 1.0f;
        float critChance     = 0.10f;
        float xpMult         = 1.0f;
        int   killHpHeal     = 0;
        int   killMpRestore  = 0;
        int   killBonusHearts = 0;
    };

    // Catalog & helpers
    static const std::vector<SkillDef>& GetCatalog();
    static const SkillDef* FindSkill(SkillId id);
    static const char* GetBranchName(BranchId b);
    static const char* GetBranchSubtitle(BranchId b);
    static uint32_t GetBranchColor(BranchId b);
    static const char* GetCastKeyLabel(int vk);

    bool IsUnlocked(SkillId id) const;
    bool CanUnlock(SkillId id) const;
    bool UnlockSkill(SkillId id);
    void UnlockAllSkills();
    void RespecAllSkills();
    ComputedStats ComputeStats() const;
    int GetEffectiveMpCost(const SkillDef& def, const ComputedStats& st) const;
    float GetEffectiveCooldown(const SkillDef& def, const ComputedStats& st) const;
    int ComputeSkillDamage(const SkillDef& def, const ComputedStats& st, bool& outCrit) const;
    int XpForNextLevel(int level) const;

    // Gameplay & casting (100% Native 3D DQB2 Effects & Sounds!)
    void GrantSkillXp(int amount, DQB2Mem::MemoryBridge& mem, float popupX, float popupY, float popupZ, const std::string& sourceName);
    void AwardMonsterKill(uint16_t monsterId, uint16_t expReward, uint16_t maxHp,
                          float mx, float my, float mz, DQB2Mem::MemoryBridge& mem);
    bool TryCastSlot(int slotIdx, DQB2Mem::MemoryBridge& mem);
    bool CastSkill(SkillId id, DQB2Mem::MemoryBridge& mem);
    void GetBuilderForwardXZ(const DQB2Mem::GameSnapshot& gs, float& outFx, float& outFz, float& outYaw) const;
    const DQB2Mem::LiveMonsterInfo* FindBestTargetInFront(const DQB2Mem::GameSnapshot& gs,
                                                          float maxRange, float minDot,
                                                          bool allowBehindFallback) const;
    void UpdateProjectiles(float dt, DQB2Mem::MemoryBridge& mem);
    void UpdateDotsAndDelayedStrikes(float dt, DQB2Mem::MemoryBridge& mem);
    void UpdateMonsterTracking(float dt, DQB2Mem::MemoryBridge& mem);
    void UpdateBuffsAndPassives(float dt, DQB2Mem::MemoryBridge& mem);

    // Rendering (UI & HUD ONLY — zero fake 2D spells!)
    void RenderSkillTreeCanvas(DQB2Mem::MemoryBridge& mem);
    void RenderLoadoutPanel();
    void RenderSettingsAndEffectLab(DQB2Mem::MemoryBridge& mem);
    void RenderTargetReticle(const DQB2Mem::GameSnapshot& gs);
    void RenderFloatingNumbers(const DQB2Mem::GameSnapshot& gs);
    void RenderCombatHotbar(const DQB2Mem::GameSnapshot& gs, const DQB2Mem::MemoryBridge& mem);
    bool ProjectWorldPoint(const DQB2Mem::GameSnapshot& gs, float wx, float wy, float wz,
                           float& outSx, float& outSy, float* outScale = nullptr) const;

    // Persistence
    void SaveState();
    void LoadState();

    std::wstring m_modsDir;
    std::wstring m_statePath;

    // Persistent progression (Unlimited SP enabled by default for immediate full testing!)
    bool  m_unlimitedSp      = true;
    int   m_skillLevel       = 1;
    int   m_skillXp          = 0;
    int   m_skillPoints      = 999;
    int   m_totalSpEarned    = 999;
    int   m_monstersSlain    = 0;
    int   m_skillsCastCount  = 0;
    int   m_lastVanillaLv    = 0;
    bool  m_hasSyncedVanillaLv = false;
    std::set<int> m_unlockedSkills;

    // 2 swappable 4-slot Battle Loadout Presets (8 quick-access real monster skills!)
    int     m_activePreset = 0;
    SkillId m_loadout[2][4] = {
        { SkillId::SpoilsporeAcidBubble, SkillId::ChimaeraFireball, SkillId::PowieYowieFrostBreath, SkillId::HealslimeHeal },
        { SkillId::DragonFireBreath,     SkillId::RockbombDetonation, SkillId::SpinningSlice,       SkillId::CureslimeMultiheal }
    };

    // Cast hotkeys (unused in vanilla DQB2 PC; remappable!)
    int  m_castKeys[4]     = { VK_F2, VK_F3, VK_F4, VK_F5 };
    int  m_presetSwapKey   = VK_F6;
    bool m_prevCastDown[4] = {};
    bool m_prevSwapDown    = false;

    // Settings
    bool  m_showCombatHud      = true;
    bool  m_showTargetReticle  = true;
    bool  m_showDamageNumbers  = true;
    bool  m_nativeSoundEnabled = true;
    float m_damageScale        = 1.0f; // 0.5x..2.0x player-tunable skill damage multiplier
    int   m_hudBarAnchor       = 0;    // 0=Bottom-Above-Hotbar, 1=Top-Center, 2=Bottom-Left, 3=Bottom-Right
    float m_hudBarOffsetY      = 0.0f;
    int   m_currentVanillaLv   = 1;

    // Native 3D Effect Lab state (for live previewing real DQB2 effectIds 1..1999!)
    int   m_labEffectId     = 511;
    int   m_labSoundId      = 1556;
    float m_labScale        = 1.1f;
    float m_labDuration     = 2.0f;
    bool  m_labNonBlockOnly = true;

    // Live runtime combat state
    float m_currentMp          = 60.0f;
    float m_animTime           = 0.0f;
    float m_blessingRemaining  = 0.0f;
    float m_blessingHealAccum  = 0.0f;
    float m_saveDirtyTimer     = 0.0f;
    bool  m_stateDirty         = false;
    float m_levelUpBannerSec   = 0.0f;
    std::string m_levelUpBannerText;
    std::string m_lastCastFeedback;
    float m_lastCastFeedbackSec = 0.0f;

    uint16_t m_lastPlayerHp    = 0;
    bool     m_hasLastPlayerHp = false;
    float    m_lastPx = 0.0f, m_lastPz = 0.0f;
    bool     m_hasLastPos = false;
    float    m_cachedMoveFx = 0.0f, m_cachedMoveFz = 1.0f;

    std::map<int, float>                 m_cooldowns;
    std::vector<DQB2Mem::LiveMonsterInfo> m_liveMonsters;
    std::map<uintptr_t, TrackedMonster>   m_trackedMonsters;
    std::vector<ActiveDot>               m_activeDots;
    std::vector<NativeProjectile>        m_projectiles;
    std::vector<DelayedNativeStrike>     m_delayedStrikes;
    std::vector<FloatingDamageText>      m_floatingTexts;

    // UI selection state
    int     m_selectedBranch = 0;
    SkillId m_selectedSkill  = SkillId::SpoilsporeAcidBubble;
    int     m_selectedSubTab = 0; // 0 = Skill Trees, 1 = Battle Loadout, 2 = Settings & 3D Effect Lab
    std::vector<std::string> m_battleLog;
};
