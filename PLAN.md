# Morrowind Remastered — Clean-Room Engine & Remaster Plan

*Status: draft v0.2 (2026-12-23). Working codename: **Project Ashlands** (we should not use "Morrowind" or "Elder Scrolls" in a product name — those are Bethesda/ZeniMax trademarks).*

---

## 1. Ground rules

### 1.1 Clean-room rules

This is an original engine. Its job is to read the player's own copy of the game data.

**Allowed sources**
- Our own inspection of the data files on this machine: hex dumps, statistics, round-trip tests.
- Black-box observation of the original game: running `Morrowind.exe`, measuring behaviour and recording results.
- Bethesda's own documentation: the Construction Set help, the readme and the `Morrowind.ini` comments.
- Public format and game-mechanics write-ups that are **not** derived from OpenMW and are licensed for reuse. Examples: UESP wiki pages on game mechanics, and NifTools' `nif.xml` (BSD-licensed). Check each source's license before using it, and record it.

**Forbidden sources**
- OpenMW source, documentation, wiki, issue tracker and forum code snippets. One controlled exception (2026-12-24): a disposable auditor may list *what* features an engine needs, as plain-language descriptions only. See docs/architecture.md §7.
- Code from any other GPL engine or tool for this game.
- Disassembly or decompilation of `Morrowind.exe`. The EULA prohibits it, and it would contaminate the clean room.

**Process**
- Every format and mechanics fact goes into `spec/` with a provenance line saying where we learned it. The spec is the only input the implementers work from.
- Anyone who has read OpenMW source should not write format or mechanics code. Where possible they can write spec from black-box observation instead.
- Rely on test oracles, not memory. Example: the record counts in §2 must be reproduced exactly by our ESM reader.

### 1.2 IP rules

The build is **private**. These rules keep a later public release possible.

- **No original assets are ever distributed.** The engine needs the player's own install at runtime. All game data (records, dialogue, scripts, voice, music) is read from the player's copy.
- **Ownership check.** On first launch, verify the install against SHA-256 hashes of the original ESM and BSA files. We compute these hashes ourselves, and only the hashes ship.
- **Original-asset leak gate.** CI and release packaging fail if any shipped file matches an original asset. The checks:
  - A byte hash of every original file, and of every decoded payload (texture pixels, mesh vertex buffers, audio samples).
  - A perceptual hash for textures, to catch an original that was only resaved or resized.
  - A geometry fingerprint for meshes (vertex count, bounds, sorted positions).
- **Remastered assets.** We plan to distribute them, and that is common practice in the modding scene. They are still derivative works, though. Distribution depends on Bethesda tolerating it, not on a right we hold. The more an asset is reinterpreted rather than upscaled, the safer it is. Before any public release, check Bethesda's current mod policy.
- **AI model licences.** Every model in the pipeline needs weights licensed for producing distributable output. Record the model and version on each asset.
- **Fonts.** The fonts in `Data Files/Fonts` are licensed typefaces (for example Magic Cards and Century Gothic). Replace them with openly licensed fonts.
- **Engine code** is all ours, so we can choose any license for it.

---

## 2. What is in the install

The data was surveyed from `D:\SteamLibrary\steamapps\common\Morrowind` (Steam GOTY edition).

### Archives (BSA v0x100)

| Archive | Files | .nif | .dds | .kf | Size |
|---|---|---|---|---|---|
| Morrowind.bsa | 11,090 | 5,798 (192 MB) | 5,187 (99 MB) | 97 (19 MB) | 297 MB |
| Tribunal.bsa | 1,174 | 621 | 522 | 31 | 62 MB |
| Bloodmoon.bsa | 1,545 | 901 | 610 | 34 | 113 MB |

`Morrowind.bsa` also contains 8 legacy pixel and vertex shaders (`.pso`/`.vso`). We will not use them.

### Loose files

| Folder | Contents |
|---|---|
| `Sound/` | 6,447 `.mp3` (mostly voice) and 709 `.wav` (effects); 205 MB |
| `Music/` | 18 `.mp3` in Battle, Explore and Special; 39 MB |
| `Video/` | 17 `.bik` (Bink); 244 MB |
| `Splash/` | 11 `.tga` |
| `Fonts/` | 4 `.fnt` + `.tex` bitmap fonts |

`Morrowind.ini` holds a lot of game data, not just settings: weather, fog and sun colours per weather type, moons, water, blood, level-up texts, light attenuation and the chargen questions. We must import it.

### Masters (ESM)

| File | Ver | Records | Biggest record types |
|---|---|---|---|
| Morrowind.esm | 1.20 | 48,295 | INFO 23,693 · STAT 2,788 · NPC_ 2,675 · CELL 2,538 · DIAL 2,358 · GMST 1,449 · LAND 1,390 · PGRD 1,194 · BODY 1,125 · SPEL 990 · SCPT 632 |
| Tribunal.esm | 1.30 | 9,999 | INFO 6,757 · DIAL 893 · STAT 355 · SCPT 263 |
| Bloodmoon.esm | 1.30 | 10,775 | INFO 6,504 · DIAL 860 · STAT 517 · SCPT 336 · LAND 150 |

The masters use 41 record types in total. Some numbers set the scale of the work:

- About 37k dialogue responses (INFO), each with filter conditions.
- About 1,230 scripts. SCPT records carry their source text, so we can write our own compiler instead of reverse-engineering bytecode.
- About 1,540 terrain cells.

Tooling on this machine today: no Python, Node, .NET SDK or Unreal Engine. PowerShell with inline C# worked for the survey. CMake is present.

---

## 3. Architecture

The project has two halves:

1. **Ashlands Forge**: an offline importer that turns original files into Unreal assets. It runs as an editor plugin and commandlet.
2. **Ashlands Runtime**: the game engine, written as C++ game modules with Blueprint and UMG on top.

```
 Original install ──► [Formats lib] ──► Forge (editor/commandlet) ──► UE assets (.uasset / local pak)
   ESM/ESP ─────────► [Formats lib] ──► Runtime Record DB (loaded at game start, mod load order)
                                         │
                       Runtime: World streaming · Actors · Script VM · Dialogue · Magic · Combat · UI · Save
```

### 3.1 Key decision: game data at runtime, art at import time

> **Superseded on 2026-12-24 by [docs/architecture.md](docs/architecture.md).** Original art is no longer imported into Unreal assets: it is parsed from the player's install at runtime, with an optional local cache that is never shipped and only works while the originals are present. Remastered art ships in separate archives placed beside the originals, replacing assets by their original path. The text below is kept for history.

- **Records (ESM/ESP) are loaded at runtime** into our own C++ record database. This keeps load order, ESP mods and record merging working, just like the original. It also means we do not rebuild uassets whenever a mod changes a record.
- **Heavy art (meshes, textures, animation, terrain) is imported once** through the editor. That gives us Nanite, Lumen, virtual textures and World Partition, which runtime-generated meshes cannot use.
- **Every asset path is overridable.** Lookup order: approved remastered asset → dev-only converted original (never packaged) → missing-asset placeholder. The remaster can land one asset at a time, and the game stays playable throughout.

### 3.2 Module layout (UE plugin/module per box)

| Module | Responsibility |
|---|---|
| `AshFormats` | Pure C++ with no UE dependency, so it can be unit-tested headless. Readers for BSA, ESM/ESP (all 41 record types and their subrecords), NIF 4.0.0.2 (scene graph, NiTriShape, skinning, controllers, particles, collision nodes), KF (keyframes and text keys), and the TEX/FNT bitmap fonts. |
| `AshForge` (editor) | NIF → StaticMesh / SkeletalMesh, KF → AnimSequence (text keys become AnimNotifies), DDS/TGA → Texture2D, LAND → terrain, CELL refs → World Partition actors, MP3/WAV → SoundWave, BIK → media, `Morrowind.ini` → data assets. Also writes the material conversion and remaster manifests. |
| `AshData` | Runtime record DB: load order, record merging/deletion, ID lookup, leveled lists, GMSTs and globals. |
| `AshWorld` | Exterior grid and interior cells. Reference instancing, doors and teleports, and the cell-change semantics scripts depend on. Also day/night, weather and regions. |
| `AshScript` | MWScript compiler from SCTX source to our bytecode, plus a VM with per-reference locals, globals and every engine function the 1,230 scripts use. |
| `AshActors` | Stats, skills, attributes, races, classes, birthsigns, factions and disposition. Body assembly from BODY parts, equipment, AI packages (wander, travel, escort, follow, activate) and combat AI. |
| `AshDialogue` | Topic and hyperlink system, INFO condition evaluation, greetings, persuasion, services (barter, training, spells, travel, repair, enchanting) and the journal. |
| `AshMagic` | MGEF effects, spells, enchanting, alchemy, magnitude and duration, resistances, summons and diseases. |
| `AshGameplay` | Combat, stealth and crime, locks and traps, inventory, containers, barter and leveling. Uses one Remastered ruleset (see §5). |
| `AshUI` | CommonUI/UMG with gamepad-first input. Inventory, map, magic, stats, dialogue, journal, chargen, HUD and settings. |
| `AshSave` | Our own save format. Importing original `.ess` saves is a stretch goal. |

### 3.3 Technical mapping notes

- **Coordinates and scale.** The original world is Z-up. Unreal is left-handed, so we mirror one axis consistently on import (meshes, transforms and rotations). Measure the unit scale empirically, for example from the height of a reference NPC, and define it in one constant.
- **Exterior cells.** Each cell is 8192 units with a 65×65 heightmap. Vvardenfell and Solstheim become one World Partition map, or two. Interiors become separate small levels, streamed in on door activation with a fast fade. Mournhold (Tribunal) is all interiors.
- **Terrain.** LAND data becomes a Landscape (or mesh tiles) with a 16×16 texture index per cell. More than 150 LTEX textures is too many for Landscape paint layers. Use a texture array plus an index/blend map in one landscape material and a runtime virtual texture.
- **Navigation.** Replace pathgrids (PGRD) with a Recast navmesh. Keep PGRD data only as hints for wander behaviour.
- **Characters.** The original builds people from BODY parts (head, hair, chest, hands and so on) attached to a shared skeleton. We keep that modular-parts approach, on a new modern skeleton and body base. The original animations are retargeted only as placeholders; modern locomotion (motion matching, IK) replaces them.
- **Particles and effects.** NiParticleSystemController becomes Niagara systems. Generate them where we can, and hand-author the common spell effects.
- **Weather and sky.** Drive Sky Atmosphere, Volumetric Clouds, Exponential Height Fog and Niagara ash, rain and snow from the `Morrowind.ini` weather tables. Add Masser and Secunda as moon actors.
- **Audio and video.** Play audio through MetaSounds. Transcode BIK video to a format the Electra media player supports, or use UE's Bink support if it is available to us.

---

## 4. Remaster asset pipeline: AI-generated, human-reviewed

**Decisions.**
- Every shipped art asset is AI-remastered and then approved by a human.
- Reinterpretation is allowed. The goal is "what this place should look like today", not a pixel-faithful upscale.
- **Changed 28 December 2026:** original textures are **reference only**. They are not altered, and not given to an AI model as input. Original meshes may be the **starting point** of an enhanced mesh, marked as such. Originals themselves never ship. Where the rest of this section differs, [docs/packs-and-mods.md](docs/packs-and-mods.md) is right.

### 4.1 Stages

| Stage | What | Output |
|---|---|---|
| **S0 Original** | The original, built at runtime from the player's install (docs/architecture.md §3) | Reference and fallback. Never converted into the project, never shipped. |
| **S1 Generate** | AI pass per asset class (see 4.2). Works from a written **art bible** prompt per culture or region. | Candidate asset, with full provenance: source, model, version, seed, prompt. |
| **S2 Auto-QA** | Automated checks. Textures: tileability, resolution, PBR value ranges, and difference from the original (it must not be the original). Meshes: poly budget, UVs, scale match, collision, skeleton compatibility. | Pass/fail plus metrics |
| **S3 Human review** | A review tool shows original vs candidate side by side and in context (in the level, under in-game lighting). The reviewer approves, rejects with notes, or sends it back for regeneration. | Approved override asset |
| **S4 Integrate** | The approved asset goes into the override layer. Its status is tracked in the asset ledger. | Ships |

The **asset ledger** is a database with one row per original asset path. It records the asset's class, priority, current stage, reviewer, notes, provenance and the leak-gate fingerprints. It drives the batch jobs, the review queue and the progress dashboards.

### 4.2 Approach per asset class

| Class | Count (approx.) | Approach |
|---|---|---|
| Environment textures | ~6,300 | New textures generated from the art bible, never from the original image. Generate PBR maps (normal, roughness, height, AO). Enforce tileability. Highest volume, but the most automatable. |
| Terrain | ~160 LTEX | Re-authored as PBR terrain materials, plus grass and foliage scatter rules per region. Hand-finished. |
| Icons and book art | ~1,470 | Re-rendered from the remastered 3D asset wherever one exists. Otherwise an AI repaint in a consistent icon style. |
| Static and architecture meshes | ~2,800+ STAT refs | Kit-based. Cluster meshes into cultural kits (Hlaalu, Redoran, Telvanni, Imperial, Velothi, Dwemer, Daedric, Nord, caves and so on). Then AI-assisted remodelling (image/mesh-to-3D, subdivision and detail) per kit piece, keeping the original footprint and snap points so placements in the world still line up. |
| Clutter and items | ~2,000 | Image/mesh-to-3D generation from the original plus the art bible, then a retopology and UV pass. |
| Characters (heads, hair, bodies) | ~1,400 BODY | The hardest and most visible class. A new modern body base and skeleton. Per-race head sets generated, then heavily curated. Armour and clothing refit to the new bodies. |
| Creatures | ~430 CREA | Remodelled on new rigs, with animations retargeted or regenerated. |
| Animation | ~160 KF | Retarget to the new skeleton. Replace locomotion with modern sets (motion matching). Keep the text-key events. |
| VFX | — | New Niagara effects per magic school and per effect. |
| UI | — | A full redesign. The original UI is not reused. |
| Audio and voice | 7,100 files | Read at runtime from the player's install, never shipped. Optional AI audio cleanup runs locally. Note that AI voice *recreation* of the original actors is off-limits. |
| Music and video | 18 tracks / 17 videos | Read from the player's install. |

**Mesh detail (decided 2026-12-23):** every mesh class gets more polygons. The default route, which works on all of them:
1. Smooth-subdivide the original mesh, keeping hard edges and the original silhouette, footprint and UVs. Placements, snap points and skinning still line up.
2. Add surface detail from AI-generated height and normal maps (displacement baked into Nanite geometry for statics; normal maps for skinned meshes).
3. S2 checks the result against the original: bounds and footprint within tolerance, no UV breakage, and triangle counts within the class budget.

Full AI remodelling (image/mesh-to-3D) is reserved for important assets: landmarks, unique items and hero creatures. It often returns messy topology or UVs, so each one needs retopology and the same human review (S3) as textures.

**Mod survey (to do when the remaster phase starts, suggested 2026-12-23):** 25 years of graphics mods for the original (higher-poly meshes, texture packs, lighting overhauls) show what players value and which approaches hold up. Before generating art, survey the popular ones and record what each changes and how. Examples the user named: nexusmods.com/morrowind/mods/23981 and /mods/46747. Rules:
- The survey studies approaches and priorities; it is not a source of assets.
- Using any mod's assets, even only in the private build, first needs that mod's permissions checked. Shipping them needs the author's explicit permission, and the leak gate (§1.2) must know them as third-party content.
- Mods built on OpenMW, or code from it, stay off-limits (§1.1).

### 4.3 What a public build would need

- **Approved assets.** Remastered art must cover every asset the game references, so no original art is needed at runtime.
- **Data and audio from the player.** Game data, dialogue text, scripts, voice, music and video still come from the player's install. The runtime must read BSA, ESM, MP3, WAV and BIK directly. A converter that runs without the editor is only needed for these, not for art.
- **Leak gate (§1.2).** It is a hard release blocker.

---

## 5. Modern gameplay: one Remastered ruleset

**Decision.** There is no Classic mode; players who want the original rules can play the original game. That frees us to design our own mechanics. We only need to match the original where quests, scripts and dialogue depend on it: stats used in conditions, faction ranks, disposition, journal indices and script functions.

**Combat**
- No hidden to-hit dice roll: hits always connect, and skill scales damage, stagger and stamina cost.
- Active block, dodge or step, hit reactions and better feedback.
- Physical projectiles.
- Lock-on for gamepad.
- Spells are cast directly while a weapon is drawn.

**Character progression**
- All skills count toward levels (major 1.5, minor 1.25, other 1). Level-up on rest: choose three attributes, with the
  original's multipliers from the skills raised.
- A small perk at each skill milestone.
- Classes, races and birthsigns are kept and rebalanced.

**Navigation**
- Journal quest markers (default on, can be turned off), a compass and a quest log grouped by quest.
- Where the original expects the player to ask around, the marker is a search area, not the exact spot.
- The original written directions are still in the dialogue.

**Interface**
- Controller-first UI with a radial quick menu, favourites and hotkeys.
- Inventory sorting, filters, compare tooltips and weight/value columns.
- UI scaling, subtitles and colourblind options.

**Interaction**
- Physics objects, free item placement in your own houses, and stealth based on light and noise.
- Lockpicking and persuasion get light, skill-driven interactions.

**Convenience**
- Autosaves, quick save/load, a far view distance, and seamless exteriors.

**Balance pass**
- Fix the well-known exploits: alchemy and enchanting loops, and the leveling formula.
- Rebalance item and spell data in a **data layer** that sits on top of the masters, implemented as our own ESP-style patch.

**Modding**
- Load `.esp`/`.esm` files in a load order, with extended script functions and asset override folders.

---

## 6. Phased roadmap

Each phase ends in something playable or testable. The art pipeline (A-track) runs in parallel with the engine (E-track) from P1.

| Phase | Goal | Exit criteria |
|---|---|---|
| **P0 Foundation** | Toolchain and process | UE5 (latest stable) and VS2022 installed. Git repo with LFS. Project skeleton and `spec/` folder with the clean-room provenance template. CI runs headless tests for `AshFormats`. |
| **P1 Formats** | Read everything | BSA, ESM and NIF readers. Record counts match §2 exactly. Every NIF in all three BSAs parses without unknown blocks. Asset viewer. **A:** asset ledger and the leak-gate fingerprinting tool. |
| **P2 World** | Walk Vvardenfell | Terrain, statics, lights and water for all exteriors. Interiors through doors. Character controller. Day/night and weather. **A:** art bible v1, and the S1–S3 pipeline proven on one texture class. |
| **P3 Living world** | NPCs and creatures stand, animate and wander | New skeleton and body base. Body assembly and equipment. Animation with text-key notifies. AI wander and travel, and activation. |
| **P4 Core RPG** | Talk, trade, read and run scripts | Dialogue with full condition evaluation, journal, barter, the MWScript compiler + VM, inventory and chargen. |
| **P5 Danger** | Fight and cast | Remastered combat, the magic system, combat AI, crime and stealth, death and loot. |
| **P6 Vertical slice** | One region, fully remastered and reviewed | The opening sequence through the first town and quest hub. **A:** 100% of the slice's assets approved. Gameplay is Remastered. |
| **P7 Completeness** | Main quest, Tribunal and Bloodmoon completable | Script function coverage reaches 100% of the functions used by all three masters. Automated quest-completion test runs. |
| **P8 Remaster at scale** | Every referenced asset approved | Ledger at 100%. Leak gate passes on a full package. Performance targets met. |
| **P9 Polish** | Balance, accessibility, saves and mods | |

The critical path on the engine side runs through P1 → P4: the MWScript VM and dialogue conditions. On the art side it is characters (heads, bodies, armour refits), which are both the most visible assets and the hardest to generate well.

### 6.1 Road to playable (written 2026-12-23)

**Update, 28 Dec 2026:** the main quest, Tribunal and Bloodmoon each play from start to end in automatic tests, which jump between places; no person has played them through yet. The title screen, options, autosaves, quest markers, 3D map, new inventory and approved solid shapes are in. The table below is corrected where that changes it; the rest of it is still the audit of 25 December. What comes next is in 6.3.

**Status (audited 2026-12-25):** every milestone below has its core in place, but none is finished to the letter. The whole exterior world streams (checked by jumping to Balmora and Vivec) and records and assets are read from the player's install at run time. Row-by-row status is in [docs/features.md](docs/features.md).

| Milestone | State | Main gaps against its scope and exit test |
|---|---|---|
| M1 Scripts | Core done | Some functions still read 0 (werewolf, video, resist) |
| M2 Talk | Core done | Disease and vampire conditions; no topic index or clickable links |
| M3 Items | Core done | Wear is per item type, not per item |
| M4 Character | Mostly done | No custom class; no perks (§5) |
| M5 Fight | Mostly done | No knockout, sneak attacks or difficulty; animation is thin |
| M6 Magic | Mostly done | Detect, reflect, absorb, disintegrate, demoralize, command; diseases |
| M7 Whole world | Mostly done | The walk to Balmora has not been played; NPC schedules and greetings |
| M8 Save and finish | Mostly done | All three main quests tested by script, not played by a person; the werewolf side of Bloodmoon, Raven Rock and strongholds untested; videos not shown; saves by character unfinished (D124) |

**Not started from §5:** perks, radial menu, lock-on, physics objects and house placement, light-and-noise stealth, balance pass, mod load order.

**Goal of this road:** the original game playable start to finish with its own scripts, dialogue and quest logic, on original assets, before the remaster pass. Gameplay rules follow §5 where quests do not depend on the original numbers.

**Sizes** are rough, in working sessions like the ones so far (one session ≈ a day of build-and-test). They assume the clean-room process and the spec-first documentation keep going as they have.

| # | Milestone | Scope | Exit test | Size |
|---|---|---|---|---|
| M1 | **Scripts run** | SCPT source parsing into our own bytecode (from the source text the masters carry), VM with variables, globals, `if`/`while`, timers, local and global scripts, `startscript`/`stopscript`, the commonest ~60 functions (position, enable/disable, journal, item counts, messages) | Every script in the three masters compiles; Seyda Neen scripts run without unknown functions | 6–10 |
| M2 | **Talk** | INFO/DIAL loading, full condition evaluation (function/variable filters), topic list, greetings, disposition, dialogue results run through the VM, journal entries and indices, basic dialogue UI | The opening sequence (prison ship → Census Office → Fargoth's ring) plays through by dialogue and scripts | 6–8 |
| M3 | **Items** | Item records, containers, inventory, equipping (reusing body-part assembly), pick up and drop, barter, gold, weight, leveled items | Buy and sell at Arrille's; equip armour and see it on the player | 5–7 |
| M4 | **Character** | Attributes, skills, races, classes, birthsigns, chargen screens in the census sequence, skill use and level-up (§5 rules) | Chargen completes inside the Census Office and stats feed dialogue conditions | 4–6 |
| M5 | **Fight** | Melee and ranged combat (§5 rules), health, fatigue, death, loot, hit reactions, combat AI, crime, bounty and guards | Kill a mudcrab; get arrested in Seyda Neen and pay the fine | 7–10 |
| M6 | **Magic** | Spell, enchantment and potion records, the ~140 magic effects, casting, scrolls, alchemy, enchanting, restoration of the commonest effects first | Cast Firebite and Water Walking; the effects used by the main quest all work | 8–12 |
| M7 | **The whole world** | Streaming all exterior cells, loading interiors on demand, pathfinding (grid-based AI travel, escort, follow), AI packages, NPC schedules, travel services (silt striders, boats, guild guides, Mark/Recall) | Walk Seyda Neen to Balmora; take a silt strider to Vivec | 8–12 |
| M8 | **Save and finish** | Save and load (world deltas, actors, scripts, journal), main menu, settings, loading screens, the remaining script functions, Tribunal and Bloodmoon mechanics | Main quest completable; automated quest checks pass for the main quest | 10–15 |

**Total:** roughly 55–80 sessions to a quest-compatible playable build, before any art remastering. It can be shortened by running independent milestones in parallel sessions (M3 and M4, or M5 and M6, touch different code), with one session integrating.

**What you do along the way:** play each milestone's exit test, report what feels wrong, approve decisions where the original's rules and §5 conflict, and (from P6) review art.

**Order:** M1 first, because dialogue results, item scripts and quests all run through the VM. M2 next, since it is the gate to every quest. M3–M6 can then go in any order; M7 and M8 close it out.


---

### 6.2 A livelier world (from the owner's requests, 28 Dec 2026)

New features of ours, planned as pieces of their own and no longer kept as defects. Each is an option where it changes how the game plays.

| Item | What | Needs first |
|---|---|---|
| Grass, clutter and embellishments (was D25) | Ground plants and small things by region and land texture, thinned out with distance. **Belongs to the reimagined art project** (the owner, 28 Dec), which decides what grows where | A way for packs to add scattered things, which the engine side builds; its format is to be agreed first |
| More enemies, more townspeople ([specification](docs/plugin-lively-world.md)) | A livelier world, as **a plugin of its own**: it changes how the game plays, not how it looks, so it is switched on and off apart from the art | To settle: what a plugin of ours may contain (our own data, never the original's); a limit on how many are awake at once; quest places and scripts that count people left alone |
| More critters (was D24) | Harmless creatures and insects by region, time and weather | New models or the game's own small creatures; a limit on their number |
| Mounts (was D80) | Riding a guar, kagouti or kwama; no horses | A seat and riding clips; how it fits with silt striders and boats |
| Hanging signs that swing (was D44) | All hanging signs move a little in the wind. Signs the game's scripts turn already do | A rule that finds every such sign |

## 7. Testing strategy

- **Format oracles.** Parse every file, round-trip records byte-for-byte where possible, and check counts against §2.
- **Black-box behaviour tests.** Black-box observation is now needed only where quests depend on it: script semantics, dialogue filtering and journal/faction state. Run the original game, record outcomes, and turn them into data-driven tests.
- **Script coverage report.** List every opcode and function used by the 1,230 scripts, and track which ones are implemented.
- **Automated playthrough bots** for quest chains.
- **Leak gate in CI** on every package build.

---

## 8. Decisions

**Resolved (2026-12-23)**
- **Distribution:** a private build. Any future public release ships no original assets, enforced by the ownership check and the leak gate (§1.2).
- **Art:** reinterpretation is allowed. All art is AI-remastered and human-reviewed.
- **Rules:** Remastered only. There is no Classic mode.

- **Platforms:** Windows, macOS and Linux.
  - All format and data code (`AshFormats`) is portable C++20 with no Unreal or OS dependency.
  - The Mac mini doubles as the macOS build and test machine (Metal, Apple Silicon).
  - Linux is tested via Vulkan builds.
- **Development:** Claude, on the current subscription.
- **Review:** done by you. To keep about 15k assets manageable:
  - Review order comes from the world database's reference counts, so the most-seen assets come first.
  - Kits and sets are reviewed as batches.
  - Auto-QA (S2) filters out obvious failures before anything reaches you.
- **Asset work:** local first, on the three machines below.

### 8.1 Hardware roles

| Machine | Specs | Role |
|---|---|---|
| **Dev PC (this one)** | Ryzen 7 5800XT 8c/16t, 64 GB, RX 7800 XT 16 GB | Main dev machine: UE editor, C++ builds, importer, review tool. Also texture AI jobs with Vulkan-based upscalers, which run well on AMD. PyTorch on AMD under Windows (ROCm/WSL) is patchy, so test it early before relying on it. |
| **Mac mini** | M4 Pro, 24 GB unified memory | macOS build and test. Second AI box (PyTorch MPS / MLX) for diffusion texture work and material map generation. 24 GB limits the biggest models. |
| **Threadripper workstation** | 32c/64t, 8 GB GPU | CPU farm: batch mesh processing (headless Blender: retopology, UV, LOD), texture compression, the leak-gate fingerprinting, and the shared Unreal derived-data cache and build agent. Too little VRAM for big generative models. |

**Gap: 3D generation models.** The strongest image/mesh-to-3D models typically want 24 GB or more of VRAM, more than any machine here has.
- Options: smaller or quantised models on the 16 GB card, the Mac's unified memory (slower), or renting a cloud GPU by the hour just for mesh-generation batches.
- Decide this at P2 when we pilot the pipeline. Textures, which are most of the volume, are fine locally.

**Still open**
1. **Cloud GPU rental** for 3D generation batches: decide at the P2 pilot.

### 6.3 Next work, in order (from the owner's play-through, 28 Dec 2026, evening)

**29 Dec:** rows 1 to 8 are done and wait for the owner's eye; row 9 is sketched and waits for a yes; row 10 is open. After it: the twenty items of [docs/audit-2026-12-29.md](docs/audit-2026-12-29.md), section 4.

Each item is in [docs/defects.md](docs/defects.md) by its number, with what is known. The owner's words: the map is "amazing" and "an incredible start".

| # | What | Defects |
|---|---|---|
| 1 | A new game starts afresh, on the floor, asking for the name once; both causes are found | D110 |
| 2 | Saves by character: finish the test on branch `save-groups`, then merge. Until then a new character writes over the old one's autosaves | D124 |
| 3 | Quests that finish twice or too early: the Blades trainers first, then a review of all ends, leaving alone what is unclear | D112 |
| 4 | The guard on the ship's ramp; the name of the night creature; cliff racers proven to fly | D111, D113, D33 |
| 5 | Map: a quest without a marker stays chosen; the chosen quest's marker in light blue or yellow; choosing a quest by its marker | D114, D115 |
| 6 | Map: only explored land is shown; the 3D buildings appear sooner | D116, D117 |
| 7 | By eye, with pictures for the owner: nights lighter, lanterns and mushrooms reaching less far, flames a little smaller, walking a little slower | D118, D119, D120, D121 |
| 8 | Inventory: drop, X on a controller. X takes everything while a container is open, so only without one | D122 |
| 9 | Magic menu and character sheet: a sketch for approval first | D123 |
| 10 | Slow stretches of 38 to 45 frames a second outdoors in the same play-through. Other programs were using the processor too: measure again alone | D19, D83 (closed) |

---

## 9. Immediate next steps

The first steps written here (tools, repository, format readers) are long done. The next work is, in this order:

1. The owner's play-through of 28 December: the table in 6.3, from the top.
2. Gaps in the original game: wear per item, spell visuals, moons and stars, clickable topics.
3. Mods: plugin load order.
4. What is left of the expansions: the werewolf side, Raven Rock, videos.
5. New features from section 5: perks, lock-on, quick menu.

Waiting for the owner: whether to merge the livelier world (6.2, built on its own branch, switched off by default), and approval of the solid shapes of new art, model by model.

### How we'll split the work

Separate agents and sessions map well onto this project:
- **Spec writers:** clean-room observation, with no implementation.
- **Implementers:** work only from `spec/`.
- **Pipeline/tools:** the ledger, the leak gate and the AI batch jobs.
- **UE gameplay:** the runtime modules.

Keeping spec writers and implementers apart is also our clean-room wall.
