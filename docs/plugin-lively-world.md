# The lively world plugin: handoff and specification (draft 2, 28 December 2026)

Status: stages 1 and 2 are built (enemies in the wilds of the Bitter Coast); townspeople are not. What is marked **decided** comes from the owner; the rest
is a proposal, to be improved by whoever builds it. What only the owner can settle is at the end.

## What the owner asked for
> "I also wanted the world to be more lively with more enemies, and potentially more NPCs in towns. Maybe that should be done as its own plugin?"

- **Decided:** a plugin of its own, apart from the art. It changes how the game plays, so it has its own switch.
- **Decided:** more enemies. **"Potentially":** more townspeople, so enemies come first.
- Not part of this: grass and clutter (the art project), harmless critters and mounts (PLAN.md §6.2).

## Rules that always apply
1. **Clean room.** No OpenMW source, no decompiling of the original programs. Public knowledge and the game's own data are fine.
2. **No original data in the plugin.** It names things in the player's own files by their id (a creature, a race, a
   head, a shirt), and never contains copies of records, text, models or sounds. It must be fit to give away one day.
3. **The original files are never changed**, nor are records in memory: the plugin only adds.
4. **Quests come first.** Nobody added may block a quest, answer for a quest person, or be counted by a script.
5. Everything new can be switched off, and is reachable with an Xbox controller.
6. Tests of core play come with each change, and `docs/work-log.md` says what, why, who decided, sources, and what was not checked.

## The three kinds of add-on

| | Classic mod | Art pack | Ashlands plugin (this) |
|---|---|---|---|
| Changes | Records, scripts, places | Looks only | Adds living things by rules |
| Format | `.esp`/`.esm` | `pack.json`, DDS, glTF | `plugin.json` |
| Where | (loading from a list is not built yet) | `Data Files/Ashlands/Packs/<id>/` | `Data Files/Ashlands/Plugins/<id>/` |

Why not an `.esp`: the game does not load mods from a list yet, an `.esp` places one thing at a time instead of by rule,
and it could not follow time, weather or a limit on numbers.

## Format
The `enemies` part is what the game reads today. `townspeople` is a proposal: the game says it leaves them out.
```json
{
  "format": 1,
  "id": "ashlands-lively-world",
  "name": "A livelier world",
  "version": "0.1.0",
  "enemies": [
    { "id": "example-wilds",
      "regions": ["<region id>"],
      "list": "<levelled creature list id>",
      "perCell": [0, 2], "group": [1, 3],
      "hours": [20, 6], "weather": ["any"],
      "clear": { "doors": 40, "towns": 80, "people": 25, "player": 60, "quests": 50 },
      "returnsAfterDays": 3 }
  ],
  "townspeople": [
    { "id": "example-labourers",
      "places": ["<cell or town name>"],
      "count": [2, 5],
      "looks": { "races": ["<race id>"], "clothes": [["<item id>", "<item id>"]] },
      "names": ["<our own names>"],
      "says": ["<our own lines>"],
      "does": "wander", "hours": [7, 20] }
  ]
}
```
Distances are in metres, hours from 0 to 24 (a range may pass midnight), ranges are `[least, most]`.

| Field | Meaning |
|---|---|
| `list` | A levelled list of the game, rolled for the player's level, so strength fits. Its own chance of nobody is not used: `perCell` has said already how many come. Or `creatures`: ids, or `[id, share]` |
| `perCell`, `group` | How many groups a wild cell gets for each share, and how many in one; at most 8 each. "Some" is one share, "many" two |
| `clear` | Metres kept from doors, towns (cells with a name), placed people, creatures and creature lists, the player as they appear, and quest places. Many wild cells hold 5 to 20 lists, so a wide `people` leaves no room |
| `returnsAfterDays` | Days after the last death in a group when another group takes its place; three, as for the game's own |
| `looks` | Which races, heads, hair and clothes may be mixed. Only ids of the player's own game |
| `names`, `says` | Written by us. Never quoted from the game |
| `does` | `wander` first; later `work`, `sit`, `travel` |

An unknown field, region or id skips that entry and says so in the log; the rest still loads.

**Where:** `Data Files/Ashlands/Plugins/<id>/plugin.json`; the one that comes with the game is in `Ashlands/Content/Ashlands/Plugins/`. `-AshPlugins=<folder>` adds
another folder, whose plugins come first. Check a plugin with `livelycheck <Data Files> <plugin.json> [quest-targets.json]`: it says what is
wrong and how many it would add, beside what the game has there.

## How they behave
- **Where they stand:** on open ground found from the land itself, and on path points where a cell has any. (Draft 1 used path points alone, but of the wild
  cells around Seyda Neen hardly one has any.) Not in water, steeper than about 25 degrees, under or in anything solid, or in sight of the player.
- **The same place, the same people:** what is rolled is remembered in the save, not rolled anew at each visit.
- **Townspeople** can be greeted and answer with a line of ours. They sell nothing, teach nothing, know no topics, are not
  members of a faction that matters, and carry nothing worth stealing. Attacking one is a crime like any other.
- **Enemies** give the usual loot and skill. More of them means more gold and faster levelling: measure it, and say so.
- **A limit** of 24 added beings awake at once (`ash.LivelyMost`), nearest first.

## Quests and scripts
- Every added being is marked by its reference key, `lively:<plugin>:<x>,<y>#<number>#<creature>` (`UAshReferenceComponent::IsAdded`).
- They are not in the list scripts search by id, so no script can name, move, count or measure to one.
- Their deaths are not added to the count behind `GetDeadCount`, the dialogue conditions and our quest targets.
- Creatures with a script of their own are never added, nor essential ones. That leaves out all diseased and blighted animals of the lists.
- Nothing is added indoors, before character creation is done, or within 50 m of an outdoor place that `quest-targets.json` points at.
- They do not follow through doors, as the game's own enemies do.

## Saves
- What a cell came up with is kept beside the rolls of the game's own levelled lists (`Rolls`), and wounds, deaths and bodies by reference key, like anyone's.
  The save format did not have to change.
- Plugin switched off or gone: its beings are left out on loading, without an error, and nothing of theirs stays behind.
  Things the player took from them stay with the player.
- Plugin switched on in an old save: beings appear in the cells around, out of sight and 60 m off. Which places were visited lately is not known.
- An older save without any of this must load as before.

## Where to look in the code
Runtime is `Ashlands/Plugins/AshImport/Source/AshRuntime/` (`Private/`, `Public/`).

| What | Where |
|---|---|
| Placing a cell's people and creatures; rolling levelled lists and remembering them | `Private/AshCells.cpp` (about 94–110 and 580–660) |
| Outdoor cells coming and going | `Private/AshWorld.cpp`, `Private/AshExterior.cpp` |
| Bodies from a race, head, hair and clothes | `Private/AshActors.cpp` |
| Walking about, turning, travelling | `Private/AshWanderComponent.cpp`, `Private/AshNav.cpp` |
| Fighting, dying, coming back after three days | `Private/AshCombatComponent.cpp` |
| Greetings | `Private/AshChatter.cpp`, `Private/AshDialogue.cpp` |
| Reading a manifest and a folder of add-ons (a good example to follow) | `Private/AshPacks.cpp`, `Source/AshFormats/src/pack/Pack.cpp` |
| Options menu rows | `Private/AshSave.cpp` (search "Row(1"), `Private/AshOptions.cpp` |
| Saves | `Private/AshSave.cpp` |

Rules without Unreal in them (reading `plugin.json`, choosing what goes where) belong in `Source/AshFormats`, with tests.
Each new `.cpp` there needs a small wrapper `Ashlands/Plugins/AshImport/Source/AshFormats/Private/Ash_<Name>.cpp`.

## Working here
- Build: `bash tools/turn.sh build bash tools/build.sh`. Everything that builds or starts a game goes through `tools/turn.sh`,
  because several sessions share this computer. Only stop programs you started.
- Tests: `docs/testing.md`; cases are `tests/cases/*.txt`, run by `tools/regress.ps1` (`-Quick`, `-Only <regex>`).
- `Ash.Speed <seconds> <name>` logs frame times and `Ash.Tally` counts what is in the world. `Ash.Slow` sets when the log
  notes a slow stretch.
- Never commit `Ashlands/Config/DefaultEngine.ini` or `.claude/`. Never push. Work on a branch; do not merge to `main` without the owner or the main session.

## Stages
1. **Done.** **Format and rules.** Reading `plugin.json`, choosing places from path points, with tests without Unreal. No game change.
2. **Built, for the owner to play.** **Enemies in one region**, the wilds around Seyda Neen, with the option, the saves and the quest safeguards. Measure frame times and
   how much more gold and skill an hour of play gives. The owner plays it before it goes further.
3. **Enemies everywhere**, tuned by region.
4. **Townspeople in one town**, Balmora, then the others.

Stage 2 is done when: the cases pass with the plugin on and off; a save made with it loads without it; added deaths are not
counted by scripts; Seyda Neen and the road to Balmora lose no more than about 2 ms a frame; and a picture has been looked at.

**Measured, 28 December 2026** (1600 x 900, clear noon, virtual shadows off, "many", `tools/lively-pace.ps1`): Seyda Neen 1.1 ms a frame more, the
way to Balmora 1.4, the open wilds with all 24 awake 1.9, so the limit of 24 should not be raised. Rolling a cell takes 1 to 2 ms, one a frame.
**Calculated from the data, not played:** over the Bitter Coast "some" adds about a third to a half more creatures than the game has, "many" about
60 to 90% more. They carry no gold, and all their goods together are worth about 300 on "some". Fighting them all would bring roughly a third to a
half more practice on "some". Gold and skill for an hour of play are not measured.

## For the owner to settle
1. How many more enemies: a little, clearly more, or a choice in the options? Proposal: a choice of off, some and many, with "some" to begin with.
2. On or off when the game is first installed? Proposal: off until it has been played and liked.
3. Do townspeople only greet, or also gossip about the place? Proposal: greet first.
