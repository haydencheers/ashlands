# How this engine is built, and how it came to be

> **Written afterwards.** These notes were put together on 28 December 2026 by an AI agent. It read the git history
> from the first commit to `6b1c4b8` (208 commits, 23 to 28 December), the project's documents, and, where those did
> not give a reason, the main development session log. They are a reconstruction, not a diary kept at the time.
> Commit times are local (UTC+11). They are an engineering record, not legal advice or a legal conclusion.

Companion documents: [decisions.md](decisions.md) (what was decided and why) and [provenance.md](provenance.md)
(where each rule came from, and what cannot be shown).

## 1. Purpose and scope

Project Ashlands is an engine for *The Elder Scrolls III: Morrowind*, Tribunal and Bloodmoon in Unreal Engine 5.9.
It reads the player's own copy of the game and builds places, people, scripts and quests from it while it runs. No
original asset is meant to be in the repository or in a release.

- **What it is:** original code, developed under a clean-room rule ([PLAN.md](../PLAN.md) §1.1), with one modernised
  ruleset instead of a copy of the original's combat and progression (PLAN.md §5).
- **What it is not yet:** finished. The main quest has not been played through ([completion.md](completion.md), W1),
  and [defects.md](defects.md) lists 87 items, most of them open.
- **Who wrote it:** the owner set the direction, made the decisions and play-tested. AI models wrote the code and
  documents. Almost every commit has a "Co-Authored-By" line naming a Claude model.

## 2. The parts

```mermaid
flowchart TD
    subgraph Player["The player's install (read only)"]
        ESM["ESM: records, scripts, dialogue"]
        BSA["BSA and loose files: models, textures, sounds"]
    end
    subgraph Lib["AshFormats: portable C++20, no Unreal"]
        OWN["Ownership check and file system"]
        DB["Record database"]
        READ["NIF, KF, DDS, TGA, WAV readers"]
        RULES["Rules: scripts, dialogue, combat, magic, social, items, paths, quests"]
    end
    subgraph RT["AshRuntime: Unreal module"]
        BUILD["Builders: cells, terrain, meshes, actors, sound"]
        SUB["Game systems: scripts, dialogue, combat, magic, services, map"]
        UI["Windows and HUD"]
        SAVE["Saves: changes only"]
    end
    OVER["Our quest overlays (IDs only)"]
    ESM --> OWN
    BSA --> OWN
    OWN --> DB
    OWN --> READ
    DB --> BUILD
    READ --> BUILD
    DB --> RULES
    RULES --> SUB
    BUILD --> SUB
    OVER --> SUB
    SUB --> UI
    SUB <--> SAVE
```

### 2.1 Format and rules library (`Source/AshFormats`)

Plain C++20 with no Unreal dependency, so it can be tested from the command line. Unreal compiles the same source files
through one-line wrappers in `Ashlands/Plugins/AshImport/Source/AshFormats`.

It holds two kinds of code:

- **Readers** for ESM, BSA, NIF, KF, DDS, TGA and WAV. The facts are in [spec/](../spec/README.md).
- **Rules** that need no engine: the script compiler and virtual machine, dialogue selection, characters, combat,
  crime, magic, alchemy, prices, persuasion, items, path grids and quest targets.

Small tools (`esmdump`, `nifsurvey`, `dialsurvey`) print and count what is in the data. Most of the evidence in `spec/`
comes from them.

### 2.2 Unreal runtime (`AshRuntime`)

Turns the library's results into a running game. Most systems are Unreal *subsystems* that outlive a level change:
`UAshDataSubsystem`, `UAshAssetSubsystem`, `UAshScriptSubsystem`, `UAshDialogueSubsystem`, `UAshCombatSubsystem`,
`UAshMagicSubsystem`, `UAshServicesSubsystem`, `UAshMapSubsystem`, `UAshSaveSubsystem` and others.

A small editor module (`AshImportEditor`) writes our own master materials. They contain no original data.

### 2.3 From the player's files to the screen

1. The ownership check compares the masters and archives with known SHA-256 hashes. If they do not match, the game
   stops ([spec/vfs.md](../spec/vfs.md) §5).
2. The file system answers every lookup from read-only layers.
3. The record database loads the three masters in order.
4. When a place is needed, its records are read. Each model and texture is built in memory on first use.
5. Scripts, dialogue and the other systems then act on those objects.

[architecture.md](architecture.md) sets the rules for this part, so they are not repeated here.

### 2.4 Cells and streaming

- **Outdoors:** cells near the player are built from records and removed when far away (`AshCells`, `AshWorld`,
  `AshTerrain`). Sea, sky, distant land and distant buildings are built once (`AshExterior`).
- **Indoors:** an interior is an empty map, filled from the cell's records before the player appears.
- Design notes: [importer.md](importer.md) §7, §9.4 and §10. That file describes the removed converter, but its
  decisions about the data still apply.

### 2.5 Actors and animation

People are assembled from body parts, clothing and armour on a shared skeleton. Skinned meshes are written straight into
Unreal's render data. Clips are sampled from the original keyframe files by our own code, and text keys in those files
time hits and sounds. See [spec/nif.md](../spec/nif.md) §11–12 and `AshActors`.

One clip plays on the whole body. There is no layering of legs and arms yet.

### 2.6 Scripts

The original scripts are shipped as source text. We parse that text, compile it to our own bytecode and run it in our own
virtual machine. The original compiled bytecode is deliberately never decoded ([spec/scripts.md](../spec/scripts.md),
[spec/script-runtime.md](../spec/script-runtime.md)). The library knows the language. The Unreal side supplies what
each function does (`AshScripts`, `AshWorldFunctions`, `AshMoreFunctions`).

### 2.7 Dialogue and quests

The library merges the three masters' topics, picks the first response whose conditions pass, finds topic links and fills
in names ([spec/dialogue.md](../spec/dialogue.md)). The runtime supplies the game state and runs the result scripts.

Where a quest leads, and when one without an ending is over, comes from a file of ours, `quest-targets.json`, which mods can
add to ([quest-targets.md](quest-targets.md)). It holds IDs only, and the game's own scripts never see it. `AshQuests` keeps
what was done and finds where the targets stand now; `AshMap` draws them. An entry no file covers gets a guess, worked out
from journal calls in the data.

### 2.8 Combat and magic

These are mostly our own rules: hits always connect, blocking is active, and spells do not fail. The rules are in
[spec/rules.md](../spec/rules.md) and the numbers often come from the game's own settings (GMST records).

### 2.9 Saves

Our own format (`AshSave`). A save holds only what changed since a new game: position, clock, script variables, journal,
inventories, character, crime and changed objects. It holds no original data. The format version is 19 at `6b1c4b8`.

### 2.10 Interface

Our own windows, written with Unreal's Slate: conversation, journal, inventory, lists, map, options and title screen.
Menus work with a controller (`e5cc18b`), except typing a name.

### 2.11 Testing

- **Format and rule tests:** 172 at `6b1c4b8`, in `Source/AshFormats/tests`. Many check every record or file in the
  player's data, not a sample.
- **Game scenarios:** console commands and expected log lines in `tests/scenarios`.
- **Sweeps:** searches over all the data for likely faults.
- See [testing.md](testing.md). Looks, sound and feel still need a person. There is no automatic build server.

## 3. The story, in phases

### Phase 1: read the files, show a town (23 December, `afab810` to `9cf9cdf`)

The project started that afternoon with a survey of the installed files and a plan. Work before the first commit is
known only from the session log and that commit's contents: `afab810` (16:51) arrived whole, with the ESM, BSA and NIF
readers, the first specs, 36 tests and an Unreal importer.

The importer turned original files into Unreal assets in the editor. The same evening brought:

- people and creatures (`54d215c`), animation (`fe14e1a`) and walking (`c36d608`);
- interiors, doors and a player (`64cbc74`, `2f0af7e`);
- the clock, day and night (`189c37e`), swimming (`d6823f0`) and regional weather (`9cf9cdf`).

`704f864` then set out eight milestones to a playable game.

### Phase 2: the whole world, scripts and talk (23 to 24 December, `568a49d` to `433a83e`)

- The exterior became a streamed world (`1e51313`) with distant land (`0aaca89`) and distant buildings (`1b49da1`).
- Four jobs were done by helper agents on their own branches and merged: the script parser (`a008d49`), dialogue
  records (`cef1d6a`), the script compiler and virtual machine (`c72a2ea`) and the dialogue session (`59c8357`).
- Original scripts ran in the game at `0beb8b9`, and conversations at `88548c2`.

### Phase 3: the opening plays through (24 December, `cf7d56d` to `a1f241c`)

- Items and containers (`9554ad1`, `4a4236f`), character creation (`7446451`, `c561c55`), and books (`579e0f8`). The
  message for `579e0f8` says the opening was checked from prison ship to Seyda Neen.
- Combat and crime rules (`3ce21c4`), then fights, guards and arrest in the game (`a1f241c`, 14:52).

These 53 commits were made **before** any agent on this project is recorded as reading OpenMW's source.

### Phase 4: new asset rules, and the converter goes (24 to 25 December, `adfc3cc` to `44b6b3c`)

At `adfc3cc` the owner ruled that original assets may be parsed but never converted into the project. The same commit
records a one-off exception that let a throwaway agent list features from OpenMW's source
([provenance.md](provenance.md) §4).

The game was then moved to run-time building, one step at a time:

| Step | Commit |
|---|---|
| File system and ownership check | `53862ed` |
| Textures, materials and static meshes | `bf83c7b` |
| Exterior cells | `c3778af` |
| People and creatures | `5d8b5cb` |
| Interiors | `f9656f3` |
| Sky, sea and distant land | `1326519` |
| Sounds and voices | `27880e6` |
| Run-time building becomes the default | `49951f4` |
| Converter removed | `31f20ec` |
| First-person arms from the player's files | `44b6b3c` |

Saved games (`2bc6b2d`) and music (`e215407`) arrived in the same period.

### Phase 5: the rest of a role-playing game (25 December, `aca0232` to `8d71ae7`)

25 December was the busiest day: 109 commits across phases 4 to 7. In this phase:

- social rules and services (`aca0232`, `3b3c348`), and magic (`9ebcdb1`, `ff54a18`);
- path finding (`cc84aec`, `d3dc714`), ranged combat and blocking (`6e7e021`), theft and sneaking (`465527c`);
- map and quest markers (`4088391`, `db34461`, `fc48fdb`);
- locks, alchemy, wear, controller support and options (`7995098`, `fc096cb`, `54562f7`, `e5cc18b`, `59f6621`);
- the level-up screen (`fe16525`), and spellmaking and enchanting (`40428eb`);
- an audit of the plan against our own code (`fec74c6`), then many of the gaps it found.

Much of this was marked "unchecked": built and compiled, but not tried in play.

### Phase 6: two more audits and their fixes (25 December, `b0daa7a` to `216a7f1`)

- `b0daa7a` added a 117-item gap list ([audit-2026-12.md](audit-2026-12.md)). About thirty commits then worked through
  it, naming items by number, for example `c47a14f` (item scripts) and `017edc8` (werewolves).
- `0c224f4` added a second list, mainly of script functions, and `216a7f1` added the missing functions.

Both audits involved throwaway agents with access to OpenMW. See [provenance.md](provenance.md) §4 for what crossed over.

### Phase 7: play-testing leads (25 to 27 December, `ea1e160` to `45312d9`)

The owner's play-testing now set the work:

- `791dfc4` started a list of reports.
- Quest names, following and completion were reworked (`6639c67`, `5ea286d`, `fbb7b9e`, `79ad39d`).
- The Arkngthand ramp was traced from a wrong theory to its real cause (`83d0a61` to `a0abadf`;
  [decisions.md](decisions.md), D-27).
- `dc6fa80` added the defect register, the scenario runner and the sweeps.
- The last commits of 27 December are reports and plans, including the request for these notes (`719cf9c`, `45312d9`).

On 28 December, `6b1c4b8` added a draft contract for mods and art packs ([packs-and-mods.md](packs-and-mods.md)). It
describes things that are not built.

## 4. Where existing documents are out of date

**[architecture.md](architecture.md)** is right about the asset rules, but:

- §3.2–3.3: the **cache was never built**. It was deferred (§6 step 7). Only the folder and the remembered hashes exist.
- §3.4: the `-AshCacheOnly` check does not exist in the code.
- §4 and §5: **remaster archives are not built.** The leak gate was built on 28 December 2026 ([leak-gate.md](leak-gate.md)) and guards packs; game releases have no packaging step yet.
- §2 and §8: only the base-game layers exist. Mods and plugins do not load.
- §6 step 4 still names `-AshImportedCells`, removed in `31f20ec`. Step 6 (sound) is not marked done, but `27880e6` did it.
- §7 describes one OpenMW exception for one purpose. Three agents were sent, and one also ran OpenMW.
- It does not cover scripts, dialogue, combat, saves or the interface. Section 2 above is the current overview.

**Others**

- [PLAN.md](../PLAN.md) §3 still shows the offline importer (marked superseded in §3.1). §1.2 and §7 describe leak checks
  in a build pipeline that does not exist. §6.1's status table predates the later fixes.
- [plan-playtest.md](plan-playtest.md) says one earlier agent read OpenMW's source for a feature list only. There were
  three audits.
- [features.md](features.md) was last re-audited at `b50616d`; many rows marked missing have since been built.
- [spec/rules.md](../spec/rules.md) §3 says item condition is not considered; wear was added later in `54562f7`.
- [spec/scripts.md](../spec/scripts.md) §6 and §8, and script-runtime.md §5.2, treat `GetStat` as unknown. `216a7f1` made
  it a known function and changed the tests. The function table has also grown well past the 258 names listed there.
- [spec/README.md](../spec/README.md) leaves `vfs.md` out of its index.
