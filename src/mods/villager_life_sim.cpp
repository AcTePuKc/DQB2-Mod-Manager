#include "villager_life_sim.h"
#include "villager_quests_mod.h"
#include "../logger.h"
#include "../overlay.h"
#include "imgui.h"

#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>

namespace {

uint32_t MakePairKey(uint32_t a, uint32_t b) {
    uint32_t lo = (a < b) ? a : b;
    uint32_t hi = (a < b) ? b : a;
    return (lo << 16) | (hi & 0xFFFF);
}

const char* kBoyNames[] = {
    "Alden", "Bram", "Cedric", "Dorian", "Emil", "Finn", "Gideon", "Hugo",
    "Ivo", "Jasper", "Kieran", "Leo", "Milo", "Nolan", "Orin", "Pip",
    "Quinn", "Rowan", "Soren", "Tobias", "Theo", "Wren", "Alaric", "Bastian"
};

const char* kGirlNames[] = {
    "Aria", "Briar", "Clara", "Dahlia", "Elara", "Freya", "Gwen", "Hazel",
    "Iris", "Juno", "Kira", "Lyra", "Mira", "Nora", "Olive", "Poppy",
    "Rosalie", "Sylvie", "Tessa", "Una", "Violet", "Willow", "Zelda", "Celine"
};

constexpr uint16_t kElderSilverHair = 800; // #EBEAE9 silver-white in DQB2 color.txt
constexpr uint16_t kElderGrayHair   = 801; // #9B938E warm gray in DQB2 color.txt

struct AdultArchetype {
    uint16_t charType;
    uint8_t  job;
    uint16_t body;
    uint8_t  voice;
    LifeSimDialogue::ProfessionGroup group;
};

// Verified Size=0.9 DQB2 generic human Adult archetypes (from npc_info.json!)
const AdultArchetype kMaleAdults[] = {
    { 461, 17, 107, 76, LifeSimDialogue::ProfessionGroup::Farmer      }, // Farmer M
    { 462,  2,  75, 77, LifeSimDialogue::ProfessionGroup::Villager    }, // Villager M
    { 465,  2,  76, 82, LifeSimDialogue::ProfessionGroup::Villager    }, // Townsperson M
    { 466,  5,  99, 78, LifeSimDialogue::ProfessionGroup::Merchant    }, // Merchant M
    { 276,  6, 103, 76, LifeSimDialogue::ProfessionGroup::Soldier     }, // Blue Soldier M
    { 259, 61, 144, 76, LifeSimDialogue::ProfessionGroup::Soldier     }, // Red Soldier M
    { 274, 60, 145, 77, LifeSimDialogue::ProfessionGroup::Soldier     }, // Healer Soldier M
    { 299,  8, 141, 77, LifeSimDialogue::ProfessionGroup::Bartender   }, // Bartender M
    { 265, 13, 131, 77, LifeSimDialogue::ProfessionGroup::Entertainer }, // Bard M
};

const AdultArchetype kFemaleAdults[] = {
    { 463, 17, 109, 79, LifeSimDialogue::ProfessionGroup::Farmer      }, // Farmer F
    { 464,  2,  87, 80, LifeSimDialogue::ProfessionGroup::Villager    }, // Villager F
    { 467,  2,  88, 80, LifeSimDialogue::ProfessionGroup::Villager    }, // Townsperson F
    { 707,  5, 101, 80, LifeSimDialogue::ProfessionGroup::Merchant    }, // Merchant F
    { 280,  6, 105, 80, LifeSimDialogue::ProfessionGroup::Soldier     }, // Blue Soldier F
    { 709, 61, 146, 79, LifeSimDialogue::ProfessionGroup::Soldier     }, // Red Soldier F (clean unlocked human charType)
    { 272, 60, 147, 81, LifeSimDialogue::ProfessionGroup::Soldier     }, // Healer Soldier F
    { 468,  9,  66, 81, LifeSimDialogue::ProfessionGroup::Entertainer }, // Dancer F
    { 460, 14, 138, 81, LifeSimDialogue::ProfessionGroup::Entertainer }, // Singer F
    { 563, 11, 136, 79, LifeSimDialogue::ProfessionGroup::Cleric      }, // Nun F
};

struct ElderArchetype {
    uint16_t charType;
    uint8_t  job;
    uint16_t body;
    uint16_t face;
    uint16_t hair;
    uint8_t  voice;
    LifeSimDialogue::ProfessionGroup group;
};

// Verified Size=0.9 DQB2 Elder & Older-Looking NPC archetypes matched directly to the villager's life & parents' professions!
// Royal/King outfit is kept strictly separate (ONLY used if a parent literally has job==12 King — NEVER for peasant/farmer kids!)
const ElderArchetype kMaleElders[] = {
    {  67, 56, 115, 24, 32, 88, LifeSimDialogue::ProfessionGroup::Villager }, // Classic Village Elder M (rustic elder coat)
    { 714, 56, 116, 24, 32, 88, LifeSimDialogue::ProfessionGroup::Villager }, // Weathered Elder M (humble worn elder tunic)
    { 432, 56, 165, 24, 32, 88, LifeSimDialogue::ProfessionGroup::Villager }, // Cozy Winter-Coat Elder M (warm coat)
    { 264, 17, 107, 15, 26, 82, LifeSimDialogue::ProfessionGroup::Farmer   }, // Grizzled Elder Farmer M (bearded, silver hair, farm gear)
    { 431,  5,  99, 15, 22, 82, LifeSimDialogue::ProfessionGroup::Merchant }, // Elder Merchant M (bearded, silver hair, trader's tunic)
    { 562, 79, 140, 29, 43, 88, LifeSimDialogue::ProfessionGroup::Cleric   }, // Bearded Wise Sage M (robes & long white beard — Cleric/Bookish)
    { 669, 83, 103, 24, 32, 88, LifeSimDialogue::ProfessionGroup::Soldier  }, // Veteran Elder Soldier M (armored veteran — Soldier/Fighter only)
};

const ElderArchetype kMaleRoyalElder = { 561, 12, 71, 10, 12, 88, LifeSimDialogue::ProfessionGroup::Royalty };

const ElderArchetype kFemaleElders[] = {
    {  69, 56, 119, 25, 33, 85, LifeSimDialogue::ProfessionGroup::Villager }, // Classic Village Elder F (humble elder dress & bun)
    { 715, 56, 143, 25, 33, 89, LifeSimDialogue::ProfessionGroup::Villager }, // Elder Matriarch F (traditional elder dress)
    { 433, 56,  88,  6,  6, 89, LifeSimDialogue::ProfessionGroup::Villager }, // Sweet Granny F (Molly-style granny face & town dress)
    { 435, 56, 166, 25, 33, 85, LifeSimDialogue::ProfessionGroup::Villager }, // Cozy Fur-Coat Elder F (fur coat, elder bun)
    { 713, 17, 109, 19, 27, 85, LifeSimDialogue::ProfessionGroup::Farmer   }, // Elder Farmwife F (mature face, silver hair, farming gear)
    { 707,  5, 101, 19, 23, 84, LifeSimDialogue::ProfessionGroup::Merchant }, // Elder Merchant Matron F (trader's tunic)
    { 563, 11, 136, 19, 38, 84, LifeSimDialogue::ProfessionGroup::Cleric   }, // Elder Mother Superior / Nun F (Cleric/Bookish only)
    { 280,  6, 105, 19, 27, 84, LifeSimDialogue::ProfessionGroup::Soldier  }, // Veteran Shieldmaiden Elder F (Soldier/Fighter only)
};

// Lightweight dynamic XInput poller (no xinput.lib link required!) so controller 'A' also triggers NPC talk dialogue
struct SimpleXInputGamepad {
    WORD  wButtons;
    BYTE  bLeftTrigger, bRightTrigger;
    SHORT sThumbLX, sThumbLY, sThumbRX, sThumbRY;
};
struct SimpleXInputState {
    DWORD               dwPacketNumber;
    SimpleXInputGamepad Gamepad;
};
using XInputGetState_t = DWORD (WINAPI*)(DWORD, SimpleXInputState*);

bool IsGamepadButtonPressed(WORD mask) {
    static bool loaded = false;
    static XInputGetState_t fnGetState = nullptr;
    if (!loaded) {
        loaded = true;
        HMODULE h = LoadLibraryA("xinput1_4.dll");
        if (!h) h = LoadLibraryA("xinput9_1_0.dll");
        if (h) fnGetState = reinterpret_cast<XInputGetState_t>(GetProcAddress(h, "XInputGetState"));
    }
    if (!fnGetState) return false;
    for (DWORD i = 0; i < 4; ++i) {
        SimpleXInputState st{};
        if (fnGetState(i, &st) == ERROR_SUCCESS) {
            if ((st.Gamepad.wButtons & mask) != 0) return true;
        }
    }
    return false;
}

// Accurate verified colors for Story NPCs (from DQB2 npc_info.json + color.txt!)
void ApplyStoryFallbackColors(uint16_t charType, uint16_t rawHair, uint16_t rawSkin, uint16_t rawEye,
                              uint16_t& outHair, uint16_t& outSkin, uint16_t& outEye) {
    uint16_t defHair = 806, defSkin = 136, defEye = 848;
    switch (charType) {
        case 1:   defHair = 803; defSkin = 136; defEye = 858; break; // Malroth (dark charcoal hair, natural warm skin, golden eyes)
        case 2:   defHair = 803; defSkin = 136; defEye = 853; break; // Bonanzo (dark brown hair, natural warm skin, hazel eyes)
        case 4:   defHair = 822; defSkin = 134; defEye = 892; break; // Rosie (teal hair, fair skin, warm amber eyes)
        case 5:   defHair = 806; defSkin = 138; defEye = 848; break; // Captain Brownbeard (chestnut hair, tan skin)
        case 6:   defHair = 845; defSkin = 136; defEye = 860; break; // Perry (bright ginger hair, light skin, pale green eyes)
        case 14:  defHair = 838; defSkin = 135; defEye = 854; break; // Lulu (rosy red-brown hair, fair skin, warm brown eyes)
        case 24:  defHair = 806; defSkin = 134; defEye = 850; break; // Saffron (chestnut hair, fair skin, brown eyes)
        case 26:  defHair = 806; defSkin = 134; defEye = 850; break; // Lillian
        case 34:  defHair = 831; defSkin = 137; defEye = 858; break; // Pastor Al (Magus deep indigo & glowing golden eye genetics!)
        case 57:  defHair = 809; defSkin = 154; defEye = 865; break; // Britney (pale blonde hair, deep rose-tan skin, green eyes)
        case 59:  defHair = 831; defSkin = 140; defEye = 852; break; // Clayton (deep indigo hair, bronze skin, tan eyes)
        case 105: defHair = 803; defSkin = 136; defEye = 868; break; // Den (dark brown hair, aqua eyes)
        case 106: defHair = 847; defSkin = 146; defEye = 862; break; // Magrog (deep auburn hair, olive eyes)
        case 107: defHair = 823; defSkin = 136; defEye = 864; break; // Serge (deep teal hair, light green eyes)
        case 110: defHair = 800; defSkin = 148; defEye = 848; break; // Dougie (silver hair, tan skin)
        case 111: defHair = 803; defSkin = 135; defEye = 872; break; // Babs (dark brown hair, sky blue eyes)
        case 116: defHair = 800; defSkin = 142; defEye = 848; break; // Digby
        case 256: defHair = 806; defSkin = 142; defEye = 858; break; // King
        case 257: defHair = 800; defSkin = 150; defEye = 848; break; // Jeremiah
        case 258: defHair = 845; defSkin = 134; defEye = 892; break; // Esther
        case 261: defHair = 826; defSkin = 134; defEye = 892; break; // Warwick (royal blue hair)
        case 262: defHair = 814; defSkin = 150; defEye = 884; break; // Zara (sage green hair)
        case 265: defHair = 819; defSkin = 150; defEye = 865; break; // Haydin (forest green hair)
        case 269: defHair = 834; defSkin = 150; defEye = 868; break; // Anessa (lavender hair, aqua eyes)
        case 669: defHair = 801; defSkin = 138; defEye = 848; break; // Gerome
        // Verified vanilla Island & Explorer's Shores villagers (from LINKDATA.BIN E=422)
        case 41:  defHair = 803; defSkin = 139; defEye = 853; break; // Rough Rancher
        case 42:  defHair = 830; defSkin = 136; defEye = 853; break; // Avid Agriculturalist
        case 43:  defHair = 802; defSkin = 135; defEye = 851; break; // Fervent Farmer
        case 67:  defHair = 806; defSkin = 137; defEye = 848; break; // Virtuous Villager (Elder M)
        case 68:  defHair = 815; defSkin = 151; defEye = 857; break; // Reliable Resident
        case 69:  defHair = 833; defSkin = 143; defEye = 848; break; // Civil Citizen (Elder F)
        case 118: defHair = 845; defSkin = 137; defEye = 848; break; // Bonnie (Boy Child)
        case 214: defHair = 814; defSkin = 139; defEye = 865; break; // Showy Showgirl
        case 215: defHair = 841; defSkin = 152; defEye = 876; break; // Perky Performer
        case 216: defHair = 831; defSkin = 143; defEye = 892; break; // Dazzling Dancer
        case 217: defHair = 847; defSkin = 152; defEye = 852; break; // Ordelia
        case 264: defHair = 803; defSkin = 154; defEye = 848; break; // Crafty Crofter
        case 266: defHair = 805; defSkin = 152; defEye = 865; break; // Carefree Commoner
        case 267: defHair = 827; defSkin = 151; defEye = 856; break; // Tireless Trader
        case 276: defHair = 803; defSkin = 134; defEye = 848; break; // Cunning Cadet
        case 277: defHair = 806; defSkin = 135; defEye = 849; break; // Fierce Fighter
        case 278: defHair = 810; defSkin = 136; defEye = 852; break; // Fearless Footman
        case 279: defHair = 815; defSkin = 138; defEye = 848; break; // Timid Trooper
        case 280: defHair = 846; defSkin = 138; defEye = 848; break; // Eager Ensign
        case 281: defHair = 802; defSkin = 135; defEye = 886; break; // Stern Soldier
        case 282: defHair = 811; defSkin = 145; defEye = 859; break; // Skilled Swordsman
        case 283: defHair = 814; defSkin = 143; defEye = 860; break; // Raw Recruit
        case 285: defHair = 823; defSkin = 142; defEye = 870; break; // Wily Warrior
        case 286: defHair = 831; defSkin = 152; defEye = 865; break; // Fervid Fencer
        case 299: defHair = 815; defSkin = 144; defEye = 877; break; // Bold Barman
        case 300: defHair = 846; defSkin = 152; defEye = 873; break; // Passionate Publican
        case 335: defHair = 815; defSkin = 154; defEye = 872; break; // Ambitious Agrarian
        case 336: defHair = 839; defSkin = 145; defEye = 867; break; // Reliable Rancher
        case 337: defHair = 815; defSkin = 152; defEye = 861; break; // Friendly Farmhand
        case 338: defHair = 847; defSkin = 136; defEye = 849; break; // Capable Cultivator
        case 364: defHair = 846; defSkin = 145; defEye = 868; break; // Motivated Man-at-arms
        case 365: defHair = 805; defSkin = 154; defEye = 875; break; // Competent Conscript
        case 369: defHair = 844; defSkin = 144; defEye = 885; break; // Brave Battler
        case 370: defHair = 827; defSkin = 150; defEye = 872; break; // Helpful Healer
        case 371: defHair = 809; defSkin = 153; defEye = 854; break; // Merry Medic
        case 372: defHair = 802; defSkin = 136; defEye = 849; break; // Noble Knight
        case 373: defHair = 823; defSkin = 137; defEye = 862; break; // Proud Paladin
        case 460: defHair = 844; defSkin = 150; defEye = 888; break; // Explorer's Shores Singer
        case 461: defHair = 802; defSkin = 137; defEye = 849; break; // Part-time Plougher
        case 462: defHair = 807; defSkin = 150; defEye = 853; break; // Intrepid Townsperson
        case 463: defHair = 847; defSkin = 138; defEye = 857; break; // Fanciful Farmer
        case 464: defHair = 803; defSkin = 152; defEye = 852; break; // Magnanimous Merchant
        case 465: defHair = 802; defSkin = 147; defEye = 848; break; // Respectful Resident
        case 466: defHair = 807; defSkin = 142; defEye = 852; break; // Slick Shopkeeper
        case 467: defHair = 805; defSkin = 137; defEye = 861; break; // Delightful Dweller
        case 468: defHair = 803; defSkin = 139; defEye = 856; break; // Dreamy Dancer
        case 471: defHair = 846; defSkin = 134; defEye = 848; break; // Trusting Townsperson
        case 640: defHair = 805; defSkin = 152; defEye = 860; break; // Doughty Defender
        case 641: defHair = 819; defSkin = 134; defEye = 857; break; // Gallant Guardian
        default:  break;
    }
    // Real DQB2 palettes: Hair = 800..847, Eye = 848..895, Skin = 134..157 (or Builder 896..919 -> -762)
    outHair = (rawHair >= 800 && rawHair <= 847) ? rawHair : defHair;
    outEye  = (rawEye  >= 848 && rawEye  <= 895) ? rawEye  : defEye;
    if (rawSkin >= 134 && rawSkin <= 157)      outSkin = rawSkin;
    else if (rawSkin >= 896 && rawSkin <= 919) outSkin = static_cast<uint16_t>(rawSkin - 762);
    else                                       outSkin = defSkin;
}

// Verified canonical 3D Body / Hair / Face model IDs for vanilla DQB2 NPCs (from LINKDATA.BIN E=422 + E=431).
// Prevents vanilla villagers whose live NpcRecord RAM hairModel==0 from receiving a random mismatched hat/hairstyle!
bool GetVanillaDefaultParts(uint16_t charType, uint16_t& outBody, uint16_t& outHair, uint16_t& outFace) {
    switch (charType) {
        // Core Story NPCs
        case 1:   outBody = 50;  outHair = 3;  outFace = 3;  return true; // Malroth
        case 2:   outBody = 52;  outHair = 4;  outFace = 4;  return true; // Bonanzo
        case 4:   outBody = 109; outHair = 21; outFace = 30; return true; // Rosie
        case 5:   outBody = 54;  outHair = 5;  outFace = 5;  return true; // Captain Brownbeard
        case 6:   outBody = 107; outHair = 15; outFace = 12; return true; // Perry
        case 14:  outBody = 139; outHair = 18; outFace = 16; return true; // Lulu
        case 24:  outBody = 87;  outHair = 19; outFace = 18; return true; // Saffron
        case 26:  outBody = 127; outHair = 35; outFace = 27; return true; // Lillian
        case 57:  outBody = 105; outHair = 25; outFace = 16; return true; // Britney
        case 59:  outBody = 107; outHair = 14; outFace = 13; return true; // Clayton
        case 89:  outBody = 164; outHair = 6;  outFace = 6;  return true; // Molly
        case 105: outBody = 62;  outHair = 7;  outFace = 7;  return true; // Den
        case 106: outBody = 69;  outHair = 11; outFace = 9;  return true; // Magrog
        case 107: outBody = 75;  outHair = 16; outFace = 12; return true; // Serge
        case 110: outBody = 132; outHair = 37; outFace = 28; return true; // Dougie
        case 111: outBody = 87;  outHair = 45; outFace = 8;  return true; // Babs
        case 116: outBody = 132; outHair = 37; outFace = 28; return true; // Digby
        case 118: outBody = 123; outHair = 34; outFace = 26; return true; // Bonnie
        case 217: outBody = 161; outHair = 28; outFace = 19; return true; // Ordelia
        case 256: case 561: outBody = 71;  outHair = 12; outFace = 10; return true; // King
        case 257: case 562: outBody = 140; outHair = 43; outFace = 29; return true; // Jeremiah / Sage
        case 258: case 563: outBody = 136; outHair = 38; outFace = 16; return true; // Esther / Nun
        case 261: outBody = 163; outHair = 16; outFace = 13; return true; // Warwick
        case 262: outBody = 146; outHair = 20; outFace = 16; return true; // Zara
        case 265: outBody = 131; outHair = 71; outFace = 14; return true; // Haydin
        case 269: outBody = 73;  outHair = 13; outFace = 11; return true; // Anessa
        case 669: outBody = 103; outHair = 32; outFace = 24; return true; // Gerome
        // Furrowfield / Khrumbul-Dun / Moonbrooke / Explorer's Shores Vanilla Villagers
        case 41:  case 264: outBody = 107; outHair = 26; outFace = 15; return true; // Rough Rancher / Crafty Crofter
        case 42:  case 336: outBody = 107; outHair = 26; outFace = 14; return true; // Male Farmer Straw Hat
        case 335: case 461: outBody = 107; outHair = 26; outFace = 13; return true; // Male Farmer Straw Hat
        case 43:  outBody = 107; outHair = 27; outFace = 19; return true; // Fervent Farmer
        case 337: case 338: case 463: outBody = 109; outHair = 27; outFace = 17; return true; // Female Farmer Straw Hat
        case 67:  case 109: case 714: outBody = 115; outHair = 32; outFace = 24; return true; // Classic Elder M
        case 68:  case 467: outBody = 88;  outHair = 20; outFace = 17; return true; // Cute Bob Villager F
        case 69:  case 715: outBody = 119; outHair = 33; outFace = 25; return true; // Classic Elder F
        case 432: outBody = 165; outHair = 32; outFace = 24; return true; // Winter Elder M
        case 433: outBody = 88;  outHair = 6;  outFace = 6;  return true; // Sweet Granny F
        case 435: outBody = 166; outHair = 33; outFace = 25; return true; // Fur-Coat Elder F
        case 713: outBody = 136; outHair = 38; outFace = 17; return true; // Elder Farmwife/Nun F
        case 119: case 155: case 156: case 157: case 158: case 159: case 160: case 161: case 162: case 163:
        case 191: case 198: case 211: case 212: case 263: case 301: case 305: case 306: case 307: case 308:
        case 309: case 311: case 345: outBody = 160; outHair = 37; outFace = 31; return true; // Miners / Toughies
        case 214: outBody = 66;  outHair = 64; outFace = 18; return true; // Showy Showgirl
        case 215: outBody = 66;  outHair = 66; outFace = 16; return true; // Perky Performer
        case 216: case 468: outBody = 66; outHair = 65; outFace = 18; return true; // Dancer F
        case 266: outBody = 87;  outHair = 18; outFace = 17; return true; // Carefree Commoner (Ponytail)
        case 267: case 466: outBody = 99; outHair = 22; outFace = 12; return true; // Merchant M
        case 299: outBody = 141; outHair = 17; outFace = 13; return true; // Bold Barman
        case 300: outBody = 142; outHair = 14; outFace = 14; return true; // Passionate Publican
        case 276: case 277: case 278: case 282: case 283: case 286: case 365:
            outBody = 103; outHair = 24; outFace = 12; return true; // Blue Soldier M
        case 279: case 364:
            outBody = 103; outHair = 68; outFace = 15; return true; // Bearded Blue Soldier M
        case 280: case 281: case 285: case 369:
            outBody = 105; outHair = 25; outFace = 17; return true; // Blue Soldier F
        case 259: case 372: case 373:
            outBody = 144; outHair = 60; outFace = 12; return true; // Red Soldier M
        case 640: case 641: case 709:
            outBody = 146; outHair = 62; outFace = 16; return true; // Red Soldier F
        case 274: case 370:
            outBody = 145; outHair = 61; outFace = 12; return true; // Green Healer M
        case 272: case 371:
            outBody = 147; outHair = 63; outFace = 17; return true; // Green Healer F
        case 460: outBody = 138; outHair = 39; outFace = 18; return true; // Singer F
        case 462: outBody = 75;  outHair = 16; outFace = 14; return true; // Villager M
        case 464: outBody = 87;  outHair = 20; outFace = 17; return true; // Villager F
        case 465: outBody = 76;  outHair = 17; outFace = 15; return true; // Townsperson M
        case 471: outBody = 76;  outHair = 14; outFace = 13; return true; // Trusting Townsperson M
        case 707: outBody = 101; outHair = 23; outFace = 17; return true; // Merchant F
        case 718: outBody = 123; outHair = 34; outFace = 26; return true; // Boy Child
        case 719: outBody = 127; outHair = 35; outFace = 27; return true; // Girl Child
        default:  return false;
    }
}

struct RgbColor { uint8_t r, g, b; };

// Exact 48 DQB2 Hair (800..847) & Eye (848..895) palette RGB values from color.txt
constexpr RgbColor kHairEyeRgb[48] = {
    {0xEB,0xEA,0xE9}, {0x9B,0x93,0x8E}, {0x78,0x69,0x5A}, {0x59,0x4F,0x48}, // 0..3   silver -> dark espresso
    {0xC4,0x9F,0x80}, {0xAF,0x80,0x54}, {0x86,0x60,0x3E}, {0x69,0x46,0x14}, // 4..7   caramel -> deep brown
    {0xE7,0xE1,0xB8}, {0xD7,0xCD,0x88}, {0xE6,0xC3,0x6E}, {0xB4,0xA0,0x41}, // 8..11  pale -> golden blonde
    {0xD9,0xDB,0xC4}, {0xBE,0xC2,0x9C}, {0xA5,0xAB,0x74}, {0x5F,0x64,0x3C}, // 12..15 olive/sage
    {0xCB,0xDB,0xC4}, {0xA7,0xC2,0x9C}, {0x83,0xAA,0x75}, {0x46,0x64,0x46}, // 16..19 mint -> forest green
    {0xA0,0xFA,0xE6}, {0x78,0xD2,0xB4}, {0x28,0x96,0x8C}, {0x0A,0x5A,0x5A}, // 20..23 aqua -> deep teal
    {0xBE,0xD7,0xFA}, {0x82,0xB4,0xE6}, {0x32,0x64,0xBE}, {0x28,0x46,0x78}, // 24..27 sky -> navy blue
    {0xC4,0xC4,0xDB}, {0x9C,0x9C,0xC2}, {0x75,0x75,0xAA}, {0x4B,0x46,0x78}, // 28..31 periwinkle -> indigo
    {0xDB,0xC4,0xDB}, {0xC2,0x9C,0xC2}, {0xAA,0x75,0xAA}, {0x78,0x4B,0x78}, // 32..35 lilac -> plum
    {0xE3,0xBB,0xBB}, {0xD0,0x8E,0x8E}, {0xBE,0x61,0x61}, {0xCD,0x55,0x5F}, // 36..39 rose -> crimson
    {0xFF,0xA5,0x82}, {0xF5,0x87,0x64}, {0xC8,0x64,0x50}, {0x96,0x3C,0x37}, // 40..43 coral -> brick red
    {0xFA,0xAF,0x6E}, {0xE6,0x8C,0x46}, {0xBE,0x5A,0x28}, {0x82,0x3C,0x1E}, // 44..47 peach -> deep auburn
};

// Exact 24 DQB2 NPC Skin palette RGB values (134..157) from color.txt
constexpr RgbColor kSkinRgb[24] = {
    {0xFF,0xFE,0xFC}, {0xEA,0xE6,0xE3}, {0xD7,0xD0,0xCC}, {0xC4,0xBB,0xB5},
    {0xB1,0xA5,0x9C}, {0x9F,0x8E,0x84}, {0x8C,0x78,0x6C}, {0x74,0x64,0x5A},
    {0xFE,0xFE,0xFC}, {0xEA,0xE8,0xE3}, {0xD7,0xD3,0xCC}, {0xC4,0xC0,0xB5},
    {0xB1,0xAD,0x9C}, {0x9F,0x99,0x84}, {0x8C,0x84,0x6C}, {0x74,0x6D,0x5A},
    {0xFD,0xFC,0xFF}, {0xEA,0xE3,0xE6}, {0xD7,0xCC,0xCF}, {0xC4,0xB5,0xB9},
    {0xB1,0x9C,0xA2}, {0x9F,0x84,0x8B}, {0x8C,0x6C,0x75}, {0x74,0x5A,0x61},
};

uint16_t BlendPaletteColor(uint16_t idA, uint16_t idB, uint16_t baseId, int count, const RgbColor* table) {
    if (idA == idB) return idA;
    int idxA = static_cast<int>(idA) - static_cast<int>(baseId);
    int idxB = static_cast<int>(idB) - static_cast<int>(baseId);
    if (idxA < 0 || idxA >= count) return idB;
    if (idxB < 0 || idxB >= count) return idA;

    int midR = (static_cast<int>(table[idxA].r) + static_cast<int>(table[idxB].r)) / 2;
    int midG = (static_cast<int>(table[idxA].g) + static_cast<int>(table[idxB].g)) / 2;
    int midB = (static_cast<int>(table[idxA].b) + static_cast<int>(table[idxB].b)) / 2;

    int bestIdx = idxA;
    int bestDist = 1 << 30;
    for (int i = 0; i < count; ++i) {
        if (i == idxA || i == idxB) continue; // Prefer a genuine intermediate blend!
        int dr = static_cast<int>(table[i].r) - midR;
        int dg = static_cast<int>(table[i].g) - midG;
        int db = static_cast<int>(table[i].b) - midB;
        int d = dr * dr + dg * dg + db * db;
        if (d < bestDist) {
            bestDist = d;
            bestIdx = i;
        }
    }
    return static_cast<uint16_t>(baseId + bestIdx);
}

uint16_t BlendHairColor(uint16_t a, uint16_t b) { return BlendPaletteColor(a, b, 800, 48, kHairEyeRgb); }
uint16_t BlendEyeColor(uint16_t a, uint16_t b)  { return BlendPaletteColor(a, b, 848, 48, kHairEyeRgb); }
uint16_t BlendSkinColor(uint16_t a, uint16_t b) { return BlendPaletteColor(a, b, 134, 24, kSkinRgb); }

const char* IndefiniteArticle(const char* word) {
    if (!word || !word[0]) return "a";
    char c = word[0];
    if (c == 'A' || c == 'E' || c == 'I' || c == 'O' || c == 'U' ||
        c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u') {
        return "an";
    }
    return "a";
}

std::string LowerFirst(const char* word) {
    if (!word || !word[0]) return "";
    std::string s = word;
    if (s[0] >= 'A' && s[0] <= 'Z') s[0] = static_cast<char>(s[0] - 'A' + 'a');
    return s;
}

const char* DescribeHairColor(uint16_t id) {
    if (id < 800 || id > 847) return "warm";
    int idx = static_cast<int>(id) - 800;
    if (idx == 0) return "silver";
    if (idx == 1) return "gray";
    if (idx <= 3) return "dark brown";
    if (idx <= 7) return "chestnut";
    if (idx <= 11) return "golden blonde";
    if (idx <= 15) return "olive";
    if (idx <= 19) return "green";
    if (idx <= 23) return "teal";
    if (idx <= 27) return "blue";
    if (idx <= 31) return "indigo";
    if (idx <= 35) return "lavender";
    if (idx <= 39) return "rosy red";
    if (idx <= 43) return "coral red";
    return "ginger";
}

const char* DescribeEyeColor(uint16_t id) {
    if (id < 848 || id > 895) return "warm";
    int idx = static_cast<int>(id) - 848;
    if (idx <= 1) return "silver";
    if (idx <= 3) return "deep brown";
    if (idx <= 7) return "warm brown";
    if (idx <= 11) return "golden";
    if (idx <= 15) return "hazel-olive";
    if (idx <= 19) return "emerald";
    if (idx <= 23) return "aqua";
    if (idx <= 27) return "sapphire";
    if (idx <= 31) return "indigo";
    if (idx <= 35) return "violet";
    if (idx <= 39) return "rose";
    if (idx <= 43) return "amber-red";
    return "amber";
}

enum class MonsterKind : int { None = 0, Magus, Worm, Other };

MonsterKind DetectMonsterKind(uint16_t charType, uint8_t job, const std::string& name) {
    if (charType == 34 || job == 58 || name == "Pastor Al") return MonsterKind::Magus;
    if (charType == 7  || job == 19 || name == "Wrigley")   return MonsterKind::Worm;
    if (name.find("Slime") != std::string::npos || name.find("Golem") != std::string::npos ||
        name.find("Skeleton") != std::string::npos || name.find("Goldirox") != std::string::npos) {
        return MonsterKind::Other;
    }
    return MonsterKind::None;
}

uint8_t InferKnownStorySex(uint16_t charType, const std::string& name) {
    switch (charType) {
        case 1: case 2: case 5: case 6: case 7: case 13: case 34: case 59:
        case 105: case 106: case 107: case 110: case 116: case 256: case 257:
        case 261: case 265: case 669:
            return 1;
        case 4: case 14: case 24: case 26: case 57: case 111: case 258: case 262: case 269:
            return 2;
        default: break;
    }
    if (name == "Malroth" || name == "Bonanzo" || name == "Perry" || name == "Pastor Al" ||
        name == "Clayton" || name == "Captain Brownbeard" || name == "Wrigley" ||
        name == "Den" || name == "Serge" || name == "Dougie" || name == "Digby" ||
        name == "Magrog" || name == "Warwick" || name == "Jeremiah" || name == "Gerome") {
        return 1;
    }
    if (name == "Rosie" || name == "Lulu" || name == "Saffron" || name == "Lillian" ||
        name == "Britney" || name == "Babs" || name == "Esther" || name == "Zara" || name == "Anessa") {
        return 2;
    }
    return 0;
}

int PersonalityJobAffinity(LifeSimDialogue::Personality p, LifeSimDialogue::ProfessionGroup g) {
    using P  = LifeSimDialogue::Personality;
    using PG = LifeSimDialogue::ProfessionGroup;
    switch (g) {
        case PG::Farmer:
        case PG::MonsterAlly:
            if (p == P::Diligent || p == P::Gentle || p == P::Caring || p == P::Whimsical) return 2;
            if (p == P::Dreamy || p == P::Stoic || p == P::Curious || p == P::Silly || p == P::Lazy) return 1;
            return 0;
        case PG::Soldier:
        case PG::Partner:
            if (p == P::Brave || p == P::Adventurous || p == P::Proud || p == P::Hype || p == P::Rebel || p == P::Bully) return 2;
            if (p == P::Stoic || p == P::Energetic || p == P::Cranky || p == P::Bubbly || p == P::Chaotic) return 1;
            return 0;
        case PG::Merchant:
            if (p == P::Cheeky || p == P::Proud || p == P::Fancy || p == P::Eccentric || p == P::Bully) return 2;
            if (p == P::Curious || p == P::Bookish || p == P::Snobby || p == P::Sassy || p == P::Lazy)  return 1;
            return 0;
        case PG::Entertainer:
        case PG::Bartender:
            if (p == P::Dramatic || p == P::Flamboyant || p == P::Witty || p == P::Bubbly || p == P::Overdramatic || p == P::Chaotic) return 2;
            if (p == P::Goofy || p == P::Cheeky || p == P::Energetic || p == P::Silly || p == P::Sassy || p == P::Rebel)              return 1;
            return 0;
        case PG::Cleric:
        case PG::MonsterMagus:
            if (p == P::Gentle || p == P::Caring || p == P::Bookish || p == P::Whimsical) return 2;
            if (p == P::Dreamy || p == P::Shy || p == P::Diligent || p == P::Eccentric || p == P::Lazy) return 1;
            return 0;
        case PG::Craftsman:
        case PG::Miner:
            if (p == P::Diligent || p == P::Stoic || p == P::Cranky || p == P::Hype || p == P::Rebel) return 2;
            if (p == P::Curious || p == P::Brave || p == P::Proud || p == P::Bully || p == P::Chaotic) return 1;
            return 0;
        case PG::Sailor:
            if (p == P::Adventurous || p == P::Brave || p == P::Witty || p == P::Rebel || p == P::Chaotic) return 2;
            if (p == P::Goofy || p == P::Energetic || p == P::Hype || p == P::Silly || p == P::Bully || p == P::Lazy) return 1;
            return 0;
        case PG::Builder:
            if (p == P::Curious || p == P::Diligent || p == P::Adventurous || p == P::Hype || p == P::Rebel || p == P::Chaotic) return 2;
            if (p == P::Proud || p == P::Dreamy || p == P::Witty || p == P::Flamboyant || p == P::Bully || p == P::Lazy)        return 1;
            return 0;
        case PG::Royalty:
            if (p == P::Fancy || p == P::Snobby || p == P::Proud || p == P::Dramatic || p == P::Bully) return 2;
            if (p == P::Flamboyant || p == P::Bookish || p == P::Sassy || p == P::Lazy)                return 1;
            return 0;
        default:
            return (p == P::Caring || p == P::Gentle || p == P::Goofy || p == P::Silly || p == P::Witty ||
                    p == P::Bully || p == P::Chaotic || p == P::Lazy || p == P::Rebel) ? 1 : 0;
    }
}

// Rich 32-personality genetic system: blends parents' story identity, professions, & own traits with a lively 40% wild-card roll!
LifeSimDialogue::Personality PickGeneticPersonality(
    uint16_t parentACharType, uint8_t parentAJob, const std::string& parentAName,
    uint16_t parentBCharType, uint8_t parentBJob, const std::string& parentBName,
    LifeSimDialogue::Personality parentPersA, LifeSimDialogue::Personality parentPersB,
    bool hasParentPersA, std::mt19937& rng) {
    using P  = LifeSimDialogue::Personality;
    using PG = LifeSimDialogue::ProfessionGroup;
    std::uniform_int_distribution<int> pct(1, 100);
    std::uniform_int_distribution<int> allDist(0, static_cast<int>(P::COUNT) - 1);

    if (pct(rng) <= 60) {
        std::vector<P> affinities;
        auto addStoryAffinities = [&](uint16_t ct) {
            switch (ct) {
                case 1:   affinities.insert(affinities.end(), { P::Brave, P::Rebel, P::Bully, P::Chaotic, P::Cranky, P::Hype }); break;       // Malroth
                case 2:   affinities.insert(affinities.end(), { P::Diligent, P::Cranky, P::Stoic, P::Caring, P::Witty }); break;              // Bonanzo
                case 4:   affinities.insert(affinities.end(), { P::Dreamy, P::Caring, P::Bubbly, P::Whimsical, P::Silly }); break;            // Rosie
                case 5:   affinities.insert(affinities.end(), { P::Witty, P::Rebel, P::Chaotic, P::Overdramatic, P::Goofy }); break;          // Brownbeard
                case 6:   affinities.insert(affinities.end(), { P::Energetic, P::Hype, P::Witty, P::Goofy, P::Lazy }); break;                 // Perry
                case 7:   affinities.insert(affinities.end(), { P::Silly, P::Whimsical, P::Chaotic, P::Eccentric, P::Lazy }); break;          // Wrigley
                case 14:  affinities.insert(affinities.end(), { P::Snobby, P::Bully, P::Sassy, P::Fancy, P::Flamboyant }); break;             // Lulu
                case 24:  affinities.insert(affinities.end(), { P::Caring, P::Diligent, P::Hype, P::Gentle, P::Witty }); break;               // Saffron
                case 26:  affinities.insert(affinities.end(), { P::Caring, P::Gentle, P::Shy, P::Fancy, P::Lazy }); break;                    // Lillian
                case 34:  affinities.insert(affinities.end(), { P::Gentle, P::Whimsical, P::Bookish, P::Eccentric, P::Dreamy }); break;       // Pastor Al
                case 57:  affinities.insert(affinities.end(), { P::Bubbly, P::Rebel, P::Sassy, P::Flamboyant, P::Chaotic }); break;           // Britney
                case 59:  affinities.insert(affinities.end(), { P::Diligent, P::Bookish, P::Eccentric, P::Lazy, P::Witty }); break;           // Clayton
                case 89:  affinities.insert(affinities.end(), { P::Rebel, P::Sassy, P::Cranky, P::Bully, P::Witty }); break;                  // Molly
                case 105: affinities.insert(affinities.end(), { P::Cranky, P::Lazy, P::Witty, P::Bully, P::Stoic }); break;                   // Den
                case 106: affinities.insert(affinities.end(), { P::Cranky, P::Bully, P::Proud, P::Rebel, P::Stoic }); break;                  // Magrog
                case 107: affinities.insert(affinities.end(), { P::Flamboyant, P::Fancy, P::Snobby, P::Dramatic, P::Sassy }); break;          // Serge
                case 110: affinities.insert(affinities.end(), { P::Hype, P::Caring, P::Overdramatic, P::Energetic }); break;                  // Dougie
                case 111: affinities.insert(affinities.end(), { P::Flamboyant, P::Bubbly, P::Sassy, P::Rebel, P::Hype }); break;              // Babs
                case 116: affinities.insert(affinities.end(), { P::Hype, P::Brave, P::Rebel, P::Witty, P::Diligent }); break;                 // Digby
                case 217: affinities.insert(affinities.end(), { P::Eccentric, P::Chaotic, P::Whimsical, P::Fancy, P::Silly }); break;         // Ordelia
                case 256:
                case 561: affinities.insert(affinities.end(), { P::Fancy, P::Snobby, P::Proud, P::Dramatic, P::Bookish }); break;             // King
                case 261: affinities.insert(affinities.end(), { P::Bully, P::Overdramatic, P::Snobby, P::Chaotic, P::Silly }); break;         // Warwick
                default: break;
            }
        };
        auto addJobAffinities = [&](uint8_t job, uint16_t ct, const std::string& nm) {
            PG g = LifeSimDialogue::ClassifyParentProfession(job, ct, nm);
            switch (g) {
                case PG::Farmer:       affinities.insert(affinities.end(), { P::Diligent, P::Lazy, P::Caring, P::Whimsical, P::Witty }); break;
                case PG::Soldier:      affinities.insert(affinities.end(), { P::Brave, P::Rebel, P::Bully, P::Cranky, P::Sassy }); break;
                case PG::Merchant:     affinities.insert(affinities.end(), { P::Fancy, P::Snobby, P::Bully, P::Eccentric, P::Cheeky }); break;
                case PG::Miner:        affinities.insert(affinities.end(), { P::Hype, P::Rebel, P::Cranky, P::Lazy, P::Goofy }); break;
                case PG::Bartender:    affinities.insert(affinities.end(), { P::Flamboyant, P::Witty, P::Sassy, P::Rebel, P::Bully }); break;
                case PG::Entertainer:  affinities.insert(affinities.end(), { P::Flamboyant, P::Chaotic, P::Bubbly, P::Overdramatic, P::Silly }); break;
                case PG::Cleric:       affinities.insert(affinities.end(), { P::Gentle, P::Whimsical, P::Fancy, P::Lazy, P::Shy }); break;
                case PG::Sailor:       affinities.insert(affinities.end(), { P::Rebel, P::Chaotic, P::Witty, P::Bully, P::Overdramatic }); break;
                case PG::Royalty:      affinities.insert(affinities.end(), { P::Fancy, P::Snobby, P::Bully, P::Flamboyant, P::Sassy }); break;
                case PG::Partner:      affinities.insert(affinities.end(), { P::Rebel, P::Bully, P::Chaotic, P::Brave, P::Cranky }); break;
                case PG::Craftsman:    affinities.insert(affinities.end(), { P::Diligent, P::Eccentric, P::Cranky, P::Chaotic, P::Lazy }); break;
                case PG::Builder:      affinities.insert(affinities.end(), { P::Rebel, P::Chaotic, P::Bully, P::Lazy, P::Witty, P::Silly, P::Hype }); break;
                case PG::MonsterMagus: affinities.insert(affinities.end(), { P::Whimsical, P::Eccentric, P::Chaotic, P::Gentle, P::Dreamy }); break;
                case PG::MonsterAlly:  affinities.insert(affinities.end(), { P::Chaotic, P::Silly, P::Lazy, P::Whimsical, P::Eccentric }); break;
                default:               affinities.insert(affinities.end(), { P::Bully, P::Chaotic, P::Lazy, P::Rebel, P::Silly, P::Snobby, P::Cranky, P::Sassy }); break;
            }
        };

        if (parentACharType != 0) addStoryAffinities(parentACharType);
        if (parentBCharType != 0) addStoryAffinities(parentBCharType);
        addJobAffinities(parentAJob, parentACharType, parentAName);
        addJobAffinities(parentBJob, parentBCharType, parentBName);
        if (hasParentPersA) {
            affinities.push_back(parentPersA);
            affinities.push_back(parentPersA);
        }
        affinities.push_back(parentPersB);
        affinities.push_back(parentPersB);

        if (!affinities.empty()) {
            std::uniform_int_distribution<size_t> d(0, affinities.size() - 1);
            return affinities[d(rng)];
        }
    }
    return static_cast<P>(allDist(rng));
}

std::string FormatElderTransitionMsg(const std::string& name, uint8_t sex, uint8_t elderJob) {
    const char* poss = (sex == 1) ? "his" : "her";
    char buf[256];
    if (elderJob == 56) {
        snprintf(buf, sizeof(buf), "%s has entered %s golden years as a Village Elder!", name.c_str(), poss);
    } else if (elderJob == 79) {
        snprintf(buf, sizeof(buf), "%s has entered %s golden years as a Wise Sage!", name.c_str(), poss);
    } else {
        snprintf(buf, sizeof(buf), "%s has entered %s golden years as an Elder %s!",
                 name.c_str(), poss, DQB2Mem::MemoryBridge::GetJobName(elderJob));
    }
    return buf;
}

} // namespace

const char* VillagerLifeSimMod::StageName(LifeStage s) {
    switch (s) {
        case LifeStage::Child:    return "Child";
        case LifeStage::Adult:    return "Adult";
        case LifeStage::Elder:    return "Elder";
        case LifeStage::Deceased: return "Deceased";
        case LifeStage::Passed:   return "Remembered";
        default:                  return "Unknown";
    }
}

VillagerLifeSimMod::VillagerLifeContext VillagerLifeSimMod::GetVillagerLifeContext(uint32_t slot) const {
    VillagerLifeContext ctx;
    auto it = m_villagers.find(slot);
    if (it == m_villagers.end()) return ctx;
    const VillagerRecord& v = it->second;
    ctx.found           = true;
    ctx.stage           = v.stage;
    ctx.generation      = v.generation;
    ctx.personality     = v.personality;
    ctx.partnerSlot     = v.partnerSlot;
    ctx.parentASlot     = v.parentASlot;
    ctx.parentBSlot     = v.parentBSlot;
    ctx.parentAName     = v.parentAName;
    ctx.parentBName     = v.parentBName;
    ctx.parentASex      = ResolveParentSex(v.parentASlot, v.parentAName, v.parentASex, 0);
    ctx.parentBSex      = ResolveParentSex(v.parentBSlot, v.parentBName, v.parentBSex, 0);
    ctx.parentAJob      = v.parentAJob;
    ctx.parentBJob      = v.parentBJob;
    ctx.isBuildersChild = (v.parentASlot == 0 || v.parentBSlot == 0);
    uint16_t ctA = ResolveParentCharType(v.parentASlot, v.parentAName, v.parentACharType);
    uint16_t ctB = ResolveParentCharType(v.parentBSlot, v.parentBName, v.parentBCharType);
    MonsterKind mkA = DetectMonsterKind(ctA, v.parentAJob, v.parentAName);
    MonsterKind mkB = DetectMonsterKind(ctB, v.parentBJob, v.parentBName);
    ctx.hasMonsterParent = (mkA != MonsterKind::None || mkB != MonsterKind::None);
    if (!v.monsterHeritage.empty()) {
        ctx.monsterHeritage = v.monsterHeritage;
    } else if (mkA == MonsterKind::Magus || mkB == MonsterKind::Magus) {
        ctx.monsterHeritage = "Half-Magus";
    } else if (mkA == MonsterKind::Worm || mkB == MonsterKind::Worm) {
        ctx.monsterHeritage = "Earthworm-Blessed";
    } else if (ctx.hasMonsterParent) {
        ctx.monsterHeritage = "Monster-Touched";
    }
    ctx.socialClass  = GetEffectiveSocialClass(v);
    ctx.nobleTitle   = GetEffectiveNobleTitle(v);
    ctx.callingTitle = GetEffectiveCallingTitle(v);
    ctx.estateName   = v.estateName;
    ctx.storyAct     = m_currentStoryAct;
    if (v.partnerSlot >= 0) {
        auto pit = m_villagers.find(static_cast<uint32_t>(v.partnerSlot));
        if (pit != m_villagers.end()) ctx.partnerName = pit->second.name;
    }
    return ctx;
}

void VillagerLifeSimMod::OnInit(const std::wstring& modsDir) {
    if(!m_revisionState.Init())return;
    if(!m_revisionState.Managed()) m_statePath = modsDir + L"\\lifesim_state.json";
    // Seed RNG with true OS entropy + high-res counters so boy/girl, names, personalities & careers vary every run!
    std::random_device rd;
    uint32_t seedVal = rd() ^ static_cast<uint32_t>(GetTickCount64()) ^ (GetCurrentProcessId() * 2654435761u);
    m_rng.seed(seedVal);
    LoadStateFile();
    DQB2Log::Write("LifeSim: Initialized v3.5.2 (day=%d, tracked=%zu, graves=%zu, ancestors=%zu, storyAct=%s, maxIslandRes=%d, storyAge=%s, fastMode=%s[%.0fs/%.0fs/%.0fs], dayAge=[%dd/%dd/%d-%dd], playerAge=%s[paused=%s,test=%s,%.0fs/%.0fs,autoChild=%s], birth=[%d%%/%dd], toasts=%s)",
                   m_currentDay, m_villagers.size(), m_buriedGraves.size(), m_builderAncestors.size(),
                   LifeSimDialogue::GetStoryActName(m_currentStoryAct),
                   m_maxResidentsPerIsland,
                   m_protectStoryNpcs ? "Protected" : "Active+Succession",
                   m_enableFastRealTimeAging ? "ON" : "OFF",
                   m_childRealSeconds, m_adultRealSeconds, m_elderRealSeconds,
                   m_childDays, m_adultDays, m_elderMinDays, m_elderMaxDays,
                   m_enablePlayerAging ? "ON" : "OFF",
                   m_pausePlayerAging ? "ON" : "OFF",
                   m_enablePlayerFastAgingTest ? "ON" : "OFF",
                   m_playerTestAdultSeconds, m_playerTestElderSeconds,
                   m_playerTestAutoChild ? "ON" : "OFF",
                   m_birthChancePct, m_birthCooldownDays,
                   m_showLifeEventToasts ? "ON" : "OFF");
}

void VillagerLifeSimMod::OnEnable() {
    if(!m_revisionState.CanRun()){m_enabled=false;return;}
    DQB2Log::Write("LifeSim: Mod ENABLED");
    if (m_showLifeEventToasts) {
        ModManager::Instance().PushToast("Villager Life Sim",
            "Life Sim enabled! [T] Mod Chat/Grave, [G] Start Family. Fallen elders use DQB2's native Carry & Coffin!", 6.0f);
    }
}

void VillagerLifeSimMod::OnDisable() {
    if(m_revisionState.Managed()){m_revisionState.Retire();return;}
    SaveStateFile();
    DQB2Log::Write("LifeSim: Mod DISABLED (state saved)");
}

std::string VillagerLifeSimMod::GenerateChildName(uint8_t sex) {
    const char* const* pool = (sex == 1) ? kBoyNames : kGirlNames;
    size_t count = (sex == 1)
        ? (sizeof(kBoyNames) / sizeof(kBoyNames[0]))
        : (sizeof(kGirlNames) / sizeof(kGirlNames[0]));

    // Prefer a name not already used by any living, deceased, or memorialized villager so siblings get distinct names!
    std::vector<const char*> unusedAll;
    std::vector<const char*> unusedLiving;
    unusedAll.reserve(count);
    unusedLiving.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        bool takenLiving = false;
        for (const auto& kv : m_villagers) {
            if (kv.second.name == pool[i]) {
                takenLiving = true;
                break;
            }
        }
        bool takenEver = takenLiving;
        if (!takenEver) {
            for (const auto& m : m_memorial) {
                if (m.name == pool[i]) { takenEver = true; break; }
            }
        }
        if (!takenEver) {
            for (const auto& g : m_buriedGraves) {
                if (g.name == pool[i]) { takenEver = true; break; }
            }
        }
        if (!takenEver)   unusedAll.push_back(pool[i]);
        if (!takenLiving) unusedLiving.push_back(pool[i]);
    }
    if (!unusedAll.empty()) {
        std::uniform_int_distribution<size_t> dist(0, unusedAll.size() - 1);
        return unusedAll[dist(m_rng)];
    }
    if (!unusedLiving.empty()) {
        std::uniform_int_distribution<size_t> dist(0, unusedLiving.size() - 1);
        return unusedLiving[dist(m_rng)];
    }
    std::uniform_int_distribution<size_t> dist(0, count - 1);
    return pool[dist(m_rng)];
}

uint16_t VillagerLifeSimMod::PickRandomAdultFace(uint8_t sex) {
    // Verified clean non-glasses faces on DQB2 standard human skeletons (80/79 Male, 92/91 Female) from LINKDATA E=431!
    static const uint16_t kMaleFaces[]   = { 1, 12, 13, 14, 15 };
    static const uint16_t kFemaleFaces[] = { 2, 16, 17, 18, 19 };
    if (sex == 1) {
        std::uniform_int_distribution<size_t> d(0, (sizeof(kMaleFaces) / sizeof(kMaleFaces[0])) - 1);
        return kMaleFaces[d(m_rng)];
    }
    std::uniform_int_distribution<size_t> d(0, (sizeof(kFemaleFaces) / sizeof(kFemaleFaces[0])) - 1);
    return kFemaleFaces[d(m_rng)];
}

uint16_t VillagerLifeSimMod::PickRandomAdultHair(uint8_t sex) {
    // STRICTLY verified bare-headed customizable hairstyles ONLY (from LINKDATA.BIN E=431)!
    // Male:   14=SpikyUp, 15=PartedCurtains, 16=MessyFringe, 17=SweptMedium, 41=SpikyHero
    // Female: 18=HighPonytail, 19=SleekBob, 20=CuteBob, 21=LongWavy, 23=PartedShoulder, 39=SidePonytail, 42=BuilderPonytail
    // (Hats, helmets, bunny ears, & nun veils are assigned intentionally via PickHairForJobAndBody so 3D ALWAYS matches portraits!)
    static const uint16_t kMaleHairs[]   = { 14, 15, 16, 17, 41 };
    static const uint16_t kFemaleHairs[] = { 18, 19, 20, 21, 23, 39, 42 };
    if (sex == 1) {
        std::uniform_int_distribution<size_t> d(0, (sizeof(kMaleHairs) / sizeof(kMaleHairs[0])) - 1);
        return kMaleHairs[d(m_rng)];
    }
    std::uniform_int_distribution<size_t> d(0, (sizeof(kFemaleHairs) / sizeof(kFemaleHairs[0])) - 1);
    return kFemaleHairs[d(m_rng)];
}

uint16_t VillagerLifeSimMod::PickHairForJobAndBody(uint8_t sex, uint8_t job, uint16_t bodyModel) {
    // Pairs job-authentic headwear (straw hats for Farmers, color-matched helmets for Soldiers,
    // green cap for Merchants, veil for Nuns, bunny ears for Dancers, long locks for Bards) with clean bare hairstyles!
    // Every single ID returned here maps 1-to-1 to its exact portrait tile in SelectPortraitSpec!
    std::uniform_int_distribution<int> pct(1, 100);
    if (sex == 1) {
        if (bodyModel == 107 || job == 17 || job == 3 || job == 18 || job == 28 || job == 50) {
            return (pct(m_rng) <= 55) ? 26 : PickRandomAdultHair(1); // 55% Farmer Straw Hat, 45% bare hair
        }
        if (bodyModel == 103 || job == 6)  return (pct(m_rng) <= 60) ? 24 : PickRandomAdultHair(1); // Blue Soldier Helmet
        if (bodyModel == 144 || job == 61) return (pct(m_rng) <= 60) ? 60 : PickRandomAdultHair(1); // Red Soldier Helmet
        if (bodyModel == 145 || job == 60) return (pct(m_rng) <= 60) ? 61 : PickRandomAdultHair(1); // Green Healer Helmet
        if (bodyModel == 99  || job == 5)  return (pct(m_rng) <= 60) ? 22 : PickRandomAdultHair(1); // Merchant Green Hat
        if (bodyModel == 131 || job == 13) return 71;                                               // Bard Long Hair
        return PickRandomAdultHair(1);
    } else {
        if (bodyModel == 109 || job == 17 || job == 3 || job == 18 || job == 28 || job == 50) {
            return (pct(m_rng) <= 55) ? 27 : PickRandomAdultHair(2); // 55% Farmer Straw Hat, 45% bare hair
        }
        if (bodyModel == 105 || job == 6)  return (pct(m_rng) <= 60) ? 25 : PickRandomAdultHair(2); // Blue Soldier Helmet
        if (bodyModel == 146 || job == 61) return (pct(m_rng) <= 60) ? 62 : PickRandomAdultHair(2); // Red Soldier Helmet
        if (bodyModel == 147 || job == 60) return (pct(m_rng) <= 60) ? 63 : PickRandomAdultHair(2); // Green Healer Helmet
        if (bodyModel == 136 || job == 11) return 38;                                               // Nun Veil / Habit
        if (bodyModel == 66  || job == 9)  return 65;                                               // Dancer Bunny Ears
        if (bodyModel == 138 || job == 14) return (pct(m_rng) <= 65) ? 39 : PickRandomAdultHair(2); // Singer Side Ponytail
        return PickRandomAdultHair(2);
    }
}

uint8_t VillagerLifeSimMod::ResolveParentSex(
    int parentSlot, const std::string& parentName, uint8_t storedSex, uint8_t builderSex) const {
    if (storedSex == 1 || storedSex == 2) return storedSex;
    if (parentSlot == 0 && (builderSex == 1 || builderSex == 2)) return builderSex;
    if (parentSlot > 0) {
        auto it = m_villagers.find(static_cast<uint32_t>(parentSlot));
        if (it != m_villagers.end() && (it->second.sex == 1 || it->second.sex == 2)) {
            if (parentName.empty() || it->second.name == parentName) return it->second.sex;
        }
    }
    if (!parentName.empty()) {
        for (const auto& kv : m_villagers) {
            if (kv.second.name == parentName && (kv.second.sex == 1 || kv.second.sex == 2)) return kv.second.sex;
        }
        for (auto it = m_memorial.rbegin(); it != m_memorial.rend(); ++it) {
            if (it->name == parentName && (it->sex == 1 || it->sex == 2)) return it->sex;
        }
        for (auto it = m_buriedGraves.rbegin(); it != m_buriedGraves.rend(); ++it) {
            if (it->name == parentName && (it->sex == 1 || it->sex == 2)) return it->sex;
        }
        uint8_t storySex = InferKnownStorySex(0, parentName);
        if (storySex != 0) return storySex;
    }
    return 0;
}

uint16_t VillagerLifeSimMod::ResolveParentCharType(
    int parentSlot, const std::string& parentName, uint16_t storedCharType) const {
    if (storedCharType != 0) return storedCharType;
    if (parentSlot > 0) {
        auto it = m_villagers.find(static_cast<uint32_t>(parentSlot));
        if (it != m_villagers.end() && (parentName.empty() || it->second.name == parentName)) {
            return it->second.charType;
        }
    }
    if (!parentName.empty()) {
        for (const auto& kv : m_villagers) {
            if (kv.second.name == parentName) return kv.second.charType;
        }
        for (auto it = m_memorial.rbegin(); it != m_memorial.rend(); ++it) {
            if (it->name == parentName) return it->charType;
        }
        if (parentName == "Pastor Al") return 34;
        if (parentName == "Wrigley")   return 7;
        if (parentName == "Malroth")   return 1;
    }
    return 0;
}

void VillagerLifeSimMod::AssignAdultAndElderDestiny(
    VillagerRecord& rec,
    uint8_t parentAJob, uint16_t parentACharType, const std::string& parentAName,
    uint8_t parentBJob, uint16_t parentBCharType, const std::string& parentBName) {

    using P  = LifeSimDialogue::Personality;
    using PG = LifeSimDialogue::ProfessionGroup;
    const AdultArchetype* pool = (rec.sex == 1) ? kMaleAdults : kFemaleAdults;
    size_t poolCount = (rec.sex == 1)
        ? (sizeof(kMaleAdults) / sizeof(kMaleAdults[0]))
        : (sizeof(kFemaleAdults) / sizeof(kFemaleAdults[0]));

    const bool hasBuilderParent = (parentAJob == DQB2Mem::kBuilderJobId || parentBJob == DQB2Mem::kBuilderJobId);
    const bool hasRoyalParent   = (parentAJob == 12 || parentBJob == 12);

    const PG gA = LifeSimDialogue::ClassifyParentProfession(parentAJob, parentACharType, parentAName);
    const PG gB = LifeSimDialogue::ClassifyParentProfession(parentBJob, parentBCharType, parentBName);
    const bool hasEntertainerParent = (gA == PG::Entertainer || gB == PG::Entertainer || gA == PG::Bartender || gB == PG::Bartender);
    const bool hasSoldierParent     = (gA == PG::Soldier || gB == PG::Soldier || gA == PG::Partner || gB == PG::Partner);
    const bool hasClericParent      = (gA == PG::Cleric || gB == PG::Cleric || gA == PG::MonsterMagus || gB == PG::MonsterMagus);
    const bool hasMagusParent       = (gA == PG::MonsterMagus || gB == PG::MonsterMagus || rec.monsterHeritage.find("Magus") != std::string::npos);

    auto pickAdultMatching = [&](const std::vector<PG>& allowedGroups, bool allowDancer) -> const AdultArchetype* {
        std::vector<size_t> matches;
        for (size_t i = 0; i < poolCount; ++i) {
            if (!allowDancer && pool[i].job == 9) continue; // Only Dancer if Entertainer/Bartender parent!
            if (std::find(allowedGroups.begin(), allowedGroups.end(), pool[i].group) != allowedGroups.end()) {
                matches.push_back(i);
            }
        }
        if (matches.empty()) return nullptr;
        std::uniform_int_distribution<size_t> d(0, matches.size() - 1);
        return &pool[matches[d(m_rng)]];
    };

    // Map any parent ProfessionGroup (including Builder, Partner, MonsterMagus, MonsterAlly) to fitting Adult career groups!
    auto targetGroupsForParent = [&](PG g) -> std::vector<PG> {
        switch (g) {
            case PG::Farmer:
            case PG::MonsterAlly:
                return { PG::Farmer };
            case PG::Soldier:
            case PG::Partner:
                return { PG::Soldier };
            case PG::Merchant:
                return { PG::Merchant };
            case PG::Entertainer:
                return { PG::Entertainer };
            case PG::Bartender:
                return (rec.sex == 1) ? std::vector<PG>{ PG::Bartender } : std::vector<PG>{ PG::Entertainer, PG::Merchant };
            case PG::Cleric:
                return (rec.sex == 2) ? std::vector<PG>{ PG::Cleric } : std::vector<PG>{ PG::Villager, PG::Entertainer };
            case PG::MonsterMagus:
                // Pastor Al loves crops, gentle service, and quiet wisdom -> Farmer / Nun (F) / Bard (M) / Villager!
                if (rec.sex == 2 && (rec.personality == P::Bookish || rec.personality == P::Gentle || rec.personality == P::Caring || rec.personality == P::Shy)) {
                    return { PG::Cleric, PG::Farmer };
                }
                if (rec.sex == 1 && (rec.personality == P::Dreamy || rec.personality == P::Dramatic || rec.personality == P::Goofy)) {
                    return { PG::Entertainer, PG::Farmer };
                }
                return { PG::Farmer, PG::Villager };
            case PG::Builder: {
                // Builder children inherit creative versatility shaped by their own personality!
                std::vector<PG> out;
                if (rec.personality == P::Brave || rec.personality == P::Adventurous || rec.personality == P::Proud ||
                    rec.personality == P::Hype || rec.personality == P::Cranky || rec.personality == P::Bully || rec.personality == P::Rebel) {
                    out = { PG::Soldier, PG::Merchant, PG::Farmer };
                } else if (rec.personality == P::Dramatic || rec.personality == P::Goofy || rec.personality == P::Cheeky ||
                           rec.personality == P::Flamboyant || rec.personality == P::Bubbly || rec.personality == P::Silly ||
                           rec.personality == P::Witty || rec.personality == P::Overdramatic || rec.personality == P::Sassy ||
                           rec.personality == P::Chaotic) {
                    out = { PG::Entertainer, PG::Merchant, PG::Bartender };
                } else if (rec.personality == P::Fancy || rec.personality == P::Snobby || rec.personality == P::Eccentric) {
                    out = { PG::Merchant, PG::Entertainer, PG::Villager };
                } else if (rec.personality == P::Bookish || rec.personality == P::Gentle || rec.personality == P::Caring ||
                           rec.personality == P::Whimsical || rec.personality == P::Lazy) {
                    out = (rec.sex == 2) ? std::vector<PG>{ PG::Cleric, PG::Farmer, PG::Villager }
                                         : std::vector<PG>{ PG::Farmer, PG::Merchant, PG::Villager };
                } else {
                    out = { PG::Farmer, PG::Merchant, PG::Villager };
                }
                return out;
            }
            case PG::Miner:
            case PG::Craftsman:
                return { PG::Merchant, PG::Farmer, PG::Villager };
            case PG::Sailor:
                return { PG::Merchant, PG::Soldier, PG::Villager };
            case PG::Royalty:
                return { PG::Soldier, PG::Merchant, PG::Villager };
            default:
                return { PG::Villager, PG::Farmer };
        }
    };

    std::uniform_int_distribution<int> pct(1, 100);
    const AdultArchetype* chosenAdult = nullptr;
    rec.dominantParent = 0;
    rec.callingSummary.clear();

    const bool hasParentInfo = (!parentAName.empty() && !parentBName.empty());

    if (hasParentInfo && gA != gB) {
        // Mixed-profession parents! Personality gently tilts which parent the child takes after more!
        int wA = 42 + PersonalityJobAffinity(rec.personality, gA) * 18;
        int wB = 42 + PersonalityJobAffinity(rec.personality, gB) * 18;
        int wInd = 14;
        std::uniform_int_distribution<int> rollDist(1, wA + wB + wInd);
        int roll = rollDist(m_rng);

        if (roll <= wA) {
            rec.dominantParent = 1;
            chosenAdult = pickAdultMatching(targetGroupsForParent(gA), hasEntertainerParent);
        } else if (roll <= wA + wB) {
            rec.dominantParent = 2;
            chosenAdult = pickAdultMatching(targetGroupsForParent(gB), hasEntertainerParent);
        } else {
            rec.dominantParent = 0;
        }
    } else if (hasParentInfo && gA == gB) {
        // Both parents share the same profession: 82% carry on the family tradition!
        if (pct(m_rng) <= 82) {
            chosenAdult = pickAdultMatching(targetGroupsForParent(gA), hasEntertainerParent);
        }
    } else {
        // Gen-1 / unknown parents fallback
        if (parentAJob != 35 && parentAJob != 80 && parentAJob != 56 && pct(m_rng) <= 80) {
            chosenAdult = pickAdultMatching(targetGroupsForParent(gA), hasEntertainerParent);
        }
    }

    if (!chosenAdult) {
        // Grounded village/island-culture fallback (~75% reflects local island culture, ~25% outside variety!)
        std::vector<PG> grounded;
        const bool preferLocalCulture = (pct(m_rng) <= 75);
        if (preferLocalCulture) {
            if (rec.island == 2 || (rec.island == 1 && rec.place == 1)) {
                // Furrowfield / Green Gardens: rustic farming & pastoral village culture!
                grounded = { PG::Farmer, PG::Farmer, PG::Farmer, PG::Villager, PG::Villager };
            } else if (rec.island == 3 || (rec.island == 1 && rec.place == 2)) {
                // Khrumbul-Dun / Scarlet Sands: lively mining/desert tavern, merchant & performer culture!
                grounded = { PG::Merchant, PG::Merchant, PG::Bartender, PG::Entertainer, PG::Villager };
            } else if (rec.island == 4 || (rec.island == 1 && rec.place == 3)) {
                // Moonbrooke / Cerulean Steppe: fortress knights, healers, clerics & royal retainers!
                grounded = { PG::Soldier, PG::Soldier, PG::Soldier, PG::Cleric, PG::Entertainer, PG::Villager };
            } else {
                grounded = { PG::Villager, PG::Farmer, PG::Merchant };
            }
        } else {
            grounded = { PG::Villager, PG::Farmer, PG::Merchant };
            if (hasSoldierParent || (hasBuilderParent && (rec.personality == P::Brave || rec.personality == P::Adventurous || rec.personality == P::Proud || rec.personality == P::Energetic))) {
                grounded.push_back(PG::Soldier);
            }
            if (hasClericParent || rec.personality == P::Bookish || rec.personality == P::Gentle || rec.personality == P::Caring) {
                grounded.push_back(PG::Cleric);
            }
            if (hasEntertainerParent || (hasBuilderParent && (rec.personality == P::Dramatic || rec.personality == P::Goofy || rec.personality == P::Cheeky))) {
                grounded.push_back(PG::Entertainer);
                grounded.push_back(PG::Bartender);
            }
        }
        chosenAdult = pickAdultMatching(grounded, hasEntertainerParent || rec.island == 3 || (rec.island == 1 && rec.place == 2));
    }
    if (!chosenAdult) {
        chosenAdult = &pool[0];
    }

    rec.adultCharType = chosenAdult->charType;
    rec.adultJob      = chosenAdult->job;
    rec.adultBody     = chosenAdult->body;
    rec.adultVoice    = chosenAdult->voice;
    rec.adultFace     = PickRandomAdultFace(rec.sex);
    rec.adultHair     = PickHairForJobAndBody(rec.sex, rec.adultJob, rec.adultBody);

    // Build crisp, human-readable calling summary for Villager Profile & Family Tree tooltip!
    if (hasParentInfo) {
        const char* adultJobLabel = DQB2Mem::MemoryBridge::GetJobName(rec.adultJob);
        if (gA == gB) {
            if (chosenAdult->group == gA || (gA == PG::Partner && chosenAdult->group == PG::Soldier)) {
                rec.callingSummary = std::string("Carries on the family tradition (") + adultJobLabel + ")";
            } else {
                rec.callingSummary = std::string("Branched out from family roots -> ") + adultJobLabel;
            }
        } else if (rec.dominantParent == 1) {
            rec.callingSummary = "Takes more after " + parentAName + " (" + LifeSimDialogue::GetProfessionGroupLabel(gA) + ") -> " + adultJobLabel;
        } else if (rec.dominantParent == 2) {
            rec.callingSummary = "Takes more after " + parentBName + " (" + LifeSimDialogue::GetProfessionGroupLabel(gB) + ") -> " + adultJobLabel;
        } else {
            rec.callingSummary = std::string("Blends both parents' talents -> ") + adultJobLabel;
        }
    }

    // Match the Elder outfit directly to the villager's own Adult career & family background!
    // Royal/King outfit is STRICTLY reserved for literal children of a King (job == 12)!
    const PG ownGroup = chosenAdult->group;
    const ElderArchetype* chosenElder = nullptr;

    if (rec.sex == 1 && hasRoyalParent && pct(m_rng) <= 65) {
        chosenElder = &kMaleRoyalElder;
    } else {
        const ElderArchetype* ePool = (rec.sex == 1) ? kMaleElders : kFemaleElders;
        size_t eCount = (rec.sex == 1)
            ? (sizeof(kMaleElders) / sizeof(kMaleElders[0]))
            : (sizeof(kFemaleElders) / sizeof(kFemaleElders[0]));

        std::vector<size_t> exactMatches;
        std::vector<size_t> humbleMatches;
        for (size_t i = 0; i < eCount; ++i) {
            PG eg = ePool[i].group;
            if (eg == ownGroup) {
                exactMatches.push_back(i);
            }
            if (eg == PG::Villager) {
                humbleMatches.push_back(i);
            }
            // Half-Magus / Cleric / Bookish / Gentle elders may blossom into a Wise Sage / Elder Nun
            if (eg == PG::Cleric && (hasClericParent || hasMagusParent || rec.personality == P::Bookish || rec.personality == P::Stoic)) {
                exactMatches.push_back(i);
                if (hasMagusParent) exactMatches.push_back(i); // Extra Magus sage weight!
            }
            // Only children of Soldiers/Fighters (or who grew up as Soldiers) wear veteran armor as Elders!
            if (eg == PG::Soldier && (ownGroup == PG::Soldier || hasSoldierParent)) {
                exactMatches.push_back(i);
            }
        }

        if (!exactMatches.empty() && pct(m_rng) <= 65) {
            std::uniform_int_distribution<size_t> ed(0, exactMatches.size() - 1);
            chosenElder = &ePool[exactMatches[ed(m_rng)]];
        } else if (!humbleMatches.empty()) {
            std::uniform_int_distribution<size_t> hd(0, humbleMatches.size() - 1);
            chosenElder = &ePool[humbleMatches[hd(m_rng)]];
        } else {
            chosenElder = &ePool[0];
        }
    }

    rec.elderCharType = chosenElder->charType;
    rec.elderJob      = chosenElder->job;
    rec.elderBody     = chosenElder->body;
    rec.elderFace     = chosenElder->face;
    rec.elderHair     = chosenElder->hair;
    rec.elderVoice    = chosenElder->voice;
}

bool VillagerLifeSimMod::AreDirectlyRelated(const VillagerRecord& a, const VillagerRecord& b) const {
    if (a.parentASlot == static_cast<int>(b.slot) || a.parentBSlot == static_cast<int>(b.slot) ||
        b.parentASlot == static_cast<int>(a.slot) || b.parentBSlot == static_cast<int>(a.slot)) {
        return true;
    }
    if (a.parentASlot >= 0 && (a.parentASlot == b.parentASlot || a.parentASlot == b.parentBSlot)) {
        return true;
    }
    if (a.parentBSlot >= 0 && (a.parentBSlot == b.parentASlot || a.parentBSlot == b.parentBSlot)) {
        return true;
    }
    return false;
}

void VillagerLifeSimMod::ApplyCompletedSpawns(DQB2Mem::MemoryBridge& mem) {
    auto done = mem.ConsumeCompletedSpawns();
    if (done.empty()) return;

    bool changed = false;
    for (const auto& cs : done) {
        auto it = m_villagers.find(cs.slot);
        if (it == m_villagers.end()) continue;
        if (!cs.success) {
            m_villagers.erase(it);
            changed = true;
            continue;
        }
        if (cs.finalCharType != 0 && it->second.charType != cs.finalCharType) {
            it->second.charType = cs.finalCharType;
            changed = true;
        }
    }
    if (changed) {
        SaveStateFile();
        SyncFromGameMemory(mem); // Immediately register newly spawned child in live Actor position watchList!
    }
}

void VillagerLifeSimMod::ApplyCompletedTransforms(DQB2Mem::MemoryBridge& mem) {
    auto done = mem.ConsumeCompletedTransforms();
    if (done.empty()) return;

    bool changed = false;
    for (const auto& ct : done) {
        if (!ct.success) continue;
        auto it = m_villagers.find(ct.oldSlot);
        if (it == m_villagers.end()) continue;

        VillagerRecord rec = std::move(it->second);
        rec.charType = ct.finalCharType;

        if (ct.newSlot != ct.oldSlot) {
            m_villagers.erase(it);
            rec.slot = ct.newSlot;
            m_villagers[ct.newSlot] = std::move(rec);

            // Remap any family/partner/relationship/UI references from oldSlot -> newSlot
            for (auto& kv : m_villagers) {
                if (kv.second.partnerSlot == static_cast<int>(ct.oldSlot)) kv.second.partnerSlot = static_cast<int>(ct.newSlot);
                if (kv.second.parentASlot == static_cast<int>(ct.oldSlot)) kv.second.parentASlot = static_cast<int>(ct.newSlot);
                if (kv.second.parentBSlot == static_cast<int>(ct.oldSlot)) kv.second.parentBSlot = static_cast<int>(ct.newSlot);
                for (auto& rel : kv.second.npcRelations) {
                    if (rel.otherSlot == ct.oldSlot) rel.otherSlot = ct.newSlot;
                }
            }
            if (m_selectedSlot == static_cast<int>(ct.oldSlot)) m_selectedSlot = static_cast<int>(ct.newSlot);
            if (m_builderSpouseSlot == static_cast<int>(ct.oldSlot)) m_builderSpouseSlot = static_cast<int>(ct.newSlot);
            if (m_giftTargetSlot == ct.oldSlot) m_giftTargetSlot = ct.newSlot;
            if (m_bestowTargetSlot == ct.oldSlot) m_bestowTargetSlot = ct.newSlot;
            if (m_dialogueBox.speakerSlot == ct.oldSlot) m_dialogueBox.speakerSlot = ct.newSlot;
            if (m_familyPrompt.targetSlot == ct.oldSlot) {
                m_familyPrompt.targetSlot = ct.newSlot;
            }
        } else {
            it->second = std::move(rec);
        }
        changed = true;
    }

    if (changed) {
        SaveStateFile();
        SyncFromGameMemory(mem); // Immediately register newly transformed Adult/Elder slot in live position watchList!
    }
}

void VillagerLifeSimMod::OnTick(float dt, DQB2Mem::MemoryBridge& mem) {
    if(m_revisionState.Managed()&&(!IsEnabled()||!m_revisionState.CanRun()))return;
    if (!mem.IsInGame() || !mem.HasNpcTable()) {
        m_prevTimeOfDay = -1.0f;
        m_worldLoadedSeconds = 0.0f;
        m_dayAdvanceDebounceSec = 0.0f;
        m_hasSyncedOnce = false;
        m_activeProximityPairs.clear();
        m_adultsBondingNow.clear();
        m_dialogueBox.active = false;
        m_familyPrompt.active = false;
        m_graveBox.active = false;
        m_bestowModalOpen = false;
        m_giftModalOpen = false;
        m_playerCollapseVignetteActive = false;
        m_successionModalOpen = false;
        m_builderLookSyncedThisSession = false;
        m_lastTodForMenuPause = -1.0f;
        m_todUnchangedSec = 0.0f;
        m_agingPausedByNativeMenu = false;
        m_nearbyInfo = {};
        return;
    }

    m_worldLoadedSeconds += dt;
    if (m_dayAdvanceDebounceSec > 0.0f) {
        m_dayAdvanceDebounceSec = (std::max)(0.0f, m_dayAdvanceDebounceSec - dt);
    }

    // Apply any finished live 3D newborn spawns & Child -> Adult -> Elder slot/type updates right away!
    ApplyCompletedSpawns(mem);
    ApplyCompletedTransforms(mem);

    m_syncTimer += dt;
    if (!m_hasSyncedOnce || m_syncTimer >= 2.0f) {
        m_syncTimer = 0.0f;
        bool first = !m_hasSyncedOnce;
        SyncFromGameMemory(mem);
        m_hasSyncedOnce = true;
        if (first) {
            int mCnt = 0, fCnt = 0;
            uint8_t curIsl = mem.GetSnapshot().currentIsland;
            for (const auto& kv : m_villagers) {
                if (kv.second.isAlive && kv.second.island == curIsl && kv.second.stage == LifeStage::Adult) {
                    if (kv.second.sex == 1) mCnt++;
                    else if (kv.second.sex == 2) fCnt++;
                }
            }
            DQB2Log::Write("LifeSim: First sync complete! Total tracked humans=%zu, on %s: %d adult males, %d adult females.",
                           m_villagers.size(), DQB2Mem::MemoryBridge::GetIslandName(curIsl), mCnt, fCnt);
        }
    }

    // 1) Keep DQB2 Story Progression stage synced (islands visited + recruited Story NPCs + endgame flag!)
    UpdateStoryProgress(mem);

    // 2) Real-time 30-second Male + Female Proximity Child Spawn check (every 0.5s)
    m_proximityPollTimer += dt;
    if (m_proximityPollTimer >= 0.5f) {
        float step = m_proximityPollTimer;
        m_proximityPollTimer = 0.0f;
        if (m_enableProximityBirth) {
            ProcessProximityBirths(step, mem);
        } else {
            m_activeProximityPairs.clear();
        }
    }

    // 2b) Organic NPC-to-NPC social interactions, friendships, rivalries & memories when standing near each other!
    ProcessNpcSocialProximity(dt, mem);

    // 2) Real-time Live Aging (Child -> 20s -> Adult -> 20s -> Elder -> 10s -> Deceased)
    if (m_enableFastRealTimeAging) {
        ProcessFastRealTimeAging(dt, mem);
    }

    // 2c) Player (Builder) Live Aging, Visual Elder Transition & Collapse -> Dynasty Succession!
    UpdatePlayerAgingAndCollapse(dt, mem);

    // 3) Live Dragon Quest Dialogue, Builder-NPC Family Prompt & Buried Grave Epitaphs
    m_nearbyInfo = {};
    if (m_enableDialogueBox || m_enableBuilderFamily) {
        UpdateDialogueSystem(dt, mem);
    } else {
        m_dialogueBox.active = false;
        m_familyPrompt.active = false;
    }

    // 4) Native DQB2 Deceased Elder Memorial & Grave Epitaph Watcher (zero custom carry/bury keys!)
    UpdateBurialAndGraveSystem(dt, mem);

    // 5) Watch DQB2 TimeOfDay (0..1200, ~20m08s per full day-night cycle) wrap across Dawn!
    // Triggers BOTH on natural 20m08s midnight->dawn wrap (1199 -> 0) AND when sleeping in a bed at Dusk/Evening/Night (600+ -> 0)!
    // Guard against save-load / tutorial cutscene TimeOfDay jumps during the first 10s in world!
    float tod = mem.GetSnapshot().timeOfDay;
    if (m_prevTimeOfDay >= 0.0f && m_worldLoadedSeconds >= 10.0f && m_dayAdvanceDebounceSec <= 0.0f) {
        if (m_prevTimeOfDay > 500.0f && tod < 250.0f) {
            m_dayAdvanceDebounceSec = 4.0f;
            AdvanceOneDay(mem);
        }
    }
    m_prevTimeOfDay = tod;
}

void VillagerLifeSimMod::SyncFromGameMemory(DQB2Mem::MemoryBridge& mem) {
    // If the player switched to a DIFFERENT Builder save file, start clean so two saves never mix family trees!
    const std::string curBuilderName = mem.GetSnapshot().builderName;
    if (!curBuilderName.empty()) {
        if (!m_savedBuilderName.empty() && m_savedBuilderName != curBuilderName) {
            DQB2Log::Write("LifeSim [SaveSwitch]: Builder changed '%s' -> '%s'; clearing previous save's family trees & memorials!",
                           m_savedBuilderName.c_str(), curBuilderName.c_str());
            m_villagers.clear();
            m_memorial.clear();
            m_buriedGraves.clear();
            m_chronicle.clear();
            m_pairAffinity.clear();
            m_pairDailyRelGain.clear();
            m_pairDailyAffGain.clear();
            m_pairDailyGainDay = 0;
            m_proximityTimers.clear();
            m_proximityCooldowns.clear();
            m_builderSpouseSlot = -1;
            m_builderLastChildDay = -999;
            m_currentDay = 1;
            m_familyTreeFocusSlot = -1;
            m_familyTreeFocusName.clear();
            m_selectedSlot = -1;
            m_storyPersonalitiesSeeded = false;
            m_builderProfile = BuilderProfile{};
            m_builderAncestors.clear();
            m_nextBuilderAncestorId = 1000;
            m_builderProfileInitialized = false;
            m_builderLookSyncedThisSession = false;
            m_playerCollapseVignetteActive = false;
            m_successionModalOpen = false;
        }
        m_savedBuilderName = curBuilderName;
    }
    SyncBuilderProfileFromRam(mem);

    auto residents = mem.ReadActiveResidents(0);
    std::map<uint32_t, bool> seen;
    std::vector<DQB2Mem::TrackedActorQuery> watchList;
    const uint8_t curIsland = mem.GetSnapshot().currentIsland;

    // Identify Elders permanently entombed inside closed Coffins so we NEVER re-import them as living villagers!
    // Never hijack a freshly deceased unburied Elder sharing a recycled generic slot (e.g., after reloading an earlier save).
    std::set<uint32_t> entombedSlots;
    for (const auto& g : m_buriedGraves) {
        if (g.slot == 0) continue;
        auto vit = m_villagers.find(g.slot);
        if (vit != m_villagers.end() && vit->second.stage == LifeStage::Deceased) continue;
        if (mem.IsCorpseRegistered(g.slot) && !mem.IsSlotEntombed(g.slot)) continue;
        DQB2Mem::NpcSnapshot gRec;
        if (mem.ReadNpc(g.slot, gRec) && gRec.IsValidResident() && gRec.DisplayName() == g.name) {
            float gx = gRec.x, gy = gRec.y, gz = gRec.z;
            mem.GetLiveActorPosition(gRec.charType, g.slot, gx, gy, gz);
            float ddx = gx - g.x, ddz = gz - g.z;
            if ((ddx * ddx + ddz * ddz) <= (4.5f * 4.5f)) {
                entombedSlots.insert(g.slot);
                if (g.island == curIsland && !mem.IsCorpseRegistered(g.slot)) {
                    mem.RegisterEntombedCorpse(g.slot, gRec.charType, g.x, g.y, g.z);
                }
            }
        }
    }

    for (const auto& npc : residents) {
        if (!npc.IsHumanJob() || !npc.IsRecruitedResident()) continue;
        if (entombedSlots.count(npc.slot) || mem.IsSlotEntombed(npc.slot)) continue;
        seen[npc.slot] = true;
        if (npc.island == curIsland) {
            watchList.push_back({ npc.slot, npc.charType });
        }

        auto it = m_villagers.find(npc.slot);
        // Save-slot safety: if this generic slot now belongs to a DIFFERENT named villager (e.g., player switched save slots),
        // rebuild the metadata cleanly from the newly loaded save instead of mixing villagers!
        if (it != m_villagers.end() && !npc.isStory && !mem.HasPendingTransform(npc.slot) &&
            !it->second.name.empty() && !npc.name.empty() && it->second.name != npc.name) {
            m_villagers.erase(it);
            it = m_villagers.end();
        }
        if (it == m_villagers.end()) {
            VillagerRecord rec;
            rec.slot = npc.slot;
            rec.charType = npc.charType;
            rec.isStory = npc.isStory;
            rec.name = npc.DisplayName();
            rec.sex = (npc.sex == 2) ? 2 : 1;
            rec.island = npc.island;
            rec.place = npc.place;
            rec.job = npc.job;
            ApplyStoryFallbackColors(npc.charType, npc.hairColor, npc.skinColor, npc.eyeColor,
                                     rec.baseHairColor, rec.skinColor, rec.eyeColor);

            int canonPers = npc.isStory ? LifeSimDialogue::GetCanonStoryPersonality(npc.charType) : -1;
            if (canonPers >= 0) {
                rec.personality = static_cast<LifeSimDialogue::Personality>(canonPers);
            } else {
                std::uniform_int_distribution<int> pDist(0, static_cast<int>(LifeSimDialogue::Personality::COUNT) - 1);
                rec.personality = static_cast<LifeSimDialogue::Personality>(pDist(m_rng));
            }
            AssignAdultAndElderDestiny(rec, npc.job, npc.charType, "", npc.job, npc.charType, "");

            bool isChildJob = (npc.job == 35 || npc.job == 80 || npc.charType == 118 || npc.charType == 573 || npc.charType == 718 || npc.charType == 719);
            bool isElderNpc = (npc.job == 56 || npc.job == 79 || npc.job == 83 ||
                               npc.faceModel == 24 || npc.faceModel == 25 || npc.faceModel == 29 || npc.faceModel == 6 ||
                               npc.bodyModel == 115 || npc.bodyModel == 116 || npc.bodyModel == 119 || npc.bodyModel == 143 ||
                               npc.charType == 67 || npc.charType == 69 || npc.charType == 109 ||
                               npc.charType == 257 || npc.charType == 562 || npc.charType == 669 ||
                               npc.charType == 714 || npc.charType == 715);
            uint16_t defBody = 0, defHair = 0, defFace = 0;
            const bool hasVanillaParts = GetVanillaDefaultParts(npc.charType, defBody, defHair, defFace);
            rec.liveBody  = (npc.bodyModel != 0) ? npc.bodyModel : defBody;
            rec.liveHair  = (npc.hairModel != 0) ? npc.hairModel : defHair;
            rec.liveFace  = (npc.faceModel != 0) ? npc.faceModel : defFace;
            rec.liveArmor = npc.armor;

            if (!isChildJob && !isElderNpc) {
                rec.adultJob = npc.job;
                if (npc.bodyModel != 0) rec.adultBody = npc.bodyModel;
                else if (hasVanillaParts && defBody != 0) rec.adultBody = defBody;
                if (npc.faceModel != 0 && npc.faceModel != 24 && npc.faceModel != 25 && npc.faceModel != 26 && npc.faceModel != 27)
                    rec.adultFace = npc.faceModel;
                else if (hasVanillaParts && defFace != 0)
                    rec.adultFace = defFace;
                if (npc.hairModel != 0 && npc.hairModel != 32 && npc.hairModel != 33 && npc.hairModel != 34 && npc.hairModel != 35)
                    rec.adultHair = npc.hairModel;
                else if (hasVanillaParts && defHair != 0)
                    rec.adultHair = defHair;
            } else if (isElderNpc && !rec.isStory) {
                if (rec.liveBody != 0) rec.elderBody = rec.liveBody;
                if (rec.liveHair != 0) { rec.elderHair = rec.liveHair; rec.adultHair = rec.liveHair; }
                if (rec.liveFace != 0) rec.elderFace = rec.liveFace;
            }
            if (rec.isStory && !rec.isStoryReplaced) {
                uint16_t canonH = 806, canonS = 136, canonE = 848;
                ApplyStoryFallbackColors(npc.charType, 0, 0, 0, canonH, canonS, canonE);
                const bool diffHair = (npc.hairModel != 0 && defHair != 0 && npc.hairModel != defHair);
                const bool diffBody = (npc.bodyModel != 0 && defBody != 0 && npc.bodyModel != defBody);
                const bool diffCol  = (npc.hairColor >= 800 && npc.hairColor <= 847 && npc.hairColor != canonH && npc.hairColor != kElderSilverHair && npc.hairColor != kElderGrayHair);
                rec.hasCustomDressingLook = (npc.armor != 0) || (npc.appearanceUnlocked && (diffHair || diffBody || diffCol));
            }

            if (isChildJob) {
                rec.stage = LifeStage::Child;
                rec.ageDays = 0;
                if (!rec.isStory) rec.generation = 2; // Recovered saved children still get live aging & dialogue!
            } else if (isElderNpc && !rec.isStory) {
                rec.stage = LifeStage::Elder;
                rec.ageDays = m_childDays + m_adultDays;
                rec.elderLifespanDays = RollElderLifespanDays();
            } else if (npc.job == 56 || npc.job == 79 || npc.job == 83 || npc.charType == 257 || npc.charType == 669) {
                rec.stage = LifeStage::Elder;
                rec.ageDays = m_childDays + m_adultDays;
                rec.elderLifespanDays = RollElderLifespanDays();
            } else {
                rec.stage = LifeStage::Adult;
                rec.ageDays = m_childDays;
                rec.elderLifespanDays = 0;
            }
            // Recover native parent links from DQB2's own NpcRecord if present!
            if (npc.parentASlot > 0 && npc.parentBSlot > 0) {
                rec.generation = (std::max)(rec.generation, 2);
                rec.parentASlot = static_cast<int>(npc.parentASlot);
                rec.parentBSlot = static_cast<int>(npc.parentBSlot);
                DQB2Mem::NpcSnapshot pA, pB;
                if (mem.ReadNpc(npc.parentASlot, pA)) {
                    rec.parentAName     = pA.DisplayName();
                    rec.parentAJob      = pA.job;
                    rec.parentASex      = pA.sex;
                    rec.parentACharType = pA.charType;
                }
                if (mem.ReadNpc(npc.parentBSlot, pB)) {
                    rec.parentBName     = pB.DisplayName();
                    rec.parentBJob      = pB.job;
                    rec.parentBSex      = pB.sex;
                    rec.parentBCharType = pB.charType;
                }
                MonsterKind mkA = DetectMonsterKind(rec.parentACharType, rec.parentAJob, rec.parentAName);
                MonsterKind mkB = DetectMonsterKind(rec.parentBCharType, rec.parentBJob, rec.parentBName);
                if (mkA == MonsterKind::Magus || mkB == MonsterKind::Magus) rec.monsterHeritage = "Half-Magus";
                else if (mkA == MonsterKind::Worm || mkB == MonsterKind::Worm) rec.monsterHeritage = "Earthworm-Blessed";
                else if (mkA != MonsterKind::None || mkB != MonsterKind::None) rec.monsterHeritage = "Monster-Touched";
                if (isChildJob) {
                    AssignAdultAndElderDestiny(rec, rec.parentAJob, rec.parentACharType, rec.parentAName,
                                               rec.parentBJob, rec.parentBCharType, rec.parentBName);
                }
            } else if (npc.parentASlot == 0 && npc.parentBSlot > 0 && !rec.isStory) {
                // Recovered child of the Builder (slot 0) + NPC parent (parentBSlot)!
                rec.generation = (std::max)(rec.generation, 2);
                rec.parentASlot = 0;
                rec.parentAName = mem.GetSnapshot().builderName;
                rec.parentAJob  = DQB2Mem::kBuilderJobId;
                rec.parentASex  = GetEffectiveBuilderSex(mem);
                rec.parentBSlot = static_cast<int>(npc.parentBSlot);
                DQB2Mem::NpcSnapshot pB;
                if (mem.ReadNpc(npc.parentBSlot, pB)) {
                    rec.parentBName     = pB.DisplayName();
                    rec.parentBJob      = pB.job;
                    rec.parentBSex      = pB.sex;
                    rec.parentBCharType = pB.charType;
                }
                MonsterKind mkB = DetectMonsterKind(rec.parentBCharType, rec.parentBJob, rec.parentBName);
                if (mkB == MonsterKind::Magus) rec.monsterHeritage = "Half-Magus";
                else if (mkB == MonsterKind::Worm) rec.monsterHeritage = "Earthworm-Blessed";
                else if (mkB != MonsterKind::None) rec.monsterHeritage = "Monster-Touched";
                if (isChildJob) {
                    AssignAdultAndElderDestiny(rec, rec.parentAJob, 0, rec.parentAName,
                                               rec.parentBJob, rec.parentBCharType, rec.parentBName);
                }
            }
            rec.birthDay = m_currentDay - rec.ageDays;
            rec.firstMetDay = m_currentDay;
            m_villagers[npc.slot] = std::move(rec);
        } else {
            if (!mem.HasPendingTransform(npc.slot)) {
                it->second.charType = npc.charType;
                it->second.job = npc.job;
                // If the player loaded an earlier save before a Story NPC aged/succeeded (LockFlags bit 0x10 is OFF in RAM),
                // cleanly sync that Story slot back to the save file's un-aged Gen-1 Adult state (clearing any successor lineage!)
                if (it->second.isStory && !npc.appearanceUnlocked &&
                    (it->second.isStoryReplaced || it->second.stage == LifeStage::Elder)) {
                    it->second.isStoryReplaced      = false;
                    it->second.isStoryNewcomer      = false;
                    it->second.storyRoleLegacy.clear();
                    it->second.newcomerOrigin.clear();
                    it->second.stage                = LifeStage::Adult;
                    it->second.stageElapsedSeconds  = 0.0f;
                    it->second.ageDays              = m_childDays;
                    it->second.elderLifespanDays    = 0;
                    it->second.generation           = 1;
                    it->second.sex                  = npc.sex;
                    it->second.name                 = npc.DisplayName();
                    it->second.isAlive              = true;
                    it->second.parentASlot          = -1;
                    it->second.parentBSlot          = -1;
                    it->second.parentAName.clear();
                    it->second.parentBName.clear();
                    it->second.parentASex           = 0;
                    it->second.parentBSex           = 0;
                    it->second.parentAJob           = 2;
                    it->second.parentBJob           = 2;
                    it->second.parentACharType      = 0;
                    it->second.parentBCharType      = 0;
                    it->second.partnerSlot          = -1;
                    it->second.isMarriedToBuilder   = false;
                    it->second.marriedToBuilderDay  = -1;
                    it->second.childrenNames.clear();
                    it->second.childrenCount        = 0;
                    it->second.traitHeritage.clear();
                    it->second.callingSummary.clear();
                    it->second.monsterHeritage.clear();
                    it->second.classHeritage.clear();
                    ApplyStoryFallbackColors(npc.charType, npc.hairColor, npc.skinColor, npc.eyeColor,
                                             it->second.baseHairColor, it->second.skinColor, it->second.eyeColor);
                    const uint32_t resetSlot = npc.slot;
                    m_memorial.erase(
                        std::remove_if(m_memorial.begin(), m_memorial.end(),
                                       [resetSlot](const VillagerRecord& m) { return m.isStory && m.slot == resetSlot; }),
                        m_memorial.end());
                } else if (!npc.name.empty()) {
                    it->second.name = npc.name;
                }
                // Live RAM appearance recognition for ALL villagers (Story, Explorer's Shores, Mod-Born, & Dressing-Table customized!)
                {
                    uint16_t defBody = 0, defHair = 0, defFace = 0;
                    const bool hasVanillaParts = GetVanillaDefaultParts(npc.charType, defBody, defHair, defFace);
                    it->second.liveBody  = (npc.bodyModel != 0) ? npc.bodyModel : (hasVanillaParts ? defBody : it->second.adultBody);
                    it->second.liveHair  = (npc.hairModel != 0) ? npc.hairModel : (hasVanillaParts ? defHair : it->second.adultHair);
                    it->second.liveFace  = (npc.faceModel != 0) ? npc.faceModel : (hasVanillaParts ? defFace : it->second.adultFace);
                    it->second.liveArmor = npc.armor;

                    if (it->second.isStory && !it->second.isStoryReplaced) {
                        uint16_t canonH = 806, canonS = 136, canonE = 848;
                        ApplyStoryFallbackColors(npc.charType, 0, 0, 0, canonH, canonS, canonE);
                        const bool diffHair = (npc.hairModel != 0 && defHair != 0 && npc.hairModel != defHair);
                        const bool diffBody = (npc.bodyModel != 0 && defBody != 0 && npc.bodyModel != defBody);
                        const bool diffCol  = (it->second.stage != LifeStage::Elder && npc.hairColor >= 800 && npc.hairColor <= 847 && npc.hairColor != canonH);
                        it->second.hasCustomDressingLook = (npc.armor != 0) || (npc.appearanceUnlocked && (diffHair || diffBody || diffCol));
                    } else {
                        it->second.hasCustomDressingLook = false;
                    }

                    // Repair any previously-saved random adultHair on un-customized vanilla NPCs (whose RAM hairModel==0)
                    if (!it->second.isStoryReplaced && !npc.appearanceUnlocked && npc.hairModel == 0 && hasVanillaParts) {
                        if (it->second.stage == LifeStage::Adult) {
                            if (defBody != 0) it->second.adultBody = defBody;
                            if (defHair != 0) it->second.adultHair = defHair;
                            if (defFace != 0) it->second.adultFace = defFace;
                        } else if (it->second.stage == LifeStage::Elder && !it->second.isStory) {
                            if (defBody != 0) it->second.elderBody = defBody;
                            if (defHair != 0) { it->second.elderHair = defHair; it->second.adultHair = defHair; }
                            if (defFace != 0) it->second.elderFace = defFace;
                        }
                        if (it->second.generation == 1 && (npc.hairColor < 800 || npc.hairColor > 847)) {
                            ApplyStoryFallbackColors(npc.charType, npc.hairColor, npc.skinColor, npc.eyeColor,
                                                     it->second.baseHairColor, it->second.skinColor, it->second.eyeColor);
                        }
                    }

                    // Keep live hair, eye, skin, outfit & hairstyle synced from RAM for ALL randomized, Explorer's Shores,
                    // Mod-Born, Replaced-Story, AND Dressing-Table-customized villagers!
                    if ((!it->second.isStory || it->second.isStoryReplaced || it->second.hasCustomDressingLook) &&
                        (it->second.stage == LifeStage::Child || it->second.stage == LifeStage::Adult || it->second.stage == LifeStage::Elder)) {
                        if (npc.hairColor >= 800 && npc.hairColor <= 847) {
                            // Keep vanilla/customized Elders' real hair color, while keeping aged silver/gray hair accurate!
                            if (it->second.stage != LifeStage::Elder || (!it->second.isStory && it->second.generation == 1)) {
                                it->second.baseHairColor = npc.hairColor;
                            }
                        }
                        if (npc.eyeColor >= 848 && npc.eyeColor <= 895) {
                            it->second.eyeColor = npc.eyeColor;
                        }
                        if (npc.skinColor >= 134 && npc.skinColor <= 157) it->second.skinColor = npc.skinColor;
                        else if (npc.skinColor >= 896 && npc.skinColor <= 919) it->second.skinColor = static_cast<uint16_t>(npc.skinColor - 762);
                        if (npc.bodyModel != 0) {
                            if (it->second.stage == LifeStage::Elder && !it->second.isStory && it->second.generation == 1)
                                it->second.elderBody = npc.bodyModel;
                            else if (it->second.stage == LifeStage::Adult)
                                it->second.adultBody = npc.bodyModel;
                        }
                        if (npc.faceModel != 0 && npc.faceModel != 26 && npc.faceModel != 27) {
                            if (it->second.stage == LifeStage::Adult && npc.faceModel != 24 && npc.faceModel != 25)
                                it->second.adultFace = npc.faceModel;
                        }
                        if (npc.hairModel != 0 && npc.hairModel != 34 && npc.hairModel != 35) {
                            if (it->second.stage == LifeStage::Adult && npc.hairModel != 32 && npc.hairModel != 33)
                                it->second.adultHair = npc.hairModel;
                            else if (it->second.stage == LifeStage::Elder && !it->second.isStory && it->second.generation == 1)
                                it->second.elderHair = npc.hairModel;
                        }
                    }
                }
            }
            it->second.island = npc.island;
            it->second.place = npc.place;

            // Preserve Deceased corpse state across syncs & reloads (re-apply native HP=0 collapse if needed!)
            if (it->second.stage == LifeStage::Deceased) {
                it->second.isAlive = false;
                if (npc.island == curIsland && !mem.IsCorpseRegistered(npc.slot)) {
                    float cx = it->second.corpseX, cy = it->second.corpseY, cz = it->second.corpseZ;
                    if (std::fabs(cx) < 0.01f && std::fabs(cz) < 0.01f) {
                        cx = npc.x; cy = npc.y; cz = npc.z;
                        it->second.corpseX = cx; it->second.corpseY = cy; it->second.corpseZ = cz;
                    }
                    mem.CollapseElderNaturally(npc.slot, npc.charType, cx, cy, cz);
                }
            } else {
                it->second.isAlive = true;
            }
        }
    }

    mem.SetLivePositionWatchList(watchList);

    for (auto it = m_villagers.begin(); it != m_villagers.end(); ) {
        if (seen.find(it->first) == seen.end() && !mem.HasPendingTransform(it->first)) {
            it = m_villagers.erase(it);
        } else {
            ++it;
        }
    }

    // Reconcile partner links, Builder spouse link, canon Story NPC personalities, gift profiles,
    // stale rolled-back memorials/graves, phantom relations, & live children counts!
    m_builderSpouseSlot = -1;
    bool migratedStoryPers = false;
    for (auto& kv : m_villagers) {
        auto& v = kv.second;
        if (v.isStory && !v.isStoryReplaced) {
            int canonPers = LifeSimDialogue::GetCanonStoryPersonality(v.charType);
            if (canonPers >= 0 && v.personality != static_cast<LifeSimDialogue::Personality>(canonPers)) {
                v.personality = static_cast<LifeSimDialogue::Personality>(canonPers);
                migratedStoryPers = true;
            }
        }
        EnsureGiftProfile(v);
        EnsureDesiredMaxChildren(v);
        EnsureDailyMood(v, false);
        if (v.stage == LifeStage::Elder && v.ageDays < (m_childDays + m_adultDays)) {
            v.ageDays = m_childDays + m_adultDays;
        }
        if (v.isMarriedToBuilder && v.isAlive && v.stage != LifeStage::Deceased) {
            if (m_builderSpouseSlot < 0) m_builderSpouseSlot = static_cast<int>(v.slot);
            else v.isMarriedToBuilder = false;
        } else if (!v.isAlive || v.stage == LifeStage::Deceased) {
            v.isMarriedToBuilder = false;
        }
        if (v.partnerSlot >= 0) {
            auto pit = m_villagers.find(static_cast<uint32_t>(v.partnerSlot));
            if (pit == m_villagers.end() || !pit->second.isAlive || pit->second.stage == LifeStage::Deceased ||
                pit->second.slot == v.slot) {
                v.partnerSlot = -1;
            }
        }
        v.childrenNames.clear();
        v.childrenCount = 0;
    }
    if (!m_storyPersonalitiesSeeded && migratedStoryPers) {
        m_storyPersonalitiesSeeded = true;
    }

    bool prunedStale = ReconcileLineageAndRelations(mem);

    // Give villagers a few initial organic neighbor impressions if none exist yet!
    SeedInitialNpcRelationships(mem);

    if (prunedStale) {
        SaveStateFile();
    }
}

bool VillagerLifeSimMod::ReconcileLineageAndRelations(DQB2Mem::MemoryBridge& mem) {
    bool changed = false;
    const auto& snap = mem.GetSnapshot();
    const std::string builderNm = snap.builderName;

    // 1) Prune rolled-back native [E] Coffin graves whose NpcRecord[slot] no longer exists in this save's RAM!
    //    (Preserves 100% of real Coffin burials still in the save AND 100% of real [B] Gravestone burials!)
    std::set<std::pair<uint32_t, std::string>> rolledBackKeys;
    for (auto it = m_buriedGraves.begin(); it != m_buriedGraves.end(); ) {
        bool dropGrave = false;
        // Never keep a grave duplicating someone currently alive or awaiting burial in m_villagers
        auto vit = m_villagers.find(it->slot);
        if (vit != m_villagers.end() && vit->second.name == it->name) {
            dropGrave = true;
        } else if (it->entombedInLiveSlot && it->slot >= DQB2Mem::kGenericSlotStart && mem.HasNpcTable()) {
            DQB2Mem::NpcSnapshot gRec;
            if (!mem.ReadNpc(it->slot, gRec) || !gRec.IsValidResident() || gRec.DisplayName() != it->name) {
                dropGrave = true;
                rolledBackKeys.insert({ it->slot, it->name });
            }
        }
        if (dropGrave) {
            DQB2Log::Write("LifeSim [TreeSync]: Pruned stale/rolled-back grave '%s' (slot=%u, site=%s).",
                           it->name.c_str(), it->slot, it->siteLabel.c_str());
            it = m_buriedGraves.erase(it);
            changed = true;
        } else {
            ++it;
        }
    }

    // 2) Prune m_memorial duplicates & rolled-back phantoms while keeping ALL real deceased ancestors of THIS save!
    {
        std::set<std::string> seenMem;
        for (auto it = m_memorial.begin(); it != m_memorial.end(); ) {
            bool dropMem = false;
            if (rolledBackKeys.count({ it->slot, it->name }) > 0) {
                dropMem = true;
            }
            // If this exact person (same slot+name, OR same alive/awaiting-burial name for a Story ancestor) is in m_villagers,
            // don't keep a stale duplicate card in m_memorial!
            if (!dropMem && it->slot > 0) {
                auto vit = m_villagers.find(it->slot);
                if (vit != m_villagers.end() && vit->second.name == it->name) {
                    dropMem = true;
                }
            }
            if (!dropMem && !it->name.empty()) {
                for (const auto& kv : m_villagers) {
                    const auto& lv = kv.second;
                    if (lv.name == it->name && (lv.stage == LifeStage::Deceased || (lv.isStory && !lv.isStoryReplaced))) {
                        dropMem = true;
                        break;
                    }
                }
            }
            // Deduplicate identical memorial records by (name, slot, generation)
            std::string dedupKey = it->name + "#" + std::to_string(it->slot) + "#" + std::to_string(it->generation);
            if (!dropMem && !seenMem.insert(dedupKey).second) {
                dropMem = true;
            }
            if (dropMem) {
                DQB2Log::Write("LifeSim [TreeSync]: Pruned stale/duplicate memorial '%s' (slot=%u, gen=%d).",
                               it->name.c_str(), it->slot, it->generation);
                it = m_memorial.erase(it);
                changed = true;
            } else {
                ++it;
            }
        }
    }

    // 3) Cascading orphan cleanup: remove any non-Story memorial whose parent came from a rolled-back test session
    //    and no longer exists anywhere in m_villagers, m_memorial, or Story legacy!
    auto buildValidNames = [&]() -> std::set<std::string> {
        std::set<std::string> names;
        if (!builderNm.empty()) names.insert(builderNm);
        names.insert("Builder");
        for (const auto& kv : m_villagers) {
            if (!kv.second.name.empty()) names.insert(kv.second.name);
            if (!kv.second.storyRoleLegacy.empty()) names.insert(kv.second.storyRoleLegacy);
        }
        for (const auto& m : m_memorial) {
            if (!m.name.empty()) names.insert(m.name);
            if (!m.storyRoleLegacy.empty()) names.insert(m.storyRoleLegacy);
        }
        for (const auto& g : m_buriedGraves) {
            if (!g.name.empty()) names.insert(g.name);
        }
        return names;
    };

    for (int pass = 0; pass < 4; ++pass) {
        auto validNames = buildValidNames();
        bool removedAny = false;
        for (auto it = m_memorial.begin(); it != m_memorial.end(); ) {
            bool orphan = false;
            if (!it->isStory && it->generation >= 2) {
                if (!it->parentAName.empty() && !validNames.count(it->parentAName)) orphan = true;
                if (!it->parentBName.empty() && !validNames.count(it->parentBName)) orphan = true;
            }
            if (orphan) {
                const uint32_t deadSlot = it->slot;
                const std::string deadName = it->name;
                DQB2Log::Write("LifeSim [TreeSync]: Pruned orphaned rolled-back memorial '%s' (parents: '%s' & '%s').",
                               deadName.c_str(), it->parentAName.c_str(), it->parentBName.c_str());
                m_buriedGraves.erase(
                    std::remove_if(m_buriedGraves.begin(), m_buriedGraves.end(),
                                   [&](const BuriedGraveRecord& g) { return g.slot == deadSlot && g.name == deadName; }),
                    m_buriedGraves.end());
                it = m_memorial.erase(it);
                removedAny = true;
                changed = true;
            } else {
                ++it;
            }
        }
        if (!removedAny) break;
    }

    // 4) Build live name->slot map and final valid-people set (Builder + live/deceased villagers + real dead ancestors!)
    auto validNames = buildValidNames();
    std::map<std::string, uint32_t> liveSlotByName;
    for (const auto& kv : m_villagers) {
        if (!kv.second.name.empty()) liveSlotByName[kv.second.name] = kv.first;
    }

    // 5) Sanitize parent slots, relations, memories, and rebuild childrenNames cleanly for every villager!
    for (auto& kv : m_villagers) {
        auto& v = kv.second;
        if (v.parentASlot > 0) {
            auto pit = m_villagers.find(static_cast<uint32_t>(v.parentASlot));
            if (pit == m_villagers.end() || (!v.parentAName.empty() && pit->second.name != v.parentAName)) {
                v.parentASlot = -1;
            }
        }
        if (v.parentBSlot > 0) {
            auto pit = m_villagers.find(static_cast<uint32_t>(v.parentBSlot));
            if (pit == m_villagers.end() || (!v.parentBName.empty() && pit->second.name != v.parentBName)) {
                v.parentBSlot = -1;
            }
        }
        // Re-link parentASlot / parentBSlot if that parent is currently present in m_villagers by name
        if (v.parentASlot < 0 && !v.parentAName.empty()) {
            auto lit = liveSlotByName.find(v.parentAName);
            if (lit != liveSlotByName.end() && lit->second != v.slot) v.parentASlot = static_cast<int>(lit->second);
        }
        if (v.parentBSlot < 0 && !v.parentBName.empty()) {
            auto lit = liveSlotByName.find(v.parentBName);
            if (lit != liveSlotByName.end() && lit->second != v.slot) v.parentBSlot = static_cast<int>(lit->second);
        }

        // Prune npcRelations pointing to nonexistent villagers from old rolled-back sessions!
        size_t prevRelCount = v.npcRelations.size();
        v.npcRelations.erase(
            std::remove_if(v.npcRelations.begin(), v.npcRelations.end(),
                           [&](const NpcRelationRecord& r) {
                               return r.otherName.empty() || r.otherName == v.name || !validNames.count(r.otherName);
                           }),
            v.npcRelations.end());
        if (v.npcRelations.size() != prevRelCount) changed = true;
        for (auto& r : v.npcRelations) {
            auto lit = liveSlotByName.find(r.otherName);
            r.otherSlot = (lit != liveSlotByName.end()) ? lit->second : 0u;
        }

        // Prune memories referencing nonexistent villagers from old rolled-back sessions!
        size_t prevMemCount = v.memories.size();
        v.memories.erase(
            std::remove_if(v.memories.begin(), v.memories.end(),
                           [&](const NpcMemoryRecord& m) {
                               return !m.otherName.empty() && m.otherName != v.name && !validNames.count(m.otherName);
                           }),
            v.memories.end());
        if (v.memories.size() != prevMemCount) changed = true;

        v.childrenNames.clear();
        v.childrenCount = 0;
    }

    // 6) Rebuild each villager's childrenNames & childrenCount from BOTH current m_villagers AND real m_memorial!
    auto attachChildToLiveParents = [&](const VillagerRecord& child) {
        std::set<uint32_t> credited;
        auto creditParent = [&](int pSlot, const std::string& pName) {
            uint32_t target = 0;
            if (pSlot > 0) {
                auto pit = m_villagers.find(static_cast<uint32_t>(pSlot));
                if (pit != m_villagers.end() && (pName.empty() || pit->second.name == pName)) {
                    target = pit->first;
                }
            }
            if (target == 0 && !pName.empty()) {
                auto lit = liveSlotByName.find(pName);
                if (lit != liveSlotByName.end()) target = lit->second;
            }
            if (target != 0 && target != child.slot && credited.insert(target).second) {
                auto& par = m_villagers[target];
                if (std::find(par.childrenNames.begin(), par.childrenNames.end(), child.name) == par.childrenNames.end()) {
                    par.childrenNames.push_back(child.name);
                }
                par.childrenCount = static_cast<int>(par.childrenNames.size());
            }
        };
        creditParent(child.parentASlot, child.parentAName);
        creditParent(child.parentBSlot, child.parentBName);
    };
    for (const auto& kv : m_villagers) attachChildToLiveParents(kv.second);
    for (const auto& m  : m_memorial)  attachChildToLiveParents(m);

    // 7) Keep Family Tree focus always pointing to a real person in THIS save!
    if (m_familyTreeFocusSlot > 0) {
        auto fit = m_villagers.find(static_cast<uint32_t>(m_familyTreeFocusSlot));
        if (fit != m_villagers.end()) {
            m_familyTreeFocusName = fit->second.name;
        } else if (!validNames.count(m_familyTreeFocusName)) {
            m_familyTreeFocusSlot = -1;
            m_familyTreeFocusName.clear();
        }
    } else if (m_familyTreeFocusSlot < 0 && !m_familyTreeFocusName.empty() && !validNames.count(m_familyTreeFocusName)) {
        m_familyTreeFocusName.clear();
    }

    return changed;
}

bool VillagerLifeSimMod::IsStoryAgingEligible(const VillagerRecord& v) const {
    if (!v.isStory) return true;
    if (m_protectStoryNpcs) return false;
    // Always protect Malroth (charType 1 - ageless monster/Master of Destruction!), special non-human monsters,
    // boat captain (5), and mountain shrine guide (13) so DQB2 lore & story progression stay intact!
    if (v.charType == 1 || v.slot == 1) return false;
    if (v.charType == 5 || v.charType == 13 || v.charType == 7 || v.charType == 34) return false;
    if (DetectMonsterKind(v.charType, v.job, v.name) != MonsterKind::None) return false;
    return true;
}

void VillagerLifeSimMod::ProcessFastRealTimeAging(float dt, DQB2Mem::MemoryBridge& mem) {
    const uint8_t curIsland = mem.GetSnapshot().currentIsland;
    bool stateChanged = false;
    std::vector<uint32_t> genericToPass;
    std::vector<uint32_t> storyToSucceed;

    for (auto& kv : m_villagers) {
        VillagerRecord& v = kv.second;
        if (!v.isAlive) continue;
        if (!IsStoryAgingEligible(v)) continue;
        // During Fast Seconds Test Mode, pause further rapid aging on Story slots that have ALREADY succeeded
        // into their Child Heir or Newcomer so the player can inspect, talk [T], gift [U], and test everything calmly!
        if (v.isStory && v.isStoryReplaced) continue;
        if (v.island != curIsland) continue;
        if (mem.HasPendingTransform(v.slot)) continue;

        if (v.stage == LifeStage::Child) {
            v.stageElapsedSeconds += dt;
            if (v.stageElapsedSeconds >= m_childRealSeconds) {
                v.stageElapsedSeconds = 0.0f;
                v.ageDays = (std::max)(v.ageDays, m_childDays);
                if (TransformVillagerStageLive(mem, v, LifeStage::Adult)) {
                    char msg[256];
                    snprintf(msg, sizeof(msg), "%s grew up into an Adult %s!",
                             v.name.c_str(), DQB2Mem::MemoryBridge::GetJobName(v.adultJob));
                    RecordChronicle(msg, true, "Grew Up into an Adult!");
                    stateChanged = true;
                }
            }
        } else if (v.stage == LifeStage::Adult) {
            // While an Adult is actively bonding toward having a child, pause Adult -> Elder countdown
            if (m_adultsBondingNow.count(v.slot) == 0) {
                v.stageElapsedSeconds += dt;
            }
            if (v.stageElapsedSeconds >= m_adultRealSeconds) {
                v.stageElapsedSeconds = 0.0f;
                v.ageDays = (std::max)(v.ageDays, m_childDays + m_adultDays);
                v.elderLifespanDays = RollElderLifespanDays();
                if (TransformVillagerStageLive(mem, v, LifeStage::Elder)) {
                    RecordChronicle(FormatElderTransitionMsg(v.name, v.sex, v.elderJob), true, "Golden Years");
                    stateChanged = true;
                }
            }
        } else if (v.stage == LifeStage::Elder && m_enableElderDeath) {
            v.stageElapsedSeconds += dt;
            if (v.stageElapsedSeconds >= m_elderRealSeconds) {
                v.stageElapsedSeconds = 0.0f;
                if (v.isStory) storyToSucceed.push_back(v.slot);
                else           genericToPass.push_back(v.slot);
            }
        }
    }

    // Process generic Elder deaths & Story NPC seamless Child/Newcomer successions safely AFTER map iteration!
    for (uint32_t sl : genericToPass) {
        auto it = m_villagers.find(sl);
        if (it != m_villagers.end() && it->second.isAlive && it->second.stage == LifeStage::Elder) {
            if (PassAwayIntoCorpse(mem, it->second)) stateChanged = true;
        }
    }
    for (uint32_t sl : storyToSucceed) {
        auto it = m_villagers.find(sl);
        if (it != m_villagers.end() && it->second.isAlive && it->second.stage == LifeStage::Elder) {
            if (SucceedStoryNpcOnPassing(mem, it->second)) stateChanged = true;
        }
    }

    if (stateChanged) {
        SaveStateFile();
    }
}

void VillagerLifeSimMod::UpdateStoryProgress(DQB2Mem::MemoryBridge& mem) {
    using SA = LifeSimDialogue::StoryAct;
    const uint8_t curIsland = mem.GetSnapshot().currentIsland;
    if (curIsland == 2) m_everVisitedFurrowfield = true;
    if (curIsland == 3) m_everVisitedKhrumbulDun = true;
    if (curIsland == 4) m_everVisitedMoonbrooke  = true;
    if (curIsland == 5) m_everVisitedMalhalla    = true;

    bool hasFurrowNpc = false, hasKhrumbulNpc = false, hasMoonbrookeNpc = false;
    for (const auto& kv : m_villagers) {
        const uint16_t ct = kv.second.charType;
        if (ct == 2 || ct == 4 || ct == 6 || ct == 24 || ct == 26 || ct == 34 || ct == 57 || ct == 59) hasFurrowNpc = true;
        if (ct == 105 || ct == 106 || ct == 107 || ct == 110 || ct == 111 || ct == 116) hasKhrumbulNpc = true;
        if (ct == 256 || ct == 257 || ct == 258 || ct == 261 || ct == 262 || ct == 269 || ct == 669) hasMoonbrookeNpc = true;
    }
    if (hasFurrowNpc)     m_everVisitedFurrowfield = true;
    if (hasKhrumbulNpc)   m_everVisitedKhrumbulDun = true;
    if (hasMoonbrookeNpc) m_everVisitedMoonbrooke  = true;

    if (m_storyActOverride >= 0 && m_storyActOverride < static_cast<int>(SA::COUNT)) {
        m_currentStoryAct = static_cast<SA>(m_storyActOverride);
        return;
    }

    SA detected = SA::AwakeningIntro;
    if (curIsland == 5) {
        detected = SA::Malhalla;
    } else if (m_everVisitedMalhalla) {
        detected = SA::PostGame;
    } else if (curIsland == 4 || hasMoonbrookeNpc) {
        detected = SA::Moonbrooke;
    } else if (curIsland == 3 || hasKhrumbulNpc) {
        detected = SA::KhrumbulDun;
    } else if (curIsland == 2 || hasFurrowNpc) {
        detected = SA::Furrowfield;
    }
    m_currentStoryAct = detected;
}

LifeSimDialogue::SocialClass VillagerLifeSimMod::GetEffectiveSocialClass(const VillagerRecord& v) const {
    using SC = LifeSimDialogue::SocialClass;
    if (v.socialClass >= 0 && v.socialClass < static_cast<int>(SC::COUNT)) {
        return static_cast<SC>(v.socialClass);
    }
    if (v.isStory && v.isStoryReplaced) {
        return LifeSimDialogue::InferDefaultSocialClass(v.adultJob ? v.adultJob : v.job, 0, v.name);
    }
    return LifeSimDialogue::InferDefaultSocialClass(v.job, v.charType, v.name);
}

std::string VillagerLifeSimMod::GetEffectiveNobleTitle(const VillagerRecord& v) const {
    if (!v.nobleTitle.empty()) return v.nobleTitle;
    if (v.isStory && v.isStoryReplaced) return "";
    if (v.charType == 256 || v.charType == 561 || v.job == 12) return "King";
    if (v.charType == 14 || v.name == "Lulu")                  return "Queen (Self-Proclaimed)";
    if (v.charType == 5  || v.name == "Captain Brownbeard")    return "Captain";
    if (v.charType == 261 || v.name == "Warwick")              return "Sir";
    if (v.charType == 269 || v.name == "Anessa")               return "Commander";
    if (v.charType == 669 || v.name == "Gerome")               return "Captain";
    if (v.charType == 34  || v.name == "Pastor Al")            return "Elder Magus";
    return "";
}

std::string VillagerLifeSimMod::GetEffectiveCallingTitle(const VillagerRecord& v) const {
    if (!v.callingTitle.empty()) return v.callingTitle;
    if (v.isStory && v.isStoryReplaced) {
        const uint8_t ownJob = v.adultJob ? v.adultJob : v.job;
        return LifeSimDialogue::GetProfessionGroupLabel(
            LifeSimDialogue::ClassifyParentProfession(ownJob, 0, v.name));
    }
    if (v.charType == 24 || v.name == "Saffron")  return "Baker";
    if (v.charType == 59 || v.name == "Clayton")  return "Tinkerer";
    if (v.charType == 57 || v.name == "Britney")  return "Vanguard";
    if (v.charType == 34 || v.name == "Pastor Al") return "Botanist Magus";
    if (v.charType == 1  || v.name == "Malroth")  return "Champion";
    return LifeSimDialogue::GetProfessionGroupLabel(
        LifeSimDialogue::ClassifyParentProfession(v.job, v.charType, v.name));
}

void VillagerLifeSimMod::InheritClassAndTitle(
    VillagerRecord& child, const VillagerRecord& parentA, const VillagerRecord& parentB,
    bool isBuilderChild, uint8_t builderSex) {
    using SC = LifeSimDialogue::SocialClass;
    const SC cA = isBuilderChild ? SC::Gentry : GetEffectiveSocialClass(parentA);
    const SC cB = GetEffectiveSocialClass(parentB);
    const bool aIsHigher = (static_cast<int>(cA) >= static_cast<int>(cB));
    const SC hiClass = aIsHigher ? cA : cB;
    const SC loClass = aIsHigher ? cB : cA;
    const std::string hiEstate = (isBuilderChild && aIsHigher)
        ? std::string(DQB2Mem::MemoryBridge::GetIslandName(child.island))
        : (aIsHigher ? parentA.estateName : parentB.estateName);
    const std::string hiTitle = (isBuilderChild && aIsHigher)
        ? std::string("Builder")
        : (aIsHigher ? GetEffectiveNobleTitle(parentA) : GetEffectiveNobleTitle(parentB));
    const std::string loCall = (isBuilderChild && !aIsHigher)
        ? std::string("Builder")
        : (aIsHigher ? GetEffectiveCallingTitle(parentB) : GetEffectiveCallingTitle(parentA));
    (void)builderSex;

    // Inherit Social Class (Royal/Noble blood passes down cleanly; mixed families blend rank + heritage note!)
    std::uniform_int_distribution<int> pct(1, 100);
    SC childClass = hiClass;
    if (hiClass == SC::Royalty) {
        childClass = SC::Royalty;
        child.nobleTitle = (child.sex == 1) ? "Prince" : "Princess";
        child.estateName = !hiEstate.empty() ? hiEstate : DQB2Mem::MemoryBridge::GetIslandName(child.island);
    } else if (hiClass == SC::Nobility) {
        childClass = SC::Nobility;
        if (hiTitle.find("Duke") != std::string::npos || hiTitle.find("Duchess") != std::string::npos) {
            child.nobleTitle = (child.sex == 1) ? "Lord" : "Lady";
        } else {
            child.nobleTitle = (child.sex == 1) ? "Young Lord" : "Young Lady";
        }
        child.estateName = !hiEstate.empty() ? hiEstate : DQB2Mem::MemoryBridge::GetIslandName(child.island);
    } else if (hiClass == SC::Gentry) {
        childClass = (loClass <= SC::Commoner && pct(m_rng) <= 35) ? SC::Guild : SC::Gentry;
        if (childClass == SC::Gentry && !isBuilderChild) {
            child.nobleTitle = (child.sex == 1) ? "Master" : "Lady";
        }
        child.estateName = hiEstate;
    } else if (hiClass == SC::Knight) {
        childClass = (loClass <= SC::Commoner && pct(m_rng) <= 45) ? SC::Guild : SC::Knight;
        if (childClass == SC::Knight) child.nobleTitle = "Squire";
    } else {
        childClass = (pct(m_rng) <= 70) ? hiClass : loClass;
    }
    child.socialClass = static_cast<int>(childClass);

    // Mix creative Calling/Profession between both parents!
    std::string callA = isBuilderChild ? std::string("Builder") : GetEffectiveCallingTitle(parentA);
    std::string callB = GetEffectiveCallingTitle(parentB);
    std::string chosenCall = (child.dominantParent == 1) ? callA
                           : (child.dominantParent == 2) ? callB
                           : ((pct(m_rng) <= 50) ? callA : callB);
    if (chosenCall == "Builder") chosenCall = "Apprentice Builder";
    if (childClass >= SC::Nobility && chosenCall != "Apprentice Builder" &&
        chosenCall.find("Royal") == std::string::npos && chosenCall.find("Court") == std::string::npos &&
        chosenCall.find("Duke") == std::string::npos && chosenCall.find("Prince") == std::string::npos &&
        chosenCall != "Villager") {
        chosenCall = "Court " + chosenCall;
    }
    child.callingTitle = chosenCall;

    // Human-readable class/title lineage note
    if (hiClass != loClass) {
        child.classHeritage = std::string(LifeSimDialogue::GetSocialClassName(hiClass)) + " & " +
                              LifeSimDialogue::GetSocialClassName(loClass) + " lineage (" +
                              loCall + " roots)";
    } else if (hiClass >= SC::Knight) {
        child.classHeritage = std::string("Born into ") + LifeSimDialogue::GetSocialClassName(childClass) +
                              (child.estateName.empty() ? "" : (" of " + child.estateName));
    } else {
        child.classHeritage = std::string(LifeSimDialogue::GetSocialClassName(childClass)) + " family (" + chosenCall + ")";
    }
}

void VillagerLifeSimMod::ApplyGrantedTitleAndJob(
    DQB2Mem::MemoryBridge& mem, VillagerRecord& v,
    LifeSimDialogue::SocialClass newClass,
    const std::string& newTitle,
    const std::string& newCalling,
    const std::string& newEstate,
    int nativeJobIdToSync,
    bool swapLive3DOutfit) {

    v.socialClass           = static_cast<int>(newClass);
    v.nobleTitle            = newTitle;
    v.callingTitle          = newCalling;
    v.estateName            = newEstate;
    v.titleGrantedByBuilder = true;

    // Find a matching Size=0.9 AdultArchetype for this sex + requested native job ID (safe for Children growing up & Adult outfit swap!)
    const AdultArchetype* matchedArch = nullptr;
    if (nativeJobIdToSync > 0) {
        const AdultArchetype* pool = (v.sex == 1) ? kMaleAdults : kFemaleAdults;
        const size_t poolCnt = (v.sex == 1)
            ? (sizeof(kMaleAdults) / sizeof(kMaleAdults[0]))
            : (sizeof(kFemaleAdults) / sizeof(kFemaleAdults[0]));
        const auto targetGrp = LifeSimDialogue::ClassifyJob(static_cast<uint8_t>(nativeJobIdToSync));
        for (size_t i = 0; i < poolCnt; ++i) {
            if (pool[i].job == static_cast<uint8_t>(nativeJobIdToSync)) { matchedArch = &pool[i]; break; }
        }
        if (!matchedArch) {
            for (size_t i = 0; i < poolCnt; ++i) {
                if (pool[i].group == targetGrp) { matchedArch = &pool[i]; break; }
            }
        }
    }

    // For Children: update their future Adult destiny so they grow up into the granted profession & outfit!
    if (!v.isStory && v.stage == LifeStage::Child && nativeJobIdToSync > 0) {
        if (matchedArch) {
            v.adultCharType = matchedArch->charType;
            v.adultBody     = matchedArch->body;
            v.adultJob      = matchedArch->job;
            v.adultVoice    = matchedArch->voice;
        } else {
            v.adultJob = static_cast<uint8_t>(nativeJobIdToSync);
        }
    }

    // For non-Story Adults: update native job AND optionally swap their live 3D outfit!
    if (!v.isStory && v.stage == LifeStage::Adult && nativeJobIdToSync > 0) {
        if (swapLive3DOutfit && matchedArch && v.island == mem.GetSnapshot().currentIsland && !mem.HasPendingTransform(v.slot)) {
            v.adultCharType = matchedArch->charType;
            v.adultBody     = matchedArch->body;
            v.adultJob      = matchedArch->job;
            v.adultVoice    = matchedArch->voice;
            TransformVillagerStageLive(mem, v, LifeStage::Adult);
        } else {
            v.job      = static_cast<uint8_t>(nativeJobIdToSync);
            v.adultJob = static_cast<uint8_t>(nativeJobIdToSync);
            DQB2Mem::NpcSnapshot snap;
            if (mem.ReadNpc(v.slot, snap)) {
                snap.job = v.job;
                mem.WriteNpcFields(snap, false);
            }
        }
    }

    // Bestowing a title or noble rank warms their heart & adds a treasured personal memory!
    AdjustPlayerAffinity(v, (newClass >= LifeSimDialogue::SocialClass::Nobility) ? 8 : 5);
    std::string fullName = LifeSimDialogue::FormatFullTitledName(v.name, v.nobleTitle, v.estateName);
    const std::string bName = mem.GetSnapshot().builderName.empty() ? "Builder" : mem.GetSnapshot().builderName;
    AddNpcMemory(v, bName, 1,
                 "Honored by " + bName + " with the rank of " + LifeSimDialogue::GetSocialClassName(newClass) +
                 (newCalling.empty() ? "" : (" (" + newCalling + ")")) + "!");

    char chronMsg[260];
    snprintf(chronMsg, sizeof(chronMsg),
             "The Builder bestowed a new honor upon %s (%s%s%s)!",
             fullName.c_str(),
             LifeSimDialogue::GetSocialClassName(newClass),
             newCalling.empty() ? "" : " - ",
             newCalling.empty() ? "" : newCalling.c_str());
    RecordChronicle(chronMsg, true, "Title Bestowed!");

    SaveStateFile();
    TriggerVillagerDialogue(v, mem, DialogueEvent::TitleBestowed, 9.0f);
}

void VillagerLifeSimMod::OpenBestowModal(uint32_t slot, DQB2Mem::MemoryBridge& mem) {
    auto it = m_villagers.find(slot);
    if (it == m_villagers.end()) return;
    const VillagerRecord& v = it->second;

    m_dialogueBox.active  = false;
    m_familyPrompt.active = false;
    m_graveBox.active     = false;
    m_giftModalOpen       = false;
    if (auto* qm = QuestInterface(ModManager::Instance().FindModById("villager_quests"))) {
        qm->DismissPopups();
    }

    m_bestowModalOpen  = true;
    m_bestowTargetSlot = slot;
    m_bestowClassDraft = static_cast<int>(GetEffectiveSocialClass(v));
    snprintf(m_bestowTitleBuf,   sizeof(m_bestowTitleBuf),   "%s", GetEffectiveNobleTitle(v).c_str());
    snprintf(m_bestowCallingBuf, sizeof(m_bestowCallingBuf), "%s", GetEffectiveCallingTitle(v).c_str());
    std::string defEstate = !v.estateName.empty() ? v.estateName : DQB2Mem::MemoryBridge::GetIslandName(v.island);
    snprintf(m_bestowEstateBuf,  sizeof(m_bestowEstateBuf),  "%s", defEstate.c_str());
    m_bestowSyncJobIdx    = 0;
    m_bestowSyncNativeJob = !v.isStory && (v.stage == LifeStage::Adult || v.stage == LifeStage::Child);
    m_bestowSwapOutfit    = !v.isStory && (v.stage == LifeStage::Adult);
    (void)mem;
}

void VillagerLifeSimMod::RenderBestowTitleModal(DQB2Mem::MemoryBridge& mem) {
    if (!m_bestowModalOpen) return;
    auto it = m_villagers.find(m_bestowTargetSlot);
    if (it == m_villagers.end()) {
        m_bestowModalOpen = false;
        return;
    }
    VillagerRecord& v = it->second;

    ImGuiIO& io = ImGui::GetIO();
    const float winW = (std::min)(820.0f, io.DisplaySize.x - 60.0f);
    const float winH = (std::min)(710.0f, io.DisplaySize.y - 60.0f);
    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));

    bool open = true;
    char winHdr[128];
    snprintf(winHdr, sizeof(winHdr), "Royal Decree - Bestow Title & Profession (%s)  [X to Close]###BestowModal",
             v.name.c_str());
    if (ImGui::Begin(winHdr, &open, ImGuiWindowFlags_NoCollapse)) {
        const std::string curPreview = LifeSimDialogue::FormatFullTitledName(v.name, m_bestowTitleBuf, m_bestowEstateBuf);
        ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "%s", curPreview.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("|  %s  |  %s  |  Story: %s",
                            LifeSimDialogue::GetSocialClassName(static_cast<LifeSimDialogue::SocialClass>(m_bestowClassDraft)),
                            m_bestowCallingBuf[0] ? m_bestowCallingBuf : "Villager",
                            LifeSimDialogue::GetStoryActName(m_currentStoryAct));
        ImGui::Separator();

        // 1) SOCIAL CLASS / RANK BUTTONS
        ImGui::TextColored(ImVec4(0.84f, 0.90f, 1.0f, 1.0f), "1. Social Class / Rank:");
        static const char* kClassLabels[] = { "Commoner", "Guild", "Knight", "Gentry", "Nobility", "Royalty" };
        for (int ci = 0; ci < 6; ++ci) {
            if (ci > 0) ImGui::SameLine();
            bool sel = (m_bestowClassDraft == ci);
            if (sel) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.82f, 0.62f, 0.16f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_Text,   ImVec4(0.08f, 0.08f, 0.12f, 1.0f));
            }
            if (ImGui::Button(kClassLabels[ci])) {
                m_bestowClassDraft = ci;
            }
            if (sel) ImGui::PopStyleColor(2);
        }

        // 2) NOBLE / ROYAL / HONORIFIC TITLE PRESETS
        ImGui::Spacing();
        ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "2. Title / Honorific (or type your own):");
        ImGui::SetNextItemWidth(260.0f);
        ImGui::InputText("##TitleInput", m_bestowTitleBuf, sizeof(m_bestowTitleBuf));
        ImGui::SameLine();
        if (ImGui::SmallButton("Clear Title")) m_bestowTitleBuf[0] = '\0';

        struct TitlePreset { int cls; const char* m; const char* f; };
        static const TitlePreset kTitlePresets[] = {
            { 5, "King",      "Queen"       },
            { 5, "Prince",    "Princess"    },
            { 5, "Sovereign", "Sovereign"   },
            { 4, "Archduke",  "Archduchess" },
            { 4, "Duke",      "Duchess"     },
            { 4, "Marquess",  "Marchioness" },
            { 4, "Count",     "Countess"    },
            { 4, "Viscount",  "Viscountess" },
            { 4, "Baron",     "Baroness"    },
            { 3, "Lord",      "Lady"        },
            { 3, "Steward",   "Steward"     },
            { 3, "Elder Magus","Elder Magus"},
            { 2, "Sir",       "Dame"        },
            { 2, "Commander", "Commander"   },
            { 2, "Captain",   "Captain"     },
            { 2, "Champion",  "Champion"    },
            { 1, "Master",    "Mistress"    },
        };
        int wrap = 0;
        for (size_t i = 0; i < (sizeof(kTitlePresets) / sizeof(kTitlePresets[0])); ++i) {
            const auto& tp = kTitlePresets[i];
            const char* lbl = (v.sex == 1) ? tp.m : tp.f;
            if (wrap > 0 && (wrap % 6) != 0) ImGui::SameLine();
            char btnId[48];
            snprintf(btnId, sizeof(btnId), "%s##tp%zu", lbl, i);
            if (ImGui::SmallButton(btnId)) {
                m_bestowClassDraft = tp.cls;
                snprintf(m_bestowTitleBuf, sizeof(m_bestowTitleBuf), "%s", lbl);
            }
            wrap++;
        }

        // 3) CREATIVE PROFESSION / CALLING PRESETS
        ImGui::Spacing();
        ImGui::TextColored(ImVec4(0.56f, 0.94f, 0.72f, 1.0f), "3. Calling / Profession (creative roles inherited by family!):");
        ImGui::SetNextItemWidth(280.0f);
        ImGui::InputText("##CallingInput", m_bestowCallingBuf, sizeof(m_bestowCallingBuf));

        struct JobPreset { const char* label; int cls; int nativeJobId; };
        static const JobPreset kJobPresets[] = {
            { "Farmer",            0, 17 },
            { "Baker",             0, 81 },
            { "Royal Chef",        1, 81 },
            { "Botanist",          1, 17 },
            { "Herbalist",         1, 17 },
            { "Apothecary",        1, 11 },
            { "Blacksmith",        1, 49 },
            { "Carpenter",         1, 2  },
            { "Merchant",          1, 5  },
            { "Jeweler",           1, 5  },
            { "Tavern Keeper",     0, 8  },
            { "Bard",              1, 13 },
            { "Dancer",            1, 9  },
            { "Singer",            1, 14 },
            { "Cleric",            1, 11 },
            { "Court Magus",       3, 58 },
            { "High Scholar",      3, 79 },
            { "Archivist",         3, 79 },
            { "Royal Steward",     3, 5  },
            { "Guard Captain",     2, 6  },
            { "Royal Guard",       2, 61 },
            { "Paladin",           2, 60 },
            { "Ranger",            2, 6  },
            { "Sailor",            0, 7  },
            { "Shipwright",        1, 7  },
            { "Miner",             0, 4  },
            { "Fisher",            0, 84 },
            { "Royal Baker",       4, 81 },
            { "Court Bard",        4, 13 },
            { "Head Gardener",     0, 17 },
            { "Village Elder",     3, 56 },
            { "Monarch",           5, 12 },
        };
        int jWrap = 0;
        for (size_t i = 0; i < (sizeof(kJobPresets) / sizeof(kJobPresets[0])); ++i) {
            const auto& jp = kJobPresets[i];
            if (jWrap > 0 && (jWrap % 6) != 0) ImGui::SameLine();
            char jbId[64];
            snprintf(jbId, sizeof(jbId), "%s##jp%zu", jp.label, i);
            if (ImGui::SmallButton(jbId)) {
                snprintf(m_bestowCallingBuf, sizeof(m_bestowCallingBuf), "%s", jp.label);
                m_bestowSyncJobIdx = jp.nativeJobId;
                if (m_bestowClassDraft < jp.cls) m_bestowClassDraft = jp.cls;
            }
            jWrap++;
        }

        // 4) ESTATE / DOMAIN NAME
        ImGui::Spacing();
        ImGui::TextColored(ImVec4(0.84f, 0.78f, 1.0f, 1.0f), "4. Estate / Domain (for 'Duke of ...' / 'King of ...'):");
        ImGui::SetNextItemWidth(260.0f);
        ImGui::InputText("##EstateInput", m_bestowEstateBuf, sizeof(m_bestowEstateBuf));
        static const char* kEstates[] = { "Furrowfield", "Green Gardens", "Scarlet Sands", "Cerulean Steppe", "Khrumbul-Dun", "Moonbrooke", "Isle of Awakening", "Willowbrook" };
        for (size_t i = 0; i < (sizeof(kEstates) / sizeof(kEstates[0])); ++i) {
            ImGui::SameLine();
            if (i == 4) { ImGui::NewLine(); }
            char ebId[64];
            snprintf(ebId, sizeof(ebId), "%s##es%zu", kEstates[i], i);
            if (ImGui::SmallButton(ebId)) {
                snprintf(m_bestowEstateBuf, sizeof(m_bestowEstateBuf), "%s", kEstates[i]);
            }
        }

        // 5) OPTIONAL NATIVE DQB2 JOB & LIVE 3D OUTFIT SYNC
        ImGui::Spacing();
        if (!v.isStory && v.stage == LifeStage::Adult) {
            ImGui::Checkbox("Also update villager's native DQB2 job behavior (safe for non-Story Adults)", &m_bestowSyncNativeJob);
            if (m_bestowSyncNativeJob) {
                ImGui::Checkbox("Swap villager's 3D outfit to match their new job (Live 3D)", &m_bestowSwapOutfit);
            }
        } else if (!v.isStory && v.stage == LifeStage::Child) {
            ImGui::Checkbox("Set this as their future Adult profession & outfit when they grow up", &m_bestowSyncNativeJob);
        } else if (v.isStory) {
            ImGui::TextDisabled("(Story NPC's internal quest job is protected automatically; title & calling apply to all dialogue, profiles, quests & children!)");
        } else {
            ImGui::TextDisabled("(Elders keep their safe elder model; title & calling apply to dialogue, profiles & lineage!)");
        }

        ImGui::Separator();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.52f, 0.34f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.66f, 0.42f, 1.0f));
        if (ImGui::Button("Bestow Title & Profession!", ImVec2(280.0f, 42.0f))) {
            int jobToSync = m_bestowSyncNativeJob ? m_bestowSyncJobIdx : 0;
            ApplyGrantedTitleAndJob(
                mem, v,
                static_cast<LifeSimDialogue::SocialClass>(m_bestowClassDraft),
                m_bestowTitleBuf, m_bestowCallingBuf, m_bestowEstateBuf,
                jobToSync, m_bestowSyncNativeJob && m_bestowSwapOutfit);
            m_bestowModalOpen = false;
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120.0f, 42.0f))) {
            m_bestowModalOpen = false;
        }
    }
    ImGui::End();
    if (!open) {
        m_bestowModalOpen = false;
    }
}

void VillagerLifeSimMod::EnsureGiftProfile(VillagerRecord& v) {
    if (v.giftProfileReady && !v.lovedGifts.empty() && !v.likedGifts.empty() && !v.dislikedGifts.empty()) return;
    uint32_t seedVal = v.slot * 2654435761u ^ static_cast<uint32_t>(v.charType * 40503u);
    for (unsigned char c : v.name) seedVal = (seedVal * 31u) ^ c;
    auto prof = LifeSimDialogue::ClassifyParentProfession(v.job, v.charType, v.name);
    LifeSimRelations::GenerateNpcGiftPreferences(
        seedVal, v.personality, prof, GetEffectiveSocialClass(v),
        v.charType, GetEffectiveCallingTitle(v),
        v.lovedGifts, v.likedGifts, v.dislikedGifts);
    v.giftProfileReady = true;
}

void VillagerLifeSimMod::EnsureDesiredMaxChildren(VillagerRecord& v) {
    if (v.desiredMaxChildren >= 3 && v.desiredMaxChildren <= 5) return;
    std::uniform_int_distribution<int> pct(1, 100);
    const int roll = pct(m_rng);
    using P = LifeSimDialogue::Personality;
    switch (v.personality) {
        // Warm / lively / exuberant personalities often dream of larger families (4-5)
        case P::Caring:
        case P::Gentle:
        case P::Energetic:
        case P::Dreamy:
        case P::Goofy:
        case P::Flamboyant:
        case P::Hype:
        case P::Bubbly:
        case P::Silly:
            v.desiredMaxChildren = (roll <= 20) ? 3 : ((roll <= 55) ? 4 : 5);
            break;
        // Quiet / reserved / picky / sharp personalities more often prefer a cozy 3-child family
        case P::Stoic:
        case P::Shy:
        case P::Bookish:
        case P::Proud:
        case P::Diligent:
        case P::Snobby:
        case P::Fancy:
        case P::Cranky:
        case P::Sassy:
        case P::Eccentric:
        case P::Bully:
        case P::Lazy:
            v.desiredMaxChildren = (roll <= 55) ? 3 : ((roll <= 85) ? 4 : 5);
            break;
        // Balanced / spirited personalities split evenly across 3, 4, or 5
        default:
            v.desiredMaxChildren = (roll <= 35) ? 3 : ((roll <= 70) ? 4 : 5);
            break;
    }
}

int VillagerLifeSimMod::GetNpcEffectiveMaxChildren(const VillagerRecord& v) const {
    const int globalCap = (std::max)(1, m_maxChildrenPerCouple);
    if (globalCap <= 3) return globalCap;
    int personal = v.desiredMaxChildren;
    if (personal < 3 || personal > 5) {
        uint32_t h = v.slot * 2654435761u ^ static_cast<uint32_t>(v.charType * 40503u) ^ static_cast<uint32_t>(v.personality);
        personal = 3 + static_cast<int>(h % 3u);
    }
    if (globalCap > 5) {
        return (std::min)(globalCap, personal + (globalCap - 5));
    }
    return (std::min)(globalCap, (std::max)(3, personal));
}

void VillagerLifeSimMod::EnsureDailyMood(VillagerRecord& v, bool forceRoll) {
    if (!forceRoll && v.moodDay == m_currentDay && !v.moodReason.empty()) return;
    bool hasPartner = (v.partnerSlot >= 0 || v.isMarriedToBuilder);
    bool hasRival = false;
    for (const auto& r : v.npcRelations) {
        if (r.score <= -20) { hasRival = true; break; }
    }
    bool recentlyGrieving = false;
    for (const auto& m : m_memorial) {
        if (m.island == v.island && m.passedDay > 0 && (m_currentDay - m.passedDay) >= 0 && (m_currentDay - m.passedDay) <= 3) {
            recentlyGrieving = true;
            break;
        }
    }
    v.dailyMood = LifeSimDialogue::RollDailyMoodForVillager(
        v.personality, hasPartner, hasRival, recentlyGrieving, m_rng, v.moodReason);
    v.moodDay = m_currentDay;
}

void VillagerLifeSimMod::RevealGiftPreference(VillagerRecord& v, uint16_t itemId) {
    if (std::find(v.discoveredGifts.begin(), v.discoveredGifts.end(), itemId) == v.discoveredGifts.end()) {
        v.discoveredGifts.push_back(itemId);
    }
}

void VillagerLifeSimMod::AddNpcMemory(VillagerRecord& v, const std::string& otherName, int sentiment, const std::string& text) {
    if (text.empty()) return;
    v.memories.push_back({ m_currentDay, otherName, sentiment, text });
    if (v.memories.size() > 30) {
        v.memories.erase(v.memories.begin());
    }
}

void VillagerLifeSimMod::AdjustPlayerAffinity(VillagerRecord& v, int delta) {
    v.playerAffinity = (std::max)(-100, (std::min)(100, v.playerAffinity + delta));
}

void VillagerLifeSimMod::AdjustNpcPairRelation(
    VillagerRecord& a, VillagerRecord& b, int delta,
    const std::string& reasonA, const std::string& reasonB,
    const std::string& memA, const std::string& memB) {
    auto applyOne = [&](VillagerRecord& self, const VillagerRecord& other, int d, const std::string& reason, const std::string& memText) {
        NpcRelationRecord* entry = nullptr;
        for (auto& r : self.npcRelations) {
            if (r.otherSlot == other.slot || (!other.name.empty() && r.otherName == other.name)) {
                entry = &r;
                break;
            }
        }
        if (!entry) {
            self.npcRelations.push_back({ other.slot, other.name, 0, reason, m_currentDay });
            entry = &self.npcRelations.back();
        }
        entry->otherSlot = other.slot;
        entry->otherName = other.name;
        entry->score     = (std::max)(-100, (std::min)(100, entry->score + d));
        entry->lastDay   = m_currentDay;
        if (!reason.empty()) entry->reason = reason;
        if (!memText.empty()) {
            AddNpcMemory(self, other.name, (d > 0) ? 1 : ((d < 0) ? -1 : 0), memText);
        }
        // Sort by strongest bond/rivalry first so the Profile stays easy to browse!
        std::sort(self.npcRelations.begin(), self.npcRelations.end(),
                  [](const NpcRelationRecord& x, const NpcRelationRecord& y) {
                      return std::abs(x.score) > std::abs(y.score);
                  });
        if (self.npcRelations.size() > 24) {
            self.npcRelations.resize(24);
        }
    };
    applyOne(a, b, delta, reasonA, memA);
    applyOne(b, a, delta, reasonB, memB);
}

int VillagerLifeSimMod::CountTotalBuilderChildren() const {
    int count = 0;
    for (const auto& kv : m_villagers) {
        if (kv.second.parentASlot == 0 || kv.second.parentBSlot == 0) count++;
    }
    for (const auto& m : m_memorial) {
        if (m.parentASlot == 0 || m.parentBSlot == 0) count++;
    }
    return count;
}

int VillagerLifeSimMod::CountNpcTotalChildren(const VillagerRecord& v) const {
    int count = 0;
    for (const auto& kv : m_villagers) {
        const auto& c = kv.second;
        bool mA = (c.parentASlot == static_cast<int>(v.slot) && (c.parentAName.empty() || c.parentAName == v.name)) ||
                  (!v.name.empty() && c.parentAName == v.name);
        bool mB = (c.parentBSlot == static_cast<int>(v.slot) && (c.parentBName.empty() || c.parentBName == v.name)) ||
                  (!v.name.empty() && c.parentBName == v.name);
        if (mA || mB) count++;
    }
    for (const auto& m : m_memorial) {
        bool mA = (!v.name.empty() && m.parentAName == v.name);
        bool mB = (!v.name.empty() && m.parentBName == v.name);
        if (mA || mB) count++;
    }
    return (std::max)(count, v.childrenCount);
}

bool VillagerLifeSimMod::IsEligibleBuilderRomance(
    const VillagerRecord& v, uint8_t /*builderSex*/, uint8_t curIsland, bool checkIsland) const {
    if (!v.isAlive) return false;
    if (checkIsland && v.island != curIsland) return false;
    if (v.stage != LifeStage::Adult && v.stage != LifeStage::Elder) return false; // Adult, Elder & Monster NPCs! Never children!
    if (v.sex != 1 && v.sex != 2) return false;
    // Player (Builder) can romance, marry, and have children with BOTH same-sex and opposite-sex NPCs!
    // (NPC-to-NPC romance remains opposite-sex only.)
    if (v.parentASlot == 0 || v.parentBSlot == 0) return false; // Never Builder's own child!
    // Never Builder's own surviving parent or sibling after Dynasty Succession!
    const int vSlot = static_cast<int>(v.slot);
    if (m_builderProfile.parentASlot == vSlot || m_builderProfile.parentBSlot == vSlot) return false;
    if (m_builderProfile.parentASlot <= -1000 &&
        (v.parentASlot == m_builderProfile.parentASlot || v.parentBSlot == m_builderProfile.parentASlot)) return false;
    if (m_builderProfile.parentBSlot > 0 &&
        (v.parentASlot == m_builderProfile.parentBSlot || v.parentBSlot == m_builderProfile.parentBSlot)) return false;
    return true;
}

int VillagerLifeSimMod::GetDaysUntilMarriedChild(const VillagerRecord& spouse) const {
    if (!spouse.isMarriedToBuilder || spouse.stage != LifeStage::Adult) return -1;
    int refDay = (spouse.lastMarriageChildDay > -900) ? spouse.lastMarriageChildDay : spouse.marriedToBuilderDay;
    if (refDay < 0) refDay = m_currentDay;
    int elapsed = m_currentDay - refDay;
    if (elapsed < 0) elapsed = 0;
    return (std::max)(0, m_marriageChildDays - elapsed);
}

bool VillagerLifeSimMod::MarryNpcToBuilder(DQB2Mem::MemoryBridge& mem, VillagerRecord& v, bool npcProposed) {
    const auto& gs = mem.GetSnapshot();
    const uint8_t builderSex = GetEffectiveBuilderSex(mem);
    if (!IsEligibleBuilderRomance(v, builderSex, gs.currentIsland, false)) return false;

    // Clear any previous Builder spouse link cleanly
    for (auto& kv : m_villagers) {
        if (kv.second.isMarriedToBuilder && kv.second.slot != v.slot) {
            kv.second.isMarriedToBuilder = false;
        }
    }
    // If the NPC had a prior NPC partner, part ways cleanly
    if (v.partnerSlot >= 0) {
        auto pit = m_villagers.find(static_cast<uint32_t>(v.partnerSlot));
        if (pit != m_villagers.end() && pit->second.partnerSlot == static_cast<int>(v.slot)) {
            pit->second.partnerSlot = -1;
        }
        v.partnerSlot = -1;
    }

    v.isMarriedToBuilder   = true;
    v.marriedToBuilderDay  = m_currentDay;
    v.lastMarriageChildDay = -999;
    v.playerAffinity       = 100;
    m_builderSpouseSlot    = static_cast<int>(v.slot);

    const std::string bName = gs.builderName.empty() ? "Builder" : gs.builderName;
    AddNpcMemory(v, bName, 1,
                 npcProposed
                     ? ("Gathered up the courage to propose to " + bName + " -- and we got married!")
                     : (bName + " proposed marriage, and we vowed to build a family together!"));

    char chron[260];
    snprintf(chron, sizeof(chron),
             "%s and %s got married on %s!%s",
             bName.c_str(), v.name.c_str(),
             DQB2Mem::MemoryBridge::GetIslandName(v.island),
             (v.stage == LifeStage::Adult) ? " Expecting a child in 6 days!" : "");
    RecordChronicle(chron, true, "Just Married!");

    // Show joyful acceptance vow right in the native DQB2 speech bubble!
    const auto relProf = BuildRelationProfile(v, mem);
    m_dialogueBox.active           = true;
    m_dialogueBox.speakerSlot      = v.slot;
    m_dialogueBox.speakerStage     = static_cast<int>(v.stage);
    m_dialogueBox.speakerName      = LifeSimDialogue::FormatFullTitledName(v.name, GetEffectiveNobleTitle(v), "");
    m_dialogueBox.stageBadge       = "Spouse  |  10/10 Hearts";
    m_dialogueBox.personalityBadge = LifeSimDialogue::GetPersonalityName(v.personality);
    m_dialogueBox.text             = LifeSimRelations::PickProposalAcceptedLine(relProf, m_rng);
    m_dialogueBox.hasChoice        = false;
    m_dialogueBox.isNpcProposal    = false;
    m_dialogueBox.accentLine1      = (v.stage == LifeStage::Adult)
        ? ("You are now married! Your first child together will arrive in " + std::to_string(m_marriageChildDays) + " in-game days.")
        : "You are now happily married!";
    m_dialogueBox.accentLine2.clear();
    m_dialogueBox.accent1Pink      = true;
    m_dialogueBox.accent2Green     = false;
    m_dialogueBox.elapsedSec       = 0.0f;
    m_dialogueBox.remainingSec     = 45.0f;

    SaveStateFile();
    return true;
}

void VillagerLifeSimMod::DivorceBuilderSpouse(DQB2Mem::MemoryBridge& mem, VillagerRecord& v) {
    if (!v.isMarriedToBuilder) return;
    const std::string bName = mem.GetSnapshot().builderName.empty() ? "Builder" : mem.GetSnapshot().builderName;
    v.isMarriedToBuilder   = false;
    v.marriedToBuilderDay  = -1;
    v.lastMarriageChildDay = -999;
    if (m_builderSpouseSlot == static_cast<int>(v.slot)) m_builderSpouseSlot = -1;
    AdjustPlayerAffinity(v, -35);
    AddNpcMemory(v, bName, -1, "Parted ways with " + bName + " and ended their marriage.");
    RecordChronicle(bName + " and " + v.name + " parted ways amicably.", true, "Marriage Ended");
    SaveStateFile();
}

bool VillagerLifeSimMod::GiveGiftToNpc(DQB2Mem::MemoryBridge& mem, VillagerRecord& v, uint16_t itemId) {
    if (!v.isAlive || v.stage == LifeStage::Deceased || v.stage == LifeStage::Passed) return false;
    EnsureGiftProfile(v);
    if (mem.CountItemOwned(itemId) <= 0) {
        ModManager::Instance().PushToast("Gift Unavailable", "You don't have that item in your Inventory or Bag!", 3.5f);
        return false;
    }
    if (!mem.ConsumeItem(itemId, 1)) return false;

    if (v.lastPlayerGiftDay != m_currentDay) {
        v.lastPlayerGiftDay = m_currentDay;
        v.playerGiftsToday  = 0;
    }
    const bool diminished = (v.playerGiftsToday >= 2);
    v.playerGiftsToday++;

    const auto reaction = LifeSimRelations::EvaluateGiftReaction(itemId, v.lovedGifts, v.likedGifts, v.dislikedGifts);
    const int delta     = LifeSimRelations::GetGiftAffinityDelta(reaction, diminished);
    const std::string itemName = LifeSimRelations::GetGiftItemName(itemId);
    const std::string bName    = mem.GetSnapshot().builderName.empty() ? "Builder" : mem.GetSnapshot().builderName;
    const auto relProf         = BuildRelationProfile(v, mem);

    RevealGiftPreference(v, itemId);
    AdjustPlayerAffinity(v, delta);

    const char* tierWord = (reaction == LifeSimRelations::GiftReaction::Loved) ? "Loved!"
                         : (reaction == LifeSimRelations::GiftReaction::Liked) ? "Liked"
                         : (reaction == LifeSimRelations::GiftReaction::Disliked) ? "Disliked" : "Neutral";
    int memSent = (reaction == LifeSimRelations::GiftReaction::Disliked) ? -1
                : (reaction == LifeSimRelations::GiftReaction::Neutral ? 0 : 1);
    AddNpcMemory(v, bName, memSent,
                 bName + " gifted me " + itemName + " (" + tierWord + ").");

    // Show instant in-character native DQB2 speech bubble reaction!
    m_dialogueBox.active           = true;
    m_dialogueBox.speakerSlot      = v.slot;
    m_dialogueBox.speakerStage     = static_cast<int>(v.stage);
    m_dialogueBox.speakerName      = LifeSimDialogue::FormatFullTitledName(v.name, GetEffectiveNobleTitle(v), "");
    m_dialogueBox.personalityBadge = LifeSimDialogue::GetPersonalityName(v.personality);
    m_dialogueBox.text             = LifeSimRelations::PickGiftReactionLine(reaction, itemName, relProf, m_rng);
    m_dialogueBox.hasChoice        = false;
    m_dialogueBox.isNpcProposal    = false;

    const float heartsNow = (std::max)(0.0f, static_cast<float>(v.playerAffinity) / 10.0f);
    char badgeBuf[112];
    snprintf(badgeBuf, sizeof(badgeBuf), "Gift: %s  |  %.1f / 10 Hearts", tierWord, heartsNow);
    m_dialogueBox.stageBadge = badgeBuf;

    char accBuf[160];
    if (delta >= 0) {
        snprintf(accBuf, sizeof(accBuf), "%s %s! (+%.1f Hearts%s) - Recorded in Profile!",
                 itemName.c_str(), tierWord, static_cast<float>(delta) / 10.0f,
                 diminished ? ", daily cap gentle" : "");
    } else {
        snprintf(accBuf, sizeof(accBuf), "%s %s! (%.1f Hearts) - Recorded in Profile!",
                 itemName.c_str(), tierWord, static_cast<float>(delta) / 10.0f);
    }
    m_dialogueBox.accentLine1  = accBuf;
    m_dialogueBox.accentLine2.clear();
    m_dialogueBox.accent1Pink  = (reaction == LifeSimRelations::GiftReaction::Loved || reaction == LifeSimRelations::GiftReaction::Liked);
    m_dialogueBox.accent2Green = false;
    m_dialogueBox.elapsedSec   = 0.0f;
    m_dialogueBox.remainingSec = 45.0f;

    SaveStateFile();
    return true;
}

void VillagerLifeSimMod::OpenGiftModal(uint32_t slot, DQB2Mem::MemoryBridge& mem) {
    auto it = m_villagers.find(slot);
    if (it == m_villagers.end() || !it->second.isAlive) return;
    EnsureGiftProfile(it->second);

    m_dialogueBox.active  = false;
    m_familyPrompt.active = false;
    m_graveBox.active     = false;
    m_bestowModalOpen     = false;
    if (auto* qm = QuestInterface(ModManager::Instance().FindModById("villager_quests"))) {
        qm->DismissPopups();
    }
    m_giftModalOpen  = true;
    m_giftTargetSlot = slot;
    (void)mem;
}

void VillagerLifeSimMod::ProcessMarriedChildbirth(DQB2Mem::MemoryBridge& mem) {
    if (m_builderSpouseSlot < 0) return;
    auto it = m_villagers.find(static_cast<uint32_t>(m_builderSpouseSlot));
    if (it == m_villagers.end() || !it->second.isAlive || !it->second.isMarriedToBuilder) {
        m_builderSpouseSlot = -1;
        return;
    }
    VillagerRecord& spouse = it->second;
    if (spouse.stage != LifeStage::Adult) return; // Elders enjoy peaceful marriage without childbirth
    if (CountTotalBuilderChildren() >= m_maxBuilderChildren) return;
    if (CountNpcTotalChildren(spouse) >= GetNpcEffectiveMaxChildren(spouse)) return;

    int daysLeft = GetDaysUntilMarriedChild(spouse);
    if (daysLeft > 0) return;

    // 6+ days since wedding / last married child! Attempt live 3D spawn!
    if (SpawnChildWithBuilder(mem, spouse, "", true)) {
        spouse.lastMarriageChildDay = m_currentDay;
        const std::string bName = mem.GetSnapshot().builderName.empty() ? "Builder" : mem.GetSnapshot().builderName;
        AddNpcMemory(spouse, bName, 1,
                     "Welcomed a precious child with " + bName + " after " + std::to_string(m_marriageChildDays) + " happy days of marriage!");
        SaveStateFile();
    }
}

void VillagerLifeSimMod::ProcessNpcSocialProximity(float dt, DQB2Mem::MemoryBridge& mem) {
    m_npcSocialTimer += dt;
    if (m_npcSocialTimer < 45.0f) return;
    m_npcSocialTimer = 0.0f;

    if (m_pairDailyGainDay != m_currentDay) {
        m_pairDailyGainDay = m_currentDay;
        m_pairDailyRelGain.clear();
        m_pairDailyAffGain.clear();
    }

    const auto& gs = mem.GetSnapshot();
    const uint8_t curIsland = gs.currentIsland;
    const std::string islName = DQB2Mem::MemoryBridge::GetIslandName(curIsland);

    struct LiveNpcPos { uint32_t slot; float x, y, z; };
    std::vector<LiveNpcPos> live;
    for (const auto& kv : m_villagers) {
        const auto& v = kv.second;
        if (!v.isAlive || v.island != curIsland) continue;
        if (v.stage == LifeStage::Deceased || v.stage == LifeStage::Passed) continue;
        float vx = 0.0f, vy = 0.0f, vz = 0.0f;
        if (!mem.GetLiveActorPosition(v.charType, v.slot, vx, vy, vz)) {
            DQB2Mem::NpcSnapshot snap;
            if (!mem.ReadNpc(v.slot, snap)) continue;
            vx = snap.x; vy = snap.y; vz = snap.z;
        }
        if (!std::isfinite(vx) || !std::isfinite(vz)) continue;
        live.push_back({ v.slot, vx, vy, vz });
    }
    if (live.size() < 2) return;

    std::vector<std::pair<uint32_t, uint32_t>> closePairs;
    for (size_t i = 0; i < live.size(); ++i) {
        for (size_t j = i + 1; j < live.size(); ++j) {
            float dx = live[i].x - live[j].x;
            float dy = live[i].y - live[j].y;
            float dz = live[i].z - live[j].z;
            if (dx * dx + dy * dy + dz * dz <= 100.0f) { // Within 10 blocks!
                closePairs.push_back({ live[i].slot, live[j].slot });
            }
        }
    }
    if (closePairs.empty()) return;

    std::uniform_int_distribution<size_t> pd(0, closePairs.size() - 1);
    const auto picked = closePairs[pd(m_rng)];
    auto itA = m_villagers.find(picked.first);
    auto itB = m_villagers.find(picked.second);
    if (itA == m_villagers.end() || itB == m_villagers.end()) return;
    VillagerRecord& a = itA->second;
    VillagerRecord& b = itB->second;

    const uint32_t pKey = MakePairKey(a.slot, b.slot);
    // Cap daily positive relationship growth per pair so two villagers standing next to each other
    // on Day 1 (like Malroth & Lulu on the Tutorial Beach) can NEVER skyrocket to Lovers in minutes!
    if (m_pairDailyRelGain[pKey] >= 16) return;

    int curScore = 0;
    for (const auto& r : a.npcRelations) {
        if (r.otherSlot == b.slot) { curScore = r.score; break; }
    }
    const bool tutorialPaused = IsTutorialBeachRomancePaused(curIsland);
    const bool romPossible = (!tutorialPaused &&
                              a.stage == LifeStage::Adult && b.stage == LifeStage::Adult &&
                              a.sex != b.sex && !AreDirectlyRelated(a, b) &&
                              !a.isMarriedToBuilder && !b.isMarriedToBuilder &&
                              (m_allowStoryNpcCouples || (!a.isStory && !b.isStory)) &&
                              (a.partnerSlot < 0 || a.partnerSlot == static_cast<int>(b.slot)) &&
                              (b.partnerSlot < 0 || b.partnerSlot == static_cast<int>(a.slot)));

    auto beat = LifeSimRelations::GenerateNpcInteractionBeat(
        a.name, a.personality, LifeSimDialogue::ClassifyParentProfession(a.job, a.charType, a.name),
        GetEffectiveSocialClass(a), GetEffectiveCallingTitle(a), DetectMonsterKind(a.charType, a.job, a.name) != MonsterKind::None,
        b.name, b.personality, LifeSimDialogue::ClassifyParentProfession(b.job, b.charType, b.name),
        GetEffectiveSocialClass(b), GetEffectiveCallingTitle(b), DetectMonsterKind(b.charType, b.job, b.name) != MonsterKind::None,
        romPossible, curScore, islName, m_rng);

    int appliedDelta = beat.delta;
    if (appliedDelta > 0) {
        int room = (std::max)(0, 16 - m_pairDailyRelGain[pKey]);
        appliedDelta = (std::min)(appliedDelta, room);
        if (appliedDelta <= 0) return;
        m_pairDailyRelGain[pKey] += appliedDelta;
    }

    AdjustNpcPairRelation(a, b, appliedDelta, beat.reasonA, beat.reasonB, beat.memoryA, beat.memoryB);

    // Only allow natural coupling after at least m_minRomanceDays full in-game days of knowing each other (never Day 1!)
    const int daysSinceMet = (std::max)(0, m_currentDay - (std::max)(a.firstMetDay, b.firstMetDay));
    if (romPossible && a.partnerSlot < 0 && b.partnerSlot < 0 && daysSinceMet >= m_minRomanceDays) {
        int newScore = 0;
        for (const auto& r : a.npcRelations) {
            if (r.otherSlot == b.slot || r.otherName == b.name) { newScore = r.score; break; }
        }
        int sharedPosMems = 0;
        for (const auto& m : a.memories) {
            if (m.otherName == b.name && m.sentiment > 0) sharedPosMems++;
        }
        if (newScore >= 75 && sharedPosMems >= 3) {
            a.partnerSlot  = static_cast<int>(b.slot);
            b.partnerSlot  = static_cast<int>(a.slot);
            a.partneredDay = m_currentDay;
            b.partneredDay = m_currentDay;
            AddNpcMemory(a, b.name, 1, "Confessed feelings to " + b.name + " and became partners!");
            AddNpcMemory(b, a.name, 1, "Confessed feelings to " + a.name + " and became partners!");
            RecordChronicle(a.name + " and " + b.name + " fell in love on " + islName + "!", true, "New Couple!");
            SaveStateFile();
        }
    }
}

void VillagerLifeSimMod::SeedInitialNpcRelationships(DQB2Mem::MemoryBridge& mem) {
    bool anyRel = false;
    for (const auto& kv : m_villagers) {
        if (!kv.second.npcRelations.empty()) { anyRel = true; break; }
    }
    if (anyRel || m_villagers.size() < 2) return;

    const uint8_t curIsland = mem.GetSnapshot().currentIsland;
    const std::string islName = DQB2Mem::MemoryBridge::GetIslandName(curIsland);
    std::vector<uint32_t> slots;
    for (const auto& kv : m_villagers) {
        if (kv.second.isAlive && kv.second.island == curIsland) slots.push_back(kv.first);
    }
    if (slots.size() < 2) return;

    std::shuffle(slots.begin(), slots.end(), m_rng);
    size_t maxPairs = (std::min)(slots.size(), static_cast<size_t>(6));
    for (size_t i = 0; i < maxPairs; ++i) {
        size_t j = (i + 1) % slots.size();
        if (slots[i] == slots[j]) continue;
        auto& a = m_villagers[slots[i]];
        auto& b = m_villagers[slots[j]];
        auto beat = LifeSimRelations::GenerateNpcInteractionBeat(
            a.name, a.personality, LifeSimDialogue::ClassifyParentProfession(a.job, a.charType, a.name),
            GetEffectiveSocialClass(a), GetEffectiveCallingTitle(a), DetectMonsterKind(a.charType, a.job, a.name) != MonsterKind::None,
            b.name, b.personality, LifeSimDialogue::ClassifyParentProfession(b.job, b.charType, b.name),
            GetEffectiveSocialClass(b), GetEffectiveCallingTitle(b), DetectMonsterKind(b.charType, b.job, b.name) != MonsterKind::None,
            false, 0, islName, m_rng);
        AdjustNpcPairRelation(a, b, beat.delta, beat.reasonA, beat.reasonB, beat.memoryA, beat.memoryB);
    }
}

bool VillagerLifeSimMod::IsTutorialBeachRomancePaused(uint8_t island) const {
    if (!m_pauseTutorialBeachRomance || m_enableFastRealTimeAging) return false;
    if (island != 1) return false; // Only Isle of Awakening opening beach before Furrowfield!
    if (m_everVisitedFurrowfield || m_everVisitedKhrumbulDun || m_everVisitedMoonbrooke || m_everVisitedMalhalla) {
        return false;
    }
    int livingAdults = 0;
    for (const auto& kv : m_villagers) {
        if (kv.second.isAlive && kv.second.island == 1 && kv.second.stage == LifeStage::Adult) {
            livingAdults++;
        }
    }
    return livingAdults <= 2; // Just Malroth & Lulu stranded on the shipwreck beach on a brand-new save!
}

void VillagerLifeSimMod::BreakUpNpcCouple(uint32_t slotA) {
    auto itA = m_villagers.find(slotA);
    if (itA == m_villagers.end() || itA->second.partnerSlot < 0) return;
    uint32_t slotB = static_cast<uint32_t>(itA->second.partnerSlot);
    std::string nameA = itA->second.name;
    std::string nameB = "former partner";

    itA->second.partnerSlot  = -1;
    itA->second.partneredDay = -1;

    auto itB = m_villagers.find(slotB);
    if (itB != m_villagers.end()) {
        nameB = itB->second.name;
        if (itB->second.partnerSlot == static_cast<int>(slotA)) {
            itB->second.partnerSlot  = -1;
            itB->second.partneredDay = -1;
        }
        // Reset romantic score back to neutral so they don't immediately re-pair the very next day
        for (auto& r : itB->second.npcRelations) {
            if (r.otherSlot == slotA || r.otherName == nameA) {
                r.score  = 0;
                r.reason = "Parted ways amicably and started fresh";
            }
        }
    }
    for (auto& r : itA->second.npcRelations) {
        if (r.otherSlot == slotB || r.otherName == nameB) {
            r.score  = 0;
            r.reason = "Parted ways amicably and started fresh";
        }
    }

    uint32_t key = MakePairKey(slotA, slotB);
    m_pairAffinity.erase(key);
    m_pairDailyRelGain.erase(key);
    m_pairDailyAffGain.erase(key);
    m_proximityTimers.erase(key);
    m_proximityCooldowns.erase(key);

    RecordChronicle(nameA + " and " + nameB + " parted ways and are now single.", false);
    SaveStateFile();
}

void VillagerLifeSimMod::ResetSingleNpcRelationships(uint32_t slot) {
    auto it = m_villagers.find(slot);
    if (it == m_villagers.end()) return;
    VillagerRecord& v = it->second;
    const std::string vName = v.name;

    // 1) Clear NPC-NPC partner cleanly
    if (v.partnerSlot >= 0) {
        BreakUpNpcCouple(slot);
    }

    // 2) Clear Builder marriage & hearts
    if (v.isMarriedToBuilder || m_builderSpouseSlot == static_cast<int>(slot)) {
        v.isMarriedToBuilder   = false;
        v.marriedToBuilderDay  = -1;
        v.lastMarriageChildDay = -999;
        if (m_builderSpouseSlot == static_cast<int>(slot)) m_builderSpouseSlot = -1;
    }
    v.playerAffinity = 0;
    v.lastPlayerChatDay = -999;
    v.playerChatsToday = 0;
    v.lastPlayerGiftDay = -999;
    v.playerGiftsToday = 0;
    v.npcRelations.clear();
    v.memories.clear();
    v.firstMetDay = m_currentDay;

    // 3) Remove reciprocal references in all other villagers & pair maps
    for (auto& kv : m_villagers) {
        if (kv.first == slot) continue;
        auto& other = kv.second;
        if (other.partnerSlot == static_cast<int>(slot)) {
            other.partnerSlot  = -1;
            other.partneredDay = -1;
        }
        other.npcRelations.erase(
            std::remove_if(other.npcRelations.begin(), other.npcRelations.end(),
                           [&](const NpcRelationRecord& r) { return r.otherSlot == slot || r.otherName == vName; }),
            other.npcRelations.end());
        uint32_t key = MakePairKey(slot, kv.first);
        m_pairAffinity.erase(key);
        m_pairDailyRelGain.erase(key);
        m_pairDailyAffGain.erase(key);
        m_proximityTimers.erase(key);
        m_proximityCooldowns.erase(key);
    }

    RecordChronicle("Reset all relationships, hearts & memories for " + vName + " (fresh start).", false);
    SaveStateFile();
}

bool VillagerLifeSimMod::DeleteModNpc(DQB2Mem::MemoryBridge& mem, uint32_t slot) {
    auto it = m_villagers.find(slot);
    if (it == m_villagers.end()) return false;
    // Hard safety: NEVER delete vanilla Story NPCs (slot < 1024 or isStory) so main quests can never break!
    if (it->second.isStory || slot < DQB2Mem::kGenericSlotStart) return false;

    const std::string vName = it->second.name;
    const uint16_t vCharType = it->second.charType;
    float vx = it->second.corpseX, vy = it->second.corpseY, vz = it->second.corpseZ;
    if (!mem.GetLiveActorPosition(vCharType, slot, vx, vy, vz)) {
        DQB2Mem::NpcSnapshot snap;
        if (mem.ReadNpc(slot, snap)) { vx = snap.x; vy = snap.y; vz = snap.z; }
    }

    // 1) Clean up partner, marriage, parent children lists & reciprocal relations
    ResetSingleNpcRelationships(slot);
    for (auto& kv : m_villagers) {
        if (kv.first == slot) continue;
        auto& o = kv.second;
        auto cit = std::remove(o.childrenNames.begin(), o.childrenNames.end(), vName);
        if (cit != o.childrenNames.end()) {
            o.childrenNames.erase(cit, o.childrenNames.end());
            o.childrenCount = static_cast<int>(o.childrenNames.size());
        }
        if (o.parentASlot == static_cast<int>(slot)) o.parentASlot = -1;
        if (o.parentBSlot == static_cast<int>(slot)) o.parentBSlot = -1;
    }

    // 2) Close any active popups pointing at this NPC
    if (m_dialogueBox.active && m_dialogueBox.speakerSlot == slot) m_dialogueBox.active = false;
    if (m_familyPrompt.active && m_familyPrompt.targetSlot == slot) m_familyPrompt.active = false;
    if (m_giftModalOpen && m_giftTargetSlot == slot) m_giftModalOpen = false;
    if (m_bestowModalOpen && m_bestowTargetSlot == slot) m_bestowModalOpen = false;
    if (m_selectedSlot == static_cast<int>(slot)) m_selectedSlot = -1;
    if (m_matchmakerA == static_cast<int>(slot)) m_matchmakerA = -1;
    if (m_matchmakerB == static_cast<int>(slot)) m_matchmakerB = -1;
    if (m_familyTreeFocusSlot == static_cast<int>(slot)) {
        m_familyTreeFocusSlot = -1;
        m_familyTreeFocusName.clear();
    }

    // 3) Despawn live 3D actor & clear generic NPC slot in game RAM
    mem.RetireCorpseSlot(slot, vCharType, vx, vy, vz);
    mem.RetireNpcSlot(slot);

    // 4) Remove from Life Sim tracking
    m_villagers.erase(slot);
    RecordChronicle("Removed mod villager " + vName + " from town and freed their resident slot.", false);
    SaveStateFile();
    SyncFromGameMemory(mem);
    return true;
}

void VillagerLifeSimMod::ResetAllRelationshipsAndMarriages() {
    m_builderSpouseSlot = -1;
    m_pairAffinity.clear();
    m_pairDailyRelGain.clear();
    m_pairDailyAffGain.clear();
    m_pairDailyGainDay = m_currentDay;
    m_proximityTimers.clear();
    m_proximityCooldowns.clear();
    m_activeProximityPairs.clear();

    for (auto& kv : m_villagers) {
        auto& v = kv.second;
        v.partnerSlot          = -1;
        v.partneredDay         = -1;
        v.isMarriedToBuilder   = false;
        v.marriedToBuilderDay  = -1;
        v.lastMarriageChildDay = -999;
        v.playerAffinity       = 0;
        v.lastPlayerChatDay    = -999;
        v.playerChatsToday     = 0;
        v.lastPlayerGiftDay    = -999;
        v.playerGiftsToday     = 0;
        v.firstMetDay          = m_currentDay;
        v.npcRelations.clear();
        v.memories.clear();
    }

    RecordChronicle("Reset ALL villager relationships, couples, marriages & hearts for a fresh natural start!", false);
    SaveStateFile();
}

void VillagerLifeSimMod::DeleteAllModNpcsAndFullReset(DQB2Mem::MemoryBridge& mem) {
    // 1) Despawn & retire all mod-born / Gen-2+ generic NPCs safely (never touches Story NPCs < 1024!)
    std::vector<uint32_t> toDelete;
    for (const auto& kv : m_villagers) {
        const auto& v = kv.second;
        if (!v.isStory && v.slot >= DQB2Mem::kGenericSlotStart &&
            (v.generation >= 2 || v.stage == LifeStage::Child || v.stage == LifeStage::Deceased ||
             v.parentASlot >= 0 || v.parentBSlot >= 0)) {
            toDelete.push_back(v.slot);
        }
    }
    for (uint32_t sl : toDelete) {
        auto it = m_villagers.find(sl);
        if (it == m_villagers.end()) continue;
        float vx = it->second.corpseX, vy = it->second.corpseY, vz = it->second.corpseZ;
        if (!mem.GetLiveActorPosition(it->second.charType, sl, vx, vy, vz)) {
            DQB2Mem::NpcSnapshot snap;
            if (mem.ReadNpc(sl, snap)) { vx = snap.x; vy = snap.y; vz = snap.z; }
        }
        mem.RetireCorpseSlot(sl, it->second.charType, vx, vy, vz);
        mem.RetireNpcSlot(sl);
    }

    // 2) Wipe Life Sim state cleanly and re-sync live villagers from the current save!
    m_villagers.clear();
    m_memorial.clear();
    m_buriedGraves.clear();
    m_chronicle.clear();
    m_pairAffinity.clear();
    m_pairDailyRelGain.clear();
    m_pairDailyAffGain.clear();
    m_pairDailyGainDay = 0;
    m_proximityTimers.clear();
    m_proximityCooldowns.clear();
    m_activeProximityPairs.clear();
    m_builderSpouseSlot = -1;
    m_builderLastChildDay = -999;
    m_currentDay = 1;
    m_selectedSlot = -1;
    m_matchmakerA = -1;
    m_matchmakerB = -1;
    m_familyTreeFocusSlot = -1;
    m_familyTreeFocusName.clear();
    m_storyPersonalitiesSeeded = false;
    DismissPopups();

    SyncFromGameMemory(mem);
    RecordChronicle("Performed full Life Sim reset: removed " + std::to_string(toDelete.size()) +
                    " mod-born NPC(s) and reset all relationships & timelines to Day 1!", false);
    SaveStateFile();
}

bool VillagerLifeSimMod::GetActiveInteractionNpc(uint32_t& outSlot, uint16_t& outCharType) const {
    uint32_t targetSlot = 0;
    if (m_giftModalOpen && m_giftTargetSlot != 0)              targetSlot = m_giftTargetSlot;
    else if (m_bestowModalOpen && m_bestowTargetSlot != 0)     targetSlot = m_bestowTargetSlot;
    else if (m_familyPrompt.active && m_familyPrompt.targetSlot != 0) targetSlot = m_familyPrompt.targetSlot;
    else if (m_dialogueBox.active && m_dialogueBox.speakerSlot != 0)  targetSlot = m_dialogueBox.speakerSlot;
    if (targetSlot == 0) return false;
    auto it = m_villagers.find(targetSlot);
    if (it == m_villagers.end() || !it->second.isAlive ||
        it->second.stage == LifeStage::Deceased || it->second.stage == LifeStage::Passed) {
        return false;
    }
    outSlot     = it->second.slot;
    outCharType = it->second.charType;
    return (outSlot != 0 && outCharType != 0);
}

LifeSimRelations::NpcDialogueProfile VillagerLifeSimMod::BuildRelationProfile(
    const VillagerRecord& v, const DQB2Mem::MemoryBridge& mem) const {
    const auto& gs = mem.GetSnapshot();
    LifeSimRelations::NpcDialogueProfile p;
    p.charType        = v.charType;
    p.isStory         = (v.isStory && !v.isStoryReplaced);
    p.stage           = static_cast<int>(v.stage);
    p.generation      = v.generation;
    p.personality     = v.personality;
    p.profGroup       = LifeSimDialogue::ClassifyParentProfession(v.job, v.charType, v.name);
    p.socialClass     = GetEffectiveSocialClass(v);
    p.nobleTitle      = GetEffectiveNobleTitle(v);
    p.callingTitle    = GetEffectiveCallingTitle(v);
    p.estateName      = v.estateName;
    p.isMonster       = (DetectMonsterKind(v.charType, v.job, v.name) != MonsterKind::None);
    p.monsterHeritage = v.monsterHeritage;
    if (p.monsterHeritage.empty()) {
        const uint16_t pAType = ResolveParentCharType(v.parentASlot, v.parentAName, v.parentACharType);
        const uint16_t pBType = ResolveParentCharType(v.parentBSlot, v.parentBName, v.parentBCharType);
        const MonsterKind mkA = DetectMonsterKind(pAType, v.parentAJob, v.parentAName);
        const MonsterKind mkB = DetectMonsterKind(pBType, v.parentBJob, v.parentBName);
        if (mkA == MonsterKind::Magus || mkB == MonsterKind::Magus)      p.monsterHeritage = "Half-Magus";
        else if (mkA == MonsterKind::Worm || mkB == MonsterKind::Worm)   p.monsterHeritage = "Earthworm-Blessed";
        else if (mkA != MonsterKind::None || mkB != MonsterKind::None)   p.monsterHeritage = "Monster-Kin";
    }
    p.isHybrid        = !p.isMonster && !p.monsterHeritage.empty();
    p.isBuildersChild = (v.parentASlot == 0 || v.parentBSlot == 0);
    p.isSpouse        = v.isMarriedToBuilder;
    p.builderSex      = GetEffectiveBuilderSex(mem);
    p.builderName     = gs.builderName.empty() ? "Builder" : gs.builderName;
    return p;
}

void VillagerLifeSimMod::StartInteractiveChatChoice(VillagerRecord& v, DQB2Mem::MemoryBridge& mem, bool isNpcProposal) {
    const auto& gs = mem.GetSnapshot();
    const uint8_t builderSex = GetEffectiveBuilderSex(mem);
    const bool romEligible   = IsEligibleBuilderRomance(v, builderSex, gs.currentIsland, true);
    const auto relProf       = BuildRelationProfile(v, mem);
    const float heartsNow    = (std::max)(0.0f, static_cast<float>(v.playerAffinity) / 10.0f);

    m_dialogueBox.active           = true;
    m_dialogueBox.speakerSlot      = v.slot;
    m_dialogueBox.speakerStage     = static_cast<int>(v.stage);
    m_dialogueBox.speakerName      = LifeSimDialogue::FormatFullTitledName(v.name, GetEffectiveNobleTitle(v), "");
    m_dialogueBox.personalityBadge = LifeSimDialogue::GetPersonalityName(v.personality);
    m_dialogueBox.hasChoice        = true;
    m_dialogueBox.isNpcProposal    = isNpcProposal;
    m_dialogueBox.elapsedSec       = 0.0f;
    m_dialogueBox.remainingSec     = 60.0f;
    m_dialogueBox.accentLine2.clear();
    m_dialogueBox.accent2Green     = false;

    if (isNpcProposal) {
        m_dialogueBox.stageBadge   = "Marriage Proposal!  |  " + std::string(LifeSimDialogue::GetPersonalityName(v.personality));
        m_dialogueBox.text         = LifeSimRelations::PickNpcProposalPromptLine(relProf, m_rng);
        m_dialogueBox.choiceALabel = "Yes, I'll marry you!";
        m_dialogueBox.choiceBLabel = "Let's wait a bit";
        m_dialogueBox.accentLine1  = (v.stage == LifeStage::Adult)
            ? ("If you marry " + v.name + ", you will welcome a child together after " + std::to_string(m_marriageChildDays) + " in-game days!")
            : ("Share your life together with " + v.name + "!");
        m_dialogueBox.accent1Pink  = true;
        return;
    }

    const auto* sc = LifeSimRelations::PickInteractiveChoiceScenario(v.playerAffinity, romEligible, v.lastChoiceScenarioId, m_rng);
    if (!sc) {
        TriggerVillagerDialogue(v, mem, DialogueEvent::Ambient, 45.0f);
        return;
    }
    v.lastChoiceScenarioId       = sc->id;
    m_dialogueBox.choiceScenarioId = sc->id;
    char badgeBuf[112];
    snprintf(badgeBuf, sizeof(badgeBuf), "%s  |  %.1f/10 Hearts",
             LifeSimDialogue::GetPersonalityName(v.personality), heartsNow);
    m_dialogueBox.stageBadge   = badgeBuf;
    m_dialogueBox.text         = sc->promptText;
    m_dialogueBox.choiceALabel = sc->choiceALabel;
    m_dialogueBox.choiceBLabel = sc->choiceBLabel;
    m_dialogueBox.accentLine1  = "Your answer affects Hearts based on their personality, calling, heritage & class!";
    m_dialogueBox.accent1Pink  = sc->romanceOnly;
}

void VillagerLifeSimMod::ResolveInteractiveChatChoice(bool choseA, DQB2Mem::MemoryBridge& mem) {
    if (!m_dialogueBox.active || !m_dialogueBox.hasChoice) return;
    auto it = m_villagers.find(m_dialogueBox.speakerSlot);
    if (it == m_villagers.end()) {
        m_dialogueBox.active = false;
        return;
    }
    VillagerRecord& v = it->second;
    const auto& gs    = mem.GetSnapshot();
    const std::string bName = gs.builderName.empty() ? "Builder" : gs.builderName;

    if (m_dialogueBox.isNpcProposal) {
        if (choseA) {
            MarryNpcToBuilder(mem, v, true);
        } else {
            AdjustPlayerAffinity(v, -2);
            AddNpcMemory(v, bName, 0, "Proposed to " + bName + ", who asked to wait a little longer.");
            m_dialogueBox.hasChoice    = false;
            m_dialogueBox.isNpcProposal = false;
            m_dialogueBox.text         = "I understand, " + bName + " -- no rush at all! My heart isn't going anywhere whenever you're ready.";
            m_dialogueBox.accentLine1  = "You can propose anytime via [G] or in their [H] Profile!";
            m_dialogueBox.accent1Pink  = false;
            m_dialogueBox.elapsedSec   = 0.0f;
            m_dialogueBox.remainingSec = 45.0f;
            SaveStateFile();
        }
        return;
    }

    const auto relProf = BuildRelationProfile(v, mem);
    auto eval = LifeSimRelations::EvaluateInteractiveChoice(
        m_dialogueBox.choiceScenarioId, choseA, relProf);

    AdjustPlayerAffinity(v, eval.affinityDelta);
    AddNpcMemory(v, bName, eval.sentiment, eval.memoryText);

    const float heartsNow = (std::max)(0.0f, static_cast<float>(v.playerAffinity) / 10.0f);
    char badgeBuf[112];
    snprintf(badgeBuf, sizeof(badgeBuf), "%s  |  %.1f/10 Hearts",
             LifeSimDialogue::GetPersonalityName(v.personality), heartsNow);
    m_dialogueBox.stageBadge    = badgeBuf;
    m_dialogueBox.hasChoice     = false;
    m_dialogueBox.isNpcProposal = false;
    m_dialogueBox.text          = eval.replyText;

    char deltaBuf[140];
    if (eval.affinityDelta >= 8) {
        snprintf(deltaBuf, sizeof(deltaBuf), "Loved your answer! (+%.1f Hearts)", static_cast<float>(eval.affinityDelta) / 10.0f);
    } else if (eval.affinityDelta > 0) {
        snprintf(deltaBuf, sizeof(deltaBuf), "Liked your answer! (+%.1f Hearts)", static_cast<float>(eval.affinityDelta) / 10.0f);
    } else {
        snprintf(deltaBuf, sizeof(deltaBuf), "Didn't love that answer... (%.1f Hearts)", static_cast<float>(eval.affinityDelta) / 10.0f);
    }
    m_dialogueBox.accentLine1  = deltaBuf;
    m_dialogueBox.accentLine2.clear();
    m_dialogueBox.accent1Pink  = (eval.affinityDelta > 0);
    m_dialogueBox.accent2Green = false;
    m_dialogueBox.elapsedSec   = 0.0f;
    m_dialogueBox.remainingSec = 45.0f;

    SaveStateFile();
}

void VillagerLifeSimMod::TriggerVillagerDialogue(
    VillagerRecord& v, DQB2Mem::MemoryBridge& mem, DialogueEvent ev, float durationSec) {
    const auto& gs = mem.GetSnapshot();
    const uint8_t effBuilderSex = GetEffectiveBuilderSex(mem);
    const uint8_t pASex = ResolveParentSex(v.parentASlot, v.parentAName, v.parentASex, effBuilderSex);
    const uint8_t pBSex = ResolveParentSex(v.parentBSlot, v.parentBName, v.parentBSex, effBuilderSex);
    const uint16_t pAType = ResolveParentCharType(v.parentASlot, v.parentAName, v.parentACharType);
    const uint16_t pBType = ResolveParentCharType(v.parentBSlot, v.parentBName, v.parentBCharType);
    const MonsterKind mkA = DetectMonsterKind(pAType, v.parentAJob, v.parentAName);
    const MonsterKind mkB = DetectMonsterKind(pBType, v.parentBJob, v.parentBName);

    // Backwards-compatible dominant parent inference for children born in saves before v2.4.0!
    int domPar = v.dominantParent;
    if (domPar == 0 && !v.parentAName.empty() && !v.parentBName.empty()) {
        auto gA = LifeSimDialogue::ClassifyParentProfession(v.parentAJob, pAType, v.parentAName);
        auto gB = LifeSimDialogue::ClassifyParentProfession(v.parentBJob, pBType, v.parentBName);
        if (gA != gB) {
            auto ownAdultG = LifeSimDialogue::ClassifyJob(v.adultJob);
            if (ownAdultG == gA) domPar = 1;
            else if (ownAdultG == gB) domPar = 2;
        }
    }

    // Find a living sibling if one exists + settlement milestone metrics
    std::string sibName;
    int townPop = 0;
    bool hasNobleHouses = false;
    int maxGen = 1;
    for (const auto& kv : m_villagers) {
        const auto& other = kv.second;
        if (!other.isAlive) continue;
        if (other.island == v.island) townPop++;
        if (other.generation > maxGen) maxGen = other.generation;
        if (GetEffectiveSocialClass(other) >= LifeSimDialogue::SocialClass::Nobility && other.titleGrantedByBuilder) {
            hasNobleHouses = true;
        }
        if (sibName.empty() && other.slot != v.slot && (v.parentASlot >= 0 || v.parentBSlot >= 0)) {
            bool sharesParent = (v.parentASlot >= 0 && (other.parentASlot == v.parentASlot || other.parentBSlot == v.parentASlot)) ||
                                (v.parentBSlot >= 0 && (other.parentASlot == v.parentBSlot || other.parentBSlot == v.parentBSlot));
            if (sharesParent) sibName = other.name;
        }
    }

    LifeSimDialogue::DialogueContext ctx;
    ctx.speakerName      = v.name;
    ctx.speakerSex       = v.sex;
    ctx.speakerCharType  = v.charType;
    ctx.speakerIsStory   = v.isStory;
    ctx.lifeStage        = static_cast<int>(v.stage);
    ctx.personality      = v.personality;
    ctx.ownJobId         = v.job;
    ctx.ownJobName       = DQB2Mem::MemoryBridge::GetJobName(v.job);
    ctx.socialClass      = GetEffectiveSocialClass(v);
    ctx.nobleTitle       = GetEffectiveNobleTitle(v);
    ctx.callingTitle     = GetEffectiveCallingTitle(v);
    ctx.estateName       = v.estateName;
    ctx.classHeritage    = v.classHeritage;
    ctx.storyAct         = m_currentStoryAct;
    ctx.townPopulation   = townPop;
    ctx.hasNobleHouses   = hasNobleHouses;
    ctx.maxGeneration    = maxGen;
    // Resolve parent social classes for mixed-class dialogue (e.g. Duke + Baker!)
    auto lookupClass = [&](int pSlot, const std::string& pName, uint8_t pJob, uint16_t pCt) -> LifeSimDialogue::SocialClass {
        if (pSlot == 0) return LifeSimDialogue::SocialClass::Gentry;
        if (pSlot > 0) {
            auto pit = m_villagers.find(static_cast<uint32_t>(pSlot));
            if (pit != m_villagers.end()) return GetEffectiveSocialClass(pit->second);
        }
        return LifeSimDialogue::InferDefaultSocialClass(pJob, pCt, pName);
    };
    ctx.parentAClass     = lookupClass(v.parentASlot, v.parentAName, v.parentAJob, pAType);
    ctx.parentBClass     = lookupClass(v.parentBSlot, v.parentBName, v.parentBJob, pBType);
    ctx.parentASlot      = v.parentASlot;
    ctx.parentBSlot      = v.parentBSlot;
    ctx.parentAName      = v.parentAName;
    ctx.parentBName      = v.parentBName;
    ctx.parentASex       = pASex;
    ctx.parentBSex       = pBSex;
    ctx.parentAJob       = v.parentAJob;
    ctx.parentBJob       = v.parentBJob;
    ctx.parentACharType  = pAType;
    ctx.parentBCharType  = pBType;
    ctx.parentAIsMonster = (mkA != MonsterKind::None);
    ctx.parentBIsMonster = (mkB != MonsterKind::None);
    ctx.dominantParent   = domPar;
    ctx.monsterHeritage  = v.monsterHeritage;
    if (ctx.monsterHeritage.empty()) {
        if (mkA == MonsterKind::Magus || mkB == MonsterKind::Magus) ctx.monsterHeritage = "Half-Magus";
        else if (mkA == MonsterKind::Worm || mkB == MonsterKind::Worm) ctx.monsterHeritage = "Earthworm-Blessed";
        else if (ctx.parentAIsMonster || ctx.parentBIsMonster) ctx.monsterHeritage = "Monster-Touched";
    }
    EnsureDailyMood(v, false);
    const bool isBuilderParentOrKin =
        (m_builderProfile.parentASlot == static_cast<int>(v.slot) || m_builderProfile.parentBSlot == static_cast<int>(v.slot) ||
         v.parentASlot == 0 || v.parentBSlot == 0 || v.isMarriedToBuilder);
    if (!isBuilderParentOrKin && !m_builderProfile.nobleTitle.empty() && ((v.slot + static_cast<uint32_t>(m_currentDay)) % 3 == 0)) {
        ctx.builderName = m_builderProfile.nobleTitle + " " + gs.builderName;
    } else {
        ctx.builderName = gs.builderName;
    }
    ctx.builderSex         = effBuilderSex;
    ctx.islandName         = DQB2Mem::MemoryBridge::GetIslandName(v.island);
    ctx.islandId           = v.island;
    ctx.islandPlace        = v.place;
    ctx.siblingName        = sibName;
    ctx.dailyMood          = v.dailyMood;
    ctx.moodReason         = v.moodReason;
    ctx.timeOfDay          = gs.timeOfDay;
    ctx.playerAffinity     = v.playerAffinity;
    ctx.isMarriedToBuilder = v.isMarriedToBuilder;
    ctx.romanceEligible    = IsEligibleBuilderRomance(v, effBuilderSex, v.island, false);
    ctx.childrenCount      = static_cast<int>(v.childrenNames.size());
    if (!v.childrenNames.empty()) {
        std::uniform_int_distribution<size_t> cd(0, v.childrenNames.size() - 1);
        ctx.childName = v.childrenNames[cd(m_rng)];
    }
    if (v.partnerSlot >= 0) {
        auto pit = m_villagers.find(static_cast<uint32_t>(v.partnerSlot));
        if (pit != m_villagers.end() && pit->second.isAlive) {
            ctx.partnerName = pit->second.name;
        }
    }
    int bestRelScore = 19;
    int worstRelScore = -14;
    for (const auto& r : v.npcRelations) {
        if (r.otherName.empty() || r.otherName == ctx.partnerName) continue;
        if (r.score > bestRelScore)  { bestRelScore  = r.score; ctx.bestFriendName = r.otherName; }
        if (r.score < worstRelScore) { worstRelScore = r.score; ctx.rivalName      = r.otherName; }
    }
    for (auto mit = m_memorial.rbegin(); mit != m_memorial.rend(); ++mit) {
        if (mit->island == v.island && mit->passedDay > 0 &&
            (m_currentDay - mit->passedDay) >= 0 && (m_currentDay - mit->passedDay) <= 3) {
            ctx.recentPassedName = mit->name;
            break;
        }
    }
    ctx.isStoryNewcomer    = v.isStoryNewcomer;
    ctx.newcomerOrigin   = v.newcomerOrigin;
    ctx.isStoryHeir      = (v.isStoryReplaced && !v.isStoryNewcomer);
    ctx.storyRoleLegacy  = v.storyRoleLegacy;

    std::string line;
    std::string extraAccent1;
    bool extraAccent1Green = false;
    switch (ev) {
        case DialogueEvent::Birth:         line = LifeSimDialogue::PickBirthGreeting(ctx, m_rng); break;
        case DialogueEvent::GrewUp:        line = LifeSimDialogue::PickGrewUpLine(ctx, m_rng); break;
        case DialogueEvent::BecameElder:   line = LifeSimDialogue::PickBecameElderLine(ctx, m_rng); break;
        case DialogueEvent::TitleBestowed: line = LifeSimDialogue::PickTitleBestowedLine(ctx, m_rng); break;
        case DialogueEvent::Ambient:
        default: {
            std::uniform_int_distribution<int> pct(1, 100);
            const auto relProf = BuildRelationProfile(v, mem);
            // If married to the Builder, ~35% chance to speak an affectionate Spouse greeting with baby countdown!
            if (v.isMarriedToBuilder && pct(m_rng) <= 35) {
                bool capHit = (CountTotalBuilderChildren() >= m_maxBuilderChildren ||
                               CountNpcTotalChildren(v) >= GetNpcEffectiveMaxChildren(v));
                line = LifeSimRelations::PickSpouseSweetLine(
                    relProf, GetDaysUntilMarriedChild(v), capHit, m_rng);
            } else {
                line = LifeSimDialogue::PickDialogueLine(ctx, m_rng, v.recentDialogueHashes);
            }

            // Occasionally (~26% chance on chats) reveal a hidden Loved or Disliked gift hint!
            if ((v.stage == LifeStage::Child || v.stage == LifeStage::Adult || v.stage == LifeStage::Elder) && pct(m_rng) <= 26) {
                EnsureGiftProfile(v);
                std::vector<std::pair<uint16_t, bool>> hidden;
                for (uint16_t id : v.lovedGifts) {
                    if (std::find(v.discoveredGifts.begin(), v.discoveredGifts.end(), id) == v.discoveredGifts.end()) {
                        hidden.push_back({ id, true });
                    }
                }
                for (uint16_t id : v.dislikedGifts) {
                    if (std::find(v.discoveredGifts.begin(), v.discoveredGifts.end(), id) == v.discoveredGifts.end()) {
                        hidden.push_back({ id, false });
                    }
                }
                if (!hidden.empty()) {
                    std::uniform_int_distribution<size_t> hd(0, hidden.size() - 1);
                    const auto pick = hidden[hd(m_rng)];
                    RevealGiftPreference(v, pick.first);
                    std::string itemNm = LifeSimRelations::GetGiftItemName(pick.first);
                    line += " " + LifeSimRelations::PickGiftHintText(itemNm, pick.second, relProf, m_rng);
                    extraAccent1 = std::string("Discovered Gift Taste: ") + itemNm +
                                   (pick.second ? " (Loved!) - Saved to Profile" : " (Disliked) - Saved to Profile");
                    extraAccent1Green = true;
                }
            }
            break;
        }
    }

    m_dialogueBox.active           = true;
    m_dialogueBox.speakerSlot      = v.slot;
    m_dialogueBox.speakerStage     = static_cast<int>(v.stage);
    m_dialogueBox.speakerName      = LifeSimDialogue::FormatFullTitledName(v.name, ctx.nobleTitle, "");
    m_dialogueBox.personalityBadge = LifeSimDialogue::GetPersonalityName(v.personality);
    m_dialogueBox.text             = line;
    m_dialogueBox.hasChoice        = false;
    m_dialogueBox.isNpcProposal    = false;
    m_dialogueBox.accentLine1      = extraAccent1;
    m_dialogueBox.accentLine2.clear();
    m_dialogueBox.accent1Pink      = false;
    m_dialogueBox.accent2Green     = extraAccent1Green;
    m_dialogueBox.elapsedSec       = 0.0f;
    m_dialogueBox.remainingSec     = durationSec;

    char stageBuf[160];
    const char* clsBadge  = LifeSimDialogue::GetSocialClassShortBadge(ctx.socialClass);
    const char* moodBadge = LifeSimDialogue::GetDailyMoodName(v.dailyMood);
    if (v.isMarriedToBuilder) {
        snprintf(stageBuf, sizeof(stageBuf), "Spouse  |  %s  |  %s", ctx.callingTitle.c_str(), moodBadge);
    } else if (v.stage == LifeStage::Child) {
        if (!ctx.monsterHeritage.empty()) {
            snprintf(stageBuf, sizeof(stageBuf), "%s %s Child  |  %s", clsBadge, ctx.monsterHeritage.c_str(), moodBadge);
        } else {
            snprintf(stageBuf, sizeof(stageBuf), "%s | Child (%s) | %s", clsBadge, v.sex == 1 ? "Boy" : "Girl", moodBadge);
        }
    } else if (v.stage == LifeStage::Adult) {
        snprintf(stageBuf, sizeof(stageBuf), "%s | %s | %s | %.1f/10 Hearts",
                 clsBadge, ctx.callingTitle.c_str(), moodBadge, (std::max)(0.0f, static_cast<float>(v.playerAffinity) / 10.0f));
    } else {
        snprintf(stageBuf, sizeof(stageBuf), "%s | Elder %s | %s | %.1f/10 Hearts",
                 clsBadge, ctx.callingTitle.c_str(), moodBadge, (std::max)(0.0f, static_cast<float>(v.playerAffinity) / 10.0f));
    }
    m_dialogueBox.stageBadge = stageBuf;

    if (!v.parentAName.empty() && !v.parentBName.empty()) {
        const char* pAJ = LifeSimDialogue::GetProfessionGroupLabel(LifeSimDialogue::ClassifyParentProfession(v.parentAJob, pAType, v.parentAName));
        const char* pBJ = LifeSimDialogue::GetProfessionGroupLabel(LifeSimDialogue::ClassifyParentProfession(v.parentBJob, pBType, v.parentBName));
        char famBuf[192];
        snprintf(famBuf, sizeof(famBuf), "Parents: %s (%s) & %s (%s)",
                 v.parentAName.c_str(), pAJ, v.parentBName.c_str(), pBJ);
        m_dialogueBox.familySubtitle = famBuf;
    } else {
        m_dialogueBox.familySubtitle.clear();
    }
}

uint8_t VillagerLifeSimMod::GetEffectiveBuilderSex(const DQB2Mem::MemoryBridge& mem) const {
    if (m_builderSexOverride == 1) return 1;
    if (m_builderSexOverride == 2) return 2;
    return (mem.GetSnapshot().builderSex == 2) ? 2 : 1;
}

bool VillagerLifeSimMod::IsEligibleBuilderPartner(const VillagerRecord& v, uint8_t builderSex, uint8_t curIsland) const {
    if (!v.isAlive || v.island != curIsland) return false;
    if (v.stage != LifeStage::Adult) return false; // Strictly Adult ONLY (Children, Elders, and Deceased can NEVER have children!)
    if (v.sex != 1 && v.sex != 2) return false;
    if (v.sex == builderSex) return false; // Must be opposite sex (Female Builder <-> Male NPC, or Male Builder <-> Female NPC)
    if (v.parentASlot == 0 || v.parentBSlot == 0) return false; // Never prompt with Builder's own child
    return true;
}

int VillagerLifeSimMod::GetBuilderChildCooldownDaysLeft() const {
    if (m_builderLastChildDay <= -900) return 0;
    int elapsed = m_currentDay - m_builderLastChildDay;
    if (elapsed < 0) return 0;
    return (elapsed < m_birthCooldownDays) ? (m_birthCooldownDays - elapsed) : 0;
}

int VillagerLifeSimMod::GetNpcChildCooldownDaysLeft(const VillagerRecord& v) const {
    if (v.lastChildDay <= -900) return 0;
    int elapsed = m_currentDay - v.lastChildDay;
    if (elapsed < 0) return 0;
    return (elapsed < m_birthCooldownDays) ? (m_birthCooldownDays - elapsed) : 0;
}

void VillagerLifeSimMod::UpdateDialogueSystem(float dt, DQB2Mem::MemoryBridge& mem) {
    // Tick down brief per-NPC Builder family prompt cooldowns
    for (auto it = m_builderPromptCooldowns.begin(); it != m_builderPromptCooldowns.end(); ) {
        it->second -= dt;
        if (it->second <= 0.0f) it = m_builderPromptCooldowns.erase(it);
        else ++it;
    }

    // Talk-ONLY dialogue: never opens automatically on its own - ONLY when the player talks to a villager!
    // (Dismissed cleanly via unified [X] key in overlay.cpp so [Esc] never fights DQB2's pause menu!)
    if (m_dialogueBox.active) {
        m_dialogueBox.elapsedSec += dt;
        m_dialogueBox.remainingSec -= dt;
        if (!m_enableDialogueBox || m_dialogueBox.remainingSec <= 0.0f) {
            m_dialogueBox.active = false;
        }
    }

    if (m_familyPrompt.active) {
        m_familyPrompt.elapsedSec += dt;
        m_familyPrompt.remainingSec -= dt;
        if (!m_enableBuilderFamily || m_familyPrompt.remainingSec <= 0.0f) {
            m_familyPrompt.active = false;
        }
    }

    const auto& gs = mem.GetSnapshot();
    const uint8_t curIsland = gs.currentIsland;
    const uint8_t builderSex = GetEffectiveBuilderSex(mem);

    // Find the single closest & best-aligned resident within tight interaction range (never grabs across crowds!)
    const float interactRange = ModManager::Instance().GetNpcInteractRange();
    const float walkAwayRange = (std::max)(4.2f, interactRange + 2.0f);
    const float graveRange    = (std::min)(2.4f, interactRange + 0.2f);

    uint32_t closestFamilySlot  = 0;
    float    closestFamilyDist  = 9999.0f;
    float    closestFamilyScore = 9999.0f;
    float    activeSpeakerDist  = 9999.0f;

    uint32_t closestPartnerSlot = 0;
    float    closestPartnerDist = 9999.0f;
    float    activePromptTargetDist = 9999.0f;

    for (const auto& kv : m_villagers) {
        const auto& v = kv.second;
        if (!v.isAlive || v.island != curIsland) continue;

        float vx = 0.0f, vy = 0.0f, vz = 0.0f;
        if (!mem.GetLiveActorPosition(v.charType, v.slot, vx, vy, vz)) {
            DQB2Mem::NpcSnapshot snap;
            if (!mem.ReadNpc(v.slot, snap)) continue;
            vx = snap.x; vy = snap.y; vz = snap.z;
        }
        if (!std::isfinite(vx) || !std::isfinite(vy) || !std::isfinite(vz)) continue;

        float dist = 9999.0f;
        float score = ModManager::Instance().ScoreNpcTarget(gs.playerX, gs.playerY, gs.playerZ, vx, vy, vz, dist);

        // Allow [T]/[U]/[K] (and [G] if romance-eligible) ONLY for the single NPC right in front of you!
        if (v.stage != LifeStage::Deceased && v.stage != LifeStage::Passed) {
            if (score < closestFamilyScore) {
                closestFamilyScore = score;
                closestFamilyDist  = dist;
                closestFamilySlot  = v.slot;
            }
            if (m_dialogueBox.active && v.slot == m_dialogueBox.speakerSlot) {
                activeSpeakerDist = dist;
            }
        }
        if (m_familyPrompt.active && v.slot == m_familyPrompt.targetSlot) {
            activePromptTargetDist = dist;
        }
    }

    // Lock [G] Romance/Proposal strictly to the focused NPC you walked up to (never reaches past them to someone else!)
    if (m_enableBuilderFamily && closestFamilySlot != 0 && closestFamilyScore < 9000.0f) {
        auto fit = m_villagers.find(closestFamilySlot);
        if (fit != m_villagers.end() && IsEligibleBuilderRomance(fit->second, builderSex, curIsland, true)) {
            closestPartnerSlot = closestFamilySlot;
            closestPartnerDist = closestFamilyDist;
        }
    }

    // Close dialogue or family prompt immediately if the player walks away
    if (m_dialogueBox.active && activeSpeakerDist > walkAwayRange) {
        m_dialogueBox.active = false;
    }
    if (m_familyPrompt.active && activePromptTargetDist > walkAwayRange) {
        m_familyPrompt.active = false;
    }

    const bool hasFocusedNpc = (closestFamilySlot != 0 && closestFamilyScore < 9000.0f);
    m_dialogueBox.playerVeryClose = hasFocusedNpc;

    // Also find closest buried grave on this island for [T] Read Epitaph & Pay Respects
    int closestGraveIdx = -1;
    float closestGraveDist = 9999.0f;
    for (size_t i = 0; i < m_buriedGraves.size(); ++i) {
        const auto& g = m_buriedGraves[i];
        if (g.island != curIsland) continue;
        float dx = g.x - gs.playerX;
        float dy = g.y - gs.playerY;
        float dz = g.z - gs.playerZ;
        if (std::fabs(dy) > 1.85f) continue;
        float d  = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (d < closestGraveDist) {
            closestGraveDist = d;
            closestGraveIdx  = static_cast<int>(i);
        }
    }

    // Update nearby context info for the subtle 1-line key hint pill
    if (m_enableDialogueBox && hasFocusedNpc) {
        auto it = m_villagers.find(closestFamilySlot);
        if (it != m_villagers.end()) {
            m_nearbyInfo.chatSlot  = closestFamilySlot;
            m_nearbyInfo.chatName  = it->second.name;
            m_nearbyInfo.giftSlot  = closestFamilySlot;
            m_nearbyInfo.giftName  = it->second.name;
            m_nearbyInfo.titleSlot = closestFamilySlot;
            m_nearbyInfo.titleName = it->second.name;
        }
    } else if (closestGraveIdx >= 0 && closestGraveDist <= graveRange) {
        m_nearbyInfo.graveIndex     = closestGraveIdx;
        m_nearbyInfo.graveName      = m_buriedGraves[closestGraveIdx].name;
        m_nearbyInfo.graveSiteLabel = m_buriedGraves[closestGraveIdx].siteLabel;
    }
    if (m_enableBuilderFamily && closestPartnerSlot != 0 && hasFocusedNpc) {
        auto pit = m_villagers.find(closestPartnerSlot);
        if (pit != m_villagers.end()) {
            m_nearbyInfo.familySlot = closestPartnerSlot;
            m_nearbyInfo.familyName = pit->second.name;
            if (pit->second.isMarriedToBuilder) {
                m_nearbyInfo.familyActionLabel = "Spouse";
            } else if (m_builderSpouseSlot < 0 && pit->second.playerAffinity >= m_marriageHeartThreshold) {
                m_nearbyInfo.familyActionLabel = "Propose!";
            } else {
                m_nearbyInfo.familyActionLabel = "Romance";
            }
        }
    }

    // Check if the Builder is carrying a deceased Elder OR standing right beside an unburied Elder near a placed
    // Gravestone / Memorial / Coffin so [B] lets you lay them to rest cleanly anywhere in your cemetery!
    uint32_t carriedCorpseSlot = mem.GetCarriedCorpseSlot();
    uint32_t buryTargetSlot = 0;
    if (carriedCorpseSlot != 0) {
        auto cit = m_villagers.find(carriedCorpseSlot);
        if (cit != m_villagers.end() && cit->second.stage == LifeStage::Deceased && cit->second.island == curIsland) {
            buryTargetSlot = carriedCorpseSlot;
        }
    }
    if (buryTargetSlot == 0) {
        float bestCorpseDist = 2.65f;
        for (const auto& kv : m_villagers) {
            const auto& v = kv.second;
            if (v.stage != LifeStage::Deceased || v.island != curIsland) continue;
            float cx = v.corpseX, cy = v.corpseY, cz = v.corpseZ;
            mem.GetLiveActorPosition(v.charType, v.slot, cx, cy, cz);
            float dx = cx - gs.playerX, dy = cy - gs.playerY, dz = cz - gs.playerZ;
            if (std::fabs(dy) > 1.85f) continue;
            float d = std::sqrt(dx * dx + dz * dz);
            if (d < bestCorpseDist) {
                bestCorpseDist = d;
                buryTargetSlot = v.slot;
            }
        }
    }

    int   bestBurySiteIdx = -1;
    float bestBurySiteScore = 9999.0f;
    std::string occupiedSiteOwner;
    float bestOccupiedDist = 2.6f;
    std::vector<DQB2Mem::PlacedBurialSite> cachedSites;
    if (buryTargetSlot != 0) {
        cachedSites = mem.FindPlacedBurialSites();
        for (size_t si = 0; si < cachedSites.size(); ++si) {
            const auto& s = cachedSites[si];
            float dx = s.x - gs.playerX, dy = s.y - gs.playerY, dz = s.z - gs.playerZ;
            if (std::fabs(dy) > 2.2f) continue;
            float d = std::sqrt(dx * dx + dz * dz);
            if (d > 3.6f) continue;

            // Check whether another buried Elder already rests at this Coffin/Gravestone
            std::string occName;
            for (const auto& g : m_buriedGraves) {
                if (g.island != curIsland) continue;
                float gx = g.x - s.x, gy = g.y - s.y, gz = g.z - s.z;
                if (std::fabs(gy) <= 2.0f && (gx * gx + gz * gz) <= (1.65f * 1.65f)) {
                    occName = g.name;
                    break;
                }
            }
            if (!occName.empty()) {
                if (d < bestOccupiedDist) {
                    bestOccupiedDist  = d;
                    occupiedSiteOwner = occName;
                }
                continue;
            }

            // Slight preference for Gravestones/Memorials when tied, while also allowing Coffins!
            const bool isCoffin = (s.furnId == DQB2Mem::BurialId::FurnCoffin);
            float score = d + (isCoffin ? 0.15f : 0.0f);
            if (score < bestBurySiteScore) {
                bestBurySiteScore = score;
                bestBurySiteIdx   = static_cast<int>(si);
            }
        }

        auto bit = m_villagers.find(buryTargetSlot);
        if (bit != m_villagers.end()) {
            if (bestBurySiteIdx >= 0) {
                m_nearbyInfo.burySlot             = buryTargetSlot;
                m_nearbyInfo.buryName             = bit->second.name;
                m_nearbyInfo.burySiteLabel        = cachedSites[bestBurySiteIdx].label ? cachedSites[bestBurySiteIdx].label : "Gravestone";
                m_nearbyInfo.burySiteOccupiedHint = false;
            } else if (carriedCorpseSlot != 0 && !occupiedSiteOwner.empty()) {
                m_nearbyInfo.burySlot             = buryTargetSlot;
                m_nearbyInfo.buryName             = bit->second.name;
                m_nearbyInfo.burySiteOccupiedHint = true;
                m_nearbyInfo.buryOccupiedByName   = occupiedSiteOwner;
            }
        }
    }

    // Dedicated non-intrusive keys (separate from DQB2's native [E] talk so popups NEVER smoosh over game dialogue!):
    //   [T] (or Gamepad LB) = Talk / Interactive Dialogue Choices & Proposals
    //   [U]                 = Give Gift from real DQB2 Inventory/Bag
    //   [G] (or Gamepad RB) = Propose Marriage (at 8+ Hearts) / Spouse Status
    //   [K]                 = Bestow Noble Title / Change Profession
    //   [B]                 = Bury carried/nearby deceased Elder at Gravestone, Memorial, or Coffin
    //   [Y] / [N]           = Answer Dialogue Choices or Marriage Proposals
    bool chatKey    = ((GetAsyncKeyState('T') & 0x8000) != 0);
    bool giftKey    = ((GetAsyncKeyState('U') & 0x8000) != 0);
    bool famOpenKey = ((GetAsyncKeyState('G') & 0x8000) != 0);
    bool titleKey   = ((GetAsyncKeyState('K') & 0x8000) != 0);
    bool buryKey    = ((GetAsyncKeyState('B') & 0x8000) != 0);
    bool padLBDown  = IsGamepadButtonPressed(0x0100); // XINPUT_GAMEPAD_LEFT_SHOULDER
    bool padRBDown  = IsGamepadButtonPressed(0x0200); // XINPUT_GAMEPAD_RIGHT_SHOULDER
    bool yesKey     = ((GetAsyncKeyState('Y') & 0x8000) != 0);
    bool noKey      = ((GetAsyncKeyState('N') & 0x8000) != 0);
    bool padYDown   = IsGamepadButtonPressed(0x8000); // XINPUT_GAMEPAD_Y

    bool chatPressed    = chatKey    && !m_prevChatKeyDown;
    bool giftPressed    = giftKey    && !m_prevGiftKeyDown;
    bool famOpenPressed = famOpenKey && !m_prevFamilyOpenKeyDown;
    bool titlePressed   = titleKey   && !m_prevTitleOpenKeyDown;
    bool buryPressed    = buryKey    && !m_prevBuryKeyDown;
    bool padLBPressed   = padLBDown  && !m_prevGamepadLBDown;
    bool padRBPressed   = padRBDown  && !m_prevGamepadRBDown;
    bool yesPressed     = yesKey     && !m_prevAcceptFamilyKeyDown;
    bool noPressed      = noKey      && !m_prevDismissFamilyKeyDown;
    bool padYPressed    = padYDown   && !m_prevGamepadYDown;

    m_prevChatKeyDown          = chatKey;
    m_prevGiftKeyDown          = giftKey;
    m_prevFamilyOpenKeyDown    = famOpenKey;
    m_prevTitleOpenKeyDown     = titleKey;
    m_prevBuryKeyDown          = buryKey;
    m_prevGamepadLBDown        = padLBDown;
    m_prevGamepadRBDown        = padRBDown;
    m_prevAcceptFamilyKeyDown  = yesKey;
    m_prevDismissFamilyKeyDown = noKey;
    m_prevGamepadYDown         = padYDown;

    // Pause world hotkeys ([T]/[U]/[G]/[K]/[B]/[Y]/[N]) whenever [H], [J], [F1], [K], or [U] modal is open!
    if (ModManager::Instance().IsInteractiveOverlayOpen()) {
        return;
    }

    // [B] Bury carried or nearby deceased Elder at an unoccupied placed Gravestone, Memorial, or Coffin!
    if (buryPressed && buryTargetSlot != 0 && bestBurySiteIdx >= 0 &&
        bestBurySiteIdx < static_cast<int>(cachedSites.size())) {
        const auto& site = cachedSites[bestBurySiteIdx];
        const std::string lbl = (site.label && site.label[0]) ? site.label : "Gravestone";
        if (FinalizeBuriedMemorial(mem, buryTargetSlot, site.x, site.y, site.z, lbl, true)) {
            DQB2Log::Write("LifeSim: Buried deceased Elder slot=%u via [B] at %s (%.1f,%.1f,%.1f)!",
                           buryTargetSlot, lbl.c_str(), site.x, site.y, site.z);
        }
        return;
    }

    // Stay locked onto the villager we're ALREADY conversing with ONLY while still closest to them!
    // The instant you walk right up to a DIFFERENT villager and press [T]/[U]/[K], immediately switch to the new villager!
    uint32_t activeConvSlot = 0;
    if (m_dialogueBox.active && m_dialogueBox.speakerSlot != 0 && activeSpeakerDist <= walkAwayRange) {
        const bool steppedToAnotherNpc =
            (hasFocusedNpc && closestFamilySlot != m_dialogueBox.speakerSlot &&
             (closestFamilyDist + 0.25f < activeSpeakerDist));
        if (!steppedToAnotherNpc) {
            activeConvSlot = m_dialogueBox.speakerSlot;
        }
    }

    // [K] Bestow Title / Change Profession modal near the focused (or active-chat) NPC!
    if (titlePressed && (activeConvSlot != 0 || hasFocusedNpc)) {
        OpenBestowModal(activeConvSlot != 0 ? activeConvSlot : closestFamilySlot, mem);
        return;
    }

    // [U] Give Gift modal near the focused (or active-chat) NPC!
    if (giftPressed && (activeConvSlot != 0 || hasFocusedNpc)) {
        OpenGiftModal(activeConvSlot != 0 ? activeConvSlot : closestFamilySlot, mem);
        return;
    }

    auto dismissQuestPopups = []() {
        if (auto* qm = QuestInterface(ModManager::Instance().FindModById("villager_quests"))) {
            qm->DismissPopups();
        }
    };

    // Handle active interactive [T] Dialogue Choice OR spontaneous NPC Marriage Proposal ([Y] / [N])!
    if (m_dialogueBox.active && m_dialogueBox.hasChoice) {
        if (yesPressed || padYPressed) {
            ResolveInteractiveChatChoice(true, mem);
            return;
        } else if (noPressed) {
            ResolveInteractiveChatChoice(false, mem);
            return;
        }
    }

    // Handle active Builder Marriage Proposal prompt accept [Y] / dismiss [N]
    if (m_familyPrompt.active) {
        if (noPressed) {
            m_familyPrompt.active = false;
        } else if (yesPressed || padYPressed) {
            uint32_t targetSlot = m_familyPrompt.targetSlot;
            m_familyPrompt.active = false;
            auto it = m_villagers.find(targetSlot);
            if (it != m_villagers.end() && IsEligibleBuilderRomance(it->second, builderSex, curIsland, true)) {
                MarryNpcToBuilder(mem, it->second, false);
                m_builderPromptCooldowns[targetSlot] = 3.0f;
            }
        }
    }

    // 1) Press [T] near the focused (or active-chat) living villager -> Native DQB2 Dialogue Box, Random Choices, or Proposal!
    if ((chatPressed || padLBPressed)) {
        const uint32_t chatTargetSlot = (activeConvSlot != 0) ? activeConvSlot : (hasFocusedNpc ? closestFamilySlot : 0);
        if (m_enableDialogueBox && chatTargetSlot != 0) {
            auto it = m_villagers.find(chatTargetSlot);
            if (it != m_villagers.end()) {
                VillagerRecord& spk = it->second;
                const size_t curShown = static_cast<size_t>(m_dialogueBox.elapsedSec * 72.0f);
                if (m_dialogueBox.active && m_dialogueBox.speakerSlot == spk.slot &&
                    curShown < m_dialogueBox.text.size()) {
                    m_dialogueBox.elapsedSec   = 10.0f;
                    m_dialogueBox.remainingSec = m_dialogueBox.hasChoice ? 60.0f : 45.0f;
                } else if (m_dialogueBox.active && m_dialogueBox.speakerSlot == spk.slot && m_dialogueBox.hasChoice) {
                    // Keep active choice waiting for [Y] or [N] instead of accidentally skipping it!
                    m_dialogueBox.remainingSec = 60.0f;
                } else {
                    m_familyPrompt.active = false;
                    m_graveBox.active     = false;
                    dismissQuestPopups();

                    EnsureGiftProfile(spk);
                    const bool isAdultOrElder = (spk.stage == LifeStage::Adult || spk.stage == LifeStage::Elder);
                    const bool romEligible    = IsEligibleBuilderRomance(spk, builderSex, curIsland, true);
                    std::uniform_int_distribution<int> pct(1, 100);

                    // Priority 1: Spontaneous NPC Marriage Proposal when unmarried at 8+ Hearts!
                    if (romEligible && !spk.isMarriedToBuilder && m_builderSpouseSlot < 0 &&
                        spk.playerAffinity >= m_marriageHeartThreshold && pct(m_rng) <= 30) {
                        StartInteractiveChatChoice(spk, mem, true);
                    }
                    // Priority 2: Random Interactive Dialogue Choice (~45% of chats for Adult/Elder/Monster NPCs)!
                    else if (isAdultOrElder && pct(m_rng) <= 45) {
                        StartInteractiveChatChoice(spk, mem, false);
                    }
                    // Priority 3: Standard rich dialogue (+ gentle daily heart gain & possible hidden gift hint!)
                    else {
                        if (isAdultOrElder) {
                            if (spk.lastPlayerChatDay != m_currentDay) {
                                spk.lastPlayerChatDay = m_currentDay;
                                spk.playerChatsToday  = 0;
                            }
                            if (spk.playerChatsToday == 0) {
                                AdjustPlayerAffinity(spk, spk.isMarriedToBuilder ? 4 : 3);
                            } else if (spk.playerChatsToday < 3) {
                                AdjustPlayerAffinity(spk, 1);
                            }
                            spk.playerChatsToday++;
                        }
                        TriggerVillagerDialogue(spk, mem, DialogueEvent::Ambient, 45.0f);
                        if (isAdultOrElder) SaveStateFile();
                    }
                }
            }
        } else if (closestGraveIdx >= 0 && closestGraveDist <= graveRange) {
            m_dialogueBox.active  = false;
            m_familyPrompt.active = false;
            dismissQuestPopups();
            OpenGraveInspection(closestGraveIdx, mem);
        }
    }

    // 2) Press [G] near an opposite-sex Adult/Elder/Monster NPC -> Propose Marriage (8+ Hearts) or cozy Spouse check!
    uint32_t gTargetSlot = closestPartnerSlot;
    if (gTargetSlot == 0 && activeConvSlot != 0) {
        auto ait = m_villagers.find(activeConvSlot);
        if (ait != m_villagers.end() && IsEligibleBuilderRomance(ait->second, builderSex, curIsland, true)) {
            gTargetSlot = activeConvSlot;
        }
    }
    if (m_enableBuilderFamily && gTargetSlot != 0 && (famOpenPressed || padRBPressed)) {
        auto pit = m_villagers.find(gTargetSlot);
        if (pit != m_villagers.end()) {
            VillagerRecord& tgt = pit->second;
            const auto tgtProf  = BuildRelationProfile(tgt, mem);
            m_dialogueBox.active  = false;
            m_graveBox.active     = false;
            dismissQuestPopups();

            if (tgt.isMarriedToBuilder) {
                const int tgtMaxKids = GetNpcEffectiveMaxChildren(tgt);
                bool capHit = (CountTotalBuilderChildren() >= m_maxBuilderChildren ||
                               CountNpcTotalChildren(tgt) >= tgtMaxKids);
                int daysLeft = GetDaysUntilMarriedChild(tgt);
                m_dialogueBox.active           = true;
                m_dialogueBox.speakerSlot      = tgt.slot;
                m_dialogueBox.speakerStage     = static_cast<int>(tgt.stage);
                m_dialogueBox.speakerName      = LifeSimDialogue::FormatFullTitledName(tgt.name, GetEffectiveNobleTitle(tgt), "");
                m_dialogueBox.stageBadge       = "Your Spouse  |  10/10 Hearts";
                m_dialogueBox.personalityBadge = LifeSimDialogue::GetPersonalityName(tgt.personality);
                m_dialogueBox.text             = LifeSimRelations::PickSpouseSweetLine(tgtProf, daysLeft, capHit, m_rng);
                m_dialogueBox.hasChoice        = false;
                m_dialogueBox.isNpcProposal    = false;
                char spAcc[180];
                if (tgt.stage == LifeStage::Adult && !capHit) {
                    snprintf(spAcc, sizeof(spAcc), "Married since Day %d  |  Next child in %d %s  |  Your Kids: %d/%d  |  %s's Kids: %d/%d",
                             tgt.marriedToBuilderDay, (std::max)(0, daysLeft), daysLeft == 1 ? "day" : "days",
                             CountTotalBuilderChildren(), m_maxBuilderChildren,
                             tgt.name.c_str(), CountNpcTotalChildren(tgt), tgtMaxKids);
                } else {
                    snprintf(spAcc, sizeof(spAcc), "Married since Day %d  |  Your Kids: %d/%d  |  %s's Kids: %d/%d",
                             tgt.marriedToBuilderDay, CountTotalBuilderChildren(), m_maxBuilderChildren,
                             tgt.name.c_str(), CountNpcTotalChildren(tgt), tgtMaxKids);
                }
                m_dialogueBox.accentLine1      = spAcc;
                m_dialogueBox.accentLine2.clear();
                m_dialogueBox.accent1Pink      = true;
                m_dialogueBox.accent2Green     = false;
                m_dialogueBox.elapsedSec       = 0.0f;
                m_dialogueBox.remainingSec     = 45.0f;
            } else if (m_builderSpouseSlot >= 0) {
                auto sit = m_villagers.find(static_cast<uint32_t>(m_builderSpouseSlot));
                std::string spNm = (sit != m_villagers.end()) ? sit->second.name : "your spouse";
                ModManager::Instance().PushToast("Already Married",
                    "You are currently married to " + spNm + "! Manage marriage in their [H] Profile.", 4.5f);
            } else if (tgt.playerAffinity >= m_marriageHeartThreshold) {
                m_familyPrompt.active             = true;
                m_familyPrompt.isMarriageProposal = true;
                m_familyPrompt.targetSlot         = tgt.slot;
                m_familyPrompt.targetCharType     = tgt.charType;
                m_familyPrompt.targetJob          = tgt.job;
                m_familyPrompt.targetName         = tgt.name;
                m_familyPrompt.targetJobName      = GetEffectiveCallingTitle(tgt);
                m_familyPrompt.targetSex          = tgt.sex;
                m_familyPrompt.elapsedSec         = 0.0f;
                m_familyPrompt.remainingSec       = 60.0f;
            } else {
                m_dialogueBox.active           = true;
                m_dialogueBox.speakerSlot      = tgt.slot;
                m_dialogueBox.speakerStage     = static_cast<int>(tgt.stage);
                m_dialogueBox.speakerName      = LifeSimDialogue::FormatFullTitledName(tgt.name, GetEffectiveNobleTitle(tgt), "");
                m_dialogueBox.stageBadge       = LifeSimRelations::GetPlayerRelationTier(tgt.playerAffinity, false, true, false, false);
                m_dialogueBox.personalityBadge = LifeSimDialogue::GetPersonalityName(tgt.personality);
                m_dialogueBox.text             = LifeSimRelations::PickProposalTooSoonLine(tgtProf, tgt.playerAffinity);
                m_dialogueBox.hasChoice        = false;
                m_dialogueBox.isNpcProposal    = false;
                m_dialogueBox.accentLine1      = "Reach 8.0 Hearts via [T] Talk Choices & [U] Gifts to propose marriage!";
                m_dialogueBox.accentLine2.clear();
                m_dialogueBox.accent1Pink      = true;
                m_dialogueBox.accent2Green     = false;
                m_dialogueBox.elapsedSec       = 0.0f;
                m_dialogueBox.remainingSec     = 45.0f;
            }
        }
    }
}

bool VillagerLifeSimMod::PassAwayIntoCorpse(DQB2Mem::MemoryBridge& mem, VillagerRecord& v) {
    if (v.stage == LifeStage::Deceased || v.stage == LifeStage::Passed) return false;

    float cx = 0.0f, cy = 0.0f, cz = 0.0f;
    float ang = 0.0f;
    DQB2Mem::NpcSnapshot snap;
    if (mem.ReadNpc(v.slot, snap)) {
        cx = snap.x; cy = snap.y; cz = snap.z;
        ang = std::isfinite(snap.angle) ? snap.angle : 0.0f;
    }
    mem.GetLiveActorPosition(v.charType, v.slot, cx, cy, cz);

    v.stage       = LifeStage::Deceased;
    v.isAlive     = false;
    v.passedDay   = m_currentDay;
    v.corpseX     = cx;
    v.corpseY     = cy;
    v.corpseZ     = cz;
    v.corpseAngle = ang;
    v.isCarried   = false;

    if (v.partnerSlot >= 0) {
        auto pit = m_villagers.find(static_cast<uint32_t>(v.partnerSlot));
        if (pit != m_villagers.end() && pit->second.partnerSlot == static_cast<int>(v.slot)) {
            pit->second.partnerSlot = -1;
        }
        v.partnerSlot = -1;
    }
    if (v.isMarriedToBuilder) {
        v.isMarriedToBuilder = false;
        if (m_builderSpouseSlot == static_cast<int>(v.slot)) m_builderSpouseSlot = -1;
    }

    if (m_dialogueBox.active && m_dialogueBox.speakerSlot == v.slot) m_dialogueBox.active = false;
    if (m_familyPrompt.active && m_familyPrompt.targetSlot == v.slot) m_familyPrompt.active = false;

    // Clear any stale grave record sharing this recycled slot (e.g. if player reloaded an earlier save)
    const uint32_t passedSlot = v.slot;
    m_buriedGraves.erase(
        std::remove_if(m_buriedGraves.begin(), m_buriedGraves.end(),
                       [passedSlot](const BuriedGraveRecord& g) { return g.slot == passedSlot; }),
        m_buriedGraves.end());

    mem.CollapseElderNaturally(v.slot, v.charType, cx, cy, cz);

    char msg[260];
    snprintf(msg, sizeof(msg),
             "%s passed away peacefully of old age (Gen %d).",
             v.name.c_str(), v.generation);
    RecordChronicle(msg, true, "Elder Passed Away");

    EnsureBurialSupplies(mem);

    return true;
}

void VillagerLifeSimMod::EnsureBurialSupplies(DQB2Mem::MemoryBridge& mem) {
    const uint8_t curIsland = mem.GetSnapshot().currentIsland;
    int unburiedCount = 0;
    for (const auto& kv : m_villagers) {
        if (kv.second.stage == LifeStage::Deceased && kv.second.island == curIsland) {
            unburiedCount++;
        }
    }
    if (unburiedCount <= 0) unburiedCount = 1;

    int emptyPlaced = 0;
    auto placed = mem.FindPlacedBurialSites();
    for (const auto& s : placed) {
        bool occ = false;
        for (const auto& g : m_buriedGraves) {
            if (g.island != curIsland) continue;
            float gx = g.x - s.x, gy = g.y - s.y, gz = g.z - s.z;
            if (std::fabs(gy) <= 2.0f && (gx * gx + gz * gz) <= (1.65f * 1.65f)) {
                occ = true;
                break;
            }
        }
        if (!occ) emptyPlaced++;
    }

    int ownedCoffins = mem.CountItemOwned(DQB2Mem::BurialId::ItemCoffin);
    int ownedGraves  = mem.CountItemOwned(DQB2Mem::BurialId::ItemGravestone);
    int totalReady   = ownedCoffins + emptyPlaced;
    if (totalReady < unburiedCount) {
        int needed = unburiedCount - totalReady;
        uint16_t giveC = static_cast<uint16_t>((std::min)(4, (std::max)(1, needed)));
        bool okC = mem.GiveItemReward(DQB2Mem::BurialId::ItemCoffin, giveC);
        bool okG = (ownedGraves == 0) ? mem.GiveItemReward(DQB2Mem::BurialId::ItemGravestone, 2) : false;
        if (okC || okG) {
            m_giftedStarterCoffins = true;
            DQB2Log::Write("LifeSim: Auto-topped up burial supplies (+%u Coffin ok=%d, +2 Gravestone ok=%d | unburied=%d, emptyPlaced=%d, bagCoffinsNow=%d).",
                           static_cast<unsigned>(giveC), okC ? 1 : 0, okG ? 1 : 0,
                           unburiedCount, emptyPlaced, mem.CountItemOwned(DQB2Mem::BurialId::ItemCoffin));
        }
    }
}

bool VillagerLifeSimMod::FinalizeBuriedMemorial(
    DQB2Mem::MemoryBridge& mem, uint32_t slot, float gx, float gy, float gz, const std::string& siteLabel, bool alsoRetireActor) {
    // If this entombed Elder was moved to a NEW Coffin (e.g., player broke old Coffin & carried them to a cemetery!),
    // update their existing grave coordinates cleanly instead of duplicating their Memorial!
    for (auto& existing : m_buriedGraves) {
        if (existing.slot != 0 && existing.slot == slot) {
            existing.x = gx;
            existing.y = gy;
            existing.z = gz;
            existing.island = mem.GetSnapshot().currentIsland;
            existing.siteLabel = siteLabel.empty() ? "Coffin" : siteLabel;
            char moveMsg[200];
            snprintf(moveMsg, sizeof(moveMsg), "Moved %s's resting place to the new %s.",
                     existing.name.c_str(), existing.siteLabel.c_str());
            ModManager::Instance().PushToast("Resting Place Updated", moveMsg, 4.5f);
            SaveStateFile();
            return true;
        }
    }

    auto it = m_villagers.find(slot);
    if (it == m_villagers.end() || it->second.stage != LifeStage::Deceased) return false;

    VillagerRecord rec = it->second;
    rec.stage     = LifeStage::Passed;
    rec.isAlive   = false;
    rec.isCarried = false;
    if (rec.passedDay < 0) rec.passedDay = m_currentDay;

    if (alsoRetireActor) {
        mem.RetireCorpseSlot(rec.slot, rec.charType, gx, gy, gz);
    }

    if (m_selectedSlot == static_cast<int>(slot)) m_selectedSlot = -1;

    BuriedGraveRecord grave;
    grave.slot                = rec.slot;
    grave.charType            = rec.charType;
    grave.name                = rec.name;
    grave.sex                 = rec.sex;
    grave.generation          = rec.generation;
    grave.job                 = rec.job;
    grave.personality         = rec.personality;
    grave.parentAName         = rec.parentAName;
    grave.parentBName         = rec.parentBName;
    grave.traitHeritage       = rec.traitHeritage;
    grave.island              = rec.island;
    grave.x                   = gx;
    grave.y                   = gy;
    grave.z                   = gz;
    grave.siteLabel           = siteLabel.empty() ? "Coffin" : siteLabel;
    grave.birthDay            = rec.birthDay;
    grave.passedDay           = rec.passedDay;
    grave.lastPaidRespectsDay = m_currentDay;
    grave.entombedInLiveSlot  = !alsoRetireActor;
    m_buriedGraves.push_back(grave);

    m_memorial.push_back(rec);
    m_villagers.erase(it);

    mem.AddBuilderHearts(15);

    char msg[260];
    snprintf(msg, sizeof(msg), "%s (Gen %d) was laid to rest in %s %s. May %s rest in peace. (+15 Gratitude Hearts)",
             rec.name.c_str(), rec.generation,
             IndefiniteArticle(grave.siteLabel.c_str()), grave.siteLabel.c_str(),
             rec.sex == 1 ? "he" : "she");
    RecordChronicle(msg, false, "Laid to Rest");
    ModManager::Instance().PushToast("Laid to Rest", msg, 6.0f);

    SaveStateFile();
    return true;
}

void VillagerLifeSimMod::OpenGraveInspection(int graveIndex, DQB2Mem::MemoryBridge& mem) {
    if (graveIndex < 0 || graveIndex >= static_cast<int>(m_buriedGraves.size())) return;
    auto& g = m_buriedGraves[graveIndex];

    m_graveBox.active       = true;
    m_graveBox.name         = g.name;
    m_graveBox.siteLabel    = g.siteLabel;
    m_graveBox.graveX       = g.x;
    m_graveBox.graveY       = g.y;
    m_graveBox.graveZ       = g.z;
    m_graveBox.elapsedSec   = 0.0f;
    m_graveBox.remainingSec = 45.0f;

    char sumBuf[160];
    snprintf(sumBuf, sizeof(sumBuf), "Generation %d  |  %s  |  %s  |  Day %d - Day %d",
             g.generation,
             DQB2Mem::MemoryBridge::GetJobName(g.job),
             LifeSimDialogue::GetPersonalityName(g.personality),
             g.birthDay, g.passedDay);
    m_graveBox.summaryLine = sumBuf;

    if (!g.parentAName.empty() && !g.parentBName.empty()) {
        m_graveBox.parentsLine = "Beloved child of " + g.parentAName + " and " + g.parentBName;
    } else {
        m_graveBox.parentsLine = "A cherished resident of " + std::string(DQB2Mem::MemoryBridge::GetIslandName(g.island));
    }

    char epBuf[240];
    const char* persName = LifeSimDialogue::GetPersonalityName(g.personality);
    std::string persLower = LowerFirst(persName);
    const char* persArt = IndefiniteArticle(persLower.c_str());
    if (!g.traitHeritage.empty()) {
        snprintf(epBuf, sizeof(epBuf),
                 "Here rests %s, remembered for %s %s spirit and %s. Rest peacefully beneath these skies.",
                 g.name.c_str(), persArt, persLower.c_str(), g.traitHeritage.c_str());
    } else {
        snprintf(epBuf, sizeof(epBuf),
                 "Here rests %s, remembered fondly by everyone in town for %s %s heart. Rest in peace.",
                 g.name.c_str(), persArt, persLower.c_str());
    }
    m_graveBox.epitaphLine = epBuf;

    if (g.lastPaidRespectsDay < m_currentDay) {
        g.lastPaidRespectsDay = m_currentDay;
        mem.AddBuilderHearts(5);
        m_graveBox.respectsNote = "You paused to pay your respects. (+5 Gratitude Hearts)";
        SaveStateFile();
    } else {
        m_graveBox.respectsNote = "You already paid your respects here today.";
    }
}

void VillagerLifeSimMod::UpdateBurialAndGraveSystem(float dt, DQB2Mem::MemoryBridge& mem) {
    const auto& gs = mem.GetSnapshot();

    if (m_graveBox.active) {
        m_graveBox.elapsedSec += dt;
        m_graveBox.remainingSec -= dt;
        float dx = m_graveBox.graveX - gs.playerX;
        float dy = m_graveBox.graveY - gs.playerY;
        float dz = m_graveBox.graveZ - gs.playerZ;
            if (m_graveBox.remainingSec <= 0.0f || (dx * dx + dy * dy + dz * dz) > (4.0f * 4.0f)) {
                m_graveBox.active = false;
            }
    }

    // Update live corpse coordinates passively (read-only!) for HUD distance readout only
    for (auto& kv : m_villagers) {
        auto& v = kv.second;
        if (v.stage != LifeStage::Deceased || v.island != gs.currentIsland) continue;
        float vx = v.corpseX, vy = v.corpseY, vz = v.corpseZ;
        if (mem.GetLiveActorPosition(v.charType, v.slot, vx, vy, vz)) {
            v.corpseX = vx; v.corpseY = vy; v.corpseZ = vz;
        }
    }

    // Finalize any deceased Elder who was natively carried & laid into a Coffin/grave by the Builder!
    auto laidToRest = mem.ConsumeLaidToRestCorpses();
    for (const auto& b : laidToRest) {
        FinalizeBuriedMemorial(mem, b.slot, b.x, b.y, b.z, "Coffin", false);
    }
}

void VillagerLifeSimMod::RenderGraveInspectionBox(const DQB2Mem::MemoryBridge& mem) {
    if (!m_graveBox.active) return;

    const float fade = (std::min)(1.0f, (std::min)(m_graveBox.elapsedSec * 5.0f, m_graveBox.remainingSec * 1.4f));
    DQB2Overlay::NativeDialogueSpec spec;
    spec.speakerName     = m_graveBox.name + "'s " + m_graveBox.siteLabel;
    spec.speakerTag      = "In Loving Memory";
    spec.bodyText        = m_graveBox.epitaphLine;
    spec.accentLine1     = !m_graveBox.parentsLine.empty() ? m_graveBox.parentsLine : m_graveBox.summaryLine;
    spec.accentLine2     = m_graveBox.respectsNote;
    spec.accent2Green    = true;
    spec.showBounceArrow = true;
    spec.footerKey2      = "X";
    spec.footerLabel2    = "Close";
    spec.alpha           = fade;
    spec.animTime        = m_graveBox.elapsedSec;
    DQB2Overlay::RenderNativeDialogueBox(spec);
    (void)mem;
}

void VillagerLifeSimMod::RenderBuilderFamilyPrompt(const DQB2Mem::MemoryBridge& mem) {
    if (!m_familyPrompt.active) return;

    const auto& gs = mem.GetSnapshot();
    const float fade = (std::min)(1.0f, (std::min)(m_familyPrompt.elapsedSec * 5.0f, m_familyPrompt.remainingSec * 1.4f));

    MonsterKind mk = DetectMonsterKind(m_familyPrompt.targetCharType, m_familyPrompt.targetJob, m_familyPrompt.targetName);
    auto it = m_villagers.find(m_familyPrompt.targetSlot);
    const bool isAdultTarget = (it != m_villagers.end() && it->second.stage == LifeStage::Adult);
    char body[300];
    if (mk == MonsterKind::Magus) {
        snprintf(body, sizeof(body),
                 "Will you marry me, %s? Even this old Magus's heart belongs completely to you -- let's share our lives and build a magical family together!",
                 gs.builderName.empty() ? "Builder" : gs.builderName.c_str());
    } else if (mk != MonsterKind::None) {
        snprintf(body, sizeof(body),
                 "Will you marry me, %s? Together we'll show the whole island that love knows no boundaries!",
                 gs.builderName.empty() ? "Builder" : gs.builderName.c_str());
    } else {
        snprintf(body, sizeof(body),
                 "Our hearts have grown so close, %s... Would you like to ask %s to marry you and start a life together?",
                 gs.builderName.empty() ? "Builder" : gs.builderName.c_str(),
                 m_familyPrompt.targetName.c_str());
    }

    char accBuf[200];
    if (isAdultTarget) {
        int tgtMax = m_maxChildrenPerCouple;
        auto pit = m_villagers.find(m_familyPrompt.targetSlot);
        if (pit != m_villagers.end()) tgtMax = GetNpcEffectiveMaxChildren(pit->second);
        snprintf(accBuf, sizeof(accBuf),
                 "Once married, you will welcome a child together after %d in-game days! (Builder max: %d, %s wants up to %d)",
                 m_marriageChildDays, m_maxBuilderChildren, m_familyPrompt.targetName.c_str(), tgtMax);
    } else {
        snprintf(accBuf, sizeof(accBuf),
                 "Share a warm marriage together! (Elders enjoy peaceful companionship without having children.)");
    }

    DQB2Overlay::NativeDialogueSpec spec;
    spec.speakerName     = m_familyPrompt.targetName;
    spec.speakerTag      = m_familyPrompt.targetJobName + "  |  Proposal";
    spec.bodyText        = body;
    spec.accentLine1     = accBuf;
    spec.accent1Pink     = true;
    spec.showBounceArrow = false;
    spec.hasChoices      = true;
    spec.choice1Key      = "Y";
    spec.choice1Label    = "Propose Marriage!";
    spec.choice2Key      = "N";
    spec.choice2Label    = "Not yet";
    spec.alpha           = fade;
    spec.animTime        = m_familyPrompt.elapsedSec;
    DQB2Overlay::RenderNativeDialogueBox(spec);
}

void VillagerLifeSimMod::RenderDialogueBox(const DQB2Mem::MemoryBridge& mem) {
    if (!m_dialogueBox.active) return;

    const float fade = (std::min)(1.0f, (std::min)(m_dialogueBox.elapsedSec * 5.5f, m_dialogueBox.remainingSec * 1.4f));

    // Smooth authentic DQB2 typewriter reveal (~72 chars/sec) — no quotation marks, pure rounded white text!
    const size_t totalChars   = m_dialogueBox.text.size();
    const size_t visibleChars = (std::min)(totalChars, static_cast<size_t>(m_dialogueBox.elapsedSec * 72.0f));

    DQB2Overlay::NativeDialogueSpec spec;
    spec.speakerName     = m_dialogueBox.speakerName;
    spec.speakerTag      = m_dialogueBox.stageBadge;
    spec.bodyText        = m_dialogueBox.text.substr(0, visibleChars);
    spec.accentLine1     = m_dialogueBox.accentLine1;
    spec.accentLine2     = m_dialogueBox.accentLine2;
    spec.accent1Pink     = m_dialogueBox.accent1Pink;
    spec.accent2Green    = m_dialogueBox.accent2Green;
    spec.showBounceArrow = (!m_dialogueBox.hasChoice && visibleChars >= totalChars);
    spec.hasChoices      = m_dialogueBox.hasChoice;
    spec.choice1Key      = "Y";
    spec.choice1Label    = m_dialogueBox.choiceALabel;
    spec.choice2Key      = "N";
    spec.choice2Label    = m_dialogueBox.choiceBLabel;
    spec.alpha           = fade;
    spec.animTime        = m_dialogueBox.elapsedSec;
    if (!m_dialogueBox.hasChoice) {
        if (m_dialogueBox.playerVeryClose) {
            spec.footerKey1   = "T";
            spec.footerLabel1 = (visibleChars < totalChars) ? "Skip" : "Talk again";
        }
        spec.footerKey2   = "X";
        spec.footerLabel2 = "Close";
    }
    DQB2Overlay::RenderNativeDialogueBox(spec);
    (void)mem;
}

void VillagerLifeSimMod::ProcessProximityBirths(float dt, DQB2Mem::MemoryBridge& mem) {
    const uint8_t curIsland = mem.GetSnapshot().currentIsland;
    m_activeProximityPairs.clear();
    m_adultsBondingNow.clear();

    for (auto it = m_proximityCooldowns.begin(); it != m_proximityCooldowns.end(); ) {
        it->second -= dt;
        if (it->second <= 0.0f) it = m_proximityCooldowns.erase(it);
        else ++it;
    }

    struct LiveAdult {
        uint32_t slot;
        float x, y, z;
    };
    std::vector<LiveAdult> males;
    std::vector<LiveAdult> females;

    for (const auto& kv : m_villagers) {
        const auto& v = kv.second;
        if (!v.isAlive || v.island != curIsland) continue;
        if (v.stage != LifeStage::Adult) continue;
        if (v.isMarriedToBuilder) continue; // Faithful to the Builder!
        if (!m_allowStoryNpcCouples && v.isStory) continue;

        float x = 0.0f, y = 0.0f, z = 0.0f;
        bool hasPos = mem.GetLiveActorPosition(v.charType, v.slot, x, y, z);
        if (!hasPos) {
            DQB2Mem::NpcSnapshot snap;
            if (!mem.ReadNpc(v.slot, snap)) continue;
            x = snap.x; y = snap.y; z = snap.z;
        }
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) continue;
        if (std::fabs(x) < 0.001f && std::fabs(y) < 0.001f && std::fabs(z) < 0.001f) continue;

        if (v.sex == 1) males.push_back({ v.slot, x, y, z });
        else if (v.sex == 2) females.push_back({ v.slot, x, y, z });
    }

    std::map<uint32_t, bool> pairCloseThisTick;
    int islandCount = mem.CountResidentsOnIsland(curIsland);

    const std::string islName = DQB2Mem::MemoryBridge::GetIslandName(curIsland);

    for (const auto& m : males) {
        auto mit = m_villagers.find(m.slot);
        if (mit == m_villagers.end()) continue;
        VillagerRecord& male = mit->second;

        for (const auto& f : females) {
            auto fit = m_villagers.find(f.slot);
            if (fit == m_villagers.end()) continue;
            VillagerRecord& female = fit->second;

            if (AreDirectlyRelated(male, female)) continue;
            if (male.partnerSlot >= 0 && male.partnerSlot != static_cast<int>(female.slot)) continue;
            if (female.partnerSlot >= 0 && female.partnerSlot != static_cast<int>(male.slot)) continue;

            float dx = m.x - f.x;
            float dy = m.y - f.y;
            float dz = m.z - f.z;
            float dist = std::sqrt(dx * dx + dy * dy + dz * dz);

            uint32_t key = MakePairKey(male.slot, female.slot);
            float cd = m_proximityCooldowns.count(key) ? m_proximityCooldowns[key] : 0.0f;

            if (dist <= m_proximityRadiusBlocks) {
                pairCloseThisTick[key] = true;

                // Spending time nearby builds real organic memories, relationship score & pairAffinity over days
                // instead of instantly spawning babies in 30 seconds! (Fast Seconds Test Mode still speeds up testing.)
                float pairTarget = m_proximityTargetSeconds;
                if (m_enableFastRealTimeAging && (male.generation >= 2 || female.generation >= 2)) {
                    float gen2Target = (std::max)(10.0f, m_adultRealSeconds * 0.5f);
                    pairTarget = (std::min)(m_proximityTargetSeconds, gen2Target);
                }

                if (cd <= 0.0f) {
                    m_proximityTimers[key] += dt;
                    if (m_proximityTimers[key] >= 1.0f && m_enableFastRealTimeAging) {
                        m_adultsBondingNow.insert(male.slot);
                        m_adultsBondingNow.insert(female.slot);
                    }
                    if (m_proximityTimers[key] >= pairTarget) {
                        m_proximityTimers[key] = 0.0f;
                        m_proximityCooldowns[key] = (std::max)(m_proximityCooldownSeconds, 90.0f);

                        if (m_enableFastRealTimeAging) {
                            // Fast Seconds Test Mode ONLY: quick pairing & baby for rapid testing
                            bool onDayCooldown = (GetNpcChildCooldownDaysLeft(male) > 0) || (GetNpcChildCooldownDaysLeft(female) > 0);
                            bool canTestBaby = !onDayCooldown &&
                                               (CountNpcTotalChildren(male) < GetNpcEffectiveMaxChildren(male)) &&
                                               (CountNpcTotalChildren(female) < GetNpcEffectiveMaxChildren(female)) &&
                                               (islandCount < m_maxResidentsPerIsland) &&
                                               mem.HasFreeChildCharType(curIsland);
                            if (canTestBaby) {
                                if (male.partnerSlot < 0 && female.partnerSlot < 0) {
                                    male.partnerSlot  = static_cast<int>(female.slot);
                                    female.partnerSlot = static_cast<int>(male.slot);
                                    male.partneredDay  = m_currentDay;
                                    female.partneredDay = m_currentDay;
                                    AdjustNpcPairRelation(male, female, 35,
                                                          "Fell in love while spending time together",
                                                          "Fell in love while spending time together",
                                                          "Fell in love with " + female.name + " while spending time together!",
                                                          "Fell in love with " + male.name + " while spending time together!");
                                    RecordChronicle(male.name + " and " + female.name + " fell in love while spending time together!", true, "New Couple!");
                                }
                                if (SpawnChildForCouple(mem, male, female, "", true)) {
                                    islandCount++;
                                }
                            }
                        } else if (!IsTutorialBeachRomancePaused(curIsland)) {
                            // Normal Play: organic relationship & memory beat with strict daily gain caps
                            // so couples build warmth over 3-6 in-game days (never instant Day-1 romance!)
                            if (m_pairDailyGainDay != m_currentDay) {
                                m_pairDailyGainDay = m_currentDay;
                                m_pairDailyRelGain.clear();
                                m_pairDailyAffGain.clear();
                            }
                            if (m_pairDailyRelGain[key] < 16 || m_pairDailyAffGain[key] < 22) {
                                int curScore = 0;
                                for (const auto& r : male.npcRelations) {
                                    if (r.otherSlot == female.slot || r.otherName == female.name) { curScore = r.score; break; }
                                }
                                auto beat = LifeSimRelations::GenerateNpcInteractionBeat(
                                    male.name, male.personality, LifeSimDialogue::ClassifyParentProfession(male.job, male.charType, male.name),
                                    GetEffectiveSocialClass(male), GetEffectiveCallingTitle(male), DetectMonsterKind(male.charType, male.job, male.name) != MonsterKind::None,
                                    female.name, female.personality, LifeSimDialogue::ClassifyParentProfession(female.job, female.charType, female.name),
                                    GetEffectiveSocialClass(female), GetEffectiveCallingTitle(female), DetectMonsterKind(female.charType, female.job, female.name) != MonsterKind::None,
                                    true, curScore, islName, m_rng);
                                int relDelta = beat.delta;
                                if (relDelta > 0) {
                                    int relRoom = (std::max)(0, 16 - m_pairDailyRelGain[key]);
                                    relDelta = (std::min)(relDelta, relRoom);
                                    m_pairDailyRelGain[key] += relDelta;
                                }
                                if (relDelta != 0) {
                                    AdjustNpcPairRelation(male, female, relDelta, beat.reasonA, beat.reasonB, beat.memoryA, beat.memoryB);
                                }
                                if (beat.delta > 0 && m_pairDailyAffGain[key] < 22) {
                                    int affGain = (std::min)(10, 4 + beat.delta / 3);
                                    int affRoom = (std::max)(0, 22 - m_pairDailyAffGain[key]);
                                    affGain = (std::min)(affGain, affRoom);
                                    m_pairDailyAffGain[key] += affGain;
                                    m_pairAffinity[key] += affGain;
                                } else if (beat.delta < 0) {
                                    m_pairAffinity[key] = (std::max)(0, m_pairAffinity[key] - 8);
                                }
                            }
                        }
                    }
                }

                ProximityPairStatus st;
                st.maleSlot = male.slot;
                st.femaleSlot = female.slot;
                st.maleName = male.name;
                st.femaleName = female.name;
                st.distanceBlocks = dist;
                st.secondsTogether = m_proximityTimers[key];
                st.targetSeconds = pairTarget;
                st.cooldownRemaining = cd;
                m_activeProximityPairs.push_back(std::move(st));
            }
        }
    }

    for (auto it = m_proximityTimers.begin(); it != m_proximityTimers.end(); ) {
        if (!pairCloseThisTick[it->first]) {
            it->second -= dt * 0.5f;
            if (it->second <= 0.0f) {
                it = m_proximityTimers.erase(it);
                continue;
            }
        }
        ++it;
    }

    std::sort(m_activeProximityPairs.begin(), m_activeProximityPairs.end(),
              [](const ProximityPairStatus& a, const ProximityPairStatus& b) {
                  float pa = a.secondsTogether / (std::max)(1.0f, a.targetSeconds);
                  float pb = b.secondsTogether / (std::max)(1.0f, b.targetSeconds);
                  return pa > pb;
              });
}

void VillagerLifeSimMod::AdvanceOneDay(DQB2Mem::MemoryBridge& mem) {
    m_currentDay++;
    DQB2Log::Write("LifeSim: === Dawn of Day %d ===", m_currentDay);
    SyncFromGameMemory(mem);
    // Roll a fresh organic Daily Mood for every living villager at dawn!
    for (auto& kv : m_villagers) {
        if (kv.second.isAlive && kv.second.stage != LifeStage::Deceased && kv.second.stage != LifeStage::Passed) {
            EnsureDailyMood(kv.second, true);
        }
    }
    // Roll a fresh Daily Mood for the Builder and advance normal NPC-matched day-based Builder aging!
    // Builder always starts as an Adult (never a Child): Adult (m_adultDays) -> Elder (random m_elderMinDays..m_elderMaxDays) -> Succession!
    {
        SyncBuilderProfileFromRam(mem);
        m_builderProfile.dailyMood = LifeSimDialogue::RollDailyMoodForVillager(
            m_builderProfile.personality, m_builderSpouseSlot >= 0, false, false,
            m_rng, m_builderProfile.moodReason);
        m_builderProfile.moodDay = m_currentDay;
        if (m_enablePlayerAging && !m_enablePlayerFastAgingTest && !m_pausePlayerAging &&
            m_builderProfileInitialized && !m_successionModalOpen && !m_playerCollapseVignetteActive) {
            if (m_builderProfile.stage != LifeStage::Adult && m_builderProfile.stage != LifeStage::Elder) {
                m_builderProfile.stage = LifeStage::Adult;
            }
            if (m_builderProfile.stage == LifeStage::Adult && m_builderProfile.ageDays < m_childDays) {
                m_builderProfile.ageDays = m_childDays;
            } else if (m_builderProfile.stage == LifeStage::Elder && m_builderProfile.ageDays < (m_childDays + m_adultDays)) {
                m_builderProfile.ageDays = m_childDays + m_adultDays;
            }

            m_builderProfile.ageDays++;

            if (m_builderProfile.stage == LifeStage::Adult && m_builderProfile.ageDays >= (m_childDays + m_adultDays)) {
                TriggerPlayerElderTransition(mem);
            } else if (m_enableElderDeath && m_builderProfile.stage == LifeStage::Elder) {
                const int lo = (std::max)(1, (std::min)(m_elderMinDays, m_elderMaxDays));
                const int hi = (std::max)(lo, (std::max)(m_elderMinDays, m_elderMaxDays));
                if (m_builderProfile.elderLifespanDays < lo || m_builderProfile.elderLifespanDays > hi) {
                    m_builderProfile.elderLifespanDays = RollElderLifespanDays();
                }
                if (m_builderProfile.ageDays >= (m_childDays + m_adultDays + m_builderProfile.elderLifespanDays)) {
                    TriggerPlayerCollapse(mem);
                }
            }
        }
    }
    ProcessAging(mem);
    ProcessMarriedChildbirth(mem);
    ProcessRelationships(mem);
    ProcessBirths(mem);
    ApplyCompletedSpawns(mem);
    ApplyCompletedTransforms(mem);
    SaveStateFile();
}

bool VillagerLifeSimMod::BuildStageSnapshot(DQB2Mem::MemoryBridge& mem, VillagerRecord& v, DQB2Mem::NpcSnapshot& npc) {
    if (!mem.ReadNpc(v.slot, npc)) return false;

    npc.slot = v.slot;
    npc.name = v.name;
    npc.isAllocated = true;
    npc.activeOnIsland = true;
    npc.useCustomName = true;
    npc.appearanceUnlocked = true;
    npc.isHidden = false;
    npc.sex = v.sex;
    npc.skinColor = v.skinColor;
    npc.eyeColor = v.eyeColor;

    if (v.stage == LifeStage::Child) {
        npc.charType    = mem.PickUniqueHumanCharType(0, v.sex, (v.sex == 1) ? 718 : 719, v.island);
        if (npc.charType == 0) npc.charType = (v.sex == 1) ? 718 : 719;
        npc.hp          = 30;
        npc.job         = 35;
        npc.bodyModel   = (v.sex == 1) ? 123 : 127;
        npc.faceModel   = (v.sex == 1) ? 26  : 27;
        npc.hairModel   = (v.sex == 1) ? 34  : 35;
        npc.hairColor   = v.baseHairColor;
        npc.messageType = LifeSimDialogue::PickNativeMessageType(v.personality, v.sex, 0);
        npc.voiceType   = (v.sex == 1) ? 74 : 75;
    } else if (v.stage == LifeStage::Adult) {
        uint16_t prefAdult = v.adultCharType ? v.adultCharType : ((v.sex == 1) ? 462 : 464);
        npc.charType    = mem.PickUniqueHumanCharType(1, v.sex, prefAdult, v.island);
        npc.hp          = 60;
        npc.job         = v.adultJob;
        npc.bodyModel   = v.adultBody;
        npc.faceModel   = v.adultFace;
        npc.hairModel   = v.adultHair;
        npc.hairColor   = v.baseHairColor;
        npc.messageType = LifeSimDialogue::PickNativeMessageType(v.personality, v.sex, 1);
        npc.voiceType   = v.adultVoice ? v.adultVoice : ((v.sex == 1) ? 77 : 80);
    } else if (v.stage == LifeStage::Elder) {
        // Keep EVERY custom/randomized villager's OWN original outfit & hairstyle when they grow old!
        // Uses clean customizable human skeleton (stage=1) + silver/gray hair + clean Elder face (24/25) -> ZERO warping!
        uint16_t prefElder = v.adultCharType ? v.adultCharType : ((v.sex == 1) ? 462 : 464);
        npc.charType    = mem.PickUniqueHumanCharType(1, v.sex, prefElder, v.island);
        npc.hp          = 40;
        npc.job         = v.adultJob ? v.adultJob : (v.elderJob ? v.elderJob : 56);
        npc.bodyModel   = v.adultBody ? v.adultBody : ((v.sex == 1) ? 75 : 87);
        npc.faceModel   = (v.sex == 1) ? 24 : 25; // Clean native Elder M/F face verified on standard human skeleton!
        npc.hairModel   = v.adultHair ? v.adultHair : ((v.sex == 1) ? 16 : 20);
        npc.hairColor   = (v.slot % 2 == 0) ? kElderSilverHair : kElderGrayHair;
        npc.messageType = LifeSimDialogue::PickNativeMessageType(v.personality, v.sex, 2);
        npc.voiceType   = v.elderVoice ? v.elderVoice : ((v.sex == 1) ? 88 : 85);
    }

    v.liveBody = npc.bodyModel;
    v.liveHair = npc.hairModel;
    v.liveFace = npc.faceModel;
    return true;
}

static void GetStoryOriginalParts(uint16_t charType, uint8_t sex, uint16_t& outBody, uint16_t& outHair) {
    // Verified directly from LINKDATA.BIN E=431 CharaModelParam (standard customizable skel 80/79 & 92/91 parts!)
    switch (charType) {
        case 1:   outBody = 75;  outHair = 16; return; // Malroth (dark battle outfit + spiky hair)
        case 2:   outBody = 52;  outHair = 4;  return; // Bonanzo (exact original outfit & hair!)
        case 4:   outBody = 109; outHair = 21; return; // Rosie (exact original farmer outfit & braids!)
        case 6:   outBody = 107; outHair = 15; return; // Perry (exact original farmer outfit & hair!)
        case 14:  outBody = 139; outHair = 18; return; // Lulu (exact original dress & hair!)
        case 24:  outBody = 87;  outHair = 19; return; // Saffron
        case 57:  outBody = 105; outHair = 25; return; // Britney
        case 59:  outBody = 107; outHair = 14; return; // Clayton
        case 256: outBody = 71;  outHair = 12; return; // King
        default:
            outBody = (sex == 2) ? 87 : 75;
            outHair = (sex == 2) ? 20 : 16;
            return;
    }
}

bool VillagerLifeSimMod::TransformVillagerStageLive(DQB2Mem::MemoryBridge& mem, VillagerRecord& v, LifeStage newStage) {
    uint16_t oldCharType = v.charType;
    v.stage = newStage;

    // Default Story NPCs (slot 1..1023): keep their original outfit & hairstyle design while visibly aging into Elders!
    // Uses clean live visual proxy (slot>=1024) + updates NpcRecord[storySlot] so quests & save reloads NEVER break!
    if (v.isStory) {
        DQB2Mem::NpcSnapshot newNpc;
        if (!mem.ReadNpc(v.slot, newNpc)) return false;

        newNpc.slot               = v.slot;
        newNpc.charType           = oldCharType;
        newNpc.name               = v.name;
        newNpc.useCustomName      = true;
        newNpc.appearanceUnlocked = true;
        newNpc.sex                = v.sex;
        newNpc.skinColor          = v.skinColor;
        newNpc.eyeColor           = v.eyeColor;

        float lx = newNpc.x, ly = newNpc.y, lz = newNpc.z;
        if (mem.GetLiveActorPosition(oldCharType, v.slot, lx, ly, lz)) {
            newNpc.x = lx;
            newNpc.y = ly + 0.08f;
            newNpc.z = lz;
        }

        const uint16_t modelIdx = (v.sex == 2) ? 609 : 608; // Standard customizable human skeleton (zero warping!)
        if (newStage == LifeStage::Elder) {
            uint16_t origBody = v.adultBody, origHair = v.adultHair;
            if (!v.isStoryReplaced) {
                GetStoryOriginalParts(oldCharType, v.sex, origBody, origHair);
            }
            newNpc.bodyModel   = origBody ? origBody : ((v.sex == 1) ? 75 : 87);
            newNpc.faceModel   = (v.sex == 1) ? 24 : 25; // Clean native Elder face on standard human skeleton
            newNpc.hairModel   = origHair ? origHair : ((v.sex == 1) ? 16 : 20);
            newNpc.hairColor   = (v.slot % 2 == 0) ? kElderSilverHair : kElderGrayHair;
            newNpc.messageType = LifeSimDialogue::PickNativeMessageType(v.personality, v.sex, 2);
            newNpc.voiceType   = v.elderVoice ? v.elderVoice : ((v.sex == 1) ? 88 : 85);
        } else {
            newNpc.bodyModel   = v.adultBody ? v.adultBody : ((v.sex == 1) ? 75 : 87);
            newNpc.faceModel   = v.adultFace ? v.adultFace : ((v.sex == 1) ? 14 : 17);
            newNpc.hairModel   = v.adultHair ? v.adultHair : ((v.sex == 1) ? 16 : 20);
            newNpc.hairColor   = v.baseHairColor;
            newNpc.messageType = LifeSimDialogue::PickNativeMessageType(v.personality, v.sex, 1);
            newNpc.voiceType   = v.adultVoice ? v.adultVoice : ((v.sex == 1) ? 77 : 80);
        }

        return mem.QueueLive3DStorySwap(v.slot, oldCharType, newNpc, modelIdx);
    }

    DQB2Mem::NpcSnapshot newNpc;
    if (!BuildStageSnapshot(mem, v, newNpc)) return false;

    // Update live coordinates right before queueing transform
    float lx = newNpc.x, ly = newNpc.y, lz = newNpc.z;
    if (mem.GetLiveActorPosition(oldCharType, v.slot, lx, ly, lz)) {
        newNpc.x = lx;
        newNpc.y = ly + 0.08f;
        newNpc.z = lz;
    }

    v.charType = newNpc.charType;
    v.job      = newNpc.job;

    // Two-phase live 3D model swap: Despawn old actor -> 180ms -> Write NpcRecord + SpawnLiveNpc!
    return mem.QueueLive3DTransform(v.slot, oldCharType, newNpc);
}

bool VillagerLifeSimMod::SucceedStoryNpcOnPassing(DQB2Mem::MemoryBridge& mem, VillagerRecord& v) {
    if (!v.isStory || !IsStoryAgingEligible(v)) return false;
    const VillagerRecord departingSnap = v;
    const uint32_t storySlot     = departingSnap.slot;
    const uint16_t storyCharType = departingSnap.charType;
    const uint8_t  storyJob      = departingSnap.job;
    const uint8_t  storyIsland   = departingSnap.island;
    const uint8_t  storyPlace    = departingSnap.place;
    const std::string departingName = departingSnap.name;
    const std::string legacyOriginName = departingSnap.storyRoleLegacy.empty() ? departingSnap.name : departingSnap.storyRoleLegacy;
    const int departingGen       = departingSnap.generation;

    // 1) Leave the departing Story Elder's REAL 3D body behind on the ground so the player can Carry & Bury them!
    //    (Works cleanly with BOTH native in-place 0x2CFD70 Story actors AND any fallback proxy!)
    DQB2Mem::NpcSnapshot elderVisual;
    if (!mem.ReadNpc(storySlot, elderVisual)) return false;
    elderVisual.name               = departingName;
    elderVisual.sex                = departingSnap.sex;
    elderVisual.island             = storyIsland;
    elderVisual.place              = storyPlace;
    elderVisual.job                = storyJob;
    elderVisual.skinColor          = departingSnap.skinColor;
    elderVisual.eyeColor           = departingSnap.eyeColor;
    elderVisual.hairColor          = (storySlot % 2 == 0) ? kElderSilverHair : kElderGrayHair;
    elderVisual.faceModel          = (departingSnap.sex == 1) ? 24 : 25;
    {
        uint16_t eBody = departingSnap.adultBody, eHair = departingSnap.adultHair;
        if (!departingSnap.isStoryReplaced) {
            GetStoryOriginalParts(storyCharType, departingSnap.sex, eBody, eHair);
        }
        elderVisual.bodyModel = eBody ? eBody : ((departingSnap.sex == 1) ? 75 : 87);
        elderVisual.hairModel = eHair ? eHair : ((departingSnap.sex == 1) ? 16 : 20);
    }

    uint32_t corpseSlot = 0;
    uint16_t corpseCt   = 0;
    float    corpseX = 0.0f, corpseY = 40.0f, corpseZ = 0.0f;
    bool leftBuriableBody = mem.SpawnBuriableStoryElderCorpse(
        storySlot, storyCharType, elderVisual, corpseSlot, corpseCt, corpseX, corpseY, corpseZ);

    if (leftBuriableBody && corpseSlot >= DQB2Mem::kGenericSlotStart) {
        // Clear any stale grave record sharing this recycled generic slot (e.g. after reloading an earlier save!)
        m_buriedGraves.erase(
            std::remove_if(m_buriedGraves.begin(), m_buriedGraves.end(),
                           [corpseSlot](const BuriedGraveRecord& g) { return g.slot == corpseSlot; }),
            m_buriedGraves.end());

        VillagerRecord corpseRec = departingSnap;
        corpseRec.slot               = corpseSlot;
        corpseRec.charType           = corpseCt;
        corpseRec.isStory            = false;
        corpseRec.isStoryReplaced    = departingSnap.isStoryReplaced;
        corpseRec.stage              = LifeStage::Deceased;
        corpseRec.isAlive            = false;
        corpseRec.passedDay          = m_currentDay;
        corpseRec.corpseX            = corpseX;
        corpseRec.corpseY            = corpseY;
        corpseRec.corpseZ            = corpseZ;
        corpseRec.isCarried          = false;
        corpseRec.partnerSlot        = -1;
        corpseRec.isMarriedToBuilder = false;
        m_villagers[corpseSlot]      = std::move(corpseRec);

        // Silently ensure the player has enough Coffins/Gravestones for every unburied Elder!
        EnsureBurialSupplies(mem);
    } else {
        VillagerRecord memorialCopy = departingSnap;
        memorialCopy.stage     = LifeStage::Passed;
        memorialCopy.isAlive   = false;
        memorialCopy.passedDay = m_currentDay;
        m_memorial.push_back(std::move(memorialCopy));
    }

    // Clean up old spouse/partner links & open dialogue boxes targeting this slot
    if (departingSnap.partnerSlot >= 0) {
        auto pit = m_villagers.find(static_cast<uint32_t>(departingSnap.partnerSlot));
        if (pit != m_villagers.end() && pit->second.partnerSlot == static_cast<int>(storySlot)) {
            pit->second.partnerSlot = -1;
        }
    }
    if (departingSnap.isMarriedToBuilder && m_builderSpouseSlot == static_cast<int>(storySlot)) {
        m_builderSpouseSlot = -1;
    }
    if (m_dialogueBox.active && m_dialogueBox.speakerSlot == storySlot) m_dialogueBox.active = false;
    if (m_familyPrompt.active && m_familyPrompt.targetSlot == storySlot) m_familyPrompt.active = false;

    // 2) Search for ANY living non-story Child (Child or Adult stage) of this departing Story NPC!
    //    Prefer eldest living child on the same island; fallback to any island.
    uint32_t heirSlot = 0;
    int      bestScore = -999999;
    for (const auto& kv : m_villagers) {
        const auto& cand = kv.second;
        if (!cand.isAlive || cand.isStory || cand.slot == storySlot) continue;
        if (cand.stage == LifeStage::Elder || cand.stage == LifeStage::Deceased || cand.stage == LifeStage::Passed) continue;
        if (mem.HasPendingTransform(cand.slot)) continue;

        bool isChildOfDeparting =
            (cand.parentASlot == static_cast<int>(storySlot)) ||
            (cand.parentBSlot == static_cast<int>(storySlot)) ||
            (!departingName.empty() && (cand.parentAName == departingName || cand.parentBName == departingName));
        if (!isChildOfDeparting) continue;

        int score = cand.ageDays * 10 + (cand.stage == LifeStage::Adult ? 500 : 0) + (cand.island == storyIsland ? 2000 : 0);
        if (score > bestScore) {
            bestScore = score;
            heirSlot  = cand.slot;
        }
    }

    DQB2Mem::NpcSnapshot baseNpc;
    if (!mem.ReadNpc(storySlot, baseNpc)) return false;

    // Detach old slot-based parent & relationship pointers targeting the departing Story Elder so their
    // replacement (child heir or newcomer) NEVER falsely inherits the departed NPC's children or friendships!
    // (parentAName / parentBName stay intact so the Family Tree continues linking cleanly to Memorials!)
    for (auto& okv : m_villagers) {
        auto& other = okv.second;
        if (other.slot == storySlot) continue;
        if (other.parentASlot == static_cast<int>(storySlot)) other.parentASlot = -1;
        if (other.parentBSlot == static_cast<int>(storySlot)) other.parentBSlot = -1;
        for (auto& rel : other.npcRelations) {
            if (rel.otherSlot == storySlot) rel.otherSlot = 0;
        }
    }

    float lx = baseNpc.x, ly = baseNpc.y, lz = baseNpc.z;
    if (leftBuriableBody) {
        // Spawn the Child Heir / Newcomer right beside the fallen Elder's body (not stacked directly on top!)
        baseNpc.x = corpseX + 1.25f;
        baseNpc.y = corpseY + 0.08f;
        baseNpc.z = corpseZ;
    } else if (mem.GetLiveActorPosition(storyCharType, storySlot, lx, ly, lz)) {
        baseNpc.x = lx;
        baseNpc.y = ly + 0.08f;
        baseNpc.z = lz;
    }

    if (heirSlot != 0) {
        // CASE 1: Living Child Heir steps up (aging into an Adult if still a Child!) to take over their parent's Story slot!
        VillagerRecord heir = m_villagers[heirSlot];
        const uint32_t oldHeirSlot     = heir.slot;
        const uint16_t oldHeirCharType = heir.charType;
        const bool     wasYoungChild   = (heir.stage == LifeStage::Child);

        // Remove the child's old generic slot from m_villagers and remap any links from oldHeirSlot -> storySlot
        m_villagers.erase(oldHeirSlot);
        for (auto& okv : m_villagers) {
            auto& other = okv.second;
            if (other.slot == storySlot) continue;
            if (other.partnerSlot == static_cast<int>(oldHeirSlot)) other.partnerSlot = static_cast<int>(storySlot);
            if (other.parentASlot == static_cast<int>(oldHeirSlot)) other.parentASlot = static_cast<int>(storySlot);
            if (other.parentBSlot == static_cast<int>(oldHeirSlot)) other.parentBSlot = static_cast<int>(storySlot);
            for (auto& rel : other.npcRelations) {
                if (rel.otherSlot == oldHeirSlot) rel.otherSlot = storySlot;
            }
        }
        if (m_builderSpouseSlot == static_cast<int>(oldHeirSlot)) {
            m_builderSpouseSlot = static_cast<int>(storySlot);
        }

        // Promote heir cleanly into storySlot (preserving DQB2's native storyCharType & storyJob!)
        heir.slot                 = storySlot;
        heir.charType             = storyCharType;
        heir.job                  = storyJob;
        heir.island               = storyIsland;
        heir.place                = storyPlace;
        heir.isStory              = true;
        heir.isStoryReplaced      = true;
        heir.isStoryNewcomer      = false;
        heir.storyRoleLegacy      = departingName;
        heir.newcomerOrigin.clear();
        heir.stage                = LifeStage::Adult;
        heir.ageDays              = m_childDays;
        heir.elderLifespanDays    = 0;
        heir.stageElapsedSeconds  = 0.0f;
        heir.isAlive              = true;
        AddNpcMemory(heir, departingName, 1,
                     "Stepped up to carry on " + departingName + "'s legacy after they passed away.");
        EnsureGiftProfile(heir);
        EnsureDesiredMaxChildren(heir);

        DQB2Mem::NpcSnapshot newNpc = baseNpc;
        newNpc.slot               = storySlot;
        newNpc.charType           = storyCharType;
        newNpc.name               = heir.name;
        newNpc.useCustomName      = true;
        newNpc.appearanceUnlocked = true;
        newNpc.sex                = heir.sex;
        newNpc.bodyModel          = heir.adultBody ? heir.adultBody : ((heir.sex == 1) ? 75 : 87);
        newNpc.faceModel          = heir.adultFace ? heir.adultFace : ((heir.sex == 1) ? 14 : 17);
        newNpc.hairModel          = heir.adultHair ? heir.adultHair : ((heir.sex == 1) ? 16 : 20);
        newNpc.hairColor          = heir.baseHairColor;
        newNpc.eyeColor           = heir.eyeColor;
        newNpc.skinColor          = heir.skinColor;
        newNpc.parentASlot        = (heir.parentASlot >= 0) ? static_cast<uint16_t>(heir.parentASlot) : 0;
        newNpc.parentBSlot        = (heir.parentBSlot >= 0) ? static_cast<uint16_t>(heir.parentBSlot) : 0;
        newNpc.parentAType        = heir.parentACharType;
        newNpc.parentBType        = heir.parentBCharType;
        newNpc.messageType        = LifeSimDialogue::PickNativeMessageType(heir.personality, heir.sex, 1);
        newNpc.voiceType          = heir.adultVoice ? heir.adultVoice : ((heir.sex == 1) ? 77 : 80);

        const uint16_t modelIdx = (heir.sex == 2) ? 609 : 608;
        m_villagers[storySlot] = heir;
        mem.QueueLive3DStorySwap(storySlot, storyCharType, newNpc, modelIdx, oldHeirSlot, oldHeirCharType, leftBuriableBody);

        char msg[320];
        snprintf(msg, sizeof(msg),
                 "%s passed away peacefully of old age! Their child %s %s and stepped into %s's role to carry on their legacy!",
                 departingName.c_str(), heir.name.c_str(),
                 wasYoungChild ? "grew up into an Adult" : "stepped forward",
                 departingName.c_str());
        RecordChronicle(msg, true, "A Child Carried On the Legacy!");
        DQB2Log::Write("StorySuccession: %s (slot=%u, ct=%u) replaced by child heir %s (oldSlot=%u, oldCt=%u).",
                       departingName.c_str(), storySlot, static_cast<unsigned>(storyCharType),
                       heir.name.c_str(), oldHeirSlot, static_cast<unsigned>(oldHeirCharType));
        return true;
    }

    // CASE 2: No living child -> a brand-new Adult newcomer moves into town to take over their role!
    // Cultural weighting (~75% reflects the local island's clothes, profession & origin; ~25% outside traveler variety!)
    static const char* kFurrowOrigins[] = {
        "a neighboring hillside farmstead",
        "a sunlit valley orchard nearby",
        "a quiet riverside mill-town",
        "a green pasture hamlet across the ridge",
        "a mossy woodland farm",
        "a sleepy barley village to the south"
    };
    static const char* kKhrumbulOrigins[] = {
        "a sun-baked quarry camp in the dunes",
        "a bustling oasis caravan",
        "a copper-mining outpost to the west",
        "a lively desert tavern crossroads",
        "a canyon trading post"
    };
    static const char* kMoonbrookeOrigins[] = {
        "a snow-dusted highland garrison",
        "a southern border keep",
        "a quiet abbey in the frosty hills",
        "a royal watchtower along the cliffs",
        "a stone-walled frontier citadel"
    };
    static const char* kTravelerOrigins[] = {
        "a sunlit coastal village across the sea",
        "a quiet mountain valley to the east",
        "a bustling river-town to the south",
        "a distant island harbor",
        "a lively market port far away",
        "a warm southern trading post"
    };
    static constexpr uint16_t kNewcomerHairPalette[] = {
        802, 803, 804, 805, 806, 807, 809, 811, 812, 813, 816, 821, 822, 823, 825, 830, 836, 845
    };
    static constexpr uint16_t kNewcomerEyePalette[] = {
        848, 849, 850, 852, 853, 856, 860, 864, 868, 872, 876, 882, 892
    };
    static constexpr uint16_t kNewcomerSkinPalette[] = {
        134, 135, 136, 137, 142, 143, 144, 150, 151, 152
    };

    std::uniform_int_distribution<int> coin(0, 1);
    std::uniform_int_distribution<int> pct(1, 100);
    std::uniform_int_distribution<int> persDist(0, static_cast<int>(LifeSimDialogue::Personality::COUNT) - 1);
    std::uniform_int_distribution<size_t> hairDist(0, (sizeof(kNewcomerHairPalette) / sizeof(kNewcomerHairPalette[0])) - 1);
    std::uniform_int_distribution<size_t> eyeDist(0, (sizeof(kNewcomerEyePalette) / sizeof(kNewcomerEyePalette[0])) - 1);
    std::uniform_int_distribution<size_t> skinDist(0, (sizeof(kNewcomerSkinPalette) / sizeof(kNewcomerSkinPalette[0])) - 1);

    const uint8_t     newSex   = coin(m_rng) ? 1 : 2;
    const std::string newName  = GenerateChildName(newSex);
    const uint16_t    newHairC = kNewcomerHairPalette[hairDist(m_rng)];
    const uint16_t    newEyeC  = kNewcomerEyePalette[eyeDist(m_rng)];
    const uint16_t    newSkinC = kNewcomerSkinPalette[skinDist(m_rng)];

    const bool localCulture = (pct(m_rng) <= 78); // More often than not (~78%), match the island's clothes & culture!
    auto pickStr = [&](const char* const* arr, size_t n) -> std::string {
        std::uniform_int_distribution<size_t> d(0, n - 1);
        return arr[d(m_rng)];
    };

    using PG = LifeSimDialogue::ProfessionGroup;
    std::vector<PG> culturalGroups;
    std::string origin;
    std::string culturalCalling;
    const bool isPastoralIsland = (storyIsland == 2 || (storyIsland == 1 && storyPlace == 1));
    const bool isDesertIsland   = (storyIsland == 3 || (storyIsland == 1 && storyPlace == 2));
    const bool isCastleIsland   = (storyIsland == 4 || (storyIsland == 1 && storyPlace == 3));

    if (localCulture && isPastoralIsland) {
        // Furrowfield / Green Gardens: rustic Farmer overalls & humble village clothes + pastoral background!
        culturalGroups = { PG::Farmer, PG::Farmer, PG::Farmer, PG::Villager, PG::Villager };
        origin = pickStr(kFurrowOrigins, sizeof(kFurrowOrigins) / sizeof(kFurrowOrigins[0]));
        static const char* kCalls[] = { "Farmer", "Farmhand", "Baker", "Herbalist", "Miller", "Villager" };
        culturalCalling = pickStr(kCalls, sizeof(kCalls) / sizeof(kCalls[0]));
    } else if (localCulture && isDesertIsland) {
        // Khrumbul-Dun / Scarlet Sands: desert tavern, merchant, mining & performer culture!
        culturalGroups = { PG::Merchant, PG::Merchant, PG::Bartender, PG::Entertainer, PG::Villager };
        origin = pickStr(kKhrumbulOrigins, sizeof(kKhrumbulOrigins) / sizeof(kKhrumbulOrigins[0]));
        static const char* kCalls[] = { "Miner", "Merchant", "Tavernkeeper", "Smith", "Performer" };
        culturalCalling = pickStr(kCalls, sizeof(kCalls) / sizeof(kCalls[0]));
    } else if (localCulture && isCastleIsland) {
        // Moonbrooke / Cerulean Steppe: knights, guards, healers, clerics & court bards!
        culturalGroups = { PG::Soldier, PG::Soldier, PG::Soldier, PG::Cleric, PG::Entertainer, PG::Villager };
        origin = pickStr(kMoonbrookeOrigins, sizeof(kMoonbrookeOrigins) / sizeof(kMoonbrookeOrigins[0]));
        static const char* kCalls[] = { "Soldier", "Guard", "Healer", "Cleric", "Squire", "Bard" };
        culturalCalling = pickStr(kCalls, sizeof(kCalls) / sizeof(kCalls[0]));
    } else {
        // ~22% traveler from farther afield (gives natural variety across islands!)
        culturalGroups = { PG::Villager, PG::Farmer, PG::Merchant, PG::Entertainer, PG::Soldier, PG::Cleric };
        origin = pickStr(kTravelerOrigins, sizeof(kTravelerOrigins) / sizeof(kTravelerOrigins[0]));
    }

    const AdultArchetype* pool = (newSex == 1) ? kMaleAdults : kFemaleAdults;
    const size_t poolCount = (newSex == 1)
        ? (sizeof(kMaleAdults) / sizeof(kMaleAdults[0]))
        : (sizeof(kFemaleAdults) / sizeof(kFemaleAdults[0]));
    std::vector<const AdultArchetype*> candidates;
    for (size_t i = 0; i < poolCount; ++i) {
        if (!isDesertIsland && pool[i].job == 9) continue; // Keep bunny dancers native to Khrumbul-Dun/Scarlet Sands unless traveler
        for (PG g : culturalGroups) {
            if (pool[i].group == g) candidates.push_back(&pool[i]);
        }
    }
    const AdultArchetype* chosenArch = &pool[0];
    if (!candidates.empty()) {
        std::uniform_int_distribution<size_t> cd(0, candidates.size() - 1);
        chosenArch = candidates[cd(m_rng)];
    }

    VillagerRecord newcomer;
    newcomer.slot                = storySlot;
    newcomer.charType            = storyCharType;
    newcomer.isStory             = true;
    newcomer.isStoryReplaced     = true;
    newcomer.isStoryNewcomer     = true;
    newcomer.storyRoleLegacy     = departingName;
    newcomer.newcomerOrigin      = origin;
    newcomer.name                = newName;
    newcomer.sex                 = newSex;
    newcomer.island              = storyIsland;
    newcomer.place               = storyPlace;
    newcomer.job                 = storyJob;
    newcomer.stage               = LifeStage::Adult;
    newcomer.ageDays             = m_childDays;
    newcomer.elderLifespanDays   = 0;
    newcomer.stageElapsedSeconds = 0.0f;
    newcomer.generation          = departingGen + 1;
    newcomer.personality         = static_cast<LifeSimDialogue::Personality>(persDist(m_rng));
    newcomer.baseHairColor       = newHairC;
    newcomer.skinColor           = newSkinC;
    newcomer.eyeColor            = newEyeC;
    newcomer.birthDay            = m_currentDay - m_childDays;
    newcomer.isAlive             = true;
    AssignAdultAndElderDestiny(newcomer, chosenArch->job, chosenArch->charType, legacyOriginName,
                               chosenArch->job, chosenArch->charType, legacyOriginName);
    // Lock in our exact culturally-matched clothes, profession, face, & matching headwear/hairstyle!
    newcomer.adultCharType       = chosenArch->charType;
    newcomer.adultJob            = chosenArch->job;
    newcomer.adultBody           = chosenArch->body;
    newcomer.adultVoice          = chosenArch->voice;
    newcomer.adultFace           = PickRandomAdultFace(newSex);
    newcomer.adultHair           = PickHairForJobAndBody(newSex, newcomer.adultJob, newcomer.adultBody);
    newcomer.liveBody            = newcomer.adultBody;
    newcomer.liveFace            = newcomer.adultFace;
    newcomer.liveHair            = newcomer.adultHair;
    if (!culturalCalling.empty()) newcomer.callingTitle = culturalCalling;
    newcomer.callingSummary      = "Moved here from " + origin;
    AddNpcMemory(newcomer, departingName, 1,
                 "Moved here from " + origin + " to help carry on " + departingName + "'s role in town!");
    EnsureGiftProfile(newcomer);
    EnsureDesiredMaxChildren(newcomer);

    DQB2Mem::NpcSnapshot newNpc = baseNpc;
    newNpc.slot               = storySlot;
    newNpc.charType           = storyCharType;
    newNpc.name               = newcomer.name;
    newNpc.useCustomName      = true;
    newNpc.appearanceUnlocked = true;
    newNpc.sex                = newSex;
    newNpc.bodyModel          = newcomer.adultBody ? newcomer.adultBody : ((newSex == 1) ? 75 : 87);
    newNpc.faceModel          = newcomer.adultFace;
    newNpc.hairModel          = newcomer.adultHair;
    newNpc.hairColor          = newHairC;
    newNpc.eyeColor           = newEyeC;
    newNpc.skinColor          = newSkinC;
    newNpc.parentASlot        = 0;
    newNpc.parentBSlot        = 0;
    newNpc.parentAType        = 0;
    newNpc.parentBType        = 0;
    newNpc.messageType        = LifeSimDialogue::PickNativeMessageType(newcomer.personality, newSex, 1);
    newNpc.voiceType          = newcomer.adultVoice ? newcomer.adultVoice : ((newSex == 1) ? 77 : 80);

    const uint16_t modelIdx = (newSex == 2) ? 609 : 608;
    m_villagers[storySlot] = newcomer;
    mem.QueueLive3DStorySwap(storySlot, storyCharType, newNpc, modelIdx, 0, 0, leftBuriableBody);

    char msg[320];
    snprintf(msg, sizeof(msg),
             "%s passed away peacefully of old age! A newcomer named %s just moved here from %s to take over %s's role in town!",
             departingName.c_str(), newName.c_str(), origin.c_str(), departingName.c_str());
    RecordChronicle(msg, true, "New Villager Moved In!");
    DQB2Log::Write("StorySuccession: %s (slot=%u, ct=%u) had no living child -> replaced by newcomer %s (sex=%u, from '%s').",
                   departingName.c_str(), storySlot, static_cast<unsigned>(storyCharType),
                   newName.c_str(), static_cast<unsigned>(newSex), origin.c_str());
    return true;
}

int VillagerLifeSimMod::RollElderLifespanDays() {
    int lo = (std::max)(1, (std::min)(m_elderMinDays, m_elderMaxDays));
    int hi = (std::max)(lo, (std::max)(m_elderMinDays, m_elderMaxDays));
    std::uniform_int_distribution<int> dist(lo, hi);
    return dist(m_rng);
}

void VillagerLifeSimMod::ProcessAging(DQB2Mem::MemoryBridge& mem) {
    const uint8_t curIsland = mem.GetSnapshot().currentIsland;
    std::vector<uint32_t> toPass;
    std::vector<uint32_t> storyToSucceed;

    auto applyStageChange = [&](VillagerRecord& v, LifeStage newStage) {
        v.stageElapsedSeconds = 0.0f;
        if (v.island == curIsland) {
            TransformVillagerStageLive(mem, v, newStage);
        } else if (v.isStory) {
            v.stage = newStage;
            DQB2Mem::NpcSnapshot newNpc;
            if (mem.ReadNpc(v.slot, newNpc)) {
                newNpc.name = v.name;
                newNpc.useCustomName = true;
                newNpc.appearanceUnlocked = true;
                newNpc.sex = v.sex;
                newNpc.skinColor = v.skinColor;
                newNpc.eyeColor  = v.eyeColor;
                uint16_t modelIdx = (v.sex == 2) ? 609 : 608;
                if (newStage == LifeStage::Elder) {
                    uint16_t origBody = v.adultBody, origHair = v.adultHair;
                    if (!v.isStoryReplaced) GetStoryOriginalParts(v.charType, v.sex, origBody, origHair);
                    newNpc.bodyModel = origBody ? origBody : ((v.sex == 1) ? 75 : 87);
                    newNpc.faceModel = (v.sex == 1) ? 24 : 25;
                    newNpc.hairModel = origHair ? origHair : ((v.sex == 1) ? 16 : 20);
                    newNpc.hairColor = (v.slot % 2 == 0) ? kElderSilverHair : kElderGrayHair;
                } else {
                    newNpc.bodyModel = v.adultBody ? v.adultBody : ((v.sex == 1) ? 75 : 87);
                    newNpc.faceModel = v.adultFace ? v.adultFace : ((v.sex == 1) ? 14 : 17);
                    newNpc.hairModel = v.adultHair ? v.adultHair : ((v.sex == 1) ? 16 : 20);
                    newNpc.hairColor = v.baseHairColor;
                }
                mem.WriteStoryNpcAppearance(newNpc, modelIdx);
            }
        } else {
            // Villager is on a different island right now: update their saved NpcRecord cleanly without spawning on curIsland
            v.stage = newStage;
            DQB2Mem::NpcSnapshot newNpc;
            if (BuildStageSnapshot(mem, v, newNpc)) {
                v.charType = newNpc.charType;
                v.job      = newNpc.job;
                mem.WriteNpcFields(newNpc, true);
            }
        }
    };

    for (auto& kv : m_villagers) {
        VillagerRecord& v = kv.second;
        if (!v.isAlive) continue;
        if (!IsStoryAgingEligible(v)) continue;
        if (mem.HasPendingTransform(v.slot)) continue;

        v.ageDays++;

        if (v.stage == LifeStage::Child && v.ageDays >= m_childDays) {
            v.ageDays = m_childDays;
            v.elderLifespanDays = 0;
            applyStageChange(v, LifeStage::Adult);
            char msg[256];
            snprintf(msg, sizeof(msg), "%s grew up into an Adult %s! (Day %d)",
                     v.name.c_str(), DQB2Mem::MemoryBridge::GetJobName(v.adultJob), m_currentDay);
            RecordChronicle(msg, true, "Villager Grew Up!");
        } else if (v.stage == LifeStage::Adult && v.ageDays >= (m_childDays + m_adultDays)) {
            v.ageDays = m_childDays + m_adultDays;
            v.elderLifespanDays = RollElderLifespanDays();
            applyStageChange(v, LifeStage::Elder);
            RecordChronicle(FormatElderTransitionMsg(v.name, v.sex, v.elderJob), true, "Golden Years");
        } else if (m_enableElderDeath && v.stage == LifeStage::Elder && v.island == curIsland) {
            int lo = (std::max)(1, (std::min)(m_elderMinDays, m_elderMaxDays));
            int hi = (std::max)(lo, (std::max)(m_elderMinDays, m_elderMaxDays));
            if (v.elderLifespanDays < lo || v.elderLifespanDays > hi) {
                v.elderLifespanDays = RollElderLifespanDays();
            }
            if (v.ageDays >= (m_childDays + m_adultDays + v.elderLifespanDays)) {
                if (v.isStory) storyToSucceed.push_back(v.slot);
                else           toPass.push_back(v.slot);
            }
        }
    }

    for (uint32_t slot : toPass) {
        auto it = m_villagers.find(slot);
        if (it == m_villagers.end()) continue;
        PassAwayIntoCorpse(mem, it->second);
    }
    for (uint32_t slot : storyToSucceed) {
        auto it = m_villagers.find(slot);
        if (it == m_villagers.end()) continue;
        SucceedStoryNpcOnPassing(mem, it->second);
    }
}

void VillagerLifeSimMod::ProcessRelationships(DQB2Mem::MemoryBridge& mem) {
    // 1) Daily organic NPC-to-NPC friendships, rivalries, memories & storylines across all living neighbors!
    std::map<uint8_t, std::vector<uint32_t>> byIsland;
    for (const auto& kv : m_villagers) {
        const auto& v = kv.second;
        if (!v.isAlive || v.stage == LifeStage::Deceased || v.stage == LifeStage::Passed) continue;
        byIsland[v.island].push_back(v.slot);
    }
    for (auto& ikv : byIsland) {
        auto& slots = ikv.second;
        if (slots.size() < 2) continue;
        std::shuffle(slots.begin(), slots.end(), m_rng);
        const std::string islName = DQB2Mem::MemoryBridge::GetIslandName(ikv.first);
        const size_t interactions = (std::min)(slots.size() / 2, static_cast<size_t>(4));
        for (size_t k = 0; k < interactions; ++k) {
            auto& a = m_villagers[slots[k * 2]];
            auto& b = m_villagers[slots[k * 2 + 1]];
            int curScore = 0;
            for (const auto& r : a.npcRelations) {
                if (r.otherSlot == b.slot) { curScore = r.score; break; }
            }
            const bool romPossible = (a.stage == LifeStage::Adult && b.stage == LifeStage::Adult &&
                                      a.sex != b.sex && !AreDirectlyRelated(a, b) &&
                                      !a.isMarriedToBuilder && !b.isMarriedToBuilder &&
                                      (m_allowStoryNpcCouples || (!a.isStory && !b.isStory)) &&
                                      (a.partnerSlot < 0 || a.partnerSlot == static_cast<int>(b.slot)) &&
                                      (b.partnerSlot < 0 || b.partnerSlot == static_cast<int>(a.slot)));
            auto beat = LifeSimRelations::GenerateNpcInteractionBeat(
                a.name, a.personality, LifeSimDialogue::ClassifyParentProfession(a.job, a.charType, a.name),
                GetEffectiveSocialClass(a), GetEffectiveCallingTitle(a), DetectMonsterKind(a.charType, a.job, a.name) != MonsterKind::None,
                b.name, b.personality, LifeSimDialogue::ClassifyParentProfession(b.job, b.charType, b.name),
                GetEffectiveSocialClass(b), GetEffectiveCallingTitle(b), DetectMonsterKind(b.charType, b.job, b.name) != MonsterKind::None,
                romPossible, curScore, islName, m_rng);
            AdjustNpcPairRelation(a, b, beat.delta, beat.reasonA, beat.reasonB, beat.memoryA, beat.memoryB);
        }
    }

    // 2) Unmarried opposite-sex Adults developing romance organically (~3-5 in-game days)
    //    driven by their actual relationship score, shared memories, proximity, AND a touch of randomness!
    std::vector<uint32_t> singles;
    for (const auto& kv : m_villagers) {
        const auto& v = kv.second;
        if (!v.isAlive) continue;
        if (!m_allowStoryNpcCouples && v.isStory) continue;
        if (v.stage != LifeStage::Adult) continue;
        if (v.partnerSlot >= 0 || v.isMarriedToBuilder) continue;
        singles.push_back(v.slot);
    }

    std::uniform_int_distribution<int> gainDist(10, 22);
    std::uniform_int_distribution<int> pct100(1, 100);

    for (size_t i = 0; i < singles.size(); ++i) {
        auto& a = m_villagers[singles[i]];
        if (a.partnerSlot >= 0 || a.isMarriedToBuilder) continue;

        for (size_t j = i + 1; j < singles.size(); ++j) {
            auto& b = m_villagers[singles[j]];
            if (b.partnerSlot >= 0 || b.isMarriedToBuilder) continue;
            if (a.island != b.island) continue;
            if (IsTutorialBeachRomancePaused(a.island)) continue;
            if (a.sex == b.sex) continue; // NPC-to-NPC romance stays opposite-sex (same-sex is Player-only!)
            if (AreDirectlyRelated(a, b)) continue;

            // Check their REAL relationship score and shared memories!
            int relScore = 0;
            for (const auto& r : a.npcRelations) {
                if (r.otherSlot == b.slot || r.otherName == b.name) { relScore = r.score; break; }
            }
            int posMems = 0, negMems = 0;
            for (const auto& m : a.memories) {
                if (m.otherName == b.name) {
                    if (m.sentiment > 0) posMems++;
                    else if (m.sentiment < 0) negMems++;
                }
            }
            // Respect organic dislikes & rivalries! Rivals won't spontaneously fall in love!
            if (relScore <= -10 || negMems > posMems + 1) continue;

            // Even if they haven't been standing side-by-side, occasional random daily moments let sparks develop!
            if (pct100(m_rng) <= 35) {
                const std::string islName = DQB2Mem::MemoryBridge::GetIslandName(a.island);
                auto beat = LifeSimRelations::GenerateNpcInteractionBeat(
                    a.name, a.personality, LifeSimDialogue::ClassifyParentProfession(a.job, a.charType, a.name),
                    GetEffectiveSocialClass(a), GetEffectiveCallingTitle(a), DetectMonsterKind(a.charType, a.job, a.name) != MonsterKind::None,
                    b.name, b.personality, LifeSimDialogue::ClassifyParentProfession(b.job, b.charType, b.name),
                    GetEffectiveSocialClass(b), GetEffectiveCallingTitle(b), DetectMonsterKind(b.charType, b.job, b.name) != MonsterKind::None,
                    true, relScore, islName, m_rng);
                AdjustNpcPairRelation(a, b, beat.delta, beat.reasonA, beat.reasonB, beat.memoryA, beat.memoryB);
                for (const auto& r : a.npcRelations) {
                    if (r.otherSlot == b.slot || r.otherName == b.name) { relScore = r.score; break; }
                }
                if (beat.delta > 0) posMems++;
                if (relScore <= -10) continue;
            }

            uint32_t key = MakePairKey(a.slot, b.slot);
            int gain = gainDist(m_rng);
            if (relScore >= 20) gain += 8;
            if (relScore >= 45) gain += 10;
            if (posMems >= 1)   gain += (std::min)(10, posMems * 5);
            if (a.place != 0 && a.place == b.place) gain += 6;

            DQB2Mem::NpcSnapshot snapA, snapB;
            if (mem.ReadNpc(a.slot, snapA) && mem.ReadNpc(b.slot, snapB)) {
                float dx = snapA.x - snapB.x;
                float dz = snapA.z - snapB.z;
                if (dx * dx + dz * dz < 400.0f) gain += 8;
            }
            // Occasional spontaneous spark even when not standing right next to each other
            if (pct100(m_rng) <= 15) gain += 10;

            m_pairAffinity[key] += gain;
            // Require at least m_minRomanceDays full in-game days of knowing each other (default 4d -> ~4-6d organic pace!)
            const int daysSinceMet = (std::max)(0, m_currentDay - (std::max)(a.firstMetDay, b.firstMetDay));
            const bool readyToPair = (daysSinceMet >= m_minRomanceDays) &&
                                     ((m_pairAffinity[key] >= 100 && relScore >= 35) ||
                                      (relScore >= 75 && posMems >= 3));
            if (readyToPair) {
                a.partnerSlot  = static_cast<int>(b.slot);
                b.partnerSlot  = static_cast<int>(a.slot);
                a.partneredDay = m_currentDay;
                b.partneredDay = m_currentDay;
                AdjustNpcPairRelation(a, b, 20,
                                      "Fell deeply in love and became partners",
                                      "Fell deeply in love and became partners",
                                      "Confessed feelings to " + b.name + " and became partners!",
                                      "Confessed feelings to " + a.name + " and became partners!");
                char msg[256];
                snprintf(msg, sizeof(msg), "%s and %s fell in love on %s!",
                         a.name.c_str(), b.name.c_str(),
                         DQB2Mem::MemoryBridge::GetIslandName(a.island));
                RecordChronicle(msg, true, "New Couple!");
                break;
            }
        }
    }
}

void VillagerLifeSimMod::ProcessBirths(DQB2Mem::MemoryBridge& mem) {
    std::map<uint32_t, bool> processedPairs;
    std::uniform_int_distribution<int> pctDist(1, 100);

    for (auto& kv : m_villagers) {
        VillagerRecord& a = kv.second;
        if (!a.isAlive || a.partnerSlot < 0 || a.isMarriedToBuilder) continue;
        auto pit = m_villagers.find(static_cast<uint32_t>(a.partnerSlot));
        if (pit == m_villagers.end()) {
            a.partnerSlot = -1;
            continue;
        }
        VillagerRecord& b = pit->second;

        uint32_t key = MakePairKey(a.slot, b.slot);
        if (processedPairs[key]) continue;
        processedPairs[key] = true;

        if (a.stage != LifeStage::Adult || b.stage != LifeStage::Adult || b.isMarriedToBuilder) continue;
        if (a.island != b.island || a.island == 0) continue;
        if (IsTutorialBeachRomancePaused(a.island)) continue;
        if (m_birthChancePct <= 0) continue;
        if (CountNpcTotalChildren(a) >= GetNpcEffectiveMaxChildren(a) || CountNpcTotalChildren(b) >= GetNpcEffectiveMaxChildren(b)) continue;
        if (GetNpcChildCooldownDaysLeft(a) > 0 || GetNpcChildCooldownDaysLeft(b) > 0) continue;
        if (mem.CountResidentsOnIsland(a.island) >= m_maxResidentsPerIsland) continue;

        // Require a warm loving relationship (not feuding) AND at least m_npcChildWaitDays full in-game days together!
        int relScore = 40;
        for (const auto& r : a.npcRelations) {
            if (r.otherSlot == b.slot || r.otherName == b.name) { relScore = r.score; break; }
        }
        if (relScore < 10) continue;

        int pDay = (a.partneredDay > 0) ? a.partneredDay : ((b.partneredDay > 0) ? b.partneredDay : -1);
        if (pDay <= 0) {
            // Stamp missing partneredDay cleanly instead of letting a brand-new couple bypass the wait!
            a.partneredDay = m_currentDay;
            b.partneredDay = m_currentDay;
            continue;
        }
        const int daysTogether = (std::max)(0, m_currentDay - pDay);
        if (daysTogether < m_npcChildWaitDays) continue;

        // Lively 2-day family cadence: 60% base daily chance boosted by strong love & any extra days waiting!
        int effChance = m_birthChancePct;
        if (relScore >= 70) effChance += 15;
        else if (relScore >= 45) effChance += 5;
        int lastAnyChild = (std::max)(a.lastChildDay, b.lastChildDay);
        int extraWaitDays = (lastAnyChild > -900)
            ? (std::max)(0, (m_currentDay - lastAnyChild) - m_birthCooldownDays)
            : (std::max)(0, daysTogether - m_npcChildWaitDays);
        if (extraWaitDays >= 1) effChance += (std::min)(30, extraWaitDays * 10);
        if (effChance > 95) effChance = 95;

        if (pctDist(m_rng) <= effChance) {
            SpawnChildForCouple(mem, a, b);
        }
    }
}

bool VillagerLifeSimMod::SpawnChildForCouple(
    DQB2Mem::MemoryBridge& mem,
    VillagerRecord& parentA,
    VillagerRecord& parentB,
    const std::string& customName,
    bool useMidpointCoords) {
    if (!mem.HasNpcTable()) return false;
    // Strictly Adult ONLY — Children, Elders, and Deceased can NEVER have children!
    if (!parentA.isAlive || !parentB.isAlive ||
        parentA.stage != LifeStage::Adult || parentB.stage != LifeStage::Adult) {
        return false;
    }
    // Enforce each NPC's personal max children goal (3-5) AND 2-day child cooldown!
    if (CountNpcTotalChildren(parentA) >= GetNpcEffectiveMaxChildren(parentA) ||
        CountNpcTotalChildren(parentB) >= GetNpcEffectiveMaxChildren(parentB)) {
        return false;
    }
    if (GetNpcChildCooldownDaysLeft(parentA) > 0 || GetNpcChildCooldownDaysLeft(parentB) > 0) {
        return false;
    }

    int islandCount = mem.CountResidentsOnIsland(parentA.island);
    if (islandCount >= m_maxResidentsPerIsland) {
        char capMsg[140];
        snprintf(capMsg, sizeof(capMsg), "Island reached the %d-resident cap; waiting for space before new births.", m_maxResidentsPerIsland);
        RecordChronicle(capMsg, false);
        return false;
    }

    if (!mem.HasFreeChildCharType(parentA.island)) {
        return false;
    }

    int emptySlot = mem.FindEmptyGenericSlot();
    if (emptySlot < 0) {
        DQB2Log::Write("LifeSim: No empty generic resident slots left (1024..1375).");
        return false;
    }

    uint8_t tmpl[DQB2Mem::kNpcStride] = {};
    int tmplSlot = mem.FindTemplateHumanSlot(parentA.island);
    if (tmplSlot >= 0) {
        mem.ReadRawNpc(static_cast<uint32_t>(tmplSlot), tmpl, sizeof(tmpl));
    } else {
        mem.ReadRawNpc(parentA.slot, tmpl, sizeof(tmpl));
    }
    if (!mem.WriteRawNpc(static_cast<uint32_t>(emptySlot), tmpl, sizeof(tmpl))) {
        return false;
    }

    std::uniform_int_distribution<int> coin(0, 1);
    std::uniform_int_distribution<int> pct(1, 100);

    uint8_t childSex = coin(m_rng) ? 1 : 2; // True 50/50 boy (1) or girl (2)!
    uint16_t childCharType = mem.PickUniqueHumanCharType(0, childSex, (childSex == 1) ? 718 : 719, parentA.island);
    if (childCharType == 0) {
        mem.RetireNpcSlot(static_cast<uint32_t>(emptySlot));
        return false;
    }
    auto childPersonality = PickGeneticPersonality(
        parentA.charType, parentA.job, parentA.name,
        parentB.charType, parentB.job, parentB.name,
        parentA.personality, parentB.personality, true, m_rng);
    std::string childName = customName.empty() ? GenerateChildName(childSex) : customName;

    // Detect direct Monster parents OR ancestral Magus lineage (Gen 3+!)
    const MonsterKind mkA = DetectMonsterKind(parentA.charType, parentA.job, parentA.name);
    const MonsterKind mkB = DetectMonsterKind(parentB.charType, parentB.job, parentB.name);
    const bool hasMagusParent = (mkA == MonsterKind::Magus || mkB == MonsterKind::Magus);
    const bool hasWormParent  = (mkA == MonsterKind::Worm  || mkB == MonsterKind::Worm);
    const bool hasOtherMon    = (mkA == MonsterKind::Other || mkB == MonsterKind::Other);
    const bool hasAncestralMagus = (!hasMagusParent &&
        (parentA.monsterHeritage.find("Magus") != std::string::npos ||
         parentB.monsterHeritage.find("Magus") != std::string::npos));

    std::string childMonsterHeritage;
    if (hasMagusParent)             childMonsterHeritage = "Half-Magus";
    else if (hasWormParent)         childMonsterHeritage = "Earthworm-Blessed";
    else if (hasOtherMon)           childMonsterHeritage = "Monster-Touched";
    else if (hasAncestralMagus && pct(m_rng) <= 55) childMonsterHeritage = "Magus-Touched Lineage";

    // Collect living/remembered grandparents for ~15% Gen 3+ Grandparent Throwback genetics!
    struct GrandparentInfo { std::string title; uint16_t hair = 806; uint16_t eye = 848; };
    std::vector<GrandparentInfo> grandparents;
    auto collectGp = [&](const VillagerRecord& par) {
        auto addGpSlot = [&](int gpSlot, const std::string& gpName) {
            if (gpSlot == 0) {
                const auto& bgs = mem.GetSnapshot();
                uint8_t bs = GetEffectiveBuilderSex(mem);
                std::string t = std::string(bs == 1 ? "Grandpa " : "Grandma ") + (bgs.builderName.empty() ? "Builder" : bgs.builderName);
                grandparents.push_back({ t, bgs.builderHairColor, bgs.builderEyeColor });
                return;
            }
            if (gpSlot > 0) {
                auto git = m_villagers.find(static_cast<uint32_t>(gpSlot));
                if (git != m_villagers.end()) {
                    std::string t = std::string(git->second.sex == 1 ? "Grandpa " : "Grandma ") + git->second.name;
                    grandparents.push_back({ t, git->second.baseHairColor, git->second.eyeColor });
                    return;
                }
            }
            if (!gpName.empty()) {
                for (auto mit = m_memorial.rbegin(); mit != m_memorial.rend(); ++mit) {
                    if (mit->name == gpName) {
                        std::string t = std::string(mit->sex == 1 ? "Grandpa " : "Grandma ") + mit->name;
                        grandparents.push_back({ t, mit->baseHairColor, mit->eyeColor });
                        return;
                    }
                }
            }
        };
        if (par.parentASlot >= 0 || !par.parentAName.empty()) addGpSlot(par.parentASlot, par.parentAName);
        if (par.parentBSlot >= 0 || !par.parentBName.empty()) addGpSlot(par.parentBSlot, par.parentBName);
    };
    collectGp(parentA);
    collectGp(parentB);

    // Rich genetics for NPC couples: Monster-Touched Magus traits, Grandparent Throwback, or A/B/RGB Blend!
    static constexpr uint16_t kMagusHairPool[] = { 829, 830, 831, 833, 834, 835 }; // Periwinkle, Indigo, Lilac, Plum
    static constexpr uint16_t kMagusEyePool[]  = { 882, 883, 858, 868 };           // Violet, Plum, Glowing Gold, Mystical Aqua
    static constexpr uint16_t kWormHairPool[]  = { 814, 817, 818, 837 };           // Sage, Moss, Leaf Green, Warm Rose
    static constexpr uint16_t kWormEyePool[]   = { 864, 865, 892 };                // Emerald, Forest, Warm Amber

    int hairRoll = pct(m_rng);
    int eyeRoll  = pct(m_rng);
    int skinRoll = pct(m_rng);

    uint16_t childHairColor = 0;
    std::string hairSrc;
    if (hasMagusParent && hairRoll <= 42) {
        const VillagerRecord& magusP = (mkA == MonsterKind::Magus) ? parentA : parentB;
        std::uniform_int_distribution<size_t> md(0, (sizeof(kMagusHairPool) / sizeof(kMagusHairPool[0])) - 1);
        childHairColor = kMagusHairPool[md(m_rng)];
        hairSrc = magusP.name + "'s mystical " + DescribeHairColor(childHairColor) + " hair";
    } else if (hasWormParent && hairRoll <= 40) {
        const VillagerRecord& wormP = (mkA == MonsterKind::Worm) ? parentA : parentB;
        std::uniform_int_distribution<size_t> wd(0, (sizeof(kWormHairPool) / sizeof(kWormHairPool[0])) - 1);
        childHairColor = kWormHairPool[wd(m_rng)];
        hairSrc = wormP.name + "'s earthy " + DescribeHairColor(childHairColor) + " hair";
    } else if (!grandparents.empty() && hairRoll <= 15) {
        std::uniform_int_distribution<size_t> gd(0, grandparents.size() - 1);
        const auto& gp = grandparents[gd(m_rng)];
        childHairColor = gp.hair;
        hairSrc = gp.title + "'s " + DescribeHairColor(childHairColor) + " hair";
    } else if (hairRoll <= 42) {
        childHairColor = parentA.baseHairColor;
        hairSrc = parentA.name + "'s " + DescribeHairColor(childHairColor) + " hair";
    } else if (hairRoll <= 78) {
        childHairColor = parentB.baseHairColor;
        hairSrc = parentB.name + "'s " + DescribeHairColor(childHairColor) + " hair";
    } else {
        childHairColor = BlendHairColor(parentA.baseHairColor, parentB.baseHairColor);
        hairSrc = std::string("blended ") + DescribeHairColor(childHairColor) + " hair";
    }

    uint16_t childEyeColor = 0;
    std::string eyeSrc;
    if (hasMagusParent && eyeRoll <= 42) {
        const VillagerRecord& magusP = (mkA == MonsterKind::Magus) ? parentA : parentB;
        std::uniform_int_distribution<size_t> md(0, (sizeof(kMagusEyePool) / sizeof(kMagusEyePool[0])) - 1);
        childEyeColor = kMagusEyePool[md(m_rng)];
        eyeSrc = magusP.name + "'s luminous " + DescribeEyeColor(childEyeColor) + " eyes";
    } else if (hasWormParent && eyeRoll <= 38) {
        const VillagerRecord& wormP = (mkA == MonsterKind::Worm) ? parentA : parentB;
        std::uniform_int_distribution<size_t> wd(0, (sizeof(kWormEyePool) / sizeof(kWormEyePool[0])) - 1);
        childEyeColor = kWormEyePool[wd(m_rng)];
        eyeSrc = wormP.name + "'s bright " + DescribeEyeColor(childEyeColor) + " eyes";
    } else if (hasAncestralMagus && eyeRoll <= 20) {
        std::uniform_int_distribution<size_t> md(0, (sizeof(kMagusEyePool) / sizeof(kMagusEyePool[0])) - 1);
        childEyeColor = kMagusEyePool[md(m_rng)];
        eyeSrc = std::string("ancestral Magus ") + DescribeEyeColor(childEyeColor) + " eyes";
    } else if (!grandparents.empty() && eyeRoll <= 15) {
        std::uniform_int_distribution<size_t> gd(0, grandparents.size() - 1);
        const auto& gp = grandparents[gd(m_rng)];
        childEyeColor = gp.eye;
        eyeSrc = gp.title + "'s " + DescribeEyeColor(childEyeColor) + " eyes";
    } else if (eyeRoll <= 44) {
        childEyeColor = parentA.eyeColor;
        eyeSrc = parentA.name + "'s eyes";
    } else if (eyeRoll <= 82) {
        childEyeColor = parentB.eyeColor;
        eyeSrc = parentB.name + "'s eyes";
    } else {
        childEyeColor = BlendEyeColor(parentA.eyeColor, parentB.eyeColor);
        eyeSrc = "blended eyes";
    }

    uint16_t childSkinColor = 0;
    std::string skinSrc;
    if (mkA != MonsterKind::None && mkB == MonsterKind::None) {
        // Human parent carries the safe skin complexion (with optional gentle blend)
        if (skinRoll <= 70) {
            childSkinColor = parentB.skinColor;
            skinSrc = parentB.name + "'s complexion";
        } else {
            childSkinColor = BlendSkinColor(parentA.skinColor, parentB.skinColor);
            skinSrc = "a warm blended complexion";
        }
    } else if (mkB != MonsterKind::None && mkA == MonsterKind::None) {
        if (skinRoll <= 70) {
            childSkinColor = parentA.skinColor;
            skinSrc = parentA.name + "'s complexion";
        } else {
            childSkinColor = BlendSkinColor(parentA.skinColor, parentB.skinColor);
            skinSrc = "a warm blended complexion";
        }
    } else if (skinRoll <= 35) {
        childSkinColor = parentA.skinColor;
        skinSrc = parentA.name + "'s complexion";
    } else if (skinRoll <= 70) {
        childSkinColor = parentB.skinColor;
        skinSrc = parentB.name + "'s complexion";
    } else {
        childSkinColor = BlendSkinColor(parentA.skinColor, parentB.skinColor);
        skinSrc = "a blended complexion";
    }

    DQB2Mem::NpcSnapshot snapA, snapB;
    mem.ReadNpc(parentA.slot, snapA);
    mem.ReadNpc(parentB.slot, snapB);

    float ax = snapA.x, ay = snapA.y, az = snapA.z;
    float bx = snapB.x, by = snapB.y, bz = snapB.z;
    mem.GetLiveActorPosition(parentA.charType, parentA.slot, ax, ay, az);
    mem.GetLiveActorPosition(parentB.charType, parentB.slot, bx, by, bz);

    bool aValid = std::isfinite(ax) && std::isfinite(ay) && std::isfinite(az) &&
                  (std::fabs(ax) > 0.01f || std::fabs(az) > 0.01f);
    bool bValid = std::isfinite(bx) && std::isfinite(by) && std::isfinite(bz) &&
                  (std::fabs(bx) > 0.01f || std::fabs(bz) > 0.01f);

    DQB2Mem::NpcSnapshot childNpc;
    mem.ReadNpc(static_cast<uint32_t>(emptySlot), childNpc);
    childNpc.slot = static_cast<uint32_t>(emptySlot);
    childNpc.name = childName;
    childNpc.isAllocated = true;
    childNpc.activeOnIsland = true;
    childNpc.useCustomName = true;
    childNpc.appearanceUnlocked = true;
    childNpc.isHidden = false;
    childNpc.charType = childCharType;
    childNpc.hp = 30;
    childNpc.island = parentA.island;
    childNpc.nativeHome = parentA.island;
    childNpc.place = (parentA.place != 0) ? parentA.place : 1;
    childNpc.angle = std::isfinite(snapA.angle) ? snapA.angle : 0.0f;

    if (useMidpointCoords && aValid && bValid) {
        childNpc.x = (ax + bx) * 0.5f;
        childNpc.y = (std::max)(ay, by) + 0.1f;
        childNpc.z = (az + bz) * 0.5f;
    } else if (aValid) {
        childNpc.x = ax + 1.0f;
        childNpc.y = ay + 0.1f;
        childNpc.z = az + 1.0f;
    } else {
        const auto& gs = mem.GetSnapshot();
        childNpc.x = gs.playerX + 1.5f;
        childNpc.y = gs.playerY + 0.1f;
        childNpc.z = gs.playerZ + 1.5f;
    }

    childNpc.parentASlot = static_cast<uint16_t>(parentA.slot);
    childNpc.parentBSlot = static_cast<uint16_t>(parentB.slot);
    childNpc.parentAType = parentA.charType;
    childNpc.parentBType = parentB.charType;
    childNpc.sex = childSex;
    childNpc.job = 35; // Child job
    childNpc.bodyModel = (childSex == 1) ? 123 : 127;
    childNpc.faceModel = (childSex == 1) ? 26  : 27;
    childNpc.hairModel = (childSex == 1) ? 34  : 35;
    childNpc.hairColor = childHairColor;
    childNpc.skinColor = childSkinColor;
    childNpc.eyeColor  = childEyeColor;
    childNpc.messageType = LifeSimDialogue::PickNativeMessageType(childPersonality, childSex, 0);
    childNpc.voiceType   = (childSex == 1) ? 74 : 75;

    if (!mem.WriteNpcFields(childNpc, true)) {
        return false;
    }

    // Immediately materialize the live 3D child character in the game world!
    mem.QueueLive3DSpawn(static_cast<uint32_t>(emptySlot));
    {
        DQB2Mem::NpcSnapshot verifyNpc;
        if (mem.ReadNpc(static_cast<uint32_t>(emptySlot), verifyNpc) && verifyNpc.charType != 0) {
            childCharType = verifyNpc.charType;
        }
    }

    VillagerRecord rec;
    rec.slot = static_cast<uint32_t>(emptySlot);
    rec.charType = childCharType;
    rec.isStory = false;
    rec.name = childName;
    rec.sex = childSex;
    rec.island = parentA.island;
    rec.place = childNpc.place;
    rec.job = 35;
    rec.stage = LifeStage::Child;
    rec.ageDays = 0;
    rec.stageElapsedSeconds = 0.0f;
    rec.generation = (std::max)(parentA.generation, parentB.generation) + 1;
    rec.personality = childPersonality;
    rec.baseHairColor   = childHairColor;
    rec.skinColor       = childSkinColor;
    rec.eyeColor        = childEyeColor;
    rec.parentASlot     = static_cast<int>(parentA.slot);
    rec.parentBSlot     = static_cast<int>(parentB.slot);
    rec.parentAName     = parentA.name;
    rec.parentBName     = parentB.name;
    rec.parentASex      = parentA.sex;
    rec.parentBSex      = parentB.sex;
    rec.parentAJob      = parentA.job;
    rec.parentBJob      = parentB.job;
    rec.parentACharType = parentA.charType;
    rec.parentBCharType = parentB.charType;
    rec.monsterHeritage = childMonsterHeritage;
    AssignAdultAndElderDestiny(rec, parentA.job, parentA.charType, parentA.name,
                               parentB.job, parentB.charType, parentB.name);
    InheritClassAndTitle(rec, parentA, parentB, false, GetEffectiveBuilderSex(mem));
    rec.birthDay = m_currentDay;
    rec.isAlive = true;
    rec.traitHeritage = hairSrc + ", " + eyeSrc + ", and " + skinSrc;

    parentA.childrenCount++;
    parentB.childrenCount++;
    parentA.childrenNames.push_back(childName);
    parentB.childrenNames.push_back(childName);
    parentA.lastChildDay = m_currentDay;
    parentB.lastChildDay = m_currentDay;
    AddNpcMemory(parentA, parentB.name, 1, "Welcomed our baby " + std::string(childSex == 1 ? "boy" : "girl") + " " + childName + " with " + parentB.name + "!");
    AddNpcMemory(parentB, parentA.name, 1, "Welcomed our baby " + std::string(childSex == 1 ? "boy" : "girl") + " " + childName + " with " + parentA.name + "!");

    EnsureGiftProfile(rec);
    EnsureDesiredMaxChildren(rec);
    m_villagers[rec.slot] = rec;

    const char* persWord = LifeSimDialogue::GetPersonalityName(childPersonality);
    std::string persLower = LowerFirst(persWord);
    char msg[320];
    snprintf(msg, sizeof(msg), "%s and %s welcomed %s %s baby %s named %s (Gen %d)! %s inherited %s.",
             parentA.name.c_str(), parentB.name.c_str(),
             IndefiniteArticle(persLower.c_str()), persLower.c_str(),
             childSex == 1 ? "boy" : "girl", childName.c_str(), rec.generation,
             childSex == 1 ? "He" : "She", rec.traitHeritage.c_str());
    RecordChronicle(msg, true, "A Child Was Born!");

    SaveStateFile();
    return true;
}

bool VillagerLifeSimMod::SpawnChildWithBuilder(
    DQB2Mem::MemoryBridge& mem,
    VillagerRecord& npcParent,
    const std::string& customName,
    bool skipCooldownCheck) {
    if (!mem.HasNpcTable()) return false;

    // Strictly Adult ONLY — Elders can no longer have children!
    if (!npcParent.isAlive || npcParent.stage != LifeStage::Adult) {
        if (npcParent.stage == LifeStage::Elder) {
            char msg[160];
            snprintf(msg, sizeof(msg), "%s is an Elder and can no longer have children.", npcParent.name.c_str());
            ModManager::Instance().PushToast("Elder Villager", msg, 4.5f);
        }
        return false;
    }

    // Enforce Builder cap (15 MAX!) and this NPC's individual family goal (3-5 MAX!)
    if (CountTotalBuilderChildren() >= m_maxBuilderChildren) {
        char capMsg[160];
        snprintf(capMsg, sizeof(capMsg), "You have reached your maximum of %d children!", m_maxBuilderChildren);
        ModManager::Instance().PushToast("Family Complete", capMsg, 4.5f);
        return false;
    }
    const int npcMaxKids = GetNpcEffectiveMaxChildren(npcParent);
    if (CountNpcTotalChildren(npcParent) >= npcMaxKids) {
        char capMsg[160];
        snprintf(capMsg, sizeof(capMsg), "%s is content with their family goal of %d children!",
                 npcParent.name.c_str(), npcMaxKids);
        ModManager::Instance().PushToast("NPC Family Complete", capMsg, 4.5f);
        return false;
    }

    // Enforce cooldown unless triggered cleanly by the 6-day marriage timer!
    if (!skipCooldownCheck) {
        int builderWait = GetBuilderChildCooldownDaysLeft();
        if (builderWait > 0) {
            char cdMsg[160];
            snprintf(cdMsg, sizeof(cdMsg), "You can welcome another child in %d %s (Day %d).",
                     builderWait, builderWait == 1 ? "day" : "days", m_currentDay + builderWait);
            ModManager::Instance().PushToast("Family Cooldown", cdMsg, 4.5f);
            return false;
        }
        int npcWait = GetNpcChildCooldownDaysLeft(npcParent);
        if (npcWait > 0) {
            char cdMsg[160];
            snprintf(cdMsg, sizeof(cdMsg), "%s can welcome another child in %d %s (Day %d).",
                     npcParent.name.c_str(), npcWait, npcWait == 1 ? "day" : "days", m_currentDay + npcWait);
            ModManager::Instance().PushToast("Family Cooldown", cdMsg, 4.5f);
            return false;
        }
    }

    const auto& gs = mem.GetSnapshot();
    const uint8_t targetIsland = npcParent.island ? npcParent.island : gs.currentIsland;
    int islandCount = mem.CountResidentsOnIsland(targetIsland);
    if (islandCount >= m_maxResidentsPerIsland) {
        char capMsg[140];
        snprintf(capMsg, sizeof(capMsg), "Island reached the %d-resident cap; waiting for space before new births.", m_maxResidentsPerIsland);
        RecordChronicle(capMsg, true, "Island Full");
        return false;
    }

    // Ensure a Size=0.60 child slot is available right now so children NEVER spawn oversized!
    if (!mem.HasFreeChildCharType(targetIsland)) {
        char waitMsg[240];
        const bool unlim = mem.IsUnlimitedChildScaleActive();
        if (m_enableFastRealTimeAging) {
            float soonestSec = m_childRealSeconds;
            std::string oldestName = "a child";
            for (const auto& kv : m_villagers) {
                const auto& v = kv.second;
                if (v.isAlive && !v.isStory && v.island == targetIsland && v.stage == LifeStage::Child) {
                    float rem = (std::max)(1.0f, m_childRealSeconds - v.stageElapsedSeconds);
                    if (rem < soonestSec) { soonestSec = rem; oldestName = v.name; }
                }
            }
            snprintf(waitMsg, sizeof(waitMsg),
                     unlim ? "All child 3D body slots are busy on this island right now! Wait about %.0fs for %s to grow up."
                           : "Four young children are already playing right now! Wait about %.0fs for %s to grow up, then try again.",
                     soonestSec, oldestName.c_str());
        } else {
            int soonestDays = m_childDays;
            std::string oldestName = "a child";
            for (const auto& kv : m_villagers) {
                const auto& v = kv.second;
                if (v.isAlive && !v.isStory && v.island == targetIsland && v.stage == LifeStage::Child) {
                    int rem = (std::max)(1, m_childDays - v.ageDays);
                    if (rem < soonestDays) { soonestDays = rem; oldestName = v.name; }
                }
            }
            snprintf(waitMsg, sizeof(waitMsg),
                     unlim ? "All child 3D body slots are currently full on this island! Wait %d %s for %s to grow up."
                           : "Four young children are already playing on this island! Wait %d %s for %s to grow up.",
                     soonestDays, soonestDays == 1 ? "day" : "days", oldestName.c_str());
        }
        ModManager::Instance().PushToast("Nursery Busy", waitMsg, 5.5f);
        return false;
    }

    int emptySlot = mem.FindEmptyGenericSlot();
    if (emptySlot < 0) {
        DQB2Log::Write("LifeSim: No empty generic resident slots left (1024..1375) for Builder child.");
        return false;
    }

    uint8_t tmpl[DQB2Mem::kNpcStride] = {};
    int tmplSlot = mem.FindTemplateHumanSlot(targetIsland);
    if (tmplSlot >= 0) {
        mem.ReadRawNpc(static_cast<uint32_t>(tmplSlot), tmpl, sizeof(tmpl));
    } else {
        mem.ReadRawNpc(npcParent.slot, tmpl, sizeof(tmpl));
    }
    if (!mem.WriteRawNpc(static_cast<uint32_t>(emptySlot), tmpl, sizeof(tmpl))) {
        return false;
    }

    std::uniform_int_distribution<int> coin(0, 1);
    std::uniform_int_distribution<int> pct(1, 100);

    uint8_t childSex = coin(m_rng) ? 1 : 2; // True 50/50 boy (1) or girl (2)!
    uint16_t childCharType = mem.PickUniqueHumanCharType(0, childSex, (childSex == 1) ? 718 : 719, targetIsland);
    if (childCharType == 0) {
        mem.RetireNpcSlot(static_cast<uint32_t>(emptySlot));
        return false;
    }
    auto childPersonality = PickGeneticPersonality(
        0, DQB2Mem::kBuilderJobId, gs.builderName,
        npcParent.charType, npcParent.job, npcParent.name,
        npcParent.personality, npcParent.personality, false, m_rng);
    std::string childName = customName.empty() ? GenerateChildName(childSex) : customName;

    // Detect Monster NPC parent (e.g., Pastor Al -> Half-Magus!) OR Gen 3+ ancestral Magus lineage!
    const MonsterKind npcMonster = DetectMonsterKind(npcParent.charType, npcParent.job, npcParent.name);
    const bool hasAncestralMagus = (npcMonster == MonsterKind::None &&
        npcParent.monsterHeritage.find("Magus") != std::string::npos);
    std::string childMonsterHeritage;
    if (npcMonster == MonsterKind::Magus)            childMonsterHeritage = "Half-Magus";
    else if (npcMonster == MonsterKind::Worm)        childMonsterHeritage = "Earthworm-Blessed";
    else if (npcMonster == MonsterKind::Other)       childMonsterHeritage = "Monster-Touched";
    else if (hasAncestralMagus && pct(m_rng) <= 55)  childMonsterHeritage = "Magus-Touched Lineage";

    // Collect grandparents from NPC parent's side (if NPC parent is Gen 2+) for ~15% Grandparent Throwback!
    struct BGrandparent { std::string title; uint16_t hair = 806; uint16_t eye = 848; };
    std::vector<BGrandparent> grandparents;
    auto addNpcGp = [&](int gpSlot, const std::string& gpName) {
        if (gpSlot > 0) {
            auto git = m_villagers.find(static_cast<uint32_t>(gpSlot));
            if (git != m_villagers.end()) {
                std::string t = std::string(git->second.sex == 1 ? "Grandpa " : "Grandma ") + git->second.name;
                grandparents.push_back({ t, git->second.baseHairColor, git->second.eyeColor });
                return;
            }
        }
        if (!gpName.empty()) {
            for (auto mit = m_memorial.rbegin(); mit != m_memorial.rend(); ++mit) {
                if (mit->name == gpName) {
                    std::string t = std::string(mit->sex == 1 ? "Grandpa " : "Grandma ") + mit->name;
                    grandparents.push_back({ t, mit->baseHairColor, mit->eyeColor });
                    return;
                }
            }
        }
    };
    if (npcParent.parentASlot > 0 || !npcParent.parentAName.empty()) addNpcGp(npcParent.parentASlot, npcParent.parentAName);
    if (npcParent.parentBSlot > 0 || !npcParent.parentBName.empty()) addNpcGp(npcParent.parentBSlot, npcParent.parentBName);

    // Rich, balanced genetics between the Builder & NPC Parent (with true RGB blending + Monster-Touched + anti-streak guard!)
    int hairSrcCode = 2; // 1 = Builder, 2 = NPC Parent, 3 = RGB Blended
    int eyeSrcCode  = 2;
    int skinSrcCode = 2;

    int archetype = pct(m_rng);
    if (m_lastBuilderHairSource == 1) {
        if (archetype <= 58) {
            hairSrcCode = 2;
            eyeSrcCode  = (pct(m_rng) <= 55) ? 1 : ((pct(m_rng) <= 50) ? 2 : 3);
            skinSrcCode = (pct(m_rng) <= 45) ? 2 : ((pct(m_rng) <= 65) ? 3 : 1);
        } else {
            hairSrcCode = 3;
            eyeSrcCode  = (pct(m_rng) <= 50) ? 2 : 1;
            skinSrcCode = (pct(m_rng) <= 50) ? 3 : ((pct(m_rng) <= 50) ? 2 : 1);
        }
    } else {
        if (archetype <= 38) {
            hairSrcCode = 2;
            eyeSrcCode  = (pct(m_rng) <= 50) ? 2 : ((pct(m_rng) <= 60) ? 1 : 3);
            skinSrcCode = (pct(m_rng) <= 50) ? 2 : ((pct(m_rng) <= 65) ? 3 : 1);
        } else if (archetype <= 68) {
            hairSrcCode = (pct(m_rng) <= 50) ? 2 : 3;
            eyeSrcCode  = (hairSrcCode == 2) ? 1 : 2;
            skinSrcCode = (pct(m_rng) <= 50) ? 3 : ((hairSrcCode == 2) ? 1 : 2);
        } else if (archetype <= 86) {
            hairSrcCode = 3;
            eyeSrcCode  = (pct(m_rng) <= 40) ? 3 : ((pct(m_rng) <= 50) ? 1 : 2);
            skinSrcCode = (pct(m_rng) <= 65) ? 3 : ((pct(m_rng) <= 50) ? 1 : 2);
        } else {
            hairSrcCode = 1;
            eyeSrcCode  = (pct(m_rng) <= 65) ? 2 : 3;
            skinSrcCode = (pct(m_rng) <= 55) ? 2 : 3;
        }
    }
    m_lastBuilderHairSource = hairSrcCode;

    static constexpr uint16_t kBMagusHair[] = { 829, 830, 831, 833, 834, 835 };
    static constexpr uint16_t kBMagusEyes[] = { 882, 883, 858, 868 };

    const uint16_t bYouthHair = (m_builderProfile.youthHairColor >= 800 && m_builderProfile.youthHairColor <= 847)
                                ? m_builderProfile.youthHairColor : gs.builderHairColor;
    uint16_t childHairColor = (hairSrcCode == 1) ? bYouthHair
                            : (hairSrcCode == 2) ? npcParent.baseHairColor
                                                 : BlendHairColor(bYouthHair, npcParent.baseHairColor);
    uint16_t childEyeColor  = (eyeSrcCode  == 1) ? gs.builderEyeColor
                            : (eyeSrcCode  == 2) ? npcParent.eyeColor
                                                 : BlendEyeColor(gs.builderEyeColor, npcParent.eyeColor);
    uint16_t childSkinColor = (npcMonster != MonsterKind::None)
                            ? ((pct(m_rng) <= 75) ? gs.builderSkinColor : BlendSkinColor(gs.builderSkinColor, npcParent.skinColor))
                            : ((skinSrcCode == 1) ? gs.builderSkinColor
                             : (skinSrcCode == 2) ? npcParent.skinColor
                                                  : BlendSkinColor(gs.builderSkinColor, npcParent.skinColor));

    std::string hairDesc = (hairSrcCode == 1) ? (gs.builderName + "'s " + DescribeHairColor(childHairColor) + " hair")
                         : (hairSrcCode == 2) ? (npcParent.name + "'s " + DescribeHairColor(childHairColor) + " hair")
                                              : (std::string("blended ") + DescribeHairColor(childHairColor) + " hair");
    std::string eyeDesc  = (eyeSrcCode  == 1) ? (gs.builderName + "'s eyes")
                         : (eyeSrcCode  == 2) ? (npcParent.name + "'s eyes")
                                              : "blended eyes";
    std::string skinDesc = (npcMonster != MonsterKind::None)
                         ? (gs.builderName + "'s complexion")
                         : ((skinSrcCode == 1) ? (gs.builderName + "'s complexion")
                          : (skinSrcCode == 2) ? (npcParent.name + "'s complexion")
                                               : "a blended complexion");

    // Apply Monster-Touched Magus traits or ~15% Grandparent Throwback!
    if (npcMonster == MonsterKind::Magus) {
        if (hairSrcCode == 2) {
            std::uniform_int_distribution<size_t> md(0, (sizeof(kBMagusHair) / sizeof(kBMagusHair[0])) - 1);
            childHairColor = kBMagusHair[md(m_rng)];
            hairDesc = npcParent.name + "'s mystical " + DescribeHairColor(childHairColor) + " hair";
        }
        if (eyeSrcCode == 2 || pct(m_rng) <= 35) {
            std::uniform_int_distribution<size_t> md(0, (sizeof(kBMagusEyes) / sizeof(kBMagusEyes[0])) - 1);
            childEyeColor = kBMagusEyes[md(m_rng)];
            eyeDesc = npcParent.name + "'s luminous " + DescribeEyeColor(childEyeColor) + " eyes";
        }
    } else if (!grandparents.empty() && pct(m_rng) <= 15) {
        std::uniform_int_distribution<size_t> gd(0, grandparents.size() - 1);
        const auto& gp = grandparents[gd(m_rng)];
        if (coin(m_rng)) {
            childHairColor = gp.hair;
            hairDesc = gp.title + "'s " + DescribeHairColor(childHairColor) + " hair";
        } else {
            childEyeColor = gp.eye;
            eyeDesc = gp.title + "'s " + DescribeEyeColor(childEyeColor) + " eyes";
        }
    }

    // Spawn live right between the Builder and the NPC parent!
    DQB2Mem::NpcSnapshot snapNpc;
    mem.ReadNpc(npcParent.slot, snapNpc);
    float nx = snapNpc.x, ny = snapNpc.y, nz = snapNpc.z;
    mem.GetLiveActorPosition(npcParent.charType, npcParent.slot, nx, ny, nz);
    bool npcPosValid = std::isfinite(nx) && std::isfinite(ny) && std::isfinite(nz) &&
                       (std::fabs(nx) > 0.01f || std::fabs(nz) > 0.01f);

    DQB2Mem::NpcSnapshot childNpc;
    mem.ReadNpc(static_cast<uint32_t>(emptySlot), childNpc);
    childNpc.slot = static_cast<uint32_t>(emptySlot);
    childNpc.name = childName;
    childNpc.isAllocated = true;
    childNpc.activeOnIsland = true;
    childNpc.useCustomName = true;
    childNpc.appearanceUnlocked = true;
    childNpc.isHidden = false;
    childNpc.charType = childCharType;
    childNpc.hp = 30;
    childNpc.island = targetIsland;
    childNpc.nativeHome = targetIsland;
    childNpc.place = (npcParent.place != 0) ? npcParent.place : 1;
    childNpc.angle = std::isfinite(snapNpc.angle) ? snapNpc.angle : 0.0f;

    if (npcPosValid) {
        childNpc.x = (gs.playerX + nx) * 0.5f;
        childNpc.y = (std::max)(gs.playerY, ny) + 0.1f;
        childNpc.z = (gs.playerZ + nz) * 0.5f;
    } else {
        childNpc.x = gs.playerX + 1.2f;
        childNpc.y = gs.playerY + 0.1f;
        childNpc.z = gs.playerZ + 1.2f;
    }

    childNpc.parentASlot = 0; // Slot 0 = Builder!
    childNpc.parentBSlot = static_cast<uint16_t>(npcParent.slot);
    childNpc.parentAType = 0;
    childNpc.parentBType = npcParent.charType;
    childNpc.sex = childSex;
    childNpc.job = 35; // Child job
    childNpc.bodyModel = (childSex == 1) ? 123 : 127;
    childNpc.faceModel = (childSex == 1) ? 26  : 27;
    childNpc.hairModel = (childSex == 1) ? 34  : 35;
    childNpc.hairColor = childHairColor;
    childNpc.skinColor = childSkinColor;
    childNpc.eyeColor  = childEyeColor;
    childNpc.messageType = LifeSimDialogue::PickNativeMessageType(childPersonality, childSex, 0);
    childNpc.voiceType   = (childSex == 1) ? 74 : 75;

    if (!mem.WriteNpcFields(childNpc, true)) {
        return false;
    }

    // Materialize live 3D child immediately right between Builder and NPC parent!
    mem.QueueLive3DSpawn(static_cast<uint32_t>(emptySlot));
    {
        DQB2Mem::NpcSnapshot verifyNpc;
        if (mem.ReadNpc(static_cast<uint32_t>(emptySlot), verifyNpc) && verifyNpc.charType != 0) {
            childCharType = verifyNpc.charType;
        }
    }

    VillagerRecord rec;
    rec.slot = static_cast<uint32_t>(emptySlot);
    rec.charType = childCharType;
    rec.isStory = false;
    rec.name = childName;
    rec.sex = childSex;
    rec.island = targetIsland;
    rec.place = childNpc.place;
    rec.job = 35;
    rec.stage = LifeStage::Child;
    rec.ageDays = 0;
    rec.stageElapsedSeconds = 0.0f;
    rec.generation = (std::max)((std::max)(1, m_builderProfile.generation), npcParent.generation) + 1;
    rec.personality = childPersonality;
    rec.baseHairColor   = childHairColor;
    rec.skinColor       = childSkinColor;
    rec.eyeColor        = childEyeColor;
    rec.parentASlot     = 0;
    rec.parentBSlot     = static_cast<int>(npcParent.slot);
    rec.parentAName     = gs.builderName;
    rec.parentBName     = npcParent.name;
    rec.parentASex      = GetEffectiveBuilderSex(mem);
    rec.parentBSex      = npcParent.sex;
    const uint8_t bJob  = (m_builderProfile.professionJobId != 0) ? m_builderProfile.professionJobId : DQB2Mem::kBuilderJobId;
    rec.parentAJob      = bJob;
    rec.parentBJob      = npcParent.job;
    rec.parentACharType = 0;
    rec.parentBCharType = npcParent.charType;
    rec.monsterHeritage = childMonsterHeritage;
    AssignAdultAndElderDestiny(rec, bJob, 0, gs.builderName,
                               npcParent.job, npcParent.charType, npcParent.name);
    VillagerRecord builderDummy;
    builderDummy.name         = gs.builderName;
    builderDummy.sex          = GetEffectiveBuilderSex(mem);
    builderDummy.job          = bJob;
    builderDummy.socialClass  = static_cast<int>(m_builderProfile.socialClass);
    builderDummy.nobleTitle   = m_builderProfile.nobleTitle;
    builderDummy.callingTitle = m_builderProfile.callingTitle.empty() ? "Master Builder" : m_builderProfile.callingTitle;
    builderDummy.estateName   = m_builderProfile.estateName;
    InheritClassAndTitle(rec, builderDummy, npcParent, true, GetEffectiveBuilderSex(mem));

    // Balanced Adult Face & Hair Style genetics (keeping ALL randomized outfits/jobs!):
    // 25% Builder's iconic face/hair, 35% NPC parent's features, 40% fresh randomized villager appearance!
    int styleRoll = pct(m_rng);
    std::string styleTag;
    if (styleRoll <= 25) {
        rec.adultFace = (childSex == 1) ? 1  : 2;  // Iconic Builder face (M=1, F=2)
        rec.adultHair = (childSex == 1) ? 41 : 42; // Iconic Builder hair (M=41 spiky, F=42 twin tails!)
        styleTag = gs.builderName + "'s style";
    } else if (styleRoll <= 60) {
        if (npcParent.sex == childSex && npcParent.adultFace != 0 && npcParent.adultHair != 0) {
            rec.adultFace = npcParent.adultFace;
            rec.adultHair = npcParent.adultHair;
        }
        styleTag = npcParent.name + "'s look";
    } else {
        styleTag = "a unique look of their own";
    }

    rec.birthDay = m_currentDay;
    rec.isAlive = true;
    rec.traitHeritage = hairDesc + ", " + eyeDesc + ", and " + skinDesc;

    npcParent.childrenCount++;
    npcParent.childrenNames.push_back(childName);
    npcParent.lastChildDay = m_currentDay;
    if (npcParent.isMarriedToBuilder) {
        npcParent.lastMarriageChildDay = m_currentDay;
    }
    m_builderLastChildDay  = m_currentDay;
    AddNpcMemory(npcParent, gs.builderName, 1,
                 "Welcomed our baby " + std::string(childSex == 1 ? "boy" : "girl") + " " + childName + " with " + gs.builderName + "!");

    EnsureGiftProfile(rec);
    EnsureDesiredMaxChildren(rec);
    m_villagers[rec.slot] = rec;

    DQB2Log::Write("LifeSim: Builder Child Born! '%s' (%s, slot=%u, charType=%u) of %s (Builder) & %s (%s) | Hair=#%u Eyes=#%u Skin=#%u [%s | Adult: %s]",
                   childName.c_str(), childSex == 1 ? "Boy" : "Girl", rec.slot, rec.charType,
                   gs.builderName.c_str(), npcParent.name.c_str(),
                   DQB2Mem::MemoryBridge::GetJobName(npcParent.job),
                   childHairColor, childEyeColor, childSkinColor,
                   rec.traitHeritage.c_str(), styleTag.c_str());

    const char* persWord = LifeSimDialogue::GetPersonalityName(childPersonality);
    std::string persLower = LowerFirst(persWord);
    char msg[320];
    snprintf(msg, sizeof(msg), "%s and %s welcomed %s %s baby %s named %s! %s inherited %s.",
             gs.builderName.c_str(), npcParent.name.c_str(),
             IndefiniteArticle(persLower.c_str()), persLower.c_str(),
             childSex == 1 ? "boy" : "girl", childName.c_str(),
             childSex == 1 ? "He" : "She", rec.traitHeritage.c_str());
    RecordChronicle(msg, true, "You Welcomed a Child!");

    SaveStateFile();
    return true;
}

void VillagerLifeSimMod::RecordChronicle(const std::string& msg, bool showToast, const std::string& toastTitle) {
    m_chronicle.push_back({ m_currentDay, msg });
    if (m_chronicle.size() > 200) {
        m_chronicle.erase(m_chronicle.begin());
    }
    DQB2Log::Write("LifeSim [Day %d]: %s", m_currentDay, msg.c_str());
    if (showToast && m_showLifeEventToasts) {
        ModManager::Instance().PushToast(toastTitle, msg, 7.5f);
    }
}

void VillagerLifeSimMod::OnRenderHud(DQB2Mem::MemoryBridge& mem) {
    if(m_revisionState.Managed()&&(!IsEnabled()||!m_revisionState.CanRun()))return;
    if (!mem.IsInGame()) return;

    // 1) Classic Dragon Quest Dialogue Box at bottom-center (talk-only)
    if (m_enableDialogueBox) {
        RenderDialogueBox(mem);
    }

    // 2) Builder <-> Opposite-Sex Adult NPC Family Choice Prompt (when talking to them)
    if (m_enableBuilderFamily) {
        RenderBuilderFamilyPrompt(mem);
    }

    // 3) Buried Grave Epitaph Box (when pressing [T] near a recorded memorial)
    RenderGraveInspectionBox(mem);

    // 4) Player (Builder) Test Aging HUD Pill, Elder Banner & Peaceful Collapse Vignette
    RenderPlayerAgingHudAndCollapse(mem);

    if (!m_showDayBannerHud) return;

    ImGuiIO& io = ImGui::GetIO();
    const float leftStartY = (std::max)(198.0f, io.DisplaySize.y * 0.275f); // Sits cleanly BELOW DQB2's HP/EXP/Base Level & Hearts bar!
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                             ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
    ImGui::SetNextWindowPos(ImVec2(14.0f, leftStartY), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(248.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.74f);
    if (ImGui::Begin("##DQB2LifeSimHud", nullptr, flags)) {
        int children = 0, adults = 0, elders = 0, deceased = 0;
        const auto& gs = mem.GetSnapshot();
        const uint8_t curIsl = gs.currentIsland;
        for (const auto& kv : m_villagers) {
            if (kv.second.stage == LifeStage::Child) children++;
            else if (kv.second.stage == LifeStage::Adult) adults++;
            else if (kv.second.stage == LifeStage::Elder) elders++;
            else if (kv.second.stage == LifeStage::Deceased) deceased++;
        }
        ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "Life Sim: Day %d", m_currentDay);
        ImGui::SameLine();
        if (deceased > 0) {
            ImGui::TextDisabled("| %dC / %dA / %dE | %d to bury", children, adults, elders, deceased);
        } else {
            ImGui::TextDisabled("| %dC / %dA / %dE", children, adults, elders);
        }

        // Show live countdown bar whenever a male + female villager are bonding together!
        if (m_enableProximityBirth && !m_activeProximityPairs.empty()) {
            const auto& top = m_activeProximityPairs[0];
            if (top.secondsTogether > 0.1f) {
                float tgt = (std::max)(1.0f, top.targetSeconds);
                float pct = (std::min)(1.0f, top.secondsTogether / tgt);
                char overlay[96];
                snprintf(overlay, sizeof(overlay), "%s + %s: %.0fs / %.0fs",
                         top.maleName.c_str(), top.femaleName.c_str(),
                         top.secondsTogether, tgt);
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.95f, 0.45f, 0.65f, 0.90f));
                ImGui::ProgressBar(pct, ImVec2(230.0f, 17.0f), overlay);
                ImGui::PopStyleColor();
            }
        }

        // Show aging progress bars for mod-born children/adults/elders (15 in-game days per stage by default, or seconds in fast-test mode!)
        {
            int barsShown = 0;
            for (const auto& kv : m_villagers) {
                const auto& v = kv.second;
                if (!v.isAlive || v.isStory || v.generation < 2 || v.island != curIsl) continue;
                if (barsShown >= 3) break;

                if (m_enableFastRealTimeAging) {
                    if (v.stage == LifeStage::Child) {
                        float pct = (std::min)(1.0f, v.stageElapsedSeconds / (std::max)(1.0f, m_childRealSeconds));
                        char ov[96];
                        snprintf(ov, sizeof(ov), "%s -> Adult: %.0fs / %.0fs",
                                 v.name.c_str(), v.stageElapsedSeconds, m_childRealSeconds);
                        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.38f, 0.82f, 0.56f, 0.90f));
                        ImGui::ProgressBar(pct, ImVec2(230.0f, 16.0f), ov);
                        ImGui::PopStyleColor();
                        barsShown++;
                    } else if (v.stage == LifeStage::Adult) {
                        float pct = (std::min)(1.0f, v.stageElapsedSeconds / (std::max)(1.0f, m_adultRealSeconds));
                        char ov[96];
                        snprintf(ov, sizeof(ov), "%s -> Elder: %.0fs / %.0fs",
                                 v.name.c_str(), v.stageElapsedSeconds, m_adultRealSeconds);
                        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.56f, 0.72f, 0.96f, 0.90f));
                        ImGui::ProgressBar(pct, ImVec2(230.0f, 16.0f), ov);
                        ImGui::PopStyleColor();
                        barsShown++;
                    } else if (v.stage == LifeStage::Elder && m_enableElderDeath) {
                        float pct = (std::min)(1.0f, v.stageElapsedSeconds / (std::max)(1.0f, m_elderRealSeconds));
                        char ov[96];
                        snprintf(ov, sizeof(ov), "%s -> Final Rest: %.0fs / %.0fs",
                                 v.name.c_str(), v.stageElapsedSeconds, m_elderRealSeconds);
                        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.68f, 0.58f, 0.88f, 0.90f));
                        ImGui::ProgressBar(pct, ImVec2(230.0f, 16.0f), ov);
                        ImGui::PopStyleColor();
                        barsShown++;
                    }
                } else {
                    if (v.stage == LifeStage::Child) {
                        int dIn = (std::max)(0, v.ageDays);
                        float pct = (std::min)(1.0f, static_cast<float>(dIn) / static_cast<float>((std::max)(1, m_childDays)));
                        char ov[96];
                        snprintf(ov, sizeof(ov), "%s -> Adult: %d / %d days", v.name.c_str(), dIn, m_childDays);
                        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.38f, 0.82f, 0.56f, 0.90f));
                        ImGui::ProgressBar(pct, ImVec2(230.0f, 16.0f), ov);
                        ImGui::PopStyleColor();
                        barsShown++;
                    } else if (v.stage == LifeStage::Adult) {
                        int dIn = (std::max)(0, v.ageDays - m_childDays);
                        float pct = (std::min)(1.0f, static_cast<float>(dIn) / static_cast<float>((std::max)(1, m_adultDays)));
                        char ov[96];
                        snprintf(ov, sizeof(ov), "%s -> Elder: %d / %d days", v.name.c_str(), dIn, m_adultDays);
                        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.56f, 0.72f, 0.96f, 0.90f));
                        ImGui::ProgressBar(pct, ImVec2(230.0f, 16.0f), ov);
                        ImGui::PopStyleColor();
                        barsShown++;
                    } else if (v.stage == LifeStage::Elder && m_enableElderDeath) {
                        int dIn = (std::max)(0, v.ageDays - m_childDays - m_adultDays);
                        int maxE = (std::max)(1, (std::max)(m_elderMinDays, m_elderMaxDays));
                        float pct = (std::min)(1.0f, static_cast<float>(dIn) / static_cast<float>(maxE));
                        char ov[96];
                        snprintf(ov, sizeof(ov), "%s (Elder): %dd (%d-%dd)", v.name.c_str(), dIn,
                                 (std::min)(m_elderMinDays, m_elderMaxDays), maxE);
                        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.68f, 0.58f, 0.88f, 0.90f));
                        ImGui::ProgressBar(pct, ImVec2(230.0f, 16.0f), ov);
                        ImGui::PopStyleColor();
                        barsShown++;
                    }
                }
            }
        }

        // Gentle reminder if any deceased Elders on this island are still awaiting burial
        int unburiedShown = 0;
        for (const auto& kv : m_villagers) {
            const auto& v = kv.second;
            if (v.stage != LifeStage::Deceased || v.island != curIsl) continue;
            if (unburiedShown >= 2) break;
            float dx = v.corpseX - gs.playerX;
            float dy = v.corpseY - gs.playerY;
            float dz = v.corpseZ - gs.playerZ;
            float d  = std::sqrt(dx * dx + dy * dy + dz * dz);
            ImGui::TextColored(ImVec4(0.92f, 0.84f, 1.00f, 0.95f),
                               "Passed Away: %s (%.0fm away)", v.name.c_str(), d);
            unburiedShown++;
        }
        ModManager::Instance().SetLeftHudBottomY(ImGui::GetWindowPos().y + ImGui::GetWindowSize().y);
    }
    ImGui::End();
}

// ============================================================================
// REAL DQB2 PORTRAITS & GRAPHIC FAMILY TREE (Official Game Art + Live Photos)
// ============================================================================
namespace {

struct TreePerson {
    int         slot = -1; // 0 = Builder, >0 = NPC slot, -1 = name-only fallback
    uint16_t    charType = 0;
    std::string key;
    std::string photoKey;
    std::string name;
    std::string relation;
    uint8_t     sex = 1;
    LifeStage   stage = LifeStage::Adult;
    int         generation = 1;
    int         ageDays = 0;
    uint8_t     job = 2;
    uint16_t    hairModel = 0;
    uint16_t    bodyModel = 0;
    uint16_t    faceModel = 0;
    uint16_t    armor     = 0;
    LifeSimDialogue::Personality personality = LifeSimDialogue::Personality::Curious;
    uint16_t    hairColor = 806;
    uint16_t    skinColor = 136;
    uint16_t    eyeColor  = 848;
    int         builderStyle = 0;
    bool        isBuilder  = false;
    bool        isStory    = false;
    bool        isStoryReplaced = false;
    bool        hasCustomDressingLook = false;
    bool        isMemorial = false;
    int         parentASlot = -1;
    int         parentBSlot = -1;
    std::string parentAName;
    std::string parentBName;
    int         partnerSlot = -1;
    std::string traitHeritage;
    std::string callingSummary;
    std::string monsterHeritage;
    LifeSimDialogue::SocialClass socialClass = LifeSimDialogue::SocialClass::Commoner;
    std::string nobleTitle;
    std::string callingTitle;
    std::string estateName;
    std::string classHeritage;
};

std::string MakePortraitPhotoKey(int slot, uint16_t charType, bool isBuilder, bool isStory,
                                 LifeStage stage, const std::string& name, bool isStoryReplaced = false) {
    if (isBuilder || slot == 0) return "builder";
    if (isStory && !isStoryReplaced && charType != 0 && stage != LifeStage::Elder && stage != LifeStage::Deceased) {
        return "story_" + std::to_string(charType);
    }
    std::string clean;
    clean.reserve(name.size());
    for (char ch : name) {
        if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) {
            clean.push_back(ch);
        }
    }
    if (clean.empty()) clean = "villager";
    // Stage-aware photo key for aging villagers so a baby/child snapshot never stays stuck when they grow up!
    const char* stageSuffix = (stage == LifeStage::Child) ? "_c"
                            : (stage == LifeStage::Adult) ? "_a"
                                                          : "_e";
    if (slot > 0) return "npc_" + std::to_string(slot) + "_" + clean + stageSuffix;
    return "name_" + clean + stageSuffix;
}

RgbColor HairIdToRgb(uint16_t id) {
    int idx = static_cast<int>(id) - 800;
    if (idx < 0 || idx >= 48) idx = 6; // warm brown default
    return kHairEyeRgb[idx];
}

RgbColor EyeIdToRgb(uint16_t id) {
    int idx = static_cast<int>(id) - 848;
    if (idx < 0 || idx >= 48) idx = 5; // warm brown eye default
    return kHairEyeRgb[idx];
}

RgbColor SkinIdToRgb(uint16_t id) {
    int norm = static_cast<int>(id);
    if (norm >= 896 && norm <= 919) norm -= 762;
    int idx = norm - 134;
    if (idx < 0 || idx >= 24) idx = 2; // neutral fair-warm default
    return kSkinRgb[idx];
}

// Verified 100% clothed base-game Builder outfits (E=385 EquipParam pairs + exact E=418 Armor Item IDs!)
struct BuilderOutfitSpec {
    const char* name;
    uint16_t    mBody;
    uint16_t    fBody;
    uint16_t    itemId;
    RgbColor    rgb;
};
static constexpr BuilderOutfitSpec kBuilderOutfits[] = {
    { "Builder's Workwear",    37,  38, 2060, { 0xC8, 0x3A, 0x32 } },
    { "Villager's Vesture",    75,  87, 1631, { 0xC8, 0x3A, 0x32 } },
    { "Townsperson's Togs",    76,  88,  336, { 0x32, 0x68, 0xB8 } },
    { "Farming Gear",         107, 109, 2546, { 0x2E, 0x8B, 0x42 } },
    { "Trader's Tunic",        99, 101, 1632, { 0x28, 0x8E, 0x56 } },
    { "Guard's Garb",         103, 105, 1630, { 0x28, 0x64, 0xCC } },
    { "Troubadour's Togs",    131, 138, 2548, { 0xA8, 0x2E, 0x42 } },
    { "Nun's Habit",          136, 136, 2547, { 0x2C, 0x4C, 0xA8 } },
    { "Wayfarer's Clothes",     1,   2,  349, { 0x9E, 0x76, 0x4C } },
    { "Plain Clothes",          3,   4,  354, { 0x3B, 0x7E, 0x6A } },
    { "Training Togs",          5,   6,  350, { 0xC8, 0x68, 0x2A } },
    { "Cloak of Evasion",       7,   8,  351, { 0x4C, 0x5A, 0x8C } },
    { "Chain Mail",             9,  10,  352, { 0x6E, 0x7C, 0x90 } },
    { "Flowing Dress",         11,  12,  353, { 0x3A, 0x8C, 0xC8 } },
    { "Leather Armour",        13,  14,  361, { 0x8C, 0x58, 0x32 } },
    { "Iron Armour",           15,  16,  362, { 0x62, 0x76, 0x92 } },
    { "Full Plate Armour",     17,  18,  363, { 0x54, 0x68, 0x8E } },
    { "Magic Armour",          21,  22,  365, { 0x3B, 0x5E, 0xC4 } },
    { "Fur Coat",             165, 166, 2065, { 0x54, 0x78, 0xB2 } },
    { "Midenhall Garb",       150, 151, 2066, { 0x2E, 0x5E, 0xBE } },
    { "Cannock Cloak",        152, 153, 2067, { 0x34, 0x8A, 0x52 } },
    { "Moonbrooke Frock",     154, 155, 2068, { 0x9A, 0x48, 0xB8 } },
};
static constexpr int kBuilderOutfitCount = static_cast<int>(sizeof(kBuilderOutfits) / sizeof(kBuilderOutfits[0]));

// 100% rig-verified bare-headed hairstyles & unique faces on Builder skeleton (Male 80/79, Female 92/91)!
static constexpr int      kBuilderMaleHairCount = 5;
static constexpr uint16_t kBuilderMaleHair3D[kBuilderMaleHairCount] = { 41, 17, 16, 14, 15 };
static const char* const  kBuilderMaleHairNames[kBuilderMaleHairCount] = {
    "Spiky Hero", "Swept Medium", "Messy Fringe", "Spiky Up", "Swept Back / Noble"
};
static constexpr int      kBuilderFemHairCount = 7;
static constexpr uint16_t kBuilderFemHair3D[kBuilderFemHairCount] = { 42, 39, 20, 23, 21, 18, 19 };
static const char* const  kBuilderFemHairNames[kBuilderFemHairCount] = {
    "Builder Ponytail", "Side-Tail", "Cute Bob", "Parted Shoulder", "Long Wavy", "High Ponytail", "Sleek Bob"
};

static constexpr int      kBuilderFaceCount = 5;
static constexpr uint16_t kBuilderMaleFace3D[kBuilderFaceCount] = { 1, 13, 14, 15, 12 };
static const char* const  kBuilderMaleFaceNames[kBuilderFaceCount] = {
    "Heroic (Builder)", "Determined (Sharp Eyes)", "Cool / Spirited", "Rugged / Mature", "Classic / Wide-Eyed"
};
static constexpr uint16_t kBuilderFemFace3D[kBuilderFaceCount] = { 2, 16, 17, 18, 19 };
static const char* const  kBuilderFemFaceNames[kBuilderFaceCount] = {
    "Heroine (Builder)", "Bright / Cheerful", "Bold / Winged", "Sweet / Expressive", "Elegant / Warm"
};

uint16_t BuilderHair3DFromStyle(uint8_t sex, int style) {
    if (sex == 1) {
        int idx = ((style % kBuilderMaleHairCount) + kBuilderMaleHairCount) % kBuilderMaleHairCount;
        return kBuilderMaleHair3D[idx];
    }
    int idx = ((style % kBuilderFemHairCount) + kBuilderFemHairCount) % kBuilderFemHairCount;
    return kBuilderFemHair3D[idx];
}

int BuilderStyleFromHair3D(uint8_t sex, uint16_t hairModel) {
    if (sex == 1) {
        for (int i = 0; i < kBuilderMaleHairCount; ++i) {
            if (kBuilderMaleHair3D[i] == hairModel) return i;
        }
        return 0;
    }
    for (int i = 0; i < kBuilderFemHairCount; ++i) {
        if (kBuilderFemHair3D[i] == hairModel) return i;
    }
    return 0;
}

bool IsSafeBuilderFaceForSex(uint8_t sex, uint16_t faceModel) {
    if (sex == 1) {
        for (uint16_t f : kBuilderMaleFace3D) if (f == faceModel) return true;
        return false;
    }
    for (uint16_t f : kBuilderFemFace3D) if (f == faceModel) return true;
    return false;
}

int BuilderFaceIndexFromId(uint8_t sex, uint16_t faceModel) {
    if (sex == 1) {
        for (int i = 0; i < kBuilderFaceCount; ++i) if (kBuilderMaleFace3D[i] == faceModel) return i;
        return 0;
    }
    for (int i = 0; i < kBuilderFaceCount; ++i) if (kBuilderFemFace3D[i] == faceModel) return i;
    return 0;
}

const char* DescribeBuilderFaceName(uint8_t sex, uint16_t faceModel) {
    int idx = BuilderFaceIndexFromId(sex, faceModel);
    return (sex == 1) ? kBuilderMaleFaceNames[idx] : kBuilderFemFaceNames[idx];
}

// Maps each Builder hairstyle to a handsome/cute 3D face matched to its official DQB2 portrait!
// Note: Avoids Male face=12 (tiny slit-pupil Toriyama wide eyes) and hair=15 (swept-back wig) in auto-rolls!
uint16_t MatchBuilderFaceToHair(uint8_t sex, uint16_t hairModel, uint16_t avoidFace, std::mt19937& rng) {
    if (sex == 1) {
        switch (hairModel) {
            case 41: return (avoidFace == 1) ? 13 : 1;  // Heroic Builder / Determined
            case 16: return 13; // Messy Fringe (Warwick look - handsome full-iris anime eyes!)
            case 17: return (avoidFace == 13) ? 14 : 13; // Swept Medium (Determined / Cool)
            case 14: return 14; // Spiky Up (Clayton/Cool angled eyes!)
            case 15: return 13; // Swept Back / Noble (clean Determined eyes, NEVER goofy face=12!)
            default: break;
        }
        static constexpr uint16_t kMGood[3] = { 1, 13, 14 };
        std::vector<uint16_t> pool;
        for (uint16_t f : kMGood) if (f != avoidFace) pool.push_back(f);
        return pool.empty() ? 13 : pool[std::uniform_int_distribution<size_t>(0, pool.size() - 1)(rng)];
    } else {
        switch (hairModel) {
            case 42: return (avoidFace == 2) ? 16 : 2;
            case 18: return 16; // Tile 38 (Bright / Cheerful)
            case 20: return 16; // Tile 39 (Bright / Cheerful)
            case 21: return 18; // Tile 41 (Sweet / Expressive)
            case 39: return 18; // Tile 42 (Sweet / Expressive)
            case 23: return 19; // Tile 40 (Elegant / Warm)
            case 19: return 17; // Tile 44 (Bold / Winged - exact Saffron/Bob portrait match!)
            default: break;
        }
        static constexpr uint16_t kFAlt[4] = { 16, 18, 19, 17 };
        std::vector<uint16_t> pool;
        for (uint16_t f : kFAlt) if (f != avoidFace) pool.push_back(f);
        return pool.empty() ? 16 : pool[std::uniform_int_distribution<size_t>(0, pool.size() - 1)(rng)];
    }
}

uint16_t PickDistinctBuilderFace(uint8_t sex, uint16_t avoidFace, std::mt19937& rng) {
    // Picks a clean distinct face (Male: 1/13/14/15, skipping goofy slit-pupil 12; Female: 16/17/18/19)!
    std::vector<uint16_t> pool;
    if (sex == 1) {
        static constexpr uint16_t kMGood[4] = { 1, 13, 14, 15 };
        for (uint16_t f : kMGood) if (f != avoidFace) pool.push_back(f);
        if (pool.empty()) pool = { 13, 14, 1 };
    } else {
        for (int i = 1; i < kBuilderFaceCount; ++i) {
            if (kBuilderFemFace3D[i] != avoidFace) pool.push_back(kBuilderFemFace3D[i]);
        }
        if (pool.empty()) pool = { 16, 18, 19, 17 };
    }
    std::uniform_int_distribution<size_t> dist(0, pool.size() - 1);
    return pool[dist(rng)];
}

uint16_t PickDistinctBuilderHair(uint8_t sex, uint16_t avoidHair, std::mt19937& rng) {
    // Prefers distinct handsome/cute hairstyles (skips hair=15 swept-back colonial wig on auto Male rolls!)
    std::vector<uint16_t> pool;
    if (sex == 1) {
        static constexpr uint16_t kMGoodHair[4] = { 16, 17, 14, 41 };
        for (uint16_t h : kMGoodHair) if (h != avoidHair) pool.push_back(h);
        if (pool.empty()) pool = { 16, 17, 14, 41 };
    } else {
        for (int i = 1; i < kBuilderFemHairCount; ++i) {
            if (kBuilderFemHair3D[i] != avoidHair) pool.push_back(kBuilderFemHair3D[i]);
        }
        if (pool.empty()) {
            for (int i = 0; i < kBuilderFemHairCount; ++i) if (kBuilderFemHair3D[i] != avoidHair) pool.push_back(kBuilderFemHair3D[i]);
        }
        if (pool.empty()) return 42;
    }
    std::uniform_int_distribution<size_t> dist(0, pool.size() - 1);
    return pool[dist(rng)];
}

int FindBuilderOutfitIndex(uint16_t bodyModel) {
    if (bodyModel == 0) return 0;
    for (int i = 0; i < kBuilderOutfitCount; ++i) {
        if (kBuilderOutfits[i].mBody == bodyModel || kBuilderOutfits[i].fBody == bodyModel) return i;
    }
    return -1;
}

uint16_t FindBuilderOutfitItemId(uint16_t bodyModel) {
    int idx = FindBuilderOutfitIndex(bodyModel);
    return (idx >= 0) ? kBuilderOutfits[idx].itemId : 0;
}

uint16_t PickRandomBuilderOutfit(uint8_t sex, uint8_t job, uint16_t avoidBody, std::mt19937& rng) {
    auto bodyOf = [sex](int idx) -> uint16_t {
        return (sex == 1) ? kBuilderOutfits[idx].mBody : kBuilderOutfits[idx].fBody;
    };
    // Avoid repeating previous Builder's clothes (and avoid default Builder's Clothes 37/38 when avoidBody == 0)
    const uint16_t effAvoid = (avoidBody != 0) ? avoidBody : static_cast<uint16_t>(sex == 1 ? 37 : 38);

    // 40% chance to pick a profession-fitting outfit (if different from previous Builder's clothes!)
    std::uniform_int_distribution<int> pct(1, 100);
    if (pct(rng) <= 40) {
        std::vector<int> profIdxs;
        if (job == 17 || job == 3 || job == 18 || job == 28 || job == 50) profIdxs = { 3, 1, 2, 8 };
        else if (job == 5)  profIdxs = { 4, 2, 18 };
        else if (job == 6 || job == 60 || job == 61) profIdxs = { 5, 12, 14, 15, 16, 17 };
        else if (job == 13 || job == 14 || job == 9) profIdxs = { 6, 13, 21 };
        else if (job == 11) profIdxs = { 7, 13 };
        else if (job == 12) profIdxs = { 19, 20, 21, 17 };
        else if (job == 79 || job == 58) profIdxs = { 11, 13, 7, 21 };
        else if (job == 4 || job == 49)  profIdxs = { 10, 14, 12, 1 };
        else if (job == 81) profIdxs = { 1, 2, 3, 4 };
        else if (job == 7)  profIdxs = { 8, 9, 2 };
        std::vector<uint16_t> filtered;
        for (int idx : profIdxs) {
            uint16_t b = bodyOf(idx);
            if (b != effAvoid) filtered.push_back(b);
        }
        if (!filtered.empty()) {
            std::uniform_int_distribution<size_t> d(0, filtered.size() - 1);
            return filtered[d(rng)];
        }
    }

    // Otherwise roll any fresh clothed outfit from the full 22-outfit catalog (never matching effAvoid!)
    std::vector<uint16_t> allFresh;
    for (int i = 1; i < kBuilderOutfitCount; ++i) {
        uint16_t b = bodyOf(i);
        if (b != effAvoid) allFresh.push_back(b);
    }
    if (allFresh.empty()) return bodyOf(1);
    std::uniform_int_distribution<size_t> dist(0, allFresh.size() - 1);
    return allFresh[dist(rng)];
}

// Maps a villager's real 3D bodyModel / Dressing-Table armor / job to their true in-game outfit fabric color!
bool BodyAndArmorToOutfitRgb(uint16_t bodyModel, uint16_t armor, uint8_t job, uint8_t sex, RgbColor& outRgb) {
    // 1) Dressing-Table equipped armor / clothes override (if equipped in RAM)
    if (armor != 0) {
        // Common DQB2 armor/clothes color palette families (kept natural and vivid)
        switch (armor) {
            case 900: case 901: case 902: outRgb = { 0x86, 0x5E, 0x3C }; return true; // Leather / Wayfarer clothes
            case 903: case 904:           outRgb = { 0x62, 0x7A, 0x9C }; return true; // Chain / Iron armor
            case 905: case 906:           outRgb = { 0x42, 0x6E, 0xC8 }; return true; // Steel / Magic armor
            case 907: case 908:           outRgb = { 0xD2, 0xA8, 0x38 }; return true; // Gold / Royal armor
            case 909: case 910:           outRgb = { 0x2E, 0x8B, 0x42 }; return true; // Farmer / Tunic green
            default: break;
        }
    }
    // 1b) Match any curated Builder/Villager E=385 outfit directly!
    if (bodyModel != 0) {
        int bi = FindBuilderOutfitIndex(bodyModel);
        if (bi >= 0) {
            outRgb = kBuilderOutfits[bi].rgb;
            return true;
        }
    }
    // 2) Exact 3D bodyModel outfit fabric color (verified directly from LINKDATA.BIN E=431!)
    switch (bodyModel) {
        case 107: case 109:                     outRgb = { 0x2E, 0x8B, 0x42 }; return true; // Farmer Overalls (Forest Green)
        case 75:  case 87:  case 139:           outRgb = { 0xC8, 0x3A, 0x32 }; return true; // Villager Crimson Vest / Red Dress
        case 76:  case 88:  case 127:           outRgb = { 0x32, 0x68, 0xB8 }; return true; // Townsperson Blue Tunic / Dress
        case 99:  case 101:                     outRgb = { 0x28, 0x8E, 0x56 }; return true; // Merchant Emerald Coat/Tunic
        case 103: case 105:                     outRgb = { 0x28, 0x64, 0xCC }; return true; // Blue Soldier Royal Armor
        case 144: case 146:                     outRgb = { 0xCC, 0x2E, 0x2E }; return true; // Red Soldier Crimson Armor
        case 145: case 147:                     outRgb = { 0x42, 0xA4, 0x48 }; return true; // Green Healer Meadow Armor
        case 131:                               outRgb = { 0xA8, 0x2E, 0x42 }; return true; // Bard Burgundy Cloak
        case 136:                               outRgb = { 0x2C, 0x4C, 0xA8 }; return true; // Nun Abbey Indigo Habit
        case 66:  case 67:  case 68:            outRgb = { 0xC8, 0x42, 0x78 }; return true; // Dancer Showgirl Rose
        case 138:                               outRgb = { 0x38, 0x72, 0xD4 }; return true; // Singer Performer Blue
        case 141: case 142:                     outRgb = { 0xA6, 0x2C, 0x36 }; return true; // Bartender Tavern Burgundy
        case 115: case 116: case 119: case 143: outRgb = { 0x78, 0x6A, 0x58 }; return true; // Classic Elder Tunic
        case 165: case 166: case 164:           outRgb = { 0x54, 0x78, 0xB2 }; return true; // Cozy Winter Fur Coat
        case 71:  case 140:                     outRgb = { 0xB8, 0x32, 0x3A }; return true; // Royal / Sage Robe
        case 78:                                outRgb = { 0x64, 0x6A, 0x76 }; return true; // Prisoner Slate
        case 123:                               outRgb = { 0x3A, 0x7A, 0xC2 }; return true; // Boy Child Tunic
        default: break;
    }
    // 3) Job fallback when bodyModel wasn't populated
    if (job == 17 || job == 3 || job == 18 || job == 28 || job == 50) { outRgb = { 0x2E, 0x8B, 0x42 }; return true; }
    if (job == 6)  { outRgb = { 0x28, 0x64, 0xCC }; return true; }
    if (job == 61) { outRgb = { 0xCC, 0x2E, 0x2E }; return true; }
    if (job == 60) { outRgb = { 0x42, 0xA4, 0x48 }; return true; }
    if (job == 5)  { outRgb = { 0x28, 0x8E, 0x56 }; return true; }
    if (job == 8)  { outRgb = { 0xA6, 0x2C, 0x36 }; return true; }
    if (job == 13) { outRgb = { 0xA8, 0x2E, 0x42 }; return true; }
    if (job == 11) { outRgb = { 0x2C, 0x4C, 0xA8 }; return true; }
    if (job == 9)  { outRgb = { 0xC8, 0x42, 0x78 }; return true; }
    if (job == 14) { outRgb = { 0x38, 0x72, 0xD4 }; return true; }
    (void)sex;
    return false;
}

const char* DescribeHairStyleName(uint16_t hairModel, uint8_t sex) {
    switch (hairModel) {
        case 3:  return "spiky wild hair";
        case 4:  return "spiky hair & beard";
        case 5:  return "seafarer's beard";
        case 6:  case 33: return "classic elder bun";
        case 7:  return "rugged spiky hair & beard";
        case 11: return "bald & full beard";
        case 12: return "royal crown & beard";
        case 13: return "knight helm";
        case 14: return "spiky-up hair";
        case 15: return "parted curtain hair";
        case 16: return "messy fringe hair";
        case 17: return "swept medium hair";
        case 18: return "high ponytail";
        case 19: return "sleek short bob";
        case 20: return "cute rounded bob";
        case 21: return "long wavy hair";
        case 22: return "green merchant cap";
        case 23: return "parted shoulder hair";
        case 24: case 25: return "Blue Soldier helmet";
        case 26: case 27: case 40: return "Farmer straw hat";
        case 28: return "updo hair";
        case 32: case 43: return "bald & elder mustache";
        case 34: return "boyish tousled hair";
        case 35: return "low child pigtails";
        case 37: case 83: return "Miner horned helmet";
        case 38: return "Nun veil & habit";
        case 39: return "side ponytail";
        case 41: return "Builder spiky hair";
        case 42: return "Builder twin-tails";
        case 45: case 64: case 65: case 66: case 67: case 8: case 9: case 10: return "bunny ears";
        case 60: case 62: return "Red Soldier helmet";
        case 61: case 63: return "Green Healer helmet";
        case 68: return "bearded Blue Soldier helmet";
        case 71: case 36: return "long Bard hair";
        default: return (sex == 1) ? "short hair" : "medium hair";
    }
}

const char* DescribeOutfitName(uint16_t bodyModel, uint16_t armor, uint8_t job) {
    if (armor != 0) return "custom Dressing-Table outfit";
    if (bodyModel != 0) {
        int bi = FindBuilderOutfitIndex(bodyModel);
        if (bi >= 0) return kBuilderOutfits[bi].name;
    }
    switch (bodyModel) {
        case 107: case 109: return "Farmer Overalls";
        case 75:  return "Red Villager Vest";
        case 76:  return "Blue Townsperson Shirt";
        case 87:  return "Red Villager Dress";
        case 88:  return "Blue Townsperson Dress";
        case 99:  case 101: return "Merchant Tunic";
        case 103: case 105: return "Blue Soldier Armor";
        case 144: case 146: return "Red Soldier Armor";
        case 145: case 147: return "Green Healer Armor";
        case 131: return "Bard Cloak";
        case 136: return "Nun Habit";
        case 66:  case 67: case 68: return "Dancer Outfit";
        case 138: return "Singer Gown";
        case 141: case 142: return "Bartender Vest";
        case 115: case 116: case 119: case 143: return "Elder Robes";
        case 165: case 166: case 164: return "Cozy Winter Coat";
        case 132: case 160: return "Miner Gear";
        case 71:  return "Royal Robes";
        case 123: case 127: return "Child Tunic";
        default:  return DQB2Mem::MemoryBridge::GetJobName(job);
    }
}

void ResolveVillagerDisplayParts(const VillagerRecord& v, LifeStage effStage,
                                 uint16_t& outBody, uint16_t& outHair, uint16_t& outFace) {
    if (effStage == LifeStage::Child) {
        outBody = (v.sex == 1) ? 123 : 127;
        outHair = (v.sex == 1) ? 34  : 35;
        outFace = (v.sex == 1) ? 26  : 27;
        return;
    }
    const bool isVanillaElder = (effStage == LifeStage::Elder && !v.isStory && !v.isStoryReplaced &&
        (v.job == 56 || v.charType == 67 || v.charType == 69 || v.charType == 432 ||
         v.charType == 433 || v.charType == 714 || v.charType == 715));
    if (isVanillaElder) {
        outBody = v.liveBody ? v.liveBody : (v.elderBody ? v.elderBody : static_cast<uint16_t>(v.sex == 1 ? 115 : 119));
        outHair = v.liveHair ? v.liveHair : (v.elderHair ? v.elderHair : static_cast<uint16_t>(v.sex == 1 ? 32 : 33));
        outFace = v.liveFace ? v.liveFace : (v.elderFace ? v.elderFace : static_cast<uint16_t>(v.sex == 1 ? 24 : 25));
        return;
    }
    outBody = v.liveBody ? v.liveBody : (v.adultBody ? v.adultBody : v.elderBody);
    outHair = v.liveHair ? v.liveHair : (v.adultHair ? v.adultHair : v.elderHair);
    outFace = v.liveFace ? v.liveFace : (v.adultFace ? v.adultFace : v.elderFace);
}

struct PortraitSpec {
    int  tile = 34;
    bool recolorHair   = false;
    bool recolorSkin   = false;
    bool recolorEyes   = false;
    bool recolorOutfit = false;
};

// Maps ANY Builder, Story NPC, Monster NPC, Explorer's Shores Villager, Dressing-Table Customized NPC,
// or Randomized Mod-Born Child / Adult / Elder to their exact official DQB2 3D portrait + live 4-channel colors!
PortraitSpec SelectPortraitSpec(bool isBuilder, bool isStory, uint16_t charType, uint8_t sex,
                                LifeStage stage, uint8_t job, uint16_t hairModel,
                                uint16_t bodyModel, uint16_t faceModel,
                                int builderStyle, int slot, const std::string& name,
                                bool useCustomStoryLook = false) {
    // 1) Player (Builder): REAL 3D official portrait dynamically shaded in live RAM hair, skin, eyes & outfit!
    if (isBuilder) {
        const uint16_t effHair = (hairModel != 0) ? hairModel : BuilderHair3DFromStyle(sex, builderStyle);
        const bool defaultBuilderClothes = (bodyModel == 0 || bodyModel == 37 || bodyModel == 38);
        const bool defaultBuilderFace    = (faceModel == 0 || faceModel == 1 || faceModel == 2);
        if (sex == 1 && effHair == 41 && defaultBuilderClothes && defaultBuilderFace) {
            return { 0, true, true, true, false };
        }
        if (sex == 2 && effHair == 42 && defaultBuilderClothes && defaultBuilderFace) {
            return { 1, true, true, true, false };
        }
        // Successor or customized Builder: match 1-to-1 to exact hairstyle, unique face & recolored outfit fabric!
        if (sex == 1 && faceModel == 15) {
            if (effHair == 26 || effHair == 40) return { 59, true, true, false, true };
            if (effHair == 24)                  return { 23, true, true, false, false };
        }
        if (sex == 1) {
            switch (effHair) {
                case 41:           return { 34, true, true, true, true };
                case 16:           return { 35, true, true, true, true };
                case 17:           return { 36, true, true, true, true };
                case 14:           return { 37, true, true, true, true };
                case 15:           return { 29, true, true, false, true }; // Swept-Back Noble hair!
                case 71: case 36:  return { 47, true, true, true, true };
                case 26: case 40:  return { 32, true, true, true, true };
                case 22:           return { 45, true, true, true, true };
                case 24:           return { 50, true, true, true, false };
                default:           return { 34, true, true, true, true };
            }
        } else {
            switch (effHair) {
                case 42:           return { 38, true, true, true, true }; // Builder Ponytail with outfit tint!
                case 39:           return { 42, true, true, true, true }; // Side-Tail (#102)
                case 20:           return { 39, true, true, true, true }; // Cute Bob
                case 23:           return { 40, true, true, true, true }; // Parted Shoulder
                case 21:           return { 41, true, true, true, true }; // Long Wavy
                case 18:           return { 38, true, true, true, true }; // High Ponytail
                case 19:           return { 44, true, true, true, true }; // Sleek Short Bob
                case 27:           return { 33, true, true, true, true }; // Straw Hat
                case 25:           return { 51, true, true, true, false }; // Blue Helmet
                case 38:           return { 49, true, true, true, false }; // Nun Veil
                default:           return { 39, true, true, true, true };
            }
        }
    }

    // 2) Exact Story & Monster NPC matches (canonical official DQB2 art — automatically bypassed if a Story NPC was
    //    replaced by a Child Heir/Newcomer OR customized at a Dressing Table so their portrait ALWAYS matches live 3D!)
    const bool isAgedStage = (stage == LifeStage::Elder || stage == LifeStage::Deceased || stage == LifeStage::Passed);
    const bool skipCanonStoryArt = useCustomStoryLook ||
        (isStory && charType == 26 && stage != LifeStage::Child);
    if (!skipCanonStoryArt) {
        auto storyHuman = [isAgedStage](int tileIdx, bool hasSilverMask) -> PortraitSpec {
            return { tileIdx, (isAgedStage && hasSilverMask), false, false, false };
        };

        switch (charType) {
            case 1:   return storyHuman(2,  true);  // Malroth
            case 2:   return storyHuman(3,  true);  // Bonanzo (#74: spiky dark hair, beard, red bandana, NO hat!)
            case 4:   return storyHuman(4,  true);  // Rosie (teal hair + glasses!)
            case 5:   return { 58, false, false, false, false }; // Captain Brownbeard (#119)
            case 6:   return storyHuman(5,  true);  // Perry
            case 7:   return { 24, false, false, false, false }; // Wrigley (Official 3D Pink Worm!)
            case 13:  case 348: return { 25, false, false, false, false }; // Hairy Hermit
            case 14:  return storyHuman(7,  true);  // Lulu
            case 24:  return storyHuman(8,  true);  // Saffron
            case 26:  return { 9,  false, false, false, false }; // Lillian (#65 Girl Child!)
            case 34:  return { 6,  false, false, false, false }; // Pastor Al (Official Purple Magus!)
            case 57:  return storyHuman(10, true);  // Britney (#38 dark-tan blonde horned Blue Soldier!)
            case 59:  return storyHuman(11, true);  // Clayton
            case 89:  return { 60, false, false, false, false }; // Molly (#28 silver Granny!)
            case 105: return storyHuman(15, true);  // Den
            case 106: return storyHuman(63, true);  // Magrog (#10 shirtless buff boss!)
            case 107: return storyHuman(14, true);  // Serge (#25 deep teal messy hair!)
            case 110: return { 17, false, false, false, false }; // Dougie (#24 Bronze Miner)
            case 111: return storyHuman(13, true);  // Babs (#23 dark brown bunny Babs!)
            case 116: return { 16, false, false, false, false }; // Digby (#2 Gold Miner)
            case 117: return { 27, false, false, false, false }; // Goldirox
            case 118: return { 30, false, false, false, false }; // Bonnie (#109 Boy Child!)
            case 217: return storyHuman(12, true);  // Ordelia (#112 auburn performer!)
            case 256: case 561: return storyHuman(18, true); // King of Moonbrooke
            case 257: return { 56, false, false, false, false }; // Jeremiah (#20 bald Elder!)
            case 258: return storyHuman(49, true);  // Esther (#15 ginger Nun!)
            case 261: return storyHuman(19, true);  // Warwick
            case 262: return storyHuman(21, true);  // Zara
            case 265: return storyHuman(47, true);  // Haydin (#113 green-haired Bard!)
            case 269: return storyHuman(20, true);  // Anessa
            case 669: return { 22, false, false, false, false }; // Gerome (#80 veteran Blue Soldier!)
            // Vanilla island unnamed characters (still dynamic when randomized/recruited on Explorer's Shores!)
            case 41:  return { 59, !isStory, !isStory, false, !isStory }; // Rough Rancher (bearded straw-hat farmer!)
            case 43:  return { 62, !isStory, !isStory, false, !isStory }; // Fervent Farmer (older straw-hat farmwife!)
            case 299: return { 29, true, true, false, true };             // Bold Barman (#9 mustached bartender!)
            case 119: case 155: case 156: case 157: case 158: case 159: case 160: case 161: case 162: case 163:
            case 191: case 198: case 211: case 212: case 263: case 301: case 305: case 306: case 307: case 308:
            case 309: case 311: case 345: return { 16, false, false, false, false }; // Miners & Toughies
            default: break;
        }

        // Name / job matches for canonical Story & Monster NPCs (including detached Story Elder corpses & Memorials!)
        if (name == "Malroth")            return storyHuman(2,  true);
        if (name == "Bonanzo")            return storyHuman(3,  true);
        if (name == "Rosie")              return storyHuman(4,  true);
        if (name == "Captain Brownbeard" || name == "Brownbeard") return { 58, false, false, false, false };
        if (name == "Perry")              return storyHuman(5,  true);
        if (name == "Pastor Al" || job == 58) return { 6, false, false, false, false };
        if (name == "Lulu")               return storyHuman(7,  true);
        if (name == "Saffron")            return storyHuman(8,  true);
        if (name == "Lillian" && stage == LifeStage::Child) return { 9, false, false, false, false };
        if (name == "Britney")            return storyHuman(10, true);
        if (name == "Clayton")            return storyHuman(11, true);
        if (name == "Molly")              return { 60, false, false, false, false };
        if (name == "Den")                return storyHuman(15, true);
        if (name == "Magrog")             return storyHuman(63, true);
        if (name == "Serge")              return storyHuman(14, true);
        if (name == "Dougie")             return { 17, false, false, false, false };
        if (name == "Babs")               return storyHuman(13, true);
        if (name == "Digby")              return { 16, false, false, false, false };
        if (name == "Bonnie" && stage == LifeStage::Child) return { 30, false, false, false, false };
        if (name == "Ordelia")            return storyHuman(12, true);
        if (name == "King")               return storyHuman(18, true);
        if (name == "Jeremiah")           return { 56, false, false, false, false };
        if (name == "Esther")             return storyHuman(49, true);
        if (name == "Warwick")            return storyHuman(19, true);
        if (name == "Zara")               return storyHuman(21, true);
        if (name == "Haydin")             return storyHuman(47, true);
        if (name == "Anessa")             return storyHuman(20, true);
        if (name == "Gerome")             return { 22, false, false, false, false };
        if (name == "Wrigley" || job == 19) return { 24, false, false, false, false };
        if (name == "Hairy Hermit")       return { 25, false, false, false, false };
        if (name == "Goldirox")           return { 27, false, false, false, false };
        if (name.find("Slime") != std::string::npos) return { 26, false, false, false, false };
        if (name.find("Golem") != std::string::npos) return { 27, false, false, false, false };
        if (name.find("Skeleton") != std::string::npos || name.find("Bones") != std::string::npos) return { 28, false, false, false, false };
    }

    // 3) CHILDREN — strictly real official 3D Boy Child (#30) & Girl Child (#31), dynamically tinted in
    //    EXACT inherited hair color, skin tone, eye color, & tunic color!
    if (stage == LifeStage::Child || job == 35 || job == 80 ||
        charType == 118 || charType == 718 || charType == 719) {
        return { (sex == 1) ? 30 : 31, true, true, true, false };
    }

    // 4) EXACT 1-TO-1 3D HAIRSTYLE / HAT / HELMET / FACE / OUTFIT MATCH (verified directly from E=431!)
    //    Matches EVERY randomized, Explorer's Shores, Mod-Born, Replaced-Story, & Dressing-Table look in 3D:
    //    hair/beard color + skin tone + eye iris color + live outfit fabric color!
    if (sex == 1 && (job == 8 || bodyModel == 141 || bodyModel == 142 || charType == 299) &&
        (hairModel == 0 || hairModel == 14 || hairModel == 15 || hairModel == 16 || hairModel == 17)) {
        return { 29, true, true, false, true }; // Mustached Bartender (#9, dynamic hair+mustache+skin+vest!)
    }
    // Bearded mature Male faces (faceModel == 15) wearing Straw Hat or Blue Soldier Helmet -> exact bearded 3D portraits!
    if (sex == 1 && faceModel == 15) {
        if (hairModel == 26 || hairModel == 40) return { 59, true, true, false, true  }; // Bearded Straw-Hat Farmer (#84)
        if (hairModel == 24)                    return { 23, true, true, false, false }; // Bearded Blue Soldier (#105)
    }

    int  exactHairTile     = -1;
    bool exactRecolorHair   = true;
    bool exactRecolorSkin   = true;
    bool exactRecolorEyes   = true;
    bool exactRecolorOutfit = true;
    if (sex == 1) {
        switch (hairModel) {
            case 41:           exactHairTile = 34; break; // Spiky Hero (Builder M)
            case 16:           exactHairTile = 35; break; // Messy Fringe (Villager M)
            case 17:           exactHairTile = 36; break; // Swept Medium (Townsperson M)
            case 14:           exactHairTile = 37; break; // Spiky Up (Clayton / Soldier bare)
            case 15:           exactHairTile = 46; break; // Parted Curtains (Perry hair)
            case 71: case 36:  exactHairTile = 47; break; // Long Bard Hair
            case 26: case 40:  exactHairTile = 32; break; // Farmer Straw Hat M
            case 22:           exactHairTile = 45; break; // Merchant Green Hat M
            case 24:           exactHairTile = 50; exactRecolorOutfit = false; break; // Blue Soldier Helmet M
            case 68:           exactHairTile = 23; exactRecolorEyes = false; exactRecolorOutfit = false; break; // Bearded Blue Soldier M
            case 60:           exactHairTile = 52; exactRecolorOutfit = false; break; // Red Soldier Helmet M
            case 61:           exactHairTile = 54; exactRecolorOutfit = false; break; // Green Healer Helmet M
            case 37: case 83:  exactHairTile = 16; exactRecolorHair = false; exactRecolorSkin = false; exactRecolorEyes = false; exactRecolorOutfit = false; break;
            case 32: case 43:  exactHairTile = (bodyModel == 103) ? 22 : ((bodyModel == 165) ? 58 : 56);
                               exactRecolorEyes = false; exactRecolorOutfit = (exactHairTile != 22); break; // Elder M (with real hair+beard+skin+coat!)
            case 34:           exactHairTile = 30; exactRecolorOutfit = false; break; // Boy Child
            default: break;
        }
    } else {
        switch (hairModel) {
            case 18:           exactHairTile = 38; break; // High Ponytail (Lulu / Villager F)
            case 42:           exactHairTile = 42; break; // Iconic Builder Twin/Side-Tail (#102, distinct from single ponytail!)
            case 20:           exactHairTile = 39; break; // Cute Rounded Bob (Villager F)
            case 23:           exactHairTile = 40; break; // Parted Shoulder (Merchant F)
            case 21:           exactHairTile = 41; break; // Long Wavy
            case 39:           exactHairTile = 42; break; // Side Ponytail (Singer F)
            case 19:           exactHairTile = 44; break; // Sleek Short Bob
            case 27:           exactHairTile = 33; break; // Farmer Straw Hat F
            case 25:           exactHairTile = 51; exactRecolorOutfit = false; break; // Blue Soldier Helmet F
            case 62:           exactHairTile = 53; exactRecolorOutfit = false; break; // Red Soldier Helmet F
            case 63:           exactHairTile = 55; exactRecolorOutfit = false; break; // Green Healer Helmet F
            case 38:           exactHairTile = 49; exactRecolorOutfit = false; break; // Nun Veil / Habit F
            case 28:           exactHairTile = 12; exactRecolorSkin = false; exactRecolorEyes = false; exactRecolorOutfit = false; break; // Ordelia updo
            case 45: case 64: case 65: case 66: case 67: case 8: case 9: case 10:
                               exactHairTile = 48; exactRecolorOutfit = false; break; // Bunny Ears Dancer F
            case 33: case 6:   exactHairTile = (charType == 433) ? 61 : 60;
                               exactRecolorEyes = false; break; // Classic Granny F (with real hair+skin+coat!)
            case 35:           exactHairTile = 31; exactRecolorOutfit = false; break; // Girl Child
            default: break;
        }
    }
    if (exactHairTile >= 0) {
        return { exactHairTile, exactRecolorHair, exactRecolorSkin, exactRecolorEyes, exactRecolorOutfit };
    }

    // 5) CLASSIC VANILLA ELDERS (Explorer's Shores elders — now dynamically tinted in their REAL hair, skin & coat colors!)
    if (isAgedStage || job == 56) {
        if (job == 12 || charType == 561) return { 18, true,  false, false, false }; // Royal King
        if (charType == 562 || job == 79) return { 25, false, false, false, false }; // Wise White-Bearded Sage
        if (charType == 669 || job == 83) return { 22, true,  true,  false, false }; // Veteran Elder Soldier M (#80)
        if (charType == 264)              return { 59, true,  true,  false, true  }; // Grizzled Elder Farmer M
        if (charType == 714)              return { 57, true,  true,  false, true  }; // Weathered Elder M
        if (charType == 432)              return { 58, true,  true,  false, true  }; // Winter-Coat Bearded Elder M
        if (charType == 433)              return { 61, true,  true,  false, true  }; // Sweet Granny F
        if (charType == 713)              return { 62, true,  true,  false, true  }; // Elder Farmwife F
        if (charType == 563 || job == 11) return { 49, true,  true,  true,  false }; // Elder Nun F
        return { (sex == 1) ? 56 : 60, true, true, false, true };
    }

    // 6) ADULTS — exact job outfit + randomized hairstyle, dynamically shaded to real live hair, skin, eyes & outfit!
    (void)isStory;
    if (job == 17 || job == 3 || job == 18 || job == 28 || job == 50 || charType == 461 || charType == 463) {
        return { (sex == 1) ? 32 : 33, true, true, true, true }; // Farmers M/F (straw hat preserved!)
    }
    if (job == 5 || charType == 466 || charType == 707) return { (sex == 1) ? 45 : 38, true, true, true, true };
    if (job == 6 || charType == 276 || charType == 280) return { (sex == 1) ? 50 : 51, true, true, true, false };
    if (job == 61 || charType == 259 || charType == 709) return { (sex == 1) ? 52 : 53, true, true, true, false };
    if (job == 60 || charType == 274 || charType == 272) return { (sex == 1) ? 54 : 55, true, true, true, false };
    if (job == 8  || charType == 299) return { 29, true, true, false, true };
    if (job == 4  || job == 82)       return { 16, false, false, false, false };
    if (job == 13 || charType == 265) return { 47, true, true, true, true };
    if (job == 9  || charType == 468) return { 48, true, true, true, false };
    if (job == 14 || charType == 460) return { 42, true, true, true, true };
    if (job == 11 || charType == 563) return { 49, true, true, true, false };

    // Generic Villager / Townsperson fallback
    if (sex == 1) {
        static constexpr int kMFallback[] = { 34, 35, 36, 37 };
        return { kMFallback[(slot >= 0 ? slot : 0) % 4], true, true, true, true };
    } else {
        static constexpr int kFFallback[] = { 38, 39, 40, 41, 42, 43, 44 };
        return { kFFallback[(slot >= 0 ? slot : 0) % 7], true, true, true, true };
    }
}

void DrawCuteHeart(ImDrawList* dl, ImVec2 c, float r, ImU32 fill, ImU32 outline) {
    ImVec2 lC(c.x - r * 0.42f, c.y - r * 0.22f);
    ImVec2 rC(c.x + r * 0.42f, c.y - r * 0.22f);
    float lobeR = r * 0.54f;
    dl->AddCircleFilled(lC, lobeR + 1.4f, outline, 16);
    dl->AddCircleFilled(rC, lobeR + 1.4f, outline, 16);
    dl->AddTriangleFilled(
        ImVec2(c.x - r * 0.98f, c.y - r * 0.04f),
        ImVec2(c.x + r * 0.98f, c.y - r * 0.04f),
        ImVec2(c.x,             c.y + r * 1.04f),
        outline);
    dl->AddCircleFilled(lC, lobeR, fill, 16);
    dl->AddCircleFilled(rC, lobeR, fill, 16);
    dl->AddTriangleFilled(
        ImVec2(c.x - r * 0.88f, c.y - r * 0.05f),
        ImVec2(c.x + r * 0.88f, c.y - r * 0.05f),
        ImVec2(c.x,             c.y + r * 0.92f),
        fill);
    dl->AddCircleFilled(ImVec2(c.x - r * 0.46f, c.y - r * 0.34f), r * 0.16f, IM_COL32(255, 240, 248, 220), 10);
}

void DrawCuteTreeBadge(ImDrawList* dl, ImVec2 c, float s) {
    dl->AddRectFilled(ImVec2(c.x - s * 0.16f, c.y + s * 0.08f),
                      ImVec2(c.x + s * 0.16f, c.y + s * 0.72f),
                      IM_COL32(158, 102, 58, 255), 2.0f);
    dl->AddCircleFilled(ImVec2(c.x - s * 0.34f, c.y - s * 0.02f), s * 0.38f, IM_COL32(62, 186, 108, 255), 14);
    dl->AddCircleFilled(ImVec2(c.x + s * 0.34f, c.y - s * 0.02f), s * 0.38f, IM_COL32(52, 172, 98, 255), 14);
    dl->AddCircleFilled(ImVec2(c.x,             c.y - s * 0.34f), s * 0.44f, IM_COL32(94, 218, 132, 255), 16);
    DrawCuteHeart(dl, ImVec2(c.x + s * 0.24f, c.y - s * 0.36f), s * 0.24f,
                  IM_COL32(255, 138, 182, 255), IM_COL32(90, 24, 52, 220));
}

void DrawRealGamePortrait(ImDrawList* dl, ImVec2 topLeft, float size,
                          const std::string& photoKey, bool isBuilder, bool isStory,
                          uint16_t charType, uint8_t sex, LifeStage stage, uint8_t job,
                          uint16_t hairModel, uint16_t bodyModel, uint16_t faceModel, uint16_t armor,
                          uint16_t hairColor, uint16_t skinColor, uint16_t eyeColor,
                          int builderStyle, int slot, const std::string& name, bool isMemorial,
                          bool useCustomStoryLook = false, bool preserveVanillaElderHair = false) {
    const ImVec2 pMin = topLeft;
    const ImVec2 pMax(topLeft.x + size, topLeft.y + size);
    const bool isPassed = (isMemorial || stage == LifeStage::Passed || stage == LifeStage::Deceased);
    const float rounding = 11.0f;

    // Cozy RPG portrait frame background & stage-colored rim
    ImU32 bgCol = IM_COL32(26, 40, 68, 245);
    ImU32 rimCol = IM_COL32(138, 176, 228, 235);
    if (isBuilder) {
        bgCol  = IM_COL32(66, 50, 22, 245);
        rimCol = IM_COL32(252, 214, 84, 255);
    } else if (isPassed) {
        bgCol  = IM_COL32(34, 38, 60, 238);
        rimCol = IM_COL32(186, 198, 234, 230);
    } else if (stage == LifeStage::Child) {
        bgCol  = IM_COL32(26, 56, 62, 245);
        rimCol = IM_COL32(126, 232, 184, 240);
    } else if (stage == LifeStage::Elder) {
        bgCol  = IM_COL32(48, 36, 70, 245);
        rimCol = IM_COL32(204, 178, 246, 240);
    }
    dl->AddRectFilled(pMin, pMax, bgCol, rounding);

    const ImU32 imgTint = isPassed ? IM_COL32(205, 214, 238, 225) : IM_COL32(255, 255, 255, 255);
    const ImVec2 imgMin(pMin.x + 2.0f, pMin.y + 2.0f);
    const ImVec2 imgMax(pMax.x - 2.0f, pMax.y - 2.0f);

    // Priority 1: Live snapped in-game photo of this character at their current life stage (if taken!)
    if (void* customSrv = DQB2Overlay::GetCustomPortraitSRV(photoKey)) {
        dl->AddImageRounded(reinterpret_cast<ImTextureID>(customSrv), imgMin, imgMax,
                            ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), imgTint, rounding - 2.0f);
    } else {
        const PortraitSpec spec = SelectPortraitSpec(isBuilder, isStory, charType, sex, stage, job,
                                                     hairModel, bodyModel, faceModel,
                                                     builderStyle, slot, name, useCustomStoryLook);
        // For aged Elders (Story Elders + aged Mod-Born/Custom Elders + aged Builder!), shade hair crisp silver/gray (800/801)
        // matching their live 3D silver hair! For native Explorer's Shores Elders (e.g. lilac Granny #69, brown Elder #67),
        // preserve their exact real RAM hair color!
        uint16_t effectiveHairId = hairColor;
        if (!preserveVanillaElderHair &&
            (stage == LifeStage::Elder || stage == LifeStage::Passed || stage == LifeStage::Deceased)) {
            if (isBuilder) {
                // Live Elder Builders already have RAM hairColor = #800 silver (unless custom-dyed in Wardrobe/Dressing Table),
                // and Remembered Builder Ancestors keep their own signature hairColor so every ancestor looks like themselves!
                effectiveHairId = (hairColor >= 800 && hairColor <= 847) ? hairColor : kElderSilverHair;
            } else {
                effectiveHairId = (!spec.recolorSkin && spec.recolorHair) ? 800 : ((slot % 2 == 0) ? 800 : 801);
            }
        }
        const RgbColor hRgb = HairIdToRgb(effectiveHairId);
        const RgbColor sRgb = SkinIdToRgb(skinColor);
        const RgbColor eRgb = EyeIdToRgb(eyeColor);
        RgbColor oRgb = { 0xC8, 0x3A, 0x32 };
        const bool doOutfit = spec.recolorOutfit && BodyAndArmorToOutfitRgb(bodyModel, armor, job, sex, oRgb);
        const bool doEyes   = spec.recolorEyes && (eyeColor >= 848 && eyeColor <= 895);

        // Priority 2: Dynamically shaded 4-channel official DQB2 3D portrait (Hair + Skin + Eye Iris + Outfit Fabric!)
        void* dynSrv = (spec.recolorHair || spec.recolorSkin || doEyes || doOutfit)
            ? DQB2Overlay::GetRecoloredPortraitSRV(spec.tile,
                                                   hRgb.r, hRgb.g, hRgb.b,
                                                   sRgb.r, sRgb.g, sRgb.b,
                                                   spec.recolorHair, spec.recolorSkin,
                                                   eRgb.r, eRgb.g, eRgb.b, doEyes,
                                                   oRgb.r, oRgb.g, oRgb.b, doOutfit)
            : nullptr;

        if (dynSrv) {
            dl->AddImageRounded(reinterpret_cast<ImTextureID>(dynSrv), imgMin, imgMax,
                                ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), imgTint, rounding - 2.0f);
        }
        // Priority 3: Direct canonical tile from official DQB2 portrait atlas (unmodified Story NPCs & Monsters!)
        else if (void* atlasSrv = DQB2Overlay::GetOfficialPortraitAtlasSRV()) {
            int tile = spec.tile;
            if (tile < 0 || tile >= 64) tile = (sex == 1) ? 34 : 38;
            const int col = tile % 8;
            const int row = tile / 8;
            constexpr float kStep = 1.0f / 8.0f;
            constexpr float kPad  = 0.0012f;
            ImVec2 uv0(col * kStep + kPad, row * kStep + kPad);
            ImVec2 uv1((col + 1) * kStep - kPad, (row + 1) * kStep - kPad);
            dl->AddImageRounded(reinterpret_cast<ImTextureID>(atlasSrv), imgMin, imgMax,
                                uv0, uv1, imgTint, rounding - 2.0f);
        } else {
            char ini[2] = { name.empty() ? '?' : name[0], '\0' };
            ImVec2 tsz = ImGui::CalcTextSize(ini);
            dl->AddText(ImVec2(pMin.x + (size - tsz.x) * 0.5f, pMin.y + (size - tsz.y) * 0.5f),
                        IM_COL32(246, 232, 180, 240), ini);
        }
    }

    dl->AddRect(pMin, pMax, rimCol, rounding, 0, 2.2f);

    // Subtle golden halo oval on remembered Elders
    if (isPassed) {
        const float cx = pMin.x + size * 0.5f;
        const float hy = pMin.y + 8.0f;
        ImVec2 haloPts[16];
        for (int i = 0; i < 16; ++i) {
            float a = (6.2831853f * static_cast<float>(i)) / 16.0f;
            haloPts[i] = ImVec2(cx + std::cos(a) * (size * 0.24f), hy + std::sin(a) * 3.5f);
        }
        dl->AddPolyline(haloPts, 16, IM_COL32(255, 238, 156, 220), ImDrawFlags_Closed, 1.8f);
    }
}

} // namespace

// ============================================================================
// PLAYER (BUILDER) PROFILE, AGING, COLLAPSE & DYNASTY SUCCESSION SYSTEM
// ============================================================================
void VillagerLifeSimMod::SyncBuilderProfileFromRam(const DQB2Mem::MemoryBridge& mem) {
    const auto& snap = mem.GetSnapshot();
    if (!snap.inGame) return;

    const uint8_t liveSex = GetEffectiveBuilderSex(mem);
    if (!m_builderProfileInitialized) {
        m_builderProfile.stage               = LifeStage::Adult;
        m_builderProfile.ageDays             = m_childDays;
        m_builderProfile.stageElapsedSeconds = 0.0f;
        m_builderProfile.elderLifespanDays   = RollElderLifespanDays();
        m_builderProfile.generation          = 1;
        m_builderProfile.birthDay            = (std::max)(1, m_currentDay - m_childDays);
        m_builderProfile.youthHairColor      = (snap.builderHairColor >= 800 && snap.builderHairColor <= 847) ? snap.builderHairColor : 806;
        m_builderProfile.eyeColor            = (snap.builderEyeColor >= 848 && snap.builderEyeColor <= 895) ? snap.builderEyeColor : 848;
        m_builderProfile.skinColor           = (snap.builderSkinColor >= 134 && snap.builderSkinColor <= 157) ? snap.builderSkinColor : 136;
        m_builderProfile.sex                 = liveSex;
        m_builderProfile.callingTitle        = "Master Builder";
        m_builderProfile.professionJobId     = DQB2Mem::kBuilderJobId;
        m_builderProfileInitialized          = true;
    } else {
        // Keep stage & ageDays cleanly aligned with NPC day boundaries (Builder is always Adult or Elder, never Child!)
        if (m_builderProfile.stage != LifeStage::Adult && m_builderProfile.stage != LifeStage::Elder) {
            m_builderProfile.stage = LifeStage::Adult;
        }
        if (m_builderProfile.stage == LifeStage::Adult && m_builderProfile.ageDays < m_childDays) {
            m_builderProfile.ageDays = m_childDays;
        } else if (m_builderProfile.stage == LifeStage::Elder && m_builderProfile.ageDays < (m_childDays + m_adultDays)) {
            m_builderProfile.ageDays = m_childDays + m_adultDays;
        }
        m_builderProfile.sex = liveSex;
        if (snap.builderEyeColor >= 848 && snap.builderEyeColor <= 895) {
            m_builderProfile.eyeColor = snap.builderEyeColor;
        }
        if (snap.builderSkinColor >= 134 && snap.builderSkinColor <= 157) {
            m_builderProfile.skinColor = snap.builderSkinColor;
        }
        // Keep youthHairColor synced with Dressing Table edits while Adult; preserve it while Elder!
        if (m_builderProfile.stage == LifeStage::Adult) {
            if (snap.builderHairColor >= 800 && snap.builderHairColor <= 847) {
                m_builderProfile.youthHairColor = snap.builderHairColor;
            }
        } else if (m_builderProfile.youthHairColor < 800 || m_builderProfile.youthHairColor > 847) {
            m_builderProfile.youthHairColor = 806;
        }
        // Two-way sync with in-game Inventory Equipment & native Dressing Table changes!
        if (m_builderLookSyncedThisSession && m_wardrobeSyncGraceSec <= 0.0f) {
            if (snap.builderBodyModel != 0 && snap.builderBodyModel != m_builderProfile.bodyModel) {
                m_builderProfile.bodyModel = (snap.builderBodyModel == 29 || snap.builderBodyModel == 30)
                    ? static_cast<uint16_t>(liveSex == 2 ? 38 : 37)
                    : snap.builderBodyModel;
            }
            if (snap.builderHairModel != 0 && snap.builderHairModel != m_builderProfile.hairModel) {
                m_builderProfile.hairModel = snap.builderHairModel;
                m_builderPortraitStyle = BuilderStyleFromHair3D(liveSex, snap.builderHairModel);
            }
            if (snap.builderFaceModel != 0 && snap.builderFaceModel != m_builderProfile.faceModel) {
                const bool isDefaultFace = (snap.builderFaceModel == 1 || snap.builderFaceModel == 2);
                const bool hasCustomFace = IsSafeBuilderFaceForSex(liveSex, m_builderProfile.faceModel) &&
                                           (m_builderProfile.faceModel != 1 && m_builderProfile.faceModel != 2);
                if (!isDefaultFace || !hasCustomFace) {
                    m_builderProfile.faceModel = snap.builderFaceModel;
                }
            }
        }
    }

    if (m_builderProfile.moodDay != m_currentDay || m_builderProfile.moodReason.empty()) {
        m_builderProfile.dailyMood = LifeSimDialogue::RollDailyMoodForVillager(
            m_builderProfile.personality, m_builderSpouseSlot >= 0, false, false,
            m_rng, m_builderProfile.moodReason);
        m_builderProfile.moodDay = m_currentDay;
    }

    if (m_builderRenameBuf[0] == '\0' && !snap.builderName.empty()) {
        snprintf(m_builderRenameBuf, sizeof(m_builderRenameBuf), "%s", snap.builderName.c_str());
    }
    if (m_builderCallingBuf[0] == '\0') {
        snprintf(m_builderCallingBuf, sizeof(m_builderCallingBuf), "%s",
                 m_builderProfile.callingTitle.empty() ? "Master Builder" : m_builderProfile.callingTitle.c_str());
    }
    if (m_builderTitleBuf[0] == '\0' && !m_builderProfile.nobleTitle.empty()) {
        snprintf(m_builderTitleBuf, sizeof(m_builderTitleBuf), "%s", m_builderProfile.nobleTitle.c_str());
    }
    if (m_builderEstateBuf[0] == '\0' && !m_builderProfile.estateName.empty()) {
        snprintf(m_builderEstateBuf, sizeof(m_builderEstateBuf), "%s", m_builderProfile.estateName.c_str());
    }
}

void VillagerLifeSimMod::UpdatePlayerAgingAndCollapse(float dt, DQB2Mem::MemoryBridge& mem) {
    if (m_playerElderBannerSec > 0.0f) {
        m_playerElderBannerSec = (std::max)(0.0f, m_playerElderBannerSec - dt);
    }
    if (m_wardrobeSyncGraceSec > 0.0f) {
        m_wardrobeSyncGraceSec = (std::max)(0.0f, m_wardrobeSyncGraceSec - dt);
    }

    // Detect when DQB2's native Dressing Table, Inventory, Pause Menu, Workbench, Map, or Cutscene is open!
    // In all native DQB2 menus/wardrobes, either a Preview Doll is active OR world TimeOfDay freezes!
    const float curTod = mem.GetSnapshot().timeOfDay;
    if (m_lastTodForMenuPause >= 0.0f && std::fabs(curTod - m_lastTodForMenuPause) < 0.0001f) {
        m_todUnchangedSec += dt;
    } else {
        m_todUnchangedSec = 0.0f;
    }
    m_lastTodForMenuPause = curTod;

    bool userFrozeClock = false;
    if (auto* tc = ModManager::Instance().FindModById("time_and_clock")) {
        userFrozeClock = tc->QueryFlag("time.frozen");
    }
    const bool nativeWardrobeOpen = mem.IsNativeWardrobeOrMenuOpen();
    m_agingPausedByNativeMenu = nativeWardrobeOpen || (!userFrozeClock && m_todUnchangedSec >= 0.35f);

    // On save reload, restore a succeeded/customized Builder's saved 3D Hair, Face & Outfit once live PlayerActor locks on
    // (Wait cleanly if the player immediately opened Inventory / Dressing Table!).
    if (m_builderProfileInitialized && !m_builderLookSyncedThisSession &&
        mem.IsBuilderLiveAppearanceReady() && !nativeWardrobeOpen) {
        m_builderLookSyncedThisSession = true;
        if (m_builderProfile.hairModel != 0 || m_builderProfile.faceModel != 0 || m_builderProfile.bodyModel != 0) {
            DQB2Mem::MemoryBridge::BuilderAppearanceRequest req;
            req.changeColors    = true;
            req.hairColor       = (m_builderProfile.stage == LifeStage::Elder)
                                  ? kElderSilverHair
                                  : ((m_builderProfile.youthHairColor >= 800 && m_builderProfile.youthHairColor <= 847)
                                     ? m_builderProfile.youthHairColor : 806);
            req.eyeColor        = m_builderProfile.eyeColor;
            req.skinColor       = m_builderProfile.skinColor;
            req.changeHairModel = (m_builderProfile.hairModel != 0);
            req.newHairModel    = m_builderProfile.hairModel;
            req.changeFaceModel = (m_builderProfile.faceModel != 0);
            req.newFaceModel    = m_builderProfile.faceModel;
            req.changeBodyModel = (m_builderProfile.bodyModel != 0 && m_builderProfile.bodyModel != 29 && m_builderProfile.bodyModel != 30);
            req.newBodyModel    = m_builderProfile.bodyModel;
            req.newArmorItemId  = FindBuilderOutfitItemId(m_builderProfile.bodyModel);
            m_wardrobeSyncGraceSec = 1.5f;
            mem.QueueBuilderAppearanceUpdate(req);
        }
    }

    if (m_playerCollapseVignetteActive) {
        if (nativeWardrobeOpen) return; // Never open Succession on top of an active Dressing Table!
        m_playerCollapseTimerSec += dt;
        if (m_playerCollapseTimerSec >= 2.1f) {
            m_playerCollapseVignetteActive = false;
            m_playerCollapseTimerSec = 0.0f;
            OpenPlayerSuccessionModal(mem);
        }
        return;
    }

    if (!m_enablePlayerAging || !m_enablePlayerFastAgingTest || m_successionModalOpen) {
        return;
    }

    // Brief 3s settle grace right after entering an island so visuals & actor lock-on are ready.
    // Also pause aging while customizing in [H]/[J]/[F1], paused manually, OR inside DQB2's native Dressing Table / Inventory / Pause Menu!
    if (m_worldLoadedSeconds < 3.0f || !m_builderProfileInitialized || m_pausePlayerAging ||
        ModManager::Instance().IsInteractiveOverlayOpen() || m_agingPausedByNativeMenu) {
        return;
    }

    m_builderProfile.stageElapsedSeconds += dt;
    if (m_builderProfile.stage == LifeStage::Adult) {
        if (m_builderProfile.stageElapsedSeconds >= (std::max)(5.0f, m_playerTestAdultSeconds)) {
            TriggerPlayerElderTransition(mem);
        }
    } else if (m_builderProfile.stage == LifeStage::Elder) {
        if (m_builderProfile.stageElapsedSeconds >= (std::max)(5.0f, m_playerTestElderSeconds)) {
            TriggerPlayerCollapse(mem);
        }
    }
}

void VillagerLifeSimMod::TriggerPlayerElderTransition(DQB2Mem::MemoryBridge& mem) {
    const auto& snap = mem.GetSnapshot();
    if (m_builderProfile.stage == LifeStage::Adult &&
        snap.builderHairColor >= 800 && snap.builderHairColor <= 847 && snap.builderHairColor != kElderSilverHair) {
        m_builderProfile.youthHairColor = snap.builderHairColor;
    }
    m_builderProfile.stage               = LifeStage::Elder;
    m_builderProfile.ageDays             = m_childDays + m_adultDays;
    m_builderProfile.stageElapsedSeconds = 0.0f;
    m_builderProfile.elderLifespanDays   = RollElderLifespanDays();
    m_playerElderBannerSec               = 5.0f;

    // Visually age the live 3D Builder: crisp silver-white hair (#800)!
    DQB2Mem::MemoryBridge::BuilderAppearanceRequest req;
    req.changeColors = true;
    req.hairColor    = kElderSilverHair;
    req.eyeColor     = m_builderProfile.eyeColor;
    req.skinColor    = m_builderProfile.skinColor;
    mem.QueueBuilderAppearanceUpdate(req);

    std::string bName = snap.builderName.empty() ? "Builder" : snap.builderName;
    RecordChronicle(bName + " entered their Elder years with silver hair and a lifetime of stories.", false);
    DQB2Log::Write("PlayerAging: '%s' (Gen %d) aged into ELDER! Applied live 3D silver hair (#%u).",
                   bName.c_str(), m_builderProfile.generation, static_cast<unsigned>(kElderSilverHair));
    SaveStateFile();
}

void VillagerLifeSimMod::TriggerPlayerCollapse(DQB2Mem::MemoryBridge& mem) {
    DismissWorldPopups();
    m_bestowModalOpen = false;
    m_giftModalOpen   = false;
    m_playerCollapseVignetteActive = true;
    m_playerCollapseTimerSec       = 0.0f;
    const auto& snap = mem.GetSnapshot();
    DQB2Log::Write("PlayerAging: '%s' (Gen %d) reached end of Elder life -> starting peaceful collapse vignette!",
                   snap.builderName.c_str(), m_builderProfile.generation);
}

SuccessionChildOption VillagerLifeSimMod::BuildAutoTestChildForPlayer(const DQB2Mem::MemoryBridge& mem) {
    const auto& snap = mem.GetSnapshot();
    const uint8_t bSex   = GetEffectiveBuilderSex(mem);
    const std::string bName = snap.builderName.empty() ? "Builder" : snap.builderName;

    // ONLY use a town NPC as co-parent if the Builder is ACTUALLY MARRIED to them (and NEVER a parent/relative!).
    // If the Builder is single/unmarried, create a randomized off-island partner who doesn't exist in town
    // so we NEVER steal Malroth/villagers or accidentally pair someone with their own father/mother!
    const VillagerRecord* coParent = nullptr;
    if (m_builderSpouseSlot > 0) {
        auto sit = m_villagers.find(static_cast<uint32_t>(m_builderSpouseSlot));
        if (sit != m_villagers.end() && sit->second.isAlive && sit->second.isMarriedToBuilder) {
            const int spSlot = static_cast<int>(sit->second.slot);
            const bool isOwnParent = (spSlot == m_builderProfile.parentASlot || spSlot == m_builderProfile.parentBSlot ||
                                      (!m_builderProfile.parentAName.empty() && sit->second.name == m_builderProfile.parentAName) ||
                                      (!m_builderProfile.parentBName.empty() && sit->second.name == m_builderProfile.parentBName));
            if (!isOwnParent) {
                coParent = &sit->second;
            }
        }
    }

    std::uniform_int_distribution<int> coin(0, 1);
    std::uniform_int_distribution<int> pct(1, 100);
    std::uniform_int_distribution<int> persDist(0, static_cast<int>(LifeSimDialogue::Personality::COUNT) - 1);

    SuccessionChildOption opt;
    opt.isAutoTestChild = true;
    opt.existingNpcSlot = 0;
    opt.sex             = coin(m_rng) ? 1 : 2;
    opt.name            = GenerateChildName(opt.sex);
    opt.currentStage    = LifeStage::Child; // Will grow up into an Adult when selected!
    opt.generation      = m_builderProfile.generation + 1;
    opt.personality     = static_cast<LifeSimDialogue::Personality>(persDist(m_rng));
    opt.hairModel       = PickDistinctBuilderHair(opt.sex, m_builderProfile.hairModel, m_rng);
    opt.portraitStyle   = BuilderStyleFromHair3D(opt.sex, opt.hairModel);
    opt.faceModel       = MatchBuilderFaceToHair(opt.sex, opt.hairModel, m_builderProfile.faceModel, m_rng);

    const uint16_t bHair = (m_builderProfile.youthHairColor >= 800 && m_builderProfile.youthHairColor <= 847)
                           ? m_builderProfile.youthHairColor : 806;
    const uint16_t bEye  = m_builderProfile.eyeColor;
    const uint16_t bSkin = m_builderProfile.skinColor;

    if (coParent) {
        opt.otherParentSlot = static_cast<int>(coParent->slot);
        opt.otherParentName = coParent->name;
        opt.otherParentSex  = coParent->sex;

        int hRoll = pct(m_rng);
        opt.hairColor = (hRoll <= 35) ? bHair : ((hRoll <= 70) ? coParent->baseHairColor : BlendHairColor(bHair, coParent->baseHairColor));
        int eRoll = pct(m_rng);
        opt.eyeColor  = (eRoll <= 40) ? bEye : ((eRoll <= 80) ? coParent->eyeColor : BlendEyeColor(bEye, coParent->eyeColor));
        int sRoll = pct(m_rng);
        opt.skinColor = (sRoll <= 40) ? bSkin : ((sRoll <= 75) ? coParent->skinColor : BlendSkinColor(bSkin, coParent->skinColor));

        opt.job = (pct(m_rng) <= 60) ? m_builderProfile.professionJobId : coParent->job;
        opt.socialClass = (static_cast<int>(m_builderProfile.socialClass) >= static_cast<int>(GetEffectiveSocialClass(*coParent)))
                          ? m_builderProfile.socialClass : GetEffectiveSocialClass(*coParent);
        opt.nobleTitle   = !m_builderProfile.nobleTitle.empty() ? m_builderProfile.nobleTitle : GetEffectiveNobleTitle(*coParent);
        opt.callingTitle = !m_builderProfile.callingTitle.empty() ? m_builderProfile.callingTitle : GetEffectiveCallingTitle(*coParent);
        opt.estateName   = !m_builderProfile.estateName.empty() ? m_builderProfile.estateName : coParent->estateName;
        opt.traitHeritage = std::string("Inherited ") + DescribeHairColor(opt.hairColor) + " hair & traits from " + bName + " and " + coParent->name;
    } else {
        // Randomized off-island / distant partner who doesn't exist in town (never collides with real villagers or relatives!)
        static constexpr uint16_t kDistHair[] = { 802, 804, 805, 806, 807, 809, 811, 813, 816, 821, 825, 830, 836, 845 };
        // Vivid, high-contrast eye colors (exclude pure silver-white #848 & pale #849 so irises/pupils always pop!)
        static constexpr uint16_t kDistEye[]  = { 851, 854, 855, 859, 867, 870, 874, 875, 878, 879, 883, 886 };
        static constexpr uint16_t kDistSkin[] = { 134, 135, 136, 137, 142, 143, 144, 150, 151 };

        const uint8_t pSex = (bSex == 1) ? 2 : 1;
        std::string pName = GenerateChildName(pSex);
        for (int tries = 0; tries < 8; ++tries) {
            if (pName != bName && pName != opt.name &&
                pName != m_builderProfile.parentAName && pName != m_builderProfile.parentBName) {
                break;
            }
            pName = GenerateChildName(pSex);
        }
        const uint16_t pHair = kDistHair[std::uniform_int_distribution<size_t>(0, (sizeof(kDistHair)/sizeof(kDistHair[0])) - 1)(m_rng)];
        const uint16_t pEye  = kDistEye[std::uniform_int_distribution<size_t>(0, (sizeof(kDistEye)/sizeof(kDistEye[0])) - 1)(m_rng)];
        const uint16_t pSkin = kDistSkin[std::uniform_int_distribution<size_t>(0, (sizeof(kDistSkin)/sizeof(kDistSkin[0])) - 1)(m_rng)];

        opt.otherParentSlot = -1;
        opt.otherParentName = pName;
        opt.otherParentSex  = pSex;

        int hRoll = pct(m_rng);
        opt.hairColor = (hRoll <= 35) ? bHair : ((hRoll <= 70) ? pHair : BlendHairColor(bHair, pHair));
        int eRoll = pct(m_rng);
        opt.eyeColor  = (eRoll <= 40) ? bEye : ((eRoll <= 80) ? pEye : BlendEyeColor(bEye, pEye));
        int sRoll = pct(m_rng);
        opt.skinColor = (sRoll <= 40) ? bSkin : ((sRoll <= 75) ? pSkin : BlendSkinColor(bSkin, pSkin));

        opt.job          = m_builderProfile.professionJobId;
        opt.socialClass  = m_builderProfile.socialClass;
        opt.nobleTitle   = m_builderProfile.nobleTitle;
        opt.callingTitle = m_builderProfile.callingTitle.empty() ? "Master Builder" : m_builderProfile.callingTitle;
        opt.estateName   = m_builderProfile.estateName;
        opt.traitHeritage = std::string("Inherited ") + DescribeHairColor(opt.hairColor) + " hair & traits from " + bName + " and " + pName + " (Distant Partner)";
    }
    opt.bodyModel = PickRandomBuilderOutfit(opt.sex, opt.job, m_builderProfile.bodyModel, m_rng);
    return opt;
}

void VillagerLifeSimMod::RollRandomNewPersonDraft() {
    static constexpr uint16_t kRandHair[] = {
        802, 803, 804, 805, 806, 807, 809, 811, 812, 813, 816, 821, 822, 823, 825, 830, 836, 845
    };
    // Vivid, crisp natural & anime eye colors (skip #848 pure white / #849 pale silver & #892 pale peach!)
    static constexpr uint16_t kRandEye[] = {
        850, 851, 854, 855, 859, 863, 867, 870, 871, 874, 875, 878, 879, 883, 886, 891, 895
    };
    static constexpr uint16_t kRandSkin[] = {
        134, 135, 136, 137, 142, 143, 144, 150, 151, 152
    };
    struct NewCalling { const char* title; uint8_t job; };
    static const NewCalling kRandCallings[] = {
        { "Master Builder",  250 },
        { "Farmer",          17  },
        { "Baker",           81  },
        { "Blacksmith",      49  },
        { "Merchant",        5   },
        { "Knight",          6   },
        { "Bard",            13  },
        { "Scholar",         79  },
        { "Cleric",          11  },
        { "Miner",           4   },
        { "Sailor",          7   },
        { "Dancer",          9   },
        { "Wandering Hero",  250 },
    };

    std::uniform_int_distribution<int> coin(0, 1);
    std::uniform_int_distribution<int> persDist(0, static_cast<int>(LifeSimDialogue::Personality::COUNT) - 1);
    std::uniform_int_distribution<size_t> hDist(0, (sizeof(kRandHair) / sizeof(kRandHair[0])) - 1);
    std::uniform_int_distribution<size_t> eDist(0, (sizeof(kRandEye) / sizeof(kRandEye[0])) - 1);
    std::uniform_int_distribution<size_t> sDist(0, (sizeof(kRandSkin) / sizeof(kRandSkin[0])) - 1);
    std::uniform_int_distribution<size_t> cDist(0, (sizeof(kRandCallings) / sizeof(kRandCallings[0])) - 1);

    m_newPersonDraft.sex             = coin(m_rng) ? 1 : 2;
    m_newPersonDraft.name            = GenerateChildName(m_newPersonDraft.sex);
    m_newPersonDraft.hairColor       = kRandHair[hDist(m_rng)];
    m_newPersonDraft.eyeColor        = kRandEye[eDist(m_rng)];
    m_newPersonDraft.skinColor       = kRandSkin[sDist(m_rng)];
    m_newPersonDraft.hairModel       = PickDistinctBuilderHair(m_newPersonDraft.sex, m_builderProfile.hairModel, m_rng);
    m_newPersonDraft.portraitStyle   = BuilderStyleFromHair3D(m_newPersonDraft.sex, m_newPersonDraft.hairModel);
    m_newPersonDraft.faceModel       = MatchBuilderFaceToHair(m_newPersonDraft.sex, m_newPersonDraft.hairModel, m_builderProfile.faceModel, m_rng);
    m_newPersonDraft.personality     = static_cast<LifeSimDialogue::Personality>(persDist(m_rng));
    const auto& nc                   = kRandCallings[cDist(m_rng)];
    m_newPersonDraft.callingTitle    = nc.title;
    m_newPersonDraft.professionJobId = nc.job;
    m_newPersonDraft.bodyModel       = PickRandomBuilderOutfit(m_newPersonDraft.sex, nc.job, m_builderProfile.bodyModel, m_rng);
}

void VillagerLifeSimMod::OpenPlayerSuccessionModal(DQB2Mem::MemoryBridge& mem) {
    m_successionChildren.clear();
    m_successionAutoChildCreated = false;
    m_successionAutoChildNote.clear();

    // 1) Collect ALL real living biological children of the current Builder!
    for (const auto& kv : m_villagers) {
        const auto& v = kv.second;
        if (!v.isAlive || v.stage == LifeStage::Deceased || v.stage == LifeStage::Passed) continue;
        if (v.parentASlot != 0 && v.parentBSlot != 0) continue;

        SuccessionChildOption opt;
        opt.isAutoTestChild = false;
        opt.existingNpcSlot = v.slot;
        opt.name            = v.name;
        opt.sex             = v.sex;
        opt.currentStage    = v.stage;
        opt.generation      = (std::max)(m_builderProfile.generation + 1, v.generation);
        opt.hairColor       = v.baseHairColor;
        opt.eyeColor        = v.eyeColor;
        opt.skinColor       = v.skinColor;
        ResolveVillagerDisplayParts(v, LifeStage::Adult, opt.bodyModel, opt.hairModel, opt.faceModel);
        if (opt.hairModel == 0 || opt.hairModel == 34 || opt.hairModel == 35) {
            opt.hairModel = PickDistinctBuilderHair(v.sex, m_builderProfile.hairModel, m_rng);
        }
        opt.portraitStyle   = BuilderStyleFromHair3D(v.sex, opt.hairModel);
        // Keep the child's real unique inherited 3D face (matched to their portrait!) so grown children look genuinely distinct!
        if (!IsSafeBuilderFaceForSex(v.sex, opt.faceModel)) {
            opt.faceModel = MatchBuilderFaceToHair(v.sex, opt.hairModel, m_builderProfile.faceModel, m_rng);
        }
        opt.job             = (v.stage == LifeStage::Child && v.adultJob != 0) ? v.adultJob : v.job;
        if (opt.bodyModel == 0 || opt.bodyModel == 29 || opt.bodyModel == 30 ||
            opt.bodyModel == 123 || opt.bodyModel == 127 || opt.bodyModel == m_builderProfile.bodyModel) {
            opt.bodyModel = PickRandomBuilderOutfit(v.sex, opt.job, m_builderProfile.bodyModel, m_rng);
        }
        opt.personality     = v.personality;
        opt.socialClass     = GetEffectiveSocialClass(v);
        opt.nobleTitle      = GetEffectiveNobleTitle(v);
        opt.callingTitle    = GetEffectiveCallingTitle(v);
        opt.estateName      = v.estateName;
        if (v.parentASlot == 0) {
            opt.otherParentSlot = v.parentBSlot;
            opt.otherParentName = v.parentBName;
            opt.otherParentSex  = v.parentBSex;
        } else {
            opt.otherParentSlot = v.parentASlot;
            opt.otherParentName = v.parentAName;
            opt.otherParentSex  = v.parentASex;
        }
        opt.traitHeritage = v.traitHeritage;
        m_successionChildren.push_back(std::move(opt));
    }

    // 2) Test Mode helper: if Player has no living child yet, auto-create a blended test child with an NPC!
    if (m_successionChildren.empty() && m_playerTestAutoChild) {
        auto autoChild = BuildAutoTestChildForPlayer(mem);
        m_successionAutoChildCreated = true;
        m_successionAutoChildNote = "Test Mode: Automatically created your child " + autoChild.name +
            " (with " + autoChild.otherParentName + ") so you can test 'Become Your Child' right away!";
        m_successionChildren.push_back(std::move(autoChild));
    }

    m_successionSelectedChildIdx = 0;
    RollRandomNewPersonDraft();
    m_successionModalOpen = true;
}

int VillagerLifeSimMod::ArchiveDepartingBuilder(const DQB2Mem::MemoryBridge& mem, const std::string& extraChildName) {
    const auto& snap = mem.GetSnapshot();
    const std::string oldName = snap.builderName.empty() ? "Builder" : snap.builderName;
    if (m_nextBuilderAncestorId < 1000) m_nextBuilderAncestorId = 1000;
    const int ancId = m_nextBuilderAncestorId++;

    BuilderAncestorRecord anc;
    anc.ancestorId    = ancId;
    anc.name          = oldName;
    anc.sex           = GetEffectiveBuilderSex(mem);
    anc.generation    = m_builderProfile.generation;
    anc.birthDay      = m_builderProfile.birthDay;
    anc.passedDay     = m_currentDay;
    anc.baseHairColor = (m_builderProfile.youthHairColor >= 800 && m_builderProfile.youthHairColor <= 847)
                        ? m_builderProfile.youthHairColor : snap.builderHairColor;
    anc.skinColor     = m_builderProfile.skinColor;
    anc.eyeColor      = m_builderProfile.eyeColor;
    anc.portraitStyle = m_builderPortraitStyle;
    anc.hairModel     = m_builderProfile.hairModel;
    anc.faceModel     = m_builderProfile.faceModel;
    anc.bodyModel     = m_builderProfile.bodyModel;
    anc.personality   = m_builderProfile.personality;
    anc.socialClass   = m_builderProfile.socialClass;
    anc.nobleTitle    = m_builderProfile.nobleTitle;
    anc.callingTitle  = m_builderProfile.callingTitle.empty() ? "Master Builder" : m_builderProfile.callingTitle;
    anc.estateName    = m_builderProfile.estateName;
    anc.parentASlot   = m_builderProfile.parentASlot;
    anc.parentBSlot   = m_builderProfile.parentBSlot;
    anc.parentAName   = m_builderProfile.parentAName;
    anc.parentBName   = m_builderProfile.parentBName;

    if (m_builderSpouseSlot > 0) {
        auto sit = m_villagers.find(static_cast<uint32_t>(m_builderSpouseSlot));
        if (sit != m_villagers.end()) {
            anc.spouseName = sit->second.name;
            sit->second.isMarriedToBuilder = false;
            AddNpcMemory(sit->second, oldName, 0,
                         "Mourned the peaceful passing of my beloved spouse " + oldName + ".");
        }
    }
    m_builderSpouseSlot = -1;

    // Re-parent all existing Builder children to -ancId so they remain children of the departed Builder!
    for (auto& kv : m_villagers) {
        auto& v = kv.second;
        if (v.parentASlot == 0) {
            v.parentASlot = -ancId;
            if (v.parentAName.empty()) v.parentAName = oldName;
            anc.childrenNames.push_back(v.name);
        } else if (v.parentBSlot == 0) {
            v.parentBSlot = -ancId;
            if (v.parentBName.empty()) v.parentBName = oldName;
            anc.childrenNames.push_back(v.name);
        }
        // Reset romantic hearts cleanly for the new generation
        v.isMarriedToBuilder = false;
        if (v.playerAffinity > 30) v.playerAffinity = 20;
    }
    if (!extraChildName.empty() &&
        std::find(anc.childrenNames.begin(), anc.childrenNames.end(), extraChildName) == anc.childrenNames.end()) {
        anc.childrenNames.push_back(extraChildName);
    }

    m_builderAncestors.push_back(anc);

    // Also record in Memorials so the late Builder is remembered alongside village Elders!
    VillagerRecord memRec;
    memRec.slot          = 0;
    memRec.isStory       = true;
    memRec.name          = oldName;
    memRec.sex           = anc.sex;
    memRec.island        = snap.currentIsland;
    memRec.job           = m_builderProfile.professionJobId;
    memRec.stage         = LifeStage::Passed;
    memRec.ageDays       = m_builderProfile.ageDays;
    memRec.generation    = anc.generation;
    memRec.personality   = anc.personality;
    memRec.baseHairColor = anc.baseHairColor;
    memRec.skinColor     = anc.skinColor;
    memRec.eyeColor      = anc.eyeColor;
    memRec.adultHair     = anc.hairModel ? anc.hairModel : static_cast<uint16_t>(anc.sex == 1 ? 41 : 42);
    memRec.adultFace     = anc.faceModel ? anc.faceModel : static_cast<uint16_t>(anc.sex == 1 ? 1 : 2);
    memRec.adultBody     = anc.bodyModel ? anc.bodyModel : static_cast<uint16_t>(anc.sex == 1 ? 37 : 38);
    memRec.elderHair     = memRec.adultHair;
    memRec.elderFace     = memRec.adultFace;
    memRec.elderBody     = memRec.adultBody;
    memRec.liveHair      = memRec.adultHair;
    memRec.liveFace      = memRec.adultFace;
    memRec.liveBody      = memRec.adultBody;
    memRec.isStoryReplaced = true;
    memRec.socialClass   = static_cast<int>(anc.socialClass);
    memRec.nobleTitle    = anc.nobleTitle;
    memRec.callingTitle  = anc.callingTitle;
    memRec.estateName    = anc.estateName;
    memRec.parentASlot   = anc.parentASlot;
    memRec.parentBSlot   = anc.parentBSlot;
    memRec.parentAName   = anc.parentAName;
    memRec.parentBName   = anc.parentBName;
    memRec.childrenNames = anc.childrenNames;
    memRec.childrenCount = static_cast<int>(anc.childrenNames.size());
    memRec.birthDay      = anc.birthDay;
    memRec.passedDay     = m_currentDay;
    memRec.isAlive       = false;
    m_memorial.push_back(std::move(memRec));

    RecordChronicle(oldName + " (Gen " + std::to_string(anc.generation) + ", " + anc.callingTitle +
                    ") passed away peacefully on Day " + std::to_string(m_currentDay) + ".", false);
    return ancId;
}

void VillagerLifeSimMod::ApplySuccessionAsChild(DQB2Mem::MemoryBridge& mem, const SuccessionChildOption& opt) {
    const auto& snap = mem.GetSnapshot();
    const std::string departedName = snap.builderName.empty() ? "Builder" : snap.builderName;
    const uint8_t departedSex      = GetEffectiveBuilderSex(mem);
    const int ancId = ArchiveDepartingBuilder(mem, opt.isAutoTestChild ? opt.name : "");

    // If this child was a live generic villager in town, cleanly absorb/retire their old NPC body so there is ZERO clone!
    if (!opt.isAutoTestChild && opt.existingNpcSlot >= DQB2Mem::kGenericSlotStart) {
        auto cit = m_villagers.find(opt.existingNpcSlot);
        if (cit != m_villagers.end()) {
            const uint16_t oldCt = cit->second.charType;
            float cx = 0.0f, cy = 0.0f, cz = 0.0f;
            mem.GetLiveActorPosition(oldCt, opt.existingNpcSlot, cx, cy, cz);
            mem.RetireCorpseSlot(opt.existingNpcSlot, oldCt, cx, cy, cz);
            mem.RetireNpcSlot(opt.existingNpcSlot);
            if (m_selectedSlot == static_cast<int>(opt.existingNpcSlot)) m_selectedSlot = -1;
            m_villagers.erase(cit);
        }
    }

    // Link surviving Mom/Dad warmly as your parent (not spouse!)
    if (opt.otherParentSlot > 0) {
        auto pit = m_villagers.find(static_cast<uint32_t>(opt.otherParentSlot));
        if (pit != m_villagers.end()) {
            if (std::find(pit->second.childrenNames.begin(), pit->second.childrenNames.end(), opt.name) == pit->second.childrenNames.end()) {
                pit->second.childrenNames.push_back(opt.name);
                pit->second.childrenCount = static_cast<int>(pit->second.childrenNames.size());
            }
            pit->second.playerAffinity = (std::max)(pit->second.playerAffinity, 60);
            AddNpcMemory(pit->second, opt.name, 1,
                         "So proud of my child " + opt.name + " growing up and carrying on " + departedName + "'s legacy!");
        }
    }

    // Populate the new Adult Builder Profile as the child!
    m_builderProfile                     = BuilderProfile{};
    m_builderProfile.stage               = LifeStage::Adult;
    m_builderProfile.ageDays             = m_childDays;
    m_builderProfile.stageElapsedSeconds = 0.0f;
    m_builderProfile.elderLifespanDays   = RollElderLifespanDays();
    m_builderProfile.generation          = opt.generation;
    m_builderProfile.birthDay            = (std::max)(1, m_currentDay - m_childDays);
    m_builderProfile.youthHairColor      = opt.hairColor;
    m_builderProfile.eyeColor            = opt.eyeColor;
    m_builderProfile.skinColor           = opt.skinColor;
    m_builderProfile.sex                 = opt.sex;
    m_builderProfile.personality         = opt.personality;
    m_builderProfile.socialClass         = opt.socialClass;
    m_builderProfile.nobleTitle          = opt.nobleTitle;
    m_builderProfile.callingTitle        = opt.callingTitle.empty() ? "Master Builder" : opt.callingTitle;
    m_builderProfile.estateName          = opt.estateName;
    m_builderProfile.professionJobId     = (opt.job != 0 && opt.job != 35) ? opt.job : DQB2Mem::kBuilderJobId;
    m_builderProfile.parentASlot         = -ancId;
    m_builderProfile.parentAName         = departedName;
    m_builderProfile.parentASex          = departedSex;
    m_builderProfile.parentBSlot         = opt.otherParentSlot;
    m_builderProfile.parentBName         = opt.otherParentName;
    m_builderProfile.parentBSex          = opt.otherParentSex;
    m_builderProfile.traitHeritage       = opt.traitHeritage;
    const uint16_t chosenHair3D = (opt.hairModel != 0 && opt.hairModel != 34 && opt.hairModel != 35)
        ? opt.hairModel : BuilderHair3DFromStyle(opt.sex, opt.portraitStyle);
    const uint16_t chosenFace3D = IsSafeBuilderFaceForSex(opt.sex, opt.faceModel)
        ? opt.faceModel : PickDistinctBuilderFace(opt.sex, 0, m_rng);
    const uint16_t chosenBody3D = (opt.bodyModel != 0 && opt.bodyModel != 29 && opt.bodyModel != 30)
        ? opt.bodyModel : PickRandomBuilderOutfit(opt.sex, opt.job, 0, m_rng);

    m_builderProfile.hairModel           = chosenHair3D;
    m_builderProfile.faceModel           = chosenFace3D;
    m_builderProfile.bodyModel           = chosenBody3D;
    m_builderProfileInitialized          = true;
    m_builderLookSyncedThisSession       = true;

    m_builderPortraitStyle = BuilderStyleFromHair3D(opt.sex, chosenHair3D);
    m_builderSexOverride   = 0; // Follow live RAM body!
    m_savedBuilderName     = opt.name; // CRITICAL: prevent save-switch reset when Builder name updates!
    m_builderLastChildDay  = -999;
    DQB2Overlay::DeleteCustomPortrait("builder"); // Don't keep previous Builder's snapped photo on the new heir!

    snprintf(m_builderRenameBuf,  sizeof(m_builderRenameBuf),  "%s", opt.name.c_str());
    snprintf(m_builderTitleBuf,   sizeof(m_builderTitleBuf),   "%s", m_builderProfile.nobleTitle.c_str());
    snprintf(m_builderCallingBuf, sizeof(m_builderCallingBuf), "%s", m_builderProfile.callingTitle.c_str());
    snprintf(m_builderEstateBuf,  sizeof(m_builderEstateBuf),  "%s", m_builderProfile.estateName.c_str());

    // Transform live 3D Builder in game RAM & PlayerActor immediately (unique face + hair + new clothed outfit)!
    DQB2Mem::MemoryBridge::BuilderAppearanceRequest req;
    req.changeName      = true;
    req.newName         = opt.name;
    req.changeColors    = true;
    req.hairColor       = opt.hairColor;
    req.eyeColor        = opt.eyeColor;
    req.skinColor       = opt.skinColor;
    req.changeSex       = true;
    req.newSex          = opt.sex;
    req.changeHairModel = true;
    req.newHairModel    = chosenHair3D;
    req.changeFaceModel = true;
    req.newFaceModel    = chosenFace3D;
    req.changeBodyModel = true;
    req.newBodyModel    = chosenBody3D;
    req.newArmorItemId  = FindBuilderOutfitItemId(chosenBody3D);
    req.restoreFullHp   = true;
    m_wardrobeSyncGraceSec = 1.8f;
    mem.QueueBuilderAppearanceUpdate(req);

    // Ensure the player has a real placeable Dressing Table (in-game wardrobe!) to test vanilla customization too!
    bool giftedDresser = false;
    if (mem.CountItemOwned(DQB2Mem::WardrobeId::ItemDressingTable) == 0) {
        giftedDresser = mem.GiveItemReward(DQB2Mem::WardrobeId::ItemDressingTable, 1);
    }

    m_successionModalOpen = false;
    m_familyTreeFocusSlot = 0;
    m_familyTreeFocusName = opt.name;

    RecordChronicle(opt.name + " (Adult, Gen " + std::to_string(opt.generation) + ") inherited " + departedName + "'s hammer and became the new Builder!", false);
    ModManager::Instance().PushToast("Dynasty Succession!",
        "You are now " + opt.name + " (Adult, Gen " + std::to_string(opt.generation) + ")!" +
        (giftedDresser ? " A Dressing Table was added to your inventory (or open [H] -> My Profile Wardrobe)!" : " Open [H] -> My Profile Wardrobe to customize anytime!"),
        6.5f);
    DQB2Log::Write("PlayerSuccession: Succeeded as child '%s' (sex=%u, Gen %d, face=%u hairMdl=%u body=%u, hair=#%u eye=#%u skin=#%u, parents=%s & %s)",
                   opt.name.c_str(), opt.sex, opt.generation, chosenFace3D, chosenHair3D, chosenBody3D,
                   opt.hairColor, opt.eyeColor, opt.skinColor,
                   departedName.c_str(), opt.otherParentName.c_str());
    SaveStateFile();
}

void VillagerLifeSimMod::ApplySuccessionAsNewPerson(DQB2Mem::MemoryBridge& mem) {
    const auto& snap = mem.GetSnapshot();
    const std::string departedName = snap.builderName.empty() ? "Builder" : snap.builderName;
    ArchiveDepartingBuilder(mem, "");

    const auto& d = m_newPersonDraft;
    m_builderProfile                     = BuilderProfile{};
    m_builderProfile.stage               = LifeStage::Adult;
    m_builderProfile.ageDays             = m_childDays;
    m_builderProfile.stageElapsedSeconds = 0.0f;
    m_builderProfile.elderLifespanDays   = RollElderLifespanDays();
    m_builderProfile.generation          = 1;
    m_builderProfile.birthDay            = (std::max)(1, m_currentDay - m_childDays);
    m_builderProfile.youthHairColor      = d.hairColor;
    m_builderProfile.eyeColor            = d.eyeColor;
    m_builderProfile.skinColor           = d.skinColor;
    m_builderProfile.sex                 = d.sex;
    m_builderProfile.personality         = d.personality;
    m_builderProfile.socialClass         = LifeSimDialogue::SocialClass::Commoner;
    m_builderProfile.nobleTitle.clear();
    m_builderProfile.callingTitle        = d.callingTitle.empty() ? "Wandering Builder" : d.callingTitle;
    m_builderProfile.estateName.clear();
    m_builderProfile.professionJobId     = d.professionJobId;
    m_builderProfile.traitHeritage       = "Arrived from distant shores after " + departedName + "'s era";
    const uint16_t newHair3D = (d.hairModel != 0) ? d.hairModel : BuilderHair3DFromStyle(d.sex, d.portraitStyle);
    const uint16_t newFace3D = IsSafeBuilderFaceForSex(d.sex, d.faceModel)
        ? d.faceModel : PickDistinctBuilderFace(d.sex, 0, m_rng);
    const uint16_t newBody3D = (d.bodyModel != 0 && d.bodyModel != 29 && d.bodyModel != 30)
        ? d.bodyModel : PickRandomBuilderOutfit(d.sex, d.professionJobId, 0, m_rng);

    m_builderProfile.hairModel           = newHair3D;
    m_builderProfile.faceModel           = newFace3D;
    m_builderProfile.bodyModel           = newBody3D;
    m_builderProfileInitialized          = true;
    m_builderLookSyncedThisSession       = true;

    m_builderPortraitStyle = BuilderStyleFromHair3D(d.sex, newHair3D);
    m_builderSexOverride   = 0;
    m_savedBuilderName     = d.name; // CRITICAL: keep same save lineage!
    m_builderLastChildDay  = -999;
    DQB2Overlay::DeleteCustomPortrait("builder"); // Don't keep previous Builder's snapped photo on the new person!

    snprintf(m_builderRenameBuf,  sizeof(m_builderRenameBuf),  "%s", d.name.c_str());
    m_builderTitleBuf[0]  = '\0';
    snprintf(m_builderCallingBuf, sizeof(m_builderCallingBuf), "%s", m_builderProfile.callingTitle.c_str());
    m_builderEstateBuf[0] = '\0';

    DQB2Mem::MemoryBridge::BuilderAppearanceRequest req;
    req.changeName      = true;
    req.newName         = d.name;
    req.changeColors    = true;
    req.hairColor       = d.hairColor;
    req.eyeColor        = d.eyeColor;
    req.skinColor       = d.skinColor;
    req.changeSex       = true;
    req.newSex          = d.sex;
    req.changeHairModel = true;
    req.newHairModel    = newHair3D;
    req.changeFaceModel = true;
    req.newFaceModel    = newFace3D;
    req.changeBodyModel = true;
    req.newBodyModel    = newBody3D;
    req.newArmorItemId  = FindBuilderOutfitItemId(newBody3D);
    req.restoreFullHp   = true;
    m_wardrobeSyncGraceSec = 1.8f;
    mem.QueueBuilderAppearanceUpdate(req);

    // Ensure the player has a real placeable Dressing Table (in-game wardrobe!) to test vanilla customization too!
    bool giftedDresser = false;
    if (mem.CountItemOwned(DQB2Mem::WardrobeId::ItemDressingTable) == 0) {
        giftedDresser = mem.GiveItemReward(DQB2Mem::WardrobeId::ItemDressingTable, 1);
    }

    m_successionModalOpen = false;
    m_familyTreeFocusSlot = 0;
    m_familyTreeFocusName = d.name;

    RecordChronicle("A new traveler named " + d.name + " (" + m_builderProfile.callingTitle + ") arrived to carry on building after " + departedName + "!", false);
    ModManager::Instance().PushToast("New Builder Arrived!",
        "You are now " + d.name + " (" + m_builderProfile.callingTitle + ")!" +
        (giftedDresser ? " A Dressing Table was added to your inventory (or open [H] -> My Profile Wardrobe)!" : " Open [H] -> My Profile Wardrobe to customize anytime!"),
        6.5f);
    DQB2Log::Write("PlayerSuccession: Became brand-new person '%s' (sex=%u, face=%u hairMdl=%u body=%u, hair=#%u eye=#%u skin=#%u, calling=%s)",
                   d.name.c_str(), d.sex, newFace3D, newHair3D, newBody3D,
                   d.hairColor, d.eyeColor, d.skinColor, m_builderProfile.callingTitle.c_str());
    SaveStateFile();
}

void VillagerLifeSimMod::RestorePlayerToYouth(DQB2Mem::MemoryBridge& mem) {
    m_playerCollapseVignetteActive       = false;
    m_playerCollapseTimerSec             = 0.0f;
    m_successionModalOpen                = false;
    m_builderProfile.stage               = LifeStage::Adult;
    m_builderProfile.stageElapsedSeconds = 0.0f;
    m_builderProfile.ageDays             = m_childDays;
    m_builderProfile.elderLifespanDays   = RollElderLifespanDays();

    DQB2Mem::MemoryBridge::BuilderAppearanceRequest req;
    req.changeColors  = true;
    req.hairColor     = (m_builderProfile.youthHairColor >= 800 && m_builderProfile.youthHairColor <= 847)
                        ? m_builderProfile.youthHairColor : 806;
    req.eyeColor      = m_builderProfile.eyeColor;
    req.skinColor     = m_builderProfile.skinColor;
    req.restoreFullHp = true;
    mem.QueueBuilderAppearanceUpdate(req);
    SaveStateFile();
}

void VillagerLifeSimMod::RenderPlayerAgingHudAndCollapse(const DQB2Mem::MemoryBridge& mem) {
    const auto& snap = mem.GetSnapshot();
    const std::string bName = snap.builderName.empty() ? "Builder" : snap.builderName;
    ImGuiIO& io = ImGui::GetIO();

    // 1) Compact unobtrusive Player Aging Test Mode status pill (top-center, ONLY while 15s test mode is ON!)
    if (m_enablePlayerAging && m_enablePlayerFastAgingTest && !m_successionModalOpen && !m_playerCollapseVignetteActive) {
        const float targetSec = (m_builderProfile.stage == LifeStage::Adult)
                                ? (std::max)(5.0f, m_playerTestAdultSeconds)
                                : (std::max)(5.0f, m_playerTestElderSeconds);
        const float remSec = (std::max)(0.0f, targetSec - m_builderProfile.stageElapsedSeconds);
        char pillTxt[128];
        if (m_worldLoadedSeconds < 3.0f) {
            snprintf(pillTxt, sizeof(pillTxt), "Player Aging Test: %s (%s | Gen %d) - starting...",
                     bName.c_str(), StageName(m_builderProfile.stage), m_builderProfile.generation);
        } else if (m_pausePlayerAging) {
            snprintf(pillTxt, sizeof(pillTxt), "Player Aging Test: PAUSED (%s | %s | Gen %d)  [[H] My Profile]",
                     bName.c_str(), StageName(m_builderProfile.stage), m_builderProfile.generation);
        } else if (m_agingPausedByNativeMenu || ModManager::Instance().IsInteractiveOverlayOpen()) {
            snprintf(pillTxt, sizeof(pillTxt), "Player Aging Test: PAUSED IN MENU (%s | %s | Gen %d)",
                     bName.c_str(), StageName(m_builderProfile.stage), m_builderProfile.generation);
        } else if (m_builderProfile.stage == LifeStage::Adult) {
            snprintf(pillTxt, sizeof(pillTxt), "Player Aging Test: %s (Adult | Gen %d) -> Elder in %.0fs  [[H] My Profile]",
                     bName.c_str(), m_builderProfile.generation, remSec);
        } else {
            snprintf(pillTxt, sizeof(pillTxt), "Player Aging Test: %s (Elder | Gen %d) -> Passing in %.0fs  [[H] My Profile]",
                     bName.c_str(), m_builderProfile.generation, remSec);
        }

        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, 12.0f), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
        ImGui::SetNextWindowBgAlpha(0.76f);
        ImGuiWindowFlags pf = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                              ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                              ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
        if (ImGui::Begin("##PlayerAgeTestPill", nullptr, pf)) {
            ImVec4 col = (m_builderProfile.stage == LifeStage::Elder)
                         ? ImVec4(0.86f, 0.76f, 1.00f, 1.0f)
                         : ImVec4(0.98f, 0.88f, 0.46f, 1.0f);
            ImGui::TextColored(col, "%s", pillTxt);
        }
        ImGui::End();
    }

    // 2) Brief celebration banner when Builder turns Elder (silver hair applied!)
    if (m_playerElderBannerSec > 0.0f && !m_playerCollapseVignetteActive && !m_successionModalOpen) {
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, 52.0f), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
        ImGui::SetNextWindowBgAlpha(0.88f);
        ImGuiWindowFlags bf = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                              ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                              ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
        if (ImGui::Begin("##PlayerElderBanner", nullptr, bf)) {
            ImGui::TextColored(ImVec4(0.88f, 0.80f, 1.00f, 1.0f),
                               "%s has aged into an Elder! (Silver hair applied live)", bName.c_str());
        }
        ImGui::End();
    }

    // 3) Peaceful Collapse Twilight Vignette (2.1s cinematic lead-in to the Dynasty Succession Popup!)
    if (m_playerCollapseVignetteActive) {
        const float alpha = (std::min)(0.78f, (m_playerCollapseTimerSec / 1.4f) * 0.78f);
        ImDrawList* bg = ImGui::GetBackgroundDrawList();
        bg->AddRectFilled(ImVec2(0.0f, 0.0f), io.DisplaySize,
                          IM_COL32(10, 12, 24, static_cast<int>(alpha * 255.0f)));

        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.44f),
                                ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowBgAlpha(0.92f);
        ImGuiWindowFlags cf = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                              ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs;
        if (ImGui::Begin("##PlayerCollapseBanner", nullptr, cf)) {
            ImGui::TextColored(ImVec4(0.98f, 0.86f, 0.44f, 1.0f), "A Builder's Long Journey Draws to a Close...");
            ImGui::Spacing();
            ImGui::Text("%s (Gen %d - %s) collapses peacefully after a full life.",
                        bName.c_str(), m_builderProfile.generation,
                        m_builderProfile.callingTitle.empty() ? "Master Builder" : m_builderProfile.callingTitle.c_str());
            ImGui::TextDisabled("Preparing Dynasty Succession...");
        }
        ImGui::End();
    }
}

void VillagerLifeSimMod::RenderSuccessionModal(DQB2Mem::MemoryBridge& mem) {
    if (!m_successionModalOpen) return;
    const auto& snap = mem.GetSnapshot();
    const std::string oldName = snap.builderName.empty() ? "Builder" : snap.builderName;
    const uint8_t oldSex      = GetEffectiveBuilderSex(mem);
    ImGuiIO& io = ImGui::GetIO();

    // Soft atmospheric twilight backdrop behind the modal
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0.0f, 0.0f), io.DisplaySize, IM_COL32(8, 11, 22, 165));

    const float winW = (std::min)(860.0f, io.DisplaySize.x - 48.0f);
    const float winH = (std::min)(640.0f, io.DisplaySize.y - 48.0f);
    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize;
    if (ImGui::Begin("A Builder's Legacy - Choose Your Successor###PlayerSuccessionModal", nullptr, flags)) {
        // Departing Builder summary header with Elder portrait
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 cur = ImGui::GetCursorScreenPos();
        DrawRealGamePortrait(dl, cur, 74.0f, "builder", true, true, 0, oldSex,
                             LifeStage::Elder, m_builderProfile.professionJobId,
                             m_builderProfile.hairModel, m_builderProfile.bodyModel, m_builderProfile.faceModel,
                             0, kElderSilverHair, m_builderProfile.skinColor, m_builderProfile.eyeColor,
                             m_builderPortraitStyle, 0, oldName, true);
        ImGui::Dummy(ImVec2(84.0f, 74.0f));
        ImGui::SameLine();
        ImGui::BeginGroup();
        const std::string titledOld = LifeSimDialogue::FormatFullTitledName(oldName, m_builderProfile.nobleTitle, m_builderProfile.estateName);
        ImGui::TextColored(ImVec4(0.98f, 0.86f, 0.44f, 1.0f), "%s has passed away peacefully of old age.", titledOld.c_str());
        ImGui::Text("Generation %d  |  %s  |  %s  |  Personality: %s",
                    m_builderProfile.generation,
                    LifeSimDialogue::GetSocialClassName(m_builderProfile.socialClass),
                    m_builderProfile.callingTitle.empty() ? "Master Builder" : m_builderProfile.callingTitle.c_str(),
                    LifeSimDialogue::GetPersonalityName(m_builderProfile.personality));
        ImGui::TextWrapped("Their memory and lineage will live on in your Family Tree & Memorials. Choose who takes up the Builder's hammer next:");
        ImGui::EndGroup();

        if (!m_successionAutoChildNote.empty()) {
            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.54f, 0.96f, 0.78f, 1.0f), "%s", m_successionAutoChildNote.c_str());
        }
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // TWO SIDE-BY-SIDE CHOICES: [1] BECOME YOUR CHILD  |  [2] BECOME A NEW PERSON
        ImGui::Columns(2, "SuccessionChoiceCols", true);

        // --- LEFT COLUMN: BECOME YOUR CHILD (ADULT) ---
        ImGui::TextColored(ImVec4(0.54f, 0.96f, 0.78f, 1.0f), "OPTION 1: Become Your Child (Adult)");
        ImGui::TextDisabled("Continue your dynasty as your grown-up heir!");
        ImGui::Spacing();

        if (m_successionChildren.empty()) {
            ImGui::TextWrapped("You currently have no living children to inherit your hammer. You can begin a fresh era as a new person on the right!");
        } else {
            if (m_successionSelectedChildIdx < 0 || m_successionSelectedChildIdx >= static_cast<int>(m_successionChildren.size())) {
                m_successionSelectedChildIdx = 0;
            }
            if (m_successionChildren.size() > 1) {
                ImGui::Text("Select which child to become:");
                for (int i = 0; i < static_cast<int>(m_successionChildren.size()); ++i) {
                    const auto& c = m_successionChildren[i];
                    char lbl[96];
                    snprintf(lbl, sizeof(lbl), "%s (%s, %s)##succ_c%d",
                             c.name.c_str(), c.sex == 1 ? "Son" : "Daughter", StageName(c.currentStage), i);
                    if (ImGui::RadioButton(lbl, m_successionSelectedChildIdx == i)) {
                        m_successionSelectedChildIdx = i;
                    }
                }
                ImGui::Spacing();
            }

            const auto& chosen = m_successionChildren[m_successionSelectedChildIdx];
            ImVec2 cPos = ImGui::GetCursorScreenPos();
            DrawRealGamePortrait(ImGui::GetWindowDrawList(), cPos, 86.0f, "",
                                 true, true, 0, chosen.sex, LifeStage::Adult, chosen.job,
                                 chosen.hairModel, chosen.bodyModel, chosen.faceModel, 0,
                                 chosen.hairColor, chosen.skinColor, chosen.eyeColor,
                                 chosen.portraitStyle, 0, chosen.name, false);
            ImGui::Dummy(ImVec2(96.0f, 86.0f));
            ImGui::SameLine();
            ImGui::BeginGroup();
            ImGui::TextColored(ImVec4(0.98f, 0.88f, 0.44f, 1.0f), "%s (%s)",
                               chosen.name.c_str(), chosen.sex == 1 ? "Male" : "Female");
            ImGui::Text("Becomes: Adult (Gen %d)", chosen.generation);
            ImGui::Text("Other Parent: %s", chosen.otherParentName.empty() ? "Village Partner" : chosen.otherParentName.c_str());
            ImGui::Text("Personality: %s", LifeSimDialogue::GetPersonalityName(chosen.personality));
            ImGui::Text("Profession: %s", chosen.callingTitle.empty() ? "Master Builder" : chosen.callingTitle.c_str());
            ImGui::Text("Face: %s | Outfit: %s",
                        DescribeBuilderFaceName(chosen.sex, chosen.faceModel),
                        DescribeOutfitName(chosen.bodyModel, 0, chosen.job));
            ImGui::EndGroup();

            if (!chosen.traitHeritage.empty()) {
                ImGui::TextWrapped("%s", chosen.traitHeritage.c_str());
            }
            if (chosen.currentStage == LifeStage::Child) {
                ImGui::TextColored(ImVec4(0.68f, 0.92f, 1.00f, 1.0f),
                                   "(Will grow up into an Adult automatically when you become them!)");
            }
            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Button,        ImVec4(0.18f, 0.62f, 0.44f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.74f, 0.52f, 1.0f));
            char childBtn[96];
            snprintf(childBtn, sizeof(childBtn), "Become %s (Adult Heir)##DoChildSucc", chosen.name.c_str());
            if (ImGui::Button(childBtn, ImVec2(-1.0f, 40.0f))) {
                SuccessionChildOption copy = chosen;
                ImGui::PopStyleColor(2);
                ImGui::Columns(1);
                ImGui::End();
                ApplySuccessionAsChild(mem, copy);
                return;
            }
            ImGui::PopStyleColor(2);
        }

        // --- RIGHT COLUMN: BECOME A NEW PERSON (RANDOMIZED LOOK) ---
        ImGui::NextColumn();
        ImGui::TextColored(ImVec4(0.76f, 0.86f, 1.00f, 1.0f), "OPTION 2: Become a New Person");
        ImGui::TextDisabled("Start fresh with a randomized look, name & identity!");
        ImGui::Spacing();

        const auto& np = m_newPersonDraft;
        ImVec2 nPos = ImGui::GetCursorScreenPos();
        DrawRealGamePortrait(ImGui::GetWindowDrawList(), nPos, 86.0f, "",
                             true, true, 0, np.sex, LifeStage::Adult, np.professionJobId,
                             np.hairModel, np.bodyModel, np.faceModel, 0,
                             np.hairColor, np.skinColor, np.eyeColor,
                             np.portraitStyle, 0, np.name, false);
        ImGui::Dummy(ImVec2(96.0f, 86.0f));
        ImGui::SameLine();
        ImGui::BeginGroup();
        ImGui::TextColored(ImVec4(0.98f, 0.88f, 0.44f, 1.0f), "%s (%s)",
                           np.name.c_str(), np.sex == 1 ? "Male" : "Female");
        ImGui::Text("Stage: Adult (Fresh Lineage)");
        ImGui::Text("Hair: %s (#%u)", DescribeHairColor(np.hairColor), static_cast<unsigned>(np.hairColor));
        ImGui::Text("Face: %s | Outfit: %s",
                    DescribeBuilderFaceName(np.sex, np.faceModel),
                    DescribeOutfitName(np.bodyModel, 0, np.professionJobId));
        ImGui::Text("Personality: %s", LifeSimDialogue::GetPersonalityName(np.personality));
        ImGui::Text("Profession: %s", np.callingTitle.c_str());
        ImGui::EndGroup();

        ImGui::Spacing();
        if (ImGui::Button("Re-Roll Random Look & Name##RerollNewPerson", ImVec2(-1.0f, 28.0f))) {
            RollRandomNewPersonDraft();
        }
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Button,        ImVec4(0.26f, 0.48f, 0.78f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.34f, 0.58f, 0.88f, 1.0f));
        char newBtn[96];
        snprintf(newBtn, sizeof(newBtn), "Become %s (New Person)##DoNewSucc", np.name.c_str());
        if (ImGui::Button(newBtn, ImVec2(-1.0f, 40.0f))) {
            ImGui::PopStyleColor(2);
            ImGui::Columns(1);
            ImGui::End();
            ApplySuccessionAsNewPerson(mem);
            return;
        }
        ImGui::PopStyleColor(2);

        ImGui::Columns(1);
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::TextDisabled("Your live 3D Builder Name, Hair/Eye/Skin colors, and Body Type update automatically! (If sex changes, live 3D swap runs right away.)");
        const char* cancelLbl = m_enablePlayerFastAgingTest
            ? "Cancel Test & Restore Youth (Keep Current Builder)##CancelSuccTest"
            : "Decline Succession & Restore Youth (Keep Current Builder)##CancelSuccTest";
        if (ImGui::SmallButton(cancelLbl)) {
            ImGui::End();
            RestorePlayerToYouth(mem);
            return;
        }
    }
    ImGui::End();
}

void VillagerLifeSimMod::RenderMyProfileTab(DQB2Mem::MemoryBridge& mem) {
    const auto& snap = mem.GetSnapshot();
    const std::string bName = snap.builderName.empty() ? "Builder" : snap.builderName;
    const uint8_t bSex      = GetEffectiveBuilderSex(mem);
    SyncBuilderProfileFromRam(mem);

    ImGui::BeginChild("MyBuilderProfileScroll", ImVec2(0, 0), false);

    // Top Profile Card: Live Portrait + Identity + Aging Countdown + Test Buttons
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 pPos = ImGui::GetCursorScreenPos();
    const uint16_t dispHair = (snap.builderHairColor >= 800 && snap.builderHairColor <= 847)
                              ? snap.builderHairColor
                              : ((m_builderProfile.stage == LifeStage::Elder) ? kElderSilverHair : 806);
    DrawRealGamePortrait(dl, pPos, 100.0f, "builder", true, true, 0, bSex,
                         m_builderProfile.stage, m_builderProfile.professionJobId,
                         m_builderProfile.hairModel, m_builderProfile.bodyModel, m_builderProfile.faceModel,
                         0, dispHair, m_builderProfile.skinColor, m_builderProfile.eyeColor,
                         m_builderPortraitStyle, 0, bName, false);
    ImGui::Dummy(ImVec2(112.0f, 100.0f));
    ImGui::SameLine();
    ImGui::BeginGroup();
    const std::string fullTitled = LifeSimDialogue::FormatFullTitledName(bName, m_builderProfile.nobleTitle, m_builderProfile.estateName);
    ImGui::TextColored(ImVec4(0.98f, 0.86f, 0.40f, 1.0f), "%s  (%s)", fullTitled.c_str(), bSex == 1 ? "Male" : "Female");
    ImGui::Text("Stage: %s  |  Generation %d  |  Age: %d days  |  Lv.%u",
                StageName(m_builderProfile.stage), m_builderProfile.generation,
                m_builderProfile.ageDays, static_cast<unsigned>(snap.playerLevel));
    ImGui::Text("Class: %s  |  Profession: %s  |  Personality: %s",
                LifeSimDialogue::GetSocialClassName(m_builderProfile.socialClass),
                m_builderProfile.callingTitle.empty() ? "Master Builder" : m_builderProfile.callingTitle.c_str(),
                LifeSimDialogue::GetPersonalityName(m_builderProfile.personality));
    ImGui::TextColored(ImVec4(0.68f, 0.94f, 0.88f, 1.0f), "Mood Today: %s (%s)",
                       LifeSimDialogue::GetDailyMoodName(m_builderProfile.dailyMood),
                       m_builderProfile.moodReason.c_str());

    // Live Aging Progress Bar (matches NPC in-game day aging: Adult -> Elder -> random 6-30d Passing, no Child stage!)
    if (m_enablePlayerAging) {
        if (m_enablePlayerFastAgingTest) {
            const float tgt = (m_builderProfile.stage == LifeStage::Adult)
                              ? (std::max)(5.0f, m_playerTestAdultSeconds)
                              : (std::max)(5.0f, m_playerTestElderSeconds);
            const float pct = (std::min)(1.0f, m_builderProfile.stageElapsedSeconds / tgt);
            char barTxt[96];
            snprintf(barTxt, sizeof(barTxt), "%s -> %s: %.1fs / %.0fs (Test Mode)",
                     StageName(m_builderProfile.stage),
                     (m_builderProfile.stage == LifeStage::Adult) ? "Elder" : "Passing",
                     m_builderProfile.stageElapsedSeconds, tgt);
            ImGui::ProgressBar(pct, ImVec2(320.0f, 18.0f), barTxt);
            ImGui::SameLine();
            if (ImGui::Checkbox("Pause Aging##PausePlayerAge", &m_pausePlayerAging)) {
                ModManager::Instance().SaveConfig();
            }
        } else {
            char barTxt[128];
            float pct = 0.0f;
            if (m_builderProfile.stage == LifeStage::Adult) {
                const int cur = (std::max)(0, m_builderProfile.ageDays - m_childDays);
                const int tgt = (std::max)(1, m_adultDays);
                pct = (std::min)(1.0f, static_cast<float>(cur) / static_cast<float>(tgt));
                snprintf(barTxt, sizeof(barTxt), "Adult -> Elder: %d / %d %s%s",
                         cur, tgt, tgt == 1 ? "day" : "days",
                         m_pausePlayerAging ? " [PAUSED]" : "");
            } else {
                const int cur  = (std::max)(0, m_builderProfile.ageDays - m_childDays - m_adultDays);
                const int minE = (std::max)(1, (std::min)(m_elderMinDays, m_elderMaxDays));
                const int maxE = (std::max)(minE, (std::max)(m_elderMinDays, m_elderMaxDays));
                pct = (std::min)(1.0f, static_cast<float>(cur) / static_cast<float>(maxE));
                if (m_enableElderDeath) {
                    snprintf(barTxt, sizeof(barTxt), "Golden Years: %d %s (passes naturally %d-%dd)%s",
                             cur, cur == 1 ? "day" : "days", minE, maxE,
                             m_pausePlayerAging ? " [PAUSED]" : "");
                } else {
                    snprintf(barTxt, sizeof(barTxt), "Elder (Golden Years: %d %s)%s",
                             cur, cur == 1 ? "day" : "days",
                             m_pausePlayerAging ? " [PAUSED]" : "");
                }
            }
            ImGui::ProgressBar(pct, ImVec2(360.0f, 18.0f), barTxt);
            ImGui::SameLine();
            if (ImGui::Checkbox("Pause Aging##PausePlayerAge", &m_pausePlayerAging)) {
                ModManager::Instance().SaveConfig();
            }
        }
    }
    ImGui::EndGroup();

    // Quick Action Row: Portrait Photo + Family Tree + Instant Aging/Succession Controls!
    if (ImGui::SmallButton("View My Family Tree##MyProfFT")) {
        m_familyTreeFocusSlot = 0;
        m_familyTreeFocusName = bName;
        m_switchToFamilyTreeTab = true;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Snap Live Photo##MyProfSnap")) {
        DQB2Overlay::StartLivePhotoCapture("builder", bName);
    }
    if (DQB2Overlay::HasCustomPortrait("builder")) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Reset Photo##MyProfResetPhoto")) {
            DQB2Overlay::DeleteCustomPortrait("builder");
        }
    }
    ImGui::SameLine();
    if (m_builderProfile.stage == LifeStage::Adult) {
        if (ImGui::SmallButton("Age to Elder Now##MyProfAgeElder")) {
            TriggerPlayerElderTransition(mem);
        }
    } else {
        if (ImGui::SmallButton("Collapse & Succession Now##MyProfCollapse")) {
            TriggerPlayerCollapse(mem);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Restore Youth##MyProfYouth")) {
            RestorePlayerToYouth(mem);
        }
    }

    ImGui::Spacing();
    ImGui::Separator();

    // --- SECTION 1: BUILDER WARDROBE & LIVE 3D CUSTOMIZATION STUDIO ---
    ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "1. Identity & Builder Wardrobe (Live 3D Customization Studio)");
    ImGui::SetNextItemWidth(190.0f);
    ImGui::InputText("##MyBuilderName", m_builderRenameBuf, sizeof(m_builderRenameBuf));
    ImGui::SameLine();
    if (ImGui::Button("Apply Name##ApplyMyName")) {
        std::string nn(m_builderRenameBuf);
        if (!nn.empty() && nn != bName) {
            m_savedBuilderName = nn;
            DQB2Mem::MemoryBridge::BuilderAppearanceRequest req;
            req.changeName = true;
            req.newName    = nn;
            mem.QueueBuilderAppearanceUpdate(req);
            SaveStateFile();
        }
    }
    ImGui::SameLine();
    // Live Body Type (Male / Female) toggle
    auto applyBodyTypeSwap = [&](uint8_t targetSex) {
        if (targetSex == bSex) return;
        const int curOutfitIdx = FindBuilderOutfitIndex(m_builderProfile.bodyModel);
        const uint16_t matchedBody = (curOutfitIdx >= 0)
            ? ((targetSex == 1) ? kBuilderOutfits[curOutfitIdx].mBody : kBuilderOutfits[curOutfitIdx].fBody)
            : static_cast<uint16_t>(targetSex == 1 ? 37 : 38);
        const int curFaceIdx = BuilderFaceIndexFromId(bSex, m_builderProfile.faceModel);
        const uint16_t matchedFace = (targetSex == 1) ? kBuilderMaleFace3D[curFaceIdx] : kBuilderFemFace3D[curFaceIdx];
        const uint16_t matchedHair = BuilderHair3DFromStyle(targetSex, m_builderPortraitStyle);

        m_builderProfile.sex       = targetSex;
        m_builderProfile.hairModel = matchedHair;
        m_builderProfile.faceModel = matchedFace;
        m_builderProfile.bodyModel = matchedBody;
        m_builderSexOverride       = 0;

        DQB2Mem::MemoryBridge::BuilderAppearanceRequest req;
        req.changeSex       = true;
        req.newSex          = targetSex;
        req.changeHairModel = true;
        req.newHairModel    = matchedHair;
        req.changeFaceModel = true;
        req.newFaceModel    = matchedFace;
        req.changeBodyModel = true;
        req.newBodyModel    = matchedBody;
        req.newArmorItemId  = FindBuilderOutfitItemId(matchedBody);
        req.changeColors    = true;
        req.hairColor       = dispHair;
        req.eyeColor        = m_builderProfile.eyeColor;
        req.skinColor       = m_builderProfile.skinColor;
        m_wardrobeSyncGraceSec = 1.8f;
        mem.QueueBuilderAppearanceUpdate(req);
        SaveStateFile();
    };
    {
        bool isM = (bSex == 1);
        if (isM) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.52f, 0.84f, 1.0f));
        if (ImGui::Button("Male##WardSexM")) applyBodyTypeSwap(1);
        if (isM) ImGui::PopStyleColor();
        ImGui::SameLine();
        bool isF = (bSex == 2);
        if (isF) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.76f, 0.34f, 0.58f, 1.0f));
        if (ImGui::Button("Female##WardSexF")) applyBodyTypeSwap(2);
        if (isF) ImGui::PopStyleColor();
    }
    ImGui::SameLine();
    if (ImGui::Button("Randomize Full Look##WardRandAll")) {
        static constexpr uint16_t kRandH[] = { 800,802,803,804,805,806,807,809,811,812,813,816,821,822,823,825,830,836,845 };
        static constexpr uint16_t kRandE[] = { 850,851,854,855,859,863,867,870,871,874,875,878,879,883,886,891,895 };
        static constexpr uint16_t kRandS[] = { 134,135,136,137,142,143,144,150,151,152 };
        uint16_t newH3D  = PickDistinctBuilderHair(bSex, m_builderProfile.hairModel, m_rng);
        int newSt        = BuilderStyleFromHair3D(bSex, newH3D);
        uint16_t newF3D  = MatchBuilderFaceToHair(bSex, newH3D, m_builderProfile.faceModel, m_rng);
        uint16_t newB3D  = PickRandomBuilderOutfit(bSex, m_builderProfile.professionJobId, m_builderProfile.bodyModel, m_rng);
        uint16_t newHCol = kRandH[std::uniform_int_distribution<size_t>(0, (sizeof(kRandH)/sizeof(kRandH[0])) - 1)(m_rng)];
        uint16_t newECol = kRandE[std::uniform_int_distribution<size_t>(0, (sizeof(kRandE)/sizeof(kRandE[0])) - 1)(m_rng)];
        uint16_t newSCol = kRandS[std::uniform_int_distribution<size_t>(0, (sizeof(kRandS)/sizeof(kRandS[0])) - 1)(m_rng)];

        m_builderPortraitStyle              = newSt;
        m_builderProfile.hairModel          = newH3D;
        m_builderProfile.faceModel          = newF3D;
        m_builderProfile.customNpcFaceOptIn = (newF3D != 1 && newF3D != 2);
        m_builderProfile.bodyModel          = newB3D;
        m_builderProfile.youthHairColor = newHCol;
        m_builderProfile.eyeColor       = newECol;
        m_builderProfile.skinColor      = newSCol;

        DQB2Mem::MemoryBridge::BuilderAppearanceRequest req;
        req.changeHairModel = true;
        req.newHairModel    = newH3D;
        req.changeFaceModel = true;
        req.newFaceModel    = newF3D;
        req.changeBodyModel = true;
        req.newBodyModel    = newB3D;
        req.newArmorItemId  = FindBuilderOutfitItemId(newB3D);
        req.changeColors    = true;
        req.hairColor       = newHCol;
        req.eyeColor        = newECol;
        req.skinColor       = newSCol;
        m_wardrobeSyncGraceSec = 1.8f;
        mem.QueueBuilderAppearanceUpdate(req);
        ModManager::Instance().SaveConfig();
        SaveStateFile();
    }
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.56f, 0.42f, 1.0f));
    if (ImGui::Button("Give Dressing Table##WardGiveDresser")) {
        if (mem.GiveItemReward(DQB2Mem::WardrobeId::ItemDressingTable, 1)) {
            ModManager::Instance().PushToast("Dressing Table Added!",
                "Placed 1x Dressing Table into your inventory/bag! Place it anywhere to test DQB2's native wardrobe too!", 5.0f);
        } else {
            ModManager::Instance().PushToast("Inventory Full",
                "Make 1 free slot in your inventory or bag to receive a Dressing Table.", 4.0f);
        }
    }
    ImGui::PopStyleColor();

    // Row 2: Face + Outfit (syncs live 3D + Equipment icon! Use DQB2's native Dressing Table for hairstyles.)
    {
        int faceIdx = BuilderFaceIndexFromId(bSex, m_builderProfile.faceModel);
        const char* const* faceNames = (bSex == 1) ? kBuilderMaleFaceNames : kBuilderFemFaceNames;
        const uint16_t*    faceIds   = (bSex == 1) ? kBuilderMaleFace3D    : kBuilderFemFace3D;
        ImGui::SetNextItemWidth(215.0f);
        if (ImGui::Combo("Face##MyProfFace", &faceIdx, faceNames, kBuilderFaceCount)) {
            m_builderProfile.faceModel          = faceIds[faceIdx];
            m_builderProfile.customNpcFaceOptIn = (faceIdx > 0);
            DQB2Mem::MemoryBridge::BuilderAppearanceRequest req;
            req.changeFaceModel = true;
            req.newFaceModel    = faceIds[faceIdx];
            req.changeColors    = true;
            req.hairColor       = dispHair;
            req.eyeColor        = m_builderProfile.eyeColor;
            req.skinColor       = m_builderProfile.skinColor;
            m_wardrobeSyncGraceSec = 1.5f;
            mem.QueueBuilderAppearanceUpdate(req);
            SaveStateFile();
        }
        ImGui::SameLine();
        int outfitIdx = FindBuilderOutfitIndex(m_builderProfile.bodyModel);
        const char* outfitPreview = (m_builderProfile.bodyModel == 29 || m_builderProfile.bodyModel == 30)
            ? "Unequipped (Base)"
            : ((outfitIdx >= 0) ? kBuilderOutfits[outfitIdx].name : "Custom Outfit");
        ImGui::SetNextItemWidth(195.0f);
        if (ImGui::BeginCombo("Outfit##MyProfOutfit", outfitPreview)) {
            for (int oi = 0; oi < kBuilderOutfitCount; ++oi) {
                bool sel = (outfitIdx == oi);
                if (ImGui::Selectable(kBuilderOutfits[oi].name, sel)) {
                    uint16_t newBody = (bSex == 1) ? kBuilderOutfits[oi].mBody : kBuilderOutfits[oi].fBody;
                    m_builderProfile.bodyModel = newBody;
                    DQB2Mem::MemoryBridge::BuilderAppearanceRequest req;
                    req.changeBodyModel = true;
                    req.newBodyModel    = newBody;
                    req.newArmorItemId  = kBuilderOutfits[oi].itemId;
                    req.changeColors    = true;
                    req.hairColor       = dispHair;
                    req.eyeColor        = m_builderProfile.eyeColor;
                    req.skinColor       = m_builderProfile.skinColor;
                    m_wardrobeSyncGraceSec = 1.5f;
                    mem.QueueBuilderAppearanceUpdate(req);
                    SaveStateFile();
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Random Outfit##MyProfRandOut")) {
            uint16_t newBody = PickRandomBuilderOutfit(bSex, m_builderProfile.professionJobId, m_builderProfile.bodyModel, m_rng);
            m_builderProfile.bodyModel = newBody;
            DQB2Mem::MemoryBridge::BuilderAppearanceRequest req;
            req.changeBodyModel = true;
            req.newBodyModel    = newBody;
            req.newArmorItemId  = FindBuilderOutfitItemId(newBody);
            req.changeColors    = true;
            req.hairColor       = dispHair;
            req.eyeColor        = m_builderProfile.eyeColor;
            req.skinColor       = m_builderProfile.skinColor;
            m_wardrobeSyncGraceSec = 1.5f;
            mem.QueueBuilderAppearanceUpdate(req);
            SaveStateFile();
        }
    }

    // Live Color Swatch Studio (Hair 48, Eyes 48, Skin 24 — clickable real DQB2 colors!)
    if (ImGui::CollapsingHeader("Wardrobe Color Studio (Hair, Eyes & Skin Tone Swatches)##WardColors", ImGuiTreeNodeFlags_DefaultOpen)) {
        auto applyColorChange = [&](uint16_t newH, uint16_t newE, uint16_t newS) {
            m_builderProfile.youthHairColor = newH;
            m_builderProfile.eyeColor       = newE;
            m_builderProfile.skinColor      = newS;
            DQB2Mem::MemoryBridge::BuilderAppearanceRequest req;
            req.changeColors = true;
            req.hairColor    = newH;
            req.eyeColor     = newE;
            req.skinColor    = newS;
            m_wardrobeSyncGraceSec = 1.0f;
            mem.QueueBuilderAppearanceUpdate(req);
            SaveStateFile();
        };

        ImGui::Text("Hair Color: #%u (%s)", static_cast<unsigned>(dispHair), DescribeHairColor(dispHair));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(3.0f, 3.0f));
        for (int i = 0; i < 48; ++i) {
            if (i > 0 && (i % 16) != 0) ImGui::SameLine();
            const uint16_t cid = static_cast<uint16_t>(800 + i);
            const RgbColor& c = kHairEyeRgb[i];
            const bool active = (dispHair == cid);
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1.0f, 0.90f, 0.28f, 1.0f));
                ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 2.5f);
            }
            char swId[32];
            snprintf(swId, sizeof(swId), "##HairSw%d", i);
            if (ImGui::ColorButton(swId, ImVec4(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f),
                                   ImGuiColorEditFlags_NoTooltip, ImVec2(22.0f, 18.0f))) {
                applyColorChange(cid, m_builderProfile.eyeColor, m_builderProfile.skinColor);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Hair #%u (%s)", static_cast<unsigned>(cid), DescribeHairColor(cid));
            }
            if (active) {
                ImGui::PopStyleVar();
                ImGui::PopStyleColor();
            }
        }
        ImGui::Spacing();

        ImGui::Text("Eye Color: #%u", static_cast<unsigned>(m_builderProfile.eyeColor));
        for (int i = 0; i < 48; ++i) {
            if (i > 0 && (i % 16) != 0) ImGui::SameLine();
            const uint16_t cid = static_cast<uint16_t>(848 + i);
            const RgbColor& c = kHairEyeRgb[i];
            const bool active = (m_builderProfile.eyeColor == cid);
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1.0f, 0.90f, 0.28f, 1.0f));
                ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 2.5f);
            }
            char swId[32];
            snprintf(swId, sizeof(swId), "##EyeSw%d", i);
            if (ImGui::ColorButton(swId, ImVec4(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f),
                                   ImGuiColorEditFlags_NoTooltip, ImVec2(22.0f, 18.0f))) {
                applyColorChange(dispHair, cid, m_builderProfile.skinColor);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Eye Color #%u", static_cast<unsigned>(cid));
            }
            if (active) {
                ImGui::PopStyleVar();
                ImGui::PopStyleColor();
            }
        }
        ImGui::Spacing();

        ImGui::Text("Skin Tone: #%u", static_cast<unsigned>(m_builderProfile.skinColor));
        for (int i = 0; i < 24; ++i) {
            if (i > 0 && (i % 12) != 0) ImGui::SameLine();
            const uint16_t cid = static_cast<uint16_t>(134 + i);
            const RgbColor& c = kSkinRgb[i];
            const bool active = (m_builderProfile.skinColor == cid);
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1.0f, 0.90f, 0.28f, 1.0f));
                ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 2.5f);
            }
            char swId[32];
            snprintf(swId, sizeof(swId), "##SkinSw%d", i);
            if (ImGui::ColorButton(swId, ImVec4(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f),
                                   ImGuiColorEditFlags_NoTooltip, ImVec2(26.0f, 18.0f))) {
                applyColorChange(dispHair, m_builderProfile.eyeColor, cid);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Skin Tone #%u", static_cast<unsigned>(cid));
            }
            if (active) {
                ImGui::PopStyleVar();
                ImGui::PopStyleColor();
            }
        }
        ImGui::PopStyleVar();
        ImGui::TextDisabled("All Wardrobe edits update your live 3D Builder, Equipment icon & Portrait immediately!");
        ImGui::TextDisabled("Note: Vanilla DQB2's Dressing Table only edits colors, clothes & body type (not faces/NPC hair) - your custom face & hair stay protected automatically when you use it!");
    }

    // Personality picker (all 28!)
    int curPers = static_cast<int>(m_builderProfile.personality);
    ImGui::SetNextItemWidth(240.0f);
    if (ImGui::BeginCombo("My Personality##MyProfPers", LifeSimDialogue::GetPersonalityName(m_builderProfile.personality))) {
        for (int pi = 0; pi < static_cast<int>(LifeSimDialogue::Personality::COUNT); ++pi) {
            auto pEnum = static_cast<LifeSimDialogue::Personality>(pi);
            bool sel = (curPers == pi);
            if (ImGui::Selectable(LifeSimDialogue::GetPersonalityName(pEnum), sel)) {
                m_builderProfile.personality = pEnum;
                SaveStateFile();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("Equipped Outfit Slot Item #%u", static_cast<unsigned>(snap.builderArmorItemId));

    ImGui::Spacing();
    ImGui::Separator();

    // --- SECTION 2: CHOOSE YOUR PROFESSION, SOCIAL CLASS & NOBLE TITLE ---
    ImGui::TextColored(ImVec4(0.56f, 0.94f, 0.72f, 1.0f), "2. My Profession, Social Class & Noble Title (Inherited by Your Children!)");
    static const char* kClassLabels[] = { "Commoner", "Guild", "Knight", "Gentry", "Nobility", "Royalty" };
    int curCls = static_cast<int>(m_builderProfile.socialClass);
    for (int ci = 0; ci < 6; ++ci) {
        if (ci > 0) ImGui::SameLine();
        bool sel = (curCls == ci);
        if (sel) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.82f, 0.62f, 0.16f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Text,   ImVec4(0.08f, 0.08f, 0.12f, 1.0f));
        }
        char cid[48];
        snprintf(cid, sizeof(cid), "%s##MyCls%d", kClassLabels[ci], ci);
        if (ImGui::Button(cid)) {
            m_builderProfile.socialClass = static_cast<LifeSimDialogue::SocialClass>(ci);
            SaveStateFile();
        }
        if (sel) ImGui::PopStyleColor(2);
    }

    ImGui::Spacing();
    ImGui::SetNextItemWidth(220.0f);
    if (ImGui::InputText("My Profession##MyProfCall", m_builderCallingBuf, sizeof(m_builderCallingBuf))) {
        m_builderProfile.callingTitle = m_builderCallingBuf;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(170.0f);
    if (ImGui::InputText("Noble Title##MyProfTitle", m_builderTitleBuf, sizeof(m_builderTitleBuf))) {
        m_builderProfile.nobleTitle = m_builderTitleBuf;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Save Titles##MyProfSaveT")) {
        m_builderProfile.callingTitle = m_builderCallingBuf[0] ? m_builderCallingBuf : "Master Builder";
        m_builderProfile.nobleTitle   = m_builderTitleBuf;
        m_builderProfile.estateName   = m_builderEstateBuf;
        SaveStateFile();
    }
    ImGui::SetNextItemWidth(220.0f);
    if (ImGui::InputText("House / Estate##MyProfEstate", m_builderEstateBuf, sizeof(m_builderEstateBuf))) {
        m_builderProfile.estateName = m_builderEstateBuf;
    }

    // Quick Profession Preset Buttons
    struct BuilderJobPreset { const char* label; int cls; uint8_t jobId; };
    static const BuilderJobPreset kBJobPresets[] = {
        { "Master Builder", 1, 250 }, { "Farmer", 0, 17 },       { "Baker", 0, 81 },
        { "Royal Chef", 1, 81 },      { "Blacksmith", 1, 49 },   { "Merchant", 1, 5 },
        { "Miner", 0, 4 },            { "Knight", 2, 6 },        { "Paladin", 2, 60 },
        { "Ranger", 2, 6 },           { "Bard", 1, 13 },         { "Dancer", 1, 9 },
        { "Cleric", 1, 11 },          { "Court Magus", 3, 58 },  { "High Scholar", 3, 79 },
        { "Sailor", 0, 7 },           { "Royal Steward", 3, 5 }, { "Monarch", 5, 12 },
    };
    ImGui::TextDisabled("Quick Profession Presets:");
    for (size_t i = 0; i < (sizeof(kBJobPresets) / sizeof(kBJobPresets[0])); ++i) {
        if (i > 0 && (i % 6) != 0) ImGui::SameLine();
        char pid[64];
        snprintf(pid, sizeof(pid), "%s##MyJobP%zu", kBJobPresets[i].label, i);
        if (ImGui::SmallButton(pid)) {
            m_builderProfile.callingTitle    = kBJobPresets[i].label;
            m_builderProfile.professionJobId = kBJobPresets[i].jobId;
            if (static_cast<int>(m_builderProfile.socialClass) < kBJobPresets[i].cls) {
                m_builderProfile.socialClass = static_cast<LifeSimDialogue::SocialClass>(kBJobPresets[i].cls);
            }
            snprintf(m_builderCallingBuf, sizeof(m_builderCallingBuf), "%s", m_builderProfile.callingTitle.c_str());
            SaveStateFile();
        }
    }

    struct BTitlePreset { int cls; const char* m; const char* f; };
    static const BTitlePreset kBTitlePresets[] = {
        { 5, "King", "Queen" }, { 5, "Prince", "Princess" }, { 4, "Duke", "Duchess" },
        { 4, "Count", "Countess" }, { 4, "Baron", "Baroness" }, { 3, "Lord", "Lady" },
        { 2, "Sir", "Dame" }, { 1, "Master", "Mistress" },
    };
    ImGui::TextDisabled("Quick Title Presets:");
    for (size_t i = 0; i < (sizeof(kBTitlePresets) / sizeof(kBTitlePresets[0])); ++i) {
        if (i > 0) ImGui::SameLine();
        const char* lbl = (bSex == 1) ? kBTitlePresets[i].m : kBTitlePresets[i].f;
        char tid[48];
        snprintf(tid, sizeof(tid), "%s##MyTitleP%zu", lbl, i);
        if (ImGui::SmallButton(tid)) {
            m_builderProfile.socialClass = static_cast<LifeSimDialogue::SocialClass>(kBTitlePresets[i].cls);
            m_builderProfile.nobleTitle  = lbl;
            snprintf(m_builderTitleBuf, sizeof(m_builderTitleBuf), "%s", lbl);
            SaveStateFile();
        }
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Clear Title##MyTitleClr")) {
        m_builderProfile.nobleTitle.clear();
        m_builderTitleBuf[0] = '\0';
        SaveStateFile();
    }

    ImGui::Spacing();
    ImGui::Separator();

    // --- SECTION 3: FAMILY & DYNASTY LINEAGE ---
    ImGui::TextColored(ImVec4(1.00f, 0.72f, 0.86f, 1.0f), "3. My Family & Builder Dynasty");
    if (!m_builderProfile.parentAName.empty() || !m_builderProfile.parentBName.empty()) {
        ImGui::Text("Parents: %s%s%s",
                    m_builderProfile.parentAName.c_str(),
                    (!m_builderProfile.parentAName.empty() && !m_builderProfile.parentBName.empty()) ? " & " : "",
                    m_builderProfile.parentBName.c_str());
    }
    if (m_builderSpouseSlot > 0 && m_villagers.count(static_cast<uint32_t>(m_builderSpouseSlot))) {
        ImGui::Text("Spouse: %s", m_villagers[static_cast<uint32_t>(m_builderSpouseSlot)].name.c_str());
    } else {
        ImGui::TextDisabled("Spouse: Unmarried (talk with [T] & give gifts [U] to build hearts, then [G] to propose!)");
    }

    std::vector<std::string> myKids;
    for (const auto& kv : m_villagers) {
        if (kv.second.isAlive && (kv.second.parentASlot == 0 || kv.second.parentBSlot == 0)) {
            myKids.push_back(kv.second.name + " (" + StageName(kv.second.stage) + ")");
        }
    }
    if (!myKids.empty()) {
        std::string kidLine;
        for (size_t i = 0; i < myKids.size(); ++i) {
            if (i > 0) kidLine += ", ";
            kidLine += myKids[i];
        }
        ImGui::TextWrapped("Living Children (%zu): %s", myKids.size(), kidLine.c_str());
    } else {
        ImGui::TextDisabled("Living Children: None yet%s",
                            m_playerTestAutoChild ? " (Test Mode will auto-create a child on collapse so you can try Become Your Child!)" : "");
    }

    if (!m_builderAncestors.empty()) {
        ImGui::Spacing();
        ImGui::TextColored(ImVec4(0.84f, 0.76f, 1.00f, 1.0f), "Past Builders in This World (%zu):", m_builderAncestors.size());
        for (auto it = m_builderAncestors.rbegin(); it != m_builderAncestors.rend(); ++it) {
            const std::string tName = LifeSimDialogue::FormatFullTitledName(it->name, it->nobleTitle, it->estateName);
            ImGui::BulletText("Gen %d: %s - %s (%s) | Passed Day %d%s%s",
                              it->generation, tName.c_str(), it->callingTitle.c_str(),
                              LifeSimDialogue::GetPersonalityName(it->personality), it->passedDay,
                              it->spouseName.empty() ? "" : " | Spouse: ",
                              it->spouseName.c_str());
        }
    }

    ImGui::EndChild();
}

void VillagerLifeSimMod::RenderFamilyTreeTab(DQB2Mem::MemoryBridge& mem) {
    const auto& snap = mem.GetSnapshot();

    auto makeFromRec = [this](const VillagerRecord& v, bool memorial, const char* rel) -> TreePerson {
        TreePerson p;
        const LifeStage effStage = memorial ? LifeStage::Passed : v.stage;
        p.slot          = static_cast<int>(v.slot);
        p.charType      = v.charType;
        p.key           = (memorial ? "M:" : "L:") + std::to_string(v.slot) + ":" + v.name;
        p.photoKey      = MakePortraitPhotoKey(static_cast<int>(v.slot), v.charType, false, v.isStory, effStage, v.name, v.isStoryReplaced);
        p.name          = v.name;
        p.relation      = rel ? rel : "";
        p.sex           = v.sex;
        p.stage         = effStage;
        p.generation    = v.generation;
        p.ageDays       = v.ageDays;
        p.job           = v.job;
        ResolveVillagerDisplayParts(v, effStage, p.bodyModel, p.hairModel, p.faceModel);
        p.armor         = v.liveArmor;
        p.personality   = v.personality;
        p.hairColor     = v.baseHairColor;
        p.skinColor     = v.skinColor;
        p.eyeColor      = v.eyeColor;
        p.isBuilder       = false;
        p.isStory         = v.isStory;
        p.isStoryReplaced = v.isStoryReplaced;
        p.hasCustomDressingLook = v.hasCustomDressingLook;
        p.isMemorial      = memorial;
        p.parentASlot   = v.parentASlot;
        p.parentBSlot   = v.parentBSlot;
        p.parentAName   = v.parentAName;
        p.parentBName   = v.parentBName;
        p.partnerSlot     = v.partnerSlot;
        p.traitHeritage   = v.traitHeritage;
        p.callingSummary  = v.callingSummary;
        p.monsterHeritage = v.monsterHeritage;
        p.socialClass     = GetEffectiveSocialClass(v);
        p.nobleTitle      = GetEffectiveNobleTitle(v);
        p.callingTitle    = GetEffectiveCallingTitle(v);
        p.estateName      = v.estateName;
        p.classHeritage   = v.classHeritage;
        if (p.monsterHeritage.empty()) {
            MonsterKind mkA = DetectMonsterKind(v.parentACharType, v.parentAJob, v.parentAName);
            MonsterKind mkB = DetectMonsterKind(v.parentBCharType, v.parentBJob, v.parentBName);
            if (mkA == MonsterKind::Magus || mkB == MonsterKind::Magus) p.monsterHeritage = "Half-Magus";
            else if (mkA == MonsterKind::Worm || mkB == MonsterKind::Worm) p.monsterHeritage = "Earthworm-Blessed";
        }
        return p;
    };

    auto makeBuilder = [&](const char* rel) -> TreePerson {
        TreePerson p;
        p.slot         = 0;
        p.charType     = 0;
        p.key          = "B:0";
        p.photoKey     = "builder";
        p.name         = snap.builderName.empty() ? "Builder" : snap.builderName;
        p.relation     = rel ? rel : "You (Builder)";
        p.sex          = GetEffectiveBuilderSex(mem);
        p.stage        = m_builderProfile.stage;
        p.generation   = m_builderProfile.generation;
        p.ageDays      = m_builderProfile.ageDays;
        p.job          = m_builderProfile.professionJobId ? m_builderProfile.professionJobId : 250;
        p.personality  = m_builderProfile.personality;
        p.hairColor    = (snap.builderHairColor >= 800 && snap.builderHairColor <= 847)
                         ? snap.builderHairColor
                         : ((m_builderProfile.stage == LifeStage::Elder) ? kElderSilverHair : 806);
        p.skinColor    = m_builderProfile.skinColor;
        p.eyeColor     = m_builderProfile.eyeColor;
        p.builderStyle = m_builderPortraitStyle;
        p.hairModel    = m_builderProfile.hairModel;
        p.faceModel    = m_builderProfile.faceModel;
        p.bodyModel    = m_builderProfile.bodyModel;
        p.socialClass  = m_builderProfile.socialClass;
        p.nobleTitle   = m_builderProfile.nobleTitle;
        p.callingTitle = m_builderProfile.callingTitle.empty() ? "Master Builder" : m_builderProfile.callingTitle;
        p.estateName   = m_builderProfile.estateName;
        p.parentASlot  = m_builderProfile.parentASlot;
        p.parentBSlot  = m_builderProfile.parentBSlot;
        p.parentAName  = m_builderProfile.parentAName;
        p.parentBName  = m_builderProfile.parentBName;
        p.traitHeritage = m_builderProfile.traitHeritage;
        p.isBuilder    = true;
        p.isStory      = true;
        p.isMemorial   = false;
        return p;
    };

    auto makeFromAncestor = [&](const BuilderAncestorRecord& a, const char* rel) -> TreePerson {
        TreePerson p;
        p.slot         = -a.ancestorId;
        p.charType     = 0;
        p.key          = "BA:" + std::to_string(a.ancestorId);
        p.photoKey     = "builder_anc_" + std::to_string(a.ancestorId);
        p.name         = a.name;
        p.relation     = rel ? rel : "Past Builder";
        p.sex          = a.sex;
        p.stage        = LifeStage::Passed;
        p.generation   = a.generation;
        p.ageDays      = (std::max)(1, a.passedDay - a.birthDay);
        p.job          = 250;
        p.personality  = a.personality;
        // Remember past Builders in their own signature hair color, hairstyle & outfit so every ancestor looks like themselves!
        p.hairColor    = (a.baseHairColor >= 800 && a.baseHairColor <= 847) ? a.baseHairColor : kElderSilverHair;
        p.skinColor    = a.skinColor;
        p.eyeColor     = a.eyeColor;
        p.builderStyle = a.portraitStyle;
        p.hairModel    = a.hairModel;
        p.faceModel    = a.faceModel;
        p.bodyModel    = a.bodyModel;
        p.socialClass  = a.socialClass;
        p.nobleTitle   = a.nobleTitle;
        p.callingTitle = a.callingTitle.empty() ? "Master Builder" : a.callingTitle;
        p.estateName   = a.estateName;
        p.parentASlot  = a.parentASlot;
        p.parentBSlot  = a.parentBSlot;
        p.parentAName  = a.parentAName;
        p.parentBName  = a.parentBName;
        p.isBuilder    = true;
        p.isStory      = true;
        p.isMemorial   = true;
        return p;
    };

    auto findPerson = [&](int slot, const std::string& name, const char* rel, bool& found) -> TreePerson {
        found = false;
        if (slot == 0) {
            found = true;
            return makeBuilder(rel);
        }
        if (slot <= -1000) {
            const int ancId = -slot;
            for (const auto& a : m_builderAncestors) {
                if (a.ancestorId == ancId) {
                    found = true;
                    return makeFromAncestor(a, rel);
                }
            }
        }
        if (slot > 0) {
            auto it = m_villagers.find(static_cast<uint32_t>(slot));
            if (it != m_villagers.end() && (name.empty() || it->second.name == name)) {
                found = true;
                return makeFromRec(it->second, false, rel);
            }
        }
        if (!name.empty()) {
            if (!snap.builderName.empty() && name == snap.builderName) {
                found = true;
                return makeBuilder(rel);
            }
            for (auto it = m_builderAncestors.rbegin(); it != m_builderAncestors.rend(); ++it) {
                if (it->name == name) {
                    found = true;
                    return makeFromAncestor(*it, rel);
                }
            }
            for (const auto& kv : m_villagers) {
                if (kv.second.name == name) {
                    found = true;
                    return makeFromRec(kv.second, false, rel);
                }
            }
            for (auto it = m_memorial.rbegin(); it != m_memorial.rend(); ++it) {
                if (it->name == name) {
                    found = true;
                    return makeFromRec(*it, true, rel);
                }
            }
            for (auto it = m_buriedGraves.rbegin(); it != m_buriedGraves.rend(); ++it) {
                if (it->name == name) {
                    TreePerson p;
                    p.slot          = static_cast<int>(it->slot);
                    p.charType      = it->charType;
                    p.key           = "G:" + it->name;
                    p.photoKey      = MakePortraitPhotoKey(static_cast<int>(it->slot), it->charType, false, false, LifeStage::Passed, it->name);
                    p.name          = it->name;
                    p.relation      = rel ? rel : "";
                    p.sex           = it->sex;
                    p.stage         = LifeStage::Passed;
                    p.generation    = it->generation;
                    p.job           = it->job;
                    p.personality   = it->personality;
                    p.isMemorial    = true;
                    p.parentAName   = it->parentAName;
                    p.parentBName   = it->parentBName;
                    p.traitHeritage = it->traitHeritage;
                    found = true;
                    return p;
                }
            }
            // Graceful off-island / distant partner card (deterministic sex, colors & hairstyle from name!)
            uint8_t guessSex = 1;
            for (const char* gn : kGirlNames) { if (name == gn) { guessSex = 2; break; } }
            uint32_t h = 2166136261u;
            for (char c : name) { h ^= static_cast<unsigned char>(c); h *= 16777619u; }
            static constexpr uint16_t kDHair[] = { 804, 806, 809, 811, 816, 821, 830, 845 };
            static constexpr uint16_t kDEye[]  = { 848, 852, 860, 868, 876, 882 };
            static constexpr uint16_t kDSkin[] = { 135, 136, 137, 143, 150 };
            static constexpr uint16_t kMHair[] = { 16, 17, 14, 41 };
            static constexpr uint16_t kFHair[] = { 20, 21, 39, 18, 23 };

            TreePerson p;
            p.slot         = -1;
            p.key          = "N:" + name;
            p.photoKey     = MakePortraitPhotoKey(-1, 0, false, false, LifeStage::Adult, name);
            p.name         = name;
            p.relation     = rel ? rel : "";
            p.sex          = guessSex;
            p.stage        = LifeStage::Adult;
            p.generation   = 1;
            p.isMemorial   = false;
            p.callingTitle = "Distant Partner";
            p.hairColor    = kDHair[h % (sizeof(kDHair) / sizeof(kDHair[0]))];
            p.eyeColor     = kDEye[(h >> 5) % (sizeof(kDEye) / sizeof(kDEye[0]))];
            p.skinColor    = kDSkin[(h >> 10) % (sizeof(kDSkin) / sizeof(kDSkin[0]))];
            p.hairModel    = (guessSex == 1) ? kMHair[(h >> 15) % 4] : kFHair[(h >> 15) % 5];
            p.faceModel    = (guessSex == 1) ? 13 : 18;
            p.bodyModel    = (guessSex == 1) ? 75 : 87;
            found = true;
            return p;
        }
        return TreePerson{};
    };

    auto isChildOf = [&](const VillagerRecord& c, const TreePerson& parent) -> bool {
        if (!c.name.empty() && c.name == parent.name) return false; // Never self-parent!
        if (parent.isBuilder && !parent.isMemorial) {
            return (c.parentASlot == 0 || c.parentBSlot == 0);
        }
        if (parent.slot <= -1000) {
            if (c.parentASlot == parent.slot || c.parentBSlot == parent.slot) return true;
        }
        if (!parent.isMemorial && parent.slot > 0) {
            bool matchA = (c.parentASlot == parent.slot) && (c.parentAName.empty() || c.parentAName == parent.name);
            bool matchB = (c.parentBSlot == parent.slot) && (c.parentBName.empty() || c.parentBName == parent.name);
            if (matchA || matchB) return true;
        }
        if (!parent.name.empty()) {
            if (c.parentAName == parent.name || c.parentBName == parent.name) return true;
        }
        return false;
    };

    auto findChildren = [&](const TreePerson& parent, const char* boyRel, const char* girlRel) -> std::vector<TreePerson> {
        std::vector<TreePerson> out;
        std::set<std::string> seen;
        auto pushIfMatch = [&](const VillagerRecord& c, bool memorial) {
            if (!isChildOf(c, parent)) return;
            std::string dedup = c.name + "#" + std::to_string(c.birthDay) + "#" + std::to_string(c.slot);
            if (seen.count(dedup)) return;
            seen.insert(dedup);
            out.push_back(makeFromRec(c, memorial, c.sex == 1 ? boyRel : girlRel));
        };
        for (const auto& kv : m_villagers) pushIfMatch(kv.second, false);
        for (const auto& m  : m_memorial) {
            if (m.slot == 0) continue; // Past Builders are already represented cleanly below via m_builderAncestors (no duplicate cards!)
            pushIfMatch(m, true);
        }

        // Also include the current Builder & past Builder ancestors if this person is their parent!
        auto matchesParentRef = [&](int pSlot, const std::string& pName) -> bool {
            if ((parent.slot > 0 || parent.slot <= -1000) && pSlot == parent.slot) return true;
            if (!parent.name.empty() && !pName.empty() && pName == parent.name) return true;
            return false;
        };
        if (!(parent.isBuilder && !parent.isMemorial)) {
            if (matchesParentRef(m_builderProfile.parentASlot, m_builderProfile.parentAName) ||
                matchesParentRef(m_builderProfile.parentBSlot, m_builderProfile.parentBName)) {
                TreePerson bp = makeBuilder(GetEffectiveBuilderSex(mem) == 1 ? boyRel : girlRel);
                if (seen.insert("B:0").second) out.push_back(std::move(bp));
            }
        }
        for (const auto& a : m_builderAncestors) {
            if (parent.slot == -a.ancestorId) continue;
            if (matchesParentRef(a.parentASlot, a.parentAName) || matchesParentRef(a.parentBSlot, a.parentBName)) {
                std::string akey = "BA:" + std::to_string(a.ancestorId);
                if (seen.insert(akey).second) {
                    out.push_back(makeFromAncestor(a, a.sex == 1 ? boyRel : girlRel));
                }
            }
        }
        return out;
    };

    // Ensure we always have a valid focused person (default to currently selected villager, or first with family, or Builder!)
    if (m_familyTreeFocusSlot < 0 && m_familyTreeFocusName.empty()) {
        if (m_selectedSlot >= 0 && m_villagers.count(static_cast<uint32_t>(m_selectedSlot))) {
            m_familyTreeFocusSlot = m_selectedSlot;
            m_familyTreeFocusName = m_villagers[static_cast<uint32_t>(m_selectedSlot)].name;
        } else {
            // Prefer a villager who has parents or children so the tree opens looking lively right away!
            int bestSlot = 0;
            std::string bestName = snap.builderName;
            for (const auto& kv : m_villagers) {
                const auto& v = kv.second;
                if (v.island == snap.currentIsland && (!v.parentAName.empty() || !v.childrenNames.empty() || v.partnerSlot >= 0)) {
                    bestSlot = static_cast<int>(v.slot);
                    bestName = v.name;
                    break;
                }
            }
            m_familyTreeFocusSlot = bestSlot;
            m_familyTreeFocusName = bestName;
        }
    }

    bool focusFound = false;
    TreePerson focus = findPerson(m_familyTreeFocusSlot, m_familyTreeFocusName,
                                  (m_familyTreeFocusSlot == 0) ? "You (Builder)" : "Selected", focusFound);
    if (!focusFound) {
        focus = makeBuilder("You (Builder)");
        m_familyTreeFocusSlot = 0;
        m_familyTreeFocusName = focus.name;
    }

    // --- TOP HEADER BAR: Person Selector + Builder Tree Shortcut + Profile Jump ---
    ImDrawList* hdrDl = ImGui::GetWindowDrawList();
    ImVec2 hdrCur = ImGui::GetCursorScreenPos();
    DrawCuteTreeBadge(hdrDl, ImVec2(hdrCur.x + 14.0f, hdrCur.y + 13.0f), 12.0f);
    ImGui::Dummy(ImVec2(30.0f, 24.0f));
    ImGui::SameLine();

    ImGui::SetNextItemWidth(270.0f);
    std::string comboPreview = focus.name + (focus.isBuilder ? " (You)" : (focus.isMemorial ? " (Remembered)" : ""));
    if (ImGui::BeginCombo("##TreeFocusPicker", comboPreview.c_str())) {
        std::string bLabel = (snap.builderName.empty() ? "Builder" : snap.builderName) + " (You - Builder)##ft_b0";
        if (ImGui::Selectable(bLabel.c_str(), focus.isBuilder)) {
            m_familyTreeFocusSlot = 0;
            m_familyTreeFocusName = snap.builderName;
            focus = makeBuilder("You (Builder)");
        }
        ImGui::Separator();
        for (const auto& kv : m_villagers) {
            const auto& v = kv.second;
            char itemLbl[128];
            snprintf(itemLbl, sizeof(itemLbl), "%s  [%s | Gen %d]##ft_l%u",
                     v.name.c_str(), StageName(v.stage), v.generation, v.slot);
            bool sel = (!focus.isBuilder && !focus.isMemorial && focus.slot == static_cast<int>(v.slot));
            if (ImGui::Selectable(itemLbl, sel)) {
                m_familyTreeFocusSlot = static_cast<int>(v.slot);
                m_familyTreeFocusName = v.name;
                m_selectedSlot = static_cast<int>(v.slot);
                snprintf(m_renameBuf, sizeof(m_renameBuf), "%s", v.name.c_str());
                focus = makeFromRec(v, false, "Selected");
            }
        }
        if (!m_builderAncestors.empty()) {
            ImGui::Separator();
            for (auto it = m_builderAncestors.rbegin(); it != m_builderAncestors.rend(); ++it) {
                char itemLbl[128];
                snprintf(itemLbl, sizeof(itemLbl), "%s  [Past Builder | Gen %d]##ft_ba%d",
                         it->name.c_str(), it->generation, it->ancestorId);
                bool sel = (focus.isBuilder && focus.isMemorial && focus.slot == -it->ancestorId);
                if (ImGui::Selectable(itemLbl, sel)) {
                    m_familyTreeFocusSlot = -it->ancestorId;
                    m_familyTreeFocusName = it->name;
                    focus = makeFromAncestor(*it, "Past Builder");
                }
            }
        }
        if (!m_memorial.empty()) {
            ImGui::Separator();
            for (size_t mi = 0; mi < m_memorial.size(); ++mi) {
                const auto& m = m_memorial[mi];
                if (m.slot == 0) continue; // Past Builders are already listed cleanly above via m_builderAncestors!
                char itemLbl[128];
                snprintf(itemLbl, sizeof(itemLbl), "%s  [Remembered | Gen %d]##ft_m%zu",
                         m.name.c_str(), m.generation, mi);
                bool sel = (!focus.isBuilder && focus.isMemorial && focus.name == m.name);
                if (ImGui::Selectable(itemLbl, sel)) {
                    m_familyTreeFocusSlot = -1;
                    m_familyTreeFocusName = m.name;
                    focus = makeFromRec(m, true, "Remembered");
                }
            }
        }
        ImGui::EndCombo();
    }

    ImGui::SameLine();
    char myTreeBtn[80];
    snprintf(myTreeBtn, sizeof(myTreeBtn), "My Family Tree (%s)",
             snap.builderName.empty() ? "Builder" : snap.builderName.c_str());
    if (ImGui::Button(myTreeBtn)) {
        m_familyTreeFocusSlot = 0;
        m_familyTreeFocusName = snap.builderName;
        focus = makeBuilder("You (Builder)");
    }
    ImGui::SameLine();
    if (ImGui::Button("Refresh Tree##FTRefresh")) {
        SyncFromGameMemory(mem);
        SaveStateFile();
    }

    if (!focus.isBuilder && !focus.isMemorial && focus.slot > 0 && m_villagers.count(static_cast<uint32_t>(focus.slot))) {
        ImGui::SameLine();
        if (ImGui::Button("View Profile")) {
            m_selectedSlot = focus.slot;
            snprintf(m_renameBuf, sizeof(m_renameBuf), "%s", focus.name.c_str());
            m_switchToVillagersTab = true;
        }
    }
    if (focus.isBuilder && !focus.isMemorial) {
        ImGui::SameLine();
        if (ImGui::Button("View My Profile##FTMyProf")) {
            m_switchToMyProfileTab = true;
        }
        ImGui::SameLine();
        if (focus.sex == 1) {
            int st = ((m_builderPortraitStyle % kBuilderMaleHairCount) + kBuilderMaleHairCount) % kBuilderMaleHairCount;
            ImGui::SetNextItemWidth(135.0f);
            if (ImGui::Combo("##BuilderHairM", &st, kBuilderMaleHairNames, kBuilderMaleHairCount)) {
                m_builderPortraitStyle     = st;
                m_builderProfile.hairModel = kBuilderMaleHair3D[st];
                DQB2Mem::MemoryBridge::BuilderAppearanceRequest req;
                req.changeHairModel = true;
                req.newHairModel    = kBuilderMaleHair3D[st];
                mem.QueueBuilderAppearanceUpdate(req);
                ModManager::Instance().SaveConfig();
                SaveStateFile();
            }
        } else {
            int st = ((m_builderPortraitStyle % kBuilderFemHairCount) + kBuilderFemHairCount) % kBuilderFemHairCount;
            ImGui::SetNextItemWidth(135.0f);
            if (ImGui::Combo("##BuilderHairF", &st, kBuilderFemHairNames, kBuilderFemHairCount)) {
                m_builderPortraitStyle     = st;
                m_builderProfile.hairModel = kBuilderFemHair3D[st];
                DQB2Mem::MemoryBridge::BuilderAppearanceRequest req;
                req.changeHairModel = true;
                req.newHairModel    = kBuilderFemHair3D[st];
                mem.QueueBuilderAppearanceUpdate(req);
                ModManager::Instance().SaveConfig();
                SaveStateFile();
            }
        }
    }
    if (!focus.photoKey.empty()) {
        ImGui::SameLine();
        if (ImGui::Button("Snap Live Photo##FTPhoto")) {
            DQB2Overlay::StartLivePhotoCapture(focus.photoKey, focus.name);
        }
        if (DQB2Overlay::HasCustomPortrait(focus.photoKey)) {
            ImGui::SameLine();
            if (ImGui::SmallButton("Reset Photo##FTResetPhoto")) {
                DQB2Overlay::DeleteCustomPortrait(focus.photoKey);
            }
        }
    }
    ImGui::SameLine();
    ImGui::TextDisabled("Click any card to explore!");

    // --- BUILD FAMILY GRAPH AROUND FOCUS ---
    bool hasParentA = false, hasParentB = false;
    TreePerson parentA, parentB;
    if (focus.parentASlot >= 0 || !focus.parentAName.empty()) {
        parentA = findPerson(focus.parentASlot, focus.parentAName, "Parent", hasParentA);
        if (hasParentA && (parentA.key == focus.key || (!focus.name.empty() && parentA.name == focus.name))) hasParentA = false;
        if (hasParentA) parentA.relation = (parentA.sex == 1) ? "Father" : "Mother";
    }
    if (focus.parentBSlot >= 0 || !focus.parentBName.empty()) {
        parentB = findPerson(focus.parentBSlot, focus.parentBName, "Parent", hasParentB);
        if (hasParentB && (parentB.key == focus.key || (!focus.name.empty() && parentB.name == focus.name))) hasParentB = false;
        if (hasParentB) parentB.relation = (parentB.sex == 1) ? "Father" : "Mother";
    }
    if (hasParentA && hasParentB && parentA.key == parentB.key) hasParentB = false;

    // Grandparents for Parent A & Parent B
    std::vector<TreePerson> gpA, gpB;
    auto collectParentsOf = [&](const TreePerson& par, std::vector<TreePerson>& dest) {
        bool f1 = false, f2 = false;
        TreePerson p1, p2;
        if (par.parentASlot >= 0 || !par.parentAName.empty()) {
            p1 = findPerson(par.parentASlot, par.parentAName, "Grandparent", f1);
            if (f1 && (p1.key == par.key || p1.name == par.name || p1.name == focus.name)) f1 = false;
            if (f1) { p1.relation = (p1.sex == 1) ? "Grandfather" : "Grandmother"; dest.push_back(p1); }
        }
        if (par.parentBSlot >= 0 || !par.parentBName.empty()) {
            p2 = findPerson(par.parentBSlot, par.parentBName, "Grandparent", f2);
            if (f2 && (p2.key == par.key || p2.name == par.name || p2.name == focus.name)) f2 = false;
            if (f2 && (!f1 || p2.key != p1.key)) {
                p2.relation = (p2.sex == 1) ? "Grandfather" : "Grandmother";
                dest.push_back(p2);
            }
        }
    };
    if (hasParentA) collectParentsOf(parentA, gpA);
    if (hasParentB) collectParentsOf(parentB, gpB);

    // Children of Focus + Partners / Co-Parents
    std::vector<TreePerson> allChildren = findChildren(focus, "Son", "Daughter");
    std::vector<TreePerson> partners;
    std::vector<bool> partnerIsRomantic;
    auto addPartner = [&](const TreePerson& pt, bool romantic) -> int {
        for (size_t i = 0; i < partners.size(); ++i) {
            if (partners[i].key == pt.key) {
                if (romantic) { partners[i].relation = "Partner"; partnerIsRomantic[i] = true; }
                return static_cast<int>(i);
            }
        }
        TreePerson copy = pt;
        copy.relation = romantic ? "Partner" : "Co-Parent";
        partners.push_back(copy);
        partnerIsRomantic.push_back(romantic);
        return static_cast<int>(partners.size() - 1);
    };

    if (!focus.isBuilder && !focus.isMemorial && focus.partnerSlot >= 0) {
        bool pf = false;
        TreePerson pt = findPerson(focus.partnerSlot, "", "Partner", pf);
        if (pf && pt.key != focus.key) addPartner(pt, true);
    }
    // Show Builder <-> Spouse link right in the Family Tree (even before their first child!)
    if (focus.isBuilder && m_builderSpouseSlot >= 0) {
        auto sit = m_villagers.find(static_cast<uint32_t>(m_builderSpouseSlot));
        if (sit != m_villagers.end() && sit->second.isMarriedToBuilder) {
            TreePerson sp = makeFromRec(sit->second, false, "Spouse");
            int idx = addPartner(sp, true);
            partners[idx].relation = "Spouse";
        }
    } else if (!focus.isBuilder && !focus.isMemorial && focus.slot > 0) {
        auto fit = m_villagers.find(static_cast<uint32_t>(focus.slot));
        if (fit != m_villagers.end() && fit->second.isMarriedToBuilder) {
            TreePerson bp = makeBuilder("Spouse");
            int idx = addPartner(bp, true);
            partners[idx].relation = "Spouse";
        }
    }

    // Match each child to its co-parent index (so children branch cleanly under the right heart!)
    std::vector<int> childPartnerIdx(allChildren.size(), -1);
    for (size_t ci = 0; ci < allChildren.size(); ++ci) {
        const auto& c = allChildren[ci];
        bool aIsFocus = (focus.isBuilder && c.parentASlot == 0) ||
                        (!focus.isBuilder && ((c.parentASlot == focus.slot && (c.parentAName.empty() || c.parentAName == focus.name)) ||
                                              (!focus.name.empty() && c.parentAName == focus.name)));
        int otherSlot = aIsFocus ? c.parentBSlot : c.parentASlot;
        const std::string& otherName = aIsFocus ? c.parentBName : c.parentAName;
        if (otherSlot >= 0 || !otherName.empty()) {
            bool of = false;
            TreePerson op = findPerson(otherSlot, otherName, "Co-Parent", of);
            if (of && op.key != focus.key) {
                childPartnerIdx[ci] = addPartner(op, false);
            }
        }
    }

    // Siblings of Focus (Full siblings vs Half-siblings)
    struct SiblingNode {
        TreePerson person;
        int        sharedMask = 0; // 1 = ParentA only, 2 = ParentB only, 3 = Both
    };
    std::vector<SiblingNode> siblings;
    {
        std::map<std::string, size_t> sibIdx;
        auto isAncestorOrSelf = [&](const TreePerson& k) -> bool {
            if (k.key == focus.key || (!focus.name.empty() && k.name == focus.name && k.slot == focus.slot)) return true;
            if (hasParentA && (k.key == parentA.key || (!parentA.name.empty() && k.name == parentA.name))) return true;
            if (hasParentB && (k.key == parentB.key || (!parentB.name.empty() && k.name == parentB.name))) return true;
            for (const auto& g : gpA) if (k.key == g.key || (!g.name.empty() && k.name == g.name)) return true;
            for (const auto& g : gpB) if (k.key == g.key || (!g.name.empty() && k.name == g.name)) return true;
            return false;
        };
        auto scanSibs = [&](const TreePerson& par, int bit) {
            auto kids = findChildren(par, "Brother", "Sister");
            for (const auto& k : kids) {
                if (isAncestorOrSelf(k)) continue;
                auto it = sibIdx.find(k.key);
                if (it == sibIdx.end()) {
                    sibIdx[k.key] = siblings.size();
                    siblings.push_back({ k, bit });
                } else {
                    siblings[it->second].sharedMask |= bit;
                }
            }
        };
        if (hasParentA) scanSibs(parentA, 1);
        if (hasParentB) scanSibs(parentB, 2);
        for (auto& s : siblings) {
            if (hasParentA && hasParentB && s.sharedMask != 3) {
                s.person.relation = (s.person.sex == 1) ? "Half-Brother" : "Half-Sister";
            } else {
                s.person.relation = (s.person.sex == 1) ? "Brother" : "Sister";
            }
        }
    }

    // Order children grouped by co-parent so connecting lines never tangle!
    struct ChildBranch {
        TreePerson              child;
        int                     partnerIdx = -1;
        std::vector<TreePerson> grandkids;
        float                   subtreeW = 0.0f;
        float                   x = 0.0f;
    };
    std::vector<ChildBranch> childBranches;
    auto pushBranch = [&](size_t ci) {
        ChildBranch cb;
        cb.child      = allChildren[ci];
        cb.partnerIdx = childPartnerIdx[ci];
        cb.grandkids  = findChildren(cb.child, "Grandson", "Granddaughter");
        childBranches.push_back(std::move(cb));
    };
    for (int pi = 0; pi < static_cast<int>(partners.size()); ++pi) {
        for (size_t ci = 0; ci < allChildren.size(); ++ci) {
            if (childPartnerIdx[ci] == pi) pushBranch(ci);
        }
    }
    for (size_t ci = 0; ci < allChildren.size(); ++ci) {
        if (childPartnerIdx[ci] < 0) pushBranch(ci);
    }

    // --- COMPUTE NON-OVERLAPPING 2D LAYOUT COORDINATES ---
    constexpr float kCardW      = 278.0f;
    constexpr float kCardH      = 104.0f;
    constexpr float kGapX       = 26.0f;
    constexpr float kCoupleGapX = 54.0f;
    constexpr float kRowStepY   = kCardH + 68.0f;

    const bool hasAnyGrandparents = (!gpA.empty() || !gpB.empty());
    const bool hasAnyParents      = (hasParentA || hasParentB);
    const bool hasAnyChildren     = !childBranches.empty();
    bool hasAnyGrandchildren      = false;
    for (const auto& cb : childBranches) {
        if (!cb.grandkids.empty()) { hasAnyGrandchildren = true; break; }
    }

    float curY = 26.0f;
    const float yGrandparents = curY; if (hasAnyGrandparents) curY += kRowStepY;
    const float yParents      = curY; if (hasAnyParents)      curY += kRowStepY;
    const float yFocusRow     = curY;                         curY += kRowStepY;
    const float yChildren     = curY; if (hasAnyChildren)     curY += kRowStepY;
    const float yGrandkids    = curY; if (hasAnyGrandchildren) curY += kCardH + 24.0f;
    const float totalTreeH    = (std::max)(curY + 24.0f, 320.0f);

    struct PlacedCard {
        TreePerson person;
        float      x = 0.0f;
        float      y = 0.0f;
        bool       isFocus = false;
    };
    std::vector<PlacedCard> cards;
    auto addCard = [&](const TreePerson& tp, float x, float y, bool isFoc = false) -> size_t {
        cards.push_back({ tp, x, y, isFoc });
        return cards.size() - 1;
    };

    // Row 2: Siblings (left) -> Focus (center 0) -> Partners/Co-Parents (right)
    const float focusX = 0.0f;
    const size_t focusCardIdx = addCard(focus, focusX, yFocusRow, true);

    std::vector<size_t> siblingCardIdxs;
    {
        float sx = focusX - kGapX - kCardW;
        for (int i = static_cast<int>(siblings.size()) - 1; i >= 0; --i) {
            siblingCardIdxs.push_back(addCard(siblings[i].person, sx, yFocusRow, false));
            sx -= (kCardW + kGapX);
        }
        std::reverse(siblingCardIdxs.begin(), siblingCardIdxs.end());
    }

    std::vector<size_t> partnerCardIdxs;
    {
        float px = focusX + kCardW + kCoupleGapX;
        for (size_t i = 0; i < partners.size(); ++i) {
            partnerCardIdxs.push_back(addCard(partners[i], px, yFocusRow, false));
            px += (kCardW + kCoupleGapX);
        }
    }

    // Row 1 (Parents) & Row 0 (Grandparents)
    int parentACardIdx = -1, parentBCardIdx = -1;
    std::vector<size_t> gpACardIdxs, gpBCardIdxs;
    if (hasAnyParents) {
        // Center parents above the [Siblings .. Focus] group!
        float groupMinX = focusX;
        if (!siblingCardIdxs.empty()) groupMinX = cards[siblingCardIdxs.front()].x;
        float groupCenterX = (groupMinX + focusX + kCardW) * 0.5f;

        if (hasParentA && hasParentB) {
            float gpAW = gpA.empty() ? kCardW : (gpA.size() * kCardW + (gpA.size() - 1) * kCoupleGapX);
            float gpBW = gpB.empty() ? kCardW : (gpB.size() * kCardW + (gpB.size() - 1) * kCoupleGapX);
            float parentSpan = (std::max)(kCardW + kCoupleGapX, (gpAW + gpBW) * 0.5f + kGapX);
            float pAX = groupCenterX - parentSpan * 0.5f - kCardW * 0.5f;
            float pBX = groupCenterX + parentSpan * 0.5f - kCardW * 0.5f;
            parentACardIdx = static_cast<int>(addCard(parentA, pAX, yParents, false));
            parentBCardIdx = static_cast<int>(addCard(parentB, pBX, yParents, false));

            if (!gpA.empty()) {
                float cx = pAX + kCardW * 0.5f;
                float startX = cx - gpAW * 0.5f;
                for (size_t i = 0; i < gpA.size(); ++i) {
                    gpACardIdxs.push_back(addCard(gpA[i], startX + i * (kCardW + kCoupleGapX), yGrandparents, false));
                }
            }
            if (!gpB.empty()) {
                float cx = pBX + kCardW * 0.5f;
                float startX = cx - gpBW * 0.5f;
                for (size_t i = 0; i < gpB.size(); ++i) {
                    gpBCardIdxs.push_back(addCard(gpB[i], startX + i * (kCardW + kCoupleGapX), yGrandparents, false));
                }
            }
        } else {
            const TreePerson& onlyPar = hasParentA ? parentA : parentB;
            const auto& onlyGp        = hasParentA ? gpA : gpB;
            float pX = groupCenterX - kCardW * 0.5f;
            int idx = static_cast<int>(addCard(onlyPar, pX, yParents, false));
            if (hasParentA) parentACardIdx = idx; else parentBCardIdx = idx;
            if (!onlyGp.empty()) {
                float gw = onlyGp.size() * kCardW + (onlyGp.size() - 1) * kCoupleGapX;
                float startX = (pX + kCardW * 0.5f) - gw * 0.5f;
                for (size_t i = 0; i < onlyGp.size(); ++i) {
                    size_t gIdx = addCard(onlyGp[i], startX + i * (kCardW + kCoupleGapX), yGrandparents, false);
                    if (hasParentA) gpACardIdxs.push_back(gIdx); else gpBCardIdxs.push_back(gIdx);
                }
            }
        }
    }

    // Row 3 (Children) & Row 4 (Grandchildren)
    std::vector<size_t> childCardIdxs;
    std::vector<std::vector<size_t>> grandkidCardIdxs(childBranches.size());
    if (hasAnyChildren) {
        float totalW = 0.0f;
        for (size_t i = 0; i < childBranches.size(); ++i) {
            auto& cb = childBranches[i];
            float gkW = cb.grandkids.empty()
                ? kCardW
                : (cb.grandkids.size() * kCardW + (cb.grandkids.size() - 1) * kGapX);
            cb.subtreeW = (std::max)(kCardW, gkW);
            totalW += cb.subtreeW;
            if (i > 0) totalW += kGapX;
        }
        // Center children row beneath Focus + first Partner (or Focus if solo)
        float anchorCenterX = focusX + kCardW * 0.5f;
        if (!partnerCardIdxs.empty()) {
            anchorCenterX = (focusX + cards[partnerCardIdxs[0]].x + kCardW) * 0.5f;
        }
        float curX = anchorCenterX - totalW * 0.5f;
        for (size_t i = 0; i < childBranches.size(); ++i) {
            auto& cb = childBranches[i];
            cb.x = curX + (cb.subtreeW - kCardW) * 0.5f;
            childCardIdxs.push_back(addCard(cb.child, cb.x, yChildren, false));

            if (!cb.grandkids.empty()) {
                float gkW = cb.grandkids.size() * kCardW + (cb.grandkids.size() - 1) * kGapX;
                float gx = curX + (cb.subtreeW - gkW) * 0.5f;
                for (size_t g = 0; g < cb.grandkids.size(); ++g) {
                    grandkidCardIdxs[i].push_back(addCard(cb.grandkids[g], gx + g * (kCardW + kGapX), yGrandkids, false));
                }
            }
            curX += cb.subtreeW + kGapX;
        }
    }

    // Compute bounding box & normalize positions so everything sits cleanly inside the scrollable canvas
    float minX = 1e9f, maxX = -1e9f;
    for (const auto& c : cards) {
        if (c.x < minX) minX = c.x;
        if (c.x + kCardW > maxX) maxX = c.x + kCardW;
    }
    const float padX = 48.0f;
    const float rawTreeW = (maxX - minX) + padX * 2.0f;

    // --- SCROLLABLE GRAPHIC CANVAS ---
    const float footerH = 34.0f;
    ImGui::BeginChild("FamilyTreeCanvas", ImVec2(0, -footerH), true, ImGuiWindowFlags_HorizontalScrollbar);
    {
        const float availW = ImGui::GetContentRegionAvail().x;
        const float canvasW = (std::max)(availW, rawTreeW);
        const float canvasH = (std::max)(ImGui::GetContentRegionAvail().y, totalTreeH);
        const float shiftX = -minX + ((canvasW > rawTreeW) ? (canvasW - (maxX - minX)) * 0.5f : padX);

        ImVec2 origin = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();

        // Cozy subtle starlight / dot grid backdrop on the tree canvas
        const ImU32 dotCol = IM_COL32(140, 168, 220, 26);
        for (float gx = 24.0f; gx < canvasW; gx += 44.0f) {
            for (float gy = 24.0f; gy < canvasH; gy += 44.0f) {
                dl->AddCircleFilled(ImVec2(origin.x + gx, origin.y + gy), 1.5f, dotCol, 6);
            }
        }

        // Gentle banner above Gen-1 Original Settlers with no parents
        if (!hasAnyParents) {
            const float fx = origin.x + cards[focusCardIdx].x + shiftX + kCardW * 0.5f;
            const char* banner = focus.isBuilder ? "Founder & Builder of the Village" : "Original Settler (Generation 1)";
            ImVec2 tsz = ImGui::CalcTextSize(banner);
            dl->AddRectFilled(ImVec2(fx - tsz.x * 0.5f - 14.0f, origin.y + yFocusRow - 38.0f),
                              ImVec2(fx + tsz.x * 0.5f + 14.0f, origin.y + yFocusRow - 10.0f),
                              IM_COL32(28, 42, 74, 210), 10.0f);
            dl->AddRect(ImVec2(fx - tsz.x * 0.5f - 14.0f, origin.y + yFocusRow - 38.0f),
                        ImVec2(fx + tsz.x * 0.5f + 14.0f, origin.y + yFocusRow - 10.0f),
                        IM_COL32(228, 192, 92, 165), 10.0f, 0, 1.3f);
            dl->AddText(ImVec2(fx - tsz.x * 0.5f, origin.y + yFocusRow - 34.0f),
                        IM_COL32(248, 222, 128, 235), banner);
        }

        auto cardScreenPos = [&](size_t idx) -> ImVec2 {
            return ImVec2(origin.x + cards[idx].x + shiftX, origin.y + cards[idx].y);
        };

        const ImU32 lineGold  = IM_COL32(236, 196, 92, 220);
        const ImU32 linePink  = IM_COL32(246, 134, 178, 235);
        const ImU32 lineMint  = IM_COL32(126, 218, 172, 220);
        const ImU32 lineHalf  = IM_COL32(154, 198, 242, 200);
        const ImU32 heartFill = IM_COL32(252, 112, 162, 255);
        const ImU32 heartOut  = IM_COL32(94, 24, 52, 240);

        // --- 1) DRAW CONNECTING BRANCHES & HEARTS ---
        // Grandparents -> Parent A / Parent B
        auto drawCoupleToChild = [&](const std::vector<size_t>& gpIdxs, int childIdx) {
            if (gpIdxs.empty() || childIdx < 0) return;
            ImVec2 cPos = cardScreenPos(static_cast<size_t>(childIdx));
            float childTopX = cPos.x + kCardW * 0.5f;
            float childTopY = cPos.y;
            if (gpIdxs.size() == 2) {
                ImVec2 a = cardScreenPos(gpIdxs[0]);
                ImVec2 b = cardScreenPos(gpIdxs[1]);
                float midY = a.y + kCardH * 0.5f;
                float midX = (a.x + kCardW + b.x) * 0.5f;
                dl->AddLine(ImVec2(a.x + kCardW, midY), ImVec2(b.x, midY), linePink, 3.0f);
                float bendY = childTopY - 26.0f;
                dl->AddLine(ImVec2(midX, midY), ImVec2(midX, bendY), lineGold, 2.6f);
                dl->AddLine(ImVec2(midX, bendY), ImVec2(childTopX, bendY), lineGold, 2.6f);
                dl->AddLine(ImVec2(childTopX, bendY), ImVec2(childTopX, childTopY), lineGold, 2.6f);
                DrawCuteHeart(dl, ImVec2(midX, midY), 10.5f, heartFill, heartOut);
            } else {
                ImVec2 a = cardScreenPos(gpIdxs[0]);
                float ax = a.x + kCardW * 0.5f;
                float bendY = childTopY - 26.0f;
                dl->AddLine(ImVec2(ax, a.y + kCardH), ImVec2(ax, bendY), lineGold, 2.6f);
                dl->AddLine(ImVec2(ax, bendY), ImVec2(childTopX, bendY), lineGold, 2.6f);
                dl->AddLine(ImVec2(childTopX, bendY), ImVec2(childTopX, childTopY), lineGold, 2.6f);
            }
        };
        drawCoupleToChild(gpACardIdxs, parentACardIdx);
        drawCoupleToChild(gpBCardIdxs, parentBCardIdx);

        // Parents -> Focus + Siblings
        if (hasAnyParents) {
            ImVec2 focPos = cardScreenPos(focusCardIdx);
            float stemX = 0.0f, stemStartY = 0.0f;
            if (parentACardIdx >= 0 && parentBCardIdx >= 0) {
                ImVec2 a = cardScreenPos(static_cast<size_t>(parentACardIdx));
                ImVec2 b = cardScreenPos(static_cast<size_t>(parentBCardIdx));
                float midY = a.y + kCardH * 0.5f;
                stemX = (a.x + kCardW + b.x) * 0.5f;
                stemStartY = midY;
                dl->AddLine(ImVec2(a.x + kCardW, midY), ImVec2(b.x, midY), linePink, 3.2f);
                DrawCuteHeart(dl, ImVec2(stemX, midY), 11.5f, heartFill, heartOut);
            } else {
                size_t onlyIdx = static_cast<size_t>(parentACardIdx >= 0 ? parentACardIdx : parentBCardIdx);
                ImVec2 p = cardScreenPos(onlyIdx);
                stemX = p.x + kCardW * 0.5f;
                stemStartY = p.y + kCardH;
            }

            float branchY = focPos.y - 28.0f;
            float leftX = focPos.x + kCardW * 0.5f;
            float rightX = leftX;
            for (size_t i = 0; i < siblingCardIdxs.size(); ++i) {
                if (hasParentA && hasParentB && siblings[i].sharedMask != 3) continue; // half-siblings drawn separately below
                float sx = cardScreenPos(siblingCardIdxs[i]).x + kCardW * 0.5f;
                if (sx < leftX) leftX = sx;
                if (sx > rightX) rightX = sx;
            }
            if (stemX < leftX) leftX = stemX;
            if (stemX > rightX) rightX = stemX;

            dl->AddLine(ImVec2(stemX, stemStartY), ImVec2(stemX, branchY), lineGold, 2.8f);
            dl->AddLine(ImVec2(leftX, branchY), ImVec2(rightX, branchY), lineGold, 2.8f);
            dl->AddLine(ImVec2(focPos.x + kCardW * 0.5f, branchY), ImVec2(focPos.x + kCardW * 0.5f, focPos.y), lineGold, 2.8f);

            for (size_t i = 0; i < siblingCardIdxs.size(); ++i) {
                ImVec2 sPos = cardScreenPos(siblingCardIdxs[i]);
                float sx = sPos.x + kCardW * 0.5f;
                if (hasParentA && hasParentB && siblings[i].sharedMask != 3) {
                    // Half-sibling connects neatly from their shared parent in soft sky-blue
                    size_t sharedPIdx = static_cast<size_t>((siblings[i].sharedMask & 1) ? parentACardIdx : parentBCardIdx);
                    ImVec2 sp = cardScreenPos(sharedPIdx);
                    float spX = sp.x + kCardW * 0.5f;
                    float halfY = focPos.y - 16.0f;
                    dl->AddLine(ImVec2(spX, sp.y + kCardH), ImVec2(spX, halfY), lineHalf, 2.2f);
                    dl->AddLine(ImVec2(spX, halfY), ImVec2(sx, halfY), lineHalf, 2.2f);
                    dl->AddLine(ImVec2(sx, halfY), ImVec2(sx, sPos.y), lineHalf, 2.2f);
                } else {
                    dl->AddLine(ImVec2(sx, branchY), ImVec2(sx, sPos.y), lineGold, 2.6f);
                }
            }
        }

        // Focus <-> Partners / Co-Parents hearts & anchor points for children
        std::vector<ImVec2> coupleHearts(partners.size());
        {
            ImVec2 fPos = cardScreenPos(focusCardIdx);
            for (size_t i = 0; i < partnerCardIdxs.size(); ++i) {
                ImVec2 pPos = cardScreenPos(partnerCardIdxs[i]);
                ImU32 hFill = partnerIsRomantic[i] ? heartFill : IM_COL32(242, 168, 198, 240);
                if (i == 0) {
                    float midY = fPos.y + kCardH * 0.5f;
                    float midX = (fPos.x + kCardW + pPos.x) * 0.5f;
                    dl->AddLine(ImVec2(fPos.x + kCardW, midY), ImVec2(pPos.x, midY), linePink, 3.2f);
                    DrawCuteHeart(dl, ImVec2(midX, midY), 11.5f, hFill, heartOut);
                    coupleHearts[i] = ImVec2(midX, midY);
                } else {
                    // Additional co-parent arches neatly beneath Row 2 so it never crosses Partner 1's card!
                    float archY = fPos.y + kCardH + 16.0f + static_cast<float>(i - 1) * 10.0f;
                    float fx = fPos.x + kCardW * 0.72f;
                    float px = pPos.x + kCardW * 0.5f;
                    dl->AddLine(ImVec2(fx, fPos.y + kCardH), ImVec2(fx, archY), linePink, 2.4f);
                    dl->AddLine(ImVec2(fx, archY), ImVec2(px, archY), linePink, 2.4f);
                    dl->AddLine(ImVec2(px, archY), ImVec2(px, pPos.y + kCardH), linePink, 2.4f);
                    float hx = (fx + px) * 0.5f;
                    DrawCuteHeart(dl, ImVec2(hx, archY), 9.0f, hFill, heartOut);
                    coupleHearts[i] = ImVec2(hx, archY);
                }
            }
        }

        // Focus & Partners -> Children
        if (hasAnyChildren) {
            ImVec2 fPos = cardScreenPos(focusCardIdx);
            // Group child spans by partnerIdx (-1 for solo)
            for (int pi = -1; pi < static_cast<int>(partners.size()); ++pi) {
                std::vector<size_t> groupIdxs;
                for (size_t i = 0; i < childBranches.size(); ++i) {
                    if (childBranches[i].partnerIdx == pi) groupIdxs.push_back(i);
                }
                if (groupIdxs.empty()) continue;

                ImVec2 stemSrc = (pi >= 0)
                    ? coupleHearts[static_cast<size_t>(pi)]
                    : ImVec2(fPos.x + kCardW * 0.5f, fPos.y + kCardH);
                float cTopY = cardScreenPos(childCardIdxs[groupIdxs[0]]).y;
                float barY = cTopY - 26.0f - ((pi > 0) ? 8.0f : 0.0f);

                float lx = 1e9f, rx = -1e9f;
                for (size_t gi : groupIdxs) {
                    float cx = cardScreenPos(childCardIdxs[gi]).x + kCardW * 0.5f;
                    if (cx < lx) lx = cx;
                    if (cx > rx) rx = cx;
                }
                float spanL = (std::min)(lx, stemSrc.x);
                float spanR = (std::max)(rx, stemSrc.x);
                dl->AddLine(stemSrc, ImVec2(stemSrc.x, barY), lineGold, 2.8f);
                dl->AddLine(ImVec2(spanL, barY), ImVec2(spanR, barY), lineGold, 2.8f);
                for (size_t gi : groupIdxs) {
                    float cx = cardScreenPos(childCardIdxs[gi]).x + kCardW * 0.5f;
                    dl->AddLine(ImVec2(cx, barY), ImVec2(cx, cTopY), lineGold, 2.8f);
                }
            }

            // Children -> Grandchildren
            for (size_t i = 0; i < childBranches.size(); ++i) {
                if (grandkidCardIdxs[i].empty()) continue;
                ImVec2 cPos = cardScreenPos(childCardIdxs[i]);
                float parentBotX = cPos.x + kCardW * 0.5f;
                float parentBotY = cPos.y + kCardH;
                float gkTopY = cardScreenPos(grandkidCardIdxs[i][0]).y;
                float barY = gkTopY - 26.0f;

                float lx = parentBotX, rx = parentBotX;
                for (size_t gIdx : grandkidCardIdxs[i]) {
                    float gx = cardScreenPos(gIdx).x + kCardW * 0.5f;
                    if (gx < lx) lx = gx;
                    if (gx > rx) rx = gx;
                }
                dl->AddLine(ImVec2(parentBotX, parentBotY), ImVec2(parentBotX, barY), lineMint, 2.6f);
                dl->AddLine(ImVec2(lx, barY), ImVec2(rx, barY), lineMint, 2.6f);
                for (size_t gIdx : grandkidCardIdxs[i]) {
                    float gx = cardScreenPos(gIdx).x + kCardW * 0.5f;
                    dl->AddLine(ImVec2(gx, barY), ImVec2(gx, gkTopY), lineMint, 2.6f);
                }
            }
        }

        // --- 2) DRAW PORTRAIT CARDS & INTERACTIVE HITBOXES ---
        int clickedSlot = -999;
        std::string clickedName;

        for (size_t idx = 0; idx < cards.size(); ++idx) {
            const auto& card = cards[idx];
            const auto& p = card.person;
            ImVec2 pMin = cardScreenPos(idx);
            ImVec2 pMax(pMin.x + kCardW, pMin.y + kCardH);

            ImGui::SetCursorScreenPos(pMin);
            char btnId[64];
            snprintf(btnId, sizeof(btnId), "##FTCard_%zu", idx);
            bool clicked = ImGui::InvisibleButton(btnId, ImVec2(kCardW, kCardH));
            bool hovered = ImGui::IsItemHovered();

            if (clicked && (p.slot >= 0 || p.slot <= -1000 || !p.name.empty())) {
                clickedSlot = (p.slot <= -1000) ? p.slot : (p.isMemorial ? -1 : p.slot);
                clickedName = p.name;
            }

            // Card colors styled by stage/role
            ImU32 cardBg   = IM_COL32(20, 31, 56, 242);
            ImU32 cardEdge = IM_COL32(118, 152, 206, 220);
            ImU32 relCol   = IM_COL32(150, 218, 255, 255);
            if (card.isFocus) {
                cardBg   = IM_COL32(34, 44, 74, 250);
                cardEdge = IM_COL32(252, 210, 82, 255);
                relCol   = IM_COL32(255, 224, 114, 255);
            } else if (p.isBuilder) {
                cardBg   = IM_COL32(48, 38, 26, 246);
                cardEdge = IM_COL32(248, 204, 84, 245);
                relCol   = IM_COL32(255, 222, 118, 255);
            } else if (p.isMemorial || p.stage == LifeStage::Passed || p.stage == LifeStage::Deceased) {
                cardBg   = IM_COL32(28, 30, 48, 232);
                cardEdge = IM_COL32(174, 186, 222, 215);
                relCol   = IM_COL32(198, 208, 238, 245);
            } else if (p.stage == LifeStage::Child) {
                cardBg   = IM_COL32(20, 44, 52, 244);
                cardEdge = IM_COL32(116, 224, 178, 235);
                relCol   = IM_COL32(138, 244, 198, 255);
            } else if (p.stage == LifeStage::Elder) {
                cardBg   = IM_COL32(36, 28, 56, 244);
                cardEdge = IM_COL32(198, 168, 244, 235);
                relCol   = IM_COL32(220, 196, 255, 255);
            } else if (p.relation == "Partner" || p.relation == "Co-Parent") {
                cardEdge = IM_COL32(246, 138, 184, 240);
                relCol   = IM_COL32(255, 166, 204, 255);
            }

            if (hovered) {
                cardBg   = IM_COL32(38, 54, 92, 252);
                cardEdge = IM_COL32(255, 230, 120, 255);
            }

            // Soft drop shadow + focus halo
            dl->AddRectFilled(ImVec2(pMin.x + 3.0f, pMin.y + 4.0f),
                              ImVec2(pMax.x + 3.0f, pMax.y + 4.0f),
                              IM_COL32(0, 0, 0, 110), 12.0f);
            if (card.isFocus) {
                dl->AddRect(ImVec2(pMin.x - 3.0f, pMin.y - 3.0f),
                            ImVec2(pMax.x + 3.0f, pMax.y + 3.0f),
                            IM_COL32(252, 214, 88, 125), 14.0f, 0, 3.0f);
            }

            // Card surface & border
            dl->AddRectFilled(pMin, pMax, cardBg, 12.0f);
            dl->AddRect(pMin, pMax, cardEdge, 12.0f, 0, card.isFocus ? 2.8f : 1.8f);

            // Real official in-game DQB2 3D portrait (dynamically shaded in live hair/skin/eye/outfit colors!)
            constexpr float kPortSz = 78.0f;
            const bool keepVanillaElderHair = (!p.isStory && !p.isStoryReplaced && p.generation == 1 && p.stage == LifeStage::Elder);
            DrawRealGamePortrait(dl, ImVec2(pMin.x + 12.0f, pMin.y + (kCardH - kPortSz) * 0.5f), kPortSz,
                                 p.photoKey, p.isBuilder, p.isStory, p.charType, p.sex, p.stage, p.job,
                                 p.hairModel, p.bodyModel, p.faceModel, p.armor,
                                 p.hairColor, p.skinColor, p.eyeColor, p.isBuilder ? p.builderStyle : m_builderPortraitStyle, p.slot,
                                 p.name, p.isMemorial, (p.isStoryReplaced || p.hasCustomDressingLook), keepVanillaElderHair);

            // Clipped crisp text block on the right
            const float tx = pMin.x + 100.0f;
            const ImVec2 clipMin(tx, pMin.y + 4.0f);
            const ImVec2 clipMax(pMax.x - 8.0f, pMax.y - 4.0f);
            dl->PushClipRect(clipMin, clipMax, true);

            // Line 1: Titled Name + Gender tag
            char nameLine[96];
            std::string cardTitle = p.isBuilder ? p.name : LifeSimDialogue::FormatFullTitledName(p.name, p.nobleTitle, "");
            snprintf(nameLine, sizeof(nameLine), "%s (%s)", cardTitle.c_str(), p.sex == 1 ? "M" : "F");
            dl->AddText(ImVec2(tx, pMin.y + 13.0f), IM_COL32(252, 248, 234, 255), nameLine);

            // Line 2: Relation badge
            if (!p.relation.empty()) {
                dl->AddText(ImVec2(tx, pMin.y + 41.0f), relCol, p.relation.c_str());
            }

            // Line 3: Class / Calling / Stage & Gen
            char subLine[96];
            if (p.isBuilder && !p.isMemorial) {
                snprintf(subLine, sizeof(subLine), "%s | Gen %d",
                         p.callingTitle.empty() ? "Master Builder" : p.callingTitle.c_str(), p.generation);
            } else if (p.isBuilder && p.isMemorial) {
                snprintf(subLine, sizeof(subLine), "%s | Past Gen %d",
                         p.callingTitle.empty() ? "Master Builder" : p.callingTitle.c_str(), p.generation);
            } else if (p.isMemorial || p.stage == LifeStage::Passed) {
                snprintf(subLine, sizeof(subLine), "Remembered | Gen %d", p.generation);
            } else if (p.stage == LifeStage::Child) {
                snprintf(subLine, sizeof(subLine), "%s Child | Gen %d",
                         LifeSimDialogue::GetSocialClassShortBadge(p.socialClass), p.generation);
            } else {
                const std::string roleDisp = !p.callingTitle.empty()
                    ? p.callingTitle
                    : std::string(LifeSimDialogue::GetProfessionGroupLabel(
                        LifeSimDialogue::ClassifyParentProfession(p.job, p.charType, p.name)));
                snprintf(subLine, sizeof(subLine), "%s | Gen %d", roleDisp.c_str(), p.generation);
            }
            dl->AddText(ImVec2(tx, pMin.y + 69.0f), IM_COL32(186, 198, 222, 235), subLine);

            dl->PopClipRect();

            // Cozy rich hover tooltip
            if (hovered) {
                ImGui::BeginTooltip();
                std::string tipName = p.isBuilder ? p.name : LifeSimDialogue::FormatFullTitledName(p.name, p.nobleTitle, p.estateName);
                ImGui::TextColored(ImVec4(0.98f, 0.86f, 0.38f, 1.0f), "%s (%s)",
                                   tipName.c_str(), p.sex == 1 ? "Male" : "Female");
                if (!p.relation.empty()) {
                    ImGui::SameLine();
                    ImGui::TextDisabled("- %s", p.relation.c_str());
                }
                ImGui::Separator();
                if (p.isBuilder) {
                    ImGui::Text("%s  |  Calling: %s  |  Gen %d",
                                p.isMemorial ? "Past Builder (Remembered)" : "Your Builder",
                                p.callingTitle.empty() ? "Master Builder" : p.callingTitle.c_str(),
                                p.generation);
                    ImGui::Text("Stage: %s  |  Personality: %s",
                                StageName(p.stage),
                                LifeSimDialogue::GetPersonalityName(p.personality));
                    ImGui::Text("Face: %s  |  Outfit: %s",
                                DescribeBuilderFaceName(p.sex, p.faceModel),
                                DescribeOutfitName(p.bodyModel, 0, p.job));
                } else {
                    ImGui::Text("Class: %s  |  Calling: %s  |  Gen %d",
                                LifeSimDialogue::GetSocialClassName(p.socialClass),
                                p.callingTitle.empty() ? "Villager" : p.callingTitle.c_str(),
                                p.generation);
                    ImGui::Text("Stage: %s  |  Personality: %s",
                                StageName(p.stage),
                                LifeSimDialogue::GetPersonalityName(p.personality));
                    if (!p.parentAName.empty() || !p.parentBName.empty()) {
                        ImGui::Text("Parents: %s & %s",
                                    p.parentAName.empty() ? "?" : p.parentAName.c_str(),
                                    p.parentBName.empty() ? "?" : p.parentBName.c_str());
                    }
                    if (!p.classHeritage.empty()) {
                        ImGui::TextColored(ImVec4(1.00f, 0.84f, 0.44f, 1.0f), "Standing: %s", p.classHeritage.c_str());
                    }
                    if (!p.monsterHeritage.empty()) {
                        ImGui::TextColored(ImVec4(0.84f, 0.72f, 1.00f, 1.0f), "Heritage: %s", p.monsterHeritage.c_str());
                    }
                    if (!p.callingSummary.empty()) {
                        ImGui::TextColored(ImVec4(0.98f, 0.86f, 0.56f, 1.0f), "Calling: %s", p.callingSummary.c_str());
                    }
                    if (!p.traitHeritage.empty()) {
                        ImGui::TextColored(ImVec4(0.84f, 0.94f, 0.74f, 1.0f), "Inherited: %s", p.traitHeritage.c_str());
                    }
                }
                if (!card.isFocus) {
                    ImGui::Spacing();
                    ImGui::TextDisabled("Click to center Family Tree on %s", p.name.c_str());
                }
                ImGui::EndTooltip();
            }
        }

        // Reserve full canvas extent so scrollbars & mouse-wheel scrolling cover the entire tree
        ImGui::SetCursorScreenPos(origin);
        ImGui::Dummy(ImVec2(canvasW, canvasH));

        // Optional right-click drag panning for huge multi-gen villages!
        if (ImGui::IsWindowHovered() && ImGui::IsMouseDragging(ImGuiMouseButton_Right)) {
            ImVec2 delta = ImGui::GetIO().MouseDelta;
            ImGui::SetScrollX(ImGui::GetScrollX() - delta.x);
            ImGui::SetScrollY(ImGui::GetScrollY() - delta.y);
        }

        if (clickedSlot != -999 || !clickedName.empty()) {
            m_familyTreeFocusSlot = clickedSlot;
            m_familyTreeFocusName = clickedName;
            if (clickedSlot > 0 && m_villagers.count(static_cast<uint32_t>(clickedSlot))) {
                m_selectedSlot = clickedSlot;
                snprintf(m_renameBuf, sizeof(m_renameBuf), "%s", clickedName.c_str());
            }
        }
    }
    ImGui::EndChild();

    // Cute legend footer
    ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "[Gold] Selected/Builder");
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(1.00f, 0.62f, 0.80f, 1.0f), " | [Heart] Partners/Co-Parents");
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(0.54f, 0.94f, 0.72f, 1.0f), " | [Mint] Child");
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(0.82f, 0.72f, 0.98f, 1.0f), " | [Lavender] Elder");
    ImGui::SameLine();
    ImGui::TextDisabled(" | Right-drag or scroll to pan");
}

namespace {

void DrawRelationshipHeartMeter(ImDrawList* dl, ImVec2 origin, int affinity, bool isMarried, bool romanceEligible) {
    constexpr int   kMaxHearts = 10;
    constexpr float kHeartR    = 7.5f;
    constexpr float kSpacing   = 19.5f;

    if (affinity < 0) {
        // Negative relationship tension bar (-100..0)
        const float barW = kMaxHearts * kSpacing;
        const float barH = 14.0f;
        const float frac = (std::min)(1.0f, static_cast<float>(-affinity) / 100.0f);
        ImVec2 bMin(origin.x, origin.y + 2.0f);
        ImVec2 bMax(origin.x + barW, origin.y + 2.0f + barH);
        dl->AddRectFilled(bMin, bMax, IM_COL32(42, 34, 48, 220), 6.0f);
        ImU32 fillCol = (affinity <= -45) ? IM_COL32(226, 78, 86, 245) : IM_COL32(236, 148, 72, 240);
        dl->AddRectFilled(bMin, ImVec2(bMin.x + barW * frac, bMax.y), fillCol, 6.0f);
        dl->AddRect(bMin, bMax, IM_COL32(180, 118, 128, 220), 6.0f, 0, 1.3f);
        return;
    }

    const ImU32 fullFill    = isMarried
        ? IM_COL32(255, 110, 174, 255)
        : (romanceEligible ? IM_COL32(255, 96, 144, 255) : IM_COL32(248, 174, 82, 255));
    const ImU32 fullOutline = isMarried
        ? IM_COL32(252, 214, 92, 255)
        : IM_COL32(118, 28, 56, 235);
    const ImU32 halfFill    = isMarried
        ? IM_COL32(232, 146, 186, 220)
        : (romanceEligible ? IM_COL32(224, 134, 166, 215) : IM_COL32(216, 168, 110, 210));
    const ImU32 emptyFill   = IM_COL32(48, 56, 80, 215);
    const ImU32 emptyOut    = IM_COL32(106, 120, 152, 220);

    for (int i = 0; i < kMaxHearts; ++i) {
        ImVec2 c(origin.x + kHeartR + i * kSpacing, origin.y + kHeartR + 2.0f);
        int lo = i * 10;
        int hi = (i + 1) * 10;
        if (affinity >= hi) {
            DrawCuteHeart(dl, c, kHeartR, fullFill, fullOutline);
        } else if (affinity > lo) {
            DrawCuteHeart(dl, c, kHeartR, halfFill, fullOutline);
        } else {
            DrawCuteHeart(dl, c, kHeartR, emptyFill, emptyOut);
        }
    }

    // Subtle gold marriage threshold marker at 8.0 Hearts (between heart #8 and #9)
    if (romanceEligible && !isMarried) {
        float mx = origin.x + 8.0f * kSpacing - 1.5f;
        dl->AddLine(ImVec2(mx, origin.y), ImVec2(mx, origin.y + kHeartR * 2.0f + 4.0f),
                    IM_COL32(252, 214, 92, 185), 1.6f);
    }
}

} // namespace

void VillagerLifeSimMod::RenderGiftModal(DQB2Mem::MemoryBridge& mem) {
    if (!m_giftModalOpen) return;
    auto it = m_villagers.find(m_giftTargetSlot);
    if (it == m_villagers.end() || !it->second.isAlive) {
        m_giftModalOpen = false;
        return;
    }
    VillagerRecord& v = it->second;
    EnsureGiftProfile(v);

    const auto& snap       = mem.GetSnapshot();
    const uint8_t effSex   = GetEffectiveBuilderSex(mem);
    const bool romEligible = IsEligibleBuilderRomance(v, effSex, snap.currentIsland, false);
    const bool isMyChild   = (v.parentASlot == 0 || v.parentBSlot == 0);
    const bool isChild     = (v.stage == LifeStage::Child);
    const char* relTier    = LifeSimRelations::GetPlayerRelationTier(
        v.playerAffinity, v.isMarriedToBuilder, romEligible, isMyChild, isChild);

    ImGuiIO& io = ImGui::GetIO();
    const float winW = (std::min)(760.0f, io.DisplaySize.x - 60.0f);
    const float winH = (std::min)(620.0f, io.DisplaySize.y - 60.0f);
    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));

    bool open = true;
    char winHdr[128];
    snprintf(winHdr, sizeof(winHdr), "Give a Gift to %s  [X to Close]###GiftModal", v.name.c_str());
    if (ImGui::Begin(winHdr, &open, ImGuiWindowFlags_NoCollapse)) {
        // Header strip: Portrait + Name + Hearts meter
        const std::string photoKey = MakePortraitPhotoKey(static_cast<int>(v.slot), v.charType, false, v.isStory, v.stage, v.name, v.isStoryReplaced);
        uint16_t giftBody = 0, giftHair = 0, giftFace = 0;
        ResolveVillagerDisplayParts(v, v.stage, giftBody, giftHair, giftFace);
        const bool keepGiftElderHair = (!v.isStory && !v.isStoryReplaced && v.generation == 1 && v.stage == LifeStage::Elder);
        {
            ImVec2 pOrigin = ImGui::GetCursorScreenPos();
            constexpr float kPort = 64.0f;
            DrawRealGamePortrait(ImGui::GetWindowDrawList(), pOrigin, kPort,
                                 photoKey, false, v.isStory, v.charType, v.sex, v.stage, v.job,
                                 giftHair, giftBody, giftFace, v.liveArmor,
                                 v.baseHairColor, v.skinColor, v.eyeColor, m_builderPortraitStyle,
                                 static_cast<int>(v.slot), v.name, false,
                                 (v.isStoryReplaced || v.hasCustomDressingLook), keepGiftElderHair);
            ImGui::Dummy(ImVec2(kPort + 6.0f, kPort));
            ImGui::SameLine();
            ImGui::BeginGroup();
            const std::string titled = LifeSimDialogue::FormatFullTitledName(v.name, GetEffectiveNobleTitle(v), "");
            ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "%s", titled.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("|  %s  |  %s",
                                LifeSimDialogue::GetPersonalityName(v.personality),
                                GetEffectiveCallingTitle(v).c_str());

            ImVec2 mOrigin = ImGui::GetCursorScreenPos();
            DrawRelationshipHeartMeter(ImGui::GetWindowDrawList(), mOrigin, v.playerAffinity, v.isMarriedToBuilder, romEligible);
            ImGui::Dummy(ImVec2(202.0f, 20.0f));
            ImGui::SameLine();
            if (v.playerAffinity >= 0) {
                ImGui::TextColored(ImVec4(1.00f, 0.72f, 0.86f, 1.0f), "%.1f / 10 Hearts (%s)",
                                   static_cast<float>(v.playerAffinity) / 10.0f, relTier);
            } else {
                ImGui::TextColored(ImVec4(1.00f, 0.56f, 0.46f, 1.0f), "%d Affinity (%s)",
                                   v.playerAffinity, relTier);
            }

            int giftsToday = (v.lastPlayerGiftDay == m_currentDay) ? v.playerGiftsToday : 0;
            ImGui::TextDisabled("Gifts given today: %d (first 2 give full Hearts; tastes unlock as you gift or chat [T]!)", giftsToday);
            ImGui::EndGroup();
        }

        // Quick discovered tastes bar (undiscovered stay hidden as ???)
        auto isDiscovered = [&](uint16_t itemId) {
            return std::find(v.discoveredGifts.begin(), v.discoveredGifts.end(), itemId) != v.discoveredGifts.end();
        };
        auto formatKnownList = [&](const std::vector<uint16_t>& ids) -> std::string {
            std::string s;
            for (size_t i = 0; i < ids.size(); ++i) {
                if (i > 0) s += ", ";
                s += isDiscovered(ids[i]) ? LifeSimRelations::GetGiftItemName(ids[i]) : "???";
            }
            return s.empty() ? "???" : s;
        };
        ImGui::Separator();
        ImGui::TextColored(ImVec4(1.00f, 0.66f, 0.82f, 1.0f), "Loved: %s", formatKnownList(v.lovedGifts).c_str());
        ImGui::TextColored(ImVec4(0.56f, 0.94f, 0.70f, 1.0f), "Liked: %s", formatKnownList(v.likedGifts).c_str());
        ImGui::TextColored(ImVec4(1.00f, 0.58f, 0.52f, 1.0f), "Disliked: %s", formatKnownList(v.dislikedGifts).c_str());
        ImGui::Separator();

        // Filter row
        static bool s_ownedOnly = false;
        static int  s_catFilter = 0; // 0=All, 1=Food/Sweet/Drink, 2=Crop/Flower, 3=Herb/Craft, 4=Metal/Nature, 5=Rough
        const auto& catalog = LifeSimRelations::GetGiftCatalog();
        int ownedTypes = 0;
        for (const auto& g : catalog) {
            if (mem.CountItemOwned(g.itemId) > 0) ownedTypes++;
        }

        ImGui::Checkbox("Show Only Items in My Bag", &s_ownedOnly);
        ImGui::SameLine();
        ImGui::TextDisabled("(%d / %zu gift types currently in Inventory/Bag)", ownedTypes, catalog.size());

        static const char* kCatNames[] = { "All", "Food & Drinks", "Crops & Flowers", "Herbs & Crafts", "Metals & Nature", "Rough" };
        for (int ci = 0; ci < 6; ++ci) {
            if (ci > 0) ImGui::SameLine();
            bool sel = (s_catFilter == ci);
            if (sel) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.82f, 0.62f, 0.16f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_Text,   ImVec4(0.08f, 0.08f, 0.12f, 1.0f));
            }
            if (ImGui::SmallButton(kCatNames[ci])) s_catFilter = ci;
            if (sel) ImGui::PopStyleColor(2);
        }

        auto catMatches = [](const char* cat, int filter) -> bool {
            if (filter == 0) return true;
            std::string c = cat ? cat : "";
            if (filter == 1) return c == "Food" || c == "Sweet" || c == "Drink";
            if (filter == 2) return c == "Crop" || c == "Flower";
            if (filter == 3) return c == "Herb" || c == "Craft";
            if (filter == 4) return c == "Metal" || c == "Nature";
            if (filter == 5) return c == "Rough";
            return true;
        };

        ImGui::Spacing();
        ImGui::BeginChild("GiftCatalogScroll", ImVec2(0, -44.0f), true);

        // Sort owned items first so the player can hand over gifts effortlessly!
        std::vector<size_t> indices;
        indices.reserve(catalog.size());
        for (size_t i = 0; i < catalog.size(); ++i) {
            if (!catMatches(catalog[i].category, s_catFilter)) continue;
            int cnt = mem.CountItemOwned(catalog[i].itemId);
            if (s_ownedOnly && cnt <= 0) continue;
            indices.push_back(i);
        }
        std::stable_sort(indices.begin(), indices.end(), [&](size_t a, size_t b) {
            bool oa = mem.CountItemOwned(catalog[a].itemId) > 0;
            bool ob = mem.CountItemOwned(catalog[b].itemId) > 0;
            return oa && !ob;
        });

        if (indices.empty()) {
            ImGui::TextDisabled("No matching items in your Inventory/Bag right now. Uncheck 'Show Only Items in My Bag' to browse all giftable items!");
        } else {
            for (size_t idx : indices) {
                const auto& g = catalog[idx];
                const int owned = mem.CountItemOwned(g.itemId);
                const bool known = isDiscovered(g.itemId);
                const auto react = LifeSimRelations::EvaluateGiftReaction(g.itemId, v.lovedGifts, v.likedGifts, v.dislikedGifts);

                ImGui::PushID(static_cast<int>(g.itemId));
                if (owned > 0) {
                    ImGui::PushStyleColor(ImGuiCol_Button,        ImVec4(0.18f, 0.50f, 0.36f, 0.96f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.64f, 0.46f, 1.00f));
                    if (ImGui::Button("Give x1", ImVec2(82.0f, 0.0f))) {
                        if (GiveGiftToNpc(mem, v, g.itemId)) {
                            m_giftModalOpen = false;
                            ImGui::PopStyleColor(2);
                            ImGui::PopID();
                            break;
                        }
                    }
                    ImGui::PopStyleColor(2);
                } else {
                    ImGui::BeginDisabled();
                    ImGui::Button("None", ImVec2(82.0f, 0.0f));
                    ImGui::EndDisabled();
                }

                ImGui::SameLine();
                ImGui::TextColored(owned > 0 ? ImVec4(0.98f, 0.96f, 0.90f, 1.0f) : ImVec4(0.58f, 0.62f, 0.70f, 1.0f),
                                   "%-20s", g.name);
                ImGui::SameLine();
                ImGui::TextDisabled("[%s]", g.category);
                ImGui::SameLine(370.0f);
                if (owned > 0) {
                    ImGui::TextColored(ImVec4(0.56f, 0.94f, 0.70f, 1.0f), "In Bag: %d", owned);
                } else {
                    ImGui::TextDisabled("In Bag: 0");
                }
                ImGui::SameLine(490.0f);
                if (known) {
                    if (react == LifeSimRelations::GiftReaction::Loved)
                        ImGui::TextColored(ImVec4(1.00f, 0.62f, 0.82f, 1.0f), "[LOVED +1.5H]");
                    else if (react == LifeSimRelations::GiftReaction::Liked)
                        ImGui::TextColored(ImVec4(0.54f, 0.94f, 0.68f, 1.0f), "[LIKED +0.8H]");
                    else if (react == LifeSimRelations::GiftReaction::Disliked)
                        ImGui::TextColored(ImVec4(1.00f, 0.52f, 0.46f, 1.0f), "[DISLIKED -0.9H]");
                    else
                        ImGui::TextDisabled("[Neutral +0.3H]");
                } else {
                    ImGui::TextDisabled("[??? Taste Unknown]");
                }
                ImGui::PopID();
            }
        }
        ImGui::EndChild();

        if (ImGui::Button("Close [X]", ImVec2(150.0f, 32.0f))) {
            m_giftModalOpen = false;
        }
    }
    ImGui::End();
    if (!open) m_giftModalOpen = false;
}

void VillagerLifeSimMod::OnRenderTab(DQB2Mem::MemoryBridge& mem) {
    if(m_revisionState.Managed()&&(!IsEnabled()||!m_revisionState.CanRun()))return;
    const auto& snap = mem.GetSnapshot();

    ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "Villager Life Sim - Aging, Personalities & Families");
    ImGui::SameLine();
    ImGui::TextDisabled("(Day %d)", m_currentDay);
    ImGui::Separator();

    if (!snap.inGame) {
        ImGui::Spacing();
        ImGui::TextWrapped("Load a save file in Dragon Quest Builders 2 to activate live villager aging, 30s proximity child spawning, and personality dialogue.");
        ImGui::Spacing();
        ImGui::TextColored(ImVec4(0.65f, 0.90f, 0.65f, 1.0f), "Status: Enabled and waiting for save load.");
        return;
    }

    if (!mem.HasNpcTable()) {
        ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.30f, 1.0f), "Searching for live Villager table in memory...");
        if (ImGui::Button("Scan NPC Memory Now")) {
            mem.ScanForNpcTable();
            if (mem.HasNpcTable()) SyncFromGameMemory(mem);
        }
        return;
    }

    int popOnCur = mem.CountResidentsOnIsland(snap.currentIsland);
    ImGui::Text("Island: %s  |  Residents: %d / %d  |  Tracked Humans: %zu  |  Story Era: %s",
                DQB2Mem::MemoryBridge::GetIslandName(snap.currentIsland),
                popOnCur, m_maxResidentsPerIsland, m_villagers.size(),
                LifeSimDialogue::GetStoryActName(m_currentStoryAct));

    if (ImGui::Button("Sync Villagers")) {
        SyncFromGameMemory(mem);
    }
    ImGui::SameLine();
    if (ImGui::Button("Save Life Sim State")) {
        SaveStateFile();
        ModManager::Instance().PushToast("Life Sim Saved", "Village ages, personalities, and family trees saved.", 3.5f);
    }
    if (snap.liveSpawnerReady) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.42f, 0.92f, 0.52f, 1.0f), "  [Live 3D Spawner Active]");
    }
    if (mem.IsUnlimitedChildScaleActive()) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.54f, 0.96f, 0.78f, 1.0f), "  [Unlimited Small Children]");
    }

    ImGui::Spacing();
    if (ImGui::BeginTabBar("##LifeSimSubTabs")) {
        // --- SUBTAB 1: VILLAGERS & FAMILY INSPECTOR (opens immediately on [H]!) ---
        ImGuiTabItemFlags vilTabFlags = m_switchToVillagersTab ? ImGuiTabItemFlags_SetSelected : 0;
        m_switchToVillagersTab = false;
        if (ImGui::BeginTabItem("Villagers", nullptr, vilTabFlags)) {
            // Population summary & Builder family cooldown bar
            int cntChild = 0, cntAdult = 0, cntElder = 0, cntDeceased = 0;
            for (const auto& kv : m_villagers) {
                const auto& v = kv.second;
                if (m_filterIsland == 0 && v.island != snap.currentIsland) continue;
                if (v.stage == LifeStage::Child) cntChild++;
                else if (v.stage == LifeStage::Adult) cntAdult++;
                else if (v.stage == LifeStage::Elder) cntElder++;
                else if (v.stage == LifeStage::Deceased) cntDeceased++;
            }
            ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f),
                               "Children: %d  |  Adults: %d  |  Elders: %d", cntChild, cntAdult, cntElder);
            if (cntDeceased > 0) {
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(0.92f, 0.78f, 1.00f, 1.0f), "  |  Awaiting Burial: %d", cntDeceased);
            }
            int bCd = GetBuilderChildCooldownDaysLeft();
            if (bCd > 0) {
                ImGui::SameLine();
                ImGui::TextDisabled("  |  Builder Family Cooldown: %d %s", bCd, bCd == 1 ? "day" : "days");
            }

            // Filter row: Island, Stage, and Name Search (fully scrollable & easy to read with many NPCs!)
            ImGui::RadioButton("Current Island", &m_filterIsland, 0);
            ImGui::SameLine();
            ImGui::RadioButton("All Islands", &m_filterIsland, -1);
            ImGui::SameLine();
            static const char* kStageFilters[] = { "All Stages", "Children", "Adults", "Elders", "Awaiting Burial" };
            int stageComboIdx = m_filterStage + 1;
            ImGui::SetNextItemWidth(175.0f);
            if (ImGui::Combo("##StageFilter", &stageComboIdx, kStageFilters, 5)) {
                m_filterStage = stageComboIdx - 1;
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::InputTextWithHint("##VillagerSearch", "Search villager name...", m_villagerSearchBuf, sizeof(m_villagerSearchBuf));

            auto containsCaseInsensitive = [](const std::string& hay, const char* needle) -> bool {
                if (!needle || needle[0] == '\0') return true;
                auto toLo = [](char c) -> char { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; };
                std::string h = hay;
                for (char& c : h) c = toLo(c);
                std::string n = needle;
                for (char& c : n) c = toLo(c);
                return h.find(n) != std::string::npos;
            };

            ImGui::Columns(2, "VillagerSplit", true);
            ImGui::SetColumnWidth(0, 560.0f);

            ImGui::BeginChild("VillagerList", ImVec2(0, 0), true);
            int shownCount = 0;
            for (const auto& kv : m_villagers) {
                const auto& v = kv.second;
                if (m_filterIsland == 0 && v.island != snap.currentIsland) continue;
                if (m_filterStage >= 0 && static_cast<int>(v.stage) != m_filterStage) continue;
                if (!containsCaseInsensitive(v.name, m_villagerSearchBuf)) continue;
                shownCount++;

                char stageTag[40];
                if (v.stage == LifeStage::Deceased) {
                    snprintf(stageTag, sizeof(stageTag), "Awaiting Burial");
                } else if (IsStoryAgingEligible(v)) {
                    if (m_enableFastRealTimeAging) {
                        if (v.stage == LifeStage::Child)
                            snprintf(stageTag, sizeof(stageTag), "Child %.0f/%.0fs", v.stageElapsedSeconds, m_childRealSeconds);
                        else if (v.stage == LifeStage::Adult && !(v.isStory && v.isStoryReplaced))
                            snprintf(stageTag, sizeof(stageTag), "Adult %.0f/%.0fs", v.stageElapsedSeconds, m_adultRealSeconds);
                        else if (v.stage == LifeStage::Elder && m_enableElderDeath && !(v.isStory && v.isStoryReplaced))
                            snprintf(stageTag, sizeof(stageTag), "Elder %.0f/%.0fs", v.stageElapsedSeconds, m_elderRealSeconds);
                        else
                            snprintf(stageTag, sizeof(stageTag), "%s", StageName(v.stage));
                    } else {
                        if (v.stage == LifeStage::Child)
                            snprintf(stageTag, sizeof(stageTag), "Child %d/%dd", v.ageDays, m_childDays);
                        else if (v.stage == LifeStage::Adult)
                            snprintf(stageTag, sizeof(stageTag), "Adult %d/%dd", (std::max)(0, v.ageDays - m_childDays), m_adultDays);
                        else if (v.stage == LifeStage::Elder && m_enableElderDeath)
                            snprintf(stageTag, sizeof(stageTag), "Elder %dd", (std::max)(0, v.ageDays - m_childDays - m_adultDays));
                        else
                            snprintf(stageTag, sizeof(stageTag), "%s", StageName(v.stage));
                    }
                } else {
                    snprintf(stageTag, sizeof(stageTag), "%s", StageName(v.stage));
                }

                const uint8_t listEffSex = GetEffectiveBuilderSex(mem);
                char relSuffix[40] = {};
                if (v.isMarriedToBuilder) {
                    snprintf(relSuffix, sizeof(relSuffix), " [Spouse]");
                } else if (v.playerAffinity >= m_marriageHeartThreshold &&
                           IsEligibleBuilderRomance(v, listEffSex, snap.currentIsland, false)) {
                    snprintf(relSuffix, sizeof(relSuffix), " [%.0fH!]", static_cast<float>(v.playerAffinity) / 10.0f);
                } else if (v.partnerSlot >= 0) {
                    snprintf(relSuffix, sizeof(relSuffix), " <3");
                } else if (v.playerAffinity >= 20) {
                    snprintf(relSuffix, sizeof(relSuffix), " [%.0fH]", static_cast<float>(v.playerAffinity) / 10.0f);
                } else if (v.playerAffinity <= -15) {
                    snprintf(relSuffix, sizeof(relSuffix), " [Strained]");
                }

                char label[220];
                snprintf(label, sizeof(label), "%s  [%s | %s | %s | Gen %d]%s##v%u",
                         v.name.c_str(), v.sex == 1 ? "M" : "F", stageTag,
                         LifeSimDialogue::GetPersonalityName(v.personality),
                         v.generation, relSuffix, v.slot);
                bool selected = (m_selectedSlot == static_cast<int>(v.slot));
                if (ImGui::Selectable(label, selected)) {
                    m_selectedSlot = static_cast<int>(v.slot);
                    snprintf(m_renameBuf, sizeof(m_renameBuf), "%s", v.name.c_str());
                }
            }
            if (shownCount == 0) {
                ImGui::TextDisabled("No villagers match the current filter.");
            }
            ImGui::EndChild();

            ImGui::NextColumn();
            ImGui::BeginChild("VillagerDetail", ImVec2(0, 0), true);
            static uint32_t s_divorceConfirmSlot = 0;
            static uint32_t s_breakUpConfirmSlot = 0;
            static uint32_t s_resetRelConfirmSlot = 0;
            static uint32_t s_deleteNpcConfirmSlot = 0;
            auto selIt = (m_selectedSlot >= 0) ? m_villagers.find(static_cast<uint32_t>(m_selectedSlot)) : m_villagers.end();
            if (selIt != m_villagers.end()) {
                bool deletedThisFrame = false;
                VillagerRecord& v = selIt->second;
                EnsureGiftProfile(v);
                EnsureDesiredMaxChildren(v);
                const uint8_t effBuilderSex = GetEffectiveBuilderSex(mem);
                const bool romEligible = IsEligibleBuilderRomance(v, effBuilderSex, snap.currentIsland, false);
                const bool isBuildersKid = (v.parentASlot == 0 || v.parentBSlot == 0);
                const char* playerRelTier = LifeSimRelations::GetPlayerRelationTier(
                    v.playerAffinity, v.isMarriedToBuilder, romEligible, isBuildersKid, v.stage == LifeStage::Child);
                const int builderKidsTotal = CountTotalBuilderChildren();
                const int npcKidsTotal     = CountNpcTotalChildren(v);
                const int npcKidsMax       = GetNpcEffectiveMaxChildren(v);

                // Profile header with real official DQB2 portrait (live-colored by age/hair/skin/eyes/outfit!)
                const std::string profPhotoKey = MakePortraitPhotoKey(static_cast<int>(v.slot), v.charType, false, v.isStory, v.stage, v.name, v.isStoryReplaced);
                uint16_t profBody = 0, profHairModel = 0, profFace = 0;
                ResolveVillagerDisplayParts(v, v.stage, profBody, profHairModel, profFace);
                const bool keepProfElderHair = (!v.isStory && !v.isStoryReplaced && v.generation == 1 && v.stage == LifeStage::Elder);
                {
                    ImVec2 pOrigin = ImGui::GetCursorScreenPos();
                    constexpr float kProfPort = 82.0f;
                    DrawRealGamePortrait(ImGui::GetWindowDrawList(), pOrigin, kProfPort,
                                         profPhotoKey, false, v.isStory, v.charType, v.sex, v.stage, v.job,
                                         profHairModel, profBody, profFace, v.liveArmor,
                                         v.baseHairColor, v.skinColor, v.eyeColor, m_builderPortraitStyle,
                                         static_cast<int>(v.slot), v.name, false,
                                         (v.isStoryReplaced || v.hasCustomDressingLook), keepProfElderHair);
                    ImGui::Dummy(ImVec2(kProfPort + 6.0f, kProfPort));
                    ImGui::SameLine();
                    ImGui::BeginGroup();
                    ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "%s", v.name.c_str());
                    ImGui::SameLine();
                    ImGui::TextDisabled("(Slot %u%s)", v.slot, v.isStory ? ", Story NPC" : "");
                    ImGui::SameLine();
                    ImVec4 tierCol = v.isMarriedToBuilder
                        ? ImVec4(1.00f, 0.72f, 0.90f, 1.0f)
                        : (v.playerAffinity < 0 ? ImVec4(1.00f, 0.56f, 0.46f, 1.0f) : ImVec4(0.68f, 0.94f, 0.80f, 1.0f));
                    ImGui::TextColored(tierCol, " [%s]", playerRelTier);

                    int relPars = (!v.parentAName.empty() ? 1 : 0) + (!v.parentBName.empty() ? 1 : 0);

                    ImGui::PushStyleColor(ImGuiCol_Button,        ImVec4(0.14f, 0.40f, 0.34f, 0.96f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.54f, 0.45f, 1.00f));
                    ImGui::PushStyleColor(ImGuiCol_ButtonActive,  ImVec4(0.86f, 0.68f, 0.24f, 1.00f));
                    ImVec2 btnPos = ImGui::GetCursorScreenPos();
                    bool openTree = ImGui::Button("      Family Tree##ProfTreeBtn", ImVec2(182.0f, 34.0f));
                    ImGui::PopStyleColor(3);
                    DrawCuteTreeBadge(ImGui::GetWindowDrawList(), ImVec2(btnPos.x + 20.0f, btnPos.y + 17.0f), 11.5f);
                    if (openTree) {
                        m_familyTreeFocusSlot   = static_cast<int>(v.slot);
                        m_familyTreeFocusName   = v.name;
                        m_switchToFamilyTreeTab = true;
                    }
                    if (v.isAlive && v.stage != LifeStage::Deceased && v.stage != LifeStage::Passed) {
                        ImGui::SameLine();
                        ImGui::PushStyleColor(ImGuiCol_Button,        ImVec4(0.56f, 0.24f, 0.44f, 0.96f));
                        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.74f, 0.32f, 0.58f, 1.00f));
                        if (ImGui::Button("Give Gift [U]##ProfGiftBtn", ImVec2(128.0f, 34.0f))) {
                            OpenGiftModal(v.slot, mem);
                        }
                        ImGui::PopStyleColor(2);
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Snap Photo##ProfPhotoBtn", ImVec2(114.0f, 34.0f))) {
                        DQB2Overlay::StartLivePhotoCapture(profPhotoKey, v.name);
                    }
                    if (DQB2Overlay::HasCustomPortrait(profPhotoKey)) {
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Reset##ProfResetPhoto")) {
                            DQB2Overlay::DeleteCustomPortrait(profPhotoKey);
                        }
                    }
                    ImGui::TextDisabled("Family: %d %s, %d/%d %s  |  Your Kids: %d/%d",
                                        relPars, relPars == 1 ? "parent" : "parents",
                                        npcKidsTotal, npcKidsMax, npcKidsTotal == 1 ? "child" : "children",
                                        builderKidsTotal, m_maxBuilderChildren);
                    ImGui::EndGroup();
                }
                ImGui::Separator();

                if (ImGui::BeginTabBar("##ProfileSubTabs")) {
                    // ================================================================
                    // PROFILE SUB-TAB 1: OVERVIEW & FAMILY
                    // ================================================================
                    if (ImGui::BeginTabItem("Overview & Family")) {
                        ImGui::Text("Stage: %s   |   Gen: %d   |   Age: %d days",
                                    StageName(v.stage), v.generation, v.ageDays);
                        {
                            const MonsterKind mkSelf = DetectMonsterKind(v.charType, v.job, v.name);
                            if (mkSelf != MonsterKind::None && !v.isStoryReplaced) {
                                const char* mLook = (mkSelf == MonsterKind::Magus) ? "Purple Magus (Monster Ally)"
                                                  : (mkSelf == MonsterKind::Worm)  ? "Giant Pink Earthworm in Straw Hat"
                                                                                   : "Friendly Monster Ally";
                                ImGui::TextColored(ImVec4(0.76f, 0.88f, 1.00f, 1.0f), "Look: %s", mLook);
                            } else {
                                const uint16_t effHairCol = (!keepProfElderHair && (v.stage == LifeStage::Elder || v.stage == LifeStage::Deceased || v.stage == LifeStage::Passed))
                                    ? static_cast<uint16_t>((v.slot % 2 == 0) ? kElderSilverHair : kElderGrayHair)
                                    : v.baseHairColor;
                                ImGui::TextColored(ImVec4(0.76f, 0.88f, 1.00f, 1.0f),
                                                   "Look: %s %s, %s eyes, %s%s",
                                                   DescribeHairColor(effHairCol),
                                                   DescribeHairStyleName(profHairModel, v.sex),
                                                   DescribeEyeColor(v.eyeColor),
                                                   DescribeOutfitName(profBody, v.liveArmor, v.job),
                                                   v.hasCustomDressingLook ? "  [Dressing Table]" : "");
                            }
                        }
                        if (v.isStoryNewcomer && !v.newcomerOrigin.empty()) {
                            ImGui::TextColored(ImVec4(0.56f, 0.94f, 0.76f, 1.0f),
                                               "Newcomer: Moved here from %s (succeeded %s)",
                                               v.newcomerOrigin.c_str(),
                                               v.storyRoleLegacy.empty() ? "a former villager" : v.storyRoleLegacy.c_str());
                        } else if (v.isStoryReplaced && !v.storyRoleLegacy.empty()) {
                            ImGui::TextColored(ImVec4(0.98f, 0.86f, 0.42f, 1.0f),
                                               "Heir: Carrying on %s's legacy in town!",
                                               v.storyRoleLegacy.c_str());
                        }

                        if (v.isStory && !v.isStoryReplaced && (v.charType == 1 || v.slot == 1)) {
                            ImGui::TextColored(ImVec4(0.84f, 0.66f, 1.00f, 1.0f),
                                               "Ageless Companion (does not age or pass away)");
                        }
                        // Visual stage aging progress bar for ALL aging villagers (including default Story NPCs!)
                        if (IsStoryAgingEligible(v) && v.stage != LifeStage::Deceased && v.stage != LifeStage::Passed) {
                            float frac = 0.0f;
                            char progLabel[64] = {};
                            bool showBar = false;
                            if (m_enableFastRealTimeAging) {
                                if (v.stage == LifeStage::Child) {
                                    float tgt = (std::max)(1.0f, m_childRealSeconds);
                                    frac = (std::min)(1.0f, v.stageElapsedSeconds / tgt);
                                    snprintf(progLabel, sizeof(progLabel), "Child -> Adult: %.0f / %.0fs", v.stageElapsedSeconds, tgt);
                                    showBar = true;
                                } else if (v.stage == LifeStage::Adult) {
                                    float tgt = (std::max)(1.0f, m_adultRealSeconds);
                                    frac = (std::min)(1.0f, v.stageElapsedSeconds / tgt);
                                    snprintf(progLabel, sizeof(progLabel), "Adult -> Elder: %.0f / %.0fs", v.stageElapsedSeconds, tgt);
                                    showBar = true;
                                } else if (v.stage == LifeStage::Elder && m_enableElderDeath) {
                                    float tgt = (std::max)(1.0f, m_elderRealSeconds);
                                    frac = (std::min)(1.0f, v.stageElapsedSeconds / tgt);
                                    snprintf(progLabel, sizeof(progLabel),
                                             v.isStory ? "Elder -> Succession: %.0f / %.0fs" : "Elder -> Final Rest: %.0f / %.0fs",
                                             v.stageElapsedSeconds, tgt);
                                    showBar = true;
                                }
                            } else {
                                if (v.stage == LifeStage::Child) {
                                    int tgt = (std::max)(1, m_childDays);
                                    frac = (std::min)(1.0f, static_cast<float>(v.ageDays) / static_cast<float>(tgt));
                                    snprintf(progLabel, sizeof(progLabel), "Child -> Adult: %d / %d days", v.ageDays, tgt);
                                    showBar = true;
                                } else if (v.stage == LifeStage::Adult) {
                                    int cur = (std::max)(0, v.ageDays - m_childDays);
                                    int tgt = (std::max)(1, m_adultDays);
                                    frac = (std::min)(1.0f, static_cast<float>(cur) / static_cast<float>(tgt));
                                    snprintf(progLabel, sizeof(progLabel), "Adult -> Elder: %d / %d days", cur, tgt);
                                    showBar = true;
                                } else if (v.stage == LifeStage::Elder && m_enableElderDeath) {
                                    int cur  = (std::max)(0, v.ageDays - m_childDays - m_adultDays);
                                    int minE = (std::max)(1, (std::min)(m_elderMinDays, m_elderMaxDays));
                                    int maxE = (std::max)(minE, (std::max)(m_elderMinDays, m_elderMaxDays));
                                    frac = (std::min)(1.0f, static_cast<float>(cur) / static_cast<float>(maxE));
                                    snprintf(progLabel, sizeof(progLabel),
                                             "Golden Years: %d %s (passes naturally %d-%dd)",
                                             cur, cur == 1 ? "day" : "days", minE, maxE);
                                    showBar = true;
                                }
                            }
                            if (showBar) {
                                ImGui::ProgressBar(frac, ImVec2(-1.0f, 22.0f), progLabel);
                            }
                        }

                        ImGui::TextColored(ImVec4(0.70f, 0.92f, 1.0f, 1.0f), "Personality: %s (%s)",
                                           LifeSimDialogue::GetPersonalityName(v.personality),
                                           LifeSimDialogue::GetPersonalityTagline(v.personality));
                        EnsureDailyMood(v, false);
                        ImGui::TextColored(ImVec4(0.98f, 0.92f, 0.62f, 1.0f),
                                           "Mood Today: %s (%s)",
                                           LifeSimDialogue::GetDailyMoodName(v.dailyMood),
                                           v.moodReason.empty() ? "Enjoying the day" : v.moodReason.c_str());
                        ImGui::TextColored(ImVec4(1.00f, 0.80f, 0.90f, 1.0f),
                                           "Family Goal: Wants up to %d children (%d/%d so far)",
                                           npcKidsMax, npcKidsTotal, npcKidsMax);
                        const auto vClass = GetEffectiveSocialClass(v);
                        const std::string vTitle = GetEffectiveNobleTitle(v);
                        const std::string vCall  = GetEffectiveCallingTitle(v);
                        const std::string vFull  = LifeSimDialogue::FormatFullTitledName(v.name, vTitle, v.estateName);
                        ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "Rank: %s  |  %s",
                                           LifeSimDialogue::GetSocialClassName(vClass), vFull.c_str());
                        ImGui::Text("Sex: %s   |   Calling: %s (Type #%u)",
                                    v.sex == 1 ? "Male" : "Female",
                                    vCall.c_str(), v.charType);
                        if (!v.classHeritage.empty()) {
                            ImGui::TextColored(ImVec4(1.00f, 0.86f, 0.56f, 1.0f), "Lineage: %s", v.classHeritage.c_str());
                        }
                        if (ImGui::SmallButton("Grant Title / Change Job [K]##ProfBestow")) {
                            OpenBestowModal(v.slot, mem);
                        }
                        ImGui::Text("Genetics: Hair #%u  Skin #%u  Eyes #%u",
                                    v.baseHairColor, v.skinColor, v.eyeColor);
                        std::string dispHeritage = v.monsterHeritage;
                        if (dispHeritage.empty()) {
                            MonsterKind mkA = DetectMonsterKind(v.parentACharType, v.parentAJob, v.parentAName);
                            MonsterKind mkB = DetectMonsterKind(v.parentBCharType, v.parentBJob, v.parentBName);
                            if (mkA == MonsterKind::Magus || mkB == MonsterKind::Magus) dispHeritage = "Half-Magus";
                            else if (mkA == MonsterKind::Worm || mkB == MonsterKind::Worm) dispHeritage = "Earthworm-Blessed";
                        }
                        if (!dispHeritage.empty()) {
                            ImGui::TextColored(ImVec4(0.86f, 0.72f, 1.00f, 1.0f), "Heritage: %s", dispHeritage.c_str());
                        }
                        if (!v.callingSummary.empty()) {
                            ImGui::TextColored(ImVec4(0.98f, 0.86f, 0.54f, 1.0f), "Calling: %s", v.callingSummary.c_str());
                        }
                        if (!v.traitHeritage.empty()) {
                            ImGui::TextWrapped("Inherited: %s", v.traitHeritage.c_str());
                        }

                        ImGui::Spacing();
                        if (!v.parentAName.empty() || !v.parentBName.empty()) {
                            const char* lblA = LifeSimDialogue::GetProfessionGroupLabel(
                                LifeSimDialogue::ClassifyParentProfession(v.parentAJob, v.parentACharType, v.parentAName));
                            const char* lblB = LifeSimDialogue::GetProfessionGroupLabel(
                                LifeSimDialogue::ClassifyParentProfession(v.parentBJob, v.parentBCharType, v.parentBName));
                            ImGui::Text("Parents: %s (%s) & %s (%s)",
                                        v.parentAName.c_str(), lblA,
                                        v.parentBName.c_str(), lblB);
                        } else {
                            ImGui::TextDisabled("Parents: Original Settler (Gen 1)");
                        }

                        // Builder Marriage & 6-Day Childbirth status
                        if (v.isMarriedToBuilder) {
                            ImGui::Spacing();
                            ImGui::TextColored(ImVec4(1.00f, 0.74f, 0.90f, 1.0f),
                                               "Married to %s (since Day %d)",
                                               snap.builderName.c_str(), (std::max)(1, v.marriedToBuilderDay));
                            if (v.stage == LifeStage::Elder) {
                                ImGui::TextDisabled("Enjoying peaceful golden years together (Elders do not have children).");
                            } else if (builderKidsTotal >= m_maxBuilderChildren) {
                                ImGui::TextDisabled("You have reached the Builder limit of %d children!", m_maxBuilderChildren);
                            } else if (npcKidsTotal >= npcKidsMax) {
                                ImGui::TextDisabled("%s has reached their family goal of %d children!", v.name.c_str(), npcKidsMax);
                            } else {
                                int daysLeft = GetDaysUntilMarriedChild(v);
                                int elapsed = (std::max)(0, m_marriageChildDays - daysLeft);
                                float frac = (std::min)(1.0f, static_cast<float>(elapsed) / static_cast<float>((std::max)(1, m_marriageChildDays)));
                                char bProg[96];
                                if (daysLeft <= 0) {
                                    snprintf(bProg, sizeof(bProg), "Ready to welcome a child at next dawn!");
                                } else {
                                    snprintf(bProg, sizeof(bProg), "Next child in %d %s (%d / %d days married)",
                                             daysLeft, daysLeft == 1 ? "day" : "days", elapsed, m_marriageChildDays);
                                }
                                ImGui::ProgressBar(frac, ImVec2(-1.0f, 20.0f), bProg);
                            }
                            if (s_divorceConfirmSlot == v.slot) {
                                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.76f, 0.22f, 0.26f, 1.0f));
                                if (ImGui::SmallButton("Confirm End Marriage##DivConf")) {
                                    DivorceBuilderSpouse(mem, v);
                                    s_divorceConfirmSlot = 0;
                                }
                                ImGui::PopStyleColor();
                                ImGui::SameLine();
                                if (ImGui::SmallButton("Cancel##DivCanc")) s_divorceConfirmSlot = 0;
                            } else if (ImGui::SmallButton("End Marriage (Divorce)##DivBtn")) {
                                s_divorceConfirmSlot = v.slot;
                            }
                        } else if (romEligible) {
                            ImGui::Spacing();
                            if (m_builderSpouseSlot >= 0) {
                                auto spIt = m_villagers.find(static_cast<uint32_t>(m_builderSpouseSlot));
                                std::string spName = (spIt != m_villagers.end()) ? spIt->second.name : "your spouse";
                                ImGui::TextDisabled("Romance: You are married to %s.", spName.c_str());
                            } else if (v.playerAffinity >= m_marriageHeartThreshold) {
                                ImGui::PushStyleColor(ImGuiCol_Button,        ImVec4(0.74f, 0.28f, 0.52f, 0.98f));
                                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.88f, 0.36f, 0.62f, 1.00f));
                                char propBtn[96];
                                snprintf(propBtn, sizeof(propBtn), "Propose Marriage to %s!", v.name.c_str());
                                if (ImGui::Button(propBtn)) {
                                    MarryNpcToBuilder(mem, v, false);
                                }
                                ImGui::PopStyleColor(2);
                            } else {
                                ImGui::TextDisabled("Romance: %.1f / %.0f Hearts to Propose (talk [T], answer choices, & gift [U]!)",
                                                    (std::max)(0.0f, static_cast<float>(v.playerAffinity) / 10.0f),
                                                    static_cast<float>(m_marriageHeartThreshold) / 10.0f);
                            }
                        }

                        if (!v.isMarriedToBuilder) {
                            if (v.partnerSlot >= 0) {
                                auto pit = m_villagers.find(static_cast<uint32_t>(v.partnerSlot));
                                if (pit != m_villagers.end()) {
                                    ImGui::TextColored(ImVec4(1.0f, 0.65f, 0.78f, 1.0f), "Partner: %s", pit->second.name.c_str());
                                    ImGui::SameLine();
                                    if (s_breakUpConfirmSlot == v.slot) {
                                        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.76f, 0.22f, 0.26f, 1.0f));
                                        if (ImGui::SmallButton("Confirm Break Up##ProfBreakConf")) {
                                            BreakUpNpcCouple(v.slot);
                                            s_breakUpConfirmSlot = 0;
                                        }
                                        ImGui::PopStyleColor();
                                        ImGui::SameLine();
                                        if (ImGui::SmallButton("Cancel##ProfBreakCanc")) s_breakUpConfirmSlot = 0;
                                    } else if (ImGui::SmallButton("Break Up##ProfBreakBtn")) {
                                        s_breakUpConfirmSlot = v.slot;
                                    }
                                    if (v.partnerSlot >= 0 && v.stage == LifeStage::Adult && pit->second.stage == LifeStage::Adult) {
                                        int kidsA = CountNpcTotalChildren(v);
                                        int kidsB = CountNpcTotalChildren(pit->second);
                                        int maxB  = GetNpcEffectiveMaxChildren(pit->second);
                                        if (kidsA >= npcKidsMax || kidsB >= maxB) {
                                            ImGui::TextDisabled("Family goal reached (%s: %d/%d, %s: %d/%d children).",
                                                                v.name.c_str(), kidsA, npcKidsMax,
                                                                pit->second.name.c_str(), kidsB, maxB);
                                        } else {
                                            int pairWait = (std::max)(GetNpcChildCooldownDaysLeft(v), GetNpcChildCooldownDaysLeft(pit->second));
                                            if (pairWait > 0) {
                                                ImGui::TextDisabled("Couple child cooldown: %d %s remaining (ready Day %d)",
                                                                    pairWait, pairWait == 1 ? "day" : "days", m_currentDay + pairWait);
                                            } else if (ImGui::Button("Have Baby Now")) {
                                                SpawnChildForCouple(mem, v, pit->second, "", true);
                                            }
                                        }
                                    }
                                }
                            } else {
                                ImGui::TextDisabled("NPC Partner: Single");
                            }
                        }

                        if (!v.childrenNames.empty()) {
                            std::string kids;
                            for (size_t i = 0; i < v.childrenNames.size(); ++i) {
                                if (i > 0) kids += ", ";
                                kids += v.childrenNames[i];
                            }
                            ImGui::TextWrapped("Children (%zu / %d): %s", v.childrenNames.size(), npcKidsMax, kids.c_str());
                        }

                        ImGui::Spacing();
                        if (ImGui::Button("Talk / Hear Dialogue Line")) {
                            TriggerVillagerDialogue(v, mem, DialogueEvent::Ambient, 7.0f);
                        }

                        ImGui::Separator();
                        ImGui::SetNextItemWidth(230.0f);
                        ImGui::InputText("##RenameInput", m_renameBuf, sizeof(m_renameBuf));
                        ImGui::SameLine();
                        if (ImGui::Button("Rename")) {
                            if (m_renameBuf[0] != '\0') {
                                v.name = m_renameBuf;
                                DQB2Mem::NpcSnapshot npc;
                                if (mem.ReadNpc(v.slot, npc)) {
                                    npc.name = v.name;
                                    npc.useCustomName = true;
                                    mem.WriteNpcFields(npc, false);
                                }
                                SaveStateFile();
                            }
                        }

                        ImGui::Spacing();
                        if (v.stage == LifeStage::Deceased) {
                            ImGui::TextColored(ImVec4(0.86f, 0.78f, 1.0f, 1.0f), "Passed away: use DQB2's native Carry & Coffin to lay them to rest.");
                            if (ImGui::Button("Finalize Memorial & Retire Slot")) {
                                FinalizeBuriedMemorial(mem, v.slot, v.corpseX, v.corpseY, v.corpseZ, "Coffin", true);
                            }
                        } else if (m_protectStoryNpcs && v.isStory) {
                            ImGui::TextDisabled("(Story NPC aging protected in Settings)");
                        } else {
                            ImGui::TextDisabled("Aging happens naturally over time as days pass.");
                        }

                        ImGui::Spacing();
                        ImGui::Separator();
                        ImGui::TextColored(ImVec4(1.00f, 0.78f, 0.46f, 1.0f), "Refresh / Manage Villager");
                        if (s_resetRelConfirmSlot == v.slot) {
                            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.78f, 0.42f, 0.14f, 1.0f));
                            if (ImGui::SmallButton("Confirm Reset Relationships##ProfResetRelC")) {
                                ResetSingleNpcRelationships(v.slot);
                                s_resetRelConfirmSlot = 0;
                            }
                            ImGui::PopStyleColor();
                            ImGui::SameLine();
                            if (ImGui::SmallButton("Cancel##ProfResetRelX")) s_resetRelConfirmSlot = 0;
                        } else if (ImGui::SmallButton("Reset Relationships & Hearts##ProfResetRel")) {
                            s_resetRelConfirmSlot = v.slot;
                            s_deleteNpcConfirmSlot = 0;
                        }

                        if (!v.isStory && v.slot >= DQB2Mem::kGenericSlotStart) {
                            ImGui::SameLine();
                            if (s_deleteNpcConfirmSlot == v.slot) {
                                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.80f, 0.18f, 0.22f, 1.0f));
                                if (ImGui::SmallButton("Confirm Delete NPC##ProfDelNpcC")) {
                                    uint32_t delSlot = v.slot;
                                    s_deleteNpcConfirmSlot = 0;
                                    DeleteModNpc(mem, delSlot);
                                    deletedThisFrame = true;
                                }
                                ImGui::PopStyleColor();
                                ImGui::SameLine();
                                if (ImGui::SmallButton("Cancel##ProfDelNpcX")) s_deleteNpcConfirmSlot = 0;
                            } else {
                                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.18f, 0.22f, 0.95f));
                                if (ImGui::SmallButton("Delete NPC from Town##ProfDelNpc")) {
                                    s_deleteNpcConfirmSlot = v.slot;
                                    s_resetRelConfirmSlot = 0;
                                }
                                ImGui::PopStyleColor();
                            }
                        } else {
                            ImGui::TextDisabled("(Story NPCs are protected from deletion to keep DQB2's story safe - use Reset Relationships above.)");
                        }
                        ImGui::EndTabItem();
                    }

                    // ================================================================
                    // PROFILE SUB-TAB 2: HEARTS & GIFTS
                    // ================================================================
                    if (!deletedThisFrame && ImGui::BeginTabItem("Hearts & Gifts")) {
                        ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "Bond with %s", snap.builderName.c_str());
                        ImVec2 hmOrigin = ImGui::GetCursorScreenPos();
                        DrawRelationshipHeartMeter(ImGui::GetWindowDrawList(), hmOrigin, v.playerAffinity, v.isMarriedToBuilder, romEligible);
                        ImGui::Dummy(ImVec2(204.0f, 22.0f));
                        ImGui::SameLine();
                        if (v.playerAffinity >= 0) {
                            ImGui::TextColored(ImVec4(1.00f, 0.72f, 0.86f, 1.0f), "%.1f / 10 Hearts  (%s)",
                                               static_cast<float>(v.playerAffinity) / 10.0f, playerRelTier);
                        } else {
                            ImGui::TextColored(ImVec4(1.00f, 0.56f, 0.46f, 1.0f), "%d Affinity  (%s)",
                                               v.playerAffinity, playerRelTier);
                        }

                        if (v.isMarriedToBuilder) {
                            ImGui::TextColored(ImVec4(1.00f, 0.84f, 0.44f, 1.0f),
                                               "Happily Married since Day %d!%s",
                                               (std::max)(1, v.marriedToBuilderDay),
                                               v.stage == LifeStage::Adult ? " (Welcomes a child every 6 days under caps)" : "");
                        } else if (romEligible) {
                            if (m_builderSpouseSlot >= 0) {
                                ImGui::TextDisabled("Romance: You already have a spouse.");
                            } else if (v.playerAffinity >= m_marriageHeartThreshold) {
                                ImGui::PushStyleColor(ImGuiCol_Button,        ImVec4(0.74f, 0.28f, 0.52f, 0.98f));
                                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.88f, 0.36f, 0.62f, 1.00f));
                                if (ImGui::Button("Propose Marriage Now!##HeartsPropBtn")) {
                                    MarryNpcToBuilder(mem, v, false);
                                }
                                ImGui::PopStyleColor(2);
                                ImGui::SameLine();
                                ImGui::TextDisabled("Or chat [T] -- they may propose to you!");
                            } else {
                                ImGui::TextDisabled("Reach %.0f Hearts to propose (or receive a surprise proposal in [T] chat!).",
                                                    static_cast<float>(m_marriageHeartThreshold) / 10.0f);
                            }
                        } else if (v.stage == LifeStage::Child) {
                            ImGui::TextDisabled("Children share friendship/family hearts only.");
                        } else {
                            ImGui::TextDisabled("Friendship Hearts (opposite-sex Adults/Elders/Monsters can romance & marry).");
                        }

                        ImGui::Spacing();
                        if (v.isAlive && v.stage != LifeStage::Deceased && v.stage != LifeStage::Passed) {
                            if (ImGui::Button("Open Gift Bag [U]##TabGiftBtn")) {
                                OpenGiftModal(v.slot, mem);
                            }
                            ImGui::SameLine();
                            int gToday = (v.lastPlayerGiftDay == m_currentDay) ? v.playerGiftsToday : 0;
                            ImGui::TextDisabled("Gifts given today: %d", gToday);
                        }

                        ImGui::Separator();
                        auto isDisc = [&](uint16_t id) {
                            return std::find(v.discoveredGifts.begin(), v.discoveredGifts.end(), id) != v.discoveredGifts.end();
                        };
                        int knownPrefCount = 0;
                        for (uint16_t id : v.lovedGifts)    if (isDisc(id)) knownPrefCount++;
                        for (uint16_t id : v.likedGifts)    if (isDisc(id)) knownPrefCount++;
                        for (uint16_t id : v.dislikedGifts) if (isDisc(id)) knownPrefCount++;

                        ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f),
                                           "Gift Preferences  (%d / 9 Discovered)", knownPrefCount);
                        ImGui::TextDisabled("Tastes are shaped by personality, calling, rank & quirks. Gift [U] or chat [T] to uncover '???'!");

                        ImGui::Spacing();
                        ImGui::TextColored(ImVec4(1.00f, 0.64f, 0.82f, 1.0f), "Loved Gifts (+1.5 Hearts):");
                        for (uint16_t id : v.lovedGifts) {
                            if (isDisc(id)) ImGui::BulletText("%s", LifeSimRelations::GetGiftItemName(id));
                            else            ImGui::TextDisabled("  - ??? (Undiscovered)");
                        }

                        ImGui::Spacing();
                        ImGui::TextColored(ImVec4(0.54f, 0.94f, 0.68f, 1.0f), "Liked Gifts (+0.8 Hearts):");
                        for (uint16_t id : v.likedGifts) {
                            if (isDisc(id)) ImGui::BulletText("%s", LifeSimRelations::GetGiftItemName(id));
                            else            ImGui::TextDisabled("  - ??? (Undiscovered)");
                        }

                        ImGui::Spacing();
                        ImGui::TextColored(ImVec4(1.00f, 0.56f, 0.48f, 1.0f), "Disliked Gifts (-0.9 Hearts):");
                        for (uint16_t id : v.dislikedGifts) {
                            if (isDisc(id)) ImGui::BulletText("%s", LifeSimRelations::GetGiftItemName(id));
                            else            ImGui::TextDisabled("  - ??? (Undiscovered)");
                        }

                        // Neutral gifts already tested
                        std::string neutralKnown;
                        for (uint16_t id : v.discoveredGifts) {
                            if (LifeSimRelations::EvaluateGiftReaction(id, v.lovedGifts, v.likedGifts, v.dislikedGifts) ==
                                LifeSimRelations::GiftReaction::Neutral) {
                                if (!neutralKnown.empty()) neutralKnown += ", ";
                                neutralKnown += LifeSimRelations::GetGiftItemName(id);
                            }
                        }
                        if (!neutralKnown.empty()) {
                            ImGui::Spacing();
                            ImGui::TextDisabled("Tested Neutral Gifts: %s", neutralKnown.c_str());
                        }
                        ImGui::EndTabItem();
                    }

                    // ================================================================
                    // PROFILE SUB-TAB 3: NPC RELATIONS & PERSONAL MEMORIES
                    // ================================================================
                    if (!deletedThisFrame && ImGui::BeginTabItem("Relations & Memories")) {
                        ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f),
                                           "Relationships with Other Villagers (%zu)", v.npcRelations.size());
                        ImGui::TextDisabled("Nearby villagers organically form friendships, loves, or rivalries over time.");

                        ImGui::BeginChild("NpcRelationsBox", ImVec2(0, 210.0f), true);
                        if (v.npcRelations.empty()) {
                            ImGui::TextDisabled("No recorded villager bonds yet -- watch as they mingle around the village!");
                        } else {
                            std::vector<NpcRelationRecord> sortedRels = v.npcRelations;
                            std::sort(sortedRels.begin(), sortedRels.end(), [](const NpcRelationRecord& a, const NpcRelationRecord& b) {
                                return std::abs(a.score) > std::abs(b.score);
                            });
                            for (const auto& r : sortedRels) {
                                bool arePartners = (v.partnerSlot >= 0 && static_cast<uint32_t>(v.partnerSlot) == r.otherSlot);
                                const char* rTier = LifeSimRelations::GetNpcRelationTier(r.score, arePartners);
                                ImVec4 rCol = ImVec4(0.82f, 0.86f, 0.94f, 1.0f);
                                if (arePartners || r.score >= 75) rCol = ImVec4(1.00f, 0.64f, 0.84f, 1.0f);
                                else if (r.score >= 20)           rCol = ImVec4(0.56f, 0.94f, 0.70f, 1.0f);
                                else if (r.score <= -32)          rCol = ImVec4(1.00f, 0.52f, 0.46f, 1.0f);
                                else if (r.score <= -12)          rCol = ImVec4(1.00f, 0.78f, 0.46f, 1.0f);

                                ImGui::TextColored(rCol, "%s  [%s | %+d]", r.otherName.c_str(), rTier, r.score);
                                if (m_villagers.find(r.otherSlot) != m_villagers.end()) {
                                    ImGui::SameLine();
                                    char jumpId[48];
                                    snprintf(jumpId, sizeof(jumpId), "Inspect##rel%u", r.otherSlot);
                                    if (ImGui::SmallButton(jumpId)) {
                                        m_selectedSlot = static_cast<int>(r.otherSlot);
                                        snprintf(m_renameBuf, sizeof(m_renameBuf), "%s", m_villagers[r.otherSlot].name.c_str());
                                    }
                                }
                                if (!r.reason.empty()) {
                                    ImGui::Indent(14.0f);
                                    ImGui::TextWrapped("Why: %s", r.reason.c_str());
                                    ImGui::Unindent(14.0f);
                                }
                                ImGui::Spacing();
                            }
                        }
                        ImGui::EndChild();

                        ImGui::Spacing();
                        ImGui::TextColored(ImVec4(0.76f, 0.92f, 1.00f, 1.0f),
                                           "Personal Memories & Storylines (%zu)", v.memories.size());
                        ImGui::BeginChild("NpcMemoriesBox", ImVec2(0, 0), true);
                        if (v.memories.empty()) {
                            ImGui::TextDisabled("No personal memories logged yet -- chat [T], give gifts [U], or let village life unfold!");
                        } else {
                            for (auto mit = v.memories.rbegin(); mit != v.memories.rend(); ++mit) {
                                ImVec4 mCol = ImVec4(0.92f, 0.94f, 0.98f, 1.0f);
                                if (mit->sentiment > 0)      mCol = ImVec4(0.66f, 0.96f, 0.76f, 1.0f);
                                else if (mit->sentiment < 0) mCol = ImVec4(1.00f, 0.64f, 0.56f, 1.0f);
                                ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "[Day %d]", mit->day);
                                ImGui::SameLine();
                                ImGui::TextColored(mCol, "%s", mit->text.c_str());
                            }
                        }
                        ImGui::EndChild();
                        ImGui::EndTabItem();
                    }

                    ImGui::EndTabBar();
                }
            } else {
                ImGui::TextDisabled("Select a villager on the left to inspect their profile, hearts, hidden gift tastes, relationships, and memories.");
            }
            ImGui::EndChild();
            ImGui::Columns(1);
            ImGui::EndTabItem();
        }

        // --- SUBTAB 1b: MY PROFILE (PLAYER AGING, PROFESSIONS, CLASS & DYNASTY!) ---
        ImGuiTabItemFlags myProfFlags = m_switchToMyProfileTab ? ImGuiTabItemFlags_SetSelected : 0;
        m_switchToMyProfileTab = false;
        if (ImGui::BeginTabItem("My Profile", nullptr, myProfFlags)) {
            RenderMyProfileTab(mem);
            ImGui::EndTabItem();
        }

        // --- SUBTAB 2: GRAPHIC FAMILY TREE ---
        ImGuiTabItemFlags treeTabFlags = m_switchToFamilyTreeTab ? ImGuiTabItemFlags_SetSelected : 0;
        m_switchToFamilyTreeTab = false;
        if (ImGui::BeginTabItem("Family Tree", nullptr, treeTabFlags)) {
            RenderFamilyTreeTab(mem);
            ImGui::EndTabItem();
        }

        // --- SUBTAB 3: COUPLES & FAMILIES ---
        if (ImGui::BeginTabItem("Couples & Families")) {
            ImGui::BeginChild("CouplesScroll", ImVec2(0, 0), false);
            // Builder Family & Marriage Profile banner
            const uint8_t effSex = GetEffectiveBuilderSex(mem);
            const int bKidsTotal = CountTotalBuilderChildren();
            ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.85f, 1.0f), "Your Builder Family (%s - %s)  |  Children: %d / %d",
                               snap.builderName.c_str(), effSex == 1 ? "Male" : "Female",
                               bKidsTotal, m_maxBuilderChildren);
            ImGui::SameLine();
            ImGui::TextDisabled("| Hair #%u  Eyes #%u  Skin #%u",
                                snap.builderHairColor, snap.builderEyeColor, snap.builderSkinColor);
            if (m_builderSpouseSlot >= 0) {
                auto spIt = m_villagers.find(static_cast<uint32_t>(m_builderSpouseSlot));
                if (spIt != m_villagers.end() && spIt->second.isAlive) {
                    auto& sp = spIt->second;
                    const int spMaxKids = GetNpcEffectiveMaxChildren(sp);
                    int dLeft = GetDaysUntilMarriedChild(sp);
                    ImGui::TextColored(ImVec4(1.00f, 0.84f, 0.44f, 1.0f),
                                       "Spouse: %s (Married Day %d  |  %s's Children: %d/%d  |  %s)",
                                       sp.name.c_str(), (std::max)(1, sp.marriedToBuilderDay),
                                       sp.name.c_str(), CountNpcTotalChildren(sp), spMaxKids,
                                       sp.stage != LifeStage::Adult ? "Golden Years"
                                       : (bKidsTotal >= m_maxBuilderChildren || CountNpcTotalChildren(sp) >= spMaxKids
                                          ? "Family Complete!"
                                          : (dLeft <= 0 ? "Child ready at dawn!" : ("Next child in " + std::to_string(dLeft) + "d").c_str())));
                    static bool s_coupDivorceConfirm = false;
                    ImGui::SameLine();
                    if (s_coupDivorceConfirm) {
                        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.76f, 0.22f, 0.26f, 1.0f));
                        if (ImGui::SmallButton("Confirm Divorce##CoupDivC")) {
                            DivorceBuilderSpouse(mem, sp);
                            s_coupDivorceConfirm = false;
                        }
                        ImGui::PopStyleColor();
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Cancel##CoupDivX")) s_coupDivorceConfirm = false;
                    } else if (ImGui::SmallButton("Divorce##CoupDivB")) {
                        s_coupDivorceConfirm = true;
                    }
                }
            } else {
                ImGui::TextDisabled("Spouse: Single (build 8+ Hearts via [T] chats/choices & [U] gifts, then propose with [G] or wait for them to propose!)");
            }
            ImGui::TextWrapped("Talk [T] for choices & hearts, give gifts [U] to uncover hidden tastes, and propose [G] at 8+ Hearts! Once married, an Adult spouse welcomes a child after %d days (Builder max: %d, each NPC dreams of 3-%d children).",
                               m_marriageChildDays, m_maxBuilderChildren, (std::max)(3, m_maxChildrenPerCouple));
            static const char* kSexModes[] = { "Auto (From Save)", "Force Male", "Force Female" };
            ImGui::SetNextItemWidth(175.0f);
            ImGui::Combo("Builder Body Type", &m_builderSexOverride, kSexModes, 3);
            ImGui::SameLine();
            ImGui::Checkbox("Proposal / Romance Prompt ([G])", &m_enableBuilderFamily);
            ImGui::Separator();

            ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.82f, 1.0f), "Organic Proximity Bonding (deepens memories & affection toward 3-5 day romance)");
            ImGui::Checkbox("Enable Proximity Bonding", &m_enableProximityBirth);
            if (m_enableProximityBirth) {
                ImGui::SetNextItemWidth(220.0f);
                ImGui::SliderFloat("Bonding Beat Interval", &m_proximityTargetSeconds, 10.0f, 120.0f, "%.0f sec");
                ImGui::SameLine();
                ImGui::SetNextItemWidth(180.0f);
                ImGui::SliderFloat("Max Distance", &m_proximityRadiusBlocks, 3.0f, 25.0f, "%.1f blocks");
                ImGui::Checkbox("Allow Story NPCs (Bonanzo, Rosie, etc.) to pair & have children", &m_allowStoryNpcCouples);

                ImGui::Spacing();
                ImGui::Text("Nearby Male + Female Pairs on %s:", DQB2Mem::MemoryBridge::GetIslandName(snap.currentIsland));
                ImGui::BeginChild("ProxPairsBox", ImVec2(0, 110.0f), true);
                if (m_activeProximityPairs.empty()) {
                    ImGui::TextDisabled("No adult male + female villagers are currently within %.1f blocks of each other.", m_proximityRadiusBlocks);
                } else {
                    for (const auto& p : m_activeProximityPairs) {
                        if (p.cooldownRemaining > 0.0f) {
                            ImGui::TextDisabled("%s & %s (%.1f blocks) - cooldown %.0fs",
                                                p.maleName.c_str(), p.femaleName.c_str(), p.distanceBlocks, p.cooldownRemaining);
                        } else {
                            float tgt = (std::max)(1.0f, p.targetSeconds);
                            float frac = (std::min)(1.0f, p.secondsTogether / tgt);
                            ImGui::Text("%s + %s (%.1f blocks)", p.maleName.c_str(), p.femaleName.c_str(), p.distanceBlocks);
                            ImGui::SameLine();
                            char ov[48];
                            snprintf(ov, sizeof(ov), "%.1fs / %.0fs", p.secondsTogether, tgt);
                            ImGui::ProgressBar(frac, ImVec2(210.0f, 22.0f), ov);
                        }
                    }
                }
                ImGui::EndChild();
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "Active Couples & Matchmaker");

            std::map<uint32_t, bool> shown;
            int coupleCount = 0;
            for (auto& kv : m_villagers) {
                auto& a = kv.second;
                if (a.partnerSlot < 0) continue;
                auto pit = m_villagers.find(static_cast<uint32_t>(a.partnerSlot));
                if (pit == m_villagers.end()) continue;
                uint32_t key = MakePairKey(a.slot, pit->second.slot);
                if (shown[key]) continue;
                shown[key] = true;
                coupleCount++;

                const int kidsA = CountNpcTotalChildren(a);
                const int kidsB = CountNpcTotalChildren(pit->second);
                const int maxA  = GetNpcEffectiveMaxChildren(a);
                const int maxB  = GetNpcEffectiveMaxChildren(pit->second);
                ImGui::BulletText("%s & %s  (%s) - %d/%d & %d/%d children",
                                  a.name.c_str(), pit->second.name.c_str(),
                                  DQB2Mem::MemoryBridge::GetIslandName(a.island),
                                  kidsA, maxA, kidsB, maxB);
                if (a.stage == LifeStage::Adult && pit->second.stage == LifeStage::Adult) {
                    if (kidsA >= maxA || kidsB >= maxB) {
                        ImGui::SameLine();
                        ImGui::TextDisabled("(family goal reached)");
                    } else {
                        int pairWait = (std::max)(GetNpcChildCooldownDaysLeft(a), GetNpcChildCooldownDaysLeft(pit->second));
                        ImGui::SameLine();
                        if (pairWait > 0) {
                            ImGui::TextDisabled("(ready in %dd)", pairWait);
                        } else {
                            char btnId[64];
                            snprintf(btnId, sizeof(btnId), "Spawn Child Now##b%u", key);
                            if (ImGui::SmallButton(btnId)) {
                                SpawnChildForCouple(mem, a, pit->second, "", true);
                            }
                        }
                    }
                } else {
                    ImGui::SameLine();
                    ImGui::TextDisabled("(Elder - no longer having children)");
                }
                ImGui::SameLine();
                static uint32_t s_coupleTabBreakKey = 0;
                if (s_coupleTabBreakKey == key) {
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.76f, 0.22f, 0.26f, 1.0f));
                    char confId[48];
                    snprintf(confId, sizeof(confId), "Confirm##brkC%u", key);
                    if (ImGui::SmallButton(confId)) {
                        BreakUpNpcCouple(a.slot);
                        s_coupleTabBreakKey = 0;
                    }
                    ImGui::PopStyleColor();
                    ImGui::SameLine();
                    char cancId[48];
                    snprintf(cancId, sizeof(cancId), "Cancel##brkX%u", key);
                    if (ImGui::SmallButton(cancId)) s_coupleTabBreakKey = 0;
                } else {
                    char brkId[48];
                    snprintf(brkId, sizeof(brkId), "Break Up##brk%u", key);
                    if (ImGui::SmallButton(brkId)) s_coupleTabBreakKey = key;
                }
            }
            if (coupleCount == 0) {
                ImGui::TextDisabled("No couples yet! Villagers naturally fall in love over 3-5 in-game days as their friendships & memories grow, or use Matchmaker below.");
            }

            std::vector<uint32_t> eligible;
            for (const auto& kv : m_villagers) {
                const auto& v = kv.second;
                if (v.stage == LifeStage::Adult && v.partnerSlot < 0 && !v.isMarriedToBuilder && (m_allowStoryNpcCouples || !v.isStory)) {
                    eligible.push_back(v.slot);
                }
            }

            if (eligible.size() >= 2) {
                auto nameFor = [&](int slot) -> const char* {
                    auto it = (slot >= 0) ? m_villagers.find(static_cast<uint32_t>(slot)) : m_villagers.end();
                    return (it != m_villagers.end()) ? it->second.name.c_str() : "Choose villager...";
                };
                ImGui::SetNextItemWidth(190.0f);
                if (ImGui::BeginCombo("Villager A", nameFor(m_matchmakerA))) {
                    for (uint32_t sl : eligible) {
                        if (ImGui::Selectable(m_villagers[sl].name.c_str(), m_matchmakerA == static_cast<int>(sl))) {
                            m_matchmakerA = static_cast<int>(sl);
                            if (m_matchmakerB >= 0 && m_villagers.count(static_cast<uint32_t>(m_matchmakerB)) &&
                                m_villagers[static_cast<uint32_t>(m_matchmakerB)].sex == m_villagers[sl].sex) {
                                m_matchmakerB = -1;
                            }
                        }
                    }
                    ImGui::EndCombo();
                }
                ImGui::SameLine();
                ImGui::SetNextItemWidth(190.0f);
                if (ImGui::BeginCombo("Villager B", nameFor(m_matchmakerB))) {
                    for (uint32_t sl : eligible) {
                        if (static_cast<int>(sl) == m_matchmakerA) continue;
                        if (m_matchmakerA >= 0 && m_villagers.count(static_cast<uint32_t>(m_matchmakerA))) {
                            const auto& va = m_villagers[static_cast<uint32_t>(m_matchmakerA)];
                            if (m_villagers[sl].sex == va.sex || AreDirectlyRelated(va, m_villagers[sl])) continue;
                        }
                        if (ImGui::Selectable(m_villagers[sl].name.c_str(), m_matchmakerB == static_cast<int>(sl))) {
                            m_matchmakerB = static_cast<int>(sl);
                        }
                    }
                    ImGui::EndCombo();
                }
                if (m_matchmakerA >= 0 && m_matchmakerB >= 0 && m_matchmakerA != m_matchmakerB) {
                    if (ImGui::Button("Pair as Partners!")) {
                        auto& a = m_villagers[static_cast<uint32_t>(m_matchmakerA)];
                        auto& b = m_villagers[static_cast<uint32_t>(m_matchmakerB)];
                        a.partnerSlot  = static_cast<int>(b.slot);
                        b.partnerSlot  = static_cast<int>(a.slot);
                        a.partneredDay = m_currentDay;
                        b.partneredDay = m_currentDay;
                        RecordChronicle(a.name + " and " + b.name + " became partners!", true, "New Couple!");
                        m_matchmakerA = -1;
                        m_matchmakerB = -1;
                        SaveStateFile();
                    }
                }
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        // --- SUBTAB 3: MEMORIALS, GRAVEYARD & CHRONICLE ---
        if (ImGui::BeginTabItem("Memorials & Graveyard")) {
            ImGui::BeginChild("MemorialsScroll", ImVec2(0, 0), false);
            auto placedSites = mem.FindPlacedBurialSites();
            int bagCoffins = mem.CountItemOwned(DQB2Mem::BurialId::ItemCoffin);
            int bagGraves  = mem.CountItemOwned(DQB2Mem::BurialId::ItemGravestone);
            int bagWood    = mem.CountItemOwned(DQB2Mem::BurialId::ItemWoodenMemorial);
            int bagMetal   = mem.CountItemOwned(DQB2Mem::BurialId::ItemMetalMemorial);

            ImGui::TextColored(ImVec4(0.88f, 0.84f, 1.0f, 1.0f), "Graveyard & Burial Supplies");
            ImGui::SameLine();
            ImGui::TextDisabled("| Placed on Island: %zu  |  In Bag: %d Coffin, %d Gravestone",
                                placedSites.size(), bagCoffins, bagGraves);
            if (m_enableFastRealTimeAging) {
                ImGui::TextWrapped("Elders pass away after %.0fs (Fast Test Mode). Carry them with [E] into any empty Coffin, OR carry/stand near a placed Gravestone, Memorial, or Coffin and press [B] to lay them to rest! Coffins auto-refill as needed.",
                                   m_elderRealSeconds);
            } else {
                ImGui::TextWrapped("Elders pass away naturally after a random %d-%d in-game days. Carry them with [E] into any empty Coffin, OR carry/stand near a placed Gravestone, Memorial, or Coffin and press [B] to lay them to rest! Coffins auto-refill as needed.",
                                   (std::min)(m_elderMinDays, m_elderMaxDays),
                                   (std::max)(m_elderMinDays, m_elderMaxDays));
            }

            if (ImGui::SmallButton("+3 Coffin")) {
                if (mem.GiveItemReward(DQB2Mem::BurialId::ItemCoffin, 3)) {
                    ModManager::Instance().PushToast("Burial Supplies", "Added 3x Coffin to your Inventory/Bag!", 3.5f);
                }
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("+3 Gravestone")) {
                if (mem.GiveItemReward(DQB2Mem::BurialId::ItemGravestone, 3)) {
                    ModManager::Instance().PushToast("Burial Supplies", "Added 3x Gravestone to your Inventory/Bag!", 3.5f);
                }
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("+2 Wooden Memorial")) {
                if (mem.GiveItemReward(DQB2Mem::BurialId::ItemWoodenMemorial, 2)) {
                    ModManager::Instance().PushToast("Burial Supplies", "Added 2x Wooden Memorial to your Inventory/Bag!", 3.5f);
                }
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("+2 Metal Memorial")) {
                if (mem.GiveItemReward(DQB2Mem::BurialId::ItemMetalMemorial, 2)) {
                    ModManager::Instance().PushToast("Burial Supplies", "Added 2x Metal Memorial to your Inventory/Bag!", 3.5f);
                }
            }
            (void)bagWood; (void)bagMetal;

            // Unburied Deceased Elders section
            std::vector<uint32_t> deceasedSlots;
            for (const auto& kv : m_villagers) {
                if (kv.second.stage == LifeStage::Deceased) deceasedSlots.push_back(kv.first);
            }
            if (!deceasedSlots.empty()) {
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(1.00f, 0.80f, 0.56f, 1.0f), "Awaiting Burial (%zu):", deceasedSlots.size());
                for (uint32_t ds : deceasedSlots) {
                    auto dit = m_villagers.find(ds);
                    if (dit == m_villagers.end()) continue;
                    auto& dv = dit->second;
                    ImGui::BulletText("%s (Gen %d, %s) at (%.0f, %.0f, %.0f)",
                                      dv.name.c_str(), dv.generation,
                                      DQB2Mem::MemoryBridge::GetJobName(dv.job),
                                      dv.corpseX, dv.corpseY, dv.corpseZ);
                    ImGui::SameLine();
                    char buryId[48];
                    snprintf(buryId, sizeof(buryId), "Finalize Memorial##cb%u", ds);
                    if (ImGui::SmallButton(buryId)) {
                        FinalizeBuriedMemorial(mem, ds, dv.corpseX, dv.corpseY, dv.corpseZ, "Coffin", true);
                        break; // map modified
                    }
                }
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::TextColored(ImVec4(0.75f, 0.84f, 0.98f, 1.0f), "Buried Graves & Village Memorials (%zu)", m_buriedGraves.size());
            ImGui::BeginChild("BuriedGravesList", ImVec2(0, 110.0f), true);
            if (m_buriedGraves.empty()) {
                ImGui::TextDisabled("No buried graves yet. Press [T] near any buried Coffin or Gravestone to read their epitaph & pay respects (+5 Hearts/day)!");
            } else {
                for (auto it = m_buriedGraves.rbegin(); it != m_buriedGraves.rend(); ++it) {
                    ImGui::BulletText("%s (Gen %d, %s) - resting in %s on %s at (%.0f, %.0f, %.0f)",
                                      it->name.c_str(), it->generation,
                                      DQB2Mem::MemoryBridge::GetJobName(it->job),
                                      it->siteLabel.c_str(),
                                      DQB2Mem::MemoryBridge::GetIslandName(it->island),
                                      it->x, it->y, it->z);
                }
            }
            ImGui::EndChild();

            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "Village Chronicle (All Births, Aging & Life Events)");
            ImGui::BeginChild("ChronicleLog", ImVec2(0, 130.0f), true);
            if (m_chronicle.empty()) {
                ImGui::TextDisabled("No village events yet. Stand a male & female villager together for 30s!");
            } else {
                for (auto it = m_chronicle.rbegin(); it != m_chronicle.rend(); ++it) {
                    ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "[Day %d]", it->day);
                    ImGui::SameLine();
                    ImGui::TextWrapped("%s", it->text.c_str());
                }
            }
            ImGui::EndChild();
            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        // --- SUBTAB 4: SETTINGS ---
        if (ImGui::BeginTabItem("Life Sim Settings")) {
            ImGui::BeginChild("LifeSimSettingsScroll", ImVec2(0, 0), false);
            ImGui::TextColored(ImVec4(0.46f, 0.94f, 0.62f, 1.0f), "In-Game Day Aging (1 DQB2 Day = ~20m08s or Sleep in Bed)");
            ImGui::SliderInt("Days as Child (Child -> Adult, villagers only)", &m_childDays, 1, 60);
            ImGui::SliderInt("Days as Adult (Adult -> Elder, villagers & Builder)", &m_adultDays, 1, 90);
            if (ImGui::SliderInt("Elder Lifespan Min (days before passing)", &m_elderMinDays, 1, 60)) {
                if (m_elderMaxDays < m_elderMinDays) m_elderMaxDays = m_elderMinDays;
            }
            if (ImGui::SliderInt("Elder Lifespan Max (days before passing)", &m_elderMaxDays, 1, 90)) {
                if (m_elderMinDays > m_elderMaxDays) m_elderMinDays = m_elderMaxDays;
            }
            ImGui::TextDisabled("Each Elder (villagers & Builder) naturally lives a random %d to %d in-game days before passing peacefully.",
                                m_elderMinDays, m_elderMaxDays);
            if (ImGui::Checkbox("Elders pass away of old age (collapses natively for Carry & closed Coffin)", &m_enableElderDeath)) {
                m_allowElderPassing = m_enableElderDeath;
            }
            ImGui::Separator();

            ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "Optional Fast Seconds Test Mode");
            ImGui::Checkbox("Enable Fast Seconds Test Mode (overrides day-based aging)", &m_enableFastRealTimeAging);
            if (m_enableFastRealTimeAging) {
                ImGui::SliderFloat("Child -> Adult Time (sec)", &m_childRealSeconds, 5.0f, 300.0f, "%.0f sec");
                ImGui::SliderFloat("Adult -> Elder Time (sec)", &m_adultRealSeconds, 5.0f, 300.0f, "%.0f sec");
                if (m_enableElderDeath) {
                    ImGui::SliderFloat("Elder -> Final Rest Time (sec)", &m_elderRealSeconds, 5.0f, 120.0f, "%.0f sec");
                }
            }
            ImGui::Separator();

            ImGui::Checkbox("Show toast notifications for routine births, couples & aging (OFF = quiet)", &m_showLifeEventToasts);
            ImGui::Checkbox("Enable Mod Chat Box when pressing [T] near ANY villager (separate from [E])", &m_enableDialogueBox);
            ImGui::Checkbox("Enable Builder Marriage & Romance Prompt when pressing [G] near Adult/Elder NPCs", &m_enableBuilderFamily);
            static const char* kSexModesSet[] = { "Auto (From Save)", "Force Male", "Force Female" };
            ImGui::SetNextItemWidth(200.0f);
            ImGui::Combo("Builder Body Type##Settings", &m_builderSexOverride, kSexModesSet, 3);
            ImGui::Separator();

            ImGui::TextColored(ImVec4(0.54f, 0.96f, 0.78f, 1.0f), "Player (Builder) Aging & Dynasty Succession");
            ImGui::Checkbox("Enable Player (Builder) Aging & Succession", &m_enablePlayerAging);
            if (m_enablePlayerAging) {
                ImGui::Indent(18.0f);
                ImGui::TextDisabled("Uses the same in-game day cycle as villagers: Adult (%d days) -> Elder (random %d-%d days) -> Succession. (Builder never becomes a Child.)",
                                    m_adultDays,
                                    (std::min)(m_elderMinDays, m_elderMaxDays),
                                    (std::max)(m_elderMinDays, m_elderMaxDays));
                ImGui::Checkbox("Pause Player (Builder) Aging (keeps your Builder at their current age)", &m_pausePlayerAging);
                ImGui::Checkbox("Optional: Player 15-Second Aging Test Mode (Player ONLY - overrides day aging)", &m_enablePlayerFastAgingTest);
                if (m_enablePlayerFastAgingTest) {
                    ImGui::SliderFloat("Player Test Adult Duration (sec)", &m_playerTestAdultSeconds, 5.0f, 180.0f, "%.0f sec");
                    ImGui::SliderFloat("Player Test Elder Duration (sec)", &m_playerTestElderSeconds, 5.0f, 180.0f, "%.0f sec");
                }
                ImGui::Checkbox("Optional: Auto-Create Test Child on Collapse (if Player has no living child yet)", &m_playerTestAutoChild);
                if (ImGui::SmallButton("Age Player to Elder Now##SetAgeE")) {
                    TriggerPlayerElderTransition(mem);
                }
                ImGui::SameLine();
                if (ImGui::SmallButton("Collapse & Succession Now##SetCollapse")) {
                    TriggerPlayerCollapse(mem);
                }
                ImGui::SameLine();
                if (ImGui::SmallButton("Restore Youth##SetYouth")) {
                    RestorePlayerToYouth(mem);
                }
                ImGui::Unindent(18.0f);
            }
            ImGui::Separator();

            ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "Story Progression & Post-Game Awareness");
            static const char* kStoryModes[] = {
                "Auto-Detect from Islands & Allies",
                "Isle of Awakening (Dawn)",
                "Furrowfield Revival",
                "Khrumbul-Dun Mines",
                "Moonbrooke Bastion",
                "Malhalla Finale",
                "Golden Age of Peace (Post-Game!)"
            };
            int storyComboIdx = m_storyActOverride + 1;
            ImGui::SetNextItemWidth(340.0f);
            if (ImGui::Combo("Story Era##Settings", &storyComboIdx, kStoryModes, 7)) {
                m_storyActOverride = storyComboIdx - 1;
                UpdateStoryProgress(mem);
                ModManager::Instance().SaveConfig();
            }
            ImGui::TextDisabled("Current Active Era: %s - %s",
                                LifeSimDialogue::GetStoryActName(m_currentStoryAct),
                                LifeSimDialogue::GetStoryActSubtitle(m_currentStoryAct));
            ImGui::Separator();

            ImGui::TextColored(ImVec4(1.00f, 0.72f, 0.86f, 1.0f), "Romance, Marriage & Family Limits");
            ImGui::SliderInt("Max Residents per Island", &m_maxResidentsPerIsland,
                             static_cast<int>(DQB2Mem::kIslandResidentCap),
                             static_cast<int>(DQB2Mem::kMaxSafeIslandResidentCap));
            if (m_maxResidentsPerIsland <= static_cast<int>(DQB2Mem::kIslandResidentCap)) {
                ImGui::TextDisabled("60 = vanilla DQB2 Resident's Register cap (100%% safe). All %d slots support simultaneous 0.60-scale children!",
                                    m_maxResidentsPerIsland);
            } else {
                ImGui::TextColored(ImVec4(1.00f, 0.84f, 0.42f, 1.0f),
                                   "Extended cap (%d / 120 engine actor slots, leaving %d+ headroom). Back up your save before exceeding 60.",
                                   m_maxResidentsPerIsland, 120 - m_maxResidentsPerIsland);
            }
            ImGui::SliderInt("Max Builder (Player) Children", &m_maxBuilderChildren, 1, 30);
            ImGui::SliderInt("Max Children per NPC (Ceiling, each wants 3-Max)", &m_maxChildrenPerCouple, 1, 10);
            ImGui::TextDisabled("Each NPC naturally dreams of 3 to %d children based on their personality (shown in their Profile).",
                                (std::max)(3, m_maxChildrenPerCouple));
            ImGui::SliderInt("Days Married Before Child", &m_marriageChildDays, 1, 30);
            int heartsReq = (std::max)(4, (std::min)(10, m_marriageHeartThreshold / 10));
            if (ImGui::SliderInt("Hearts Required for Marriage", &heartsReq, 4, 10)) {
                m_marriageHeartThreshold = heartsReq * 10;
            }
            ImGui::SliderInt("Min Days Before NPCs Fall in Love", &m_minRomanceDays, 2, 14);
            ImGui::SliderInt("Days Together Before NPC Couple Has Child", &m_npcChildWaitDays, 1, 14);
            ImGui::SliderInt("Daily NPC Couple Birth Chance (%)", &m_birthChancePct, 0, 100);
            ImGui::SliderInt("NPC Couple Child Cooldown (days)", &m_birthCooldownDays, 1, 20);
            ImGui::SliderFloat("Proximity Spawn Cooldown (sec)", &m_proximityCooldownSeconds, 10.0f, 300.0f, "%.0f sec");
            ImGui::Spacing();
            ImGui::Checkbox("Pause autonomous NPC romance on Tutorial Beach (Isle of Awakening before Furrowfield)", &m_pauseTutorialBeachRomance);
            ImGui::Checkbox("Allow Story NPCs to pair up & have children", &m_allowStoryNpcCouples);
            ImGui::Checkbox("Protect Story NPCs (Malroth, Lulu, etc.) from aging/passing", &m_protectStoryNpcs);
            char hudChkLabel[128];
            snprintf(hudChkLabel, sizeof(hudChkLabel),
                     "Pin compact Life Sim HUD on screen (OFF = press [%s] for scrollable Villagers window)",
                     ModManager::GetKeyName(ModManager::Instance().GetVillagersHotkey()));
            ImGui::Checkbox(hudChkLabel, &m_showDayBannerHud);
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::TextColored(ImVec4(0.98f, 0.85f, 0.36f, 1.0f), "Nearby Villager Action Bar Position ([Q]/[T]/[U]/[K])");
            ModManager::Instance().RenderPromptBarPositionSettings();
            ImGui::Spacing();
            float curRange = ModManager::Instance().GetNpcInteractRange();
            if (ImGui::SliderFloat("NPC Interaction Range (blocks, closer = easier in crowds)", &curRange, 1.4f, 4.5f, "%.1f blocks")) {
                ModManager::Instance().SetNpcInteractRange(curRange);
            }
            ModManager::Instance().RenderHotkeyPickers();

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::TextColored(ImVec4(1.00f, 0.62f, 0.46f, 1.0f), "Reset & Refresh Village Life (Fresh Start Tools)");
            ImGui::TextWrapped("Want relationships to unfold naturally from scratch, or remove mod-born NPCs from a save? Use these safe refresh controls anytime:");
            static bool s_confirmResetAllRels = false;
            static bool s_confirmFullReset    = false;
            if (s_confirmResetAllRels) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.80f, 0.42f, 0.12f, 1.0f));
                if (ImGui::Button("CONFIRM: Reset ALL Relationships & Marriages")) {
                    ResetAllRelationshipsAndMarriages();
                    s_confirmResetAllRels = false;
                }
                ImGui::PopStyleColor();
                ImGui::SameLine();
                if (ImGui::Button("Cancel##ResetRelsCanc")) s_confirmResetAllRels = false;
            } else {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.56f, 0.34f, 0.14f, 0.95f));
                if (ImGui::Button("Reset All Relationships & Marriages (Keep Villagers)")) {
                    s_confirmResetAllRels = true;
                    s_confirmFullReset = false;
                }
                ImGui::PopStyleColor();
            }

            if (s_confirmFullReset) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.82f, 0.16f, 0.20f, 1.0f));
                if (ImGui::Button("CONFIRM: Delete ALL Mod-Born NPCs & Full Reset to Day 1")) {
                    DeleteAllModNpcsAndFullReset(mem);
                    s_confirmFullReset = false;
                }
                ImGui::PopStyleColor();
                ImGui::SameLine();
                if (ImGui::Button("Cancel##FullResetCanc")) s_confirmFullReset = false;
            } else {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.56f, 0.16f, 0.20f, 0.95f));
                if (ImGui::Button("Delete All Mod-Born NPCs & Full Life Sim Reset")) {
                    s_confirmFullReset = true;
                    s_confirmResetAllRels = false;
                }
                ImGui::PopStyleColor();
            }

            ImGui::Spacing();
            if (ImGui::Button("Save Settings")) {
                ModManager::Instance().SaveConfig();
                SaveStateFile();
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }
}

void VillagerLifeSimMod::LoadConfig(const nlohmann::json& j) {
    auto clampInt = [](int v, int lo, int hi, int def) {
        return (v < lo || v > hi) ? def : v;
    };
    auto clampFloat = [](float v, float lo, float hi, float def) {
        return (!std::isfinite(v) || v < lo || v > hi) ? def : v;
    };
    const int cfgVer = j.value("configVersion", 1);
    if (j.contains("enableProximityBirth"))      m_enableProximityBirth      = j["enableProximityBirth"].get<bool>();
    if (j.contains("proximityTargetSeconds"))    m_proximityTargetSeconds    = clampFloat(j["proximityTargetSeconds"].get<float>(), 5.0f, 300.0f, 30.0f);
    if (j.contains("proximityRadiusBlocks"))     m_proximityRadiusBlocks     = clampFloat(j["proximityRadiusBlocks"].get<float>(), 2.0f, 50.0f, 8.0f);
    if (j.contains("proximityCooldownSeconds"))  m_proximityCooldownSeconds  = clampFloat(j["proximityCooldownSeconds"].get<float>(), 5.0f, 600.0f, 60.0f);
    if (j.contains("allowStoryNpcCouples"))      m_allowStoryNpcCouples      = j["allowStoryNpcCouples"].get<bool>();
    if (j.contains("childRealSeconds"))          m_childRealSeconds          = clampFloat(j["childRealSeconds"].get<float>(), 5.0f, 600.0f, 20.0f);
    if (j.contains("adultRealSeconds"))          m_adultRealSeconds          = clampFloat(j["adultRealSeconds"].get<float>(), 5.0f, 600.0f, 20.0f);
    if (j.contains("elderRealSeconds"))          m_elderRealSeconds          = clampFloat(j["elderRealSeconds"].get<float>(), 5.0f, 300.0f, 10.0f);
    if (j.contains("showLifeEventToasts"))       m_showLifeEventToasts       = j["showLifeEventToasts"].get<bool>();
    if (j.contains("enableDialogueBox"))         m_enableDialogueBox         = j["enableDialogueBox"].get<bool>();
    if (j.contains("enableBuilderFamily"))       m_enableBuilderFamily       = j["enableBuilderFamily"].get<bool>();
    if (j.contains("builderSexOverride"))        m_builderSexOverride        = clampInt(j["builderSexOverride"].get<int>(), 0, 2, 0);
    if (j.contains("builderPortraitStyle"))      m_builderPortraitStyle      = clampInt(j["builderPortraitStyle"].get<int>(), 0, 10, 0);
    if (j.contains("storyActOverride"))          m_storyActOverride          = clampInt(j["storyActOverride"].get<int>(), -1, 5, -1);
    if (j.contains("birthChancePct"))            m_birthChancePct            = clampInt(j["birthChancePct"].get<int>(), 0, 100, 30);
    if (cfgVer >= 5) {
        if (j.contains("maxChildrenPerCouple"))   m_maxChildrenPerCouple   = clampInt(j["maxChildrenPerCouple"].get<int>(), 1, 20, 5);
        if (j.contains("maxBuilderChildren"))     m_maxBuilderChildren     = clampInt(j["maxBuilderChildren"].get<int>(), 1, 30, 15);
        if (j.contains("marriageChildDays"))      m_marriageChildDays      = clampInt(j["marriageChildDays"].get<int>(), 1, 60, 6);
        if (j.contains("marriageHeartThreshold")) m_marriageHeartThreshold = clampInt(j["marriageHeartThreshold"].get<int>(), 40, 100, 80);
    } else {
        m_maxChildrenPerCouple   = 5;  // v2.6.0: All NPCs can have up to 5 children MAX!
        m_maxBuilderChildren     = 15; // v2.6.0: Player can have up to 15 children MAX!
        m_marriageChildDays      = 6;  // v2.6.0: Married couple welcomes a child after 6 days!
        m_marriageHeartThreshold = 80; // v2.6.0: 8.0 Hearts required for marriage!
    }
    if (j.contains("maxResidentsPerIsland")) {
        m_maxResidentsPerIsland = clampInt(j["maxResidentsPerIsland"].get<int>(),
                                           static_cast<int>(DQB2Mem::kIslandResidentCap),
                                           static_cast<int>(DQB2Mem::kMaxSafeIslandResidentCap),
                                           static_cast<int>(DQB2Mem::kIslandResidentCap));
    } else {
        m_maxResidentsPerIsland = static_cast<int>(DQB2Mem::kIslandResidentCap);
    }
    if (cfgVer >= 3) {
        if (j.contains("birthCooldownDays"))     m_birthCooldownDays         = clampInt(j["birthCooldownDays"].get<int>(), 1, 60, 3);
    } else {
        m_birthCooldownDays = 3; // Migrate cleanly to 3-day child cooldown for NPCs & Builder
    }
    if (j.contains("protectStoryNpcs"))          m_protectStoryNpcs          = j["protectStoryNpcs"].get<bool>();
    if (cfgVer >= 4) {
        if (j.contains("showDayBannerHud"))      m_showDayBannerHud          = j["showDayBannerHud"].get<bool>();
    } else {
        m_showDayBannerHud = false; // v2.1.0: clean screen by default - press [V] for scrollable Villagers window!
    }

    if (cfgVer >= 9) {
        if (j.contains("enableFastRealTimeAging")) m_enableFastRealTimeAging = j["enableFastRealTimeAging"].get<bool>();
        if (j.contains("enableElderDeath"))        m_enableElderDeath        = j["enableElderDeath"].get<bool>();
        if (j.contains("protectStoryNpcs"))        m_protectStoryNpcs        = j["protectStoryNpcs"].get<bool>();
        if (j.contains("showLifeEventToasts"))     m_showLifeEventToasts     = j["showLifeEventToasts"].get<bool>();
        if (j.contains("childRealSeconds"))        m_childRealSeconds        = clampFloat(j["childRealSeconds"].get<float>(), 5.0f, 600.0f, 60.0f);
        if (j.contains("adultRealSeconds"))        m_adultRealSeconds        = clampFloat(j["adultRealSeconds"].get<float>(), 5.0f, 600.0f, 15.0f);
        if (j.contains("elderRealSeconds"))        m_elderRealSeconds        = clampFloat(j["elderRealSeconds"].get<float>(), 5.0f, 300.0f, 15.0f);
        if (j.contains("childDays"))               m_childDays               = clampInt(j["childDays"].get<int>(), 1, 60, 15);
        if (j.contains("adultDays"))               m_adultDays               = clampInt(j["adultDays"].get<int>(), 1, 200, 15);
        if (j.contains("elderMinDays"))            m_elderMinDays            = clampInt(j["elderMinDays"].get<int>(), 1, 120, 6);
        if (j.contains("elderMaxDays"))            m_elderMaxDays            = clampInt(j["elderMaxDays"].get<int>(), 1, 180, 30);
        if (m_elderMaxDays < m_elderMinDays)       m_elderMaxDays            = m_elderMinDays;
        m_allowElderPassing = m_enableElderDeath;
    } else {
        // v3.0.0 release defaults: 15-day Child -> 15-day Adult -> random 6-30 day Elder (ALL NPCs including Story NPCs!)
        m_enableFastRealTimeAging = false;
        m_childRealSeconds        = 60.0f;
        m_adultRealSeconds        = 15.0f;
        m_elderRealSeconds        = 15.0f;
        m_protectStoryNpcs        = false;
        m_showLifeEventToasts     = false;
        m_enableElderDeath        = true;
        m_allowElderPassing       = true;
        m_childDays               = 15;
        m_adultDays               = 15;
        m_elderMinDays            = 6;
        m_elderMaxDays            = 30;
    }
    if (cfgVer >= 10) {
        if (j.contains("minRomanceDays"))            m_minRomanceDays            = clampInt(j["minRomanceDays"].get<int>(), 2, 14, 4);
        if (j.contains("npcChildWaitDays"))          m_npcChildWaitDays          = clampInt(j["npcChildWaitDays"].get<int>(), 1, 14, 2);
        if (j.contains("pauseTutorialBeachRomance")) m_pauseTutorialBeachRomance = j["pauseTutorialBeachRomance"].get<bool>();
    } else {
        m_minRomanceDays            = 4;
        m_npcChildWaitDays          = 2;
        m_pauseTutorialBeachRomance = true;
    }
    if (cfgVer >= 11) {
        if (j.contains("adultDays"))         m_adultDays         = clampInt(j["adultDays"].get<int>(), 1, 200, 30);
        if (j.contains("birthChancePct"))    m_birthChancePct    = clampInt(j["birthChancePct"].get<int>(), 0, 100, 60);
        if (j.contains("birthCooldownDays")) m_birthCooldownDays = clampInt(j["birthCooldownDays"].get<int>(), 1, 60, 2);
        if (j.contains("npcChildWaitDays"))  m_npcChildWaitDays  = clampInt(j["npcChildWaitDays"].get<int>(), 1, 14, 2);
    } else {
        // v3.2.1 defaults: 30-day Adult lifespan, 2-day NPC child cadence, lively 60% base daily birth chance!
        m_adultDays         = 30;
        m_birthChancePct    = 60;
        m_birthCooldownDays = 2;
        m_npcChildWaitDays  = 2;
    }
    if (cfgVer >= 12) {
        if (j.contains("enablePlayerAging"))      m_enablePlayerAging      = j["enablePlayerAging"].get<bool>();
        if (j.contains("playerTestAdultSeconds")) m_playerTestAdultSeconds = clampFloat(j["playerTestAdultSeconds"].get<float>(), 5.0f, 300.0f, 15.0f);
        if (j.contains("playerTestElderSeconds")) m_playerTestElderSeconds = clampFloat(j["playerTestElderSeconds"].get<float>(), 5.0f, 300.0f, 15.0f);
    } else {
        m_enablePlayerAging      = true;
        m_playerTestAdultSeconds = 15.0f;
        m_playerTestElderSeconds = 15.0f;
    }
    if (cfgVer >= 13) {
        if (j.contains("pausePlayerAging"))          m_pausePlayerAging          = j["pausePlayerAging"].get<bool>();
        if (j.contains("enablePlayerFastAgingTest")) m_enablePlayerFastAgingTest = j["enablePlayerFastAgingTest"].get<bool>();
        if (j.contains("playerTestAutoChild"))       m_playerTestAutoChild       = j["playerTestAutoChild"].get<bool>();
    } else {
        // v3.5.1 default: Player ages on the exact same in-game day cycle as NPCs (30d Adult -> random 6-30d Elder -> Succession, no Child stage)!
        m_pausePlayerAging          = false;
        m_enablePlayerFastAgingTest = false;
        m_playerTestAutoChild       = false;
    }
}

nlohmann::json VillagerLifeSimMod::SaveConfig() const {
    return {
        { "configVersion",             13 },
        { "enablePlayerAging",         m_enablePlayerAging },
        { "pausePlayerAging",          m_pausePlayerAging },
        { "enablePlayerFastAgingTest", m_enablePlayerFastAgingTest },
        { "playerTestAdultSeconds",    m_playerTestAdultSeconds },
        { "playerTestElderSeconds",    m_playerTestElderSeconds },
        { "playerTestAutoChild",       m_playerTestAutoChild },
        { "maxResidentsPerIsland",     m_maxResidentsPerIsland },
        { "minRomanceDays",            m_minRomanceDays },
        { "npcChildWaitDays",          m_npcChildWaitDays },
        { "pauseTutorialBeachRomance", m_pauseTutorialBeachRomance },
        { "enableProximityBirth",      m_enableProximityBirth },
        { "proximityTargetSeconds",    m_proximityTargetSeconds },
        { "proximityRadiusBlocks",     m_proximityRadiusBlocks },
        { "proximityCooldownSeconds",  m_proximityCooldownSeconds },
        { "allowStoryNpcCouples",      m_allowStoryNpcCouples },
        { "enableFastRealTimeAging",   m_enableFastRealTimeAging },
        { "childRealSeconds",          m_childRealSeconds },
        { "adultRealSeconds",          m_adultRealSeconds },
        { "enableElderDeath",          m_enableElderDeath },
        { "elderRealSeconds",          m_elderRealSeconds },
        { "showLifeEventToasts",       m_showLifeEventToasts },
        { "enableDialogueBox",         m_enableDialogueBox },
        { "enableBuilderFamily",       m_enableBuilderFamily },
        { "builderSexOverride",        m_builderSexOverride },
        { "builderPortraitStyle",      m_builderPortraitStyle },
        { "storyActOverride",          m_storyActOverride },
        { "childDays",                 m_childDays },
        { "adultDays",                 m_adultDays },
        { "elderMinDays",              m_elderMinDays },
        { "elderMaxDays",              m_elderMaxDays },
        { "birthChancePct",            m_birthChancePct },
        { "maxChildrenPerCouple",      m_maxChildrenPerCouple },
        { "maxBuilderChildren",        m_maxBuilderChildren },
        { "marriageChildDays",         m_marriageChildDays },
        { "marriageHeartThreshold",    m_marriageHeartThreshold },
        { "birthCooldownDays",         m_birthCooldownDays },
        { "protectStoryNpcs",          m_protectStoryNpcs },
        { "allowElderPassing",         m_allowElderPassing },
        { "showDayBannerHud",          m_showDayBannerHud }
    };
}

bool VillagerLifeSimMod::PrepareRevision(const nlohmann::json* snapshot) {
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
bool VillagerLifeSimMod::CaptureRevision(nlohmann::json& snapshot) const {
    if(!m_revisionState.Ready())return false;
    try {auto candidate=CaptureStateSnapshot();
        if(!candidate.is_object()||candidate.dump().size()>16u*1024u*1024u)return false;
        snapshot=std::move(candidate);return true;}catch(...){return false;}
}
nlohmann::json VillagerLifeSimMod::CaptureStateSnapshot() const {
    nlohmann::json root;
    root["currentDay"] = m_currentDay;
    root["savedBuilderName"] = m_savedBuilderName;
    root["builderLastChildDay"] = m_builderLastChildDay;
    root["giftedStarterCoffins"] = m_giftedStarterCoffins;
    root["storyPersonalitiesSeeded"] = m_storyPersonalitiesSeeded;
    root["everVisitedFurrowfield"] = m_everVisitedFurrowfield;
    root["everVisitedKhrumbulDun"] = m_everVisitedKhrumbulDun;
    root["everVisitedMoonbrooke"]  = m_everVisitedMoonbrooke;
    root["everVisitedMalhalla"]    = m_everVisitedMalhalla;

    auto serializeRec = [](const VillagerRecord& v) -> nlohmann::json {
        nlohmann::json relsArr = nlohmann::json::array();
        for (const auto& r : v.npcRelations) {
            relsArr.push_back({
                { "otherSlot", r.otherSlot }, { "otherName", r.otherName },
                { "score", r.score }, { "reason", r.reason }, { "lastDay", r.lastDay }
            });
        }
        nlohmann::json memsArr = nlohmann::json::array();
        for (const auto& m : v.memories) {
            memsArr.push_back({
                { "day", m.day }, { "otherName", m.otherName },
                { "sentiment", m.sentiment }, { "text", m.text }
            });
        }
        return {
            { "slot", v.slot }, { "charType", v.charType }, { "isStory", v.isStory }, { "name", v.name },
            { "sex", v.sex }, { "island", v.island }, { "place", v.place }, { "job", v.job },
            { "stage", static_cast<int>(v.stage) }, { "ageDays", v.ageDays },
            { "stageElapsedSeconds", v.stageElapsedSeconds }, { "generation", v.generation },
            { "personality", static_cast<int>(v.personality) },
            { "baseHairColor", v.baseHairColor }, { "skinColor", v.skinColor }, { "eyeColor", v.eyeColor },
            { "adultCharType", v.adultCharType }, { "adultBody", v.adultBody },
            { "adultFace", v.adultFace }, { "adultHair", v.adultHair },
            { "adultJob", v.adultJob }, { "adultVoice", v.adultVoice },
            { "elderCharType", v.elderCharType }, { "elderBody", v.elderBody },
            { "elderFace", v.elderFace }, { "elderHair", v.elderHair },
            { "elderJob", v.elderJob }, { "elderVoice", v.elderVoice },
            { "partnerSlot", v.partnerSlot }, { "partneredDay", v.partneredDay }, { "firstMetDay", v.firstMetDay }, { "parentASlot", v.parentASlot }, { "parentBSlot", v.parentBSlot },
            { "parentAName", v.parentAName }, { "parentBName", v.parentBName },
            { "parentASex", v.parentASex }, { "parentBSex", v.parentBSex },
            { "parentAJob", v.parentAJob }, { "parentBJob", v.parentBJob },
            { "parentACharType", v.parentACharType }, { "parentBCharType", v.parentBCharType },
            { "dominantParent", v.dominantParent }, { "callingSummary", v.callingSummary },
            { "monsterHeritage", v.monsterHeritage },
            { "socialClass", v.socialClass }, { "nobleTitle", v.nobleTitle },
            { "callingTitle", v.callingTitle }, { "estateName", v.estateName },
            { "classHeritage", v.classHeritage }, { "titleGrantedByBuilder", v.titleGrantedByBuilder },
            { "isStoryReplaced", v.isStoryReplaced }, { "isStoryNewcomer", v.isStoryNewcomer },
            { "storyRoleLegacy", v.storyRoleLegacy }, { "newcomerOrigin", v.newcomerOrigin },
            { "childrenNames", v.childrenNames }, { "childrenCount", v.childrenCount },
            { "desiredMaxChildren", v.desiredMaxChildren },
            { "lastChildDay", v.lastChildDay }, { "birthDay", v.birthDay },
            { "passedDay", v.passedDay }, { "elderLifespanDays", v.elderLifespanDays }, { "isAlive", v.isAlive },
            { "traitHeritage", v.traitHeritage },
            { "corpseX", v.corpseX }, { "corpseY", v.corpseY }, { "corpseZ", v.corpseZ },
            { "corpseAngle", v.corpseAngle },
            { "playerAffinity", v.playerAffinity },
            { "isMarriedToBuilder", v.isMarriedToBuilder },
            { "marriedToBuilderDay", v.marriedToBuilderDay },
            { "lastMarriageChildDay", v.lastMarriageChildDay },
            { "lastPlayerChatDay", v.lastPlayerChatDay },
            { "playerChatsToday", v.playerChatsToday },
            { "lastPlayerGiftDay", v.lastPlayerGiftDay },
            { "playerGiftsToday", v.playerGiftsToday },
            { "lastChoiceScenarioId", v.lastChoiceScenarioId },
            { "giftProfileReady", v.giftProfileReady },
            { "lovedGifts", v.lovedGifts },
            { "likedGifts", v.likedGifts },
            { "dislikedGifts", v.dislikedGifts },
            { "discoveredGifts", v.discoveredGifts },
            { "npcRelations", relsArr },
            { "memories", memsArr },
            { "dailyMood", static_cast<int>(v.dailyMood) },
            { "moodDay", v.moodDay },
            { "moodReason", v.moodReason }
        };
    };

    root["villagers"] = nlohmann::json::array();
    for (const auto& kv : m_villagers) root["villagers"].push_back(serializeRec(kv.second));

    root["memorial"] = nlohmann::json::array();
    for (const auto& m : m_memorial) root["memorial"].push_back(serializeRec(m));

    root["buriedGraves"] = nlohmann::json::array();
    for (const auto& g : m_buriedGraves) {
        root["buriedGraves"].push_back({
            { "slot", g.slot }, { "charType", g.charType },
            { "name", g.name }, { "sex", g.sex }, { "generation", g.generation }, { "job", g.job },
            { "personality", static_cast<int>(g.personality) },
            { "parentAName", g.parentAName }, { "parentBName", g.parentBName },
            { "traitHeritage", g.traitHeritage },
            { "island", g.island }, { "x", g.x }, { "y", g.y }, { "z", g.z },
            { "siteLabel", g.siteLabel }, { "birthDay", g.birthDay }, { "passedDay", g.passedDay },
            { "lastPaidRespectsDay", g.lastPaidRespectsDay },
            { "entombedInLiveSlot", g.entombedInLiveSlot }
        });
    }

    root["chronicle"] = nlohmann::json::array();
    for (const auto& c : m_chronicle) {
        root["chronicle"].push_back({ { "day", c.day }, { "text", c.text } });
    }

    // Persist Player (Builder) Profile & Dynasty Ancestor History!
    root["nextBuilderAncestorId"] = m_nextBuilderAncestorId;
    root["builderProfile"] = {
        { "stage",               static_cast<int>(m_builderProfile.stage) },
        { "ageDays",             m_builderProfile.ageDays },
        { "stageElapsedSeconds", m_builderProfile.stageElapsedSeconds },
        { "elderLifespanDays",   m_builderProfile.elderLifespanDays },
        { "generation",          m_builderProfile.generation },
        { "birthDay",            m_builderProfile.birthDay },
        { "youthHairColor",      m_builderProfile.youthHairColor },
        { "eyeColor",            m_builderProfile.eyeColor },
        { "skinColor",           m_builderProfile.skinColor },
        { "sex",                 m_builderProfile.sex },
        { "hairModel",           m_builderProfile.hairModel },
        { "faceModel",           m_builderProfile.faceModel },
        { "bodyModel",           m_builderProfile.bodyModel },
        { "customNpcFaceOptIn",  m_builderProfile.customNpcFaceOptIn },
        { "personality",         static_cast<int>(m_builderProfile.personality) },
        { "dailyMood",           static_cast<int>(m_builderProfile.dailyMood) },
        { "moodDay",             m_builderProfile.moodDay },
        { "moodReason",          m_builderProfile.moodReason },
        { "socialClass",         static_cast<int>(m_builderProfile.socialClass) },
        { "nobleTitle",          m_builderProfile.nobleTitle },
        { "callingTitle",        m_builderProfile.callingTitle },
        { "estateName",          m_builderProfile.estateName },
        { "professionJobId",     m_builderProfile.professionJobId },
        { "parentASlot",         m_builderProfile.parentASlot },
        { "parentBSlot",         m_builderProfile.parentBSlot },
        { "parentAName",         m_builderProfile.parentAName },
        { "parentBName",         m_builderProfile.parentBName },
        { "parentASex",          m_builderProfile.parentASex },
        { "parentBSex",          m_builderProfile.parentBSex },
        { "traitHeritage",       m_builderProfile.traitHeritage },
        { "bio",                 m_builderProfile.bio }
    };
    root["builderAncestors"] = nlohmann::json::array();
    for (const auto& a : m_builderAncestors) {
        root["builderAncestors"].push_back({
            { "ancestorId",    a.ancestorId },
            { "name",          a.name },
            { "sex",           a.sex },
            { "generation",    a.generation },
            { "birthDay",      a.birthDay },
            { "passedDay",     a.passedDay },
            { "baseHairColor", a.baseHairColor },
            { "skinColor",     a.skinColor },
            { "eyeColor",      a.eyeColor },
            { "portraitStyle", a.portraitStyle },
            { "hairModel",     a.hairModel },
            { "faceModel",     a.faceModel },
            { "bodyModel",     a.bodyModel },
            { "personality",   static_cast<int>(a.personality) },
            { "socialClass",   static_cast<int>(a.socialClass) },
            { "nobleTitle",    a.nobleTitle },
            { "callingTitle",  a.callingTitle },
            { "estateName",    a.estateName },
            { "spouseName",    a.spouseName },
            { "childrenNames", a.childrenNames },
            { "parentASlot",   a.parentASlot },
            { "parentBSlot",   a.parentBSlot },
            { "parentAName",   a.parentAName },
            { "parentBName",   a.parentBName }
        });
    }

    return root;
}

void VillagerLifeSimMod::SaveStateFile() {
    if (m_revisionState.Managed()||m_statePath.empty()) return;
    try {
        auto root = CaptureStateSnapshot();
        if (!ModManager::WriteJsonAtomic(m_statePath, root.dump(2))) {
            DQB2Log::Write("LifeSim: Failed to atomically write state file.");
        }
    } catch (...) {
        DQB2Log::Write("LifeSim: Failed to write state file.");
    }
}

void VillagerLifeSimMod::RestoreStateSnapshot(const nlohmann::json& root) {
    m_currentDay = root.value("currentDay", 1);
    m_savedBuilderName = root.value("savedBuilderName", std::string(""));
    m_builderLastChildDay = root.value("builderLastChildDay", -999);
    m_giftedStarterCoffins = root.value("giftedStarterCoffins", false);
    m_storyPersonalitiesSeeded = root.value("storyPersonalitiesSeeded", false);
    m_everVisitedFurrowfield = root.value("everVisitedFurrowfield", false);
    m_everVisitedKhrumbulDun = root.value("everVisitedKhrumbulDun", false);
    m_everVisitedMoonbrooke  = root.value("everVisitedMoonbrooke", false);
    m_everVisitedMalhalla    = root.value("everVisitedMalhalla", false);

    auto parseRec = [](const nlohmann::json& j) -> VillagerRecord {
        VillagerRecord v;
        v.slot                = j.value("slot", 0u);
        v.charType            = j.value("charType", static_cast<uint16_t>(0));
        v.isStory             = j.value("isStory", false);
        v.name                = j.value("name", "");
        v.sex                 = j.value("sex", static_cast<uint8_t>(1));
        v.island              = j.value("island", static_cast<uint8_t>(1));
        v.place               = j.value("place", static_cast<uint8_t>(1));
        v.job                 = j.value("job", static_cast<uint8_t>(2));
        v.stage               = static_cast<LifeStage>(j.value("stage", 1));
        v.ageDays             = j.value("ageDays", 10);
        v.stageElapsedSeconds = j.value("stageElapsedSeconds", 0.0f);
        v.generation          = j.value("generation", 1);
        int persRaw           = j.value("personality", 0);
        if (persRaw < 0 || persRaw >= static_cast<int>(LifeSimDialogue::Personality::COUNT)) persRaw = 0;
        v.personality         = static_cast<LifeSimDialogue::Personality>(persRaw);
        v.baseHairColor       = j.value("baseHairColor", static_cast<uint16_t>(806));
        v.skinColor           = j.value("skinColor", static_cast<uint16_t>(136));
        v.eyeColor            = j.value("eyeColor", static_cast<uint16_t>(848));
        v.adultCharType       = j.value("adultCharType", static_cast<uint16_t>(v.sex == 1 ? 462 : 464));
        v.adultBody           = j.value("adultBody", static_cast<uint16_t>(v.sex == 1 ? 75 : 87));
        v.adultFace           = j.value("adultFace", static_cast<uint16_t>(v.sex == 1 ? 14 : 17));
        v.adultHair           = j.value("adultHair", static_cast<uint16_t>(v.sex == 1 ? 16 : 20));
        v.adultJob            = j.value("adultJob", static_cast<uint8_t>(2));
        v.adultVoice          = j.value("adultVoice", static_cast<uint8_t>(v.sex == 1 ? 77 : 80));
        v.elderCharType       = j.value("elderCharType", static_cast<uint16_t>(v.sex == 1 ? 67 : 69));
        v.elderBody           = j.value("elderBody", static_cast<uint16_t>(v.sex == 1 ? 115 : 119));
        v.elderFace           = j.value("elderFace", static_cast<uint16_t>(v.sex == 1 ? 24 : 25));
        v.elderHair           = j.value("elderHair", static_cast<uint16_t>(v.sex == 1 ? 32 : 33));
        v.elderJob            = j.value("elderJob", static_cast<uint8_t>(56));
        v.elderVoice          = j.value("elderVoice", static_cast<uint8_t>(v.sex == 1 ? 88 : 85));
        v.partnerSlot         = j.value("partnerSlot", -1);
        v.partneredDay        = j.value("partneredDay", -1);
        v.firstMetDay         = j.value("firstMetDay", 1);
        v.parentASlot         = j.value("parentASlot", -1);
        v.parentBSlot         = j.value("parentBSlot", -1);
        v.parentAName         = j.value("parentAName", "");
        v.parentBName         = j.value("parentBName", "");
        v.parentASex          = j.value("parentASex", static_cast<uint8_t>(0));
        v.parentBSex          = j.value("parentBSex", static_cast<uint8_t>(0));
        v.parentAJob          = j.value("parentAJob", static_cast<uint8_t>(2));
        v.parentBJob          = j.value("parentBJob", static_cast<uint8_t>(2));
        v.parentACharType     = j.value("parentACharType", static_cast<uint16_t>(0));
        v.parentBCharType     = j.value("parentBCharType", static_cast<uint16_t>(0));
        v.dominantParent        = j.value("dominantParent", 0);
        v.callingSummary        = j.value("callingSummary", "");
        v.monsterHeritage       = j.value("monsterHeritage", "");
        v.socialClass           = j.value("socialClass", -1);
        v.nobleTitle            = j.value("nobleTitle", "");
        v.callingTitle          = j.value("callingTitle", "");
        v.estateName            = j.value("estateName", "");
        v.classHeritage         = j.value("classHeritage", "");
        v.titleGrantedByBuilder = j.value("titleGrantedByBuilder", false);
        v.isStoryReplaced       = j.value("isStoryReplaced", false);
        v.isStoryNewcomer       = j.value("isStoryNewcomer", false);
        v.storyRoleLegacy       = j.value("storyRoleLegacy", "");
        v.newcomerOrigin        = j.value("newcomerOrigin", "");
        if (j.contains("childrenNames") && j["childrenNames"].is_array()) {
            for (const auto& s : j["childrenNames"]) v.childrenNames.push_back(s.get<std::string>());
        }
        v.childrenCount       = j.value("childrenCount", 0);
        v.desiredMaxChildren  = j.value("desiredMaxChildren", 0);
        v.lastChildDay        = j.value("lastChildDay", -999);
        v.birthDay            = j.value("birthDay", 0);
        v.passedDay           = j.value("passedDay", -1);
        v.elderLifespanDays   = j.value("elderLifespanDays", 0);
        v.isAlive             = j.value("isAlive", true);
        v.traitHeritage       = j.value("traitHeritage", "");
        v.corpseX             = j.value("corpseX", 0.0f);
        v.corpseY             = j.value("corpseY", 0.0f);
        v.corpseZ             = j.value("corpseZ", 0.0f);
        v.corpseAngle         = j.value("corpseAngle", 0.0f);
        v.playerAffinity      = j.value("playerAffinity", 0);
        if (v.playerAffinity < -100) v.playerAffinity = -100;
        if (v.playerAffinity > 100)  v.playerAffinity = 100;
        v.isMarriedToBuilder   = j.value("isMarriedToBuilder", false);
        v.marriedToBuilderDay  = j.value("marriedToBuilderDay", -1);
        v.lastMarriageChildDay = j.value("lastMarriageChildDay", -999);
        v.lastPlayerChatDay    = j.value("lastPlayerChatDay", -999);
        v.playerChatsToday     = j.value("playerChatsToday", 0);
        v.lastPlayerGiftDay    = j.value("lastPlayerGiftDay", -999);
        v.playerGiftsToday     = j.value("playerGiftsToday", 0);
        v.lastChoiceScenarioId = j.value("lastChoiceScenarioId", 0);
        v.giftProfileReady     = j.value("giftProfileReady", false);
        auto loadU16Vec = [&](const char* key, std::vector<uint16_t>& dst) {
            if (j.contains(key) && j[key].is_array()) {
                for (const auto& el : j[key]) dst.push_back(el.get<uint16_t>());
            }
        };
        loadU16Vec("lovedGifts",      v.lovedGifts);
        loadU16Vec("likedGifts",      v.likedGifts);
        loadU16Vec("dislikedGifts",   v.dislikedGifts);
        loadU16Vec("discoveredGifts", v.discoveredGifts);
        if (j.contains("npcRelations") && j["npcRelations"].is_array()) {
            for (const auto& rj : j["npcRelations"]) {
                NpcRelationRecord r;
                r.otherSlot = rj.value("otherSlot", 0u);
                r.otherName = rj.value("otherName", "");
                r.score     = rj.value("score", 0);
                r.reason    = rj.value("reason", "");
                r.lastDay   = rj.value("lastDay", 0);
                if (!r.otherName.empty()) v.npcRelations.push_back(std::move(r));
            }
        }
        if (j.contains("memories") && j["memories"].is_array()) {
            for (const auto& mj : j["memories"]) {
                NpcMemoryRecord m;
                m.day       = mj.value("day", 1);
                m.otherName = mj.value("otherName", "");
                m.sentiment = mj.value("sentiment", 0);
                m.text      = mj.value("text", "");
                if (!m.text.empty()) v.memories.push_back(std::move(m));
            }
        }
        int dmRaw = j.value("dailyMood", 0);
        if (dmRaw < 0 || dmRaw >= static_cast<int>(LifeSimDialogue::DailyMood::COUNT)) dmRaw = 0;
        v.dailyMood  = static_cast<LifeSimDialogue::DailyMood>(dmRaw);
        v.moodDay    = j.value("moodDay", -1);
        v.moodReason = j.value("moodReason", "");
        return v;
    };

    auto sanitizeLineage = [](VillagerRecord& rec) {
        if (rec.isStory && !rec.isStoryReplaced) {
            // Original Gen-1 Story NPCs never have self-parents or inherited parents from a previous test reload!
            rec.parentASlot = -1; rec.parentBSlot = -1;
            rec.parentAName.clear(); rec.parentBName.clear();
            rec.generation = 1;
        } else {
            if (!rec.name.empty() && rec.parentAName == rec.name) { rec.parentASlot = -1; rec.parentAName.clear(); }
            if (!rec.name.empty() && rec.parentBName == rec.name) { rec.parentBSlot = -1; rec.parentBName.clear(); }
            if (rec.parentASlot == static_cast<int>(rec.slot)) rec.parentASlot = -1;
            if (rec.parentBSlot == static_cast<int>(rec.slot)) rec.parentBSlot = -1;
        }
    };

    m_villagers.clear();
    m_builderSpouseSlot = -1;
    if (root.contains("villagers") && root["villagers"].is_array()) {
        for (const auto& item : root["villagers"]) {
            auto rec = parseRec(item);
            sanitizeLineage(rec);
            if (m_builderLastChildDay <= -900 && !rec.isStory && (rec.parentASlot == 0 || rec.parentBSlot == 0)) {
                m_builderLastChildDay = (std::max)(m_builderLastChildDay, rec.birthDay);
            }
            if (rec.isMarriedToBuilder && rec.isAlive && m_builderSpouseSlot < 0) {
                m_builderSpouseSlot = static_cast<int>(rec.slot);
            }
            m_villagers[rec.slot] = std::move(rec);
        }
    }
    m_memorial.clear();
    if (root.contains("memorial") && root["memorial"].is_array()) {
        std::set<std::string> seenMem;
        for (const auto& item : root["memorial"]) {
            auto rec = parseRec(item);
            sanitizeLineage(rec);
            rec.stage = LifeStage::Passed;
            rec.isAlive = false;
            std::string mkey = rec.name + "#" + std::to_string(rec.passedDay) + "#" + std::to_string(rec.slot);
            if (seenMem.insert(mkey).second) {
                m_memorial.push_back(std::move(rec));
            }
        }
    }
    m_buriedGraves.clear();
    if (root.contains("buriedGraves") && root["buriedGraves"].is_array()) {
        for (const auto& gj : root["buriedGraves"]) {
            BuriedGraveRecord g;
            g.slot                = gj.value("slot", 0u);
            g.charType            = gj.value("charType", static_cast<uint16_t>(0));
            g.name                = gj.value("name", "");
            g.sex                 = gj.value("sex", static_cast<uint8_t>(1));
            g.generation          = gj.value("generation", 2);
            g.job                 = gj.value("job", static_cast<uint8_t>(56));
            int pr                = gj.value("personality", 0);
            if (pr < 0 || pr >= static_cast<int>(LifeSimDialogue::Personality::COUNT)) pr = 0;
            g.personality         = static_cast<LifeSimDialogue::Personality>(pr);
            g.parentAName         = gj.value("parentAName", "");
            g.parentBName         = gj.value("parentBName", "");
            g.traitHeritage       = gj.value("traitHeritage", "");
            g.island              = gj.value("island", static_cast<uint8_t>(1));
            g.x                   = gj.value("x", 0.0f);
            g.y                   = gj.value("y", 0.0f);
            g.z                   = gj.value("z", 0.0f);
            g.siteLabel           = gj.value("siteLabel", "Coffin");
            g.birthDay            = gj.value("birthDay", 1);
            g.passedDay           = gj.value("passedDay", 1);
            g.lastPaidRespectsDay = gj.value("lastPaidRespectsDay", -999);
            g.entombedInLiveSlot  = gj.value("entombedInLiveSlot", g.siteLabel == "Coffin");
            if (!g.name.empty()) m_buriedGraves.push_back(std::move(g));
        }
    }
    m_chronicle.clear();
    if (root.contains("chronicle") && root["chronicle"].is_array()) {
        for (const auto& item : root["chronicle"]) {
            m_chronicle.push_back({ item.value("day", 1), item.value("text", "") });
        }
    }
    m_nextBuilderAncestorId = (std::max)(1000, root.value("nextBuilderAncestorId", 1000));
    m_builderProfile = BuilderProfile{};
    m_builderProfileInitialized = false;
    if (root.contains("builderProfile") && root["builderProfile"].is_object()) {
        const auto& bp = root["builderProfile"];
        int stRaw = bp.value("stage", static_cast<int>(LifeStage::Adult));
        m_builderProfile.stage               = (stRaw == static_cast<int>(LifeStage::Elder)) ? LifeStage::Elder : LifeStage::Adult;
        m_builderProfile.ageDays             = bp.value("ageDays", m_childDays);
        m_builderProfile.stageElapsedSeconds = bp.value("stageElapsedSeconds", 0.0f);
        m_builderProfile.elderLifespanDays   = bp.value("elderLifespanDays", 0);
        m_builderProfile.generation          = (std::max)(1, bp.value("generation", 1));
        m_builderProfile.birthDay            = bp.value("birthDay", 1);
        m_builderProfile.youthHairColor      = bp.value("youthHairColor", static_cast<uint16_t>(0));
        m_builderProfile.eyeColor            = bp.value("eyeColor", static_cast<uint16_t>(848));
        m_builderProfile.skinColor           = bp.value("skinColor", static_cast<uint16_t>(136));
        m_builderProfile.sex                 = bp.value("sex", static_cast<uint8_t>(1));
        m_builderProfile.hairModel           = bp.value("hairModel", static_cast<uint16_t>(0));
        m_builderProfile.faceModel           = bp.value("faceModel", static_cast<uint16_t>(0));
        m_builderProfile.bodyModel           = bp.value("bodyModel", static_cast<uint16_t>(0));
        m_builderProfile.customNpcFaceOptIn  = bp.value("customNpcFaceOptIn", false);
        int pRaw = bp.value("personality", 0);
        if (pRaw < 0 || pRaw >= static_cast<int>(LifeSimDialogue::Personality::COUNT)) pRaw = 0;
        m_builderProfile.personality         = static_cast<LifeSimDialogue::Personality>(pRaw);
        int dmRaw = bp.value("dailyMood", 0);
        if (dmRaw < 0 || dmRaw >= static_cast<int>(LifeSimDialogue::DailyMood::COUNT)) dmRaw = 0;
        m_builderProfile.dailyMood           = static_cast<LifeSimDialogue::DailyMood>(dmRaw);
        m_builderProfile.moodDay             = bp.value("moodDay", 0);
        m_builderProfile.moodReason          = bp.value("moodReason", "");
        int scRaw = bp.value("socialClass", 0);
        if (scRaw < 0 || scRaw >= static_cast<int>(LifeSimDialogue::SocialClass::COUNT)) scRaw = 0;
        m_builderProfile.socialClass         = static_cast<LifeSimDialogue::SocialClass>(scRaw);
        m_builderProfile.nobleTitle          = bp.value("nobleTitle", "");
        m_builderProfile.callingTitle        = bp.value("callingTitle", "Master Builder");
        m_builderProfile.estateName          = bp.value("estateName", "");
        m_builderProfile.professionJobId     = bp.value("professionJobId", static_cast<uint8_t>(250));
        m_builderProfile.parentASlot         = bp.value("parentASlot", -1);
        m_builderProfile.parentBSlot         = bp.value("parentBSlot", -1);
        m_builderProfile.parentAName         = bp.value("parentAName", "");
        m_builderProfile.parentBName         = bp.value("parentBName", "");
        m_builderProfile.parentASex          = bp.value("parentASex", static_cast<uint8_t>(0));
        m_builderProfile.parentBSex          = bp.value("parentBSex", static_cast<uint8_t>(0));
        m_builderProfile.traitHeritage       = bp.value("traitHeritage", "");
        m_builderProfile.bio                 = bp.value("bio", "");
        m_builderProfileInitialized          = true;
    }
    m_builderAncestors.clear();
    if (root.contains("builderAncestors") && root["builderAncestors"].is_array()) {
        for (const auto& aj : root["builderAncestors"]) {
            BuilderAncestorRecord a;
            a.ancestorId    = aj.value("ancestorId", 1);
            a.name          = aj.value("name", "");
            a.sex           = aj.value("sex", static_cast<uint8_t>(1));
            a.generation    = aj.value("generation", 1);
            a.birthDay      = aj.value("birthDay", 1);
            a.passedDay     = aj.value("passedDay", 1);
            a.baseHairColor = aj.value("baseHairColor", static_cast<uint16_t>(806));
            a.skinColor     = aj.value("skinColor", static_cast<uint16_t>(136));
            a.eyeColor      = aj.value("eyeColor", static_cast<uint16_t>(848));
            a.portraitStyle = aj.value("portraitStyle", 0);
            a.hairModel     = aj.value("hairModel", static_cast<uint16_t>(0));
            a.faceModel     = aj.value("faceModel", static_cast<uint16_t>(0));
            a.bodyModel     = aj.value("bodyModel", static_cast<uint16_t>(0));
            int pr = aj.value("personality", 0);
            if (pr < 0 || pr >= static_cast<int>(LifeSimDialogue::Personality::COUNT)) pr = 0;
            a.personality   = static_cast<LifeSimDialogue::Personality>(pr);
            int scr = aj.value("socialClass", 0);
            if (scr < 0 || scr >= static_cast<int>(LifeSimDialogue::SocialClass::COUNT)) scr = 0;
            a.socialClass   = static_cast<LifeSimDialogue::SocialClass>(scr);
            a.nobleTitle    = aj.value("nobleTitle", "");
            a.callingTitle  = aj.value("callingTitle", "Master Builder");
            a.estateName    = aj.value("estateName", "");
            a.spouseName    = aj.value("spouseName", "");
            if (aj.contains("childrenNames") && aj["childrenNames"].is_array()) {
                for (const auto& cn : aj["childrenNames"]) a.childrenNames.push_back(cn.get<std::string>());
            }
            a.parentASlot   = aj.value("parentASlot", -1);
            a.parentBSlot   = aj.value("parentBSlot", -1);
            a.parentAName   = aj.value("parentAName", "");
            a.parentBName   = aj.value("parentBName", "");
            if (!a.name.empty()) {
                // Auto-migrate legacy ancestorId < 1000 (which collided with -1 "no parent"!) -> +1000
                if (a.ancestorId > 0 && a.ancestorId < 1000) {
                    a.ancestorId += 1000;
                }
                m_builderAncestors.push_back(std::move(a));
                if (m_builderAncestors.back().ancestorId >= m_nextBuilderAncestorId) {
                    m_nextBuilderAncestorId = m_builderAncestors.back().ancestorId + 1;
                }
            }
        }
    }
    // Auto-repair any legacy parentSlot in (-1000, 0) (like -1 when parentAName matched an ancestor!)
    auto fixLegacyAncParent = [&](int& pSlot, const std::string& pName) {
        if (pSlot < 0 && pSlot > -1000) {
            if (!pName.empty()) {
                for (const auto& a : m_builderAncestors) {
                    if (a.name == pName) {
                        pSlot = -a.ancestorId;
                        return;
                    }
                }
            }
            pSlot = -1;
        }
    };
    fixLegacyAncParent(m_builderProfile.parentASlot, m_builderProfile.parentAName);
    fixLegacyAncParent(m_builderProfile.parentBSlot, m_builderProfile.parentBName);
    for (auto& a : m_builderAncestors) {
        fixLegacyAncParent(a.parentASlot, a.parentAName);
        fixLegacyAncParent(a.parentBSlot, a.parentBName);
    }
    for (auto& kv : m_villagers) {
        fixLegacyAncParent(kv.second.parentASlot, kv.second.parentAName);
        fixLegacyAncParent(kv.second.parentBSlot, kv.second.parentBName);
    }
    for (auto& m : m_memorial) {
        fixLegacyAncParent(m.parentASlot, m.parentAName);
        fixLegacyAncParent(m.parentBSlot, m.parentBName);
    }
}

void VillagerLifeSimMod::LoadStateFile() {
    if (m_revisionState.Managed()||m_statePath.empty()) return;
    try {
        nlohmann::json root;
        if (!ModManager::ReadJsonWithBackup(m_statePath, root)) return;

        RestoreStateSnapshot(root);
    } catch (...) {
        DQB2Log::Write("LifeSim: Could not parse existing state file; starting fresh.");
    }
}
