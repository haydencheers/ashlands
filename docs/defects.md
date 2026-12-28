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
| 1 | defect | fixed | item-on-body | Book under the fallen wizard cannot be picked up | The body takes the aim. Prefer small items over bodies when both are under the crosshair. 28 Dec: Items win over bodies. A book on a body checked in the game; not tried at the wizard himself. |
| 2 | defect | fixed |  | Eating from the inventory does not lower the count until reopened | Refresh the list after use. 28 Dec: Checked in the game. |
| 3 | defect | fixed |  | Signposts show no town name | Show the record's name when aimed at. 28 Dec: Checked in the game. |
| 4 | defect | fixed | plant-harvest | Emptied plants still offer to open; they never regrow | Hide the name when empty; regrow after some game days. 28 Dec: Plants regrow three game days after being emptied (a remaster rule). |
| 5 | defect | open |  | Rest does nothing | Check the key and pad binding; say why when resting is not allowed (towns), and allow waiting. 28 Dec: not reproduced, resting and waiting work. Try again and say where it fails. |
| 6 | defect | fixed |  | No breath under water | Drowning exists in code; suspect no meter and no visible effect. 27 Dec: breathing under water seems to work, but no bar shows how much is left. 28 Dec: A breath bar shows while the head is under water. |
| 7 | defect | fixed | format test | Fall damage | Verify, then fix. 27 Dec: with fall damage on, a fall that should kill takes only a little health. 28 Dec: By height fallen and the game's fall settings: 10 m costs a beginner 30 of 50, 20 m kills. The old cause is not certain. |
| 8 | defect | fixed |  | Sprinting should cost no stamina | Also fixes stamina rising when jumping mid-sprint; check jump cost. 28 Dec: Not checked in the game. |
| 9 | request | open |  | Health regenerates slowly by default | Add an option to turn it off. |
| 10 | defect | fixed | format test | Upper arms show through robes | Suspect arm parts are not hidden under robes. 28 Dec: Robes now cover the upper arms. Seen in pictures. |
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
| 22 | defect | fixed | mud-is-heard | Mud pits near Zainsipilu can be walked through silently | Compare with OpenMW by play only, then match the sound. 28 Dec: The data has no step for mud. In the bubbling pools the wading steps are heard, slower and lower (our choice). Heard by nobody yet. |
| 23 | request | open |  | Zoomed map shows buildings, with house names on hover | Low-resolution top-down view between the region and local maps. |
| 24 | request | open |  | More critters | Ambient, harmless creatures and insects by region. |
| 25 | request | open |  | Grass and clutter | The original has none. Needs new art that we may distribute. |
| 26 | request | open |  | Walking feels slow | Faster walk as an option, default to be agreed. |
| 27 | request | open |  | Quest list on the map page | Pick the active quest there. Show every quest target: active in blue, others white or grey. |
| 28 | defect | fixed |  | Repetitive footsteps | Alternate the left and right samples and vary pitch and volume a little each step. 28 Dec: The player's steps always were the bare-foot ones; now they follow the boots, as everyone else's do. Each step of player, people and creatures varies a little in pitch and volume. |
| 29 | defect | fixed |  | Journal reads newest first | Latest entry at the top. |
| 30 | defect | fixed |  | Advice-only journal entries look like unfinished quests (e.g. Nine-Toes) | Our own overlay file (IDs only, original data untouched), beside quest-markers.txt: per entry, when it counts as complete (spoken to X, has or gave item Y, at once). The journal and markers read it; the game's own scripts never see it, so mods and saves are unaffected.  |
| 31 | request | open |  | One-line summary of each quest goal on screen | Our own file of short lines per quest step (our wording), replacing "find X" where one exists. |
| 32 | defect | fixed | bodies | A killed NPC's body returns to its spawn point after reloading | Seen with Snowy Granius. The death position should be saved and restored (suspect the fall or ragdoll position is never recorded). 28 Dec: The place of death is saved, and the body lies there after loading. |
| 33 | defect | fixed |  | A cliff racer teleports a little while being attacked | Suspect the hit reaction or its movement snapping to the ground. 27 Dec: cliff racers in general do not move properly, they just teleport. 28 Dec: Flyers now fly: they turn, slow for sharp turns and keep off walls. Seen in one picture only; the hover height changed after it. |
| 34 | request | closed |  | Fast travel to cities | From the map. Not while indoors, in combat or over-encumbered. Closed 27 Dec: Morrowind is meant to be played without it. |
| 35 | defect | fixed | arkngthand-ramp | Arkngthand ramp too low | A NiNode root transform in the model was applied on top of the placement; placed objects now ignore it. Affects about 75 models (Dwemer corridors, Velothi interiors, statues): check a few. Commit a0abadf. |
| 36 | defect | fixed | item-on-body | Targeting small items: a dwarven cog on a desk cannot be targeted (the desk is picked); bodies lying close together are hard to loot | Prefer a small item or body near the crosshair over the furniture or scenery behind it. Empty containers and bodies rank below ones that still hold something. 28 Dec: Aiming rewritten. A crowd of bodies is not tried. |
| 37 | defect | fixed |  | Lava does not hurt | Damage over time while standing in or on lava, reduced by fire resistance. 28 Dec: Lava's collision lies about half a metre above its surface, so the player seems to hover (D89). |
| 38 | defect | fixed |  | NPCs look fuzzy when running into walls or down stairs | Likely jitter or motion blur from position changing each frame: check ground snapping on stairs and blocked movement, and the walk animation while blocked. 28 Dec: Smoothed height on stairs, sliding along walls, standing when blocked. Not looked at in the game. |
| 39 | defect | fixed | sweep links | Some dialogue links do nothing (Rararyn Radarys: Latest Rumours, then Odirniran) | Every highlighted word should open a reply; find why this one has none for that speaker. 28 Dec: Only words the speaker can answer are links. Seen in one conversation. |
| 40 | request | open |  | Sleeping passes instantly | Fade to black and back. |
| 41 | defect | fixed | a-shop-hangs-its-banner | Signs missing outside ships in Balmora | Posts with arms show no hanging sign; the Fighters and Mages Guild signs do appear. 28 Dec: Outside the shops: the posts are there and the banners were not drawn. Placed things made of cloth on bones were left out everywhere: 56 models, among them every banner and flag, the silt striders and the statue of Azura. Drawn now as their files hold them; they do not move in the wind yet. |
| 42 | defect | fixed |  | Selling one of a stack moves focus to the item above | Keep focus on the item being sold. 28 Dec: Checked with the pad. |
| 43 | request | open |  | Selling or moving stacks | Choose how many, plus a sell-all button. |
| 44 | request | open |  | Hanging signs should swing | Only if it is easy and applies to all signs at once. |
| 45 | defect | fixed |  | NPCs speak too often when walked past | Compare the chance and delay of greetings with the original; make them rarer. 28 Dec: Greeting distance from the game settings, with our own gaps between lines. Not listened to in the game. |
| 46 | request | open | sweep quests | Quest tracking needs targets for every quest | Review journal entries and triggers ahead of time: a data file of targets and conditions per stage (our own data, no game text), made by a tool that can be re-run on modded data. Egg Poachers is the first entry. |
| 47 | defect | fixed |  | Fighting NPCs walk on air over a drop | They now drop to the floor below. Commit 9b8da93. |
| 48 | defect | fixed | egg-poachers-marker | Egg Poachers quest points back to Eydis, not the mine | Markers can list several targets and skip the dead. Commit 79ad39d. |
| 49 | defect | open | sweep-cells | Cell sweep: 11 placed people have no floor under them, in 10 interiors | Not yet investigated; several are corpses, which the original may place like that. Names are in build\regress\sweep-cells.log after a sweep. 28 Dec: Not a fault of ours as far as found: there is a floor within reach of where people are put down. Which names remain is in the sweep log. 28 Dec: Looked at again: nine of the eleven have a floor 1.5 to 6 m below; the two without are alurue saryon (Kunirai) and a shady smuggler (Mournhold, Royal Palace). Nothing changed. |
| 50 | request | open | | Sleep or heal until rested | One option that waits as long as needed. |
| 51 | request | open | | Show when sleeping will gain a level | Something in the interface. |
| 52 | defect | fixed |  | Creatures in the kwama mine make noises constantly | Like the NPC chatter (D45). 28 Dec: Long gaps between cries when not fighting, and never two at once. Not listened to in the game. |
| 53 | defect | fixed |  | While looting, a walking NPC still animates and sounds its steps | The game does not pause properly. 28 Dec: Everyone stops in menus except whoever is talked to. Not looked at in the game. |
| 54 | defect | fixed | format test | Stamina recovers too fast during attacks; it seems impossible to become fatigued | Check the drain and recovery rates. 28 Dec: Swing cost and recovery from the game's settings. |
| 55 | defect | open | | Interiors may be too bright | Compare with the original. |
| 56 | defect | open | | Too much light reflects off ground, grass, floors and rugs | These should be matte. |
| 57 | defect | fixed | format test | Hair shows through helmets (Balmora guards) | 28 Dec: Closed helmets hide the hair. Seen in pictures. |
| 58 | defect | fixed | | Weapon enchantments: unclear whether they work, and nothing shows that a weapon is enchanted | Check that an enchanted weapon applies its effect and uses charge (add a test); show the enchantment and charge in the interface, and a glow on the weapon. 28 Dec: They did work and use charge. Item details now show enchantment and charge; not seen by eye. |
| 59 | request | open | | Give the player a basic restore health spell and a basic fire spell | A quality of life addition of ours; best as an option, since it changes how a new character plays. |
| 60 | defect | fixed |  | NPCs hold shields at the wrong angle, clipping into the body | Seen standing; unknown in combat. 28 Dec: The owner confirms shields go through the body. Needs screenshots from several sides. 28 Dec: They hung on a marker turned a quarter; now on the arm bone. Before and after pictures of four carriers, standing, walking and with a weapon out. Blocking not seen. Tower shields lie crosswise while the arm hangs. |
| 61 | defect | fixed | telvanni-agents-marker | Fighters Guild, Telvanni agents: the marker points at Eydis, not the agents | Needs a quest target entry (D46). 28 Dec: First of the four agents checked. |
| 62 | request | open | | Trading shows what is equipped, and compares armour and weapons with it | When selling and when buying. |
| 63 | defect | fixed | the-ship-leaves | Seyda Neen dock: after the ship leaves, its ramp and a crate remain | 28 Dec: The ramp and the crate each stand in two places in the data, and the script hid the copies at the wrong one. A script that names a thing now means the first one placed. |
| 64 | defect | fixed | blades-errand-completion | Blades, find Elone: the quest does not complete after finding Elone | Nothing more is needed from Elone. Likely cause, unconfirmed: the errand has its own entry (blades_elone2 1) with no completion rule; only blades_elone 1 has one. 28 Dec: Rules added for all seven of these errands; Elone's checked. |
| 65 | request | fixed | plant-harvest | Forage by activating the plant, without opening an inventory | Only if easy. 28 Dec: Theft of an owned plant not checked. |
| 66 | defect | fixed |  | Thelas Ancestral Tomb: the skeleton stands as a still model and the ghosts are invisible | Also a daedra in the tomb east of Caldera: stands with an arm out and cannot be interacted with. 28 Dec: Ghosts were clipped away as cut-outs, and the skeleton had no idle clip of its own. Seen at Thelas; the daedra east of Caldera was not checked. |
| 67 | defect | open | | Undersides of leaves look ghostly, with upper leaves showing through | |
| 68 | defect | open | | Under water: looking up shows a reflection of the sea floor, not the land above; visibility goes too far | Limit how far can be seen. |
| 69 | defect | open |  | Sarys Ancestral Tomb: the bonewalker by the door falls through the floor | 28 Dec: Not reproduced. |
| 70 | defect | fixed |  | A shock attack (probably a ghost) made no sound | Sarys Ancestral Tomb, room on the right. 28 Dec: Effects now use their own sounds from the data. Cast and hit seen in the log; bolt and area sounds not heard. |
| 71 | defect | open |  | An enemy's shield cannot be looted | 28 Dec: not reproduced with a person's shield. Which enemy was it? 28 Dec: Tried again: every shield drawn on a person is an item on the body. The steam centurion and the ice raider have a shield that is part of the creature itself, which nothing can loot. Perhaps it was one of those. |
| 72 | defect | fixed | | Clothing taken from a body stays on its model | 28 Dec: Also after a reload. |
| 73 | defect | open | | Yasamsi: torches and campfires are heard but show no flames | |
| 74 | defect | fixed | bodies | Dead creatures never despawn, and new ones do not appear | A rat killed a day earlier was still there. 28 Dec: Those who come back do so after three days, unless the player is watching. Bodies that do not come back stay. |
| 75 | defect | fixed | format test | Enemies are dodged just by walking backwards | Check reach and speed against the original; may be as intended. 28 Dec: People run at the speed the game rules give them and keep closing in during a swing. The player still outruns them. |
| 76 | defect | fixed | arriving-below-deck | Grytewake, lower level: arriving puts the player above the door, out of bounds | Should be under the hatch; suspect the arrival point is not used. 28 Dec: The search for the floor began above the low ceiling and found the deck over it. |
| 77 | defect | open |  | Dialogue offers topics that should be hidden (Velfred the Outlaw: Ash Statue, but no statue) | Compare topic conditions with the original; many NPCs seem to have too many topics. 28 Dec: the game's own data offers this topic to anyone who has heard of it, and has no statue there. Not changed. 28 Dec: Checked again in the data: Velfred's answer asks that the player carries no ash statue, so it shows to anyone who knows the topic. The dialogue code follows that. Not changed. |
| 78 | defect | fixed | followers | Velfred's crew did not attack along with Velfred | Possibly a script or ally rule. 28 Dec: Those who follow someone fight on their side. |
| 79 | request | open | | Vary the pitch of animal and weapon sounds, if the original does | Check what the original does first. |
| 80 | request | open | | Mounts, such as a guar, kagouti or kwama | No horses: Morrowind has none. A feature of ours, so optional. |
| 81 | request | open | | Map: swamp water should not be blue, and the terrain should look as it does in game | |
| 82 | defect | fixed | | Enemies who are attacking can be talked to | 28 Dec: Checked in the game. |
| 83 | defect | open | | Lag when panning the camera in rain | Improved after going into a building and out again. |
| 84 | request | open | | Training should pass time, with the same fade as sleeping (D40) | Check that the original passes time, and how much. |
| 85 | defect | fixed |  | A slaughterfish swam out of the water to attack, in a cave | Not tried in outdoor water. 28 Dec: Fish stay in the water. Tried in open water only, not in that cave. |
| 86 | defect | fixed | | Resting or waiting is allowed with enemies nearby | 28 Dec: Also refused when someone near would attack on sight. |
| 87 | request | open | | A live test link to the running game (state and commands), possibly over MCP | After the scripted tests. For exploring and for comparing with another implementation, which is only ever run, never read. |
| 88 | defect | open |  | Characters move stiffly | Reported 28 Dec. Clips switch at once with no fade (UAshPoseComponent::Play), and one clip drives the whole body. Fade between clips first; then upper body separate from legs, feet on slopes, heads turning. New clips come later, from packs (docs/packs-and-mods.md). 28 Dec: A short fade between clips is built, not looked at for smoothness. Upper body, slopes and heads turning are still to do. |
| 89 | defect | fixed | lava-is-waded-in-and-burns | The player seems to hover above lava | Found while fixing D37. The surface you stand on is 60 cm or so above the one drawn. 28 Dec: The box above the surface only tells walkers to keep out; it was taken for solid. The floor is 42 cm under the surface, and still burns. |
| 90 | request | open |  | Option: smooth the player's own original models when they load | From the art project, 28 Dec. Keep hard edges, texture layout and collision; nothing altered is handed out. Would improve everything no pack covers. First try one building and one rock: measure loading time and look for gaps between neighbouring pieces. After pack loading. |
| 91 | request | open |  | Lower, warmer sun and light haze, starting with Seyda Neen | From the art project, 28 Dec: `../ashlands-art/docs/art-direction-seyda-neen.md` (draft). Look at it after batch 3, with the bright interiors (D55) and shine (D56), since each changes how the others look. The grass it asks for is D25. |
| 92 | request | open |  | A setting to switch the atmosphere between "classic" and "unreal" | From the owner through the art project, 28 Dec; "ideally", no deadline. Covers sun and light, haze and fog, sky and ground grass. Classic stays close to the original; unreal follows `../ashlands-art/docs/art-direction-seyda-neen.md`. Build D91 and D25 behind it. Fixes to faults (D55, D56) apply to both. Decided 28 Dec: art packs keep their own on/off setting. |
| 93 | defect | open | loot | A looted body still wears the armour that was taken | 28 Dec, from the owner. Should come off the model at once, also with take all, on return and after loading. 28 Dec: Not reproduced: taking one piece, taking all and loading each undressed the body. The owner may have played a build from before the fix (6b70e42). Please try again. |
| 94 | defect | fixed | signs-swing | Outdoors, something tries to move fixed objects every frame | 28 Dec, from the logs: six objects in Seyda Neen, each warning in every frame ("has to be Movable"), so whatever should move there stands still. Find which script or part of the game does it. 28 Dec: Scripts that turn or move scenery, above all the swinging signs and lanterns. A thing becomes movable when a script first moves it, and nothing else does. |
| 95 | defect | fixed | | Calculated spells cost up to twice their magicka | 28 Dec, found by the new test suite. One second too many was counted. All 715 calculated spells now cost what their records say (`magic_calculated_costs_match_every_record`, case `calculated-spell-cost`). Prices and made spells change with it. |
| 96 | defect | fixed | opening-holds-the-player | The player can walk before the opening allows it | 28 Dec, found by the test suite (`opening-holds-the-player`). The `CharGen` script should take the controls away, but seems never to run. 28 Dec: The game's `Main` script never ran, so neither did the opening's, nor `Startup`, which hides about a hundred people and things until their quest brings them out. Games saved before this are put right when loaded. |
| 97 | defect | fixed | save-keeps-doors-open | A door opened by hand is shut again after loading | 28 Dec, found by the test suite (`save-keeps-doors-open`). We expect it to stay open; what the original does is not checked. 28 Dec: The save now holds which doors stand open. Remembered locks and doors also hold outdoors (`gates-outdoors-remember`). |
| 98 | defect | fixed | arrest-and-jail | After "Go to Jail" the guard's conversation is still open | 28 Dec, noticed while writing tests. Goodbye closes it. 28 Dec: Going to jail ends the conversation. |
| 99 | defect | fixed | save-keeps-the-torch | A held torch and its remaining burn time are probably not saved | 28 Dec, from reading the code; not tried. 28 Dec: It was not saved. The light in hand and what is burnt of it are now. |
