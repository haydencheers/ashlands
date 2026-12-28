# Project Ashlands

A new engine, in Unreal Engine 5.9, that plays **your own copy** of The Elder Scrolls III: Morrowind with its two expansions. It reads the game's files as they are,
at run time, and adds modern light, controls and comforts. It holds nothing of the original: no models, pictures, sounds, texts or scripts.

**Source code only.** There is no game to download here. You build it yourself, and you need the original game.

> **Not official.** This project is not made, approved or supported by Bethesda Softworks, ZeniMax Media or Microsoft. Morrowind and The Elder Scrolls are their trademarks.
> Unreal Engine belongs to Epic Games and has a licence of its own.

## Written by AI, directed and reviewed by a person
The code, the tests and nearly all the documents here were **written by AI** (Anthropic's Claude), driven by one person who sets the goals, makes the decisions, plays the result and
reviews the work. Please do not take that to mean that a person has read every line.

How it was made is part of the project, weak spots included:
- [docs/how-it-was-built.md](docs/how-it-was-built.md) and the [work log](docs/work-log.md): what was done, why, who decided, and what was not checked.
- [docs/provenance.md](docs/provenance.md): where each rule came from. The engine was written as a clean-room project, from the game's own data and public knowledge. Separate AI agents did
  look at OpenMW, a free engine for the same game, five times, to list features or compare behaviour. What they were asked, what came back and where that was weaker than it should
  have been is in section 4.
- What the AI models had seen in their training, nobody can list.

## What works
Walking the whole world and its interiors, talking, trading, fighting, magic, crafting, crime, levelling, quests with a journal and markers, saving, with keyboard and mouse or a controller. Tests
play the main quest and those of both expansions to their ends. By our own count about 4 in 10 behaviours of the original are whole, nearly 6 in 10 partly there, and a
few missing. What is left: [docs/plan-to-finish.md](docs/plan-to-finish.md); known faults: [docs/defects.md](docs/defects.md).
Expect bugs, and keep your saves.

The rules are on purpose not all the original's: blows always land, for one ([PLAN.md](PLAN.md), section 5).

## Playing it
You need Windows, a graphics card that can trace rays for the full light (without, it falls back to simpler light), Unreal Engine 5.9 from the Epic Games Launcher, Visual Studio with C++, and
Morrowind with Tribunal and Bloodmoon, in English. Only the Steam edition's files are known to the ownership check so far.

1. Tell it where the original's `Data Files` folder is, once: `setx ASH_MW_DATA "<your Morrowind folder>\Data Files"`, then open a new window.
2. `bash tools/build.sh` (Git Bash; set `UE_ROOT` if Unreal is not in `Epic Games\UE_5.9` in your user folder).
3. `.\launch-test.ps1`. The first start stands still for a minute or two while the graphics driver prepares the light.

macOS and Linux are meant to work and have not been tried.

## Finding your way
- [PLAN.md](PLAN.md): goals, rules and design. [docs/architecture.md](docs/architecture.md): how it fits together.
- [spec/](spec/README.md): what we found out about the original's files.
- [docs/testing.md](docs/testing.md): the tests, most of which play the game. [docs/tasks.md](docs/tasks.md): work cut into pieces.
- [docs/packs-and-mods.md](docs/packs-and-mods.md): making new art for it.

Commit numbers in the documents belong to a private repository from before the release; this one began with a single commit.

## Licence
[PolyForm Noncommercial 1.0.0](LICENSE.md): use it, change it and share it, but not for money. How far copyright reaches in code written by AI is not settled; the licence covers whatever
rights there are.

## Building the format library

`AshFormats` is portable C++20 with no Unreal dependency.

```powershell
cmake -S Source/AshFormats -B build/AshFormats
cmake --build build/AshFormats --config Release
```

CMake picks the newest Visual Studio it finds; on macOS or Linux the same commands serve.

### Running the tests

Data-driven tests need the original `Data Files` folder. Set `ASH_MW_DATA` to its path. Without game data, those tests are skipped.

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
