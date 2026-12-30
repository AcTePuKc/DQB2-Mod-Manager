#include "villager_dialogue.h"

#include <algorithm>
#include <cctype>
#include <vector>

namespace LifeSimDialogue {

namespace {

uint32_t HashString(const std::string& s) {
    uint32_t h = 2166136261u;
    for (unsigned char c : s) {
        h ^= c;
        h *= 16777619u;
    }
    return h;
}

void ReplaceAll(std::string& str, const char* from, const std::string& to) {
    size_t fromLen = std::char_traits<char>::length(from);
    if (fromLen == 0) return;
    size_t pos = 0;
    while ((pos = str.find(from, pos)) != std::string::npos) {
        str.replace(pos, fromLen, to);
        pos += to.size();
    }
}

std::string WithArticle(const std::string& noun) {
    if (noun.empty()) return "a villager";
    char c = noun[0];
    bool vowel = (c == 'A' || c == 'E' || c == 'I' || c == 'O' || c == 'U' ||
                  c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u');
    return (vowel ? "an " : "a ") + noun;
}

std::string SpokenGroupNoun(ProfessionGroup g) {
    switch (g) {
        case ProfessionGroup::Farmer:       return "farmer";
        case ProfessionGroup::Soldier:      return "soldier";
        case ProfessionGroup::Merchant:     return "merchant";
        case ProfessionGroup::Miner:        return "miner";
        case ProfessionGroup::Bartender:    return "bartender";
        case ProfessionGroup::Entertainer:  return "performer";
        case ProfessionGroup::Cleric:       return "cleric";
        case ProfessionGroup::Sailor:       return "sailor";
        case ProfessionGroup::Royalty:      return "ruler";
        case ProfessionGroup::Partner:      return "fighter";
        case ProfessionGroup::Craftsman:    return "craftsman";
        case ProfessionGroup::Builder:      return "Builder";
        case ProfessionGroup::MonsterMagus: return "Magus";
        case ProfessionGroup::MonsterAlly:  return "nature spirit";
        default:                            return "villager";
    }
}

std::string SpokenGroupPlural(ProfessionGroup g) {
    switch (g) {
        case ProfessionGroup::Farmer:       return "farmers";
        case ProfessionGroup::Soldier:      return "soldiers";
        case ProfessionGroup::Merchant:     return "merchants";
        case ProfessionGroup::Miner:        return "miners";
        case ProfessionGroup::Bartender:    return "bartenders";
        case ProfessionGroup::Entertainer:  return "performers";
        case ProfessionGroup::Cleric:       return "clerics";
        case ProfessionGroup::Sailor:       return "sailors";
        case ProfessionGroup::Royalty:      return "royals";
        case ProfessionGroup::Partner:      return "fighters";
        case ProfessionGroup::Craftsman:    return "craftsmen";
        case ProfessionGroup::Builder:      return "Builders";
        case ProfessionGroup::MonsterMagus: return "mages";
        case ProfessionGroup::MonsterAlly:  return "nature guardians";
        default:                            return "villagers";
    }
}

std::string SpokenCraftPhrase(ProfessionGroup g) {
    switch (g) {
        case ProfessionGroup::Farmer:       return "farming";
        case ProfessionGroup::Soldier:      return "guard work";
        case ProfessionGroup::Merchant:     return "running a shop";
        case ProfessionGroup::Miner:        return "mining";
        case ProfessionGroup::Bartender:    return "tending the tavern";
        case ProfessionGroup::Entertainer:  return "performing";
        case ProfessionGroup::Cleric:       return "tending the chapel";
        case ProfessionGroup::Sailor:       return "sailing";
        case ProfessionGroup::Royalty:      return "leading the town";
        case ProfessionGroup::Partner:      return "fighting monsters";
        case ProfessionGroup::Craftsman:    return "crafting";
        case ProfessionGroup::Builder:      return "building";
        case ProfessionGroup::MonsterMagus: return "tending seedlings and studying magic";
        case ProfessionGroup::MonsterAlly:  return "bringing the soil back to life";
        default:                            return "helping out around town";
    }
}

struct ParentInfo {
    bool            valid = false;
    bool            isBuilder = false;
    bool            isMonster = false;
    std::string     name;
    uint8_t         sex = 0; // 1=M, 2=F, 0=unknown
    uint8_t         job = 2;
    uint16_t        charType = 0;
    ProfessionGroup group = ProfessionGroup::Villager;
};

struct ResolvedSpeech {
    ParentInfo pA;
    ParentInfo pB;
    bool       hasParents = false;
    bool       isBuildersChild = false;
    int        builderParentIdx = 0; // 0=none, 1=A, 2=B
    int        otherParentIdx = 0;   // 0=none, 1=A, 2=B
    bool       sameSexParents = false;

    std::string youRef;        // "Mom", "Dad", "Builder", or builderName
    std::string paRef;         // "Mom", "Dad", or parentAName
    std::string pbRef;         // "Mom", "Dad", or parentBName
    std::string otherRef;      // Non-Builder parent ref (for Builder's child)
    std::string parentsPair;    // "Mom and Dad", "Bonanzo and Rosie", "you and Dad", "you and Perry"
    std::string parentsPairCap; // Sentence-initial version: "You and Dad", "Mom and Dad", etc.
    std::string parentsVoc;     // Vocative address ("Mom and Dad" or "Cosette and Perry") — always natural after "Hi, ..."!
    std::string npcParentRef;   // Safe single NPC parent (never the Builder when talking to the Builder!)
    uint8_t     npcParentSex = 0;
};

std::string KinOrName(const ParentInfo& p, bool preferKin, bool sameSex) {
    if (preferKin && !sameSex) {
        if (p.sex == 1) return "Dad";
        if (p.sex == 2) return "Mom";
    }
    if (!p.name.empty()) return p.name;
    if (p.sex == 1) return "Dad";
    if (p.sex == 2) return "Mom";
    return "my parent";
}

const char* SubjPronoun(uint8_t sex) { return (sex == 1) ? "he" : ((sex == 2) ? "she" : "they"); }
const char* SubjPronounCap(uint8_t sex) { return (sex == 1) ? "He" : ((sex == 2) ? "She" : "They"); }
const char* ObjPronoun(uint8_t sex) { return (sex == 1) ? "him" : ((sex == 2) ? "her" : "them"); }
const char* PossPronoun(uint8_t sex) { return (sex == 1) ? "his" : ((sex == 2) ? "her" : "their"); }

ResolvedSpeech BuildResolvedSpeech(const DialogueContext& ctx, std::mt19937& rng) {
    ResolvedSpeech rs;
    std::uniform_int_distribution<int> pct(1, 100);

    rs.pA.valid     = (!ctx.parentAName.empty() || ctx.parentASlot >= 0);
    rs.pA.isBuilder = (ctx.parentASlot == 0 || ctx.parentAJob == 250);
    rs.pA.name      = rs.pA.isBuilder ? (ctx.builderName.empty() ? ctx.parentAName : ctx.builderName) : ctx.parentAName;
    rs.pA.sex       = rs.pA.isBuilder ? ctx.builderSex : ctx.parentASex;
    rs.pA.job       = ctx.parentAJob;
    rs.pA.charType  = ctx.parentACharType;
    rs.pA.group     = ClassifyParentProfession(ctx.parentAJob, ctx.parentACharType, rs.pA.name);
    rs.pA.isMonster = ctx.parentAIsMonster || (rs.pA.group == ProfessionGroup::MonsterMagus || rs.pA.group == ProfessionGroup::MonsterAlly);

    rs.pB.valid     = (!ctx.parentBName.empty() || ctx.parentBSlot >= 0);
    rs.pB.isBuilder = (ctx.parentBSlot == 0 || ctx.parentBJob == 250);
    rs.pB.name      = rs.pB.isBuilder ? (ctx.builderName.empty() ? ctx.parentBName : ctx.builderName) : ctx.parentBName;
    rs.pB.sex       = rs.pB.isBuilder ? ctx.builderSex : ctx.parentBSex;
    rs.pB.job       = ctx.parentBJob;
    rs.pB.charType  = ctx.parentBCharType;
    rs.pB.group     = ClassifyParentProfession(ctx.parentBJob, ctx.parentBCharType, rs.pB.name);
    rs.pB.isMonster = ctx.parentBIsMonster || (rs.pB.group == ProfessionGroup::MonsterMagus || rs.pB.group == ProfessionGroup::MonsterAlly);

    rs.hasParents = (rs.pA.valid && rs.pB.valid);
    if (rs.pA.isBuilder) {
        rs.isBuildersChild  = true;
        rs.builderParentIdx = 1;
        rs.otherParentIdx   = 2;
    } else if (rs.pB.isBuilder) {
        rs.isBuildersChild  = true;
        rs.builderParentIdx = 2;
        rs.otherParentIdx   = 1;
    }
    rs.sameSexParents = (rs.pA.sex != 0 && rs.pA.sex == rs.pB.sex);

    // Roll natural Mom/Dad (~65%) vs actual parent name (~35%)!
    // Keep paired mentions consistent (either "Mom and Dad" OR "Bonanzo and Rosie", never "Mom and Bonanzo" for NPC couples!).
    const bool useKinPair = (pct(rng) <= 65);
    const bool useKinYou  = (pct(rng) <= 85);

    std::string bName = ctx.builderName.empty() ? "Builder" : ctx.builderName;
    if (rs.isBuildersChild) {
        if (useKinYou) {
            rs.youRef = (ctx.builderSex == 1) ? "Dad" : "Mom";
        } else {
            rs.youRef = (pct(rng) <= 50) ? bName : "Builder";
        }
    } else {
        rs.youRef = (pct(rng) <= 75) ? "Builder" : bName;
    }

    rs.paRef = KinOrName(rs.pA, useKinPair, rs.sameSexParents);
    rs.pbRef = KinOrName(rs.pB, useKinPair, rs.sameSexParents);

    if (rs.isBuildersChild) {
        const ParentInfo& other = (rs.otherParentIdx == 1) ? rs.pA : rs.pB;
        rs.otherRef       = KinOrName(other, useKinPair, rs.sameSexParents);
        rs.parentsPair    = "you and " + rs.otherRef;
        rs.parentsPairCap = "You and " + rs.otherRef;
        if (useKinPair && !rs.sameSexParents && rs.pA.sex != 0 && rs.pB.sex != 0) {
            rs.parentsVoc = "Mom and Dad";
        } else {
            rs.parentsVoc = rs.paRef + " and " + rs.pbRef;
        }
        rs.npcParentRef = rs.otherRef;
        rs.npcParentSex = other.sex;
    } else if (rs.hasParents) {
        if (useKinPair && !rs.sameSexParents && rs.pA.sex != 0 && rs.pB.sex != 0) {
            rs.parentsPair = "Mom and Dad";
        } else {
            rs.parentsPair = rs.paRef + " and " + rs.pbRef;
        }
        rs.parentsPairCap = rs.parentsPair;
        rs.parentsVoc     = rs.parentsPair;
        bool pickA = (pct(rng) <= 50);
        rs.npcParentRef = pickA ? rs.paRef : rs.pbRef;
        rs.npcParentSex = pickA ? rs.pA.sex : rs.pB.sex;
    } else {
        rs.otherRef       = "my family";
        rs.parentsPair    = "my family";
        rs.parentsPairCap = "My family";
        rs.parentsVoc     = "everyone";
        rs.npcParentRef   = "my folks";
        rs.npcParentSex   = 0;
    }
    return rs;
}

std::string FormatLine(
    const char* tmpl,
    const DialogueContext& ctx,
    const ResolvedSpeech& rs,
    int focusParentIdx) // 0=none, 1=Parent A, 2=Parent B
{
    std::string out = tmpl;

    const ParentInfo* pFocus = nullptr;
    const ParentInfo* pAlt   = nullptr;
    std::string focusRef, altRef;

    if (focusParentIdx == 1) {
        pFocus   = &rs.pA;
        pAlt     = &rs.pB;
        focusRef = rs.paRef;
        altRef   = rs.pbRef;
    } else if (focusParentIdx == 2) {
        pFocus   = &rs.pB;
        pAlt     = &rs.pA;
        focusRef = rs.pbRef;
        altRef   = rs.paRef;
    } else if (rs.isBuildersChild) {
        pFocus   = (rs.otherParentIdx == 1) ? &rs.pA : &rs.pB;
        pAlt     = (rs.builderParentIdx == 1) ? &rs.pA : &rs.pB;
        focusRef = rs.otherRef;
        altRef   = rs.youRef;
    } else {
        pFocus   = &rs.pA;
        pAlt     = &rs.pB;
        focusRef = rs.paRef;
        altRef   = rs.pbRef;
    }

    const uint8_t focusSex = pFocus ? pFocus->sex : 0;
    const uint8_t otherSex = rs.isBuildersChild
        ? ((rs.otherParentIdx == 1) ? rs.pA.sex : rs.pB.sex)
        : (pAlt ? pAlt->sex : 0);
    const std::string otherNameRef = rs.isBuildersChild ? rs.otherRef : altRef;

    std::string isl = ctx.islandName.empty() ? "this island" : ctx.islandName;
    std::string ownJob = !ctx.callingTitle.empty()
        ? ctx.callingTitle
        : GetSpokenJobNoun(ctx.ownJobId, ctx.speakerCharType);
    if (ownJob.size() > 1 && std::isupper(static_cast<unsigned char>(ownJob[0])) && ownJob != "Builder" && ownJob != "Magus") {
        // Keep custom calling titles crisp and lowercase inside sentences (unless multi-word proper title)
        if (ownJob.find("Royal") == std::string::npos && ownJob.find("Court") == std::string::npos &&
            ownJob.find("Master") == std::string::npos && ownJob.find("High") == std::string::npos &&
            ownJob.find("Grand") == std::string::npos && ownJob.find("Elder") == std::string::npos &&
            ownJob.find("Guard") == std::string::npos && ownJob.find("Head") == std::string::npos) {
            ownJob[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(ownJob[0])));
        }
    }
    std::string nobleTitle = ctx.nobleTitle.empty() ? "" : ctx.nobleTitle;
    std::string estate = ctx.estateName.empty() ? isl : ctx.estateName;
    std::string fullTitle = FormatFullTitledName(ctx.speakerName, ctx.nobleTitle, ctx.estateName);
    std::string className = GetSocialClassName(ctx.socialClass);

    std::string paJob = SpokenGroupNoun(rs.pA.group);
    std::string pbJob = SpokenGroupNoun(rs.pB.group);
    std::string paCraft = SpokenCraftPhrase(rs.pA.group);
    std::string pbCraft = SpokenCraftPhrase(rs.pB.group);
    const ParentInfo& otherInfo = (rs.otherParentIdx == 1) ? rs.pA : rs.pB;
    std::string otherJob   = SpokenGroupNoun(otherInfo.group);
    std::string otherCraft = SpokenCraftPhrase(otherInfo.group);

    // Dominant vs non-dominant parent tokens (for mixed-profession heritage lines!)
    const bool domIsA = (ctx.dominantParent != 2);
    const ParentInfo& domInfo    = domIsA ? rs.pA : rs.pB;
    const ParentInfo& nonDomInfo = domIsA ? rs.pB : rs.pA;
    std::string domRef      = domIsA ? rs.paRef : rs.pbRef;
    std::string nonDomRef   = domIsA ? rs.pbRef : rs.paRef;
    std::string domJob      = SpokenGroupNoun(domInfo.group);
    std::string domCraft    = SpokenCraftPhrase(domInfo.group);
    std::string nonDomCraft = SpokenCraftPhrase(nonDomInfo.group);

    // Order replacements longest-token-first to prevent partial prefix overlap
    ReplaceAll(out, "{LEGACY_NAME}",   ctx.storyRoleLegacy.empty() ? "the old guard" : ctx.storyRoleLegacy);
    ReplaceAll(out, "{ORIGIN}",        ctx.newcomerOrigin.empty() ? "a distant town" : ctx.newcomerOrigin);
    ReplaceAll(out, "{PARTNER}",       ctx.partnerName.empty() ? "my partner" : ctx.partnerName);
    ReplaceAll(out, "{FRIEND}",        ctx.bestFriendName.empty() ? "a good friend" : ctx.bestFriendName);
    ReplaceAll(out, "{RIVAL}",         ctx.rivalName.empty() ? "a certain neighbor" : ctx.rivalName);
    ReplaceAll(out, "{CHILD}",         ctx.childName.empty() ? "my little one" : ctx.childName);
    ReplaceAll(out, "{PASSED}",        ctx.recentPassedName.empty() ? "our old friend" : ctx.recentPassedName);
    ReplaceAll(out, "{PA_JOB_PLURAL}", SpokenGroupPlural(rs.pA.group));
    ReplaceAll(out, "{NONDOM_CRAFT}",  nonDomCraft);
    ReplaceAll(out, "{OTHER_CRAFT}",   otherCraft);
    ReplaceAll(out, "{OTHER_JOB}",     otherJob);
    ReplaceAll(out, "{A_OTHER_JOB}",   WithArticle(otherJob));
    ReplaceAll(out, "{OTHER_HE_CAP}",  SubjPronounCap(otherSex));
    ReplaceAll(out, "{OTHER_HE}",      SubjPronoun(otherSex));
    ReplaceAll(out, "{OTHER_HIM}",     ObjPronoun(otherSex));
    ReplaceAll(out, "{OTHER_HIS}",     PossPronoun(otherSex));
    ReplaceAll(out, "{OTHER}",         otherNameRef);

    ReplaceAll(out, "{NPC_PAR_HE_CAP}", SubjPronounCap(rs.npcParentSex));
    ReplaceAll(out, "{NPC_PAR_HE}",     SubjPronoun(rs.npcParentSex));
    ReplaceAll(out, "{NPC_PAR_HIM}",    ObjPronoun(rs.npcParentSex));
    ReplaceAll(out, "{NPC_PAR_HIS}",    PossPronoun(rs.npcParentSex));
    ReplaceAll(out, "{NPC_PAR}",        rs.npcParentRef);

    ReplaceAll(out, "{DOM_CRAFT}",   domCraft);
    ReplaceAll(out, "{A_DOM_JOB}",   WithArticle(domJob));
    ReplaceAll(out, "{DOM_JOB}",     domJob);
    ReplaceAll(out, "{DOM_HE}",      SubjPronoun(domInfo.sex));
    ReplaceAll(out, "{DOM_HIS}",     PossPronoun(domInfo.sex));
    ReplaceAll(out, "{DOM}",         domRef);
    ReplaceAll(out, "{NONDOM}",      nonDomRef);

    ReplaceAll(out, "{A_PA_JOB}",    WithArticle(paJob));
    ReplaceAll(out, "{A_PB_JOB}",    WithArticle(pbJob));
    ReplaceAll(out, "{PA_CRAFT}",    paCraft);
    ReplaceAll(out, "{PB_CRAFT}",    pbCraft);
    ReplaceAll(out, "{PA_JOB}",      paJob);
    ReplaceAll(out, "{PB_JOB}",      pbJob);

    ReplaceAll(out, "{P_HE_CAP}",    SubjPronounCap(focusSex));
    ReplaceAll(out, "{P_HE}",        SubjPronoun(focusSex));
    ReplaceAll(out, "{P_HIM}",       ObjPronoun(focusSex));
    ReplaceAll(out, "{P_HIS}",       PossPronoun(focusSex));

    ReplaceAll(out, "{PARENTS_CAP}", rs.parentsPairCap);
    ReplaceAll(out, "{PARENTS_VOC}", rs.parentsVoc);
    ReplaceAll(out, "{PARENTS}",     rs.parentsPair);
    ReplaceAll(out, "{FULL_TITLE}",  fullTitle);
    ReplaceAll(out, "{TITLE}",       nobleTitle.empty() ? "Citizen" : nobleTitle);
    ReplaceAll(out, "{CALLING}",     ownJob);
    ReplaceAll(out, "{ESTATE}",      estate);
    ReplaceAll(out, "{CLASS}",       className);
    ReplaceAll(out, "{A_JOB}",       WithArticle(ownJob));
    ReplaceAll(out, "{JOB}",         ownJob);
    ReplaceAll(out, "{ISLAND}",      isl);
    ReplaceAll(out, "{SIBLING}",     ctx.siblingName.empty() ? "my sibling" : ctx.siblingName);
    ReplaceAll(out, "{YOU}",         rs.youRef);
    ReplaceAll(out, "{PA}",          rs.paRef);
    ReplaceAll(out, "{PB}",          rs.pbRef);
    ReplaceAll(out, "{P}",           focusRef);
    return out;
}

struct LineCandidate {
    const char* tmpl;
    int         focusParent; // 0=none, 1=Parent A, 2=Parent B
};

// ============================================================================
// CHILD LINES BY PARENT PROFESSION (14 groups, 100% natural 1st-person DQB2!)
// ============================================================================
void AppendChildProfessionLines(ProfessionGroup g, int focusParentIdx, bool hasParents, std::vector<LineCandidate>& out) {
    auto add = [&](const char* raw) { out.push_back({ raw, focusParentIdx }); };

    switch (g) {
        case ProfessionGroup::Farmer:
            add("{P} let me water the sprouts today! I only splashed my boots a little bit.");
            add("Did you know earthworms are actually good for crops? {P} told me not to poke them!");
            add("I'm going to grow a cabbage bigger than {P}'s hat one day, just you wait!");
            add("{P} always smells like fresh soil and sunshine. I love helping out in the fields!");
            add("I tried planting a wooden block to see if a house tree would sprout, and {P} laughed so hard!");
            add("Whenever {P} harvests the crops, I race to carry the heaviest basket!");
            add("Do pumpkins have secret faces inside before we carve them? {P} wouldn't tell me!");
            break;

        case ProfessionGroup::Soldier:
            add("{P} taught me how to hold a stick like a proper sword! Hyah! Take that, slime!");
            add("When I grow up, I want to stand watch on the walls just like {P}!");
            add("I tried putting on {P}'s helmet earlier, and it slid right down over my nose!");
            add("{P} says a true defender protects the smallest folks first. Does that mean I guard the chickens?");
            add("Halt! Who goes there? Hehe, {P} says I already have the loudest guard voice on {ISLAND}!");
            add("I tried to do twenty push-ups while {P} was training. I made it to three and rolled right over.");
            if (hasParents) add("If any mean monsters ever bother {PARENTS}, I'll bonk them right on the head!");
            break;

        case ProfessionGroup::Merchant:
            add("Psst! Want to trade two shiny pebbles for a piece of bread? {P} says I'm a natural!");
            add("{P} lets me stack goods on the counter, as long as I promise not to eat the stock!");
            add("How many Gratitude Hearts does a castle cost? {P} says a good home is priceless!");
            add("Step right up, {YOU}! Everything is half-price if you tell me a story. Those are {P}'s rules!");
            add("{P} always says a happy customer comes back twice, so I give everyone my biggest smile!");
            add("I keep my own treasure ledger just like {P}! Right now I own three seashells and one really neat twig.");
            add("When I open my own shop like {P}, I'm going to sell giant cakes and shiny swords!");
            break;

        case ProfessionGroup::Miner:
            add("{P} brought me back a sparkly rock from underground! Look how it twinkles!");
            add("Clink, clank! I'm practicing my pickaxe swing just like {P}!");
            add("{P} says the best ore always hides where nobody else bothers to dig.");
            add("Why do miners always shout 'Ooooh yeah!'? I tried it earlier and startled a slime!");
            add("I dug a super deep tunnel in the dirt... okay, it was only knee-deep, but {P} said it looked sturdy!");
            add("{P} has the strongest arms on {ISLAND}! I bet {P_HE} could lift a whole mountain!");
            if (hasParents) add("If I ever find a diamond in a cave, I'll craft crowns for {PARENTS}!");
            break;

        case ProfessionGroup::Bartender:
            add("{P} mixed me a special fizzy fruit juice today! No grown-up drinks allowed yet!");
            add("Everyone tells {P} their funniest stories at the counter, so I listen from behind a barrel!");
            add("I can balance two empty mugs on a tray without dropping them... mostly! {P} always catches them.");
            add("{P} says a warm tavern brings folks together faster than any bonfire.");
            add("One glass of fresh milk, shaken, not stirred! Hehe, {P} taught me how to polish a mug properly.");
            add("Why do grown-ups always laugh louder after visiting {P}'s counter?");
            add("When I'm tall enough to reach over the bar like {P}, I'll invent the tastiest drink on {ISLAND}!");
            break;

        case ProfessionGroup::Entertainer:
            add("Watch this spin! Ta-da! {P} taught me that move this morning!");
            add("La, la, la! {P} says that if you sing while you work, the whole town starts tapping its feet!");
            add("I wrote a song about you, {YOU}! It rhymes 'hammer' with 'glamour', and {P} helped with the chorus!");
            add("{P} makes everybody smile just by stepping onto the stage. I want to do that too!");
            add("One, two, three, hop! Oops, I tripped over my own boots! {P} says even pros stumble sometimes.");
            add("Every night feels like a festival once {P} starts performing!");
            add("Do you like my outfit? I asked {P} how to add extra sparkles!");
            break;

        case ProfessionGroup::Cleric:
            add("{P} says every single block we place with kindness blesses the whole island.");
            add("I tried to stay super quiet during {P}'s prayers, right up until my tummy rumbled out loud!");
            add("{P} taught me a little blessing for safe travels: may your hammer never miss, {YOU}!");
            add("Whenever someone scrapes a knee, {P} knows just the gentle words to help them smile again.");
            add("The chapel candles look like tiny captured stars when {P} lights them at dusk.");
            add("{P} says even monsters deserve a peaceful sunset... well, maybe not the ones nibbling our crops.");
            add("I helped {P} sweep the chapel steps today! Look how shiny they are!");
            break;

        case ProfessionGroup::Sailor:
            add("Ahoy, {YOU}! {P} says there are whole islands past the horizon that we haven't even seen yet!");
            add("I'm learning to tie sailor knots from {P}! Uh-oh... I accidentally tied my sleeves together.");
            add("{P} can smell a storm coming before a single cloud even shows up in the sky!");
            add("Land ho! Watch out for sea slimes! {P} lets me pretend to steer the ship's wheel!");
            if (hasParents) add("I want to sail all the way around the world with {PARENTS} one day!");
            add("{P} says the ocean sings at night if you listen closely from the pier.");
            add("Look, I folded a little paper boat! {P} checked it over and declared it seaworthy!");
            break;

        case ProfessionGroup::Royalty:
            add("{P} says a true ruler serves the people, so I hereby decree extra dessert for everyone!");
            add("I tried sitting on the big throne when {P} wasn't looking. My feet didn't even reach the floor!");
            add("If I ever wear a crown, my very first royal decree will be declaring you awesome, {YOU}!");
            add("{P} tells stories about grand kingdoms of old, and says {ISLAND} shines even brighter than them!");
            add("Do crowns get heavy? {P} makes wearing one look completely effortless.");
            add("When I practice speeches like {P}, even the chickens stop clucking to listen!");
            add("{P} taught me the proper royal wave. See? Nice and steady, with a big smile!");
            break;

        case ProfessionGroup::Partner:
            add("{P} says smashing stuff is half the fun, and building stuff is the other half!");
            add("Whoa, {P} is the coolest fighter ever! We even practiced our victory poses together!");
            add("{P} got super hungry earlier and finished a whole platter of food in three seconds flat!");
            add("When {P} and you team up, nobody on {ISLAND} stands a chance against the monsters!");
            add("{P} says I've got real fighting spirit! Whatever that means, it sounds awesome!");
            add("I tried copying {P}'s serious face in a puddle, and I ended up giggling instead!");
            add("{P} told me never to let anyone tell me what I can't do. I really like that rule!");
            break;

        case ProfessionGroup::Craftsman:
            add("{P} is always hammering or cooking up something amazing! The sparks look just like fireflies!");
            add("Mmm, whatever {P} is making smells so good that my tummy won't stop growling!");
            add("{P} says good craftsmanship takes patience, which is tough when I want to see it finished right now!");
            add("I helped {P} sort the tools by size! Well, mostly by which ones looked the coolest.");
            add("{P} let me make a tiny trinket. It came out a little lopsided, and {P_HE} still put it right on display!");
            add("Between {P}'s handiwork and your building skills, {ISLAND} has the finest gear in the world!");
            add("Once {P} teaches me all {P_HIS} crafting secrets, I'm going to be a master maker too!");
            break;

        case ProfessionGroup::Builder:
            add("Hey, {YOU}! Look, I stacked three blocks all by myself! Am I a real Builder like you yet?");
            add("{OTHER} says I've got your spark, {YOU}! When I grow up, let's build the biggest castle on {ISLAND}!");
            add("Everyone in town knows you're the legendary Builder, {YOU}! It makes me so proud to be your kid!");
            add("Wait until you see the blueprint I drew in the dirt for {PARENTS}! It has ten kitchens!");
            add("Can I borrow your hammer for just a second, {YOU}? I promise I won't smash {OTHER}'s favorite chair!");
            add("{OTHER} was telling me stories about how you first built this town, {YOU}. You're my hero!");
            add("Whenever I look in a puddle, {OTHER} laughs and says I got the best parts of both of you, {YOU}!");
            add("Don't work too late tonight, {YOU}! {OTHER} and I saved you a warm spot by the fire!");
            break;

        case ProfessionGroup::MonsterMagus:
            add("{P} may be a Magus, but {P_HE} would way rather grow cabbages than cast scary spells!");
            add("I tried wearing a floppy straw hat just like {P}'s, and I couldn't see where I was walking!");
            add("{P} showed me how to listen to tiny seedlings. {P_HE} says even a monster's hands can help life bloom!");
            add("Sometimes my eyes sparkle a tiny bit in the moonlight! {P} says that's my Magus side saying hello!");
            add("Folks are always surprised when they learn {P} is a Magus, until they see how gentle {P_HE} is with the crops!");
            add("{P} told me the real magic isn't destruction at all. It's growing food and caring for our neighbors!");
            add("I love walking through the fields with {P}! {P_HIS} big eye spots ripe sprouts faster than anyone!");
            break;

        case ProfessionGroup::MonsterAlly:
            add("{P} showed me how rich, happy soil can turn even barren mud into a green meadow!");
            add("Everyone in town loves {P}! {P_HE} proves that the kindest hearts come in all shapes and sizes.");
            add("I love playing near {P} while the flowers bloom! Everything grows brighter when {P_HE} is around!");
            add("{P} taught me to respect every sprout, pebble, and critter on {ISLAND}.");
            add("People say I inherited {P}'s green thumb and gentle spirit! That makes me really happy!");
            break;

        case ProfessionGroup::Villager:
        default:
            add("{P} says every single villager has a part to play in making {ISLAND} feel like home!");
            add("I love walking around town with {P} and checking out all the new rooms you built!");
            add("{P} told me what this place looked like before you arrived. It's so much livelier now!");
            add("We played hide-and-seek near the town bell, and {P} found me because I couldn't stop giggling!");
            add("{P} says our village is the coziest home in the whole wide world!");
            add("I helped {P} carry firewood today! Well, I only dropped half of it!");
            add("{P} always waves at everyone who walks by, so I wave twice as big!");
            break;
    }
}

// ============================================================================
// CHILD LINES BY PERSONALITY (All 16 Personalities! 100% 1st-person!)
// ============================================================================
void AppendChildPersonalityLines(Personality p, bool hasParents, std::vector<LineCandidate>& out) {
    auto add = [&](const char* raw) { out.push_back({ raw, 0 }); };

    switch (p) {
        case Personality::Curious:
            add("Hey, {YOU}! Why don't blocks blow away in the wind? Wait... some of them actually float?!");
            add("How many stars are in the sky over {ISLAND}? I got to forty-two and lost count!");
            add("What's inside your Builder's Bag? It looks way too small to hold a whole mountain of stone!");
            add("Do slimes sleep with their eyes open? I've been wondering about that all morning!");
            add("Ooh, what are you building next? Can I watch? What is that block made of?");
            if (hasParents) add("If {PARENTS} blink at the exact same time, do I turn invisible? I have to test that!");
            break;

        case Personality::Brave:
            add("Don't worry, {YOU}! If a giant monster shows up, I'll stand right in front and chase it off!");
            add("I'm not scared of the dark! Okay, maybe a tiny bit scared of ghosts, but I'll still bonk them!");
            add("I climbed the tallest stack of blocks I could find just to scout the horizon!");
            add("Give me a cypress stick and a sturdy shield, and I'm ready for a grand adventure!");
            if (hasParents) add("I promised {PARENTS} that I'd grow up strong enough to guard the whole town!");
            add("Monsters had better watch out, because I'm on patrol around {ISLAND} today!");
            break;

        case Personality::Shy:
            add("Oh! H-hi, {YOU}... I really like the house you made for us. It feels so safe.");
            if (hasParents) add("Um, did I do okay helping {NPC_PAR} today? I tried really hard not to get in {NPC_PAR_HIS} way.");
            add("Sometimes I just like sitting in a quiet corner, watching the clouds drift past {ISLAND}.");
            add("Eep! You startled me! Hehe, sorry, I'm still getting used to saying hello first.");
            if (hasParents) add("Thank you for building such a warm, safe home for our whole family, {YOU}.");
            add("I picked a tiny flower for you, {YOU}. Here, you can put it wherever you like!");
            break;

        case Personality::Mischievous:
            if (hasParents) add("Hehehe, I swapped {NPC_PAR}'s left and right boots this morning. Don't tell {NPC_PAR_HIM} it was me!");
            add("I bet you can't guess where I hid the extra loaf of bread! Hint: check behind the barrel!");
            add("If I stack three chests on top of each other, do you think anyone will notice?");
            add("Tag, you're it, {YOU}! Haha, too slow!");
            if (hasParents) add("{NPC_PAR} just gave me 'the look', and I swear I didn't touch the chickens this time!");
            add("Psst! Want to help me build a secret fort that nobody else knows about?");
            break;

        case Personality::Dreamy:
            add("Look at that cloud! It looks just like a flying whale carrying a tiny castle on its back!");
            add("Sometimes I imagine we're living inside a storybook and you're the legendary hero.");
            add("If I build a tower high enough, maybe I can shake hands with the moon!");
            add("Everything on {ISLAND} glows so golden right before sunset. It feels like pure magic.");
            if (hasParents) add("I had a dream last night that all the veggies in town threw a tea party for {PARENTS}.");
            add("I wonder what kind of person I'll become when I grow up... someone wonderful, I hope!");
            break;

        case Personality::Energetic:
            add("Zoom! I just ran three laps around the village, and I'm not even tired yet!");
            add("Hi, {YOU}! Bye, {YOU}! Wait, hi again! There's so much to do today!");
            add("Bounce, bounce, bounce! Watch how high I can jump off this step!");
            add("Come on, come on! Let's build ten houses before lunchtime!");
            if (hasParents) add("{NPC_PAR} says I have more pep than a whole litter of sabrecubs! And I'm just getting warmed up!");
            add("Whoa, every single minute on {ISLAND} is the best minute ever!");
            break;

        case Personality::Bookish:
            add("According to my careful observations, a tidy village raises morale by a hundred percent!");
            add("I've been studying your blueprints, {YOU}. Your symmetry is quite impressive!");
            if (hasParents) add("Did you know {PARENTS} walk past the town square about twelve times a day? I kept a tally!");
            add("I wrote down seventeen ideas to improve {ISLAND}. Item one: a bigger library!");
            add("If two logs of wood make a plank, how many planks does it take to build a whole ship?");
            add("I'm cataloging every single flower and mushroom I can spot around town!");
            break;

        case Personality::Gentle:
            add("I hope everyone in the village had a warm breakfast today! Nobody should work on an empty tummy.");
            add("Look how peaceful the little animals are when you build a cozy spot for them.");
            add("Are you resting enough, {YOU}? Even heroes need a soft bed and a warm cup of tea!");
            if (hasParents) add("I always make sure to give {NPC_PAR} a big hug and say thank you before bedtime.");
            add("When folks smile at each other in the square, it makes my whole heart feel sunny!");
            add("I left a little bit of food out for any tired travelers passing through {ISLAND}.");
            break;

        case Personality::Dramatic:
            add("Hark, {YOU}! Fate itself has brought me forth to admire your magnificent latest creation!");
            add("Behold! The wind howls, the sun blazes, and I have dropped my snack! Truly, a tragedy!");
            if (hasParents) add("One day, bards will sing grand tales of our family across all of {ISLAND}!");
            add("Stand back! I am about to perform the most legendary somersault in village history!");
            add("Aha! We meet again upon the grand stage of destiny, {YOU}! ...Got any snacks?");
            add("Mark my words: when I grow up, the very heavens will applaud!");
            break;

        case Personality::Cheeky:
            add("Nice hammer, {YOU}! Did you forge it yourself, or did you borrow it from a giant?");
            add("I'm already taller than I was five seconds ago! Okay, maybe I'm standing on my tiptoes.");
            if (hasParents) add("You know, grown-ups think they're in charge, but everybody knows I really run this family!");
            if (hasParents) add("If you build me a room, make sure it's fancier than {NPC_PAR}'s, just for bragging rights!");
            add("Not bad at all, {YOU}! Give me a few years and I'll be giving you building tips!");
            add("Wait, we have a legendary Builder right here and still no giant wooden slide? Priorities!");
            add("Whoa, {YOU}, bold move walking around with bedhead like that! Honestly, kind of iconic.");
            break;

        case Personality::Caring:
            add("Did you drink enough water today, {YOU}? Running around building all day is hard work!");
            add("I brought a spare bandage in my pocket just in case anybody trips over a rock!");
            if (hasParents) add("Whenever {NPC_PAR} looks tired, I make {NPC_PAR_HIM} sit down while I fetch a snack!");
            add("I like checking on the newest folks in town so nobody ever feels left out.");
            add("If your hands get sore from swinging that hammer, come take a breather with me, {YOU}!");
            add("A village is really just one big family looking out for each other, right?");
            break;

        case Personality::Proud:
            add("Look how neatly I stacked these sticks! When I do a job, I do it right the first time!");
            add("Just watch me, {YOU}! I'm going to be the very best at whatever I choose when I grow up!");
            if (hasParents) add("I come from the best family on {ISLAND}, so I've got high standards to live up to!");
            add("Hmph! A little rain won't stop me from finishing my chores today!");
            add("Everyone in town can count on me! I never leave a promise half-finished.");
            add("Pretty impressive form, huh, {YOU}? I practiced all morning!");
            break;

        case Personality::Goofy:
            add("Knock, knock! Who's there? Slime! Slime who? Slime glad you built this town, {YOU}! Hehehe!");
            add("I tried walking backwards all the way to the fields and bumped right into a scarecrow! I apologized to it!");
            add("Do you think chickens talk about us when we leave the barn? 'Bawk bawk, look at their funny hats!'");
            if (hasParents) add("I made a silly face so funny that {NPC_PAR} snorted milk right out of {NPC_PAR_HIS} nose!");
            add("Watch me wiggle my eyebrows like a caterpillar! Wait... can you even tell?");
            add("If a block falls in the woods and lands on a slime, does it bounce all the way to the moon?");
            add("I accidentally put my shirt on backwards today, so I'm telling everybody it's cutting-edge fashion!");
            break;

        case Personality::Diligent:
            add("I finished my morning chores early so I could get a head start on the afternoon ones!");
            add("Sweep the floor, stack the logs, water the sprouts! A neat checklist makes the whole day shine!");
            if (hasParents) add("{NPC_PAR} says steady work builds strong character, so I never cut corners!");
            add("Need help hauling anything, {YOU}? My arms might be small, but I'm a hard worker!");
            add("Every big town starts with lots of little jobs done carefully, one after another.");
            add("I polished my boots twice today! Ready for whatever {ISLAND} needs!");
            break;

        case Personality::Stoic:
            add("Hmm. Good weather today. Solid ground. Good day for getting things done, {YOU}.");
            add("I don't talk as much as the other kids, but I notice everything you build for us. Thank you.");
            if (hasParents) add("{NPC_PAR} says a calm head is worth ten loud voices. I try to remember that.");
            add("A good wall stands quiet and steady through any storm. I want to be like that.");
            add("No need to fuss over me, {YOU}. I'm doing just fine out here.");
            add("The breeze over {ISLAND} feels peaceful today. That's enough for me.");
            break;

        case Personality::Adventurous:
            add("Hey, {YOU}! What do you think is over that next ridge? Bet there's hidden treasure!");
            add("I packed a stick, an apple, and a handmade map! I'm ready for a grand expedition!");
            if (hasParents) add("As soon as {PARENTS} let me wander past the fence, I'm going to chart every hill on {ISLAND}!");
            add("I found a shiny beetle by the river earlier! Being an explorer is the coolest thing ever!");
            add("When I grow up, let's build a huge ship and discover a brand-new island together, {YOU}!");
            add("Every trail around town leads to a new secret if you look closely enough!");
            break;

        case Personality::Flamboyant:
            add("Well, hello there, darling! Are you ready to put a little sparkle into {ISLAND} today, {YOU}?");
            add("Oh, honey, no long faces allowed around me! Give me a big smile -- we've got a village to brighten up!");
            add("Truly? You built all of that by yourself, {YOU}? Oh, darling, it is positively fabulous!");
            add("When I grow up, I'm going to lead a grand parade across {ISLAND} so nobody ever forgets how to smile!");
            if (hasParents) add("{NPC_PAR} told me to tone down the flair a little, yet you simply can't hide star quality like mine!");
            add("Need a little oomph, {YOU}? Watch me strike my most dazzling hero pose! Ha-cha-cha!");
            break;

        case Personality::Fancy:
            add("Good day, {YOU}. One does so admire the splendid symmetry of the homes you've been building!");
            add("How positively exquisite! Might we arrange a spot of afternoon tea beside the garden later, {YOU}?");
            add("I always raise my pinky when drinking fresh milk. Proper etiquette starts young, you know!");
            if (hasParents) add("I told {NPC_PAR} our cottage really ought to have velvet drapes and a chandelier. Good taste runs in me!");
            add("The craftsmanship on {ISLAND} is becoming quite refined, {YOU}. Simply marvelous work!");
            add("Pardon me, {YOU}, would you mind not kicking up mud near my freshly brushed boots? Much obliged!");
            break;

        case Personality::Snobby:
            add("Hmph. I suppose your latest house is... passable, {YOU}. Naturally, I could have sketched the roofline cleaner.");
            add("My word, how terribly pedestrian. The other kids are playing in the mud while I contemplate finer things.");
            add("Oh, you brought a hammer? How quaint. Do let me know when you're ready for some truly elevated critiques.");
            if (hasParents) add("Honestly, {NPC_PAR} expects me to haul cabbages like a common turnip-hand! The sheer indignity!");
            add("I suppose you think you're quite the legendary Builder now, hm? ...Alright, fine, that roof actually looks decent.");
            add("Do try not to stare, {YOU}. Not everyone can carry themselves with my effortless poise.");
            add("Oh dear, {YOU}, are we truly wearing dirt stains as an accessory today? Fascinatingly bold choice.");
            add("If you're going to build a town, at least try not to make it look like a stack of clumsy crates, hm?");
            break;

        case Personality::Cranky:
            add("Tch! What do you want now, {YOU}? Quit sneaking up on folks like that!");
            add("Ugh, everybody on {ISLAND} is way too cheerful in the morning. It's giving me a headache!");
            add("Don't get the wrong idea -- I'm only hanging out near your buildings because the shade is decent.");
            if (hasParents) add("{NPC_PAR} keeps telling me to smile more. What's there to smile about? ...Okay, fine, the pie was pretty good.");
            add("Leave me alone, I'm busy! ...Wait, where are you going? I didn't say you had to leave right away!");
            add("Sheesh, you call that a tower? It looks crooked! ...Okay, maybe it's straight. Mind your own business!");
            add("Oi, {YOU}, you're breathing way too loud over here! Go swing your dumb hammer somewhere else!");
            add("Every time somebody says 'good morning' to me I lose three years off my patience. Beat it!");
            break;

        case Personality::Silly:
            add("I invented a brand-new magic greeting word, {YOU}: 'Kooloo-bloopy!' Don't steal it -- it brings ten years of lucky pies!");
            add("Psst! I'm pretty sure I'm actually a forest fairy disguised as a regular kid. Look closely and you can almost see the sparkles!");
            add("If I put a bucket on my head and spin around three times, do you think the slimes will crown me their ruler?");
            if (hasParents) add("I drew a map of {ISLAND} for {PARENTS}, except I drew every house shaped like a giant turnip. Very accurate!");
            add("Did you know clouds are just sheep that forgot how to land? That's a true fact I just made up!");
            add("Boing, boing! Look, {YOU}, I'm practicing fluent slime! 'Blorp-bloop' means 'hello, nice hammer!'");
            add("Emergency announcement, {YOU}! I declared Tuesday officially illegal -- today is now Second Pancake Day!");
            break;

        case Personality::Witty:
            add("Hey, {YOU}! I was going to tell you a joke about stone masonry, but I'm still building up to the punchline!");
            add("Why don't slimes ever win hide-and-seek on {ISLAND}? Because everyone spots them right away!");
            add("Wait -- if a carpenter drops a plank on a farm, does that count as a board meeting? Come on, {YOU}, that was gold!");
            if (hasParents) add("{NPC_PAR} says I tell way too many puns, so I told {NPC_PAR_HIM} that's un-brie-lievable -- even without cheese!");
            add("What do you call a monster who steals cabbages? A real stalk-er! Thank you, thank you, I'm here all week!");
            add("Honestly, {YOU}, your building skills really hit the nail on the head! Sorry, I just can't help myself.");
            break;

        case Personality::Hype:
            add("My friend!! Look at you out here making {ISLAND} ten times more legendary every single day, {YOU}!");
            add("Behold! A true masterclass of building stands right before me! How does it feel to be this awesome, {YOU}?");
            add("Never give up, {YOU}! If a mountain stands in our way, we'll turn it into the greatest castle in history!");
            if (hasParents) add("I told {PARENTS} we should name this whole town after me, then I realized -- we're ALL champions here!");
            add("I did fifty jumping jacks at sunrise and I am completely pumped to watch you build today, {YOU}!");
            add("Whenever things get tough, just remember: I believe in you one thousand percent, my friend!");
            break;

        case Personality::Eccentric:
            add("Oooooh! Hello there, {YOU}! Wait -- do you happen to have any shiny beetles or strange pebbles in your pockets?");
            add("Soaring news, {YOU}! I just spotted a slime sneezing behind the barn! That's front-page material for sure!");
            add("Hehehe... have you ever looked closely at a monster's whiskers? Monstrously lovely! Simply fascinating!");
            if (hasParents) add("{NPC_PAR} won't let me keep forty-seven glowing mushrooms under my pillow. Nobody understands a true collector!");
            add("Hold right there! That dirt on your boot is from the northern ridge, isn't it? What an incredible specimen!");
            add("Every pebble on {ISLAND} has a secret history, {YOU}, and I intend to catalog every single one!");
            break;

        case Personality::Sassy:
            add("Oh, look who finally showed up. Ready to grace us with your legendary hammer today, {YOU}?");
            add("Cute building, {YOU}. I'll give it a solid eight out of ten -- lose two points for not adding a throne for me.");
            add("Honestly, what would this whole island do without me keeping everyone in line? You're welcome, by the way.");
            if (hasParents) add("{NPC_PAR} tried to lecture me on chores today. Please -- I already finished twice as fast just to prove a point!");
            add("Don't give me that look, {YOU}! I'm only teasing because you're actually pretty cool. Don't let it go to your head.");
            add("Wait, you're still wearing those same boots? Bold choice, {YOU}. Still, somehow you pull it off.");
            add("Aw, did you actually comb your hair today, {YOU}, or did a windstorm help you out? Just curious!");
            break;

        case Personality::Bubbly:
            add("Hey, {YOU}! Your latest build is looking legit awesome -- like, way cooler than anything I expected!");
            add("Seriously, {ISLAND} went from gloomy mud to totally lush overnight. You're doing such a good job!");
            add("Wait, are we going to build a bathhouse next? Because a nice warm soak after chores would be, like, pure heaven!");
            if (hasParents) add("{NPC_PAR} keeps asking why I say 'like' so much! Grown-ups are, like, so serious sometimes, right {YOU}?");
            add("Look at that sunset over {ISLAND}! It's legit prettier than a painting!");
            add("Whoa, {YOU}, you put that whole wall up so fast! Like, seriously, teach me how to build like that!");
            break;

        case Personality::Overdramatic:
            add("Bwahahaha! Tremble before the supreme genius of {ISLAND} -- oh, hey {YOU}! Nice weather today, huh?");
            add("Mark my words, {YOU}! By sunset, my secret sandcastle technique will shake the very heavens!");
            add("Curse you, shoelace! Foiled by a treacherous knot once again! You haven't seen the last of me!");
            if (hasParents) add("Wait until {PARENTS} witness my ultimate, invincible, double-backflip cabbage harvest maneuver!");
            add("Behold my fearless stance! Even the mightiest monster would weep -- eek! Was that a bug?! Stay back!");
            add("Aha! You dare approach my fortress of crates, {YOU}? ...Alright, you can come in if you brought snacks.");
            add("Gasp! A single drop of rain has struck my forehead! Tell my story, {YOU} -- I am tragically drenched!");
            break;

        case Personality::Whimsical:
            add("This town gets bett-bett-better every time you swing that hammer, {YOU}! Pure building magic!");
            add("Look how the breeze dances over the tall grass! It's good fun-fun-fun just watching the leaves spin!");
            add("I feel wel-wel-welcome everywhere I wander on {ISLAND}. Every friendly face feels like a little lantern!");
            if (hasParents) add("When {PARENTS} laugh together in the yard, it sounds just like tiny silver bells ringing in the wind!");
            add("Riddle me this, {YOU}: what grows bigger the more you share it? A happy village, of course!");
            add("This whole island is smash-smash-smashing fun! May your boots stay light and your pockets full of blocks!");
            break;

        case Personality::Bully:
            add("Hah! Look at {YOU} stomping around with that goofy hammer! Did you build that shack with your eyes closed, dork?");
            add("Outta my way, {YOU}! You're blocking my sun and your face is ruining my afternoon!");
            add("Wait -- THAT crooked lump of mud is supposed to be a house?! A blind slime could stack blocks prettier than you!");
            if (hasParents) add("{NPC_PAR} told me to 'play nice' with the other kids. Hah! Not my fault everyone else on {ISLAND} is a total crybaby!");
            add("I already snagged the biggest slice of pie from the kitchen. Gonna cry about it, {YOU}? Too slow, loser!");
            add("Whoa, what happened to your hair today, {YOU}? Did you lose a fight with a thorny bush? Hahaha!");
            add("Quit staring at me like a lost sheep, {YOU}! Go hit a rock or something useful!");
            break;

        case Personality::Chaotic:
            add("Hey {YOU}, quick question -- if I glue forty torches to a chicken, does it evolve into a phoenix? Asking for science!");
            add("I licked a shiny blue rock behind the barn and now I can hear colors! Don't tell {PARENTS}, they're super boring about snacks!");
            add("The scarecrow winked at me twice this morning, so I winked back to assert total dominance over the cabbage patch!");
            if (hasParents) add("I told {NPC_PAR} I'm gonna adopt a giant troll as my pet when I grow up. You should've seen the panic!");
            add("Hey, {YOU}! Can we build a house with zero doors and seventeen trapdoors? Guests should have to EARN their dinner!");
            add("I tried teaching a wild slime to pay taxes today. It ate my left shoe. Honestly? Respect.");
            add("Psst! Wanna help me fill everybody's pockets with harmless mud frogs while they're napping? Come on, live a little!");
            break;

        case Personality::Lazy:
            add("Ugh... why do we have to walk everywhere on {ISLAND}? Can't you invent a bed with wheels, {YOU}?");
            add("I tried helping pull one weed earlier and nearly fainted from the sheer exhaustion. I need a four-hour recovery nap.");
            if (hasParents) add("{NPC_PAR} keeps asking what I want to be when I grow up. Easy -- a professional mattress tester!");
            add("Hey, {YOU}... if I lie really flat in the tall grass, do you think chores will forget I exist?");
            add("Standing up is wildly overrated, {YOU}. Gravity already wants us lying down -- why fight nature?");
            add("*Yaaawn*... I had something super important to tell you, {YOU}, then my brain went back to sleep halfway through.");
            add("Look at you sprinting around with that hammer. Just watching you is making my ankles sore!");
            break;

        case Personality::Rebel:
            add("Curfew? Chores? Rules? Hah! Good luck catching me before I climb the tallest roof on {ISLAND}, {YOU}!");
            add("Everybody's like 'sit up straight and be polite!' Boring! Let's go paint a giant skull on the barn instead!");
            if (hasParents) add("{NPC_PAR} tried grounding me for hopping the town fence. Joke's on {NPC_PAR_HIM} -- I already climbed out the window!");
            add("You're alright, {YOU} -- at least you smash stuff with a giant hammer instead of lecturing kids like some stuffy noble!");
            add("Bet I can jump off that roof and land without spilling a drop of soup! Hold my spoon and watch this!");
            add("Anyone picks on my friends on {ISLAND}, they answer to ME! ...No, I don't care how tall they are!");
            add("If some rule doesn't make sense, you're practically obligated to break it, right {YOU}?");
            break;

        default:
            add("Hi, {YOU}! Growing up on {ISLAND} is the best!");
            break;
    }
}

// ============================================================================
// ADULT LINES (Profession heritage + Mixed Calling + All 16 Personalities!)
// ============================================================================
void AppendAdultHeritageLines(ProfessionGroup g, int focusParentIdx, bool hasParents, std::vector<LineCandidate>& out) {
    auto add = [&](const char* raw) { out.push_back({ raw, focusParentIdx }); };

    switch (g) {
        case ProfessionGroup::Farmer:
            add("Growing up watching {P} tend the soil taught me patience. Even now as {A_JOB}, I still love the smell of a fresh harvest.");
            add("{P} always said strong roots make a strong village. I try to honor that every day as {A_JOB}!");
            add("You should see how proud {P} gets whenever I bring home fresh produce after a long day!");
            break;
        case ProfessionGroup::Soldier:
            add("Thanks to {P}'s drills when I was small, I still stand tall whether I'm working as {A_JOB} or defending {ISLAND}!");
            add("{P} taught me never to back down. Being a grown-up {JOB} takes its own kind of courage!");
            add("Every time I pass the town walls, I still remember trying on {P}'s oversized helmet as a kid.");
            break;
        case ProfessionGroup::Merchant:
            add("{P} taught me sharp business sense as soon as I could walk. Now I handle my work as {A_JOB} like a pro!");
            add("I still keep that old pebble ledger {P} laughed at when I was little. It reminds me where I started!");
            add("Between {P}'s eye for value and your building, {ISLAND} is truly booming!");
            break;
        case ProfessionGroup::Miner:
            add("Growing up with {P} gave me real grit. No task feels too heavy when you're raised by a miner!");
            add("{P} showed me there's treasure beneath the surface of everything. I carry that lesson into my work as {A_JOB}.");
            break;
        case ProfessionGroup::Bartender:
            add("Watching {P} bring everyone together taught me how to read a room, which is a huge help as {A_JOB}!");
            add("I finally get to swap stories over a mug with {P} as an equal! Funny how fast time flies.");
            break;
        case ProfessionGroup::Entertainer:
            add("{P} gave me a real sense of rhythm for life. I still hum {P_HIS} tunes while working as {A_JOB}!");
            add("Life on {ISLAND} is never dull when you're raised by a performer like {P}!");
            break;
        case ProfessionGroup::Cleric:
            add("{P}'s kindness still guides every choice I make now that I'm an adult {JOB}.");
            add("Whenever things get hectic, I remember {P}'s quiet evening prayers and take a deep breath.");
            break;
        case ProfessionGroup::Sailor:
            add("I still look out at the ocean the way {P} taught me, even when my work as {A_JOB} keeps my boots on dry land!");
            add("{P} says my sailor knots finally pass inspection now that I'm grown!");
            break;
        case ProfessionGroup::Royalty:
            add("{P} taught me that leadership means pitching in, so as {A_JOB}, I lead by example!");
            add("I may not wear a crown like {P}, but I take royal pride in every day's work!");
            break;
        case ProfessionGroup::Partner:
            add("Being raised by {P} means tackling every challenge head-on! No problem is too tough for me!");
            add("{P} still challenges me to arm-wrestling matches whenever we cross paths. I'm getting closer to winning!");
            break;
        case ProfessionGroup::Craftsman:
            add("{P}'s craftsmanship rubbed off on me. I take real pride in doing things right as {A_JOB}!");
            add("I still remember how proud {P} looked at my lopsided childhood projects. Look at me now!");
            break;
        case ProfessionGroup::Builder:
            add("Being your kid taught me that we can shape the whole world with our own two hands, {YOU}!");
            add("Look how tall I've gotten, {YOU}! {OTHER} says I've still got your stubborn Builder determination!");
            add("Even now as a grown-up {JOB}, I love seeing the town {PARENTS} raised me in!");
            add("Need a hand on your next big project, {YOU}? Having a legendary Builder for a parent gave me great instincts!");
            break;
        case ProfessionGroup::MonsterMagus:
            add("Growing up as {P}'s kid taught me never to judge anyone by how they look. {P_HE_CAP} has the biggest heart on {ISLAND}!");
            add("People sometimes ask what it's like having a Magus for a parent. Honestly? {P} is the gentlest mentor anyone could wish for!");
            add("I still carry {P}'s love for growing things into my life as {A_JOB}. Magic is really just caring enough to help life thrive.");
            break;
        case ProfessionGroup::MonsterAlly:
            add("{P} taught me to feel the rhythm of the land. Even as {A_JOB}, I stay close to nature!");
            add("Having {P} in our family showed the whole island how wonderful life is when humans and monsters live together!");
            break;
        default:
            add("Growing up with {P} on {ISLAND} made me who I am today. I'm proud to pull my weight as {A_JOB}!");
            if (hasParents) add("I hope I'm making {PARENTS} proud now that I'm all grown up!");
            break;
    }
}

void AppendAdultPersonalityLines(Personality p, bool hasParents, bool speakerIsStory, std::vector<LineCandidate>& out) {
    auto add = [&](const char* raw) { out.push_back({ raw, 0 }); };

    switch (p) {
        case Personality::Curious:
            add("Even as {A_JOB}, I still have a hundred questions about how your building magic works, {YOU}!");
            add("There's always something new to discover on {ISLAND}. My curiosity never fades one bit!");
            add("I've been experimenting with new ways to do my {JOB} work faster. Learning never really stops!");
            break;
        case Personality::Brave:
            add("I stand shoulder to shoulder with the finest folks on {ISLAND}!");
            add("Monsters, storms, giant building projects -- bring them on! I don't flinch!");
            if (hasParents) add("I promised {PARENTS} I'd protect our home, and I mean to keep that promise.");
            break;
        case Personality::Shy:
            if (!speakerIsStory) add("It's funny... I used to be so quiet as a kid, and now everyone trusts me as {A_JOB}!");
            add("I still prefer the peaceful corners of {ISLAND}, yet chatting with you always brightens my day, {YOU}.");
            add("I hope my work as {A_JOB} helps everyone feel safe and comfortable here.");
            break;
        case Personality::Mischievous:
            if (hasParents) add("Okay, I'm a respectable adult {JOB} now... mostly. I still might slip a toy slime into {NPC_PAR}'s pocket.");
            if (!speakerIsStory) add("Growing up just means I pull off much smarter pranks. Don't give me that look, {YOU}!");
            add("Hard work all morning, and a little harmless trouble all evening -- that's how I keep life lively!");
            break;
        case Personality::Dreamy:
            add("I still watch the clouds drift over {ISLAND} between shifts as {A_JOB}. Some wonders never fade.");
            if (!speakerIsStory) add("Every building you raise feels like one of my childhood daydreams come to life, {YOU}.");
            add("It makes me happy knowing future generations will grow up under these same starry skies.");
            break;
        case Personality::Energetic:
            add("Working as {A_JOB} just means I can get twice as much done before noon! Let's go!");
            add("I've still got plenty of energy to burn! Need a hand hauling blocks, {YOU}? Just say the word!");
            add("Every day on {ISLAND} is a new personal record waiting to happen!");
            break;
        case Personality::Bookish:
            if (!speakerIsStory) add("I've turned my childhood notes into a proper handbook for {JOB} work on {ISLAND}!");
            else add("I've been keeping a careful handbook on how to make {JOB} work even smoother on {ISLAND}!");
            if (hasParents) add("Studying how {PARENTS} worked really paid off. My routine as {A_JOB} runs like clockwork.");
            add("Have you considered building an archive, {YOU}? Our village history deserves to be written down!");
            break;
        case Personality::Gentle:
            add("Looking after our neighbors as {A_JOB} is the best feeling in the world.");
            add("Make sure you're eating well, {YOU}! I'm always happy to share a warm meal and a kind word.");
            if (hasParents) add("Seeing {PARENTS} and all our neighbors smiling together is all the reward I could ever ask for.");
            break;
        case Personality::Dramatic:
            if (!speakerIsStory) add("Behold! My childhood training is complete, and I now stand as {ISLAND}'s most dashing {JOB}!");
            else add("Behold! With me serving as {A_JOB}, {ISLAND} is guaranteed high drama and glory!");
            add("Every swing, every step, every grand triumph -- truly, this is my finest act yet!");
            add("Fear not, {YOU}! With me on the scene, ordinary simply won't stand a chance!");
            break;
        case Personality::Cheeky:
            if (!speakerIsStory) add("See? I told you I'd grow up faster than you expected! I'm looking pretty sharp as {A_JOB}, right?");
            else add("Pretty sharp work out here as {A_JOB}, huh, {YOU}? Try keeping up!");
            if (hasParents) add("Don't tell {NPC_PAR}, but I think I might actually be getting even better at this than {NPC_PAR_HE} was!");
            add("I'm still waiting on that giant town slide, {YOU}. Adults like having fun too, you know!");
            break;
        case Personality::Caring:
            if (!speakerIsStory) add("Now that I'm grown, I try to look out for the younger kids the way everyone looked out for me.");
            else add("Seeing all the younger folks running around {ISLAND} makes me want to look out for every single one of them!");
            add("You work harder than anyone on {ISLAND}, {YOU}. Promise me you'll take a proper rest tonight!");
            add("Whether I'm working as {A_JOB} or just listening to a friend, helping folks is what makes my day.");
            break;
        case Personality::Proud:
            add("I put my whole heart into being {A_JOB}. Nothing leaves my hands unless it's work I can stand behind!");
            add("Watch closely, {YOU} -- I intend to set the gold standard for every {JOB} on {ISLAND}!");
            if (hasParents) add("I want {PARENTS} to beam with pride whenever folks talk about my work in town.");
            break;
        case Personality::Goofy:
            add("Everyone expects grown-ups to be super serious, so I make sure to tell at least three terrible puns a day!");
            add("Being {A_JOB} is great, though I still tripped over a bucket twice before breakfast. Classic me!");
            add("A good laugh fixes almost anything, {YOU} -- well, that and a sturdy hammer!");
            break;
        case Personality::Diligent:
            add("Up at dawn, tools sharpened, chores lined up! Being {A_JOB} suits me down to the ground.");
            add("There's nothing more satisfying than looking back at a full day's honest work on {ISLAND}.");
            add("Whenever you plan a big build, {YOU}, count me in for the heavy lifting.");
            break;
        case Personality::Stoic:
            add("Actions speak louder than speeches. I do my duty as {A_JOB} and keep {ISLAND} running steady.");
            add("It's a quiet, honest life out here. I wouldn't trade it for all the gold in the kingdom.");
            add("You've built something lasting here, {YOU}. You have my respect.");
            break;
        case Personality::Adventurous:
            add("Even with my {JOB} duties here on {ISLAND}, my boots are always itching for a fresh trail!");
            add("Whenever you head out to explore uncharted ridges, {YOU}, bring back stories for me!");
            add("There's a big wide world out past the sea, and I still dream of seeing every corner of it.");
            break;

        case Personality::Flamboyant:
            add("Morning, darling! Are we ready to bring sunshine and laughter to every corner of {ISLAND} today?");
            add("Oh, honey, even honest work as {A_JOB} deserves a dash of pizzazz! A drab workday is simply unacceptable, {YOU}!");
            add("Truly? You came all this way just to chat with lil' old me? Oh, {YOU}, you absolute sweetheart!");
            add("Dust off those shoulders and flash me a dazzling smile, darling! We're here to keep the whole world smiling!");
            add("Watching you transform {ISLAND} is the most fabulous show in all the realm, honey! Ha-cha-cha!");
            break;

        case Personality::Fancy:
            add("Ah, how splendid to cross paths with you, {YOU}. One does so appreciate a settlement kept in immaculate taste!");
            add("As {A_JOB} of refined sensibilities, I insist upon elegance in every detail. Simply divine work today, dear!");
            add("Care to join me for a spot of afternoon tea later, {YOU}? Even a busy Builder deserves a bit of cultured leisure.");
            add("Good heavens, look how marvelously {ISLAND} has blossomed! Truly a triumph of grace and craftsmanship!");
            if (hasParents) add("I do hope {PARENTS} appreciate the poise I bring to this household. Quality always shows, you know!");
            break;

        case Personality::Snobby:
            add("Hmph. I suppose your latest project on {ISLAND} is... adequate, {YOU}. A touch rustic for my taste, naturally.");
            add("Honestly, working as {A_JOB} among such casual folk tests my patience -- yet someone has to uphold standards!");
            add("Oh, do stop beaming so proudly, {YOU}. Anyone with a magical hammer could stack blocks... well, mostly anyone.");
            add("My word, how pedestrian some settlements are -- thank goodness {ISLAND} has me to elevate the ambiance, hm?");
            add("I suppose I must grudgingly admit your handiwork isn't completely dreadful, {YOU}. High praise from me, mind you.");
            add("Please tell me you didn't design that roofline on purpose, {YOU}. My aesthetic sensibilities are weeping.");
            add("Honestly, I'd give you pointers on taste, {YOU}, yet I fear some concepts are simply too refined for a muddy boot.");
            break;

        case Personality::Cranky:
            add("Tch! What is it now, {YOU}? Can't {A_JOB} get five minutes of peace around here?");
            add("Quit grinning at me like that! Just because {ISLAND} is looking decent doesn't mean I'm getting soft!");
            add("Don't go getting the wrong idea -- I only fix things up around town because nobody else does it right.");
            add("Yeah, yeah, nice hammer, big deal! ...Wait, you actually patched that drafty roof? Hmph. Fine. Thanks, I guess.");
            add("Ugh, all this neighborly chitchat wears me out! Go bother somebody cheerful, {YOU}! ...Wait, got any hot food?");
            add("Oh joy, my favorite pest showed up right when I was finally enjoying some silence! Make it quick, {YOU}!");
            add("If one more villager sings while sweeping outside my door at dawn, I'm chucking their broom into the sea!");
            break;

        case Personality::Silly:
            add("Big news, {YOU} -- I officially promoted the town scarecrow to Vice-Mayor of {ISLAND}! He's a very good listener!");
            add("People say grown-up {JOB}s are supposed to be serious, so I wore mismatched socks on purpose today!");
            add("Quick, make a wish on a cabbage! No particular reason -- I just think cabbages don't get enough magical credit, {YOU}!");
            add("If you spin around twice before placing a block, does it become ten percent luckier? I'm pretty sure the answer is yes!");
            add("I practiced chatting with a chicken for ten minutes this morning, and I'm fairly certain it offered me a trade deal!");
            add("Just between us, {YOU}, I'm 80 percent sure my left boot is haunted by a very polite ghost!");
            break;

        case Personality::Witty:
            add("Hey, {YOU}! Being {A_JOB} has its ups and downs -- mostly whenever I have to climb a ladder!");
            add("I tried writing a book about {ISLAND}'s sea breeze, but it turned out to be just a rough draft! Come on, give me a chuckle, {YOU}!");
            add("You know why everyone loves a Builder? Because you always know how to construct a good conversation!");
            add("Someone asked if I'm really cut out for life on {ISLAND}. I told them, 'Are you kidding? I'm block-solid!'");
            add("Nothing beats honest work as {A_JOB} -- except maybe landing a really terrible pun right before dinner, eh {YOU}?");
            break;

        case Personality::Hype:
            add("My friend! Look at {ISLAND} today -- every single corner is absolute perfection, {YOU}!");
            add("Magnificent! Watching you wield that hammer fires up my spirit like a volcano! Let's conquer today together!");
            add("As {ISLAND}'s proudest {JOB}, I salute your unstoppable greatness, {YOU}! Keep swinging for the fences!");
            add("Feel that breeze, my friend? That's the wind of victory cheering us on! Nothing can stop this village!");
            add("You're looking sharp today, {YOU}! Keep building, keep smiling, and never lose that dazzling spark!");
            break;

        case Personality::Eccentric:
            add("Oooooh! Welcome, welcome, {YOU}! Wait -- hold completely still! Was that a rare horned beetle on your collar?!");
            add("Soaring news from the {JOB} beat, {YOU}! Word on the wind says something wonderfully peculiar is brewing on {ISLAND}!");
            add("Hehehe... folks call me odd for cataloging every strange stone and monster footprint, yet someone has to appreciate the weird!");
            add("If you ever stumble across a glowing mushroom or a delightfully spooky trinket, bring it straight to me, {YOU}!");
            add("Magnificently peculiar weather today, wouldn't you agree? The clouds practically scream front-page scoop!");
            break;

        case Personality::Sassy:
            add("Well, look who graced us with a visit! Don't worry, {YOU}, I've been carrying this whole {JOB} shift effortlessly.");
            add("Oh please, don't look so surprised that I finished early. Pure competence runs in my blood, {YOU}.");
            add("Honestly, half the town would wander into a pond if I weren't around to keep them sharp. You're welcome!");
            add("Not half bad on that latest build, {YOU} -- I'll admit it, you've actually got real talent under that messy hair.");
            add("Need a reality check or a pep talk? Pick quick, {YOU}, I'm a busy {JOB} with high standards to maintain!");
            add("Bold outfit choice today, {YOU}. Very 'I wrestled a pile of dirt and called it a draw.' Love the confidence though!");
            break;

        case Personality::Bubbly:
            add("Hey, {YOU}! I'm, like, seriously impressed with how lush {ISLAND} is looking right now!");
            add("Being {A_JOB} is legit such a good time when everyone around town is this chill and helpful!");
            add("Not gonna lie, {YOU}, you're totally crushing the whole Builder thing! Everything you make looks awesome.");
            add("Phew, I worked so hard today I legit need a hot bath and a giant plate of food right now! You feel me, {YOU}?");
            add("Wait, did you just finish another building already? Like, wow -- you make it look way too easy!");
            break;

        case Personality::Overdramatic:
            add("Bwahahaha! Witness the unstoppable might of {ISLAND}'s supreme {JOB}! ...Oh, hey {YOU}! Nice day, huh?");
            add("Mark my words, {YOU}! Today's chores shall tremble before my legendary, earth-shattering technique!");
            add("Behold my master plan to sweep the courtyard in record time! ...Oops, tripped on the broom. You saw nothing!");
            add("Destiny itself holds its breath when you and I share the same square, {YOU}! Now watch my dramatic exit -- wait, I forgot my lunch!");
            add("Fools doubted my grand vision as {A_JOB}, yet soon all of {ISLAND} shall applaud! Wait... was that a slime? Eek!");
            add("Nooo! My sandwich landed butter-side down! Truly, {YOU}, no hero in history has suffered a darker tragedy!");
            break;

        case Personality::Whimsical:
            add("This village feels smash-smash-smashing every time you add another room, {YOU} -- pure builder magic!");
            add("Working as {A_JOB} feels like stepping right inside a storybook! Good fun-fun-fun from dawn till dusk!");
            add("Every season on {ISLAND} turns bett-bett-better than the last! Even the little sparrows seem to hum your name!");
            add("Listen close! That happy clatter around the square is the whole village singing 'thank you, {YOU}!'");
            add("Sturdy roofs, warm stew, and bright tomorrows -- we make-make-make a wonderful team out here!");
            break;

        case Personality::Bully:
            add("Oh great, it's {YOU}. Do you EVER wash those muddy boots, or is smelling like wet cabbage part of your whole Builder brand?");
            add("Seriously, {YOU}, you call that lopsided box a building?! If a mild breeze blows through {ISLAND}, half this town is toast!");
            add("Everybody praises you like you're royalty, yet I'm out here doing REAL work as {A_JOB} while you smash dirt all day. Pathetic!");
            add("What's with that dumb look on your face, {YOU}? Did you drop a stone block on your own head again? Hahaha!");
            add("Step aside, shrimp! I'm grabbing the best meal in the kitchen before you vacuum up all the leftovers like a starving slime!");
            add("Look, I'm not saying I hate living on {ISLAND}... I'm just saying you're annoying, your hair's ridiculous, and now beat it!");
            add("Aww, did I hurt your fragile Builder feelings, {YOU}? Go cry into your blueprint book about it!");
            break;

        case Personality::Chaotic:
            add("Good morning, {YOU}! I've had zero hours of sleep, three cups of suspicious moss tea, and I am ready to fight a mountain!");
            add("Don't ask why there's a frog in my pocket and a frying pan in my boot -- being {A_JOB} requires total tactical chaos!");
            add("Hear me out, {YOU}: what if we replace every bedroom floor on {ISLAND} with wrecking balls? Think of the morning adrenaline!");
            add("I had a twenty-minute staring contest with a wild dracky at sunrise. It blinked first. I am now legally leader of the sky.");
            add("Folks keep asking why I laugh randomly while working as {A_JOB}. Listen, if they heard the weird ideas in my head, they'd run!");
            add("Quick, {YOU} -- hide me behind a barrel! I accidentally challenged three chickens to a duel and they brought backup!");
            add("You ever just eat a mystery glowing mushroom on a dare and see the universe fold sideways? Anyway, lovely weather on {ISLAND}!");
            break;

        case Personality::Lazy:
            add("*Yaaawn*... oh, hey {YOU}. Talking takes a ton of lung power, so let's keep this under five words... wait, that was eighteen. I need a nap.");
            add("They assigned me as {A_JOB}, which feels personally cruel considering my spine is medically allergic to heavy lifting.");
            add("Watchin' you sprint around {ISLAND} swinging that giant hammer is genuinely exhausting ME, {YOU}. Sit down for ten minutes, will ya?");
            add("I finished one whole chore before noon today. Pretty sure that legally earns me a four-day nap vacation.");
            add("If anyone asks where I went, tell them I'm 'thoroughly testing the structural comfort of the beds' from under the blanket.");
            add("Why chase glory and greatness when lying horizontally in a patch of warm sunshine costs zero effort, {YOU}?");
            add("Honestly, my biggest dream on {ISLAND} is for you to build a dining hall right next to my bed so I never have to stand up twice.");
            break;

        case Personality::Rebel:
            add("Rules are just boring suggestions written by folks too scared to swing a hammer, right {YOU}?");
            add("Being {A_JOB} doesn't mean I'm gonna play nice for the stuck-up crowd! I do things MY way on {ISLAND}!");
            add("Somebody told me to 'tone down my attitude' this morning, so I kicked my boots up on the table and turned it up twice as loud!");
            add("Hey {YOU}, next time a monster raid rolls into town, save the biggest ugly brute for me -- I've got steam to blow off!");
            add("Look, I hate taking orders from pompous types... yet if YOU'VE got a wild, rule-breaking plan, I've got your back 100 percent!");
            add("Who decided houses have to look all neat and polite anyway? Tear up the playbook and build something crazy, {YOU}!");
            add("Yeah, I'm loud, stubborn, and allergic to curfews -- and {ISLAND} would be bored to tears without me!");
            break;

        default:
            break;
    }
}

// ============================================================================
// ELDER LINES (Both Parents + Monster Lore + All 16 Personalities!)
// ============================================================================
void AppendElderHeritageLines(ProfessionGroup g, int focusParentIdx, bool hasParents, std::vector<LineCandidate>& out) {
    auto add = [&](const char* raw) { out.push_back({ raw, focusParentIdx }); };

    switch (g) {
        case ProfessionGroup::Farmer:
            add("Hoho, my knees creak a bit now, yet I still remember {P} teaching me to plant my very first seed.");
            if (hasParents) add("Good soil, good neighbors, and good memories. {PARENTS_CAP} planted the finest life a soul could ask for.");
            break;
        case ProfessionGroup::Soldier:
            add("My hair has turned silver, {YOU}, yet I still stand straight the way {P} taught me all those years ago!");
            if (hasParents) add("A peaceful town where elders can sit in the sun is everything {PARENTS} fought to protect.");
            break;
        case ProfessionGroup::Merchant:
            add("After all these years, I can tell you {P} was right: the richest treasure on {ISLAND} is the friends we made.");
            add("Heh, I still remember trading pebbles as a wee kid! The best bargain I ever struck was calling {ISLAND} home.");
            break;
        case ProfessionGroup::Miner:
            add("Like {P} always said, steady swings move mountains. Look at the marvel we built together!");
            add("These old bones are as solid as iron ore. I certainly take after {P}, hoho!");
            break;
        case ProfessionGroup::Bartender:
            add("Pull up a stool, {YOU}! I've got stories going all the way back to {P}'s bustling counter days!");
            add("A warm drink and laughter with old friends -- {P} always knew the secret to a happy life.");
            break;
        case ProfessionGroup::Entertainer:
            add("My dancing days may be gentler now, yet {P}'s melodies still play right here in my heart.");
            add("Keep the music playing on {ISLAND}, {YOU}. Joy keeps a village young forever!");
            break;
        case ProfessionGroup::Cleric:
            add("May gentle winds bless your hammer, {YOU}, just as {P} used to pray over our town.");
            if (hasParents) add("Looking back on a full life raised by {PARENTS}, my heart is overflowing with gratitude.");
            break;
        case ProfessionGroup::Sailor:
            add("I've watched a hundred tides roll onto {ISLAND}, remembering {P}'s tales of the wide blue sea.");
            add("No harbor in all the world beats coming home to the place where you grew up.");
            break;
        case ProfessionGroup::Royalty:
            add("{P} taught me that true nobility is kindness, and judging by this town, you've crowned us all with joy!");
            add("Looking out over {ISLAND} in my golden years feels grander than any throne room.");
            break;
        case ProfessionGroup::Partner:
            add("Hoho! Don't let the gray hair fool you. Anyone raised by {P} still packs a punch when it counts!");
            add("I still remember {P}'s big grin after every adventure. What a glorious life it's been!");
            break;
        case ProfessionGroup::Craftsman:
            add("The finest things take a lifetime to craft. {P} taught me that, and {ISLAND} is living proof!");
            add("Even in my elder years, I love admiring solid handiwork around town.");
            break;
        case ProfessionGroup::Builder:
            add("Hoho, can you believe your little kid has silver hair now, {YOU}? Look at everything we built together!");
            add("{PARENTS_CAP} gave me the brightest childhood anyone on {ISLAND} could ever dream of.");
            add("Every wall and rooftop in this village still reminds me of following behind your boots when I was tiny, {YOU}!");
            break;
        case ProfessionGroup::MonsterMagus:
            add("Hoho... all these years later, I still smile remembering {P} in that big straw hat, fussing over sprouts.");
            add("{P} proved to the whole valley that love and kindness matter far more than whether you're human or monster.");
            add("My old eyes still twinkle with a trace of {P}'s Magus wonder whenever the flowers bloom on {ISLAND}.");
            break;
        case ProfessionGroup::MonsterAlly:
            add("Even in my golden years, I still feel the blessing {P} gave this earth. Our fields have never looked greener!");
            add("{P} taught me to walk gently on the land, and I've carried that peace my whole life.");
            break;
        default:
            if (hasParents) add("It feels like just yesterday I was running around with {PARENTS}. How swiftly the seasons turn!");
            add("Watching {ISLAND} blossom from childhood right into my golden years has been pure magic.");
            break;
    }
}

void AppendElderPersonalityLines(Personality p, bool hasParents, std::vector<LineCandidate>& out) {
    auto add = [&](const char* raw) { out.push_back({ raw, 0 }); };

    switch (p) {
        case Personality::Curious:
            add("Even with silver hair, I'm still curious about what you're going to build next, {YOU}!");
            add("Never stop asking 'why?' That's my secret to staying young at heart!");
            break;
        case Personality::Brave:
            add("Gray hair doesn't mean I'm retired! Point me at any trouble and I'll give it a piece of my mind!");
            add("Courage grows deeper with age, {YOU}. Keep forging boldly ahead!");
            break;
        case Personality::Shy:
            add("You've always been so kind to me, from my very first day to my elder years. Thank you, truly.");
            add("A quiet bench, a warm breeze, and friendly faces -- I couldn't ask for a sweeter retirement.");
            break;
        case Personality::Mischievous:
            add("Heh heh, nobody suspects a sweet old elder when a fresh pie goes mysteriously missing!");
            add("You're never too old for a clever little prank, {YOU}. It keeps everyone on their toes!");
            break;
        case Personality::Dreamy:
            add("The clouds over {ISLAND} still look like castles to me... only now, we're actually living in one!");
            add("Every sunset feels like a gentle thank-you letter to everyone who built this place.");
            break;
        case Personality::Energetic:
            add("Who says elders have to slow down? I still beat half the youngsters to breakfast!");
            add("I'm still raring to go, {YOU}! My spirit has plenty of spark left!");
            break;
        case Personality::Bookish:
            if (hasParents) add("I've filled three whole journals with memories of {PARENTS} and our life on {ISLAND}!");
            add("Wisdom is really just curiosity that took good notes along the way.");
            break;
        case Personality::Gentle:
            add("Come sit a spell whenever you're weary, {YOU}. An old friend always has time to listen.");
            add("Kindness echoes across generations. Just look how much love fills this town today.");
            break;
        case Personality::Dramatic:
            add("Ah, the grand final act! My silver hair merely adds distinguished gravitas to my magnificent presence!");
            add("Gather round whenever you wish, {YOU} -- I have a lifetime of glorious tales ready to perform!");
            break;
        case Personality::Cheeky:
            add("Heh, I've earned the right to boss everyone around now. That's the best perk of being an elder!");
            add("I've still got a sharper wit than half the town, {YOU}! Try keeping up!");
            break;
        case Personality::Caring:
            add("I still love baking extra loaves for the young ones running around {ISLAND}. Watching them grow warms my soul.");
            add("Promise an old heart you'll look after yourself too, {YOU}. You mean the world to this village.");
            break;
        case Personality::Proud:
            add("I lived honestly, worked hard, and stood tall from start to finish. I wouldn't change a single day!");
            add("Our family name means something proud on {ISLAND}, and that fills these old bones with warmth.");
            break;
        case Personality::Goofy:
            add("Hoho! People think elders are supposed to be solemn, which makes my terrible jokes twice as surprising!");
            add("My knees pop louder than fireworks now, {YOU}! At least everyone hears me coming!");
            break;
        case Personality::Diligent:
            add("Even in retirement, I can't resist tidying up a crooked fence or sweeping the path before sunrise.");
            add("Steady hands and a patient heart -- that's how we turned {ISLAND} into paradise, {YOU}.");
            break;
        case Personality::Stoic:
            add("I've seen many sunrises over {ISLAND}, and each one has been worth living for.");
            add("Quiet days, strong roofs, and good neighbors. A soul can ask for nothing finer at the end of the road.");
            break;
        case Personality::Adventurous:
            add("My legs may have slowed down, yet my heart still leaps whenever a ship sails past {ISLAND}!");
            add("Tell the youngsters to keep exploring, {YOU}! The best stories are always waiting just beyond the hill.");
            break;

        case Personality::Flamboyant:
            add("Oh, darling, silver hair only makes me twice as dazzling! True showmanship never retires, honey -- Ha-cha-cha!");
            add("Look at this glorious, smiling town, {YOU}! My heart is bursting with fabulous pride in my golden years!");
            add("Come on now, darling, give this old showstopper a twirl! Keeping the world's smile alive is timeless!");
            break;

        case Personality::Fancy:
            add("Ah, one ages like a fine vintage, {YOU}. Nothing beats afternoon tea overlooking our refined estate!");
            add("My silver locks look positively regal, wouldn't you agree, dear? True elegance never fades one bit.");
            add("How marvelous to spend one's golden years surrounded by such exquisite craftsmanship on {ISLAND}.");
            break;

        case Personality::Snobby:
            add("Hmph. Even with silver hair, my taste remains leagues ahead of everyone else on {ISLAND}, naturally.");
            add("I suppose after all these years, {YOU}, you've finally earned my grudging admiration. Don't let it go to your head.");
            add("The youth today have zero refinement -- thank goodness I'm still here to critique their posture, hm?");
            break;

        case Personality::Cranky:
            add("Bah! My knees creak, the kids are too loud, and I still haven't got any peace! ...Quit grinning, {YOU}!");
            add("Don't go getting sappy on me just because I'm gray-haired! ...Still, thanks for building a solid roof over my head.");
            add("Tch! Get off my porch! ...Wait, did you bring warm soup? Well, get on my porch then, you knucklehead!");
            break;

        case Personality::Silly:
            add("Being a silver-haired elder means I can blame all my goofy jokes on ancient wisdom, {YOU}! Best perk ever!");
            add("Hoho! I still believe I'm a fairy in disguise -- just a slightly creakier fairy with great stories!");
            add("Never grow too old to make funny faces at passing slimes, {YOU}! That's my official elder advice!");
            break;

        case Personality::Witty:
            add("Heh, I've reached the age where my knees make more snap-crackle-pop noises than a bonfire, {YOU}!");
            add("People ask how I stayed sharp into my elder years. Easy -- a steady daily diet of terrible puns!");
            add("I'd share a joke about getting old, {YOU}, except I forgot the punchline! ...Just kidding, still got it!");
            break;

        case Personality::Hype:
            add("My friend! Silver hair can't dim this unstoppable fire for one second, {YOU}!");
            add("Magnificent! Watching generations rise on {ISLAND} has been the greatest victory of my entire life!");
            add("Keep charging forward, you absolute legend! This old cheerleader is rooting for you always!");
            break;

        case Personality::Eccentric:
            add("Oooooh! Still collecting rare pebbles and juicy island scoops even in my golden years, {YOU}! Hehehe!");
            add("Soaring greetings, {YOU}! These old eyes can still spot a shiny beetle from forty paces away!");
            add("A lifetime of studying {ISLAND}'s glorious oddities, and I'm still discovering brand-new marvels!");
            break;

        case Personality::Sassy:
            add("Silver hair just means I've got decades of practice rolling my eyes at nonsense, {YOU}. Still sharp as ever.");
            add("Don't go treating me like fragile china, {YOU}! I'm still quicker than half the rookies in this town!");
            add("Alright, I'll admit it just once -- growing old on {ISLAND} with you around hasn't been half bad.");
            break;

        case Personality::Bubbly:
            add("Honestly, silver hair is, like, a really classy look on me! Feeling totally chill in my golden years, {YOU}!");
            add("Looking back on our whole life on {ISLAND}, fam? Legit the best ride anyone could ever ask for!");
            add("Just cozy tea, sweet grandkids, and zero stress over here -- life is still lush as, {YOU}!");
            break;

        case Personality::Overdramatic:
            add("Bwahahaha! Behold the final, most majestic chapter of my legendary saga! ...Ow, my lower back!");
            add("Mark my words, {YOU}! Even with silver hair, my dramatic flair remains unrivaled across {ISLAND}!");
            add("Gather round and tremble before my epic elder wisdom! ...Say, do you have any soft cookies?");
            break;

        case Personality::Whimsical:
            add("Slow-slow-slow turn the gentle years, and the stars over {ISLAND} still shine just as bright, {YOU}!");
            add("Silver hair like moonlight, a warm hearth like sunshine -- my golden years are sweet-sweet-sweet!");
            add("Come sit beside me a spell, {YOU}. An old soul loves watching your hammer keep the world blooming.");
            break;

        case Personality::Bully:
            add("Hah! Even with silver hair I could still out-roast every softie on {ISLAND} -- starting with your goofy haircut, {YOU}!");
            add("Listen up, pipsqueak! I've lived this long purely out of stubborn spite, and I'm not stopping until you fix that crooked porch!");
            add("Get off my lawn before I whack your shins with my cane, {YOU}! ...Hmph. Alright, fine, you weren't the WORST neighbor.");
            add("All these polite youngsters make me sick! Somebody's gotta keep telling folks the brutal truth around here!");
            break;

        case Personality::Chaotic:
            add("Hoho! Being an elder is the greatest scam ever, {YOU} -- I can do completely feral nonsense and everyone assumes it's ancient wisdom!");
            add("My knees creak like a haunted barn, yet my dream of wrestling a dragonlord with a wooden spoon remains immortal!");
            add("Fun confession, {YOU}: I hid seventeen pickled turnips inside the town walls back in my twenties. Good luck ever finding them!");
            add("Sometimes I stare intensely at passing clouds and whisper gibberish just to freak out the youngsters. Best hobby on {ISLAND}!");
            break;

        case Personality::Lazy:
            add("Finally -- my elder years! Nobody can guilt-trip me for taking six naps a day anymore. I have reached total paradise, {YOU}.");
            add("Folks think I'm deep in wise elder meditation on this bench. Nope -- I've been asleep with my eyes half-open since dawn.");
            add("My secret to a long, peaceful life on {ISLAND}? Never running when you can stroll, and never strolling when you can nap!");
            add("Ugh, I was gonna share priceless elder wisdom with you, {YOU}, then I got comfy and forgot the whole speech. Catch ya tomorrow.");
            break;

        case Personality::Rebel:
            add("Silver hair? Please -- I'm still the loudest troublemaker on {ISLAND}, just with way better excuses now, {YOU}!");
            add("Kids today are way too well-behaved! Somebody's gotta teach this next generation how to bend a dumb rule or two!");
            add("Never let anybody tame your fire, {YOU}! Stay loud, stay bold, and smash whatever ugly walls stand in your way!");
            add("Look how far this scrappy little rebel town has come, {YOU} -- we didn't follow a single boring rule and we built paradise!");
            break;

        default:
            break;
    }
}

// ============================================================================
// MIXED-PROFESSION DOMINANT CALLING LINES ("takes more after Mom vs Dad")
// ============================================================================
void AppendMixedCallingLines(const DialogueContext& ctx, const ResolvedSpeech& rs, std::vector<LineCandidate>& out) {
    if (!rs.hasParents) return;
    if (rs.pA.group == rs.pB.group) {
        if (ctx.lifeStage == 0 && !rs.isBuildersChild) {
            out.push_back({ "Both {PARENTS} are {PA_JOB_PLURAL}! Everybody calls us the best {PA_JOB} family on {ISLAND}!", 1 });
            out.push_back({ "Since {PARENTS} are both {PA_JOB_PLURAL}, I've been learning {PA_CRAFT} ever since I could walk!", 1 });
        }
        return;
    }

    const int dom = ctx.dominantParent; // 0=balanced, 1=A, 2=B

    if (rs.isBuildersChild) {
        // Builder + NPC parent with different callings!
        if (dom == rs.builderParentIdx) {
            if (ctx.lifeStage == 0) {
                out.push_back({ "I love watching {OTHER} with {OTHER_CRAFT}, but everybody says I take more after you, {YOU}!", rs.otherParentIdx });
                out.push_back({ "{OTHER} tries to teach me {OTHER_CRAFT}, yet I always end up sketching buildings like you, {YOU}!", rs.otherParentIdx });
            } else if (ctx.lifeStage == 1) {
                out.push_back({ "Folks say I inherited your creative spark more than {OTHER}'s {OTHER_CRAFT}, {YOU} -- and I think they're right!", rs.otherParentIdx });
            } else {
                out.push_back({ "Looking back, I definitely took after your bold Builder spirit, {YOU}, with a little bit of {OTHER}'s heart mixed in.", rs.otherParentIdx });
            }
        } else if (dom == rs.otherParentIdx) {
            if (ctx.lifeStage == 0) {
                out.push_back({ "You're amazing with a hammer, {YOU}, though I think I take more after {OTHER} -- I really love {OTHER_CRAFT}!", rs.otherParentIdx });
                out.push_back({ "I love your buildings, {YOU}, and when I grow up I want to be {A_OTHER_JOB} just like {OTHER}!", rs.otherParentIdx });
            } else if (ctx.lifeStage == 1) {
                out.push_back({ "I still admire your building every day, {YOU}, even though I followed {OTHER}'s footsteps into {OTHER_CRAFT}!", rs.otherParentIdx });
            } else {
                out.push_back({ "I followed {OTHER}'s path through life, yet your Builder grit stayed right beside me the whole way, {YOU}.", rs.otherParentIdx });
            }
        } else {
            if (ctx.lifeStage == 0) {
                out.push_back({ "I can't decide if I want to learn building from you or {OTHER_CRAFT} from {OTHER}... why not both?!", rs.otherParentIdx });
            } else if (ctx.lifeStage == 1) {
                out.push_back({ "Growing up between your building and {OTHER}'s {OTHER_CRAFT} gave me the best of both worlds, {YOU}!", rs.otherParentIdx });
            }
        }
    } else {
        // Two NPC parents with different professions!
        if (dom == 1 || dom == 2) {
            if (ctx.lifeStage == 0) {
                out.push_back({ "{NONDOM} is great at {NONDOM_CRAFT}, but I definitely take more after {DOM}! I love {DOM_CRAFT}!", dom });
                out.push_back({ "Everybody says I'm turning out just like {DOM}! When I grow up, I want to be {A_DOM_JOB} too!", dom });
            } else if (ctx.lifeStage == 1) {
                out.push_back({ "I learned plenty from {NONDOM} about {NONDOM_CRAFT}, though everyone can tell I took more after {DOM}!", dom });
                out.push_back({ "Folks around {ISLAND} always smile and say I inherited {DOM}'s knack for {DOM_CRAFT}!", dom });
            } else {
                out.push_back({ "I took after {DOM}'s calling my whole life, while keeping {NONDOM}'s gentle lessons close to my heart.", dom });
            }
        } else {
            if (ctx.lifeStage == 0) {
                out.push_back({ "{PA} teaches me {PA_CRAFT}, and {PB} teaches me {PB_CRAFT}. I'm learning twice as much!", 1 });
                out.push_back({ "Sometimes I can't decide if I want to be {A_PA_JOB} like {PA} or {A_PB_JOB} like {PB}... maybe both!", 1 });
            } else if (ctx.lifeStage == 1) {
                out.push_back({ "Growing up with {PA}'s {PA_CRAFT} and {PB}'s {PB_CRAFT} made me pretty well-rounded as {A_JOB}!", 1 });
            }
        }
    }
}

// Optional Gen-3+ Magus-lineage throwback lines (when neither direct parent is a monster, but a grandparent was Pastor Al!)
void AppendAncestralMonsterLines(const DialogueContext& ctx, const ResolvedSpeech& rs, std::vector<LineCandidate>& out) {
    if (rs.pA.isMonster || rs.pB.isMonster) return;
    if (ctx.monsterHeritage.find("Magus") == std::string::npos) return;
    if (ctx.lifeStage == 0) {
        out.push_back({ "Did you know my grandpa was a gentle Magus? Sometimes I think I inherited a tiny spark of his magic!", 0 });
    } else if (ctx.lifeStage == 1) {
        out.push_back({ "Carrying a trace of Pastor Al's gentle Magus lineage makes me feel right at home among {ISLAND}'s crops and blooms.", 0 });
    } else {
        out.push_back({ "Across all these generations, Pastor Al's gentle Magus spirit still lives on in our family on {ISLAND}.", 0 });
    }
}

// ============================================================================
// SOCIAL CLASS, NOBILITY & ROYALTY LINES (including Mixed-Class Heritage!)
// ============================================================================
void AppendSocialClassLines(const DialogueContext& ctx, const ResolvedSpeech& rs, std::vector<LineCandidate>& out) {
    auto add = [&](const char* raw) { out.push_back({ raw, 0 }); };
    const bool hasCustomTitle = !ctx.nobleTitle.empty();

    if (ctx.lifeStage == 0) {
        if (ctx.socialClass == SocialClass::Royalty) {
            add("Everybody bows when I walk past the plaza, even the chickens! Being royal is pretty neat, {YOU}!");
            add("I'm practicing my royal wave so I'll be ready to help lead {ESTATE} someday!");
        } else if (ctx.socialClass == SocialClass::Nobility) {
            add("One day I'll take care of our family's house in {ESTATE}! Do you think I need a fancier cape, {YOU}?");
            add("My family says nobility means looking after every single neighbor on {ISLAND} first!");
        } else if (ctx.socialClass == SocialClass::Knight) {
            add("I'm training like a proper knight's child! Watch my wooden-sword stance, {YOU}!");
        } else if (ctx.socialClass == SocialClass::Gentry) {
            add("Folks treat our household with so much respect. I want to earn it with hard work and kindness!");
        }
        // Mixed-class parents (e.g., Duke + Baker, or King + Farmer!)
        if (rs.hasParents && ctx.parentAClass != ctx.parentBClass) {
            const int hi = (std::max)(static_cast<int>(ctx.parentAClass), static_cast<int>(ctx.parentBClass));
            const int lo = (std::min)(static_cast<int>(ctx.parentAClass), static_cast<int>(ctx.parentBClass));
            if (hi >= static_cast<int>(SocialClass::Nobility) && lo <= static_cast<int>(SocialClass::Guild)) {
                add("Half of my family knows fancy court manners, and the other half knows honest village craft! I love both sides!");
                add("Growing up between noble halls and cozy village workshops teaches you the best of every world!");
            }
        }
        return;
    }

    switch (ctx.socialClass) {
        case SocialClass::Royalty:
            if (hasCustomTitle) {
                add("A crown is only as worthy as the people it shelters. As {TITLE} of {ESTATE}, I stand beside you, {YOU}!");
                add("The realm of {ESTATE} flourishes under your hammer! It is my honor to serve as {TITLE}.");
            } else {
                add("Royal duty begins with kindness to every builder, farmer, and child in {ISLAND}!");
            }
            break;

        case SocialClass::Nobility:
            if (hasCustomTitle) {
                add("I carry the title of {TITLE} of {ESTATE} with pride -- and I'll make sure our lands stay warm, safe, and welcoming!");
                add("Fancy titles don't mean forgetting the folks who built this town. As {TITLE}, my door is always open!");
                add("If {ESTATE} ever needs supplies, festivals, or sturdy walls, you can count on my house, {YOU}!");
            } else {
                add("Our noble house owes everything to your hard work, {YOU}. Let's keep {ESTATE} thriving!");
            }
            break;

        case SocialClass::Gentry:
            if (hasCustomTitle) {
                add("Being named {TITLE} of {ESTATE} is a true honor. I'll put my learning and judgment to good use!");
            }
            add("Steady stewardship keeps a growing settlement flourishing from season to season, {YOU}.");
            break;

        case SocialClass::Knight:
            if (hasCustomTitle) {
                add("On my honor as {TITLE}, no monster will cross into {ESTATE} while I still stand!");
            }
            add("Steel may guard the gate, {YOU}, yet it's your building that gives us something worth protecting!");
            break;

        case SocialClass::Guild:
            add("Mastery of a craft takes patience and pride. I'm glad my work as {A_JOB} helps {ISLAND} shine!");
            if (ctx.callingTitle.find("Baker") != std::string::npos || ctx.callingTitle.find("Chef") != std::string::npos) {
                add("Fresh bread is rising in the ovens right now! Nothing rallies a town like a warm loaf and a full tummy!");
            }
            break;

        case SocialClass::Commoner:
        default:
            if (ctx.callingTitle.find("Baker") != std::string::npos || ctx.callingTitle.find("Chef") != std::string::npos) {
                add("Stop by whenever you're hungry, {YOU}! My ovens stay hot for everyone working hard on {ISLAND}!");
                add("Flour on my nose, warm hearth at my back -- being {A_JOB} is the sweetest life there is!");
            } else if (!ctx.callingTitle.empty()) {
                add("Honest days as {A_JOB} make {ISLAND} feel like a real home, {YOU}!");
            }
            break;
    }

    if (ctx.lifeStage >= 1 && rs.hasParents && ctx.parentAClass != ctx.parentBClass) {
        add("My parents came from very different stations, and it taught me to respect every villager equally -- crown or apron alike!");
    }
}

// ============================================================================
// AUTHENTIC CANONICAL DQB2 STORY NPC VOICE BANK (All 28 Major Story NPCs!)
// Captures each character's true DQB2 dialect, slang, catchphrases & mannerisms!
// Only spoken by the original Story NPC (NOT by a Child Heir / Newcomer replacement!)
// ============================================================================
void AppendStoryVoiceLines(const DialogueContext& ctx, std::vector<LineCandidate>& out) {
    if (!ctx.speakerIsStory || ctx.isStoryNewcomer || ctx.isStoryHeir) return;
    auto add = [&](const char* raw) { out.push_back({ raw, 0 }); };

    switch (ctx.speakerCharType) {
        case 1: // MALROTH -- Blunt, fierce, hungry, ride-or-die monster-smasher!
            add("Oi, {YOU}! You build the fancy stuff, I'll smash anything ugly that gets in our way. Best team in the world, right?");
            add("Man, watching you hammer away makes me starving! Tell me somebody's grilling meat or roasting mushrooms around here!");
            add("Hah! All these folks fretting over rules and manners -- who cares?! As long as we're swinging side by side, nothing can stop us!");
            add("Hey, {YOU}... don't go running off into trouble without me, alright? You've got my back, and I've got yours.");
            if (ctx.storyAct == StoryAct::Furrowfield) {
                add("Who knew growing cabbages could be this satisfying? Still, if a monster crashes the harvest, I'm smashing it first!");
                add("That spoiled mud doesn't stand a chance against us, {YOU}. Let's turn this whole valley green!");
            } else if (ctx.storyAct == StoryAct::KhrumbulDun) {
                add("These mines are packed with ore, and everyone's pumped up! Ready to smash some rocks and monsters together, {YOU}?");
            } else if (ctx.storyAct == StoryAct::Moonbrooke) {
                add("I don't care what paranoid rumors float around war camps. I trust YOU, {YOU} -- always.");
            } else if (ctx.storyAct == StoryAct::Malhalla) {
                add("Never thought we'd be building an ark out of chaos. Whatever comes next... I'm glad it's you beside me, {YOU}.");
            } else if (ctx.storyAct == StoryAct::PostGame) {
                add("After everything we survived in Malhalla, watching our village live in peace feels unreal. We actually pulled it off, {YOU}!");
                add("No more dark prophecies hanging over us! Now our biggest adventure is seeing how wild this town can grow!");
            }
            break;

        case 2: // BONANZO -- Authentic DQB2 West Country / Furrowfield farmer ("Ooh arr!", "Geddon!", "en't", "Blimmin' 'eck")
            add("Ooh arr, this en't half bad, {YOU}! Me poor old back's still creakin', mind, yet {ISLAND}'s lookin' proper tidy!");
            add("Blimmin' 'eck, folks thought this old earth was done for afore you turned up. Proper job, {YOU} -- geddon!");
            add("Mind yer boots in the furrows, {YOU}! Took us half the mornin' to get them rows neat, an' I en't doin' 'em twice!");
            add("Hmph, these youngsters runnin' round all day wear me out just watchin' 'em... though I en't complainin'. Good to hear laughter again!");
            add("There en't no shortcut to a proper harvest, {YOU}. Good soil, steady hands, an' a sturdy roof overhead -- that's all a fella needs.");
            if (ctx.storyAct == StoryAct::Furrowfield) {
                add("Folks used to whisper the soil was dead for good. Look at them green shoots now, {YOU} -- blimmin' beautiful!");
            } else if (ctx.storyAct == StoryAct::PostGame) {
                add("Heh... from a barren muddy valley to a world saved by a Builder. I'm mighty proud to spend me peaceful days workin' these fields.");
            }
            break;

        case 4: // ROSIE -- Wholesome, earnest Furrowfield country-girl ("en't it?", "blimmin'", "proper", "..., will you?")
            add("Ooh, {YOU}! Look how green everything's gettin' -- en't it just the loveliest sight in the whole blimmin' world?!");
            add("Every time a brand-new sprout pops outta the earth, me heart does a proper little flip! Keep buildin' amazing things for us, will you?");
            add("Remember when it was all gloomy mud an' rotten dirt? Now even the breeze smells sweet! That were blimmin' great work, {YOU}!");
            add("Whenever someone's feelin' glum, I reckon a fresh cabbage an' a warm smile fixes 'em right up!");
            add("Don't you go workin' past sunset without eatin' proper, {YOU} -- promise me you'll look after yerself, will you?");
            if (ctx.storyAct == StoryAct::PostGame) {
                add("Blimmin' 'eck -- we really saved the whole wide world?! Heehee, I knew you could do it, {YOU}! Geddon!");
            }
            break;

        case 5: // CAPTAIN BROWNBEARD -- Boisterous high-seas pungeon master!
            add("Ahoy there, {YOU}! Speak o' the angel -- how's me favorite Builder farin' on this fine day across the Eleventy Seas?!");
            add("Har har! Need a hand haulin' timber? Shore thing, matey -- it's knot a problem for an old sea dog like me!");
            add("Shiver me timbers, {ISLAND} is turnin' into a real harbor o' dreams! We're havin' a whale of a time, har har!");
            add("Keep a weather eye on the horizon, matey! Whether it's calm tides or rough squalls, me ship's always ready to tide ye over!");
            add("By the briny deep, there's always another uncharted island waitin' past the waves! Say the word when yer ready to cast off!");
            if (ctx.storyAct == StoryAct::PostGame) {
                add("Har har! Fair winds on every sea in the world now, matey! The Eleventy Seas are ours to sail in peace!");
            }
            break;

        case 6: // PERRY -- Eager, cheerful rustic Furrowfield lad ("blimey!", "mate", "en't half bad", "cracking")
            add("Blimey, {YOU}! That latest build o' yours en't half bad -- in fact, it's downright crackin'!");
            add("Oi, mate! I've been workin' me socks off in the fields today! Gotta show old Bonanzo I can pull me weight proper!");
            add("I reckon {ISLAND}'s turnin' into the best spot anywhere! Never dreamed a lad like me would see crops this tall!");
            add("Need an extra pair o' hands, {YOU}? Say the word, mate -- I'm rarin' to help with whatever you're cookin' up next!");
            if (ctx.storyAct == StoryAct::PostGame) {
                add("Blimey, think back to how rough things looked at the start! Now look at us -- livin' in a bright, safe world with families o' our own!");
            }
            break;

        case 7: // WRIGLEY -- Slow, earthy, soil-punning giant friendly worm!
            add("Wriggle-wriggle! Oh, hello there, {YOU}! This soil's feelin' splendidly muddy today -- makes a worm wanna squirm with joy!");
            add("Nothin' beats a down-to-earth chat, eh {YOU}? Keep plantin' seeds an' I'll keep burrowin' till the whole valley blooms!");
            add("Mmm, smell that rich, oh-so-tasty humus! Folks used to scream at a giant earthworm, now they pat me straw hat! Wriggle-hee!");
            add("Take it nice an' steady, {YOU}! Even the slowest worm turns barren mud into a meadow one cozy squirm at a time!");
            add("If you ever find a patch of spoiled ground, just whistle for ol' Wrigley! I'll wiggle right over an' spruce it up!");
            break;

        case 14: // LULU -- Bossy, posh RP British "Empress of Lulutopia"!
            add("Ahem! Make yourself useful, {YOU}! Lulutopia doesn't run itself, and I expect first-class luxury at every turn!");
            add("Honestly, {YOU}! One would think my loyal subject could remember to build a royal snack parlor without being reminded!");
            add("Hmph! I must admit, {ISLAND} is finally looking faintly worthy of my magnificent presence. Keep up the splendid effort!");
            add("Scandalous! Somebody tracked mud near my favorite bench! Sort it out at once, {YOU} -- a queen has standards!");
            add("Oh, don't look so glum, {YOU}. Between us, you really are the finest Master Builder Lulutopia could ever ask for. Now fetch pie!");
            if (ctx.storyAct == StoryAct::PostGame) {
                add("Well, naturally we saved the entire universe! Now my glorious empire enters its golden age of triple statues and endless desserts!");
            }
            break;

        case 24: // SAFFRON -- Warm, boisterous hearth-mother & passionate baker/cook ("lovey", "darlin'", "pipin' hot")
            add("There you are, lovey! Don't tell me you've been swingin' that hammer on an empty tummy -- none o' that on my watch!");
            add("Ooh, darlin', wait till you smell what I'm whippin' up in the kitchen! Pipin' hot bread an' a proper bellyful for everyone!");
            add("A village marches on its stomach, {YOU}! You keep raisin' them cozy roofs, an' I'll keep the ovens roarin'!");
            add("Look at all these smilin' faces around the dinner table, lovey -- warms me heart faster than a blazing bonfire!");
            if (ctx.storyAct == StoryAct::PostGame) {
                add("A world at peace deserves a victory feast every single night, darlin'! Say the word an' I'll bake a cake taller than the clock tower!");
            }
            break;

        case 26: // LILLIAN -- Soft-spoken, gentle Furrowfield sweetheart (calls Saffron "Saffy"!)
            add("Oh my goodness, hello {YOU}! You've been working ever so hard today -- mind you don't forget to rest before dark, dear.");
            add("Saffy and I were just talking about how warm and safe {ISLAND} feels now. It's ever so lovely seeing folks smile again.");
            add("I just fluffed up the straw mattresses and swept the doorway. A soft bed makes even the toughest day feel better, don't you think?");
            add("Oh dear, did you scrape your knuckles building again? Come see me anytime if you need a soothing herb, {YOU}.");
            break;

        case 34: // PASTOR AL -- Reflective, pious, gentle Magus monster!
            add("Hoho... greetings, my dear friend {YOU}. Another day has dawned, and even an old Magus finds pure grace in a blooming field.");
            add("Watch how a single green shoot splits the hardest stone, {YOU}. Truly, creation holds a gentler power than destruction ever knew.");
            add("Sometimes I adjust this straw hat and marvel at how kindly these villagers treat an old monster like me. My heart overflows.");
            add("May gentle rains bless our fields and steady peace guard thy hammer, {YOU}. Every loaf shared is a quiet miracle.");
            if (ctx.storyAct == StoryAct::Furrowfield) {
                add("The Children of Hargon fear hope above all else. Every seed you plant weakens their shadow across this valley.");
            } else if (ctx.storyAct == StoryAct::PostGame) {
                add("Hoho... a peaceful sky above both humans and monsters. Truly, {YOU}, you have restored what I once feared lost forever.");
            }
            break;

        case 57: // BRITNEY -- Authentic DQB2 localization voice ("fam", "bruh", "legit", "lush as", "like, ...", "cray cray", "owned", "Haw haw haw!")
            add("Hey, fam! {ISLAND} is looking legit lush as right now -- way better than all that gross mud we started with.");
            add("I'll, like, keep standing guard and stuff, okay? If monsters get cray cray around here, they're totally getting owned.");
            add("I'm, like, getting rusty out here, {YOU}, and all this fighting is brutal on my skin. A nice hot bathhouse would be legit lush as!");
            add("Thanks for building all this cool stuff, {YOU} -- like, seriously! This whole town is legit straight fire now.");
            add("Haw haw haw! Bonanzo was grumbling at me again for calling him 'bruh.' Like, seriously, lighten up a little!");
            add("Like, wow... I didn't think farming could actually look this good. Try and keep up, fam -- I'm gonna harvest sooo much today!");
            if (ctx.storyAct == StoryAct::PostGame) {
                add("Like, seriously, we actually saved the whole world, fam? Total ownage! Monsters aren't even gonna dare mess with us now.");
            }
            break;

        case 59: // CLAYTON -- Humble, hesitant-yet-earnest Furrowfield tinkerer ("er, well...", "s'pose", "blimey")
            add("Er, well... hello there, {YOU}! I s'pose I used to doubt a fella like me could amount to much, yet workin' beside you changed everything.");
            add("Blimey, look at the joinery on your latest wall, {YOU}! Reckon I could study that technique an' try it on our workbenches!");
            add("I'm still gettin' used to folks countin' on me, er... yet it feels right nice helpin' {ISLAND} stand tall, y'know?");
            add("If any tools go squeaky or gates sag, just give me a shout, {YOU}. S'pose I'm gettin' halfway handy after all!");
            break;

        case 89: // MOLLY -- Tough-as-nails, sassy, worldly Skelketraz prison veteran!
            add("Listen here, kiddo! Twenty years runnin' the storeroom in Skelketraz taught me one thing -- never take warm sunshine for granted!");
            add("Heh, these softies complain about a few weeds? Try outsmartin' skeleton wardens for two decades, {YOU}! Still, I love this place.");
            add("You've got real grit, {YOU}, I'll give you that! Reminds me of a half-human silvapithecus pal I met once -- weird fella, heart of gold!");
            add("Don't give me that look, kiddo! This old gal's still got plenty of fight left if any troublemakers wander onto {ISLAND}!");
            break;

        case 105: // DEN -- Gruff old Khrumbul-Dun tavern ex-foreman ("mate", "old boozer", "proper graft")
            add("Eh, mate! Pull up a stool -- nothin' beats a cold pint after a long day o' proper graft, eh {YOU}?!");
            add("Back in me old mining days, we'd swing pickaxes till our arms fell off! Glad to see folks on {ISLAND} still got that fire!");
            add("Bloody marvelous job you've done with this town, mate! Even an old tavern regular like me can't help grinnin'!");
            add("Heh, Magrog's still pretendin' he doesn't care about anybody, the stubborn old goat. Give him a nudge for me, mate!");
            break;

        case 106: // MAGROG -- Gruff Khrumbul-Dun blacksmith with Suspiciously Specific Denial!
            add("Hmph! Don't go gettin' the wrong idea, {YOU}! It's NOT like I stayed up polishin' me anvil just to show off to anybody!");
            add("Listen up! I definitely DON'T care about fancy home-cooked meals or watchin' Babs dance on stage -- so quit askin'!!");
            add("Tch! Yeah, alright, yer buildin' work en't terrible... NOT that I was admirin' it or anything! Mind yer own business!");
            add("What?! No, I wasn't jealous of the other miners! I just think proper metalwork deserves respect, alright?! Hmph!");
            break;

        case 107: // SERGE -- Melancholic, refined, theatrical aesthete (pure Sylvando-adjacent flair!)
            add("Oh, darling {YOU}! Simply marvelous to see a soul who appreciates true beauty amidst all this dreadful dust!");
            add("A tragedy of the highest order -- my hair nearly lost its luster in the breeze! Still, your dazzling architecture lifts my spirits, dear!");
            add("Life without elegance, comfort, and a touch of glamour is barely living at all, darling! Do keep making {ISLAND} exquisite!");
            add("Oh, honey, the rough-and-tumble miners mean well, truly, yet someone must maintain a shred of sophistication around here!");
            break;

        case 110: // DOUGIE -- Burly, tearfully enthusiastic miner ("Muscles solve everything!", "Oh yeah! Feel the burn!")
            add("Oh yeah! Feel the burn, {YOU}! Seeing a town this strong brings a tear right to a miner's eye, mate!");
            add("Muscles solve everything -- well, muscles and a cracking good Builder like you, {YOU}! Me heart's practically bursting!");
            add("Don't mind me sniffling, mate -- it's just dust in me eyes! Dust and pure pride watching {ISLAND} come together!");
            add("Give me a pickaxe, a sturdy wall, and good pals like you, {YOU}, and there's nothing we can't dig through!");
            break;

        case 111: // BABS -- Warm, upbeat, resilient showgirl heart of Khrumbul-Dun
            add("Hey there, {YOU}! You're looking sharp as ever today! Let's keep everyone's spirits shining bright around {ISLAND}!");
            add("You've got the real magic touch, {YOU}! Give this place a little sparkle and the boys will work twice as hard!");
            add("Don't let anybody get down in the dumps on my watch! A bright smile and a warm drink fix just about everything.");
            add("Whenever the miners start dragging their feet, I just cheer them on from the counter and suddenly they're full of energy again!");
            break;

        case 116: // DIGBY -- Working-class British/Aussie mining boss ("Me pick's me best mate!", "Wot we need's...", "I'm knackered!")
            add("Blimey, mate! Look wot you've built wiv yer own two hands -- proper graft, that is!");
            add("Me pick's me best mate, yet I gotta admit, you swing that hammer near as hard as me lads dig! Keep it up, {YOU}!");
            add("I'm knackered and me froat's parched after all that diggin', mate! Do us a favour an' keep the drinks cold, yeah?");
            add("Get a move on, lads! There's good ore sumwhere abaht, an' wiv {YOU} buildin' beside us we'll strike it rich afore sundown!");
            break;

        case 217: // ORDELIA -- Eccentric subterranean lady who uses royal plural "We / Us / Our" & adores beards!
            add("Oh! We are ever so delighted to cross paths with you, {YOU}! Down among the damp marshrooms, we dreamed of sunlight like this!");
            add("We must confess, {YOU}... we do so admire a gentleman with a truly magnificent, distinguished beard. Splendid things, beards!");
            add("Does our hair look tidy? After so many years underground, we are still getting used to the lovely open sky above {ISLAND}!");
            add("We think you are a most wondrous Builder, {YOU}! Everyone here has been ever so kind to us since we came up to the surface!");
            break;

        case 256: // KING OF MOONBROOKE -- Regal, archaic, solemn-yet-warm monarch!
        case 561:
            add("Hark, good Builder! By the ancient banner of Moonbrooke, thy steadfast devotion doth inspire every soul in our realm!");
            add("Verily, {YOU}, a true sovereign measures wealth not in gold, but in the laughter and safety of the people!");
            add("Indeed, watching {ISLAND} flourish beneath thy hammer restores the noble pride of our kingdom tenfold!");
            if (ctx.storyAct == StoryAct::Moonbrooke) {
                add("Every stone laid upon our bastion pushes back the darkness of Hargon's legion. Stand firm, good Builder!");
            } else if (ctx.storyAct == StoryAct::PostGame) {
                add("Peace hath returned across every shore! A realm forged by hope and noble service shall endure for ages!");
            }
            break;

        case 257: // JEREMIAH -- Scholarly, archaic elder sage & chronicler!
            add("Ah, most intriguing, {YOU}! According to the ancient chronicles, few Builders in history matched thy tireless craft!");
            add("Let us ponder a moment... every brick thou layest upon {ISLAND} becomes a chapter worthy of our grand archives!");
            add("Splendidly done, young Builder! I have already inscribed thy latest triumph in my ledger for future generations to study!");
            break;

        case 258: // ESTHER -- Gentle, solemn, pious Moonbrooke nun!
            add("May the Goddess watch over thee, {YOU}. Peace be upon this hearth and every kindly hand that tends it.");
            add("Even in the coldest winter, a single candle of compassion warms the whole sanctuary. Thank thee for bringing light to {ISLAND}.");
            add("I offered a quiet prayer at dawn for thy safe travels and gentle rest, {YOU}.");
            break;

        case 261: // WARWICK -- Panicky, stuttering, overly dramatic noble knight!
            add("E-egads!! Don't sneak up behind a knight like that, {YOU}! Ahem! I mean -- naturally, I was merely testing my reflexes!");
            add("Good heavens, w-was that a monster rustling in the bushes?! Oh, just a chicken... Hah! Of course I knew it was a chicken!");
            add("Steady now! Under my keen strategic supervision, {ISLAND} shall remain utterly impregnable -- just please stay near the front!");
            break;

        case 262: // ZARA -- Gentle, steady Moonbrooke healer/soldier!
            add("Keep your bandages stocked and your spirits steady, {YOU}. A rested Builder is worth ten reckless swords!");
            add("Seeing folks laugh freely on {ISLAND} without fear of siege horns is the sweetest medicine I could ever ask for.");
            break;

        case 265: // HAYDIN -- Bold, earnest Moonbrooke front-line fighter!
            add("Point me at the biggest monster on the horizon, {YOU}! My blade is sharp and my boots are laced tight!");
            add("Moonbrooke grit never quits! Whether we're defending walls or raising new ones, I'm right beside you, {YOU}!");
            break;

        case 269: // ANESSA -- Strict, crisp British military commander!
            add("At attention, {YOU}. Tactical assessment of {ISLAND}: defenses solid, morale exemplary, craftsmanship commendable.");
            add("Discipline and preparation win wars -- and build lasting homes. Your logistical efficiency continues to impress, Builder.");
            add("Stand ready, {YOU}. Even in quiet seasons, a sharp perimeter keeps our citizens sleeping soundly.");
            if (ctx.storyAct == StoryAct::PostGame) {
                add("At ease, Builder. My sword finally rests in peace -- watching families thrive here is a finer victory than any battlefield.");
            }
            break;

        case 669: // GEROME -- Grizzled, steadfast veteran guard!
            add("Hmph... these old war-weary boots have marched across half the continent, {YOU}, yet {ISLAND} is the finest post I've ever held.");
            add("Keep the walls thick and the soup hot, Builder -- that's a veteran's recipe for surviving anything.");
            break;

        default:
            break;
    }
}

// ============================================================================
// STORY PROGRESSION & POST-GAME AWARE DIALOGUE (All 6 Acts + World Milestones!)
// ============================================================================
void AppendStoryActLines(const DialogueContext& ctx, std::vector<LineCandidate>& out) {
    auto add = [&](const char* raw) { out.push_back({ raw, 0 }); };

    // Universal Era-aware ambient lines (for children, adults, elders & story NPCs alike!)
    switch (ctx.storyAct) {
        case StoryAct::AwakeningIntro:
            add("It's wild how quiet this island is right now, {YOU}. I can't wait to see it fill up with homes and neighbors!");
            break;
        case StoryAct::Furrowfield:
            if (ctx.lifeStage == 0) {
                add("Everything used to be muddy and gray, and now we're growing real food! This feels like magic, {YOU}!");
            } else if (ctx.townPopulation >= 14) {
                add("Look how bustling Furrowfield has grown! From a handful of muddy tents to a thriving farming town -- all thanks to you, {YOU}!");
            } else {
                add("Day by day, the spoiled soil retreats and green life returns. You're really changing Furrowfield, {YOU}!");
            }
            break;
        case StoryAct::KhrumbulDun:
            if (ctx.lifeStage == 0) {
                add("I heard the miners are singing underground! Think we'll strike sparkling gold soon?");
            } else {
                add("Word travels fast -- our village can hear the bustle of the great mining revival all the way over here!");
            }
            break;
        case StoryAct::Moonbrooke:
            if (ctx.lifeStage == 0) {
                add("Everyone says a big battle is happening far away in the snow. I'm glad our village is safe and cozy!");
            } else {
                add("The northern winds feel tense lately. Let's keep our walls strong and look out for one another, {YOU}.");
            }
            break;
        case StoryAct::Malhalla:
            add("The sky feels strangely still, like the whole world is holding its breath. Come back safe, {YOU}!");
            break;
        case StoryAct::PostGame:
            if (ctx.lifeStage == 0) {
                add("Grown-ups keep talking about how you saved the whole world! That makes me want to grow up and do amazing things too!");
            } else if (ctx.lifeStage == 1) {
                add("Now that the dark days are behind us for good, we can focus on building a wonderful future for the next generation!");
                if (ctx.hasNobleHouses) {
                    add("With noble houses, master craftspeople, and peace on every horizon, {ISLAND} truly feels like a golden-age kingdom now!");
                }
            } else {
                add("To live long enough to see true peace return to every island... my heart is full, {YOU}.");
            }
            break;
        default:
            break;
    }

    // 3) Living world milestone lines (multi-generation families & noble houses!)
    if (ctx.maxGeneration >= 3 && ctx.lifeStage >= 1) {
        add("Can you believe we already have grandchildren running around {ISLAND}? Our village truly has deep roots now, {YOU}!");
    }
    if (ctx.hasNobleHouses && ctx.socialClass <= SocialClass::Guild && ctx.lifeStage >= 1) {
        add("Fancy titles and noble banners fluttering over {ISLAND}! Our little settlement has really come up in the world, {YOU}!");
    }
}

} // namespace

int GetCanonStoryPersonality(uint16_t charType) {
    switch (charType) {
        case 1:   return static_cast<int>(Personality::Brave);        // Malroth
        case 2:   return static_cast<int>(Personality::Diligent);     // Bonanzo
        case 4:   return static_cast<int>(Personality::Dreamy);       // Rosie
        case 5:   return static_cast<int>(Personality::Witty);        // Captain Brownbeard (Pungeon Master!)
        case 6:   return static_cast<int>(Personality::Energetic);    // Perry
        case 7:   return static_cast<int>(Personality::Silly);        // Wrigley (Earthworm punster!)
        case 14:  return static_cast<int>(Personality::Snobby);       // Lulu (Empress of Lulutopia!)
        case 24:  return static_cast<int>(Personality::Caring);       // Saffron
        case 26:  return static_cast<int>(Personality::Shy);          // Lillian
        case 34:  return static_cast<int>(Personality::Gentle);       // Pastor Al (Magus)
        case 57:  return static_cast<int>(Personality::Bubbly);       // Britney (Slang-happy gyaru warrior!)
        case 59:  return static_cast<int>(Personality::Bookish);      // Clayton
        case 89:  return static_cast<int>(Personality::Sassy);        // Molly (Tough Skelketraz veteran!)
        case 105: return static_cast<int>(Personality::Cranky);       // Den (Gruff old foreman)
        case 106: return static_cast<int>(Personality::Cranky);       // Magrog (Tsundere blacksmith!)
        case 107: return static_cast<int>(Personality::Flamboyant);   // Serge (Refined dramatic aesthete!)
        case 110: return static_cast<int>(Personality::Hype);         // Dougie (Tearfully passionate miner!)
        case 111: return static_cast<int>(Personality::Flamboyant);   // Babs (Glamorous showgirl barmaid!)
        case 116: return static_cast<int>(Personality::Hype);         // Digby ("OOOOH YEAH!" mining boss!)
        case 217: return static_cast<int>(Personality::Eccentric);    // Ordelia (Royal-plural beard admirer!)
        case 256:
        case 561: return static_cast<int>(Personality::Fancy);        // King of Moonbrooke
        case 257: return static_cast<int>(Personality::Bookish);      // Jeremiah
        case 258: return static_cast<int>(Personality::Caring);       // Esther
        case 261: return static_cast<int>(Personality::Overdramatic); // Warwick (Jumpy theatrical knight!)
        case 262: return static_cast<int>(Personality::Gentle);       // Zara
        case 265: return static_cast<int>(Personality::Brave);        // Haydin
        case 269: return static_cast<int>(Personality::Stoic);        // Anessa
        case 669: return static_cast<int>(Personality::Stoic);        // Gerome
        default:  return -1;
    }
}

const char* GetPersonalityName(Personality p) {
    switch (p) {
        case Personality::Curious:      return "Curious";
        case Personality::Brave:        return "Brave";
        case Personality::Shy:          return "Shy";
        case Personality::Mischievous:  return "Mischievous";
        case Personality::Dreamy:       return "Dreamy";
        case Personality::Energetic:    return "Energetic";
        case Personality::Bookish:      return "Bookish";
        case Personality::Gentle:       return "Gentle";
        case Personality::Dramatic:     return "Dramatic";
        case Personality::Cheeky:       return "Cheeky";
        case Personality::Caring:       return "Caring";
        case Personality::Proud:        return "Proud";
        case Personality::Goofy:        return "Goofy";
        case Personality::Diligent:     return "Diligent";
        case Personality::Stoic:        return "Stoic";
        case Personality::Adventurous:  return "Adventurous";
        case Personality::Flamboyant:   return "Flamboyant";
        case Personality::Fancy:        return "Fancy";
        case Personality::Snobby:       return "Snobby";
        case Personality::Cranky:       return "Cranky";
        case Personality::Silly:        return "Silly";
        case Personality::Witty:        return "Witty";
        case Personality::Hype:         return "Hype";
        case Personality::Eccentric:    return "Eccentric";
        case Personality::Sassy:        return "Sassy";
        case Personality::Bubbly:       return "Bubbly";
        case Personality::Overdramatic: return "Overdramatic";
        case Personality::Whimsical:    return "Whimsical";
        case Personality::Bully:        return "Bully";
        case Personality::Chaotic:      return "Chaotic";
        case Personality::Lazy:         return "Lazy";
        case Personality::Rebel:        return "Rebel";
        default:                        return "Cheerful";
    }
}

const char* GetPersonalityTagline(Personality p) {
    switch (p) {
        case Personality::Curious:      return "Always asking questions";
        case Personality::Brave:        return "Bold and fearless";
        case Personality::Shy:          return "Sweet and soft-spoken";
        case Personality::Mischievous:  return "Playful prankster";
        case Personality::Dreamy:       return "Head in the clouds";
        case Personality::Energetic:    return "Bursting with energy";
        case Personality::Bookish:      return "Studious and observant";
        case Personality::Gentle:       return "Warm and kind-hearted";
        case Personality::Dramatic:     return "Full of theatrical flair";
        case Personality::Cheeky:       return "Quick-witted and sassy";
        case Personality::Caring:       return "Always looking out for others";
        case Personality::Proud:        return "Confident and full of heart";
        case Personality::Goofy:        return "Silly and quick to laugh";
        case Personality::Diligent:     return "Hard-working and dependable";
        case Personality::Stoic:        return "Calm, steady, and grounded";
        case Personality::Adventurous:  return "Eager to explore the world";
        case Personality::Flamboyant:   return "Dazzling performer spreading smiles";
        case Personality::Fancy:        return "Refined, posh, and tea-loving";
        case Personality::Snobby:       return "Haughty critic with high standards";
        case Personality::Cranky:       return "Grumpy, blunt, and secretly soft";
        case Personality::Silly:        return "Bouncy, giggly, and wonderfully absurd";
        case Personality::Witty:        return "Sharp with puns and comedy";
        case Personality::Hype:         return "Booming, teeth-glinting motivator";
        case Personality::Eccentric:    return "Quirky collector with wild passions";
        case Personality::Sassy:        return "Razor-sharp wit and bold attitude";
        case Personality::Bubbly:       return "Trendy, upbeat, and slang-happy";
        case Personality::Overdramatic: return "Pose-striking melodramatic ham";
        case Personality::Whimsical:    return "Playful mystic speaking in triples";
        case Personality::Bully:        return "Blunt, rude trash-talker & menace";
        case Personality::Chaotic:      return "Unhinged, feral chaos gremlin";
        case Personality::Lazy:         return "Olympic-level napper & proud slacker";
        case Personality::Rebel:        return "Spunky, loud-mouthed rule-breaker";
        default:                        return "Friendly spirit";
    }
}

const char* GetSocialClassName(SocialClass c) {
    switch (c) {
        case SocialClass::Commoner: return "Commoner";
        case SocialClass::Guild:    return "Guild";
        case SocialClass::Knight:   return "Knightly Order";
        case SocialClass::Gentry:   return "Gentry";
        case SocialClass::Nobility: return "Nobility";
        case SocialClass::Royalty:  return "Royalty";
        default:                    return "Commoner";
    }
}

const char* GetSocialClassShortBadge(SocialClass c) {
    switch (c) {
        case SocialClass::Commoner: return "Commoner";
        case SocialClass::Guild:    return "Guild";
        case SocialClass::Knight:   return "Knight";
        case SocialClass::Gentry:   return "Gentry";
        case SocialClass::Nobility: return "Noble";
        case SocialClass::Royalty:  return "Royal";
        default:                    return "Commoner";
    }
}

const char* GetStoryActName(StoryAct act) {
    switch (act) {
        case StoryAct::AwakeningIntro: return "Isle of Awakening (Dawn)";
        case StoryAct::Furrowfield:    return "Furrowfield Revival";
        case StoryAct::KhrumbulDun:    return "Khrumbul-Dun Mines";
        case StoryAct::Moonbrooke:     return "Moonbrooke Bastion";
        case StoryAct::Malhalla:       return "Malhalla Finale";
        case StoryAct::PostGame:       return "Golden Age of Peace (Post-Game)";
        default:                       return "Furrowfield Revival";
    }
}

const char* GetStoryActSubtitle(StoryAct act) {
    switch (act) {
        case StoryAct::AwakeningIntro: return "Just starting out on the Isle of Awakening";
        case StoryAct::Furrowfield:    return "Restoring crops & hope in Furrowfield";
        case StoryAct::KhrumbulDun:    return "Reviving the mines & silver rush";
        case StoryAct::Moonbrooke:     return "Defending the northern kingdom";
        case StoryAct::Malhalla:       return "Final showdown & building the Ark";
        case StoryAct::PostGame:       return "The story is complete -- world at peace!";
        default:                       return "Village thriving day by day";
    }
}

SocialClass InferDefaultSocialClass(uint8_t jobId, uint16_t charType, const std::string& name) {
    if (jobId == 12 || charType == 256 || charType == 561) return SocialClass::Royalty; // King of Moonbrooke
    if (charType == 14 || name == "Lulu")                  return SocialClass::Nobility; // Self-Proclaimed Queen!
    if (charType == 1  || charType == 5  || charType == 57 ||
        charType == 261 || charType == 269 || charType == 669 ||
        jobId == 6 || jobId == 10 || jobId == 60 || jobId == 61 || jobId == 83) {
        return SocialClass::Knight;
    }
    if (charType == 34 || jobId == 58 || jobId == 79 || jobId == 56 || charType == 257) {
        return SocialClass::Gentry;
    }
    if (jobId == 5 || jobId == 9 || jobId == 11 || jobId == 13 || jobId == 14 || jobId == 49 || charType == 59) {
        return SocialClass::Guild;
    }
    return SocialClass::Commoner;
}

std::string FormatFullTitledName(const std::string& name, const std::string& nobleTitle, const std::string& estateName) {
    if (nobleTitle.empty()) return name;
    std::string out = nobleTitle + " " + name;
    if (!estateName.empty()) {
        out += " of " + estateName;
    }
    return out;
}

ProfessionGroup ClassifyJob(uint8_t jobId) {
    switch (jobId) {
        case 3: case 17: case 18: case 28: case 50:
            return ProfessionGroup::Farmer;
        case 6: case 10: case 60: case 61: case 83:
            return ProfessionGroup::Soldier;
        case 5:
            return ProfessionGroup::Merchant;
        case 4: case 82:
            return ProfessionGroup::Miner;
        case 8:
            return ProfessionGroup::Bartender;
        case 9: case 13: case 14:
            return ProfessionGroup::Entertainer;
        case 11:
            return ProfessionGroup::Cleric;
        case 58:
            return ProfessionGroup::MonsterMagus; // Pastor Al (Furrowfield Magus monster!)
        case 19:
            return ProfessionGroup::MonsterAlly;  // Wrigley
        case 7:
            return ProfessionGroup::Sailor;
        case 12:
            return ProfessionGroup::Royalty;
        case 16:
            return ProfessionGroup::Partner;
        case 49: case 81: case 84:
            return ProfessionGroup::Craftsman;
        case 250:
            return ProfessionGroup::Builder;
        default:
            return ProfessionGroup::Villager;
    }
}

ProfessionGroup ClassifyParentProfession(uint8_t jobId, uint16_t charType, const std::string& name) {
    if (charType == 34 || jobId == 58 || name == "Pastor Al") {
        return ProfessionGroup::MonsterMagus;
    }
    if (charType == 7 || jobId == 19 || name == "Wrigley" ||
        name.find("Slime") != std::string::npos || name.find("Golem") != std::string::npos ||
        name.find("Skeleton") != std::string::npos) {
        return ProfessionGroup::MonsterAlly;
    }
    return ClassifyJob(jobId);
}

const char* GetProfessionGroupLabel(ProfessionGroup g) {
    switch (g) {
        case ProfessionGroup::Farmer:       return "Farmer";
        case ProfessionGroup::Soldier:      return "Soldier";
        case ProfessionGroup::Merchant:     return "Merchant";
        case ProfessionGroup::Miner:        return "Miner";
        case ProfessionGroup::Bartender:    return "Bartender";
        case ProfessionGroup::Entertainer:  return "Performer";
        case ProfessionGroup::Cleric:       return "Cleric";
        case ProfessionGroup::Sailor:       return "Sailor";
        case ProfessionGroup::Royalty:      return "Royal";
        case ProfessionGroup::Partner:      return "Warrior";
        case ProfessionGroup::Craftsman:    return "Craftsman";
        case ProfessionGroup::Builder:      return "Builder";
        case ProfessionGroup::MonsterMagus: return "Magus";
        case ProfessionGroup::MonsterAlly:  return "Monster Ally";
        default:                            return "Villager";
    }
}

std::string GetSpokenJobNoun(uint8_t jobId, uint16_t charType) {
    if (charType == 34 || jobId == 58) return "Magus";
    if (charType == 7  || jobId == 19) return "earth spirit";
    switch (jobId) {
        case 3: case 17: case 18: case 28: case 50: return "farmer";
        case 4: case 82:                            return "miner";
        case 5:                                     return "merchant";
        case 6: case 61:                            return "soldier";
        case 10:                                    return "commander";
        case 60:                                    return "healer";
        case 83:                                    return "veteran guard";
        case 7:                                     return "sailor";
        case 8:                                     return "bartender";
        case 9:                                     return "dancer";
        case 11:                                    return "cleric";
        case 12:                                    return "ruler";
        case 13:                                    return "bard";
        case 14:                                    return "singer";
        case 16:                                    return "fighter";
        case 49:                                    return "blacksmith";
        case 56:                                    return "village elder";
        case 79:                                    return "sage";
        case 81:                                    return "cook";
        case 84:                                    return "angler";
        case 250:                                   return "Builder";
        default:                                    return "villager";
    }
}

uint8_t PickNativeMessageType(Personality p, uint8_t sex, int lifeStage) {
    if (lifeStage == 0) {
        switch (p) {
            case Personality::Energetic:
            case Personality::Mischievous:
            case Personality::Cheeky:
            case Personality::Dramatic:
            case Personality::Goofy:
            case Personality::Adventurous:
            case Personality::Flamboyant:
            case Personality::Silly:
            case Personality::Witty:
            case Personality::Hype:
            case Personality::Bubbly:
            case Personality::Overdramatic:
                return 83;
            default:
                return 87;
        }
    }
    if (lifeStage == 2) {
        return (sex == 1) ? 3 : 4;
    }
    if (sex == 1) {
        switch (p) {
            case Personality::Brave:
            case Personality::Dramatic:
            case Personality::Proud:
            case Personality::Adventurous:
            case Personality::Hype:
            case Personality::Overdramatic:
            case Personality::Cranky:
            case Personality::Bully:
            case Personality::Rebel:       return 64;
            case Personality::Bookish:
            case Personality::Gentle:
            case Personality::Caring:
            case Personality::Stoic:
            case Personality::Diligent:
            case Personality::Fancy:
            case Personality::Snobby:
            case Personality::Lazy:        return 3;
            case Personality::Cheeky:
            case Personality::Mischievous:
            case Personality::Goofy:
            case Personality::Flamboyant:
            case Personality::Silly:
            case Personality::Witty:
            case Personality::Eccentric:
            case Personality::Sassy:
            case Personality::Bubbly:
            case Personality::Whimsical:
            case Personality::Chaotic:     return 56;
            default:                       return 1;
        }
    }
    switch (p) {
        case Personality::Brave:
        case Personality::Dramatic:
        case Personality::Proud:
        case Personality::Adventurous:
        case Personality::Snobby:
        case Personality::Cranky:
        case Personality::Sassy:
        case Personality::Overdramatic:
        case Personality::Bully:
        case Personality::Rebel:        return 71;
        case Personality::Energetic:
        case Personality::Mischievous:
        case Personality::Goofy:
        case Personality::Cheeky:
        case Personality::Flamboyant:
        case Personality::Silly:
        case Personality::Witty:
        case Personality::Hype:
        case Personality::Bubbly:
        case Personality::Eccentric:
        case Personality::Chaotic:      return 60;
        case Personality::Gentle:
        case Personality::Shy:
        case Personality::Caring:
        case Personality::Diligent:
        case Personality::Fancy:
        case Personality::Whimsical:
        case Personality::Lazy:         return 72;
        default:                        return 4;
    }
}

void AppendStorySuccessionLines(const DialogueContext& ctx, const ResolvedSpeech& rs, std::vector<LineCandidate>& pool) {
    (void)rs;
    if (ctx.isStoryNewcomer) {
        pool.push_back({ "Hi there, {YOU}! I just moved here from {ORIGIN} after hearing {ISLAND} needed someone to help carry on {LEGACY_NAME}'s work!", 0 });
        pool.push_back({ "It's nice to meet you, {YOU}! I recently arrived from {ORIGIN} to start a new chapter and step into {LEGACY_NAME}'s old role.", 0 });
        pool.push_back({ "Coming all the way from {ORIGIN}, I can't believe how welcoming everyone on {ISLAND} is! I'll do my best to honor {LEGACY_NAME}'s memory.", 0 });
        pool.push_back({ "I'm still unpacking from {ORIGIN}, {YOU}! Everyone keeps telling me warm stories about {LEGACY_NAME} -- I hope I can live up to them!", 0 });
        pool.push_back({ "Leaving {ORIGIN} for {ISLAND} was the best decision I ever made. You can count on me to pitch in as {A_JOB}!", 0 });
    } else if (ctx.isStoryHeir && !ctx.storyRoleLegacy.empty()) {
        pool.push_back({ "Ever since {LEGACY_NAME} passed on, I've been giving my all to carry on their work here on {ISLAND}, {YOU}!", 0 });
        pool.push_back({ "Stepping into {LEGACY_NAME}'s shoes isn't easy, {YOU}, yet I'm proud to keep our family's legacy alive as {A_JOB}!", 0 });
        pool.push_back({ "I grew up watching {LEGACY_NAME} care for everyone on {ISLAND}. Now it's my turn to look after this town!", 0 });
        pool.push_back({ "Whenever I'm unsure what to do, {YOU}, I think about how {LEGACY_NAME} handled things -- and it always guides me right.", 0 });
    }
}

std::string PickDialogueLine(
    const DialogueContext& ctx,
    std::mt19937& rng,
    std::vector<uint32_t>& recentHashes) {

    const ResolvedSpeech rs = BuildResolvedSpeech(ctx, rng);

    std::vector<LineCandidate> storyVoicePool;
    std::vector<LineCandidate> personalityPool;
    std::vector<LineCandidate> moodTimePool;
    std::vector<LineCandidate> socialWorldPool;
    std::vector<LineCandidate> contextPool;
    storyVoicePool.reserve(24);
    personalityPool.reserve(16);
    moodTimePool.reserve(24);
    socialWorldPool.reserve(40);
    contextPool.reserve(48);

    AppendStoryVoiceLines(ctx, storyVoicePool);

    // Pull our vast living-world banks: Extra Story NPC voices, Daily Moods, Time-of-Day,
    // Deep Story Chapters, Island Regions, Builder Bond Depth, Partner/Child/Friend/Rival & Grief!
    {
        std::vector<const char*> extStory, extMoodTime, extSocialWorld;
        extStory.reserve(16);
        extMoodTime.reserve(24);
        extSocialWorld.reserve(40);
        AppendExpandedLivingDialogue(ctx, extStory, extMoodTime, extSocialWorld);
        for (const char* s : extStory)       storyVoicePool.push_back({ s, 0 });
        for (const char* s : extMoodTime)    moodTimePool.push_back({ s, 0 });
        for (const char* s : extSocialWorld) socialWorldPool.push_back({ s, 0 });
    }

    if (ctx.lifeStage == 0) {
        if (rs.hasParents) {
            AppendChildProfessionLines(rs.pA.group, 1, true, contextPool);
            if (rs.pB.group != rs.pA.group) {
                AppendChildProfessionLines(rs.pB.group, 2, true, contextPool);
            }
            AppendMixedCallingLines(ctx, rs, contextPool);
        }
        AppendAncestralMonsterLines(ctx, rs, contextPool);
        AppendSocialClassLines(ctx, rs, contextPool);
        AppendStoryActLines(ctx, contextPool);
        AppendChildPersonalityLines(ctx.personality, rs.hasParents, personalityPool);
    } else if (ctx.lifeStage == 1) {
        AppendStorySuccessionLines(ctx, rs, contextPool);
        if (rs.hasParents) {
            AppendAdultHeritageLines(rs.pA.group, 1, true, contextPool);
            if (rs.pB.group != rs.pA.group) {
                AppendAdultHeritageLines(rs.pB.group, 2, true, contextPool);
            }
            AppendMixedCallingLines(ctx, rs, contextPool);
        }
        AppendAncestralMonsterLines(ctx, rs, contextPool);
        AppendSocialClassLines(ctx, rs, contextPool);
        AppendStoryActLines(ctx, contextPool);
        AppendAdultPersonalityLines(ctx.personality, rs.hasParents, ctx.speakerIsStory && !ctx.isStoryNewcomer, personalityPool);
    } else {
        AppendStorySuccessionLines(ctx, rs, contextPool);
        if (rs.hasParents) {
            AppendElderHeritageLines(rs.pA.group, 1, true, contextPool);
            if (rs.pB.group != rs.pA.group) {
                AppendElderHeritageLines(rs.pB.group, 2, true, contextPool);
            }
            AppendMixedCallingLines(ctx, rs, contextPool);
        }
        AppendAncestralMonsterLines(ctx, rs, contextPool);
        AppendSocialClassLines(ctx, rs, contextPool);
        AppendStoryActLines(ctx, contextPool);
        AppendElderPersonalityLines(ctx.personality, rs.hasParents, personalityPool);
    }

    // Balance rich variety so NO villager feels looping or stale:
    // - Unreplaced Story NPCs: 46% canonical voice, 22% daily mood/time, 20% social/story/island, 12% personality/class
    // - Randomized / mod-born villagers: 32% personality voice, 28% daily mood/time, 22% social/story/island, 18% heritage/class
    std::uniform_int_distribution<int> rollPct(1, 100);
    const int rBucket = rollPct(rng);
    const std::vector<LineCandidate>* primary = nullptr;
    if (!storyVoicePool.empty()) {
        if (rBucket <= 46)      primary = &storyVoicePool;
        else if (rBucket <= 68) primary = &moodTimePool;
        else if (rBucket <= 88) primary = &socialWorldPool;
        else                    primary = &personalityPool;
    } else {
        if (rBucket <= 32)      primary = &personalityPool;
        else if (rBucket <= 60) primary = &moodTimePool;
        else if (rBucket <= 82) primary = &socialWorldPool;
        else                    primary = &contextPool;
    }

    auto pickFrom = [&](const std::vector<LineCandidate>& src, bool allowReset) -> const LineCandidate* {
        if (src.empty()) return nullptr;
        std::vector<size_t> fresh;
        fresh.reserve(src.size());
        for (size_t i = 0; i < src.size(); ++i) {
            uint32_t h = HashString(src[i].tmpl) ^ static_cast<uint32_t>(src[i].focusParent * 2654435761u);
            if (std::find(recentHashes.begin(), recentHashes.end(), h) == recentHashes.end()) {
                fresh.push_back(i);
            }
        }
        if (fresh.empty()) {
            if (!allowReset) return nullptr;
            recentHashes.clear();
            for (size_t i = 0; i < src.size(); ++i) fresh.push_back(i);
        }
        std::uniform_int_distribution<size_t> dist(0, fresh.size() - 1);
        return &src[fresh[dist(rng)]];
    };

    const LineCandidate* chosen = primary ? pickFrom(*primary, false) : nullptr;
    if (!chosen) {
        std::vector<LineCandidate> combined;
        combined.reserve(storyVoicePool.size() + personalityPool.size() + moodTimePool.size() + socialWorldPool.size() + contextPool.size());
        combined.insert(combined.end(), storyVoicePool.begin(), storyVoicePool.end());
        combined.insert(combined.end(), personalityPool.begin(), personalityPool.end());
        combined.insert(combined.end(), moodTimePool.begin(), moodTimePool.end());
        combined.insert(combined.end(), socialWorldPool.begin(), socialWorldPool.end());
        combined.insert(combined.end(), contextPool.begin(), contextPool.end());
        if (combined.empty()) {
            return FormatLine("Hello, {YOU}! What a wonderful day on {ISLAND}!", ctx, rs, 0);
        }
        chosen = pickFrom(combined, true);
        if (!chosen) {
            return FormatLine("Hello, {YOU}! What a wonderful day on {ISLAND}!", ctx, rs, 0);
        }
        uint32_t chosenHash = HashString(chosen->tmpl) ^ static_cast<uint32_t>(chosen->focusParent * 2654435761u);
        recentHashes.push_back(chosenHash);
        if (recentHashes.size() > 48) recentHashes.erase(recentHashes.begin());
        return FormatLine(chosen->tmpl, ctx, rs, chosen->focusParent);
    }

    uint32_t chosenHash = HashString(chosen->tmpl) ^ static_cast<uint32_t>(chosen->focusParent * 2654435761u);
    recentHashes.push_back(chosenHash);
    if (recentHashes.size() > 48) {
        recentHashes.erase(recentHashes.begin());
    }
    return FormatLine(chosen->tmpl, ctx, rs, chosen->focusParent);
}

std::string PickBirthGreeting(const DialogueContext& ctx, std::mt19937& rng) {
    const ResolvedSpeech rs = BuildResolvedSpeech(ctx, rng);
    const char* tmpl = "Hi, {PARENTS_VOC}! I'm so excited to be here on {ISLAND}!";
    switch (ctx.personality) {
        case Personality::Curious:
            tmpl = "Whoa, hi, {PARENTS_VOC}! What is this place? Everything on {ISLAND} looks so cool!";
            break;
        case Personality::Brave:
            tmpl = "Ta-da! I'm here! Don't worry, {PARENTS_VOC}, I've already got your backs!";
            break;
        case Personality::Shy:
            tmpl = "H-hello, {PARENTS_VOC}... this village feels really cozy and safe.";
            break;
        case Personality::Mischievous:
            tmpl = "Hehehe! Ready or not, {PARENTS_VOC}, here I come!";
            break;
        case Personality::Dreamy:
            tmpl = "Ooh, look at the sky over {ISLAND}... hi, {PARENTS_VOC}! It's so bright out here!";
            break;
        case Personality::Energetic:
            tmpl = "Woohoo! Hi, {PARENTS_VOC}! Let's go explore every corner of {ISLAND} right now!";
            break;
        case Personality::Bookish:
            tmpl = "Hello, {PARENTS_VOC}! {ISLAND} looks fascinating, and I already have so many questions!";
            break;
        case Personality::Gentle:
            tmpl = "Hi, {PARENTS_VOC}! I'm so happy to be part of our family on {ISLAND}!";
            break;
        case Personality::Dramatic:
            tmpl = "Behold! I have arrived at last to join {PARENTS} upon the grand stage of {ISLAND}!";
            break;
        case Personality::Cheeky:
            tmpl = "Well, hello there, {PARENTS_VOC}! Bet you didn't expect a kid this awesome, huh?";
            break;
        case Personality::Caring:
            tmpl = "Hi, {PARENTS_VOC}! I'm so glad to meet you! Let's take good care of each other!";
            break;
        case Personality::Proud:
            tmpl = "Hello, {PARENTS_VOC}! Just watch -- I'm going to make our whole family proud!";
            break;
        case Personality::Goofy:
            tmpl = "Peek-a-boo, {PARENTS_VOC}! Hehe, I made it! Where are the snacks on {ISLAND}?";
            break;
        case Personality::Diligent:
            tmpl = "Hello, {PARENTS_VOC}! Ready to pitch in and help out on {ISLAND} right away!";
            break;
        case Personality::Stoic:
            tmpl = "Hello, {PARENTS_VOC}. It's peaceful out here on {ISLAND}. I'm glad to be home.";
            break;
        case Personality::Adventurous:
            tmpl = "Whoa, {PARENTS_VOC}, look how big {ISLAND} is! Let's go see what's past the fields!";
            break;
        case Personality::Flamboyant:
            tmpl = "Ta-daaa, darlings! Hello, {PARENTS_VOC}! Ready to make {ISLAND} positively fabulous? Ha-cha-cha!";
            break;
        case Personality::Fancy:
            tmpl = "Good day, {PARENTS_VOC}! What an exquisite little estate you have here on {ISLAND}!";
            break;
        case Personality::Snobby:
            tmpl = "Hmph! Well, hello {PARENTS_VOC}. This island is a touch rustic, yet I suppose it will do for now.";
            break;
        case Personality::Cranky:
            tmpl = "Ugh, it's bright out here! ...Hey, {PARENTS_VOC}. Quit staring at me and show me where the snacks are!";
            break;
        case Personality::Silly:
            tmpl = "Hi, {PARENTS_VOC}! I have arrived to befriend every single chicken and slime on {ISLAND}!";
            break;
        case Personality::Witty:
            tmpl = "Hi, {PARENTS_VOC}! Fresh out of the cradle and already ready to crack a few jokes on {ISLAND}!";
            break;
        case Personality::Hype:
            tmpl = "My family!! I'm finally here, {PARENTS_VOC}! Together we're going to make {ISLAND} legendary!";
            break;
        case Personality::Eccentric:
            tmpl = "Oooooh! Hello, {PARENTS_VOC}! Look at all the fascinating rocks and beetles waiting on {ISLAND}!";
            break;
        case Personality::Sassy:
            tmpl = "Well, hello {PARENTS_VOC}! Lucky you -- you just got the sharpest kid on {ISLAND}!";
            break;
        case Personality::Bubbly:
            tmpl = "Hey, {PARENTS_VOC}! {ISLAND} looks legit awesome -- I'm, like, so excited to be here!";
            break;
        case Personality::Overdramatic:
            tmpl = "Bwahahaha! I have arrived upon {ISLAND}, {PARENTS_VOC}! Tremble before my cuteness!";
            break;
        case Personality::Whimsical:
            tmpl = "Hello, {PARENTS_VOC}! I feel wel-wel-welcome already -- {ISLAND} sparkles like a storybook!";
            break;
        case Personality::Bully:
            tmpl = "Ugh, THAT'S what {ISLAND} looks like, {PARENTS_VOC}?! Looks like a mud puddle! Hand over the snacks already!";
            break;
        case Personality::Chaotic:
            tmpl = "WOOHOO, I HAVE BREACHED CONTAINMENT ON {ISLAND}, {PARENTS_VOC}! Quick -- point me toward the nearest slime!";
            break;
        case Personality::Lazy:
            tmpl = "*Yaaawn*... hey, {PARENTS_VOC}. Being born was exhausting. Wake me up next Tuesday on {ISLAND}...";
            break;
        case Personality::Rebel:
            tmpl = "Yo, {PARENTS_VOC}! Just so we're clear, I'm already ignoring bedtime on {ISLAND} -- let's cause some trouble!";
            break;
        default:
            break;
    }
    return FormatLine(tmpl, ctx, rs, 0);
}

std::string PickGrewUpLine(const DialogueContext& ctx, std::mt19937& rng) {
    const ResolvedSpeech rs = BuildResolvedSpeech(ctx, rng);
    const char* tmpl = "Whoa, I'm all grown up! I can't wait to pitch in as {A_JOB} and make {PARENTS} proud!";
    switch (ctx.personality) {
        case Personality::Brave:
            tmpl = "Look at me now, {PARENTS_VOC}! I'm all grown up into a full-fledged {JOB}, ready for anything!";
            break;
        case Personality::Dramatic:
            tmpl = "Witness my grand transformation! I now stand tall as {ISLAND}'s newest {JOB}!";
            break;
        case Personality::Shy:
            tmpl = "Oh my... I really grew up! I'll do my very best as {A_JOB}, {PARENTS_VOC}!";
            break;
        case Personality::Cheeky:
            tmpl = "Boom! Grown-up {JOB} at your service! Looking pretty sharp, right, {YOU}?";
            break;
        case Personality::Bookish:
            tmpl = "Childhood complete! Now it's time to put everything {PARENTS} taught me to work as {A_JOB}!";
            break;
        case Personality::Gentle:
            tmpl = "I'm all grown up now! Thank you for raising me, {PARENTS_VOC}. I'll serve {ISLAND} well as {A_JOB}.";
            break;
        case Personality::Caring:
            tmpl = "Now that I'm grown up as {A_JOB}, it's my turn to look after {PARENTS} and all our neighbors!";
            break;
        case Personality::Proud:
            tmpl = "Stand back and admire! I've grown into a first-rate {JOB}, and I mean to make {PARENTS} proud!";
            break;
        case Personality::Goofy:
            tmpl = "Whoa, when did I get this tall?! Careful everyone, {ISLAND} has a brand-new {JOB} on the loose!";
            break;
        case Personality::Diligent:
            tmpl = "All grown up and ready to work! I'll give every single day my best as {A_JOB}!";
            break;
        case Personality::Stoic:
            tmpl = "I'm grown now. Thank you for everything, {PARENTS_VOC}. You can count on me as {A_JOB}.";
            break;
        case Personality::Adventurous:
            tmpl = "Finally grown up! Being {A_JOB} on {ISLAND} is just the start of my big adventure!";
            break;
        case Personality::Flamboyant:
            tmpl = "Behold, darlings! All grown up into the most dazzling {JOB} on {ISLAND}! Ha-cha-cha!";
            break;
        case Personality::Fancy:
            tmpl = "How splendid! I have come of age with impeccable grace as {ISLAND}'s newest {JOB}, {PARENTS_VOC}.";
            break;
        case Personality::Snobby:
            tmpl = "At last! No more being treated like a child. Prepare to witness a truly refined {JOB}, {YOU}.";
            break;
        case Personality::Cranky:
            tmpl = "Hmph! Finally tall enough that folks can't pat my head! I'll handle my {JOB} work -- quit fussing!";
            break;
        case Personality::Silly:
            tmpl = "Whoa, I grew up into a real-life {JOB}! Watch out, {ISLAND}, goofy adulthood officially begins!";
            break;
        case Personality::Witty:
            tmpl = "Look out, {YOU} -- I'm all grown up into {A_JOB} now, and my puns just got twice as tall!";
            break;
        case Personality::Hype:
            tmpl = "Yes!! All grown up and ready to crush it as {A_JOB}, {PARENTS_VOC}! Let's make this town proud!";
            break;
        case Personality::Eccentric:
            tmpl = "Oooooh! Full adult height achieved! Think of all the high-shelf specimens I can reach as {A_JOB} now!";
            break;
        case Personality::Sassy:
            tmpl = "About time I grew up! Step aside, rookies -- {ISLAND}'s sharpest new {JOB} has arrived!";
            break;
        case Personality::Bubbly:
            tmpl = "Like, wow, I'm actually all grown up! I'm totally ready to crush it as {A_JOB} on {ISLAND}, {PARENTS_VOC}!";
            break;
        case Personality::Overdramatic:
            tmpl = "Bwahahaha! My grand adult form as {A_JOB} is finally unleashed upon {ISLAND}!";
            break;
        case Personality::Whimsical:
            tmpl = "From little sprout to full-fledged {JOB} on {ISLAND} -- this is going to be smash-smash-smashing fun!";
            break;
        case Personality::Bully:
            tmpl = "Hah! All grown up into {A_JOB} now -- step aside, losers, I'm running the show on {ISLAND} from here on out!";
            break;
        case Personality::Chaotic:
            tmpl = "Grown-up height UNLOCKED! Nobody on {ISLAND} can hide the top-shelf wrecking balls from this {JOB} anymore!";
            break;
        case Personality::Lazy:
            tmpl = "Wait, I'm an adult {JOB} now?! That means actual responsibilities... ugh, I'm going back to bed, {PARENTS_VOC}.";
            break;
        case Personality::Rebel:
            tmpl = "Finally grown up! Watch out, {ISLAND} -- this {JOB} isn't playing by anybody's boring rules!";
            break;
        default:
            break;
    }
    return FormatLine(tmpl, ctx, rs, 0);
}

std::string PickBecameElderLine(const DialogueContext& ctx, std::mt19937& rng) {
    const ResolvedSpeech rs = BuildResolvedSpeech(ctx, rng);
    const char* tmpl = "Hoho, how the years fly! It feels like just yesterday I was running around with {PARENTS}, and now I'm {A_JOB} on {ISLAND}!";
    switch (ctx.personality) {
        case Personality::Dramatic:
            tmpl = "At last, my silver-haired sage era begins! Gather round for my priceless wisdom, {YOU}!";
            break;
        case Personality::Mischievous:
            tmpl = "Heh heh, gray hair already? Don't think I've lost my mischievous streak, {YOU}!";
            break;
        case Personality::Gentle:
            tmpl = "My hair has turned to silver. What a lovely life it's been growing up here on {ISLAND}.";
            break;
        case Personality::Energetic:
            tmpl = "Elder years already? Hoho, I've still got more pep than folks half my age!";
            break;
        case Personality::Cheeky:
            tmpl = "Silver hair unlocked! Now everybody in town has to listen to my advice, {YOU}!";
            break;
        case Personality::Caring:
            tmpl = "My hair may be silver now, yet I'll never stop looking out for all the youngsters on {ISLAND}.";
            break;
        case Personality::Proud:
            tmpl = "Look how far I've come! Every gray hair was earned with honest work and pride!";
            break;
        case Personality::Goofy:
            tmpl = "Hoho! Silver hair already? Good thing my terrible jokes only get better with age, {YOU}!";
            break;
        case Personality::Diligent:
            tmpl = "Even in my golden years, I'm not putting down my tools just yet! There's always a tidy job to do.";
            break;
        case Personality::Stoic:
            tmpl = "Silver hair and steady memories. It has been a good, full life here on {ISLAND}.";
            break;
        case Personality::Adventurous:
            tmpl = "My legs may have slowed a step, yet my adventurous spirit is still raring to see tomorrow, {YOU}!";
            break;
        case Personality::Flamboyant:
            tmpl = "Oh, darling! Silver hair makes me positively LUMINOUS! The show goes on forever, honey!";
            break;
        case Personality::Fancy:
            tmpl = "Ah, distinguished silver locks at last! One enters one's golden years with impeccable grace, {YOU}.";
            break;
        case Personality::Snobby:
            tmpl = "Hmph! Silver hair merely grants me even greater authority to critique everyone's posture, {YOU}.";
            break;
        case Personality::Cranky:
            tmpl = "Bah, gray hair already?! Great, now I've got an excuse to grumble at everybody full-time, {YOU}!";
            break;
        case Personality::Silly:
            tmpl = "Silver hair unlocked! Now I'm officially a Grand Elder Fairy of silly jokes, {YOU}!";
            break;
        case Personality::Witty:
            tmpl = "Silver hair already? Guess I'm officially a seasoned comedian now, {YOU}!";
            break;
        case Personality::Hype:
            tmpl = "My friend! Silver hair only means even more legendary wisdom to cheer you on with, {YOU}!";
            break;
        case Personality::Eccentric:
            tmpl = "Oooooh! Golden years mean even more free time for collecting rare beetles and island lore, {YOU}!";
            break;
        case Personality::Sassy:
            tmpl = "Silver hair? Please -- I wear it better than anybody on {ISLAND}, {YOU}. Obviously.";
            break;
        case Personality::Bubbly:
            tmpl = "Like, wow, silver hair already? Honestly, I'm totally rocking this look, {YOU}!";
            break;
        case Personality::Overdramatic:
            tmpl = "Bwahahaha! Witness my supreme Silver-Haired Grandmaster era, {YOU}! ...Oof, easy on the knees.";
            break;
        case Personality::Whimsical:
            tmpl = "Silver hair like moonlight! My golden years on {ISLAND} are going to be sweet-sweet-sweet, {YOU}!";
            break;
        case Personality::Bully:
            tmpl = "Silver hair? Hah! Now I'm officially allowed to roast EVERYBODY on {ISLAND} to their face and blame my age, {YOU}!";
            break;
        case Personality::Chaotic:
            tmpl = "Feral elder mode ACTIVATED! Time to confuse the next generation with completely unhinged folklore, {YOU}!";
            break;
        case Personality::Lazy:
            tmpl = "Silver hair at last! Official license to nap in a rocking chair for sixteen hours a day on {ISLAND} -- living the dream, {YOU}!";
            break;
        case Personality::Rebel:
            tmpl = "Gray hair won't slow this rebel down one bit, {YOU}! Still loud, still stubborn, still breaking rules on {ISLAND}!";
            break;
        default:
            if (rs.isBuildersChild) {
                tmpl = "Hoho, how the years fly, {YOU}! Can you believe your little kid is {A_JOB} on {ISLAND} now?";
            }
            break;
    }
    return FormatLine(tmpl, ctx, rs, 0);
}

std::string PickTitleBestowedLine(const DialogueContext& ctx, std::mt19937& rng) {
    const ResolvedSpeech rs = BuildResolvedSpeech(ctx, rng);

    // Iconic Story NPC signature reactions when bestowed a title/job!
    if (ctx.speakerIsStory && !ctx.isStoryNewcomer && !ctx.isStoryHeir) {
        switch (ctx.speakerCharType) {
            case 57:  return FormatLine("Wait -- {FULL_TITLE}?! Like, seriously, {YOU}? That is legit awesome! Thanks, fam!", ctx, rs, 0);
            case 14:  return FormatLine("Ahem! At last someone recognizes my rightful glory as {FULL_TITLE}! Naturally, I accept, {YOU}.", ctx, rs, 0);
            case 2:   return FormatLine("Blimmin' 'eck, {FULL_TITLE}?! Well, I en't one for fancy airs, {YOU}, yet I'll do {ESTATE} proper proud!", ctx, rs, 0);
            case 4:   return FormatLine("Ooh, {FULL_TITLE}?! En't that just the sweetest honor in the whole blimmin' valley, {YOU}?!", ctx, rs, 0);
            case 5:   return FormatLine("Har har! {FULL_TITLE}, eh? Shore thing, matey -- I'll sail {ESTATE}'s banner across the Eleventy Seas!", ctx, rs, 0);
            case 106: return FormatLine("Hmph! {FULL_TITLE}?! Don't go gettin' the wrong idea -- it's not like I'm thrilled or anything! ...Thanks, {YOU}.", ctx, rs, 0);
            case 107: return FormatLine("Oh, darling! {FULL_TITLE}?! Simply exquisite! {ESTATE} has never looked more refined!", ctx, rs, 0);
            case 217: return FormatLine("Oh! We are ever so honored to be named {FULL_TITLE}, {YOU}! We shall wear this role with pride!", ctx, rs, 0);
            default: break;
        }
    }

    // Personality-flavored reactions for creative personalities!
    switch (ctx.personality) {
        case Personality::Flamboyant:
            return FormatLine("Oh, darling! {FULL_TITLE}?! Break out the confetti -- {ESTATE} is about to look positively fabulous!", ctx, rs, 0);
        case Personality::Fancy:
            return FormatLine("Oh, how positively exquisite! Serving {ESTATE} as {FULL_TITLE} is a true honor, {YOU}.", ctx, rs, 0);
        case Personality::Snobby:
            return FormatLine("At last -- proper recognition of my caliber! Naturally, I accept the station of {FULL_TITLE}, {YOU}.", ctx, rs, 0);
        case Personality::Cranky:
            return FormatLine("Hmph! {FULL_TITLE}?! Don't expect me to go bowing and curtsying! ...Fine, I'll take it, quit grinning at me!", ctx, rs, 0);
        case Personality::Silly:
            return FormatLine("Whoa, I'm officially {FULL_TITLE}! My very first decree is extra pie for everyone on {ISLAND}!", ctx, rs, 0);
        case Personality::Hype:
            return FormatLine("My friend!! {FULL_TITLE}?! I swear upon my honor to make {ESTATE} truly legendary!", ctx, rs, 0);
        case Personality::Bubbly:
            return FormatLine("Wait, {FULL_TITLE}?! For real?! Thanks, {YOU} -- I'm totally going to crush this role on {ESTATE}!", ctx, rs, 0);
        case Personality::Overdramatic:
            return FormatLine("Bwahahaha! Behold {FULL_TITLE}! Rejoice, {ESTATE} -- a new golden age begins today!", ctx, rs, 0);
        case Personality::Whimsical:
            return FormatLine("Oh, how smash-smash-smashing! I'll serve proudly as {FULL_TITLE} -- thank you, {YOU}!", ctx, rs, 0);
        case Personality::Bully:
            return FormatLine("Hah! {FULL_TITLE}?! About time somebody recognized who's REALLY boss around {ESTATE}! Now bow, dork!", ctx, rs, 0);
        case Personality::Chaotic:
            return FormatLine("WAIT -- you just gave ME legal authority as {FULL_TITLE}?! {ESTATE} is SO not ready for my decrees! Hehehe!", ctx, rs, 0);
        case Personality::Lazy:
            return FormatLine("{FULL_TITLE}? Cool... as long as it comes with a comfy chair and zero heavy lifting on {ESTATE}, {YOU}.", ctx, rs, 0);
        case Personality::Rebel:
            return FormatLine("Whoa, {FULL_TITLE}?! Normally I hate fancy labels, {YOU}, yet I'll totally rock this on {ESTATE} my own way!", ctx, rs, 0);
        default: break;
    }

    const char* tmpl = "Thank you, {YOU}! I'll serve {ESTATE} proudly as {A_JOB}!";
    if (ctx.socialClass == SocialClass::Royalty) {
        tmpl = "A royal crown for me?! Oh, {YOU}... I swear as {TITLE} of {ESTATE} to govern with wisdom, kindness, and plenty of feasts!";
    } else if (ctx.socialClass == SocialClass::Nobility) {
        tmpl = "Me... {TITLE} of {ESTATE}?! Wait until everyone hears! I'll uphold our noble house and watch over every neighbor on {ISLAND}!";
    } else if (ctx.socialClass == SocialClass::Gentry) {
        tmpl = "What a distinguished honor to be named {TITLE} of {ESTATE}! I'll give this role my finest care, {YOU}!";
    } else if (ctx.socialClass == SocialClass::Knight) {
        tmpl = "I kneel before you in gratitude, {YOU}! As {TITLE} of {ESTATE}, my shield and spirit stand ready to defend our home!";
    } else if (ctx.callingTitle.find("Baker") != std::string::npos || ctx.callingTitle.find("Chef") != std::string::npos) {
        tmpl = "Yes! My very own ovens as {A_JOB}! Just wait until you smell the warm bread drifting across {ESTATE}, {YOU}!";
    } else if (!ctx.nobleTitle.empty()) {
        tmpl = "Oh! {FULL_TITLE}... that has such a wonderful ring to it! Thank you for trusting me, {YOU}!";
    } else if (!ctx.callingTitle.empty()) {
        tmpl = "A brand-new calling as {A_JOB}! I'll roll up my sleeves and make {ESTATE} proud, {YOU}!";
    }
    return FormatLine(tmpl, ctx, rs, 0);
}

} // namespace LifeSimDialogue
