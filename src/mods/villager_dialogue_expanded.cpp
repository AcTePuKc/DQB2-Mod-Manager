#include "villager_dialogue.h"

#include <algorithm>
#include <vector>

namespace LifeSimDialogue {

const char* GetDailyMoodName(DailyMood m) {
    switch (m) {
        case DailyMood::Sunny:       return "Sunny";
        case DailyMood::Cozy:        return "Cozy";
        case DailyMood::FiredUp:     return "Fired Up";
        case DailyMood::Reflective:  return "Reflective";
        case DailyMood::Grumpy:      return "Grumpy";
        case DailyMood::Playful:     return "Playful";
        case DailyMood::Dreamy:      return "Dreamy";
        case DailyMood::Sentimental: return "Sentimental";
        default:                     return "Sunny";
    }
}

DailyMood RollDailyMoodForVillager(
    Personality p,
    bool hasPartner,
    bool hasRival,
    bool recentlyGrieving,
    std::mt19937& rng,
    std::string& outReason) {

    std::vector<DailyMood> pool = {
        DailyMood::Sunny, DailyMood::Cozy, DailyMood::FiredUp,
        DailyMood::Reflective, DailyMood::Grumpy, DailyMood::Playful,
        DailyMood::Dreamy, DailyMood::Sentimental
    };

    // Weight naturally by personality while STILL allowing any villager to have unexpected days!
    switch (p) {
        case Personality::Energetic:
        case Personality::Hype:
        case Personality::Brave:
        case Personality::Adventurous:
            pool.insert(pool.end(), { DailyMood::FiredUp, DailyMood::FiredUp, DailyMood::Sunny, DailyMood::Playful });
            break;
        case Personality::Gentle:
        case Personality::Caring:
        case Personality::Shy:
            pool.insert(pool.end(), { DailyMood::Cozy, DailyMood::Cozy, DailyMood::Sentimental, DailyMood::Sunny });
            break;
        case Personality::Cranky:
        case Personality::Snobby:
        case Personality::Stoic:
            pool.insert(pool.end(), { DailyMood::Grumpy, DailyMood::Grumpy, DailyMood::Reflective, DailyMood::Cozy });
            break;
        case Personality::Bully:
            pool.insert(pool.end(), { DailyMood::Grumpy, DailyMood::Grumpy, DailyMood::Grumpy, DailyMood::FiredUp, DailyMood::Playful });
            break;
        case Personality::Chaotic:
            pool.insert(pool.end(), { DailyMood::Playful, DailyMood::Playful, DailyMood::FiredUp, DailyMood::Dreamy });
            break;
        case Personality::Lazy:
            pool.insert(pool.end(), { DailyMood::Cozy, DailyMood::Cozy, DailyMood::Dreamy, DailyMood::Grumpy });
            break;
        case Personality::Rebel:
            pool.insert(pool.end(), { DailyMood::FiredUp, DailyMood::FiredUp, DailyMood::Playful, DailyMood::Grumpy });
            break;
        case Personality::Goofy:
        case Personality::Silly:
        case Personality::Witty:
        case Personality::Mischievous:
        case Personality::Cheeky:
        case Personality::Bubbly:
            pool.insert(pool.end(), { DailyMood::Playful, DailyMood::Playful, DailyMood::Sunny, DailyMood::FiredUp });
            break;
        case Personality::Dreamy:
        case Personality::Whimsical:
        case Personality::Eccentric:
            pool.insert(pool.end(), { DailyMood::Dreamy, DailyMood::Dreamy, DailyMood::Reflective, DailyMood::Playful });
            break;
        case Personality::Flamboyant:
        case Personality::Dramatic:
        case Personality::Overdramatic:
        case Personality::Sassy:
            pool.insert(pool.end(), { DailyMood::Playful, DailyMood::FiredUp, DailyMood::Sunny, DailyMood::Sentimental });
            break;
        case Personality::Bookish:
        case Personality::Fancy:
        case Personality::Diligent:
        case Personality::Proud:
        default:
            pool.insert(pool.end(), { DailyMood::Reflective, DailyMood::Cozy, DailyMood::FiredUp, DailyMood::Sunny });
            break;
    }

    if (hasPartner)       pool.insert(pool.end(), { DailyMood::Sentimental, DailyMood::Sunny });
    if (hasRival)         pool.push_back(DailyMood::Grumpy);
    if (recentlyGrieving) pool.insert(pool.end(), { DailyMood::Reflective, DailyMood::Sentimental, DailyMood::Sentimental });

    std::uniform_int_distribution<size_t> md(0, pool.size() - 1);
    const DailyMood mood = pool[md(rng)];

    auto pickReason = [&](std::initializer_list<const char*> list) {
        std::vector<const char*> v(list);
        std::uniform_int_distribution<size_t> rd(0, v.size() - 1);
        outReason = v[rd(rng)];
    };

    switch (mood) {
        case DailyMood::Sunny:
            pickReason({ "Woke up feeling well-rested", "Caught a gorgeous sunrise", "Hearing folks laugh in the square", "Enjoying the crisp island breeze" });
            break;
        case DailyMood::Cozy:
            pickReason({ "Smelled fresh bread baking at dawn", "Curled up by a warm hearth", "Taking life nice and easy today", "Had a wonderfully hearty breakfast" });
            break;
        case DailyMood::FiredUp:
            pickReason({ "Feeling inspired by the Builder's work", "Raring to tackle today's chores", "Slept like a rock and ready to roll", "Full of fresh ideas for the village" });
            break;
        case DailyMood::Reflective:
            pickReason({ "Thinking about how far this town has come", "Watching the clouds drift across the sea", "Lost in old memories this morning", "Pondering what tomorrow might bring" });
            break;
        case DailyMood::Grumpy:
            pickReason({ "Slept funny on a lumpy pillow", "Stubbed a toe on a stray block at dawn", "Got chased by an unruly chicken", "Just needs a quiet cup of tea first" });
            break;
        case DailyMood::Playful:
            pickReason({ "Had a hilarious dream about bouncing slimes", "Feeling extra cheeky today", "Looking forward to trading jokes with neighbors", "Ready to stir up a little harmless fun" });
            break;
        case DailyMood::Dreamy:
            pickReason({ "Daydreaming about uncharted islands", "Watching sunlight sparkle off the rooftops", "Head happily up in the clouds", "Listening to the wind hum through the trees" });
            break;
        case DailyMood::Sentimental:
            if (recentlyGrieving) {
                pickReason({ "Quietly remembering a departed friend", "Grateful for the neighbors still close by", "Cherishing every day we share together" });
            } else {
                pickReason({ "Feeling extra grateful for family and friends", "Warmed by how safe home feels now", "Smiling over fond village memories", "Glad to share this island with loved ones" });
            }
            break;
        default:
            outReason = "Enjoying another day on the island";
            break;
    }
    return mood;
}

void AppendExpandedLivingDialogue(
    const DialogueContext& ctx,
    std::vector<const char*>& outStoryExtra,
    std::vector<const char*>& outMoodTime,
    std::vector<const char*>& outSocialWorld) {

    const bool isChild = (ctx.lifeStage == 0);
    const bool isElder = (ctx.lifeStage == 2);

    // ========================================================================
    // 1) DAILY MOOD LINES (8 Distinct Moods x Child / Adult / Elder + Spicy Personality Overrides!)
    // ========================================================================
    auto addM = [&](const char* s) { outMoodTime.push_back(s); };
    // Extra in-character mood banter so Bully / Chaotic / Lazy / Rebel / Cranky / Snobby / Sassy NEVER feel generic!
    if (ctx.personality == Personality::Bully) {
        addM("Oh, great, you're STILL hanging around {ISLAND}, {YOU}? Try not to trip over your own giant boots while I'm watching!");
        addM("Look at everybody smiling like dorks today. Makes me wanna kick a barrel into the pond just for entertainment!");
        addM("If you're waiting for a compliment on that ugly shack you built, {YOU}, you're gonna be waiting until your hair turns gray!");
    } else if (ctx.personality == Personality::Chaotic) {
        addM("Fun fact, {YOU}: I woke up at 3 AM and rearranged half the crates in town alphabetically by how haunted they look!");
        addM("Do NOT look inside the kitchen barrel right now, {YOU}. Let's just say my 'experimental slime soup' achieved consciousness.");
        addM("Today's mood? Pure feral energy! Point me at a bad idea on {ISLAND} and watch me sprint straight toward it!");
    } else if (ctx.personality == Personality::Lazy) {
        addM("I set a personal goal to walk twenty steps today, {YOU}. Hit step eleven and honestly? I'm already proud enough to quit.");
        addM("If anybody says I'm 'slacking off,' tell them I'm conserving emergency village energy for a crisis, {YOU}.");
        addM("Wait, it's ONLY midday?! Why do days on {ISLAND} have to drag on when bedtime is clearly the best part?");
    } else if (ctx.personality == Personality::Rebel) {
        addM("Everybody's acting way too polite around {ISLAND} today -- feels like it's time to crank up the volume and shake things up!");
        addM("Somebody left a 'Keep Off The Grass' sign out this morning, so naturally I ate my whole breakfast sitting right on top of it!");
        addM("You've got a wild streak under that Builder outfit, {YOU} -- don't let the fancy crowd turn you boring!");
    }
    switch (ctx.dailyMood) {
        case DailyMood::Sunny:
            if (isChild) {
                addM("I woke up in the best mood today, {YOU}! Even the birds sounded like they were cheering for us!");
                addM("Everything feels super bright today! Want to race to the square and back, {YOU}?");
                addM("I can't stop grinning today! Something fun is definitely going to happen on {ISLAND}!");
                addM("The breeze feels so nice! Days like this make me want to do ten cartwheels in a row!");
            } else if (isElder) {
                addM("Ah, what a bright, gentle morning! My old knees barely creaked at all when I got out of bed today, {YOU}!");
                addM("There's sunshine in the sky and warmth in my heart today. Hard to ask for more than that, {YOU}.");
                addM("Days like this remind me why we worked so hard to rebuild {ISLAND}. Look how joyful everyone seems!");
            } else {
                addM("I don't know what's in the air today, {YOU}, yet I've been whistling since sunrise! Great day to be alive.");
                addM("Slept like a rock last night and woke up feeling ten feet tall! Whatever {ISLAND} needs today, I'm on it!");
                addM("Look at the sky over {ISLAND} today, {YOU} -- makes even ordinary chores feel like a celebration!");
                addM("I've got a spring in my step today! Seeing everyone smiling in the square is downright contagious.");
            }
            break;

        case DailyMood::Cozy:
            if (isChild) {
                addM("I feel super cozy today, {YOU}. All I want is a warm slice of bread and a sunny patch of grass!");
                addM("The kitchen smelled so good this morning that I almost fell back asleep right at the table!");
                addM("Can we just take it nice and slow today, {YOU}? Even heroes deserve a comfy day!");
            } else if (isElder) {
                addM("A warm cup of herbal tea, a soft chair, and friendly faces walking past -- I'm in pure heaven today, {YOU}.");
                addM("No rushing around for me today! Sometimes the wisest thing to do is sit back and soak up the peace.");
                addM("The hearth felt extra welcoming this morning. You really built us a comforting home here, {YOU}.");
            } else {
                addM("I'm taking things at a nice, steady pace today, {YOU}. Something about the smell of baking bread puts my mind at ease.");
                addM("Honestly? My biggest ambition today is finishing my chores early and curling up by a warm fire.");
                addM("There's a quiet, cozy rhythm to {ISLAND} today. Makes you appreciate every sturdy wall you've built for us, {YOU}.");
                addM("If you need a breather from swinging that hammer, pull up a stool -- I'm having a wonderfully relaxed day.");
            }
            break;

        case DailyMood::FiredUp:
            if (isChild) {
                addM("Whoa, I am SO pumped today, {YOU}! Give me a bucket, a broom, or a stick -- I'm ready for anything!");
                addM("I woke up early and started practicing my best hero stance! Watch how fast I can get my chores done!");
                addM("Come on, {YOU}! Let's make today the most awesome day {ISLAND} has ever seen!");
            } else if (isElder) {
                addM("Hoho, don't let the silver hair fool you -- I woke up feeling twenty years younger today, {YOU}! Point me at some work!");
                addM("I've got fire in my belly today! Even an elder still gets excited watching a village grow!");
                addM("Something about watching you build got my old spirit raring to go again, {YOU}!");
            } else {
                addM("I am completely fired up today, {YOU}! Already knocked out half my morning work and I'm just getting started!");
                addM("Watching you raise new rooms all over {ISLAND} has me bursting with energy. Let's get a ton done before sundown!");
                addM("No slacking today! My sleeves are rolled up, my tools are ready, and I feel like I could move a whole hill!");
                addM("Got a big project planned, {YOU}? Because I've got enough energy today to haul timber till midnight!");
            }
            break;

        case DailyMood::Reflective:
            if (isChild) {
                addM("Hey, {YOU}... do you ever wonder what {ISLAND} looked like a hundred years ago before any of us got here?");
                addM("I was sitting on the steps thinking about what kind of grown-up I'll turn into. It feels kinda big and exciting.");
                addM("Isn't it wild how one single block placed in the dirt can turn into a whole town full of friends?");
            } else if (isElder) {
                addM("I've been thinking back over all the seasons we've seen on {ISLAND}, {YOU}. Every scar and every laugh shaped who we are.");
                addM("Funny how the noisy worries of youth fade away, while the quiet kindness of neighbors stays vivid forever.");
                addM("When I look out across these roofs today, I feel so deeply grateful that our paths crossed yours, {YOU}.");
            } else {
                addM("I'm in a thoughtful mood today, {YOU}. Hard to believe how bare and lonely this place looked when we first arrived.");
                addM("Ever stop halfway through a busy week and realize we're actually building a history future generations will talk about?");
                addM("I spent a quiet ten minutes staring at the sea this morning. Sometimes slowing down helps you see what really matters.");
                addM("People used to think building was forbidden or pointless, yet look at the life we've created here on {ISLAND}.");
            }
            break;

        case DailyMood::Grumpy:
            if (isChild) {
                addM("Hmph... I woke up on the wrong side of my mattress and a chicken stole my crust of bread! Today is off to a rough start!");
                addM("Ugh, my boots feel tight and my hair won't stay flat! ...Sorry, {YOU}, I'm just kinda grumpy this morning.");
                addM("Everything keeps slipping out of my hands today! Can I just hide behind a barrel until lunchtime?");
            } else if (isElder) {
                addM("Ooh, my back is singing an angry tune today, {YOU}. Don't mind me being a bit short -- I just need a nap and warm soup.");
                addM("Blasted noisy birds woke me up an hour before dawn! I'm running purely on stubbornness today, {YOU}.");
                addM("Hmph, even an easygoing elder gets out of sorts now and then. Give me an hour by the fire and I'll be right as rain.");
            } else {
                addM("Ugh, forgive me if I sound a little prickly today, {YOU}. I slept crooked on my pillow and stubbed my toe before breakfast.");
                addM("One of those days where every plank splinters and every bucket leaks... I really need a strong cup of tea and five minutes of quiet.");
                addM("Sorry, {YOU} -- I'm not mad at you, promise. I'm just in a bit of a foul mood and the wind keeps blowing dust in my eyes.");
                addM("If one more person tells me to 'cheer up' before I've had lunch, I might toss a turnip at them! ...Okay, saying that actually helped a little.");
            }
            break;

        case DailyMood::Playful:
            if (isChild) {
                addM("Hehe, quick {YOU} -- make your funniest monster face! I'm collecting impressions all day!");
                addM("I had the silliest dream last night where all the slimes wore tiny chef hats and ran our kitchen!");
                addM("Bet you can't guess which pocket I hid a shiny pebble in! ...Trick question, I dropped it by the barn!");
            } else if (isElder) {
                addM("Hoho! I'm feeling downright mischievous today, {YOU}! Tempted to tell the youngsters tall tales about giant invisible turnips!");
                addM("Never trust an elder with a twinkle in their eye, {YOU} -- I've got at least three terrible jokes lined up for dinner!");
                addM("Life's far too short to stay solemn all week! Let's stir up a few good laughs around {ISLAND} today!");
            } else {
                addM("I'm in a dangerously goofy mood today, {YOU} -- watch your hammer or I might stick a flower on the handle!");
                addM("I nearly cracked up laughing at breakfast thinking about how frantic we all looked during our very first monster raid.");
                addM("Come on, {YOU}, admit it -- you've tried bouncing on a bed when nobody was looking, haven't you? I won't tell!");
                addM("Something about today makes me want to trade terrible jokes with everyone in the square!");
            }
            break;

        case DailyMood::Dreamy:
            if (isChild) {
                addM("Look at that puffy cloud drifting over {ISLAND}, {YOU}! Doesn't it look just like a giant sleepy dog?");
                addM("I keep imagining what it would be like to ride a friendly chimera all the way across the clouds!");
                addM("Everything looks kind of sparkly today, like we stepped straight inside a picture book!");
            } else if (isElder) {
                addM("My mind keeps drifting back to sweet old daydreams today, {YOU}. The light on {ISLAND} has a gentle glow about it.");
                addM("Even after all these years, watching clouds drift past the cliffs still fills me with quiet wonder.");
                addM("Ah, forgive me -- I was miles away in thought! Just admiring how dreamlike our little paradise looks.");
            } else {
                addM("Sorry if I seem a little spacey today, {YOU} -- my head is completely up in the clouds watching the sky!");
                addM("I caught myself daydreaming about building a quiet lookout cottage way up on the highest cliff of {ISLAND}.");
                addM("Ever listen to the wind blow through the trees and feel like the island itself is humming a lullaby?");
                addM("My hands are doing chores on autopilot today while my imagination sails ten islands past the horizon.");
            }
            break;

        case DailyMood::Sentimental:
            if (isChild) {
                addM("I just wanted to say thank you for building such a safe, happy home for all of us, {YOU}!");
                addM("Seeing everyone eat dinner together at night makes my heart feel all warm and fuzzy!");
                addM("Promise we'll always stay friends even when I'm super tall and grown up, okay {YOU}?");
            } else if (isElder) {
                addM("Oh, {YOU}... my heart is overflowing today. Watching young families laugh in a town we raised together is priceless.");
                addM("Be sure to hold the people you love close, {YOU}. Every quiet sunrise with good neighbors is a blessing.");
                addM("I'm feeling a bit misty-eyed today -- just deeply thankful for every soul who calls {ISLAND} home.");
            } else {
                addM("I'm feeling extra grateful today, {YOU}. Thinking about how we all found each other on these shores really hits home.");
                addM("Make sure you're looking after yourself too, {YOU}. You carry so much for all of us, and everyone here truly appreciates it.");
                addM("Looking around at the neighbors laughing and helping one another today... yeah, I wouldn't trade {ISLAND} for any kingdom in the world.");
                addM("I know I don't always say it out loud, {YOU}, yet having a real home and people who care means everything to me.");
            }
            break;

        default:
            break;
    }

    // ========================================================================
    // 2) TIME-OF-DAY SLICE-OF-LIFE LINES (Morning / Afternoon / Sunset / Night!)
    //    DQB2 timeOfDay: 0=06:00, 300=12:00, 600=18:00, 900=00:00, 1200=06:00
    // ========================================================================
    const float tod = ctx.timeOfDay;
    if (tod < 240.0f || tod >= 1140.0f) {
        // DAWN / MORNING (~04:48 - 10:48)
        if (isChild) {
            addM("Morning, {YOU}! The grass is still all sparkly with dew! Did you eat breakfast yet?");
            addM("*yawn* I'm awake, I'm awake! Well, mostly awake... what are we building this morning, {YOU}?");
            addM("I beat the chickens out of bed today! Morning air on {ISLAND} smells super fresh!");
        } else if (isElder) {
            addM("Good morning, {YOU}! Nothing beats greeting the sunrise with a warm cup of tea and a quiet breeze.");
            addM("Up bright and early as always, eh {YOU}? The morning dew makes {ISLAND} look brand new every single day.");
        } else {
            addM("Good morning, {YOU}! The early breeze off the coast really wakes you right up, doesn't it?");
            addM("Nothing beats the smell of breakfast cooking across {ISLAND} while the morning sun warms the roofs!");
            addM("Fresh morning, fresh plans! Let's see how much trouble -- or building -- we can get into before noon, {YOU}.");
            addM("Still rubbing the sleep out of my eyes, {YOU}, yet seeing you already swinging your hammer gets me moving!");
        }
    } else if (tod < 540.0f) {
        // MIDDAY / AFTERNOON (~10:48 - 16:48)
        if (isChild) {
            addM("Whoa, the sun is high up now! My tummy says it's definitely time for an afternoon snack, {YOU}!");
            addM("Afternoon on {ISLAND} is the best time to explore! Everyone's out bustling around town!");
        } else if (isElder) {
            addM("The afternoon sun feels mighty kind on these old shoulders, {YOU}. A lovely hour to watch the town bustle.");
            addM("Nothing quite like an afternoon breeze drifting across the fields while folks trade stories in the square.");
        } else {
            addM("The midday sun's got everyone moving at full steam! Don't forget to grab a bite and some water, {YOU}.");
            addM("I love watching {ISLAND} in the middle of the afternoon -- hammering, cooking, farming, everyone pulling together.");
            addM("That post-lunch sleepiness is trying to sneak up on me, {YOU}... quick, tell me what you're building next so I stay sharp!");
        }
    } else if (tod < 740.0f) {
        // GOLDEN SUNSET / DUSK (~16:48 - 20:48)
        if (isChild) {
            addM("Ooh, look how orange and pink the sky is getting, {YOU}! Dinner must be almost ready!");
            addM("I always try to squeeze in one last game before the lanterns flicker on at dusk!");
        } else if (isElder) {
            addM("Ah, golden hour over {ISLAND}... I could watch a thousand sunsets here and never grow tired of the sight.");
            addM("The evening chill is rolling in, {YOU}. Time to wrap up the heavy lifting and gather near the hearth.");
        } else {
            addM("Look at that sunset painting the rooftops gold, {YOU}. Hard work always looks twice as sweet at dusk.");
            addM("The kitchen smells incredible right around sundown! Nothing earns a hearty supper like a full day on {ISLAND}.");
            addM("Hear the crickets starting up? Dusk is my favorite time to take a deep breath and admire what we built today.");
        }
    } else {
        // STARRY NIGHT / LATE NIGHT (~20:48 - 04:48)
        if (isChild) {
            addM("Shhh, {YOU}! Don't tell anyone I'm still awake -- the stars over {ISLAND} are way too pretty to sleep through!");
            addM("Do ghosts really float around past midnight? I'm not scared as long as our torches stay bright!");
        } else if (isElder) {
            addM("Still burning the midnight oil, {YOU}? Even the greatest Builder needs a soft bed before the ghosts start prowling!");
            addM("How peaceful the lantern light looks across {ISLAND} at night. Rest well soon, my friend.");
        } else {
            addM("Wait -- are you STILL hammering blocks in the middle of the night, {YOU}?! Do Builders ever actually sleep?");
            addM("The whole village looks magical once the torches and candles glow under the stars, doesn't it, {YOU}?");
            addM("Keep an eye on the shadows after midnight, {YOU} -- ghosts love sneaking up on folks who stay up too late!");
            addM("It's so quiet out here at night you can practically hear the waves breathing along the shore of {ISLAND}.");
        }
    }

    // ========================================================================
    // 3) VAST STORY-CHAPTER & ISLAND-SPECIFIC SCENARIO LINES
    // ========================================================================
    auto addS = [&](const char* s) { outSocialWorld.push_back(s); };

    // A) Deep Story Progression Beats (All 6 Acts!)
    switch (ctx.storyAct) {
        case StoryAct::AwakeningIntro:
            if (isChild) {
                addS("This whole island feels like a giant blank sandbox, {YOU}! We can build anything we dream up!");
                addS("Did you hear a spooky old hermit lives up on the mountaintop? Wonder if he's nice!");
            } else {
                addS("It's strange standing on an empty shore and picturing a bustling town here, {YOU} -- yet somehow I know you'll pull it off.");
                addS("Just a few tents, a campfire, and the sound of the waves... every grand kingdom has to start somewhere, right?");
                addS("Word has it there are other islands out past the mist waiting for a Builder's help. Wonder who we'll meet out there?");
                addS("That ghostly Hairy Hermit up on the peak certainly talks in riddles, yet his tablets seem to point straight toward a bright future.");
            }
            break;

        case StoryAct::Furrowfield:
            if (isChild) {
                addS("Every time the spoiled mud turns back into green grass, I feel like clapping! It's like watching the island wake up!");
                addS("Do you think the giant Deitree will reach all the way into the clouds once we help it grow, {YOU}?");
                addS("Those big baboons and army ants better stay away from our cabbages, or I'll chase them off with a stick!");
            } else if (isElder) {
                addS("For years I feared this valley would stay barren mud forever. Watching fresh green sprouts rise brings tears to my eyes, {YOU}.");
                addS("Every rain shower used to feel bleak here; now the rain feeds our crops and washes the gloom away.");
            } else {
                addS("Folks around Furrowfield used to flinch whenever anyone mentioned building. Now everyone's fighting over who gets to plant the next row!");
                addS("Have you noticed how much sweeter the air smells once you clear away the spoiled soil? Even the birds are coming back!");
                addS("Between hungry army ants, cheeky baboons, and Hargon's creepy cultists, farming out here takes real grit -- good thing we've got you, {YOU}!");
                addS("Watching a real bathhouse, kitchen, and barn rise right out of the bog feels like spitting straight in the Children of Hargon's eye!");
                addS("If we really restore the legendary Deitree, people will tell stories about this valley for a hundred years!");
            }
            break;

        case StoryAct::KhrumbulDun:
            if (isChild) {
                addS("Clang, clang, clang! I can hear the miners' pickaxes echoing from way down underground!");
                addS("Do you think there are giant glowing mushrooms down in the tunnels? I want to see one!");
                addS("Everyone keeps shouting about silver and gold! Are we going to build a whole shiny palace?!");
            } else if (isElder) {
                addS("A desert mining town lives and dies by its spirit. Once the bar lights up and the ore carts roll, even scorching sands feel like home!");
                addS("Copper, iron, silver, gold -- I've seen booms come and go, yet nothing shines brighter than neighbors pulling together.");
            } else {
                addS("Desert dust gets into your boots, your hair, and your soup -- yet once those mines start ringing with song, you can't help grinning!");
                addS("Have you seen how excited the miners get when the bar's stocked and Babs cheers them on? Morale jumps tenfold overnight!");
                addS("The tunnels beneath Khrumbul-Dun run deeper than anybody remembers -- watch your step for lava, traps, and spooky ruins down there, {YOU}!");
                addS("Going from dried-up desert ruins to a glittering silver-and-gold boomtown... only a Builder could pull off a comeback like that!");
            }
            break;

        case StoryAct::Moonbrooke:
            if (isChild) {
                addS("Brrr! My nose is freezing in this northern snow! Good thing our walls keep the icy wind out!");
                addS("All the soldiers look so serious lately... I hope the fighting ends soon so everyone can play in the snow instead!");
            } else if (isElder) {
                addS("War leaves a heavy frost on people's hearts, {YOU}. Keep lighting warm braziers and reminding folks what peace feels like.");
                addS("I've lived through dark winters before, and sturdy stone paired with steady trust always outlasts the siege.");
            } else {
                addS("The snowstorms up north bite straight through your cloak, yet nothing chills the blood faster than hearing Hargon's war horns.");
                addS("Folks in Moonbrooke are jumpy with all the talk of spies and traitors -- still, watching you rebuild the castle walls gives everyone hope.");
                addS("Keep the traps primed, the cannons loaded, and the stew pots hot! No monster army is breaking through a fortress you designed, {YOU}.");
                addS("Even in the middle of a bitter siege, seeing neighbors patch roofs and share rations proves the kingdom isn't beaten yet.");
            }
            break;

        case StoryAct::Malhalla:
            if (isChild) {
                addS("The purple sky feels kinda spooky, {YOU}, yet the monsters helping build the big ship are actually super funny!");
                addS("Are we really going to sail a giant ark right through the stars?! That sounds like the wildest adventure ever!");
            } else if (isElder) {
                addS("Who would ever have dreamed that humans and monsters would stand shoulder to shoulder building an ark against the end of the world?");
                addS("Hold onto your courage, {YOU}. Even at the edge of oblivion, a Builder's hammer sparks new life.");
            } else {
                addS("The sky feels strangely heavy, like the whole world is holding its breath waiting to see if our Ark will fly.");
                addS("Working side by side with monsters who actually want to build instead of destroy... turns everything we thought we knew upside down!");
                addS("Whatever waits at the end of this storm, {YOU}, promise you'll bring everyone back home safely.");
            }
            break;

        case StoryAct::PostGame:
            if (isChild) {
                addS("Everyone still tells bedtime stories about how you and Malroth saved the whole world, {YOU}! It's my favorite story ever!");
                addS("Now that there aren't any scary bad guys left, can we build the biggest playground in history on {ISLAND}?!");
                addS("I want to visit Furrowfield, Khrumbul-Dun, AND Moonbrooke when I grow up! The whole world is ours to explore now!");
            } else if (isElder) {
                addS("To live through Hargon's shadow and wake up in a true Golden Age of peace... I can rest easy knowing the future is bright, {YOU}.");
                addS("Look at folks from Furrowfield, Khrumbul-Dun, and Moonbrooke all laughing together on one shore. You united the whole world, {YOU}.");
            } else {
                addS("Now that the dark prophecies are finished for good, every sunrise feels twice as bright! We're finally building purely for joy!");
                addS("It's wild watching farmers, miners, knights, and gentle monsters all sharing meals in peace. You really changed the world, {YOU}.");
                addS("Heard folks talking about sailing out to Explorer's Shores and even shaping custom Buildertopias! The adventure never really ends, huh?");
                addS("Without Hargon's cult hanging over our heads, families can actually put down deep roots and watch generations grow up safe on {ISLAND}!");
            }
            break;

        default:
            break;
    }

    // B) Island & IoA Region-Specific Atmosphere!
    if (ctx.islandId == 1) {
        if (ctx.islandPlace == 1) {
            addS("Green Gardens really lives up to its name -- rolling meadows, flowing river water, and plenty of room for farms and cottages!");
        } else if (ctx.islandPlace == 2) {
            addS("Scarlet Sands gets toasty at noon, yet the golden desert cliffs and oasis palms look downright majestic at sunset!");
        } else if (ctx.islandPlace == 3) {
            addS("Cerulean Steppe is brisk and snowy, which just makes stepping inside a warm candlelit hall feel ten times cozier!");
        }
    } else if (ctx.islandId == 2) {
        addS("There's a special charm to Furrowfield's rolling hills and windmill breeze -- once you farm here, the valley stays in your heart.");
    } else if (ctx.islandId == 3) {
        addS("Khrumbul-Dun might be all canyon dust and mine tracks, yet nobody throws a lively evening celebration quite like these folks!");
    } else if (ctx.islandId == 4) {
        addS("Snowflakes drifting over Moonbrooke's stone battlements always look dramatic -- just remember to warm your hands by the fire!");
    } else if (ctx.islandId >= 10) {
        addS("Living on a Buildertopia feels like stepping into a tailor-made paradise! You really picked a gorgeous island, {YOU}.");
    }

    // ========================================================================
    // 4) BUILDER BOND DEPTH (Rival / Close Friend / Crush / Sweetheart!)
    // ========================================================================
    if (!isChild && !ctx.isMarriedToBuilder) {
        if (ctx.playerAffinity <= -20) {
            addS("Oh... it's you, {YOU}. Look, I'm busy right now, so let's keep this short, alright?");
            addS("We haven't exactly been seeing eye to eye lately, {YOU}. Give me some space before we argue again.");
            addS("Hmph. Still trying to smooth things over, {YOU}? Gonna take more than small talk after our last disagreement.");
        } else if (ctx.romanceEligible && ctx.playerAffinity >= 75) {
            addS("Every time I spot you walking toward me across {ISLAND}, my heart speeds right up, {YOU}... funny how that never goes away.");
            addS("You know, {YOU}, I've caught myself picturing what a home built just for the two of us would look like...");
            addS("People in town keep smiling knowingly whenever we talk, {YOU}. Honestly? I don't even mind if everyone knows how much I adore you.");
        } else if (ctx.romanceEligible && ctx.playerAffinity >= 55) {
            addS("Oh! H-hey, {YOU}! I wasn't waiting around hoping you'd walk past or anything... well, maybe a tiny bit.");
            addS("Is it weird that chatting with you is always my favorite part of the day, {YOU}? Everything feels lighter when you're around.");
            addS("Wait, let me fix my hair real quick -- okay, hi {YOU}! Got a minute to hang out before you run off building again?");
        } else if (ctx.playerAffinity >= 35) {
            addS("Hey, good to see you, {YOU}! You're honestly one of the easiest people on {ISLAND} to talk to.");
            addS("Whenever I'm having a long day, swapping a few stories with you always sets me straight again, {YOU}.");
            addS("If you ever need someone in your corner on {ISLAND}, {YOU}, you know you can count on me -- no questions asked!");
        }
    }

    // ========================================================================
    // 5) LIVING SOCIAL WEB: PARTNER, CHILDREN, BEST FRIEND, RIVAL & GRIEF!
    // ========================================================================
    if (!ctx.partnerName.empty() && !ctx.isMarriedToBuilder) {
        addS("Have you seen {PARTNER} around today? They saved me the warmest seat by the fire last night -- still makes me smile!");
        addS("{PARTNER} and I stayed up way too late swapping stories under the stars. Life on {ISLAND} is twice as sweet with them beside me!");
        addS("Don't tell {PARTNER} I said this, {YOU}, yet I think I'm the luckiest villager on {ISLAND} having them as my partner.");
        addS("{PARTNER} tried surprising me with breakfast this morning and nearly burned the toast... honestly, it just made me love them more!");
    }

    if (!ctx.childName.empty()) {
        addS("Have you spotted {CHILD} zipping around town today, {YOU}? I swear that kid has twice my energy!");
        addS("Watching {CHILD} grow up safe and happy here on {ISLAND} makes every single chore worth it, {YOU}.");
        addS("{CHILD} asked me twenty questions before breakfast this morning! Funny how fast little ones start thinking for themselves.");
    }

    if (!ctx.bestFriendName.empty()) {
        addS("{FRIEND} and I were laughing our heads off by the town square earlier -- it's so good having a true friend right next door!");
        addS("If you bump into {FRIEND}, tell them I owe them a hot mug of tea after today's shift!");
        addS("I was just trading stories with {FRIEND} about your latest builds, {YOU}. Neither of us can figure out how you work so fast!");
    }

    if (!ctx.rivalName.empty()) {
        addS("Ugh, don't even get me started on {RIVAL} today, {YOU}... I swear they go out of their way to get under my skin!");
        addS("I'm trying to stay polite for the sake of the village, yet {RIVAL} really knows how to push my buttons!");
        addS("If {RIVAL} tries to lecture me about chores one more time this week, I'm going to scream into a pillow!");
    }

    if (!ctx.recentPassedName.empty()) {
        addS("It still feels a little quieter around {ISLAND} since {PASSED} passed on... I'm glad we gave them a peaceful life here, {YOU}.");
        addS("I caught myself thinking about {PASSED} earlier today and smiled. Good neighbors leave a warmth behind that never really fades.");
    }

    // ========================================================================
    // 6) EXPANDED CANONICAL STORY NPC EXTRA LINES (Mood / Time / Story-Aware!)
    //    Only for original unreplaced Story NPCs! Strictly authentic DQB2 voices!
    // ========================================================================
    if (!ctx.speakerIsStory || ctx.isStoryNewcomer || ctx.isStoryHeir) return;
    auto addSt = [&](const char* s) { outStoryExtra.push_back(s); };

    switch (ctx.speakerCharType) {
        case 1: // MALROTH
            addSt("Oi, {YOU}, my fists are itching for action! Think there's anything big and ugly wandering past the ridge?");
            addSt("Everyone else gets excited about curtains and flowerpots -- me, I just like making sure nobody messes with our town.");
            addSt("Hey, if you're heading out past the walls, I'm coming with you. No arguing, got it?");
            if (ctx.dailyMood == DailyMood::Grumpy)
                addSt("Tch, I'm starving and nothing's tried to pick a fight with me all morning! Let's go smash some rocks or grab food, {YOU}.");
            else if (ctx.dailyMood == DailyMood::Sentimental || ctx.dailyMood == DailyMood::Reflective)
                addSt("Weird, huh? I couldn't remember a thing when I washed up on that beach... now I can't imagine life without you and this whole crazy town.");
            else if (tod >= 740.0f && tod < 1140.0f)
                addSt("Still awake, {YOU}? If any spooky ghosts sneak over the fence tonight, I'll send them flying back into the dark!");
            break;

        case 2: // BONANZO
            addSt("Ooh arr, if yer hear me knees poppin' from ten paces off, pay it no mind -- means rain's comin', or maybe I'm just gettin' old!");
            addSt("Proper job on the town square, {YOU}! En't many Builders could get a bunch o' stubborn farmers workin' this smooth!");
            addSt("I caught Britney callin' a cabbage 'legit lush' earlier... blimmin' 'eck, I en't got a clue wot youngsters are sayin' these days!");
            if (ctx.dailyMood == DailyMood::Grumpy)
                addSt("Blimmin' 'eck, me back's stiffer than an oak plank this mornin'! En't a good day to go botherin' an old farmer, {YOU}.");
            else if (tod < 240.0f)
                addSt("Up afore the roosters, eh {YOU}? Proper farmer's hours -- geddon!");
            break;

        case 4: // ROSIE
            addSt("Ooh, {YOU}, I swear the sprouts grow half an inch taller every time you walk past the fields!");
            addSt("Remember how scared everyone was of breakin' Hargon's rules at first? Now look at us -- laughin', buildin', an' harvestin' proper!");
            addSt("Wait till you taste the soup we're makin' tonight, {YOU}! Save room for two whole bowls, will you?");
            if (ctx.dailyMood == DailyMood::Dreamy)
                addSt("Sometimes I close me eyes an' picture the whole wide world covered in green fields an' wildflowers... en't that a lovely thought?");
            break;

        case 5: // CAPTAIN BROWNBEARD
            addSt("Har har! Me compass may spin near strange shores, matey, yet it always points straight back to good company on {ISLAND}!");
            addSt("Ye look like ye could use a sea shanty to lift yer spirits! No? Aw, don't be so salty, {YOU} -- har har!");
            addSt("Checked the hull, patched the sails, and counted the biscuits! Whenever adventure calls, we're ready to make waves!");
            break;

        case 6: // PERRY
            addSt("Blimey, {YOU}, I've been lifting crates all morning and me arms feel like jelly -- reckon I'm getting stronger though!");
            addSt("If anyone told me a year ago I'd be helping rebuild a whole island with a legendary Builder, I'd have laughed 'em outta the barn!");
            addSt("Keep an eye on the eastern rows for me, mate? Swear a sneaky slime was eyeing our pumpkins earlier!");
            break;

        case 7: // WRIGLEY
            addSt("Wriggle, wriggle... oh, don't mind me, {YOU}! Just tasting the morning breeze and checking how moist the soil is!");
            addSt("Folks think worms only care about dirt, yet I love listening to everybody laugh around the bonfire at night too!");
            addSt("If you ever spot a grumpy patch of mud that refuses to bloom, just point ol' Wrigley right at it!");
            break;

        case 14: // LULU
            addSt("This way! Stop dawdling, {YOU} -- a truly magnificent empire requires brisk walking and prompt snack deliveries!");
            addSt("Quite the sight indeed! I must say, Lulutopia is shaping up almost as splendidly as I planned in my royal notebook.");
            addSt("I hope you're grateful for all the brilliant supervision I provide while you do the heavy hammering, {YOU}!");
            if (ctx.dailyMood == DailyMood::Sentimental)
                addSt("Ahem... don't let it go to your head, {YOU}, yet I'm genuinely glad we washed up on that beach together.");
            else if (tod >= 740.0f && tod < 1140.0f)
                addSt("Honestly, {YOU}, what are you doing wandering about at this hour? Beauty sleep is mandatory in Lulutopia!");
            break;

        case 24: // SAFFRON
            addSt("Sit down a second, lovey -- you look half-starved! I've got a fresh pot bubbling away that'll put the pep right back in your boots!");
            addSt("Lillian keeps fretting that I work too hard over the stove, yet cooking for a happy village is the easiest joy in the world!");
            addSt("Got any fresh pumpkins or wheat in that bag, darlin'? I'm itching to test a brand-new pie recipe tonight!");
            break;

        case 26: // LILLIAN
            addSt("Saffy is in the kitchen humming away again -- whenever she starts singing, you know dinner is going to be ever so delicious!");
            addSt("I was a little frightened when everything first changed here, {YOU}, yet seeing everyone care for each other makes me feel so brave now.");
            addSt("Please promise you'll come tell me right away if you catch a chill out in the rain, {YOU}!");
            break;

        case 34: // PASTOR AL
            addSt("Hoho... I caught myself smiling at a butterfly resting on a cabbage leaf this morning. What a gentle miracle this life is.");
            addSt("Long ago, I believed strength meant obedience and ruin. Watching you build taught this old Magus that true strength is kindness.");
            addSt("Whenever the road grows dark, {YOU}, pause and listen to the laughter rising from this village. You brought that light here.");
            if (tod >= 740.0f && tod < 1140.0f)
                addSt("The night sky holds a quiet majesty, does it not, {YOU}? Yet do not neglect thy rest -- tomorrow brings fresh seedlings to tend.");
            break;

        case 57: // BRITNEY
            addSt("Haw haw haw! Did you see that slime bounce straight into a fence earlier, {YOU}? Total ownage, and I didn't even swing my sword!");
            addSt("Okay, real talk, fam -- my arms are legit sore from patrolling all morning. Tell me somebody put fresh food in the kitchen!");
            addSt("Like, wow... remember when I was hiding out by that creaky old windmill? Feels like forever ago now, huh, {YOU}?");
            addSt("I'm, like, low-key proud of how tough everyone in town has gotten. Monsters barely even stand a chance against us anymore!");
            if (ctx.dailyMood == DailyMood::Grumpy)
                addSt("Ugh, bruh, my hair is totally frizzing up from all this humidity. I legit need a long soak in a hot bath right now.");
            else if (ctx.dailyMood == DailyMood::Sentimental)
                addSt("Hey, {YOU}... thanks for pulling me out of that windmill back then. Like, seriously -- I'm really glad I came here with you.");
            else if (tod >= 740.0f && tod < 1140.0f)
                addSt("Bruh, why are you still up building in the dark? Even monsters are probably taking a nap right now, fam!");
            break;

        case 59: // CLAYTON
            addSt("Blimey, {YOU}, I finally got that crooked shelf sitting dead level! S'pose watching a real Builder does rub off on a fella!");
            addSt("Er, well... I used to think staying quiet in the back was safest, yet pitching in with everybody feels a whole lot better.");
            addSt("If you ever spot a clever wooden joint or new blueprint on your travels, do show me, {YOU} -- I'd love to study it!");
            break;

        case 89: // MOLLY
            addSt("Hah! Fresh bread, open skies, and zero skeleton wardens barking orders -- kiddo, you don't know how sweet freedom tastes!");
            addSt("Don't worry about an old toughie like me, {YOU}. Anyone who survived Skelketraz can handle a few weeds and cheeky slimes!");
            break;

        case 105: // DEN
            addSt("Nothing beats watching the younger lads work up an honest sweat while an old foreman supervises from a comfy stool, eh mate?");
            addSt("If the tavern's lively and the barrels are full, you know a town's heart is beating strong, {YOU}!");
            break;

        case 106: // MAGROG
            addSt("Hmph! Quit hovering near me forge, {YOU}! ...What? No, I'm not making anything special for anyone, I'm just keeping me hands busy!");
            addSt("Tch! Everybody keeps saying I'm softening up since moving here. Ridiculous! I'm just as gruff as I ever was -- now go eat something warm!");
            break;

        case 107: // SERGE
            addSt("Oh, darling, I simply cannot decide whether the afternoon light flatters the stone arches or the flower beds more!");
            addSt("Do promise me we'll host a proper evening soiree soon, {YOU} -- a thriving town deserves music, candlelight, and grace!");
            break;

        case 110: // DOUGIE
            addSt("Muscles solve everything, mate! Well, muscles, teamwork, and a heart big enough to cheer on all yer neighbors!");
            addSt("Every time I see folks helping each other haul stone, I swear I'm gonna start blubbering all over again! Oh yeah!");
            break;

        case 111: // BABS
            addSt("You've got such a warm way of bringing folks together, {YOU}. Even the grumpiest miners brighten up when you walk into the room!");
            addSt("Whenever you need a breather from all that building, stop by for a cool drink and a chat -- we're always cheering for you!");
            break;

        case 116: // DIGBY
            addSt("Me pick's me best mate, yet a good Builder's worth ten mines full o' gold! Keep swinging that hammer, {YOU}!");
            addSt("Wot we need's a round of hearty stew after today's shift -- I'm knackered, mate, and I en't ashamed to admit it!");
            break;

        case 217: // ORDELIA
            addSt("We heard the birds singing at dawn today, {YOU}! Down in the dark caves, we never knew morning could sound so sweet!");
            addSt("We were just wondering if any more gentlemen with splendid, bushy beards might move to {ISLAND} soon. One can always hope!");
            break;

        case 256: // KING OF MOONBROOKE
        case 561:
            addSt("A monarch's greatest joy is walking freely among cheerful citizens without a single war horn echoing in the hills.");
            addSt("Stand tall, good Builder -- every sturdy roof you raise writes another proud page in our realm's history.");
            break;

        case 257: // JEREMIAH
            addSt("Fascinating! I've filled twelve fresh pages cataloging the architectural evolution of {ISLAND} this week alone, {YOU}.");
            addSt("Future scholars will marvel at how swiftly barren ruins blossomed beneath a single Builder's hands.");
            break;

        case 258: // ESTHER
            addSt("May quiet peace settle over your shoulders tonight, {YOU}. You give so much of yourself to everyone here.");
            addSt("Lighting the evening candles feels far gentler now that we pray in gratitude rather than fear.");
            break;

        case 261: // WARWICK
            addSt("Ahem! Stand back, citizens -- I am conducting a vital tactical stroll! ...Wait, was that a branch snapping?!");
            addSt("Naturally, our defenses remain airtight under my vigilant gaze, {YOU} -- though an extra thick stone wall never hurts!");
            break;

        case 269: // ANESSA
            addSt("Morale across {ISLAND} is remarkably high today, Builder. Credit where it is due -- your leadership sets the standard.");
            addSt("Even in peaceful times, keeping a sharp watch and steady routine protects everything our people love.");
            break;

        default:
            break;
    }
}

} // namespace LifeSimDialogue
