#include "skill_tree_mod.h"
#include "../logger.h"
#include "../overlay.h"

#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <random>

namespace {

constexpr float kPi = 3.14159265f;
constexpr int   kStateSchemaVersion = 2; // v2 = Authentic DQB2 native 3D Monster Skills only + Unlimited SP!

std::mt19937& GetCombatRng() {
    static std::mt19937 rng(0xD0B25A11u ^ static_cast<uint32_t>(GetTickCount64()));
    return rng;
}

float Rand01() {
    std::uniform_real_distribution<float> dist(0.0f, 1.0f);
    return dist(GetCombatRng());
}

struct HotkeyOption {
    int         vk;
    const char* label;
};

static const HotkeyOption kCastKeyOptions[] = {
    { VK_F2,  "F2" },
    { VK_F3,  "F3" },
    { VK_F4,  "F4" },
    { VK_F5,  "F5" },
    { VK_F6,  "F6" },
    { VK_F7,  "F7" },
    { VK_F8,  "F8" },
    { VK_F9,  "F9" },
    { VK_F10, "F10" },
    { VK_F11, "F11" },
    { VK_NUMPAD1, "Num1" },
    { VK_NUMPAD2, "Num2" },
    { VK_NUMPAD3, "Num3" },
    { VK_NUMPAD4, "Num4" },
    { VK_NUMPAD5, "Num5" },
    { 'Z', "Z" },
    { 'C', "C" },
    { 'V', "V" },
    { 'B', "B" },
    { 'N', "N" },
    { 'G', "G" }
};

struct EffectLabPreset {
    const char* label;
    int         effectId;
    int         soundId;
};

// Verified ZERO-SMOKE real DQB2 monster, elemental & Builder 3D effects (E=91505 & E=91506 verified)
// LP = Looping/Movable projectile or aura | 1S = Crisp one-shot burst/explosion
static const EffectLabPreset kEffectLabPresets[] = {
    { "Acid Bubble [LP 725]",       725, 1537 },
    { "Toxic Wave [LP 885]",        885, 1592 },
    { "Bodkin Arrow [LP 872]",      872, 1035 },
    { "Orc Smash [LP 810]",         810, 1027 },
    { "Fireball [LP 511]",          511, 1556 },
    { "Flame Pillar [LP 720]",      720, 1563 },
    { "Dragon Breath [LP 523]",     523, 1564 },
    { "Rockbomb Blast [1S 836]",    836, 1566 },
    { "Bubble Sphere [LP 808]",     808, 1537 },
    { "Frost Stream [LP 125]",      125, 1541 },
    { "Powie Yowie [1S 514]",       514, 1541 },
    { "Frost Burst [1S 383]",       383, 1549 },
    { "Badboon Gale [LP 642]",      642, 1349 },
    { "Lightning [LP 471]",         471, 1344 },
    { "Heal Sparkle [1S 70]",        70, 1283 },
    { "Multiheal [1S 547]",         547, 1283 },
    { "Mire Snare [LP 886]",        886, 1586 },
    { "Spinning Slice [LP 332]",    332, 1025 },
    { "Golem Slam [LP 809]",        809, 1027 },
    { "Magus Orb [LP 837]",         837, 1338 },
    { "Malroth Surge [LP 731]",     731, 1033 }
};

} // namespace

// ============================================================================
// AUTHENTIC DQB2 MONSTER & IN-GAME SKILL CATALOG (ZERO MADE-UP SPELLS!)
// ============================================================================

const std::vector<SkillTreeMod::SkillDef>& SkillTreeMod::GetCatalog() {
    static const std::vector<SkillDef> catalog = {
        // --- Branch 0: Furrowfield & Swamp Monsters ---
        // Every effect ID verified authentic, zero-smoke, zero-glider & balanced against vanilla DQB2 monster HP!
        {
            SkillId::SpoilsporeAcidBubble, BranchId::SwampMonsters, 0, SkillKind::Active,
            "Maulusc Acid Bubble", "Maulusc & Swamp Monsters",
            "Spits a glowing flying 3D caustic bubble straight ahead that splashes on impact and inflicts Acid Burn over 5s.",
            2, 6, 1.8f, 7, 20.0f, SkillId::None,
            IM_COL32(120, 235, 115, 255),
            725, 885, 808, 861, 1537, 1538, 1.10f
        },
        {
            SkillId::BubbleSlimePoisonCloud, BranchId::SwampMonsters, 1, SkillKind::Active,
            "Bubble Slime Venom Ring", "Bubble Slime & Madusa Mire",
            "Erupts swirling 3D venomous rings around the Builder, dealing light damage and poisoning nearby monsters for 6s.",
            3, 10, 4.5f, 6, 8.5f, SkillId::SpoilsporeAcidBubble,
            IM_COL32(165, 235, 95, 255),
            885, 886, 725, 861, 1592, 1538, 1.10f
        },
        {
            SkillId::BodkinBowShot, BranchId::SwampMonsters, 2, SkillKind::Active,
            "Bodkin Bow Shot", "Bodkin Archer / Fletcher",
            "Looses the Bodkin Archer's real piercing 3D arrow streak forward with +15% critical hit chance, skewering foes in a line.",
            3, 8, 2.2f, 12, 24.0f, SkillId::BubbleSlimePoisonCloud,
            IM_COL32(215, 190, 120, 255),
            872, 873, 139, 260, 1035, 1033, 1.15f
        },
        {
            SkillId::OrcHeavySmash, BranchId::SwampMonsters, 3, SkillKind::Active,
            "Orc Heavy Smash", "Orc / Orc King",
            "Unleashes the Orc's real 3D heavy slam shockwave forward, dealing strong physical damage, knockback, and a 2.0s stun.",
            4, 13, 5.0f, 16, 7.5f, SkillId::BodkinBowShot,
            IM_COL32(235, 160, 85, 255),
            810, 647, 333, 261, 1027, 1030, 1.15f
        },
        {
            SkillId::PassMonsterHunter, BranchId::SwampMonsters, 4, SkillKind::Passive,
            "Monster Hunter Mastery", "Passive Bonus",
            "Passive: +15% damage on all monster skills and +10% critical hit chance.",
            4, 0, 0.0f, 0, 0.0f, SkillId::OrcHeavySmash,
            IM_COL32(130, 240, 145, 255),
            0, 0, 0, 0, 0, 0, 1.0f
        },

        // --- Branch 1: Fire & Dragon Monsters ---
        {
            SkillId::ChimaeraFireball, BranchId::FireDragons, 0, SkillKind::Active,
            "Chimaera Fireball", "Chimaera / Hocus Chimaera",
            "Hurls DQB2's blazing 3D fireball straight ahead, bursting in fiery sparks on contact and scorching foes over 4s.",
            2, 7, 1.8f, 9, 22.0f, SkillId::None,
            IM_COL32(255, 125, 65, 255),
            511, 911, 720, 442, 1556, 1557, 1.15f
        },
        {
            SkillId::DancingFlameRing, BranchId::FireDragons, 1, SkillKind::Active,
            "Dancing Flame Ring", "Dancing Flame & Fire Spirits",
            "Erupts a blazing ring of 6 fiery 3D flame pillars around the Builder, scorching and pushing back nearby monsters.",
            3, 12, 4.5f, 11, 7.5f, SkillId::ChimaeraFireball,
            IM_COL32(255, 165, 65, 255),
            720, 599, 511, 192, 1563, 1557, 1.05f
        },
        {
            SkillId::DragonFireBreath, BranchId::FireDragons, 2, SkillKind::Active,
            "Green Dragon Fire Breath", "Green / Dread Dragon",
            "Breathes a sweeping 3D torrent of roaring dragon fire across a frontal cone, searing and burning every enemy in range.",
            4, 16, 5.0f, 14, 13.5f, SkillId::DancingFlameRing,
            IM_COL32(255, 95, 50, 255),
            523, 599, 511, 442, 1564, 1557, 1.05f
        },
        {
            SkillId::RockbombDetonation, BranchId::FireDragons, 3, SkillKind::Active,
            "Rockbomb Detonation", "Rockbomb (Pack 23 Blast)",
            "Triggers the Rockbomb's genuine 3D fiery core and explosive blast around the Builder, launching foes backward.",
            5, 22, 9.5f, 24, 10.5f, SkillId::DragonFireBreath,
            IM_COL32(255, 80, 90, 255),
            836, 442, 192, 835, 1566, 1566, 1.15f
        },
        {
            SkillId::PassDragonHeart, BranchId::FireDragons, 4, SkillKind::Passive,
            "Dragon Heart", "Passive Bonus",
            "Passive: +40 Max MP and +2.0 MP/sec regeneration during battle.",
            4, 0, 0.0f, 0, 0.0f, SkillId::RockbombDetonation,
            IM_COL32(255, 145, 70, 255),
            0, 0, 0, 0, 0, 0, 1.0f
        },

        // --- Branch 2: Water, Frost & Storm Monsters ---
        {
            SkillId::MerluscBubbleVolley, BranchId::FrostStorm, 0, SkillKind::Active,
            "Merlusc Bubble Volley", "Merlusc / Merman / Crabid",
            "Fires a 3-way spread volley of real flying 3D water bubble spheres forward, splashing and knocking monsters back.",
            2, 8, 2.2f, 5, 19.0f, SkillId::None,
            IM_COL32(95, 205, 255, 255),
            808, 849, 625, 807, 1537, 1538, 1.10f
        },
        {
            SkillId::PowieYowieFrostBreath, BranchId::FrostStorm, 1, SkillKind::Active,
            "Powie Yowie Frost Breath", "Powie Yowie (Pack 28 Frost)",
            "Unleashes Powie Yowie's real 3D frost burst and swirling ice-crystal cone ahead, chilling and freezing monsters for 2.5s.",
            3, 12, 4.8f, 10, 12.0f, SkillId::MerluscBubbleVolley,
            IM_COL32(130, 235, 255, 255),
            125, 291, 514, 383, 1541, 1549, 1.20f
        },
        {
            SkillId::BadboonGaleGust, BranchId::FrostStorm, 2, SkillKind::Active,
            "Badboon Gale Gust", "Badboon (Pack 100 Gale)",
            "Sends the Badboon's real slicing 3D gale wind surging forward through foes, damaging and launching everything in its path.",
            3, 13, 4.2f, 13, 17.0f, SkillId::PowieYowieFrostBreath,
            IM_COL32(110, 240, 200, 255),
            642, 248, 332, 832, 1349, 1030, 1.15f
        },
        {
            SkillId::ArchdemonStormStrike, BranchId::FrostStorm, 3, SkillKind::Active,
            "Archdemon Storm Strike", "Archdemon / Storm Lightning",
            "Calls down crackling 3D storm lightning columns onto up to 4 nearby monsters in sequence, dealing shock damage & stun.",
            5, 20, 8.5f, 18, 18.0f, SkillId::BadboonGaleGust,
            IM_COL32(255, 230, 95, 255),
            471, 716, 479, 85, 1344, 1345, 1.20f
        },
        {
            SkillId::PassStormStride, BranchId::FrostStorm, 4, SkillKind::Passive,
            "Storm Stride", "Passive Bonus",
            "Passive: -25% skill cooldowns and -20% MP cost on every skill.",
            4, 0, 0.0f, 0, 0.0f, SkillId::ArchdemonStormStrike,
            IM_COL32(120, 225, 255, 255),
            0, 0, 0, 0, 0, 0, 1.0f
        },

        // --- Branch 3: Healslime & Support Monsters ---
        {
            SkillId::HealslimeHeal, BranchId::HealslimeSupport, 0, SkillKind::Active,
            "Healslime Heal", "Healslime (Native Heal)",
            "Casts DQB2's genuine green Heal sparkle and chime, restoring Builder HP and refilling full Stamina.",
            2, 8, 3.5f, 18, 0.0f, SkillId::None,
            IM_COL32(120, 250, 165, 255),
            70, 547, 70, 70, 1283, 1283, 1.25f
        },
        {
            SkillId::CureslimeMultiheal, BranchId::HealslimeSupport, 1, SkillKind::Active,
            "Cureslime Multiheal", "Cureslime / King Cureslime",
            "Radiates DQB2's wide 3D Multiheal wave restoring Builder HP and healing/reviving all nearby villagers and Malroth.",
            3, 14, 7.5f, 26, 16.0f, SkillId::HealslimeHeal,
            IM_COL32(160, 255, 205, 255),
            547, 70, 70, 70, 1283, 1283, 1.30f
        },
        {
            SkillId::HealslimeBlessing, BranchId::HealslimeSupport, 2, SkillKind::Active,
            "Healslime Blessing", "Healslime Support",
            "Surrounds the Builder with DQB2's golden Blessing burst for 20s, granting 30% damage mitigation and steady HP regen.",
            3, 12, 14.0f, 0, 0.0f, SkillId::CureslimeMultiheal,
            IM_COL32(255, 225, 120, 255),
            73, 70, 73, 70, 1292, 1292, 1.25f
        },
        {
            SkillId::MuddyHandSnare, BranchId::HealslimeSupport, 3, SkillKind::Active,
            "Mire Grasp Snare", "Muddy Hand / Swamp Mire",
            "Erupts dark swirling mire rings beneath nearby monsters around the Builder, dealing light damage and pinning them for 3.0s.",
            4, 12, 6.5f, 8, 10.5f, SkillId::HealslimeBlessing,
            IM_COL32(195, 155, 110, 255),
            886, 659, 885, 595, 1586, 1587, 1.15f
        },
        {
            SkillId::PassHealslimeGrace, BranchId::HealslimeSupport, 4, SkillKind::Passive,
            "Healslime Grace", "Passive Bonus",
            "Passive: Restore +5 HP and +8 MP every time a wild monster is defeated.",
            4, 0, 0.0f, 0, 0.0f, SkillId::MuddyHandSnare,
            IM_COL32(140, 255, 190, 255),
            0, 0, 0, 0, 0, 0, 1.0f
        },

        // --- Branch 4: Builder & Golem Combat Arts ---
        {
            SkillId::SpinningSlice, BranchId::BuilderGolem, 0, SkillKind::Active,
            "Spinning Slice", "Builder Pack 1 Spin Attack",
            "Unleashes the Builder's genuine 360-degree 3D sword whirlwind around you, cleaving and knocking back surrounding foes.",
            2, 7, 2.5f, 9, 6.0f, SkillId::None,
            IM_COL32(255, 200, 90, 255),
            332, 333, 557, 262, 1025, 1033, 1.20f
        },
        {
            SkillId::GolemGroundSlam, BranchId::BuilderGolem, 1, SkillKind::Active,
            "Golem Ground Slam", "Stone / Gold Golem & Atlas",
            "Slams the earth with the Golem's real Pack 47 3D shockwave and ground rupture, launching & stunning nearby foes for 2.0s.",
            3, 14, 6.0f, 15, 9.5f, SkillId::SpinningSlice,
            IM_COL32(235, 185, 105, 255),
            809, 658, 332, 533, 1027, 1566, 1.10f
        },
        {
            SkillId::MagusMagicOrb, BranchId::BuilderGolem, 2, SkillKind::Active,
            "Magus Magic Orb", "Magus / Shaman / Wrecktor",
            "Launches the Magus's real homing 3D arcane orb that curves mid-air toward the nearest monster and bursts in magic light.",
            4, 11, 2.8f, 13, 24.0f, SkillId::GolemGroundSlam,
            IM_COL32(195, 130, 255, 255),
            837, 839, 838, 71, 1338, 1037, 1.15f
        },
        {
            SkillId::MalrothFinisherSurge, BranchId::BuilderGolem, 3, SkillKind::Active,
            "Malroth Finisher Surge", "Builder + Malroth Co-op",
            "Unleashes the Builder & Malroth Co-op Finisher's real 3D energy surge and blast onto a single target for a guaranteed crit!",
            5, 18, 8.0f, 26, 10.0f, SkillId::MagusMagicOrb,
            IM_COL32(255, 110, 140, 255),
            731, 489, 333, 740, 1033, 1030, 1.15f
        },
        {
            SkillId::PassBuilderResolve, BranchId::BuilderGolem, 4, SkillKind::Passive,
            "Builder's Resolve", "Passive Bonus",
            "Passive: +35% Skill XP and +3 Bonus Gratitude Hearts for every monster defeated.",
            4, 0, 0.0f, 0, 0.0f, SkillId::MalrothFinisherSurge,
            IM_COL32(255, 215, 105, 255),
            0, 0, 0, 0, 0, 0, 1.0f
        }
    };
    return catalog;
}

const SkillTreeMod::SkillDef* SkillTreeMod::FindSkill(SkillId id) {
    if (id == SkillId::None) return nullptr;
    for (const auto& s : GetCatalog()) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

const char* SkillTreeMod::GetBranchName(BranchId b) {
    switch (b) {
        case BranchId::SwampMonsters:    return "Swamp & Wild";
        case BranchId::FireDragons:      return "Fire & Dragons";
        case BranchId::FrostStorm:       return "Frost & Storm";
        case BranchId::HealslimeSupport: return "Healslime Arts";
        case BranchId::BuilderGolem:     return "Builder & Golem";
        default:                         return "Skills";
    }
}

const char* SkillTreeMod::GetBranchSubtitle(BranchId b) {
    switch (b) {
        case BranchId::SwampMonsters:    return "Maulusc, Bubble Slime, Bodkin & Orc";
        case BranchId::FireDragons:      return "Chimaera, Dancing Flame, Dragon & Rockbomb";
        case BranchId::FrostStorm:       return "Merlusc, Powie Yowie, Badboon & Archdemon";
        case BranchId::HealslimeSupport: return "Healslime, Cureslime & Muddy Hand";
        case BranchId::BuilderGolem:     return "Spinning Slice, Golem, Magus & Malroth";
        default:                         return "DQB2 Native Monster Skills";
    }
}

uint32_t SkillTreeMod::GetBranchColor(BranchId b) {
    switch (b) {
        case BranchId::SwampMonsters:    return IM_COL32(120, 230, 115, 255);
        case BranchId::FireDragons:      return IM_COL32(255, 120, 65, 255);
        case BranchId::FrostStorm:       return IM_COL32(105, 215, 255, 255);
        case BranchId::HealslimeSupport: return IM_COL32(130, 250, 180, 255);
        case BranchId::BuilderGolem:     return IM_COL32(255, 205, 95, 255);
        default:                         return IM_COL32(220, 220, 220, 255);
    }
}

const char* SkillTreeMod::GetCastKeyLabel(int vk) {
    for (const auto& opt : kCastKeyOptions) {
        if (opt.vk == vk) return opt.label;
    }
    return "Key";
}

// ============================================================================
// LIFECYCLE & PERSISTENCE
// ============================================================================

void SkillTreeMod::OnInit(const std::wstring& modsDir) {
    m_modsDir = modsDir;
    m_statePath = modsDir + L"\\skill_tree_state.json";

    // Default starter state: Unlimited SP ON + 4 iconic real monster skills ready on [F2]-[F5]!
    m_unlimitedSp = true;
    m_skillPoints = 999;
    m_totalSpEarned = 999;
    m_unlockedSkills.clear();
    m_unlockedSkills.insert(static_cast<int>(SkillId::SpoilsporeAcidBubble));
    m_unlockedSkills.insert(static_cast<int>(SkillId::ChimaeraFireball));
    m_unlockedSkills.insert(static_cast<int>(SkillId::PowieYowieFrostBreath));
    m_unlockedSkills.insert(static_cast<int>(SkillId::HealslimeHeal));

    LoadState();
    auto st = ComputeStats();
    m_currentMp = st.maxMp;
    DQB2Log::Write("SkillTreeMod v2.3.0: Initialized (Balanced Authentic 3D Monster Skills | Zero-Glider | UnlimitedSP=%d | Unlocked=%zu/%zu)",
                   m_unlimitedSp ? 1 : 0, m_unlockedSkills.size(), GetCatalog().size());
}

void SkillTreeMod::OnEnable() {
    m_prevSwapDown = false;
    for (int i = 0; i < 4; ++i) m_prevCastDown[i] = false;
}

void SkillTreeMod::OnDisable() {
    m_projectiles.clear();
    m_activeDots.clear();
    m_delayedStrikes.clear();
    m_floatingTexts.clear();
}

void SkillTreeMod::LoadConfig(const nlohmann::json& j) {
    if (!j.is_object()) return;
    m_showCombatHud      = j.value("showCombatHud",      m_showCombatHud);
    m_showTargetReticle  = j.value("showTargetReticle",  m_showTargetReticle);
    m_showDamageNumbers  = j.value("showDamageNumbers",  m_showDamageNumbers);
    m_nativeSoundEnabled = j.value("nativeSoundEnabled", m_nativeSoundEnabled);
    m_unlimitedSp        = j.value("unlimitedSp",        m_unlimitedSp);
    m_damageScale        = (std::max)(0.5f, (std::min)(2.0f, j.value("damageScale", 1.0f)));
    m_hudBarAnchor       = (std::max)(0, (std::min)(3, j.value("hudBarAnchor", 0)));
    m_hudBarOffsetY      = (std::max)(-300.0f, (std::min)(300.0f, j.value("hudBarOffsetY", 0.0f)));
    if (m_unlimitedSp && m_skillPoints < 999) m_skillPoints = 999;
    if (j.contains("castKeys") && j["castKeys"].is_array() && j["castKeys"].size() == 4) {
        for (int i = 0; i < 4; ++i) {
            int vk = j["castKeys"][i].get<int>();
            if (vk > 0) m_castKeys[i] = vk;
        }
    }
    m_presetSwapKey = j.value("presetSwapKey", m_presetSwapKey);
}

nlohmann::json SkillTreeMod::SaveConfig() const {
    return {
        { "showCombatHud",      m_showCombatHud },
        { "showTargetReticle",  m_showTargetReticle },
        { "showDamageNumbers",  m_showDamageNumbers },
        { "nativeSoundEnabled", m_nativeSoundEnabled },
        { "unlimitedSp",        m_unlimitedSp },
        { "damageScale",        m_damageScale },
        { "hudBarAnchor",       m_hudBarAnchor },
        { "hudBarOffsetY",      m_hudBarOffsetY },
        { "castKeys",           { m_castKeys[0], m_castKeys[1], m_castKeys[2], m_castKeys[3] } },
        { "presetSwapKey",      m_presetSwapKey }
    };
}

void SkillTreeMod::SaveState() {
    if (m_statePath.empty()) return;
    nlohmann::json j;
    j["schemaVersion"]   = kStateSchemaVersion;
    j["unlimitedSp"]     = m_unlimitedSp;
    j["skillLevel"]      = m_skillLevel;
    j["skillXp"]         = m_skillXp;
    j["skillPoints"]     = m_skillPoints;
    j["totalSpEarned"]   = m_totalSpEarned;
    j["monstersSlain"]   = m_monstersSlain;
    j["skillsCastCount"] = m_skillsCastCount;
    j["lastVanillaLv"]   = m_lastVanillaLv;
    j["activePreset"]    = m_activePreset;

    nlohmann::json unlocked = nlohmann::json::array();
    for (int id : m_unlockedSkills) unlocked.push_back(id);
    j["unlocked"] = unlocked;

    nlohmann::json presets = nlohmann::json::array();
    for (int p = 0; p < 2; ++p) {
        nlohmann::json row = nlohmann::json::array();
        for (int s = 0; s < 4; ++s) row.push_back(static_cast<int>(m_loadout[p][s]));
        presets.push_back(row);
    }
    j["loadout"] = presets;

    std::ofstream out(m_statePath);
    if (out.is_open()) {
        out << j.dump(2);
    }
}

void SkillTreeMod::LoadState() {
    if (m_statePath.empty()) return;
    std::ifstream in(m_statePath);
    if (!in.is_open()) return;
    try {
        nlohmann::json j;
        in >> j;
        if (!j.is_object()) return;

        // Cleanly migrate old v1 (made-up spells) state files to v2 (authentic DQB2 monster skills + Unlimited SP!)
        int schema = j.value("schemaVersion", 1);
        if (schema < kStateSchemaVersion) {
            m_unlimitedSp = true;
            m_skillPoints = 999;
            m_totalSpEarned = 999;
            m_monstersSlain = j.value("monstersSlain", 0);
            m_stateDirty = true;
            DQB2Log::Write("SkillTreeMod: Migrated old v1 state -> v2 (Real DQB2 Monster Skills + Unlimited SP)!");
            return;
        }

        m_unlimitedSp     = j.value("unlimitedSp",     true);
        m_skillLevel      = (std::max)(1, j.value("skillLevel", 1));
        m_skillXp         = (std::max)(0, j.value("skillXp", 0));
        m_skillPoints     = (std::max)(0, j.value("skillPoints", 999));
        m_totalSpEarned   = (std::max)(m_skillPoints, j.value("totalSpEarned", 999));
        m_monstersSlain   = (std::max)(0, j.value("monstersSlain", 0));
        m_skillsCastCount = (std::max)(0, j.value("skillsCastCount", 0));
        m_lastVanillaLv   = (std::max)(0, j.value("lastVanillaLv", 0));
        m_activePreset    = (j.value("activePreset", 0) == 1) ? 1 : 0;
        if (m_unlimitedSp && m_skillPoints < 999) m_skillPoints = 999;

        if (j.contains("unlocked") && j["unlocked"].is_array()) {
            m_unlockedSkills.clear();
            for (const auto& v : j["unlocked"]) {
                int id = v.get<int>();
                if (FindSkill(static_cast<SkillId>(id))) {
                    m_unlockedSkills.insert(id);
                }
            }
        }
        if (m_unlockedSkills.empty()) {
            m_unlockedSkills.insert(static_cast<int>(SkillId::SpoilsporeAcidBubble));
            m_unlockedSkills.insert(static_cast<int>(SkillId::ChimaeraFireball));
            m_unlockedSkills.insert(static_cast<int>(SkillId::PowieYowieFrostBreath));
            m_unlockedSkills.insert(static_cast<int>(SkillId::HealslimeHeal));
        }

        if (j.contains("loadout") && j["loadout"].is_array() && j["loadout"].size() == 2) {
            for (int p = 0; p < 2; ++p) {
                if (!j["loadout"][p].is_array() || j["loadout"][p].size() != 4) continue;
                for (int s = 0; s < 4; ++s) {
                    SkillId sid = static_cast<SkillId>(j["loadout"][p][s].get<int>());
                    const SkillDef* d = FindSkill(sid);
                    m_loadout[p][s] = (d && d->kind == SkillKind::Active && IsUnlocked(sid)) ? sid : SkillId::None;
                }
            }
        }
    } catch (...) {}
}

// ============================================================================
// PROGRESSION, UNLIMITED SP & STATS
// ============================================================================

bool SkillTreeMod::IsUnlocked(SkillId id) const {
    return m_unlockedSkills.count(static_cast<int>(id)) > 0;
}

bool SkillTreeMod::CanUnlock(SkillId id) const {
    const SkillDef* def = FindSkill(id);
    if (!def || IsUnlocked(id)) return false;
    if (m_unlimitedSp) return true; // In Unlimited SP test mode, unlock any skill freely!
    if (m_skillPoints < def->spCost) return false;
    if (def->prereq != SkillId::None && !IsUnlocked(def->prereq)) return false;
    return true;
}

bool SkillTreeMod::UnlockSkill(SkillId id) {
    const SkillDef* def = FindSkill(id);
    if (!def || !CanUnlock(id)) return false;
    if (!m_unlimitedSp) {
        m_skillPoints -= def->spCost;
    } else {
        m_skillPoints = 999;
    }
    m_unlockedSkills.insert(static_cast<int>(id));

    // Auto-place into first open loadout slot if active
    if (def->kind == SkillKind::Active) {
        bool alreadySlotted = false;
        for (int p = 0; p < 2; ++p)
            for (int s = 0; s < 4; ++s)
                if (m_loadout[p][s] == id) alreadySlotted = true;
        if (!alreadySlotted) {
            for (int s = 0; s < 4; ++s) {
                if (m_loadout[m_activePreset][s] == SkillId::None) {
                    m_loadout[m_activePreset][s] = id;
                    alreadySlotted = true;
                    break;
                }
            }
            if (!alreadySlotted) {
                int otherP = 1 - m_activePreset;
                for (int s = 0; s < 4; ++s) {
                    if (m_loadout[otherP][s] == SkillId::None) {
                        m_loadout[otherP][s] = id;
                        break;
                    }
                }
            }
        }
    }

    m_stateDirty = true;
    m_saveDirtyTimer = 0.25f;
    m_battleLog.push_back(std::string("Learned ") + def->name + " (" + def->monsterSource + ")!");
    if (m_battleLog.size() > 30) m_battleLog.erase(m_battleLog.begin());
    return true;
}

void SkillTreeMod::UnlockAllSkills() {
    for (const auto& def : GetCatalog()) {
        m_unlockedSkills.insert(static_cast<int>(def.id));
    }
    if (m_unlimitedSp) m_skillPoints = 999;
    m_stateDirty = true;
    m_saveDirtyTimer = 0.25f;
    m_battleLog.push_back("Unlocked ALL 25 real DQB2 Monster & Combat Skills!");
    if (m_battleLog.size() > 30) m_battleLog.erase(m_battleLog.begin());
}

void SkillTreeMod::RespecAllSkills() {
    int refunded = 0;
    for (int id : m_unlockedSkills) {
        if (const SkillDef* d = FindSkill(static_cast<SkillId>(id))) {
            refunded += d->spCost;
        }
    }
    m_unlockedSkills.clear();
    if (m_unlimitedSp) {
        m_skillPoints = 999;
    } else {
        m_skillPoints += refunded;
        if (m_skillPoints > m_totalSpEarned) m_skillPoints = m_totalSpEarned;
    }
    for (int p = 0; p < 2; ++p)
        for (int s = 0; s < 4; ++s)
            m_loadout[p][s] = SkillId::None;

    m_stateDirty = true;
    m_saveDirtyTimer = 0.25f;
    m_battleLog.push_back("Reset all unlocked skills!");
    if (m_battleLog.size() > 30) m_battleLog.erase(m_battleLog.begin());
}

SkillTreeMod::ComputedStats SkillTreeMod::ComputeStats() const {
    ComputedStats st;
    const int lvBonus = (std::max)(0, m_currentVanillaLv - 1);
    st.maxMp          = 60.0f + static_cast<float>(m_skillLevel - 1) * 4.0f;
    st.mpRegenPerSec  = 3.0f + static_cast<float>(m_skillLevel - 1) * 0.15f;
    st.skillPowerMult = (1.0f + static_cast<float>(m_skillLevel - 1) * 0.04f + static_cast<float>(lvBonus) * 0.03f) * m_damageScale;
    st.healMult       = 1.0f + static_cast<float>(m_skillLevel - 1) * 0.04f + static_cast<float>(lvBonus) * 0.03f;

    if (IsUnlocked(SkillId::PassMonsterHunter)) {
        st.skillPowerMult *= 1.15f;
        st.critChance     += 0.10f;
    }
    if (IsUnlocked(SkillId::PassDragonHeart)) {
        st.maxMp         += 40.0f;
        st.mpRegenPerSec += 2.0f;
    }
    if (IsUnlocked(SkillId::PassStormStride)) {
        st.cooldownMult *= 0.75f;
        st.mpCostMult   *= 0.80f;
    }
    if (IsUnlocked(SkillId::PassHealslimeGrace)) {
        st.killHpHeal    += 5;
        st.killMpRestore += 8;
    }
    if (IsUnlocked(SkillId::PassBuilderResolve)) {
        st.xpMult          += 0.35f;
        st.killBonusHearts += 3;
    }
    return st;
}

int SkillTreeMod::GetEffectiveMpCost(const SkillDef& def, const ComputedStats& st) const {
    if (def.mpCost <= 0) return 0;
    return (std::max)(1, static_cast<int>(std::round(def.mpCost * st.mpCostMult)));
}

float SkillTreeMod::GetEffectiveCooldown(const SkillDef& def, const ComputedStats& st) const {
    return (std::max)(0.25f, def.cooldown * st.cooldownMult);
}

int SkillTreeMod::ComputeSkillDamage(const SkillDef& def, const ComputedStats& st, bool& outCrit) const {
    float critRate = st.critChance;
    if (def.id == SkillId::BodkinBowShot) critRate += 0.15f;
    if (def.id == SkillId::MalrothFinisherSurge) critRate = 1.0f;
    outCrit = (Rand01() < critRate);

    float variance = 0.90f + Rand01() * 0.20f;
    float raw = static_cast<float>(def.basePower) * st.skillPowerMult * variance;
    if (outCrit) raw *= 1.40f;
    return (std::max)(1, static_cast<int>(std::round(raw)));
}

int SkillTreeMod::XpForNextLevel(int level) const {
    return 40 + (level - 1) * 28 + (level - 1) * (level - 1) * 4;
}

void SkillTreeMod::GrantSkillXp(int amount, DQB2Mem::MemoryBridge& mem,
                                float popupX, float popupY, float popupZ, const std::string& sourceName) {
    if (amount <= 0) return;
    auto st = ComputeStats();
    int gained = (std::max)(1, static_cast<int>(std::round(amount * st.xpMult)));
    m_skillXp += gained;

    char xpBuf[64];
    snprintf(xpBuf, sizeof(xpBuf), "+%d Skill XP", gained);
    m_floatingTexts.push_back({ popupX, popupY + 1.8f, popupZ, 0.0f, 1.25f, IM_COL32(125, 235, 255, 255), false, xpBuf });

    bool leveled = false;
    while (m_skillXp >= XpForNextLevel(m_skillLevel)) {
        m_skillXp -= XpForNextLevel(m_skillLevel);
        m_skillLevel++;
        int spGain = (m_skillLevel % 5 == 0) ? 5 : 3;
        if (!m_unlimitedSp) {
            m_skillPoints += spGain;
            m_totalSpEarned += spGain;
        } else {
            m_skillPoints = 999;
        }
        leveled = true;
    }

    if (leveled) {
        auto newSt = ComputeStats();
        m_currentMp = newSt.maxMp;
        const auto& gs = mem.GetSnapshot();
        DQB2Mem::Native3DEffectSpec lvEff;
        lvEff.effectId      = 70;
        lvEff.fallbackId    = 73;
        lvEff.soundId       = m_nativeSoundEnabled ? 1283 : 0;
        lvEff.x = gs.playerX; lvEff.y = gs.playerY + 0.4f; lvEff.z = gs.playerZ;
        lvEff.scale         = 1.6f;
        lvEff.durationSec   = 1.8f;
        lvEff.followPlayer  = true;
        mem.QueueSpawnNative3DEffect(lvEff);

        char lvMsg[128];
        snprintf(lvMsg, sizeof(lvMsg), "SKILL LEVEL UP! Lv.%d", m_skillLevel);
        m_levelUpBannerText = lvMsg;
        m_levelUpBannerSec  = 3.5f;
        m_battleLog.push_back(lvMsg);
        if (m_battleLog.size() > 30) m_battleLog.erase(m_battleLog.begin());
    } else if (!sourceName.empty()) {
        char logBuf[128];
        snprintf(logBuf, sizeof(logBuf), "Defeated %s (+%d Skill XP)", sourceName.c_str(), gained);
        m_battleLog.push_back(logBuf);
        if (m_battleLog.size() > 30) m_battleLog.erase(m_battleLog.begin());
    }

    m_stateDirty = true;
    m_saveDirtyTimer = 1.0f;
}

void SkillTreeMod::AwardMonsterKill(uint16_t monsterId, uint16_t expReward, uint16_t maxHp,
                                    float mx, float my, float mz, DQB2Mem::MemoryBridge& mem) {
    m_monstersSlain++;
    auto st = ComputeStats();

    int baseXp = (expReward > 0) ? static_cast<int>(expReward) : (std::max)(8, static_cast<int>(maxHp) / 3);
    if (baseXp < 10) baseXp = 10;
    const char* mName = DQB2Mem::MemoryBridge::GetMonsterName(monsterId);
    GrantSkillXp(baseXp, mem, mx, my, mz, mName ? mName : "Wild Monster");

    if (st.killHpHeal > 0) mem.QueuePlayerHeal(st.killHpHeal, false);
    if (st.killMpRestore > 0) m_currentMp = (std::min)(st.maxMp, m_currentMp + static_cast<float>(st.killMpRestore));
    if (st.killBonusHearts > 0) mem.AddBuilderHearts(st.killBonusHearts);
}

// ============================================================================
// PER-FRAME TICK & TARGETING
// ============================================================================

void SkillTreeMod::GetBuilderForwardXZ(const DQB2Mem::GameSnapshot& gs, float& outFx, float& outFz, float& outYaw) const {
    if (gs.hasLivePlayerActor && std::isfinite(gs.playerYaw)) {
        outFx = std::sin(gs.playerYaw);
        outFz = std::cos(gs.playerYaw);
        outYaw = gs.playerYaw;
        return;
    }
    outFx = m_cachedMoveFx;
    outFz = m_cachedMoveFz;
    outYaw = std::atan2(outFx, outFz);
}

const DQB2Mem::LiveMonsterInfo* SkillTreeMod::FindBestTargetInFront(
    const DQB2Mem::GameSnapshot& gs, float maxRange, float minDot, bool allowBehindFallback) const {
    if (m_liveMonsters.empty()) return nullptr;
    float fx = 0.0f, fz = 1.0f, yaw = 0.0f;
    GetBuilderForwardXZ(gs, fx, fz, yaw);

    const DQB2Mem::LiveMonsterInfo* bestFront = nullptr;
    float bestFrontScore = 1e9f;
    const DQB2Mem::LiveMonsterInfo* bestAny = nullptr;
    float bestAnyDist = 1e9f;

    for (const auto& m : m_liveMonsters) {
        if (m.curHp == 0) continue;
        float dx = m.x - gs.playerX;
        float dy = m.y - gs.playerY;
        float dz = m.z - gs.playerZ;
        float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (dist > maxRange || std::fabs(dy) > 9.0f) continue;

        float xzLen = std::sqrt(dx * dx + dz * dz);
        float dot = (xzLen > 0.05f) ? ((dx * fx + dz * fz) / xzLen) : 1.0f;

        if (dot >= minDot) {
            float score = dist * (1.55f - 0.55f * dot);
            if (score < bestFrontScore) {
                bestFrontScore = score;
                bestFront = &m;
            }
        }
        if (dist < bestAnyDist) {
            bestAnyDist = dist;
            bestAny = &m;
        }
    }
    if (bestFront) return bestFront;
    return allowBehindFallback ? bestAny : nullptr;
}

void SkillTreeMod::OnTick(float dt, DQB2Mem::MemoryBridge& mem) {
    if (dt < 0.0f) dt = 0.0f;
    if (dt > 0.1f) dt = 0.1f;
    m_animTime += dt;

    const auto& gs = mem.GetSnapshot();
    if (!gs.inGame) {
        mem.SetMonsterScanEnabled(false);
        DQB2Overlay::Set3DCameraCaptureEnabled(false);
        m_liveMonsters.clear();
        m_trackedMonsters.clear();
        m_projectiles.clear();
        m_activeDots.clear();
        m_delayedStrikes.clear();
        m_floatingTexts.clear();
        m_hasLastPlayerHp = false;
        m_hasLastPos = false;
        return;
    }

    mem.SetMonsterScanEnabled(true);
    DQB2Overlay::Set3DCameraCaptureEnabled(true);
    if (m_unlimitedSp && m_skillPoints < 999) m_skillPoints = 999;

    // Track movement direction fallback
    if (m_hasLastPos) {
        float mdx = gs.playerX - m_lastPx;
        float mdz = gs.playerZ - m_lastPz;
        float mlen = std::sqrt(mdx * mdx + mdz * mdz);
        if (mlen > 0.08f && mlen < 4.0f) {
            m_cachedMoveFx = mdx / mlen;
            m_cachedMoveFz = mdz / mlen;
        }
    }
    m_lastPx = gs.playerX;
    m_lastPz = gs.playerZ;
    m_hasLastPos = true;

    // Sync vanilla DQB2 Builder Level-ups into smooth scaling & bonus Skill XP
    if (gs.playerLevel > 0) {
        m_currentVanillaLv = gs.playerLevel;
        if (!m_hasSyncedVanillaLv) {
            m_hasSyncedVanillaLv = true;
            if (m_lastVanillaLv == 0) m_lastVanillaLv = gs.playerLevel;
        } else if (gs.playerLevel > m_lastVanillaLv) {
            int diff = gs.playerLevel - m_lastVanillaLv;
            m_lastVanillaLv = gs.playerLevel;
            GrantSkillXp(diff * 40, mem, gs.playerX, gs.playerY, gs.playerZ, "Builder Level Up");
        }
    }

    // Cooldowns & timers
    for (auto it = m_cooldowns.begin(); it != m_cooldowns.end(); ) {
        it->second -= dt;
        if (it->second <= 0.0f) it = m_cooldowns.erase(it);
        else ++it;
    }
    if (m_levelUpBannerSec > 0.0f)    m_levelUpBannerSec    = (std::max)(0.0f, m_levelUpBannerSec - dt);
    if (m_lastCastFeedbackSec > 0.0f) m_lastCastFeedbackSec = (std::max)(0.0f, m_lastCastFeedbackSec - dt);

    UpdateBuffsAndPassives(dt, mem);
    UpdateMonsterTracking(dt, mem);
    UpdateProjectiles(dt, mem);
    UpdateDotsAndDelayedStrikes(dt, mem);

    // Floating damage numbers
    for (auto it = m_floatingTexts.begin(); it != m_floatingTexts.end(); ) {
        it->age += dt;
        it->y += dt * 1.15f;
        if (it->age >= it->duration) it = m_floatingTexts.erase(it);
        else ++it;
    }

    // Combat hotkeys (ONLY when no ImGui modal/menu is open and game window is focused!)
    if (!DQB2Overlay::ShouldCaptureGameInput() && GetForegroundWindow() != nullptr) {
        bool swapNow = (GetAsyncKeyState(m_presetSwapKey) & 0x8000) != 0;
        if (swapNow && !m_prevSwapDown) {
            m_activePreset = 1 - m_activePreset;
            if (m_nativeSoundEnabled) mem.QueuePlayNativeSound(1292);
            m_lastCastFeedback = (m_activePreset == 0) ? "Switched to Skill Bar 1" : "Switched to Skill Bar 2";
            m_lastCastFeedbackSec = 1.6f;
        }
        m_prevSwapDown = swapNow;

        for (int i = 0; i < 4; ++i) {
            bool down = (GetAsyncKeyState(m_castKeys[i]) & 0x8000) != 0;
            if (down && !m_prevCastDown[i]) {
                TryCastSlot(i, mem);
            }
            m_prevCastDown[i] = down;
        }
    } else {
        m_prevSwapDown = false;
        for (int i = 0; i < 4; ++i) m_prevCastDown[i] = false;
    }

    // Periodic save
    if (m_stateDirty) {
        m_saveDirtyTimer -= dt;
        if (m_saveDirtyTimer <= 0.0f) {
            m_stateDirty = false;
            SaveState();
        }
    }
}

void SkillTreeMod::UpdateBuffsAndPassives(float dt, DQB2Mem::MemoryBridge& mem) {
    auto st = ComputeStats();
    const auto& gs = mem.GetSnapshot();

    m_currentMp = (std::min)(st.maxMp, m_currentMp + st.mpRegenPerSec * dt);

    if (m_blessingRemaining > 0.0f) {
        m_blessingRemaining = (std::max)(0.0f, m_blessingRemaining - dt);
        m_blessingHealAccum += dt;
        if (m_blessingHealAccum >= 2.5f) {
            m_blessingHealAccum = 0.0f;
            mem.QueuePlayerHeal(2, false);
        }
    }

    // Healslime Blessing 30% damage mitigation
    if (gs.playerHp > 0 && gs.playerMaxHp > 0) {
        if (m_hasLastPlayerHp && gs.playerHp < m_lastPlayerHp && m_blessingRemaining > 0.0f) {
            int taken = static_cast<int>(m_lastPlayerHp - gs.playerHp);
            int refund = static_cast<int>(std::round(taken * 0.30f));
            if (refund > 0) mem.QueuePlayerHeal(refund, false);
        }
        m_lastPlayerHp = gs.playerHp;
        m_hasLastPlayerHp = true;
    }
}

void SkillTreeMod::UpdateMonsterTracking(float dt, DQB2Mem::MemoryBridge& mem) {
    (void)dt;
    m_liveMonsters = mem.GetLiveMonsters();

    // 1) Process confirmed hits/kills returned from SimThread
    auto results = mem.ConsumeCombatResults();
    for (const auto& r : results) {
        char buf[64];
        if (!r.tagText.empty()) {
            snprintf(buf, sizeof(buf), "%s %d%s", r.tagText.c_str(), r.dealtDmg, r.isCrit ? "!" : "");
        } else {
            snprintf(buf, sizeof(buf), "%d%s", r.dealtDmg, r.isCrit ? "!" : "");
        }
        uint32_t col = r.tagColor ? r.tagColor : (r.isCrit ? IM_COL32(255, 225, 80, 255) : IM_COL32(255, 255, 255, 255));
        m_floatingTexts.push_back({ r.x, r.y + 1.5f, r.z, 0.0f, 1.15f, col, r.isCrit, buf });

        auto& tm = m_trackedMonsters[r.actorPtr];
        tm.monsterId = r.monsterId;
        tm.lastHp    = r.hpAfter;
        tm.expReward = r.expReward;
        tm.x = r.x; tm.y = r.y; tm.z = r.z;
        tm.lastSeenSec = m_animTime;
        tm.damagedRecently = true;

        if (r.killed && !tm.creditedKill) {
            tm.creditedKill = true;
            AwardMonsterKill(r.monsterId, r.expReward, tm.maxHp ? tm.maxHp : 30, r.x, r.y, r.z, mem);
        }
    }

    // 2) Track live wild monsters so vanilla sword kills ALSO award Skill XP!
    const auto& gs = mem.GetSnapshot();
    std::set<uintptr_t> seenNow;
    for (const auto& m : m_liveMonsters) {
        seenNow.insert(m.actorPtr);
        auto it = m_trackedMonsters.find(m.actorPtr);
        if (it == m_trackedMonsters.end()) {
            TrackedMonster tm;
            tm.monsterId   = m.monsterId;
            tm.lastHp      = m.curHp;
            tm.maxHp       = m.maxHp;
            tm.expReward   = m.expReward;
            tm.x = m.x; tm.y = m.y; tm.z = m.z;
            tm.lastSeenSec = m_animTime;
            m_trackedMonsters[m.actorPtr] = tm;
        } else {
            auto& tm = it->second;
            if (m.curHp < tm.lastHp) tm.damagedRecently = true;
            if (m.curHp == 0 && tm.lastHp > 0 && !tm.creditedKill) {
                tm.creditedKill = true;
                AwardMonsterKill(m.monsterId, m.expReward, m.maxHp, m.x, m.y, m.z, mem);
            }
            tm.monsterId   = m.monsterId;
            tm.lastHp      = m.curHp;
            tm.maxHp       = m.maxHp;
            tm.expReward   = m.expReward;
            tm.x = m.x; tm.y = m.y; tm.z = m.z;
            tm.lastSeenSec = m_animTime;
        }
    }

    // 3) Credit monsters that despawned right after taking damage near the Builder
    for (auto it = m_trackedMonsters.begin(); it != m_trackedMonsters.end(); ) {
        if (seenNow.count(it->first)) {
            ++it;
            continue;
        }
        float dx = it->second.x - gs.playerX;
        float dz = it->second.z - gs.playerZ;
        bool nearPlayer = (dx * dx + dz * dz) < (34.0f * 34.0f);
        if (it->second.damagedRecently && !it->second.creditedKill && nearPlayer &&
            (m_animTime - it->second.lastSeenSec) > 0.25f) {
            it->second.creditedKill = true;
            AwardMonsterKill(it->second.monsterId, it->second.expReward, it->second.maxHp,
                             it->second.x, it->second.y, it->second.z, mem);
            it = m_trackedMonsters.erase(it);
        } else if ((m_animTime - it->second.lastSeenSec) > 4.0f) {
            it = m_trackedMonsters.erase(it);
        } else {
            ++it;
        }
    }
}

void SkillTreeMod::UpdateProjectiles(float dt, DQB2Mem::MemoryBridge& mem) {
    for (auto it = m_projectiles.begin(); it != m_projectiles.end(); ) {
        it->age += dt;
        if (it->age >= it->maxAge) {
            if (it->effectTagId) mem.QueueStopNative3DEffect(it->effectTagId, false);
            it = m_projectiles.erase(it);
            continue;
        }

        // Optional smooth homing for Magus Magic Orb (also curves its live LP 3D effect toward target!)
        bool steered = false;
        if (it->homing && it->targetPtr != 0) {
            for (const auto& m : m_liveMonsters) {
                if (m.actorPtr == it->targetPtr && m.curHp > 0) {
                    float dx = m.x - it->x;
                    float dy = (m.y + 0.85f) - it->y;
                    float dz = m.z - it->z;
                    float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                    if (dist > 0.25f) {
                        float spd = std::sqrt(it->vx * it->vx + it->vy * it->vy + it->vz * it->vz);
                        if (spd < 10.0f) spd = 18.0f;
                        it->vx = (dx / dist) * spd;
                        it->vy = (dy / dist) * spd;
                        it->vz = (dz / dist) * spd;
                        steered = true;
                    }
                    break;
                }
            }
        }

        it->x += it->vx * dt;
        it->y += it->vy * dt;
        it->z += it->vz * dt;
        if (steered && it->effectTagId != 0) {
            float dirYaw = std::atan2(it->vx, it->vz);
            mem.QueueUpdateNative3DEffectPos(it->effectTagId, it->x, it->y, it->z, dirYaw);
        }

        bool impacted = false;
        for (const auto& m : m_liveMonsters) {
            if (m.curHp == 0 || it->hitSet.count(m.actorPtr)) continue;
            float dx = m.x - it->x;
            float dy = (m.y + 0.85f) - it->y;
            float dz = m.z - it->z;
            float distSq = dx * dx + dy * dy + dz * dz;
            if (distSq <= (it->hitRadius * it->hitRadius)) {
                it->hitSet.insert(m.actorPtr);
                float xz = std::sqrt(it->vx * it->vx + it->vz * it->vz);
                float kdx = (xz > 0.05f) ? (it->vx / xz) : 0.0f;
                float kdz = (xz > 0.05f) ? (it->vz / xz) : 0.0f;

                mem.QueueMonsterDamage(m.actorPtr, it->damage, kdx, kdz,
                                       it->knockBlocks, it->stunSec, it->isCrit,
                                       it->tagColor, it->tagText);

                if (it->applyDot && it->dotDmg > 0) {
                    m_activeDots.push_back({ m.actorPtr, it->dotDuration, 1.0f, it->dotDmg,
                                             it->dotColor, it->impactEffectId, it->dotLabel });
                }

                // Spawn REAL native 3D impact burst + sound right on the hit monster!
                if (it->impactEffectId != 0 || it->impactSoundId != 0) {
                    DQB2Mem::Native3DEffectSpec imp;
                    imp.effectId    = it->impactEffectId;
                    imp.fallbackId  = 105;
                    imp.fallback2Id = 70;
                    imp.soundId     = m_nativeSoundEnabled ? it->impactSoundId : 0;
                    imp.x = m.x; imp.y = m.y + 0.85f; imp.z = m.z;
                    imp.scale       = it->impactScale;
                    imp.durationSec = 0.85f;
                    mem.QueueSpawnNative3DEffect(imp);
                }

                // Optional splash AoE (e.g. Chimaera Fireball / Spoilspore Acid Bubble)
                if (it->splashRadius > 0.2f) {
                    float srSq = it->splashRadius * it->splashRadius;
                    int splashDmg = (std::max)(1, static_cast<int>(it->damage * 0.6f));
                    for (const auto& m2 : m_liveMonsters) {
                        if (m2.curHp == 0 || m2.actorPtr == m.actorPtr || it->hitSet.count(m2.actorPtr)) continue;
                        float sdx = m2.x - m.x;
                        float sdy = m2.y - m.y;
                        float sdz = m2.z - m.z;
                        if ((sdx * sdx + sdy * sdy + sdz * sdz) <= srSq) {
                            it->hitSet.insert(m2.actorPtr);
                            mem.QueueMonsterDamage(m2.actorPtr, splashDmg, kdx, kdz,
                                                   it->knockBlocks * 0.5f, it->stunSec * 0.5f, false,
                                                   it->tagColor, it->tagText);
                            if (it->applyDot && it->dotDmg > 0) {
                                m_activeDots.push_back({ m2.actorPtr, it->dotDuration, 1.0f, it->dotDmg,
                                                         it->dotColor, 0, it->dotLabel });
                            }
                        }
                    }
                }

                if (!it->piercing) {
                    impacted = true;
                    break;
                }
            }
        }

        if (impacted) {
            if (it->effectTagId) mem.QueueStopNative3DEffect(it->effectTagId, false);
            it = m_projectiles.erase(it);
        } else {
            ++it;
        }
    }
}

void SkillTreeMod::UpdateDotsAndDelayedStrikes(float dt, DQB2Mem::MemoryBridge& mem) {
    // Active Acid Burn / Poison / Fire DoTs
    for (auto it = m_activeDots.begin(); it != m_activeDots.end(); ) {
        it->remaining -= dt;
        it->tickTimer -= dt;
        if (it->remaining <= 0.0f) {
            it = m_activeDots.erase(it);
            continue;
        }
        if (it->tickTimer <= 0.0f) {
            it->tickTimer = 1.15f;
            bool alive = false;
            float mx = 0.0f, my = 0.0f, mz = 0.0f;
            for (const auto& m : m_liveMonsters) {
                if (m.actorPtr == it->actorPtr && m.curHp > 0) {
                    alive = true;
                    mx = m.x; my = m.y; mz = m.z;
                    break;
                }
            }
            if (!alive) {
                it = m_activeDots.erase(it);
                continue;
            }
            mem.QueueMonsterDamage(it->actorPtr, it->dmgPerTick, 0.0f, 0.0f, 0.0f, 0.0f, false, it->color, it->label);
            if (it->tickEffectId != 0) {
                DQB2Mem::Native3DEffectSpec dotEff;
                dotEff.effectId    = it->tickEffectId;
                dotEff.fallbackId  = 442;
                dotEff.fallback2Id = 105;
                dotEff.x = mx; dotEff.y = my + 0.75f; dotEff.z = mz;
                dotEff.scale       = 0.72f;
                dotEff.durationSec = 0.65f;
                mem.QueueSpawnNative3DEffect(dotEff);
            }
        }
        ++it;
    }

    // Delayed sequential native 3D strikes (Archdemon Storm Strike)
    for (auto it = m_delayedStrikes.begin(); it != m_delayedStrikes.end(); ) {
        it->delay -= dt;
        if (it->delay <= 0.0f) {
            float tx = it->fallbackX, ty = it->fallbackY, tz = it->fallbackZ;
            bool found = false;
            for (const auto& m : m_liveMonsters) {
                if (m.actorPtr == it->targetPtr && m.curHp > 0) {
                    tx = m.x; ty = m.y; tz = m.z;
                    found = true;
                    break;
                }
            }
            DQB2Mem::Native3DEffectSpec bolt;
            bolt.effectId    = it->effectId;
            bolt.fallbackId  = it->fallbackEffId;
            bolt.fallback2Id = 471;
            bolt.soundId     = m_nativeSoundEnabled ? it->soundId : 0;
            bolt.x = tx; bolt.y = ty + 0.4f; bolt.z = tz;
            bolt.scale       = it->effectScale;
            bolt.durationSec = 0.95f;
            mem.QueueSpawnNative3DEffect(bolt);

            // Layered crisp 1S electric shock impact right on the struck spot!
            DQB2Mem::Native3DEffectSpec shock;
            shock.effectId    = 85;
            shock.fallbackId  = 105;
            shock.x = tx; shock.y = ty + 0.85f; shock.z = tz;
            shock.scale       = it->effectScale * 0.95f;
            shock.durationSec = 0.8f;
            mem.QueueSpawnNative3DEffect(shock);

            if (found) {
                mem.QueueMonsterDamage(it->targetPtr, it->damage, 0.0f, 0.0f, 0.8f, it->stunSec,
                                       it->isCrit, it->tagColor, it->tag);
            }
            it = m_delayedStrikes.erase(it);
        } else {
            ++it;
        }
    }
}

// ============================================================================
// CASTING REAL IN-GAME DQB2 MONSTER SKILLS (100% NATIVE 3D EFFECTS + SOUNDS!)
// ============================================================================

bool SkillTreeMod::TryCastSlot(int slotIdx, DQB2Mem::MemoryBridge& mem) {
    if (slotIdx < 0 || slotIdx >= 4) return false;
    SkillId id = m_loadout[m_activePreset][slotIdx];
    if (id == SkillId::None) {
        m_lastCastFeedback = "No skill equipped in that slot - open [L] to equip!";
        m_lastCastFeedbackSec = 1.8f;
        return false;
    }
    return CastSkill(id, mem);
}

bool SkillTreeMod::CastSkill(SkillId id, DQB2Mem::MemoryBridge& mem) {
    const SkillDef* def = FindSkill(id);
    if (!def || def->kind != SkillKind::Active) return false;
    if (!IsUnlocked(id)) {
        m_lastCastFeedback = "Unlock this skill in [L] first!";
        m_lastCastFeedbackSec = 1.8f;
        return false;
    }

    auto cdIt = m_cooldowns.find(static_cast<int>(id));
    if (cdIt != m_cooldowns.end() && cdIt->second > 0.05f) {
        char buf[96];
        snprintf(buf, sizeof(buf), "%s recharging (%.1fs)", def->name, cdIt->second);
        m_lastCastFeedback = buf;
        m_lastCastFeedbackSec = 1.2f;
        return false;
    }

    auto st = ComputeStats();
    int mpCost = GetEffectiveMpCost(*def, st);
    if (!m_unlimitedSp && m_currentMp < static_cast<float>(mpCost)) {
        char buf[96];
        snprintf(buf, sizeof(buf), "Not enough MP for %s (need %d)", def->name, mpCost);
        m_lastCastFeedback = buf;
        m_lastCastFeedbackSec = 1.4f;
        return false;
    }

    const auto& gs = mem.GetSnapshot();
    float fx = 0.0f, fz = 1.0f, yaw = 0.0f;
    GetBuilderForwardXZ(gs, fx, fz, yaw);

    if (!m_unlimitedSp) {
        m_currentMp = (std::max)(0.0f, m_currentMp - static_cast<float>(mpCost));
    } else {
        // Gentle visual MP dip & rapid recovery in Unlimited SP test mode so you can spam-test every skill!
        m_currentMp = (std::max)(st.maxMp * 0.45f, m_currentMp - static_cast<float>(mpCost) * 0.4f);
    }
    m_cooldowns[static_cast<int>(id)] = GetEffectiveCooldown(*def, st);
    m_skillsCastCount++;

    const float startX = gs.playerX + fx * 1.15f;
    const float startY = gs.playerY + 1.05f;
    const float startZ = gs.playerZ + fz * 1.15f;

    auto launchProjectile = [&](float speed, float yawOffset, float hitRad, float splashRad,
                                float knock, float stun, bool piercing, bool homing,
                                bool applyDot, int dotDmg, float dotDur, uint32_t dotCol, const char* dotLbl,
                                const char* tagTxt) {
        float dirYaw = yaw + yawOffset;
        float dfx = std::sin(dirYaw);
        float dfz = std::cos(dirYaw);
        float dfy = 0.0f;
        uintptr_t aimPtr = 0;

        if (std::fabs(yawOffset) < 0.02f) {
            if (const auto* tgt = FindBestTargetInFront(gs, def->range, 0.25f, false)) {
                aimPtr = tgt->actorPtr;
                float dx = tgt->x - startX;
                float dy = (tgt->y + 0.85f) - startY;
                float dz = tgt->z - startZ;
                float len = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (len > 0.25f) {
                    dfx = dx / len; dfy = dy / len; dfz = dz / len;
                    dirYaw = std::atan2(dfx, dfz);
                }
            }
        }

        bool crit = false;
        int dmg = ComputeSkillDamage(*def, st, crit);
        float maxAge = (std::max)(0.7f, def->range / speed);

        DQB2Mem::Native3DEffectSpec eff;
        eff.effectId    = def->nativeEffectId;
        eff.fallbackId  = def->fallbackEffectId;
        eff.fallback2Id = def->globalFallbackId;
        eff.soundId     = (m_nativeSoundEnabled && std::fabs(yawOffset) < 0.02f) ? def->nativeSoundId : 0;
        eff.x = startX; eff.y = startY; eff.z = startZ;
        eff.vx = dfx * speed; eff.vy = dfy * speed; eff.vz = dfz * speed;
        eff.yaw         = dirYaw;
        eff.scale       = def->effectScale;
        eff.durationSec = maxAge;
        uint64_t tagId  = mem.QueueSpawnNative3DEffect(eff);

        NativeProjectile p;
        p.skill          = id;
        p.effectTagId    = tagId;
        p.targetPtr      = aimPtr;
        p.homing         = homing;
        p.piercing       = piercing;
        p.x = startX; p.y = startY; p.z = startZ;
        p.vx = dfx * speed; p.vy = dfy * speed; p.vz = dfz * speed;
        p.maxAge         = maxAge;
        p.hitRadius      = hitRad;
        p.splashRadius   = splashRad;
        p.damage         = dmg;
        p.isCrit         = crit;
        p.knockBlocks    = knock;
        p.stunSec        = stun;
        p.applyDot       = applyDot;
        p.dotDmg         = dotDmg;
        p.dotDuration    = dotDur;
        p.dotColor       = dotCol;
        p.dotLabel       = dotLbl ? dotLbl : "";
        p.impactEffectId = def->impactEffectId;
        p.impactSoundId  = def->impactSoundId;
        p.impactScale    = def->effectScale * 1.05f;
        p.tagColor       = def->accentColor;
        p.tagText        = tagTxt ? tagTxt : "";
        m_projectiles.push_back(std::move(p));
    };

    switch (id) {
        case SkillId::SpoilsporeAcidBubble:
            launchProjectile(15.5f, 0.0f, 1.55f, 2.8f, 0.8f, 0.0f, false, false,
                             true, (std::max)(1, static_cast<int>(std::round(2.0f * st.skillPowerMult))), 5.0f,
                             IM_COL32(130, 240, 100, 255), "Acid", "Acid");
            break;

        case SkillId::BubbleSlimePoisonCloud: {
            // Spawn 4 lingering LP toxic mire rings around Builder + central 1S caustic splash!
            for (int k = 0; k < 4; ++k) {
                float a = yaw + k * (kPi * 0.5f);
                DQB2Mem::Native3DEffectSpec eff;
                eff.effectId    = def->nativeEffectId;
                eff.fallbackId  = def->fallbackEffectId;
                eff.fallback2Id = def->globalFallbackId;
                eff.soundId     = (k == 0 && m_nativeSoundEnabled) ? def->nativeSoundId : 0;
                eff.x = gs.playerX + std::sin(a) * 2.4f;
                eff.y = gs.playerY + 0.55f;
                eff.z = gs.playerZ + std::cos(a) * 2.4f;
                eff.scale       = def->effectScale;
                eff.durationSec = 1.85f;
                mem.QueueSpawnNative3DEffect(eff);
            }
            {
                DQB2Mem::Native3DEffectSpec burst;
                burst.effectId   = def->impactEffectId;
                burst.fallbackId = 807;
                burst.x = gs.playerX; burst.y = gs.playerY + 0.7f; burst.z = gs.playerZ;
                burst.scale      = def->effectScale;
                mem.QueueSpawnNative3DEffect(burst);
            }
            float rSq = def->range * def->range;
            int dotD = (std::max)(2, static_cast<int>(std::round(3.0f * st.skillPowerMult)));
            for (const auto& m : m_liveMonsters) {
                if (m.curHp == 0) continue;
                float dx = m.x - gs.playerX, dy = m.y - gs.playerY, dz = m.z - gs.playerZ;
                if ((dx * dx + dy * dy + dz * dz) <= rSq) {
                    bool crit = false;
                    int dmg = ComputeSkillDamage(*def, st, crit);
                    mem.QueueMonsterDamage(m.actorPtr, dmg, 0.0f, 0.0f, 0.4f, 0.0f, crit, def->accentColor, "Poison");
                    m_activeDots.push_back({ m.actorPtr, 6.0f, 1.0f, dotD, def->accentColor, def->impactEffectId, "Poison" });
                }
            }
            break;
        }

        case SkillId::BodkinBowShot:
            launchProjectile(28.0f, 0.0f, 1.35f, 0.0f, 1.1f, 0.0f, true, false,
                             false, 0, 0.0f, 0, "", "Shot");
            break;

        case SkillId::OrcHeavySmash: {
            float cx = gs.playerX + fx * 3.0f;
            float cz = gs.playerZ + fz * 3.0f;
            DQB2Mem::Native3DEffectSpec eff;
            eff.effectId    = def->nativeEffectId;
            eff.fallbackId  = def->fallbackEffectId;
            eff.fallback2Id = def->globalFallbackId;
            eff.soundId     = m_nativeSoundEnabled ? def->nativeSoundId : 0;
            eff.x = cx; eff.y = gs.playerY + 0.45f; eff.z = cz;
            eff.yaw         = yaw;
            eff.scale       = def->effectScale;
            eff.durationSec = 1.25f;
            mem.QueueSpawnNative3DEffect(eff);

            // Layered non-smoke impact flare (1S 261 + 105)!
            DQB2Mem::Native3DEffectSpec ring;
            ring.effectId   = def->impactEffectId;
            ring.fallbackId = 105;
            ring.x = cx; ring.y = gs.playerY + 0.55f; ring.z = cz;
            ring.yaw        = yaw;
            ring.scale      = def->effectScale * 1.15f;
            mem.QueueSpawnNative3DEffect(ring);

            float rSq = 5.5f * 5.5f;
            for (const auto& m : m_liveMonsters) {
                if (m.curHp == 0) continue;
                float dx = m.x - cx, dy = m.y - gs.playerY, dz = m.z - cz;
                if ((dx * dx + dy * dy + dz * dz) <= rSq) {
                    bool crit = false;
                    int dmg = ComputeSkillDamage(*def, st, crit);
                    float d = (std::max)(0.1f, std::sqrt(dx * dx + dz * dz));
                    mem.QueueMonsterDamage(m.actorPtr, dmg, dx / d, dz / d, 2.5f, 2.0f, crit, def->accentColor, "Smash");
                }
            }
            break;
        }

        case SkillId::ChimaeraFireball:
            launchProjectile(20.0f, 0.0f, 1.55f, 2.8f, 1.2f, 0.0f, false, false,
                             true, (std::max)(1, static_cast<int>(std::round(2.0f * st.skillPowerMult))), 4.0f,
                             IM_COL32(255, 130, 60, 255), "Burn", "Fire");
            break;

        case SkillId::DancingFlameRing: {
            for (int k = 0; k < 6; ++k) {
                float a = yaw + k * (2.0f * kPi / 6.0f);
                DQB2Mem::Native3DEffectSpec eff;
                eff.effectId    = def->nativeEffectId;
                eff.fallbackId  = def->fallbackEffectId;
                eff.fallback2Id = def->globalFallbackId;
                eff.soundId     = (k == 0 && m_nativeSoundEnabled) ? def->nativeSoundId : 0;
                eff.x = gs.playerX + std::sin(a) * 2.8f;
                eff.y = gs.playerY + 0.45f;
                eff.z = gs.playerZ + std::cos(a) * 2.8f;
                eff.yaw         = a;
                eff.scale       = def->effectScale;
                eff.durationSec = 1.5f;
                mem.QueueSpawnNative3DEffect(eff);
            }
            {
                DQB2Mem::Native3DEffectSpec flare;
                flare.effectId   = def->impactEffectId;
                flare.fallbackId = 442;
                flare.x = gs.playerX; flare.y = gs.playerY + 0.6f; flare.z = gs.playerZ;
                flare.scale      = 1.1f;
                mem.QueueSpawnNative3DEffect(flare);
            }
            float rSq = def->range * def->range;
            for (const auto& m : m_liveMonsters) {
                if (m.curHp == 0) continue;
                float dx = m.x - gs.playerX, dy = m.y - gs.playerY, dz = m.z - gs.playerZ;
                if ((dx * dx + dy * dy + dz * dz) <= rSq) {
                    bool crit = false;
                    int dmg = ComputeSkillDamage(*def, st, crit);
                    float d = (std::max)(0.1f, std::sqrt(dx * dx + dz * dz));
                    mem.QueueMonsterDamage(m.actorPtr, dmg, dx / d, dz / d, 1.6f, 0.0f, crit, def->accentColor, "Flame");
                }
            }
            break;
        }

        case SkillId::DragonFireBreath: {
            // Sweeping 3-stream Green Dragon LP flame torrent across a wide frontal cone!
            const float angles[3] = { -0.26f, 0.0f, 0.26f };
            for (int k = 0; k < 3; ++k) {
                float a = yaw + angles[k];
                DQB2Mem::Native3DEffectSpec eff;
                eff.effectId    = def->nativeEffectId;
                eff.fallbackId  = def->fallbackEffectId;
                eff.fallback2Id = def->globalFallbackId;
                eff.soundId     = (k == 1 && m_nativeSoundEnabled) ? def->nativeSoundId : 0;
                eff.x = startX; eff.y = startY; eff.z = startZ;
                eff.vx = std::sin(a) * 13.5f;
                eff.vz = std::cos(a) * 13.5f;
                eff.yaw         = a;
                eff.scale       = def->effectScale;
                eff.durationSec = 1.0f;
                mem.QueueSpawnNative3DEffect(eff);
            }
            int burnD = (std::max)(2, static_cast<int>(std::round(3.0f * st.skillPowerMult)));
            for (const auto& m : m_liveMonsters) {
                if (m.curHp == 0) continue;
                float dx = m.x - gs.playerX, dy = m.y - gs.playerY, dz = m.z - gs.playerZ;
                float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (dist > def->range || std::fabs(dy) > 4.5f) continue;
                float xz = (std::max)(0.05f, std::sqrt(dx * dx + dz * dz));
                float dot = (dx * fx + dz * fz) / xz;
                if (dot >= 0.45f) {
                    bool crit = false;
                    int dmg = ComputeSkillDamage(*def, st, crit);
                    mem.QueueMonsterDamage(m.actorPtr, dmg, fx, fz, 1.8f, 0.0f, crit, def->accentColor, "Breath");
                    m_activeDots.push_back({ m.actorPtr, 4.5f, 1.0f, burnD, def->accentColor, 442, "Burn" });
                    DQB2Mem::Native3DEffectSpec hitB;
                    hitB.effectId   = def->impactEffectId;
                    hitB.fallbackId = 442;
                    hitB.x = m.x; hitB.y = m.y + 0.8f; hitB.z = m.z;
                    hitB.scale      = 1.05f;
                    mem.QueueSpawnNative3DEffect(hitB);
                }
            }
            break;
        }

        case SkillId::RockbombDetonation: {
            // Rockbomb's EXACT Pack 23 core (LP 835) + colossal explosion (1S 836) + outer fire bursts (1S 442)!
            {
                DQB2Mem::Native3DEffectSpec core;
                core.effectId    = def->impactEffectId; // 835 LP fiery bomb core
                core.fallbackId  = 511;
                core.x = gs.playerX; core.y = gs.playerY + 0.7f; core.z = gs.playerZ;
                core.scale       = 1.15f;
                core.durationSec = 0.95f;
                mem.QueueSpawnNative3DEffect(core);
            }
            {
                DQB2Mem::Native3DEffectSpec blast;
                blast.effectId    = def->nativeEffectId; // 836 1S Rockbomb explosion
                blast.fallbackId  = def->fallbackEffectId;
                blast.fallback2Id = def->globalFallbackId;
                blast.soundId     = m_nativeSoundEnabled ? def->nativeSoundId : 0;
                blast.x = gs.playerX; blast.y = gs.playerY + 0.75f; blast.z = gs.playerZ;
                blast.scale       = def->effectScale;
                mem.QueueSpawnNative3DEffect(blast);
            }
            for (int k = 0; k < 4; ++k) {
                float a = yaw + k * (kPi * 0.5f) + 0.4f;
                DQB2Mem::Native3DEffectSpec outer;
                outer.effectId   = 442;
                outer.fallbackId = 192;
                outer.x = gs.playerX + std::sin(a) * 3.0f;
                outer.y = gs.playerY + 0.6f;
                outer.z = gs.playerZ + std::cos(a) * 3.0f;
                outer.scale      = 1.05f;
                mem.QueueSpawnNative3DEffect(outer);
            }

            float rSq = def->range * def->range;
            for (const auto& m : m_liveMonsters) {
                if (m.curHp == 0) continue;
                float dx = m.x - gs.playerX, dy = m.y - gs.playerY, dz = m.z - gs.playerZ;
                if ((dx * dx + dy * dy + dz * dz) <= rSq) {
                    bool crit = false;
                    int dmg = ComputeSkillDamage(*def, st, crit);
                    float d = (std::max)(0.1f, std::sqrt(dx * dx + dz * dz));
                    mem.QueueMonsterDamage(m.actorPtr, dmg, dx / d, dz / d, 4.2f, 1.2f, crit, def->accentColor, "Blast");
                }
            }
            break;
        }

        case SkillId::MerluscBubbleVolley: {
            const float spread[3] = { -0.22f, 0.0f, 0.22f };
            for (int k = 0; k < 3; ++k) {
                launchProjectile(18.0f, spread[k], 1.45f, 0.0f, 1.6f, 0.0f, false, false,
                                 false, 0, 0.0f, 0, "", "Bubble");
            }
            break;
        }

        case SkillId::PowieYowieFrostBreath: {
            // 1) Three moving 3D frost-crystal streams (LP 125) sweeping across the frontal cone!
            const float angles[3] = { -0.22f, 0.0f, 0.22f };
            for (int k = 0; k < 3; ++k) {
                float a = yaw + angles[k];
                DQB2Mem::Native3DEffectSpec eff;
                eff.effectId    = def->nativeEffectId; // 125 LP moving frost stream
                eff.fallbackId  = def->fallbackEffectId;
                eff.fallback2Id = def->globalFallbackId;
                eff.soundId     = (k == 1 && m_nativeSoundEnabled) ? def->nativeSoundId : 0;
                eff.x = startX; eff.y = startY - 0.1f; eff.z = startZ;
                eff.vx = std::sin(a) * 13.0f;
                eff.vz = std::cos(a) * 13.0f;
                eff.yaw         = a;
                eff.scale       = def->effectScale;
                eff.durationSec = 1.0f;
                mem.QueueSpawnNative3DEffect(eff);
            }
            // 2) Three bold staggered 1S Frost bursts forward (Powie Yowie m21 [514] + Ice Burst [383] + Crystal Shatter [498])
            //    so the icy cone is 100% crisp and unmistakable on every cast!
            const uint32_t cone1sIds[3]  = { 514, 383, 498 };
            const float    coneDists[3]  = { 2.4f, 5.2f, 8.0f };
            for (int k = 0; k < 3; ++k) {
                DQB2Mem::Native3DEffectSpec frostWave;
                frostWave.effectId    = cone1sIds[k];
                frostWave.fallbackId  = 383;
                frostWave.fallback2Id = 352;
                frostWave.x = gs.playerX + fx * coneDists[k];
                frostWave.y = gs.playerY + 0.75f;
                frostWave.z = gs.playerZ + fz * coneDists[k];
                frostWave.yaw         = yaw;
                frostWave.scale       = 1.15f;
                mem.QueueSpawnNative3DEffect(frostWave);
            }
            for (const auto& m : m_liveMonsters) {
                if (m.curHp == 0) continue;
                float dx = m.x - gs.playerX, dy = m.y - gs.playerY, dz = m.z - gs.playerZ;
                float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (dist > def->range || std::fabs(dy) > 4.5f) continue;
                float xz = (std::max)(0.05f, std::sqrt(dx * dx + dz * dz));
                if (((dx * fx + dz * fz) / xz) >= 0.40f) {
                    bool crit = false;
                    int dmg = ComputeSkillDamage(*def, st, crit);
                    mem.QueueMonsterDamage(m.actorPtr, dmg, fx, fz, 0.6f, 2.5f, crit, def->accentColor, "Frozen");
                    DQB2Mem::Native3DEffectSpec ice;
                    ice.effectId   = 352; // Crisp 1S Ice Crystal Shatter on frozen monster
                    ice.fallbackId = 383;
                    ice.x = m.x; ice.y = m.y + 0.8f; ice.z = m.z;
                    ice.scale      = 1.15f;
                    mem.QueueSpawnNative3DEffect(ice);
                }
            }
            break;
        }

        case SkillId::BadboonGaleGust:
            launchProjectile(19.0f, 0.0f, 2.2f, 0.0f, 3.2f, 0.8f, true, false,
                             false, 0, 0.0f, 0, "", "Gale");
            break;

        case SkillId::ArchdemonStormStrike: {
            std::vector<const DQB2Mem::LiveMonsterInfo*> targets;
            float rSq = def->range * def->range;
            for (const auto& m : m_liveMonsters) {
                if (m.curHp == 0) continue;
                float dx = m.x - gs.playerX, dy = m.y - gs.playerY, dz = m.z - gs.playerZ;
                if ((dx * dx + dy * dy + dz * dz) <= rSq) targets.push_back(&m);
            }
            std::sort(targets.begin(), targets.end(), [&](const auto* a, const auto* b) {
                float da = (a->x - gs.playerX) * (a->x - gs.playerX) + (a->z - gs.playerZ) * (a->z - gs.playerZ);
                float db = (b->x - gs.playerX) * (b->x - gs.playerX) + (b->z - gs.playerZ) * (b->z - gs.playerZ);
                return da < db;
            });
            if (targets.empty()) {
                // Strike straight ahead even if no monsters in range so player sees the 3D lightning column!
                float tx = gs.playerX + fx * 6.0f, ty = gs.playerY + 0.45f, tz = gs.playerZ + fz * 6.0f;
                DQB2Mem::Native3DEffectSpec eff;
                eff.effectId    = def->nativeEffectId;
                eff.fallbackId  = def->fallbackEffectId;
                eff.fallback2Id = def->globalFallbackId;
                eff.soundId     = m_nativeSoundEnabled ? def->nativeSoundId : 0;
                eff.x = tx; eff.y = ty; eff.z = tz;
                eff.scale       = def->effectScale;
                eff.durationSec = 1.05f;
                mem.QueueSpawnNative3DEffect(eff);

                DQB2Mem::Native3DEffectSpec shock;
                shock.effectId   = def->impactEffectId;
                shock.fallbackId = 105;
                shock.x = tx; shock.y = ty + 0.4f; shock.z = tz;
                shock.scale      = def->effectScale * 0.9f;
                mem.QueueSpawnNative3DEffect(shock);
            } else {
                int strikes = (std::min)(4, static_cast<int>(targets.size()));
                for (int i = 0; i < strikes; ++i) {
                    bool crit = false;
                    int dmg = ComputeSkillDamage(*def, st, crit);
                    m_delayedStrikes.push_back({
                        targets[i]->actorPtr, targets[i]->x, targets[i]->y, targets[i]->z,
                        i * 0.16f, dmg, crit, 1.5f,
                        def->nativeEffectId, def->fallbackEffectId, def->nativeSoundId,
                        def->effectScale, def->accentColor, "Storm"
                    });
                }
            }
            break;
        }

        case SkillId::HealslimeHeal: {
            int healAmt = static_cast<int>(std::round(def->basePower * st.healMult));
            mem.QueuePlayerHeal(healAmt, true);
            // Pure genuine DQB2 1S Heal sparkle (ID 70) + Heal chime — ZERO glider/parachute effects!
            DQB2Mem::Native3DEffectSpec eff;
            eff.effectId     = def->nativeEffectId; // 70 1S
            eff.fallbackId   = 547;
            eff.soundId      = m_nativeSoundEnabled ? def->nativeSoundId : 0;
            eff.x = gs.playerX; eff.y = gs.playerY + 0.35f; eff.z = gs.playerZ;
            eff.scale        = def->effectScale;
            mem.QueueSpawnNative3DEffect(eff);

            char hbuf[48];
            snprintf(hbuf, sizeof(hbuf), "+%d HP", healAmt);
            m_floatingTexts.push_back({ gs.playerX, gs.playerY + 1.8f, gs.playerZ, 0.0f, 1.2f, def->accentColor, true, hbuf });
            break;
        }

        case SkillId::CureslimeMultiheal: {
            int healAmt = static_cast<int>(std::round(def->basePower * st.healMult));
            mem.QueuePlayerHeal(healAmt, true);
            mem.QueueHealNearbyAllies(def->range, true);
            DQB2Mem::Native3DEffectSpec eff;
            eff.effectId     = def->nativeEffectId; // 547 1S Multiheal wave
            eff.fallbackId   = def->fallbackEffectId;
            eff.soundId      = m_nativeSoundEnabled ? def->nativeSoundId : 0;
            eff.x = gs.playerX; eff.y = gs.playerY + 0.4f; eff.z = gs.playerZ;
            eff.scale        = def->effectScale;
            mem.QueueSpawnNative3DEffect(eff);

            char hbuf[48];
            snprintf(hbuf, sizeof(hbuf), "Multiheal +%d", healAmt);
            m_floatingTexts.push_back({ gs.playerX, gs.playerY + 1.9f, gs.playerZ, 0.0f, 1.3f, def->accentColor, true, hbuf });
            break;
        }

        case SkillId::HealslimeBlessing: {
            m_blessingRemaining = 20.0f;
            m_blessingHealAccum = 0.0f;
            // Pure genuine DQB2 Golden Blessing (ID 73 1S) + Heal sparkle (ID 70 1S) — ZERO parachute/unrelated auras!
            DQB2Mem::Native3DEffectSpec eff;
            eff.effectId     = def->nativeEffectId; // 73 1S Golden Blessing
            eff.fallbackId   = 70;
            eff.soundId      = m_nativeSoundEnabled ? def->nativeSoundId : 0;
            eff.x = gs.playerX; eff.y = gs.playerY + 0.5f; eff.z = gs.playerZ;
            eff.scale        = def->effectScale;
            mem.QueueSpawnNative3DEffect(eff);

            DQB2Mem::Native3DEffectSpec shimmer;
            shimmer.effectId   = 70; // 70 1S gentle radiant sparkle
            shimmer.fallbackId = 73;
            shimmer.x = gs.playerX; shimmer.y = gs.playerY + 0.35f; shimmer.z = gs.playerZ;
            shimmer.scale      = 1.05f;
            mem.QueueSpawnNative3DEffect(shimmer);

            m_floatingTexts.push_back({ gs.playerX, gs.playerY + 1.8f, gs.playerZ, 0.0f, 1.2f, def->accentColor, true, "Blessing 20s!" });
            break;
        }

        case SkillId::MuddyHandSnare: {
            float rSq = def->range * def->range;
            int hitCount = 0;
            for (const auto& m : m_liveMonsters) {
                if (m.curHp == 0) continue;
                float dx = m.x - gs.playerX, dy = m.y - gs.playerY, dz = m.z - gs.playerZ;
                if ((dx * dx + dy * dy + dz * dz) <= rSq) {
                    bool crit = false;
                    int dmg = ComputeSkillDamage(*def, st, crit);
                    mem.QueueMonsterDamage(m.actorPtr, dmg, 0.0f, 0.0f, 0.0f, 3.0f, crit, def->accentColor, "Snared");
                    DQB2Mem::Native3DEffectSpec eff;
                    eff.effectId    = def->nativeEffectId;
                    eff.fallbackId  = def->fallbackEffectId;
                    eff.fallback2Id = def->globalFallbackId;
                    eff.soundId     = (hitCount == 0 && m_nativeSoundEnabled) ? def->nativeSoundId : 0;
                    eff.x = m.x; eff.y = m.y + 0.25f; eff.z = m.z;
                    eff.scale       = def->effectScale;
                    eff.durationSec = 1.8f;
                    mem.QueueSpawnNative3DEffect(eff);

                    DQB2Mem::Native3DEffectSpec pop;
                    pop.effectId   = def->impactEffectId;
                    pop.fallbackId = 105;
                    pop.x = m.x; pop.y = m.y + 0.4f; pop.z = m.z;
                    pop.scale      = 0.95f;
                    mem.QueueSpawnNative3DEffect(pop);
                    hitCount++;
                }
            }
            if (hitCount == 0) {
                float sx = gs.playerX + fx * 3.5f, sy = gs.playerY + 0.25f, sz = gs.playerZ + fz * 3.5f;
                DQB2Mem::Native3DEffectSpec eff;
                eff.effectId    = def->nativeEffectId;
                eff.fallbackId  = def->fallbackEffectId;
                eff.fallback2Id = def->globalFallbackId;
                eff.soundId     = m_nativeSoundEnabled ? def->nativeSoundId : 0;
                eff.x = sx; eff.y = sy; eff.z = sz;
                eff.scale       = def->effectScale;
                eff.durationSec = 1.6f;
                mem.QueueSpawnNative3DEffect(eff);

                DQB2Mem::Native3DEffectSpec pop;
                pop.effectId   = def->impactEffectId;
                pop.fallbackId = 105;
                pop.x = sx; pop.y = sy + 0.2f; pop.z = sz;
                pop.scale      = 1.0f;
                mem.QueueSpawnNative3DEffect(pop);
            }
            break;
        }

        case SkillId::SpinningSlice: {
            // Builder Pack 1's EXACT 360-degree sword whirlwind (LP 332) following Builder!
            DQB2Mem::Native3DEffectSpec eff;
            eff.effectId      = def->nativeEffectId;
            eff.fallbackId    = def->fallbackEffectId;
            eff.fallback2Id   = def->globalFallbackId;
            eff.soundId       = m_nativeSoundEnabled ? def->nativeSoundId : 0;
            eff.x = gs.playerX; eff.y = gs.playerY + 0.85f; eff.z = gs.playerZ;
            eff.yaw           = yaw;
            eff.scale         = def->effectScale;
            eff.durationSec   = 0.90f;
            eff.followPlayer  = true;
            eff.followOffsetY = 0.85f;
            mem.QueueSpawnNative3DEffect(eff);

            float rSq = def->range * def->range;
            for (const auto& m : m_liveMonsters) {
                if (m.curHp == 0) continue;
                float dx = m.x - gs.playerX, dy = m.y - gs.playerY, dz = m.z - gs.playerZ;
                if ((dx * dx + dy * dy + dz * dz) <= rSq) {
                    bool crit = false;
                    int dmg = ComputeSkillDamage(*def, st, crit);
                    float d = (std::max)(0.1f, std::sqrt(dx * dx + dz * dz));
                    mem.QueueMonsterDamage(m.actorPtr, dmg, dx / d, dz / d, 2.0f, 0.4f, crit, def->accentColor, "Spin");
                    DQB2Mem::Native3DEffectSpec hit;
                    hit.effectId   = def->impactEffectId;
                    hit.fallbackId = 105;
                    hit.x = m.x; hit.y = m.y + 0.8f; hit.z = m.z;
                    hit.scale      = 1.05f;
                    mem.QueueSpawnNative3DEffect(hit);
                }
            }
            break;
        }

        case SkillId::GolemGroundSlam: {
            float sx = gs.playerX + fx * 2.2f, sy = gs.playerY + 0.35f, sz = gs.playerZ + fz * 2.2f;
            DQB2Mem::Native3DEffectSpec eff;
            eff.effectId    = def->nativeEffectId; // 809 LP Golem shockwave
            eff.fallbackId  = def->fallbackEffectId;
            eff.fallback2Id = def->globalFallbackId;
            eff.soundId     = m_nativeSoundEnabled ? def->nativeSoundId : 0;
            eff.x = sx; eff.y = sy; eff.z = sz;
            eff.yaw         = yaw;
            eff.scale       = def->effectScale;
            eff.durationSec = 1.4f;
            mem.QueueSpawnNative3DEffect(eff);

            // Layered Golem ground rupture burst (1S 888)!
            DQB2Mem::Native3DEffectSpec rup;
            rup.effectId   = def->impactEffectId;
            rup.fallbackId = 533;
            rup.x = sx; rup.y = sy + 0.15f; rup.z = sz;
            rup.yaw        = yaw;
            rup.scale      = 1.05f;
            mem.QueueSpawnNative3DEffect(rup);

            float rSq = def->range * def->range;
            for (const auto& m : m_liveMonsters) {
                if (m.curHp == 0) continue;
                float dx = m.x - gs.playerX, dy = m.y - gs.playerY, dz = m.z - gs.playerZ;
                if ((dx * dx + dy * dy + dz * dz) <= rSq) {
                    bool crit = false;
                    int dmg = ComputeSkillDamage(*def, st, crit);
                    float d = (std::max)(0.1f, std::sqrt(dx * dx + dz * dz));
                    mem.QueueMonsterDamage(m.actorPtr, dmg, dx / d, dz / d, 3.4f, 2.0f, crit, def->accentColor, "Quake");
                }
            }
            break;
        }

        case SkillId::MagusMagicOrb:
            launchProjectile(18.5f, 0.0f, 1.55f, 2.2f, 1.0f, 0.5f, false, true,
                             false, 0, 0.0f, 0, "", "Orb");
            break;

        case SkillId::MalrothFinisherSurge: {
            const auto* tgt = FindBestTargetInFront(gs, def->range, 0.1f, true);
            float tx = tgt ? tgt->x : (gs.playerX + fx * 3.5f);
            float ty = tgt ? (tgt->y + 0.8f) : (gs.playerY + 0.9f);
            float tz = tgt ? tgt->z : (gs.playerZ + fz * 3.5f);

            // Builder+Malroth Co-op Finisher LP energy surge (731) + 1S Co-op blast (740)!
            DQB2Mem::Native3DEffectSpec eff;
            eff.effectId    = def->nativeEffectId;
            eff.fallbackId  = def->fallbackEffectId;
            eff.fallback2Id = def->globalFallbackId;
            eff.soundId     = m_nativeSoundEnabled ? def->nativeSoundId : 0;
            eff.x = tx; eff.y = ty; eff.z = tz;
            eff.yaw         = yaw;
            eff.scale       = def->effectScale;
            eff.durationSec = 1.25f;
            mem.QueueSpawnNative3DEffect(eff);

            DQB2Mem::Native3DEffectSpec boom;
            boom.effectId   = def->impactEffectId;
            boom.fallbackId = 833;
            boom.fallback2Id = 105;
            boom.x = tx; boom.y = ty; boom.z = tz;
            boom.scale      = def->effectScale * 1.1f;
            mem.QueueSpawnNative3DEffect(boom);

            if (tgt) {
                bool crit = true;
                int dmg = ComputeSkillDamage(*def, st, crit);
                mem.QueueMonsterDamage(tgt->actorPtr, dmg, fx, fz, 3.0f, 1.5f, true, def->accentColor, "FINISHER");
            }
            break;
        }

        default:
            break;
    }

    m_lastCastFeedback = std::string(def->name) + "!";
    m_lastCastFeedbackSec = 1.3f;
    m_stateDirty = true;
    m_saveDirtyTimer = 2.0f;
    return true;
}

// ============================================================================
// UI RENDERING ([L] SKILL TREE WINDOW)
// ============================================================================

void SkillTreeMod::OnRenderTab(DQB2Mem::MemoryBridge& mem) {
    const auto& gs = mem.GetSnapshot();
    auto st = ComputeStats();

    // Top RPG Status Bar + Unlimited SP & Unlock All Controls
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.08f, 0.12f, 0.21f, 0.94f));
    ImGui::BeginChild("SkillTreeHeader", ImVec2(0, 82), true);
    {
        ImGui::TextColored(ImVec4(1.0f, 0.88f, 0.35f, 1.0f),
                           "Builder Monster Skill Tree  |  Skill Lv.%d  |  SP: %s  |  Unlocked: %zu / %zu",
                           m_skillLevel,
                           m_unlimitedSp ? "UNLIMITED (999)" : std::to_string(m_skillPoints).c_str(),
                           m_unlockedSkills.size(), GetCatalog().size());

        ImGui::SameLine(ImGui::GetContentRegionAvail().x - 210.0f);
        if (mem.IsNative3DEffectEngineReady()) {
            ImGui::TextColored(ImVec4(0.45f, 1.0f, 0.55f, 1.0f), "[Native 3D Engine Ready]");
        } else {
            ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.35f, 1.0f), "[Load World for 3D Engine]");
        }

        // XP bar & Live Monster Counter
        int xpNeed = XpForNextLevel(m_skillLevel);
        float xpFrac = (xpNeed > 0) ? (std::min)(1.0f, static_cast<float>(m_skillXp) / static_cast<float>(xpNeed)) : 0.0f;
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.25f, 0.72f, 1.0f, 1.0f));
        char xpTxt[64];
        snprintf(xpTxt, sizeof(xpTxt), "Skill XP: %d / %d", m_skillXp, xpNeed);
        ImGui::ProgressBar(xpFrac, ImVec2(240, 18), xpTxt);
        ImGui::PopStyleColor();

        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.75f, 0.90f, 1.0f, 1.0f),
                           "MP: %d/%d  |  Monsters Nearby: %zu  |  Slain: %d",
                           static_cast<int>(m_currentMp), static_cast<int>(st.maxMp),
                           m_liveMonsters.size(), m_monstersSlain);

        // Unlimited SP Toggle + One-Click Unlock All Skills button!
        if (ImGui::Checkbox("Unlimited SP (Test All Skills)", &m_unlimitedSp)) {
            if (m_unlimitedSp) m_skillPoints = 999;
            m_stateDirty = true;
            m_saveDirtyTimer = 0.25f;
        }
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.72f, 0.52f, 0.12f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.88f, 0.66f, 0.18f, 1.0f));
        if (ImGui::Button("Unlock All 25 Skills")) {
            UnlockAllSkills();
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
        if (ImGui::Button("Reset All")) {
            RespecAllSkills();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("Cast: [%s] [%s] [%s] [%s]  |  Swap Bar: [%s]  |  Close: [X]",
                            GetCastKeyLabel(m_castKeys[0]), GetCastKeyLabel(m_castKeys[1]),
                            GetCastKeyLabel(m_castKeys[2]), GetCastKeyLabel(m_castKeys[3]),
                            GetCastKeyLabel(m_presetSwapKey));
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    // Sub-tabs
    if (ImGui::BeginTabBar("SkillTreeSubTabs")) {
        if (ImGui::BeginTabItem("Monster Skill Trees")) {
            m_selectedSubTab = 0;
            RenderSkillTreeCanvas(mem);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Battle Loadout ([F2]-[F5])")) {
            m_selectedSubTab = 1;
            RenderLoadoutPanel();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Settings & 3D Effect Lab")) {
            m_selectedSubTab = 2;
            RenderSettingsAndEffectLab(mem);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    (void)gs;
}

void SkillTreeMod::RenderSkillTreeCanvas(DQB2Mem::MemoryBridge& mem) {
    auto st = ComputeStats();

    // Branch selector pills
    for (int b = 0; b < static_cast<int>(BranchId::Count); ++b) {
        if (b > 0) ImGui::SameLine();
        BranchId bid = static_cast<BranchId>(b);
        bool sel = (m_selectedBranch == b);
        ImU32 col = GetBranchColor(bid);
        ImVec4 c4 = ImGui::ColorConvertU32ToFloat4(col);
        if (sel) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(c4.x * 0.45f, c4.y * 0.45f, c4.z * 0.45f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Border, c4);
        } else {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.17f, 0.25f, 0.9f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.32f, 0.38f, 0.50f, 0.6f));
        }
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, sel ? 2.0f : 1.0f);
        if (ImGui::Button(GetBranchName(bid), ImVec2(142, 28))) {
            m_selectedBranch = b;
            for (const auto& s : GetCatalog()) {
                if (static_cast<int>(s.branch) == b) { m_selectedSkill = s.id; break; }
            }
        }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
    }

    BranchId activeBranch = static_cast<BranchId>(m_selectedBranch);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(GetBranchColor(activeBranch)),
                       "%s  -  %s", GetBranchName(activeBranch), GetBranchSubtitle(activeBranch));

    // Left: Skill nodes list for chosen branch | Right: Detailed Skill Card + Test Cast / Equip
    ImGui::Columns(2, "SkillBranchCols", true);
    ImGui::SetColumnWidth(0, 395.0f);

    for (const auto& s : GetCatalog()) {
        if (s.branch != activeBranch) continue;
        bool unlocked = IsUnlocked(s.id);
        bool canBuy   = CanUnlock(s.id);
        bool selected = (m_selectedSkill == s.id);

        ImVec4 accent = ImGui::ColorConvertU32ToFloat4(s.accentColor);
        ImVec4 bg = unlocked
            ? ImVec4(accent.x * 0.24f, accent.y * 0.24f, accent.z * 0.24f, 0.95f)
            : (canBuy ? ImVec4(0.16f, 0.20f, 0.30f, 0.95f) : ImVec4(0.10f, 0.12f, 0.18f, 0.85f));
        if (selected) bg = ImVec4(bg.x + 0.10f, bg.y + 0.10f, bg.z + 0.14f, 1.0f);

        ImGui::PushID(static_cast<int>(s.id));
        ImGui::PushStyleColor(ImGuiCol_Button, bg);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(bg.x + 0.08f, bg.y + 0.08f, bg.z + 0.10f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, selected ? ImVec4(1.0f, 0.88f, 0.35f, 1.0f) : (unlocked ? accent : ImVec4(0.35f, 0.40f, 0.50f, 0.6f)));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, selected ? 2.2f : 1.0f);

        char btnLbl[160];
        const char* statusTag = unlocked ? "[UNLOCKED]" : (m_unlimitedSp ? "[FREE]" : "[LOCKED]");
        const char* kindTag   = (s.kind == SkillKind::Passive) ? "PASSIVE" : "3D SKILL";
        snprintf(btnLbl, sizeof(btnLbl), "%s  (%s)\n%s  |  %s", s.name, kindTag, s.monsterSource, statusTag);
        if (ImGui::Button(btnLbl, ImVec2(-1.0f, 48.0f))) {
            m_selectedSkill = s.id;
        }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(3);
        ImGui::PopID();
    }

    ImGui::NextColumn();

    if (const SkillDef* sel = FindSkill(m_selectedSkill)) {
        ImVec4 ac = ImGui::ColorConvertU32ToFloat4(sel->accentColor);
        ImGui::TextColored(ac, "%s", sel->name);
        ImGui::TextColored(ImVec4(0.78f, 0.86f, 0.96f, 1.0f), "In-Game Source: %s", sel->monsterSource);
        ImGui::Separator();
        ImGui::TextWrapped("%s", sel->desc);
        ImGui::Spacing();

        if (sel->kind == SkillKind::Active) {
            ImGui::BulletText("MP Cost: %d   |   Cooldown: %.1fs", GetEffectiveMpCost(*sel, st), GetEffectiveCooldown(*sel, st));
            if (sel->basePower > 0) {
                int estPower = static_cast<int>(std::round(sel->basePower * st.skillPowerMult));
                ImGui::BulletText("Base Power: ~%d   |   Range: %.0f blocks", estPower, sel->range);
            }
            ImGui::BulletText("Native DQB2 3D Asset: Effect #%u (Fallback #%u) | Sound #%u",
                              sel->nativeEffectId, sel->fallbackEffectId, sel->nativeSoundId);
        } else {
            ImGui::BulletText("Type: Always-Active Passive Bonus");
        }

        ImGui::Spacing();
        bool unlocked = IsUnlocked(sel->id);
        if (!unlocked) {
            if (CanUnlock(sel->id)) {
                char uLbl[64];
                if (m_unlimitedSp) snprintf(uLbl, sizeof(uLbl), "Unlock Skill (Unlimited SP)");
                else               snprintf(uLbl, sizeof(uLbl), "Unlock Skill (%d SP)", sel->spCost);
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.58f, 0.28f, 1.0f));
                if (ImGui::Button(uLbl, ImVec2(-1.0f, 32.0f))) {
                    UnlockSkill(sel->id);
                }
                ImGui::PopStyleColor();
            } else {
                ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.45f, 1.0f),
                                   "Requires prerequisite skill & %d SP (or enable Unlimited SP above).", sel->spCost);
            }
        } else if (sel->kind == SkillKind::Active) {
            // Instant Test Cast button right inside [L] + Equip to [F2]-[F5]!
            if (mem.IsInGame()) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.48f, 0.78f, 1.0f));
                if (ImGui::Button("Test Cast Right Now (3D)", ImVec2(-1.0f, 30.0f))) {
                    m_cooldowns.erase(static_cast<int>(sel->id));
                    CastSkill(sel->id, mem);
                }
                ImGui::PopStyleColor();
                ImGui::Spacing();
            }

            ImGui::Text("Equip to Active Bar %d:", m_activePreset + 1);
            for (int s = 0; s < 4; ++s) {
                if (s > 0) ImGui::SameLine();
                char slotBtn[32];
                snprintf(slotBtn, sizeof(slotBtn), "[%s]", GetCastKeyLabel(m_castKeys[s]));
                bool isHere = (m_loadout[m_activePreset][s] == sel->id);
                if (isHere) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.55f, 0.15f, 1.0f));
                if (ImGui::Button(slotBtn, ImVec2(72, 26))) {
                    m_loadout[m_activePreset][s] = sel->id;
                    m_stateDirty = true;
                    m_saveDirtyTimer = 0.25f;
                }
                if (isHere) ImGui::PopStyleColor();
            }
        } else {
            ImGui::TextColored(ImVec4(0.45f, 1.0f, 0.55f, 1.0f), "Passive Unlocked & Active!");
        }
    }

    ImGui::Columns(1);
}

void SkillTreeMod::RenderLoadoutPanel() {
    ImGui::Text("Assign any unlocked DQB2 Monster Skill to your two quick-swap Battle Bars ([%s] swaps bars in combat):",
                GetCastKeyLabel(m_presetSwapKey));
    ImGui::Spacing();

    std::vector<const SkillDef*> unlockedActives;
    for (const auto& s : GetCatalog()) {
        if (s.kind == SkillKind::Active && IsUnlocked(s.id)) unlockedActives.push_back(&s);
    }

    for (int p = 0; p < 2; ++p) {
        ImGui::PushID(p);
        ImGui::TextColored(p == m_activePreset ? ImVec4(1.0f, 0.88f, 0.35f, 1.0f) : ImVec4(0.75f, 0.82f, 0.92f, 1.0f),
                           "Battle Bar %d %s", p + 1, p == m_activePreset ? "(ACTIVE)" : "");
        if (p != m_activePreset) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Set Active")) {
                m_activePreset = p;
                m_stateDirty = true;
                m_saveDirtyTimer = 0.25f;
            }
        }
        for (int s = 0; s < 4; ++s) {
            ImGui::PushID(s);
            const SkillDef* cur = FindSkill(m_loadout[p][s]);
            char lbl[64];
            snprintf(lbl, sizeof(lbl), "Slot %d [%s]", s + 1, GetCastKeyLabel(m_castKeys[s]));
            if (ImGui::BeginCombo(lbl, cur ? cur->name : "(Empty)")) {
                if (ImGui::Selectable("(Empty)", cur == nullptr)) {
                    m_loadout[p][s] = SkillId::None;
                    m_stateDirty = true;
                    m_saveDirtyTimer = 0.25f;
                }
                for (const SkillDef* a : unlockedActives) {
                    char opt[128];
                    snprintf(opt, sizeof(opt), "%s  (%s)", a->name, a->monsterSource);
                    bool isSel = (m_loadout[p][s] == a->id);
                    if (ImGui::Selectable(opt, isSel)) {
                        m_loadout[p][s] = a->id;
                        m_stateDirty = true;
                        m_saveDirtyTimer = 0.25f;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::PopID();
        }
        ImGui::Separator();
        ImGui::PopID();
    }
}

void SkillTreeMod::RenderSettingsAndEffectLab(DQB2Mem::MemoryBridge& mem) {
    ImGui::Columns(2, "SettingsLabCols", true);

    // Left Column: HUD, Audio & Keybinds
    ImGui::TextColored(ImVec4(1.0f, 0.88f, 0.35f, 1.0f), "HUD & Combat Balance");
    bool cfgChanged = false;
    if (ImGui::Checkbox("Show Combat Skill Bar HUD", &m_showCombatHud)) cfgChanged = true;
    if (m_showCombatHud) {
        static const char* kBarAnchors[] = {
            "Bottom-Center (Above Hotbar)",
            "Top-Center (Below Clock)",
            "Bottom-Left",
            "Bottom-Right"
        };
        ImGui::SetNextItemWidth(220.0f);
        if (ImGui::Combo("Skill Bar Position", &m_hudBarAnchor, kBarAnchors, 4)) cfgChanged = true;
        ImGui::SetNextItemWidth(220.0f);
        if (ImGui::SliderFloat("Skill Bar Y Offset", &m_hudBarOffsetY, -260.0f, 260.0f, "%.0f px")) cfgChanged = true;
    }
    int dmgPct = static_cast<int>(std::round(m_damageScale * 100.0f));
    ImGui::SetNextItemWidth(220.0f);
    if (ImGui::SliderInt("Skill Damage Power", &dmgPct, 50, 200, "%d%%")) {
        m_damageScale = static_cast<float>(dmgPct) / 100.0f;
        cfgChanged = true;
    }
    ImGui::TextDisabled("100%% = balanced for DQB2 progression (scales with Skill Lv + Builder Lv)");
    if (ImGui::Checkbox("Show Wild Monster Lock-On Reticle", &m_showTargetReticle)) cfgChanged = true;
    if (ImGui::Checkbox("Show Floating Damage Numbers", &m_showDamageNumbers)) cfgChanged = true;
    if (ImGui::Checkbox("Play Native DQB2 Sound Effects", &m_nativeSoundEnabled)) cfgChanged = true;
    if (cfgChanged) {
        ModManager::Instance().SaveConfig();
    }

    ImGui::Spacing();
    ImGui::TextColored(ImVec4(1.0f, 0.88f, 0.35f, 1.0f), "Remap Skill Hotkeys");
    for (int i = 0; i < 4; ++i) {
        ImGui::PushID(100 + i);
        char lbl[32];
        snprintf(lbl, sizeof(lbl), "Skill Slot %d", i + 1);
        if (ImGui::BeginCombo(lbl, GetCastKeyLabel(m_castKeys[i]))) {
            for (const auto& opt : kCastKeyOptions) {
                if (ImGui::Selectable(opt.label, m_castKeys[i] == opt.vk)) m_castKeys[i] = opt.vk;
            }
            ImGui::EndCombo();
        }
        ImGui::PopID();
    }
    if (ImGui::BeginCombo("Swap Bar Key", GetCastKeyLabel(m_presetSwapKey))) {
        for (const auto& opt : kCastKeyOptions) {
            if (ImGui::Selectable(opt.label, m_presetSwapKey == opt.vk)) m_presetSwapKey = opt.vk;
        }
        ImGui::EndCombo();
    }

    ImGui::Spacing();
    ImGui::TextColored(ImVec4(1.0f, 0.88f, 0.35f, 1.0f), "Recent Combat Log");
    ImGui::BeginChild("SkillBattleLog", ImVec2(0, 120), true);
    for (int i = static_cast<int>(m_battleLog.size()) - 1; i >= 0; --i) {
        ImGui::TextWrapped("%s", m_battleLog[i].c_str());
    }
    ImGui::EndChild();

    // Right Column: Live Native DQB2 3D Effect Asset Lab!
    ImGui::NextColumn();
    ImGui::TextColored(ImVec4(0.45f, 1.0f, 0.65f, 1.0f), "Native DQB2 3D Effect Lab (Live Asset Tester)");
    ImGui::TextWrapped("Preview any genuine in-game DQB2 3D particle/attack effect (ID 1..1999) directly in your world using the game's own 3D Effect Engine:");

    ImGui::InputInt("Effect ID (1-1999)", &m_labEffectId, 1, 10);
    if (m_labEffectId < 1) m_labEffectId = 1;
    if (m_labEffectId > 1999) m_labEffectId = 1999;

    DQB2Mem::NativeEffectMeta labMeta;
    mem.QueryNativeEffectMeta(static_cast<uint32_t>(m_labEffectId), labMeta);
    if (!labMeta.valid) {
        ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.40f, 1.0f), "Status: EMPTY SLOT (not an effect in DQB2)");
    } else if (labMeta.blockDebris) {
        ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.35f, 1.0f), "Status: BLOCK-BREAK DEBRIS (smoke/rocks) | %s",
                           labMeta.loaded ? "LOADED" : "Not Loaded");
    } else {
        ImGui::TextColored(labMeta.loaded ? ImVec4(0.45f, 1.0f, 0.55f, 1.0f) : ImVec4(1.0f, 0.75f, 0.40f, 1.0f),
                           "Status: REAL 3D EFFECT [%s] | %s",
                           labMeta.oneShot ? "1S One-Shot" : "LP Movable",
                           labMeta.loaded ? "LOADED" : "Not Loaded");
    }

    ImGui::Checkbox("Skip Block-Break Smoke/Rock Debris", &m_labNonBlockOnly);
    auto loadedIds = mem.GetLoadedNativeEffectIds(m_labNonBlockOnly);
    ImGui::TextColored(ImVec4(0.75f, 0.90f, 1.0f, 1.0f),
                       "Browsable Real 3D Effects: %zu  |  Scale: %.4f",
                       loadedIds.size(), mem.GetNativeEffectBaseScale());
    if (!loadedIds.empty()) {
        if (ImGui::SmallButton("< Prev Loaded")) {
            uint32_t prev = loadedIds.back();
            for (uint32_t id : loadedIds) {
                if (static_cast<int>(id) < m_labEffectId) prev = id;
                else break;
            }
            m_labEffectId = static_cast<int>(prev);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Next Loaded >")) {
            uint32_t next = loadedIds.front();
            for (uint32_t id : loadedIds) {
                if (static_cast<int>(id) > m_labEffectId) { next = id; break; }
            }
            m_labEffectId = static_cast<int>(next);
        }
    }

    ImGui::InputInt("Sound ID (0=Off)", &m_labSoundId, 1, 10);
    if (m_labSoundId < 0) m_labSoundId = 0;
    if (m_labSoundId > 4000) m_labSoundId = 4000;

    ImGui::SliderFloat("3D Scale", &m_labScale, 0.3f, 3.5f, "%.2f");
    ImGui::SliderFloat("Duration (s)", &m_labDuration, 0.5f, 5.0f, "%.1f");

    const auto& gs = mem.GetSnapshot();
    float fx = 0.0f, fz = 1.0f, yaw = 0.0f;
    GetBuilderForwardXZ(gs, fx, fz, yaw);

    if (ImGui::Button("Play In Front of Builder", ImVec2(175, 28)) && gs.inGame) {
        DQB2Mem::Native3DEffectSpec sp;
        sp.effectId    = static_cast<uint32_t>(m_labEffectId);
        sp.soundId     = m_nativeSoundEnabled ? static_cast<uint32_t>(m_labSoundId) : 0;
        sp.x = gs.playerX + fx * 3.0f;
        sp.y = gs.playerY + 0.8f;
        sp.z = gs.playerZ + fz * 3.0f;
        sp.yaw         = yaw;
        sp.scale       = m_labScale;
        sp.durationSec = m_labDuration;
        mem.QueueSpawnNative3DEffect(sp);
    }
    ImGui::SameLine();
    if (ImGui::Button("Launch Forward", ImVec2(140, 28)) && gs.inGame) {
        DQB2Mem::Native3DEffectSpec sp;
        sp.effectId    = static_cast<uint32_t>(m_labEffectId);
        sp.soundId     = m_nativeSoundEnabled ? static_cast<uint32_t>(m_labSoundId) : 0;
        sp.x = gs.playerX + fx * 1.2f;
        sp.y = gs.playerY + 1.0f;
        sp.z = gs.playerZ + fz * 1.2f;
        sp.vx = fx * 14.0f;
        sp.vz = fz * 14.0f;
        sp.yaw         = yaw;
        sp.scale       = m_labScale;
        sp.durationSec = m_labDuration;
        mem.QueueSpawnNative3DEffect(sp);
    }

    uint32_t reqId = 0, usedId = 0, hnd = 0;
    bool wasOneShot = false;
    if (mem.GetLastNativeEffectStatus(reqId, usedId, hnd, &wasOneShot)) {
        if (wasOneShot) {
            ImGui::TextColored(ImVec4(0.45f, 1.0f, 0.55f, 1.0f),
                               "Last 3D Effect: ID #%u -> LIVE [1S One-Shot] (used #%u)", reqId, usedId);
        } else {
            ImGui::TextColored(ImVec4(0.45f, 1.0f, 0.55f, 1.0f),
                               "Last 3D Effect: ID #%u -> LIVE [LP Movable] (used #%u, hnd=0x%08X)", reqId, usedId, hnd);
        }
    } else if (reqId != 0) {
        ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.40f, 1.0f),
                           "Last 3D Effect: ID #%u -> Not loaded / empty slot", reqId);
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Quick Verified DQB2 Presets:");
    ImGui::BeginChild("EffPresetList", ImVec2(0, 145), true);
    for (int i = 0; i < static_cast<int>(sizeof(kEffectLabPresets) / sizeof(kEffectLabPresets[0])); ++i) {
        if (i % 2 == 1) ImGui::SameLine();
        if (ImGui::Button(kEffectLabPresets[i].label, ImVec2(158, 22))) {
            m_labEffectId = kEffectLabPresets[i].effectId;
            m_labSoundId  = kEffectLabPresets[i].soundId;
            if (gs.inGame) {
                DQB2Mem::Native3DEffectSpec sp;
                sp.effectId    = static_cast<uint32_t>(m_labEffectId);
                sp.soundId     = m_nativeSoundEnabled ? static_cast<uint32_t>(m_labSoundId) : 0;
                sp.x = gs.playerX + fx * 3.0f;
                sp.y = gs.playerY + 0.8f;
                sp.z = gs.playerZ + fz * 3.0f;
                sp.yaw         = yaw;
                sp.scale       = m_labScale;
                sp.durationSec = m_labDuration;
                mem.QueueSpawnNative3DEffect(sp);
            }
        }
    }
    ImGui::EndChild();

    ImGui::Columns(1);
}

// ============================================================================
// HUD RENDERING (ZERO FAKE 2D SPELLS — ONLY RETICLE, DAMAGE NUMBERS & BAR!)
// ============================================================================

bool SkillTreeMod::ProjectWorldPoint(const DQB2Mem::GameSnapshot& gs, float wx, float wy, float wz,
                                     float& outSx, float& outSy, float* outScale) const {
    (void)gs;
    if (!DQB2Overlay::HasLive3DCamera()) return false;
    float sx = 0.0f, sy = 0.0f, depth = 0.0f;
    if (DQB2Overlay::ProjectWorldToScreen(wx, wy, wz, sx, sy, &depth)) {
        outSx = sx;
        outSy = sy;
        if (outScale) *outScale = (std::max)(0.45f, (std::min)(1.8f, 10.0f / (std::max)(2.0f, depth)));
        return true;
    }
    return false;
}

void SkillTreeMod::OnRenderHud(DQB2Mem::MemoryBridge& mem) {
    const auto& gs = mem.GetSnapshot();
    if (!gs.inGame) return;

    if (m_showTargetReticle) RenderTargetReticle(gs);
    if (m_showDamageNumbers) RenderFloatingNumbers(gs);
    if (m_showCombatHud)     RenderCombatHotbar(gs, mem);
}

void SkillTreeMod::RenderTargetReticle(const DQB2Mem::GameSnapshot& gs) {
    const auto* tgt = FindBestTargetInFront(gs, 24.0f, 0.25f, false);
    if (!tgt) return;

    float sx = 0.0f, sy = 0.0f, sc = 1.0f;
    if (!ProjectWorldPoint(gs, tgt->x, tgt->y + 1.55f, tgt->z, sx, sy, &sc)) return;

    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const char* mName = DQB2Mem::MemoryBridge::GetMonsterName(tgt->monsterId);
    char hdr[96];
    snprintf(hdr, sizeof(hdr), "%s (%u/%u HP)%s",
             mName ? mName : "Wild Monster", tgt->curHp, tgt->maxHp,
             tgt->stunned ? " [STUNNED]" : "");

    ImVec2 ts = ImGui::CalcTextSize(hdr);
    float barW = (std::max)(88.0f, ts.x + 12.0f);
    float bx = sx - barW * 0.5f;
    float by = sy - 26.0f;

    dl->AddRectFilled(ImVec2(bx - 4, by - 4), ImVec2(bx + barW + 4, by + 26), IM_COL32(10, 14, 24, 190), 5.0f);
    dl->AddRect(ImVec2(bx - 4, by - 4), ImVec2(bx + barW + 4, by + 26), IM_COL32(255, 200, 85, 220), 5.0f, 0, 1.5f);
    dl->AddText(ImVec2(sx - ts.x * 0.5f, by - 1), IM_COL32(255, 240, 190, 255), hdr);

    float hpFrac = (tgt->maxHp > 0) ? (std::min)(1.0f, static_cast<float>(tgt->curHp) / static_cast<float>(tgt->maxHp)) : 0.0f;
    dl->AddRectFilled(ImVec2(bx, by + 16), ImVec2(bx + barW, by + 22), IM_COL32(45, 20, 24, 220), 2.0f);
    dl->AddRectFilled(ImVec2(bx, by + 16), ImVec2(bx + barW * hpFrac, by + 22), IM_COL32(235, 65, 65, 245), 2.0f);
}

void SkillTreeMod::RenderFloatingNumbers(const DQB2Mem::GameSnapshot& gs) {
    if (m_floatingTexts.empty()) return;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    for (const auto& ft : m_floatingTexts) {
        float sx = 0.0f, sy = 0.0f;
        if (!ProjectWorldPoint(gs, ft.x, ft.y, ft.z, sx, sy)) continue;
        float alpha = 1.0f - (ft.age / ft.duration);
        if (alpha < 0.0f) alpha = 0.0f;
        ImVec4 c = ImGui::ColorConvertU32ToFloat4(ft.color);
        ImU32 col = ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, alpha));
        ImU32 shd = IM_COL32(0, 0, 0, static_cast<int>(alpha * 220));
        ImVec2 ts = ImGui::CalcTextSize(ft.text.c_str());
        dl->AddText(ImVec2(sx - ts.x * 0.5f + 1.5f, sy + 1.5f), shd, ft.text.c_str());
        dl->AddText(ImVec2(sx - ts.x * 0.5f, sy), col, ft.text.c_str());
    }
}

void SkillTreeMod::RenderCombatHotbar(const DQB2Mem::GameSnapshot& gs, const DQB2Mem::MemoryBridge& mem) {
    (void)gs;
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    if (disp.x < 400.0f || disp.y < 300.0f) return;

    auto st = ComputeStats();
    const float barW = 540.0f;
    const float barH = 74.0f;
    float barX = (disp.x - barW) * 0.5f;
    float barY = disp.y - barH - 96.0f;
    switch (m_hudBarAnchor) {
        case 1: // Top-Center (below Clock & Prompt Bar)
            barX = (disp.x - barW) * 0.5f;
            barY = 92.0f;
            break;
        case 2: // Bottom-Left
            barX = 18.0f;
            barY = disp.y - barH - 110.0f;
            break;
        case 3: // Bottom-Right
            barX = disp.x - barW - 18.0f;
            barY = disp.y - barH - 110.0f;
            break;
        case 0:
        default: // Bottom-Center (above Hotbar)
            barX = (disp.x - barW) * 0.5f;
            barY = disp.y - barH - 96.0f;
            break;
    }
    barY += m_hudBarOffsetY;
    barX = (std::max)(10.0f, (std::min)(disp.x - barW - 10.0f, barX));
    barY = (std::max)(10.0f, (std::min)(disp.y - barH - 10.0f, barY));

    ImDrawList* dl = ImGui::GetBackgroundDrawList();

    // Subtle level-up or cast line above bar
    if (m_levelUpBannerSec > 0.0f && !m_levelUpBannerText.empty()) {
        ImVec2 ts = ImGui::CalcTextSize(m_levelUpBannerText.c_str());
        float tx = (disp.x - ts.x) * 0.5f;
        float ty = barY - 26.0f;
        dl->AddRectFilled(ImVec2(tx - 12, ty - 4), ImVec2(tx + ts.x + 12, ty + ts.y + 4), IM_COL32(28, 22, 8, 225), 6.0f);
        dl->AddRect(ImVec2(tx - 12, ty - 4), ImVec2(tx + ts.x + 12, ty + ts.y + 4), IM_COL32(255, 215, 75, 245), 6.0f, 0, 1.8f);
        dl->AddText(ImVec2(tx, ty), IM_COL32(255, 235, 110, 255), m_levelUpBannerText.c_str());
    } else if (m_lastCastFeedbackSec > 0.0f && !m_lastCastFeedback.empty()) {
        ImVec2 ts = ImGui::CalcTextSize(m_lastCastFeedback.c_str());
        float tx = (disp.x - ts.x) * 0.5f;
        float ty = barY - 22.0f;
        dl->AddText(ImVec2(tx + 1, ty + 1), IM_COL32(0, 0, 0, 200), m_lastCastFeedback.c_str());
        dl->AddText(ImVec2(tx, ty), IM_COL32(235, 245, 255, 240), m_lastCastFeedback.c_str());
    }

    // Main DQ-style navy frame
    dl->AddRectFilled(ImVec2(barX, barY), ImVec2(barX + barW, barY + barH), IM_COL32(14, 22, 42, 210), 8.0f);
    dl->AddRect(ImVec2(barX, barY), ImVec2(barX + barW, barY + barH), IM_COL32(190, 205, 235, 210), 8.0f, 0, 1.5f);

    // Top mini-row: Skill Lv | MP bar | Monsters nearby | Bar Preset
    char hdr[160];
    snprintf(hdr, sizeof(hdr), "Lv.%d  MP %d/%d  |  Bar %d/2 [%s]  |  Monsters: %zu  |  [%c] Tree%s",
             m_skillLevel, static_cast<int>(m_currentMp), static_cast<int>(st.maxMp),
             m_activePreset + 1, GetCastKeyLabel(m_presetSwapKey),
             m_liveMonsters.size(),
             static_cast<char>(ModManager::Instance().GetSkillTreeHotkey()),
             mem.IsNative3DEffectEngineReady() ? "" : " (3D Wait)");
    dl->AddText(ImVec2(barX + 10.0f, barY + 5.0f), IM_COL32(220, 235, 255, 240), hdr);

    // Thin MP bar underneath header
    float mpFrac = (st.maxMp > 0.0f) ? (std::min)(1.0f, m_currentMp / st.maxMp) : 0.0f;
    dl->AddRectFilled(ImVec2(barX + 10.0f, barY + 21.0f), ImVec2(barX + barW - 10.0f, barY + 26.0f), IM_COL32(22, 34, 60, 230), 2.0f);
    dl->AddRectFilled(ImVec2(barX + 10.0f, barY + 21.0f), ImVec2(barX + 10.0f + (barW - 20.0f) * mpFrac, barY + 26.0f), IM_COL32(65, 170, 255, 245), 2.0f);

    // 4 Skill Cards
    const float slotGap = 8.0f;
    const float slotW = (barW - 20.0f - slotGap * 3.0f) / 4.0f;
    const float slotH = 38.0f;
    const float slotY = barY + 31.0f;

    for (int i = 0; i < 4; ++i) {
        float sx = barX + 10.0f + i * (slotW + slotGap);
        SkillId sid = m_loadout[m_activePreset][i];
        const SkillDef* def = FindSkill(sid);

        float cdRem = 0.0f;
        if (def) {
            auto it = m_cooldowns.find(static_cast<int>(sid));
            if (it != m_cooldowns.end()) cdRem = it->second;
        }
        bool ready = (def != nullptr && cdRem <= 0.05f);
        ImU32 border = def ? (ready ? def->accentColor : IM_COL32(110, 120, 140, 200)) : IM_COL32(75, 85, 110, 160);
        ImU32 fill   = def ? (ready ? IM_COL32(24, 38, 66, 225) : IM_COL32(18, 22, 34, 225)) : IM_COL32(16, 22, 36, 180);

        dl->AddRectFilled(ImVec2(sx, slotY), ImVec2(sx + slotW, slotY + slotH), fill, 5.0f);
        dl->AddRect(ImVec2(sx, slotY), ImVec2(sx + slotW, slotY + slotH), border, 5.0f, 0, ready ? 1.5f : 1.0f);

        char kLbl[16];
        snprintf(kLbl, sizeof(kLbl), "[%s]", GetCastKeyLabel(m_castKeys[i]));
        dl->AddText(ImVec2(sx + 5.0f, slotY + 3.0f), IM_COL32(255, 225, 110, 245), kLbl);

        if (def) {
            if (cdRem > 0.05f) {
                char cdTxt[24];
                snprintf(cdTxt, sizeof(cdTxt), "%.1fs", cdRem);
                dl->AddText(ImVec2(sx + slotW - 34.0f, slotY + 3.0f), IM_COL32(255, 140, 120, 245), cdTxt);
            } else {
                char mpTxt[24];
                snprintf(mpTxt, sizeof(mpTxt), "%dMP", GetEffectiveMpCost(*def, st));
                dl->AddText(ImVec2(sx + slotW - 36.0f, slotY + 3.0f), IM_COL32(130, 205, 255, 240), mpTxt);
            }

            // Truncate long skill name cleanly to fit card
            std::string shortNm = def->name;
            if (shortNm.size() > 17) shortNm = shortNm.substr(0, 16) + ".";
            dl->AddText(ImVec2(sx + 5.0f, slotY + 19.0f), IM_COL32(245, 248, 255, 245), shortNm.c_str());
        } else {
            dl->AddText(ImVec2(sx + 5.0f, slotY + 19.0f), IM_COL32(125, 138, 165, 200), "(Empty)");
        }
    }
}
