# What the game data uses, and what we handle

A data-driven inventory of everything Morrowind.esm, Tribunal.esm and Bloodmoon.esm (and their BSAs) actually use, set against what Ashlands handles today. It sets the scope of the remaining work.

- Every count comes from our own tools run on the shipped data (clean room: no other engine was consulted).
- Status columns come from reading our code: `Ashlands/Plugins/AshImport/Source/AshRuntime/Private/AshScripts.cpp` (script functions), `AshDialogue.cpp` (dialogue conditions, text variables), the VM core in `Source/AshFormats/src/script/Vm.cpp`, the importer and `docs/importer.md`. They are a snapshot as of commit `a1f241c`.
- Status words: **implemented** (does what the data needs), **partial** (works for the common case; the note says what is missing), **stub** (accepted and ignored, or a fixed answer), **missing** (falls through to the "Not implemented yet" counter and returns 0).
- MW, TR, BM = Morrowind.esm, Tribunal.esm, Bloodmoon.esm.

## Summary

| Area | Used by the data | Implemented | Partial | Stub | Missing |
|---|---|---|---|---|---|
| Script functions (SCPT + INFO result scripts) | 259 names (258 real, plus the typo `GetStat`), 27,144 calls | 134 (22,348 calls) | 27 (1,042 calls) | 5 (115 calls) | 93 (3,639 calls) |
| Dialogue condition functions (SCVR type 1) | 42 codes, 7,161 conditions | 22 (5,171) | 1 (21) | 2 (95) | 17 (1,874; they read 0) |
| Other SCVR condition kinds | 11 kinds, 29,495 conditions | 10 kinds | | Dead (1,956: always 0) | |
| Text variables (%Name, ^Action) | 28 tokens (plus 3 printf formats in GMSTs) | 21 | 3 | 4 | 0 |
| Magic effects | 139 of 143 effects, in 1,068 SPEL, 796 ENCH, 266 ALCH, 133 INGR | 0 | | | all |
| NIF block types | 52 types in 7,482 files (all parse) | 13 used | 3 | | 36 parsed but ignored, not rendered or not played |
| Animation groups in text keys | 152 groups, 70 key kinds | 25 groups imported | | | 127 groups |

By calls, 82% of script function calls hit implemented functions, 4% partial, 14% stub or missing. The biggest missing ones: SetFight (630), ModPCFacRep (576), ShowMap (543), ModReputation (236), ModFight (135), Cast (132), PositionCell (117), PCRaiseRank (115), PlayGroup (104), HasSoulGem (85).

Whole systems with no runtime yet: magic (effects, casting, enchantments, potions, diseases), factions (membership, rank, reputation, expulsion), path grids, saves, levelling, barter and services, alchemy / enchanting / repair / training / travel, werewolves (Bloodmoon), object animation (NIF controllers, particles), `PlayGroup` animation from scripts, map, rest/sleep, Bink video, expansion start scripts (SSCR).

## How to reproduce

From `D:/SteamLibrary/steamapps/common/Morrowind/Data Files/`, with `E=build/AshFormats/Release/esmdump.exe` and `N=build/AshFormats/Release/nifsurvey.exe` (paths relative to the repo):

```
$E inv-records    Morrowind.esm Tribunal.esm Bloodmoon.esm   # §1
$E inv-scripts    Morrowind.esm Tribunal.esm Bloodmoon.esm   # §2, §12
$E inv-conditions Morrowind.esm Tribunal.esm Bloodmoon.esm   # §3
$E inv-textvars   Morrowind.esm Tribunal.esm Bloodmoon.esm   # §4
$E inv-magic      Morrowind.esm Tribunal.esm Bloodmoon.esm   # §5
$E inv-items      Morrowind.esm Tribunal.esm Bloodmoon.esm   # §6
$E inv-ai         Morrowind.esm Tribunal.esm Bloodmoon.esm   # §7
$N textkeys   Morrowind.bsa Tribunal.bsa Bloodmoon.bsa       # §8
$N blockfiles Morrowind.bsa Tribunal.bsa Bloodmoon.bsa       # §9
$E inv-globals    Morrowind.esm Tribunal.esm Bloodmoon.esm   # §10
$E inv-world      Morrowind.esm Tribunal.esm Bloodmoon.esm   # §11
$E scripts        Morrowind.esm Tribunal.esm Bloodmoon.esm   # parse check: 1,231 scripts + 17,144 fragments, 0 failures
```

The `inv-*` commands live in `Source/AshFormats/tools/esmdump_inventory.cpp`; `textkeys` and `blockfiles` in `tools/nifsurvey.cpp`. Each prints markdown; the counts below are their output. The status columns and categories were added by hand from the code.

Counts per file are of the records as stored in that file. Tribunal and Bloodmoon also re-store some Morrowind.esm records (for example GMSTs and INFOs), so per-file numbers do not always add up to distinct things in the merged game.

## 1. Record types

Command: `esmdump inv-records <masters>`. "Parsed" means `Source/AshFormats` decodes the record into typed data.

| Record | Morrowind.esm | Tribunal.esm | Bloodmoon.esm | Total | Parsed by AshFormats | Used in game |
|---|---|---|---|---|---|---|
| ACTI | 697 | 202 | 346 | 1245 | yes | yes: placed, scripts, activation |
| ALCH | 258 | 6 | 2 | 266 | yes (effects) | partial: carried items; drinking has no effect |
| APPA | 22 | 0 | 5 | 27 | yes | partial: carried items; no alchemy |
| ARMO | 280 | 96 | 79 | 455 | yes | yes: equip, armour rating, NPC dress |
| BODY | 1125 | 94 | 168 | 1387 | yes | yes: actor body parts |
| BOOK | 574 | 49 | 44 | 667 | yes | yes: reading; skill books and scroll casting not yet |
| BSGN | 13 | 0 | 0 | 13 | yes | partial: chosen in character creation; signs grant no spells yet |
| CELL | 2538 | 121 | 276 | 2935 | yes | yes: world, doors, references; ownership and locks partly |
| CLAS | 77 | 5 | 1 | 83 | yes | yes: character creation, NPC stats |
| CLOT | 510 | 31 | 42 | 583 | yes | yes: equip, NPC dress |
| CONT | 890 | 104 | 133 | 1127 | yes | yes: contents, Take All; no ownership, restocking |
| CREA | 260 | 97 | 75 | 432 | partial: AI_W only of the AI packages | yes: placement, wander, combat |
| DIAL | 2358 | 893 | 860 | 4111 | yes | yes |
| DOOR | 140 | 87 | 95 | 322 | yes | yes |
| ENCH | 708 | 46 | 42 | 796 | yes | no: enchantments have no effect |
| FACT | 22 | 3 | 2 | 27 | yes | partial: names and ranks for text; no player membership |
| GLOB | 73 | 34 | 38 | 145 | partial: value kept as float, type letter not applied | yes |
| GMST | 1449 | 101 | 102 | 1652 | yes | partial: 27 settings read by our code |
| INFO | 23693 | 6757 | 6504 | 36954 | yes | yes |
| INGR | 95 | 12 | 26 | 133 | yes | partial: carried items; eating and alchemy not yet |
| LAND | 1390 | 0 | 150 | 1540 | yes | yes: terrain |
| LEVC | 116 | 5 | 53 | 174 | yes | partial: resolved once at import, deterministic |
| LEVI | 227 | 12 | 49 | 288 | yes | yes: container and actor inventories |
| LIGH | 574 | 44 | 74 | 692 | yes | yes: lights; carrying partial |
| LOCK | 6 | 0 | 0 | 6 | yes | partial: carried items; no lockpicking |
| LTEX | 107 | 13 | 39 | 159 | yes | yes |
| MGEF | 137 | 1 | 4 | 142 | no | no |
| MISC | 536 | 55 | 76 | 667 | yes | yes: items, keys flag decoded; soul gems not |
| NPC_ | 2675 | 159 | 215 | 3049 | partial: AI_W only of the AI packages; DODT travel and CNDT not decoded | yes: placement, dialogue, combat |
| PGRD | 1194 | 89 | 103 | 1386 | no | no: wander and combat move in straight lines |
| PROB | 6 | 0 | 0 | 6 | yes | partial: carried items; no trap disarming |
| RACE | 10 | 0 | 0 | 10 | yes | yes |
| REGN | 9 | 1 | 6 | 16 | yes | yes: weather chances, region sounds; sleep creatures not |
| REPA | 6 | 0 | 4 | 10 | yes | partial: carried items; no repair |
| SCPT | 632 | 263 | 336 | 1231 | yes: source text compiled by our compiler (SCDT bytecode deliberately ignored) | yes |
| SKIL | 27 | 0 | 0 | 27 | yes | yes |
| SNDG | 168 | 65 | 65 | 298 | yes | yes: creature footsteps and moans |
| SOUN | 430 | 77 | 100 | 607 | yes | yes |
| SPEL | 990 | 45 | 33 | 1068 | yes | partial: AddSpell/GetSpell bookkeeping; no casting or abilities |
| SSCR | 0 | 3 | 1 | 4 | no | no: the 4 expansion start scripts are not started |
| STAT | 2788 | 355 | 517 | 3660 | yes | yes |
| TES3 | 1 | 1 | 1 | 3 | yes | yes: header, masters |
| WEAP | 485 | 74 | 110 | 669 |  |  |

All 42 types are read by `EsmFile`; only MGEF, PGRD and SSCR are not decoded at all. Of the subrecords inside decoded records, the notable gaps are NPC_/CREA AI packages other than AI_W (AI_T, AI_F, AI_E, AI_A), NPC_ travel destinations (DODT) and CNDT, and MGEF entirely (icons, particle textures, sounds, visual effects, base cost, flags).

## 2. Script functions

Command: `esmdump inv-scripts <masters>`. The parser reads all 1,231 SCPT records and all 17,144 INFO result scripts (BNAM) without a failure.

Columns: **Uses** = calls in all sources; **Scripts** = distinct SCPT records that call it; **Results** = distinct INFO result scripts that call it; MW / TR / BM = calls per file. Sorted by uses within each category.

Statuses were read from `AshScripts.cpp` (`FAshUnrealHost::call`), `Vm.cpp` (the core: GetSecondsPassed, Random, GetSquareRoot, StartScript, StopScript, ScriptRunning) and `UAshDialogueSubsystem::HandleCall` (Choice, Goodbye, AddTopic, Mod/Set/GetDisposition, ForceGreeting). The stat family (`Get`/`Set`/`Mod`/`ModCurrent` + Health, Magicka, Fatigue, an attribute or a skill) is handled generically; `Set`/`Mod` of an attribute on the player is only logged.

| Category | Implemented | Partial | Stub | Missing |
|---|---|---|---|---|
| Dialogue, journal, factions | 13 | 0 | 0 | 12 |
| World objects | 4 | 4 | 1 | 6 |
| Items | 3 | 1 | 0 | 2 |
| Stats | 56 | 13 | 0 | 2 |
| Combat | 5 | 3 | 1 | 2 |
| AI | 2 | 4 | 1 | 8 |
| Movement and position | 10 | 0 | 0 | 21 |
| Magic | 1 | 2 | 0 | 17 |
| Crime and stealth | 5 | 0 | 0 | 4 |
| World, time, weather | 0 | 0 | 0 | 8 |
| Sound, music, video, animation | 8 | 0 | 2 | 6 |
| Player and interface | 21 | 0 | 0 | 0 |
| Script control | 6 | 0 | 0 | 0 |
| Werewolf (Bloodmoon) | 0 | 0 | 0 | 5 |

#### Dialogue, journal, factions

| Function | Uses | Scripts | Results | MW | TR | BM | Status | Note |
|---|---|---|---|---|---|---|---|---|
| Journal | 4472 | 385 | 3801 | 3100 | 622 | 750 | implemented |  |
| Goodbye | 1889 | 0 | 1889 | 740 | 645 | 504 | implemented |  |
| ModDisposition | 1819 | 9 | 1763 | 1374 | 275 | 170 | implemented |  |
| GetJournalIndex | 1452 | 556 | 0 | 530 | 274 | 648 | implemented |  |
| Choice | 1440 | 0 | 1440 | 1048 | 267 | 125 | implemented |  |
| ModPCFacRep | 576 | 2 | 569 | 523 | 6 | 47 | missing |  |
| ShowMap | 543 | 2 | 454 | 520 | 11 | 12 | missing |  |
| MessageBox | 432 | 174 | 13 | 293 | 72 | 67 | implemented |  |
| AddTopic | 274 | 20 | 108 | 190 | 61 | 23 | implemented |  |
| ModReputation | 236 | 14 | 219 | 231 | 3 | 2 | missing |  |
| Say | 199 | 84 | 0 | 140 | 36 | 23 | implemented |  |
| SetDisposition | 164 | 17 | 119 | 112 | 33 | 19 | implemented |  |
| ForceGreeting | 161 | 98 | 27 | 97 | 17 | 47 | implemented |  |
| PCRaiseRank | 115 | 7 | 73 | 82 | 5 | 28 | missing |  |
| SayDone | 79 | 24 | 0 | 48 | 26 | 5 | implemented |  |
| GetButtonPressed | 76 | 48 | 0 | 56 | 14 | 6 | implemented |  |
| ClearInfoActor | 56 | 0 | 56 | 52 | 4 | 0 | missing |  |
| GetPCRank | 43 | 26 | 0 | 42 | 0 | 1 | missing |  |
| PCClearExpelled | 28 | 1 | 27 | 24 | 0 | 4 | missing |  |
| ModFactionReaction | 19 | 1 | 7 | 19 | 0 | 0 | missing |  |
| PCJoinFaction | 15 | 1 | 14 | 15 | 0 | 0 | missing |  |
| PCExpell | 11 | 0 | 11 | 7 | 0 | 4 | missing |  |
| RaiseRank | 2 | 1 | 1 | 2 | 0 | 0 | missing |  |
| GetDisposition | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| PCExpelled | 1 | 1 | 0 | 1 | 0 | 0 | missing |  |

#### World objects

| Function | Uses | Scripts | Results | MW | TR | BM | Status | Note |
|---|---|---|---|---|---|---|---|---|
| Disable | 919 | 400 | 63 | 324 | 221 | 374 | implemented |  |
| Enable | 637 | 303 | 116 | 170 | 209 | 258 | implemented |  |
| GetDisabled | 441 | 230 | 0 | 91 | 76 | 274 | implemented |  |
| OnActivate | 281 | 259 | 0 | 142 | 75 | 64 | implemented |  |
| Activate | 147 | 119 | 0 | 49 | 54 | 44 | partial | doors, items, containers, corpses and NPC dialogue; other activators do nothing |
| PlaceAtPC | 38 | 16 | 7 | 15 | 17 | 6 | missing |  |
| PlaceItem | 37 | 24 | 0 | 0 | 3 | 34 | missing |  |
| DontSaveObject | 27 | 27 | 0 | 25 | 1 | 1 | stub / no-op | no saves yet |
| Lock | 19 | 18 | 1 | 13 | 4 | 2 | partial | doors only; containers not yet |
| Unlock | 17 | 17 | 0 | 14 | 2 | 1 | partial | doors only |
| SetDelete | 10 | 10 | 0 | 0 | 2 | 8 | missing |  |
| Drop | 6 | 3 | 0 | 6 | 0 | 0 | missing |  |
| PlaceAtMe | 6 | 2 | 0 | 0 | 0 | 6 | missing |  |
| GetLocked | 4 | 4 | 0 | 1 | 1 | 2 | partial | doors only |
| PlaceItemCell | 1 | 1 | 0 | 0 | 1 | 0 | missing |  |

#### Items

| Function | Uses | Scripts | Results | MW | TR | BM | Status | Note |
|---|---|---|---|---|---|---|---|---|
| AddItem | 1834 | 77 | 1290 | 1271 | 293 | 270 | implemented |  |
| RemoveItem | 1295 | 82 | 849 | 829 | 283 | 183 | implemented |  |
| GetItemCount | 295 | 124 | 0 | 156 | 102 | 37 | implemented |  |
| HasSoulGem | 85 | 4 | 0 | 85 | 0 | 0 | missing |  |
| RemoveSoulGem | 42 | 2 | 0 | 42 | 0 | 0 | missing |  |
| HasItemEquipped | 2 | 2 | 0 | 0 | 0 | 2 | partial | player only |

#### Stats

| Function | Uses | Scripts | Results | MW | TR | BM | Status | Note |
|---|---|---|---|---|---|---|---|---|
| GetHealth | 94 | 69 | 0 | 46 | 22 | 26 | implemented |  |
| SetHealth | 77 | 37 | 3 | 19 | 34 | 24 | implemented |  |
| ModHealth | 27 | 16 | 0 | 5 | 8 | 14 | implemented |  |
| GetRace | 22 | 3 | 0 | 22 | 0 | 0 | implemented |  |
| Resurrect | 16 | 10 | 0 | 1 | 2 | 13 | implemented |  |
| ModCurrentHealth | 12 | 9 | 0 | 11 | 0 | 1 | implemented |  |
| GetLevel | 10 | 3 | 0 | 0 | 7 | 3 | missing |  |
| ModMercantile | 10 | 1 | 9 | 10 | 0 | 0 | implemented |  |
| ModFatigue | 9 | 6 | 0 | 3 | 2 | 4 | implemented |  |
| ModStrength | 9 | 4 | 2 | 7 | 2 | 0 | partial | attribute change on the player is logged, not applied |
| GetFatigue | 8 | 5 | 0 | 1 | 3 | 4 | implemented |  |
| ModRestoration | 7 | 7 | 0 | 7 | 0 | 0 | implemented |  |
| ModSpeed | 7 | 4 | 0 | 5 | 2 | 0 | partial | attribute change on the player is logged, not applied |
| SetFatigue | 7 | 5 | 1 | 1 | 6 | 0 | implemented |  |
| ModWillpower | 5 | 3 | 0 | 5 | 0 | 0 | partial | attribute change on the player is logged, not applied |
| SetMagicka | 4 | 3 | 0 | 4 | 0 | 0 | implemented |  |
| SetMarksman | 4 | 3 | 0 | 4 | 0 | 0 | implemented |  |
| ModAgility | 3 | 2 | 0 | 3 | 0 | 0 | partial | attribute change on the player is logged, not applied |
| ModBlock | 3 | 2 | 0 | 1 | 2 | 0 | implemented |  |
| ModEndurance | 3 | 2 | 0 | 3 | 0 | 0 | partial | attribute change on the player is logged, not applied |
| ModMagicka | 3 | 2 | 0 | 3 | 0 | 0 | implemented |  |
| ModMediumArmor | 3 | 2 | 0 | 1 | 2 | 0 | implemented |  |
| GetMagicka | 2 | 1 | 0 | 2 | 0 | 0 | implemented |  |
| GetMarksman | 2 | 1 | 0 | 2 | 0 | 0 | implemented |  |
| GetSecurity | 2 | 2 | 0 | 2 | 0 | 0 | implemented |  |
| GetSneak | 2 | 2 | 0 | 0 | 2 | 0 | implemented |  |
| GetStrength | 2 | 2 | 0 | 1 | 1 | 0 | implemented |  |
| ModAxe | 2 | 1 | 1 | 2 | 0 | 0 | implemented |  |
| ModCurrentFatigue | 2 | 2 | 0 | 1 | 1 | 0 | implemented |  |
| ModIntelligence | 2 | 1 | 0 | 2 | 0 | 0 | partial | attribute change on the player is logged, not applied |
| ModLuck | 2 | 1 | 0 | 2 | 0 | 0 | partial | attribute change on the player is logged, not applied |
| ModPersonality | 2 | 1 | 0 | 2 | 0 | 0 | partial | attribute change on the player is logged, not applied |
| ModShortBlade | 2 | 1 | 0 | 0 | 2 | 0 | implemented |  |
| SetAgility | 2 | 2 | 0 | 1 | 0 | 1 | partial | attribute change on the player is logged, not applied |
| SetAthletics | 2 | 2 | 0 | 2 | 0 | 0 | implemented |  |
| SetBlock | 2 | 2 | 0 | 2 | 0 | 0 | implemented |  |
| SetLongBlade | 2 | 2 | 0 | 2 | 0 | 0 | implemented |  |
| SetRestoration | 2 | 2 | 0 | 2 | 0 | 0 | implemented |  |
| SetSpeed | 2 | 2 | 0 | 2 | 0 | 0 | partial | attribute change on the player is logged, not applied |
| SetStrength | 2 | 2 | 0 | 2 | 0 | 0 | partial | attribute change on the player is logged, not applied |
| SetWillpower | 2 | 2 | 0 | 1 | 0 | 1 | partial | attribute change on the player is logged, not applied |
| GetAgility | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| GetEndurance | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| GetIntelligence | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| GetLuck | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| GetPersonality | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| GetSpeed | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| GetStat | 1 | 1 | 0 | 0 | 1 | 0 | missing | not a real function (one use in Tribunal; the parser keeps it as a call) |
| GetWillpower | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| ModArmorer | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| ModAthletics | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| ModBluntWeapon | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| ModHeavyArmor | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| ModLongBlade | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| ModMarksman | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| ModSpear | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| SetAlchemy | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| SetAlteration | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| SetArmorer | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| SetAxe | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| SetBluntWeapon | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| SetConjuration | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| SetDestruction | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| SetEnchant | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| SetEndurance | 1 | 1 | 0 | 1 | 0 | 0 | partial | attribute change on the player is logged, not applied |
| SetHeavyArmor | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| SetIllusion | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| SetMediumArmor | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| SetMercantile | 1 | 0 | 1 | 0 | 1 | 0 | implemented |  |
| SetMysticism | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| SetSpear | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |

#### Combat

| Function | Uses | Scripts | Results | MW | TR | BM | Status | Note |
|---|---|---|---|---|---|---|---|---|
| StartCombat | 572 | 108 | 343 | 251 | 155 | 166 | implemented |  |
| GetDeadCount | 255 | 107 | 0 | 137 | 52 | 66 | implemented |  |
| OnDeath | 251 | 227 | 0 | 112 | 44 | 95 | implemented |  |
| StopCombat | 141 | 41 | 15 | 102 | 10 | 29 | implemented |  |
| GetTarget | 36 | 15 | 0 | 31 | 0 | 5 | implemented |  |
| HitOnMe | 7 | 4 | 0 | 2 | 2 | 3 | missing |  |
| GetAttacked | 5 | 5 | 0 | 1 | 4 | 0 | partial | true while fighting |
| GetWeaponDrawn | 5 | 3 | 0 | 0 | 3 | 2 | partial | NPC: true while fighting |
| OnKnockout | 5 | 5 | 0 | 4 | 1 | 0 | stub / no-op | always 0 |
| OnMurder | 5 | 5 | 0 | 5 | 0 | 0 | partial | same as OnDeath (no murder distinction) |
| GetWeaponType | 1 | 1 | 0 | 0 | 0 | 1 | missing |  |

#### AI

| Function | Uses | Scripts | Results | MW | TR | BM | Status | Note |
|---|---|---|---|---|---|---|---|---|
| SetFight | 630 | 76 | 384 | 376 | 117 | 137 | missing |  |
| AIWander | 255 | 73 | 122 | 138 | 49 | 68 | partial | remaster wander, no idle-chance arguments or schedules |
| ModFight | 135 | 1 | 132 | 93 | 21 | 21 | missing |  |
| AIFollow | 115 | 17 | 94 | 71 | 18 | 26 | partial | no pathgrid |
| GetAIPackageDone | 99 | 35 | 0 | 32 | 37 | 30 | implemented |  |
| AITravel | 96 | 24 | 5 | 22 | 37 | 37 | partial | straight-line move, no pathgrid |
| SetHello | 81 | 30 | 6 | 66 | 8 | 7 | stub / no-op | no greeting AI |
| GetCurrentAIPackage | 53 | 50 | 0 | 45 | 1 | 7 | implemented |  |
| AIFollowCell | 20 | 0 | 20 | 20 | 0 | 0 | missing |  |
| GetDetected | 13 | 10 | 0 | 13 | 0 | 0 | missing |  |
| SetFlee | 10 | 5 | 0 | 5 | 5 | 0 | missing |  |
| SetAlarm | 9 | 4 | 2 | 2 | 5 | 2 | missing |  |
| AIEscort | 5 | 4 | 0 | 2 | 0 | 3 | partial | no pathgrid |
| ModFlee | 3 | 0 | 3 | 3 | 0 | 0 | missing |  |
| GetFlee | 1 | 1 | 0 | 1 | 0 | 0 | missing |  |

#### Movement and position

| Function | Uses | Scripts | Results | MW | TR | BM | Status | Note |
|---|---|---|---|---|---|---|---|---|
| GetDistance | 313 | 203 | 0 | 172 | 46 | 95 | implemented |  |
| CellChanged | 218 | 205 | 0 | 163 | 42 | 13 | implemented |  |
| GetPCCell | 144 | 80 | 0 | 107 | 19 | 18 | implemented |  |
| GetPos | 127 | 37 | 0 | 10 | 21 | 96 | implemented |  |
| PositionCell | 117 | 59 | 15 | 52 | 30 | 35 | missing |  |
| Rotate | 67 | 27 | 0 | 51 | 8 | 8 | implemented |  |
| Position | 23 | 14 | 0 | 8 | 5 | 10 | missing |  |
| SetAngle | 18 | 9 | 0 | 10 | 8 | 0 | missing |  |
| GetAngle | 17 | 15 | 0 | 1 | 7 | 9 | missing |  |
| GetStandingPC | 13 | 13 | 0 | 9 | 2 | 2 | implemented |  |
| SetPos | 12 | 8 | 0 | 1 | 11 | 0 | implemented |  |
| SetScale | 12 | 6 | 0 | 0 | 0 | 12 | missing |  |
| GetWaterLevel | 10 | 9 | 0 | 0 | 10 | 0 | missing |  |
| MoveWorld | 7 | 5 | 0 | 5 | 2 | 0 | implemented |  |
| Face | 6 | 1 | 0 | 0 | 6 | 0 | missing |  |
| GetStartingAngle | 6 | 4 | 0 | 4 | 2 | 0 | missing |  |
| SetAtStart | 6 | 6 | 0 | 4 | 0 | 2 | implemented |  |
| Move | 5 | 5 | 0 | 4 | 1 | 0 | implemented |  |
| Fall | 3 | 1 | 0 | 3 | 0 | 0 | missing |  |
| HurtCollidingActor | 3 | 3 | 0 | 0 | 3 | 0 | missing |  |
| SetWaterLevel | 3 | 3 | 0 | 0 | 3 | 0 | missing |  |
| ForceRun | 2 | 1 | 0 | 0 | 0 | 2 | missing |  |
| GetCollidingPC | 2 | 2 | 0 | 0 | 2 | 0 | missing |  |
| GetInterior | 2 | 2 | 0 | 0 | 1 | 1 | missing |  |
| GetLOS | 2 | 2 | 0 | 2 | 0 | 0 | missing |  |
| GetPCTraveling | 2 | 2 | 0 | 0 | 0 | 2 | missing |  |
| HurtStandingActor | 2 | 2 | 0 | 1 | 1 | 0 | missing |  |
| GetCollidingActor | 1 | 1 | 0 | 0 | 1 | 0 | missing |  |
| GetStandingActor | 1 | 1 | 0 | 0 | 1 | 0 | missing |  |
| ModWaterLevel | 1 | 1 | 0 | 0 | 1 | 0 | missing |  |
| RotateWorld | 1 | 1 | 0 | 1 | 0 | 0 | missing |  |

#### Magic

| Function | Uses | Scripts | Results | MW | TR | BM | Status | Note |
|---|---|---|---|---|---|---|---|---|
| AddSpell | 234 | 52 | 54 | 207 | 8 | 19 | partial | recorded for GetSpell; spells have no effect yet |
| Cast | 132 | 53 | 5 | 117 | 9 | 6 | missing |  |
| RemoveSpell | 91 | 17 | 9 | 70 | 2 | 19 | partial | recorded only |
| GetBlightDisease | 67 | 28 | 0 | 67 | 0 | 0 | missing |  |
| GetSpell | 58 | 19 | 0 | 48 | 0 | 10 | implemented |  |
| GetCommonDisease | 37 | 37 | 0 | 36 | 1 | 0 | missing |  |
| GetEffect | 32 | 21 | 0 | 24 | 0 | 8 | missing |  |
| ModResistParalysis | 12 | 6 | 0 | 0 | 0 | 12 | missing |  |
| ModResistPoison | 12 | 6 | 0 | 0 | 0 | 12 | missing |  |
| EnableTeleporting | 7 | 7 | 0 | 1 | 3 | 3 | missing |  |
| ModResistFire | 6 | 6 | 0 | 0 | 0 | 6 | missing |  |
| ModResistFrost | 6 | 6 | 0 | 0 | 0 | 6 | missing |  |
| ModResistMagicka | 6 | 6 | 0 | 0 | 0 | 6 | missing |  |
| ExplodeSpell | 5 | 5 | 0 | 0 | 1 | 4 | missing |  |
| DisableLevitation | 3 | 2 | 0 | 0 | 2 | 1 | missing |  |
| DisableTeleporting | 3 | 3 | 0 | 1 | 1 | 1 | missing |  |
| GetSpellEffects | 3 | 3 | 0 | 3 | 0 | 0 | missing |  |
| EnableLevitation | 2 | 2 | 0 | 0 | 1 | 1 | missing |  |
| GetChameleon | 1 | 1 | 0 | 0 | 1 | 0 | missing |  |
| GetParalysis | 1 | 1 | 0 | 0 | 1 | 0 | missing |  |

#### Crime and stealth

| Function | Uses | Scripts | Results | MW | TR | BM | Status | Note |
|---|---|---|---|---|---|---|---|---|
| SetPCCrimeLevel | 53 | 3 | 49 | 18 | 34 | 1 | implemented |  |
| GetPCCrimeLevel | 48 | 24 | 2 | 40 | 7 | 1 | implemented |  |
| ClearForceSneak | 23 | 4 | 4 | 6 | 14 | 3 | missing |  |
| ForceSneak | 12 | 4 | 0 | 6 | 4 | 2 | missing |  |
| PayFineThief | 10 | 0 | 10 | 10 | 0 | 0 | implemented |  |
| PayFine | 4 | 1 | 3 | 4 | 0 | 0 | implemented |  |
| GetPCInJail | 2 | 2 | 0 | 0 | 0 | 2 | missing |  |
| GetPCSneaking | 2 | 2 | 0 | 0 | 2 | 0 | missing |  |
| GotoJail | 2 | 1 | 1 | 1 | 1 | 0 | implemented |  |

#### World, time, weather

| Function | Uses | Scripts | Results | MW | TR | BM | Status | Note |
|---|---|---|---|---|---|---|---|---|
| WakeUpPC | 24 | 9 | 0 | 8 | 9 | 7 | missing |  |
| ChangeWeather | 14 | 7 | 0 | 2 | 11 | 1 | missing |  |
| GetPCSleep | 14 | 12 | 0 | 6 | 2 | 6 | missing |  |
| ModRegion | 14 | 6 | 0 | 1 | 12 | 1 | missing |  |
| GetCurrentWeather | 6 | 2 | 0 | 2 | 0 | 4 | missing |  |
| ShowRestMenu | 4 | 4 | 0 | 2 | 0 | 2 | missing |  |
| TurnMoonRed | 2 | 1 | 0 | 0 | 0 | 2 | missing |  |
| TurnMoonWhite | 1 | 1 | 0 | 0 | 0 | 1 | missing |  |

#### Sound, music, video, animation

| Function | Uses | Scripts | Results | MW | TR | BM | Status | Note |
|---|---|---|---|---|---|---|---|---|
| PlaySound | 111 | 62 | 3 | 34 | 45 | 32 | implemented |  |
| PlayGroup | 104 | 37 | 0 | 12 | 80 | 12 | missing |  |
| GetSoundPlaying | 62 | 42 | 0 | 31 | 23 | 8 | implemented |  |
| PlayBink | 53 | 11 | 0 | 2 | 1 | 50 | missing |  |
| PlayLoopSound3DVP | 41 | 39 | 0 | 24 | 16 | 1 | implemented |  |
| PlaySound3D | 19 | 16 | 0 | 12 | 5 | 2 | implemented |  |
| StopSound | 17 | 8 | 0 | 6 | 6 | 5 | implemented |  |
| PlayLoopSound3D | 13 | 7 | 0 | 4 | 5 | 4 | implemented |  |
| FadeIn | 10 | 7 | 0 | 2 | 0 | 8 | missing |  |
| FadeOut | 10 | 7 | 0 | 2 | 0 | 8 | missing |  |
| LoopGroup | 6 | 6 | 0 | 1 | 1 | 4 | missing |  |
| PlaySound3DVP | 6 | 4 | 0 | 6 | 0 | 0 | implemented |  |
| DisableVanityMode | 1 | 1 | 0 | 1 | 0 | 0 | stub / no-op | no vanity camera |
| EnableVanityMode | 1 | 1 | 0 | 1 | 0 | 0 | stub / no-op | no vanity camera |
| PlaySoundVP | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| StreamMusic | 1 | 1 | 0 | 1 | 0 | 0 | missing |  |

#### Player and interface

| Function | Uses | Scripts | Results | MW | TR | BM | Status | Note |
|---|---|---|---|---|---|---|---|---|
| MenuMode | 308 | 300 | 0 | 183 | 63 | 62 | implemented |  |
| EnablePlayerControls | 22 | 16 | 0 | 5 | 6 | 11 | implemented |  |
| DisablePlayerControls | 21 | 17 | 0 | 6 | 4 | 11 | implemented |  |
| EnablePlayerFighting | 5 | 5 | 0 | 5 | 0 | 0 | implemented |  |
| EnablePlayerMagic | 5 | 5 | 0 | 5 | 0 | 0 | implemented |  |
| EnableMagicMenu | 4 | 4 | 0 | 3 | 1 | 0 | implemented |  |
| EnableInventoryMenu | 3 | 3 | 0 | 3 | 0 | 0 | implemented |  |
| EnableMapMenu | 3 | 3 | 0 | 3 | 0 | 0 | implemented |  |
| EnableStatsMenu | 3 | 3 | 0 | 3 | 0 | 0 | implemented |  |
| DisablePlayerFighting | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| DisablePlayerJumping | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| DisablePlayerMagic | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| DisablePlayerViewSwitch | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| EnableBirthMenu | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| EnableClassMenu | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| EnableNameMenu | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| EnablePlayerJumping | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| EnablePlayerViewSwitch | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| EnableRaceMenu | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| EnableRest | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |
| EnableStatReviewMenu | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |

#### Script control

| Function | Uses | Scripts | Results | MW | TR | BM | Status | Note |
|---|---|---|---|---|---|---|---|---|
| StartScript | 251 | 29 | 193 | 118 | 72 | 61 | implemented |  |
| GetSecondsPassed | 248 | 178 | 0 | 108 | 56 | 84 | implemented |  |
| StopScript | 151 | 130 | 2 | 72 | 41 | 38 | implemented |  |
| Random | 28 | 23 | 0 | 8 | 18 | 2 | implemented |  |
| GetSquareRoot | 1 | 1 | 0 | 0 | 1 | 0 | implemented |  |
| ScriptRunning | 1 | 1 | 0 | 1 | 0 | 0 | implemented |  |

#### Werewolf (Bloodmoon)

| Function | Uses | Scripts | Results | MW | TR | BM | Status | Note |
|---|---|---|---|---|---|---|---|---|
| IsWerewolf | 23 | 14 | 0 | 0 | 0 | 23 | missing |  |
| BecomeWerewolf | 22 | 18 | 0 | 0 | 0 | 22 | missing |  |
| UndoWerewolf | 7 | 5 | 0 | 0 | 0 | 7 | missing |  |
| GetWerewolfKills | 3 | 3 | 0 | 0 | 0 | 3 | missing |  |
| SetWerewolfAcrobatics | 3 | 3 | 0 | 0 | 0 | 3 | missing |  |

## 3. Dialogue conditions

Command: `esmdump inv-conditions <masters>`. 36,954 INFO records, all decoded.

**INFO header filters** (fields of the INFO record itself):

| Header filter / field | Morrowind.esm | Tribunal.esm | Bloodmoon.esm | Total | Status |
|---|---|---|---|---|---|
| INFO records | 23693 | 6757 | 6504 | 36954 |  |
| Minimum disposition | 8479 | 885 | 55 | 9419 | implemented |
| PC faction (DNAM) | 1764 | 286 | 191 | 2241 | stub: the player is in no faction, so these never match |
| PC rank | 640 | 270 | 34 | 944 | stub: no player ranks |
| Quest finished (QSTF) | 0 | 813 | 831 | 1644 | implemented (journal window) |
| Quest name (QSTN) | 0 | 615 | 623 | 1238 | implemented (journal window) |
| Quest restart (QSTR) | 0 | 4 | 3 | 7 | missing |
| Result script (BNAM) | 12799 | 2492 | 1853 | 17144 | implemented |
| Speaker ID (ONAM) | 11594 | 3060 | 2771 | 17425 | implemented |
| Speaker cell (ANAM) | 2436 | 1189 | 1055 | 4680 | implemented |
| Speaker class (CNAM) | 2223 | 258 | 151 | 2632 | implemented |
| Speaker faction (FNAM) | 2287 | 234 | 159 | 2680 | implemented |
| Speaker race (RNAM) | 4756 | 744 | 1016 | 6516 | implemented |
| Speaker rank | 702 | 15 | 5 | 722 | implemented |
| Speaker sex | 4383 | 735 | 1015 | 6133 | implemented |
| Voice file (SNAM) | 4513 | 678 | 1073 | 6264 | implemented (voices) |

**SCVR condition kinds:**

| Condition kind | Morrowind.esm | Tribunal.esm | Bloodmoon.esm | Total | Distinct names | Status |
|---|---|---|---|---|---|---|
| Dead | 1258 | 412 | 286 | 1956 | 476 | stub: the runtime answers 0 for every ID (the combat subsystem already counts deaths) |
| Function | 5486 | 959 | 716 | 7161 | 0 | see the function table |
| Global | 4746 | 1226 | 1351 | 7323 | 77 | implemented |
| Item | 1048 | 445 | 291 | 1784 | 444 | implemented (player inventory) |
| Journal | 8212 | 1868 | 2530 | 12610 | 706 | implemented |
| Local | 358 | 432 | 320 | 1110 | 212 | implemented |
| Not Cell | 142 | 52 | 11 | 205 | 58 | implemented |
| Not Class | 237 | 121 | 0 | 358 | 3 | implemented |
| Not Faction | 139 | 25 | 0 | 164 | 9 | implemented |
| Not ID | 427 | 183 | 88 | 698 | 274 | implemented |
| Not Local | 2593 | 480 | 13 | 3086 | 1 | implemented |
| Not Race | 189 | 9 | 3 | 201 | 6 | implemented |

**Function conditions** (SCVR type 1, by code). Status from `FAshSpeakerContext::function` in `AshDialogue.cpp`; codes without a case return 0, so a condition like "PC Expelled = 0" passes and "PC Vampire = 1" never does.

| Code | Function | MW | TR | BM | Total | Status |
|---|---|---|---|---|---|---|
| 00 | Reaction Low | 4 | 0 | 0 | 4 | missing (reads 0) |
| 01 | Reaction High | 2 | 0 | 0 | 2 | missing (reads 0) |
| 02 | Rank Requirement | 122 | 0 | 9 | 131 | missing (reads 0) |
| 03 | Reputation | 46 | 1 | 0 | 47 | missing (reads 0) |
| 04 | Health Percent | 269 | 8 | 0 | 277 | implemented |
| 05 | PC Reputation | 22 | 8 | 7 | 37 | missing (reads 0) |
| 06 | PC Level | 69 | 20 | 7 | 96 | implemented |
| 07 | PC Health Percent | 295 | 0 | 0 | 295 | implemented |
| 10 | PC Strength | 1 | 0 | 0 | 1 | implemented |
| 15 | PC Blunt Weapon | 2 | 0 | 0 | 2 | implemented |
| 30 | PC Sneak | 2 | 0 | 0 | 2 | implemented |
| 35 | PC Mercantile | 3 | 0 | 0 | 3 | implemented |
| 36 | PC Speechcraft | 14 | 0 | 0 | 14 | implemented |
| 37 | PC Hand To Hand | 0 | 0 | 2 | 2 | implemented |
| 38 | PC Sex | 77 | 14 | 0 | 91 | implemented |
| 39 | PC Expelled | 405 | 2 | 12 | 419 | missing (reads 0) |
| 40 | PC Common Disease | 78 | 0 | 5 | 83 | missing (reads 0) |
| 41 | PC Blight Disease | 19 | 0 | 5 | 24 | missing (reads 0) |
| 42 | PC Clothing Modifier | 206 | 0 | 0 | 206 | implemented |
| 43 | PC Crime Level | 187 | 10 | 7 | 204 | implemented |
| 44 | Same Sex | 110 | 21 | 26 | 157 | implemented |
| 45 | Same Race | 109 | 1 | 5 | 115 | implemented |
| 46 | Same Faction | 514 | 11 | 26 | 551 | missing (reads 0) |
| 47 | Faction Rank Difference | 137 | 1 | 1 | 139 | missing (reads 0) |
| 48 | Detected | 1 | 1 | 2 | 4 | stub |
| 49 | Alarmed | 9 | 8 | 4 | 21 | partial |
| 50 | Choice | 1748 | 707 | 357 | 2812 | implemented |
| 51 | PC Intelligence | 9 | 1 | 1 | 11 | implemented |
| 53 | PC Agility | 4 | 0 | 0 | 4 | implemented |
| 56 | PC Personality | 1 | 0 | 0 | 1 | implemented |
| 57 | PC Luck | 0 | 2 | 0 | 2 | implemented |
| 58 | PC Corprus | 11 | 0 | 5 | 16 | missing (reads 0) |
| 59 | Weather | 91 | 0 | 0 | 91 | stub |
| 60 | PC Vampire | 181 | 14 | 10 | 205 | missing (reads 0) |
| 61 | Level | 3 | 3 | 0 | 6 | implemented |
| 62 | Attacked | 5 | 1 | 3 | 9 | missing (reads 0) |
| 63 | Talked To PC | 601 | 123 | 126 | 850 | implemented |
| 64 | PC Health | 16 | 2 | 2 | 20 | implemented |
| 65 | Creature Target | 29 | 0 | 87 | 116 | missing (reads 0) |
| 66 | Friend Hit | 80 | 0 | 0 | 80 | missing (reads 0) |
| 71 | Should Attack | 4 | 0 | 0 | 4 | missing (reads 0) |
| 72 | Werewolf | 0 | 0 | 7 | 7 | missing (reads 0) |

Notes on the non-implemented ones:
- **Partial:** 49 Alarmed is true only for the guard coming to arrest the player.
- **Stub:** 48 Detected is always 1; 59 Weather is always 0 (clear), although `AAshSky` knows the real weather.
- **Missing, by system:** factions (00, 01 reactions, 02 rank requirement, 03 reputation, 05 PC reputation, 39 PC expelled, 46 same faction, 47 rank difference), diseases and vampirism (40, 41, 58, 60), combat AI state (62 attacked, 65 creature target, 66 friend hit, 71 should attack), werewolf (72).
- Codes 08, 09, 11–14, 16–29, 31–34, 52, 54, 55, 67–70, 73 are defined but not used by the masters.

## 4. Text variables

Command: `esmdump inv-textvars <masters>`. Tokens are `%` or `^` followed by letters, digits and underscores, counted in dialogue and journal text (INFO NAME), books (BOOK TEXT), quoted script strings (MessageBox / Say) and GMST strings. Our substitution (`ash::dialogue::Session::substitute`) matches the longest known prefix, so `%PCRaces` reads as `%PCRace` + "s".

| Token | GMST | book | dialogue | journal | script string | Morrowind.esm | Tribunal.esm | Bloodmoon.esm | Status |
|---|---|---|---|---|---|---|---|---|---|
| %class | 0 | 0 | 22 | 0 | 0 | 21 | 1 | 0 | implemented |
| %contract_calvus_days_left | 0 | 0 | 1 | 0 | 0 | 0 | 1 | 0 | partial: globals give their starting value |
| %contractcalvusday | 0 | 0 | 1 | 0 | 0 | 0 | 1 | 0 | partial: globals give their starting value |
| %contractcalvusmonth | 0 | 0 | 1 | 0 | 0 | 0 | 1 | 0 | partial: globals give their starting value |
| %crimegolddiscount | 0 | 0 | 4 | 0 | 0 | 4 | 0 | 0 | implemented (live) |
| %crimegoldturnin | 0 | 0 | 10 | 0 | 0 | 4 | 6 | 0 | implemented (live) |
| %d | 6 | 0 | 0 | 0 | 0 | 6 | 0 | 0 | engine message format (printf), not a text variable |
| %faction | 0 | 0 | 124 | 0 | 0 | 118 | 6 | 0 | implemented |
| %i | 1 | 0 | 0 | 0 | 0 | 1 | 0 | 0 | engine message format (printf) |
| %name | 0 | 0 | 318 | 5 | 0 | 303 | 15 | 5 | implemented |
| %nextpcrank | 0 | 0 | 94 | 0 | 0 | 85 | 5 | 4 | stub: empty (no player factions) |
| %pcclass | 0 | 4 | 39 | 0 | 0 | 7 | 0 | 36 | implemented (dialogue and books) |
| %pccrimelevel | 0 | 0 | 15 | 0 | 0 | 8 | 6 | 1 | implemented |
| %pcname | 0 | 40 | 2562 | 0 | 0 | 1500 | 526 | 576 | implemented (dialogue and books) |
| %pcnextrank | 0 | 0 | 4 | 0 | 0 | 4 | 0 | 0 | stub: empty |
| %pcrace | 0 | 12 | 284 | 0 | 0 | 116 | 139 | 41 | implemented (dialogue and books) |
| %pcraces | 0 | 0 | 2 | 0 | 0 | 2 | 0 | 0 | implemented (%PCRace followed by s; longest-prefix match) |
| %pcrank | 0 | 0 | 456 | 0 | 0 | 333 | 16 | 107 | stub: empty (no player factions) |
| %pcranks | 0 | 0 | 1 | 0 | 0 | 1 | 0 | 0 | stub: %PCRank + s |
| %race | 0 | 0 | 4 | 0 | 0 | 4 | 0 | 0 | implemented |
| %rank | 0 | 0 | 34 | 0 | 0 | 24 | 10 | 0 | implemented |
| %s | 17 | 0 | 0 | 0 | 0 | 17 | 0 | 0 | engine message format (printf) |
| ^actionactivate | 0 | 0 | 0 | 0 | 5 | 5 | 0 | 0 | implemented (AshMessages: key name) |
| ^actionback | 0 | 0 | 0 | 0 | 1 | 1 | 0 | 0 | implemented (AshMessages: key name) |
| ^actionforward | 0 | 0 | 0 | 0 | 1 | 1 | 0 | 0 | implemented (AshMessages: key name) |
| ^actionjournal | 0 | 0 | 0 | 0 | 1 | 1 | 0 | 0 | implemented (AshMessages: key name) |
| ^actionreadyitem | 0 | 0 | 0 | 0 | 1 | 1 | 0 | 0 | implemented (AshMessages: key name) |
| ^actionreadymagic | 0 | 0 | 0 | 0 | 2 | 1 | 1 | 0 | implemented (AshMessages: key name) |
| ^actionrestmenu | 0 | 0 | 0 | 0 | 1 | 1 | 0 | 0 | implemented (AshMessages: key name) |
| ^actionslideleft | 0 | 0 | 0 | 0 | 1 | 1 | 0 | 0 | implemented (AshMessages: key name) |
| ^actionslideright | 0 | 0 | 0 | 0 | 1 | 1 | 0 | 0 | implemented (AshMessages: key name) |

MessageBox format specifiers in scripts (handled by the VM's formatter): `%.0f` 19 times, `%.2f` 4 times (perl count over the masters).

## 5. Magic effects

Command: `esmdump inv-magic <masters>`. Effect names are the GMST `sEffect*` strings, which appear in Morrowind.esm in effect-index order (137 of them for MGEF indices 0–136); Tribunal and Bloodmoon add 6 more for 137–142 (I: by file order, consistent with the MGEF indices). MGEF records: MW 137, TR 1 (index 137), BM 4 (indices 64, 138–140).

**Status: every effect is missing.** There is no magic runtime: spells, abilities, diseases, enchantments, potions and ingredients have no effect; `AddSpell` only records the spell for `GetSpell`. MGEF itself is not decoded.

Records that carry effects:

| Record kind | Morrowind.esm | Tribunal.esm | Bloodmoon.esm | Total |
|---|---|---|---|---|
| ALCH | 258 | 6 | 2 | 266 |
| ENCH constant | 90 | 17 | 13 | 120 |
| ENCH once | 138 | 1 | 4 | 143 |
| ENCH strike | 130 | 22 | 19 | 171 |
| ENCH used | 350 | 6 | 6 | 362 |
| INGR | 95 | 12 | 26 | 133 |
| SPEL ability | 60 | 20 | 13 | 93 |
| SPEL blight | 5 | 0 | 0 | 5 |
| SPEL disease | 20 | 2 | 2 | 24 |
| SPEL power | 17 | 2 | 1 | 20 |
| SPEL spell | 888 | 21 | 17 | 926 |

SPEL type 4 (curse) is never used. Per effect, counted per effect entry (a spell with two Fortify Attribute entries counts twice); "ench" columns are enchantment types (cast once, on strike, when used, constant):

| # | Effect | spell | ability | blight | disease | curse | power | ench once | ench strike | ench used | ench constant | potion | ingredient | Total | Ranges | Morrowind.esm | Tribunal.esm | Bloodmoon.esm |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 0 | Water Breathing | 4 |  |  |  |  |  | 2 | 1 |  |  | 1 | 6 | 14 | self, touch | 13 | 1 | 0 |
| 1 | Swift Swim | 3 |  |  |  |  |  | 1 |  |  |  | 6 | 4 | 14 | self, touch | 13 | 1 | 0 |
| 2 | Water Walking | 1 | 3 |  |  |  |  | 1 |  | 1 |  | 1 | 4 | 11 | self | 11 | 0 | 0 |
| 3 | Shield | 10 | 1 |  |  |  | 2 | 7 | 1 | 8 | 5 | 1 |  | 35 | self, target, touch | 34 | 1 | 0 |
| 4 | Fire Shield | 5 | 1 |  |  |  |  | 1 |  | 9 | 1 | 5 | 5 | 27 | self | 27 | 0 | 0 |
| 5 | Lightning Shield | 5 | 2 |  |  |  |  | 1 | 1 | 11 |  | 5 | 3 | 28 | self | 27 | 1 | 0 |
| 6 | Frost Shield | 6 | 1 |  |  |  |  | 2 |  | 4 |  | 5 | 6 | 24 | self, touch | 22 | 0 | 2 |
| 7 | Burden | 18 |  |  |  |  |  | 2 | 2 | 2 |  | 5 | 5 | 34 | self, target, touch | 29 | 2 | 3 |
| 8 | Feather | 5 |  |  |  |  |  | 1 | 1 | 3 | 3 | 4 | 4 | 21 | self, touch | 21 | 0 | 0 |
| 9 | Jump | 2 |  |  |  |  |  | 1 |  | 1 |  | 5 |  | 9 | self | 9 | 0 | 0 |
| 10 | Levitate | 6 |  |  |  |  |  | 4 |  | 7 |  | 5 | 4 | 26 | self, touch | 25 | 1 | 0 |
| 11 | SlowFall | 1 |  |  |  |  |  | 1 |  | 2 |  | 3 |  | 7 | self | 7 | 0 | 0 |
| 12 | Lock | 2 |  |  |  |  |  | 1 |  | 2 |  |  |  | 5 | target, touch | 5 | 0 | 0 |
| 13 | Open | 5 |  |  |  |  | 1 | 2 |  | 2 |  |  |  | 10 | target, touch | 10 | 0 | 0 |
| 14 | Fire Damage | 26 |  |  |  |  | 1 | 7 | 25 | 11 |  | 1 |  | 71 | self, target, touch | 57 | 11 | 3 |
| 15 | Shock Damage | 24 |  |  |  |  | 1 | 5 | 21 | 9 |  |  |  | 60 | target, touch | 52 | 7 | 1 |
| 16 | Frost Damage | 21 |  |  |  |  | 1 | 4 | 26 | 13 | 1 |  | 3 | 69 | self, target, touch | 50 | 5 | 14 |
| 17 | Drain Attribute | 55 |  | 11 | 32 |  | 1 | 6 | 5 | 8 | 9 | 21 | 91 | 239 | self, target, touch | 207 | 9 | 23 |
| 18 | Drain Health | 12 |  |  |  |  |  | 1 | 2 | 6 | 1 |  | 21 | 43 | self, target, touch | 37 | 4 | 2 |
| 19 | Drain Magicka | 9 |  |  |  |  |  |  | 2 | 4 | 3 | 1 | 24 | 43 | self, target, touch | 35 | 2 | 6 |
| 20 | Drain Fatigue | 11 |  |  | 3 |  |  |  | 2 | 6 | 1 |  | 26 | 49 | self, target, touch | 39 | 4 | 6 |
| 21 | Drain Skill | 56 |  |  | 2 |  |  |  | 1 |  | 10 |  | 1 | 70 | self, target, touch | 66 | 3 | 1 |
| 22 | Damage Attribute | 42 |  |  |  |  |  | 10 | 41 | 8 |  | 2 | 1 | 104 | self, target, touch | 100 | 2 | 2 |
| 23 | Damage Health | 33 |  |  | 1 |  |  | 1 | 15 | 14 |  | 1 | 5 | 70 | self, target, touch | 53 | 12 | 5 |
| 24 | Damage Magicka | 6 |  |  |  |  |  | 1 | 2 | 2 |  |  | 1 | 12 | self, target, touch | 11 | 1 | 0 |
| 25 | Damage Fatigue | 24 |  |  | 1 |  | 1 |  | 6 | 6 |  |  | 1 | 39 | self, target, touch | 35 | 3 | 1 |
| 26 | Damage Skill |  |  |  |  |  |  |  |  | 1 |  |  |  | 1 | target | 1 | 0 | 0 |
| 27 | Poison | 23 |  |  |  |  |  | 4 | 26 | 9 |  |  | 7 | 69 | self, target, touch | 51 | 14 | 4 |
| 28 | Weakness to Fire | 3 | 3 |  |  |  |  | 3 | 5 | 1 |  |  | 2 | 17 | self, target, touch | 13 | 1 | 3 |
| 29 | Weakness to Frost | 2 | 2 |  |  |  |  | 1 | 3 | 1 | 1 |  |  | 10 | self, target, touch | 7 | 0 | 3 |
| 30 | Weakness to Shock | 3 | 1 |  |  |  |  | 1 | 4 | 1 |  |  |  | 10 | self, target, touch | 9 | 1 | 0 |
| 31 | Weakness to Magicka | 3 | 2 |  |  |  |  |  |  | 1 | 1 |  |  | 7 | self, target | 7 | 0 | 0 |
| 32 | Weakness to Common Disease | 1 |  |  |  |  |  |  | 1 | 1 |  |  |  | 3 | self, target | 1 | 0 | 2 |
| 33 | Weakness to Blight Disease | 1 |  |  |  |  |  |  |  |  |  |  |  | 1 | touch | 1 | 0 | 0 |
| 34 | Weakness to Corprus Disease | 2 |  |  |  |  |  |  |  |  |  |  |  | 2 | touch | 2 | 0 | 0 |
| 35 | Weakness to Poison | 2 | 1 |  |  |  |  |  | 4 | 1 |  |  | 1 | 9 | self, target, touch | 9 | 0 | 0 |
| 36 | Weakness to Normal Weapons |  |  |  |  |  |  |  |  |  | 1 |  |  | 1 | self | 0 | 0 | 1 |
| 37 | Disintegrate Weapon | 6 |  |  |  |  |  | 1 |  | 2 |  |  |  | 9 | target, touch | 7 | 0 | 2 |
| 38 | Disintegrate Armor | 6 |  |  |  |  |  | 1 | 6 | 2 |  |  |  | 15 | self, target, touch | 10 | 1 | 4 |
| 39 | Invisibility | 5 |  |  |  |  | 1 | 4 |  | 5 |  | 5 | 6 | 26 | self | 24 | 1 | 1 |
| 40 | Chameleon | 9 | 4 |  |  |  |  | 2 | 2 | 12 | 1 | 6 |  | 36 | self, target, touch | 29 | 2 | 5 |
| 41 | Light | 1 |  |  |  |  |  | 1 | 1 | 1 |  | 5 | 3 | 12 | self, target | 11 | 0 | 1 |
| 42 | Sanctuary | 7 | 2 |  |  |  | 1 |  |  | 6 |  |  |  | 16 | self, touch | 13 | 1 | 2 |
| 43 | Night Eye | 2 | 1 |  |  |  |  | 1 |  | 1 | 4 | 6 | 12 | 27 | self | 16 | 0 | 11 |
| 44 | Charm | 2 |  |  |  |  | 1 | 2 |  | 2 |  |  |  | 7 | target, touch | 7 | 0 | 0 |
| 45 | Paralyze | 10 |  |  | 1 |  | 1 | 5 | 20 | 5 |  | 5 | 12 | 59 | self, target, touch | 47 | 7 | 5 |
| 46 | Silence | 3 |  |  |  |  |  | 1 | 1 | 5 |  | 5 |  | 15 | self, target, touch | 15 | 0 | 0 |
| 47 | Blind | 6 |  |  |  |  |  | 2 | 8 | 7 | 2 |  | 2 | 27 | self, target, touch | 22 | 3 | 2 |
| 48 | Sound | 7 |  |  |  |  |  |  | 1 | 1 |  |  |  | 9 | target, touch | 9 | 0 | 0 |
| 49 | Calm Humanoid | 2 |  |  |  |  |  | 1 | 1 |  |  |  |  | 4 | target, touch | 3 | 1 | 0 |
| 50 | Calm Creature | 2 |  |  |  |  |  | 2 |  |  |  |  |  | 4 | target, touch | 4 | 0 | 0 |
| 51 | Frenzy Humanoid | 2 |  |  |  |  |  | 1 | 3 |  |  |  |  | 6 | target, touch | 3 | 2 | 1 |
| 52 | Frenzy Creature | 2 |  |  |  |  |  | 1 | 1 |  |  |  |  | 4 | target, touch | 3 | 1 | 0 |
| 53 | Demoralize Humanoid | 3 |  |  |  |  | 1 | 3 | 2 | 2 |  |  |  | 11 | target, touch | 10 | 1 | 0 |
| 54 | Demoralize Creature | 2 |  |  |  |  |  | 2 | 2 | 2 |  |  |  | 8 | target, touch | 6 | 1 | 1 |
| 55 | Rally Humanoid | 2 |  |  |  |  |  | 1 | 1 | 2 |  |  |  | 6 | target, touch | 4 | 0 | 2 |
| 56 | Rally Creature | 2 |  |  |  |  |  | 2 |  |  |  |  |  | 4 | target, touch | 4 | 0 | 0 |
| 57 | Dispel | 8 |  |  |  |  |  | 3 | 2 | 5 |  | 1 | 6 | 25 | self, target, touch | 20 | 4 | 1 |
| 58 | Soultrap | 1 |  |  |  |  |  | 2 | 2 | 2 |  |  |  | 7 | target, touch | 7 | 0 | 0 |
| 59 | Telekinesis | 1 |  |  |  |  |  | 1 |  | 2 | 1 | 2 | 3 | 10 | self | 10 | 0 | 0 |
| 60 | Mark | 1 |  |  |  |  |  | 1 |  | 2 |  | 1 |  | 5 | self | 5 | 0 | 0 |
| 61 | Recall | 1 |  |  |  |  |  | 1 |  | 2 |  | 1 | 1 | 6 | self | 5 | 0 | 1 |
| 62 | Divine Intervention | 1 |  |  |  |  |  | 1 |  | 1 |  |  |  | 3 | self | 3 | 0 | 0 |
| 63 | Almsivi Intervention | 1 |  |  |  |  |  | 1 |  | 1 |  | 1 |  | 4 | self | 4 | 0 | 0 |
| 64 | Detect Animal | 2 | 1 |  |  |  |  | 2 |  | 1 | 2 | 1 | 5 | 14 | self | 11 | 0 | 3 |
| 65 | Detect Enchantment | 2 |  |  |  |  |  | 1 |  | 2 | 1 | 1 | 4 | 11 | self | 9 | 2 | 0 |
| 66 | Detect Key | 3 |  |  |  |  |  | 1 |  | 1 |  | 1 | 6 | 12 | self | 11 | 0 | 1 |
| 67 | Spell Absorption | 6 | 1 |  |  |  |  | 2 | 1 | 11 | 2 | 5 | 4 | 32 | self | 31 | 1 | 0 |
| 68 | Reflect | 8 | 11 |  |  |  |  | 2 | 1 | 11 | 8 | 5 | 5 | 51 | self | 38 | 9 | 4 |
| 69 | Cure Common Disease | 9 |  |  |  |  | 1 | 4 |  | 1 |  | 6 | 8 | 29 | self, target, touch | 26 | 2 | 1 |
| 70 | Cure Blight Disease | 8 |  |  |  |  |  | 4 |  | 2 |  | 1 | 3 | 18 | self, target, touch | 18 | 0 | 0 |
| 71 | Cure Corprus Disease | 2 |  |  |  |  |  |  |  |  |  |  |  | 2 | self | 2 | 0 | 0 |
| 72 | Cure Poison | 6 |  |  |  |  |  | 1 |  | 3 |  | 3 | 9 | 22 | self, touch | 22 | 0 | 0 |
| 73 | Cure Paralyzation | 1 |  |  |  |  |  | 1 |  | 1 |  | 1 | 4 | 8 | self | 8 | 0 | 0 |
| 74 | Restore Attribute | 34 |  |  |  |  | 8 | 16 |  | 4 |  | 40 | 37 | 139 | self, touch | 107 | 15 | 17 |
| 75 | Restore Health | 18 | 12 |  |  |  | 3 | 6 |  | 16 | 4 | 9 | 13 | 81 | self, target, touch | 60 | 10 | 11 |
| 76 | Restore Magicka |  | 2 |  |  |  |  | 2 |  |  |  | 6 | 12 | 22 | self | 12 | 4 | 6 |
| 77 | Restore Fatigue | 2 | 2 |  | 3 |  | 1 | 6 | 1 | 9 | 4 | 7 | 14 | 49 | self | 42 | 4 | 3 |
| 78 | Restore Skill | 54 |  |  |  |  |  |  |  |  |  |  |  | 54 | touch | 54 | 0 | 0 |
| 79 | Fortify Attribute | 61 | 20 | 2 |  |  | 5 | 7 |  | 51 | 42 | 59 | 53 | 300 | self, target, touch | 244 | 26 | 30 |
| 80 | Fortify Health | 7 | 1 |  |  |  | 2 |  |  | 8 | 3 | 6 | 5 | 32 | self, touch | 29 | 2 | 1 |
| 81 | Fortify Magicka | 4 |  |  |  |  |  | 2 |  | 5 | 3 | 5 | 9 | 28 | self, target, touch | 21 | 1 | 6 |
| 82 | Fortify Fatigue | 6 |  |  |  |  | 1 |  |  | 5 |  | 6 | 4 | 22 | self, touch | 21 | 0 | 1 |
| 83 | Fortify Skill | 240 | 32 |  |  |  |  | 3 | 2 | 70 | 66 | 1 |  | 414 | self, touch | 377 | 25 | 12 |
| 84 | Fortify Maximum Magicka |  | 6 |  |  |  |  | 1 |  |  | 1 |  | 1 | 9 | self, target | 7 | 0 | 2 |
| 85 | Absorb Attribute | 23 |  |  |  |  |  | 14 | 6 | 4 |  |  |  | 47 | target, touch | 46 | 1 | 0 |
| 86 | Absorb Health | 6 |  |  |  |  |  | 2 | 1 | 3 |  |  |  | 12 | self, target, touch | 11 | 1 | 0 |
| 87 | Absorb Magicka | 2 |  |  |  |  |  | 1 | 1 |  |  |  |  | 4 | target, touch | 4 | 0 | 0 |
| 88 | Absorb Fatigue | 5 |  |  |  |  | 1 |  | 2 | 1 |  |  |  | 9 | target, touch | 9 | 0 | 0 |
| 89 | Absorb Skill |  |  |  |  |  |  |  | 1 |  |  |  |  | 1 | touch | 1 | 0 | 0 |
| 90 | Resist Fire | 5 | 8 |  |  |  |  | 2 |  | 7 | 5 | 5 | 3 | 35 | self | 30 | 4 | 1 |
| 91 | Resist Frost | 6 | 11 |  |  |  |  | 2 |  | 5 | 4 | 5 | 8 | 41 | self | 26 | 3 | 12 |
| 92 | Resist Shock | 5 | 6 |  |  |  |  | 2 |  | 6 | 3 | 5 | 2 | 29 | self | 26 | 3 | 0 |
| 93 | Resist Magicka | 5 | 8 |  |  |  |  |  | 3 | 7 | 6 | 5 | 4 | 38 | self | 29 | 3 | 6 |
| 94 | Resist Common Disease | 6 | 5 |  |  |  |  |  |  | 1 | 1 | 5 | 10 | 28 | self, touch | 21 | 0 | 7 |
| 95 | Resist Blight Disease | 5 | 2 |  |  |  |  |  |  |  | 1 |  |  | 8 | self, touch | 7 | 0 | 1 |
| 96 | Resist Corprus Disease | 10 | 1 |  |  |  |  |  |  |  |  |  |  | 11 | self, touch | 11 | 0 | 0 |
| 97 | Resist Poison | 6 | 6 |  |  |  |  |  |  | 4 | 3 | 5 | 3 | 27 | self, touch | 22 | 5 | 0 |
| 98 | Resist Normal Weapons |  | 8 |  |  |  |  |  |  |  | 2 |  |  | 10 | self | 4 | 2 | 4 |
| 99 | Resist Paralysis | 1 | 14 |  |  |  |  |  |  | 3 | 3 |  | 3 | 24 | self | 6 | 12 | 6 |
| 100 | Remove Curse |  |  |  |  |  |  |  |  |  |  |  |  | 0 |           |
| 101 | Turn Undead | 7 |  |  |  |  |  |  |  | 2 |  |  |  | 9 | target, touch | 9 | 0 | 0 |
| 102 | Summon Scamp | 1 |  |  |  |  |  | 1 |  | 2 | 1 |  |  | 5 | self | 5 | 0 | 0 |
| 103 | Summon Clannfear | 1 |  |  |  |  |  |  |  | 1 |  |  |  | 2 | self | 2 | 0 | 0 |
| 104 | Summon Daedroth | 2 |  |  |  |  |  | 1 |  | 1 |  |  |  | 4 | self | 4 | 0 | 0 |
| 105 | Summon Dremora | 1 |  |  |  |  |  |  |  | 3 |  |  |  | 4 | self | 4 | 0 | 0 |
| 106 | Summon Ancestral Ghost | 2 |  |  |  |  |  |  |  | 3 |  |  |  | 5 | self | 5 | 0 | 0 |
| 107 | Summon Skeletal Minion | 2 |  |  |  |  |  | 1 |  | 3 |  |  |  | 6 | self | 6 | 0 | 0 |
| 108 | Summon Bonewalker | 1 |  |  |  |  |  |  |  | 2 |  |  |  | 3 | self | 2 | 0 | 1 |
| 109 | Summon Greater Bonewalker | 1 |  |  |  |  |  |  |  | 1 |  |  |  | 2 | self | 2 | 0 | 0 |
| 110 | Summon Bonelord | 1 |  |  |  |  |  |  |  | 1 |  |  |  | 2 | self | 2 | 0 | 0 |
| 111 | Summon Winged Twilight | 1 |  |  |  |  |  |  |  | 1 |  |  |  | 2 | self | 2 | 0 | 0 |
| 112 | Summon Hunger | 1 |  |  |  |  |  |  |  | 1 |  |  |  | 2 | self | 2 | 0 | 0 |
| 113 | Summon Golden Saint | 1 |  |  |  |  |  | 1 |  | 1 |  |  |  | 3 | self | 3 | 0 | 0 |
| 114 | Summon Flame Atronach | 3 |  |  |  |  |  | 1 |  | 3 |  |  |  | 7 | self | 7 | 0 | 0 |
| 115 | Summon Frost Atronach | 1 |  |  |  |  |  | 1 |  | 2 |  |  |  | 4 | self | 4 | 0 | 0 |
| 116 | Summon Storm Atronach | 3 |  |  |  |  |  |  |  | 3 |  |  |  | 6 | self | 6 | 0 | 0 |
| 117 | Fortify Attack | 5 | 6 |  |  |  | 1 | 1 | 2 | 5 | 7 | 2 | 2 | 31 | self, touch | 21 | 6 | 4 |
| 118 | Command Creature | 2 |  |  |  |  | 1 | 4 |  | 2 |  |  |  | 9 | target, touch | 8 | 0 | 1 |
| 119 | Command Humanoid | 3 |  |  |  |  |  | 3 |  | 2 |  |  |  | 8 | target, touch | 8 | 0 | 0 |
| 120 | Bound Dagger | 1 |  |  |  |  |  | 1 |  | 3 |  |  |  | 5 | self | 5 | 0 | 0 |
| 121 | Bound Longsword | 1 |  |  |  |  |  |  |  | 3 |  |  |  | 4 | self | 4 | 0 | 0 |
| 122 | Bound Mace | 1 |  |  |  |  |  |  |  | 1 |  |  |  | 2 | self | 2 | 0 | 0 |
| 123 | Bound Battle Axe | 1 |  |  |  |  |  | 1 |  | 3 |  |  |  | 5 | self | 5 | 0 | 0 |
| 124 | Bound Spear | 1 |  |  |  |  |  |  |  | 3 |  |  |  | 4 | self | 4 | 0 | 0 |
| 125 | Bound Longbow | 1 |  |  |  |  |  |  |  | 3 |  |  |  | 4 | self | 4 | 0 | 0 |
| 126 | EXTRA SPELL |  |  |  |  |  |  |  |  |  |  |  |  | 0 |           |
| 127 | Bound Cuirass | 1 |  |  |  |  |  | 1 |  | 4 |  |  |  | 6 | self | 6 | 0 | 0 |
| 128 | Bound Helm | 1 |  |  |  |  |  | 1 |  | 2 |  |  |  | 4 | self | 4 | 0 | 0 |
| 129 | Bound Boots | 1 |  |  |  |  |  | 1 |  | 4 |  |  |  | 6 | self | 6 | 0 | 0 |
| 130 | Bound Shield | 1 |  |  |  |  |  | 1 |  | 1 |  |  |  | 3 | self | 3 | 0 | 0 |
| 131 | Bound Gloves | 1 |  |  |  |  |  | 1 |  | 4 |  |  |  | 6 | self | 6 | 0 | 0 |
| 132 | Corprus | 3 |  | 1 |  |  |  |  |  |  |  |  |  | 4 | self | 4 | 0 | 0 |
| 133 | Vampirism |  | 1 |  |  |  |  |  |  |  |  |  | 1 | 2 | self | 2 | 0 | 0 |
| 134 | Summon Centurion Sphere | 1 |  |  |  |  |  |  |  |  |  |  |  | 1 | self | 1 | 0 | 0 |
| 135 | Sun Damage |  | 1 |  |  |  |  |  |  |  | 1 |  |  | 2 | self | 1 | 0 | 1 |
| 136 | Stunted Magicka |  | 1 |  |  |  |  |  |  |  |  |  |  | 1 | self | 1 | 0 | 0 |
| 137 | Summon Fabricant |  |  |  |  |  |  |  |  | 1 |  |  |  | 1 | self | 0 | 1 | 0 |
| 138 | Call Wolf | 1 |  |  |  |  |  |  |  |  |  |  |  | 1 | self | 0 | 0 | 1 |
| 139 | Call Bear | 1 |  |  |  |  |  |  |  |  |  |  |  | 1 | self | 0 | 0 | 1 |
| 140 | Summon Bonewolf | 1 |  |  |  |  |  |  |  |  |  |  |  | 1 | self | 0 | 0 | 1 |
| 141 | sEffectSummonCreature04 |  |  |  |  |  |  |  |  |  |  |  |  | 0 |           |
| 142 | sEffectSummonCreature05 |  |  |  |  |  |  |  |  |  |  |  |  | 0 |           |

Unused effects: 100 Remove Curse, 126 Extra Spell, 141 and 142 (unnamed summon slots).

## 6. Items and item features

Command: `esmdump inv-items <masters>`.

| Base record feature | Morrowind.esm | Tribunal.esm | Bloodmoon.esm | Total |
|---|---|---|---|---|
| ACTI scripted | 437 | 148 | 279 | 864 |
| ACTI total | 697 | 202 | 346 | 1245 |
| ALCH auto-calculated value | 0 | 1 | 0 | 1 |
| ALCH total | 258 | 6 | 2 | 266 |
| APPA total | 22 | 0 | 5 | 27 |
| ARMO enchanted | 83 | 24 | 23 | 130 |
| ARMO scripted | 12 | 19 | 0 | 31 |
| ARMO total | 280 | 96 | 79 | 455 |
| BODY total | 1125 | 94 | 168 | 1387 |
| BOOK enchanted | 129 | 1 | 4 | 134 |
| BOOK scripted | 21 | 4 | 7 | 32 |
| BOOK scroll | 275 | 15 | 28 | 318 |
| BOOK skill book | 137 | 2 | 5 | 144 |
| BOOK total | 574 | 49 | 44 | 667 |
| CLOT enchanted | 309 | 14 | 9 | 332 |
| CLOT scripted | 19 | 6 | 6 | 31 |
| CLOT total | 510 | 31 | 42 | 583 |
| CONT item entries | 3633 | 417 | 590 | 4640 |
| CONT organic | 121 | 12 | 10 | 143 |
| CONT respawns | 91 | 9 | 8 | 108 |
| CONT scripted | 36 | 1 | 23 | 60 |
| CONT total | 890 | 104 | 133 | 1127 |
| CONT with restocking entries (count < 0) | 97 | 16 | 11 | 124 |
| CREA inventory entries | 369 | 118 | 99 | 586 |
| CREA scripted | 74 | 36 | 47 | 157 |
| CREA spell entries | 649 | 343 | 114 | 1106 |
| CREA total | 260 | 97 | 75 | 432 |
| CREA with restocking entries | 1 | 0 | 0 | 1 |
| DOOR scripted | 21 | 16 | 46 | 83 |
| DOOR total | 140 | 87 | 95 | 322 |
| INGR scripted | 6 | 0 | 0 | 6 |
| INGR total | 95 | 12 | 26 | 133 |
| LEVC chance none > 0 | 25 | 0 | 49 | 74 |
| LEVC entries | 1030 | 24 | 146 | 1200 |
| LEVC total | 116 | 5 | 53 | 174 |
| LEVI chance none > 0 | 115 | 9 | 38 | 162 |
| LEVI entries | 2676 | 16 | 201 | 2893 |
| LEVI total | 227 | 12 | 49 | 288 |
| LIGH carriable (flag 0x2) | 151 | 3 | 11 | 165 |
| LIGH scripted | 19 | 8 | 7 | 34 |
| LIGH total | 574 | 44 | 74 | 692 |
| LIGH with sound | 77 | 14 | 12 | 103 |
| LOCK total | 6 | 0 | 0 | 6 |
| MISC gold (id gold_*) | 7 | 0 | 0 | 7 |
| MISC key flag | 285 | 10 | 10 | 305 |
| MISC scripted | 15 | 2 | 6 | 23 |
| MISC soul gem (id misc_soulgem*) | 6 | 1 | 0 | 7 |
| MISC total | 536 | 55 | 76 | 667 |
| NPC_ inventory entries | 17845 | 1064 | 1215 | 20124 |
| NPC_ scripted | 805 | 108 | 185 | 1098 |
| NPC_ spell entries | 5165 | 336 | 374 | 5875 |
| NPC_ total | 2675 | 159 | 215 | 3049 |
| NPC_ with restocking entries | 213 | 11 | 1 | 225 |
| PROB total | 6 | 0 | 0 | 6 |
| REPA total | 6 | 0 | 4 | 10 |
| STAT total | 2788 | 355 | 517 | 3660 |
| WEAP enchanted | 315 | 45 | 58 | 418 |
| WEAP ignores normal weapon resistance | 379 | 48 | 92 | 519 |
| WEAP scripted | 10 | 20 | 4 | 34 |
| WEAP silver | 0 | 0 | 74 | 74 |
| WEAP total | 485 | 74 | 110 | 669 |
| WEAP type arrow | 50 | 2 | 14 | 66 |
| WEAP type axe 1h | 30 | 2 | 13 | 45 |
| WEAP type axe 2h | 18 | 2 | 6 | 26 |
| WEAP type blunt 1h | 37 | 9 | 5 | 51 |
| WEAP type blunt 2h close | 21 | 4 | 1 | 26 |
| WEAP type blunt 2h wide | 41 | 3 | 11 | 55 |
| WEAP type bolt | 18 | 0 | 2 | 20 |
| WEAP type bow | 14 | 2 | 1 | 17 |
| WEAP type crossbow | 2 | 0 | 1 | 3 |
| WEAP type long blade | 48 | 9 | 20 | 77 |
| WEAP type long blade 2h | 35 | 10 | 8 | 53 |
| WEAP type short blade | 98 | 14 | 18 | 130 |
| WEAP type spear | 48 | 4 | 8 | 60 |
| WEAP type thrown | 25 | 13 | 2 | 40 |

Leveled list flags (LEVC 0x1 = all levels up to the PC's; LEVI 0x1 = each item, 0x2 = all levels; spec/esm.md §4.6):

| Leveled list flags | Records |
|---|---|
| LEVC flags 0 | 17 |
| LEVC flags 1 | 157 |
| LEVI flags 0 | 17 |
| LEVI flags 1 | 177 |
| LEVI flags 2 | 13 |
| LEVI flags 3 | 81 |

Placed references (CELL references with these subrecords):

| Placed reference feature (CELL records as stored in each file) | Morrowind.esm | Tribunal.esm | Bloodmoon.esm | Total |
|---|---|---|---|---|
| door to exterior (DODT) | 1111 | 2 | 95 | 1208 |
| door to interior (DODT+DNAM) | 2022 | 251 | 138 | 2411 |
| enchant charge (XCHG) | 149 | 32 | 3 | 184 |
| faction rank (INDX) | 2450 | 0 | 250 | 2700 |
| has key (KNAM) | 420 | 8 | 9 | 437 |
| health / uses (INTV) | 40303 | 2058 | 2750 | 45111 |
| locked (FLTV > 0) | 1455 | 104 | 170 | 1729 |
| owned by NPC (ANAM) | 37781 | 2057 | 2500 | 42338 |
| owned by faction (CNAM) | 2495 | 0 | 250 | 2745 |
| owner global (BNAM) | 31 | 4 | 0 | 35 |
| persistent | 7300 | 1103 | 1061 | 9464 |
| references | 316116 | 15103 | 26473 | 357692 |
| scaled (XSCL) | 95585 | 3430 | 13173 | 112188 |
| soul (XSOL) | 29 | 1 | 0 | 30 |
| stack count (NAM9 != 1) | 115 | 3 | 9 | 127 |
| trapped (TNAM) | 457 | 3 | 8 | 468 |

Our status:
- **Implemented:** item records, inventories of containers and actors (leveled entries resolved), picking up, the inventory and container windows, equipping weapons, armour and clothing, reading books, keys flag decoded, load doors.
- **Partial:** locks (door locks and keys work; containers lock nothing yet); lights (carriable flag read).
- **Missing:** traps (468 trapped references), ownership and theft (42,338 references owned by an NPC, 2,745 by a faction, 35 via a global), item condition and charge on references (INTV, XCHG), souls in placed soul gems (XSOL) and soul gems in general (`HasSoulGem` 85 calls, `RemoveSoulGem` 42), restocking merchants (124 containers, 225 NPCs), respawning containers (108), organic containers (143), using potions and ingredients, scrolls (318), skill books (144), lockpicks / probes / repair tools / apparatus in use, silver and enchanted weapons' effects, stack counts other than 1 on references (127).
- `INTV` is on 45,111 references; its meaning varies by base type (condition, uses) and has not been checked per type.

## 7. AI

Command: `esmdump inv-ai <masters>`.

| AI feature | Morrowind.esm | Tribunal.esm | Bloodmoon.esm | Total |
|---|---|---|---|---|
| CREA package AI_E | 0 | 0 | 1 | 1 |
| CREA package AI_F | 7 | 8 | 2 | 17 |
| CREA package AI_T | 21 | 5 | 0 | 26 |
| CREA package AI_W | 215 | 83 | 71 | 369 |
| CREA records | 260 | 97 | 75 | 432 |
| CREA scripted | 74 | 36 | 47 | 157 |
| CREA with more than one package kind | 4 | 0 | 0 | 4 |
| CREA with no package | 37 | 4 | 1 | 42 |
| CREA with services | 105 | 20 | 5 | 130 |
| NPC_ CNDT (escort/follow cell) | 3 | 0 | 0 | 3 |
| NPC_ package AI_F | 63 | 8 | 12 | 83 |
| NPC_ package AI_T | 149 | 0 | 0 | 149 |
| NPC_ package AI_W | 2602 | 149 | 190 | 2941 |
| NPC_ records | 2675 | 159 | 215 | 3049 |
| NPC_ scripted | 805 | 108 | 185 | 1098 |
| NPC_ travel destinations (DODT) | 112 | 0 | 5 | 117 |
| NPC_ with more than one package kind | 47 | 1 | 0 | 48 |
| NPC_ with no package | 16 | 3 | 13 | 32 |
| NPC_ with services | 615 | 24 | 11 | 650 |
| NPC_ with travel destinations | 34 | 0 | 4 | 38 |
| PGRD connections | 109873 | 17377 | 28895 | 156145 |
| PGRD path grids | 1194 | 89 | 103 | 1386 |
| PGRD points | 41745 | 5184 | 6842 | 53771 |

| AI_W detail | Records |
|---|---|
| AI_W distance 0 (stands in place) | 890 |
| AI_W with idle chances | 3310 |

AI packages started from scripts (from §2): AIWander 255 calls, AIFollow 115, AITravel 96, AIFollowCell 20, AIEscort 5; plus GetAIPackageDone 99, GetCurrentAIPackage 53.

**AIDT services bits.** The masters do not name them; the classes that carry each bit suggest the meaning (I): 0x1 weapons, 0x2 armour, 0x4 clothing, 0x8 books, 0x10 ingredients, 0x20 lockpicks, 0x40 probes, 0x80 lights, 0x100 apparatus, 0x200 repair items, 0x400 misc, 0x800 spells, 0x1000 magic items, 0x2000 potions, 0x4000 training, 0x8000 spellmaking, 0x10000 enchanting, 0x20000 repair. The bits from 0x80000 up are mostly on creatures; meaning unknown.

| AIDT services bit | Morrowind.esm | Tribunal.esm | Bloodmoon.esm | Total | Most common NPC classes |
|---|---|---|---|---|---|
| 0x1 | 132 | 9 | 5 | 146 | smith 48, trader service 45, enchanter service 22, pawnbroker 21 |
| 0x2 | 131 | 9 | 5 | 145 | smith 48, trader service 46, enchanter service 22, pawnbroker 21 |
| 0x4 | 98 | 6 | 1 | 105 | trader service 45, enchanter service 22, pawnbroker 21, clothier 11 |
| 0x8 | 115 | 10 | 3 | 128 | trader service 44, priest service 24, enchanter service 22, savant service 19 |
| 0x10 | 215 | 14 | 4 | 233 | trader service 57, healer service 35, priest service 25, pawnbroker 21 |
| 0x20 | 80 | 2 | 0 | 82 | pawnbroker 21, (creature) 21, thief service 16, assassin service 9 |
| 0x40 | 54 | 2 | 0 | 56 | pawnbroker 21, thief service 16, assassin service 9, trader service 2 |
| 0x80 | 62 | 4 | 1 | 67 | trader service 44, pawnbroker 20, trader 1, smuggler 1 |
| 0x100 | 45 | 4 | 0 | 49 | alchemist service 19, apothecary service 18, pawnbroker 5, trader service 3 |
| 0x200 | 133 | 8 | 4 | 145 | smith 48, trader service 45, pawnbroker 21, (creature) 21 |
| 0x400 | 93 | 5 | 1 | 99 | trader service 49, enchanter service 22, pawnbroker 21, trader 1 |
| 0x800 | 88 | 7 | 2 | 97 | healer service 30, priest service 23, nightblade service 16, mage service 14 |
| 0x1000 | 117 | 5 | 1 | 123 | trader service 45, enchanter service 22, (creature) 22, pawnbroker 21 |
| 0x2000 | 213 | 14 | 5 | 232 | trader service 52, healer service 35, priest service 25, (creature) 23 |
| 0x4000 | 307 | 1 | 0 | 308 | scout 73, agent 73, monk service 23, master-at-arms 21 |
| 0x8000 | 39 | 5 | 0 | 44 | priest service 23, mage service 12, sorcerer service 4, wise woman service 3 |
| 0x10000 | 23 | 1 | 0 | 24 | enchanter service 22, sorcerer 1, guard 1 |
| 0x20000 | 74 | 4 | 4 | 82 | smith 48, (creature) 21, trader service 5, guard 4 |
| 0x80000 | 4 | 0 | 2 | 6 | (creature) 6 |
| 0x200000 | 121 | 20 | 3 | 144 | (creature) 124, warrior 3, guard 3, noble 2 |
| 0x400000 | 4 | 0 | 2 | 6 | (creature) 6 |
| 0x800000 | 125 | 20 | 5 | 150 | (creature) 130, warrior 3, guard 3, noble 2 |
| 0x1000000 | 4 | 0 | 2 | 6 | (creature) 6 |

Record flags (meanings known for NPC_ 0x1 female and 0x10 auto-calculated, spec/esm.md; 0x8 is set on every record; others not established):

| NPC_ FLAG bit | Morrowind.esm | Tribunal.esm | Bloodmoon.esm | Total |
|---|---|---|---|---|
| 0x1 | 1080 | 43 | 52 | 1175 |
| 0x2 | 40 | 9 | 2 | 51 |
| 0x4 | 61 | 8 | 13 | 82 |
| 0x8 | 2675 | 159 | 215 | 3049 |
| 0x10 | 1767 | 88 | 88 | 1943 |
| 0x400 | 0 | 0 | 1 | 1 |

| CREA FLAG bit | Morrowind.esm | Tribunal.esm | Bloodmoon.esm | Total |
|---|---|---|---|---|
| 0x1 | 26 | 13 | 9 | 48 |
| 0x2 | 28 | 16 | 3 | 47 |
| 0x4 | 25 | 20 | 19 | 64 |
| 0x8 | 260 | 97 | 75 | 432 |
| 0x10 | 5 | 14 | 4 | 23 |
| 0x20 | 13 | 2 | 0 | 15 |
| 0x40 | 196 | 83 | 66 | 345 |
| 0x80 | 2 | 2 | 1 | 5 |
| 0x400 | 26 | 14 | 9 | 49 |
| 0x800 | 12 | 24 | 0 | 36 |

Our status:
- **Implemented / partial:** AI_W from the record drives `UAshWanderComponent` (remaster wander: idles weighted by the idle chances, straight-line walks, no schedules). Script AIWander / AITravel / AIFollow / AIEscort set packages on the same component, moving in straight lines. Fight (AIDT) decides hostility; Alarm decides who reports crimes and who arrests.
- **Missing:** path grids (1,386 grids, 53,771 points, 156,145 connections; none decoded), AI_T / AI_F / AI_E / AI_A packages in records (149 NPCs travel, 83 NPCs and 17 creatures follow), AIFollowCell, Flee and Hello (greeting distance), all services (650 NPCs and 130 creatures offer some: barter, training, spellmaking, enchanting, repair, spell sales), travel destinations (38 NPCs, 117 destinations), creature flags (flying, swimming, walking, respawn and the rest).

## 8. Animation groups and text keys

Command: `nifsurvey textkeys <bsas>`. Every `NiTextKeyExtraData` line is split at the first colon into a group and a key; `Sound:` and `SoundGen:` lines are counted as their own kinds.

files with text keys 505 (each skeleton's `.nif` and its `.kf` both carry keys, so most groups count twice), key lines 24,896, groups 152, key kinds 70.

**Groups**, with whether our importer makes a clip from them (`FAshImporter::ImportActorAnims`):

<details><summary>152 groups</summary>

| Group | Keys | Files | Imported |
|---|---|---|---|
| attack1 | 470 | 158 | yes |
| attack2 | 472 | 158 | yes |
| attack3 | 468 | 158 | yes |
| blink | 334 | 167 | no |
| bowandarrow | 84 | 6 | no |
| crossbow | 84 | 6 | no |
| death1 | 378 | 188 | yes |
| death2 | 158 | 78 | no |
| death3 | 108 | 54 | no |
| death4 | 20 | 10 | no |
| death5 | 20 | 10 | no |
| deathknockdown | 322 | 160 | no |
| deathknockout | 328 | 164 | no |
| handtohand | 518 | 14 | yes |
| hit1 | 344 | 172 | yes |
| hit2 | 196 | 98 | no |
| hit3 | 136 | 68 | no |
| hit4 | 36 | 18 | no |
| hit5 | 36 | 18 | no |
| idle | 720 | 315 | yes |
| idle1h | 44 | 18 | yes |
| idle2 | 758 | 287 | yes |
| idle2c | 12 | 6 | yes |
| idle2w | 12 | 6 | no |
| idle3 | 790 | 259 | yes |
| idle4 | 226 | 76 | yes |
| idle5 | 86 | 36 | yes |
| idle6 | 60 | 24 | yes |
| idle7 | 20 | 8 | yes |
| idle8 | 20 | 8 | yes |
| idle9 | 20 | 10 | yes |
| idlecrossbow | 12 | 6 | no |
| idlehh | 28 | 14 | yes |
| idlesneak | 20 | 10 | no |
| idlespell | 72 | 22 | no |
| idlestorm | 24 | 6 | no |
| idleswim | 32 | 16 | no |
| inventoryhandtohand | 8 | 4 | no |
| inventoryweapononehand | 8 | 4 | no |
| inventoryweapontwohand | 8 | 4 | no |
| inventoryweapontwowide | 8 | 4 | no |
| jump | 48 | 12 | no |
| jump1h | 24 | 6 | no |
| jump2c | 24 | 6 | no |
| jump2w | 24 | 6 | no |
| jumphh | 56 | 14 | no |
| knockdown | 348 | 172 | yes |
| knockout | 690 | 172 | no |
| pickprobe | 48 | 6 | no |
| runback | 64 | 16 | no |
| runback1h | 48 | 12 | no |
| runback2c | 24 | 6 | no |
| runback2w | 24 | 6 | no |
| runbackhh | 56 | 14 | no |
| runforward | 664 | 166 | yes |
| runforward1h | 88 | 22 | no |
| runforward2c | 24 | 6 | no |
| runforward2w | 24 | 6 | no |
| runforwardhh | 56 | 14 | no |
| runleft | 48 | 12 | no |
| runleft1h | 24 | 6 | no |
| runleft2c | 24 | 6 | no |
| runleft2w | 24 | 6 | no |
| runlefthh | 56 | 14 | no |
| runright | 48 | 12 | no |
| runright1h | 24 | 6 | no |
| runright2c | 24 | 6 | no |
| runright2w | 24 | 6 | no |
| runrighthh | 56 | 14 | no |
| shield | 36 | 12 | no |
| sneakback | 48 | 12 | no |
| sneakback1h | 24 | 6 | no |
| sneakback2c | 24 | 6 | no |
| sneakback2w | 24 | 6 | no |
| sneakbackhh | 56 | 14 | no |
| sneakforward | 48 | 12 | no |
| sneakforward1h | 24 | 6 | no |
| sneakforward2c | 24 | 6 | no |
| sneakforward2w | 24 | 6 | no |
| sneakforwardhh | 56 | 14 | no |
| sneakleft | 48 | 12 | no |
| sneakleft1h | 24 | 6 | no |
| sneakleft2c | 24 | 6 | no |
| sneakleft2w | 24 | 6 | no |
| sneaklefthh | 56 | 14 | no |
| sneakright | 48 | 12 | no |
| sneakright1h | 24 | 6 | no |
| sneakright2c | 24 | 6 | no |
| sneakright2w | 24 | 6 | no |
| sneakrighthh | 56 | 14 | no |
| spellcast | 306 | 26 | no |
| spellturnleft | 72 | 18 | no |
| spellturnright | 72 | 18 | no |
| swimattack1 | 18 | 6 | no |
| swimattack2 | 18 | 6 | no |
| swimattack3 | 18 | 6 | no |
| swimdeath | 32 | 16 | no |
| swimdeath2 | 12 | 6 | no |
| swimdeath3 | 12 | 6 | no |
| swimdeathknockdown | 32 | 16 | no |
| swimdeathknockout | 32 | 16 | no |
| swimhit1 | 12 | 6 | no |
| swimhit2 | 12 | 6 | no |
| swimhit3 | 12 | 6 | no |
| swimknockdown | 36 | 18 | no |
| swimknockout | 72 | 18 | no |
| swimrunback | 40 | 10 | no |
| swimrunforward | 72 | 18 | no |
| swimrunleft | 40 | 10 | no |
| swimrunright | 40 | 10 | no |
| swimturnleft | 28 | 10 | no |
| swimturnright | 40 | 10 | no |
| swimwalkback | 40 | 10 | no |
| swimwalkforward | 72 | 18 | no |
| swimwalkleft | 40 | 10 | no |
| swimwalkright | 40 | 10 | no |
| talk | 334 | 167 | no |
| throwweapon | 112 | 8 | no |
| torch | 12 | 6 | no |
| turnleft | 658 | 170 | yes |
| turnleft1h | 80 | 20 | no |
| turnleft2c | 24 | 6 | no |
| turnleft2w | 24 | 6 | no |
| turnlefthh | 56 | 14 | no |
| turnright | 664 | 170 | yes |
| turnright1h | 80 | 20 | no |
| turnright2c | 24 | 6 | no |
| turnright2w | 24 | 6 | no |
| turnrighthh | 56 | 14 | no |
| walkback | 96 | 24 | no |
| walkback1h | 64 | 16 | no |
| walkback2c | 24 | 6 | no |
| walkback2w | 24 | 6 | no |
| walkbackhh | 56 | 14 | no |
| walkforward | 698 | 172 | yes |
| walkforward1h | 104 | 26 | no |
| walkforward2c | 24 | 6 | no |
| walkforward2w | 24 | 6 | no |
| walkforwardhh | 56 | 14 | no |
| walkleft | 48 | 12 | no |
| walkleft1h | 48 | 12 | no |
| walkleft2c | 24 | 6 | no |
| walkleft2w | 24 | 6 | no |
| walklefthh | 56 | 14 | no |
| walkright | 48 | 12 | no |
| walkright1h | 48 | 12 | no |
| walkright2c | 24 | 6 | no |
| walkright2w | 24 | 6 | no |
| walkrighthh | 56 | 14 | no |
| weapononehand | 780 | 20 | yes |
| weapontwohand | 234 | 6 | yes |
| weapontwowide | 234 | 6 | no |

</details>

Imported: Idle, Idle2–Idle9, WalkForward, TurnLeft, TurnRight, RunForward, Hit1, Death1, Knockdown, Attack1–3, WeaponOneHand / HandToHand / WeaponTwoHand (chop, slash, thrust sub-ranges), Idle1h, Idlehh, Idle2c. Missing families: all other movement (walk/run/sneak back and sideways, all 1h/2c/2w/hh variants, jump, swim), Hit2–5, Death2–5, DeathKnockdown/Knockout, Knockout, SpellCast and spell turns, BowAndArrow, Crossbow, ThrowWeapon, PickProbe, Shield, Torch, Talk, Blink, Inventory* poses, IdleSpell/IdleSneak/IdleSwim/IdleStorm and the swim combat groups.

**Key kinds:**

| Key | Count | Used by our importer |
|---|---|---|
| block hit | 12 | no |
| block start | 12 | no |
| block stop | 12 | no |
| chop hit | 46 | used |
| chop large follow start | 46 | no |
| chop large follow stop | 46 | no |
| chop max attack | 46 | no |
| chop medium follow start | 46 | no |
| chop medium follow stop | 46 | no |
| chop min attack | 46 | no |
| chop min hit | 46 | no |
| chop small follow start | 46 | no |
| chop small follow stop | 46 | used |
| chop start | 46 | used |
| equip attach | 58 | no |
| equip start | 96 | no |
| equip stop | 96 | no |
| hit | 474 | used |
| loop start | 2077 | used |
| loop stop | 2031 | used |
| self release | 24 | no |
| self start | 24 | no |
| self stop | 24 | no |
| shoot attach | 6 | no |
| shoot follow attach | 14 | no |
| shoot follow start | 20 | no |
| shoot follow stop | 20 | no |
| shoot max attack | 20 | no |
| shoot min attack | 20 | no |
| shoot min hit | 20 | no |
| shoot release | 20 | no |
| shoot start | 20 | no |
| slash hit | 46 | used |
| slash large follow start | 46 | no |
| slash large follow stop | 46 | no |
| slash max attack | 46 | no |
| slash medium follow start | 46 | no |
| slash medium follow stop | 46 | no |
| slash min attack | 46 | no |
| slash min hit | 46 | no |
| slash small follow start | 46 | no |
| slash small follow stop | 46 | used |
| slash start | 46 | used |
| sound: <SOUN id> | 494 | no |
| soundgen: <type> | 7290 | used |
| start | 5047 | used |
| start loop | 6 | no |
| stop | 5047 | used |
| stop loop | 4 | no |
| stop. | 2 | no |
| target release | 26 | no |
| target start | 26 | no |
| target stop | 26 | no |
| thrust hit | 46 | used |
| thrust large follow start | 46 | no |
| thrust large follow stop | 46 | no |
| thrust max attack | 46 | no |
| thrust medium follow start | 46 | no |
| thrust medium follow stop | 46 | no |
| thrust min attack | 46 | no |
| thrust min hit | 46 | no |
| thrust small follow start | 46 | no |
| thrust small follow stop | 46 | used |
| thrust start | 46 | used |
| touch release | 20 | no |
| touch start | 20 | no |
| touch stop | 20 | no |
| unequip detach | 58 | no |
| unequip start | 96 | no |
| unequip stop | 96 | no |

**SoundGen arguments** (kind and optional volume, pitch):

| SoundGen argument | Count |
|---|---|
| land | 568 |
| land 0.3 | 4 |
| land 0.5 | 18 |
| land 0.7 | 4 |
| left | 2292 |
| left 0.5 | 6 |
| left,, | 4 |
| moan | 490 |
| moan 0.1 | 2 |
| moan 0.3 | 4 |
| moan 0.4 | 6 |
| moan 0.5 | 18 |
| moan 0.5 1.0 | 6 |
| moan 1.0 | 2 |
| right | 2352 |
| right 0.5 | 6 |
| roar | 520 |
| scream | 836 |
| swimleft | 56 |
| swimright | 96 |
Our importer turns SoundGen keys into notifies and uses Start / Stop / Loop Start / Loop Stop for clip ranges and Hit for the blow. `Sound: <id>` keys (494), equip / unequip, shoot, spell (self / touch / target) and block keys are not used yet.

## 9. NIF features

Command: `nifsurvey blockfiles <bsas>`. All 7,482 files (7,320 `.nif`, 162 `.kf`) parse with `ash::nif`.

| Block type | Instances | .nif files | .kf files | Our status |
|---|---|---|---|---|
| NiTriShape | 41859 | 7279 | 0 | used: static and skinned meshes |
| NiTriShapeData | 41707 | 7279 | 0 | used |
| NiNode | 33728 | 6886 | 0 | used |
| NiTexturingProperty | 25797 | 7251 | 0 | partial: base texture only; glow, dark, detail, bump maps not |
| NiSourceTexture | 22021 | 7251 | 0 | used (external files) |
| NiMaterialProperty | 19416 | 7310 | 0 | used |
| NiKeyframeController | 10480 | 395 | 162 | used for actor .kf clips; object animation in .nif (banners, silt strider) not played |
| NiKeyframeData | 10057 | 369 | 162 | as above |
| NiStringExtraData | 7050 | 761 | 162 | used: NCO no-collision, .kf bone names |
| NiAlphaProperty | 4601 | 940 | 0 | used: masked / translucent |
| RootCollisionNode | 3399 | 3399 | 0 | used: collision mesh |
| NiSkinInstance | 3069 | 556 | 0 | used: actors |
| NiSkinData | 3069 | 556 | 0 | used: actors |
| NiZBufferProperty | 1376 | 579 | 0 | parsed, ignored |
| NiBSParticleNode | 676 | 271 | 0 | parsed, treated as a node |
| NiParticleSystemController | 636 | 258 | 0 | parsed, not rendered |
| NiParticleGrowFade | 572 | 245 | 0 | parsed, not rendered |
| NiVertexColorProperty | 554 | 553 | 0 | parsed; vertex colours come from the shape data |
| NiTextKeyExtraData | 513 | 343 | 162 | used: clip ranges, SoundGen, Hit |
| NiRotatingParticlesData | 489 | 213 | 0 | parsed, not rendered |
| NiRotatingParticles | 489 | 213 | 0 | parsed, skipped |
| NiBSAnimationNode | 435 | 156 | 0 | parsed, treated as a node (its animation not played) |
| NiMorphData | 324 | 273 | 0 | parsed, not played |
| NiGeomMorpherController | 324 | 273 | 0 | parsed, not played (head blinks, lip movement) |
| NiVisData | 309 | 42 | 0 | parsed, not played |
| NiVisController | 309 | 42 | 0 | parsed, not played |
| NiGravity | 193 | 69 | 0 | parsed, not rendered |
| NiFloatData | 189 | 51 | 0 | parsed, not played |
| NiAutoNormalParticlesData | 189 | 73 | 0 | parsed, not rendered |
| NiAutoNormalParticles | 189 | 73 | 0 | parsed, skipped |
| NiAlphaController | 188 | 51 | 0 | parsed, not played |
| NiBillboardNode | 184 | 22 | 0 | parsed, treated as a plain node (no billboarding) |
| NiSequenceStreamHelper | 162 | 0 | 162 | used: .kf root |
| NiParticleRotation | 123 | 49 | 0 | parsed, not rendered |
| NiUVData | 116 | 50 | 0 | parsed, not played |
| NiUVController | 116 | 50 | 0 | parsed, not played (scrolling water, lava) |
| NiTextureEffect | 106 | 40 | 0 | parsed, not rendered (environment maps) |
| NiParticleColorModifier | 85 | 51 | 0 | parsed, not rendered |
| NiColorData | 85 | 51 | 0 | parsed, not played |
| NiPathController | 56 | 5 | 0 | parsed, not played |
| NiBSPArrayController | 42 | 16 | 0 | parsed, not rendered |
| NiWireframeProperty | 15 | 15 | 0 | read (flag kept) |
| NiVertWeightsExtraData | 14 | 8 | 0 | parsed, unused |
| NiPosData | 11 | 7 | 0 | parsed, not played |
| NiShadeProperty | 10 | 8 | 0 | parsed, ignored |
| NiMaterialColorController | 10 | 6 | 0 | parsed, not played |
| NiSpecularProperty | 8 | 3 | 0 | parsed, ignored |
| AvoidNode | 7 | 7 | 0 | parsed, treated as a node |
| NiCamera | 5 | 5 | 0 | parsed, ignored |
| NiPixelData | 2 | 2 | 0 | parsed; embedded textures not used |
| NiDitherProperty | 2 | 2 | 0 | parsed, ignored |
| NiPlanarCollider | 1 | 1 | 0 | parsed, not rendered |

Summary: geometry, skinning, textures, materials, alpha and collision are handled. Everything animated inside a model (keyframes on objects, visibility, UV scrolling, morphs, alpha and material colour controllers, paths) and every particle system is parsed but not reproduced; so are environment maps (NiTextureEffect), billboarding and the extra texture maps of NiTexturingProperty.

## 10. GMSTs and globals

Command: `esmdump inv-globals <masters>`. Scripts cannot read GMSTs; they are read by the engine only. Categories are by keywords in the name (rough; strings starting with `s` are UI text).

GMST records: MW 1,449, TR 101, BM 102 (the expansions mostly re-store Morrowind.esm settings and add their own). Our code reads 27 GMSTs by name (crime amounts and multipliers, armour weight classes, skill bonuses, unarmored and magicka multipliers).

| GMST category (by name keyword) | Morrowind.esm | Tribunal.esm | Bloodmoon.esm | Total |
|---|---|---|---|---|
| text: other UI / messages | 877 | 40 | 40 | 957 |
| text: magic effect names | 138 | 6 | 6 | 150 |
| text: magic UI | 83 | 6 | 6 | 95 |
| werewolf | 0 | 45 | 45 | 90 |
| text: skill / attribute names | 50 | 0 | 0 | 50 |
| combat | 45 | 0 | 0 | 45 |
| other | 39 | 1 | 1 | 41 |
| magic | 38 | 0 | 1 | 39 |
| movement | 35 | 0 | 0 | 35 |
| leveling / skills | 24 | 0 | 0 | 24 |
| crime | 22 | 0 | 0 | 22 |
| security | 15 | 0 | 0 | 15 |
| stealth | 12 | 0 | 0 | 12 |
| combat / AI | 10 | 1 | 1 | 12 |
| barter / services | 12 | 0 | 0 | 12 |
| fatigue / health | 7 | 2 | 2 | 11 |
| disposition / persuasion | 11 | 0 | 0 | 11 |
| magic: alchemy | 8 | 0 | 0 | 8 |
| magic: enchanting | 7 | 0 | 0 | 7 |
| AI / dialogue | 6 | 0 | 0 | 6 |
| AI | 6 | 0 | 0 | 6 |
| rest / time | 2 | 0 | 0 | 2 |
| rendering / UI | 2 | 0 | 0 | 2 |

**Globals:** 143 distinct (145 GLOB records). 134 are read or set by scripts or result scripts, 77 appear in dialogue conditions, 6 by neither: `abelmawiaCounter`, `CharGenBreadState`, `HasBlade`, `MT_WritDiscount`, `TimeScale`, `Year` (TimeScale and Year are engine time globals). Our runtime keeps all globals, maps `GameHour`, `DaysPassed` and `TimeScale` to the clock, and updates the crime globals (`PCHasCrimeGold`, `CrimeGoldTurnIn`, `PCHasTurnIn`, `CrimeGoldDiscount`) and `CharGenState` itself. Globals the engine is expected to drive and we do not yet: `Day`, `Month`, `Year`, `PCRace`, `PCVampire`, `PCWerewolf`, `PCKnownWerewolf`, `Random100`, `NPCVoiceDistance`, `WerewolfClawMult` and similar (I: by name; check each when the system arrives).

<details><summary>Every global with its references</summary>

| Global | First file | Scripts | Result fragments | Dialogue conditions |
|---|---|---|---|---|
| abelmawiaCounter | Morrowind.esm | 0 | 0 | 0 |
| AeslipTalk | Bloodmoon.esm | 1 | 1 | 2 |
| aferguard | Bloodmoon.esm | 4 | 1 | 9 |
| artoriachosen | Bloodmoon.esm | 3 | 3 | 25 |
| bladefix | Tribunal.esm | 1 | 1 | 4 |
| Bone | Morrowind.esm | 1 | 0 | 0 |
| caenlorndead | Bloodmoon.esm | 1 | 0 | 1 |
| cariustalk | Bloodmoon.esm | 1 | 2 | 3 |
| Carniusloc | Bloodmoon.esm | 4 | 0 | 3 |
| CharGenBreadState | Morrowind.esm | 0 | 0 | 0 |
| CharGenState | Morrowind.esm | 9 | 0 | 1 |
| ColonyNord | Bloodmoon.esm | 1 | 0 | 13 |
| ColonyService | Bloodmoon.esm | 9 | 8 | 20 |
| ColonySide | Bloodmoon.esm | 3 | 2 | 230 |
| ColonyState | Bloodmoon.esm | 38 | 25 | 56 |
| ColonyStock | Bloodmoon.esm | 0 | 21 | 4 |
| Contract_Calvus_Days_left | Tribunal.esm | 1 | 0 | 0 |
| contractCalvusDay | Tribunal.esm | 1 | 0 | 0 |
| contractCalvusMonth | Tribunal.esm | 1 | 0 | 0 |
| CrimeGoldDiscount | Morrowind.esm | 1 | 1 | 0 |
| CrimeGoldTurnIn | Morrowind.esm | 0 | 1 | 0 |
| Day | Morrowind.esm | 66 | 0 | 0 |
| DaysPassed | Tribunal.esm | 2 | 1 | 0 |
| DBAttack | Tribunal.esm | 3 | 2 | 4 |
| deaddaedra | Bloodmoon.esm | 1 | 0 | 0 |
| DestroyBlight | Morrowind.esm | 5 | 0 | 0 |
| DraugrKilled | Bloodmoon.esm | 1 | 0 | 2 |
| Droth_var | Tribunal.esm | 2 | 2 | 2 |
| DuelActive | Morrowind.esm | 9 | 0 | 0 |
| DuelMiss | Tribunal.esm | 1 | 0 | 0 |
| ExpFightersGuild | Morrowind.esm | 0 | 1 | 2 |
| ExpImperialCult | Morrowind.esm | 0 | 3 | 5 |
| ExpImperialLegion | Morrowind.esm | 0 | 1 | 4 |
| ExpMagesGuild | Morrowind.esm | 1 | 0 | 62 |
| ExpMoragTong | Morrowind.esm | 0 | 1 | 2 |
| ExpRedoran | Morrowind.esm | 0 | 6 | 10 |
| ExpTemple | Morrowind.esm | 0 | 1 | 4 |
| ExpThievesGuild | Morrowind.esm | 0 | 3 | 8 |
| FabAttack | Tribunal.esm | 8 | 0 | 0 |
| fargothwalk | Morrowind.esm | 2 | 1 | 2 |
| FoundBooze | Bloodmoon.esm | 1 | 0 | 6 |
| FreedSlavesCounter | Morrowind.esm | 0 | 4 | 5 |
| GameHour | Morrowind.esm | 28 | 0 | 9 |
| garnasguard | Bloodmoon.esm | 4 | 1 | 9 |
| GG_Gate1_State | Morrowind.esm | 1 | 0 | 0 |
| GG_Gate2_State | Morrowind.esm | 1 | 0 | 0 |
| gobchiefdead | Tribunal.esm | 2 | 0 | 0 |
| gratianguard | Bloodmoon.esm | 4 | 1 | 9 |
| HasBlade | Tribunal.esm | 0 | 0 | 0 |
| HeartDestroyed | Morrowind.esm | 6 | 0 | 0 |
| HelAss | Tribunal.esm | 0 | 2 | 20 |
| helsassdead | Tribunal.esm | 1 | 0 | 0 |
| HortatorVotes | Morrowind.esm | 1 | 0 | 6 |
| huntercount | Bloodmoon.esm | 2 | 0 | 0 |
| huntersdead | Bloodmoon.esm | 3 | 0 | 0 |
| KarrodBeaten | Tribunal.esm | 3 | 1 | 7 |
| karrodBribe | Tribunal.esm | 2 | 1 | 2 |
| KarrodCheapShot | Tribunal.esm | 2 | 1 | 1 |
| KarrodFightStart | Tribunal.esm | 6 | 2 | 4 |
| KGaveBlade | Tribunal.esm | 0 | 1 | 2 |
| KingHit | Tribunal.esm | 3 | 4 | 0 |
| krishcount | Bloodmoon.esm | 2 | 0 | 0 |
| luciuschosen | Bloodmoon.esm | 5 | 3 | 27 |
| MaduraRescued | Morrowind.esm | 1 | 0 | 9 |
| MarynDetect | Bloodmoon.esm | 1 | 0 | 0 |
| MatchMakeFons | Tribunal.esm | 2 | 13 | 35 |
| MatchMakeGoval | Tribunal.esm | 2 | 11 | 34 |
| MatchMakeSunel | Tribunal.esm | 2 | 10 | 32 |
| MatchMakeSwitch | Tribunal.esm | 4 | 0 | 4 |
| MercenaryNear | Tribunal.esm | 1 | 0 | 1 |
| MonopolyVotes | Morrowind.esm | 1 | 0 | 2 |
| Month | Morrowind.esm | 24 | 0 | 0 |
| MournholdAttack | Tribunal.esm | 1 | 0 | 21 |
| MournWeather | Tribunal.esm | 5 | 0 | 21 |
| MT_LegitKills | Morrowind.esm | 4 | 0 | 5 |
| MT_NewCrimeLevel | Morrowind.esm | 4 | 0 | 5 |
| MT_WritDiscount | Morrowind.esm | 0 | 0 | 0 |
| MuseumDonations | Tribunal.esm | 0 | 32 | 3 |
| NPCVoiceDistance | Morrowind.esm | 28 | 0 | 0 |
| OwnershipHHCS | Morrowind.esm | 0 | 3 | 0 |
| part | Bloodmoon.esm | 5 | 0 | 0 |
| PCGold | Tribunal.esm | 1 | 0 | 17 |
| PCHasCrimeGold | Morrowind.esm | 0 | 0 | 14 |
| PCHasGoldDiscount | Morrowind.esm | 0 | 0 | 1 |
| PCHasTurnIn | Morrowind.esm | 0 | 0 | 5 |
| PCKnownReset | Bloodmoon.esm | 1 | 2 | 1 |
| PCKnownWerewolf | Bloodmoon.esm | 3 | 0 | 4 |
| PCRace | Morrowind.esm | 2 | 0 | 1019 |
| PCVampire | Morrowind.esm | 18 | 0 | 0 |
| PCWerewolf | Bloodmoon.esm | 15 | 0 | 23 |
| PlagueActivate | Tribunal.esm | 1 | 0 | 6 |
| PlagueRock | Tribunal.esm | 3 | 0 | 0 |
| PlagueStage | Tribunal.esm | 2 | 0 | 1 |
| Random100 | Morrowind.esm | 2 | 0 | 5295 |
| ratskilled | Morrowind.esm | 1 | 0 | 0 |
| RedoranMurdered | Morrowind.esm | 3 | 0 | 12 |
| Rent_Aldruhn_Skar | Morrowind.esm | 1 | 0 | 0 |
| Rent_Balmora_Council | Morrowind.esm | 1 | 0 | 0 |
| Rent_Balmora_Eight | Morrowind.esm | 1 | 0 | 0 |
| Rent_Balmora_Lucky | Morrowind.esm | 1 | 0 | 0 |
| Rent_Balmora_South | Morrowind.esm | 1 | 0 | 0 |
| Rent_Caldera_Shenk | Morrowind.esm | 1 | 0 | 0 |
| Rent_Ebon_Six | Morrowind.esm | 1 | 0 | 0 |
| Rent_Ghost_Dusk | Morrowind.esm | 1 | 0 | 0 |
| Rent_Maargan_Andus | Morrowind.esm | 1 | 0 | 0 |
| Rent_MH_Guar | Tribunal.esm | 1 | 0 | 0 |
| Rent_Pelagiad_Halfway | Morrowind.esm | 1 | 0 | 0 |
| Rent_RavenRock | Bloodmoon.esm | 2 | 0 | 0 |
| Rent_SMora_Faras | Morrowind.esm | 1 | 0 | 0 |
| Rent_SMora_Gateway | Morrowind.esm | 1 | 0 | 0 |
| Rent_TelAruhn_Plot | Morrowind.esm | 1 | 0 | 0 |
| Rent_TelBran_Sethan | Morrowind.esm | 1 | 0 | 0 |
| Rent_TelMora_Covenant | Morrowind.esm | 1 | 0 | 0 |
| Rent_Vivec_Black | Morrowind.esm | 1 | 0 | 0 |
| Rent_Vivec_Flower | Morrowind.esm | 1 | 0 | 0 |
| Rent_Vivec_Lizard | Morrowind.esm | 1 | 0 | 0 |
| Rent_Vos_Varo | Morrowind.esm | 1 | 0 | 0 |
| riekkilled | Bloodmoon.esm | 2 | 0 | 0 |
| ShrineCleanse | Tribunal.esm | 1 | 0 | 2 |
| SkaalAttack | Bloodmoon.esm | 9 | 1 | 4 |
| smugDead | Bloodmoon.esm | 3 | 0 | 0 |
| stones | Bloodmoon.esm | 6 | 0 | 0 |
| Stronghold | Morrowind.esm | 30 | 0 | 1 |
| TelvanniDead | Morrowind.esm | 4 | 0 | 1 |
| TGglove | Morrowind.esm | 1 | 0 | 9 |
| ThreadsWebspinner | Morrowind.esm | 0 | 52 | 27 |
| TimeScale | Morrowind.esm | 0 | 0 | 0 |
| trackercount | Bloodmoon.esm | 3 | 0 | 0 |
| trackerpause | Bloodmoon.esm | 1 | 0 | 0 |
| trackersdead | Bloodmoon.esm | 3 | 0 | 0 |
| trollsdead | Bloodmoon.esm | 2 | 0 | 4 |
| UnsealedEdryno1 | Morrowind.esm | 1 | 0 | 2 |
| UnsealedOdral1 | Morrowind.esm | 1 | 0 | 2 |
| VampClan | Morrowind.esm | 12 | 0 | 75 |
| VampKills | Morrowind.esm | 3 | 0 | 15 |
| wearingHelmHHDA | Morrowind.esm | 1 | 0 | 9 |
| WearingLegionUni | Morrowind.esm | 1 | 0 | 4 |
| WearingOrdinatorUni | Morrowind.esm | 1 | 0 | 3 |
| wereBdead | Bloodmoon.esm | 2 | 0 | 0 |
| WerewolfClawMult | Bloodmoon.esm | 2 | 0 | 0 |
| werewolfdead | Bloodmoon.esm | 6 | 0 | 0 |
| wraithguardEquipped | Morrowind.esm | 4 | 0 | 10 |
| Year | Morrowind.esm | 0 | 0 | 0 |

</details>

## 11. World

Command: `esmdump inv-world <masters>`.

| World record / feature | Morrowind.esm | Tribunal.esm | Bloodmoon.esm | Total |
|---|---|---|---|---|
| BSGN | 13 | 0 | 0 | 13 |
| CELL exterior | 1404 | 18 | 173 | 1595 |
| CELL exterior with a name | 106 | 4 | 22 | 132 |
| CELL interior | 1134 | 103 | 103 | 1340 |
| CELL interior flagged 0x80 (behaves like exterior, I) | 0 | 5 | 0 | 5 |
| CELL interior with water height | 1134 | 98 | 103 | 1335 |
| CLAS | 77 | 5 | 1 | 83 |
| CLAS playable | 21 | 0 | 0 | 21 |
| DIAL | 2358 | 893 | 860 | 4111 |
| DIAL greeting | 10 | 5 | 5 | 20 |
| DIAL journal | 632 | 620 | 629 | 1881 |
| DIAL persuasion | 10 | 0 | 1 | 11 |
| DIAL topic | 1698 | 264 | 220 | 2182 |
| DIAL voice | 8 | 4 | 5 | 17 |
| FACT | 22 | 3 | 2 | 27 |
| GLOB | 73 | 34 | 38 | 145 |
| LAND | 1390 | 0 | 150 | 1540 |
| LTEX | 107 | 13 | 39 | 159 |
| RACE | 10 | 0 | 0 | 10 |
| RACE playable | 10 | 0 | 0 | 10 |
| REGN ambient sound entries | 126 | 5 | 41 | 172 |
| REGN regions | 9 | 1 | 6 | 16 |
| REGN with sleep creature list | 9 | 0 | 4 | 13 |
| SKIL | 27 | 0 | 0 | 27 |
| SOUN | 430 | 77 | 100 | 607 |

CELL flags: 0x1 interior; the other bits are not all established (0x2 has water, 0x4 no sleeping, 0x40/0x80 seen; I).

| CELL flag bit | Morrowind.esm | Tribunal.esm | Bloodmoon.esm |
|---|---|---|---|
| 0x1 | 1134 | 103 | 103 |
| 0x2 | 1597 | 50 | 185 |
| 0x4 | 717 | 45 | 52 |
| 0x40 | 108 | 4 | 2 |
| 0x80 | 0 | 5 | 0 |

| Weather (regions with chance > 0) | Morrowind.esm | Tribunal.esm | Bloodmoon.esm |
|---|---|---|---|
| ash | 2 | 0 | 0 |
| blight | 1 | 0 | 0 |
| blizzard | 0 | 0 | 3 |
| clear | 8 | 1 | 6 |
| cloudy | 8 | 1 | 6 |
| foggy | 7 | 1 | 3 |
| overcast | 6 | 1 | 6 |
| rain | 6 | 1 | 0 |
| snow | 0 | 0 | 3 |
| thunder | 6 | 1 | 0 |

| SNDG type | Morrowind.esm | Tribunal.esm | Bloodmoon.esm | Total |
|---|---|---|---|---|
| (generic, no creature) | 8 | 1 | 9 | 18 |
| land | 3 | 6 | 9 | 18 |
| left foot | 16 | 6 | 3 | 25 |
| moan | 44 | 16 | 16 | 76 |
| right foot | 15 | 6 | 3 | 24 |
| roar | 44 | 16 | 17 | 77 |
| scream | 44 | 15 | 16 | 75 |
| swim left | 1 | 0 | 0 | 1 |
| swim right | 1 | 0 | 0 | 1 |

Start scripts (SSCR):
- Tribunal.esm: TribunalMain
- Tribunal.esm: MarkTRStartScript
- Tribunal.esm: TribFabAttackCheck
- Bloodmoon.esm: BMStartUpScript

Our status: cells, terrain, references, doors, regions' weather and sounds, time of day and weather are in (docs/importer.md §7–§10). Missing: sleeping (region sleep creatures, `WakeUpPC`, the rest menu), `ChangeWeather` / `ModRegion` from scripts, moons (`TurnMoonRed`), interior "behave like exterior" cells (5 in Tribunal, Mournhold), music.

Character records: 10 races, 21 playable classes (83 CLAS in all), 13 birthsigns, 27 skills, 27 factions — character creation uses all of them; birthsign spells and racial abilities have no effect until magic exists.

## 12. Expansion-specific needs

Script functions used only by Tribunal (T) and/or Bloodmoon (B), never by Morrowind.esm (from `inv-scripts`):

| Function | Files | Uses | Our status |
|---|---|---|---|
| PlaceItem | T+B | 37 | missing |
| SetDelete | T+B | 10 | missing |
| PlaceAtMe | B | 6 | missing |
| PlaceItemCell | T | 1 | missing |
| HasItemEquipped | B | 2 | partial |
| GetLevel | T+B | 10 | missing |
| GetSneak | T | 2 | implemented |
| ModShortBlade | T | 2 | implemented |
| GetStat | T | 1 | missing |
| SetMercantile | T | 1 | implemented |
| GetWeaponDrawn | T+B | 5 | partial |
| GetWeaponType | B | 1 | missing |
| SetScale | B | 12 | missing |
| GetWaterLevel | T | 10 | missing |
| Face | T | 6 | missing |
| HurtCollidingActor | T | 3 | missing |
| SetWaterLevel | T | 3 | missing |
| ForceRun | B | 2 | missing |
| GetCollidingPC | T | 2 | missing |
| GetInterior | T+B | 2 | missing |
| GetPCTraveling | B | 2 | missing |
| GetCollidingActor | T | 1 | missing |
| GetStandingActor | T | 1 | missing |
| ModWaterLevel | T | 1 | missing |
| ModResistParalysis | B | 12 | missing |
| ModResistPoison | B | 12 | missing |
| ModResistFire | B | 6 | missing |
| ModResistFrost | B | 6 | missing |
| ModResistMagicka | B | 6 | missing |
| ExplodeSpell | T+B | 5 | missing |
| DisableLevitation | T+B | 3 | missing |
| EnableLevitation | T+B | 2 | missing |
| GetChameleon | T | 1 | missing |
| GetParalysis | T | 1 | missing |
| GetPCInJail | B | 2 | missing |
| GetPCSneaking | T | 2 | missing |
| TurnMoonRed | B | 2 | missing |
| TurnMoonWhite | B | 1 | missing |
| GetSquareRoot | T | 1 | implemented |
| IsWerewolf | B | 23 | missing |
| BecomeWerewolf | B | 22 | missing |
| UndoWerewolf | B | 7 | missing |
| GetWerewolfKills | B | 3 | missing |
| SetWerewolfAcrobatics | B | 3 | missing |

Bloodmoon also leans on functions Morrowind.esm barely uses: PlayBink (50 of 53 calls), GetPos (96 of 127), PlaceItem (34 of 37), GetDisabled (274 of 441).

Other expansion-only features:
- **Condition codes:** 57 PC Luck (TR only), 37 PC Hand To Hand and 72 Werewolf (BM only).
- **Journal quest flags:** QSTN / QSTF / QSTR appear only in Tribunal and Bloodmoon. They also re-store Morrowind.esm journal entries, so quest names for the original quests come from the expansions.
- **Start scripts (SSCR):** TribunalMain, MarkTRStartScript, TribFabAttackCheck (TR), BMStartUpScript (BM). Not started by our runtime.
- **Magic:** effects 137 Summon Fabricant (TR), 138–140 Call Wolf, Call Bear, Summon Bonewolf (BM); MGEF 64 is changed by BM.
- **Weather:** snow and blizzard (3 BM regions each).
- **World:** Tribunal adds no LAND (Mournhold is interiors, 5 of them flagged to behave like exteriors); Bloodmoon adds 150 LAND (Solstheim) and 173 exterior cells.
- **Items:** 74 silver weapons, all in Bloodmoon (werewolves).
- **AI:** the only AI_E package (one BM creature); NPC_ flag 0x400 on one BM NPC.
- **GMSTs:** 45 werewolf settings in each expansion file.
- **Text:** `%PCClass` is mostly a Bloodmoon token (36 of 43).
