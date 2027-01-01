# Quest target files, format 1

A quest target file tells Ashlands where each journal entry sends the player, and when that is done. The map marker, the
compass and the "quest complete" notice use it. The game's own scripts and dialogue never see it, and the
original game ignores the file.

You need one only if your mod adds quests, or changes where a quest of the base game leads. Without one, Ashlands guesses
from your dialogue and scripts: it points at the person or thing that writes the next journal entry. That often
works, but it sends the player back to the quest giver when they should be out hunting someone.

## A complete example
```json
{
  "format": 1,
  "quests": {
    "MyMod_LostRing": {
      "10": { "steps": [
        { "targets": [ { "object": "mymod_ring", "done": "carried" } ] },
        { "targets": [ { "actor": "mymod_widow" } ] }
      ] },
      "20": { "targets": [ { "place": "Balmora" } ] },
      "30": { "targets": [ { "actor": "mymod_thief", "done": "spoken" } ], "finishes": true }
    }
  }
}
```
At entry 10 the marker is on the ring until the player carries it, then on the widow until the journal moves on. At 20 the
player has to ask around, so the town is marked. Entry 30 is the last one, and the quest never says it is over: here it
counts as complete once the player has spoken to the thief.

## Where to put it
`Ashlands/Quests/<name of your mod>.json` inside your mod's folder, next to its plugin (in a plain installation:
`Data Files/Ashlands/Quests/`). Several files are allowed. It is plain JSON in UTF-8. JSON has no comments, but a field
called `note` is allowed anywhere and never read.

Art packs cannot contain quest targets.

## The file
| Field | |
|---|---|
| `format` | Required: `1` |
| `quests` | Required. Journal ID → entries. An entry is named by its journal index, in quotation marks: `"10"`. `"10, 20"` gives both the same content, and each keeps its own account of what is done |

An index is the exact number a script or a dialogue result sets with `Journal`, with or without text of its own.

## An entry
| Field | |
|---|---|
| `targets` | List of targets, all shown at once. An **empty list** says: there is nothing to point at (and no guess is made) |
| `need` | `"all"` (default): every target has to be done. `"any"`: one is enough, as when two ways are open |
| `steps` | Instead of `targets`: a list of steps, each with its own `targets`, `need` and `goal`. Only the first step that is not done is shown |
| `finishes` | `true`: the quest counts as complete once all steps are done, or at once if there are no targets. For quests whose journal never marks an end. Default `false` |
| `goal` | Optional: the goal in a few words, shown in place of the line the game makes itself. Write it yourself; do not copy the game's text. In an entry with `steps` it belongs in each step. Keep it under 60 letters |
| `unsure` | Optional: why you are not certain. The game ignores it; the checking tool lists it |

Without a `goal` the game words the line from the targets: "Kill ...", "Get ... from ...", "Take ... to ..." after a step that
fetched it, "Speak to ... in ...". `questcheck goals <Data Files> <file>` prints them all; write a `goal` where one misleads.
| `part` | `true`: where the journal marks an end here, it is only that of a side errand; the quest it shares its title with goes on. Default `false` |

An entry needs `targets`, `steps`, `"finishes": true` or `"part": true`.

Whatever the steps say, **a new journal entry always takes over**. So the last step usually needs no `done`: its target
stays until the journal moves on.

## A target
Exactly one of these, and optionally `done`:

| Field | Points at |
|---|---|
| `"actor": "<id>"` | A person or creature. If several stand in the world, the nearest that is alive |
| `"object": "<id>"` | An item, door, container or other thing as it stands in the world. For something a person carries, point at the person |
| `"place": "<name>"` | A place by its cell name. Outdoors all cells of that name are one area: `"Balmora"`. Indoors it is the way in: `"Balmora, South Wall Cornerclub"`. Cells that continue the name after a comma belong to it, so `"Vivec"` is the whole city. Outdoor cells are tried first |
| `"region": "<id>"` | An outdoor region by its ID, as one large area |
| `"circle": [x, y, radius]` | A circle outdoors, in the game's units (a cell is 8192 wide). For "somewhere north of the farm" |

## `done`: when a target is finished
Left out, the target stays until the journal moves on. A word is about the target itself:

| Word | With | Means |
|---|---|---|
| `"spoken"` | actor | A conversation with them was opened **while this entry was the newest** of its quest. Earlier talks do not count, nor does the one in which the entry was written |
| `"dead"` | actor | One of that ID has died |
| `"carried"` | object | The player has it now. Laid down again, it is wanted again |
| `"given"` | object | The player had it while this entry was the newest, and no longer has it |
| `"read"` | object | The player has opened this book or note while this entry was the newest |
| `"entered"` | place | The player has been in a cell whose name begins with this, while the step was shown |

A condition is about anything else:

| Condition | |
|---|---|
| `{ "spoken": "<actor id>" }` `{ "entered": "<name>" }` `{ "read": "<item id>" }` | As above |
| `{ "dead": "<actor id>", "count": 3 }` `{ "carried": "<item id>", "count": 3 }` `{ "given": "<item id>", "count": 3 }` | At least that many (default 1). `given`: had that many, now has fewer |
| `{ "journal": "<quest id>", "index": 50, "below": 60 }` | Another quest has reached that index. `below` is optional: and is still under this one. Useful where a failure has a higher number than the success |

A target that is a person can have `"speak": true` beside `"done": "dead"`: the errand is to speak with them, and their death only ends it. Without it the goal reads "Kill ...". `"cure": true` is the same for somebody who is ill and is to be made well: "Cure ...".

A list means **any** of them: `"done": ["dead", { "journal": "MyMod_Peace", "index": 50 }]`. For "all of them", use
several targets or steps.

- `spoken`, `entered`, `given` and `read` are remembered in the save. `dead`, `carried` and `journal` are looked up each time.
- The dead are never pointed at, unless the target waits for a `carried` item: it may still be on the body. A step whose
  only target has died stays open and shows nothing. So if your quest goes on after a death, add `dead` and a further step.
- Before the last step, and wherever `finishes` is used, a step must be able to end by itself: with `all` every target needs
  a `done`, with `any` at least one does.

## Entries that the journal marks as finished
They need nothing. You may still give targets if the text sends the player on ("come back when you are ready for more").
These are shown only when nothing unfinished is, or when the player follows that quest. Each needs a `done`, commonly the
first entry of the next quest.

## IDs and names
- Letter case never matters. Everything else must match exactly, spaces included.
- Letters outside English are written as normal UTF-8 and compared in the game's own encoding (Windows-1252). A letter
  that does not exist there makes the entry invalid.
- Cell names are translated in some editions of the game. An entry that names an unknown place is skipped there; IDs of
  people and things are safer.

## When something is wrong
Nothing in a file can stop the game. Each problem is written to the log with the file, quest and entry.

| Problem | What happens |
|---|---|
| Not valid JSON; no `format` or no `quests` | The whole file is refused |
| A newer `format` than the game knows | The whole file is refused, with a message. It is not half read |
| A quest that is not loaded (a missing expansion or plugin) | Ignored without a message. So one file may cover optional plugins |
| An entry with an unknown person, thing, place, region, item or quest in it | That entry is skipped |
| An unknown kind of target or condition, a wrong type of value, a step that can never end | That entry is skipped |
| An unknown field | Reported and ignored; the rest of the entry is used |
| The same entry twice in one file | Reported; the last one counts |

"Skipped" means: as if the file did not have that entry. The next file in order is used for it, or else the guess.

## When several files name the same entry
Whole entries are replaced, one by one; they are never mixed. Highest first:
1. Mods, the later in the load order the higher. Within one mod, the file whose name comes later in the alphabet.
2. The file that comes with Ashlands.
3. The guess from dialogue and scripts.

As with any other file, two mods with a file of the same path and name replace each other's: name it after your mod.

To silence our target for an entry without giving another, use `"targets": []`. There is no way to ask for the guess.

## Checking a file
`questcheck check <Data Files> <file.json>... [only=<prefix>,...] [show]` (built with Source/AshFormats) reads files as the game
does, then tests that every target stands somewhere, can be reached (through doors from outdoors, or from a place where a script
or an answer puts the player), and can be finished. Name
several files from lowest to highest priority. `only=mymod_` also lists entries that no file covers; `show` prints what was
understood. It loads the three original masters only, so it cannot yet judge quests of a plugin.

`questcheck sheet <Data Files> <quest>` prints everything that leads to and from each entry. That output is the game's text: do
not publish it. `brief` in place of `sheet` prints the same, shortened.

## How we choose, for the file that comes with the game
- Point at what the player has been told, not at what we know. If finding the culprit is the quest, he is not marked.
- Told who, and which building, cave or ruin: the person or thing itself. Told only a town or region: that area.
- Two ways open: both.
- Work from the game's own data first. A guide to the original game may settle what it leaves open: take facts only, check them
  against the data, and name the guide in `note`. Write only IDs, numbers and names of places. Never its text.
