# Project Ashlands

A new engine, in Unreal Engine 5.9, that plays **your own copy** of The Elder Scrolls III: Morrowind with its two expansions. It reads the game's files as they are,
at run time, and adds modern light, controls and comforts. It holds no models, pictures, sounds, books, dialogue or scripts of the original, only the names and ids it needs to find them.

**Source code only.** There is no game to download here. You build it yourself, and you need the original game.

> **Not official.** This project is not made, approved or supported by Bethesda Softworks, ZeniMax Media or Microsoft. Bethesda Softworks, Bloodmoon, Morrowind, The Elder Scrolls, Tribunal and
> ZeniMax are trademarks of the ZeniMax group of companies, named here only to say what this works with. Unreal Engine belongs to Epic Games and has a licence of its own.

## Written by AI, directed and reviewed by a person
The code, the tests and nearly all the documents here were **written by AI** (Anthropic's Claude), driven by one person who sets the goals, makes the decisions, plays the result and
reviews the work. Please do not take that to mean that a person has read every line.

How it was made is part of the project: [docs/how-it-was-built.md](docs/how-it-was-built.md) and the [work log](docs/work-log.md) say what was done, why, who decided, and what was not checked.

## A clean-room reimplementation
Ashlands is a clean-room reimplementation of the Morrowind engine, with [OpenMW](https://openmw.org), the free engine for the same game, as the reference it was **audited against**. We took no code from
OpenMW, from any other engine for this game, or from the original's programs, and that was tested twice: on 28 December 2026 the code of that day was compared with OpenMW and over thirty other public projects ([the report](docs/audit-originality-2026-12-28.md)), and on
30 December the code of that day with six. The second found a few lines in a row that are the game's own names, and one short routine of a shader that is common among shader authors; it has been replaced.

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

## What works
Walking the whole world and its interiors, talking, trading, fighting, magic, crafting, crime, levelling, quests with a journal and markers, saving, with keyboard and mouse or a controller. Tests
play the main quest, those of both expansions, the three Great Houses and most guilds to their ends, jumping from place to place. The gaps that
a count on 29 December found in the original's behaviour have been worked through since, but for some left out on purpose; much of that is tested by machine only and
has not been played by a person. What is left: [docs/remaining.md](docs/remaining.md); known faults: [docs/defects.md](docs/defects.md).
Expect bugs, and keep your saves.

The rules are on purpose not all the original's: blows always land, for one ([PLAN.md](PLAN.md), section 5).

## Playing it
You need Windows, a graphics card that can trace rays for the full light (without, it falls back to simpler light), Unreal Engine 5.9 from the Epic Games Launcher, Visual Studio with C++, and
Morrowind with Tribunal and Bloodmoon, in English. **Only the Steam edition works so far.** The game recognises your copy by its files, and it knows only
Steam's. Copies from the CDs or from GOG are looked for as well, but are turned away for now, even though they are just as genuine: nobody here has one to take the fingerprints of its files from. If yours
is turned away, the game writes them into a list and says where it is; send it in.

1. Install the original. The game looks for it through Steam, in the original's own entry in the Windows registry and in GOG's usual folders, and asks for the folder if it finds nothing. (`ASH_MW_DATA` can name the `Data Files` folder too.)
2. `bash tools/build.sh` (Git Bash; set `UE_ROOT` if Unreal is not in `Epic Games\UE_5.9` in your user folder).
3. For the films (the opening, the dreams, the endings): install FFmpeg, for instance with `winget install BtbN.FFmpeg.LGPL.9.0`, or put `ffmpeg.exe` into `Ashlands\FFmpeg`. The game starts it to read the films from your own
   install as they play. Without it they are passed by, and nothing else changes.
4. `.\launch-test.ps1`. The first start stands still for a minute or two while the graphics driver prepares the light, and says so.

macOS and Linux are meant to work and have not been tried.

## Finding your way
- [PLAN.md](PLAN.md): goals, rules and design. [docs/architecture.md](docs/architecture.md): how it fits together.
- [spec/](spec/README.md): what we found out about the original's files.
- [docs/testing.md](docs/testing.md): the tests, most of which play the game. [docs/tasks.md](docs/tasks.md): work cut into pieces.
- [docs/console.md](docs/console.md): every console command, for playing and for testing.
- [docs/packs-and-mods.md](docs/packs-and-mods.md): making new art for it.

Commit numbers in the documents belong to a private repository from before the release; this one began with a single commit.

## Licence
[PolyForm Noncommercial 1.0.0](LICENSE.md): use it, change it and share it, but not for money.

It covers our own work only:
- **The original game** stays under Bethesda's licence, which is between you and Bethesda. Do not pass its files on, with this or without.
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
