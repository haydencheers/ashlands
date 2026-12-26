# Play-test plan (from 25 December, to action 26 December)

Causes marked "suspect" are not yet investigated. Add further test notes at the bottom.

## Batch 1: bugs and small rule changes
| # | Item | Notes |
|---|---|---|
| 1 | Book under the fallen wizard cannot be picked up | The body takes the aim. Prefer small items over bodies when both are under the crosshair. |
| 2 | Eating from the inventory does not lower the count until reopened | Refresh the list after use. |
| 3 | Signposts show no town name | Show the record's name when aimed at. |
| 4 | Emptied plants still offer to open; they never regrow | Hide the name when empty; regrow after some game days. |
| 5 | Rest does nothing | Check the key and pad binding; say why when resting is not allowed (towns), and allow waiting. |
| 6 | No breath under water | Drowning exists in code; suspect no meter and no visible effect. |
| 7 | Fall damage | Verify, then fix. |
| 8 | Sprinting should cost no stamina | Also fixes stamina rising when jumping mid-sprint; check jump cost. |
| 9 | Health regenerates slowly by default | Add an option to turn it off. |
| 10 | Upper arms show through robes | Suspect arm parts are not hidden under robes. |

## Batch 2: interface and controller
| # | Item | Notes |
|---|---|---|
| 11 | Right stick scrolls every text pane | Journal, sheet, chargen details, help, lists. |
| 12 | Cannot change the followed quest | Done 26 Dec, to be play-tested. |
| 13 | Many quests lack proper names | Done 26 Dec, to be play-tested. |
| 14 | Compass shows enemies | Red dot: small when far, large when close. |
| 15 | Option to show FPS | Needed before batch 3. |
| 16 | Map wobbles when zooming | Zoom about the cursor or centre, without snapping. |
| 17 | Inventory redesign | Modern layout: categories, icons, weight, value, damage or armour, condition, effects, compare with equipped. Sketch first for approval. |
| 27 | Quest list on the map page | Pick the active quest there. Show every quest target: active in blue, others white or grey. |
| 28 | Repetitive footsteps | Alternate the left and right samples and vary pitch and volume a little each step. |
| 29 | Journal reads newest first | Latest entry at the top. |
| 30 | Advice-only journal entries look like unfinished quests (e.g. Nine-Toes) | Our own overlay file (IDs only, original data untouched), beside quest-markers.txt: per entry, when it counts as complete (spoken to X, has or gave item Y, at once). The journal and markers read it; the game's own scripts never see it, so mods and saves are unaffected. Built 26 Dec with the Nine-Toes rule; other entries still need rules and the Notes list. |
| 31 | One-line summary of each quest goal on screen | Our own file of short lines per quest step (our wording), replacing "find X" where one exists. |
| 32 | A killed NPC's body returns to its spawn point after reloading | Seen with Snowy Granius. The death position should be saved and restored (suspect the fall or ragdoll position is never recorded). |
| 33 | A cliff racer teleports a little while being attacked | Suspect the hit reaction or its movement snapping to the ground. |
| 34 | Fast travel to cities | From the map. Not while indoors, in combat or over-encumbered. |
| 35 | Arkngthand ramp too low (done, to be play-tested) | A NiNode root transform in the model was applied on top of the placement; placed objects now ignore it. Affects about 75 models (Dwemer corridors, Velothi interiors, statues): check a few. |
| 36 | Targeting small items: a dwarven cog on a desk cannot be targeted (the desk is picked); bodies lying close together are hard to loot | Prefer a small item or body near the crosshair over the furniture or scenery behind it. |
| 37 | Lava does not hurt | Damage over time while standing in or on lava, reduced by fire resistance. |
| 38 | NPCs look fuzzy when running into walls or down stairs | Likely jitter or motion blur from position changing each frame: check ground snapping on stairs and blocked movement, and the walk animation while blocked. |
| 39 | Some dialogue links do nothing (Rararyn Radarys: Latest Rumours, then Odirniran) | Every highlighted word should open a reply; find why this one has none for that speaker. |
| 40 | Sleeping passes instantly | Fade to black and back. |
| 41 | Signs missing outside ships in Balmora | Posts with arms show no hanging sign; the Fighters and Mages Guild signs do appear. |
| 42 | Selling one of a stack moves focus to the item above | Keep focus on the item being sold. |
| 43 | Selling or moving stacks | Choose how many, plus a sell-all button. |
| 44 | Hanging signs should swing | Only if it is easy and applies to all signs at once. |
| 45 | NPCs speak too often when walked past | Compare the chance and delay of greetings with the original; make them rarer. |
| 46 | Quest tracking needs targets for every quest | Review journal entries and triggers ahead of time: a data file of targets and conditions per stage (our own data, no game text), made by a tool that can be re-run on modded data. Egg Poachers is the first entry. |

## Batch 3: world, lighting and performance
| # | Item | Notes |
|---|---|---|
| 18 | Balmora is very dark at night (save 3) | Brightened 26 Dec (exposure, night sky, moon, outdoor lantern reach); to be play-tested. |
| 19 | Jitter in Balmora at night | Measure first. Suspect many shadow-casting lights. |
| 20 | Stutter leaving buildings and while moving | Suspect cell loading on the game thread; spread it over frames. |
| 21 | Warning about lights competing for forward shading | Sun and moon: give one priority. |
| 22 | Mud pits near Zainsipilu can be walked through silently | Compare with OpenMW by play only, then match the sound. |

## Batch 4: remaster additions
| # | Item | Notes |
|---|---|---|
| 23 | Zoomed map shows buildings, with house names on hover | Low-resolution top-down view between the region and local maps. |
| 24 | More critters | Ambient, harmless creatures and insects by region. |
| 25 | Grass and clutter | The original has none. Needs new art that we may distribute. |
| 26 | Walking feels slow | Faster walk as an option, default to be agreed. |

## To decide before batch 4
- Art for grass, clutter and critters: simple procedural shapes now, or wait for the reviewed AI art?
- May critters reuse the original creature models (parsed from your install), or must they be new?
- How much faster should walking be, and on by default?

## Further test notes


## Scope decision (26 December)
The engine plays the player's own Morrowind and looks like the base game, with modern play conveniences and new
lighting and water. Remastered or reimagined art is a separate project: an optional pack, switchable when installed,
of new work only. Items 24 and 25 belong there unless they can be done from the original assets.
Existing community mesh and texture packs are their authors' work: players install them themselves and the engine
is to load them over the originals, in the precedence order in PLAN.md. We do not bundle them.
Our own add-on pack is new work: modern, reimagined assets made for this project. Nothing in it is taken from
other people's mods; community packs are only ever something a player installs for themselves.
