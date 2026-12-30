#include "villager_quests_mod.h"
#include "villager_life_sim.h"
#include "../logger.h"
#include "../overlay.h"
#include "imgui.h"

#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>

namespace {

struct QuestXInputGamepad {
    WORD  wButtons;
    BYTE  bLeftTrigger, bRightTrigger;
    SHORT sThumbLX, sThumbLY, sThumbRX, sThumbRY;
};
struct QuestXInputState {
    DWORD              dwPacketNumber;
    QuestXInputGamepad Gamepad;
};
using QuestXInputGetState_t = DWORD (WINAPI*)(DWORD, QuestXInputState*);

bool IsQuestGamepadButtonPressed(WORD mask) {
    static bool loaded = false;
    static QuestXInputGetState_t fnGetState = nullptr;
    if (!loaded) {
        loaded = true;
        HMODULE h = LoadLibraryA("xinput1_4.dll");
        if (!h) h = LoadLibraryA("xinput9_1_0.dll");
        if (h) fnGetState = reinterpret_cast<QuestXInputGetState_t>(GetProcAddress(h, "XInputGetState"));
    }
    if (!fnGetState) return false;
    for (DWORD i = 0; i < 4; ++i) {
        QuestXInputState st{};
        if (fnGetState(i, &st) == ERROR_SUCCESS) {
            if ((st.Gamepad.wButtons & mask) != 0) return true;
        }
    }
    return false;
}

ILifeSimInteractions* FindLifeSimMod() {
    auto* m = ModManager::Instance().FindModById("villager_life_sim");
    return LifeSimInterface(m);
}

} // namespace

void VillagerQuestsMod::OnInit(const std::wstring& modsDir) {
    if(!m_revisionState.Init())return;
    if(!m_revisionState.Managed()) m_statePath = modsDir + L"\\quests_state.json";
    std::random_device rd;
    uint32_t seedVal = rd() ^ static_cast<uint32_t>(GetTickCount64() >> 3) ^ (GetCurrentProcessId() * 2246822519u);
    m_rng.seed(seedVal);
    LoadStateFile();
    DQB2Log::Write("VillagerQuests: Initialized v1.2.0 (active=%zu, completed=%d, maxActive=%d, hudPinned=%s)",
                   m_activeQuests.size(), m_totalCompleted, m_maxActiveQuests,
                   m_showQuestTrackerHud ? "ON" : "OFF");
}

void VillagerQuestsMod::OnEnable() {
    if(!m_revisionState.CanRun()){m_enabled=false;return;}
    DQB2Log::Write("VillagerQuests: Mod ENABLED");
}

void VillagerQuestsMod::OnDisable() {
    if(m_revisionState.Managed()){m_revisionState.Retire();return;}
    SaveStateFile();
    DQB2Log::Write("VillagerQuests: Mod DISABLED (state saved)");
}

bool VillagerQuestsMod::HasActiveQuestFrom(uint32_t giverSlot) const {
    for (const auto& aq : m_activeQuests) {
        if (aq.giverSlot == giverSlot) return true;
    }
    return false;
}

bool VillagerQuestsMod::GetResidentPos(
    const DQB2Mem::MemoryBridge& mem, uint32_t slot, uint16_t charType,
    float& outX, float& outY, float& outZ) const {
    if (mem.GetLiveActorPosition(charType, slot, outX, outY, outZ)) {
        if (std::isfinite(outX) && std::isfinite(outY) && std::isfinite(outZ)) return true;
    }
    DQB2Mem::NpcSnapshot snap;
    if (mem.ReadNpc(slot, snap)) {
        if (std::isfinite(snap.x) && std::isfinite(snap.y) && std::isfinite(snap.z)) {
            outX = snap.x; outY = snap.y; outZ = snap.z;
            return true;
        }
    }
    return false;
}

std::string VillagerQuestsMod::FormatOfferObjectiveText(const VillagerQuests::GeneratedQuest& q) const {
    char buf[192];
    switch (q.type) {
        case VillagerQuests::QuestType::DeliverItem:
            snprintf(buf, sizeof(buf), "Gather and deliver %d x %s", q.targetAmount, q.reqItemLabel.c_str());
            break;
        case VillagerQuests::QuestType::TalkToVillager:
            snprintf(buf, sizeof(buf), "Press [Q] near %s, then report back", q.targetNpcName.c_str());
            break;
        case VillagerQuests::QuestType::PatrolDistance:
            snprintf(buf, sizeof(buf), "Patrol %d blocks around the island, then report back", q.targetAmount);
            break;
        case VillagerQuests::QuestType::ReachHighGround:
            snprintf(buf, sizeof(buf), "Climb %d blocks higher than here, then report back", q.targetAmount);
            break;
        case VillagerQuests::QuestType::EarnHearts:
            snprintf(buf, sizeof(buf), "Earn %d Gratitude Hearts, then report back", q.targetAmount);
            break;
        case VillagerQuests::QuestType::VisitAtTime:
            snprintf(buf, sizeof(buf), "Press [Q] near them during %s", VillagerQuests::GetTimeWindowLabel(q.timeWindow));
            break;
        default:
            snprintf(buf, sizeof(buf), "Complete request");
            break;
    }
    return buf;
}

std::string VillagerQuestsMod::FormatObjectiveText(const ActiveQuestEntry& aq) const {
    char buf[192];
    if (aq.objectiveComplete) {
        snprintf(buf, sizeof(buf), "READY! Press [Q] near %s", aq.giverName.c_str());
        return buf;
    }
    switch (aq.quest.type) {
        case VillagerQuests::QuestType::DeliverItem:
            snprintf(buf, sizeof(buf), "%s: %d / %d", aq.quest.reqItemLabel.c_str(), aq.currentAmount, aq.quest.targetAmount);
            break;
        case VillagerQuests::QuestType::TalkToVillager:
            snprintf(buf, sizeof(buf), "Press [Q] near %s (0 / 1)", aq.quest.targetNpcName.c_str());
            break;
        case VillagerQuests::QuestType::PatrolDistance:
            snprintf(buf, sizeof(buf), "Patrol: %d / %d blocks", aq.currentAmount, aq.quest.targetAmount);
            break;
        case VillagerQuests::QuestType::ReachHighGround:
            snprintf(buf, sizeof(buf), "Climb higher: +%d / +%d blocks", aq.currentAmount, aq.quest.targetAmount);
            break;
        case VillagerQuests::QuestType::EarnHearts:
            snprintf(buf, sizeof(buf), "Gratitude Hearts: +%d / +%d", aq.currentAmount, aq.quest.targetAmount);
            break;
        case VillagerQuests::QuestType::VisitAtTime:
            snprintf(buf, sizeof(buf), "Visit during %s", VillagerQuests::GetTimeWindowLabel(aq.quest.timeWindow));
            break;
        default:
            snprintf(buf, sizeof(buf), "In progress...");
            break;
    }
    return buf;
}

bool VillagerQuestsMod::GetActiveInteractionNpc(uint32_t& outSlot, uint16_t& outCharType) const {
    if (m_offerPopup.active && m_offerPopup.offer.giverSlot != 0) {
        outSlot     = m_offerPopup.offer.giverSlot;
        outCharType = m_offerPopup.offer.giverCharType;
        return (outSlot != 0 && outCharType != 0);
    }
    if (m_speechBanner.active && m_speechBanner.speakerSlot != 0 && m_speechBanner.speakerCharType != 0) {
        outSlot     = m_speechBanner.speakerSlot;
        outCharType = m_speechBanner.speakerCharType;
        return true;
    }
    return false;
}

void VillagerQuestsMod::ShowQuestSpeech(
    const std::string& speaker, const std::string& badge,
    const std::string& title, const std::string& text,
    const std::string& rewardLine, bool isCompletion, float durationSec,
    uint32_t speakerSlot, uint16_t speakerCharType) {
    m_speechBanner.active          = true;
    m_speechBanner.speakerSlot     = speakerSlot;
    m_speechBanner.speakerCharType = speakerCharType;
    m_speechBanner.speakerName     = speaker;
    m_speechBanner.badge           = badge;
    m_speechBanner.questTitle      = title;
    m_speechBanner.text            = text;
    m_speechBanner.rewardLine      = rewardLine;
    m_speechBanner.isCompletion    = isCompletion;
    m_speechBanner.elapsedSec      = 0.0f;
    m_speechBanner.remainingSec    = durationSec;
}

void VillagerQuestsMod::SyncResidentsAndOffers(DQB2Mem::MemoryBridge& mem, bool forceRefresh) {
    const auto& gs = mem.GetSnapshot();
    const uint8_t curIsland = gs.currentIsland;
    auto allRes = mem.ReadActiveResidents(curIsland);

    auto* lifeSimFilter = FindLifeSimMod();
    m_islandResidents.clear();
    for (const auto& r : allRes) {
        // ONLY include living recruited town residents (exclude unrecruited Story NPCs, fallen Elders, AND entombed Elders in Coffins!)
        if (!r.IsHumanJob() || !r.IsRecruitedResident()) continue;
        if (r.hp == 0 || mem.IsSlotEntombed(r.slot) || mem.IsCorpseRegistered(r.slot)) continue;
        if (lifeSimFilter && lifeSimFilter->IsEnabled()) {
            auto lctx = lifeSimFilter->GetVillagerLifeContext(r.slot);
            if (lctx.found && (lctx.stage == LifeStage::Deceased || lctx.stage == LifeStage::Passed)) {
                continue;
            }
        }
        m_islandResidents.push_back(r);
    }

    // Build nearby recruited subset (within 120 blocks of player) for quest offers & TalkToVillager targets
    std::vector<DQB2Mem::NpcSnapshot> nearbyTownResidents;
    for (const auto& r : m_islandResidents) {
        float vx = 0.0f, vy = 0.0f, vz = 0.0f;
        if (GetResidentPos(mem, r.slot, r.charType, vx, vy, vz)) {
            float dx = vx - gs.playerX;
            float dy = vy - gs.playerY;
            float dz = vz - gs.playerZ;
            if ((dx * dx + dy * dy + dz * dz) <= (120.0f * 120.0f)) {
                nearbyTownResidents.push_back(r);
            }
        }
    }
    const auto& questPoolResidents = !nearbyTownResidents.empty() ? nearbyTownResidents : m_islandResidents;

    // If VillagerLifeSimMod is disabled, keep live actor positions refreshed for Quest proximity too!
    auto* lifeSimCheck = FindLifeSimMod();
    if (!lifeSimCheck || !lifeSimCheck->IsEnabled()) {
        std::vector<DQB2Mem::TrackedActorQuery> watchList;
        watchList.reserve(m_islandResidents.size());
        for (const auto& r : m_islandResidents) {
            watchList.push_back({ r.slot, r.charType });
        }
        mem.SetLivePositionWatchList(watchList);
    }

    // Strictly verify each active quest's giver & target actually exist in THIS loaded save by NAME!
    // If a mod-born villager (like 'Gwen') came from a previous unsaved session and doesn't exist in this save,
    // prune that stale quest immediately instead of matching a different villager who reused the same slot!
    auto findLiveByExactName = [&](uint32_t& slot, uint16_t& charType, const std::string& name) -> bool {
        if (name.empty()) return false;
        for (const auto& r : m_islandResidents) {
            if (r.slot == slot && r.DisplayName() == name) {
                charType = r.charType;
                return true;
            }
        }
        for (const auto& r : m_islandResidents) {
            if (r.DisplayName() == name) {
                slot = r.slot;
                charType = r.charType;
                return true;
            }
        }
        return false;
    };

    bool questsChanged = false;
    for (auto it = m_activeQuests.begin(); it != m_activeQuests.end(); ) {
        auto& aq = *it;
        if (aq.island != curIsland) {
            ++it;
            continue;
        }
        // If giver doesn't exist on this island (e.g., unsaved child from an earlier session), remove the ghost quest!
        if (!findLiveByExactName(aq.giverSlot, aq.giverCharType, aq.giverName)) {
            if (mem.HasPendingTransform(aq.giverSlot)) {
                ++it;
                continue;
            }
            DQB2Log::Write("VillagerQuests: Removing stale active quest '%s' because giver '%s' does not exist in this loaded save.",
                           aq.quest.title.c_str(), aq.giverName.c_str());
            it = m_activeQuests.erase(it);
            questsChanged = true;
            continue;
        }
        if (aq.quest.type == VillagerQuests::QuestType::TalkToVillager && !aq.objectiveComplete && !aq.quest.targetNpcName.empty()) {
            uint16_t dummyType = 0;
            if (!findLiveByExactName(aq.quest.targetNpcSlot, dummyType, aq.quest.targetNpcName)) {
                // Retarget to a real recruited resident standing in town (never an unrecruited or missing NPC!)
                std::vector<const DQB2Mem::NpcSnapshot*> validTargets;
                for (const auto& r : questPoolResidents) {
                    if (r.slot != aq.giverSlot) validTargets.push_back(&r);
                }
                if (!validTargets.empty()) {
                    std::uniform_int_distribution<size_t> d(0, validTargets.size() - 1);
                    const auto* replacement = validTargets[d(m_rng)];
                    std::string oldName = aq.quest.targetNpcName;
                    std::string newName = replacement->DisplayName();
                    auto swapStr = [&](std::string& s) {
                        if (oldName.empty()) return;
                        size_t pos = 0;
                        while ((pos = s.find(oldName, pos)) != std::string::npos) {
                            s.replace(pos, oldName.size(), newName);
                            pos += newName.size();
                        }
                    };
                    swapStr(aq.quest.title);
                    swapStr(aq.quest.offerDialogue);
                    swapStr(aq.quest.progressReminder);
                    swapStr(aq.quest.targetNpcReply);
                    swapStr(aq.quest.turnInDialogue);
                    aq.quest.targetNpcSlot = replacement->slot;
                    aq.quest.targetNpcName = newName;
                    questsChanged = true;
                    DQB2Log::Write("VillagerQuests: Retargeted '%s' from missing '%s' -> recruited villager '%s' (slot=%u).",
                                   aq.quest.title.c_str(), oldName.c_str(), newName.c_str(), replacement->slot);
                } else {
                    it = m_activeQuests.erase(it);
                    questsChanged = true;
                    continue;
                }
            }
        }
        ++it;
    }
    if (questsChanged) {
        SaveStateFile();
    }

    if (forceRefresh || curIsland != m_lastIsland) {
        m_availableOffers.clear();
        m_offerPopup.active = false;
        m_lastIsland = curIsland;
    }

    // Prune offers whose giver left the island or already has an active quest
    m_availableOffers.erase(
        std::remove_if(m_availableOffers.begin(), m_availableOffers.end(),
                       [&](const AvailableNpcRequest& o) {
                           if (o.giverIsland != curIsland) return true;
                           if (HasActiveQuestFrom(o.giverSlot)) return true;
                           bool found = false;
                           for (const auto& r : m_islandResidents) {
                               if (r.slot == o.giverSlot) { found = true; break; }
                           }
                           return !found;
                       }),
        m_availableOffers.end());

    // Populate tailored offers for residents on this island up to m_maxAvailableOffers!
    if (static_cast<int>(m_availableOffers.size()) >= m_maxAvailableOffers) return;

    auto* lifeSim = FindLifeSimMod();

    // Shuffle nearby recruited town residents so offers go ONLY to villagers actually living in town!
    std::vector<size_t> indices(questPoolResidents.size());
    for (size_t i = 0; i < indices.size(); ++i) indices[i] = i;
    std::shuffle(indices.begin(), indices.end(), m_rng);

    for (size_t idx : indices) {
        if (static_cast<int>(m_availableOffers.size()) >= m_maxAvailableOffers) break;
        const auto& r = questPoolResidents[idx];

        if (!m_allowStoryNpcRequests && r.isStory) continue;
        if (HasActiveQuestFrom(r.slot)) continue;
        if (!forceRefresh && m_npcRefreshCooldowns.count(r.slot) && m_npcRefreshCooldowns[r.slot] > 0.0f) continue;

        bool alreadyHasOffer = false;
        for (const auto& o : m_availableOffers) {
            if (o.giverSlot == r.slot) { alreadyHasOffer = true; break; }
        }
        if (alreadyHasOffer) continue;

        VillagerQuests::NpcQuestProfile prof;
        prof.npc              = r;
        prof.builderName      = gs.builderName;
        prof.builderSex       = (gs.builderSex == 1) ? 1 : 2;
        prof.currentIsland    = curIsland;
        prof.currentTimeOfDay = gs.timeOfDay;
        if (lifeSim) {
            prof.life = lifeSim->GetVillagerLifeContext(r.slot);
        }

        bool isChild = (prof.life.found && prof.life.stage == LifeStage::Child) ||
                       r.job == 35 || r.job == 80 || r.charType == 718 || r.charType == 719 || r.charType == 573 || r.charType == 118;
        if (!m_allowChildRequests && isChild) continue;

        const auto& avoidList = m_recentTemplatesByNpc[r.slot];
        VillagerQuests::GeneratedQuest gen;
        if (VillagerQuests::GenerateQuestForNpc(prof, questPoolResidents, avoidList, m_rng, gen)) {
            AvailableNpcRequest req;
            req.giverSlot     = r.slot;
            req.giverCharType = r.charType;
            req.giverIsland   = curIsland;
            req.giverName     = r.DisplayName();
            if (prof.life.found && !prof.life.nobleTitle.empty()) {
                req.giverJobName = prof.life.nobleTitle + " | " + prof.life.callingTitle;
            } else if (prof.life.found && !prof.life.callingTitle.empty()) {
                req.giverJobName = prof.life.callingTitle;
            } else {
                req.giverJobName = DQB2Mem::MemoryBridge::GetJobName(r.job);
            }
            req.giverAmbiance = r.roomAmbiance;
            req.quest         = std::move(gen);
            m_availableOffers.push_back(std::move(req));
        }
    }
}

bool VillagerQuestsMod::AcceptOffer(const AvailableNpcRequest& offer, DQB2Mem::MemoryBridge& mem) {
    if (static_cast<int>(m_activeQuests.size()) >= m_maxActiveQuests) {
        ModManager::Instance().PushToast("Quest Log Full",
            "Complete or abandon an active quest before accepting more (max " + std::to_string(m_maxActiveQuests) + ").", 4.5f);
        return false;
    }
    if (HasActiveQuestFrom(offer.giverSlot)) return false;

    const auto& gs = mem.GetSnapshot();

    ActiveQuestEntry aq;
    aq.uid           = m_nextQuestUid++;
    aq.giverSlot     = offer.giverSlot;
    aq.giverCharType = offer.giverCharType;
    aq.island        = offer.giverIsland;
    aq.giverName     = offer.giverName;
    aq.giverJobName  = offer.giverJobName;
    aq.quest         = offer.quest;
    aq.startPlayerY  = gs.playerY;

    // Immediately evaluate if player already has required items in Inventory/Bag!
    if (aq.quest.type == VillagerQuests::QuestType::DeliverItem) {
        aq.currentAmount = mem.CountAnyItemsOwned(aq.quest.reqItemIds);
        if (aq.currentAmount >= aq.quest.targetAmount) {
            aq.objectiveComplete = true;
            aq.notifiedReady     = true;
        }
    } else if (aq.quest.type == VillagerQuests::QuestType::VisitAtTime) {
        if (VillagerQuests::IsTimeInWindow(gs.timeOfDay, aq.quest.timeWindow)) {
            aq.currentAmount     = 1;
            aq.objectiveComplete = true;
            aq.notifiedReady     = true;
        }
    }

    // Track recent template to avoid repeating the same quest twice in a row for this NPC
    auto& recent = m_recentTemplatesByNpc[offer.giverSlot];
    recent.push_back(offer.quest.templateId);
    if (recent.size() > 4) recent.erase(recent.begin());

    m_activeQuests.push_back(aq);

    // Remove from available offers
    m_availableOffers.erase(
        std::remove_if(m_availableOffers.begin(), m_availableOffers.end(),
                       [&](const AvailableNpcRequest& o) { return o.giverSlot == offer.giverSlot; }),
        m_availableOffers.end());

    DQB2Log::Write("VillagerQuests: Accepted quest '%s' from %s (%s) [%s]",
                   aq.quest.title.c_str(), aq.giverName.c_str(),
                   aq.giverJobName.c_str(), aq.quest.correlationTag.c_str());

    char toastMsg[256];
    snprintf(toastMsg, sizeof(toastMsg), "%s: %s (%s)",
             aq.giverName.c_str(), aq.quest.title.c_str(),
             FormatObjectiveText(aq).c_str());
    ModManager::Instance().PushToast("Quest Added!", toastMsg, 6.0f);

    SaveStateFile();
    return true;
}

bool VillagerQuestsMod::CompleteQuest(size_t activeIdx, DQB2Mem::MemoryBridge& mem, bool bypassItemConsume) {
    if (activeIdx >= m_activeQuests.size()) return false;
    ActiveQuestEntry aq = m_activeQuests[activeIdx];

    // For DeliverItem quests, actually verify & consume the items from Bag/Inventory!
    if (!bypassItemConsume && aq.quest.type == VillagerQuests::QuestType::DeliverItem) {
        int owned = mem.CountAnyItemsOwned(aq.quest.reqItemIds);
        if (owned < aq.quest.targetAmount) {
            m_activeQuests[activeIdx].currentAmount     = owned;
            m_activeQuests[activeIdx].objectiveComplete = false;
            ShowQuestSpeech(aq.giverName, aq.giverJobName, aq.quest.title,
                            aq.quest.progressReminder, "", false, 45.0f, aq.giverSlot, aq.giverCharType);
            return false;
        }
        mem.ConsumeAnyItems(aq.quest.reqItemIds, aq.quest.targetAmount);
    }

    // Grant REAL in-game rewards directly into live DQB2 memory!
    bool heartsOk = false;
    if (aq.quest.rewardHearts > 0) {
        heartsOk = mem.AddBuilderHearts(aq.quest.rewardHearts);
    }
    bool itemOk = false;
    if (aq.quest.rewardItemId != 0 && aq.quest.rewardItemQty > 0) {
        itemOk = mem.GiveItemReward(aq.quest.rewardItemId, aq.quest.rewardItemQty);
    }

    m_activeQuests.erase(m_activeQuests.begin() + static_cast<ptrdiff_t>(activeIdx));
    m_npcRefreshCooldowns[aq.giverSlot] = m_npcCooldownAfterComplete;

    m_totalCompleted++;
    m_totalHeartsEarned += aq.quest.rewardHearts;
    if (itemOk) m_totalRewardItemsEarned += static_cast<int>(aq.quest.rewardItemQty);

    char rewBuf[160];
    if (aq.quest.rewardItemId != 0 && aq.quest.rewardItemQty > 0) {
        snprintf(rewBuf, sizeof(rewBuf), "Rewards: +%d Gratitude Hearts & +%u %s%s",
                 aq.quest.rewardHearts, static_cast<unsigned>(aq.quest.rewardItemQty),
                 aq.quest.rewardItemLabel.c_str(), itemOk ? " (Added to Inventory/Bag!)" : "");
    } else {
        snprintf(rewBuf, sizeof(rewBuf), "Reward: +%d Gratitude Hearts!", aq.quest.rewardHearts);
    }

    CompletedQuestRecord rec;
    rec.title          = aq.quest.title;
    rec.giverName      = aq.giverName;
    rec.correlationTag = aq.quest.correlationTag;
    rec.heartsAwarded  = aq.quest.rewardHearts;
    if (aq.quest.rewardItemId != 0 && aq.quest.rewardItemQty > 0) {
        char ib[96];
        snprintf(ib, sizeof(ib), "%u x %s", static_cast<unsigned>(aq.quest.rewardItemQty), aq.quest.rewardItemLabel.c_str());
        rec.itemRewardText = ib;
    }
    m_completedHistory.push_back(std::move(rec));
    if (m_completedHistory.size() > 150) {
        m_completedHistory.erase(m_completedHistory.begin());
    }

    ShowQuestSpeech(aq.giverName, aq.giverJobName, aq.quest.title,
                    aq.quest.turnInDialogue, rewBuf, true, 45.0f, aq.giverSlot, aq.giverCharType);

    ModManager::Instance().PushToast("Quest Complete!",
        aq.quest.title + " - " + rewBuf, 7.0f);

    DQB2Log::Write("VillagerQuests: COMPLETED '%s' for %s! hearts=+%d (ok=%d), item=%u x%u (ok=%d)",
                   aq.quest.title.c_str(), aq.giverName.c_str(),
                   aq.quest.rewardHearts, heartsOk ? 1 : 0,
                   static_cast<unsigned>(aq.quest.rewardItemId),
                   static_cast<unsigned>(aq.quest.rewardItemQty), itemOk ? 1 : 0);

    SaveStateFile();
    return true;
}

void VillagerQuestsMod::AbandonQuest(uint32_t uid) {
    for (auto it = m_activeQuests.begin(); it != m_activeQuests.end(); ++it) {
        if (it->uid == uid) {
            m_npcRefreshCooldowns[it->giverSlot] = 10.0f;
            DQB2Log::Write("VillagerQuests: Abandoned quest '%s' from %s.",
                           it->quest.title.c_str(), it->giverName.c_str());
            m_activeQuests.erase(it);
            SaveStateFile();
            return;
        }
    }
}

void VillagerQuestsMod::UpdateActiveQuestsProgress(float dt, DQB2Mem::MemoryBridge& mem) {
    const auto& gs = mem.GetSnapshot();

    // Compute frame walking distance (ignore teleports/reloads > 12 blocks in one frame)
    float stepDist = 0.0f;
    if (m_hasPrevPos && std::isfinite(gs.playerX) && std::isfinite(gs.playerZ)) {
        float dx = gs.playerX - m_prevPlayerX;
        float dz = gs.playerZ - m_prevPlayerZ;
        float d  = std::sqrt(dx * dx + dz * dz);
        if (d > 0.005f && d < 12.0f) stepDist = d;
    }
    m_prevPlayerX = gs.playerX;
    m_prevPlayerY = gs.playerY;
    m_prevPlayerZ = gs.playerZ;
    m_hasPrevPos  = true;

    // Compute positive Gratitude Heart increments earned this frame
    int32_t heartGain = 0;
    if (m_hasPrevHearts) {
        int32_t diff = gs.builderHearts - m_prevHearts;
        if (diff > 0 && diff < 2000) heartGain = diff;
    }
    m_prevHearts    = gs.builderHearts;
    m_hasPrevHearts = true;

    // Poll live Inventory + Bag ~3 times per second (lightweight!)
    m_invPollTimer += dt;
    bool pollInv = (m_invPollTimer >= 0.35f);
    if (pollInv) m_invPollTimer = 0.0f;

    bool changed = false;
    for (auto& aq : m_activeQuests) {
        if (aq.island != gs.currentIsland) continue;

        switch (aq.quest.type) {
            case VillagerQuests::QuestType::DeliverItem:
                if (pollInv) {
                    int owned = mem.CountAnyItemsOwned(aq.quest.reqItemIds);
                    if (owned != aq.currentAmount) {
                        aq.currentAmount = owned;
                    }
                    bool ready = (owned >= aq.quest.targetAmount);
                    aq.objectiveComplete = ready;
                    if (ready && !aq.notifiedReady) {
                        aq.notifiedReady = true;
                        ModManager::Instance().PushToast("Quest Ready!",
                            "You have enough " + aq.quest.reqItemLabel + "! Press [Q] near " + aq.giverName + " to turn in '" + aq.quest.title + "'.", 6.0f);
                        changed = true;
                    }
                }
                break;

            case VillagerQuests::QuestType::PatrolDistance:
                if (!aq.objectiveComplete && stepDist > 0.0f) {
                    aq.patrolAccumulated += stepDist;
                    aq.currentAmount = (std::min)(aq.quest.targetAmount, static_cast<int>(aq.patrolAccumulated));
                    if (aq.currentAmount >= aq.quest.targetAmount) {
                        aq.objectiveComplete = true;
                        if (!aq.notifiedReady) {
                            aq.notifiedReady = true;
                            ModManager::Instance().PushToast("Patrol Complete!",
                                "Return to " + aq.giverName + " and press [Q] to complete '" + aq.quest.title + "'!", 6.0f);
                        }
                        changed = true;
                    }
                }
                break;

            case VillagerQuests::QuestType::ReachHighGround:
                if (!aq.objectiveComplete) {
                    float dy = gs.playerY - aq.startPlayerY;
                    if (dy > aq.maxHeightDelta) {
                        aq.maxHeightDelta = dy;
                        aq.currentAmount  = (std::max)(0, (std::min)(aq.quest.targetAmount, static_cast<int>(aq.maxHeightDelta)));
                    }
                    if (aq.maxHeightDelta >= static_cast<float>(aq.quest.targetAmount)) {
                        aq.currentAmount     = aq.quest.targetAmount;
                        aq.objectiveComplete = true;
                        if (!aq.notifiedReady) {
                            aq.notifiedReady = true;
                            ModManager::Instance().PushToast("Vantage Reached!",
                                "Return to " + aq.giverName + " and press [Q] to complete '" + aq.quest.title + "'!", 6.0f);
                        }
                        changed = true;
                    }
                }
                break;

            case VillagerQuests::QuestType::EarnHearts:
                if (!aq.objectiveComplete && heartGain > 0) {
                    aq.heartsAccumulated += heartGain;
                    aq.currentAmount = (std::min)(aq.quest.targetAmount, static_cast<int>(aq.heartsAccumulated));
                    if (aq.currentAmount >= aq.quest.targetAmount) {
                        aq.objectiveComplete = true;
                        if (!aq.notifiedReady) {
                            aq.notifiedReady = true;
                            ModManager::Instance().PushToast("Gratitude Goal Met!",
                                "Press [Q] near " + aq.giverName + " to claim your reward for '" + aq.quest.title + "'!", 6.0f);
                        }
                        changed = true;
                    }
                }
                break;

            case VillagerQuests::QuestType::VisitAtTime: {
                bool inWin = VillagerQuests::IsTimeInWindow(gs.timeOfDay, aq.quest.timeWindow);
                aq.currentAmount     = inWin ? 1 : 0;
                aq.objectiveComplete = inWin;
                if (inWin && !aq.notifiedReady) {
                    aq.notifiedReady = true;
                    ModManager::Instance().PushToast("Perfect Timing!",
                        std::string("It's ") + VillagerQuests::GetTimeWindowLabel(aq.quest.timeWindow) +
                        "! Press [Q] near " + aq.giverName + " now to complete '" + aq.quest.title + "'!", 6.0f);
                }
                break;
            }

            case VillagerQuests::QuestType::TalkToVillager:
            default:
                break;
        }
    }

    if (changed) {
        SaveStateFile();
    }
}

void VillagerQuestsMod::HandleNpcTalkAndPromptInputs(float dt, DQB2Mem::MemoryBridge& mem) {
    if (m_offerPopup.active) {
        m_offerPopup.elapsedSec   += dt;
        m_offerPopup.remainingSec -= dt;
        if (m_offerPopup.remainingSec <= 0.0f) {
            m_offerPopup.active = false;
        }
    }
    if (m_speechBanner.active) {
        m_speechBanner.elapsedSec   += dt;
        m_speechBanner.remainingSec -= dt;
        if (m_speechBanner.remainingSec <= 0.0f) {
            m_speechBanner.active = false;
        }
    }

    const auto& gs = mem.GetSnapshot();

    // Check distance + walk-facing alignment to closest resident AND distance to active offer NPC
    const float interactRange = ModManager::Instance().GetNpcInteractRange();
    const float walkAwayRange = (std::max)(6.5f, interactRange + 4.0f);

    uint32_t closestSlot  = 0;
    float    closestDist  = 9999.0f;
    float    closestScore = 9999.0f;
    float    offerDist    = 9999.0f;

    for (const auto& r : m_islandResidents) {
        float vx = 0.0f, vy = 0.0f, vz = 0.0f;
        if (!GetResidentPos(mem, r.slot, r.charType, vx, vy, vz)) continue;
        float d = 9999.0f;
        float sc = ModManager::Instance().ScoreNpcTarget(gs.playerX, gs.playerY, gs.playerZ, vx, vy, vz, d);
        if (sc < closestScore) {
            closestScore = sc;
            closestDist  = d;
            closestSlot  = r.slot;
        }
        if (m_offerPopup.active && r.slot == m_offerPopup.offer.giverSlot) {
            offerDist = d;
        }
    }

    // Close offer popup if player walks away
    if (m_offerPopup.active && offerDist > walkAwayRange) {
        m_offerPopup.active = false;
    }

    const bool hasFocusedQuestNpc = (closestSlot != 0 && closestScore < 9000.0f);

    // Populate nearby quest action info for the unified 1-line nearby-NPC hint pill
    m_nearbyQuestInfo = {};
    if (hasFocusedQuestNpc) {
        std::string npcName;
        for (const auto& r : m_islandResidents) {
            if (r.slot == closestSlot) { npcName = r.DisplayName(); break; }
        }
        std::string action;
        for (const auto& aq : m_activeQuests) {
            if (aq.giverSlot == closestSlot && aq.objectiveComplete) {
                action = "Turn In Quest!";
                break;
            }
        }
        if (action.empty()) {
            for (const auto& aq : m_activeQuests) {
                if (aq.quest.type == VillagerQuests::QuestType::TalkToVillager &&
                    !aq.objectiveComplete && aq.quest.targetNpcSlot == closestSlot) {
                    action = "Deliver Message";
                    break;
                }
            }
        }
        if (action.empty()) {
            for (const auto& offer : m_availableOffers) {
                if (offer.giverSlot == closestSlot) {
                    action = "Village Request (!)";
                    break;
                }
            }
        }
        if (action.empty()) {
            for (const auto& aq : m_activeQuests) {
                if (aq.giverSlot == closestSlot) {
                    action = "Quest Progress";
                    break;
                }
            }
        }
        if (!action.empty()) {
            m_nearbyQuestInfo.slot        = closestSlot;
            m_nearbyQuestInfo.npcName     = npcName;
            m_nearbyQuestInfo.actionLabel = action;
        }
    }

    // Dedicated Quest key [Q] (or Gamepad X) — completely separate from DQB2's native [E] talk!
    // ([X] dismissal is handled centrally in overlay.cpp with DIK_X suppression so it never triggers DQB2!)
    bool qKey     = ((GetAsyncKeyState('Q') & 0x8000) != 0);
    bool padXDown = IsQuestGamepadButtonPressed(0x4000); // XINPUT_GAMEPAD_X

    bool qPressed    = qKey     && !m_prevQuestKeyDown;
    bool padXPressed = padXDown && !m_prevGamepadXDown;

    m_prevQuestKeyDown = qKey;
    m_prevGamepadXDown = padXDown;

    // Pause world quest hotkeys ([Q]) while [H], [J], or [F1] interactive window is open!
    if (ModManager::Instance().IsInteractiveOverlayOpen()) {
        return;
    }

    bool questTriggered = (qPressed || padXPressed);
    if (!questTriggered) return;

    // If a Request Offer card is already open, pressing [Q] (or Gamepad X) again accepts it immediately!
    if (m_offerPopup.active) {
        AvailableNpcRequest chosen = m_offerPopup.offer;
        m_offerPopup.active = false;
        m_postAcceptGuardTimer = 0.6f;
        AcceptOffer(chosen, mem);
        return;
    }

    if (m_postAcceptGuardTimer > 0.0f) return;
    if (!hasFocusedQuestNpc) return;

    // Close any Life Sim popup so ONLY one clean Quest box appears on screen!
    if (auto* ls = FindLifeSimMod()) {
        ls->DismissPopups();
    }

    // PRIORITY 1: Turn in a READY quest for this NPC!
    for (size_t i = 0; i < m_activeQuests.size(); ++i) {
        auto& aq = m_activeQuests[i];
        if (aq.giverSlot != closestSlot) continue;

        if (aq.quest.type == VillagerQuests::QuestType::DeliverItem) {
            aq.currentAmount     = mem.CountAnyItemsOwned(aq.quest.reqItemIds);
            aq.objectiveComplete = (aq.currentAmount >= aq.quest.targetAmount);
        } else if (aq.quest.type == VillagerQuests::QuestType::VisitAtTime) {
            aq.objectiveComplete = VillagerQuests::IsTimeInWindow(gs.timeOfDay, aq.quest.timeWindow);
            aq.currentAmount     = aq.objectiveComplete ? 1 : 0;
        }

        if (aq.objectiveComplete) {
            m_offerPopup.active = false;
            CompleteQuest(i, mem, false);
            return;
        }
    }

    // PRIORITY 2: Progress a TalkToVillager quest if this NPC is the target!
    for (auto& aq : m_activeQuests) {
        if (aq.quest.type == VillagerQuests::QuestType::TalkToVillager &&
            !aq.objectiveComplete && aq.quest.targetNpcSlot == closestSlot) {
            aq.currentAmount     = 1;
            aq.objectiveComplete = true;
            aq.notifiedReady     = true;
            m_offerPopup.active  = false;

            uint16_t tgtCt = 0;
            for (const auto& r : m_islandResidents) {
                if (r.slot == aq.quest.targetNpcSlot) { tgtCt = r.charType; break; }
            }
            ShowQuestSpeech(aq.quest.targetNpcName, "Quest Message Delivered", aq.quest.title,
                            aq.quest.targetNpcReply,
                            "Return to " + aq.giverName + " and press [Q] to claim your reward!", false, 45.0f,
                            aq.quest.targetNpcSlot, tgtCt);
            ModManager::Instance().PushToast("Message Delivered!",
                "You delivered the message to " + aq.quest.targetNpcName + "! Press [Q] near " + aq.giverName + " to claim your reward.", 6.0f);
            SaveStateFile();
            return;
        }
    }

    // PRIORITY 3: Offer a new background-correlated request if this NPC has one waiting!
    for (const auto& offer : m_availableOffers) {
        if (offer.giverSlot == closestSlot) {
            m_speechBanner.active     = false;
            m_offerPopup.active       = true;
            m_offerPopup.offer        = offer;
            m_offerPopup.elapsedSec   = 0.0f;
            m_offerPopup.remainingSec = 60.0f;
            return;
        }
    }

    // PRIORITY 4: Remind player of their in-progress quest from this NPC
    for (const auto& aq : m_activeQuests) {
        if (aq.giverSlot == closestSlot) {
            ShowQuestSpeech(aq.giverName, aq.giverJobName + " (Active Request)", aq.quest.title,
                            aq.quest.progressReminder,
                            "Progress: " + FormatObjectiveText(aq), false, 45.0f, aq.giverSlot, aq.giverCharType);
            return;
        }
    }
}

void VillagerQuestsMod::OnTick(float dt, DQB2Mem::MemoryBridge& mem) {
    if(m_revisionState.Managed()&&(!IsEnabled()||!m_revisionState.CanRun()))return;
    if (!mem.IsInGame() || !mem.HasNpcTable()) {
        m_offerPopup.active   = false;
        m_speechBanner.active = false;
        m_nearbyQuestInfo     = {};
        m_hasPrevPos          = false;
        m_hasPrevHearts       = false;
        return;
    }

    if (m_postAcceptGuardTimer > 0.0f) {
        m_postAcceptGuardTimer = (std::max)(0.0f, m_postAcceptGuardTimer - dt);
    }

    // Tick down per-NPC post-completion cooldowns
    for (auto it = m_npcRefreshCooldowns.begin(); it != m_npcRefreshCooldowns.end(); ) {
        it->second -= dt;
        if (it->second <= 0.0f) it = m_npcRefreshCooldowns.erase(it);
        else ++it;
    }

    m_syncTimer += dt;
    if (!m_hasSyncedOnce || m_syncTimer >= 2.0f || mem.GetSnapshot().currentIsland != m_lastIsland) {
        m_syncTimer = 0.0f;
        bool islandChanged = (m_lastIsland != 0 && mem.GetSnapshot().currentIsland != m_lastIsland);
        SyncResidentsAndOffers(mem, islandChanged);
        if (!m_hasSyncedOnce) {
            m_hasSyncedOnce = true;
            DQB2Log::Write("VillagerQuests: First sync on %s -> %zu human residents, %zu requests ready to accept!",
                           DQB2Mem::MemoryBridge::GetIslandName(mem.GetSnapshot().currentIsland),
                           m_islandResidents.size(), m_availableOffers.size());
        }
    }

    UpdateActiveQuestsProgress(dt, mem);
    HandleNpcTalkAndPromptInputs(dt, mem);
}

void VillagerQuestsMod::RenderQuestTrackerHud(const DQB2Mem::MemoryBridge& mem) {
    if (!m_showQuestTrackerHud) return;
    const auto& gs = mem.GetSnapshot();
    const uint8_t curIsland = gs.currentIsland;

    // Count active quests on this island
    std::vector<const ActiveQuestEntry*> curActive;
    for (const auto& aq : m_activeQuests) {
        if (aq.island == curIsland) curActive.push_back(&aq);
    }

    // Gather up to 4 nearest NPCs with [!] available requests
    struct NearbyOffer {
        const AvailableNpcRequest* offer;
        float dist;
    };
    std::vector<NearbyOffer> nearby;
    if (m_showNearbyRequestsOnHud && static_cast<int>(m_activeQuests.size()) < m_maxActiveQuests) {
        for (const auto& o : m_availableOffers) {
            if (o.giverIsland != curIsland) continue;
            float vx = 0.0f, vy = 0.0f, vz = 0.0f;
            float d = 999.0f;
            if (GetResidentPos(mem, o.giverSlot, o.giverCharType, vx, vy, vz)) {
                float dx = vx - gs.playerX;
                float dy = vy - gs.playerY;
                float dz = vz - gs.playerZ;
                d = std::sqrt(dx * dx + dy * dy + dz * dz);
            }
            nearby.push_back({ &o, d });
        }
        std::sort(nearby.begin(), nearby.end(),
                  [](const NearbyOffer& a, const NearbyOffer& b) { return a.dist < b.dist; });
        if (nearby.size() > 3) nearby.resize(3);
    }

    if (curActive.empty() && nearby.empty()) return;

    ImGuiIO& io = ImGui::GetIO();
    // Stack cleanly on the open left edge directly below the Life Sim box so we NEVER cover the right Minimap or Story Missions!
    const float baseLeftY  = (std::max)(198.0f, io.DisplaySize.y * 0.275f);
    const float prevBottom = ModManager::Instance().GetLeftHudBottomY();
    const float questY     = (prevBottom > 1.0f) ? (prevBottom + 8.0f) : baseLeftY;
    ImGui::SetNextWindowPos(ImVec2(14.0f, questY), ImGuiCond_Always, ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(268.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.76f);

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.05f, 0.08f, 0.18f, 0.80f));
    ImGui::PushStyleColor(ImGuiCol_Border,   ImVec4(0.88f, 0.74f, 0.30f, 0.85f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                             ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;

    if (ImGui::Begin("##DQB2QuestTrackerHud", nullptr, flags)) {
        ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "Villager Quests (%zu / %d)",
                           curActive.size(), m_maxActiveQuests);

        if (!curActive.empty()) {
            ImGui::Separator();
            for (const auto* aq : curActive) {
                ImVec4 titleCol = aq->objectiveComplete
                    ? ImVec4(0.45f, 0.98f, 0.56f, 1.0f)
                    : ImVec4(0.98f, 0.94f, 0.82f, 1.0f);
                ImGui::TextColored(titleCol, "%s %s: %s",
                                   aq->objectiveComplete ? "[DONE]" : "[*]",
                                   aq->giverName.c_str(), aq->quest.title.c_str());

                std::string obj = FormatObjectiveText(*aq);
                // Append live distance hint for TalkToVillager targets & READY turn-ins so the player can find them easily!
                uint32_t hintSlot = 0;
                uint16_t hintType = 0;
                if (aq->objectiveComplete) {
                    hintSlot = aq->giverSlot;
                    hintType = aq->giverCharType;
                } else if (aq->quest.type == VillagerQuests::QuestType::TalkToVillager && aq->quest.targetNpcSlot != 0) {
                    hintSlot = aq->quest.targetNpcSlot;
                    for (const auto& r : m_islandResidents) {
                        if (r.slot == hintSlot) { hintType = r.charType; break; }
                    }
                }
                if (hintSlot != 0) {
                    float hx = 0.0f, hy = 0.0f, hz = 0.0f;
                    if (GetResidentPos(mem, hintSlot, hintType, hx, hy, hz)) {
                        float dx = hx - gs.playerX;
                        float dy = hy - gs.playerY;
                        float dz = hz - gs.playerZ;
                        float d = std::sqrt(dx * dx + dy * dy + dz * dz);
                        if (d < 500.0f) {
                            char dBuf[32];
                            snprintf(dBuf, sizeof(dBuf), " (%.0fm)", d);
                            obj += dBuf;
                        }
                    }
                }
                ImGui::Indent(12.0f);
                ImGui::TextColored(aq->objectiveComplete ? ImVec4(0.55f, 1.00f, 0.65f, 1.0f)
                                                         : ImVec4(0.76f, 0.84f, 0.96f, 1.0f),
                                   "%s", obj.c_str());
                ImGui::Unindent(12.0f);
            }
        }

        if (!nearby.empty()) {
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::TextColored(ImVec4(1.00f, 0.82f, 0.35f, 0.95f), "Nearby Requests (!) - Press [Q]:");
            for (const auto& n : nearby) {
                if (n.dist < 500.0f) {
                    ImGui::TextColored(ImVec4(0.95f, 0.92f, 0.78f, 0.92f), " ! %s (%.0fm): %s",
                                       n.offer->giverName.c_str(), n.dist, n.offer->quest.title.c_str());
                } else {
                    ImGui::TextColored(ImVec4(0.95f, 0.92f, 0.78f, 0.92f), " ! %s: %s",
                                       n.offer->giverName.c_str(), n.offer->quest.title.c_str());
                }
            }
        }
    }
    ImGui::End();

    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

void VillagerQuestsMod::RenderQuestOfferPopup(const DQB2Mem::MemoryBridge& mem) {
    if (!m_offerPopup.active) return;

    const float fade = (std::min)(1.0f, (std::min)(m_offerPopup.elapsedSec * 5.5f, m_offerPopup.remainingSec * 1.4f));
    const auto& o = m_offerPopup.offer;

    const size_t totalChars   = o.quest.offerDialogue.size();
    const size_t visibleChars = (std::min)(totalChars, static_cast<size_t>(m_offerPopup.elapsedSec * 78.0f));

    std::string objLine = "Request: " + FormatOfferObjectiveText(o.quest);
    if (o.quest.type == VillagerQuests::QuestType::DeliverItem) {
        int owned = mem.CountAnyItemsOwned(o.quest.reqItemIds);
        char ownBuf[48];
        snprintf(ownBuf, sizeof(ownBuf), "  (You have %d)", owned);
        objLine += ownBuf;
    }

    char rewBuf[160];
    if (o.quest.rewardItemId != 0 && o.quest.rewardItemQty > 0) {
        snprintf(rewBuf, sizeof(rewBuf), "Reward: +%d Gratitude Hearts  +  %u x %s",
                 o.quest.rewardHearts, static_cast<unsigned>(o.quest.rewardItemQty),
                 o.quest.rewardItemLabel.c_str());
    } else {
        snprintf(rewBuf, sizeof(rewBuf), "Reward: +%d Gratitude Hearts", o.quest.rewardHearts);
    }

    DQB2Overlay::NativeDialogueSpec spec;
    spec.speakerName     = o.giverName;
    spec.speakerTag      = o.quest.title;
    spec.bodyText        = o.quest.offerDialogue.substr(0, visibleChars);
    spec.accentLine1     = objLine;
    spec.accentLine2     = rewBuf;
    spec.showBounceArrow = false;
    spec.hasChoices      = true;
    if (static_cast<int>(m_activeQuests.size()) < m_maxActiveQuests) {
        spec.choice1Key   = "Q";
        spec.choice1Label = "Accept!";
        spec.choice2Key   = "X";
        spec.choice2Label = "Not now";
    } else {
        spec.choice1Key   = "X";
        spec.choice1Label = "Quest Log Full";
    }
    spec.alpha    = fade;
    spec.animTime = m_offerPopup.elapsedSec;
    DQB2Overlay::RenderNativeDialogueBox(spec);
}

void VillagerQuestsMod::RenderQuestSpeechBanner() {
    if (!m_speechBanner.active) return;

    const float fade = (std::min)(1.0f, (std::min)(m_speechBanner.elapsedSec * 5.5f, m_speechBanner.remainingSec * 1.4f));
    const size_t totalChars   = m_speechBanner.text.size();
    const size_t visibleChars = (std::min)(totalChars, static_cast<size_t>(m_speechBanner.elapsedSec * 78.0f));

    DQB2Overlay::NativeDialogueSpec spec;
    spec.speakerName     = m_speechBanner.speakerName;
    spec.speakerTag      = m_speechBanner.isCompletion
        ? ("Request Complete! - " + m_speechBanner.questTitle)
        : m_speechBanner.questTitle;
    spec.bodyText        = m_speechBanner.text.substr(0, visibleChars);
    spec.accentLine2     = m_speechBanner.rewardLine;
    spec.accent2Green    = m_speechBanner.isCompletion;
    spec.showBounceArrow = (visibleChars >= totalChars);
    spec.footerKey2      = "X";
    spec.footerLabel2    = "Close";
    spec.alpha           = fade;
    spec.animTime        = m_speechBanner.elapsedSec;
    DQB2Overlay::RenderNativeDialogueBox(spec);
}

void VillagerQuestsMod::OnRenderHud(DQB2Mem::MemoryBridge& mem) {
    if(m_revisionState.Managed()&&(!IsEnabled()||!m_revisionState.CanRun()))return;
    if (!mem.IsInGame() || !mem.HasNpcTable()) return;
    RenderQuestTrackerHud(mem);
    RenderQuestOfferPopup(mem);
    RenderQuestSpeechBanner();
}

void VillagerQuestsMod::OnRenderTab(DQB2Mem::MemoryBridge& mem) {
    if(m_revisionState.Managed()&&(!IsEnabled()||!m_revisionState.CanRun()))return;
    const auto& gs = mem.GetSnapshot();
    ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "Villager Quests & Requests Journal");
    ImGui::SameLine();
    ImGui::TextDisabled("(Active: %zu/%d  |  Completed: %d  |  Hearts Earned: +%d)",
                        m_activeQuests.size(), m_maxActiveQuests, m_totalCompleted, m_totalHeartsEarned);
    ImGui::Separator();

    if (!gs.inGame) {
        ImGui::Spacing();
        ImGui::TextWrapped("Load a save file in Dragon Quest Builders 2 to receive background-correlated quests from Story NPCs, Farmers, Soldiers, Elders, and even your own Children!");
        ImGui::Spacing();
        ImGui::TextColored(ImVec4(0.65f, 0.90f, 0.65f, 1.0f), "Status: Enabled and waiting for save load.");
        return;
    }

    if (ImGui::Button("Refresh Village Requests (!)")) {
        m_npcRefreshCooldowns.clear();
        SyncResidentsAndOffers(mem, true);
        ModManager::Instance().PushToast("Requests Refreshed",
            "Generated " + std::to_string(m_availableOffers.size()) + " fresh villager requests on " +
            DQB2Mem::MemoryBridge::GetIslandName(gs.currentIsland) + "!", 4.0f);
    }
    ImGui::SameLine();
    ImGui::TextDisabled("Stand next to any [!] villager and press [Q] to view/accept/turn in quests (separate from [E]!).");

    ImGui::Spacing();
    if (ImGui::BeginTabBar("##QuestsSubTabs")) {
        // --- SUBTAB 1: ACTIVE QUESTS ---
        char activeTabLabel[64];
        snprintf(activeTabLabel, sizeof(activeTabLabel), "Active Quests (%zu)###ActiveQuestsTab", m_activeQuests.size());
        if (ImGui::BeginTabItem(activeTabLabel)) {
            ImGui::BeginChild("ActiveQuestsScroll", ImVec2(0, 0), false);
            if (m_activeQuests.empty()) {
                ImGui::Spacing();
                ImGui::TextDisabled("No active quests yet! Stand near a [!] villager and press [Q], or accept one from the Village Request Board tab.");
            } else {
                for (size_t i = 0; i < m_activeQuests.size(); ) {
                    auto& aq = m_activeQuests[i];
                    ImGui::PushID(static_cast<int>(aq.uid));
                    ImGui::BeginChild("ActiveQuestCard", ImVec2(0, 170.0f), true);

                    ImGui::TextColored(aq.objectiveComplete ? ImVec4(0.45f, 0.98f, 0.56f, 1.0f)
                                                            : ImVec4(0.98f, 0.86f, 0.36f, 1.0f),
                                       "%s  [%s]", aq.quest.title.c_str(),
                                       aq.objectiveComplete ? "READY TO TURN IN!" : "IN PROGRESS");
                    ImGui::Text("From: %s (%s)   |   Correlation: %s",
                                aq.giverName.c_str(), aq.giverJobName.c_str(),
                                aq.quest.correlationTag.c_str());

                    ImGui::TextWrapped("\"%s\"", aq.quest.offerDialogue.c_str());

                    std::string obj = FormatObjectiveText(aq);
                    ImGui::TextColored(ImVec4(0.68f, 0.92f, 1.00f, 1.0f), "Objective: %s", obj.c_str());
                    ImGui::SameLine();
                    ImGui::TextColored(ImVec4(1.00f, 0.82f, 0.45f, 1.0f), "  |  Reward: +%d Hearts%s%s",
                                       aq.quest.rewardHearts,
                                       aq.quest.rewardItemQty > 0 ? ", +" : "",
                                       aq.quest.rewardItemQty > 0
                                           ? (std::to_string(aq.quest.rewardItemQty) + " " + aq.quest.rewardItemLabel).c_str()
                                           : "");

                    bool removed = false;
                    if (aq.objectiveComplete) {
                        if (ImGui::SmallButton("Turn In & Claim Reward")) {
                            CompleteQuest(i, mem, false);
                            removed = true;
                        }
                        ImGui::SameLine();
                    }
                    if (!removed && ImGui::SmallButton("Abandon")) {
                        AbandonQuest(aq.uid);
                        removed = true;
                    }

                    ImGui::EndChild();
                    ImGui::PopID();
                    if (!removed) ++i;
                }
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        // --- SUBTAB 2: VILLAGE REQUEST BOARD (AVAILABLE!) ---
        char boardTabLabel[64];
        snprintf(boardTabLabel, sizeof(boardTabLabel), "Village Request Board (%zu)###RequestBoardTab", m_availableOffers.size());
        if (ImGui::BeginTabItem(boardTabLabel)) {
            ImGui::Text("Available Requests on %s (%zu waiting):",
                        DQB2Mem::MemoryBridge::GetIslandName(gs.currentIsland), m_availableOffers.size());
            ImGui::Separator();

            ImGui::BeginChild("RequestBoardScroll", ImVec2(0, 0), false);
            if (m_availableOffers.empty()) {
                ImGui::TextDisabled("No available requests right now. Click 'Refresh Village Requests (!)' above!");
            } else {
                for (size_t i = 0; i < m_availableOffers.size(); ) {
                    const auto offer = m_availableOffers[i];
                    ImGui::PushID(static_cast<int>(offer.giverSlot));
                    ImGui::BeginChild("OfferCard", ImVec2(0, 160.0f), true);

                    ImGui::TextColored(ImVec4(1.00f, 0.86f, 0.36f, 1.0f), "[!] %s: %s",
                                       offer.giverName.c_str(), offer.quest.title.c_str());
                    ImGui::SameLine();
                    ImGui::TextDisabled("(%s | %s | Room: %s)",
                                        offer.giverJobName.c_str(),
                                        offer.quest.correlationTag.c_str(),
                                        DQB2Mem::MemoryBridge::GetAmbianceName(offer.giverAmbiance));

                    ImGui::TextWrapped("\"%s\"", offer.quest.offerDialogue.c_str());

                    std::string obj = FormatOfferObjectiveText(offer.quest);
                    ImGui::TextColored(ImVec4(0.54f, 0.96f, 0.68f, 1.0f), "Task: %s", obj.c_str());
                    ImGui::SameLine();
                    ImGui::TextColored(ImVec4(1.00f, 0.82f, 0.45f, 1.0f), "  |  +%d Hearts%s%s",
                                       offer.quest.rewardHearts,
                                       offer.quest.rewardItemQty > 0 ? ", +" : "",
                                       offer.quest.rewardItemQty > 0
                                           ? (std::to_string(offer.quest.rewardItemQty) + " " + offer.quest.rewardItemLabel).c_str()
                                           : "");

                    bool accepted = false;
                    if (ImGui::SmallButton("Accept to Quest Log")) {
                        accepted = AcceptOffer(offer, mem);
                    }

                    ImGui::EndChild();
                    ImGui::PopID();
                    if (!accepted) ++i;
                }
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        // --- SUBTAB 3: COMPLETED QUESTS ---
        char compTabLabel[64];
        snprintf(compTabLabel, sizeof(compTabLabel), "Completed (%d)###CompletedQuestsTab", m_totalCompleted);
        if (ImGui::BeginTabItem(compTabLabel)) {
            ImGui::TextColored(ImVec4(0.48f, 0.96f, 0.62f, 1.0f),
                               "Total Quests Completed: %d   |   Gratitude Hearts Earned: +%d   |   Reward Items Earned: %d",
                               m_totalCompleted, m_totalHeartsEarned, m_totalRewardItemsEarned);
            ImGui::Separator();

            ImGui::BeginChild("CompletedScroll", ImVec2(0, 0), true);
            if (m_completedHistory.empty()) {
                ImGui::TextDisabled("Complete your first villager request to record it here!");
            } else {
                for (auto it = m_completedHistory.rbegin(); it != m_completedHistory.rend(); ++it) {
                    ImGui::BulletText("%s  (for %s - %s)  |  +%d Hearts%s%s",
                                      it->title.c_str(), it->giverName.c_str(), it->correlationTag.c_str(),
                                      it->heartsAwarded,
                                      it->itemRewardText.empty() ? "" : ", ",
                                      it->itemRewardText.c_str());
                }
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        // --- SUBTAB 4: SETTINGS ---
        if (ImGui::BeginTabItem("Quest Settings")) {
            char qHudLabel[128];
            snprintf(qHudLabel, sizeof(qHudLabel),
                     "Pin compact Active Quest Tracker HUD on screen (OFF = press [%s] for scrollable Quests Journal)",
                     ModManager::GetKeyName(ModManager::Instance().GetQuestsHotkey()));
            ImGui::Checkbox(qHudLabel, &m_showQuestTrackerHud);
            ImGui::Checkbox("Show Nearby Villagers with Requests [!] when HUD is pinned", &m_showNearbyRequestsOnHud);
            ImGui::Spacing();
            ModManager::Instance().RenderHotkeyPickers();
            ImGui::Separator();
            ImGui::SliderInt("Max Active Quests at Once", &m_maxActiveQuests, 1, 8);
            ImGui::SliderInt("Max Simultaneous Village Offers", &m_maxAvailableOffers, 2, 16);
            ImGui::SliderFloat("Cooldown Before Same NPC Offers Again (sec)", &m_npcCooldownAfterComplete, 5.0f, 180.0f, "%.0f sec");
            ImGui::Checkbox("Allow Story NPCs (Malroth, Bonanzo, Rosie, Lulu, etc.) to offer requests", &m_allowStoryNpcRequests);
            ImGui::Checkbox("Allow Children (including your own Builder Children!) to offer requests", &m_allowChildRequests);

            ImGui::Spacing();
            if (ImGui::Button("Save Quest Settings")) {
                ModManager::Instance().SaveConfig();
                SaveStateFile();
                ModManager::Instance().PushToast("Quest Settings Saved", "Your quest preferences have been saved.", 3.5f);
            }
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }
}

void VillagerQuestsMod::LoadConfig(const nlohmann::json& j) {
    auto clampInt = [](int v, int lo, int hi, int def) { return (v < lo || v > hi) ? def : v; };
    auto clampF   = [](float v, float lo, float hi, float def) { return (!std::isfinite(v) || v < lo || v > hi) ? def : v; };
    const int cfgVer = j.value("configVersion", 1);
    if (cfgVer >= 2) {
        if (j.contains("showQuestTrackerHud"))  m_showQuestTrackerHud      = j["showQuestTrackerHud"].get<bool>();
    } else {
        m_showQuestTrackerHud = false; // v1.1.0: clean screen by default - press [J] for scrollable Quests Journal!
    }
    if (j.contains("showNearbyRequestsOnHud"))  m_showNearbyRequestsOnHud  = j["showNearbyRequestsOnHud"].get<bool>();
    if (j.contains("maxActiveQuests"))          m_maxActiveQuests          = clampInt(j["maxActiveQuests"].get<int>(), 1, 8, 5);
    if (j.contains("maxAvailableOffers"))       m_maxAvailableOffers       = clampInt(j["maxAvailableOffers"].get<int>(), 2, 16, 10);
    if (j.contains("npcCooldownAfterComplete")) m_npcCooldownAfterComplete = clampF(j["npcCooldownAfterComplete"].get<float>(), 5.0f, 300.0f, 25.0f);
    if (j.contains("allowStoryNpcRequests"))    m_allowStoryNpcRequests    = j["allowStoryNpcRequests"].get<bool>();
    if (j.contains("allowChildRequests"))       m_allowChildRequests       = j["allowChildRequests"].get<bool>();
}

nlohmann::json VillagerQuestsMod::SaveConfig() const {
    return {
        { "configVersion",            2 },
        { "showQuestTrackerHud",      m_showQuestTrackerHud },
        { "showNearbyRequestsOnHud",  m_showNearbyRequestsOnHud },
        { "maxActiveQuests",          m_maxActiveQuests },
        { "maxAvailableOffers",       m_maxAvailableOffers },
        { "npcCooldownAfterComplete", m_npcCooldownAfterComplete },
        { "allowStoryNpcRequests",    m_allowStoryNpcRequests },
        { "allowChildRequests",       m_allowChildRequests }
    };
}

bool VillagerQuestsMod::PrepareRevision(const nlohmann::json* snapshot) {
    if(IsEnabled()||!m_revisionState.BeginPrepare())return false;
    try {
        if(snapshot){
            if(!snapshot->is_object()||snapshot->dump().size()>16u*1024u*1024u)return false;
            RestoreStateSnapshot(*snapshot);
            // Fail closed on partial, invalid, or incompatible codec data.
            if(CaptureStateSnapshot()!=*snapshot)return false;
        }
        m_revisionState.Prepared();return true;
    }catch(...){return false;}
}
bool VillagerQuestsMod::CaptureRevision(nlohmann::json& snapshot) const {
    if(!m_revisionState.Ready())return false;
    try {auto candidate=CaptureStateSnapshot();
        if(!candidate.is_object()||candidate.dump().size()>16u*1024u*1024u)return false;
        snapshot=std::move(candidate);return true;}catch(...){return false;}
}
nlohmann::json VillagerQuestsMod::CaptureStateSnapshot() const {
    nlohmann::json root;
    root["nextQuestUid"]           = m_nextQuestUid;
    root["totalCompleted"]         = m_totalCompleted;
    root["totalHeartsEarned"]      = m_totalHeartsEarned;
    root["totalRewardItemsEarned"] = m_totalRewardItemsEarned;

    root["activeQuests"] = nlohmann::json::array();
    for (const auto& aq : m_activeQuests) {
        root["activeQuests"].push_back({
            { "uid", aq.uid }, { "giverSlot", aq.giverSlot }, { "giverCharType", aq.giverCharType },
            { "island", aq.island }, { "giverName", aq.giverName }, { "giverJobName", aq.giverJobName },
            { "templateId", aq.quest.templateId }, { "title", aq.quest.title },
            { "correlationTag", aq.quest.correlationTag },
            { "offerDialogue", aq.quest.offerDialogue }, { "progressReminder", aq.quest.progressReminder },
            { "targetNpcReply", aq.quest.targetNpcReply }, { "turnInDialogue", aq.quest.turnInDialogue },
            { "type", static_cast<int>(aq.quest.type) },
            { "reqItemIds", aq.quest.reqItemIds }, { "reqItemLabel", aq.quest.reqItemLabel },
            { "targetAmount", aq.quest.targetAmount }, { "timeWindow", static_cast<int>(aq.quest.timeWindow) },
            { "targetNpcSlot", aq.quest.targetNpcSlot }, { "targetNpcName", aq.quest.targetNpcName },
            { "rewardHearts", aq.quest.rewardHearts }, { "rewardItemId", aq.quest.rewardItemId },
            { "rewardItemQty", aq.quest.rewardItemQty }, { "rewardItemLabel", aq.quest.rewardItemLabel },
            { "currentAmount", aq.currentAmount }, { "patrolAccumulated", aq.patrolAccumulated },
            { "startPlayerY", aq.startPlayerY }, { "maxHeightDelta", aq.maxHeightDelta },
            { "heartsAccumulated", aq.heartsAccumulated },
            { "objectiveComplete", aq.objectiveComplete }, { "notifiedReady", aq.notifiedReady }
        });
    }

    root["completedHistory"] = nlohmann::json::array();
    for (const auto& c : m_completedHistory) {
        root["completedHistory"].push_back({
            { "title", c.title }, { "giverName", c.giverName },
            { "correlationTag", c.correlationTag }, { "heartsAwarded", c.heartsAwarded },
            { "itemRewardText", c.itemRewardText }
        });
    }

    return root;
}

void VillagerQuestsMod::SaveStateFile() {
    if (m_revisionState.Managed()||m_statePath.empty()) return;
    try {
        auto root = CaptureStateSnapshot();
        if (!ModManager::WriteJsonAtomic(m_statePath, root.dump(2))) {
            DQB2Log::Write("VillagerQuests: Failed to atomically write quests_state.json.");
        }
    } catch (...) {
        DQB2Log::Write("VillagerQuests: Failed to write quests_state.json.");
    }
}

void VillagerQuestsMod::RestoreStateSnapshot(const nlohmann::json& root) {
    m_nextQuestUid           = root.value("nextQuestUid", 1u);
    m_totalCompleted         = root.value("totalCompleted", 0);
    m_totalHeartsEarned      = root.value("totalHeartsEarned", 0);
    m_totalRewardItemsEarned = root.value("totalRewardItemsEarned", 0);

    m_activeQuests.clear();
    if (root.contains("activeQuests") && root["activeQuests"].is_array()) {
        for (const auto& item : root["activeQuests"]) {
            ActiveQuestEntry aq;
            // value() eagerly evaluates its default; only allocate when absent.
            if(item.contains("uid"))aq.uid=item.at("uid").get<uint32_t>();
            else aq.uid=m_nextQuestUid++;
            if(aq.uid==0||aq.uid==UINT32_MAX)throw std::runtime_error("invalid quest UID");
            if(m_nextQuestUid<=aq.uid)m_nextQuestUid=aq.uid+1;
            aq.giverSlot              = item.value("giverSlot", 0u);
            aq.giverCharType          = item.value("giverCharType", static_cast<uint16_t>(0));
            aq.island                 = item.value("island", static_cast<uint8_t>(1));
            aq.giverName              = item.value("giverName", "");
            aq.giverJobName           = item.value("giverJobName", "Villager");
            aq.quest.templateId       = item.value("templateId", "");
            aq.quest.title            = item.value("title", "Village Request");
            aq.quest.correlationTag   = item.value("correlationTag", "Village Request");
            aq.quest.offerDialogue    = item.value("offerDialogue", "");
            aq.quest.progressReminder = item.value("progressReminder", "");
            aq.quest.targetNpcReply   = item.value("targetNpcReply", "");
            aq.quest.turnInDialogue   = item.value("turnInDialogue", "");
            aq.quest.type             = static_cast<VillagerQuests::QuestType>(item.value("type", 0));
            if (item.contains("reqItemIds") && item["reqItemIds"].is_array()) {
                for (const auto& id : item["reqItemIds"]) aq.quest.reqItemIds.push_back(id.get<uint16_t>());
            }
            aq.quest.reqItemLabel     = item.value("reqItemLabel", "Supplies");
            aq.quest.targetAmount     = item.value("targetAmount", 1);
            aq.quest.timeWindow       = static_cast<VillagerQuests::TimeWindow>(item.value("timeWindow", 0));
            aq.quest.targetNpcSlot    = item.value("targetNpcSlot", 0u);
            aq.quest.targetNpcName    = item.value("targetNpcName", "");
            aq.quest.rewardHearts     = item.value("rewardHearts", 25);
            aq.quest.rewardItemId     = item.value("rewardItemId", static_cast<uint16_t>(0));
            aq.quest.rewardItemQty    = item.value("rewardItemQty", static_cast<uint16_t>(0));
            aq.quest.rewardItemLabel  = item.value("rewardItemLabel", "");
            aq.currentAmount          = item.value("currentAmount", 0);
            aq.patrolAccumulated      = item.value("patrolAccumulated", 0.0f);
            aq.startPlayerY           = item.value("startPlayerY", 0.0f);
            aq.maxHeightDelta         = item.value("maxHeightDelta", 0.0f);
            aq.heartsAccumulated      = item.value("heartsAccumulated", 0);
            aq.objectiveComplete      = item.value("objectiveComplete", false);
            aq.notifiedReady          = item.value("notifiedReady", false);
            m_activeQuests.push_back(std::move(aq));
        }
    }

    m_completedHistory.clear();
    if (root.contains("completedHistory") && root["completedHistory"].is_array()) {
        for (const auto& item : root["completedHistory"]) {
            CompletedQuestRecord rec;
            rec.title          = item.value("title", "");
            rec.giverName      = item.value("giverName", "");
            rec.correlationTag = item.value("correlationTag", "");
            rec.heartsAwarded  = item.value("heartsAwarded", 0);
            rec.itemRewardText = item.value("itemRewardText", "");
            m_completedHistory.push_back(std::move(rec));
        }
    }
}

void VillagerQuestsMod::LoadStateFile() {
    if (m_revisionState.Managed()||m_statePath.empty()) return;
    try {
        nlohmann::json root;
        if (!ModManager::ReadJsonWithBackup(m_statePath, root)) return;

        RestoreStateSnapshot(root);
    } catch (...) {
        DQB2Log::Write("VillagerQuests: Could not parse quests_state.json; starting fresh.");
    }
}
