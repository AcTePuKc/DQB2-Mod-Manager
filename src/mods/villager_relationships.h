#pragma once

#include "villager_dialogue.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

namespace LifeSimRelations {

// Verified real DQB2 Inventory/Bag Item IDs (matching VillagerQuests::ItemId!)
struct GiftItemInfo {
    uint16_t    itemId;
    const char* name;
    const char* category; // "Food", "Sweet", "Drink", "Crop", "Flower", "Herb", "Metal", "Craft", "Nature", "Rough"
};

inline const std::vector<GiftItemInfo>& GetGiftCatalog() {
    static const std::vector<GiftItemInfo> kCatalog = {
        { 127,  "Bread",             "Food"   },
        { 2142, "Fruit Pie",         "Sweet"  },
        { 2177, "Pumpkin Soup",      "Food"   },
        { 2331, "Steak",             "Food"   },
        { 1656, "Hearty Salad",      "Food"   },
        { 111,  "Grilled Mushroom",  "Food"   },
        { 1725, "Grilled Scallop",   "Food"   },
        { 1144, "Milk",              "Drink"  },
        { 990,  "Vegetable Juice",   "Drink"  },
        { 1204, "Pink Flower",       "Flower" },
        { 1206, "White Flower",      "Flower" },
        { 1864, "Cabbage",           "Crop"   },
        { 1862, "Wheat",             "Crop"   },
        { 1873, "Pumpkin",           "Crop"   },
        { 1874, "Tomato",            "Crop"   },
        { 2,    "Medicinal Herb",    "Herb"   },
        { 198,  "Superior Medicine", "Herb"   },
        { 565,  "Medicinal Leaf",    "Herb"   },
        { 576,  "Gold Ingot",        "Metal"  },
        { 432,  "Iron Ingot",        "Metal"  },
        { 431,  "Copper Ingot",      "Metal"  },
        { 426,  "Copper",            "Metal"  },
        { 427,  "Iron",              "Metal"  },
        { 250,  "Candle",            "Craft"  },
        { 1278, "Torch",             "Craft"  },
        { 475,  "Cotton",            "Craft"  },
        { 705,  "Fur",               "Craft"  },
        { 407,  "Wood",              "Craft"  },
        { 404,  "Stone",             "Craft"  },
        { 410,  "Cord",              "Craft"  },
        { 1479, "Acorn",             "Nature" },
        { 2041, "Mushroom",          "Nature" },
        { 1919, "Scallop",           "Nature" },
        { 706,  "Raw Meat",          "Rough"  },
        { 425,  "Coal",              "Rough"  },
        { 1918, "Dry Grass",         "Rough"  },
        { 1975, "Night Soil",        "Rough"  },
        { 1784, "Spoiled Soil",      "Rough"  },
    };
    return kCatalog;
}

inline const char* GetGiftItemName(uint16_t itemId) {
    for (const auto& g : GetGiftCatalog()) {
        if (g.itemId == itemId) return g.name;
    }
    return "Mystery Gift";
}

enum class GiftReaction : int {
    Disliked = -1,
    Neutral  = 0,
    Liked    = 1,
    Loved    = 2
};

inline GiftReaction EvaluateGiftReaction(
    uint16_t itemId,
    const std::vector<uint16_t>& loved,
    const std::vector<uint16_t>& liked,
    const std::vector<uint16_t>& disliked) {
    if (std::find(loved.begin(), loved.end(), itemId) != loved.end())       return GiftReaction::Loved;
    if (std::find(liked.begin(), liked.end(), itemId) != liked.end())       return GiftReaction::Liked;
    if (std::find(disliked.begin(), disliked.end(), itemId) != disliked.end()) return GiftReaction::Disliked;
    return GiftReaction::Neutral;
}

inline int GetGiftAffinityDelta(GiftReaction r, bool diminishedToday) {
    int base = 3;
    switch (r) {
        case GiftReaction::Loved:    base = 15; break;
        case GiftReaction::Liked:    base = 8;  break;
        case GiftReaction::Neutral:  base = 3;  break;
        case GiftReaction::Disliked: base = -9; break;
    }
    if (diminishedToday && base > 0) {
        base = (std::max)(1, base / 3);
    }
    return base;
}

inline void GenerateNpcGiftPreferences(
    uint32_t seedVal,
    LifeSimDialogue::Personality pers,
    LifeSimDialogue::ProfessionGroup prof,
    LifeSimDialogue::SocialClass sClass,
    uint16_t charType,
    const std::string& callingTitle,
    std::vector<uint16_t>& outLoved,
    std::vector<uint16_t>& outLiked,
    std::vector<uint16_t>& outDisliked) {

    using P  = LifeSimDialogue::Personality;
    using PG = LifeSimDialogue::ProfessionGroup;
    using SC = LifeSimDialogue::SocialClass;

    outLoved.clear();
    outLiked.clear();
    outDisliked.clear();

    std::mt19937 rng(seedVal ^ 0x9E3779B9u);

    std::vector<uint16_t> loveCand;
    std::vector<uint16_t> likeCand;
    std::vector<uint16_t> dislikeCand;

    auto addUnique = [](std::vector<uint16_t>& dst, uint16_t id) {
        if (std::find(dst.begin(), dst.end(), id) == dst.end()) dst.push_back(id);
    };

    // 1) Iconic Story & Monster NPC signature tastes
    switch (charType) {
        case 1:   // Malroth
            addUnique(loveCand, 2331); addUnique(loveCand, 432); addUnique(likeCand, 706); addUnique(likeCand, 127);
            addUnique(dislikeCand, 1784); addUnique(dislikeCand, 1975); addUnique(dislikeCand, 990);
            break;
        case 2:   // Bonanzo
            addUnique(loveCand, 127); addUnique(loveCand, 2177); addUnique(likeCand, 1864); addUnique(likeCand, 1862);
            addUnique(dislikeCand, 1784); addUnique(dislikeCand, 425);
            break;
        case 4:   // Rosie
            addUnique(loveCand, 1204); addUnique(loveCand, 2177); addUnique(likeCand, 1864); addUnique(likeCand, 2142);
            addUnique(dislikeCand, 1784); addUnique(dislikeCand, 706);
            break;
        case 5:   // Captain Brownbeard
            addUnique(loveCand, 1725); addUnique(loveCand, 2331); addUnique(likeCand, 410); addUnique(likeCand, 407);
            addUnique(dislikeCand, 1784); addUnique(dislikeCand, 1975);
            break;
        case 6:   // Perry
            addUnique(loveCand, 127); addUnique(loveCand, 111); addUnique(likeCand, 407); addUnique(likeCand, 1873);
            addUnique(dislikeCand, 1784); addUnique(dislikeCand, 1975);
            break;
        case 14:  // Lulu
            addUnique(loveCand, 2142); addUnique(loveCand, 576); addUnique(likeCand, 1204); addUnique(likeCand, 250);
            addUnique(dislikeCand, 1975); addUnique(dislikeCand, 1784); addUnique(dislikeCand, 425); addUnique(dislikeCand, 706);
            break;
        case 24:  // Saffron
            addUnique(loveCand, 2142); addUnique(loveCand, 127); addUnique(likeCand, 1144); addUnique(likeCand, 1862);
            addUnique(dislikeCand, 1784); addUnique(dislikeCand, 1975);
            break;
        case 26:  // Lillian
            addUnique(loveCand, 1206); addUnique(loveCand, 1144); addUnique(likeCand, 127); addUnique(likeCand, 2);
            addUnique(dislikeCand, 706); addUnique(dislikeCand, 1784);
            break;
        case 34:  // Pastor Al (Magus Monster!)
            addUnique(loveCand, 1204); addUnique(loveCand, 1206); addUnique(loveCand, 1864);
            addUnique(likeCand, 2); addUnique(likeCand, 1873); addUnique(likeCand, 1479);
            addUnique(dislikeCand, 706); addUnique(dislikeCand, 1784); addUnique(dislikeCand, 425);
            break;
        case 57:  // Britney
            addUnique(loveCand, 2331); addUnique(loveCand, 432); addUnique(likeCand, 1656); addUnique(likeCand, 1278);
            addUnique(dislikeCand, 1784); addUnique(dislikeCand, 1918);
            break;
        case 59:  // Clayton
            addUnique(loveCand, 432); addUnique(loveCand, 431); addUnique(likeCand, 407); addUnique(likeCand, 250);
            addUnique(dislikeCand, 1784); addUnique(dislikeCand, 1918);
            break;
        case 256: // King of Moonbrooke
        case 561:
            addUnique(loveCand, 576); addUnique(loveCand, 2331); addUnique(likeCand, 250); addUnique(likeCand, 2142);
            addUnique(dislikeCand, 1975); addUnique(dislikeCand, 1784); addUnique(dislikeCand, 1918);
            break;
        default: break;
    }

    // 2) Calling / Profession preferences
    auto hasWord = [&](const char* w) { return callingTitle.find(w) != std::string::npos; };
    if (hasWord("Baker") || hasWord("Chef") || hasWord("Cook")) {
        addUnique(loveCand, 2142); addUnique(loveCand, 127); addUnique(likeCand, 1862); addUnique(likeCand, 1144); addUnique(likeCand, 1873);
        addUnique(dislikeCand, 1784); addUnique(dislikeCand, 425);
    } else if (hasWord("Botanist") || hasWord("Herbalist") || hasWord("Gardener") || prof == PG::Farmer || prof == PG::MonsterAlly) {
        addUnique(loveCand, 1864); addUnique(loveCand, 1873); addUnique(likeCand, 1874); addUnique(likeCand, 1204); addUnique(likeCand, 1975);
        addUnique(dislikeCand, 1784); addUnique(dislikeCand, 425);
    } else if (prof == PG::Soldier || prof == PG::Partner || hasWord("Guard") || hasWord("Paladin") || hasWord("Ranger")) {
        addUnique(loveCand, 2331); addUnique(loveCand, 432); addUnique(likeCand, 198); addUnique(likeCand, 1278);
        addUnique(dislikeCand, 1918); addUnique(dislikeCand, 1784);
    } else if (prof == PG::Merchant || hasWord("Jeweler") || hasWord("Steward")) {
        addUnique(loveCand, 576); addUnique(loveCand, 431); addUnique(likeCand, 475); addUnique(likeCand, 705);
        addUnique(dislikeCand, 1784); addUnique(dislikeCand, 1975);
    } else if (prof == PG::Miner || prof == PG::Craftsman || hasWord("Smith") || hasWord("Carpenter")) {
        addUnique(loveCand, 432); addUnique(loveCand, 431); addUnique(likeCand, 425); addUnique(likeCand, 407); addUnique(likeCand, 404);
        addUnique(dislikeCand, 1784); addUnique(dislikeCand, 1918);
    } else if (prof == PG::Cleric || prof == PG::MonsterMagus || hasWord("Scholar") || hasWord("Archivist") || hasWord("Apothecary")) {
        addUnique(loveCand, 1206); addUnique(loveCand, 2); addUnique(likeCand, 250); addUnique(likeCand, 198);
        addUnique(dislikeCand, 706); addUnique(dislikeCand, 1784);
    } else if (prof == PG::Entertainer || prof == PG::Bartender || hasWord("Bard") || hasWord("Dancer") || hasWord("Singer")) {
        addUnique(loveCand, 2142); addUnique(loveCand, 1204); addUnique(likeCand, 1144); addUnique(likeCand, 250); addUnique(likeCand, 990);
        addUnique(dislikeCand, 1975); addUnique(dislikeCand, 1784);
    } else if (prof == PG::Sailor || hasWord("Fisher") || hasWord("Shipwright")) {
        addUnique(loveCand, 1725); addUnique(loveCand, 1919); addUnique(likeCand, 410); addUnique(likeCand, 407);
        addUnique(dislikeCand, 1784); addUnique(dislikeCand, 1975);
    }

    // 3) Social Class preferences (Nobles/Royals adore finery & hate messy rough items!)
    if (sClass >= SC::Nobility) {
        addUnique(loveCand, 576); addUnique(loveCand, 2142); addUnique(likeCand, 250); addUnique(likeCand, 1204);
        addUnique(dislikeCand, 1975); addUnique(dislikeCand, 1784); addUnique(dislikeCand, 1918); addUnique(dislikeCand, 706);
    } else if (sClass == SC::Gentry || sClass == SC::Knight) {
        addUnique(likeCand, 2331); addUnique(likeCand, 250); addUnique(likeCand, 198);
        addUnique(dislikeCand, 1784); addUnique(dislikeCand, 1975);
    }

    // 4) All 28 Personalities flavor!
    switch (pers) {
        case P::Curious:      addUnique(loveCand, 1479); addUnique(likeCand, 426);  addUnique(likeCand, 2041); addUnique(dislikeCand, 1918); break;
        case P::Brave:        addUnique(loveCand, 2331); addUnique(likeCand, 1278); addUnique(likeCand, 432);  addUnique(dislikeCand, 1918); break;
        case P::Shy:          addUnique(loveCand, 1206); addUnique(likeCand, 1144); addUnique(likeCand, 2142); addUnique(dislikeCand, 706);  break;
        case P::Mischievous:  addUnique(loveCand, 1873); addUnique(likeCand, 2041); addUnique(likeCand, 425);  addUnique(dislikeCand, 990);  break;
        case P::Dreamy:       addUnique(loveCand, 1204); addUnique(likeCand, 250);  addUnique(likeCand, 2142); addUnique(dislikeCand, 425);  break;
        case P::Energetic:    addUnique(loveCand, 1656); addUnique(likeCand, 990);  addUnique(likeCand, 2331); addUnique(dislikeCand, 1784); break;
        case P::Bookish:      addUnique(loveCand, 250);  addUnique(likeCand, 1206); addUnique(likeCand, 2);    addUnique(dislikeCand, 706);  break;
        case P::Gentle:       addUnique(loveCand, 1204); addUnique(likeCand, 2177); addUnique(likeCand, 1144); addUnique(dislikeCand, 706);  break;
        case P::Dramatic:     addUnique(loveCand, 576);  addUnique(likeCand, 2142); addUnique(likeCand, 1204); addUnique(dislikeCand, 1918); break;
        case P::Cheeky:       addUnique(loveCand, 2142); addUnique(likeCand, 1725); addUnique(likeCand, 576);  addUnique(dislikeCand, 1975); break;
        case P::Caring:       addUnique(loveCand, 2177); addUnique(likeCand, 2);    addUnique(likeCand, 127);  addUnique(dislikeCand, 1784); break;
        case P::Proud:        addUnique(loveCand, 576);  addUnique(likeCand, 2331); addUnique(likeCand, 432);  addUnique(dislikeCand, 1975); break;
        case P::Goofy:        addUnique(loveCand, 111);  addUnique(likeCand, 127);  addUnique(likeCand, 1873); addUnique(dislikeCand, 565);  break;
        case P::Diligent:     addUnique(loveCand, 127);  addUnique(likeCand, 407);  addUnique(likeCand, 404);  addUnique(dislikeCand, 1784); break;
        case P::Stoic:        addUnique(loveCand, 111);  addUnique(likeCand, 432);  addUnique(likeCand, 404);  addUnique(dislikeCand, 1204); break;
        case P::Adventurous:  addUnique(loveCand, 1725); addUnique(likeCand, 1278); addUnique(likeCand, 410);  addUnique(dislikeCand, 1918); break;
        case P::Flamboyant:   addUnique(loveCand, 2142); addUnique(loveCand, 1204); addUnique(likeCand, 576);  addUnique(dislikeCand, 1784); addUnique(dislikeCand, 1975); break;
        case P::Fancy:        addUnique(loveCand, 576);  addUnique(loveCand, 250);  addUnique(likeCand, 2142); addUnique(dislikeCand, 1975); addUnique(dislikeCand, 706);  break;
        case P::Snobby:       addUnique(loveCand, 576);  addUnique(loveCand, 2331); addUnique(likeCand, 1725); addUnique(dislikeCand, 1975); addUnique(dislikeCand, 1918); break;
        case P::Cranky:       addUnique(loveCand, 2331); addUnique(loveCand, 127);  addUnique(likeCand, 111);  addUnique(dislikeCand, 1204); addUnique(dislikeCand, 1784); break;
        case P::Silly:        addUnique(loveCand, 1873); addUnique(loveCand, 2041); addUnique(likeCand, 1479); addUnique(dislikeCand, 425);  break;
        case P::Witty:        addUnique(loveCand, 111);  addUnique(loveCand, 2142); addUnique(likeCand, 990);  addUnique(dislikeCand, 1918); break;
        case P::Hype:         addUnique(loveCand, 2331); addUnique(loveCand, 1656); addUnique(likeCand, 432);  addUnique(dislikeCand, 1784); break;
        case P::Eccentric:    addUnique(loveCand, 1479); addUnique(loveCand, 2041); addUnique(likeCand, 1919); addUnique(dislikeCand, 127);  break;
        case P::Sassy:        addUnique(loveCand, 2142); addUnique(loveCand, 1725); addUnique(likeCand, 576);  addUnique(dislikeCand, 1975); addUnique(dislikeCand, 1918); break;
        case P::Bubbly:       addUnique(loveCand, 1204); addUnique(loveCand, 2142); addUnique(likeCand, 1656); addUnique(dislikeCand, 1784); addUnique(dislikeCand, 1975); break;
        case P::Overdramatic: addUnique(loveCand, 576);  addUnique(loveCand, 1278); addUnique(likeCand, 2331); addUnique(dislikeCand, 1918); break;
        case P::Whimsical:    addUnique(loveCand, 1206); addUnique(loveCand, 1479); addUnique(likeCand, 250);  addUnique(dislikeCand, 425);  break;
        case P::Bully:        addUnique(loveCand, 2331); addUnique(loveCand, 576);  addUnique(likeCand, 1656); addUnique(dislikeCand, 1204); addUnique(dislikeCand, 1206); break;
        case P::Chaotic:      addUnique(loveCand, 1873); addUnique(loveCand, 2041); addUnique(likeCand, 1919); addUnique(likeCand, 1479);    addUnique(dislikeCand, 127);  break;
        case P::Lazy:         addUnique(loveCand, 127);  addUnique(loveCand, 2177); addUnique(likeCand, 1144); addUnique(likeCand, 2142);    addUnique(dislikeCand, 404);  addUnique(dislikeCand, 407); break;
        case P::Rebel:        addUnique(loveCand, 1278); addUnique(loveCand, 2331); addUnique(likeCand, 1725); addUnique(likeCand, 1656);    addUnique(dislikeCand, 250);  addUnique(dislikeCand, 1975); break;
        default: break;
    }

    // 5) Add 1 fun random quirk per villager so everyone is uniquely surprising to discover!
    const auto& cat = GetGiftCatalog();
    std::uniform_int_distribution<size_t> quirkDist(0, cat.size() - 1);
    for (int tries = 0; tries < 6; ++tries) {
        uint16_t qId = cat[quirkDist(rng)].itemId;
        if (qId != 1784 && qId != 1975) {
            addUnique(loveCand, qId);
            break;
        }
    }
    for (int tries = 0; tries < 8; ++tries) {
        uint16_t dId = cat[quirkDist(rng)].itemId;
        if (std::find(loveCand.begin(), loveCand.end(), dId) == loveCand.end() &&
            std::find(likeCand.begin(), likeCand.end(), dId) == likeCand.end()) {
            addUnique(dislikeCand, dId);
            break;
        }
    }

    // Fallback safe pools to guarantee exactly 3 Loved, 3 Liked, 3 Disliked with ZERO overlap!
    const uint16_t fallbackLove[]    = { 127, 2142, 1204, 2177, 2331, 1656, 1144 };
    const uint16_t fallbackLike[]    = { 111, 1206, 1864, 1873, 2, 250, 407, 990, 1725 };
    const uint16_t fallbackDislike[] = { 1784, 1975, 1918, 706, 425, 2041, 404 };

    auto isUsed = [&](uint16_t id) {
        return std::find(outLoved.begin(), outLoved.end(), id) != outLoved.end() ||
               std::find(outLiked.begin(), outLiked.end(), id) != outLiked.end() ||
               std::find(outDisliked.begin(), outDisliked.end(), id) != outDisliked.end();
    };

    // Keep first 1-2 signature Loved items, shuffle the rest slightly for variety
    if (loveCand.size() > 2) std::shuffle(loveCand.begin() + 1, loveCand.end(), rng);
    std::shuffle(likeCand.begin(), likeCand.end(), rng);
    std::shuffle(dislikeCand.begin(), dislikeCand.end(), rng);

    for (uint16_t id : loveCand) {
        if (outLoved.size() >= 3) break;
        if (!isUsed(id)) outLoved.push_back(id);
    }
    for (uint16_t id : fallbackLove) {
        if (outLoved.size() >= 3) break;
        if (!isUsed(id)) outLoved.push_back(id);
    }

    for (uint16_t id : likeCand) {
        if (outLiked.size() >= 3) break;
        if (!isUsed(id)) outLiked.push_back(id);
    }
    for (uint16_t id : fallbackLike) {
        if (outLiked.size() >= 3) break;
        if (!isUsed(id)) outLiked.push_back(id);
    }

    for (uint16_t id : dislikeCand) {
        if (outDisliked.size() >= 3) break;
        if (!isUsed(id)) outDisliked.push_back(id);
    }
    for (uint16_t id : fallbackDislike) {
        if (outDisliked.size() >= 3) break;
        if (!isUsed(id)) outDisliked.push_back(id);
    }
}

inline const char* GetPlayerRelationTier(
    int affinity, bool isMarriedToBuilder, bool romanceEligible, bool isBuildersChild, bool isChild) {
    if (isBuildersChild) return "Beloved Child";
    if (isChild)         return "Little Friend";
    if (isMarriedToBuilder) return "Spouse";
    if (affinity <= -45) return "Rival";
    if (affinity <= -15) return "Strained";
    if (affinity < 15)   return "Acquaintance";
    if (romanceEligible) {
        if (affinity < 40) return "Friend";
        if (affinity < 60) return "Close Friend";
        if (affinity < 80) return "Crush";
        return "Sweetheart";
    }
    if (affinity < 45) return "Friend";
    if (affinity < 75) return "Close Friend";
    return "Best Friend";
}

inline const char* GetNpcRelationTier(int score, bool arePartners) {
    if (arePartners)  return "Partner";
    if (score >= 75)  return "Sweetheart";
    if (score >= 48)  return "Close Friend";
    if (score >= 20)  return "Friend";
    if (score >= 8)   return "Warm Neighbor";
    if (score > -12)  return "Acquaintance";
    if (score > -32)  return "Friction";
    if (score > -58)  return "Dislike";
    if (score > -80)  return "Rival";
    return "Nemesis";
}

struct NpcDialogueProfile {
    uint16_t                         charType = 0;
    bool                             isStory = false;
    int                              stage = 1; // 0 = Child, 1 = Adult, 2 = Elder
    int                              generation = 1;
    LifeSimDialogue::Personality     personality = LifeSimDialogue::Personality::Curious;
    LifeSimDialogue::ProfessionGroup profGroup = LifeSimDialogue::ProfessionGroup::Villager;
    LifeSimDialogue::SocialClass     socialClass = LifeSimDialogue::SocialClass::Commoner;
    std::string                      nobleTitle;
    std::string                      callingTitle;
    std::string                      estateName;
    std::string                      monsterHeritage; // e.g. "Half-Magus", "Earthworm-Blessed", "Magus-Touched Lineage"
    bool                             isMonster = false;
    bool                             isHybrid = false;
    bool                             isBuildersChild = false;
    bool                             isSpouse = false;
    uint8_t                          builderSex = 1; // 1 = Dad, 2 = Mom
    std::string                      builderName;

    std::string AddressBuilder() const {
        if (isBuildersChild) return (builderSex == 2) ? "Mom" : "Dad";
        return builderName.empty() ? "Builder" : builderName;
    }
    bool IsMagusHybrid() const {
        return isHybrid && monsterHeritage.find("Magus") != std::string::npos;
    }
    bool IsWormHybrid() const {
        return isHybrid && monsterHeritage.find("Earthworm") != std::string::npos;
    }
    bool CallingContains(const char* word) const {
        return callingTitle.find(word) != std::string::npos;
    }
    std::string SafeCalling() const {
        return callingTitle.empty() ? "villager" : callingTitle;
    }
};

inline std::string PickGiftReactionLine(
    GiftReaction reaction,
    const std::string& itemName,
    const NpcDialogueProfile& ctx,
    std::mt19937& rng) {

    using P  = LifeSimDialogue::Personality;
    using PG = LifeSimDialogue::ProfessionGroup;
    using SC = LifeSimDialogue::SocialClass;

    const std::string bName   = ctx.AddressBuilder();
    const std::string rawB    = ctx.builderName.empty() ? "Builder" : ctx.builderName;
    const std::string callStr = ctx.SafeCalling();
    const std::string houseStr = !ctx.estateName.empty() ? ("House of " + ctx.estateName) : "my noble house";
    const bool isChild = (ctx.stage == 0);
    const bool isElder = (ctx.stage == 2);

    std::vector<std::string> rich;
    std::vector<std::string> fallback;

    if (reaction == GiftReaction::Loved) {
        fallback.push_back("Wait -- " + itemName + "?! How did you know that's my absolute favorite, " + bName + "? You just made my whole week!");
        fallback.push_back("Oh! " + itemName + "! My heart literally skipped a beat, " + bName + ". I'll treasure this!");

        // 1) Builder's Own Child (Child / Adult / Elder!)
        if (ctx.isBuildersChild) {
            if (isChild) {
                rich.push_back("WHOA!! " + itemName + "?! For ME, " + bName + "?! You're the best " + bName + " in the whole wide world!!");
                rich.push_back("Yay!! " + itemName + " is my favorite thing EVER, " + bName + "! Can I show all my friends?!");
            } else if (isElder) {
                rich.push_back("Hahaha, oh " + bName + "... even with my silver hair, you still remember how much I adore " + itemName + "!");
            } else {
                rich.push_back("Aww, " + bName + "! Bringing me " + itemName + " just like when I was a kid -- you never forget what makes me smile!");
            }
        }
        // 2) Spouse!
        if (ctx.isSpouse) {
            rich.push_back("You still know the quickest way to my heart, " + rawB + "! " + itemName + " is pure perfection -- I'm so lucky to be married to you!");
            rich.push_back("Oh, sweetheart! " + itemName + "?! You really do spoil me, " + rawB + "!");
        }
        // 3) Pure Monster NPCs & Hybrid / Half-Monster Peoples!
        if (ctx.isMonster) {
            rich.push_back("Hoho! Bringing " + itemName + " to an old monster like me... truly, your kindness bridges every world, " + bName + "!");
            rich.push_back("My word! " + itemName + "! Never in all my days as a monster did I expect such warm generosity from a Builder!");
        } else if (ctx.IsMagusHybrid()) {
            if (isChild) {
                rich.push_back("Ooh!! My Magus senses are tingling -- " + itemName + " feels practically magical! Thank you, " + bName + "!!");
            } else {
                rich.push_back("Whoa -- my half-Magus blood practically hums around " + itemName + "! You've got an uncanny gift for making me smile, " + bName + "!");
                rich.push_back("Being " + ctx.monsterHeritage + " means I notice little sparks in things I love, and " + itemName + " is glowing right now! Thanks, " + bName + "!");
            }
        } else if (ctx.IsWormHybrid()) {
            rich.push_back("I swear I can feel the whole island's soil singing! " + itemName + " is pure Earthworm-blessed heaven, " + bName + "!");
        } else if (ctx.isHybrid) {
            rich.push_back("People sometimes wonder what a " + ctx.monsterHeritage + " likes best -- and you nailed it with " + itemName + ", " + bName + "!");
        }
        // 4) Iconic Story NPC signature voices (authentic DQB2 dialects & catchphrases!)
        if (ctx.isStory) {
            std::string storyLine;
            switch (ctx.charType) {
                case 1:   storyLine = "Hah! " + itemName + "?! Now that's what I'm talking about! You really know how to keep your partner happy, " + rawB + "!"; break;
                case 2:   storyLine = "Ooh arr, " + itemName + "?! Well this en't half bad, " + rawB + "! Me old back's feelin' ten years younger already!"; break;
                case 4:   storyLine = "Blimmin' 'eck -- " + itemName + "?! Oh, " + rawB + ", en't you just the sweetest soul in the whole valley?!"; break;
                case 5:   storyLine = "Shiver me timbers, " + itemName + "! Har har, matey, yer a true treasure across the Eleventy Seas, " + rawB + "!"; break;
                case 6:   storyLine = "Blimey, " + itemName + "?! Cracking pick, mate! You really know how to make a fella's day, " + rawB + "!"; break;
                case 7:   storyLine = "Wriggle, wriggle! " + itemName + "?! Oh, " + rawB + ", that makes a humble worm wanna squirm with pure joy!"; break;
                case 14:  storyLine = "Well, well! " + itemName + "! Finally, someone in Lulutopia demonstrates truly refined taste, " + rawB + "!"; break;
                case 24:  storyLine = "Ooh, lovey, " + itemName + "?! Wait till I whip up a feast with this -- bless you, darlin'!"; break;
                case 26:  storyLine = "Oh my goodness, " + itemName + "?! Bless your heart, " + rawB + ", that is ever so thoughtful of you!"; break;
                case 34:  storyLine = "Hoho! " + itemName + "! Even this humble old Magus's heart skips a beat -- thank you kindly, " + rawB + "!"; break;
                case 57:  storyLine = "Whoa, " + itemName + "?! Thanks, like, seriously, " + rawB + "! That is legit my favorite thing ever, fam!"; break;
                case 59:  storyLine = "Blimey -- " + itemName + "?! Er, well... I s'pose you really nailed what I was hopin' for, " + rawB + "! Thank you kindly!"; break;
                case 89:  storyLine = "Listen here, kiddo -- " + itemName + "?! Now that beats twenty years of Skelketraz rations, " + rawB + "!"; break;
                case 105: storyLine = "Eh, mate -- " + itemName + "?! Bloody marvelous! You're alright in my book, " + rawB + "!"; break;
                case 106: storyLine = "Hmph! " + itemName + "?! Don't go gettin' the wrong idea -- it's not like I was hopin' for this or nothin'! ...Thanks, " + rawB + "."; break;
                case 107: storyLine = "Oh, darling! " + itemName + "?! Simply exquisite! You possess truly dazzling taste, " + rawB + "!"; break;
                case 110: storyLine = "Oh yeah -- " + itemName + "?! Right in the feels, mate! Bringing a tear to a miner's eye, " + rawB + "!"; break;
                case 111: storyLine = "Ooh, " + itemName + "?! You really know how to brighten a girl's day, " + rawB + " -- thank you so much!"; break;
                case 116: storyLine = "Blimey, mate! " + itemName + "?! Proper top-notch haul, " + rawB + " -- cheers!"; break;
                case 217: storyLine = "Oh! " + itemName + "?! We are ever so delighted by your marvelous gift, " + rawB + "! Simply splendid!"; break;
                case 256:
                case 561: storyLine = "Hark! By the banner of Moonbrooke, " + itemName + " is a treasure truly worthy of royalty, " + rawB + "!"; break;
                case 269: storyLine = "Commendable selection, " + rawB + ". " + itemName + " is genuinely appreciated -- well done."; break;
                default: break;
            }
            if (!storyLine.empty()) {
                // Strong weight so canonical Story NPCs consistently react in their unmistakable voice!
                rich.push_back(storyLine);
                rich.push_back(storyLine);
                rich.push_back(storyLine);
            }
        }
        // 5) Age / Life Stage flavor
        if (isChild && !ctx.isBuildersChild) {
            rich.push_back("Whoa!! Really?! You're giving me " + itemName + "?! Thank you, thank you, " + bName + "!! I'm gonna tell Mom and Dad!");
            rich.push_back("No way! " + itemName + " is my favorite thing in the whole village! You're the coolest, " + bName + "!");
        } else if (isElder) {
            rich.push_back("Oh my, " + itemName + "... in all my long years on these islands, nothing warms an elder's heart quite like this, " + bName + "!");
            rich.push_back("Bless you, " + bName + "! " + itemName + " brings back the fondest memories of my youth!");
        }
        // 6) Social Class & Noble Title flavor
        if (ctx.socialClass == SC::Royalty) {
            std::string tWord = ctx.nobleTitle.empty() ? "monarch" : ctx.nobleTitle;
            rich.push_back("By royal decree, " + itemName + " is hereby declared the finest treasure in the realm! A " + tWord + " thanks you warmly, " + bName + "!");
        } else if (ctx.socialClass == SC::Nobility) {
            rich.push_back("Exquisite taste, " + bName + "! " + itemName + " brings genuine honor to " + houseStr + "!");
        } else if (ctx.socialClass == SC::Knight || ctx.socialClass == SC::Gentry) {
            rich.push_back("Upon my honor, " + itemName + " is a splendid gift! You have earned my deepest gratitude, " + bName + "!");
        }
        // 7) Profession & Custom Calling flavor
        if (ctx.CallingContains("Baker") || ctx.CallingContains("Chef") || ctx.CallingContains("Cook")) {
            rich.push_back("Ooh, " + itemName + "! As a " + callStr + ", my mouth is watering already -- thank you, " + bName + "!");
        } else if (ctx.profGroup == PG::Farmer || ctx.CallingContains("Botanist") || ctx.CallingContains("Gardener")) {
            rich.push_back("Look at the quality on this " + itemName + "! A " + callStr + " like me couldn't ask for anything better, " + bName + "!");
        } else if (ctx.profGroup == PG::Soldier || ctx.CallingContains("Guard") || ctx.CallingContains("Paladin") || ctx.CallingContains("Ranger")) {
            rich.push_back("Solid choice, " + bName + "! " + itemName + " is top-tier gear for any proud " + callStr + "!");
        } else if (ctx.profGroup == PG::Miner || ctx.profGroup == PG::Craftsman || ctx.CallingContains("Smith") || ctx.CallingContains("Carpenter")) {
            rich.push_back("Now THAT is fine material! Every " + callStr + " on the island would envy this " + itemName + ", " + bName + "!");
        } else if (ctx.profGroup == PG::Merchant || ctx.CallingContains("Jeweler") || ctx.CallingContains("Steward")) {
            rich.push_back("Ooh, top-shelf " + itemName + "! My " + callStr + "'s eye spots true treasure immediately -- thank you, " + bName + "!");
        } else if (ctx.profGroup == PG::Cleric || ctx.CallingContains("Scholar") || ctx.CallingContains("Archivist") || ctx.CallingContains("Apothecary")) {
            rich.push_back("Wonderful! " + itemName + " is rare inspiration for a " + callStr + "'s studies -- my warmest thanks, " + bName + "!");
        } else if (ctx.profGroup == PG::Entertainer || ctx.profGroup == PG::Bartender || ctx.CallingContains("Bard") || ctx.CallingContains("Dancer")) {
            rich.push_back("Bravo, " + bName + "! " + itemName + " deserves a whole ballad sung in your honor tonight!");
        } else if (ctx.profGroup == PG::Sailor || ctx.CallingContains("Fisher") || ctx.CallingContains("Shipwright")) {
            rich.push_back("Shiver me timbers, " + itemName + "! Better than a tailwind on the open sea -- thanks, " + bName + "!");
        }
        // 8) All 28 Personalities!
        switch (ctx.personality) {
            case P::Curious:      rich.push_back("Ooh, " + itemName + "?! Let me inspect every inch of it! How did you know I've been fascinated by this, " + bName + "?"); break;
            case P::Brave:        rich.push_back("Ha! " + itemName + "! You've got guts and great taste, " + bName + " -- I'll carry this with pride!"); break;
            case P::Shy:          rich.push_back("F-for me? " + itemName + " is my favorite thing in the world... my face is turning all red, thank you so much, " + bName + "."); break;
            case P::Mischievous:  rich.push_back("Hehehe, " + itemName + "?! Are you secretly reading my diary, " + bName + "? Because you just scored major points!"); break;
            case P::Dreamy:       rich.push_back("Oh... " + itemName + " feels like something straight out of a daydream, " + bName + ". I'll cherish it forever."); break;
            case P::Energetic:    rich.push_back("WHOA, " + itemName + "?! Best gift EVER! I feel like doing ten cartwheels around the square right now, " + bName + "!"); break;
            case P::Bookish:      rich.push_back("Remarkable! " + itemName + " is an absolute favorite of mine -- I'll record this thoughtful moment in my journal, " + bName + "!"); break;
            case P::Gentle:       rich.push_back("Oh, how wonderfully kind of you, " + bName + "... " + itemName + " brings such warmth to my heart."); break;
            case P::Dramatic:     rich.push_back("MAGNIFICENT! " + itemName + "! Let the heavens witness this glorious generosity, " + bName + "!"); break;
            case P::Cheeky:       rich.push_back("Well, well! Look who finally figured out my weakness -- " + itemName + "! Smooth move, " + bName + "!"); break;
            case P::Caring:       rich.push_back("You remembered how much I adore " + itemName + "?! That means more to me than words can say, " + bName + "!"); break;
            case P::Proud:        rich.push_back("Superb! " + itemName + " truly matches my standards -- you certainly know how to impress, " + bName + "!"); break;
            case P::Goofy:        rich.push_back("NO WAY! " + itemName + "?! Wait, pinch me -- am I dreaming?! You're officially my favorite human, " + bName + "!"); break;
            case P::Diligent:     rich.push_back("You brought me " + itemName + "? After all today's work, that genuinely lifted my spirits. Thank you, " + bName + "!"); break;
            case P::Stoic:        rich.push_back("... " + itemName + ". You pay closer attention than I gave you credit for, " + bName + ". Thank you. Truly."); break;
            case P::Adventurous:  rich.push_back("Awesome!! " + itemName + " is pure gold out on the trail! You're the best companion a traveler could ask for, " + bName + "!"); break;
            case P::Flamboyant:   rich.push_back("Oh, darling! " + itemName + "?! Truly, it is positively fabulous -- you just made my whole day, " + bName + "!"); break;
            case P::Fancy:        rich.push_back("Oh, how positively exquisite! " + itemName + " is simply divine -- one must applaud your taste, " + bName + "!"); break;
            case P::Snobby:       rich.push_back("Well! " + itemName + "... I must admit, " + bName + ", you actually rose to my exacting standards today! Quite impressive."); break;
            case P::Cranky:       rich.push_back("W-what, " + itemName + "?! Don't get the wrong idea, " + bName + " -- I'm not blushing, it's just warm out! ...Thanks."); break;
            case P::Silly:        rich.push_back("Whoa, " + itemName + "?! Wait until I show Vice-Mayor Scarecrow! You're pure magic, " + bName + "!"); break;
            case P::Witty:        rich.push_back("Whoa, " + itemName + "?! Looks like you're a truly gifted Builder, " + bName + "! Seriously though, I love this!"); break;
            case P::Hype:         rich.push_back("My friend! " + itemName + "?! This is the greatest gift in island history, " + bName + "!"); break;
            case P::Eccentric:    rich.push_back("Oooooh! " + itemName + "! What a magnificently lovely specimen -- straight into my prized collection, " + bName + "!"); break;
            case P::Sassy:        rich.push_back("Okay, wow -- " + itemName + "?! Look at you actually nailing it on the first try, " + bName + "! Ten out of ten!"); break;
            case P::Bubbly:       rich.push_back("Wait, " + itemName + "?! Thanks, like, seriously, " + bName + "! I'm totally ecstatic right now!"); break;
            case P::Overdramatic: rich.push_back("Bwahahaha! " + itemName + "! Behold a supreme offering truly worthy of my legend, " + bName + "!"); break;
            case P::Whimsical:    rich.push_back("Oh, " + itemName + "! This is smash-smash-smashing -- thank you so very much, " + bName + "!"); break;
            case P::Bully:        rich.push_back("Hah! " + itemName + "?! About time you brought me something half-decent, " + bName + "! Doesn't mean we're besties, dork... now hand it over!"); break;
            case P::Chaotic:      rich.push_back("WHOA!! " + itemName + "?! Do you have ANY idea how much unhinged mischief I can cause with this, " + bName + "?! You're my favorite accomplice!"); break;
            case P::Lazy:         rich.push_back("Oh sweet... " + itemName + "! And I didn't even have to stand up to get it! You're an absolute legend, " + bName + "."); break;
            case P::Rebel:        rich.push_back("Aw yeah, " + itemName + "!! Now THAT'S my style! You've actually got killer taste, " + bName + " -- respect!"); break;
            default: break;
        }
    } else if (reaction == GiftReaction::Liked) {
        fallback.push_back("Ooh, " + itemName + "! I really like this -- thank you for thinking of me, " + bName + "!");
        fallback.push_back("Hey, nice! " + itemName + " always brightens up my day. Appreciate it, " + bName + "!");

        if (ctx.isBuildersChild) {
            if (isChild) rich.push_back("Ooh, cool! Thanks, " + bName + "! I really like " + itemName + "!");
            else         rich.push_back("Thanks, " + bName + "! You always know how to brighten my day with " + itemName + ".");
        }
        if (ctx.isMonster) {
            rich.push_back("Hoho, " + itemName + "! Quite pleasant indeed -- thank you kindly, " + bName + "!");
        } else if (ctx.isHybrid) {
            rich.push_back("Nice! " + itemName + " really agrees with my " + ctx.monsterHeritage + " side. Thanks, " + bName + "!");
        }
        if (isChild && !ctx.isBuildersChild) {
            rich.push_back("Ooh, sweet! I like " + itemName + "! Thanks a bunch, " + bName + "!");
        } else if (isElder) {
            rich.push_back("Why thank you, " + bName + "! An elder can always appreciate some nice " + itemName + ".");
        }
        if (ctx.socialClass >= SC::Nobility) {
            rich.push_back("A tasteful offering, " + bName + ". " + itemName + " is quite welcome in " + houseStr + ".");
        } else if (ctx.socialClass == SC::Knight || ctx.socialClass == SC::Gentry) {
            rich.push_back("Most courteous of you, " + bName + "! " + itemName + " is always appreciated.");
        }
        if (ctx.CallingContains("Baker") || ctx.CallingContains("Chef")) {
            rich.push_back("Ooh, handy in the kitchen! As a " + callStr + ", I'll put " + itemName + " to tasty use, " + bName + "!");
        } else if (ctx.profGroup == PG::Farmer || ctx.profGroup == PG::Craftsman || ctx.profGroup == PG::Miner) {
            rich.push_back("Nice! A " + callStr + " always finds good use for " + itemName + ". Thanks, " + bName + "!");
        }
        switch (ctx.personality) {
            case P::Curious:      rich.push_back("Ooh, " + itemName + "! I always enjoy having one of these around -- thanks, " + bName + "!"); break;
            case P::Brave:        rich.push_back("Nice pick, " + bName + "! " + itemName + " hits the spot!"); break;
            case P::Shy:          rich.push_back("Oh... " + itemName + "! I really like this, thank you for remembering me, " + bName + "."); break;
            case P::Mischievous:  rich.push_back("Heh, " + itemName + "! Not bad at all, " + bName + " -- I might even owe you a favor now!"); break;
            case P::Dreamy:       rich.push_back("How lovely... " + itemName + " puts me in such a peaceful mood, " + bName + "."); break;
            case P::Energetic:    rich.push_back("Awesome! " + itemName + " is right up my alley! Thanks heaps, " + bName + "!"); break;
            case P::Bookish:      rich.push_back("Quite pleasant! " + itemName + " pairs nicely with a quiet afternoon of reading. Thank you, " + bName + "."); break;
            case P::Gentle:       rich.push_back("How thoughtful of you, " + bName + "! I've always had a soft spot for " + itemName + "."); break;
            case P::Dramatic:     rich.push_back("Ah, " + itemName + "! A charming gesture worthy of warm applause, " + bName + "!"); break;
            case P::Cheeky:       rich.push_back("Ooh, " + itemName + "! Look at you trying to win me over, " + bName + " -- it's working!"); break;
            case P::Caring:       rich.push_back("Aw, you're so sweet to bring me " + itemName + ", " + bName + "! Thank you!"); break;
            case P::Proud:        rich.push_back("Hm, quite respectable! " + itemName + " shows good judgment, " + bName + "."); break;
            case P::Goofy:        rich.push_back("Ooh, " + itemName + "! Sweet deal! You're alright in my book, " + bName + "!"); break;
            case P::Diligent:     rich.push_back("Good choice. " + itemName + " will be put to fine use right away. Thank you, " + bName + "."); break;
            case P::Stoic:        rich.push_back("Not bad. I like " + itemName + ". Appreciate it, " + bName + "."); break;
            case P::Adventurous:  rich.push_back("Handy! " + itemName + " is great to keep in a pack -- thanks, " + bName + "!"); break;
            case P::Flamboyant:   rich.push_back("Ooh, how darling of you, honey! " + itemName + " adds such a lovely sparkle to my day, " + bName + "!"); break;
            case P::Fancy:        rich.push_back("Most delightful, " + bName + "! " + itemName + " is quite a refined choice indeed."); break;
            case P::Snobby:       rich.push_back("Hmm... " + itemName + ". Surprisingly tasteful for someone covered in sawdust, " + bName + ". Well done."); break;
            case P::Cranky:       rich.push_back("Hmph. " + itemName + "? ...Alright, fine, I actually like this stuff. Thanks, " + bName + "."); break;
            case P::Silly:        rich.push_back("Ooh, neat! " + itemName + " is super cool -- thanks a bazillion, " + bName + "!"); break;
            case P::Witty:        rich.push_back("Nice! " + itemName + " -- you've got solid taste, " + bName + ", no joke!"); break;
            case P::Hype:         rich.push_back("Awesome! " + itemName + " really fuels the champion spirit, my friend! Thanks, " + bName + "!"); break;
            case P::Eccentric:    rich.push_back("Ooooh! " + itemName + "! What a delightfully intriguing little find -- thank you, " + bName + "!"); break;
            case P::Sassy:        rich.push_back("Ooh, " + itemName + "? Not bad at all, " + bName + " -- you actually remembered what I like!"); break;
            case P::Bubbly:       rich.push_back("Ooh, nice! " + itemName + " is legit great -- thanks, " + bName + "!"); break;
            case P::Overdramatic: rich.push_back("Haha! " + itemName + "! A worthy tribute indeed, " + bName + " -- I graciously accept!"); break;
            case P::Whimsical:    rich.push_back("Oh, lovely! " + itemName + " makes today feel bett-bett-better already -- thank you, " + bName + "!"); break;
            case P::Bully:        rich.push_back("Hmph. " + itemName + "? Not totally terrible for once, " + bName + ". I'll take it -- quit staring at me!"); break;
            case P::Chaotic:      rich.push_back("Ooh, " + itemName + "! Hehehe, this is DEFINITELY going into my mystery pocket, " + bName + "!"); break;
            case P::Lazy:         rich.push_back("Nice... " + itemName + ". Zero effort required on my end. Appreciate it, " + bName + "."); break;
            case P::Rebel:        rich.push_back("Hey, " + itemName + "! Not bad at all, " + bName + " -- didn't know you had an edge!"); break;
            default: break;
        }
    } else if (reaction == GiftReaction::Neutral) {
        fallback.push_back("Oh, " + itemName + "? That's kind of you to share, " + bName + ". Thanks!");
        fallback.push_back("For me? Well, thank you, " + bName + "! I'm sure I can find a place for " + itemName + ".");

        if (ctx.isBuildersChild && isChild) {
            rich.push_back("Oh, thanks " + bName + "! I'll keep this " + itemName + " in my pocket!");
        } else if (isChild) {
            rich.push_back("Oh, " + itemName + "? Cool, thanks " + bName + "!");
        } else if (isElder) {
            rich.push_back("How polite of you to drop by with " + itemName + ", " + bName + ". It's the thought that counts!");
        } else if (ctx.isMonster) {
            rich.push_back("Hoho, " + itemName + "? An intriguing gift from a human, " + bName + ". My thanks!");
        } else if (ctx.isHybrid) {
            rich.push_back("Hmm, " + itemName + "? Thanks, " + bName + " -- always interesting seeing what you bring by!");
        } else if (ctx.socialClass >= SC::Nobility) {
            rich.push_back("A modest gift, yet accepted graciously. Thank you for the " + itemName + ", " + bName + ".");
        } else if (ctx.personality == P::Stoic) {
            rich.push_back(itemName + ". Understood. Thanks, " + bName + ".");
        } else if (ctx.personality == P::Goofy) {
            rich.push_back("Ooh, mysterious " + itemName + "! No idea what I'll do with it yet, though thanks, " + bName + "!");
        } else if (ctx.personality == P::Bully) {
            rich.push_back("Meh. " + itemName + "? Boring as dirt, " + bName + ". Whatever, I'll take it anyway.");
        } else if (ctx.personality == P::Chaotic) {
            rich.push_back("Hmm, " + itemName + "... wonder what happens if I throw it in a bonfire? Thanks, " + bName + "!");
        } else if (ctx.personality == P::Lazy) {
            rich.push_back("Oh, " + itemName + "... cool, just set it down next to me so I don't have to reach, " + bName + ".");
        } else if (ctx.personality == P::Rebel) {
            rich.push_back("Huh, " + itemName + "? Not exactly thrilling, " + bName + ", though I'll find a wild use for it.");
        }
    } else {
        // DISLIKED GIFT — deeply reactive to Age, Class, Hybrid/Monster, Profession & all 16 Personalities!
        fallback.push_back("Er... " + itemName + "? Sorry, " + bName + ", I really can't stand that stuff...");
        fallback.push_back("Oh... " + itemName + ". Look, I appreciate the thought, " + bName + ", just... please don't bring me that again.");

        if (ctx.isBuildersChild) {
            if (isChild) {
                rich.push_back("Ewww!! " + bName + ", why did you hand me " + itemName + "?! Blegh!! I hate that stuff!");
                rich.push_back("Nooo, not " + itemName + ", " + bName + "! Please don't make me hold it!");
            } else {
                rich.push_back("Haha... oh " + bName + ", you STILL haven't remembered that I can't stand " + itemName + "?!");
            }
        }
        if (ctx.isMonster) {
            rich.push_back("Ack! Even a monster has standards, " + bName + "! Keep that " + itemName + " away from me!");
        } else if (ctx.IsMagusHybrid()) {
            rich.push_back("Ugh, " + itemName + " makes my Magus instincts recoil! Sorry, " + bName + ", I really can't stand it...");
        } else if (ctx.isHybrid) {
            rich.push_back("Bleh... " + itemName + " really clashes with my " + ctx.monsterHeritage + " senses, " + bName + "...");
        }
        if (isChild && !ctx.isBuildersChild) {
            rich.push_back("Yuck!! " + itemName + "?! Gross!! Why would you give a kid that, " + bName + "?!");
        } else if (isElder) {
            rich.push_back("Oh dear me... " + itemName + " never did agree with my old bones, " + bName + ". Perhaps someone else would like it.");
        }
        if (ctx.socialClass == SC::Royalty) {
            rich.push_back("Ahem! You present " + itemName + " before royalty, " + bName + "?! Surely you jest!");
        } else if (ctx.socialClass == SC::Nobility) {
            rich.push_back("Good heavens, " + itemName + "?! Such things have no place inside " + houseStr + ", " + bName + "...");
        } else if (ctx.CallingContains("Baker") || ctx.CallingContains("Chef")) {
            rich.push_back("Ack -- " + itemName + "?! Keep that far away from a " + callStr + "'s kitchen, " + bName + "!");
        }
        if (ctx.isStory) {
            std::string storyDis;
            switch (ctx.charType) {
                case 57:  storyDis = "Ewww, " + itemName + "?! Like, seriously, " + rawB + "? I can't even -- please keep that stuff away from me, bruh."; break;
                case 14:  storyDis = "Excuse me?! " + itemName + "?! Presenting that to the Empress of Lulutopia is positively scandalous, " + rawB + "!"; break;
                case 2:   storyDis = "Blimmin' 'eck -- " + itemName + "?! Now that en't right, " + rawB + "! Save that muck for somebody else!"; break;
                case 106: storyDis = "Oi! " + itemName + "?! Are you tryin' to pick a fight with me, " + rawB + "?! Keep it away from me anvil!"; break;
                case 107: storyDis = "Oh, honey... " + itemName + "?! Simply dreadful! My poor sensibilities may never recover, " + rawB + "."; break;
                case 217: storyDis = "Oh dear... we are ever so sorry, " + rawB + ", yet we simply cannot abide " + itemName + "."; break;
                default: break;
            }
            if (!storyDis.empty()) {
                rich.push_back(storyDis);
                rich.push_back(storyDis);
                rich.push_back(storyDis);
            }
        }
        switch (ctx.personality) {
            case P::Curious:      rich.push_back("Hmm... I'm curious about almost everything, " + bName + ", EXCEPT " + itemName + ". Hard pass!"); break;
            case P::Brave:        rich.push_back("I'll face down a dragon without blinking, " + bName + ", yet " + itemName + " makes me want to run!"); break;
            case P::Shy:          rich.push_back("Um... sorry, " + bName + "... I know you tried, though " + itemName + " really isn't for me..."); break;
            case P::Mischievous:  rich.push_back("Whoa, trying to prank ME with " + itemName + ", " + bName + "? Nice try, I'm onto you!"); break;
            case P::Dreamy:       rich.push_back("Oh... " + itemName + " totally broke my lovely daydream, " + bName + "..."); break;
            case P::Energetic:    rich.push_back("Whoa, yikes! " + itemName + " just zapped all my energy right out of me, " + bName + "!"); break;
            case P::Bookish:      rich.push_back("Oh dear -- please keep " + itemName + " well clear of my books and notes, " + bName + "!"); break;
            case P::Gentle:       rich.push_back("Oh, bless you for trying, " + bName + "... though to be honest, I really don't care for " + itemName + "."); break;
            case P::Dramatic:     rich.push_back("Horror! Betrayal! " + itemName + "?! How could you wound my soul like this, " + bName + "?!"); break;
            case P::Cheeky:       rich.push_back("Wait, is this a joke, " + bName + "? Because " + itemName + " is dead last on my wish list!"); break;
            case P::Caring:       rich.push_back("I appreciate the thought, " + bName + ", truly -- though " + itemName + " really makes my stomach turn..."); break;
            case P::Proud:        rich.push_back("Hmph! " + itemName + "?! Do I look like someone who wants that, " + bName + "?"); break;
            case P::Goofy:        rich.push_back("Blegh! " + itemName + "?! My face just scrunched up so hard I think it's stuck, " + bName + "!"); break;
            case P::Diligent:     rich.push_back("Sorry, " + bName + ", I have zero use for " + itemName + ". Better save it for someone else."); break;
            case P::Stoic:        rich.push_back("... No. Keep " + itemName + " away from me, " + bName + "."); break;
            case P::Adventurous:  rich.push_back("Ugh, " + itemName + "? I've endured swamps and deserts, " + bName + ", and I still can't stand that stuff!"); break;
            case P::Flamboyant:   rich.push_back("Oh, honey, no! " + itemName + " is far too drab for me -- let's just pretend that never happened, " + bName + "."); break;
            case P::Fancy:        rich.push_back("Good heavens, " + itemName + "?! How dreadfully uncouth -- kindly remove it from my sight, " + bName + "."); break;
            case P::Snobby:       rich.push_back("Hmph. " + itemName + "? Truly, " + bName + ", how pedestrian. Surely you know better than to hand me that."); break;
            case P::Cranky:       rich.push_back("Gah! " + itemName + "?! Are you kidding me, " + bName + "?! Quit dumping your junk on me!"); break;
            case P::Silly:        rich.push_back("Blegh! " + itemName + "?! Even my imaginary fairy frog can't stand that stuff, " + bName + "!"); break;
            case P::Witty:        rich.push_back("Oof -- " + itemName + "? If this is a punchline, " + bName + ", it totally bombed! Hard pass!"); break;
            case P::Hype:         rich.push_back("Whoa -- " + itemName + "?! Even my boundless optimism has its limits, my friend! No thanks, " + bName + "!"); break;
            case P::Eccentric:    rich.push_back("Ack! " + itemName + "?! Far too unpleasant for my prized collection, " + bName + "!"); break;
            case P::Sassy:        rich.push_back("Seriously, " + bName + "? " + itemName + "? Bold of you to hand me the one thing I can't stand."); break;
            case P::Bubbly:       rich.push_back("Ew, " + itemName + "?! Like, seriously, " + bName + "? Sorry, I really can't stand that stuff!"); break;
            case P::Overdramatic: rich.push_back("Curses! " + itemName + "?! You dare strike me with my one mortal weakness, " + bName + "?! Mark my words!"); break;
            case P::Whimsical:    rich.push_back("Oh dear, I hate-hate-hate " + itemName + ", " + bName + "... please save it for someone else!"); break;
            case P::Bully:        rich.push_back("Are you actually messing with me right now, " + bName + "?! " + itemName + "?! Take this garbage and chuck yourself in the ocean!"); break;
            case P::Chaotic:      rich.push_back("BOO!! " + itemName + "?! Way too normal and boring, " + bName + "! Doesn't even glow OR explode!"); break;
            case P::Lazy:         rich.push_back("Ugh, " + itemName + "?! That looks like it requires standing up and doing work, " + bName + ". Hard pass -- take it back."); break;
            case P::Rebel:        rich.push_back("Seriously, " + bName + "? " + itemName + "?! What do I look like, some stuffy tea-sipping noble?! Keep it!"); break;
            default: break;
        }
    }

    // Strongly prefer rich contextual lines (~85%) so age, hybrid heritage, class, calling & personality always shine!
    std::uniform_int_distribution<int> pct(1, 100);
    const auto& chosen = (!rich.empty() && pct(rng) <= 85) ? rich : fallback;
    std::uniform_int_distribution<size_t> d(0, chosen.size() - 1);
    return chosen[d(rng)];
}

inline std::string PickGiftHintText(
    const std::string& itemName, bool isLoved, const NpcDialogueProfile& ctx, std::mt19937& rng) {
    using P  = LifeSimDialogue::Personality;
    using SC = LifeSimDialogue::SocialClass;
    std::vector<std::string> pool;
    if (isLoved) {
        pool.push_back("Between you and me, nothing makes my day faster than getting " + itemName + "!");
        if (ctx.stage == 0) {
            pool.push_back("Psst! Wanna know a secret? I REALLY love " + itemName + "!");
        } else if (ctx.stage == 2) {
            pool.push_back("Ah, in my old age, little pleasures mean the most -- especially " + itemName + ".");
        }
        if (ctx.isMonster) {
            pool.push_back("Hoho, you might not expect it of a monster, yet I secretly adore " + itemName + "!");
        } else if (ctx.isHybrid) {
            pool.push_back("Maybe it's my " + ctx.monsterHeritage + " side, yet I've been craving " + itemName + " all week!");
        }
        if (ctx.socialClass >= SC::Nobility) {
            pool.push_back("If anyone ever wished to impress a person of noble rank, " + itemName + " never fails.");
        } else if (!ctx.callingTitle.empty()) {
            pool.push_back("Nothing keeps a hard-working " + ctx.callingTitle + " happier than fresh " + itemName + "!");
        }
        if (ctx.personality == P::Shy || ctx.personality == P::Gentle) {
            pool.push_back("Um, it's a little silly, yet " + itemName + " always makes me smile whenever I see it.");
        }
    } else {
        pool.push_back("Just a fair warning -- I really can't stand " + itemName + ". Gives me the shivers!");
        if (ctx.stage == 0) {
            pool.push_back("Eww, please never hand me " + itemName + " -- it's super gross!");
        } else if (ctx.socialClass >= SC::Nobility) {
            pool.push_back("Goodness, keep " + itemName + " far from our halls -- it's dreadfully beneath proper taste.");
        } else if (ctx.isHybrid) {
            pool.push_back("Something about " + itemName + " really bothers my " + ctx.monsterHeritage + " senses!");
        }
        pool.push_back("Whatever you do, keep " + itemName + " far away from me! Not my cup of tea at all.");
    }
    std::uniform_int_distribution<size_t> d(0, pool.size() - 1);
    return pool[d(rng)];
}

// ============================================================================
// INTERACTIVE [T] DIALOGUE CHOICES / DECISIONS ENGINE
// ============================================================================
enum class ChoicePrefTag : uint32_t {
    None         = 0,
    CozyHearth   = 1u << 0, // Farmers, Bakers, Caring, Gentle, Shy, Commoner
    GrandNoble   = 1u << 1, // Nobility, Royalty, Gentry, Proud, Dramatic
    BoldAction   = 1u << 2, // Soldiers, Malroth, Brave, Adventurous, Energetic
    QuietStudy   = 1u << 3, // Bookish, Clerics, Scholars, Magus, Stoic, Shy
    PlayfulChaos = 1u << 4, // Mischievous, Goofy, Cheeky, Entertainers, Bartenders
    CraftWork    = 1u << 5, // Diligent, Miners, Craftsmen, Merchants, Farmers
    MonsterKind  = 1u << 6, // Monster NPCs, Gentle, Caring, Dreamy, Curious
    RomanticWarm = 1u << 7, // Dreamy, Gentle, Caring, Dramatic, Shy (high hearts)
    StrictOrder  = 1u << 8, // Stoic, Diligent, Knight, Royalty, Proud
};

inline uint32_t operator|(ChoicePrefTag a, ChoicePrefTag b) {
    return static_cast<uint32_t>(a) | static_cast<uint32_t>(b);
}
inline uint32_t operator|(uint32_t a, ChoicePrefTag b) {
    return a | static_cast<uint32_t>(b);
}
inline uint32_t& operator|=(uint32_t& a, ChoicePrefTag b) {
    a |= static_cast<uint32_t>(b);
    return a;
}

struct InteractiveChoiceScenario {
    int         id;
    int         minAffinity;     // Minimum playerAffinity to appear (-100 = anytime)
    bool        romanceOnly;     // Only for opposite-sex Adult/Elder/Monster romance-eligible NPCs
    const char* promptText;
    const char* choiceALabel;    // [Y]
    const char* choiceBLabel;    // [N]
    uint32_t    tagsA;
    uint32_t    tagsB;
    const char* replyALike;
    const char* replyADislike;
    const char* replyBLike;
    const char* replyBDislike;
    const char* topicLabel;      // Short tag for memories (e.g. "village design", "banquet plans")
};

inline const std::vector<InteractiveChoiceScenario>& GetInteractiveScenarios() {
    using T = ChoicePrefTag;
    static const std::vector<InteractiveChoiceScenario> kScenarios = {
        { 1, -100, false,
          "Hey, if we expand the town next, what do you think we should build first?",
          "A cozy bakery & garden", "A towering stone castle",
          T::CozyHearth | T::CraftWork | T::MonsterKind,
          T::GrandNoble | T::BoldAction | T::StrictOrder,
          "Yes! Warm hearths and green gardens make a village feel truly alive!",
          "A bakery? Hmm, I was hoping for something a little grander and more impressive...",
          "Now you're talking! A grand castle will show the whole world what we can achieve!",
          "A huge stone fortress? That sounds a bit cold and stiff compared to a cozy town...",
          "town planning" },

        { 2, -100, false,
          "A wandering merchant offered us a mystery crate for cheap. What should we do?",
          "Take the gamble & buy it!", "Inspect every detail first",
          T::PlayfulChaos | T::BoldAction | T::RomanticWarm,
          T::QuietStudy | T::CraftWork | T::StrictOrder,
          "Haha, I like your spirit! Half the fun of life is taking a bold chance!",
          "Buying blind? That sounds terribly reckless -- we could end up with a crate of rocks!",
          "Smart call! Careful planning always beats leaving things to dumb luck.",
          "Aw, come on! Where's your sense of adventure? You're way too cautious!",
          "the mystery crate" },

        { 3, -100, false,
          "Tonight feels special! How should the whole village celebrate after work?",
          "Throw a loud feast & music!", "Share quiet tea under the stars",
          T::PlayfulChaos | T::BoldAction | T::GrandNoble,
          T::QuietStudy | T::CozyHearth | T::MonsterKind,
          "Oh, count me in! Music, laughter, and dancing until sunrise -- that's my kind of night!",
          "Ugh, loud crowds give me a headache... I'd much rather have a peaceful evening.",
          "That sounds genuinely wonderful. Quiet company beneath the stars beats any noisy party.",
          "Just sitting around drinking tea? Come on, live a little! Let's make some noise!",
          "evening plans" },

        { 4, -100, false,
          "If a friendly monster wanders up to our village gate asking to farm beside us, what's your call?",
          "Welcome them with open arms!", "Keep a cautious guard up",
          T::MonsterKind | T::CozyHearth | T::PlayfulChaos,
          T::StrictOrder | T::BoldAction | T::GrandNoble,
          "You have such a big heart! Kindness matters far more than whether someone has horns or fur!",
          "Just let any monster stroll right in? That's asking for trouble if you ask me...",
          "Sensible! Protecting our neighbors comes first -- trust has to be earned carefully.",
          "Oh... I hate seeing gentle creatures turned away before they even get a chance...",
          "welcoming monsters" },

        { 5, -100, false,
          "Quick debate! What truly makes a leader worthy of respect on this island?",
          "Royal grace & noble order", "Rolling up sleeves in the mud",
          T::GrandNoble | T::StrictOrder | T::QuietStudy,
          T::CozyHearth | T::CraftWork | T::BoldAction,
          "Precisely! Dignity, poise, and clear leadership inspire everyone to rise higher!",
          "All that pomp and polish feels empty if a leader won't share the hard work...",
          "Haha, agreed! Give me someone with dirt on their boots and a hammer in hand any day!",
          "Hmph! Anyone can get muddy, yet true governance takes refinement and vision.",
          "leadership ideals" },

        { 6, -100, false,
          "Suppose we discover an uncharted island tomorrow. What's the very first thing you'd do?",
          "Charge straight for the peaks!", "Map the shore & study the flora",
          T::BoldAction | T::PlayfulChaos,
          T::QuietStudy | T::CraftWork | T::MonsterKind,
          "YES! Race you to the highest cliff! Nothing beats the thrill of diving right in!",
          "Charging in without even checking the terrain? That's how folks tumble into ravines!",
          "Exactly my style! Understanding the soil, plants, and landmarks comes first.",
          "Boring! By the time you finish sketching your map, all the fun will be over!",
          "exploring new islands" },

        { 7, -100, false,
          "Dinner debate! If you could only eat one meal for the rest of the week, what's your pick?",
          "Sizzling Steak & hearty stew", "Sweet Fruit Pie & fresh bread",
          T::BoldAction | T::CraftWork | T::StrictOrder,
          T::CozyHearth | T::GrandNoble | T::PlayfulChaos,
          "Now that's proper fuel for a hard day's work! Nothing beats a sizzling hearty meal!",
          "Heavy meat every single night? My poor stomach would revolt by Tuesday!",
          "Ooh, heavenly! Warm baked bread and sweet fruit pie could solve half the world's troubles!",
          "Sweets for dinner all week?! You'll run out of steam before noon!",
          "favorite foods" },

        { 8, -100, false,
          "Someone accidentally stacked three barrels sideways in the plaza as a joke. How do you react?",
          "Laugh & add a fourth barrel!", "Neatly tidy them right back up",
          T::PlayfulChaos | T::BoldAction,
          T::StrictOrder | T::CraftWork | T::QuietStudy,
          "Haha! Now that's the right attitude! A village needs a few laughs to stay lively!",
          "Seriously? Encouraging messes just makes extra chores for everybody else...",
          "Thank goodness someone respects a tidy town square! Order keeps everything running smoothly.",
          "Aw, don't be such a stick-in-the-mud! A tiny bit of silliness never hurt anyone!",
          "the plaza prank" },

        { 9, -100, false,
          "If we hold a grand tournament on the island, which contest should headline the festival?",
          "A daring sparring duel!", "A grand baking & craft fair!",
          T::BoldAction | T::GrandNoble | T::StrictOrder,
          T::CozyHearth | T::CraftWork | T::MonsterKind,
          "Oh, absolutely! Nothing gets the blood pumping like testing skill and courage in the arena!",
          "People whacking each other with swords for fun? I'd rather watch literally anything else...",
          "Yes! Showing off fresh loaves, crafts, and harvests brings the whole town together!",
          "A baking contest? Come on, where's the action and glory in that?!",
          "the town festival" },

        { 10, -100, false,
          "Be honest with me -- do you prefer crisp early mornings or peaceful midnight skies?",
          "Up at dawn to greet the sun!", "Late nights under quiet stars",
          T::CraftWork | T::BoldAction | T::StrictOrder,
          T::QuietStudy | T::RomanticWarm | T::PlayfulChaos,
          "Same here! Nothing beats fresh dawn air and getting a jump on the whole day!",
          "Ugh, sunrise is way too early... I barely remember my own name before breakfast!",
          "Yes! Everything feels magical and calm once the stars come out and the town quiets down.",
          "Staying up half the night? You'll sleep right through the best part of the morning!",
          "morning vs night" },

        { 11, -100, false,
          "What's the secret to making a small settlement grow into a legendary kingdom?",
          "Honest trade & hard labor", "Art, music & noble heritage",
          T::CraftWork | T::CozyHearth | T::StrictOrder,
          T::GrandNoble | T::PlayfulChaos | T::RomanticWarm,
          "Spot on! Strong roofs, full granaries, and steady hands build things that last!",
          "All work and no beauty? A town needs soul and splendor too, you know!",
          "Exactly! Stories, songs, and grand traditions are what make a realm unforgettable!",
          "Songs won't harvest the wheat or mend a leaky roof when a storm rolls in...",
          "building a kingdom" },

        { 12, -100, false,
          "If we're caught in a sudden downpour far from town, what's our move?",
          "Splash through & laugh it off!", "Shelter dry & plan our route",
          T::PlayfulChaos | T::BoldAction | T::MonsterKind,
          T::QuietStudy | T::GrandNoble | T::StrictOrder,
          "Haha, yes! A little rain just makes the adventure twice as memorable!",
          "Soaking my clothes and catching a chill on purpose? Hard pass!",
          "Wise choice! Waiting out the squall with dry boots and a clear plan is much smarter.",
          "Playing it safe in a drizzle? Come on, we're not made of sugar!",
          "a rainy day" },

        { 13, -100, false,
          "Suppose the village treasury gets a big windfall of gold. Where should it go?",
          "Build a grand library & hall", "Host a free feast for all!",
          T::QuietStudy | T::GrandNoble | T::StrictOrder,
          T::CozyHearth | T::PlayfulChaos | T::BoldAction,
          "Brilliant! A magnificent hall of learning will bless generations to come!",
          "Books and marble halls when everyone could be celebrating? A little stuffy, don't you think?",
          "Oh, I love that! Sharing joy and warm meals with every single villager is priceless!",
          "Spending the entire treasury on one party? That's hardly thinking about tomorrow...",
          "the village treasury" },

        { 14, -100, false,
          "When you look at an empty meadow, what's the very first thing you picture?",
          "Golden rows of thriving crops", "A grand plaza with banners",
          T::CozyHearth | T::CraftWork | T::MonsterKind,
          T::GrandNoble | T::BoldAction | T::PlayfulChaos,
          "Yes! Watching bare earth bloom with food and flowers is pure magic!",
          "More fields? Sometimes a meadow deserves a little majesty and flair!",
          "Ooh, I can already picture the banners waving in the breeze! Magnificent!",
          "Paving over rich fertile soil? That breaks my heart a little...",
          "the open meadow" },

        { 15, -100, false,
          "If someone in town starts spreading wild gossip about noble titles, how should we handle it?",
          "Turn it into a funny joke!", "Address it with calm dignity",
          T::PlayfulChaos | T::BoldAction,
          T::GrandNoble | T::QuietStudy | T::StrictOrder,
          "Haha, perfect! Nothing deflates silly rumors faster than laughing right along with them!",
          "Joking about honor and reputation? Some matters deserve proper respect!",
          "Very well put. Calm grace and honesty always outlast idle whispers.",
          "Too serious! If you get all stiff about gossip, people only whisper louder!",
          "village rumors" },

        { 16, -100, false,
          "Quick question -- if you had a free afternoon with zero chores, how would you spend it?",
          "Training or hiking the hills!", "Napping or reading in the sun",
          T::BoldAction | T::CraftWork,
          T::QuietStudy | T::CozyHearth | T::RomanticWarm,
          "Yes! Fresh air, high cliffs, and getting the heart racing -- best afternoon ever!",
          "Spending a day off working up a sweat? You and I have very different ideas of relaxing!",
          "Pure bliss! A warm patch of sunlight and zero hurry is what life is all about.",
          "Sitting still all afternoon?! I'd start climbing the walls after ten minutes!",
          "a free afternoon" },

        // ---- DEEPER FRIENDSHIP & ROMANTIC HEART-TO-HEART CHOICES (unlocked at 30+ affinity / 3+ Hearts!) ----
        { 17, 30, true,
          "Can I ask you something a little personal? What do you value most in someone close to you?",
          "A warm, gentle heart", "Bold spirit & fearless loyalty",
          T::CozyHearth | T::QuietStudy | T::RomanticWarm | T::MonsterKind,
          T::BoldAction | T::GrandNoble | T::PlayfulChaos,
          "Oh... hearing you say that makes my chest feel all warm. Kindness really is everything.",
          "That's sweet, though I secretly love someone with a bit more fire and spark!",
          "Yes! Someone who stands fearlessly beside you through any storm -- that's unforgettable!",
          "A bit intense for me... I usually feel safest with someone calm and gentle.",
          "matters of the heart" },

        { 18, 35, true,
          "The sunset looks amazing tonight... want to walk down by the shore together for a bit?",
          "I'd love nothing more!", "Maybe another time -- busy",
          T::RomanticWarm | T::CozyHearth | T::GrandNoble | T::BoldAction | T::PlayfulChaos | T::QuietStudy | T::CraftWork | T::MonsterKind | T::StrictOrder,
          0u,
          "Really?! Hehe, come on then! Everything on this island shines brighter when you're beside me.",
          "Oh... well, thanks anyway.",
          "Fair enough, work calls I suppose...",
          "Oh... right, of course you're busy. Sorry for asking...",
          "a sunset walk" },

        { 19, 45, true,
          "Sometimes I imagine what our life here will look like years from now. What do you picture?",
          "A cozy home full of family!", "Grand adventures side by side!",
          T::CozyHearth | T::RomanticWarm | T::CraftWork | T::MonsterKind,
          T::BoldAction | T::PlayfulChaos | T::GrandNoble,
          "A warm home filled with laughter and little footsteps... oh, that sounds like a dream come true!",
          "Settling down so soon? I still want to chase a few wild horizons first!",
          "Exploring the whole world together without ever slowing down -- sign me up!",
          "Always wandering? I was hoping we'd build a quiet, cozy nest right here...",
          "our future dreams" },

        { 20, 55, true,
          "Wait -- don't laugh! If I baked or crafted something special just for you, what would make you smile?",
          "Anything made by your hands!", "Only your finest masterpiece!",
          T::CozyHearth | T::RomanticWarm | T::QuietStudy | T::MonsterKind | T::CraftWork,
          T::GrandNoble | T::BoldAction | T::PlayfulChaos | T::StrictOrder,
          "Aww, stop -- you're making me blush! Wait until you see what I make for you next!",
          "Flattery! Come on, challenge me a little so I can impress you!",
          "Ha! Challenge accepted! I'll pour every ounce of my pride into dazzling you!",
          "Whoa, no pressure or anything... now I'm nervous I'll mess it up!",
          "a special keepsake" },

        { 21, 60, true,
          "Be honest with me... do you think our paths crossing on this island was fate?",
          "I'm so glad I found you!", "Just lucky timing, I guess",
          T::RomanticWarm | T::CozyHearth | T::GrandNoble | T::BoldAction | T::QuietStudy | T::MonsterKind | T::PlayfulChaos | T::CraftWork | T::StrictOrder,
          0u,
          "My heart is racing... meeting you truly is the best thing that ever happened to me.",
          "Hehe, glad to hear it.",
          "Heh, lucky timing works too I guess...",
          "Oh... 'just lucky timing', huh? Ouch, that stung a little more than I expected...",
          "how we met" },

        { 22, -100, false,
          "If you could grant every villager one magical talent, which would you pick?",
          "Making any barren soil bloom!", "Forging unbreakable armor!",
          T::CozyHearth | T::MonsterKind | T::QuietStudy | T::RomanticWarm,
          T::BoldAction | T::CraftWork | T::StrictOrder | T::GrandNoble,
          "Oh, imagine the whole world turning green with flowers and harvests! That's true magic!",
          "Pretty flowers are nice, though sturdy steel keeps everyone alive when monsters strike!",
          "Now that's practical! Unbreakable gear would keep our whole realm safe forever!",
          "Always thinking about fighting... I'd rather grow life than forge weapons.",
          "magical talents" },

        { 23, -100, false,
          "I'm thinking of trying a brand-new hobby in my spare time. What should I pick up?",
          "Painting & playing music!", "Woodworking & masonry!",
          T::PlayfulChaos | T::GrandNoble | T::RomanticWarm | T::QuietStudy,
          T::CraftWork | T::CozyHearth | T::BoldAction | T::StrictOrder,
          "Ooh, yes! Expressing the heart through art and melodies sounds downright inspiring!",
          "Me with a paintbrush? I'd probably spill paint on my nose in five seconds flat!",
          "Good call! Building something solid with your own two hands feels amazing!",
          "More hammering after a whole day of chores? I was hoping for something a little breezier!",
          "a new hobby" },

        { 24, -100, false,
          "Say a traveler asks what makes this island better than anywhere else. What do you tell them?",
          "The warmth of our neighbors!", "Our grand buildings & glory!",
          T::CozyHearth | T::MonsterKind | T::RomanticWarm | T::QuietStudy,
          T::GrandNoble | T::BoldAction | T::CraftWork | T::StrictOrder,
          "That's the truth right there! A town is only as wonderful as the folks who care for each other.",
          "Warmth is lovely, though don't undersell our magnificent architecture and triumphs!",
          "Darn right! Wait until visitors lay eyes on what we've raised from nothing!",
          "Buildings are great, yet it's the people inside them who really matter most to me...",
          "what makes home special" },

        // ---- EXPANDED HERITAGE, CLASS, CALLING, AGE & HYBRID CHOICE SCENARIOS (25..34) ----
        { 25, -100, false,
          "Some travelers look surprised seeing humans and monster-kin sharing one village. What do you say to them?",
          "Our mixed roots make us stronger!", "Tradition takes time to adjust",
          T::MonsterKind | T::CozyHearth | T::RomanticWarm | T::PlayfulChaos,
          T::StrictOrder | T::GrandNoble | T::QuietStudy,
          "Exactly! Humans, monsters, and hybrid children growing up side by side is the proudest thing we've built!",
          "Hmph, easy to say -- still, old habits and proper boundaries exist for a reason.",
          "Fair point! Respecting everyone's pace helps both sides build lasting trust.",
          "Wait around for outsiders to approve of who we are? No way -- family is family!",
          "monster-human harmony" },

        { 26, -100, false,
          "Think about the kids growing up in this town right now. What lesson matters most to teach them?",
          "Follow their heart & curiosity!", "Master their family's craft!",
          T::PlayfulChaos | T::RomanticWarm | T::MonsterKind | T::BoldAction,
          T::CraftWork | T::StrictOrder | T::GrandNoble | T::QuietStudy,
          "Yes! Let the young ones dream big and discover who they're meant to be!",
          "Letting kids drift without discipline? A sturdy trade is what keeps a roof overhead!",
          "Spoken like true wisdom! Passing down skill and pride from parent to child builds a legacy!",
          "Aw, let the kids breathe a little! Not everyone wants the exact same chores as their folks!",
          "raising the next generation" },

        { 27, -100, false,
          "If a humble villager gets granted a noble title by the Builder, how should they act?",
          "Stay humble & keep helping out!", "Embrace royal grace & majesty!",
          T::CozyHearth | T::CraftWork | T::MonsterKind | T::PlayfulChaos,
          T::GrandNoble | T::StrictOrder | T::BoldAction,
          "Haha, yes! A title should never make someone too fancy to share a warm stew with neighbors!",
          "What's the point of a ducal crest if you don't carry yourself with proper grandeur?!",
          "Hear, hear! Nobility is an honor -- wearing it with poise inspires the whole realm!",
          "Ugh, please don't turn into one of those stuffy snobs who forgets where they came from!",
          "nobility and humility" },

        { 28, -100, false,
          "When we're all gray-haired elders looking back on these days, what memory will shine brightest?",
          "Quiet laughs around the hearth", "The battles & grand triumphs!",
          T::CozyHearth | T::QuietStudy | T::RomanticWarm | T::MonsterKind,
          T::BoldAction | T::GrandNoble | T::PlayfulChaos | T::StrictOrder,
          "Oh, that warms my heart... the gentle everyday moments with loved ones are the real treasure.",
          "Quiet evenings are nice, yet give me a legendary tale that makes the grandkids gasp!",
          "YES! Imagine telling the next generation how we conquered every trial side by side!",
          "All that fighting and noise? By the time I'm old, I just want peace and warm bread!",
          "growing old together" },

        { 29, -100, false,
          "Suppose someone invents a wild new recipe mixing human cooking with magical island herbs. Would you try it?",
          "First in line -- hand me a fork!", "Let someone else test it first...",
          T::MonsterKind | T::PlayfulChaos | T::BoldAction | T::CozyHearth,
          T::StrictOrder | T::QuietStudy | T::GrandNoble,
          "Haha, that's the spirit! Magic herbs and bold flavors are how legendary dishes are born!",
          "You're braver than I am -- what if my hair turns bright purple after one spoonful?!",
          "Haha, wise caution! Always check the ingredients before diving mouth-first into mystery stew!",
          "Aw, where's your sense of culinary adventure?! Live a little!",
          "magical cooking" },

        { 30, -100, false,
          "If you had to choose one banner symbol to fly above our town hall forever, what would you pick?",
          "A golden crown & crossed swords", "A blooming tree & warm hearth",
          T::GrandNoble | T::BoldAction | T::StrictOrder,
          T::CozyHearth | T::CraftWork | T::MonsterKind | T::QuietStudy,
          "Magnificent! Strength, honor, and sovereignty shining high against the sky!",
          "Crowns and swords feel a bit fierce for a peaceful home we built together...",
          "Oh, I love that! Growing life and welcoming warmth -- that captures our village's soul!",
          "A tree? Lovely, sure, yet a little royal steel lets travelers know we mean business!",
          "our town banner" },

        { 31, -100, false,
          "Quick question -- if you notice a neighbor struggling quietly with their chores, what's the best move?",
          "Jump right in & help them finish!", "Teach them a smarter trick!",
          T::CozyHearth | T::MonsterKind | T::RomanticWarm | T::BoldAction,
          T::QuietStudy | T::CraftWork | T::StrictOrder | T::GrandNoble,
          "That's what true community is! Sometimes a helping hand means more than any lecture.",
          "Doing it for them every time won't help them grow -- better to share the craft properly!",
          "Clever! Show someone the right technique once and they'll stand proud on their own forever!",
          "Hmm, sometimes when someone's tired they just want a friend beside them, not a lesson...",
          "helping neighbors" },

        { 32, -100, false,
          "Tell me honestly -- do you believe old island legends about ancient spirits watching over builders?",
          "Yes! Magic lives in every stone", "I trust sweat & sturdy hammers!",
          T::MonsterKind | T::QuietStudy | T::RomanticWarm | T::PlayfulChaos,
          T::CraftWork | T::StrictOrder | T::BoldAction,
          "Oh, I feel it too! There's a quiet wonder in these islands that science alone can't explain.",
          "Spirits are great for campfire stories, yet it's calloused hands that actually stack the blocks!",
          "Darn right! Hard work, solid plans, and reliable tools never let a builder down!",
          "Aww, don't be so practical -- a little wonder makes every sunrise twice as magical!",
          "island legends" },

        { 33, 40, true,
          "Be honest... if we ever start a big bustling family here, what kind of home do you dream of?",
          "A grand noble estate & garden!", "A snug cottage full of warmth!",
          T::GrandNoble | T::BoldAction | T::PlayfulChaos,
          T::CozyHearth | T::QuietStudy | T::RomanticWarm | T::MonsterKind | T::CraftWork,
          "Ooh, sweeping halls, blooming courtyards, and laughter echoing through every room -- I can see it now!",
          "A giant manor? That sounds a bit echoey -- I'd rather keep everyone close by one cozy fireplace!",
          "Oh, my heart just melted... a warm little cottage filled with love and the smell of fresh bread!",
          "A tiny cottage? Come on, with YOUR building skills we can dream a little bigger than that!",
          "our dream home" },

        { 34, 50, true,
          "People in town keep teasing me because I always light up whenever you walk by... do you mind?",
          "Let them talk -- you're special!", "Haha, let's keep 'em guessing!",
          T::RomanticWarm | T::CozyHearth | T::GrandNoble | T::BoldAction | T::MonsterKind | T::StrictOrder,
          T::PlayfulChaos | T::QuietStudy | T::CraftWork,
          "Oh!! Hearing you say that right to my face... now I'm blushing twice as hard!",
          "H-hey, don't tease me when I'm already embarrassed!",
          "Hehe, deal! Watching the whole town try to figure us out is half the fun!",
          "Wait -- are you shy about being seen with me, or just messing around...?",
          "town teasing" },

        // ---- LIVING-WORLD SLICE-OF-LIFE, MOOD, TRAVEL & DEEP BOND SCENARIOS (35..54) ----
        { 35, -100, false,
          "Be honest -- when you wake up in a grumpy mood, what fixes your day faster?",
          "A piping hot meal & quiet tea", "Smashing blocks & getting moving!",
          T::CozyHearth | T::QuietStudy | T::RomanticWarm | T::MonsterKind,
          T::BoldAction | T::PlayfulChaos | T::CraftWork,
          "Yes! Nothing melts away a rough morning faster than warm soup and five peaceful minutes.",
          "Sitting around sipping tea while I'm annoyed? That just gives me more time to stew!",
          "Exactly! Nothing shakes off a bad mood like swinging a tool and working up a sweat!",
          "Hard labor before I've even had breakfast? That sounds like a fast track to staying grumpy!",
          "bad-day remedies" },

        { 36, -100, false,
          "If a big flock of friendly slimes wanted to move into our town square, what would you do?",
          "Build them a tiny slime park!", "Politely show them the meadows",
          T::MonsterKind | T::PlayfulChaos | T::CozyHearth | T::RomanticWarm,
          T::StrictOrder | T::GrandNoble | T::CraftWork,
          "Haha, yes! Imagine tiny slime slides and bouncing contests right in the middle of town!",
          "Slime goo all over the clean flagstones?! Please tell me you're joking!",
          "Smart compromise -- plenty of soft grass for them out in the meadows, and tidy walkways for us.",
          "Aw, come on! Watching little slimes hop past the bakery would brighten everyone's morning!",
          "slimes in town" },

        { 37, -100, false,
          "Suppose you find a mysterious locked chest washed up on the beach after a storm. What's your move?",
          "Smash it open right away!", "Bring it to town & inspect it",
          T::BoldAction | T::PlayfulChaos,
          T::QuietStudy | T::CraftWork | T::StrictOrder | T::GrandNoble,
          "Haha, yes! Why wait when there could be shiny gold or a cool relic sitting right inside?!",
          "Smashing a mystery chest blind?! What if it's booby-trapped or full of fragile glassware?!",
          "Wise move! Taking a careful look with good light and proper tools beats springing a trap.",
          "Where's your sense of thrill?! Half the fun of beachcombing is popping the lid on the spot!",
          "the washed-up chest" },

        { 38, -100, false,
          "Which kind of island weather do you secretly enjoy the most?",
          "Crisp snow & roaring fireplaces", "Warm sunlit breezes & blooming fields",
          T::QuietStudy | T::StrictOrder | T::GrandNoble | T::BoldAction,
          T::CozyHearth | T::MonsterKind | T::RomanticWarm | T::PlayfulChaos,
          "Ooh, yes! Nothing feels sharper or more dramatic than chilly air outside and a blazing hearth inside.",
          "Freezing my fingers off in snowbanks? No thanks, keep the sunshine coming!",
          "Pure bliss! Warm grass, bright blue skies, and a gentle breeze off the ocean can't be beat.",
          "Endless sunshine gets a little sleepy after a while -- give me crisp brisk air any day!",
          "favorite weather" },

        { 39, -100, false,
          "Quick confession -- do you ever stay up way past midnight finishing just one more room?",
          "Guilty! Inspiration never sleeps", "Never -- a solid night's rest first",
          T::PlayfulChaos | T::BoldAction | T::CraftWork | T::RomanticWarm,
          T::StrictOrder | T::QuietStudy | T::CozyHearth | T::GrandNoble,
          "Haha, I knew it! Whenever I hear hammering at 2 AM, I always smile knowing you're in the zone!",
          "Wait, seriously?! You're going to pass out on a stack of floorboards one of these nights!",
          "Good for you! A sharp mind and steady hands always beat sloppy midnight carpentry.",
          "Aw, sometimes the best ideas only strike when the whole town is quiet under the stars!",
          "midnight building" },

        { 40, -100, false,
          "If we set up a town music night every week, what vibe should we go for?",
          "Wild dancing & lively tavern tunes!", "Soft ballads under lantern light",
          T::PlayfulChaos | T::BoldAction | T::GrandNoble,
          T::CozyHearth | T::QuietStudy | T::RomanticWarm | T::MonsterKind,
          "YES! Get everyone clapping, stomping, and laughing until the rafters shake!",
          "My poor ears would be ringing for three days straight... I prefer something gentler.",
          "Oh, that sounds heavenly -- gentle melodies drifting beneath glowing lanterns and starry skies.",
          "Slow lullabies at a party?! Half the village would fall asleep in their chairs!",
          "music night" },

        { 41, -100, false,
          "Suppose two neighbors are stubbornly arguing over where a fence should go. How do you settle it?",
          "Build them BOTH better fences!", "Sit them down over warm soup",
          T::BoldAction | T::CraftWork | T::GrandNoble | T::PlayfulChaos,
          T::CozyHearth | T::QuietStudy | T::MonsterKind | T::RomanticWarm,
          "Haha, spoken like a true Builder! Hard to stay mad when everyone walks away with an upgrade!",
          "Throwing more timber at a squabble won't teach anyone to talk things out properly...",
          "So wise! Nobody stays grumpy for long once they're sharing warm bread across the same table.",
          "A long talk over soup? By the time they finish debating, sunset will have come and gone!",
          "neighbor squabbles" },

        { 42, -100, false,
          "If a famous bard arrived to write an epic song about you, what should the chorus be about?",
          "Courage & smashing dark foes!", "Kindness & homes built with love!",
          T::BoldAction | T::GrandNoble | T::StrictOrder,
          T::CozyHearth | T::MonsterKind | T::RomanticWarm | T::QuietStudy,
          "Darn right! A booming heroic anthem that makes every traveler's hair stand on end!",
          "Only singing about battles misses the whole heart of what makes our village special...",
          "Oh, that gives me chills... a song about turning ruins into warm homes will last forever!",
          "A sweet folk tune? Come on, throw in at least ONE verse about clobbering a giant monster!",
          "a bard's ballad" },

        { 43, -100, false,
          "Be honest -- when someone burns dinner in the kitchen, what's the proper reaction?",
          "Laugh it off & eat it anyway!", "Politely rescue the next batch",
          T::PlayfulChaos | T::CozyHearth | T::BoldAction | T::MonsterKind,
          T::GrandNoble | T::StrictOrder | T::CraftWork | T::QuietStudy,
          "Haha, that's the spirit! Crispy edges just add character -- plus nobody feels embarrassed!",
          "Eat charred mystery stew just to be polite? My poor taste buds would stage a rebellion!",
          "Classy and practical! Helping fix the next pot saves everyone's supper and teaches a trick too.",
          "Taking over their stove might hurt their pride -- sometimes a good laugh is all that's needed!",
          "kitchen mishaps" },

        { 44, -100, false,
          "If we sailed out to a brand-new Buildertopia tomorrow, what kind of town would you design?",
          "A grand royal capital by the sea!", "A snug forest village hidden in trees",
          T::GrandNoble | T::BoldAction | T::StrictOrder,
          T::CozyHearth | T::MonsterKind | T::QuietStudy | T::RomanticWarm,
          "Magnificent! Sweeping marble piers, banners in the sea breeze, and spires visible for miles!",
          "Huge stone plazas feel a bit grand for me -- I'd miss the quiet rustle of leaves right outside.",
          "Oh, imagine cozy cottages tucked beneath shady branches and glowing lanterns along mossy paths!",
          "Hiding a whole town in the woods? Come on, show off your architectural genius to the skyline!",
          "dream Buildertopia" },

        { 45, -100, false,
          "Do you think keeping a tiny journal of everyday village moments is worth the trouble?",
          "Absolutely -- memories are priceless!", "I'd rather live in the moment!",
          T::QuietStudy | T::RomanticWarm | T::CozyHearth | T::GrandNoble,
          T::BoldAction | T::PlayfulChaos | T::CraftWork,
          "Yes! Years from now, flipping back through funny quotes and big milestones will be pure gold!",
          "Writing down every little chore? By the time I finish jotting it down, I could've built a barn!",
          "Ha, fair enough! Why sit behind a desk scribbling when adventure is happening right outside?",
          "Without writing things down, so many sweet little details slip away faster than we realize...",
          "keeping journals" },

        { 46, -100, false,
          "If a traveling merchant offered you either a rare antique crown or a sack of exotic mystery seeds, which wins?",
          "The exotic mystery seeds!", "The gleaming antique crown!",
          T::CozyHearth | T::MonsterKind | T::CraftWork | T::QuietStudy,
          T::GrandNoble | T::PlayfulChaos | T::BoldAction,
          "Ooh, yes! Watching strange new flowers and fruits sprout right out of our soil is way more exciting!",
          "A dusty sack of mystery weeds over royal treasure?! You're way too practical for your own good!",
          "Now that has flair! Imagine displaying a genuine ancient crown right in the center of town!",
          "You can't eat a crown or plant it in the garden -- give me living harvests over shiny trinkets!",
          "crown vs seeds" },

        { 47, -100, false,
          "Quick question -- what makes a room feel truly like home to you?",
          "Warm light & personal keepsakes", "Crisp, spotless order & grand space",
          T::CozyHearth | T::RomanticWarm | T::MonsterKind | T::PlayfulChaos,
          T::StrictOrder | T::GrandNoble | T::CraftWork | T::QuietStudy,
          "Yes! A lived-in table, soft lantern glow, and little treasures from friends beat a museum any day.",
          "Clutter everywhere makes me twitch... give me clean lines and a place for every single item!",
          "Exactly! Stepping into a tidy, spacious hall instantly clears the mind after a long day.",
          "Too spotless feels like nobody actually lives there -- I like a little cozy mess!",
          "what makes a room cozy" },

        { 48, -100, false,
          "Say a shy newcomer just stepped off Captain Brownbeard's boat looking nervous. How do we welcome them?",
          "Throw an instant surprise party!", "Give them a quiet tour & warm meal",
          T::PlayfulChaos | T::BoldAction | T::GrandNoble,
          T::CozyHearth | T::QuietStudy | T::MonsterKind | T::RomanticWarm,
          "Haha, nothing melts away first-day jitters faster than cheering neighbors and a huge cake!",
          "Ambushing a shy stranger with fifty shouting villagers?! They'd sprint straight back onto the boat!",
          "How thoughtful! A friendly walk around town and a hot bowl of soup makes anyone feel safe right away.",
          "A quiet tour is polite, sure, yet a little fanfare shows them right away how lively our town is!",
          "welcoming newcomers" },

        { 49, -100, false,
          "Between crafting shiny new armor and designing a gorgeous garden plaza, which gives you more pride?",
          "A blooming garden plaza!", "Master-forged battle gear!",
          T::CozyHearth | T::MonsterKind | T::RomanticWarm | T::GrandNoble,
          T::BoldAction | T::CraftWork | T::StrictOrder,
          "Oh, definitely! Watching folks gather among flowers and fountains fills the whole island with peace.",
          "Pretty petals won't block a giant troll's club when trouble marches up the road!",
          "Yes! Knowing our defenders walk out wearing rock-solid gear crafted right here feels incredible!",
          "Always bracing for battle... I'd rather spend my days growing beauty everyone can enjoy.",
          "gardens vs armor" },

        { 50, -100, false,
          "If you had to pick one sound that sums up life on this island, what would it be?",
          "The ring of hammers & busy work", "Laughter drifting across the fields",
          T::CraftWork | T::BoldAction | T::StrictOrder,
          T::CozyHearth | T::RomanticWarm | T::PlayfulChaos | T::MonsterKind,
          "Oh, I love that rhythm! Every steady clack of wood and stone sounds like tomorrow taking shape.",
          "Constant hammering gets loud after ten hours -- give me cheerful voices any afternoon!",
          "That right there! Hearing neighbors crack jokes across the fields tells you a town is truly thriving.",
          "Laughter's grand, yet nothing beats the proud chorus of everyone pitching in on a big project!",
          "sounds of the island" },

        // ---- EXTRA ROMANCE & DEEP-BOND CHOICES (51..54) ----
        { 51, 35, true,
          "Random thought... if we ever slipped away from chores for a whole afternoon together, where should we go?",
          "A quiet picnic up on the cliffs!", "Explore a hidden cove by the sea!",
          T::CozyHearth | T::RomanticWarm | T::QuietStudy | T::GrandNoble,
          T::BoldAction | T::PlayfulChaos | T::MonsterKind | T::CraftWork,
          "Watching the clouds and the whole town spread out below while sharing pie with you... yes, please!",
          "Just sitting on a blanket all afternoon? Come on, let's get our boots sandy and find something wild!",
          "Ooh, yes! Splashing along the tide pools and finding a secret spot just for the two of us!",
          "Scrambling over slippery wet rocks on a date? I'd rather stay dry and enjoy the view with you!",
          "our afternoon getaway" },

        { 52, 45, true,
          "Tell me honestly -- what's the very first thing you noticed about me when we started talking?",
          "Your unmistakable spark & energy!", "How genuinely kind your heart is",
          T::BoldAction | T::PlayfulChaos | T::GrandNoble | T::StrictOrder,
          T::CozyHearth | T::RomanticWarm | T::QuietStudy | T::MonsterKind,
          "Haha, wait -- really?! Knowing my energy caught your eye right away makes me grin from ear to ear!",
          "My energy, huh? I guess I was hoping you noticed my softer side too...",
          "Oh... nobody's ever said something that sweet to me without joking around. You're making me blush!",
          "Kind? Aw, sure, though I like to think I've got plenty of fire and flair too!",
          "first impressions" },

        { 53, 55, true,
          "When we look up at the stars tonight, do you ever feel like the whole island gets quieter just for us?",
          "Every time I'm standing beside you", "Haha, I'm usually hunting for ghosts!",
          T::RomanticWarm | T::CozyHearth | T::GrandNoble | T::QuietStudy | T::MonsterKind,
          T::PlayfulChaos | T::BoldAction,
          "Stop saying things like that or my heart is going to leap straight out of my chest!",
          "Smooth line -- a little cheesy, maybe, though I secretly loved it.",
          "Haha, okay, fair -- keeping ghosts off our romantic stargazing spot is pretty heroic too!",
          "Way to ruin a perfectly magical stargazing moment with ghost talk, honestly!",
          "stargazing together" },

        { 54, 65, true,
          "Say we grow old right here on this island together... think we'll still be trading jokes at eighty?",
          "Count on it -- silver hair and all!", "Only if you still save me dessert!",
          T::RomanticWarm | T::CozyHearth | T::QuietStudy | T::MonsterKind | T::StrictOrder | T::GrandNoble,
          T::PlayfulChaos | T::BoldAction | T::CraftWork,
          "Oh... picturing us gray-haired on a porch laughing over all these memories makes me so happy I could cry.",
          "Heh, that's a promise I intend to hold you to!",
          "Haha, deal! Two slices of warm fruit pie every night for the next sixty years -- shake on it!",
          "Seriously, I pour out my heart about growing old together and your first thought is pie?!",
          "growing old together" },

        // ---- SPICY, CHAOTIC, SLACKER & REBEL CHOICES (55..60) ----
        { 55, -100, false,
          "Be brutally honest -- if a neighbor builds a totally hideous, crooked shack, do you tell them to their face?",
          "Roast it mercilessly -- honesty builds character!", "Smile politely and compliment the door!",
          T::BoldAction | T::PlayfulChaos | T::StrictOrder,
          T::CozyHearth | T::RomanticWarm | T::MonsterKind | T::QuietStudy,
          "HAHA! Finally, somebody with a spine! Nothing fixes ugly architecture faster than a ruthless roast!",
          "Whoa, easy there! You're going to make poor folks cry over a slightly crooked roof!",
          "Aw, yes! A little kindness keeps everyone excited to keep improving their craft.",
          "Ugh, you softies are the reason half the barns around here look like lumpy potatoes!",
          "roasting ugly houses" },

        { 56, -100, false,
          "Hypothetically... if someone accidentally launched three chickens off a roof with a spring trap, how mad would you be?",
          "Mad? I'm helping build trap number four!", "Absolutely horrified -- poor chickens!",
          T::PlayfulChaos | T::BoldAction,
          T::CozyHearth | T::MonsterKind | T::StrictOrder | T::QuietStudy | T::GrandNoble,
          "YES!! That is the EXACT chaotic genius this island needs! Grab a wrench -- let's make history!",
          "Are you completely out of your mind?! Keep your contraptions far away from our livestock!",
          "Thank goodness someone here still has common sense! Chickens are friends, not cannonballs!",
          "Booo! Everybody on this island is allergic to legendary backyard science!",
          "chicken launch science" },

        { 57, -100, false,
          "Real talk: is skipping afternoon chores to take a four-hour nap in the sun a crime, or pure genius?",
          "Pure genius -- naps are sacred!", "Total slacking -- chores come first!",
          T::CozyHearth | T::PlayfulChaos | T::RomanticWarm,
          T::CraftWork | T::StrictOrder | T::BoldAction | T::GrandNoble,
          "THANK YOU! Finally somebody who understands that resting horizontally is an elite life skill!",
          "Four hours?! Who's going to harvest the fields while you're snoring in a flowerbed?!",
          "Exactly! Earn your rest with honest sweat first, and the pillow feels twice as sweet later!",
          "Ugh, you sound just like a strict foreman -- my back already hurts just listening to you!",
          "afternoon naps vs chores" },

        { 58, -100, false,
          "If a stuck-up noble posted ten pages of boring town rules on the noticeboard, what's your first move?",
          "Draw a giant mustache on it and break every rule!", "Read it carefully -- order keeps peace!",
          T::PlayfulChaos | T::BoldAction,
          T::StrictOrder | T::GrandNoble | T::QuietStudy | T::CraftWork,
          "BWAHAHA! Now you're speaking my language! Nobody bosses this town around without getting roasted!",
          "Vandalism?! Have you zero respect for civilized governance and public decorum?!",
          "Sensible choice! Clear guidelines stop folks from fighting over tools and bedrooms.",
          "Boring!! Live a little -- half the fun of rules is seeing how fast you can bend them!",
          "town rules rebellion" },

        { 59, -100, false,
          "Quick -- someone ate the last slice of warm pie and left crumbs right by the door. What's your verdict?",
          "Find the thief and roast them in the square!", "Bake two more pies so nobody fights!",
          T::BoldAction | T::StrictOrder | T::PlayfulChaos,
          T::CozyHearth | T::RomanticWarm | T::MonsterKind,
          "Yes! Public justice! You don't mess with a villager's dessert and walk away unroasted!",
          "Goodness, it's just one slice of pie -- no need to start a courtroom trial over pastry!",
          "Ooh, double the pie AND zero drama? Honestly, that might be the smartest plan all week!",
          "Too soft! If you reward pie thieves with MORE pie, they'll clean out the kitchen by sundown!",
          "the great pie theft" },

        { 60, -100, false,
          "Dare time: would you lick a mysterious glowing purple cave mushroom just to see if it tastes like grapes?",
          "Already licking it -- live dangerously!", "Hard pass -- I enjoy being alive!",
          T::PlayfulChaos | T::BoldAction | T::MonsterKind,
          T::StrictOrder | T::QuietStudy | T::GrandNoble | T::CraftWork | T::CozyHearth,
          "WOOHOO!! Zero hesitation! Remind me to always invite you on my worst ideas!",
          "Please do NOT poison yourself in front of me -- I am not dragging you back to bed!",
          "Smart! Basic survival instincts are deeply underrated on an island full of monsters.",
          "Coward! What if it grants laser vision?! You'll never know playing it safe!",
          "glowing mushroom dare" },
    };
    return kScenarios;
}

inline uint32_t ComputeNpcPreferenceMask(
    LifeSimDialogue::Personality pers,
    LifeSimDialogue::ProfessionGroup prof,
    LifeSimDialogue::SocialClass sClass,
    const std::string& callingTitle,
    bool isMonster) {

    using P  = LifeSimDialogue::Personality;
    using PG = LifeSimDialogue::ProfessionGroup;
    using SC = LifeSimDialogue::SocialClass;
    using T  = ChoicePrefTag;

    uint32_t mask = 0;

    // Personality primary affinities (all 28 personalities!)
    switch (pers) {
        case P::Curious:      mask |= T::QuietStudy | T::MonsterKind | T::PlayfulChaos; break;
        case P::Brave:        mask |= T::BoldAction | T::StrictOrder; break;
        case P::Shy:          mask |= T::CozyHearth | T::QuietStudy | T::RomanticWarm; break;
        case P::Mischievous:  mask |= T::PlayfulChaos | T::BoldAction; break;
        case P::Dreamy:       mask |= T::RomanticWarm | T::MonsterKind | T::QuietStudy; break;
        case P::Energetic:    mask |= T::BoldAction | T::PlayfulChaos | T::CraftWork; break;
        case P::Bookish:      mask |= T::QuietStudy | T::StrictOrder; break;
        case P::Gentle:       mask |= T::CozyHearth | T::MonsterKind | T::RomanticWarm; break;
        case P::Dramatic:     mask |= T::GrandNoble | T::PlayfulChaos | T::RomanticWarm; break;
        case P::Cheeky:       mask |= T::PlayfulChaos | T::GrandNoble; break;
        case P::Caring:       mask |= T::CozyHearth | T::MonsterKind | T::RomanticWarm; break;
        case P::Proud:        mask |= T::GrandNoble | T::StrictOrder | T::BoldAction; break;
        case P::Goofy:        mask |= T::PlayfulChaos | T::CozyHearth; break;
        case P::Diligent:     mask |= T::CraftWork | T::StrictOrder | T::CozyHearth; break;
        case P::Stoic:        mask |= T::StrictOrder | T::QuietStudy | T::CraftWork; break;
        case P::Adventurous:  mask |= T::BoldAction | T::PlayfulChaos; break;
        case P::Flamboyant:   mask |= T::GrandNoble | T::PlayfulChaos | T::RomanticWarm; break;
        case P::Fancy:        mask |= T::GrandNoble | T::QuietStudy | T::StrictOrder; break;
        case P::Snobby:       mask |= T::GrandNoble | T::StrictOrder; break;
        case P::Cranky:       mask |= T::StrictOrder | T::CraftWork | T::BoldAction; break;
        case P::Silly:        mask |= T::PlayfulChaos | T::MonsterKind | T::CozyHearth; break;
        case P::Witty:        mask |= T::PlayfulChaos | T::QuietStudy; break;
        case P::Hype:         mask |= T::BoldAction | T::PlayfulChaos | T::CozyHearth; break;
        case P::Eccentric:    mask |= T::MonsterKind | T::QuietStudy | T::PlayfulChaos; break;
        case P::Sassy:        mask |= T::GrandNoble | T::PlayfulChaos | T::BoldAction; break;
        case P::Bubbly:       mask |= T::PlayfulChaos | T::RomanticWarm | T::CozyHearth; break;
        case P::Overdramatic: mask |= T::GrandNoble | T::BoldAction | T::PlayfulChaos; break;
        case P::Whimsical:    mask |= T::MonsterKind | T::RomanticWarm | T::QuietStudy; break;
        case P::Bully:        mask |= T::BoldAction | T::StrictOrder | T::PlayfulChaos; break;
        case P::Chaotic:      mask |= T::PlayfulChaos | T::BoldAction | T::MonsterKind; break;
        case P::Lazy:         mask |= T::CozyHearth | T::PlayfulChaos | T::RomanticWarm; break;
        case P::Rebel:        mask |= T::BoldAction | T::PlayfulChaos; break;
        default: break;
    }

    // Profession / Calling affinities
    if (callingTitle.find("Baker") != std::string::npos || callingTitle.find("Chef") != std::string::npos) {
        mask |= T::CozyHearth | T::CraftWork;
    }
    switch (prof) {
        case PG::Farmer:       mask |= T::CozyHearth | T::CraftWork; break;
        case PG::Soldier:
        case PG::Partner:      mask |= T::BoldAction | T::StrictOrder; break;
        case PG::Merchant:     mask |= T::CraftWork | T::GrandNoble; break;
        case PG::Miner:
        case PG::Craftsman:    mask |= T::CraftWork; break;
        case PG::Bartender:
        case PG::Entertainer:  mask |= T::PlayfulChaos | T::RomanticWarm; break;
        case PG::Cleric:       mask |= T::QuietStudy | T::CozyHearth; break;
        case PG::Sailor:       mask |= T::BoldAction | T::PlayfulChaos; break;
        case PG::Royalty:      mask |= T::GrandNoble | T::StrictOrder; break;
        case PG::MonsterMagus:
        case PG::MonsterAlly:  mask |= T::MonsterKind | T::CozyHearth | T::QuietStudy; break;
        default: break;
    }

    // Social Class affinities
    if (sClass >= SC::Nobility)      mask |= T::GrandNoble | T::StrictOrder;
    else if (sClass == SC::Gentry)   mask |= T::QuietStudy | T::GrandNoble;
    else if (sClass == SC::Knight)   mask |= T::BoldAction | T::StrictOrder;
    else if (sClass == SC::Commoner) mask |= T::CozyHearth | T::CraftWork;

    if (isMonster) mask |= T::MonsterKind;
    return mask;
}

inline int CountBits32(uint32_t x) {
    int c = 0;
    while (x) { c += (x & 1u) ? 1 : 0; x >>= 1; }
    return c;
}

inline const InteractiveChoiceScenario* PickInteractiveChoiceScenario(
    int playerAffinity,
    bool romanceEligible,
    int lastScenarioId,
    std::mt19937& rng) {

    const auto& all = GetInteractiveScenarios();
    std::vector<const InteractiveChoiceScenario*> eligible;
    for (const auto& sc : all) {
        if (sc.id == lastScenarioId) continue;
        if (sc.romanceOnly && !romanceEligible) continue;
        if (playerAffinity < sc.minAffinity) continue;
        eligible.push_back(&sc);
        // Slightly weight romantic scenarios when hearts are warm!
        if (sc.romanceOnly && romanceEligible && playerAffinity >= sc.minAffinity) {
            eligible.push_back(&sc);
        }
    }
    if (eligible.empty()) return &all[0];
    std::uniform_int_distribution<size_t> d(0, eligible.size() - 1);
    return eligible[d(rng)];
}

struct ChoiceEvaluationResult {
    int         affinityDelta = 0;
    int         sentiment     = 0; // +1 liked, 0 neutral, -1 disliked
    std::string replyText;
    std::string memoryText;
};

inline ChoiceEvaluationResult EvaluateInteractiveChoice(
    int scenarioId,
    bool choseA,
    const NpcDialogueProfile& ctx) {

    using P  = LifeSimDialogue::Personality;
    using SC = LifeSimDialogue::SocialClass;

    ChoiceEvaluationResult res;
    const auto& all = GetInteractiveScenarios();
    const InteractiveChoiceScenario* sc = nullptr;
    for (const auto& item : all) {
        if (item.id == scenarioId) { sc = &item; break; }
    }
    if (!sc) return res;

    // Hybrids inherit a natural MonsterKind + CozyHearth resonance in choices too!
    uint32_t npcMask = ComputeNpcPreferenceMask(ctx.personality, ctx.profGroup, ctx.socialClass, ctx.callingTitle, ctx.isMonster || ctx.isHybrid);
    if (ctx.stage == 2) npcMask |= ChoicePrefTag::QuietStudy | ChoicePrefTag::CozyHearth;
    if (ctx.isHybrid)   npcMask |= ChoicePrefTag::MonsterKind;

    const uint32_t pickedTags = choseA ? sc->tagsA : sc->tagsB;
    const uint32_t otherTags  = choseA ? sc->tagsB : sc->tagsA;

    const int matchPicked = CountBits32(npcMask & pickedTags);
    const int matchOther  = CountBits32(npcMask & otherTags);

    const std::string bName = ctx.AddressBuilder();
    const char* choiceLbl   = choseA ? sc->choiceALabel : sc->choiceBLabel;

    if (pickedTags == 0 || (matchPicked == 0 && matchOther > 0)) {
        res.affinityDelta = -7;
        res.sentiment     = -1;
        res.replyText     = choseA ? sc->replyADislike : sc->replyBDislike;
        res.memoryText    = "Disagreed with " + bName + " over " + sc->topicLabel + " (\"" + choiceLbl + "\").";
    } else if (matchPicked >= matchOther && matchPicked >= 2) {
        res.affinityDelta = 10;
        res.sentiment     = 1;
        res.replyText     = choseA ? sc->replyALike : sc->replyBLike;
        res.memoryText    = "Loved talking with " + bName + " about " + sc->topicLabel + " (\"" + choiceLbl + "\")!";
    } else if (matchPicked >= matchOther) {
        res.affinityDelta = 6;
        res.sentiment     = 1;
        res.replyText     = choseA ? sc->replyALike : sc->replyBLike;
        res.memoryText    = "Agreed warmly with " + bName + " about " + sc->topicLabel + ".";
    } else {
        res.affinityDelta = -4;
        res.sentiment     = -1;
        res.replyText     = choseA ? sc->replyADislike : sc->replyBDislike;
        res.memoryText    = "Didn't quite see eye to eye with " + bName + " on " + sc->topicLabel + ".";
    }

    // Add a natural, grammatically smooth closing thought that fits seamlessly after ANY reply!
    std::string tag;
    if (res.sentiment > 0) {
        if (ctx.isStory && ctx.charType == 57)          tag = " Honestly, fam, I'm totally with you on that.";
        else if (ctx.isStory && ctx.charType == 2)      tag = " Aye, that en't half sensible, " + bName + ".";
        else if (ctx.isStory && ctx.charType == 217)    tag = " We are ever so glad you see it the same way.";
        else if (ctx.isHybrid)                          tag = " Speaking as someone with " + ctx.monsterHeritage + " roots, that really means a lot.";
        else if (ctx.isMonster)                         tag = " Wise words that warm even an old monster's heart.";
        else if (ctx.personality == P::Flamboyant)      tag = " You really know how to brighten a conversation, darling.";
        else if (ctx.personality == P::Fancy)           tag = " How refreshing to speak with someone of refined judgment.";
        else if (ctx.personality == P::Snobby)          tag = " I must admit, that was a surprisingly sensible answer, " + bName + ".";
        else if (ctx.personality == P::Cranky)          tag = " Hmph... alright, I'll admit you've got a decent head on your shoulders.";
        else if (ctx.personality == P::Hype)            tag = " Now that's the spirit that gets things done, my friend!";
        else if (ctx.personality == P::Bubbly)          tag = " Seriously, I'm so glad we're on the same wavelength, " + bName + "!";
        else if (ctx.personality == P::Overdramatic)    tag = " Spoken with the heart of a true legend!";
        else if (ctx.personality == P::Whimsical)       tag = " That's the kind of thought that keeps the whole island blooming.";
        else if (ctx.personality == P::Bully)           tag = " Hah! Guess you're not a TOTAL dork after all, " + bName + ".";
        else if (ctx.personality == P::Chaotic)         tag = " YES!! Our combined brain cell is unstoppable, " + bName + "!";
        else if (ctx.personality == P::Lazy)            tag = " Nice... glad we agree so we don't have to waste energy arguing.";
        else if (ctx.personality == P::Rebel)           tag = " Hell yeah! You actually get it, " + bName + "!";
        else if (ctx.stage == 2)                        tag = " Spoken with wisdom well beyond your years, " + bName + ".";
        else if (ctx.socialClass == SC::Royalty)        tag = " Truly a perspective worthy of the crown.";
        else if (ctx.socialClass == SC::Nobility)       tag = " A noble sentiment indeed, " + bName + ".";
        else if (ctx.isBuildersChild)                   tag = " That's why you're the best, " + bName + "!";
        else if (!ctx.callingTitle.empty() && ctx.callingTitle != "Villager")
                                                        tag = " As a " + ctx.callingTitle + ", I couldn't agree more.";
        else if (ctx.personality == P::Shy)             tag = " Hehe... I'm really glad we think alike.";
        else if (ctx.personality == P::Stoic)           tag = " Good answer.";
    } else {
        if (ctx.isStory && ctx.charType == 57)          tag = " Wait, seriously? I dunno about that one, bruh...";
        else if (ctx.isStory && ctx.charType == 217)    tag = " Oh dear... we must politely disagree on that.";
        else if (ctx.isHybrid)                          tag = " Growing up " + ctx.monsterHeritage + " taught me to see it differently.";
        else if (ctx.personality == P::Snobby)          tag = " Clearly we don't share the same standards, " + bName + ".";
        else if (ctx.personality == P::Cranky)          tag = " Tch! Always gotta argue with me, huh, " + bName + "?";
        else if (ctx.personality == P::Sassy)           tag = " Tough take, " + bName + ". Better luck next time.";
        else if (ctx.personality == P::Flamboyant)      tag = " Oh, honey, let's not be quite so drab about it!";
        else if (ctx.personality == P::Bubbly)          tag = " Eh, I'm not really feeling that idea, " + bName + ".";
        else if (ctx.personality == P::Overdramatic)    tag = " Alas, our grand visions clash once again!";
        else if (ctx.personality == P::Bully)           tag = " Ugh, what a loser answer, " + bName + "! Quit wasting my time!";
        else if (ctx.personality == P::Chaotic)         tag = " Booo! Way too sane and boring, " + bName + " -- zero chaos energy!";
        else if (ctx.personality == P::Lazy)            tag = " Ugh, disagreeing takes too much effort... whatever, " + bName + ", I'm gonna go lie down.";
        else if (ctx.personality == P::Rebel)           tag = " Pfft, total conformist answer, " + bName + "! Live a little!";
        else if (ctx.stage == 2)                        tag = " Ah, youth... wait until your hair turns silver like mine.";
        else if (ctx.socialClass >= SC::Nobility)       tag = " Clearly we hold rather different standards, " + bName + ".";
        else if (ctx.personality == P::Dramatic)        tag = " Alas, it seems our ideals are at odds today.";
        else if (ctx.personality == P::Stoic)           tag = " Hmph. We'll agree to disagree.";
    }
    if (!tag.empty()) res.replyText += tag;
    return res;
}

// ============================================================================
// MARRIAGE & PROPOSAL LINES (Richly tailored to Age, Class, Hybrid, Calling & All 16 Personalities!)
// ============================================================================
inline std::string PickNpcProposalPromptLine(
    const NpcDialogueProfile& ctx,
    std::mt19937& rng) {

    using P  = LifeSimDialogue::Personality;
    using SC = LifeSimDialogue::SocialClass;
    const std::string bName = ctx.builderName.empty() ? "Builder" : ctx.builderName;
    std::vector<std::string> pool;

    if (ctx.isMonster) {
        pool.push_back("Hoho... I never dreamed a monster like me could find such love, " + bName + ". Would you do me the greatest honor and marry me?");
        pool.push_back("My old monster heart belongs completely to you, " + bName + ". Will you marry me and prove love knows no bounds?");
    } else if (ctx.isHybrid) {
        pool.push_back("Growing up " + ctx.monsterHeritage + ", I used to wonder where I truly belonged -- until I fell for you, " + bName + ". Will you marry me?");
        pool.push_back("You never once saw my " + ctx.monsterHeritage + " heritage as strange -- only special. " + bName + ", will you marry me?");
    }
    if (ctx.stage == 2) {
        pool.push_back("Even in my golden years, you make my heart flutter like I'm twenty again, " + bName + ". Will you marry me and share peaceful days together?");
    }
    if (ctx.socialClass == SC::Royalty) {
        pool.push_back("Every crown in the world pales beside your smile, " + bName + ". Rule my heart forever -- will you marry me?");
    } else if (ctx.socialClass == SC::Nobility) {
        std::string hStr = !ctx.estateName.empty() ? ("the House of " + ctx.estateName) : "my noble house";
        pool.push_back("Titles and estates mean nothing compared to you, " + bName + ". Join me in " + hStr + " -- will you marry me?");
    } else if (ctx.CallingContains("Baker") || ctx.CallingContains("Chef")) {
        pool.push_back("I want to bake fresh bread for you every morning for the rest of our lives, " + bName + ". Will you marry me?");
    } else if (ctx.profGroup == LifeSimDialogue::ProfessionGroup::Soldier || ctx.socialClass == SC::Knight) {
        pool.push_back("I've sworn oaths to guard this island, " + bName + ", yet the vow I want most is to stand beside you forever. Will you marry me?");
    }
    switch (ctx.personality) {
        case P::Shy:
        case P::Gentle:       pool.push_back("Um, " + bName + "... I've been trying to find the courage to say this for days... I love you. Will you marry me?"); break;
        case P::Brave:
        case P::Proud:        pool.push_back("No more waiting around, " + bName + "! You've completely stolen my heart. Marry me, and let's build a legend together!"); break;
        case P::Dramatic:     pool.push_back("Hark, " + bName + "! Fate itself wove our hearts together upon these shores! Say the word -- will you marry me?!"); break;
        case P::Goofy:
        case P::Energetic:    pool.push_back("Okay, deep breath! " + bName + ", you're my absolute favorite person in the whole world -- WILL YOU MARRY ME?!"); break;
        case P::Bookish:      pool.push_back("I've read a hundred love stories, " + bName + ", yet none compare to ours. Will you write the next chapter with me and marry me?"); break;
        case P::Dreamy:       pool.push_back("Every daydream I've ever had ends with your hand in mine, " + bName + "... will you marry me?"); break;
        case P::Stoic:        pool.push_back("I'm not one for fancy speeches, " + bName + ". I love you, and I want my life beside yours. Will you marry me?"); break;
        case P::Cheeky:
        case P::Mischievous:  pool.push_back("Alright, " + bName + ", stop playing hard to get -- we both know we're meant to be! Marry me already!"); break;
        case P::Flamboyant:   pool.push_back("Oh, darling " + bName + "! You make my whole world sparkle brighter than a thousand spotlights. Marry me, honey, and let's dazzle forever!"); break;
        case P::Fancy:        pool.push_back("My dearest " + bName + ", one seldom encounters a soul so positively exquisite. Will you do me the supreme honor of marrying me?"); break;
        case P::Snobby:       pool.push_back("Ahem. I have concluded that nobody else on this island comes close to my exacting standards, " + bName + ". You may have the honor of marrying me."); break;
        case P::Cranky:       pool.push_back("Look, don't make a big sappy deal out of this, okay? I just... don't want anybody else around but you, " + bName + ". So marry me already!"); break;
        case P::Silly:        pool.push_back("Hey, " + bName + ", want to be co-rulers of our very own goofy family kingdom? Will you marry me?"); break;
        case P::Witty:        pool.push_back("No joke this time, " + bName + " -- you've built a home straight inside my heart. Will you marry me?"); break;
        case P::Hype:         pool.push_back("My love! Together we will build the most legendary marriage in island history, " + bName + "! Will you marry me?!"); break;
        case P::Eccentric:    pool.push_back("Oooooh! " + bName + ", I have collected a thousand rare wonders, yet none shine as brightly as you! Will you marry me?"); break;
        case P::Sassy:        pool.push_back("Honestly, " + bName + ", you'd be completely lost without me anyway -- so let's make it official. Marry me!"); break;
        case P::Bubbly:       pool.push_back("Hey, " + bName + "... like, seriously, I've never felt this way about anyone before. Will you marry me?"); break;
        case P::Overdramatic: pool.push_back("Behold, " + bName + "! My grandest, most invincible plan yet -- winning your hand forever! Will you marry me?!"); break;
        case P::Whimsical:    pool.push_back("My heart beats only for you, " + bName + "! Say yes-yes-yes and marry me under the stars?"); break;
        case P::Bully:        pool.push_back("Listen up, knucklehead! Nobody else on this pathetic island can handle my trash talk except you, " + bName + ". Quit looking dumb and marry me already!"); break;
        case P::Chaotic:      pool.push_back("Hey " + bName + ", wildest idea yet -- let's legally become partners in crime forever and confuse the whole island! WILL YOU MARRY ME?!"); break;
        case P::Lazy:         pool.push_back("Look, " + bName + ", getting up to ask you this took all my energy for the week... so please say yes and marry me so we can go take a nap together."); break;
        case P::Rebel:        pool.push_back("Forget all the mushy fairy-tale rules, " + bName + " -- you're the only one I ever wanna raise hell with for the rest of my life. Marry me!"); break;
        default:              pool.push_back("Wait, " + bName + "... my heart's been pounding all day! I can't imagine life on this island without you. Will you marry me?"); break;
    }
    if (ctx.isStory) {
        if (ctx.charType == 57)       pool = { "Hey, " + bName + "... like, seriously, I'm totally head over heels for you. Will you marry me, fam?" };
        else if (ctx.charType == 14)  pool = { "Ahem! As Empress of Lulutopia, I hereby decree that you, " + bName + ", are the only one worthy to rule beside me! Marry me at once!" };
        else if (ctx.charType == 217) pool = { "Oh, " + bName + "... we have fallen ever so deeply in love with you! Would you do us the joyous honor of marrying us?" };
        else if (ctx.charType == 106) pool = { "Hmph! Don't get the wrong idea, " + bName + " -- it's not like I stayed awake thinking about you! ...Alright, fine! Marry me already!" };
    }
    std::uniform_int_distribution<size_t> d(0, pool.size() - 1);
    return pool[d(rng)];
}

inline std::string PickProposalAcceptedLine(
    const NpcDialogueProfile& ctx,
    std::mt19937& rng) {

    using P  = LifeSimDialogue::Personality;
    using SC = LifeSimDialogue::SocialClass;
    const std::string bName = ctx.builderName.empty() ? "Builder" : ctx.builderName;
    std::vector<std::string> pool;

    if (ctx.isMonster) {
        pool.push_back("You truly mean it, " + bName + "?! Oh, my monster heart is overflowing! I'll cherish every single sunrise as your spouse!");
    } else if (ctx.isHybrid) {
        pool.push_back("YES!! Oh, " + bName + ", marrying someone who loves every part of my " + ctx.monsterHeritage + " heart is a dream come true!");
    }
    if (ctx.stage == 2) {
        pool.push_back("Hahaha, oh " + bName + ", you've made this elder the happiest soul on the island! Yes -- a thousand times yes!");
    }
    if (ctx.socialClass >= SC::Nobility) {
        pool.push_back("I accept with all my heart, " + bName + "! Let every bell across the realm ring for our noble union!");
    }
    switch (ctx.personality) {
        case P::Shy:
        case P::Gentle:       pool.push_back("Oh, " + bName + "... I'm so happy I could cry! Yes, I'll marry you! I've dreamed of this moment!"); break;
        case P::Goofy:
        case P::Energetic:    pool.push_back("WOOHOO! YES!! Wait till everyone in town hears we're getting married, " + bName + "!"); break;
        case P::Dramatic:     pool.push_back("YES!! Let the bards sing of this day forevermore, " + bName + "! My heart is yours!"); break;
        case P::Stoic:        pool.push_back("... Yes. You have my vow, " + bName + ". Together, through anything."); break;
        case P::Bookish:      pool.push_back("Yes, " + bName + "! This is the happiest page in my entire life story!"); break;
        case P::Flamboyant:   pool.push_back("Yes, darling, a thousand times yes! Break out the confetti -- we're going to be the most fabulous couple on the island, " + bName + "!"); break;
        case P::Fancy:        pool.push_back("Oh, how positively divine! Yes, my dearest " + bName + ", I accept with all my heart!"); break;
        case P::Snobby:       pool.push_back("Hmph... well, since you asked so charmingly, " + bName + ", I suppose I simply must say yes! Truly, you're quite fortunate."); break;
        case P::Cranky:       pool.push_back("W-what?! Alright, fine -- yes! Quit grinning like that, " + bName + ", you're making my face turn red!"); break;
        case P::Silly:        pool.push_back("Yes!! Wait until the chickens hear we're getting hitched, " + bName + "!"); break;
        case P::Hype:         pool.push_back("Oh yeah!! Yes, " + bName + "! Our legendary life together starts right now!"); break;
        case P::Sassy:        pool.push_back("About time you asked, " + bName + "! Obviously it's a yes -- now come here!"); break;
        case P::Bubbly:       pool.push_back("Wait, seriously?! Yes!! I'm totally ecstatic right now, " + bName + " -- this is the best day ever!"); break;
        case P::Overdramatic: pool.push_back("Bwahahaha! Yes! Let the heavens applaud our supreme union, " + bName + "!"); break;
        case P::Whimsical:    pool.push_back("Yes-yes-yes!! This is the happiest day of my whole life, " + bName + "!"); break;
        case P::Bully:        pool.push_back("Hah! About time you grew a spine and asked, dork! ...Yeah, obviously I'll marry you, " + bName + ", now quit grinning before I punch your arm!"); break;
        case P::Chaotic:      pool.push_back("WOOHOO!! YES!! Grab the confetti AND three suspicious barrels, " + bName + " -- our wedding is gonna be totally unhinged!"); break;
        case P::Lazy:         pool.push_back("Yes, " + bName + "... best news ever. Now can we skip the long standing-up ceremony and go straight to eating cake in bed?"); break;
        case P::Rebel:        pool.push_back("Aw yeah, YES!! Screw the stuffy traditions, " + bName + " -- we're gonna be the coolest power couple on the whole island!"); break;
        default:              pool.push_back("YES! A thousand times yes, " + bName + "! I promise to stand beside you through every sunrise and build a wonderful life together!"); break;
    }
    if (ctx.isStory && ctx.charType == 57) {
        pool = { "Wait, like, seriously?! Yes!! I'm totally ecstatic right now, " + bName + " -- we're gonna make such an awesome couple!" };
    } else if (ctx.isStory && ctx.charType == 217) {
        pool = { "Oh! Yes, " + bName + ", we accept with all our heart! We have never been so joyful!" };
    }
    std::uniform_int_distribution<size_t> d(0, pool.size() - 1);
    return pool[d(rng)];
}

inline std::string PickProposalTooSoonLine(
    const NpcDialogueProfile& ctx,
    int currentAffinity) {

    using P  = LifeSimDialogue::Personality;
    using SC = LifeSimDialogue::SocialClass;
    const std::string bName = ctx.builderName.empty() ? "Builder" : ctx.builderName;
    char buf[300];
    float hearts = (std::max)(0.0f, static_cast<float>(currentAffinity) / 10.0f);
    if (currentAffinity < 0) {
        snprintf(buf, sizeof(buf),
                 "Marriage?! We're barely getting along right now, %s! Let's patch things up first before talking about forever...",
                 bName.c_str());
    } else if (ctx.socialClass >= SC::Nobility) {
        snprintf(buf, sizeof(buf),
                 "A bold suit, %s! Yet winning a noble heart takes proper courtship first -- talk [T] and bring gifts [U]! (%.1f / 8.0 Hearts)",
                 bName.c_str(), hearts);
    } else if (ctx.isMonster) {
        snprintf(buf, sizeof(buf),
                 "Hoho! Flattered as this old monster is, %s, let's share a few more warm chats [T] and gifts [U] first! (%.1f / 8.0 Hearts)",
                 bName.c_str(), hearts);
    } else if (ctx.isHybrid) {
        snprintf(buf, sizeof(buf),
                 "Whoa, my %s heart isn't quite ready yet, %s! Spend more time chatting [T] and sharing gifts [U] with me! (%.1f / 8.0 Hearts)",
                 ctx.monsterHeritage.c_str(), bName.c_str(), hearts);
    } else if (ctx.personality == P::Shy || ctx.personality == P::Gentle) {
        snprintf(buf, sizeof(buf),
                 "Oh! You're so sweet, %s, though I'd like to get to know you a little better first... (%.1f / 8.0 Hearts -- chat [T] or share gifts [U]!)",
                 bName.c_str(), hearts);
    } else {
        snprintf(buf, sizeof(buf),
                 "Whoa, slow down there, %s! Spend some more time talking [T] and sharing gifts [U] with me first! (%.1f / 8.0 Hearts)",
                 bName.c_str(), hearts);
    }
    return buf;
}

inline std::string PickSpouseSweetLine(
    const NpcDialogueProfile& ctx,
    int daysUntilChild,
    bool reachedCap,
    std::mt19937& rng) {

    using P  = LifeSimDialogue::Personality;
    using SC = LifeSimDialogue::SocialClass;
    const std::string bName = ctx.builderName.empty() ? "Builder" : ctx.builderName;
    const bool isAdult = (ctx.stage == 1);
    std::vector<std::string> pool;
    char tmp[300];
    if (isAdult && !reachedCap && daysUntilChild > 0) {
        snprintf(tmp, sizeof(tmp),
                 "Every day married to you feels like sunshine, %s! Our family feels so full of love -- we'll welcome a little one in %d %s!",
                 bName.c_str(), daysUntilChild, daysUntilChild == 1 ? "day" : "days");
        pool.push_back(tmp);
        if (ctx.isHybrid || ctx.isMonster) {
            snprintf(tmp, sizeof(tmp),
                     "I can't wait to welcome our little one in %d %s, %s -- growing up loved in a family bridging two worlds!",
                     daysUntilChild, daysUntilChild == 1 ? "day" : "days", bName.c_str());
            pool.push_back(tmp);
        }
        if (ctx.socialClass >= SC::Nobility) {
            snprintf(tmp, sizeof(tmp),
                     "Our noble line grows brighter every day, %s -- a new heir arrives in %d %s!",
                     bName.c_str(), daysUntilChild, daysUntilChild == 1 ? "day" : "days");
            pool.push_back(tmp);
        }
    } else if (isAdult && !reachedCap && daysUntilChild <= 0) {
        snprintf(tmp, sizeof(tmp),
                 "I can feel it, %s -- any morning now our family is going to grow! Make sure there's room on the island for our little one!",
                 bName.c_str());
        pool.push_back(tmp);
    } else if (!isAdult) {
        snprintf(tmp, sizeof(tmp),
                 "Growing old peacefully right beside you is the sweetest blessing in the world, %s.",
                 bName.c_str());
        pool.push_back(tmp);
    } else {
        snprintf(tmp, sizeof(tmp),
                 "Look at the big, happy family we've built together, %s! I'm the luckiest spouse on the whole island!",
                 bName.c_str());
        pool.push_back(tmp);
    }
    if (ctx.personality == P::Caring || ctx.personality == P::Gentle) {
        pool.push_back("Don't push yourself too hard out there, " + bName + ". Come home whenever you need a warm meal and a hug!");
    } else if (ctx.personality == P::Stoic) {
        pool.push_back("You're working hard as always, " + bName + ". Just know I've always got your back.");
    } else if (ctx.personality == P::Dramatic || ctx.personality == P::Flamboyant) {
        pool.push_back("Ah, my darling " + bName + "! Every sunset beside you is pure showstopping magic!");
    } else if (ctx.personality == P::Cranky) {
        pool.push_back("Oi, " + bName + ", don't stay out buildin' till midnight again! ...I left supper warm for you, ya knucklehead.");
    } else if (ctx.personality == P::Snobby || ctx.personality == P::Fancy) {
        pool.push_back("Really, " + bName + ", being married to you has proven positively exquisite. Come enjoy tea with me soon, dear.");
    } else if (ctx.personality == P::Bubbly) {
        pool.push_back("Honestly, being married to you is, like, the best thing that ever happened to me, " + bName + "!");
    } else if (ctx.personality == P::Hype) {
        pool.push_back("My amazing spouse! Watching you build our home makes my heart soar every single day, " + bName + "!");
    } else if (ctx.personality == P::Bully) {
        pool.push_back("Oi, dork! You forgot to eat again, didn't you? Sit down and shut up before I shove this hot soup down your throat, " + bName + ".");
    } else if (ctx.personality == P::Chaotic) {
        pool.push_back("Hey spouse!! Wanna stay up past midnight and build a secret slime trampoline behind the kitchen, " + bName + "? Love you!");
    } else if (ctx.personality == P::Lazy) {
        pool.push_back("Best part about marrying you, " + bName + "? Best nap buddy on the entire island. Come lie down for an hour!");
    } else if (ctx.personality == P::Rebel) {
        pool.push_back("You and me against the whole world, " + bName + "! Anyone messes with my spouse, they're answering to me!");
    }
    std::uniform_int_distribution<size_t> d(0, pool.size() - 1);
    return pool[d(rng)];
}

// ============================================================================
// NPC-TO-NPC ORGANIC COMPATIBILITY, LIKES/DISLIKES, & STORYLINE GENERATOR
// ============================================================================
struct NpcInteractionOutcome {
    int         delta     = 0;
    int         sentiment = 0; // +1 friendly/romantic, 0 neutral, -1 clash/dislike
    std::string reasonA;       // Why A likes/dislikes B (shown on A's Profile!)
    std::string reasonB;       // Why B likes/dislikes A (shown on B's Profile!)
    std::string memoryA;       // Diary entry for A
    std::string memoryB;       // Diary entry for B
};

inline int ComputeNpcChemistry(
    LifeSimDialogue::Personality pA, LifeSimDialogue::ProfessionGroup profA, LifeSimDialogue::SocialClass cA,
    LifeSimDialogue::Personality pB, LifeSimDialogue::ProfessionGroup profB, LifeSimDialogue::SocialClass cB) {

    using P = LifeSimDialogue::Personality;
    int chem = 4; // Mild natural friendliness among neighbors

    if (pA == pB) chem += 6;
    if (profA == profB) chem += 8;

    auto isWarm  = [](P p) { return p == P::Gentle || p == P::Caring || p == P::Shy || p == P::Dreamy || p == P::Whimsical || p == P::Lazy; };
    auto isBold  = [](P p) { return p == P::Brave || p == P::Adventurous || p == P::Energetic || p == P::Proud || p == P::Hype || p == P::Rebel; };
    auto isWild  = [](P p) { return p == P::Mischievous || p == P::Cheeky || p == P::Goofy || p == P::Dramatic || p == P::Silly || p == P::Witty || p == P::Bubbly || p == P::Overdramatic || p == P::Flamboyant || p == P::Chaotic || p == P::Rebel; };
    auto isCalm  = [](P p) { return p == P::Bookish || p == P::Stoic || p == P::Diligent || p == P::Eccentric; };
    auto isPosh  = [](P p) { return p == P::Fancy || p == P::Snobby || p == P::Proud; };
    auto isSpicy = [](P p) { return p == P::Cranky || p == P::Sassy || p == P::Snobby || p == P::Bully; };

    if ((isWarm(pA) && isWarm(pB)) || (isBold(pA) && isBold(pB)) || (isCalm(pA) && isCalm(pB)) || (isPosh(pA) && isPosh(pB))) {
        chem += 8;
    }
    if ((pA == P::Chaotic && (pB == P::Silly || pB == P::Eccentric || pB == P::Mischievous || pB == P::Rebel || pB == P::Overdramatic)) ||
        (pB == P::Chaotic && (pA == P::Silly || pA == P::Eccentric || pA == P::Mischievous || pA == P::Rebel || pA == P::Overdramatic))) {
        chem += 12; // Instant chaotic partners-in-crime!
    }
    if ((pA == P::Bully && (pB == P::Rebel || pB == P::Sassy || pB == P::Chaotic || pB == P::Brave)) ||
        (pB == P::Bully && (pA == P::Rebel || pA == P::Sassy || pA == P::Chaotic || pA == P::Brave))) {
        chem += 6; // Bully secretly respects folks who roast them right back!
    }
    if ((pA == P::Bully && (isWarm(pB) || isPosh(pB) || isCalm(pB))) ||
        (pB == P::Bully && (isWarm(pA) || isPosh(pA) || isCalm(pA)))) {
        chem -= 18; // Bully actively picks fights & starts hilarious rivalries!
    }
    if ((pA == P::Lazy && (pB == P::Diligent || pB == P::Hype || pB == P::Energetic || pB == P::Snobby)) ||
        (pB == P::Lazy && (pA == P::Diligent || pA == P::Hype || pA == P::Energetic || pA == P::Snobby))) {
        chem -= 14; // Hard-workers vs Olympic napper clash!
    }
    if ((pA == P::Rebel && (isPosh(pB) || pB == P::Bookish || pB == P::Diligent)) ||
        (pB == P::Rebel && (isPosh(pA) || pA == P::Bookish || pA == P::Diligent))) {
        chem -= 12; // Rebel hates stuffy rules & fancy etiquette!
    }
    if ((pA == P::Flamboyant && (pB == P::Hype || pB == P::Bubbly || pB == P::Fancy)) ||
        (pB == P::Flamboyant && (pA == P::Hype || pA == P::Bubbly || pA == P::Fancy))) {
        chem += 10; // Instant dazzling vibe chemistry!
    }
    if ((pA == P::Eccentric && pB == P::Whimsical) || (pB == P::Eccentric && pA == P::Whimsical)) {
        chem += 10; // Quirky soulmates!
    }
    if ((isWild(pA) && isCalm(pB)) || (isCalm(pA) && isWild(pB))) {
        chem -= 10; // Playful pranksters & strict/bookish folks often butt heads!
    }
    if ((isPosh(pA) && (pB == P::Silly || pB == P::Goofy || pB == P::Cranky || pB == P::Mischievous)) ||
        (isPosh(pB) && (pA == P::Silly || pA == P::Goofy || pA == P::Cranky || pA == P::Mischievous))) {
        chem -= 12; // Fancy/Snobby vs Goofy/Cranky etiquette clashes!
    }
    if ((isSpicy(pA) && isSpicy(pB)) ||
        (pA == P::Proud && (pB == P::Cheeky || pB == P::Mischievous || pB == P::Sassy)) ||
        (pB == P::Proud && (pA == P::Cheeky || pA == P::Mischievous || pA == P::Sassy))) {
        chem -= 12; // Pride, snark & cranky clashes!
    }
    if ((pA == P::Dramatic && pB == P::Stoic) || (pB == P::Dramatic && pA == P::Stoic) ||
        (pA == P::Overdramatic && pB == P::Cranky) || (pB == P::Overdramatic && pA == P::Cranky)) {
        chem -= 8;
    }

    int classGap = static_cast<int>(cA) - static_cast<int>(cB);
    if (classGap < 0) classGap = -classGap;
    if (classGap >= 3) chem -= 6; // Noble vs Commoner friction chance (can still overcome it!)

    return chem;
}

inline NpcInteractionOutcome GenerateNpcInteractionBeat(
    const std::string& nameA, LifeSimDialogue::Personality pA, LifeSimDialogue::ProfessionGroup profA,
    LifeSimDialogue::SocialClass cA, const std::string& callA, bool isMonA,
    const std::string& nameB, LifeSimDialogue::Personality pB, LifeSimDialogue::ProfessionGroup profB,
    LifeSimDialogue::SocialClass cB, const std::string& callB, bool isMonB,
    bool romancePossible,
    int currentScore,
    const std::string& islandName,
    std::mt19937& rng) {

    using PG = LifeSimDialogue::ProfessionGroup;
    using SC = LifeSimDialogue::SocialClass;
    NpcInteractionOutcome out;

    int chem = ComputeNpcChemistry(pA, profA, cA, pB, profB, cB);
    std::uniform_int_distribution<int> pct(1, 100);

    // Probability of a positive vs negative beat (existing rivals tend to keep clashing unless a rare peace moment happens!)
    int posChance = 66 + chem;
    if (currentScore <= -20) posChance -= 22;
    else if (currentScore >= 30) posChance += 12;
    posChance = (std::max)(18, (std::min)(90, posChance));

    bool isPositive = (pct(rng) <= posChance);
    std::string isl = islandName.empty() ? "the village" : islandName;

    if (isPositive) {
        std::uniform_int_distribution<int> dGain(7, 15);
        out.delta     = dGain(rng);
        out.sentiment = 1;

        struct PosBeat { std::string reasonA; std::string reasonB; std::string memA; std::string memB; };
        std::vector<PosBeat> beats;

        // Shared craft / profession beats
        if (profA == profB) {
            beats.push_back({
                "Bonded over shared " + callA + " craft",
                "Bonded over shared " + callB + " craft",
                "Swapped " + callA + " tips with " + nameB + " and got twice as much done together!",
                "Swapped " + callB + " tips with " + nameA + " and had a wonderful workday!"
            });
        }
        // Monster harmony beats!
        if (isMonA || isMonB) {
            beats.push_back({
                "Touched by kindness between humans and monsters",
                "Touched by kindness between humans and monsters",
                "Tended sprouts peacefully beside " + nameB + " and realized true friendship crosses all boundaries.",
                "Tended sprouts peacefully beside " + nameA + " and shared a warm laugh in the garden."
            });
        }
        // Noble + Commoner heartwarming beat
        if ((cA >= SC::Nobility && cB <= SC::Guild) || (cB >= SC::Nobility && cA <= SC::Guild)) {
            beats.push_back({
                "Appreciates down-to-earth kindness despite different ranks",
                "Admires gracious manners despite different ranks",
                "Shared tea with " + nameB + " and set aside all talk of titles for an afternoon.",
                "Shared tea with " + nameA + " and discovered how genuinely kind they are."
            });
        }
        // Romantic warmth beat when already close & eligible!
        if (romancePossible && currentScore >= 38) {
            beats.push_back({
                "Heart flutters whenever they talk",
                "Heart flutters whenever they talk",
                "Watched the sunset over " + isl + " with " + nameB + " and couldn't stop smiling the whole walk home.",
                "Watched the sunset over " + isl + " with " + nameA + " and felt a real spark between them."
            });
            beats.push_back({
                "Secretly admires their warm smile",
                "Secretly admires their warm smile",
                "Shared a shy laugh with " + nameB + " by the lanterns after everyone else went to bed.",
                "Shared a shy laugh with " + nameA + " by the lanterns and wished the evening wouldn't end."
            });
        }
        // Combat / Farmer / General cozy slice-of-life beats
        if (profA == PG::Soldier || profB == PG::Soldier || profA == PG::Partner || profB == PG::Partner) {
            beats.push_back({
                "Earned deep respect while sparring together",
                "Earned deep respect while sparring together",
                "Practiced sword stances with " + nameB + " at dawn and traded grins afterward.",
                "Practiced sparring drills with " + nameA + " and grew to trust them completely."
            });
        }
        beats.push_back({
            "Shared warm soup and stories after chores",
            "Shared warm soup and stories after chores",
            "Split a steaming bowl of soup with " + nameB + " after a busy day on " + isl + ".",
            "Split a steaming bowl of soup with " + nameA + " and talked until the fire burned low."
        });
        beats.push_back({
            "Always makes each other laugh in the square",
            "Always makes each other laugh in the square",
            "Cracked up laughing with " + nameB + " near the town bell over a runaway chicken.",
            "Laughed so hard with " + nameA + " near the town bell that tears came to their eyes."
        });
        beats.push_back({
            "Lends a helping hand without being asked",
            "Lends a helping hand without being asked",
            "Helped " + nameB + " haul heavy supply crates across " + isl + " before the rain hit.",
            "Was touched when " + nameA + " jumped right in to help haul heavy crates before the rain."
        });
        beats.push_back({
            "Loves trading tales about the Builder's latest projects",
            "Loves trading tales about the Builder's latest projects",
            "Strolled around " + isl + " with " + nameB + ", admiring the Builder's newest rooms together.",
            "Walked through " + isl + " with " + nameA + " chatting excitedly about the town's future."
        });
        beats.push_back({
            "Shared fresh bread and quiet company",
            "Shared fresh bread and quiet company",
            "Shared a warm loaf of fresh bread with " + nameB + " during a peaceful afternoon break.",
            "Shared a warm loaf of bread with " + nameA + " and felt grateful to have such a good neighbor."
        });

        std::uniform_int_distribution<size_t> bd(0, beats.size() - 1);
        const auto& b = beats[bd(rng)];
        out.reasonA = b.reasonA;
        out.reasonB = b.reasonB;
        out.memoryA = b.memA;
        out.memoryB = b.memB;
    } else {
        // Negative / Rivalry / Friction beat!
        std::uniform_int_distribution<int> dLoss(7, 14);
        out.delta     = -dLoss(rng);
        out.sentiment = -1;

        struct NegBeat { std::string reasonA; std::string reasonB; std::string memA; std::string memB; };
        std::vector<NegBeat> beats;

        using P = LifeSimDialogue::Personality;
        if (pA == P::Bully || pB == P::Bully) {
            beats.push_back({
                "Roasted their haircut in front of the whole square",
                "Still fuming after getting brutally roasted in public",
                "Mocked " + nameB + "'s haircut and boots right in the middle of " + isl + " and laughed about it.",
                "Got brutally trash-talked by " + nameA + " in front of everyone and swore payback!"
            });
            beats.push_back({
                "Stole the best seat by the hearth on purpose",
                "Got shoved out of the best seat by the hearth",
                "Swaggered over, took " + nameB + "'s warm spot by the fire, and told them to cry about it.",
                "Had their cozy seat stolen right out from under them by " + nameA + "!"
            });
        }
        if (pA == P::Chaotic || pB == P::Chaotic) {
            beats.push_back({
                "Tried to turn their bedroom into a slime trampoline",
                "Horrified by unhinged backyard experiments",
                "Tried convincing " + nameB + " to replace their floorboards with bouncy slimes -- zero appreciation for genius!",
                "Caught " + nameA + " sneaking glowing mushrooms and three chickens into the bedroom!"
            });
        }
        if (pA == P::Lazy || pB == P::Lazy) {
            beats.push_back({
                "Annoyed at being nagged during a sacred nap",
                "Furious that they napped right on top of the crates",
                "Got rudely woken up by " + nameB + " right in the middle of a world-class afternoon nap.",
                "Found " + nameA + " dead asleep on top of the supply crates during the morning rush!"
            });
        }
        if (pA == P::Rebel || pB == P::Rebel) {
            beats.push_back({
                "Refused to follow stuffy house rules",
                "Outraged by blatant rule-breaking and attitude",
                "Kicked their boots up onto the table right in front of " + nameB + " just to prove nobody bosses them around.",
                "Lost their temper after " + nameA + " laughed off every single village guideline!"
            });
        }

        if ((cA >= SC::Nobility && cB <= SC::Guild) || (cB >= SC::Nobility && cA <= SC::Guild)) {
            beats.push_back({
                "Clashed over court etiquette vs. muddy boots",
                "Thinks they act way too high-and-mighty",
                "Had a prickly argument with " + nameB + " over proper manners and social rank.",
                "Rolled their eyes after " + nameA + " got all huffy about titles and etiquette."
            });
        }
        beats.push_back({
            "Argued over who left muddy tracks by the hearth",
            "Got unfairly blamed for muddy tracks",
            "Scolded " + nameB + " for tracking mud right across the clean floorboards.",
            "Got into a heated tiff with " + nameA + " over a few tiny specks of mud."
        });
        beats.push_back({
            "Still annoyed over a stolen snack prank",
            "Thinks they can't take a harmless joke",
            "Caught " + nameB + " sneaking the last slice of pie off the table and fumed all afternoon.",
            "Swiped a bite of pie from " + nameA + " as a joke, and now things are icy between them."
        });
        beats.push_back({
            "Stubbornly disagreed on how to organize the town",
            "Stubbornly disagreed on how to organize the town",
            "Bickered with " + nameB + " for twenty minutes over the best place to stack firewood.",
            "Had a stubborn standoff with " + nameA + " about how chores ought to be done on " + isl + "."
        });
        beats.push_back({
            "Rubbed each other the wrong way in conversation",
            "Rubbed each other the wrong way in conversation",
            "Exchanged sharp words with " + nameB + " after a misunderstanding in the square.",
            "Walked away grumpy after a blunt comment from " + nameA + " hit the wrong nerve."
        });
        beats.push_back({
            "Bitter rival over bragging rights in town",
            "Bitter rival over bragging rights in town",
            "Got competitive with " + nameB + " over who works harder as a " + callA + " vs. " + callB + ".",
            "Got into a loud bragging match with " + nameA + " and neither one backed down!"
        });
        beats.push_back({
            "Kept awake by noisy midnight chatter",
            "Told off for laughing too loud at night",
            "Lost sleep because " + nameB + " kept making a racket outside the window past midnight.",
            "Got grumpily shushed by " + nameA + " during a late-night hangout."
        });

        std::uniform_int_distribution<size_t> bd(0, beats.size() - 1);
        const auto& b = beats[bd(rng)];
        out.reasonA = b.reasonA;
        out.reasonB = b.reasonB;
        out.memoryA = b.memA;
        out.memoryB = b.memB;
    }

    return out;
}

} // namespace LifeSimRelations
