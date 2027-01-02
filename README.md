# Project Ashlands

A clean-room engine written by AI, in Unreal Engine 5.9, that plays **your own copy** of The Elder Scrolls III: Morrowind with its two expansions. It reads the game's files as they are,
at run time, and adds modern light, controls and comforts. It holds no models, pictures, sounds, books, dialogue or scripts of the original, only the names and ids it needs to find them.

**Source code only.** There is no game to download here. You build it yourself, and you need the original game.

> **Not official.** This project is not made, approved or supported by Bethesda Softworks, ZeniMax Media or Microsoft. Bethesda Softworks, Bloodmoon, Morrowind, The Elder Scrolls, Tribunal and
> ZeniMax are trademarks of the ZeniMax group of companies, named here only to say what this works with. Unreal Engine belongs to Epic Games and has a licence of its own.

## Written by AI, directed and reviewed by a person
The code, the tests and nearly all the documents here were **written by AI** (Anthropic's Claude), driven by one person who sets the goals, makes the decisions, plays the result and
reviews the work. Please do not take that to mean that a person has read every line.

How it was made is part of the project: [docs/how-it-was-built.md](docs/how-it-was-built.md) and the [work log](docs/work-log.md) say what was done, why, who decided, and what was not checked.

## A clean-room reimplementation
**In short:** AI wrote this engine from publicly available information about the game and from the game's own data files, without the source of any other engine for it. High-end AI models, in sessions of their own, then checked
the result for plagiarism and for licence problems. Those were engineering checks by machines, of the code as it was on the days given below: neither a promise nor legal advice.

Ashlands is a clean-room reimplementation of the Morrowind engine, with [OpenMW](https://openmw.org), the free engine for the same game, as the reference it was **audited against**. We took no code from
OpenMW, from any other engine for this game, or from the original's programs, and that was tested twice: on 28 December 2026 the code of that day was compared with OpenMW and over thirty other public projects ([the report](docs/audit-originality-2026-12-28.md)), and on
30 December the code of that day with six. The second found a few lines in a row that are the game's own names, and one short routine of a shader that is common among shader authors; it has been replaced. That second
check also went through the licences of everything in the repository. What was written after 30 December has had only the last of our checks: a program that compares every file with the original game's before
anything is published ([docs/leak-gate.md](docs/leak-gate.md)).

| | May look at OpenMW | Writes our code |
|---|---|---|
| **Auditing agents** | Yes: its source, and in one audit a running copy | No |
| **Implementing agents** | No | Yes |

- **They share no context.** Each audit was a new AI agent, started for that one task. Its conversation, its notes and the files it opened were never given to the agents that write the engine. The source
  was downloaded to a folder of its own and deleted afterwards (for one of them the record does not say so).
- **Only a written report comes across:** what an engine for this game must do, or where ours behaves differently, in plain language. Code, formulas, constants and structure were forbidden in the reports,
  which were checked for them before use. Each audit is listed in [provenance](docs/provenance.md), section 4; four of the reports are here: [gaps](docs/audit-2026-12.md), [originality](docs/audit-originality-2026-12-28.md),
  [completeness](docs/audit-2026-12-29.md), and [again](docs/audit-2026-12-30.md).
- **What the engine is written from:** the game's own data files, measured and tested ([spec/](spec/README.md)); public knowledge of the game; design of our own; and the original game seen in play.
- **The original's programs were never opened.** No `.exe` or `.dll` of Morrowind was read, decompiled or disassembled, and none is needed to build or run this. Only the game's data is: its records, models,
  pictures, sounds and texts, from your own copy, at run time.

**Where it fell short,** as a claim like this is only worth something with its exceptions:
- In the first of the audits, nine of 832 lines told *how* something is worked out. The implementing agent, who checked the report, saw them before it cut them.
- The third audit left a list of names of script functions, which was compared with ours. The names belong to the game's own script language, but for seldom used ones that was our way to them. The audit of 30 December read such a list once more, to confirm that none is missing.
- The comparison found one piece of ours, the rules for prices and for how much people like you, too much like another project's, without a source we could name. Both were designed anew.
- The same agents often wrote both the specifications and the code. The wall stands between us and OpenMW, not between those two.
- What the AI models had seen in their training, nobody can list.

The whole account, with dates and what the record cannot prove, is in [docs/provenance.md](docs/provenance.md).

## How far along it is
**It is playable, and early.** Machine tests, over 1,300 of them, play the main quest, the main quests of both expansions, the three Great Houses and most guilds to their ends. They jump from place to
place to do it. **A person has played it only a little.** Expect plenty of small defects: something in the wrong place, an odd movement, a line that does not fit. We know of nothing that
stops a game from being finished, but nobody has yet played one from beginning to end by hand. Save often, and see [known gaps](#known-gaps).

## What is new
- **Controller first.** Everything can be done with a controller: walking, fighting, every menu, trading, typing a name. The buttons can be changed, sticks and vibration tuned, and the names on
  the screen fit Xbox, PlayStation or Nintendo pads. Keyboard and mouse work throughout, and every key can be changed.
- **A journal, a compass and targets for quests.** The journal is kept quest by quest, and you choose the one to follow. A compass at the top of the screen, the map and the world itself then show where its next step leads, with a short line
  that says what to do. The steps of the quests of the main game and both expansions were gone through for this, some 2,300 entries. Where the original wants you to ask around, the target is an area to search, not the spot. The written
  directions are all still there, and the markers can be turned off.
- **A 3D map.** The whole island as a landscape to turn, tilt and zoom, with its buildings, rocks and trees standing up from close by. It shows only what you have explored, with your quests on it. The
  surroundings have a map of their own, storey by storey, with notes you can write on it.
- **Modern light and water.** Much of this comes with Unreal: light that bounces, real shadows, fog and reflections. The moving sky, the weather, ripples and puddles are ours. The original's blocky shapes are rounded as they are loaded.
  See [what it looks like](#what-it-looks-like).
- **One world without loading** outdoors, seen far into the distance.
- **Inventory and trade.** Pictures or lists, kinds, sorting, comparing with what you wear, and your own figure to turn. Trade is a list by name and kind; X goes straight to it from a talk. Favourites cannot be sold by mistake.
  What lies in a shop and is the trader's can be bought where it lies, by a tap; crouch, and the same tap steals it.
- **Travel on a map.** Whoever drives a silt strider, sails or guides you shows on a small map where the journey can go.
- **Bodies with weight.** The dead go limp, can be dragged, and float in water ([docs/bodies.md](docs/bodies.md)). Things can be lifted, thrown and put back where they stood.
- **Mounts.** Buy a guar from a herder, which carries for you, or catch an alit or a kagouti, which is twice as fast as you. They come when called ([how to get one](docs/mounts.md)).
- **Rounder people and beasts.** Limbs, clothes and armour have round outlines near by, and elbows and knees bend softly.
- **Finer pictures, made on your own computer.** An optional step in the main menu draws the original's pictures again, finer and with bumps, and raises the stones of walls ([enhancements](docs/enhancements.md)).
- **A quick wheel** for weapons, spells and potions, with favourites; the game stands still while it is open.
- **See yourself from behind,** or through your own eyes with your arms, shield and lantern in sight.
- **Comforts:** automatic saves in a folder for each character, subtitles, larger text, colours for the colour-blind, difficulty, upscaling for slower cards, what a lock or a trap is, how many arrows are left.
- **Livelier people,** who step aside, draw and put away their weapons, take cover, search for you, carry torches at night and look at who speaks to them.
- **Art packs:** a way to add new models and pictures beside the original's files, never in their place ([docs/packs-and-mods.md](docs/packs-and-mods.md)). None is included but a small one of grass.

## What it looks like
Like Morrowind in better light. Unreal brings good lighting and water almost for free, but it does not by magic make a game of 2002 look new: **the models and textures are still the original's**, read from your
own copy, and up close they look their age. Better graphics, meaning new models and textures in an art pack of their own, are a side project for some later time. This release does not promise them.

## What we changed on purpose
There is one set of rules, and no "classic" mode: who wants the original's rules has the original. Quests, scripts and dialogue are meant to work as they did. These do not:

| | In the original | Here |
|---|---|---|
| **Hitting** | A hidden roll of the dice: a blow may pass through its target | **Every blow that touches lands.** Skill, strength, fatigue and how far you wind up decide what it does |
| **Blocking** | By chance, with a shield | You do it, by holding a button. A weapon blocks too, less well |
| **Casting** | A chance to fail; the weapon is put away for it | A spell you can pay for always works, with the weapon still in the hand |
| **Locks and traps** | Dice for each try | No dice: your skill and your tool either suffice or do not |
| **Levels** | Only major and minor skills count | Every skill counts: major ones most, others a little less. You rest to rise a level, as before |
| **Prices and opinions** | The original's formulas | Our own design. What persuasion wins wears off again |
| **Bow without arrows equipped** | Will not shoot | Takes the strongest you carry |
| **Finding quests** | Directions in the journal | The same directions, and markers if you want them |
| **Sounds of places** | The creaks of ships and Dwemer halls and the whispers of tombs go round without a pause | They come and go, one at a time |
| **At the start** | The publisher's logo films | Not shown: this is not their game. The story's films are |

We left out fast travel on purpose: only the original's own ways of travel are there. The rules in full, with their numbers, are in [spec/rules.md](spec/rules.md); the reasons in [docs/decisions.md](docs/decisions.md).

## Known gaps
- **Balance.** Since every blow lands, more damage arrives than the original's numbers reckon with, on both sides. Early fights can be deadly, and strong enemies may kill a beginner with one blow. No numbers have been changed for it yet. The
  endless gains of alchemy and enchanting are still there too.
- **A rare crash of the graphics driver** at the start, about once in forty-five starts on the one computer it was counted on (a Radeon RX 7800 XT), rarely later. Start it again; no save is touched. The cause is not known. If it comes often, set "Light and air" to classic in the options: that light does without the step it happens in. [What is known](docs/gpu-hang.md).
- **Windows first.** On Linux it builds and runs since 1 January 2027, tried on one computer (Ubuntu 26.04, a Radeon RX 5700 XT, the classic light). macOS has not been tried.
- **English only.** Tested with the Steam edition. Copies from GOG or CD, and copies without the expansions, are taken since 31 December, but nobody has played one through. Quests of an expansion you do not have are not there.
- **It runs in Unreal's editor build.** There is no finished program to hand out, and the first start is slow.
- **Mods for the original, only in part:** plugins (`.esm`, `.esp`) load since 31 December, large lands among them, and mods that only bring models or pictures since 1 January, but no large one has been played through ([MODS.md](MODS.md)). What needs the script extender or OpenMW's Lua, and
  other language versions, do not work. Saves of the original cannot be loaded.
- **Not built:** locking on to an enemy, riding.
- **New ways to play** (dodging, stealth by light and noise, locks worked by hand, a talk instead of dice, things with weight, perks at 25, 50, 75 and 100 of every skill) are fresh and have been tested by machine more than by hand. Each can be put back to the original's way under *Rules* in the options.
- **Speed** at 4K depends much on the card; upscaling is in the options. It has been measured on one computer.
- **Seen by machine only:** a good part of the sounds, spells, faces and weather has never been judged by a person.

The whole lists: [what is left](docs/remaining.md) and [defects](docs/defects.md). Reports are welcome; say where you were, what you did and what you expected.

## Setting it up
**You need**
- Windows 10 or 11, and plenty of free disk space: Unreal alone takes tens of gigabytes. For the full light a graphics card that can trace rays; without one it falls back to simpler light.
- **Your own copy of Morrowind, in English,** installed, from Steam, GOG or CD. Tribunal and Bloodmoon are used if you have them. The game looks at every start whether the files are there and whole; without them it does not run.
- **Unreal Engine 5.9,** from the Epic Games Launcher.
- **Visual Studio 2026** with "Desktop development with C++". Unreal may ask for further parts when it first builds.
- **Git for Windows,** which brings the Git Bash that the build script runs in, and Git LFS, which fetches the materials. (Clone it; the ZIP from GitHub comes without them.)

**Steps**
1. Get the source:
   ```powershell
   git clone https://github.com/haydencheers/ashlands.git
   cd ashlands
   ```
2. If Unreal is not in `Epic Games\UE_5.9` in your user folder, say where it is:
   ```powershell
   setx UE_ROOT "D:\Epic Games\UE_5.9"
   ```
   Open a new window afterwards.
3. Build it, in **Git Bash**. The first time takes several minutes and ends with `Result: Succeeded`:
   ```bash
   bash tools/build.sh
   ```
4. For the films (the opening, the dreams, the endings), install FFmpeg, or put `ffmpeg.exe` into `Ashlands\FFmpeg`. Without it they are passed by, and nothing else changes.
   ```powershell
   winget install BtbN.FFmpeg.LGPL.9.0
   ```

Morrowind is found through Steam by itself, and the game asks for the folder if it is not. `ASH_MW_DATA` can name the `Data Files` folder too. **Your original files are only read, never changed.**

### On Linux
1. Install the tools; on Ubuntu: `sudo apt install git-lfs cmake ninja-build ffmpeg zenity`.
2. Get Unreal Engine 5.9 for Linux from [Epic](https://www.unrealengine.com/linux) (sign-in needed; about 45 GB, 85 GB unpacked). Unpack it to `~/UE_5.9`, or set `UE_ROOT` to where it is. It brings its own compiler.
3. `bash tools/build.sh`, then `./launch-test.sh --fullscreen`. The script's first lines list its options.

Morrowind is found through Steam; otherwise the game asks for the folder, or `ASH_MW_DATA` names the `Data Files` folder.
The tests: `tools/regress.py --quick` ([docs/testing.md](docs/testing.md)).

## Running it
In PowerShell, in the folder of the project:

```powershell
powershell -ExecutionPolicy Bypass -File .\launch-test.ps1 -Fullscreen
```

`-ExecutionPolicy Bypass` lets this one script run, and changes nothing else on the computer. The first start stands still for a minute or two while the graphics driver prepares the light, and says so.

| Option | Does |
|---|---|
| `-Fullscreen` | Fills the screen. Left out, it runs in a window |
| `-Width 1920 -Height 1080` | That size. Left out, the one chosen in the options |
| `seyda_neen__census_and_excise_office` | Starts in a place, by its name in small letters, with `_` for all else |
| `-ExecCmds "Ash.Time 12 0, Ash.Weather clear"` | Runs [console commands](docs/console.md) at the start |

Saves are kept in `Ashlands\Saved\SaveGames`, in a folder for each character. To update: `git pull`, then build again.

### Controls
All of them can be changed in the options, which also show the full list.

| | Controller (Xbox names) | Keyboard and mouse |
|---|---|---|
| Move, look | Left stick, right stick | W A S D, mouse |
| Use, talk, take | A | E |
| Jump, sneak | Y, right stick click | Space, Ctrl |
| Attack, block | RT, LT | Left button, right button |
| Draw or put away the weapon | X | F |
| Cast | RB | Q |
| Quick wheel | LB, held | G, held |
| Call your mount | LT held and right stick click | B |
| Next weapon, next spell | D-pad left, right | ] and = |
| Character menu | B | I, C, M |
| Journal | D-pad up | J |
| Map | View | N |
| See yourself from behind | View, held | V |
| Rest or wait | D-pad down | T |
| Game menu | Menu | Esc |
| Quick save, quick load | LT held and LB, game menu | F5, F9 |

On the map the left stick moves, the right stick turns and tilts, the triggers zoom, and X changes between the world and the surroundings.

## Finding your way
- [PLAN.md](PLAN.md): goals, rules and design. [docs/architecture.md](docs/architecture.md): how it fits together.
- [spec/](spec/README.md): what we found out about the original's files.
- [docs/testing.md](docs/testing.md): the tests, most of which play the game. [docs/tasks.md](docs/tasks.md): work cut into pieces.
- [docs/console.md](docs/console.md): every console command, for playing and for testing.
- [MODS.md](MODS.md): mods made for the original, what works and how to put one in.
- [docs/packs-and-mods.md](docs/packs-and-mods.md): making new art for it.

The history is the real one, from the first day. Four documents of the author's own about terms and licences, and the script that names them, were taken out of it for this, which changed the numbers of the commits from 25 December on:
where a document names one and it leads nowhere, look for the day and the words instead.

## Licence
[PolyForm Noncommercial 1.0.0](LICENSE.md): use it, change it and share it, but not for money.

It covers our own work only:
- **The original game** stays under Bethesda's licence, which is between you and Bethesda. Do not pass its files on, with this or without.
- **The three models that draw finer pictures** (`Content/Ashlands/Enhance`) are PBRify by Kim2091, given to everybody (CC0).
- **Unreal Engine** is not in this repository. You get it from Epic Games and accept [Epic's agreement](https://www.unrealengine.com/eula/unreal) yourself.
- **A game you build from this** holds parts of Unreal, so Epic's agreement also says how you may pass it on. A built *editor* version needs a notice and a form sent to Epic first. We give out neither.

Project Ashlands uses Unreal® Engine. Unreal® is a trademark or registered trademark of Epic Games, Inc. in the United States of America and elsewhere.
Unreal® Engine, Copyright 1998 - 2026, Epic Games, Inc. All rights reserved.

## Building the format library

`AshFormats` is portable C++20 with no Unreal dependency.

```powershell
cmake -S Source/AshFormats -B build/AshFormats
cmake --build build/AshFormats --config Release
```

CMake picks the newest Visual Studio it finds; on macOS or Linux the same commands serve.

### Running the tests

Data-driven tests need the original `Data Files` folder. They look for it through Steam; `ASH_MW_DATA` names another place. Without game data, those tests are skipped.

```powershell
build/AshFormats/Release/ash_formats_tests.exe
```

### Inspecting data files

```powershell
build/AshFormats/Release/esmdump.exe world Morrowind.esm Tribunal.esm Bloodmoon.esm
```

Other `esmdump` commands:
- `stats`
- `cells`
- `cell <name|x,y>`
- `refnums <master> <plugin>`
- `framing`
- `heights <esm> <cellX> <cellY> <vx> <vy>` (terrain heights around a vertex)
- `records <esm> <TYPE> [id substring] [max]` (every subrecord of matching records, as text or hex)

`nifsurvey` commands (observation and diagnostics):
- whole archives: `headers`, `types`, `parse`, `dds` (DDS header survey)
- one file: `blocks`, `skin`, `nodes`, `bounds`, `parts` (mesh parts with flags and materials; `ASH_VC=1` for vertex-colour stats, `ASH_WIND=1` for winding vs normals), `extract <bsa> <path> <out>`
- actors: `attach`, `seam` and `bind` (the body part attachment, mirroring and bind-pose experiments behind spec/nif.md §11)
- animation: `kf <bsa> <path.kf> [textkeys]` (tracks and text keys), `kfstats <bsa>` (interpolation types in use), `clips <bsa> <path.kf> [filter]` (clip ranges and root motion)
- textures: `ls <bsa> <substring>`, `texsizes <Data Files> <names...>`, `texbmp <Data Files> <name> <out.bmp>`

## Unreal project

`Ashlands/` is the UE 5.9 project. The `AshImport` plugin compiles the same AshFormats sources, reads the player's Morrowind files and builds the game from them at run time. Nothing is converted ahead of time. See [docs/architecture.md](docs/architecture.md) for the rules and [docs/importer.md](docs/importer.md) for the decisions about the data.

```powershell
& "$env:USERPROFILE\Epic Games\UE_5.9\Engine\Build\BatchFiles\Build.bat" AshlandsEditor Win64 Development -Project="$PWD\Ashlands\Ashlands.uproject" -WaitMutex
```

Then run `.\launch-test.ps1`.
