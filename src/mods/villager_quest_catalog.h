#pragma once

#include "../dqb2_memory.h"
#include "villager_life_sim.h"
#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace VillagerQuests {

// Verified real DQB2 Steam Inventory/Bag Item IDs (from CMNDAT item.txt + B00 hotbar verification!)
namespace ItemId {
    constexpr uint16_t MedicinalHerb    = 2;    // Consumable
    constexpr uint16_t GrilledMushroom  = 111;  // Cooked food
    constexpr uint16_t Bread            = 127;  // Cooked food
    constexpr uint16_t SuperiorMedicine = 198;  // Upgraded medicine
    constexpr uint16_t WoodenFence      = 220;  // Decor
    constexpr uint16_t Candle           = 250;  // Light
    constexpr uint16_t Stone            = 404;  // Material (B00 verified)
    constexpr uint16_t Wood             = 407;  // Material (B00 verified)
    constexpr uint16_t Cord             = 410;  // Material (B00 verified)
    constexpr uint16_t Coal             = 425;  // Material
    constexpr uint16_t Copper           = 426;  // Material
    constexpr uint16_t Iron             = 427;  // Material
    constexpr uint16_t CopperIngot      = 431;  // Smelted ingot
    constexpr uint16_t IronIngot        = 432;  // Smelted ingot
    constexpr uint16_t Cotton           = 475;  // Material
    constexpr uint16_t MedicinalLeaf    = 565;  // Material
    constexpr uint16_t GoldIngot        = 576;  // Rare ingot
    constexpr uint16_t Fur              = 705;  // Material
    constexpr uint16_t RawMeat          = 706;  // Ingredient
    constexpr uint16_t VegJuice         = 990;  // Drink
    constexpr uint16_t Earth            = 1001; // Block
    constexpr uint16_t GrassyEarth      = 1002; // Block
    constexpr uint16_t Milk             = 1144; // Drink
    constexpr uint16_t PinkFlower       = 1204; // Flower
    constexpr uint16_t WhiteFlower      = 1206; // Flower
    constexpr uint16_t Barrel           = 1253; // Furniture
    constexpr uint16_t Barricade        = 1259; // Defense
    constexpr uint16_t Torch            = 1278; // Light
    constexpr uint16_t Bonfire          = 1280; // Light
    constexpr uint16_t WoodenTable      = 1291; // Furniture
    constexpr uint16_t WoodenStool      = 1294; // Furniture
    constexpr uint16_t WoodenSteps      = 1405; // Block (B00 verified)
    constexpr uint16_t Acorn            = 1479; // Seed/nut
    constexpr uint16_t HeartySalad      = 1656; // Cooked food
    constexpr uint16_t GrilledScallop   = 1725; // Cooked food
    constexpr uint16_t Oil              = 1766; // Material (B00 verified)
    constexpr uint16_t SpoiledSoil      = 1784; // Block / Mud (B00 verified)
    constexpr uint16_t Scarecrow        = 1817; // Farm tool (B00 verified)
    constexpr uint16_t WheatSeeds       = 1819; // Seed
    constexpr uint16_t CabbageSeeds     = 1821; // Seed (B00 verified)
    constexpr uint16_t TomatoSeeds      = 1831; // Seed
    constexpr uint16_t Wheat            = 1862; // Crop
    constexpr uint16_t Cabbage          = 1864; // Crop
    constexpr uint16_t Pumpkin          = 1873; // Crop
    constexpr uint16_t Tomato           = 1874; // Crop
    constexpr uint16_t StrawMattress    = 1908; // Bed
    constexpr uint16_t DryGrass         = 1918; // Material (B00 verified)
    constexpr uint16_t Scallop          = 1919; // Ingredient
    constexpr uint16_t WhiteFlowerSeeds = 1971; // Seed
    constexpr uint16_t PinkFlowerSeeds  = 1973; // Seed
    constexpr uint16_t NightSoil        = 1975; // Fertilizer
    constexpr uint16_t TimberedWall     = 1987; // Block (B00 verified)
    constexpr uint16_t WoodFloorboards  = 1988; // Block (B00 verified)
    constexpr uint16_t GrassFibre       = 1994; // Material
    constexpr uint16_t Mushroom         = 2041; // Ingredient
    constexpr uint16_t CommunityChest   = 2045; // Storage (B00 verified)
    constexpr uint16_t FruitPie         = 2142; // Dessert
    constexpr uint16_t PumpkinSoup      = 2177; // Soup
    constexpr uint16_t Steak            = 2331; // Cooked meat
} // namespace ItemId

enum class QuestType : int {
    DeliverItem     = 0, // Gather/deliver real DQB2 item(s) from Inventory/Bag
    TalkToVillager  = 1, // Visit & talk to a specific target NPC, then report back
    PatrolDistance  = 2, // Walk/patrol N blocks around the island, then report back
    ReachHighGround = 3, // Climb +N blocks above quest-giver altitude, then report back
    EarnHearts      = 4, // Earn +N new Gratitude Hearts on the island, then report back
    VisitAtTime     = 5  // Greet the quest-giver during Morning / Sunset / Night!
};

enum class TimeWindow : int {
    Any     = 0,
    Morning = 1, // TimeOfDay 180..480 (Sunrise / Early Morning)
    Sunset  = 2, // TimeOfDay 820..1030 (Golden Sunset / Dusk)
    Night   = 3  // TimeOfDay >= 1030 || < 180 (Starry Night)
};

struct GeneratedQuest {
    std::string templateId;
    std::string title;
    std::string correlationTag;    // Explains WHY this NPC wants this (e.g., "Story Hero: Malroth", "Farmer + Natural")
    std::string offerDialogue;     // What the NPC says when offering the request
    std::string progressReminder;  // What the NPC says if you talk before finishing
    std::string targetNpcReply;    // What the target NPC says (for TalkToVillager quests)
    std::string turnInDialogue;    // What the NPC says when you complete the quest

    QuestType   type = QuestType::DeliverItem;
    std::vector<uint16_t> reqItemIds; // Allowed item IDs for DeliverItem
    std::string reqItemLabel;         // Readable item label (e.g. "Wood", "Dry Grass", "Fresh Crops")
    int         targetAmount = 1;     // Count of items, blocks walked, blocks climbed, or hearts earned
    TimeWindow  timeWindow = TimeWindow::Any;

    // For TalkToVillager quests
    uint32_t    targetNpcSlot = 0;
    std::string targetNpcName;

    // Real in-game rewards!
    int32_t     rewardHearts = 25;
    uint16_t    rewardItemId = 0;
    uint16_t    rewardItemQty = 0;
    std::string rewardItemLabel;
};

struct NpcQuestProfile {
    DQB2Mem::NpcSnapshot npc;
    VillagerLifeSimMod::VillagerLifeContext life;
    std::string builderName;
    uint8_t     builderSex = 2;       // 1=M, 2=F (so Builder's children naturally call you Mom/Dad!)
    uint8_t     currentIsland = 1;
    float       currentTimeOfDay = 600.0f;
};

const char* GetItemDisplayName(uint16_t itemId);
const char* GetTimeWindowLabel(TimeWindow tw);
bool        IsTimeInWindow(float timeOfDay, TimeWindow tw);

// Generates a richly correlated quest tailored to this NPC's story identity, job, room ambiance,
// life stage (Child/Adult/Elder), personality, and family relationships!
bool GenerateQuestForNpc(
    const NpcQuestProfile& profile,
    const std::vector<DQB2Mem::NpcSnapshot>& islandResidents,
    const std::vector<std::string>& avoidTemplateIds,
    std::mt19937& rng,
    GeneratedQuest& outQuest);

} // namespace VillagerQuests
