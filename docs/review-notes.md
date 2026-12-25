# Review notes

## Theft and sneaking (2026-12-25)

Hold Left Ctrl to sneak. Activate someone while sneaking to go through their pockets.
. Take something marked (owned) with someone watching: your bounty goes up and a guard comes.. Take something with nobody looking: nothing happens, but paying a later fine still removes it.. Sneak up behind someone and lift something cheap; try from the front to get caught.. Sneak up and strike: "Critical Damage".. Rest below level 15: no assassin.

In my console tests: theft seen and fined, the stolen cup removed, pickpocketing from front and back. Not tried: the
Left Ctrl key itself, how sneaking looks and feels, sneak attacks, owned containers, faction property.

Known gaps: no sneak icon, so you cannot tell whether you are noticed; owned doors and beds are free to use.

## World script functions (2026-12-25)

Scripts can now move people and things, place new ones, and change weather, factions and the like. These changes are
saved with the game.

`Ash.Run [@id] <line>` runs one line of script, for checks: `Ash.Run PlaceAtPC rat 1 150 0`,
`Ash.Run @arrille SetScale 1.3`, `Ash.Run PositionCell 0 0 128 0 Addamasartus`.
. Place a rat and a bottle with PlaceAtPC, save, load: both are still there.. Play quests that move people (many Tribunal and Bloodmoon ones): they should appear where the story says.. Rest with Tribunal in play: a Dark Brotherhood assassin can wake you (this is in the original).. The Imperial and temple quests that teleport you should fade and arrive correctly.

In my console tests: placing, dropping, deleting, angles, level, fight setting, save and load, and moving the player
to a cave and outdoors. Not tried: an NPC moved by a real quest, HitOnMe on the Heart, soul gems, faction reaction
and weather changes beyond running without errors.

Known gaps: no map screen for ShowMap; fight and flee settings last only while the actor is loaded; no movies
(PlayBink), werewolf or resist functions.

## NPC behaviour and ranged combat (2026-12-26)

Hold the right mouse button with a weapon or fists ready to block. With a bow or crossbow, hold the left button to draw.

1. Block with and without a shield against someone in front of you.
2. Buy or find a bow and arrows; shoot something near and far. Check how the bow looks in your hands and how the
   arrow flies (I never saw one mid-flight).
3. Try a thrown weapon and a crossbow.
4. Attack someone in a shop and run upstairs: they should follow.
5. Run from a fight round a building outdoors: they should find the way round.
6. Fight a mage (Balmora, Guild of Mages, Estirdalin casts Frostbite). Spells burst into sparks of their colour, with the school's sound (no casting animation yet).
7. Badly hurt a timid townsperson: they should run.
8. Escort and follow quests: check the companion keeps up through doorways and over bridges.

In my console tests: following up and down Arrille's stairs, the player's bow, blocking, an NPC archer, an NPC
casting Frostbite and one fleeing. Not tried: the right mouse button itself, crossbows, thrown weapons, outdoor paths
over long distances, escort quests.

Known gaps: NPCs open unlocked swinging doors when they walk into them (not yet tried in play), and use
a swinging animation where the original has a drawing one.

## Magic (2026-12-25)

M opens the magic menu (pick a spell, scroll or enchanted item), Q casts it. Potions, ingredients and scrolls are also
used by clicking them in the inventory. There is no casting animation or spell art yet: a bolt is a glowing ball.

1. New character: the magic menu lists your race's and birthsign's powers and spells, and abilities under
   "Working on you".
2. Drink a potion (Arrille sells them): it leaves the inventory and shows in the magic menu with a countdown.
3. Eat an ingredient.
4. Buy a spell: Balmora, Guild of Mages, Masalinie Merian, "Spells". It appears in your magic menu.
5. Cast a target spell (Fireball) at someone or a wall. At a person it is assault.
6. Cast a healing spell when hurt. Cast until magicka runs out; rest to get it back.
7. Use a power twice: the second time it says once a day.
8. Water Walking on the Seyda Neen shore; Levitate (look up and walk forward; Space rises).
9. Open on a locked door (too weak a spell says so).
10. Mark, walk away, Recall. Almsivi or Divine Intervention from outdoors.
11. Read a scroll from the inventory.
12. Equip an enchanted weapon and hit something; equip an enchanted ring with a constant effect.
13. Save with effects running, load, and check they are still there.
14. Get paralysed or silenced if you can find a way (some creatures and traps).

In my console tests: potion, racial abilities, fireball, spell buying, a scroll, an on-strike sword, levitation, water
walking, Almsivi Intervention and save/load. Not tried: the M and Q keys and mouse, locks, Mark/Recall, charm, calm,
frenzy, paralysis, constant-effect items, "when used" items, script casts.

Not done: summons, bound weapons and armour, invisibility, reflect, absorption, soul trap, spellmaking, enchanting,
NPCs casting. Spells that only do those are marked "not working yet".

## Factions and services (2026-12-25)

Talking to someone now shows **Persuade**, **Barter**, **Training** and **Travel** buttons when they offer them.
**T** rests (beds too). Guilds can be joined and ranked up in, and dialogue knows your rank.

One choice to check: levelling follows PLAN.md §5, so there is no attribute picker. An attribute rises by 1 for every
2 points gained in its skills, and each level adds Luck +1. The "2" is my number.

### Test list

Run `.\launch-test.ps1` and use the mouse. To give yourself money, open the console (`) and type `Ash.Give gold_001 500`.

| # | Do this | Expect | Checked by me |
|---|---|---|---|
| 1 | Seyda Neen, Arrille's Tradehouse: talk, **Barter**, buy a scroll | Item moves to you, your gold falls, theirs rises | Yes (console) |
| 2 | Sell him something (a weapon or potion) | It moves to him, you get gold | Yes (console) |
| 3 | **Persuade**: Admire, then Bribe 10 a few times | Success or failure line, disposition changes | Failures only |
| 4 | Persuade: Taunt someone until disposition is very low | They may attack you; no bounty for defending | **No** |
| 5 | Seyda Neen silt strider (Darvame Hleran): **Travel** to Balmora | You arrive on the Balmora platform, hours pass, gold paid | Yes |
| 6 | Balmora, Guild of Fighters: ask Eydis Fire-Eye to **join** | "You have joined", greeting then calls you Associate | Yes |
| 7 | Ask Eydis about **advancement** | Refused until you have done duties | Yes |
| 8 | Do a Fighters Guild duty, then ask to advance | Promotion, "%PCRank" text reads correctly | **No** |
| 9 | Hasphat Antabolis downstairs: **Training** | One skill point, two hours pass | Yes |
| 10 | A Mages Guild guide: **Travel** | Arrive inside the other guild, no time passes | Yes (Balmora to Ald-ruhn) |
| 11 | Press **T**, rest 8 hours | Clock moves, health and magicka return | Menu yes, key **no** |
| 12 | Use a bed | The rest menu opens | **No** |
| 13 | Raise major skills 10 times (fight, or `Ash.Skill 5 12`), rest | "You are now level 2" | Yes (console) |
| 14 | F5 after joining and buying, then F9 | Rank, gold, level and stock are kept | Yes (console) |
| 15 | Talk to people around Seyda Neen and Balmora | Greetings are sensible (disposition is now calculated) | **No** |

"Console" means I drove it with console commands and read the log and screenshots; I did not click with the mouse.

Not done: spells, enchanting and repair services; reputation affecting disposition; expulsion for crimes against your
own guild; no-sleep areas and rest interruptions; followers travelling with you.

## Saved games (2026-12-25)

F5 saves, F9 loads, and dying loads your newest save. The game also saves by itself every 5 minutes of play and a
second after you go through a door (three rotating slots). Saves are in `Ashlands/Saved/SaveGames`.

To try: pick something up, F5, drop some health or walk elsewhere, F9. Then go through a door after a minute of play
and check that a file called `autosave1.ashsave` appears.

Tested with console commands, not the keys: indoors and outdoors in both directions, health, gold, time, position,
loading after death, and both autosaves. **F5 and F9 themselves are untested** (the engine uses them for debug views
by default; `Config/DefaultInput.ini` removes that).

Not saved yet:

- Where people and moved objects are: they go back to their starting places.
- Fights in progress and hostility: after loading, nobody is still attacking you.
- Stat changes that scripts made to people other than you.

**Escape** opens a small menu: continue, save, load the last save, new game, quit. (Also untested as a key; `Ash.Menu`
opens it.) There is no list of saves yet; the console command `Ash.Load autosave2` loads a particular one.

**Music** now plays from your `Music` folder: explore tracks, and battle tracks while someone is fighting you. The
volume is `Ash.MusicVolume` (0.4; 0 turns it off). I checked the track changes in the log, not by ear.

The scripts the data files mark to run from the start of a game now run, and a save remembers which game files it was
made with (a mismatch is logged).

## 2026-12-24, overnight

The game now builds everything it shows and plays from your own Morrowind files: places, people, sky, sea, distant
land, sounds and voices. It ran with `Ashlands/Content/Morrowind` moved away entirely.

### To try

Outdoors, starting in Seyda Neen:

```powershell
.\launch-test.ps1
```

A new game from the prison ship:

```powershell
.\launch-test.ps1 imperial_prison_ship
```

Fixed since your last test: the first left click draws the weapon (the next one swings), and the constant creaking
is gone.

### What to look for

- **Interiors** are lit a little differently: less orange than the converted ones, about the same brightness.
- **Hitches while walking** across cell borders, now that cells are built as you go (about 17 ms of terrain per cell,
  plus its objects, one cell a frame).
- **Sounds**: footsteps, doors, weather, voices and region ambience should all be there. I checked them by logs and
  signal levels, not by ear.
- A tutorial or message box pauses fights while it is open, as in the original.

### Known gaps

- Leaving a building for the first time takes about 3 s; later exits are instant.
- Weapons attach to people who fight in this mode (checked in the log; have a look that they sit right in the hand).
- A packaged build (not needed yet) would lack some special collision shapes and two engine assets.

### Decisions I made that you might want to change

- **No disk cache yet** (plan step 7). Profiling showed a third of the build time was spent on something nothing used;
  removing that bought more than a cache would for now. See architecture.md §6.
- **The converter is gone** (2026-12-25, as you asked), with the code that loaded its output and about 4 GB of
  converted files. The game reads only your original files.
- **First-person arms** are now the original ones: your race and sex, worn gloves and sleeves, and the original
  animations for drawing, walking and attacking. Please check how the dagger sits and how each attack reads.

## Opening quests, map and compass (2026-12-25)

Played by script from the prison ship to Caius's second order: character creation, Gravius, the silt strider to
Balmora, joining the Blades, Hasphat's puzzle box from Arkngthand, the report back, and Sharn gra-Muzgob named next.
Places were reached by console teleport, so the walks between them, the doors on the way and the fights in Arkngthand
are not tested.

### To try

1. Start a new game and walk the whole chain above by hand.
2. Press Escape outdoors: people, sounds and the clock should hold still until you choose Continue.
3. Press N for the map once the game has given you menus. Drag, zoom with the wheel, close with N or Escape.
4. Watch the compass along the top: gold marks are places you know, grey ones are unnamed places close by.
5. Go into a cave or ruin from outdoors, come out, and look for its mark on the map.
6. Distant scenery should now be textured rather than plain grey.

### Known gaps

- No local map indoors.
- Hasphat's handover is under the topic "Favor", which is easy to miss (the original does the same).

## Quest markers and the 3D map (2026-12-25)

The map (N) is now a tilted relief: drag to move, right drag to turn and tilt, wheel to zoom from a few hills to the
whole island. Blue marks show where the newest quest goes next; where the original expects you to ask around, it is a
circle. Markers are worked out from your game files, with corrections in
`Ashlands/Content/Ashlands/Data/quest-markers.txt`. The pause menu turns them off.

Sharn gra-Muzgob's errand also played by script: the skull from Andrano Ancestral Tomb, the "Errand" topic, the
notes back to Caius. In Arkngthand the bandit attacks, you can hit back, and the doors work both ways.

### To try

1. Open the map: drag, turn, tilt and zoom. Say if the mouse directions feel backwards.
2. Start a new game and follow the blue mark through Caius's first two errands.
3. Turn markers off and on from the pause menu.
4. Walk to Arkngthand and Andrano tomb, neither of which I walked.

### Known gaps

- Only the opening has hand-written corrections, so later markers may point at the wrong person.
- The map has land and water only: no roads, buildings or names for regions.

## Locks, books, carrying, drowning and loading (2026-12-25)

- **Locks:** a key you carry opens its door or chest. Otherwise your best lockpick opens it if your Security (with a
  little Agility and Luck) times the pick's quality reaches the lock level. No dice. A locked thing says how far you
  can manage.
- **Traps:** a probe disarms them on the same rule; without one the trap's spell hits you.
- **Skill books** raise their skill the first time you read them.
- **Carrying** more than five times your Strength roots you; the inventory shows the limit.
- **Drowning:** twenty seconds of air, a warning, then harm.
- **Journal:** the Quests page has a Follow button that picks which quest the markers show.
- **Pause menu:** "Load game" lists your newest saves.

### To try

1. Pick a chest in Arrille's Tradehouse with and without a lockpick (the owner minds if you take things).
2. Read a skill book such as "The Locked Room".
3. Take more than you can carry, then drop something.
4. Dive and stay under.
5. Follow a different quest from the journal and watch the blue mark change.
6. Load an older save from the pause menu.

### Known gaps

- Picking a lock in front of a guard is not a crime yet.
- No breath meter, only the warning.
- Still missing for longer play: alchemy, repair, recharging, respawning, and a title screen.

## Controller, menus and crafting (2026-12-25)

- **Xbox controller:** left stick moves, right stick looks, A uses, B opens the character menu, X draws, Y jumps,
  RT attacks, LT blocks, RB casts, LB journal, View map, Menu pauses, D-pad quick keys, stick clicks run/sneak. In
  menus the D-pad or left stick moves a gold highlight, A selects and B backs out. The full list is under
  **Controls** in the pause menu and the options.
- **Title screen** on a plain start, and an **Options** window (mouse, field of view, volume, graphics, autosave,
  quest markers).
- **Character sheet** (C) and **quick keys** (1 to 9 over an inventory or magic row; 1 to 4 on the D-pad).
- **Alchemy:** use a mortar and pestle from the inventory. No failure roll.
- **Wear and repair:** weapons and armour lose condition; use a repair hammer from the inventory.
- **Sleeping outdoors** can wake you to a creature. **Picking an owned lock** in front of someone is a crime.
- Test runs now keep their saves in `Saved/SaveGames/Test`.

### To try with the controller

1. Start the game, choose with the D-pad on the title screen.
2. Walk, look, open a door (A), talk to someone and pick topics, leave with B.
3. Draw (X), attack (RT), block (LT), cast (RB).
4. B menu: inventory, magic, map (left stick moves, right stick turns, triggers zoom), journal (LB/RB pages).
5. In magic or inventory, flick the right stick over a row, then press that D-pad direction in game.
6. Menu button: pause, load, options, controls.

### Known gaps

- The controller was tested by injected button presses, not a real pad: stick feel and speeds need your hands.
- The character's name cannot be typed with a controller (the default stays).
- Condition is kept per kind of item, not per copy. Merchants do not repair yet.

## Fixes and gaps closed after the plan review

- [ ] Get a message box while a conversation or the inventory is open and dismiss it: the window underneath keeps
      the cursor and the controller.
- [ ] Controller: attack while pushing the left stick sideways (slash) or forward (thrust).
- [ ] Sneak up and strike an unaware enemy: "Critical Damage", and it really hits four times as hard.
- [ ] B does nothing while a conversation asks you to choose an answer.
- [ ] Sneak through a door: you arrive standing.
- [ ] Talk to Creeper (Ghorak Manor, Caldera).
- [ ] Inventory: R (controller Y) drops the highlighted item, Shift+R the stack. It stays where it fell after a save.
- [ ] Loot placed in dungeons that comes from a random list is now there.
- [ ] A merchant will not buy back what you stole from them.
- [ ] Quests that move, hide or set up people far away should now work (they used to do nothing).
- [ ] Pause menu, Save game: make a new save or replace an old one.
- [ ] Summoning spells bring a creature that follows you and fights your attackers until the spell ends.
- [ ] Bound weapons and armour appear equipped and vanish when the spell ends.
- [ ] Invisibility and strong chameleon hide you; feather and burden change what you can carry.
- [ ] Speed and Athletics set how fast you move, Acrobatics how high you jump; long falls hurt.
- [ ] Dungeon creatures you killed are back when you return after three days; named people stay dead.
- [ ] Soul Trap a creature as it dies with an empty soul gem in your pack; use the filled gem to enchant (free), or
      pay an enchanter. Spellmakers build spells from effects you know.
- [ ] Smiths offer Repair.
- [ ] Every skill gain fills the level meter (major 1.5, minor 1.25, other 1; 10 makes a level). Resting brings up
      the level-up screen: pick three attributes, with x1 to x5 from what you practised. Armour skills and
      Unarmored improve according to where you are struck.
- [ ] Anyone told to follow or escort you comes through doors, on journeys, and across the wilds; still with you
      after a save and load.

## Test list: magic, menus, animation and combat batch (none of this is checked by hand)

- Magic: Demoralize, Rally, Command; Reflect and Spell Absorption; Detect Animal/Enchantment/Key (compass);
  Disintegrate, Blind, Sound, Telekinesis; recharge at a soul gem; Azura's Star comes back empty.
- Options: Key bindings page (rebind, restore defaults), difficulty, music volume.
- HUD: weapon and spell names bottom right, effects top left, Hidden/Seen while sneaking.
- Fights: hit and death variety; archers' shooting animation; knockout at no fatigue; hurt NPCs drinking potions;
  a follower joining in.
- Jail: skills slip for the days served.
- Torches: use one from the inventory to light it, again to put it out; it burns away in time.

## Audit fixes to try in play (2026-12-25)

- Attack a ghost with a plain weapon: it should say the weapon has no effect.
- Wear two rings. Run until tired. Jump (costs fatigue).
- Town: the rest key offers only waiting. Elsewhere: sleep, heal and level up.
- Walk past townspeople: they should turn and greet you. Start a fight and listen for shouts.
- Commit a crime in front of a witness; harm a guild member while in that guild (expulsion).
- With a bounty of 5000 or more a guard attacks on sight. Jail should leave you outside a prison, stolen goods gone.
- Flee a fight through a door: the enemy should follow.
- A follower: run ahead (they run too); if their script allows it, the dialogue offers Share.
- Cast Open on a locked chest.
- Catch porphyric hemophilia, sleep on three days: vampire; the sun then burns.
- Bloodmoon: the werewolf change, claws, and change back.
- Move a quest object or drain water by script, save, leave, reload: it stays.

## Play test from a new game (2026-12-25)

Run `.\launch-test.ps1`, then choose New game on the main menu: it starts on the prison ship.

- Census office: the class list ends with "Make your own...".
- Map (N): L (or X on the pad) switches between your surroundings and the world. Indoors it opens on the surroundings.
- Hover over items in the inventory and barter screens to see what they do. Barter's first row haggles.
- Caps Lock toggles always run; Z walks on by itself.
- Options: voice volume, subtitles, full screen, brightness.
- Use a repair hammer: you pick what to mend. Rest offers 1 to 24 hours.
- Open a body: "Dispose of Body". Plants and full containers refuse things.

## Play-test fixes (25 Dec)

Retest with the controller:
- Race, class and birthsign menus: A on the highlighted row again, or X, goes on.
- Window buttons now show their controller button (X, B, LB). Containers: X takes all; LB disposes of a body.
- Right stick scrolls a conversation and a book.
- Steal something in the census office before you have your papers: the guard should not stay on you.
- Activation needs the crosshair on the thing, within about 2.5 m.
- Birthsigns and races list what each power does.
- Doors outside name the place.
- The prison ship stays at the dock (our choice; the original removes it).
- The falling wizard near Seyda Neen falls (the script function Fall was missing).
- Water: the sea now jumps to follow you far less often. Flicker not reproduced here, so please watch for it.
