# Project Ashlands

A clean-room Unreal Engine reimplementation and remaster of a classic open-world RPG. It needs your own copy of the original game, and it ships none of the original game's content.

- **Plan:** [PLAN.md](PLAN.md)
- **Specs:** [spec/](spec/README.md). The clean-room rules are in spec/README.md, and implementers work only from these specs.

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

## Unreal project and importer

`Ashlands/` is the UE 5.9 project. The `AshImport` plugin compiles the same AshFormats sources and imports cells, terrain, meshes, textures and lights into levels. See [docs/importer.md](docs/importer.md) for usage, every conversion decision, known gaps and a review checklist.

```powershell
& "C:\Users\macis\Epic Games\UE_5.9\Engine\Build\BatchFiles\Build.bat" AshlandsEditor Win64 Development -Project="C:\Users\macis\morrowind-remastered\Ashlands\Ashlands.uproject" -WaitMutex
```

```powershell
& "C:\Users\macis\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "C:\Users\macis\morrowind-remastered\Ashlands\Ashlands.uproject" -run=AshImport -Exterior=-3,-10,-1,-8 -unattended -nosplash
```

Imported assets go to `Ashlands/Content/Morrowind/`. They are derived from the original game files, so they are git-ignored and must never be distributed.
