# Architecture: how the original game's files are used

*Decided 2026-12-24. This document governs. Where PLAN.md, docs/importer.md or a spec disagree with it, this document wins and the other one is out of date.*

## 1. The rules

1. **The original files are the player's, and we only read them.** Ashlands reads Morrowind's `Data Files` (ESM, BSA, loose NIF, DDS, TGA, KF, WAV, MP3, BIK) from the player's own install. It never writes to, moves, renames or patches anything in that folder.
2. **Original assets are parsed, never converted into the game.** No original mesh, texture, animation, sound or level is turned into an Unreal asset that lives in the project, in source control or in a package. The game builds what it needs from the original files at runtime.
3. **One exception: a local cache, built on the player's machine** (§3). It may hold processed data for speed. It is never shipped. It only works while the original files are present and match.
4. **Remastered assets live in their own archives, beside the originals** (§4). They replace an original by its path. They never contain original data and never modify the original files.
5. **Nothing original is ever distributed.** Releases ship only our code, our own content (master materials, UI, fonts we license) and remaster archives. The leak gate (§5) enforces this.

## 2. The virtual file system

Every asset lookup goes through one virtual file system (VFS). It is a stack of read-only layers, searched from the top:

| Priority | Layer | Contents |
|---|---|---|
| 1 (top) | **Remastered mod assets**: archives made by modders for Ashlands, in mod order | Replacements keyed by original path, same format as ours (§4) |
| 2 | **Our remaster archives**, in their own priority | Replacements keyed by original path (§4) |
| 3 | **Mod assets**: each installed classic mod's loose files and BSAs, in mod order | Meshes, textures and sounds in the original formats, built at runtime like the base game's |
| 4 (bottom) | **Base game**: loose files in `Data Files`, then `Morrowind.bsa`, `Tribunal.bsa`, `Bloodmoon.bsa` | |

This order was decided on 2026-12-24: remastered mod assets, our remastered assets, mod assets, base game. A classic mod that replaces a base-game mesh therefore shows only where no remaster replaces it; a mod made for Ashlands wins over everything.

- **Mods live in their own folders**, not in `Data Files`: one folder per mod (its own `meshes\`, `textures\`, plugins and BSAs), listed in mod order. Files dropped straight into `Data Files` cannot be told apart from the base game's, so only the base game's own loose folders are read there.

- **Paths** are normalised before lookup: lower case, `\` becomes `/`, no leading slash. Morrowind's data is case-insensitive and Mac and Linux file systems are not, so this matters on every platform.
- **Texture names** follow the original resolution rules already in the library (`resolveTexture`: try `.dds` before the named extension, add the `textures/` prefix).
- **Records** (ESM/ESP) are not assets. They load into the record database in load order: the three masters, then each mod's plugins in mod order. They stay in memory. The VFS only serves files.
- A lookup answers two questions: which layer holds the file, and whether a remaster replacement exists. Callers that want the remastered version ask for it; tools that need the original (the cache builder, the leak gate) ask for the original layer explicitly.

## 3. Runtime building and the local cache

### 3.1 What is built at runtime

| Original | Built into | Notes |
|---|---|---|
| DDS (DXT1/3/5) | Transient `UTexture2D` with the same block format | DXT is already a GPU format: the blocks upload as they are, with no recompression. |
| TGA, uncompressed DDS | Transient `UTexture2D`, BGRA8 | |
| NIF static geometry | `UStaticMesh` built at runtime from mesh descriptions | No Nanite: it can only be built in the editor (§4). |
| NIF skinned geometry | Runtime skeletal mesh, or our own skinned-mesh component | **Risk:** building `USkeletalMesh` outside the editor is limited. Prototype first. |
| KF and NIF animation | Our own keyframe sampler driving the pose | **Risk:** runtime `UAnimSequence` creation is editor-only in parts. Our sampler keeps text keys exact. |
| NIF materials | `UMaterialInstanceDynamic` of our master materials | The master materials are our own content and ship. |
| LAND | Terrain tiles (mesh, index texture), built per cell | |
| CELL | Actors spawned from references when the cell streams in | Replaces the pre-built levels the importer writes today. |
| WAV, MP3 | Decoded into sound waves at runtime | |
| BIK | Read from the install while it plays, by FFmpeg as a program of its own; nothing is kept | Unreal and Windows cannot read these; without FFmpeg films are passed by (D-21). |

### 3.2 The cache

Building everything from scratch on every launch is slow for whole cells, so processed results may be cached **on the player's machine**.

- **Where.** In the per-user cache folder, never inside the install or the project:
  - Windows: `%LOCALAPPDATA%\Ashlands\Cache`
  - macOS: `~/Library/Caches/Ashlands`
  - Linux: `$XDG_CACHE_HOME/ashlands`, else `~/.cache/ashlands`
- **When.** On first launch, with a progress screen, for what the start needs; then lazily as cells stream in. Deleting the folder is always safe: it is rebuilt.
- **What.** Our own versioned binary format: mesh buffers, collision, texture mip chains, terrain tiles, cell layouts. Never a copy of an original file.
- **Keys.** Each entry is keyed by its virtual path, a fingerprint of the original bytes it came from (SHA-256 of the source entry), and the builder version. A new builder version or a changed source invalidates the entry.

**Measured 2026-12-24** (`Ash.ConvertAll`, one thread, development machine): every placed model and its textures, 5,319 models and 2,765 textures, 14 s and about 1 GB of memory; terrain for all 1,436 land cells, 44 s and 1.8 GB. Of the 14 s, collision cooking is 3.1 s, the engine's mesh build 1.3 s, reading and textures 0.2 s, and the rest (NIF parsing, tangents, materials) about 9.7 s. So a boot-time conversion is affordable, but too big to hold in memory, and a cache only saves load time to the extent that it stores render-ready buffers and cooked collision. Preference recorded 2026-12-24: convert ahead of time at boot.

### 3.3 The security check

The cache must never become a way to run the game without the original files.

- **Ownership check at startup.** The masters and the BSAs must be present and match known SHA-256 hashes (Morrowind, Tribunal, Bloodmoon; the hashes are ours and are the only thing about the originals that ships). Without them the game does not start, whatever the cache holds.
- **Every cache read is gated by its source.** Before an entry is used, the VFS must still find the original it came from, and that original's fingerprint must match the one stored with the entry. If either fails, the entry is deleted and rebuilt (or the asset is treated as missing).
- **Bound to the source.** Cache payloads are encrypted with a key derived from the source bytes' hash. Without the original file the entry cannot even be decoded, so a copied cache folder is useless on its own.
- The fingerprint checks are cheap: per archive, its hash is computed once and remembered against its size and modification time; per entry, the archive's hash plus the entry's offset and size identify it.

### 3.4 Testing

- Test runs start from an empty cache: `launch-test.ps1` passes `-AshFreshCache`, which deletes the cache folder at startup and rebuilds as it goes. A test therefore always exercises the real path from the original files.
- A separate check, `-AshCacheOnly`, runs with the original files hidden and must refuse to start. It proves §3.3 works.

## 4. Remaster archives

- **Format (changed 28 December 2026).** Portable files the game reads directly: DDS (BC7) textures and glTF meshes, plus a manifest. One pack works on every platform and engine version. The contract is [packs-and-mods.md](packs-and-mods.md), which wins where this section differs. An Unreal-native version may later be added beside a portable file, never instead of it.
- **Where.** Next to the originals, as new files, never replacing any: a folder per pack, `Data Files/Ashlands/Packs/<pack id>/`, with its `pack.json`. Installing or removing a pack never touches an original file.
- **The manifest** lists, for each replacement: the original virtual path (`meshes/x/ex_common_house_01.nif`), the replacement file inside the pack, the kind (mesh, texture, sound, animation set, ...), and its ledger entry (provenance, reviewer, model and version, as PLAN.md §4 requires). Packs have a priority, so a later pack can replace an earlier one.
- **Granularity.** One original path at a time. The game stays playable at every stage: anything without a replacement falls back to the original (§3). A remastered mesh normally brings its own textures and materials inside its pack.
- **Data changes.** Packs replace assets, not records. A remaster that needs a data change (a new scale, a different body part) says so in its manifest; the game applies it on top of the records. Records themselves stay as the masters and plugins define them.
- **Never original files.** A pack may not contain an original file, or its pixels or samples. A mesh may start from the original mesh if it is enhanced and marked so (changed 28 December 2026: [packs-and-mods.md](packs-and-mods.md)). The leak gate checks every pack.

## 5. The leak gate

**Built 28 December 2026** (`tools/leakgate.cpp`): what it compares, how well it does and what it cannot see are in [leak-gate.md](leak-gate.md). The pack builder will not make a pack without it. A game release has no packaging step yet; when it has, that step must run it with `--release`.

Packaging and CI fail if any shipped file, or anything inside a pack, matches an original asset. The checks are those in PLAN.md §1.2: byte hashes of every original file and of its decoded payload, perceptual hashes for textures, and geometry fingerprints for meshes. A mesh marked `"startedFrom": "original"` is listed instead of refused, unless it is the original unchanged. Two additions from this document:
- The cache folders (§3.2) and any `Content/Morrowind/` folder must not appear in a package at all.
- The fingerprint lists are generated from the player's own install on a developer machine and kept out of source control; only the hashes needed for the ownership check ship.

## 6. Where we are today, and the move

The first importer predated these rules: it converted originals into Unreal assets under `Ashlands/Content/Morrowind/` and wrote pre-built levels. It has been removed (step 8). The order of the move, keeping the game playable at each step:

1. **VFS and ownership check**: the layered lookup (§2) and the startup hash check (§3.3), in the portable library with tests. **Done 2026-12-24** (spec/vfs.md; `ash/vfs`, `UAshDataSubsystem`). The remaster layer comes with step 9.
2. **Textures at runtime**, used by everything that follows.
3. **Static meshes and materials at runtime**, with collision. **Steps 2 and 3 done 2026-12-24** (`UAshAssetSubsystem`): DXT blocks uploaded as stored, other textures decoded with a CPU mip chain; dynamic instances of our masters in `/Game/Ashlands/Materials` (`-run=AshMaterials`); meshes and complex collision built in memory. Checked with `-AshRuntimeMeshes`, which swaps every converted mesh in the loaded levels for a runtime one: the 25 levels loaded around Seyda Neen (3,887 placed meshes) needed 282 meshes and 254 textures, built in 0.59 s in all, with matching screenshots. The cells still come from the importer's levels until step 4.
4. **The cell builder**: cells spawned from records as they stream in, replacing the pre-built levels. Terrain tiles move here too. **Exteriors partly done 2026-12-24** (`FAshCellBuilder`; the default since 2026-12-24, `-AshImportedCells` goes back to the converted levels): terrain, land textures, statics, items, lights and doors are built from the records; positions probed at several points match the pre-built levels, including after travelling away and back. **Interiors done 2026-12-24**: an interior is an empty engine map (`Entry?AshCell=<name>`) filled from the cell before the player spawns, with ambient, fog, water and doors both ways; a flat engine cube tinted with the cell's ambient stands in for the importer's baked one (less orange than before, average brightness matched). **Outdoors done 2026-12-24**: sky, sun, moon, clouds, weather, the sea, distant land and distant statics are built into the same empty map (`Entry?AshWorld`, `AshExterior.cpp`); the first build takes about 5 s, later exits 0.1 s. **Sounds done 2026-12-24**: WAV and MP3 are decoded from the player's files on first use (`AshSound.cpp`), in both modes; converted sound assets are no longer read. Two engine traps to remember: a runtime mesh needs its own `DerivedDataKey` or every mesh shares one cached collision shape (step 3 shipped with this fault until now), and `ComplexCollisionMesh` is editor-only, so packaged builds will need another way to use RootCollisionNode geometry.
5. **Actors at runtime**: skinned meshes, body-part assembly and the keyframe sampler. **Done for exterior cells 2026-12-24** (`AshActors`): skinned meshes are written straight into the engine's render buffers (its own builders are editor-only), clips are sampled from the KF files and played by a pose component, and combat, wandering and footsteps work on either kind of actor. Fighting, dying, and staying dead across a cell reload were checked in game. Not yet checked: carried weapons, NPC footsteps by ear, and the frame cost of many actors (no level of detail or pose sharing yet).
6. **Sound and voice at runtime.**
7. **The cache** (§3.2–3.4) once the runtime path is complete, so it caches exactly what the runtime builds. **Deferred 2026-12-24.** Profiling every model showed 5.1 s of 14.2 s going on a tangent solve nothing used and 3.2 s on cooking collision; dropping the solve brought all models to 9.1 s, all terrain from 44 s to 25 s, and the first outdoor load from 5.1 s to 3.2 s. A disk cache (encrypted, gated on the originals) would now save a few seconds a session, so it waits until load times matter again, for example when remaster materials need the real solve.
8. **Retire the converter. Done 2026-12-25:** the converter, the code that loaded its output and the converted files are deleted (last version: commit 61d7b46). The commandlet only writes our own master materials.
9. **Remaster archives** (§4): loading, the manifest, and the override in the VFS. **The leak gate** (§5) is in place before any pack is shared.

## 7. Clean-room inputs

The clean-room rules in PLAN.md §1.1 still hold, with one controlled exception agreed on 2026-12-24:

- (Several such audits took place in the end, with somewhat different questions: [provenance.md](provenance.md) §4.)
- **A functional feature checklist from a disposable auditor.** A throw-away agent may read OpenMW's source for one purpose only: to list what features and subsystems an engine needs to run the game. Its output is plain-language feature descriptions. It contains no code, formulas, constants, algorithms, file or type names, or structure. The output is reviewed before anyone working on our code reads it, the agent is discarded, and its copy of the source is deleted.
- The checklist tells us **what** to build. **How** it behaves still comes only from the allowed sources: the data, black-box play of the original, Bethesda's documentation and permitted public write-ups, recorded in `spec/` with provenance.
- The checklist lives in `docs/features.md`, merged with the inventory taken from the game data itself (`docs/inventory.md`).

## 8. Mods (planned, with an open question)

The contract for mods and art packs is drafted in [packs-and-mods.md](packs-and-mods.md).

Agreed on 2026-12-24: plugin loading is planned in, after the game itself is complete (docs/features.md, milestone C1).

- **Classic mods** (`.esp`/`.esm` plus their meshes, textures and sounds) load on top of the three masters, each from its own folder. They are the player's own files: the ownership check does not cover them and nothing about them ships.
- **Remastered mods** are archives in our remaster format, made for Ashlands. They take the top of the asset stack (§2).
- **Not supported:** mods that need the original engine's script extender (MWSE) or OpenMW-only features (Lua scripts, `.omwaddon`).
- **Saves** record the mods that were loaded, and warn when they change.
- **Open question:** Ashlands changes the rules (Remastered ruleset, PLAN.md §5) and will change engine behaviour further. If classic plugins come to depend on behaviour we no longer have, plugin support may be dropped rather than half-kept. The same question applies to how remaster archives are distributed: an archive is cooked for one engine version, so packs (ours and modders') need a versioning and update plan before any are shared. Decide both once the B milestones are done.

## 9. The repository may become public

Noted 2026-12-24. Keep it publishable at all times:

- No original game files, nothing converted or derived from them (`Content/Morrowind/`, caches, screenshots of game data, quoted dialogue or script text beyond the few words needed to identify a record).
- No personal paths, tokens or keys. Scripts and docs find Unreal through `UE_ROOT`, else `%USERPROFILE%\Epic Games\UE_5.9`.
- Still to decide before publishing: a licence, and whether the commit history's author address should be public.
- The game runs from the same build path whether public or not: assets are built in the game from the player's files (§3), never with the editor's converter.
