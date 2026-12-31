# DQB2 Mod Manager — Windows beta candidate

## English

The beta.6 GitHub loader ZIP uses the archive-redirect beta build. The standard
source build omits archive redirection and room labels. Choose one startup
language pack and restart. Schema 1 keeps the original room prefixes. Schema 2
can provide size and ambience forms on the verified Steam EU 1.7.3d build.
Schema 3 can also provide a verified, data-only animated battle banner.
Older beta.5 loaders cannot activate a schema 3 pack. See [the author guide](BATTLE-BANNER.md).
Use only the companion DLLs from the same beta.6 release as the loader.
For custom builds, compile the host and companions together. Back up old files
and preserve mod data. Never mix DLLs across builds.

**This is a beta for backed-up saves, not a guarantee of safe mod removal.**
The manager, World Clock, Life Sim, Quests and optional interface
translations are separate packages. Install only the items you want.

### Install the manager

1. Close Dragon Quest Builders 2. In Steam: right-click the game > Manage >
   Browse local files. This is the folder containing DQB2_EU.exe,
   DQB2.exe or DQB2_AS.exe.
2. If dinput8.dll already exists, stop. It may be an FPS unlocker or another
   loader. Back up the original DLL separately and do not overwrite an
   unknown proxy. Make a backup of your saves.
3. Extract the **DQB2-Mod-Manager** ZIP into the game folder. The ZIP
   contains the loader DLL, not any gameplay mod. The manager creates its
   own mods directory on the first launch.
4. Start the game normally through Steam. The small Mods indicator appears
   on the title screen. F1 or Insert opens the manager in-game.

No Python, PowerShell or separate launcher is required for this ZIP.
The loader and C++ companions need the Microsoft Visual C++ x64 runtime
matching Visual Studio 2022. If Windows reports a missing MSVCP140 or
VCRUNTIME140 DLL, install the official x64 Visual C++ Redistributable
from Microsoft; do not download individual DLLs from unofficial sites.

The loader menu was tested on all three official executable names.
These native gameplay packages and archive routing are restricted to the
verified Steam EU build. Unsupported editions will not activate them.

### Install and enable optional mods

Close the game. Extract each desired mod ZIP to the same game folder,
preserving its mods subdirectory. Do not mix the C++ companion DLLs
from different loader builds. Restart normally, then enable the mod in F1.
Mods are discovered without executing their native code. A new package
does not activate itself.

Life Sim and Quests are experimental persistent mods. Back up your native
saves and the manager's mods/revision-preview directory **together** while
the game is closed. To enable a persistent mod, load the intended save and
accept the risks. The manager creates a verified private backup of the selected
slot and existing revision catalog before activating the first persistent mod
in a verified world. If files change since the load or the backup cannot be
verified, activation is refused; reload the intended save. Only allow fresh mod
state when you explicitly want a new state if no exact snapshot exists (required
for first use). Choose This world only, or Enable and remember for the same
local save account and unchanged package across verified loads. Returning to the
title retires the live instances; remembered choices are reapplied only after a
verified load and a new backup. Disabling revokes the remembered choice for the
current account. Replacing a package requires new consent. Backups are stored
locally under mods/save-backups; incomplete .partial folders are not valid
backups. Keep independent offline backups; automatic local copies do not undo
native gameplay changes or replace a full account backup.

### Language packs

A language author must supply a data-only manifest and instructions or
a builder that generates the archive pair from your own installed game.
Do not copy LINKDATA files from another player's game. Once a compatible
local package is present, start normally, select it under Startup packages
in F1, close the game, and start it again. It should now use the chosen
language. Changing the choice again also requires a restart. The optional
Bulgarian interface JSON catalogs can be extracted independently; these
do not translate the original game by themselves.

### Optional standalone Save Recovery (AcTePuKc)

The separate DQB2-Save-Recovery ZIP is an offline Windows x64 tool, not a
gameplay mod. Extract anywhere suitable and run DQB2-Save-Recovery.exe only
with the game closed and Steam Cloud sync finished. It verifies the account
and selected slot, creates an Undo copy first, and restores only a completed
compatible backup. See the [Save Recovery guide](SAVE-RECOVERY.md) for the
full procedure and limitations. Keep independent backups. It does not
automatically activate or disable mods.

### Remove or recover

Close the game first. Disable runtime mods before removing their own
package directory; keep private state and saves backed up. To remove the
manager, back up its mods directory and remove only the dinput8.dll you
installed from this ZIP. If you replaced an older proxy, restore your
own verified original backup. Never remove original game files or native
save files. Restoring an unmodded game state may require restoring a
pre-mod save backup and the matching mod state.

There is no remote diagnostic upload. Logs and mod state may contain
character names and private details. Do not upload them unredacted.
The loader and plugins are native unsandboxed code. Only use trusted DLLs.

Manual save capture, exact reload and independent disabling were verified.
Actual companion autosaves and unusual travel transitions remain beta
coverage. Never consider the removal of a persistent mod a save rollback.

## Български

Пакетът от GitHub за beta.6 включва пренасочване на архивите. Стандартната
сборка от изходния код няма тази функция. Изберете един езиков пакет и
рестартирайте играта. При schema 1 представките за стаите остават оригинални.
При schema 2 пакетът може да задава размер и атмосфера за Steam EU 1.7.3d.
При schema 3 може да задава и локализиран анимиран надпис за битките.
Зареждачът beta.5 не може да активира пакет schema 3.
Използвайте само DLL файловете на модовете от същото издание beta.6.
При собствена компилация изградете мениджъра и модовете заедно. Пазете
резервни копия и данните на модовете. Не смесвайте различни сборки.

**Това е бета версия. Направи резервно копие на записите си.**
Зареждачът, часовникът, Life Sim, Quests и преводите на интерфейса се
предлагат отделно.

1. Затвори играта. В Steam избери играта > Manage > Browse local files.
2. Ако вече има dinput8.dll, не го заменяй на сляпо. Може да е друг мод.
   Направи резервно копие на оригиналната DLL и на записите.
3. Разархивирай архива на зареждача в папката на играта. Стартирай
   нормално през Steam. F1 или Insert отваря мениджъра.
4. За останалите модове: затвори играта, разархивирай желания пакет в
   същата папка и стартирай отново. Активирай избрания мод от F1.

Не са нужни Python, PowerShell или отделен стартер. На Windows може да е
необходим официалният Microsoft Visual C++ x64 Redistributable.

Езиковите пакети се активират от менюто Startup packages. Първо стартирай
играта, включи пакета, затвори я и я стартирай наново. Преводите на
интерфейса на модовете са отделни JSON файлове. Не съдържат превода на
самата игра. Езиковият кеш трябва да бъде създаден от твоите собствени
инсталирани игрови файлове.

Life Sim и Quests са експериментални. Направи общо резервно копие на
записите и данните на модовете в mods/revision-preview, докато играта е
затворена. В зареден свят потвърди рисковете. Зареждачът създава отделно проверено копие на текущия слот.
Не разрешавай ново състояние, ако искаш да възстановиш старото.
Изключването на мод не отменя промени, които играта вече е записала.

За премахване: затвори играта, запази данните и премахни само файловете
на съответния пакет. За зареждача премахни само неговия dinput8.dll.
Не изтривай оригиналните игрови файлове или записи.

Менюто на зареждача е проверено с трите версии на EXE файла. Нативните
модове и езиковите пакети са ограничени до проверената Steam EU версия.
Ръчният запис и възстановяване са проверени с реалните модове.
Автоматичните записи с активни модове и необичайните преходи остават
част от допълнителното бета тестване. Не споделяй лични записи или логове.

## Credits

Original SDK and Life Sim / Quests: jerue963410Ai (MIT).
Community loader changes and integration: AcTePuKc.
The original MIT license and third-party license notices accompany each
archive. No original game files, saves or cache archives are distributed.


### Запомняне на съгласие за постоянни модове

В прозореца за съгласие „Разбирам и приемам рисковете“ е задължително.
„Разрешавам ново състояние“ е нужно само когато няма точно съвпадащ запис на
мода, включително първото активиране. Избери „Само за този свят“ или „Активирай
и запомни“. Запомненият избор важи за същия локален акаунт и непроменен
манифест и DLL. При зареждане на друг проверен запис зареждачът прави локално
резервно копие преди активиране. При непроверен, променен или незавършен
запис активирането се отказва. За изключване на запомнения мод зареди запис
от съответния акаунт и премахни отметката. Копията се съхраняват в
mods/save-backups и не се възстановяват автоматично. Папките с окончание
.partial не са завършени резервни копия. Пази и собствен независим архив
на всички записи.

### Optional offline recovery utility

DQB2-Save-Recovery is a separate experimental ZIP, not a runtime mod.
See SAVE-RECOVERY.md for the backup picker, account/slot verification,
and Undo instructions. Close the game before restoring anything.

**Незадължителен инструмент Save Recovery (AcTePuKc):** отделният ZIP съдържа самостоятелно приложение за възстановяване на проверени резервни копия, без Python. Използвай го само при напълно затворена игра и след приключване на Steam Cloud. Виж инструкциите в архива на инструмента. Не е необходим за обикновена игра.
