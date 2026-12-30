#include "villager_quest_catalog.h"
#include "villager_dialogue.h"

#include <algorithm>
#include <cstdio>

namespace VillagerQuests {

namespace {

void ReplaceAll(std::string& str, const char* from, const std::string& to) {
    size_t fromLen = std::char_traits<char>::length(from);
    if (fromLen == 0) return;
    size_t pos = 0;
    while ((pos = str.find(from, pos)) != std::string::npos) {
        str.replace(pos, fromLen, to);
        pos += to.size();
    }
}

struct PickedTarget {
    uint32_t    slot = 0;
    std::string name;
};

// Pick a meaningful target villager on the same island (preferring specific charTypes, family, partner, or job group!)
PickedTarget PickSocialTarget(
    const NpcQuestProfile& profile,
    const std::vector<DQB2Mem::NpcSnapshot>& residents,
    const std::vector<uint16_t>& preferCharTypes,
    bool preferOtherParent,
    bool preferPartner,
    std::mt19937& rng) {

    if (preferOtherParent) {
        int otherSlot = (profile.life.parentASlot == 0) ? profile.life.parentBSlot : profile.life.parentASlot;
        if (otherSlot > 0) {
            for (const auto& r : residents) {
                if (r.slot == static_cast<uint32_t>(otherSlot) && r.slot != profile.npc.slot) {
                    return { r.slot, r.DisplayName() };
                }
            }
        }
    }
    if (preferPartner && profile.life.partnerSlot > 0) {
        for (const auto& r : residents) {
            if (r.slot == static_cast<uint32_t>(profile.life.partnerSlot) && r.slot != profile.npc.slot) {
                return { r.slot, r.DisplayName() };
            }
        }
    }

    if (!preferCharTypes.empty()) {
        std::vector<PickedTarget> preferred;
        for (const auto& r : residents) {
            if (r.slot == profile.npc.slot || !r.IsHumanJob()) continue;
            if (std::find(preferCharTypes.begin(), preferCharTypes.end(), r.charType) != preferCharTypes.end()) {
                preferred.push_back({ r.slot, r.DisplayName() });
            }
        }
        if (!preferred.empty()) {
            std::uniform_int_distribution<size_t> d(0, preferred.size() - 1);
            return preferred[d(rng)];
        }
    }

    std::vector<PickedTarget> others;
    for (const auto& r : residents) {
        if (r.slot == profile.npc.slot || !r.IsHumanJob()) continue;
        others.push_back({ r.slot, r.DisplayName() });
    }
    if (others.empty()) return {};
    std::uniform_int_distribution<size_t> d(0, others.size() - 1);
    return others[d(rng)];
}

struct CandidateQuest {
    GeneratedQuest q;
    int weight = 10;
};

void FormatQuestStrings(GeneratedQuest& q, const NpcQuestProfile& profile, std::mt19937& rng) {
    std::uniform_int_distribution<int> pct(1, 100);
    std::string npcName = profile.npc.DisplayName();
    std::string bName   = profile.builderName.empty() ? "Builder" : profile.builderName;
    std::string islName = DQB2Mem::MemoryBridge::GetIslandName(profile.currentIsland);
    std::string tName   = q.targetNpcName.empty() ? "a neighbor" : q.targetNpcName;

    // Resolve natural Mom/Dad + Name references for Builder's children!
    std::string youPar = bName;
    std::string otherP = (profile.life.parentASlot == 0) ? profile.life.parentBName : profile.life.parentAName;
    uint8_t otherSex   = (profile.life.parentASlot == 0) ? profile.life.parentBSex  : profile.life.parentASex;

    if (profile.life.isBuildersChild) {
        bool useKinYou = (pct(rng) <= 80);
        if (useKinYou) {
            youPar = (profile.builderSex == 1) ? "Dad" : "Mom";
        }
        bool useKinOther = (pct(rng) <= 65 && otherSex != 0 && otherSex != profile.builderSex);
        if (useKinOther) {
            otherP = (otherSex == 1) ? "Dad" : "Mom";
        } else if (otherP.empty()) {
            otherP = (otherSex == 1) ? "Dad" : ((otherSex == 2) ? "Mom" : "my other parent");
        }
    } else if (otherP.empty()) {
        otherP = "my parent";
    }

    const char* otherHe     = (otherSex == 1) ? "he"  : ((otherSex == 2) ? "she" : "they");
    const char* otherHim    = (otherSex == 1) ? "him" : ((otherSex == 2) ? "her" : "them");
    const char* otherHimCap = (otherSex == 1) ? "Him" : ((otherSex == 2) ? "Her" : "Them");
    const char* otherHis    = (otherSex == 1) ? "his" : ((otherSex == 2) ? "her" : "their");

    auto fmt = [&](std::string& s) {
        ReplaceAll(s, "{OTHER_HIM_CAP}", otherHimCap);
        ReplaceAll(s, "{OTHER_PARENT}",  otherP);
        ReplaceAll(s, "{OTHER_HIM}",     otherHim);
        ReplaceAll(s, "{OTHER_HIS}",     otherHis);
        ReplaceAll(s, "{OTHER_HE}",      otherHe);
        ReplaceAll(s, "{YOU_PAR}",       youPar);
        ReplaceAll(s, "{NPC}",           npcName);
        ReplaceAll(s, "{BUILDER}",       bName);
        ReplaceAll(s, "{ISLAND}",        islName);
        ReplaceAll(s, "{TARGET}",        tName);
        ReplaceAll(s, "{ITEM}",          q.reqItemLabel);
        ReplaceAll(s, "{COUNT}",         std::to_string(q.targetAmount));
    };
    fmt(q.title);
    fmt(q.offerDialogue);
    fmt(q.progressReminder);
    fmt(q.targetNpcReply);
    fmt(q.turnInDialogue);
}

void AddItemQuest(
    std::vector<CandidateQuest>& pool, int weight,
    const char* id, const char* title, const char* corrTag,
    std::vector<uint16_t> itemIds, const char* itemLabel, int count,
    const char* offer, const char* reminder, const char* turnIn,
    int32_t hearts, uint16_t rewItemId, uint16_t rewQty) {
    CandidateQuest c;
    c.weight = weight;
    c.q.templateId       = id;
    c.q.title            = title;
    c.q.correlationTag   = corrTag;
    c.q.type             = QuestType::DeliverItem;
    c.q.reqItemIds       = std::move(itemIds);
    c.q.reqItemLabel     = itemLabel;
    c.q.targetAmount     = count;
    c.q.offerDialogue    = offer;
    c.q.progressReminder = reminder;
    c.q.turnInDialogue   = turnIn;
    c.q.rewardHearts     = hearts;
    c.q.rewardItemId     = rewItemId;
    c.q.rewardItemQty    = rewQty;
    c.q.rewardItemLabel  = GetItemDisplayName(rewItemId);
    pool.push_back(std::move(c));
}

void AddTalkQuest(
    std::vector<CandidateQuest>& pool, int weight,
    const char* id, const char* title, const char* corrTag,
    const PickedTarget& target,
    const char* offer, const char* reminder, const char* targetReply, const char* turnIn,
    int32_t hearts, uint16_t rewItemId, uint16_t rewQty) {
    if (target.slot == 0) return;
    CandidateQuest c;
    c.weight = weight;
    c.q.templateId       = id;
    c.q.title            = title;
    c.q.correlationTag   = corrTag;
    c.q.type             = QuestType::TalkToVillager;
    c.q.targetAmount     = 1;
    c.q.targetNpcSlot    = target.slot;
    c.q.targetNpcName    = target.name;
    c.q.offerDialogue    = offer;
    c.q.progressReminder = reminder;
    c.q.targetNpcReply   = targetReply;
    c.q.turnInDialogue   = turnIn;
    c.q.rewardHearts     = hearts;
    c.q.rewardItemId     = rewItemId;
    c.q.rewardItemQty    = rewQty;
    c.q.rewardItemLabel  = GetItemDisplayName(rewItemId);
    pool.push_back(std::move(c));
}

void AddPatrolQuest(
    std::vector<CandidateQuest>& pool, int weight,
    const char* id, const char* title, const char* corrTag,
    int blocks,
    const char* offer, const char* reminder, const char* turnIn,
    int32_t hearts, uint16_t rewItemId, uint16_t rewQty) {
    CandidateQuest c;
    c.weight = weight;
    c.q.templateId       = id;
    c.q.title            = title;
    c.q.correlationTag   = corrTag;
    c.q.type             = QuestType::PatrolDistance;
    c.q.targetAmount     = blocks;
    c.q.offerDialogue    = offer;
    c.q.progressReminder = reminder;
    c.q.turnInDialogue   = turnIn;
    c.q.rewardHearts     = hearts;
    c.q.rewardItemId     = rewItemId;
    c.q.rewardItemQty    = rewQty;
    c.q.rewardItemLabel  = GetItemDisplayName(rewItemId);
    pool.push_back(std::move(c));
}

void AddClimbQuest(
    std::vector<CandidateQuest>& pool, int weight,
    const char* id, const char* title, const char* corrTag,
    int heightDelta,
    const char* offer, const char* reminder, const char* turnIn,
    int32_t hearts, uint16_t rewItemId, uint16_t rewQty) {
    CandidateQuest c;
    c.weight = weight;
    c.q.templateId       = id;
    c.q.title            = title;
    c.q.correlationTag   = corrTag;
    c.q.type             = QuestType::ReachHighGround;
    c.q.targetAmount     = heightDelta;
    c.q.offerDialogue    = offer;
    c.q.progressReminder = reminder;
    c.q.turnInDialogue   = turnIn;
    c.q.rewardHearts     = hearts;
    c.q.rewardItemId     = rewItemId;
    c.q.rewardItemQty    = rewQty;
    c.q.rewardItemLabel  = GetItemDisplayName(rewItemId);
    pool.push_back(std::move(c));
}

void AddHeartsQuest(
    std::vector<CandidateQuest>& pool, int weight,
    const char* id, const char* title, const char* corrTag,
    int heartsToEarn,
    const char* offer, const char* reminder, const char* turnIn,
    int32_t hearts, uint16_t rewItemId, uint16_t rewQty) {
    CandidateQuest c;
    c.weight = weight;
    c.q.templateId       = id;
    c.q.title            = title;
    c.q.correlationTag   = corrTag;
    c.q.type             = QuestType::EarnHearts;
    c.q.targetAmount     = heartsToEarn;
    c.q.offerDialogue    = offer;
    c.q.progressReminder = reminder;
    c.q.turnInDialogue   = turnIn;
    c.q.rewardHearts     = hearts;
    c.q.rewardItemId     = rewItemId;
    c.q.rewardItemQty    = rewQty;
    c.q.rewardItemLabel  = GetItemDisplayName(rewItemId);
    pool.push_back(std::move(c));
}

void AddTimeQuest(
    std::vector<CandidateQuest>& pool, int weight,
    const char* id, const char* title, const char* corrTag,
    TimeWindow tw,
    const char* offer, const char* reminder, const char* turnIn,
    int32_t hearts, uint16_t rewItemId, uint16_t rewQty) {
    CandidateQuest c;
    c.weight = weight;
    c.q.templateId       = id;
    c.q.title            = title;
    c.q.correlationTag   = corrTag;
    c.q.type             = QuestType::VisitAtTime;
    c.q.targetAmount     = 1;
    c.q.timeWindow       = tw;
    c.q.offerDialogue    = offer;
    c.q.progressReminder = reminder;
    c.q.turnInDialogue   = turnIn;
    c.q.rewardHearts     = hearts;
    c.q.rewardItemId     = rewItemId;
    c.q.rewardItemQty    = rewQty;
    c.q.rewardItemLabel  = GetItemDisplayName(rewItemId);
    pool.push_back(std::move(c));
}

// ============================================================================
// LAYER 1: STORY NPC SIGNATURE QUESTS (Lore-Accurate Backgrounds!)
// ============================================================================
void AppendStoryNpcQuests(
    const NpcQuestProfile& profile,
    const std::vector<DQB2Mem::NpcSnapshot>& residents,
    std::vector<CandidateQuest>& pool,
    std::mt19937& rng) {

    switch (profile.npc.charType) {
        case 1: { // MALROTH
            auto tFood = PickSocialTarget(profile, residents, { 14, 24, 4, 2 }, false, true, rng);
            AddItemQuest(pool, 26, "story_malroth_rations", "Monster-Smashing Rations", "Story Partner: Malroth",
                { ItemId::GrilledMushroom, ItemId::RawMeat, ItemId::Steak, ItemId::MedicinalHerb, ItemId::Bread },
                "Hearty Food or Herbs", 2,
                "Oi, {BUILDER}! My stomach is growling louder than a troll. Bring me {COUNT} hearty meals or healing herbs so we're ready to smash anything that moves!",
                "Are you still hunting down {COUNT} hearty meals or herbs? Hurry up, I'm starving over here!",
                "Now we're talking! Nothing beats good grub before a fight. Here, take these for the road, {BUILDER}!",
                35, ItemId::MedicinalHerb, 3);

            AddPatrolQuest(pool, 24, "story_malroth_patrol", "Island Monster Sweep", "Story Partner: Malroth", 75,
                "It has been way too quiet on {ISLAND}. Let's stretch our legs: patrol {COUNT} blocks around town and see if any monsters are lurking nearby!",
                "We still have more ground to cover! Patrol {COUNT} blocks around {ISLAND}, then check back in with me.",
                "Heh, clear skies and not a single monster daring to show its mug. Great patrol, {BUILDER}!",
                35, ItemId::Stone, 6);

            AddClimbQuest(pool, 22, "story_malroth_lookout", "High-Ground Lookout", "Story Partner: Malroth", 8,
                "Hey, {BUILDER}, climb up somewhere at least {COUNT} blocks higher than here and scout the horizon! I bet you can spot trouble from miles away.",
                "Find a hill, rooftop, or stack of blocks {COUNT} blocks higher up, then come tell me what you saw!",
                "Sweet view from up there, huh? Nobody is sneaking up on our island while we're keeping watch!",
                30, ItemId::GrilledMushroom, 2);

            AddTalkQuest(pool, 22, "story_malroth_dinner", "Check on Dinner", "Story Partner: Malroth", tFood,
                "Hey, {BUILDER}, go ask {TARGET} if dinner is anywhere near ready. Whenever I ask myself, they just yell at me for peeking in the pots!",
                "Have you asked {TARGET} about dinner yet? Tell them I'm ready for seconds!",
                "Tell Malroth to keep his hands off the kitchen table until it's cooked! Still, I'll save him an extra helping.",
                "Haha, I knew they'd say that! It was worth a shot, though. Thanks for scouting the kitchen, {BUILDER}!",
                25, ItemId::Bread, 2);
            break;
        }

        case 2: { // BONANZO (Authentic Furrowfield rustic voice!)
            auto tFarm = PickSocialTarget(profile, residents, { 4, 6, 26 }, false, true, rng);
            AddItemQuest(pool, 26, "story_bonanzo_drygrass", "Mulch for the Fields", "Furrowfield Veteran Farmer",
                { ItemId::DryGrass }, "Dry Grass", 6,
                "Mornin', {BUILDER}. If we want this old earth to grow proper crops again, it en't gonna do it without good mulch! Reckon you could spare {COUNT} bundles o' Dry Grass?",
                "Whenever you've rounded up {COUNT} bundles o' Dry Grass, bring 'em right over afore sundown.",
                "Cor, fine graft, {BUILDER}! Mixin' this into the furrows'll do wonders -- me old back thanks yer! Take these seeds!",
                30, ItemId::CabbageSeeds, 4);

            AddItemQuest(pool, 24, "story_bonanzo_wood", "Sturdy Fence Timber", "Furrowfield Veteran Farmer",
                { ItemId::Wood }, "Wood", 6,
                "Blasted pests keep eyein' our seedlings! Bring me {COUNT} pieces o' Wood so I can shore up the borders round the farm proper.",
                "Still roundin' up {COUNT} pieces o' Wood? No rush, proper woodwork en't built in a hurry.",
                "Now that's proper solid timber! Our sprouts'll sleep easy tonight. Here's some fresh fertilizer for yer fields!",
                30, ItemId::NightSoil, 3);

            AddItemQuest(pool, 22, "story_bonanzo_cord", "Binding Twine for the Harvest", "Furrowfield Veteran Farmer",
                { ItemId::Cord }, "Cord", 4,
                "Me old harvest bundles keep comin' undone! Yer got {COUNT} lengths o' Cord I could use to tie up the stalks?",
                "Got {COUNT} lengths o' Cord in yer bag yet? Every bit keeps the farm runnin' proper.",
                "Much obliged, {BUILDER}! Tight knots an' tidy harvests -- that's the Furrowfield way!",
                30, ItemId::MedicinalHerb, 2);

            AddTalkQuest(pool, 22, "story_bonanzo_tip", "Pass Along a Farming Tip", "Furrowfield Veteran Farmer", tFarm,
                "Say, {BUILDER}, could yer check on {TARGET} an' remind 'em to water the edges o' the plot afore dark?",
                "Don't forget to pass me waterin' tip along to {TARGET}!",
                "Oh, old Bonanzo sent you? Tell him I already have me watering pot ready!",
                "Heh, glad to hear {TARGET}'s stayin' sharp! Appreciate yer runnin' that errand, {BUILDER}.",
                25, ItemId::CabbageSeeds, 3);
            break;
        }

        case 4: { // ROSIE (Wholesome rustic country-girl cheer!)
            auto tFriend = PickSocialTarget(profile, residents, { 2, 26, 24, 6 }, false, true, rng);
            AddItemQuest(pool, 26, "story_rosie_mud", "Clearing Spoiled Ground", "Furrowfield Dreamer",
                { ItemId::SpoiledSoil, ItemId::Earth }, "Spoiled Soil or Earth", 10,
                "Ooh, {BUILDER}! We've got so much bloomin' spoiled ground to clear afore we can plant more cabbages! Reckon you can bring me {COUNT} blocks o' Spoiled Soil or Earth?",
                "Still diggin' up {COUNT} blocks o' Spoiled Soil or Earth? Ooh, I can't wait till the whole valley turns green!",
                "Cor!! Look how much room that clears up for fresh sprouts -- en't it just amazin'?! Take these cabbage seeds!",
                35, ItemId::CabbageSeeds, 5);

            AddItemQuest(pool, 24, "story_rosie_cabbage", "Cabbage Patch Pride", "Furrowfield Dreamer",
                { ItemId::Cabbage, ItemId::CabbageSeeds }, "Cabbages or Cabbage Seeds", 3,
                "Nothin' makes me happier than crisp green cabbages! If you can bring me {COUNT} Cabbages or packs o' Cabbage Seeds, I'll make sure our patch shines proper!",
                "Found {COUNT} Cabbages or packs o' Cabbage Seeds yet? Every single bloomin' leaf counts!",
                "Ooh, look how fresh these are -- en't they gorgeous?! Furrowfield really is comin' back to life thanks to you, {BUILDER}!",
                35, ItemId::Bread, 3);

            AddItemQuest(pool, 22, "story_rosie_wood", "Garden Trellis Lumber", "Furrowfield Dreamer",
                { ItemId::Wood, ItemId::TimberedWall }, "Wood or Timbered Walls", 5,
                "I wanna spruce up the garden beds so everyone smiles when they walk past! Could you bring me {COUNT} pieces o' Wood or Timbered Walls?",
                "Got {COUNT} pieces o' Wood or Timbered Walls ready? Our garden's gonna look proper cozy!",
                "Ooh, thank you ever so much, {BUILDER}! Take these flower seeds to brighten up town too!",
                30, ItemId::PinkFlowerSeeds, 3);

            AddTalkQuest(pool, 24, "story_rosie_cheer", "Spread Furrowfield Cheer", "Furrowfield Dreamer", tFriend,
                "Everyone's been workin' their socks off lately! Could you go tell {TARGET} that I reckon they're doin' a bloomin' amazin' job?",
                "Go brighten {TARGET}'s day an' tell 'em I'm cheerin' 'em on!",
                "Aww, Rosie said that? Tell her she's the heart and soul of this whole valley!",
                "Heehee, hearin' that makes me heart bounce! Thanks for sharin' the cheer, {BUILDER}!",
                25, ItemId::Cabbage, 2);
            break;
        }

        case 5: { // CAPTAIN BROWNBEARD
            auto tCrew = PickSocialTarget(profile, residents, { 1, 14, 2, 4 }, false, true, rng);
            AddItemQuest(pool, 26, "story_brownbeard_hull", "Patching the Sloop's Planks", "Seafaring Captain",
                { ItemId::Wood, ItemId::WoodFloorboards }, "Wood or Floorboards", 8,
                "Ahoy, {BUILDER}! That last squall rattled me ship's ribs. Bring me {COUNT} pieces of Wood or Floorboards so she stays seaworthy!",
                "Still rustlin' up {COUNT} pieces of Wood or Floorboards for me deck planks? No rush, matey!",
                "Har har! Sturdy timber fit for the high seas! Take this rigging cord with me gratitude!",
                35, ItemId::Cord, 5);

            AddItemQuest(pool, 24, "story_brownbeard_rigging", "Fresh Rigging and Lantern Oil", "Seafaring Captain",
                { ItemId::Cord, ItemId::Oil }, "Cord or Oil", 4,
                "A captain never sails without good rope and bright ship lamps! Can ye spare {COUNT} supplies of Cord or Oil for the voyage ahead?",
                "I'll need {COUNT} supplies of Cord or Oil for the rigging and lamps whenever ye find them, matey!",
                "Splendid haul! Me lanterns will shine clear across the waves! Enjoy these tasty scallops!",
                35, ItemId::GrilledScallop, 2);

            AddPatrolQuest(pool, 24, "story_brownbeard_chart", "Chart the Island Perimeter", "Seafaring Captain", 90,
                "A proper navigator knows every cove and hill! Trek {COUNT} blocks around {ISLAND} and bring back fresh scouting notes!",
                "Keep marchin', matey! Log {COUNT} blocks exploring {ISLAND} and report back to me!",
                "By the seven seas, that's fine cartography! Take these torches to light yer next voyage!",
                40, ItemId::Torch, 3);

            AddTalkQuest(pool, 20, "story_brownbeard_hail", "Harbor Dispatch", "Seafaring Captain", tCrew,
                "Ahoy! Run a harbor dispatch over to {TARGET} and let them know the tide is calm and the ship is ready whenever needed!",
                "Pass me ship's status along to {TARGET}, matey!",
                "Tell Captain Brownbeard we appreciate him keeping the ship ready in the cove!",
                "Aye, a good crew makes a good island! Much obliged, {BUILDER}!",
                25, ItemId::Wood, 6);
            break;
        }

        case 6: { // PERRY
            auto tMent = PickSocialTarget(profile, residents, { 2, 4, 59 }, false, true, rng);
            AddItemQuest(pool, 25, "story_perry_barn", "Barn Repair Supplies", "Young Furrowfield Farmer",
                { ItemId::Wood, ItemId::TimberedWall }, "Wood or Timbered Walls", 6,
                "Hey, {BUILDER}! I want to prove I can build up the barn just as strong as anyone. Could you bring me {COUNT} pieces of Wood or Timbered Walls?",
                "Do you have {COUNT} pieces of Wood or Timbered Walls yet? I've got my sleeves rolled up and I'm ready!",
                "Awesome! Watch me put these to good use! Take these seeds for helping me out!",
                30, ItemId::CabbageSeeds, 4);

            AddItemQuest(pool, 24, "story_perry_soil", "Hauling Mud Off the Path", "Young Furrowfield Farmer",
                { ItemId::SpoiledSoil }, "Spoiled Soil", 12,
                "Folks keep getting their boots stuck in the muck! If you clear out {COUNT} blocks of Spoiled Soil and drop them off with me, I'll haul them out back!",
                "Still shoveling {COUNT} blocks of Spoiled Soil? Watch your boots out there!",
                "Whoa, that's a whole wheelbarrow load! You're a lifesaver, {BUILDER}!",
                30, ItemId::Oil, 3);

            AddHeartsQuest(pool, 22, "story_perry_morale", "Lift Everyone's Spirits", "Young Furrowfield Farmer", 20,
                "Folks around {ISLAND} could really use a morale boost! Do you think you can earn {COUNT} Gratitude Hearts by helping around town?",
                "Keep helping folks around {ISLAND} until you've earned {COUNT} fresh Gratitude Hearts!",
                "Man, look at all those smiles! You really turned this whole place around, {BUILDER}!",
                35, ItemId::MedicinalHerb, 3);

            AddTalkQuest(pool, 22, "story_perry_checkin", "Check In with the Veterans", "Young Furrowfield Farmer", tMent,
                "Hey, {BUILDER}, could you ask {TARGET} if they need an extra pair of hands on the next harvest?",
                "Let {TARGET} know I'm ready to pitch in whenever they need help!",
                "Tell Perry I'm proud of his hustle! Have him keep an eye on the eastern rows.",
                "Sweet, I'm on it! Thanks for putting in a good word for me, {BUILDER}!",
                25, ItemId::Wood, 5);
            break;
        }

        case 14: { // LULU
            auto tSubj = PickSocialTarget(profile, residents, { 1, 4, 2 }, false, true, rng);
            AddItemQuest(pool, 26, "story_lulu_feast", "Royal Pantry Provisions", "Self-Proclaimed Ruler",
                { ItemId::Bread, ItemId::Cabbage, ItemId::Milk, ItemId::GrilledMushroom }, "Bread, Cabbage, Milk, or Grilled Mushrooms", 2,
                "Ahem! As supreme ruler of this island, I require gourmet refreshments! Fetch me {COUNT} tasty treats (Bread, Cabbage, Milk, or Grilled Mushrooms) at once, {BUILDER}!",
                "A queen does not wait forever for {COUNT} treats, you know! ...Pretty please?",
                "Mmm, acceptable! In fact, downright delicious! Accept this royal gift with my gratitude!",
                35, ItemId::WhiteFlowerSeeds, 3);

            AddItemQuest(pool, 24, "story_lulu_palace", "Flooring for the Grand Palace", "Self-Proclaimed Ruler",
                { ItemId::WoodFloorboards, ItemId::TimberedWall, ItemId::Wood }, "Floorboards, Timbered Walls, or Wood", 6,
                "If I'm going to reign in style, I can't have splinters! Bring me {COUNT} building materials (Floorboards, Timbered Walls, or Wood) for future palace renovations!",
                "Still collecting {COUNT} materials for my grand palace? Hop to it, {BUILDER}!",
                "Magnificent craftsmanship! I hereby grant you the title of Royal Master Builder! Enjoy this pie!",
                35, ItemId::FruitPie, 2);

            AddPatrolQuest(pool, 22, "story_lulu_inspect", "Grand Kingdom Inspection", "Self-Proclaimed Ruler", 70,
                "I need a full report on my domain! Walk {COUNT} blocks inspecting {ISLAND} and make sure everything lives up to my high standards!",
                "Finish walking {COUNT} blocks around my glorious kingdom, then report back to me!",
                "Splendid report! Everything is thriving under my... err, our brilliant leadership!",
                30, ItemId::Bread, 2);

            AddTalkQuest(pool, 24, "story_lulu_decree", "Deliver a Royal Decree", "Self-Proclaimed Ruler", tSubj,
                "Go deliver an urgent royal summons to {TARGET}! Tell them I expect peak enthusiasm today!",
                "Have you delivered my royal decree to {TARGET} yet?",
                "A royal decree from Lulu? Haha, tell her I salute her majesty and I'll keep up the hard work!",
                "Hmph! Good, at least {TARGET} shows proper respect! Well done, loyal Builder!",
                25, ItemId::Milk, 2);
            break;
        }

        case 24: { // SAFFRON
            auto tDiner = PickSocialTarget(profile, residents, { 26, 4, 2, 1 }, false, true, rng);
            AddItemQuest(pool, 26, "story_saffron_fuel", "Hearth Fuel and Cooking Oil", "Passionate Baker and Cook",
                { ItemId::Oil, ItemId::DryGrass }, "Oil or Dry Grass", 4,
                "Hey, {BUILDER}! My cooking fire is running low and I have a dozen hungry folks to feed. Could you bring me {COUNT} portions of Oil or Dry Grass?",
                "Still gathering {COUNT} portions of Oil or Dry Grass for the kitchen fire? Bring them by whenever you can!",
                "Ooh, perfect! Now that is a roaring cookfire! Here, grab some warm loaves fresh off the rack!",
                35, ItemId::Bread, 3);

            AddItemQuest(pool, 25, "story_saffron_ingredients", "Fresh Kitchen Ingredients", "Passionate Baker and Cook",
                { ItemId::Cabbage, ItemId::Mushroom, ItemId::Wheat, ItemId::Tomato }, "Cabbage, Mushrooms, Wheat, or Tomatoes", 3,
                "I'm whipping up a brand-new village special! Can you bring me {COUNT} fresh ingredients (Cabbage, Mushrooms, Wheat, or Tomatoes) to toss into the pot?",
                "I still need {COUNT} fresh ingredients to finish today's special recipe!",
                "Mmm, smell that aroma! You have a real eye for prime ingredients, {BUILDER}! Try this salad!",
                35, ItemId::HeartySalad, 2);

            AddTalkQuest(pool, 22, "story_saffron_menu", "Dinner Menu Poll", "Passionate Baker and Cook", tDiner,
                "I can't decide what to cook for supper! Go ask {TARGET} what they're craving tonight and let me know!",
                "Check in with {TARGET} and ask what they would love for supper!",
                "Tell Saffron that anything hot off her bonfire tastes like heaven, especially grilled mushrooms or fresh bread!",
                "Haha, that settles it! I'm firing up the stove right now! Here is a snack for the messenger!",
                25, ItemId::GrilledMushroom, 2);
            break;
        }

        case 26: { // LILLIAN
            auto tNeighbor = PickSocialTarget(profile, residents, { 24, 4, 2, 34 }, false, true, rng);
            AddItemQuest(pool, 25, "story_lillian_bedding", "Soft Bedding and Cord", "Caring Furrowfield Villager",
                { ItemId::DryGrass, ItemId::Cord }, "Dry Grass or Cord", 6,
                "Hello, {BUILDER}. Everyone works so hard all day, and I'd love to mend our straw mats. Could you bring me {COUNT} bundles of Dry Grass or Cord?",
                "Whenever you have {COUNT} bundles of Dry Grass or Cord to spare, I'll weave them into cozy bedding.",
                "Oh, thank you kindly, {BUILDER}! Everyone will sleep twice as soundly tonight!",
                30, ItemId::MedicinalHerb, 2);

            AddItemQuest(pool, 24, "story_lillian_herbs", "Soothing Herbal Remedy", "Caring Furrowfield Villager",
                { ItemId::MedicinalLeaf, ItemId::MedicinalHerb }, "Medicinal Leaves or Herbs", 2,
                "A couple of neighbors scraped their knuckles clearing rocks. Could you spare {COUNT} Medicinal Leaves or Herbs for my first-aid basket?",
                "Are you still looking for {COUNT} Medicinal Leaves or Herbs? Every leaf helps keep the village healthy.",
                "Bless you, {BUILDER}! I'll make sure everyone is patched up right away. Have some fresh milk!",
                35, ItemId::Milk, 2);

            AddTalkQuest(pool, 24, "story_lillian_wellbeing", "Check on a Neighbor", "Caring Furrowfield Villager", tNeighbor,
                "I get a little worried when everyone gets so busy. Would you mind checking in on {TARGET} to see how they're holding up?",
                "Have you checked on {TARGET} yet? Just make sure they're taking a breather!",
                "Oh, Lillian is such a sweetheart! Tell her I'm feeling great and I promise to rest before dark.",
                "What a relief! Thank you for looking out for everyone, {BUILDER}.",
                25, ItemId::Bread, 2);
            break;
        }

        case 34: { // PASTOR AL (Beloved Furrowfield Magus Monster!)
            auto tYouth = PickSocialTarget(profile, residents, { 4, 6, 57, 24 }, false, false, rng);
            AddItemQuest(pool, 25, "story_pastoral_herbs", "Humble Magus Remedies", "Gentle Magus Mentor",
                { ItemId::MedicinalLeaf, ItemId::DryGrass }, "Medicinal Leaves or Dry Grass", 5,
                "Ah, {BUILDER}... even an old Magus appreciates a soothing herbal poultice after tending crops. Might you bring me {COUNT} Medicinal Leaves or bundles of Dry Grass?",
                "No hurry at all, my friend. Bring {COUNT} Medicinal Leaves or bundles of Dry Grass whenever your travels allow.",
                "Hoho, what gentle kindness. Take these prepared herbs; you will surely need them on your grand journey.",
                35, ItemId::MedicinalHerb, 3);

            AddTalkQuest(pool, 24, "story_pastoral_blessing", "A Gentle Magus Blessing", "Gentle Magus Mentor", tYouth,
                "Would you carry an old Magus's blessing over to {TARGET}? Remind them that steady hands and kind hearts rebuild the world.",
                "Please share my quiet blessing with {TARGET} when you next cross paths.",
                "Pastor Al said that? Thank you, Builder. Hearing his encouragement always steadies my heart.",
                "Kind words travel farther than any spell. Thank you, {BUILDER}.",
                30, ItemId::CabbageSeeds, 3);

            AddClimbQuest(pool, 22, "story_pastoral_vantage", "View from Above the Valley", "Gentle Magus Mentor", 8,
                "My old robes aren't made for climbing ridges anymore. Ascend {COUNT} blocks above town and tell me if fresh green life is blooming across {ISLAND}.",
                "Climb {COUNT} blocks higher than here to take in the view, then come share what you saw.",
                "Ah... hearing how bright the valley looks from above fills this old Magus's heart with peace.",
                35, ItemId::PumpkinSoup, 2);
            break;
        }

        case 57: { // BRITNEY (Authentic DQB2 localization voice!)
            auto tSpar = PickSocialTarget(profile, residents, { 1, 59, 6 }, false, true, rng);
            AddItemQuest(pool, 25, "story_britney_fortify", "Fortifying the Perimeter", "Bold Village Defender",
                { ItemId::Stone, ItemId::Wood }, "Stone or Wood", 5,
                "Hey, {BUILDER}! If those monsters start getting cray cray around here again, I want solid walls ready. Can you bring me {COUNT} pieces of Stone or Wood, fam?",
                "Still grabbing {COUNT} pieces of Stone or Wood? No rush -- drop them by whenever you're ready!",
                "Nailed it! That is legit solid stuff, {BUILDER}. Monsters are totally getting owned if they try messing with {ISLAND}!",
                35, ItemId::Torch, 3);

            AddPatrolQuest(pool, 25, "story_britney_sweep", "Perimeter Security Sweep", "Bold Village Defender", 85,
                "Like, seriously, you can't guard a whole island from just one spot. Do a {COUNT}-block patrol around {ISLAND} and let me know if any monsters are lurking, {BUILDER}!",
                "Finish your {COUNT}-block sweep around {ISLAND}, then come tell me if the coast is clear!",
                "All clear? Too easy! Thanks, like, seriously, {BUILDER} -- keep these herbs handy just in case!",
                35, ItemId::MedicinalHerb, 2);

            AddTalkQuest(pool, 22, "story_britney_spar", "Friendly Sparring Challenge", "Bold Village Defender", tSpar,
                "Hey, bruh! Go tell {TARGET} I'm challenging them to a friendly sparring match after chores -- I'm, like, getting rusty out here!",
                "Did you pass my sparring challenge over to {TARGET} yet, fam?",
                "Britney wants to spar?! Haha, tell her I'm in, and she'd better bring her A-game!",
                "Haw haw haw! I knew {TARGET} wouldn't back down! This is gonna be legit fun -- thanks, {BUILDER}!",
                25, ItemId::GrilledMushroom, 2);
            break;
        }

        case 59: { // CLAYTON
            AddItemQuest(pool, 25, "story_clayton_materials", "Workshop Stone and Timber", "Resourceful Tinkerer",
                { ItemId::Stone, ItemId::Wood }, "Stone or Wood", 6,
                "Er, well... hey, {BUILDER}! I've been sketchin' upgrades for our workshops. S'pose you could drop off {COUNT} pieces o' Stone or Wood so I can test a few joints?",
                "Got {COUNT} pieces o' Stone or Wood handy for the workshop? Drop 'em off whenever you can!",
                "Blimey, clean cut and solid grain! Here, take these finished wall panels for yer next build!",
                30, ItemId::TimberedWall, 5);

            AddItemQuest(pool, 24, "story_clayton_oil", "Bench Oil and Cord", "Resourceful Tinkerer",
                { ItemId::Oil, ItemId::Cord }, "Oil or Cord", 4,
                "A creaky workbench slows the whole village down! Reckon you could bring me {COUNT} supplies o' Oil or Cord so I can tune up the tools?",
                "Still gatherin' {COUNT} supplies o' Oil or Cord for tool upkeep?",
                "Smooth as butter now! Take these floorboards -- s'pose I made 'em while waitin'!",
                30, ItemId::WoodFloorboards, 5);

            AddPatrolQuest(pool, 22, "story_clayton_survey", "Building Site Survey", "Resourceful Tinkerer", 65,
                "Er, I need a quick terrain survey afore we expand town! Walk {COUNT} blocks around {ISLAND} and check out the lay o' the land!",
                "Walk {COUNT} blocks surveyin' {ISLAND} and report back when you've got a feel for the ground!",
                "Crackin' survey notes! Here, take these wooden steps for yer next terrace!",
                30, ItemId::WoodenSteps, 4);
            break;
        }

        case 7: { // WRIGLEY (Earthy, Soil-Punning Giant Worm!)
            AddItemQuest(pool, 26, "story_wrigley_soil", "Tasty Soil Delivery", "Friendly Earthworm",
                { ItemId::SpoiledSoil, ItemId::Earth, ItemId::DryGrass }, "Soil or Dry Grass", 8,
                "Wriggle-wriggle! Hey, {BUILDER}! Could you bring ol' Wrigley {COUNT} scoops of Soil or Dry Grass so I can work me down-to-earth magic?!",
                "Still diggin' up {COUNT} scoops of Soil or Dry Grass? Take it nice an' steady!",
                "Mmm, splendidly muddy!! Watch these flowers pop right out o' the earth -- wriggle-hee!",
                35, ItemId::PinkFlowerSeeds, 4);
            break;
        }

        case 106: { // MAGROG (Tsundere Blacksmith!)
            AddItemQuest(pool, 26, "story_magrog_ore", "Definitely-Not-Excited Forge Ore", "Tsundere Blacksmith",
                { ItemId::Copper, ItemId::Iron, ItemId::Coal, ItemId::Stone }, "Ore, Coal, or Stone", 4,
                "Hmph! Don't go gettin' the wrong idea, {BUILDER} -- it's NOT like I need yer help or anything! Just drop off {COUNT} chunks o' Ore, Coal, or Stone by me anvil!",
                "Still haven't brought {COUNT} chunks o' Ore, Coal, or Stone? Not like I was waitin' or nothin'!",
                "Tch! Alright, fine, that's proper metalwork fuel... NOT that I'm grateful! Here, take these ingots!",
                35, ItemId::IronIngot, 2);
            break;
        }

        case 107: { // SERGE (Refined Dramatic Aesthete!)
            AddItemQuest(pool, 26, "story_serge_elegance", "A Touch of Dazzling Elegance", "Refined Aesthete",
                { ItemId::PinkFlower, ItemId::WhiteFlower, ItemId::Candle, ItemId::WoodFloorboards }, "Flowers, Candles, or Floorboards", 4,
                "Oh, darling {BUILDER}! This dreadful dust is a tragedy of the highest order! Bring me {COUNT} exquisite accents (Flowers, Candles, or Floorboards) so {ISLAND} gleams!",
                "Still seeking {COUNT} exquisite accents, darling? Beauty cannot be rushed, honey!",
                "Simply DIVINE, {BUILDER}! My heart is positively fluttering! Accept this sweet pie with my adoration!",
                35, ItemId::FruitPie, 2);
            break;
        }

        case 110: { // DOUGIE
            AddItemQuest(pool, 26, "story_dougie_stone", "Hearty Mining Haul", "Emotional Miner",
                { ItemId::Stone, ItemId::Copper, ItemId::Coal }, "Stone, Copper, or Coal", 6,
                "Oh yeah! Feel the burn, {BUILDER}! Bring me {COUNT} chunks o' Stone, Copper, or Coal so we can show the whole island what teamwork looks like, mate!",
                "Still digging up {COUNT} chunks o' Stone, Copper, or Coal? Take your time, mate -- I'm already tearing up with pride!",
                "Right in the feels, mate! Look at this gorgeous haul -- take these torches, {BUILDER}!",
                35, ItemId::Torch, 4);
            break;
        }

        case 111: { // BABS
            AddHeartsQuest(pool, 26, "story_babs_morale", "Keep Everyone's Spirits Up", "Glamorous Barmaid", 20,
                "Hey there, {BUILDER}! Let's get the whole town buzzing with energy! Earn {COUNT} fresh Gratitude Hearts around {ISLAND} to keep everyone smiling!",
                "Keep spreading smiles until you rack up {COUNT} Gratitude Hearts!",
                "Oh, you really brightened up the whole town, {BUILDER}! Have a sweet treat on the house!",
                35, ItemId::FruitPie, 2);
            break;
        }

        case 116: { // DIGBY
            AddItemQuest(pool, 26, "story_digby_graft", "Proper Graft Timber & Stone", "Mining Boss",
                { ItemId::Stone, ItemId::Wood, ItemId::Torch }, "Stone, Wood, or Torches", 6,
                "Blimey, mate! Wot we need's {COUNT} supplies o' Stone, Wood, or Torches to keep the tunnels shored up proper. Do us a favour, yeah?",
                "Got them {COUNT} supplies o' Stone, Wood, or Torches yet, mate?",
                "Proper graft, {BUILDER}! You swing a hammer near as hard as me lads swing their picks! Take these ingots!",
                35, ItemId::CopperIngot, 2);
            break;
        }

        case 217: { // ORDELIA (Royal-Plural Subterranean Dreamer!)
            AddItemQuest(pool, 26, "story_ordelia_shrooms", "Fond Marshroom Memories", "Eccentric Dreamer",
                { ItemId::Mushroom, ItemId::GrilledMushroom, ItemId::WhiteFlower }, "Mushrooms or White Flowers", 3,
                "Oh! We are ever so pleased to ask a favor, {BUILDER}! Could you bring us {COUNT} Mushrooms or White Flowers? They remind us so fondly of our cozy marshroom days!",
                "We shall wait ever so patiently for {COUNT} Mushrooms or White Flowers, {BUILDER}.",
                "Oh, marvelous!! We are positively beaming with delight! Please accept these treats from us!",
                35, ItemId::GrilledMushroom, 3);
            break;
        }

        case 256:
        case 561: { // KING OF MOONBROOKE
            AddHeartsQuest(pool, 26, "story_king_morale", "Rally the Noble Realm", "King of Moonbrooke", 25,
                "Hark, good Builder! A kingdom's true fortress is the courage of its citizens. Earn {COUNT} fresh Gratitude Hearts across {ISLAND} to uplift every hearth!",
                "Continue thy noble works until {COUNT} fresh Gratitude Hearts grace our realm, good Builder.",
                "Verily, thou hast lifted every spirit beneath our banner! Accept this royal gratitude, {BUILDER}!",
                45, ItemId::FruitPie, 3);
            break;
        }

        case 269: { // ANESSA (Crisp Military Commander!)
            AddPatrolQuest(pool, 26, "story_anessa_recon", "Tactical Perimeter Recon", "Moonbrooke Commander", 95,
                "At attention, {BUILDER}. Conduct a disciplined {COUNT}-block tactical reconnaissance sweep around {ISLAND} and report perimeter readiness.",
                "Complete your {COUNT}-block tactical sweep around {ISLAND} and report back promptly.",
                "Commendable field discipline, Builder. Perimeter secured -- take these medical supplies for your pack.",
                40, ItemId::SuperiorMedicine, 2);
            break;
        }

        default:
            break;
    }
}

// ============================================================================
// LAYER 2: BUILDER'S CHILDREN & VILLAGE CHILDREN QUESTS
// ============================================================================
void AppendChildQuests(
    const NpcQuestProfile& profile,
    const std::vector<DQB2Mem::NpcSnapshot>& residents,
    std::vector<CandidateQuest>& pool,
    std::mt19937& rng) {

    const char* persName = LifeSimDialogue::GetPersonalityName(profile.life.personality);

    if (profile.life.isBuildersChild) {
        std::string tag = std::string("Your Child (") + persName + ")";
        auto tParent = PickSocialTarget(profile, residents, {}, true, false, rng);

        AddItemQuest(pool, 30, "child_builder_practice", "Build Practice with {YOU_PAR}", tag.c_str(),
            { ItemId::Wood, ItemId::TimberedWall, ItemId::WoodFloorboards }, "Wood or Timber Blocks", 5,
            "Hey, {YOU_PAR}! Can you bring me {COUNT} pieces of Wood or Timber Blocks so I can practice building a mini house just like you?",
            "Did you bring {COUNT} pieces of Wood or Timber Blocks yet, {YOU_PAR}? I already drew the blueprint!",
            "Whoa! Thank you, {YOU_PAR}! Watch me build the coolest fort on {ISLAND}! Here, I made these for you!",
            30, ItemId::TimberedWall, 4);

        AddItemQuest(pool, 26, "child_builder_fort", "Secret Fort Supplies", tag.c_str(),
            { ItemId::DryGrass, ItemId::Cord, ItemId::SpoiledSoil }, "Dry Grass, Cord, or Soil", 6,
            "Psst, {YOU_PAR}! Don't tell {OTHER_PARENT}, but I'm making a super-secret clubhouse! Can you bring me {COUNT} bundles of Dry Grass, Cord, or Soil?",
            "Shhh! Are you still collecting {COUNT} supplies for our secret clubhouse?",
            "Hehe, best parent ever! You get the VIP clubhouse pass and these snacks!",
            30, ItemId::Milk, 2);

        AddTalkQuest(pool, 28, "child_builder_msg_parent", "Tell {OTHER_PARENT} I Love {OTHER_HIM_CAP}", tag.c_str(), tParent,
            "Hey, {YOU_PAR}! Go tell {OTHER_PARENT} that I made {OTHER_HIM} a gold star out of leaves and that I love {OTHER_HIM} so much!",
            "Go deliver my message to {OTHER_PARENT} and tell me if {OTHER_HE} smiled!",
            "Aww, our little {NPC} said that? Tell them I'm so proud of them and I'll give them a big hug right after chores!",
            "Yay! {OTHER_PARENT} smiled? This really is the best family on {ISLAND}! Here, have this treat, {YOU_PAR}!",
            30, ItemId::Bread, 2);

        AddPatrolQuest(pool, 24, "child_builder_race", "Race You Around Town", tag.c_str(), 55,
            "I bet you can't run {COUNT} blocks around town faster than me, {YOU_PAR}! Ready... set... go!",
            "Keep running, {YOU_PAR}! Finish your {COUNT}-block lap around town!",
            "Phew! Okay, okay, you're still faster than me, {YOU_PAR}... for now! Here is your champion prize!",
            30, ItemId::MedicinalHerb, 2);
    }

    // Special heartwarming requests for Half-Magus & Monster-Touched children (e.g. Pastor Al's kids!)
    if (profile.life.hasMonsterParent || !profile.life.monsterHeritage.empty()) {
        std::string mTag = profile.life.monsterHeritage.empty()
            ? std::string("Monster-Touched Child (") + persName + ")"
            : (profile.life.monsterHeritage + " Child (" + persName + ")");
        auto tNeighbor = PickSocialTarget(profile, residents, {}, false, false, rng);

        AddItemQuest(pool, 24, "child_magus_garden", "Gentle Magic Garden", mTag.c_str(),
            { ItemId::DryGrass, ItemId::MedicinalLeaf, ItemId::CabbageSeeds }, "Dry Grass, Medicinal Leaves, or Cabbage Seeds", 4,
            "Hey, {YOU_PAR}! I learned that the best kind of magic is helping tiny sprouts grow! Could you bring me {COUNT} supplies of Dry Grass, Medicinal Leaves, or Cabbage Seeds?",
            "Still looking for {COUNT} garden supplies for my little patch? Take your time, {YOU_PAR}!",
            "Ooh, thank you so much! Watch how brightly these will bloom! Here, take these fresh seeds!",
            30, ItemId::CabbageSeeds, 4);

        AddTalkQuest(pool, 20, "child_magus_kindness", "Share a Kind Blessing", mTag.c_str(), tNeighbor,
            "I want to show everyone that kind magic makes {ISLAND} brighter! Could you tell {TARGET} that I'm wishing them a wonderful harvest today?",
            "Have you passed my happy harvest wish along to {TARGET} yet?",
            "Aww, {NPC} is the sweetest kid in the valley! Tell them their kind words made my whole day!",
            "Yay! Seeing folks smile really is the strongest magic of all, {YOU_PAR}!",
            25, ItemId::MedicinalHerb, 2);
    }

    std::string pTag = std::string("Village Child (") + persName + ")";
    auto tOther = PickSocialTarget(profile, residents, {}, true, false, rng);

    switch (profile.life.personality) {
        case LifeSimDialogue::Personality::Brave:
        case LifeSimDialogue::Personality::Energetic:
            AddPatrolQuest(pool, 20, "child_pers_sprint", "Village Adventure Lap", pTag.c_str(), 60,
                "Come on, {YOU_PAR}! Let's go on a mega-patrol! Sprint {COUNT} blocks around {ISLAND} and check out the whole village!",
                "Keep zooming! Run {COUNT} blocks around town and report back to me!",
                "Woohoo! Now that is what I call hero speed! Here, take these!",
                25, ItemId::MedicinalHerb, 2);
            AddItemQuest(pool, 18, "child_pers_stones", "Slime-Bonking Pebbles", pTag.c_str(),
                { ItemId::Stone }, "Stone", 3,
                "I need {COUNT} chunks of Stone to build my monster-guarding lookout! Can you find some for me, {YOU_PAR}?",
                "Do you have {COUNT} chunks of Stone for my lookout fort yet?",
                "Awesome! Monsters don't stand a chance now! Thanks, {YOU_PAR}!",
                25, ItemId::Torch, 2);
            break;

        case LifeSimDialogue::Personality::Adventurous:
            AddClimbQuest(pool, 22, "child_pers_expedition", "Grand Horizon Expedition", pTag.c_str(), 7,
                "Hey, {YOU_PAR}! Let's map out the whole valley! Climb {COUNT} blocks up high and see what's hiding past the hills!",
                "Climb {COUNT} blocks higher than here to scout the horizon, then tell me everything you saw!",
                "Whoa, really?! I'm adding that straight to my explorer map! Here is your expedition reward!",
                30, ItemId::Torch, 3);
            AddPatrolQuest(pool, 18, "child_pers_trail", "Trailblazer Trek", pTag.c_str(), 65,
                "Let's blaze a brand-new trail! Walk {COUNT} blocks exploring {ISLAND} and report back to base camp!",
                "Keep trekking for {COUNT} blocks around {ISLAND}!",
                "Now that's a proper expedition! Thanks for exploring with me, {YOU_PAR}!",
                25, ItemId::Bread, 2);
            break;

        case LifeSimDialogue::Personality::Curious:
        case LifeSimDialogue::Personality::Bookish:
            AddItemQuest(pool, 20, "child_pers_science", "Island Science Specimens", pTag.c_str(),
                { ItemId::SpoiledSoil, ItemId::DryGrass, ItemId::Earth }, "Soil or Dry Grass", 6,
                "Ooh, {YOU_PAR}! I'm doing an official scientific study of {ISLAND}'s soil! Can you bring me {COUNT} samples of Soil or Dry Grass?",
                "Are you still gathering {COUNT} samples of Soil or Dry Grass for my science notebook?",
                "Fascinating! According to my calculations, you're one hundred percent the best!",
                25, ItemId::CabbageSeeds, 3);
            break;

        case LifeSimDialogue::Personality::Caring:
            AddItemQuest(pool, 22, "child_pers_snacks", "Cozy Neighbor Snack Basket", pTag.c_str(),
                { ItemId::Bread, ItemId::Cabbage, ItemId::Milk, ItemId::MedicinalHerb }, "Bread, Cabbage, Milk, or Herbs", 2,
                "Everyone in town has been working so hard today! Could you bring me {COUNT} snacks or herbs (Bread, Cabbage, Milk, or Herbs) so I can share a care basket?",
                "Do you have {COUNT} treats or herbs ready for my neighbor care basket yet?",
                "Oh, thank you so much, {YOU_PAR}! Everyone is going to feel so cozy and looked after!",
                30, ItemId::HeartySalad, 2);
            break;

        case LifeSimDialogue::Personality::Diligent:
            AddItemQuest(pool, 22, "child_pers_chores", "Super-Tidy Chore Supplies", pTag.c_str(),
                { ItemId::Wood, ItemId::DryGrass, ItemId::Cord }, "Wood, Dry Grass, or Cord", 5,
                "I made a neat checklist of village chores to finish before dusk! Could you bring me {COUNT} supplies of Wood, Dry Grass, or Cord so I can stay ahead?",
                "Are you still gathering {COUNT} supplies of Wood, Dry Grass, or Cord for my chore list?",
                "Checked right off the list! Steady hands get everything done! Here, take these floorboards!",
                30, ItemId::WoodFloorboards, 4);
            break;

        case LifeSimDialogue::Personality::Proud:
        case LifeSimDialogue::Personality::Stoic:
            AddItemQuest(pool, 20, "child_pers_sturdy", "Rock-Solid Foundation", pTag.c_str(),
                { ItemId::Stone, ItemId::Wood }, "Stone or Wood", 5,
                "If you're going to build something, you ought to build it strong! Bring me {COUNT} solid pieces of Stone or Wood, {YOU_PAR}.",
                "Still rounding up {COUNT} sturdy pieces of Stone or Wood? No rush, quality matters.",
                "Solid work, {YOU_PAR}. You can always count on sturdy timber and stone!",
                30, ItemId::TimberedWall, 4);
            break;

        case LifeSimDialogue::Personality::Dreamy:
        case LifeSimDialogue::Personality::Shy:
        case LifeSimDialogue::Personality::Gentle:
            AddClimbQuest(pool, 20, "child_pers_clouds", "Cloud-Watching Spot", pTag.c_str(), 6,
                "Um, {YOU_PAR}... if you climb {COUNT} blocks up high, do the clouds over {ISLAND} look like giant slimes? Could you check for me?",
                "Try climbing {COUNT} blocks higher and looking up at the sky for me!",
                "Really? A fluffy castle cloud? Thank you for looking for me, {YOU_PAR}!",
                25, ItemId::WhiteFlowerSeeds, 3);
            AddItemQuest(pool, 18, "child_pers_flowers", "Pretty Grass and Flowers", pTag.c_str(),
                { ItemId::DryGrass, ItemId::WhiteFlower, ItemId::PinkFlower }, "Dry Grass or Flowers", 4,
                "I want to weave little crowns for everyone in town. Could you bring me {COUNT} sprigs of Dry Grass or Flowers?",
                "Have you found {COUNT} sprigs of Dry Grass or Flowers yet? Please take your time.",
                "Oh, thank you so much! Here, I saved this sweet treat just for you!",
                25, ItemId::Milk, 2);
            break;

        case LifeSimDialogue::Personality::Flamboyant:
            AddHeartsQuest(pool, 22, "child_pers_flam_smiles", "Parade of Dazzling Smiles", pTag.c_str(), 15,
                "Oh, darling {YOU_PAR}! Long faces are strictly forbidden on {ISLAND}! Go dazzle everyone and earn {COUNT} Gratitude Hearts to keep the whole town smiling!",
                "Keep spreading fabulous joy until you earn {COUNT} Gratitude Hearts, honey!",
                "Bravo, darling! Simply fabulous work -- take these flower seeds with a wink!",
                30, ItemId::PinkFlowerSeeds, 3);
            break;

        case LifeSimDialogue::Personality::Fancy:
        case LifeSimDialogue::Personality::Snobby:
            AddItemQuest(pool, 22, "child_pers_posh_decor", "Exquisite Estate Accents", pTag.c_str(),
                { ItemId::Candle, ItemId::WoodFloorboards, ItemId::PinkFlower, ItemId::WhiteFlower },
                "Candles, Floorboards, or Flowers", 3,
                "Ahem, {YOU_PAR}! One cannot abide a drab room. Kindly fetch {COUNT} refined accents (Candles, Floorboards, or Flowers) so my quarters look positively exquisite!",
                "Still gathering {COUNT} refined accents for my quarters, {YOU_PAR}? Proper taste takes effort, naturally.",
                "Hmph... why, these are actually quite splendid! Well done indeed, {YOU_PAR} -- accept this tart!",
                30, ItemId::FruitPie, 2);
            break;

        case LifeSimDialogue::Personality::Cranky:
            AddItemQuest(pool, 22, "child_pers_cranky_grub", "Definitely-Not-Hungry Snack Run", pTag.c_str(),
                { ItemId::Bread, ItemId::GrilledMushroom, ItemId::Milk }, "Bread, Grilled Mushrooms, or Milk", 2,
                "Tch! Hey, {YOU_PAR}, I'm not asking for a favor or anything, alright? Just bring me {COUNT} decent snacks (Bread, Grilled Mushrooms, or Milk) so I don't starve!",
                "Still haven't found {COUNT} snacks? Hmph, take your time -- not like I care!",
                "Hmph... alright, fine, this hits the spot. Quit grinning at me, {YOU_PAR}! Take these and scram!",
                30, ItemId::Wood, 6);
            break;

        case LifeSimDialogue::Personality::Silly:
        case LifeSimDialogue::Personality::Whimsical:
            AddItemQuest(pool, 22, "child_pers_silly_magic", "Fairy-Kingdom Treasure Hunt", pTag.c_str(),
                { ItemId::Acorn, ItemId::Mushroom, ItemId::DryGrass, ItemId::PinkFlower },
                "Acorns, Mushrooms, Dry Grass, or Flowers", 4,
                "Psst, {YOU_PAR}! Could you fetch me {COUNT} magical forest treasures (Acorns, Mushrooms, Dry Grass, or Flowers) so I can craft a proper fairy crown?",
                "Have you found {COUNT} forest treasures yet, {YOU_PAR}? It's going to be good fun-fun-fun!",
                "Hooray! Now I am officially Supreme Fairy Monarch of {ISLAND}! Here is your royal reward!",
                30, ItemId::WhiteFlowerSeeds, 3);
            break;

        case LifeSimDialogue::Personality::Hype:
            AddPatrolQuest(pool, 22, "child_pers_hype_lap", "Champion Victory Lap", pTag.c_str(), 70,
                "My hero, {YOU_PAR}! Let's fire up {ISLAND} with a {COUNT}-block champion victory lap around town! Show everyone what you've got!",
                "Keep charging, {YOU_PAR}! Finish that {COUNT}-block victory lap -- I believe in you!",
                "Magnificent! Absolutely unstoppable! Take this hero fuel, {YOU_PAR}!",
                30, ItemId::HeartySalad, 2);
            break;

        case LifeSimDialogue::Personality::Eccentric:
            AddItemQuest(pool, 22, "child_pers_ecc_specimens", "Magnificently Weird Specimens", pTag.c_str(),
                { ItemId::Acorn, ItemId::Mushroom, ItemId::Copper, ItemId::Stone },
                "Acorns, Mushrooms, Copper, or Stone", 4,
                "Oooooh! {YOU_PAR}, wait right there -- could you bring me {COUNT} magnificently peculiar specimens (Acorns, Mushrooms, Copper, or Stone) for my secret museum?",
                "Still hunting {COUNT} splendidly strange specimens for my collection, {YOU_PAR}?",
                "Oooooh! Monstrously lovely! Straight onto my prized shelf! Take these torches for your next hunt!",
                30, ItemId::Torch, 3);
            break;

        case LifeSimDialogue::Personality::Bubbly:
            AddTalkQuest(pool, 22, "child_pers_bubbly_vibes", "Spread the Compliments", pTag.c_str(), tOther,
                "Hey, {YOU_PAR}! Go tell {TARGET} their outfit looks legit awesome today so we can make them smile!",
                "Did you pass my compliment along to {TARGET} yet, {YOU_PAR}?",
                "Haha, {NPC} said my outfit looks awesome?! Tell them they're totally sweet!",
                "Awesome! I'm, like, so glad {TARGET} smiled! Here, take this pie, {YOU_PAR}!",
                25, ItemId::FruitPie, 2);
            break;

        case LifeSimDialogue::Personality::Bully:
            AddItemQuest(pool, 24, "child_pers_bully_tribute", "Hand Over the Lunch Snacks", pTag.c_str(),
                { ItemId::Bread, ItemId::FruitPie, ItemId::GrilledMushroom, ItemId::Milk },
                "Bread, Fruit Pie, Grilled Mushrooms, or Milk", 2,
                "Oi, {YOU_PAR}! Quit standing around looking clueless and go fetch me {COUNT} tasty snacks (Bread, Fruit Pie, Grilled Mushrooms, or Milk)! Chop-chop, slowpoke!",
                "Still haven't brought my {COUNT} snacks, {YOU_PAR}?! Wow, you really ARE slower than a slime!",
                "Hah! About time, dork! ...Alright, fine, take this wood I found and scram before I change my mind!",
                35, ItemId::Wood, 8);
            break;

        case LifeSimDialogue::Personality::Chaotic:
            AddItemQuest(pool, 24, "child_pers_chaotic_potion", "Totally Legal Science Experiment", pTag.c_str(),
                { ItemId::Mushroom, ItemId::Acorn, ItemId::Copper, ItemId::DryGrass },
                "Mushrooms, Acorns, Copper, or Dry Grass", 4,
                "Psst, {YOU_PAR}! Don't ask why, just bring me {COUNT} weird ingredients (Mushrooms, Acorns, Copper, or Dry Grass) so I can invent a brand-new color of explosion!",
                "Got my {COUNT} totally safe science ingredients yet, {YOU_PAR}?! The scarecrow is waiting!",
                "WOOHOO! Pure unhinged science! Stand back ten blocks -- oh, and take these torches for your trouble!",
                35, ItemId::Torch, 4);
            break;

        case LifeSimDialogue::Personality::Lazy:
            AddTalkQuest(pool, 24, "child_pers_lazy_errand", "Do My Walking For Me", pTag.c_str(), tOther,
                "*Yaaawn*... hey {YOU_PAR}, I was gonna say hi to {TARGET}, except that's like... twelve whole steps away. Go talk to {TARGET} for me?",
                "Did you walk over and talk to {TARGET} for me yet, {YOU_PAR}? My legs are exhausted just thinking about it...",
                "Wait, {NPC} sent you over here just so they wouldn't have to walk twelve steps?! Haha, classic!",
                "Awesome, you're a lifesaver, {YOU_PAR}. Now I don't have to get up until dinner -- take this snack!",
                30, ItemId::Bread, 2);
            break;

        case LifeSimDialogue::Personality::Rebel:
            AddPatrolQuest(pool, 24, "child_pers_rebel_dare", "No-Rules Dare Run", pTag.c_str(), 65,
                "Hey {YOU_PAR}! Bet you're too chicken to tear across {ISLAND} for {COUNT} blocks at full speed! Show the stuffy folks how it's done!",
                "Still haven't finished my {COUNT}-block dare run, {YOU_PAR}? Come on, quit dragging your boots!",
                "Hah! Alright, you've actually got guts, {YOU_PAR}! Respect -- take these goodies!",
                35, ItemId::HeartySalad, 2);
            break;

        case LifeSimDialogue::Personality::Witty:
        case LifeSimDialogue::Personality::Sassy:
        case LifeSimDialogue::Personality::Overdramatic:
        case LifeSimDialogue::Personality::Goofy:
        case LifeSimDialogue::Personality::Mischievous:
        case LifeSimDialogue::Personality::Cheeky:
        case LifeSimDialogue::Personality::Dramatic:
        default:
            AddTalkQuest(pool, 22, "child_pers_prank", "Top-Secret Silly Message", pTag.c_str(), tOther,
                "Hehe, psst, {YOU_PAR}! Go tell {TARGET} that a 'giant invisible chicken' was spotted near the kitchen, and see what they say!",
                "Go deliver my top-secret 'chicken alert' to {TARGET}!",
                "An invisible chicken? Wait... did {NPC} put you up to this? Tell that little rascal they're hilarious!",
                "Bahaha! I knew {TARGET} would laugh! You're the best co-conspirator ever, {YOU_PAR}!",
                25, ItemId::GrilledMushroom, 2);
            break;
    }
}

// ============================================================================
// LAYER 3: ELDER & WISE SAGE QUESTS
// ============================================================================
void AppendElderQuests(
    const NpcQuestProfile& profile,
    const std::vector<DQB2Mem::NpcSnapshot>& residents,
    std::vector<CandidateQuest>& pool,
    std::mt19937& rng) {

    auto tYoung = PickSocialTarget(profile, residents, {}, false, true, rng);

    AddItemQuest(pool, 24, "elder_tea", "Soothing Herbal Tea", "Village Elder Wisdom",
        { ItemId::MedicinalLeaf, ItemId::DryGrass }, "Medicinal Leaves or Dry Grass", 5,
        "Hoho, {BUILDER}... nothing warms old bones quite like a pot of herbal tea. Could you spare {COUNT} Medicinal Leaves or bundles of Dry Grass?",
        "Whenever you've gathered {COUNT} Medicinal Leaves or bundles of Dry Grass, bring them by for a cup of tea.",
        "Ah, what a wonderful aroma! Thank you, {BUILDER}. Please take this fine medicine for your adventures!",
        35, ItemId::SuperiorMedicine, 2);

    AddItemQuest(pool, 22, "elder_firewood", "Cozy Hearth Firewood", "Village Elder Comfort",
        { ItemId::Wood, ItemId::Oil }, "Wood or Oil", 5,
        "The evening breeze gets chilly for an elder! Would you kindly bring {COUNT} supplies of Wood or Oil to keep the hearth glowing?",
        "Still collecting {COUNT} supplies of Wood or Oil for the hearth fire? No rush at all.",
        "Warm as a summer afternoon! Here, have some homemade soup to keep your strength up!",
        35, ItemId::PumpkinSoup, 2);

    AddTalkQuest(pool, 22, "elder_story", "Pass Down Village Wisdom", "Village Elder Legacy", tYoung,
        "Would you share a little old-timer's wisdom with {TARGET}? Tell them that every brick laid with love lasts a hundred years.",
        "Please pass my old proverb along to {TARGET} whenever you see them.",
        "What a thoughtful message from {NPC}! Tell them I will carry that wisdom with me.",
        "Hoho, the next generation is in good hands! Thank you kindly, {BUILDER}.",
        30, ItemId::Bread, 2);

    AddTimeQuest(pool, 20, "elder_sunset", "Golden Sunset Greeting", "Village Elder Reflection", TimeWindow::Sunset,
        "I love watching the sky turn gold at sunset. Come say hello to me at dusk so we can admire {ISLAND} together!",
        "Come chat with me again when the sun starts setting over {ISLAND}!",
        "Ah, isn't this sunset over {ISLAND} simply breathtaking? Thank you for sharing a quiet moment with an old soul.",
        35, ItemId::MedicinalHerb, 3);
}

// ============================================================================
// LAYER 4: PROFESSION-CORRELATED QUESTS (All 12 DQB2 Job Groups!)
// ============================================================================
void AppendProfessionQuests(
    const NpcQuestProfile& profile,
    const std::vector<DQB2Mem::NpcSnapshot>& residents,
    std::vector<CandidateQuest>& pool,
    std::mt19937& rng) {

    auto g = LifeSimDialogue::ClassifyParentProfession(profile.npc.job, profile.npc.charType, profile.npc.DisplayName());
    const char* jobLabel = LifeSimDialogue::GetProfessionGroupLabel(g);
    std::string tag = std::string("Role: ") + jobLabel;
    bool isEarlyFurrowfield = (profile.currentIsland == 2);
    auto tPeer = PickSocialTarget(profile, residents, {}, false, true, rng);

    switch (g) {
        case LifeSimDialogue::ProfessionGroup::Farmer:
            AddItemQuest(pool, 18, "job_farmer_mulch", "Fresh Field Compost", tag.c_str(),
                { ItemId::DryGrass, ItemId::NightSoil }, "Dry Grass or Night Soil", 6,
                "The crops are hungry for rich soil! Can you bring me {COUNT} bundles of Dry Grass or Night Soil to boost our harvest?",
                "Bring {COUNT} bundles of Dry Grass or Night Soil over whenever your bag has room!",
                "That will make the sprouts shoot right up! Take these seeds with my thanks!",
                30, ItemId::CabbageSeeds, 4);
            AddItemQuest(pool, 16, "job_farmer_fence", "Farm Border Timber", tag.c_str(),
                { ItemId::Wood, ItemId::WoodenFence }, "Wood or Wooden Fences", 6,
                "I need to mark off another neat field row! Do you have {COUNT} pieces of Wood or Wooden Fences I can use, {BUILDER}?",
                "Are you still gathering {COUNT} pieces of Wood or Wooden Fences for the farm border?",
                "Tidy rows make for happy crops! Here is a reward for lending a hand!",
                30, ItemId::WoodFloorboards, 4);
            if (!isEarlyFurrowfield) {
                AddItemQuest(pool, 16, "job_farmer_crops", "Bountiful Crop Basket", tag.c_str(),
                    { ItemId::Cabbage, ItemId::Wheat, ItemId::Tomato, ItemId::Pumpkin }, "Fresh Crops", 4,
                    "We're putting together a festival harvest basket! Can you spare {COUNT} fresh crops (Cabbage, Wheat, Tomatoes, or Pumpkins)?",
                    "Bring {COUNT} fresh crops whenever you finish your next harvest!",
                    "What a gorgeous harvest! Please take these wheat seeds and my heartfelt thanks!",
                    35, ItemId::WheatSeeds, 4);
            }
            AddTimeQuest(pool, 14, "job_farmer_dawn", "Early Morning Field Check", tag.c_str(), TimeWindow::Morning,
                "The best farmers greet the sunrise! Swing by and talk to me in the morning while the dew is still fresh!",
                "Drop by and say hello to me in the morning at sunrise!",
                "Nothing beats fresh morning air on the farm! Thanks for waking up early with me, {BUILDER}!",
                30, ItemId::Cabbage, 2);
            break;

        case LifeSimDialogue::ProfessionGroup::Soldier:
            AddItemQuest(pool, 18, "job_soldier_torches", "Watchpost Lighting", tag.c_str(),
                { ItemId::Torch, ItemId::Oil, ItemId::Wood }, "Torches, Oil, or Wood", 4,
                "Monsters love creeping around in the dark! Bring me {COUNT} Torches or lighting supplies (Oil or Wood) so our watchposts stay blazing bright!",
                "Do you have {COUNT} Torches, Oil, or pieces of Wood for our guard posts yet, {BUILDER}?",
                "Sharp work! Not a single shadow is hiding near our walls tonight! Take these herbs!",
                35, ItemId::MedicinalHerb, 3);
            AddPatrolQuest(pool, 20, "job_soldier_patrol", "Town Defense Patrol", tag.c_str(), 90,
                "Stay vigilant, {BUILDER}! Walk a {COUNT}-block patrol around {ISLAND} to verify our perimeter is secure!",
                "Complete your {COUNT}-block patrol around {ISLAND} and report back to me!",
                "Perimeter clear! I salute you, {BUILDER}. Take these supplies!",
                35, ItemId::Torch, 3);
            AddClimbQuest(pool, 16, "job_soldier_watch", "Vantage Point Recon", tag.c_str(), 9,
                "High ground wins battles! Climb {COUNT} blocks higher than here to scout the approaches to town!",
                "Climb {COUNT} blocks higher than town and report back with your findings!",
                "Great recon! Knowing the terrain keeps everyone safe!",
                30, ItemId::Stone, 6);
            AddTalkQuest(pool, 14, "job_soldier_shift", "Guard Shift Check-In", tag.c_str(), tPeer,
                "Please check in with {TARGET} and confirm that all is quiet on their side of the village!",
                "Go check on {TARGET}'s side of town and report back to me!",
                "All quiet over here! Tell {NPC} they can count on us!",
                "Copy that! Good coordination keeps {ISLAND} safe!",
                25, ItemId::GrilledMushroom, 2);
            break;

        case LifeSimDialogue::ProfessionGroup::Merchant:
            AddHeartsQuest(pool, 20, "job_merchant_boom", "Village Trade Boom", tag.c_str(), 25,
                "Happy villagers mean booming trade! Earn {COUNT} fresh Gratitude Hearts around {ISLAND}, and I'll gladly share the profits!",
                "Keep building up town morale until you've earned {COUNT} fresh Gratitude Hearts!",
                "Business is booming! Here is your cut of the profits, {BUILDER}!",
                40, isEarlyFurrowfield ? ItemId::Bread : ItemId::GoldIngot, isEarlyFurrowfield ? 3 : 1);
            AddItemQuest(pool, 18, "job_merchant_stock", "Restocking the Shop", tag.c_str(),
                { ItemId::Wood, ItemId::Stone, ItemId::Cord }, "Wood, Stone, or Cord", 6,
                "Folks cleared out my shelves this morning! Bring me {COUNT} supplies of Wood, Stone, or Cord and I'll pay top gratitude!",
                "Are you still gathering {COUNT} supplies of Wood, Stone, or Cord to restock the counter?",
                "It's always a pleasure doing business with you, {BUILDER}! Take this bonus!",
                35, ItemId::Oil, 4);
            AddTalkQuest(pool, 16, "job_merchant_quote", "Deliver a Trade Quote", tag.c_str(), tPeer,
                "Could you let {TARGET} know that their special supply order is ready for pickup at my stall?",
                "Let {TARGET} know their order is waiting for them!",
                "Oh, awesome! Tell {NPC} I'll swing by their stall shortly!",
                "You're the fastest courier on {ISLAND}! Here is your delivery fee, {BUILDER}!",
                25, ItemId::Bread, 2);
            break;

        case LifeSimDialogue::ProfessionGroup::Miner:
            AddItemQuest(pool, 20, "job_miner_stone", "Tunnel Shoring Supplies", tag.c_str(),
                isEarlyFurrowfield ? std::vector<uint16_t>{ ItemId::Stone, ItemId::Wood } : std::vector<uint16_t>{ ItemId::Stone, ItemId::Coal, ItemId::Copper },
                isEarlyFurrowfield ? "Stone or Wood" : "Stone, Coal, or Copper", 6,
                isEarlyFurrowfield
                    ? "Ooooh yeah, {BUILDER}! We're shoring up a fresh tunnel and need {COUNT} pieces of Stone or Wood! Can you haul some over?"
                    : "Ooooh yeah, {BUILDER}! We're shoring up a fresh vein and need {COUNT} chunks of Stone, Coal, or Copper! Can you haul some over?",
                "Do you have {COUNT} supplies for the mining crew yet?",
                isEarlyFurrowfield
                    ? "Now that is heavy-duty material! Take these torches, {BUILDER}!"
                    : "Now that is heavy-duty material! Take these copper ingots, {BUILDER}!",
                35, isEarlyFurrowfield ? ItemId::Torch : ItemId::CopperIngot, 3);
            AddItemQuest(pool, 18, "job_miner_oil", "Mining Lamp Oil", tag.c_str(),
                { ItemId::Oil, ItemId::Torch }, "Oil or Torches", 3,
                "We can't swing a pickaxe in the pitch black! Bring me {COUNT} Torches or flasks of Oil for our cavern lamps!",
                "Are you still rounding up {COUNT} Torches or flasks of Oil for our lamps?",
                "It's bright as noon down in the shafts now! Thanks a ton, {BUILDER}!",
                35, ItemId::Stone, 6);
            AddPatrolQuest(pool, 16, "job_miner_prospect", "Prospecting Hike", tag.c_str(), 85,
                "Help me prospect for new rock formations! Walk {COUNT} blocks exploring {ISLAND} and report back!",
                "Walk {COUNT} blocks scouting rock outcroppings around {ISLAND}!",
                "Ooh, promising terrain! We'll strike gold in no time!",
                35, isEarlyFurrowfield ? ItemId::Stone : ItemId::IronIngot, isEarlyFurrowfield ? 8 : 2);
            break;

        case LifeSimDialogue::ProfessionGroup::Bartender:
            AddItemQuest(pool, 20, "job_bar_supplies", "Tavern Pantry Restock", tag.c_str(),
                { ItemId::Oil, ItemId::Mushroom, ItemId::Cabbage, ItemId::Milk }, "Oil, Mushrooms, Cabbage, or Milk", 4,
                "The evening rush is coming up and my pantry is looking bare! Could you bring me {COUNT} ingredients (Oil, Mushrooms, Cabbage, or Milk) for tonight's specials?",
                "Do you have {COUNT} ingredients for the tavern counter yet?",
                "You saved tonight's service, {BUILDER}! Have a refreshing drink on the house!",
                35, ItemId::VegJuice, 2);
            AddTalkQuest(pool, 18, "job_bar_invite", "Spread Word of Happy Hour", tag.c_str(), tPeer,
                "Hey, {BUILDER}, tell {TARGET} I'm serving fresh juice and warm snacks tonight, and everyone is invited!",
                "Invite {TARGET} over to the tavern for tonight's gathering!",
                "Ooh, count me in! Tell {NPC} to save me a stool by the counter!",
                "Nothing brings a town together like good company! Cheers, {BUILDER}!",
                25, ItemId::Milk, 2);
            AddTimeQuest(pool, 16, "job_bar_evening", "Evening Tavern Toast", tag.c_str(), TimeWindow::Sunset,
                "Stop by and chat with me around sunset when folks start winding down for the evening!",
                "Drop by for an evening chat around sunset!",
                "Cheers to another great day on {ISLAND}, {BUILDER}! Here is one on the house!",
                30, ItemId::Bread, 2);
            break;

        case LifeSimDialogue::ProfessionGroup::Entertainer:
            AddItemQuest(pool, 20, "job_ent_stage", "Stage Planks and Sparkle", tag.c_str(),
                { ItemId::WoodFloorboards, ItemId::Wood, ItemId::PinkFlower, ItemId::WhiteFlower }, "Floorboards, Wood, or Flowers", 5,
                "Tonight's performance needs a dazzling stage! Could you bring me {COUNT} stage supplies (Floorboards, Wood, or Flowers) to brighten the spotlight?",
                "Are you still gathering {COUNT} stage supplies for our big show?",
                "Bravo! Encore! Wait until you see the show tonight, {BUILDER}!",
                35, ItemId::PinkFlowerSeeds, 3);
            AddHeartsQuest(pool, 18, "job_ent_crowd", "Get the Crowd Cheering", tag.c_str(), 25,
                "An artist thrives on applause! Earn {COUNT} Gratitude Hearts around {ISLAND} to get everyone in a festive mood!",
                "Earn {COUNT} fresh Gratitude Hearts around town to hype up the crowd!",
                "What an electric audience! You're the true star of {ISLAND}, {BUILDER}!",
                35, ItemId::FruitPie, 2);
            AddTalkQuest(pool, 18, "job_ent_promo", "Invite Folks to the Show", tag.c_str(), tPeer,
                "Go let {TARGET} know I have a brand-new song ready for tonight's performance!",
                "Spread the word about tonight's show to {TARGET}!",
                "A brand-new song from {NPC}? I wouldn't miss it for the world!",
                "A sold-out crowd is on the way! Thank you, {BUILDER}!",
                25, ItemId::WhiteFlowerSeeds, 2);
            break;

        case LifeSimDialogue::ProfessionGroup::Cleric:
            AddItemQuest(pool, 20, "job_cleric_herbs", "Chapel Healing Basket", tag.c_str(),
                { ItemId::MedicinalLeaf, ItemId::MedicinalHerb, ItemId::WhiteFlower }, "Medicinal Leaves, Herbs, or White Flowers", 3,
                "May peace guide you, {BUILDER}. Could you bring {COUNT} Medicinal Leaves, Herbs, or White Flowers so we may tend to anyone in need?",
                "Bring {COUNT} Medicinal Leaves, Herbs, or White Flowers whenever your path leads you back.",
                "May your hammer be blessed with kindness, {BUILDER}. Please accept these remedies!",
                35, ItemId::MedicinalHerb, 3);
            AddTalkQuest(pool, 18, "job_cleric_comfort", "Carry a Peaceful Blessing", tag.c_str(), tPeer,
                "Would you share a quiet word of peace with {TARGET} on my behalf?",
                "Please remember to share our chapel's blessing with {TARGET}.",
                "Thank you, Builder. Tell {NPC} their kind words truly warmed my spirit.",
                "Peace grows whenever we share it. Thank you, {BUILDER}.",
                30, ItemId::PumpkinSoup, 2);
            AddTimeQuest(pool, 16, "job_cleric_dawn", "Morning Prayer Greeting", tag.c_str(), TimeWindow::Morning,
                "The dawn light on {ISLAND} is so serene. Come speak with me in the morning for a daily blessing!",
                "Come visit me at sunrise in the morning!",
                "What a radiant morning! May good fortune follow every block you place today!",
                30, ItemId::SuperiorMedicine, 1);
            break;

        case LifeSimDialogue::ProfessionGroup::Sailor:
            AddItemQuest(pool, 20, "job_sailor_rope", "Deck Cord and Timber", tag.c_str(),
                { ItemId::Cord, ItemId::Wood }, "Cord or Wood", 6,
                "Ahoy, {BUILDER}! Salt spray eats through rope and planks fast. Could you spare {COUNT} supplies of Cord or Wood?",
                "Are you still hauling {COUNT} supplies of Cord or Wood for the docks?",
                "Shipshape and Bristol fashion! Take these sea snacks, matey!",
                35, ItemId::GrilledScallop, 2);
            AddPatrolQuest(pool, 18, "job_sailor_coast", "Shoreline Watch", tag.c_str(), 95,
                "Take a brisk {COUNT}-block hike around {ISLAND} to check the breezes and watch for drifting crates!",
                "Log {COUNT} blocks exploring {ISLAND}, then report back to port!",
                "Fair winds and smooth sailing! Great scouting, {BUILDER}!",
                35, ItemId::Cord, 4);
            break;

        case LifeSimDialogue::ProfessionGroup::Royalty:
            AddHeartsQuest(pool, 20, "job_royal_prosper", "Kingdom Prosperity", tag.c_str(), 30,
                "A flourishing realm shines with gratitude! Earn {COUNT} Gratitude Hearts across {ISLAND} to prove our kingdom thrives!",
                "Gather {COUNT} fresh Gratitude Hearts across the realm!",
                "Splendid! Our realm prospers beyond measure! Accept this royal gift!",
                45, isEarlyFurrowfield ? ItemId::FruitPie : ItemId::GoldIngot, isEarlyFurrowfield ? 2 : 1);
            AddItemQuest(pool, 18, "job_royal_stone", "Noble Architecture Materials", tag.c_str(),
                { ItemId::Stone, ItemId::TimberedWall, ItemId::WoodenSteps }, "Stone, Timbered Walls, or Steps", 6,
                "A grand settlement deserves fine stonework and stairs! Provide {COUNT} building materials (Stone, Timbered Walls, or Wooden Steps) for the royal works!",
                "We await {COUNT} fine building materials for our grand construction plans.",
                "Truly regal quality! You honor the title of Master Builder!",
                40, ItemId::FruitPie, 2);
            break;

        case LifeSimDialogue::ProfessionGroup::Craftsman:
            AddItemQuest(pool, 20, "job_craft_mats", "Workshop Raw Materials", tag.c_str(),
                isEarlyFurrowfield ? std::vector<uint16_t>{ ItemId::Wood, ItemId::Stone, ItemId::Oil }
                                   : std::vector<uint16_t>{ ItemId::Wood, ItemId::Stone, ItemId::Coal, ItemId::Copper, ItemId::Iron },
                isEarlyFurrowfield ? "Wood, Stone, or Oil" : "Wood, Stone, or Ore", 6,
                isEarlyFurrowfield
                    ? "My workbench is humming and I need raw stock! Bring me {COUNT} supplies of Wood, Stone, or Oil and I'll craft something great!"
                    : "My workbench is humming and I need raw stock! Bring me {COUNT} supplies of Wood, Stone, or Ore and I'll craft something great!",
                "Do you have {COUNT} materials for my workshop yet?",
                "Top-grade materials! Here, take this handiwork as my thanks!",
                35, isEarlyFurrowfield ? ItemId::TimberedWall : ItemId::IronIngot, isEarlyFurrowfield ? 5 : 2);
            AddItemQuest(pool, 18, "job_craft_food", "Hearty Crafter's Lunch", tag.c_str(),
                { ItemId::Cabbage, ItemId::Mushroom, ItemId::Bread, ItemId::GrilledMushroom }, "Cabbage, Mushrooms, or Bread", 3,
                "Hammering all day builds up a massive appetite! Do you have {COUNT} bites of food (Cabbage, Mushrooms, or Bread) to keep me going?",
                "Still grabbing {COUNT} snacks for lunch?",
                "Mmm, that hits the spot! Back to the forge with double the energy!",
                30, ItemId::Wood, 6);
            break;

        case LifeSimDialogue::ProfessionGroup::MonsterMagus:
        case LifeSimDialogue::ProfessionGroup::MonsterAlly:
            AddItemQuest(pool, 18, "job_monster_sprouts", "Tending the Green Valley", tag.c_str(),
                { ItemId::DryGrass, ItemId::MedicinalLeaf, ItemId::CabbageSeeds }, "Dry Grass, Medicinal Leaves, or Cabbage Seeds", 5,
                "Even a monster's heart sings when fresh sprouts break through the soil! Could you spare {COUNT} supplies of Dry Grass, Medicinal Leaves, or Cabbage Seeds?",
                "Bring {COUNT} gardening supplies whenever you have a moment, {BUILDER}.",
                "Marvelous! Together we'll make {ISLAND} bloom brighter than ever! Take these seeds!",
                35, ItemId::CabbageSeeds, 4);
            AddTimeQuest(pool, 15, "job_monster_dawn", "Peaceful Dawn Greeting", tag.c_str(), TimeWindow::Morning,
                "I love watching morning dew shimmer over our crops. Come chat with me at sunrise!",
                "Drop by and say hello in the morning when the valley wakes up.",
                "What a calm, hopeful morning on {ISLAND}. Thank you for sharing it with me, {BUILDER}.",
                30, ItemId::MedicinalHerb, 3);
            break;

        case LifeSimDialogue::ProfessionGroup::Partner:
        case LifeSimDialogue::ProfessionGroup::Villager:
        default:
            AddItemQuest(pool, 18, "job_villager_wood", "Home Repair Timber", tag.c_str(),
                { ItemId::Wood, ItemId::TimberedWall, ItemId::WoodFloorboards }, "Wood, Timbered Walls, or Floorboards", 6,
                "Hey, {BUILDER}! I'm patching up a loose corner in my room. Could you spare {COUNT} pieces of Wood, Timbered Walls, or Floorboards?",
                "Whenever you have {COUNT} pieces of Wood or timber ready, bring them on over!",
                "It looks brand new already! Thank you so much, {BUILDER}!",
                30, ItemId::Bread, 2);
            AddItemQuest(pool, 16, "job_villager_grass", "Dry Grass and Cord Bundle", tag.c_str(),
                { ItemId::DryGrass, ItemId::Cord }, "Dry Grass or Cord", 6,
                "I'm weaving baskets for the town square and ran short! Could you bring me {COUNT} bundles of Dry Grass or Cord?",
                "Do you have {COUNT} bundles of Dry Grass or Cord in your bag yet?",
                "Perfect! These baskets will hold twice the harvest! Here is a little thank-you!",
                30, ItemId::MedicinalHerb, 2);
            AddTalkQuest(pool, 16, "job_villager_hello", "Friendly Neighborhood Check-In", tag.c_str(), tPeer,
                "Hey, {BUILDER}, could you say hello to {TARGET} for me and ask how their day is going?",
                "Don't forget to check in with {TARGET}!",
                "Oh, tell {NPC} I'm having a wonderful day! Living in a town you built is the best!",
                "I'm glad to hear {TARGET} is smiling! Thanks for passing that along, {BUILDER}!",
                25, ItemId::Milk, 2);
            AddHeartsQuest(pool, 14, "job_villager_hearts", "Brighten Up the Village", tag.c_str(), 20,
                "This town feels so alive when everyone is cheering! Earn {COUNT} fresh Gratitude Hearts around {ISLAND}!",
                "Earn {COUNT} fresh Gratitude Hearts by helping folks around town!",
                "Look at all that gratitude floating around! We're so lucky to have you, {BUILDER}!",
                30, ItemId::CabbageSeeds, 3);
            break;
    }
}

// ============================================================================
// LAYER 5: ROOM AMBIANCE PREFERENCE QUESTS (Cute / Cool / Natural / Flamboyant / Cheeky)
// ============================================================================
void AppendAmbianceQuests(
    const NpcQuestProfile& profile,
    const std::vector<DQB2Mem::NpcSnapshot>& residents,
    std::vector<CandidateQuest>& pool,
    std::mt19937& rng) {

    switch (profile.npc.roomAmbiance) {
        case 1: // Cute
            AddItemQuest(pool, 16, "amb_cute_decor", "Something Cute for My Room", "Likes: Cute Ambiance",
                { ItemId::WoodFloorboards, ItemId::PinkFlower, ItemId::WhiteFlower, ItemId::DryGrass },
                "Floorboards, Flowers, or Dry Grass", 4,
                "I just adore cozy, cute spaces! Could you bring me {COUNT} charming items (Floorboards, Flowers, or Dry Grass) so I can decorate my little corner?",
                "Are you still gathering {COUNT} decorations for my cute room?",
                "Eee, adorable! It's going to look so sweet! Take these pretty flower seeds!",
                30, ItemId::PinkFlowerSeeds, 3);
            break;

        case 2: // Cool
            AddItemQuest(pool, 16, "amb_cool_stone", "Sleek Stone and Lighting", "Likes: Cool Ambiance",
                { ItemId::Stone, ItemId::Torch, ItemId::Oil }, "Stone, Torches, or Oil", 4,
                "I like my place to look sharp and cool, with no frills! Do you have {COUNT} supplies of Stone, Torches, or Oil I can use to spruce it up?",
                "Bring {COUNT} supplies of Stone, Torches, or Oil whenever you have them for my setup.",
                "Now that is classy and sharp! Much appreciated, {BUILDER}!",
                30, ItemId::Torch, 3);
            break;

        case 3: // Natural
            AddItemQuest(pool, 16, "amb_natural_wild", "A Touch of Nature", "Likes: Natural Ambiance",
                { ItemId::Wood, ItemId::DryGrass, ItemId::GrassyEarth, ItemId::Acorn }, "Wood, Dry Grass, or Acorns", 6,
                "Nothing relaxes me like natural wood and fresh greenery. Could you bring me {COUNT} natural items (Wood, Dry Grass, Grassy Earth, or Acorns)?",
                "Do you have {COUNT} natural materials to bring a bit of the outdoors inside?",
                "It smells just like a sunny forest glade! Take these seeds with my gratitude!",
                30, ItemId::CabbageSeeds, 4);
            break;

        case 4: // Flamboyant
            AddItemQuest(pool, 16, "amb_flam_fancy", "Extra-Fancy Flourishes", "Likes: Flamboyant Ambiance",
                { ItemId::WoodenSteps, ItemId::TimberedWall, ItemId::Candle, ItemId::WoodFloorboards },
                "Steps, Timbered Walls, Candles, or Floorboards", 5,
                "Darling {BUILDER}, ordinary simply won't do! Bring me {COUNT} fine accents (Steps, Timbered Walls, Candles, or Floorboards) so my quarters shine with grandeur!",
                "A masterpiece requires {COUNT} fine accents! Bring them whenever you're ready!",
                "Magnificent! Simply dazzling! You truly understand fine taste, {BUILDER}!",
                35, ItemId::FruitPie, 2);
            break;

        case 5: { // Cheeky
            auto tPrank = PickSocialTarget(profile, residents, {}, false, false, rng);
            AddItemQuest(pool, 15, "amb_cheeky_stash", "A Cheeky Little Stash", "Likes: Cheeky Ambiance",
                { ItemId::Oil, ItemId::Mushroom, ItemId::Cord }, "Oil, Mushrooms, or Cord", 3,
                "Heh, I like keeping things lively around here! Slip me {COUNT} supplies of Oil, Mushrooms, or Cord, and no questions asked, {BUILDER}!",
                "Are you still rounding up {COUNT} supplies for my secret stash?",
                "Haha, you're a real sport, {BUILDER}! Here is a little reward for your trouble!",
                30, ItemId::VegJuice, 2);
            AddTalkQuest(pool, 13, "amb_cheeky_tease", "Playful Tease Delivery", "Likes: Cheeky Ambiance", tPrank,
                "Hehe, go ask {TARGET} if they noticed their hat is on crooked, even if they aren't wearing one!",
                "Go pull that cheeky little joke on {TARGET} and tell me how they reacted!",
                "My hat is crooked? Wait... I'm not even wearing a hat! Haha, tell {NPC} they got me good!",
                "Bahaha! That works every single time! Thanks for playing along, {BUILDER}!",
                25, ItemId::GrilledMushroom, 2);
            break;
        }

        default:
            break;
    }
}

} // namespace

const char* GetItemDisplayName(uint16_t itemId) {
    switch (itemId) {
        case ItemId::MedicinalHerb:    return "Medicinal Herb";
        case ItemId::GrilledMushroom:  return "Grilled Mushroom";
        case ItemId::Bread:            return "Bread";
        case ItemId::SuperiorMedicine: return "Superior Medicine";
        case ItemId::WoodenFence:      return "Wooden Fence";
        case ItemId::Candle:           return "Candle";
        case ItemId::Stone:            return "Stone";
        case ItemId::Wood:             return "Wood";
        case ItemId::Cord:             return "Cord";
        case ItemId::Coal:             return "Coal";
        case ItemId::Copper:           return "Copper";
        case ItemId::Iron:             return "Iron";
        case ItemId::CopperIngot:      return "Copper Ingot";
        case ItemId::IronIngot:        return "Iron Ingot";
        case ItemId::Cotton:           return "Cotton";
        case ItemId::MedicinalLeaf:    return "Medicinal Leaf";
        case ItemId::GoldIngot:        return "Gold Ingot";
        case ItemId::Fur:              return "Fur";
        case ItemId::RawMeat:          return "Meat";
        case ItemId::VegJuice:         return "Vegetable Juice";
        case ItemId::Earth:            return "Earth";
        case ItemId::GrassyEarth:      return "Grassy Earth";
        case ItemId::Milk:             return "Milk";
        case ItemId::PinkFlower:       return "Pink Flower";
        case ItemId::WhiteFlower:      return "White Flower";
        case ItemId::Barrel:           return "Barrel";
        case ItemId::Barricade:        return "Barricade";
        case ItemId::Torch:            return "Torch";
        case ItemId::Bonfire:          return "Bonfire";
        case ItemId::WoodenTable:      return "Wooden Table";
        case ItemId::WoodenStool:      return "Wooden Stool";
        case ItemId::WoodenSteps:      return "Wooden Steps";
        case ItemId::Acorn:            return "Acorn";
        case ItemId::HeartySalad:      return "Hearty Salad";
        case ItemId::GrilledScallop:   return "Grilled Scallop";
        case ItemId::Oil:              return "Oil";
        case ItemId::SpoiledSoil:      return "Spoiled Soil";
        case ItemId::Scarecrow:        return "Scarecrow";
        case ItemId::WheatSeeds:       return "Wheat Seeds";
        case ItemId::CabbageSeeds:     return "Cabbage Seeds";
        case ItemId::TomatoSeeds:      return "Tomato Seeds";
        case ItemId::Wheat:            return "Wheat";
        case ItemId::Cabbage:          return "Cabbage";
        case ItemId::Pumpkin:          return "Pumpkin";
        case ItemId::Tomato:           return "Tomato";
        case ItemId::StrawMattress:    return "Straw Mattress";
        case ItemId::DryGrass:         return "Dry Grass";
        case ItemId::Scallop:          return "Scallop";
        case ItemId::WhiteFlowerSeeds: return "White Flower Seeds";
        case ItemId::PinkFlowerSeeds:  return "Pink Flower Seeds";
        case ItemId::NightSoil:        return "Night Soil";
        case ItemId::TimberedWall:     return "Timbered Wall";
        case ItemId::WoodFloorboards:  return "Wooden Floorboards";
        case ItemId::GrassFibre:       return "Grass Fibre";
        case ItemId::Mushroom:         return "Mushroom";
        case ItemId::CommunityChest:   return "Community Chest";
        case ItemId::FruitPie:         return "Fruit Pie";
        case ItemId::PumpkinSoup:      return "Pumpkin Soup";
        case ItemId::Steak:            return "Steak";
        default:                       return "Supplies";
    }
}

const char* GetTimeWindowLabel(TimeWindow tw) {
    switch (tw) {
        case TimeWindow::Morning: return "Morning (Sunrise)";
        case TimeWindow::Sunset:  return "Sunset (Dusk)";
        case TimeWindow::Night:   return "Starry Night";
        default:                  return "Anytime";
    }
}

bool IsTimeInWindow(float timeOfDay, TimeWindow tw) {
    switch (tw) {
        case TimeWindow::Morning: return timeOfDay >= 160.0f && timeOfDay <= 500.0f;
        case TimeWindow::Sunset:  return timeOfDay >= 800.0f && timeOfDay <= 1040.0f;
        case TimeWindow::Night:   return timeOfDay >= 1040.0f || timeOfDay < 160.0f;
        default:                  return true;
    }
}

bool GenerateQuestForNpc(
    const NpcQuestProfile& profile,
    const std::vector<DQB2Mem::NpcSnapshot>& islandResidents,
    const std::vector<std::string>& avoidTemplateIds,
    std::mt19937& rng,
    GeneratedQuest& outQuest) {

    std::vector<CandidateQuest> pool;
    pool.reserve(24);

    // 1) Story NPC lore signature quests
    AppendStoryNpcQuests(profile, islandResidents, pool, rng);

    // 2) Life Stage quests (Child vs Elder vs Adult Profession)
    bool isChild = (profile.life.found && profile.life.stage == LifeStage::Child) ||
                   profile.npc.job == 35 || profile.npc.job == 80 ||
                   profile.npc.charType == 718 || profile.npc.charType == 719 || profile.npc.charType == 573 || profile.npc.charType == 118;
    bool isElder = (profile.life.found && profile.life.stage == LifeStage::Elder) ||
                   profile.npc.job == 56 || profile.npc.job == 79 || profile.npc.job == 83 ||
                   profile.npc.charType == 67 || profile.npc.charType == 69 || profile.npc.charType == 562 || profile.npc.charType == 669 ||
                   profile.npc.charType == 714 || profile.npc.charType == 715;

    if (isChild) {
        AppendChildQuests(profile, islandResidents, pool, rng);
    } else if (isElder) {
        AppendElderQuests(profile, islandResidents, pool, rng);
        AppendProfessionQuests(profile, islandResidents, pool, rng);
    } else {
        AppendProfessionQuests(profile, islandResidents, pool, rng);
    }

    // 3) Room Ambiance preference quests (if NPC has a real preference!)
    if (!isChild && profile.npc.roomAmbiance >= 1 && profile.npc.roomAmbiance <= 5) {
        AppendAmbianceQuests(profile, islandResidents, pool, rng);
    }

    // 4) Social Class, Nobility Title & Creative Calling quests (Duke/Duchess, King/Queen, Baker, Chef, etc.!)
    if (!isChild && profile.life.found) {
        const std::string titleLabel = !profile.life.nobleTitle.empty()
            ? profile.life.nobleTitle
            : LifeSimDialogue::GetSocialClassName(profile.life.socialClass);
        const std::string estateLabel = !profile.life.estateName.empty()
            ? profile.life.estateName
            : std::string(DQB2Mem::MemoryBridge::GetIslandName(profile.currentIsland));

        if (profile.life.callingTitle.find("Baker") != std::string::npos ||
            profile.life.callingTitle.find("Chef") != std::string::npos) {
            std::string bTag = std::string("Calling: ") + profile.life.callingTitle;
            AddItemQuest(pool, 24, "calling_baker_loaf", "Warm Bakery Ovens", bTag.c_str(),
                { ItemId::Wheat, ItemId::Cabbage, ItemId::Milk, ItemId::Oil },
                "Wheat, Cabbage, Milk, or Oil", 3,
                "My ovens are fired up and the whole town smells delicious! Could you spare {COUNT} baking ingredients (Wheat, Cabbage, Milk, or Oil)?",
                "Still gathering {COUNT} baking ingredients for my next fresh batch?",
                "Oh, perfect! Fresh loaves and pies for everyone! Take these warm treats, {BUILDER}!",
                35, ItemId::Bread, 4);
            AddHeartsQuest(pool, 18, "calling_baker_feast", "Share the Harvest Feast", bTag.c_str(), 20,
                "Nothing beats watching folks smile over warm bread! Earn {COUNT} Gratitude Hearts around {ISLAND} to celebrate today's bake!",
                "Keep brightening everyone's day until you earn {COUNT} Gratitude Hearts!",
                "The whole village is stuffed and smiling! Here is a sweet pie for you, {BUILDER}!",
                35, ItemId::FruitPie, 2);
        }

        if (profile.life.socialClass == LifeSimDialogue::SocialClass::Nobility ||
            profile.life.socialClass == LifeSimDialogue::SocialClass::Royalty) {
            std::string nTag = titleLabel + " of " + estateLabel;
            std::string nOffer = "As " + titleLabel + " of " + estateLabel + ", I want our people thriving! Earn {COUNT} fresh Gratitude Hearts across {ISLAND} to lift every spirit!";
            AddHeartsQuest(pool, 22, "class_noble_prosperity", "Festival for the Realm", nTag.c_str(), 25,
                nOffer.c_str(),
                "Gather {COUNT} fresh Gratitude Hearts so our realm shines even brighter!",
                "Splendid work, {BUILDER}! Our house honors your devotion to the realm!",
                45, ItemId::FruitPie, 3);
            AddItemQuest(pool, 20, "class_noble_masonry", "Estate Renovations", nTag.c_str(),
                { ItemId::TimberedWall, ItemId::WoodFloorboards, ItemId::WoodenSteps, ItemId::Stone },
                "Timbered Walls, Floorboards, Steps, or Stone", 6,
                "Our estate deserves fine craft and sturdy halls! Bring {COUNT} quality materials (Timbered Walls, Floorboards, Steps, or Stone)!",
                "We still await {COUNT} fine materials for our estate improvements.",
                "Truly worthy of a grand noble court! Accept these rewards with my thanks!",
                40, ItemId::Torch, 4);
        }

        if (profile.life.storyAct == LifeSimDialogue::StoryAct::PostGame) {
            AddHeartsQuest(pool, 18, "era_postgame_festival", "Golden Age Peace Celebration", "Era: Post-Game Peace", 20,
                "Now that the world is finally safe, let's celebrate! Earn {COUNT} Gratitude Hearts around {ISLAND} for our Golden Age festival!",
                "Earn {COUNT} Gratitude Hearts to kick off our peace celebration!",
                "Hooray for a bright, peaceful future! Thank you for saving us all, {BUILDER}!",
                45, ItemId::FruitPie, 3);
        }
    }

    if (pool.empty()) return false;

    // Never offer a VisitAtTime quest whose time window is ALREADY active right now (prevents instant-ready quests!)
    pool.erase(
        std::remove_if(pool.begin(), pool.end(),
                       [&](const CandidateQuest& c) {
                           return c.q.type == QuestType::VisitAtTime &&
                                  IsTimeInWindow(profile.currentTimeOfDay, c.q.timeWindow);
                       }),
        pool.end());
    if (pool.empty()) return false;

    // Filter out recently used templates if fresh candidates exist
    std::vector<size_t> eligible;
    int totalWeight = 0;
    for (size_t i = 0; i < pool.size(); ++i) {
        if (std::find(avoidTemplateIds.begin(), avoidTemplateIds.end(), pool[i].q.templateId) == avoidTemplateIds.end()) {
            eligible.push_back(i);
            totalWeight += (std::max)(1, pool[i].weight);
        }
    }
    if (eligible.empty()) {
        for (size_t i = 0; i < pool.size(); ++i) {
            eligible.push_back(i);
            totalWeight += (std::max)(1, pool[i].weight);
        }
    }

    std::uniform_int_distribution<int> dist(1, (std::max)(1, totalWeight));
    int roll = dist(rng);
    size_t chosenIdx = eligible.back();
    int acc = 0;
    for (size_t idx : eligible) {
        acc += (std::max)(1, pool[idx].weight);
        if (roll <= acc) {
            chosenIdx = idx;
            break;
        }
    }

    outQuest = pool[chosenIdx].q;
    FormatQuestStrings(outQuest, profile, rng);
    return true;
}

} // namespace VillagerQuests
