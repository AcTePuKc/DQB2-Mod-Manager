# DQB2 Save Recovery — experimental offline utility

This is a Windows x64 standalone utility, separate from the Mod Manager.
The optional recovery ZIP can be extracted and run outside the game's mods
folder. The beta.4 through beta.6 managers create compatible local snapshots.
It uses no network, Python, or game process. Use it only with the game closed. The manager creates snapshots
under mods/save-backups. Do not select a .partial directory. A snapshot is
not a guarantee that all native effects of a mod can be reversed without
restoring the original pre-mod state.

1. Disable any remembered persistent mods that you do not want activated after
   recovery. Close all editions of the game and wait for Steam Cloud to finish.
2. Run DQB2-Save-Recovery.exe and choose a completed backup directory (or an
   Undo directory ending in .undo).
3. Choose the **original account's SD directory**, the directory containing
   B00, B01 and B02. The utility checks the same private directory identity
   recorded by the loader, not the character name or slot number alone.
4. Review the slot and file counts. Confirm only if this is the intended
   recovery; choosing No or Cancel does not change the game.
5. The tool verifies hashes, creates a new verified Undo copy of the current
   slot and catalog, stages the replacement, and changes only the selected
   slot and its corresponding catalog scope.
6. If you need to undo the recovery, close the game and select the newly
   created .undo directory in the same utility.

An earlier backup from another account or damaged/incomplete data is refused.
If an operation reports that it cannot be verified, do not reopen the game;
keep the Undo directory and transaction journal, then use the Undo copy with
the game closed. Never delete native save directories or copy the entire old
catalog over the current one manually. Steam Cloud and interrupted external
storage behavior have not been fully tested. Byte-exact restore/Undo also passed on disposable copies of real-format native saves, never on the player’s actual save directory. Keep independent offline backups.

Command-line (optional): use --inspect BACKUP_DIR SD_DIR for read-only preflight,
or --apply BACKUP_DIR SD_DIR with typed confirmation. No operation automatically
restores a save or modifies remembered consent.

## Български

Инструментът е отделен от зареждача и работи само при затворена игра.
Не се нуждае от Python или интернет.

- Първо изключи модовете, които не желаеш да се активират след
  възстановяването. Затвори играта и изчакай синхронизирането в Steam.
- Стартирай DQB2-Save-Recovery.exe. Избери завършена папка от
  mods/save-backups (или папка с окончание .undo за отмяна).
- Избери оригиналната папка SD на акаунта си, съдържаща B00, B01 и B02.
  Инструментът проверява идентичността на акаунта и точния слот.
- Прегледай информацията и потвърди само при правилния запис. Преди смяната
  се създава ново проверено копие за отмяна. Другите записи и техните
  състояния на модовете не се променят.
- За отмяна използвай новата папка .undo. Не използвай незавършени
  .partial папки. Ако проверката се провали, не пускай играта, докато
  не възстановиш провереното Undo копие.

Експериментално приложение. Синтетичните тестове за възстановяване, отмяна,
грешен акаунт и повреден архив са успешни. Проверено е и върху работни копия на реални игрови записи, без промени на истинските записи. Не е проверено възстановяване в активната инсталация. Пази независим архив на записите.
