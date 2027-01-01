# Testing

**Standing rule:** try to test core gameplay as it is built or fixed: quests, dialogue, combat, magic, items, trade,
saving and loading. Use a format test for rules in `Source/AshFormats`, and a scenario for anything that needs the
running game. Not everything can be tested; where it cannot, say so.

Build the game first, then:

```powershell
.\tools\regress.ps1 -Quick   # format tests and the quick game cases: on every change
.\tools\regress.ps1          # format tests, every game case and scenario
.\tools\regress.ps1 -Sweeps  # also the sweeps over all the data
.\tools\regress.ps1 -Only trade   # just what matches, by case, scenario or file name
.\tools\regress.ps1 -Mods <folder>  # quests of large plugins (tests\plugin-quests) with the plugins in that folder, and nothing else
.\tools\regress.ps1 -Window  # with a window and sound, in real time, to compare
.\tools\regress.ps1 -Watch   # the play test, to look at: a larger window, and a picture of every stage in build\regress\shots
.\tools\regress.ps1 -Extra "-AshLively=2"   # more arguments for the game: here every case with many added enemies
```

On Linux the same run is `tools/regress.py`, with `--quick`, `--sweeps`, `--only trade`, `--window`, `--watch` and `--extra="-AshLively=2"`; `--games 4` sets how many
games run at once (left out: by the processor and memory). It reads the same cases and scenarios and goes by the same rules: change one runner, change both.

The exit code is 0 only when everything that ran passed. A case with no result, a crash, an error in the log and a game
that ends early are failures. Known failures are listed apart and do not count; when one starts to pass the run says so.
A game older than its sources is refused. Logs and reports go to `build\regress` (not committed: the reports name game
records). Test runs use save folders of their own. No window opens: the game runs without graphics or sound, as fast as
the computer allows, each frame a thirtieth of a second.

A controller in use on the same computer steers the test games too, window or not (people and doors are missed, skills grow): then add
`-Extra "-DisablePlugins=XInputDevice"`. While something else builds, `-Multiprocess` keeps a game from waiting at its start.

Every console command, for `do` lines and for playing: [console.md](console.md). `tools/console-check.ps1` says whether that page and the code still agree; run it
after adding or renaming a command.

## Cases (`tests/cases/*.txt`)
Many cases to a file and to a game. Each starts from a new game in its own cell, is checked to be clean, and does its
steps in order (`AshTestCases.cpp` runs them). Never start from a player's save.

```
case: a-name-of-its-own
tags: quick                     # in the quick set too; "window": only with -Window (needs a layout)
cell: Seyda Neen, Fargoth's House   # or "outdoors", or "new game" for the prison ship
known: why it fails now         # with known-at: a pattern for "expected | found", so failing elsewhere still counts
pace: real                      # only for what waits on voices, which cannot be hurried
limit: 600                      # real seconds it may take, if more than 240
```

| Step | Does |
|---|---|
| `expect <query> <op> <value>` | Compares once. Operators `== != < <= > >= ~ !~` (`~`: contains). |
| `wait <comparison> within <s>` | Until it is true; fails after so many game seconds (20 if not said). |
| `hold <comparison> for <s>` | It must stay true. |
| `until <comparison> do <command> every <s> within <s>` | Repeats a command; `do face <id> then <command>` aims first. |
| `let x = <query>`, `calc y = <sum>` | Remembers a value; `$x` uses it. |
| `do <console command>`, `run [@id:] <script line>` | An unknown command or a line that does not run fails. |
| `press <key>`, `keep <key> for <s>` | A key, as the player presses it. |
| `face <id or #refnum> [above <cm>]`, `place <x> <y> <z>` | Looks at something; stands somewhere (the data's units). |
| `ask <topic>`, `choose <n>`, `pick [left or right] <row>`, `answer <n>` | Conversation, lists, message boxes. Asking needs a topic the player has heard of. |
| `go <cell>`, `travelled` | Moves to a place; waits for a door, journey or load to end. |
| `walk to <id, #refnum or x y z> [near <cm>] [within <s>] [until box]` | On foot, with the keys W, A and D, by the paths people take. Who gets nowhere steps aside a few times, and is then put down at the goal: the run lists that as a teleport and does not fail. `until box`: a message on the way ends the walk. |
| `stage <name>` | Says how far a long case is; a picture with `-AshShots=<folder>` (`-Watch`). |

Queries are listed in `FRunner::Query`: `opinion` (as the talk window shows it), `subtitles`, `heard [topic]` (answers kept), `journal-topics` and `journal-links` (the open journal: its topics or what was said, and the words that lead on), `tone` (the last sound of a menu or a thing in the hand) and `tones`, `book <pages|page|pictures|letters|text>`, `map-notes`, `map-doors`, `room-seen <x> <y> <z>`, `written`, `item`, `gold`, `journal`, `health <id>`, `price <row>`, `bounty`, `lock`,
`added`, `added-kept`, `added-who`, `added-there <key>`, `added-dead <key>` (enemies added by plugins: awake, remembered, the nearest, whether one is there, or lies there dead; the id `added` is the nearest), `script-finds <id>`, `more-enemies`, `option-row`,
`chargen <face|hair|faces|hairs|selected|question|questions|step|so far|spells|about>`, `spell-ready`, `best-blow <weapon>` (0 chop, 1 slash, 2 thrust), `display-hidden`, `key-of <action>`, `pad-says <line>` (with the names of the controller in hand), `pad-stick <push>`, `pad-shakes`, `colour <health|fatigue|quest|enemy>`, `loading-share`, `squares-built`,
`door-open`, `door-swung` (degrees), `moved <id>` and `moving <id>` (a lever or machine: how far its furthest piece has gone; whether a script has it moving), `place-shown` (the last place name shown on walking in), `far-things <x>,<y>` (how many things of a square are drawn from afar), `cell`, `hours`, `step` (the last footstep's sound), `height` and `tilt` (of a thing as drawn), `count` ("how many?"), `note <row>`, `status`, `dark`, `werewolf [id]`, `werewolf-kills`, `beast-eyes`, `shows [part of a VFX id]` (looks of spells that play), `spell-lights`, `glows <id or player>` (meshes with light laid over them), `seen <id or player>` (1 whole, 0 gone), `sight` (stops brighter), `laden <id>`, `markers`, `marker <id>`, `quest-finished <id>` and so on. A query that has no answer fails.

More: `under-sky` (outdoors, or a district of Mournhold), `drop` (cm from the soles down to what is solid), `splashes` and `splash-power` (water thrown up so far; how fast the last went up, cm a second), `outruns` (how often
the player was faster than the land), `kept <models|pictures|materials|sounds|people|movements|gone>` (in memory; let go of so far). `moved <id>` also answers for banners and silt striders, by the table the graphics card uses.

**Rules for a case.** The expected value comes from the game's data, `spec/` or `docs/decisions.md`, with the source in a
comment, never from what the game does now. Prove a new case can fail: break what it checks, see it fail, put it back.
Wait for conditions, not for times. Use the player's keys where the way of doing it matters; a console command only sets
the scene.

## What is tested
G: format test. C: game case. S: scenario. **Gap** marks the most valuable things missing.

| Area | Tested by | Nothing yet | Needs a person |
|---|---|---|---|
| New game to the street | C `new-game-to-the-street`, `opening-holds-the-player`, `the-ship-leaves`, `people-of-later-wait`; on foot, as far as Fargoth and his ring: `opening-to-fargoths-ring` (`play-through.txt`; three minutes, not in the quick set) | C `chargen.txt` has the choices one by one | Voices, look |
| Saving and loading | C `save-keeps-the-game`, `save-keeps-doors-open`, `save-keeps-the-torch`, `gates-outdoors-remember`, `places-remember` | **Gap:** scripts' variables, effects under way, containers, factions, a save outdoors; an old save's format | |
| Quests | C `guild-rat-hunt`, `main-quest.txt` , `tribunal.txt`, `bloodmoon.txt` (the three main quests from start to end), `guild-*`, `house-*`, `daedric`, `vampires`, `raven-rock`, `raven-rock-carnius`, `werewolf`, `roadside`, `towns`, `vivec`, `mournhold`, `solstheim`, `smiths`, `hirelings`, `propylons` and `other-ends-*.txt` (refusals, failures, deaths, gifts, questions asked on the way; `perl tools/untested-journal.pl` lists what no case waits for) (made from tests/sources), `quest-targets.txt`; S `blades-errand-completion`, `egg-poachers-marker`, `telvanni-agents-marker`; G `quest_*` | **Gap:** the main quest's other ways through (killing councillors; the back path is tested only up to the gauntlet); some 120 journal entries, mostly passing remarks (`tools/untested-journal.pl`) | Whether markers help |
| Events on walking up or in | C `walk-ins.txt` (dreams, greetings, ambushes, doors with followers; `perl tools/walk-in-events.pl` lists the scripts' events of this kind and which no test waits for) | The swimmer's way to the gorge; Falco's shooting; what hangs on days gone by |  |
| Dialogue | G `dialogue_*`, `session_*`; C through quests and arrest | Persuasion in the game, rumours; C `talk.txt` has opinion, subtitles, topics heard | Wording, faces |
| Fighting | G `combat_*`; C `player-kills-mudcrab`, `player-is-killed-and-returns` | **Gap:** bows, blocking, armour in a real blow, fleeing, followers | Feel, animation |
| Magic | G `magic_*`; C `magic.txt`, `spell-looks.txt` | **Gap:** most effects, scrolls, powers | Look |
| Items | G `items_*`; C `items.txt`; S `item-on-body`, `plant-harvest` | Containers, weight limit, books, torches, repair, alchemy in the game | How worn things sit |
| Trade | G `prices_*`; C `trade.txt`, `comfort.txt`, `dealings.txt`; S `barter-prices` | Haggling, spell buying | |
| Crime | C `crime.txt` | Pickpocketing, trespass, resisting arrest, stolen goods taken back | |
| Skills and levels | G `character_*`, `combat_*`; C `growth.txt` | Skills other than by blows and spells | |
| Doors and locks | C `doors.txt`, `crafts.txt` (traps, tools, mending, recharging), levers in `moving.txt`; S `arkngthand-ramp` | Lockpicks, traps, containers with locks | |
| Travel, rest, time | C `time.txt`, `comfort.txt`, `nights.txt` | Guild guides, boats, weather | |
| Movement | S `arkngthand-ramp`; C `walking.txt`, `water.txt` | **Gap:** stairs | Feel |
| Art packs | C `packs.txt`; G `pack_*`, `solid*`; `packcheck` on a pack before it is used | A mod's model against a pack's, in the game | How they look |
| The world itself | C `world.txt`, `signs-swing`, `moving.txt`, `water.txt`, `mournhold-sky.txt`, `memory.txt`; G `nif_*` | An hour's play; memory with an art pack | How it looks and sounds |
| The wilds and the dead | C `wilds.txt` (queries `there #<number>`: how many of a placed thing; `rolled <cell>#<number>`: what a list holds; `Ash.Later <hours>`), S `bodies`; G `world_*` | A script-made list, visitors of the night | |
| Sound and music | C `sound.txt` (`music`, `water-near`, `ears-under`, `sound-full`, `sound-silent <record or file>`, `light-above #<number>`); G `world_*` | ogg and wav music | How it sounds |
| The night sky | C `sky.txt` (`moon`, `moon-phase <Masser or Secunda>`, `moon-red`, `stars`, `clouds-moved`); G `world_moons` | | How it looks |
| People about their day | C `people.txt` (queries `looks`, `legs`, `foot`, `facing <id>`), `faces.txt` (`mouth`, `eyes`, `face`, `levels <id>`) | **Gap:** wandering, paths, following | Whether it looks alive |
| Grass and clutter | G `scatter_*`; C `scatter.txt` (queries `scattered`, `scattered-near <cm>`, `scattered-near-door <cm>`, `scattered-near-plant <cm>`, `scattered-below <cm>`, `scattered-solid`, `scattered-all`: nothing more to come); off in runs without graphics unless a case asks | Wind and tint (need graphics) | Whether it looks right in every region |
| Added enemies | G `lively_*`; C `lively.txt` with the plugins in `tests/plugins` | A long walk, a real old save | How many feels right |
| Interface | C `comfort.txt` (controller in lists, "how many?", the compass), `map.txt` (rooms seen, doors, notes), `books.txt`, `sounds.txt` (what would be heard); G `text_*` | Windows driven by mouse | Layout, legibility |
| Options, keys, credits, loading pictures | C `options.txt` (`Ash.OptionPick <start of a row>`; queries `option <start of a row>`, `option-says`, `volume-of <file>`, `volume-carried <file>`, `volume-music`, `menu-scale`, `view-angle`, `guide`, `loading-pictures`, `loading-picture`) | The screen really changing size; a choice kept over a restart | Loudness, look, larger windows on each screen |
| Expansions | C `tribunal.txt`, `bloodmoon.txt`; G on the data | How the werewolf looks and sounds | |

## Scenarios (`tests/scenarios/*.txt`)
The older form, a game to each file; for new tests prefer a case. `cell:`, then `seconds after start|console command` lines, then
`expect:` and `forbid:` patterns matched against the log. `until:` ends the run early when its pattern appears, and
`seconds:` is the time limit. Start from a cell and console commands, never from a player's save. Add one when a defect
is fixed and put its name in the register.

## Sweeps
These look for faults nobody has reported yet. Their counts are leads to look into, not failures.

| Sweep | Finds | Caveat |
|---|---|---|
| `sweep quests` | Journal steps with no quest marker | The game can still fall back to a person named in the entry. |
| `questcheck check` | Quest target files ([quest-targets.md](quest-targets.md)): IDs, places, routes, ends, entries not covered | By hand for now: `questcheck check <Data Files> Ashlands/Content/Ashlands/Data/quest-targets.json only=<prefixes>`. |
| `sweep links` | Highlighted words in a speaker's line that the speaker has no reply for | Judges only fixed traits. The data is full of these, so the question is whether we highlight them when we should not (D39). |
| `sweep-cells` | Interiors with meshes that fail to load; people with no floor under them | Judged at recorded positions; creatures are left out. |

## What no test waits for yet
- `perl tools/untested-journal.pl`: the journal entries that dialogue or a script sets and that no case compares. `why [quests]` says who sets each; `show <quests>`
  prints every line of dialogue that touches these quests, with its conditions, answers and results: the quickest way to write a case; `never` lists
  entries that nothing sets. An entry that is listed may still be out of reach: the first line whose conditions fit is the one spoken, so look for an
  earlier one that asks for less.
- `perl tools/walk-in-events.pl`: the same for what happens on walking up to something or into a place.

## The live link

A game started with `-AshLink=8091` (any free port) can be looked at and steered while it runs, by a person or an agent. It answers on
this machine only, refuses web pages, and is not in a shipping build.

- `tools/link.ps1 state|ask|do|log|picture`: what is going on, a query, steps, the last lines of the log, a picture of the screen.
- The same over HTTP: `GET /state`, `GET /log`, `POST /ask`, `POST /do` (one a line: the queries and steps of the cases above).
- `POST /mcp`: the same five as MCP tools.

Add `-AshNoTitle` for pictures, or the title screen covers them, and `-AshSaves=<name>` to keep away from the player's saves. `Ash.Speed
<seconds> <name>` logs frames a second, the longest frame and how many took over 25, 50 and 100 ms.
`Ash.Tally [name]` counts what is in the world and in memory. `Ash.Fire on|off` compares fire with depth and the original's. Outdoors, three seconds below
`Ash.Slow` (45) frames a second put a line `Slow:` in the log with what the game was doing: look for it after a play test.

## Not covered
- The map in 3D, fire and smoke, water from below, shine: these need a picture, and the usual run has no graphics.
How things look, sound and feel needs a person. Comparing behaviour with another implementation is for later, and only
by running it: its source is never read (clean room).

## Every file on its own
Unreal joins source files into bigger ones, which hides a missing include until another checkout joins them differently. Now and then, and
before handing work on, build with `-DisableUnity` (add it to the line in `tools/build.sh`; about three minutes).
