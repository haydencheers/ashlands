# Defects and requests

The one list of what is wrong or wanted. IDs never change or get reused. `D<id>` is how commits and scenarios refer to a row.

- **Type:** defect (behaves wrongly) or request (something new).
- **Status:** `open`, `fixed` (built and committed, not yet confirmed by play), `verified` (confirmed by the player),
  `closed` (not doing it, say why in the notes).
- **Test:** the scenario in `tests/scenarios` or the data sweep that covers it (docs/testing.md). A fixed defect should
  get one where a script can judge it.

New reports go at the bottom as `open`, in the reporter's words.

| ID | Type | Status | Test | Summary | Notes |
|---|---|---|---|---|---|
| 1 | defect | open |  | Book under the fallen wizard cannot be picked up | The body takes the aim. Prefer small items over bodies when both are under the crosshair. |
| 2 | defect | open |  | Eating from the inventory does not lower the count until reopened | Refresh the list after use. |
| 3 | defect | open |  | Signposts show no town name | Show the record's name when aimed at. |
| 4 | defect | open |  | Emptied plants still offer to open; they never regrow | Hide the name when empty; regrow after some game days. |
| 5 | defect | open |  | Rest does nothing | Check the key and pad binding; say why when resting is not allowed (towns), and allow waiting. |
| 6 | defect | open |  | No breath under water | Drowning exists in code; suspect no meter and no visible effect. 27 Dec: breathing under water seems to work, but no bar shows how much is left. |
| 7 | defect | open |  | Fall damage | Verify, then fix. 27 Dec: with fall damage on, a fall that should kill takes only a little health. |
| 8 | defect | open |  | Sprinting should cost no stamina | Also fixes stamina rising when jumping mid-sprint; check jump cost. |
| 9 | request | open |  | Health regenerates slowly by default | Add an option to turn it off. |
| 10 | defect | open |  | Upper arms show through robes | Suspect arm parts are not hidden under robes. |
| 11 | request | open |  | Right stick scrolls every text pane | Journal, sheet, chargen details, help, lists. |
| 12 | defect | fixed |  | Cannot change the followed quest |   |
| 13 | defect | fixed |  | Many quests lack proper names |   |
| 14 | request | open |  | Compass shows enemies | Red dot: small when far, large when close. |
| 15 | request | open |  | Option to show FPS | Needed before batch 3. |
| 16 | defect | open |  | Map wobbles when zooming | Zoom about the cursor or centre, without snapping. |
| 17 | request | open |  | Inventory redesign | Modern layout: categories, icons, weight, value, damage or armour, condition, effects, compare with equipped. Sketch first for approval. |
| 18 | defect | fixed |  | Balmora is very dark at night (save 3) |   |
| 19 | defect | open |  | Jitter in Balmora at night | Measure first. Suspect many shadow-casting lights. |
| 20 | defect | open |  | Stutter leaving buildings and while moving | Suspect cell loading on the game thread; spread it over frames. Also seen when loading a save. |
| 21 | defect | open |  | Warning about lights competing for forward shading | Sun and moon: give one priority. |
| 22 | defect | open |  | Mud pits near Zainsipilu can be walked through silently | Compare with OpenMW by play only, then match the sound. |
| 23 | request | open |  | Zoomed map shows buildings, with house names on hover | Low-resolution top-down view between the region and local maps. |
| 24 | request | open |  | More critters | Ambient, harmless creatures and insects by region. |
| 25 | request | open |  | Grass and clutter | The original has none. Needs new art that we may distribute. |
| 26 | request | open |  | Walking feels slow | Faster walk as an option, default to be agreed. |
| 27 | request | open |  | Quest list on the map page | Pick the active quest there. Show every quest target: active in blue, others white or grey. |
| 28 | defect | open |  | Repetitive footsteps | Alternate the left and right samples and vary pitch and volume a little each step. |
| 29 | defect | open |  | Journal reads newest first | Latest entry at the top. |
| 30 | defect | fixed |  | Advice-only journal entries look like unfinished quests (e.g. Nine-Toes) | Our own overlay file (IDs only, original data untouched), beside quest-markers.txt: per entry, when it counts as complete (spoken to X, has or gave item Y, at once). The journal and markers read it; the game's own scripts never see it, so mods and saves are unaffected.  |
| 31 | request | open |  | One-line summary of each quest goal on screen | Our own file of short lines per quest step (our wording), replacing "find X" where one exists. |
| 32 | defect | open |  | A killed NPC's body returns to its spawn point after reloading | Seen with Snowy Granius. The death position should be saved and restored (suspect the fall or ragdoll position is never recorded). |
| 33 | defect | open |  | A cliff racer teleports a little while being attacked | Suspect the hit reaction or its movement snapping to the ground. 27 Dec: cliff racers in general do not move properly, they just teleport. |
| 34 | request | closed |  | Fast travel to cities | From the map. Not while indoors, in combat or over-encumbered. Closed 27 Dec: Morrowind is meant to be played without it. |
| 35 | defect | fixed | arkngthand-ramp | Arkngthand ramp too low | A NiNode root transform in the model was applied on top of the placement; placed objects now ignore it. Affects about 75 models (Dwemer corridors, Velothi interiors, statues): check a few. Commit a0abadf. |
| 36 | defect | open |  | Targeting small items: a dwarven cog on a desk cannot be targeted (the desk is picked); bodies lying close together are hard to loot | Prefer a small item or body near the crosshair over the furniture or scenery behind it. Empty containers and bodies rank below ones that still hold something. |
| 37 | defect | open |  | Lava does not hurt | Damage over time while standing in or on lava, reduced by fire resistance. |
| 38 | defect | open |  | NPCs look fuzzy when running into walls or down stairs | Likely jitter or motion blur from position changing each frame: check ground snapping on stairs and blocked movement, and the walk animation while blocked. |
| 39 | defect | open | sweep links | Some dialogue links do nothing (Rararyn Radarys: Latest Rumours, then Odirniran) | Every highlighted word should open a reply; find why this one has none for that speaker. |
| 40 | request | open |  | Sleeping passes instantly | Fade to black and back. |
| 41 | defect | open |  | Signs missing outside ships in Balmora | Posts with arms show no hanging sign; the Fighters and Mages Guild signs do appear. |
| 42 | defect | open |  | Selling one of a stack moves focus to the item above | Keep focus on the item being sold. |
| 43 | request | open |  | Selling or moving stacks | Choose how many, plus a sell-all button. |
| 44 | request | open |  | Hanging signs should swing | Only if it is easy and applies to all signs at once. |
| 45 | defect | open |  | NPCs speak too often when walked past | Compare the chance and delay of greetings with the original; make them rarer. |
| 46 | request | open | sweep quests | Quest tracking needs targets for every quest | Review journal entries and triggers ahead of time: a data file of targets and conditions per stage (our own data, no game text), made by a tool that can be re-run on modded data. Egg Poachers is the first entry. |
| 47 | defect | fixed |  | Fighting NPCs walk on air over a drop | They now drop to the floor below. Commit 9b8da93. |
| 48 | defect | fixed | egg-poachers-marker | Egg Poachers quest points back to Eydis, not the mine | Markers can list several targets and skip the dead. Commit 79ad39d. |
| 49 | defect | open | sweep-cells | Cell sweep: 11 placed people have no floor under them, in 10 interiors | Not yet investigated; several are corpses, which the original may place like that. Names are in build\regress\sweep-cells.log after a sweep. |
| 50 | request | open | | Sleep or heal until rested | One option that waits as long as needed. |
| 51 | request | open | | Show when sleeping will gain a level | Something in the interface. |
| 52 | defect | open | | Creatures in the kwama mine make noises constantly | Like the NPC chatter (D45). |
| 53 | defect | open | | While looting, a walking NPC still animates and sounds its steps | The game does not pause properly. |
| 54 | defect | open | | Stamina recovers too fast during attacks; it seems impossible to become fatigued | Check the drain and recovery rates. |
| 55 | defect | open | | Interiors may be too bright | Compare with the original. |
| 56 | defect | open | | Too much light reflects off ground, grass, floors and rugs | These should be matte. |
| 57 | defect | open | | Hair shows through helmets (Balmora guards) | |
| 58 | defect | open | | Weapon enchantments: unclear whether they work, and nothing shows that a weapon is enchanted | Check that an enchanted weapon applies its effect and uses charge (add a test); show the enchantment and charge in the interface, and a glow on the weapon. |
| 59 | request | open | | Give the player a basic restore health spell and a basic fire spell | A quality of life addition of ours; best as an option, since it changes how a new character plays. |
| 60 | defect | open | | NPCs hold shields at the wrong angle, clipping into the body | Seen standing; unknown in combat. |
| 61 | defect | open | | Fighters Guild, Telvanni agents: the marker points at Eydis, not the agents | Needs a quest target entry (D46). |
| 62 | request | open | | Trading shows what is equipped, and compares armour and weapons with it | When selling and when buying. |
| 63 | defect | open | | Seyda Neen dock: after the ship leaves, its ramp and a crate remain | |
| 64 | defect | open | | Blades, find Elone: the quest does not complete after finding Elone | Nothing more is needed from Elone. Likely cause, unconfirmed: the errand has its own entry (blades_elone2 1) with no completion rule; only blades_elone 1 has one. |
| 65 | request | open | | Forage by activating the plant, without opening an inventory | Only if easy. |
| 66 | defect | open | | Thelas Ancestral Tomb: the skeleton stands as a still model and the ghosts are invisible | Also a daedra in the tomb east of Caldera: stands with an arm out and cannot be interacted with. |
| 67 | defect | open | | Undersides of leaves look ghostly, with upper leaves showing through | |
| 68 | defect | open | | Under water: looking up shows a reflection of the sea floor, not the land above; visibility goes too far | Limit how far can be seen. |
| 69 | defect | open | | Sarys Ancestral Tomb: the bonewalker by the door falls through the floor | |
| 70 | defect | open | | A shock attack (probably a ghost) made no sound | Sarys Ancestral Tomb, room on the right. |
| 71 | defect | open | | An enemy's shield cannot be looted | |
| 72 | defect | open | | Clothing taken from a body stays on its model | |
| 73 | defect | open | | Yasamsi: torches and campfires are heard but show no flames | |
| 74 | defect | open | | Dead creatures never despawn, and new ones do not appear | A rat killed a day earlier was still there. |
| 75 | defect | open | | Enemies are dodged just by walking backwards | Check reach and speed against the original; may be as intended. |
| 76 | defect | open | | Grytewake, lower level: arriving puts the player above the door, out of bounds | Should be under the hatch; suspect the arrival point is not used. |
| 77 | defect | open | | Dialogue offers topics that should be hidden (Velfred the Outlaw: Ash Statue, but no statue) | Compare topic conditions with the original; many NPCs seem to have too many topics. |
| 78 | defect | open | | Velfred's crew did not attack along with Velfred | Possibly a script or ally rule. |
| 79 | request | open | | Vary the pitch of animal and weapon sounds, if the original does | Check what the original does first. |
| 80 | request | open | | Mounts, such as a guar, kagouti or kwama | No horses: Morrowind has none. A feature of ours, so optional. |
| 81 | request | open | | Map: swamp water should not be blue, and the terrain should look as it does in game | |
| 82 | defect | open | | Enemies who are attacking can be talked to | |
| 83 | defect | open | | Lag when panning the camera in rain | Improved after going into a building and out again. |
| 84 | request | open | | Training should pass time, with the same fade as sleeping (D40) | Check that the original passes time, and how much. |
| 85 | defect | open | | A slaughterfish swam out of the water to attack, in a cave | Not tried in outdoor water. |
| 86 | defect | open | | Resting or waiting is allowed with enemies nearby | |
| 87 | request | open | | A live test link to the running game (state and commands), possibly over MCP | After the scripted tests. For exploring and for comparing with another implementation, which is only ever run, never read. |
| 88 | defect | open |  | Characters move stiffly | Reported 28 Dec. Clips switch at once with no fade (UAshPoseComponent::Play), and one clip drives the whole body. Fade between clips first; then upper body separate from legs, feet on slopes, heads turning. New clips come later, from packs (docs/packs-and-mods.md). |
