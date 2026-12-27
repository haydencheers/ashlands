# Project Ashlands

A clean-room Unreal Engine reimplementation and remaster of a classic open-world RPG. It needs your own copy of the original game, and it ships none of the original game's content.

- **Plan:** [PLAN.md](PLAN.md)
- **Specs:** [spec/](spec/README.md). The clean-room rules are in spec/README.md, and implementers work only from these specs.
- **Work log:** [docs/work-log.md](docs/work-log.md): what was done, why, from which sources.

## Building the format library

`AshFormats` is portable C++20 with no Unreal dependency.

```powershell
cmake -S Source/AshFormats -B build/AshFormats -G "Visual Studio 17 2022" -A x64
cmake --build build/AshFormats --config Release
```

On macOS or Linux, leave out `-G`/`-A`.

### Running the tests

Data-driven tests need the original `Data Files` folder. Set `ASH_MW_DATA` to its path, or the tests fall back to the dev machine's Steam path. Without game data, those tests are skipped.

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
