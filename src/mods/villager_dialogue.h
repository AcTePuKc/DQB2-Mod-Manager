#pragma once

#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace LifeSimDialogue {

// Existing enum values 0..15 MUST remain unchanged so existing lifesim_state.json saves stay 100% compatible!
enum class Personality : int {
    Curious = 0,
    Brave,
    Shy,
    Mischievous,
    Dreamy,
    Energetic,
    Bookish,
    Gentle,
    Dramatic,
    Cheeky,
    // v2.4.0 expanded personalities (10..15)
    Caring,
    Proud,
    Goofy,
    Diligent,
    Stoic,
    Adventurous,
    // v3.3.0 creative RPG & DQ/Zelda-inspired personalities (16..27)
    Flamboyant,   // Sylvando-inspired dazzling performer spreading smiles ("darling", "fabulous", "Ha-cha-cha!")
    Fancy,        // Posh high-society aristocrat ("exquisite", "simply divine", afternoon tea!)
    Snobby,       // Revali-inspired haughty perfectionist critic ("passable, I suppose", "how pedestrian")
    Cranky,       // Mean / prickly / gruff tsundere ("Tch! Quit hoverin'!", secretly softens!)
    Silly,        // Tingle-inspired bouncy absurdist ("Bloop-bloop-hooray!", fairy kingdoms & goofy logic)
    Witty,        // Funny pun-slinging stand-up comedian & zinger master
    Hype,         // Prince Sidon / Groose-inspired booming, teeth-glinting motivator ("MY FRIEND!!")
    Eccentric,    // Beedle / Kilton / Penn-inspired obsessive collector & breathless scoop-chaser
    Sassy,        // Veronica / Midna-inspired razor-sharp teaser with fierce hidden loyalty
    Bubbly,       // Britney-inspired modern-slang hype bestie ("OMG", "totes vibes", "literally iconic")
    Overdramatic, // Master Kohga-inspired pose-striking melodramatic ham ("BWAHAHAHA! MARK MY WORDS!")
    Whimsical,    // Hairy Hermit-inspired playful storybook mystic speaking in triples ("Tap-tap-tap!")
    // v3.5.2 spicy / mean / unhinged / slacker / punk personalities (28..31)
    Bully,        // Genuinely rude, blunt, mean-spirited trash-talker & village menace (Animal Crossing GC / cocky rival vibe!)
    Chaotic,      // Unhinged, feral chaos gremlin with zero impulse control & bizarre theories
    Lazy,         // Olympic-level napper & proud deadpan slacker allergic to chores
    Rebel,        // Spunky, loud-mouthed rule-breaker & fierce punk underdog
    COUNT
};

enum class ProfessionGroup : int {
    Farmer = 0,
    Soldier,
    Merchant,
    Miner,
    Bartender,
    Entertainer,  // Bard, Dancer, Singer
    Cleric,       // Nun
    Sailor,
    Royalty,      // King
    Partner,      // Malroth / Warrior
    Craftsman,    // Smithy, Cook, Angler
    Builder,      // Player Builder (jobId == 250)
    MonsterMagus, // Pastor Al (Furrowfield Magus monster who chose crops & kindness!)
    MonsterAlly,  // Wrigley or other friendly Monster parents
    Villager      // Citizen / Villager / Other
};

// Social class / rank ladder (backwards-compatible integers)
enum class SocialClass : int {
    Commoner = 0, // Villagers, Farmers, Bakers, Miners, Sailors, Cooks
    Guild,        // Merchants, Smiths, Bards, Clerics, Scholars, Carpenters
    Knight,       // Squires, Knights, Captains, Royal Guards, Champions
    Gentry,       // Lords/Ladies, Stewards, High Scholars, Elder Magus
    Nobility,     // Barons, Viscounts, Counts, Marquesses, Dukes/Duchesses
    Royalty,      // Princes/Princesses, Kings/Queens
    COUNT
};

// Live DQB2 Story Progression stage (auto-detected from islands + recruited Story NPCs + endgame flag!)
enum class StoryAct : int {
    AwakeningIntro = 0, // Early Isle of Awakening
    Furrowfield,        // Furrowfield chapter
    KhrumbulDun,        // Khrumbul-Dun chapter
    Moonbrooke,         // Moonbrooke chapter
    Malhalla,           // Malhalla finale
    PostGame,           // After the story ends (Golden Age of Peace!)
    COUNT
};

// Dynamic daily villager moods (shift each new in-game day for living, reactive conversations!)
enum class DailyMood : int {
    Sunny = 0,       // Upbeat, bright, cheerful
    Cozy,            // Relaxed, calm, warm & content
    FiredUp,         // Energized, motivated, eager to work
    Reflective,      // Thoughtful, nostalgic, philosophical
    Grumpy,          // Having an off morning / slightly irritable
    Playful,         // Teasing, giggly, jokey
    Dreamy,          // Wistful, stargazing, head in the clouds
    Sentimental,     // Warm, affectionate, thinking of family & friends
    COUNT
};

struct DialogueContext {
    std::string speakerName;
    uint8_t     speakerSex = 1;       // 1=M, 2=F
    uint16_t    speakerCharType = 0;  // Story NPC identification (Malroth=1, Bonanzo=2, Pastor Al=34, etc.)
    bool        speakerIsStory = false;
    int         lifeStage = 0;        // 0=Child, 1=Adult, 2=Elder
    Personality personality = Personality::Curious;
    std::string ownJobName;
    uint8_t     ownJobId = 35;

    // Class / Nobility / Calling title metadata
    SocialClass socialClass = SocialClass::Commoner;
    std::string nobleTitle;           // e.g., "Duke", "Duchess", "King", "Sir", "Lady", ""
    std::string callingTitle;         // e.g., "Baker", "Royal Chef", "Court Bard", "Botanist"
    std::string estateName;           // e.g., "Furrowfield", "Green Gardens"
    std::string classHeritage;        // e.g., "Noble scion with Baker roots"
    SocialClass parentAClass = SocialClass::Commoner;
    SocialClass parentBClass = SocialClass::Commoner;

    // Story Progression & thriving settlement context
    StoryAct    storyAct = StoryAct::Furrowfield;
    int         townPopulation = 0;
    bool        hasNobleHouses = false;
    int         maxGeneration  = 1;

    // Parent metadata (supports natural Mom/Dad + Name mixing, gendered pronouns, mixed careers, & monster heritage)
    int         parentASlot = -1;     // 0 = Builder, >0 = NPC slot, -1 = none
    int         parentBSlot = -1;
    std::string parentAName;
    std::string parentBName;
    uint8_t     parentASex = 0;       // 1=M, 2=F, 0=unknown
    uint8_t     parentBSex = 0;
    uint8_t     parentAJob = 2;
    uint8_t     parentBJob = 2;
    uint16_t    parentACharType = 0;
    uint16_t    parentBCharType = 0;
    bool        parentAIsMonster = false;
    bool        parentBIsMonster = false;
    int         dominantParent = 0;   // 0=balanced/shared, 1=takes more after Parent A, 2=takes more after Parent B
    std::string monsterHeritage;      // e.g. "Half-Magus", "Earthworm-Blessed", "Magus-Touched Lineage"

    // Listener (Builder) & village context
    std::string builderName;
    uint8_t     builderSex = 2;       // 1=M, 2=F
    std::string islandName;
    uint8_t     islandId = 1;         // 1=IoA, 2=Furrowfield, 3=Khrumbul-Dun, 4=Moonbrooke, 5=Malhalla, etc.
    uint8_t     islandPlace = 1;      // IoA region: 1=Green Gardens, 2=Scarlet Sands, 3=Cerulean Steppe
    std::string siblingName;          // Optional living sibling name

    // Live Daily Mood, Time-of-Day & Social Web context (makes villagers feel genuinely alive!)
    DailyMood   dailyMood = DailyMood::Sunny;
    std::string moodReason;
    float       timeOfDay = 300.0f;   // DQB2 0..1200 (0=06:00, 300=12:00, 600=18:00, 900=00:00)
    int         playerAffinity = 0;   // -100..+100
    bool        isMarriedToBuilder = false;
    bool        romanceEligible = false;
    std::string partnerName;          // Live NPC partner name (if coupled with another NPC)
    std::string bestFriendName;       // Closest positive NPC friend name
    std::string rivalName;            // Biggest negative NPC rival name
    int         childrenCount = 0;
    std::string childName;            // One of this villager's living children's names
    std::string recentPassedName;     // Name of an elder on this island who recently passed away

    // Story NPC succession context (when a Child Heir or newly arrived Adult replaces a departed default Story NPC!)
    bool        isStoryNewcomer = false;
    std::string newcomerOrigin;       // e.g. "a sunlit coastal village across the sea"
    bool        isStoryHeir = false;
    std::string storyRoleLegacy;      // Original departed Story NPC's name (e.g. "Rosie", "Bonanzo")
};

const char*     GetDailyMoodName(DailyMood m);
DailyMood       RollDailyMoodForVillager(Personality p, bool hasPartner, bool hasRival, bool recentlyGrieving, std::mt19937& rng, std::string& outReason);
void            AppendExpandedLivingDialogue(
    const DialogueContext& ctx,
    std::vector<const char*>& outStoryExtra,
    std::vector<const char*>& outMoodTime,
    std::vector<const char*>& outSocialWorld);

const char*     GetPersonalityName(Personality p);
const char*     GetPersonalityTagline(Personality p);
int             GetCanonStoryPersonality(uint16_t charType); // Returns Personality int (0..27) for major Story NPCs, or -1 if generic
const char*     GetSocialClassName(SocialClass c);
const char*     GetSocialClassShortBadge(SocialClass c);
const char*     GetStoryActName(StoryAct act);
const char*     GetStoryActSubtitle(StoryAct act);
SocialClass     InferDefaultSocialClass(uint8_t jobId, uint16_t charType, const std::string& name);
std::string     FormatFullTitledName(const std::string& name, const std::string& nobleTitle, const std::string& estateName);
ProfessionGroup ClassifyJob(uint8_t jobId);
ProfessionGroup ClassifyParentProfession(uint8_t jobId, uint16_t charType, const std::string& name);
const char*     GetProfessionGroupLabel(ProfessionGroup g);
std::string     GetSpokenJobNoun(uint8_t jobId, uint16_t charType = 0);

// Map personality + life stage to a fitting native DQB2 MessageType ID
uint8_t PickNativeMessageType(Personality p, uint8_t sex, int lifeStage);

// Pick a rich, non-repeating dialogue line tailored to story progress, class/title, parents' professions, calling, monster heritage, personality, and stage
std::string PickDialogueLine(
    const DialogueContext& ctx,
    std::mt19937& rng,
    std::vector<uint32_t>& recentHashes);

// Special milestone lines triggered right at birth, Child->Adult, Adult->Elder, and Bestow Title/Profession events
std::string PickBirthGreeting(const DialogueContext& ctx, std::mt19937& rng);
std::string PickGrewUpLine(const DialogueContext& ctx, std::mt19937& rng);
std::string PickBecameElderLine(const DialogueContext& ctx, std::mt19937& rng);
std::string PickTitleBestowedLine(const DialogueContext& ctx, std::mt19937& rng);

} // namespace LifeSimDialogue
