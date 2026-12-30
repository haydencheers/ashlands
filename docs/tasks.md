# Task cards

**What is left, all in one list: [remaining.md](remaining.md)** (30 December 2026).

Written 29 December 2026. [plan-to-finish.md](plan-to-finish.md) says what is left and in which order; this file cuts it into pieces that one
session or sub agent can take whole. B-numbers are in [audit-2026-12-29.md](audit-2026-12-29.md), which says for each what the original does and
where our code falls short: **read the B-entries of a card first**. D-numbers: [defects.md](defects.md).

## How to take a card
1. A git worktree and branch of its own, from the newest main. Rules for everyone: PLAN.md §1.1 (clean room: no source of other engines, no decompiling),
   no original data in the repository, nothing pushed, `docs/work-log.md` kept, `Ashlands/Config/DefaultEngine.ini` never committed.
2. Two cards of the **same lane** touch the same files: one after the other. Cards of different lanes can run side by side.
3. Every card ends with cases in `tests/cases`, the full suite (`tools/regress.ps1`) passing, and one branch to be merged by the engine session.
   "Done when" is what those cases must show.
4. What a card needs from the owner is asked before it starts, not at the end.

Size: S an hour or two, M half a day, L a day or more, as rough guesses. `R/` is `Ashlands/Plugins/AshImport/Source/AshRuntime/Private/`, `F/` is `Source/AshFormats/src/`.

| Lane | Files it owns |
|---|---|
| A Saves and scripts | `R/AshSave.cpp`, `AshScripts.cpp`, `AshWorldFunctions.cpp`, `AshMoreFunctions.cpp` |
| B Fights and people | `R/AshCombat*.cpp`, `AshWanderComponent.cpp`, `AshActors.cpp`, `AshCompanions.cpp` |
| C Magic | `R/AshMagic*.cpp`, `AshConjure.cpp`, `F/magic` |
| D Things and trade | `R/AshInventory*.cpp`, `AshWear.cpp`, `AshMaking.cpp`, `AshLocks.cpp`, `AshServices.cpp`, `AshBag.cpp`, `F/items` |
| E World and sky | `R/AshCells.cpp`, `AshWorld.cpp`, `AshSky.cpp`, `AshExterior.cpp`, `AshTerrain.cpp`, `AshAssets.cpp`, `AshSound.cpp`, `AshAmbience.cpp`, `AshMusic.cpp` |
| F Screens | `R/Ash*Window.cpp`, `Ash*Menu.cpp`, `AshOptions.cpp`, `AshGamepad.cpp`, `AshCharacter.cpp`, `AshMap*.cpp` |
| G Talk and journal | `R/AshDialogue*.cpp`, `AshChatter.cpp`, `AshJournalWindow.cpp`, `F/dialogue` |
| Q Quest tests | `tests/sources`, `tests/cases/quest-*.txt`, `guild-*.txt` and the like |
| R Release | `README.md`, `LICENSE.md`, `Ashlands/Config`, `*.Build.cs`, `tools`, `R/AshData.cpp` |
| P Plugins | new files under `Ashlands/Plugins`, `F/lively`, `F/scatter` |

---

## Release week: public by Sunday 3 January 2027

Decided by the owner on 29 December. The new art may be left out: it is a project of its own.

**What must be there:** R-1 to R-3, R-5 to R-8, A-1 to A-4, P-1. **Wanted, dropped if late:** P-2, P-3, Q-1 to Q-3. **Not part of it:** the new art; the films (E-1, decided 29 December).
R-4 was the largest unknown; its first version works since the 29th.

| Day | Main work | Beside it |
|---|---|---|
| Tue 29 | Faces and pack heads (in work); this plan; P-1 | Q-1 (sub agent) |
| Wed 30 | R-5 choosing the install, the message at the first start; A-1 | P-2 scattering; Q |
| Thu 31 | A-2; R-7 built as a stranger would | Q |
| Fri 1 | A-3, A-4 | R-3 checks of terms |
| Sat 2 | What all that turns up | P-3 clutter by region |
| Sun 3 | R-8: last checks; the owner plays, decides and publishes | |

### R-1 What becomes public. **Decided 29 December**
Source code only, no programs to download. The work plans may be published too. The name is Ashlands; the owner publishes it. No session does.

### R-2 What the repository holds. Lane R, M. **Done 29 December** (`tools/public-copy.ps1`)
- Run the leak gate over every tracked file (`leakgate <Data Files> <index> <folder> --release`), and look by hand at what it cannot see: `Content/Ashlands/Data/quest-targets.json`,
  `tests/cases`, `tests/sources`, `spec/`, `docs/`. Look for sentences of the original (dialogue, journal, books); ids and names of things are facts and may stay.
- `Ashlands/Config/DefaultEngine.ini` holds a security token that Unreal wrote for Android file transfer: take it out, and out of what is published.
- Private things: the owner's e-mail address stands in the author line of **every commit** (306); the user name and disk paths stand in scripts and documents. Paths become
  settings or examples.
- Propose: a public repository that begins with one fresh commit under a no-reply address, the full history staying private. This also leaves behind whatever old commits hold. The other
  way is to rewrite the history; riskier, and gains only the log.
- Read once as a stranger would: the work log and audits quote the owner and name other people's projects. List what to leave out; the owner decides.

Done when: a list of every finding with what was done, a script `tools/public-copy.ps1` that makes the folder to publish from a commit, and the leak gate passing on that folder.

### R-3 Licence and names. Lane R, S. **Checked 29 December** ([terms-check.md](terms-check.md)); one line of code and the owner's decisions open
- Licence: PolyForm Noncommercial 1.0.0, decided 29 December; our copy is the official text. README and `LICENSE.md` carry the notices and say what the licence does not cover.
- Read from the official texts: Unreal (new terms of 10 December 2026), Bethesda and ZeniMax, Steam, Microsoft, GitHub, PolyForm, dr_libs. Nothing found forbids publishing our source; nothing found of Bethesda's permits it by name.
- The title screen says that this is an unofficial engine (29 December).
- **Decided 29 December:** the owner knows the open risk with the original's licence and goes on; other engines for this game have been public for many years. That is tolerance, not permission.
- **Left, owner:** a name or address in the `Required Notice`; a repository name without the original's; contributions; no pictures, or knowingly.
- **Later:** Unreal's two sentences in the credits (F-f). Third-party notices only if a built game is ever given out.

### R-4 A game that runs without the editor. **Not part of the release** (R-1). First version works, 29 December
Kept for one's own use, and because it finds faults the editor hides. What is left here waits, but for the message at the first start, which concerns everyone who builds it.

`tools/package.sh [Development|Shipping]` makes `build/package/Windows` in some 8 minutes, 1.2 GB (0.8 of it the program and its debug files). It started, built Seyda Neen with the unreal light,
walked, saved and talked, driven over the live link. Three things only the editor had allowed were mended (shared solid shapes, reading them back, slot names). **Left:**
- **The first start stands still for about 90 seconds** while the graphics driver prepares the ray-traced light for the card; once only. It needs a message and a moving sign before it, or it looks broken. S
- A Shipping build: no console, no live link. Try it; look for anything that needs them. S
- Doors, fights, loading a save, an art pack, films, closing: not tried in the package yet. The tests without a picture cannot run in it (the engine forbids it), so use the live link in a Development package. S
- Two windows complain that they cannot take the focus (message box, conversation): see whether keys and pad reach them. S
- Leave out debug files; look at what of the engine's own content is needed. S

The first list of what to expect, for the record:
- Today it runs as `UnrealEditor.exe -game`. Package `Ashlands` for Windows (Development first, then Shipping).
- Expect: materials and their versions for people, instances and faces must be cooked in; the seven kinds of `Ash.*` commands the menus themselves use must not depend on the console, which Shipping
  leaves out (B-059); code under `WITH_EDITOR`; compressed face shapes (`UMorphTarget`) and meshes made at run time, which editor builds allow more freely; folders for saves and caches; the MP3 reader.
- `Content/Ashlands/Data` must be packed; `Content/Morrowind` and caches must not (docs/architecture.md §4).
- A smoke run of the packaged game: `tools/regress.ps1 -Quick` against it, or the live link in a Development package.

Done when: the packaged game starts, begins a new game, saves, loads, goes through a door, fights and speaks, on this machine; its size and the steps are written down; `tools/package.ps1` makes it again.

### R-5 Finding and checking the player's own game. Lane R, S (B-019) **Done 29 December**
At first start look in the Steam and GOG places; else ask for the folder in a window that works with a pad; remember it; check with the hashes that exist (`R/AshData.cpp`). Say plainly what is
missing or differs. A game without Tribunal or Bloodmoon: say that all three are needed for now.
Done when: cases for found, chosen, wrong folder, one file changed.

### R-6 Words for strangers. Lane R, S. **First version done 29 December**; pictures open
It says plainly that AI wrote it, driven and reviewed by a person, as the owner asked. README: what it is, what works and what does not (from plan-to-finish.md, honestly), how to play, how to build, controls, how to report a fault, that it was written with Claude. Pictures only as the owner approves.

### R-7 A clean machine. Lane R, M. Needs R-5, R-6; the owner or a second computer **This computer done 29 December; another one open**
**After the push:** the owner has a Mac and a computer with Ubuntu. On each: clone, build by the README alone, tests, then play. The second has no ray tracing, so it also tries the fallback to the classic light on a real card.
As a stranger would: a fresh copy from `tools/public-copy.ps1` in another folder, best under another user name, built by following the README and nothing else; a card by NVIDIA
and one by AMD if possible. The first ten minutes of play, by hand. The other half of it, on this computer, can be done by a session.

### R-8 The last check. Needs all above
Full suite; `tools/public-copy.ps1` ending with READY; an hour of play by the owner; version number; then **the owner publishes**. No session pushes anything without the owner's word.

---

## P. Plugins inside the engine project

The owner, 29 December: the livelier world and the clutter are merged into the engine project, as plugins inside it if that is easier; livelier world **off** by default, clutter **on**.

### P-1 Merge the livelier world. Lane P, S. **Done 29 December**
Branch `claude/lively-world-2aa8f8` (four commits; stages 1 and 2: more enemies around Seyda Neen). Touches combat, saves, scripts and options in a few lines each: merge by hand where both sides changed
`AshSave.cpp`. Its save fields need a version number of their own after 22. Default off in `AshOptions.cpp`.
Done when: its cases (`tests/cases/lively.txt`) and the full suite pass; switched off, not one added creature; an older save loads.

### P-2 Scattering: what makes grass and clutter possible. Lane P, L. **Built 29 December; the owner has yet to see it** **Done 29 December**
The format is agreed: `docs/scatter-proposal.md` in the art repository, taken over into [packs-and-mods.md](packs-and-mods.md) by this card.
1. **Rules without the game** (`F/scatter`, tested): read `scatter` lists; for a cell give the places, from ground pictures and their blend, slope, height over water, patches, distances kept from doors, path lines,
   objects and plants one can harvest. The same place always gives the same result.
2. **In the game**: instanced meshes for each cell round the player, made in the background, dropped with the cell; two levels, thinning out by distance; no shadow, no collision, not saved, cannot be aimed at.
3. **Look**: foot tinted by the ground, tip moved by the wind (vertex colour 0 to 1).
4. **Option** "Grass and clutter": off, low, medium, high; **medium at first start**.

Trial with `trials/swamp-tuft` of the art repository. Done when: nothing grows on roads, in doorways, in water or indoors; `Ash.Speed` with and without it is written down (goal: under 2 ms at medium); the owner has seen it.

### P-3 Clutter by region. Lane P with the art project, M. Needs P-2. **Grass for eight regions is in; left: litter (stones, leaves, twigs), water's edge, the owner's eye on each region**
Bring in the models of `trials/biomes` as our own plugin content (under the licence of the code, decided by the owner on 29 December), one list for each region from `clutter-plan.md`. Bitter Coast first, then Ascadian Isles, West Gash, Grazelands.
Goes public only if its models and pictures are wholly ours: the leak gate and their provenance notes say so.

### P-4 Rock faces on steep ground. Lane P, M. After release
Second part of the scatter proposal: rock pictures laid on from the side where the ground is steep, then outcrops. Needs the answer which slopes cannot be walked.

### P-5 More townspeople; more of the wilds. Lane P, L. After release
[plugin-lively-world.md](plugin-lively-world.md), stage 3. Quest places left alone.

### P-6 Heads, bodies and clothes from packs. Lanes E and P
Heads and hair (rigid parts), with "talk" and "blink": done with the faces, 29 December. Parts that bend: done the same day (loading, `refexport`, `packcheck`; tried with a box for a hand). Next: measure thirty people dressed so, then fix the budget; surfaces for skin (light softly through it) and
hair, asked for by the art project, M. Measured on the 29th: thirty people near by, all with a head of 12,000 and hair of 23,000 triangles, cost the graphics card 0.6 ms more than the originals (13.9 to 14.5). Not
measured: many different textures.

---

## A. Nothing is lost (stage 1)

### A-1 Hours that pass run magic. Lanes C then A, S (B-003) **Done 29 December**
One function "so many hours pass" that every way of passing time calls (`AshSky::Advance`): spells, potions, diseases and summons run down; what harms harms, but waiting never kills outright without a word; pools fill as in rest or waiting.
Done when: a one-minute curse is gone after an hour's wait; a long one has the right time left; poison takes its toll; a summoned creature is gone; a constant effect stays; training, travel and jail do the same.

### A-2 A save keeps what it should. Lane A, M (B-004, B-005, B-006, B-009, B-014) **Done 29 December**
Magic on others with its time left; `SetPos` kept; a death a script waits for is kept; weather set for a region from afar; orders, `StopCombat` and `Resurrect` for people whose place is not loaded, kept until it is.
Done when: a save in the middle of a fight, a spell and a quest gives back the same, one case for each item.

### A-3 People stay where they went; orders in turn. Lane B then A, M (B-012, B-013) **Done 29 December**, ; orders in turn followed on 30 December (`they-walk-their-rounds`; 81 people and creatures of the masters have several)
Where a living person is goes into the save and survives an unload, except for those whose record sends them home. A list of orders instead of one; "use" orders do use the thing.

### A-4 Goods as evidence; a brawl warns. Lane B, S (B-016, B-015) **Done 29 December**
Goods taken go into the evidence chest of the nearest prison where the data names one. Fellow members: warnings first, then expelled.

### A-5 Smaller. Lane A, S (B-008, B-093, B-094) **Done 29 December**, but for how bodies lie after a load
Compare B-008 with the original first (the owner has it). Health kept as gained at each level; bodies lie as they fell.

---

## Q. Every quest line to its end (stage 2). Lane Q

Each card: read the line with `questcheck`, write `tests/sources/<line>.src`, run, mend what stops it. Pure tests need no other lane; a fault found goes to that lane's card or is mended if small.

| Card | Lines | Size | State |
|---|---|---|---|
| Q-1 | House Hlaalu, Redoran, Telvanni, strongholds | L | done 29 Dec: `house-*.txt` |
| Q-2 | Temple, Imperial Cult, Imperial Legion | L | done 29 Dec: `guild-temple`, `guild-imperial-cult`, `guild-legion` |
| Q-3 | What the four guilds lack: Alleius' Bounty; the Dwarves, the bowl, Trebonius' Telvanni; ring, books, goblet, Enamor; most of the 27 Threads | M | done 29 Dec: `guild-*.txt`, with 26 of the 27 Threads (`guild-morag-tong`); for the last the data has no entry |
| Q-4 | Vampires: catching it, three clans, the cure | M | done 29 Dec: `vampires.txt`; the bite itself is given by command |
| Q-5 | Daedric quests (done, `daedric.txt`); people of the road (done, `roadside.txt`); small quests: `towns.txt`, `vivec.txt`, `mournhold.txt`, `solstheim.txt` | L | done 29 Dec; then also armour made to order (`smiths`), those for hire (`hirelings`), the propylons (`propylons`) and most second endings (`other-ends-*`); the work log lists the few left |
| Q-6 | Werewolf side of Bloodmoon, with B-010, B-056 (lane G, B); Raven Rock on Carnius' side | L | done 29 Dec: `werewolf.txt`, `raven-rock-carnius.txt`; of B-056 the looks and sounds are left |
| Q-7 | Does waiting, not only sleeping, count as sleep to scripts? It turns a player into a vampire today. To be tried in the original by the owner | S | done 29 Dec: only sleeping counts |

---

## B. Fights and people (stages 3 and 4)
| Card | Do | Items | Size | Done when |
|---|---|---|---|---|
| B-a | The player can be staggered and knocked out; hand-to-hand takes fatigue; blocks wear shields; blood and hit sounds | B-040, B-064 to B-067 | M | At zero fatigue the player falls and gets up; fists take fatigue until it is gone | **done 29 Dec** (`fights.txt`)
| B-b | Fighters keep distance, circle, search and give up; notice needs a sight line | B-042, B-047 | L | Nobody runs on the spot; an archer steps back; one who lost sight searches, then goes home | **done 29 Dec** (`fights.txt`)
| B-c | Creatures use weapons and block; others' gear wears | B-041, B-028 | S | | creatures done 29 Dec; wear of others' gear goes with D-a
| B-d | Friends and guards help; people react to crime and to a friend's blow | B-043, B-044, B-074 | M | | done 29 Dec (`fights.txt`) |
| B-e | People make way, walk by path points, keep hours, wear their best, carry torches | B-045, B-031 | M | Nobody walks through anybody; at night torches | making way, paths and torches done 29 Dec; best clothes open; daily hours struck off: of 3,310 orders to wander in the data only five name an hour |
| B-f | Swimming, drowning, flying at peace | B-046 | M | **Done 29 December** (`water.txt`); left: others jump |
| B-g | Mercenaries' terms | B-085 | S | | done 30 Dec (`nights.txt`) |
| B-h | Arrows stay where they hit, soul gems show their soul (lane D) | B-068, B-069 | S | | done 29 Dec (`a-missed-arrow-stays`) |
| B-i | Movement: strafing, jumping, swimming clips | B-100 | M | |

## C. Magic (stage 3)
| Card | Do | Items | Size |
|---|---|---|---|
| C-a | Spells hold and end: calm, frenzy, invisibility, chameleon | B-034, B-035 | S | done 29 Dec (`magic.txt`); how the hidden look goes with C-f |
| C-b | Casters use all they have; summons right | B-036, B-037 | M | done 29 Dec |
| C-c | Pools follow magic; absorb, reflect and dispel both ways; potions | B-039, B-081, B-082, B-086 | M | done 29 and 30 Dec |
| C-d | Corprus worsens; intervention from anywhere | B-079, B-075 | S | done 29 and 30 Dec |
| C-e | Spells and enchantments with free numbers (with lane D) | B-032 | M | done 29 Dec; enchanting never fails (ours) |
| C-f | How spells look; glow on enchanted things | B-033 | L | built 30 Dec (`AshSpellShow`), to be looked at |

## D. Things and trade (stage 3)
| Card | Do | Items | Size |
|---|---|---|---|
| D-a | **Each item its own condition, charge, soul and variables**; broken means broken. Changes the save, so before other D cards | B-027, B-028, B-007 | L | done 29 Dec (`each-sword-wears-for-itself`, `broken-is-broken`); tools still by kind; the scripts of things run only in the player's pack (C-005) |
| D-b | What excludes what: two hands, shields, torches, beast feet; enchanted arrows | B-029, B-030 | S | done 29 Dec (`two-hands-leave-no-shield`) |
| D-c | Crafts, one offer for a mixed deal, probes and traps, evidence | B-070 to B-072, B-073 | M: done 30 Dec (`crafts.txt`, `dealings.txt`, `nights.txt`) |

## E. World and sky (stage 4)
| Card | Do | Items | Size |
|---|---|---|---|
| E-1 | **Films from the install** (decided: play). First find out what can read these old `.bik` files lawfully: the engine's own Bink reads newer ones, so test it; else a library under a licence that suits ours, or Windows' own. Then: full screen, sound, skipping with any button, scripts wait as in the original, a missing film is skipped. Never convert or ship one. **Done 30 December with FFmpeg, installed by the player (D-21).** What was found on 29 December: Neither Unreal's Bink nor Windows opens them, and the public descriptions lack four sets of constants ([spec/bink.md](../spec/bink.md)). Choices: (a) a separate agent takes only those constants from a decoder under the MIT licence into the spec, and we write our own; (b) a separately installed library under the LGPL; (c) no films in the first release | B-021 | L with (a), M with (b) |
| E-2 | The wilds refill, bodies go. **Done 29 December** ([spec/world.md](../spec/world.md) §1) | B-024 | M |
| E-3 | Moons, stars, drifting clouds, the red moon. **Done 29 December**; the owner has yet to see it ([spec/world.md](../spec/world.md) §4) | B-026 | M |
| E-4 | Mournhold under the sky (**done 30 December**, not yet looked at; spec/world.md §5) | B-020 | M |
| E-5 | Things that move: levers, machines (**done 29 December**), banners, striders, lava, waterfalls (**done 30 December**, not yet looked at; spec/nif.md §14); left: what fades or appears by a clip, clips in a file of their own | B-022, B-023, B-058 | L |
| E-6 | Water moves (**done 29 December**); splashes in the air, sea floor beyond the edge (**done 30 December**, not yet looked at) | B-090, B-091, B-080 | M |
| E-7 | Sounds: distances, wind, under water, music for title, level and death; light from the flame. **Done 29 December**; nobody has listened yet ([spec/world.md](../spec/world.md) §2, §3) | B-088, B-089, B-077 | S |
| E-8 | Slow stretches, memory over hours, a sign while land loads (**done 30 December** for the processor; the graphics card and an hour with an art pack are unmeasured) | D19, B-105, B-106 | M |
| E-9 | **Done 29 December.** Quest buildings right from afar; doors stop at people; place names | B-092, B-076, B-078 | S |
| E-10 | **Done 30 December** (`storms.txt`; spec/world.md §6), but for puddles, which are built and switched off (`Pools` in M_AshGround): the old land is too coarse for them, and smoothing it would mean moving much that stands on it. **Weather one can feel**: rain that splashes on ground and roofs, runs down and wets what it falls on; ash and blight storms as moving clouds of dust that thicken, dim the light and drive past; snow that drifts and settles on Solstheim; mist over swamps; lightning that lights the land. With the engine's own particle system (Niagara) and volumetric fog. The kinds and times of weather stay the data's. With E-6: storms push | asked for by the owner, 29 Dec; B-080 | L |

## F. Screens (stage 5)
| Card | Do | Items | Size |
|---|---|---|---|
| F-a | Face, hair, the ten questions, own class name, starting spells; names typed with a pad. **Done 30 December** (`chargen.txt`), not yet seen by a person. Left of B-038: spells worked out for people whose numbers are | B-048, B-038, B-054 | L |
| F-b | Books with pictures and Daedric letters. **Done 29 December** (`books.txt`; the letters are the original's own, from the player's files) | B-050 | M |
| F-c | Local map: explored rooms, doors, own notes. **Done 29 December** (`map.txt`) | B-052 | M |
| F-d | Sounds of menus and items. **Done 29 December** (`sounds.txt`), but for a level gained (music, with E-7); not yet heard by a person | B-051 | S |
| F-e | Options for picture, sound, keys, pad, colours, text size. **Done 29 and 30 December** (`options.txt`, `handy.txt`): volumes by kind, window size and resolution, size of text and menus, keys with a warning; every key, those inside windows too; windows by keyboard alone; vertical sync, frame limit, view distance, shadows; stick speed, dead zone, vibration, names of the buttons; colours; B-097. Left: the controller's buttons cannot be changed | B-096, B-097, B-102 to B-104 | M |
| F-f | Loading pictures, credits. **Done 29 December** (`options.txt`), the bar 30 December; not yet seen by a person | B-098 | S |
| F-g | **Done 30 December** (`behind.txt`). Third person (with lane B) | B-025, B-101 | L |

## G. Talk and journal (stages 4 and 5)
| Card | Do | Items | Size |
|---|---|---|---|
| G-a | Opinion shown and changing; remarks on dress; fleeing and following lines; subtitles; link marks | B-060 to B-063 | M: opinion, subtitles, fleeing lines, link marks done 29 Dec, the rest 30 Dec (`dealings.txt`, `nights.txt`) |
| G-b | Every topic heard is kept, with links | B-049 | M: done 29 Dec (`talk.txt`) |
| G-c | Script orders reach whom they are meant for; resting where it is dangerous (with A) | B-083, B-055 | S: done 30 Dec |

## M. Mods (stage 6; lanes A and R): **only if somebody asks**

Decided by the owner on 29 December: loading other people's plugins (ESP), the Script Extender's functions and a Lua layer are out of scope for now. The game keeps to its own packs and plugins, which grow by what the project itself
needs; replaced files in `Data Files` still work. The cards stay as a record, for a later rework.

| Card | Do | Items | Size |
|---|---|---|---|
| M-a | Plugins in a chosen order; moved and deleted things; saves that survive a changed plugin | B-018, B-017 | L |
| M-b | Functions mods use, the game's own words, a console | B-084, B-057, B-059 | M |
| M-c | Other language versions; original saved games | B-095, B-107 | L |
| M-d | Our own small Lua layer for mods: events, rules, menus; no files, no network, its data in the save. After M-a, M-b and a trial of popular mods. Neither the Script Extender nor OpenMW's interface is copied (looking at the public documentation of the latter for a common part may come later) | - | L |

## N. New in the remaster (stage 7)
Perks; a wheel of quick things; lock-on; stealth by light and noise; free placing; balance. Each needs a page of design and the owner's yes before it becomes cards.

## Good sets to run side by side
- **This week:** R-4 with Q-1 and P-2 (no shared files); then A-1/A-2 with R-2 and E-1.
- **After release:** B-a, C-a, D-a, E-2, F-c and G-a at once is the most that keeps to its lanes; three or four are more sensible on one computer, since each builds and tests.
