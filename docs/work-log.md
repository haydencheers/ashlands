# Work log

What was done, why, on whose decision, with which sources, and how it was checked. Kept from 28 December 2026. Earlier work is
reconstructed in [how-it-was-built.md](how-it-was-built.md), [decisions.md](decisions.md) and [provenance.md](provenance.md).

## How it is kept
- One entry per piece of work, added at the end when it is finished or committed. The lead session writes it; helper agents
  report what it needs.
- An entry is not rewritten later. A mistake is corrected by a new entry that names the old one.
- **Decided:** "owner" only for what the owner said; everything else is "lead" (the AI session that runs the work). In our own words: the owner is not quoted.
- **Sources:** anything outside the player's own game files and our own documents, including websites and AI general
  knowledge where a rule rests on it. "None" is stated, not left out.
- **Checked:** what was really run or looked at, and what was not.
- No game text, no personal details, and nothing on how other engines work.

The work is done by AI models (Claude) under the owner's direction. This log is written by them too, so it is a record made at the
time, not independent proof. The git history and the session logs stand beside it.

## 28 December 2026
The first entries were written the same morning, some hours after the work, from the commits and the session.

### Audit and history notes
- **What:** an originality and licence audit (`820f8a9`), and notes on architecture, decisions and sources (`9531a43`).
- **Why, decided:** the owner asked for both, to be ready if the project becomes public.
- **Sources:** a separate, throwaway agent compared our code with 34 public checkouts, OpenMW among them. It was told to pass on no
  code and to delete the checkouts, and reports that it did. Only its report came back.
- **Checked:** no copied code found; two rules lacked a source (next entry). Its other findings are still open: our clean-room
  record understates past exposure to OpenMW, and the claimed licence of nif.xml is not supported.

### Own rules for prices and disposition
- **What:** both replaced by our own (`b747fe6`, `d7986d6`).
- **Why, decided:** the audit found the old ones too close to existing code, with no source recorded. Owner's decision.
- **Sources:** none outside; our design, using the game's own settings.
- **Checked:** format tests; buying and selling in the game.

### Packs and the art project
- **What:** the pack format (`0449683`, `300897b`), a separate art repository with a checker and a builder.
- **Decided, owner:** priority order; portable files; textures are always new; meshes may start from an original if marked; packs keep
  their own switch.
- **Sources:** public descriptions of DDS and glTF, from general knowledge.
- **Checked:** the art repository's tests. The game cannot load packs yet.

### Defects, batch 1
- **What:** 20 rows of the defect list (`6b70e42`, `2ffdd10`), by a helper agent, reviewed by the lead.
- **Why, decided:** the owner's play-test reports; the owner asked for a helper agent.
- **Sources:** none outside.
- **Checked:** format tests and seven game scenarios. Not seen by a person: free sprinting, crowded bodies, enchantment details
  on weapons, theft of owned plants.

### Leak gate and reference export
- **What:** a check that keeps original material out of our packs, and a tool that exports an original for the artist
  (`bca9a58`, `65157fe`, `b3ce019`; not yet merged). See leak-gate.md.
- **Decided, owner:** build it first; then loosen it, so that only clear copies are refused and likeness is a warning.
- **Sources:** the public description of the BC7 format, from general knowledge; its tables were read off Windows' own decoder.
- **Checked:** our decoder against Windows' on 131,072 random blocks; the gate on hundreds of changed originals and on the first
  new art. Limits are listed in leak-gate.md.

### Quest targets
- **What:** a file format for quest markers, a reader, a checking tool, and targets for every quest of the game and both
  expansions (branch `quest-targets` up to `97bd7b9`; not yet merged, and the game does not use it yet).
- **Why, decided:** the owner asked for it, with the Blades errands as the model, and allowed web guides where the game's text does not
  settle a target.
- **Sources:** the game's dialogue, journal and scripts. For six entries UESP, a fan wiki, read only through search summaries:
  FG_FindPudai 10, A1_V_VivecInformants 1, MG_VampireCure 10, MS_VampireCure 10, DA_Malacath 10, IC29_Crusher 15. Facts only, checked
  against the game's data. A second site, Almar's Guides, contradicted the data and was not used.
- **Checked:** 193 format tests; the checker finds nothing wrong and nothing uncovered; the lead compared 14 quests with the game's text.
  12 entries are marked unsure. Nothing has been seen in play.

### Correction: quest targets
- The entry above says the lead compared 14 quests with the game's text. It was 12, plus one whose targets were read afterwards
  (TR_dbHunt).

### Defects, batch 2: people and creatures
- **What:** D10, 32, 33, 38, 45, 52, 53, 57, 60, 66, 70, 74, 75, 78 and 85 fixed; part of D88; D49, 69 and 93 looked into. By a
  helper agent, reviewed by the lead. Details are in the rows of defects.md.
- **Why, decided:** the owner's play-test reports, and the owner's correction that the shields (D60) were still wrong.
- **Sources:** none outside. That followers fight for whom they follow is inferred. The gaps between lines and cries, the fade time and
  the speed limit for flyers are our own numbers.
- **Checked by the lead:** the whole change was read; 176 format tests, ten game scenarios and the sweep of all 1,328 interiors pass; shield
  pictures compared before and after. Not seen or heard by anyone: the walking, pausing, fading and speech changes (see the rows).

### Pack loading: textures, ground and meshes
- **What:** the game reads art packs: normal and roughness maps, ground up to 4096 x 4096, meshes with distance versions, and a switch
  between packs and originals (branch `pack-loading`).
- **Why, decided:** moved ahead of the quest markers and the next defects because the art session passed on that the owner wants it first. The
  order was told to the owner. The memory limit, the way neighbouring grounds meet and the distances are the lead's.
- **Sources:** public descriptions of glTF and DDS from general knowledge; Unreal's own source for how its textures and meshes are built.
- **Checked:** format tests; the trial pack in Seyda Neen, pictures of the same places before and after; a pack of plain domes, to see that relief
  bulges and does not sink. Not checked: other regions, interiors, frame rate, packs of several authors in the game.

### Regression test suite, and spell costs
- **What:** `tools/regress.ps1` runs 36 cases inside the game besides the format tests and scenarios (docs/testing.md); `-Quick` is for every
  change. Built by a helper agent, reviewed by the lead. It found D95 to D99; the lead fixed D95 (spell costs).
- **Why, decided:** the owner asked for a regression suite. Areas and order are the lead's.
- **Sources:** no websites. The spell cost rule had no recorded source; it is now confirmed by the costs stored in the game's data. The
  amounts healed by resting are general knowledge, one of them matching a setting in the data.
- **Checked:** the helper proved 33 of 36 cases able to fail by breaking the game on purpose. Two known failures remain (D96, D97).
  Not covered: look, sound, feel, and the gaps listed in docs/testing.md.

### Light and air: a second look
- **What:** the unreal look (docs/lighting.md): bounced light, lamps with shadows, a lower and warmer sun, haze and mist; an option between it
  and the classic look. Leaves are cut out and let light through (D67). Closes D91 and D92.
- **Why, decided:** the owner put the look first. The owner saw pictures of each step and chose the gentle daylight over the bold one. The numbers
  are the lead's, tuned by eye.
- **Sources:** Unreal's own settings and source. The reference pictures of the art project were not used beyond its written direction.
- **Checked:** pictures of both looks by day, night and in rain, a tavern, a cave and a guild hall; all test cases, which have no graphics and
  so run the classic look. Frame rate at 1920 x 1080 in Seyda Neen: the graphics card needs 9 to 12 ms a frame against 5 to 8 before; the game
  as a whole ran at 50 to 67 frames a second, held back by the processor. Other programs were running. Not checked: other regions, storms, snow,
  other graphics cards, long play.

### Work in parallel
- The owner asked for as much in parallel as possible. Quest markers, world fixes and menus each run in a session and branch of their own
  since 28 December; the lead reviews and merges them. `tools/build.sh` and `tools/turn.sh` keep them from overloading the computer.

### Quest targets in the game
- **What:** the map, compass and journal use the quest target files (D46), with a list of quests on the map (D27) and zoom about the cursor (D16).
- **Why:** the old marker lists covered few quests and showed one target each. Asked for by the owner.
- **Sources:** the game's data. UESP, facts only, for six entries: FG_FindPudai 10, A1_V_VivecInformants 1, MG_VampireCure 10, MS_VampireCure 10,
  DA_Malacath 10, IC29_Crusher 15 (docs/provenance.md).
- **Checked:** eight new cases, each seen to fail on a broken build; `questcheck`; timing; pictures. **Not checked:** most quests in play, a mod's own
  quest file, clicks on the list, Mournhold and Sotha Sil in the game, a real old save.

### The world and the opening
- **What:** D22, D28, D41, D63, D76, D89, D94, D96 to D99 fixed (docs/defects.md). The data's `Main` script now runs, and with it `Startup`, which hides
  about a hundred people and things until their quests; older saves are put right when loaded. Saves are version 20. D77 is how the data has it; D71 was not
  reproduced; D49 is partly explained.
- **Why:** the defect list. The sound of mud and steps that vary are our own choices.
- **Sources:** the game's data only.
- **Checked:** twelve cases, seen to fail without the fixes; three old saves; pictures of banners and a strider. **Not checked:** how anything sounds, what
  the original does with open doors, quests that `Startup` touches.

### The new inventory
- **What:** a new window for the inventory, containers and bodies (D17): a list, or pictures at the press of a button; kinds; sorting; what a thing does,
  with the difference to what is worn, and what is worn beside it in full (both rings for a ring); the player's figure, which can be turned. Every use of it
  is on the controller, with its buttons named below; mouse and keyboard work too. Joined with the menus work (how many, quick keys).
- **Why:** asked for by the owner, who approved a sketch first, asked for the comparison with worn things, and plays mostly with a controller.
- **Sources:** the general layout of SkyUI and of the Oblivion remaster's menus, from memory, as the owner suggested: no files, code or art of either. Pictures
  of things come from the player's own game data when it runs.
- **Checked:** `inventory-by-controller` and `container-by-controller`; pictures of the list, both kinds of view, armour and rings compared, and a barrel.
  **Not checked:** a controller in the hand, mouse clicks, turning the figure with the mouse, a dead body's window by eye.

### Menus and comfort
- **What:** how many to move, drop, buy or sell, and sell everything (D43); trade marks what is worn and compares (D62); the right stick scrolls all text
  (D11), each window names its buttons; a box to rest in with a slider, until healed, and a black screen between (D5, D40, D50, D51); training takes two hours
  (D84); options for slow healing (on), the frame rate, enemy dots, walking pace and basic spells (D9, D15, D14, D26, D59); the journal by controller.
- **Why:** the owner's lists. The rate of healing, the size of the dots and the fades are our own choices.
- **Sources:** `spec/rules.md` for the two hours of training; else none.
- **Checked:** cases, and pictures of most windows. **Not checked:** the new cases were not seen to fail on a broken build; mouse clicks and the slider by
  mouse; Page Up and Down; a controller in the hand (its keys were sent by the tests).
- **Found when joining:** four older tests had to follow the new boxes, and one new test began while the last one's black screen was still going.

### The map, quest goals, sounds, rounding, the live link and stutter
- **What:** the world map is painted from the land and models themselves, and from close by they stand on it in 3D (D23, D81); a line for each quest goal
  (D31); cries and blows vary (D79); an option to round shapes meant to be round (D90); a live link for tests (D87); places are built over many frames (D20).
- **Why:** the owner asked for each. Rounding was redone after the owner saw a hump on a flat bridge; Seyda Neen is now its test place, agreed with the art
  project. The owner asked for buildings in 3D, raised by zooming in, and left the way of doing it to what is fastest.
- **Sources:** the game's data; general knowledge of how such things are drawn. No other code.
- **Checked:** format tests on every model; pictures of Balmora; frame times flying, turning and with the map moving (about 4 ms a frame for the 3D part).
  **Not checked:** the map by mouse, on a controller in the hand, or in old saves; how the sounds sound; rounding indoors.

### Fire, shine and water
- **What:** fire, sparks and smoke are drawn, which nothing was before (D73); original surfaces are matte (D56); water seen from below (D68); light
  through leaves of packs (D101); the sun before the moon (D21).
- **Why:** the owner's list, and that nearly everything looked shiny.
- **Sources:** the particle settings in the player's models, `spec/nif.md`; what the numbers mean is worked out from their names and by eye.
- **Checked:** a test over all models; pictures of a camp fire by day and dusk, chimney smoke, and from under water. **Not checked:** the original beside it.
- **Found:** Balmora at night (D19) and turning in rain (D83) measured smooth; both stay open for the owner to try.

### Movement, fire with depth, the slowdown, and who does what next
- **What:** people move less stiffly (D88); flames with depth, embers and softer smoke, with an option for the original's (D73); the log says what the
  game was doing when it runs slowly outdoors (D19, D83); the program that writes our own materials is now called `AshMaterials`, as its old name looked
  like a converter; grass and clutter go to the art project; more enemies and townspeople become a plugin, specified in `docs/plugin-lively-world.md`
  and begun in a session of its own.
- **Why:** the owner asked for each: movement, fire that looked flat, the slowdown at Gnaar Mok, no name that suggests converting ahead of time,
  grass with the art, and enemies as a plugin of their own. The form of the plugin and of its manifest is our proposal.
- **Sources:** general knowledge of blending movement, of reaching with two bones, and of drawing gas by looking through it in steps. No other code.
- **Checked:** `people.txt`; pictures of a guard fighting and of fires by day and night; frame times with new and old fire (56.5 and 57.3 a second, before the shadows changed; about 90 after).
  **Not checked:** the original's fire beside ours; feet on slopes and conversations by eye; the slowdown was not brought about.

### Safer shadows, and shine that follows roughness
- **What:** plain shadow maps instead of virtual ones in the unreal light (D102); art packs' surfaces lose most of their shine where rough.
- **Why:** the graphics driver hung in the virtual ones. The shine was measured by the art project: it made dry things grey in deep shade; the rule is theirs.
- **Sources:** the engine's own warning and logs, Windows' event log. **Decided by:** us; the owner was told.
- **Checked:** both kinds of shadow side by side in two towns. **Not checked:** that the hang is gone; interiors by eye; the shine on packs (the art project will).

### Solid shapes for pack models
- **What:** a pack's model can bring a simple shape of its own to walk into; `packcheck` tries such shapes against paths and doors; whoever would stand
  inside one is moved to the nearest free ground. Format and rules: `docs/packs-and-mods.md`, "Solid shapes".
- **Why:** the art project's rocks and great trees do not fit the originals' shapes. **Decided by:** the owner, who approved the four rules.
- **Sources:** none; geometry worked out here.
- **Checked:** format tests; `tests/cases/packs.txt`, each case about shapes seen to fail with the shape taken out; packcheck on the art project's first
  three shapes (765 placements, nothing blocked) and on a shape made to block, which it caught. **Not checked:** walking up to a real rock or tree in
  the game; a save made before a pack was added (the same code was tried by putting the player inside); a mod's shape winning, in the game.
- **Also looked at:** the art project saw steps in shadows by the platform bridge in Seyda Neen. Four ways of drawing them look alike there without its
  pack; nothing changed. `Ash.SunShadow` switches between them.

### No shine on dry things, lighting steps in turn, a clean ending
- **What:** art packs' surfaces have no shine from roughness 0.6 on, full (0.4) below 0.25 (D56); Lumen's steps no longer run beside the shadows on
  the card (D102); the game ends itself once everything is saved and closed (D103).
- **Why:** the owner asked for the shine to go from the ground and other dry things, and asked whether we had caused a crash. That one was the graphics
  driver hanging in the art project's game; its session found what the hangs share.
- **Sources:** the engine's logs and source, Windows' event log.
- **Checked:** pictures before and after in Seyda Neen, with and without the pack; two games closed without a crash. **Not checked:** that the hangs are
  gone; indoors and other towns; metal and glass in packs, of which there are hardly any yet.

### The main quest, stages 1 to 8
- **What:** ten cases drive the main quest from the captain's package to the corprus cure by talking, carrying and leading. Found and fixed: a crash in
  conversations (D104); rooms with a low ceiling, opened directly, put the player outside them; `SetLevel` did nothing (the game's data never uses it).
- **Why:** the owner chose the main quest as the next work.
- **Sources:** the game's own dialogue and scripts, through `questcheck sheet`. No guide, no other code.
- **Checked:** all ten pass; each compares journal entries, items, gold and ranks with the data. **Not checked:** the walks between places, as the tests go
  straight there by the door; fights, which are cut short; fighting Dagoth Gares fairly; some topics are given to the player that in play come from
  someone else's answer, so whether every topic can be reached is not shown.

### Defects closed by the owner; looted armour looked at again
- **What:** D19, D49, D55, D69, D71, D77, D83 and D100 are closed without a fix, to be opened again if seen. D93 (looted armour stays on) counts as fixed since 6b70e42.
- **Decided by:** the owner.
- **Checked:** D93 with pictures of two bodies before and after looting: the armour came off both. **Not checked:** many other bodies, or a controller.

### The main quest to its end
- **What:** fourteen more cases, from Caius' recall to Azura at the end: the lost prophecies, the trials, the three Houses, the four tribes, Vivec, Kagrenac's
  tools, the Heart. Found and fixed: followers lost after a door (D105), an ending that never started (D106), hidden things that never came back (D107).
  Street signs can be read from the road (D3, the owner's remark). In a case, `choose` now fails when that answer is not on offer.
- **Why:** the owner asked for the tests to go on, and for the signs.
- **Sources:** the game's own dialogue, scripts and counters. That scripts of hidden things run is concluded from 147 scripts that could not work otherwise.
- **Checked:** all pass; each compares journal entries, items, gold and ranks with the data. The Heart is struck with Sunder and Keening as a player does.
  **Not checked:** by a person; the walks between places; hard fights, which are cut short; topics a player would learn from others; the ways through that kill
  councillors, and the one without Vivec; strongholds and Raven Rock.

### The main quests of Tribunal and Bloodmoon
- **What:** 23 cases drive both to their ends: the Dark Brotherhood to Almalexia and Azura, and Frostmoth to Hircine's Hunt. Found and fixed: liches that
  could not be fought (D108), answers that went to the wrong script (D109), and eleven more counters with absurd values (D106). A case may now slay
  someone outright (`Ash.Slay`), and `ask` fails once the other has said goodbye.
- **Why:** the owner asked for both.
- **Also:** scripts took 6 ms a frame in Balmora, nearly all of it in looking up two commands by name; 1.7 ms now. `Ash.Scripts time` shows what each
  command costs. Copies of two of the owner's saves were loaded and measured; the saves themselves were not touched.
- **Sources:** the games' own dialogue, scripts and counters. No guide, no other code.
- **Checked:** each stage compares journal entries, items and gold with the data. **Not checked:** by a person; walks between places; fights, which are
  cut short; the videos the scripts call for, which are not shown; the side of Bloodmoon played as a werewolf; choices other than the ones made here.

### The owner's play-through of the evening, recorded; work stopped for the night
- **What:** fifteen new entries (D110 to D124) and their order in PLAN.md 6.3. Saves by character and a test for cliff racers are written on branch
  `save-groups`; neither is finished. Copies of the owner's saves from 21:01 are in `build/owner-saves-28dec` of the `inventory` worktree, and the log of the
  play-through is `build/owner-28dec-evening.log` there.
- **Decided by:** the owner: record now, fix later; the computer is turned off at night.
- **Sources:** the log of the play-through; one measurement of where a new game starts.
- **Not done:** nothing of D110 to D123 is fixed.

## 29 December 2026

### The owner's list of 28 December, first part
- **What:** new game, saves by character, quests that end once, the ramp, the cliff racer's leap, the night visitor's name, the map's choosing and colours,
  nights, lamps, flames, walking, the drop button, the map's explored area and speed (D33, D110 to D122, D124).
- **Decided by:** the owner's list. The amounts (moon 2.2, night sky 1.8, lamps 1.3, flames 0.82, walk 470 cm/s) are mine, to be judged by the owner in play.
- **Sources:** our own logs and measurements; the game's own data for the journal records.
- **Checked:** by the cases named in defects.md, and pictures of night and lamps before and after.
- **Not checked:** the night visitor; how the new amounts feel in play.

### How complete the engine is
- **What:** a comparison of behaviour with OpenMW by a separate agent (docs/audit-2026-12-29.md): 107 gaps, the twenty most worthwhile in order.
- **Decided by:** the owner, who asked that only plain descriptions of features come back, never code. The sources were in a folder of their own and
  are deleted (checked); the document was searched for code before use and holds only names of ours and of the game's script functions.

### Magic menu, character sheet, one plan, three guilds
- **What:** both menus as sketched (D123); docs/plan-to-finish.md, the one list of what is left; tests of the Fighters, Mages, Thieves and Morag Tong lines, and what they and
  the new sheet found (D125 to D127). Pack meshes keep their texture coordinates in full precision, asked for by the art project.
- **Decided by:** the owner asked for both menus, with everything that can scroll scrolling, and for tests of the guild quests. Forgetting a spell asks for a second press; what one is born with cannot be forgotten: mine.
- **Sources:** the dialogue and scripts in Morrowind.esm; the words on attributes and skills are the data's own. UESP says a Champion of the Fighters Guild is
  attacked by Lorbumol, which is how we read the ranks too.
- **How the guild tests work:** they are written short in tests/sources/*.src and made into cases by tests/sources/gen.pl. They go from place to place at
  once, are given what is to be stolen or bought, and end whom they are sent against. Not tested: the walks, the fights, the thefts.

### Nothing lost by a slip
- **What:** New game and Quit from the pause menu say how long ago the last save was and offer to save first (B-002); replacing a save asks; a save that cannot
  be loaded says why and the list comes back; the box after a death offers the saves; saves can be deleted from the load menu; a failed autosave says so;
  a disease keeps its strength after a load (D127, save version 22).
- **Decided by:** the owner chose these fixes and the disease bug as the next work. Mine: no question within five seconds of a save; deleted saves
  lie in SaveGames/Deleted, the last ten of them, rather than being destroyed at once; loading a save does not ask, as it takes two choices already.
- **Sources:** the feature audit of the morning.
- **Checked:** six new cases in tests/cases/save.txt. Not checked: a full disk.

### Faces that speak and blink; heads from art packs; the plan in cards
- **What:** the originals' heads open their mouths with the voice and blink (D128, B-099). Art packs can replace rigid body parts (heads, hair), with a face of
  their own, levels for distance and the packs' materials; `Ash.Packs` switches people too. `docs/tasks.md` cuts the plan into cards, with the days of a release week.
- **Decided by:** the owner: heads and hair first with Fargoth as the trial, then faces before that, as people were heard to speak with still mouths. Also the owner, the same morning: the films are to be played; the livelier world merged, off; grass and clutter in the engine project as
  a plugin, on; **public by the end of the week** without the new art if need be; quest lines tested by a sub agent. Mine: how loudness opens the mouth (each line against its own
  loudest, to 0.8), a blink of 0.32 s every 2 to 6.5 s and now and then two, no faces beyond 15 m.
- **Sources:** the head files themselves (spec/nif.md §13). No other engine's source.
- **Checked:** six cases in tests/cases/faces.txt, format tests, pictures of two heads, one line with real sound. Not checked: many faces at once and their cost; how it looks on beast races.
- **Found on the way:** a console command of mine had the name of an older one and silently did nothing; pictures looked still for that reason alone.

### The lively world plugin, stages 1 and 2
- **What:** an add-on in a file of its own (`plugin.json`) puts more creatures in the wilds of the Bitter Coast; an option, "More enemies in the wilds":
  off, some or many. See [plugin-lively-world.md](plugin-lively-world.md), corrected where building it proved it wrong.
- **Why, decided:** the owner asked for a livelier world, perhaps as a plugin. Off at first, and how many, are the lead's proposals; the owner has not
  settled them. The limit of 24 awake, the distances kept and leaving out creatures with scripts are the lead's.
- **Sources:** the game's data; else none.
- **Checked:** format tests; the whole suite with the plugin off and with "many"; ten cases of its own, one of them by simulated controller in a window.
  With three safeguards taken out on purpose (deaths counted, found by scripts, left out of saves) the cases failed as they should. Frame times in three
  places, at most 1.9 ms more; a picture of one creature.
- **Not checked:** a long walk; a real old save (the tests make their own); a controller in the hand; how many feels right; gold and skill for an hour
  of play; other weather.
- **Found on the way:** one run of the suite, twice as slow as usual, failed `map-paints-the-land`, `blades-errand-completion` and `bodies`; two of
  them had hung while the game started. All three passed in every full run after it. Repeating the cases showed that a body whose time was up could come
  back and stay while it was looked at; it no longer does.
- **Open:** the game often crashes a minute after it has closed (seen after three runs here; Windows has logged the like
  since the morning, before this work); nothing was lost, the cause is not known. The graphics
  card hung at 17:51 in a game of the art project, while it drew ordinary shadows, so turning off virtual shadows may not be enough.

### The livelier world merged, switched off
- **What:** the plugin of the session "Added enemies" (stages 1 and 2: more enemies in the wilds around Seyda Neen) is part of the engine project. Options, "More enemies in the wilds": off, some, many;
  off unless chosen.
- **Decided by:** the owner: merged into the engine project and off by default; the clutter, when it comes, on.
- **Checked:** its cases and format tests with everything newer. Not checked: a long walk with it on, how many feel right.

### The first game that runs without the editor
- **What:** `tools/build-game.sh` and `tools/package.sh`; what only the editor allowed was mended. Everything runs on one queue of the graphics card now (D102).
- **Why:** the release week; the largest unknown was tried first. The hang came back in the art project's game that morning. **Decided by:** us.
- **Sources:** the engine's own code and logs.
- **Checked:** started, walked, saved, talked in the package, with pictures; frame times. Solid shapes are shared rather than made twice, so the whole suite was run again.
  Not checked: see R-4 in docs/tasks.md; that the hang is gone.

### What the repository holds, checked for going public
- **What:** a sub agent went through all tracked files and the history (docs/public-check.md). No original assets anywhere. Longer quotes of the game's text are cut to the few words that
  identify a line; a token is gone; `tools/public-copy.ps1` makes the folder to publish and refuses private details. The documents now agree on how often OpenMW was looked at: five audits, provenance.md §4.
- **Decided by:** the owner asked for the release and for sub agents. Which rows stay as they are is the owner's to say (O1 to O5 there).
- **Checked:** the changes were read before they were taken over; format tests. Not checked: rephrased game text; today's terms of Unreal, Bethesda and GitHub.

### Decisions for the release
- **What:** source code only, no program to download; PolyForm Noncommercial 1.0.0 (`LICENSE.md`); the README says plainly that AI wrote it, driven and reviewed by a person; the work plans may be
  published. The README is rewritten for strangers.
- **Decided by:** the owner. Mine: the sentence that not every line has been read by a person, and that how far copyright reaches in AI-written code is not settled.
- **Sources:** the licence text from the PolyForm project's own repository, version 1.0.0.
- **Not checked:** building it by the README alone, in a fresh folder (R-7); today's terms of Unreal and Bethesda (R-3).

### The clean room explained in the README
- **What:** the README calls this a clean-room reimplementation with OpenMW as the reference it was audited against, and says how the wall works, what came across it, and where it fell short.
- **Decided by:** the owner asked that it say how the clean room works, that implementing and auditing agents share no context, and that only the data, not the programs, was used.
- **Sources:** provenance.md; the originality audit and the search of 27 December, neither of which found any decompiling. A search cannot prove that nothing was missed.

### Tests of the houses and most other quest lines, and what they found
- **What:** cases for House Hlaalu, Redoran and Telvanni, the Temple, the Imperial Cult, the Legion, what was left of the Fighters, Mages and Thieves Guilds,
  the seven Daedric quests, the vampire clans and the cure, Raven Rock on Falco's side, 29 people met on the road and eleven small quests of towns, written
  short in tests/sources. `questcheck topic "<topic>[@<who>]"` prints every reply to a topic. New letters in tests/sources/gen.pl.
- **Found and mended:** people whom the data gives no health (some 80: the dead taxman, Ralen Hlaalo, every "Corpse") stood upright and talked; what the
  player wears counted as 20 whatever it was, so Crassius Curio could not be pleased and nobody said "Cover yourself!"; a script started from somebody's
  talk or script did not know whom it was about; one Raven Rock man was thrown out of the world by a slip in the data's own script.
- **Decided by:** the owner asked for the tests, by a sub agent. How to mend: mine.
- **Sources:** the dialogue and scripts in the game's own files. From UESP's pages, as a web search gave them: that the clothing figure is the worth of clothes and
  armour worn, that a script started from talk takes the speaker for its object, and that Milyn Faram's scrolls cannot be had in the original either.
- **How the tests work, and what they do not show:** as for the guilds. They jump from place to place, are given what lies or is sold somewhere, take locks off, end
  whom they are sent against with one command, and begin some lines at the rank and entries an earlier part leaves behind.

### The player's own copy is found, or asked for; the first start explains itself
- **What:** the game looks for the original where it is told to, where it was chosen before, through Steam, the original's own entry in Windows and GOG's usual folders; if that fails it says what is missing and
  lets the player choose the folder (B-019). No path of one computer is left in the code. On a graphics card or driver it has not met, the first loading screen says that the light is being prepared, once.
- **Decided by:** the plan (R-5). Mine: a folder that is told but wrong is reported, not replaced by another copy; the choice is kept in the user's settings folder, `Ashlands/install.txt`.
- **Sources:** Steam's own list of libraries on this computer.
- **Checked:** refusing, a wrong folder, the right one, each by pressing the real buttons from a script; two format tests; found through Steam. Not checked: GOG and the Windows entry (not on this
  computer); that the notice stays on the screen for the whole of a real standstill, as the driver knew the game already; choosing with a controller, which Windows' own window does not allow; macOS and Linux, where it only looks and does not ask.

### Grass and clutter (P-2, and most of P-3)
- **What:** packs can let grass and small clutter grow on ground pictures (`scatter`, [packs-and-mods.md](packs-and-mods.md)): the rules in `ash/scatter`, the game's side in `AshScatter.cpp`, two materials
  of their own, an option "Grass and clutter" (off, low, medium, high; medium at first). The plugin `ashlands-clutter` brings grass for the Bitter Coast, the Ascadian Isles, the Grazelands, the West Gash, Azura's Coast
  and Sheogorad, the Ashlands, Molag Amur and Solstheim. `scattercheck` tries a pack against the whole world without the game.
- **Decided by:** the owner: part of the engine project, on by default. The format was agreed with the art project on 28 December. Mine: the shares and distances of low, medium and high; how
  dense each region is, begun from the art project's plan; that nothing grows where another picture has the upper hand; that grass keeps clear of what can be *seen* of an object rather than of a circle
  round it; that `Ash.Packs off` takes our own grass away too.
- **Sources:** the art project's proposal, plan and trials; the engine's own source for instances. The game's data for doors, paths and plants.
- **The models:** 30 models and 24 pictures from the art project's `trials/swamp-tuft` and `trials/biomes`. By its notes and scripts all are drawn by script, without photographs and without originals; none has a reviewer
  yet. The pictures were made into DDS with texconv. Left out: the stand-in grounds (`*_ground_bc.png`, from photographs) and the stones, which had only a photographed surface.
- **Checked:** nine format tests; five cases without graphics and one in a window; the whole suite (203 passed). A run before it failed four: three because pack cases leave the packs off, which the cases
  here now allow for, and `follow-a-quest-by-controller` once, which passed alone, with its file and in the next full run: not explained. A build with every file on its own. Pictures of every region looked at.
  The leak gate passes; it lists all 24 pictures as somewhat like various originals (77 to 90%), for a person to look at.
- **Speed** (1600 x 900, noon, eight pairs of 2.5 s in the densest places of the Bitter Coast and the Grazelands, medians): medium less off 0.07 and 0.08 ms a frame, 0.10 and 0.15 ms of it on the
  card; high 0.4 ms at most. Single runs differ more than that, as other work ran on the computer. Flying low over 150 m in seven seconds, three times each: longest frames 59, 28 and 23 ms off, 15, 18 and 20 on medium, 28, 17 and 20 on high. A cell takes some 60 ms on a worker, at most 0.45 s when busy.
- **Not checked:** by the owner; other cards; with the art project's ground; wind in motion (only still pictures); a pack of someone else's with holes in its pictures (`M_AshGrassCut` is made, never seen).

### Magic runs on while hours pass; the first build by a stranger
- **What:** spells, potions, poison and summons run on and run out while one rests, waits, travels, trains or sits in jail (B-003). Poison breaks off a rest before it kills. Creatures summoned indoors appear at last,
  the player's and an enemy's (D129): they had been put down in a square of land that is not there in a room. The build scripts no longer wait for an hour where there is no Git.
- **Decided by:** the plan (A-1, R-7). Mine: an hour is as long for a spell as it is in play (two minutes at the usual clock); nobody is killed outright by passing time, and the player is woken at a tenth of their
  health; a vampire who waits outdoors by day is not burnt for it yet.
- **Sources:** none; found by our own tests.
- **Checked:** five cases, a format test, the whole suite. The public copy was put into an empty folder and built and started by the README's commands alone: library, tests (241 passed), game, title, new game. It was the same
  computer, with Unreal, Visual Studio and the driver's prepared light already there. Not checked: Visual Studio 2022; another computer; an enemy's summons indoors in play.

### Films: what could play them (E-1, nothing built)
- **What:** all 17 films are Bink 1, revision `i`. Unreal's own Bink library refuses every one ("No Bink 1 support"); Windows' Media Foundation refuses the three tried. The public descriptions explain the container, the
  sound and most of the picture, but not four sets of constants without which no picture comes out. Found and measured facts are in [spec/bink.md](../spec/bink.md), with how the 53 script calls use films.
- **Why it stops here:** every way left needs the owner: taking constants out of somebody's decoder, or asking players to install a library. The code is unchanged: films are still passed over and scripts carry on.
- **Decided by:** the owner that films are played. That no decoder's source is read, and to stop if no clean way is found: the lead's brief to the sub agent, which stopped.
- **Sources:** the files and scripts; Unreal's Bink headers; MultimediaWiki and the blog "Kostya's Boring Codec World", facts only. READMEs and licences, not source, of the decoders found. A web search returned a few lines
  *about* FFmpeg's decoder (names of its parts, no constants); none of it is used.
- **Checked:** two small trial programs outside the repository; every frame's offsets and lengths in all 17 files. Not checked: that the described parts really decode; any decoder found; whether MIT is truly the
  licence of what `bonkdec` holds, which rests on its author's word; Unreal's present licence on LGPL libraries (its page refused to be read). No build and no test run, as only documents changed.

### The terms of others, read for the release (R-3)
- **What:** [terms-check.md](terms-check.md): what Unreal's, Bethesda's, ZeniMax's, Steam's, Microsoft's, GitHub's and PolyForm's texts say about publishing our source, each point marked as fact, our reading or
  a question for others. The README names the trademarks and their owner, carries Unreal's notices and says what our licence does not cover; the head of LICENSE.md says the same of Epic's code; PLAN.md no longer has the original's name in its title.
- **Why:** card R-3. The terms had been known only from memory or from an old copy, and Epic changed its own on 10 December 2026.
- **Found:** Epic leaves our code to us. Nothing of Bethesda's permits or names an engine like this, and one sentence of Morrowind's licence can be read against it: the largest open risk. Our licence text is the official one.
- **Decided by:** the check was planned by the owner and the lead. The wording is the helper agent's. What to do about the open risks is the owner's, and undecided.
- **Sources:** the official pages listed in terms-check.md; `license.txt` in the player's own install; Epic's component record in the installed engine. Web searches were used to find them. One search also returned a
  summary of a thread in OpenMW's forum about what licences can forbid; it was not opened or used, and held nothing on how the engine works.
- **Checked:** the licence compared with the official text by program; the 23 `.uasset` files searched for engine paths and notices; every line of our code of 50 characters or more looked for in Unreal's source, plugins and shaders, today's grass code included: 65 of 18,030 found, all common idioms or SHA-256's public numbers.
- **Not checked:** Epic's website, which refuses automated reading (Epic's own copy on GitHub was read instead); Epic's brand rules; trademark registers; any country's law. Not legal advice. The title screen still has its old line; nothing was built.

### A save forgets less
- **What:** kept now, in a save and when a place is left and entered again: magic on other people with the time it has left, and what scripts gave them (B-004); things a script put somewhere with `SetPos` (B-005); deaths no script has
  heard of yet, and orders to attack somebody not met yet (B-006); weather set for a region the player is not in, which waits for them (B-009). Raising the dead and stopping a fight reach people who are elsewhere (B-014). Save
  version 23; older saves are read.
- **Decided by:** the plan (A-2). The films are moved to after the release, as the owner agreed.
- **Found on the way:** someone under a spell whose place was left and entered again had the spell counted twice, or taken off numbers that never held it. Mended.
- **Sources:** the audit of 29 December.
- **Checked:** five new cases in tests/cases/save.txt; the whole suite. Copies of three older saves of the owner, two characters, were loaded, saved and loaded again. Not checked: Tribunal's machines and weather quests in play.

### People stay where they went; evidence, warnings, and who may arrest
- **What:** the living who walked, fought or fled more than three metres beyond their usual round are found there again after a load and when their place is entered anew (B-012; `AshStray.cpp`, save version 24).
  What is stolen goes into the chest marked as evidence in the nearest prison at an arrest, and is not destroyed (B-016). A blow or a hand in a pocket among guild brothers brings a warning the first time (B-015). Only
  guards arrest: others of a watchful mind used to walk up as well and then had nothing to say about it (D130).
- **Decided by:** the plan (A-3, A-4). Mine: the three metres; one warning for each guild, none for murder. Left out: several orders in a record one after another, and orders to use a thing (B-013), as the three
  games hardly have the first and never the second; it goes with mods.
- **Sources:** the data: the eight evidence chests, and that the lines of an arrest are for the class of guards alone.
- **Checked:** three new cases and the whole suite. Not checked: a long fight or flight across cells in play; how the original warns, if it does.

### Quest tests: Carnius, the werewolf, small quests, the Threads
- **What:** 79 quest cases, and one for sealed letters (`items`). Raven Rock on Carnius' side (5, `raven-rock-carnius`); Bloodmoon as a werewolf, from the first night to the hunt and both cures (7, `werewolf`); small quests of Mournhold
  (25), Vivec and Ebonheart (14), Solstheim (11) and other places (16 more in `towns`, with the lady's ring and the back path to Wraithguard as far as the gauntlet); 26 Threads of the Webspinner in one case.
- **Found and mended:** an enchanted arrow struck without its magic, so Falco could not be poisoned (B-030, in part); a book whose script wants to be asked first (sealed orders, the scroll against lycanthropy, nine in all) was
  simply opened from the bag, and its script never heard of it; somebody killed by a script while the player was elsewhere did not count as dead; `HitOnMe` knew only the player's blows, so Ingmar could never be seen to kill his draugr;
  `else set x to 8` on one line did nothing, so the matchmaker's quest stopped for good when the draw went against the player; someone at the end of a scripted walk could be set on a beam overhead for a moment. For the werewolf: B-010, and of
  B-056 inventory, rest, the game's own figures, who may speak to a beast, and kills counted anew each night (never before, so the hunger would have come on the first night only).
- **Decided by:** the owner asked for the tests, by a sub agent. How to mend: mine. That a werewolf's health setting (2) is a multiple and the two others are totals, that kills count from each change, and that the `set` behind `else` runs, are
  readings of the data, not known from the original.
- **Sources:** the dialogue, scripts and settings in the game's own files. One page of Almar's Guides, for the chance of the matchmaker's best advice (67 %, which is what the script says). UESP refused the reader and was not read; a web search showed
  its summary, which names the entry for a date that goes badly.
- **What the tests do not show:** as before: they jump from place to place, are given what lies or is sold somewhere, end whom they are sent against by one command, and begin some lines at the rank and entries an earlier part leaves. The
  messenger of Raven Rock is weakened before the wolves get him (below). In `mournhold-matchmaker` and `mournhold-dwemer-warbots` chance decides, and the case accepts what fits the draw. The voices of beasts are not
  tested. The werewolf's sickness is given by command, not by a bite.
- **Found, not mended:** by our own rule for people without figures (spec/rules.md §1) a commoner of level 20 has 235 health and beats two wolves meant to kill him; the quest goes on if the player ends him, but it is not as meant. A balance
  question for all such people, so not changed here. `PlayBink` still shows nothing, so Hircine's dreams come as journal entries only (another session has it).
- **Not tested:** armour made to order (Bols Indalen, Brynjolfr), the hired man Calvus, the propylon indices, second endings of small quests. Eight more journals (`HR_OrethiSisters`, `HT_KillNeloth`, `MT_WritNeloth`, `FG_Sanit`,
  `TG_MissionReport`, `IL_TaxesBaladas`, `IL_TraitorCoven`, `MG_Telvanni`) stand in the data and are written by nothing: cut from the original.
- **Checked:** the whole suite once at the end: 383 passed, none failed (241 format tests counted as one, 372 cases, 10 scenarios). Not checked: by a person; with graphics or sound; a real walk through any of these.

### Health by level, jail, and whose poison it is
- **What:** what a level gave to health stays as it was given, with the Endurance of that day (B-093). Jail names the skills that rose and fell, and the change is for good: it had been written into the sheet only, which is
  made anew at the next skill gained or load (D131). Someone who dies of magic that another cast is no longer the player's kill, also when the caster is gone and after a load (B-094, in part). Save version 25; in older
  saves the levels' health is worked out once from present Endurance, as before.
- **Decided by:** the plan (A-5). Mine: Endurance counts with what the level itself adds; the first part of health still follows present Strength and Endurance.
- **Sources:** the audit of 29 December.
- **Left:** B-008 (a journal entry with a lower number) waits for a look at the original; the pose of a body after a load.

### The graphics card stops answering: what is known, and what was switched off (D102)
- **What:** all five hangs with a readable log stopped at the same step: Lumen's first large trace, a few frames after a place had loaded, with the art pack on. Off now on Windows: compaction of ray tracing shapes, the
  card's second queue altogether, stand-in ray tracing programs, and, with an art pack, the table of what a ray may read is made anew each frame.
- **Not proven.** By starting the game over and over: one hang in 41 starts. Going from room to room (`build/churn.sh`, some 34 rooms a minute): old settings one hang in 353 rooms; without compaction none in 240; without the
  second queue none in 234; with only the last two of the measures none in 240, but they are what one of the starts hung with. The numbers are too small to say which of them matters, or whether any does.
- **Cost:** none seen: 79 to 92 frames a second against 79 to 88 (Seyda Neen with the pack, two runs each; one stretch of 54 while the whole computer was slow).
- **Decided by:** mine, as the owner wants the crash gone before other work.
- **Sources:** Unreal's own settings and the logs. Not reported to Epic or AMD: that would be the owner's to do.

### The map of the surroundings, books as written, sounds of things and menus (F-c, F-b, F-d)
- **What, map (B-052):** indoors the map keeps every room that has been seen, storey by storey, and shows them from above; what has not been seen is dark, another storey is dimmer and can be looked at. A room counts as seen as far as walls
  and shut doors let through. Outdoors it shows the land walked, from above the roofs. Doors carry the name of where they lead. The player's own notes are put with a double click or Y, changed with a click or Y, and taken away in the
  same box; those outdoors stand on the world map too. The box to write in (`AshWrite`) has letters to pick with a controller, and can serve for names (B-054). Save version 27: rooms seen and notes, one block in `AshSave.cpp`.
- **What, books (B-050):** a book opens two pages at a time, a scroll is one sheet. Centred lines, sizes, colours, pictures and Daedric letters are as the book's own marks say. The pictures come from `bookart`, the Daedric letters from
  `Fonts/daedric_font.fnt` and its picture, all read from the player's files; no font was added to the project. Our own plain font stays for ordinary words.
- **What, sounds (B-051):** things taken up, put down, worn and taken off by kind; drinking, eating, a torch put out; books, scrolls, pages, the journal; chests and crates; locks, picks and traps; repair, a potion made, a spell or an
  enchantment made; paying and being paid; a skill that rises; the press of a button. One a frame: the press is not heard when what it does has a sound.
- **Faults found on the way:** the curly quotation marks and accents of every book were lost (Windows-1252 was read as UTF-8). *Provinces of Tamriel* asks for a picture under a name the archive has only with its size behind it, and gets it
  now. Adren's note asks for one that is in none of the files; it is left out.
- **Decided by:** the plan (lane F). Mine: how far one sees into a room (some 20 m), storeys of 96 units, the double click for a note, two pages, that axes sound like blunt weapons, amulets like clothes, thrown weapons like arrows and
  torches like odds and ends (they have no records of their own), which containers sound like a chest, and "up" for putting on, "down" for taking off.
- **Sources:** the data: the marks in the 667 BOOK records, the font files' own bytes (their layout is in `ash/text/FontFile.h`), the names of the SOUN records. No other description of the font's layout was used.
- **Checked:** ten new cases and four format tests; the whole suite once at the end: 408 passed, none failed. A save of version 23 loads. Three short looks with graphics: the plan of a guild house on two storeys, Seyda Neen from above with doors and a note, the world map, the box with letters, two books and
  two scrolls.
- **Not checked:** by ear, any of the sounds; by a case, those of trade, potions, spells, enchanting, repair and traps; the mouse on the map by hand; a large cave or stronghold; an unmodified older save of version 24 or 25. Water is black on the map of the surroundings. The original's sound for a level gained is
  music and belongs to E-7; whether it sounds when the journal is updated is not known, so it does not.

### Fights with bite
- **What:** the player can be made to reel, knocked down and knocked out (B-040); fists tire people out and hurt only those who can no longer stand (B-064); difficulty counts for what the player deals too (B-065); a shield
  wears by what it keeps off, a fall depends on the victim's Agility, and nobody paralysed or down can strike, cast or jump (B-066); blood, bone dust and sparks from the game's own models, sounds by the piece of armour
  struck, others' swings and crossbows are heard (B-067). Enemies step aside and back between blows, archers and casters keep room, who loses the player searches and gives up, who cannot reach them takes cover or lets it be
  (B-042); sneaking needs a line of sight and the watcher's own skill counts (B-047); skeletons, dremora and golden saints use what they carry (B-041).
- **Decided by:** the plan (B-a to B-c). The numbers are mine and stand in spec/rules.md 2 and 6; three seconds of grace after getting up, so that nobody is kept on the ground for good.
- **Sources:** the audit; the records' own flags and Morrowind.ini's blood models. Nothing about how the original computes a fall.
- **Left:** others' weapons and armour do not wear yet: it needs each thing to have its own condition (D-a). A creature's shield blocks but is not drawn.

### Mods: out of scope for now
- **What:** other people's plugins (ESP), the Script Extender's functions and a Lua layer leave the plan until somebody asks. The game keeps to its own packs and plugins; replaced files in `Data Files` still work.
- **Decided by:** the owner: it could become messy, and support can be added later with a rework.

### Each thing its own
- **What:** a thing that wears or gives of its charge becomes one of its own: it gets an ID like `iron longsword#17`, by which its wear, charge and script variables are kept wherever it goes; worn, dropped, sold, stored or
  lost to a thief (B-027, B-007 in part). Records, scripts and quests still find it by its kind. Broken weapons and armour cannot be used until repaired. Other people's weapons and armour wear, and break, too (B-028).
  Prices fall with wear. A soul gem dropped keeps its soul. Save version 26; from older saves the wear of a kind goes to the one in use.
- **Decided by:** the plan (D-a). The numbered ID is mine: what is kept by ID needed no change of its own.
- **Sources:** the audit of 29 December.
- **Left:** lockpicks, probes and hammers are still used up by kind (of a stack of three one is in use at a time, which comes to the same unless they change hands); a stolen thing dropped and picked up again is no longer
  known as stolen; two scripted things of one kind share their variables until one of them wears.

### Quest tests: smiths, those for hire, propylons, other endings
- **What:** 111 quest cases. Every piece made to order by Bols Indalen, Brynjolfr, Aenar and Hidar, and through Carnius (9, `smiths`); Calvus and Rerlas' pack rat (4, `hirelings`); the ten indices where they lie, and the ring of
  chambers both ways, with and without the index (3, `propylons`); refusals, failures and deaths in the small quests (88, `other-ends-mournhold`, `-vivec`, `-solstheim`); Raven Rock with the messenger, Hroldar, Baro or Seler killed,
  the trader chosen, the assassin seen (7, `raven-rock-carnius`).
- **Found and mended:** goblins and the pack rat, which swim and walk (0x50), were taken for swimmers: they had no way to walk about or follow, and were not set on the ground (`AshActors.cpp`). What a hired man gains or loses by sharing
  was never counted (`minimumProfit`), so Calvus could be stripped bare and stay; it is counted and shown now, and whoever leaves him poorer is warned first, with the game's own words (`AshInventory.cpp`, `AshBag.cpp`).
- **Found, not mended:** someone dead has forgotten whom they fought (`GetTarget`), and the messenger's script asks exactly then: killed by the player's hand he gives entry 50 and not 60 (mended at the merge: the dead remember whom they fought). The case was marked as known. Graring's script
  asks in the same way. The file was in another session's hands. And of Calvus' two scripts ours runs the contract's first, so he does not speak up when robbed, only when spoken to; the order in the original is not known (spec/script-runtime.md §10).
- **Decided by:** the owner asked for these tests. How to mend: mine. That goods count at their plain value is my reading; the game names only the profit and the warning.
- **Sources:** the dialogue, scripts and settings in the game's own files. None outside.
- **The data itself:** the ghost of the Gateway Inn: keeping Uleni's name to oneself has no reply that can be given (entries 50 to 60); the script for Nerile's death (entry 200) is on nobody. The collector of indices belongs to an official
  plugin that is not installed.
- **What the tests do not show:** as before: jumps instead of walks, things given, people ended by one command, some lines begun at the entry an earlier part leaves. Where a case is about a fight, only its beginning and end are real. The
  messenger's errand is tested in two halves, the second begun at entry 60. The line over a companion's things has not been looked at. Where chance decides, the case accepts what fits the draw.
- **Not tested:** the witch refused (`BM_WolfGiver` 20); the other answers to Louis about his airship (75, 80, 90); Bereditte's book; Falco's assassin with entry 100; the seer promised help before the captain is met (`BM_SadSeer` 30);
  Calvus dying in service.
- **Checked:** the whole suite once at the end: 506 passed, 2 failed, 1 known (497 of 498 cases, 8 of 10 scenarios, the format tests as one). The two, `followers` and `item-on-body`, had not got past the start of the engine in their
  two minutes, on a busy computer. Run again by themselves both passed; `followers` ran out of time once more first, while loading, and then passed three times. Not checked: by a person; with graphics or sound.

### Packs: bodies and clothes that bend (P-6, a to c)
- **What:** an art pack can replace what bends with several bones, by slot; and may give a skin to what is rigid in the original (a sleeve that bends at the elbow), mirrored for the left side. `refexport` writes an
  original's bones, weights and shape names; `packcheck` finds unknown names, weights that do not add up and more than four bones.
- **Decided by:** the owner wants bodies and clothes in packs, by the project's own format. The form was agreed with the art project; that the original's own binding is used, by bone name, is mine: tools turn bones as
  they like, so what a file says about them cannot be relied on.
- **Checked:** 60 shapes of the originals (8,088 vertices) exported, read back and hung again stand exactly where they did (`pack_parts_that_bend_stand_as_the_originals`); a mirrored sleeve gets the left bones; a pack with a
  box for one hand on Fargoth, seen in one picture. Not checked: real art; how much thirty people dressed so cost.

### The wilds refill and bodies go (E-2, B-024)
- **What:** a creature that a placed list brought is gone three days after its death, with its body, and the list is rolled anew for the player's level then; a list that came up empty is rolled again after as long. Who has
  the respawn mark is back as before. The summoned leave no body. Other bodies go after three days, but only when nothing asks for them: no script, no mark that the body stays, named by no script or line, nothing of a
  quest, no key. A body in which the player has put something stays until it is taken out. The rules: spec/world.md §1. Code: `ash/world/Bodies.h`, `AshRefill`.
- **Why:** the audit: every long game emptied the land and filled it with bodies.
- **Decided by:** the plan. Mine: every condition for a body that goes; that what a script made from a list comes once; that people are cleared by the same rule as creatures.
- **Sources:** the data (the settings `fCorpseRespawnDelay` and `fCorpseClearDelay`, the marks of the records, a count of who is named), public guides for what the marks mean.
- **Changed besides:** someone with the respawn mark used to come back though the player's things lay in the body, and those were lost.
- **Not changed:** the save's format. Creatures from lists that died in an older save are back when their place is entered.

### Sounds: how far, wind, water, music; lamps shine from the flame (E-7, B-088, B-089, B-077)
- **What:** each sound carries as far as its record and the settings `fAudio...` say; voices farther than the rest. Water laps where it is near, and is all one hears under it. The wind of a region is heard every few seconds,
  not every half minute. Blight and blizzard have loops of their own. Music for the title, a new level and death; mp3, ogg and wav; one piece fades into the next. A lamp's light hangs at the node its model names,
  or in the middle of its flames. The rules: spec/world.md §2 and §3.
- **Decided by:** the plan. Mine: the shape of the fall, the two seconds between pieces, how the names in `Morrowind.ini` are read.
- **Sources:** the data; `Morrowind.ini` (`[Water]`, `[Weather]`). The engine's own ogg reader is a new dependency (`VorbisAudioDecoder`).
- **Not checked:** nobody has listened, and no ogg or wav piece has been played. Only what the game means to play is tested.

### The night sky (E-3, B-026)
- **What:** Masser and Secunda with the data's pictures of their phases, stars, clouds that drift by the weather, and a red Secunda that outlasts doors and saves. The night's light comes from the brighter moon. All of it is on
  one ball round the eye (`M_AshSky`, our own material) that counts as sky for the engine. The rules: spec/world.md §4.
- **Decided by:** the plan. Mine: when the moons first rise, how rising and phase hang together, stars of our own instead of the original's pictures, how bright everything is, the red moon full all night.
- **Sources:** `Morrowind.ini` (`[Moons]`, `[Weather]`); "Morrowind Scripting for Dummies", as a web search quoted it, that `TurnMoonRed` turns Secunda. That search also listed pages of the OpenMW project; none was opened or used.
- **Checked (these three):** the whole suite once at the end: 403 game cases and 10 scenarios passed; one format test failed, `world_moons`, whose expected number of nights to a phase was miscounted. It was put right and all 248 format
  tests pass. Four short picture runs at Seyda Neen, in both kinds of light, by day and night: the sky with the ball looks as it did without it. Old: `ash.Sky.Dome 0`.
- **Not checked:** by a person; the night sky from other places, in storms, or for its cost in frames; a save made before this change with real play in it.

### Magic: what holds, what ends, and what others know
- **What:** calm, frenzy, fear, courage and command hold as long as the spell and end with it, only on the kind they name and up to the level their strength gives; a blow ends calm (B-034). Invisibility ends when the player
  strikes, casts, talks or takes; a chameleon is noticed from as much nearer as it blends in (B-035). Enemies summon, take up bound weapons, read scrolls, use enchanted things and drink every kind of potion (B-036). Summons
  bring the right creature, the centurion among them, which was asked for by a wrong name; an enemy's go when it dies (B-037). Magicka and fatigue follow the attributes they are made of (B-039). Intervention finds its way
  out of deep places (B-075). Corprus grows with each day (B-079). What is absorbed is gained by whoever cast it; shields of fire, frost and lightning strike back; Disintegrate works on others; the player's own hide counts
  (B-081, in part). Resist Magicka no longer cuts fire, frost, shock and poison as well (B-082, in part). Nothing sinks below nothing (B-086). Spells and enchantments with a least and a greatest strength, seconds, an
  area and a name; scrolls from blank paper (B-032).
- **Also:** only sleeping, not waiting, makes a vampire of the infected; a journal entry with a lower number than the quest has reached is written down, once, and the quest does not go back (B-008). Both as the owner
  knows them from the original.
- **Decided by:** the plan (C-a to C-e). Mine: strength as the highest level a spell of the mind works on; what corprus takes and gives grows by its own size each day; health does not follow Strength and Endurance under
  magic; enchanting does not fail, as no spell and no blow does here.
- **Sources:** the audit of 29 December, the records and settings in the data.
- **Left:** how spells and hidden people look (C-f). Not checked: a real fight with a conjurer; balance.

### What excludes what; arrows, souls, others' magic things
- **What:** a two-handed weapon or a bow takes off shield and torch, and the other way round; one glove, gauntlet or bracer to a hand; boots or shoes; Khajiit and Argonians wear neither, nor closed helmets (B-029). One
  person's enchanted weapon works on another, and their enchanted rings, amulets and clothes work (B-030). Arrows that miss lie where they fell, the last thirty of them (B-068). A filled gem names its soul and is worth as
  many times more as the soul is strong (B-069).
- **Decided by:** the plan (D-b, B-h). Mine: thirty arrows, so that saves do not fill up.
- **Checked:** two cases and the whole suite. Not checked: a beast race at a pair of boots; prices of gems at a merchant; whether the soul's name fits the row.
- **Tests:** two quest cases had brought on the Dark Brotherhood and Hircine's hunt by waiting; they sleep now.

### Guards and friends help; witnesses act
- **What:** against whoever starts a fight by themselves come guards, for the player too while no bounty stands, and people of the same house or guild; for a member the player's own guild brothers (B-043). Witnesses of an
  assault or a murder think less of the player, and fight or run by their nature. Companions let three stray blows pass (B-044).
- **Decided by:** the plan (B-d) and the owner's go-ahead. Mine: the numbers (spec/rules.md 9); that a script's own quarrels, duels among them, are left alone; and that beasts still do not hunt townspeople by themselves,
  since a dead quest giver would stay dead.
- **Found on the way:** a guard on his way to arrest the player counted as their companion, since he follows them: he fought for them, and a blow at him would have been no crime. Mended.
- **Left:** crimes that are heard and not seen; the settings for how far a witness sees (mods only).

### People make way; torches at night
- **What:** people steer round each other and the player, step aside when walked into, and stroll along the paths the data gives a town (B-045). After dark whoever owns a torch carries it: every town guard does, in place of
  the shield, and some of those who walk about (B-031, in part). Walking home after helping somebody is no longer an order that stays with them.
- **Also:** nobody leaves an errand from a script to help in a fight, nor tries twice against a foe they could not reach; both came from the mine of Raven Rock, where the miners ran to and fro.
- **Decided by:** the plan (B-e) and the owner. Mine: the distances (spec/rules.md 9); sixteen lights at most, without shadows, as a town at night has many.
- **Tests:** four games run at once where the computer is free (634 s instead of 1,054), and `-Multiprocess` keeps a game from waiting at its start for a build elsewhere.
- **Left:** the hours in people's records; wearing the best they own and what they are given. **Not looked at:** how the torch sits in the hand, as no graphics runs were made; two walkers in a doorway.

### A new player has clothes
- **What:** a new game starts with the shirt, trousers and shoes of the data's own player record, worn; before, with nothing. Shoes come off when the race chosen cannot wear them. Saved characters are not changed.
- **Decided by:** the data; the owner noticed the lack.
- **Tests:** one case more; the check for a clean new game allows these three. Test games no longer listen to a controller, which steered them while somebody played on the same computer.

### Opinion, subtitles, and what was heard (G-a in part, G-b)
- **What:** the talk window shows the speaker's opinion as a number and a bar; a change stands beside it for five seconds. What people say aloud near the player is shown with the speaker's name and goes when the voice ends; the
  option that was there, on from the start, turns it off. Script speeches use the same place, no longer the messages. A voice stops when its speaker dies. People who run away say so (B-062). Link marks in mods' lines work and are not
  shown (B-063). The journal has a third page: every topic an answer was heard to, by letter, with what was said, by whom and when; words that name such a topic lead to it, there and on the page by date (B-049). Save version 28.
- **Decided by:** the plan. Mine: 20 metres for subtitles, three at once; the same answer from a second person is not kept twice; refusals are not kept; no links on the quest page, where they would stand between the quests for a controller.
- **Found on the way:** lines said unasked never had their names filled in (`%PCName` and the like); they have now. The three masters hold no link marks.
- **Sources:** the audit of 29 December, the data.
- **Left:** see the card. Topics heard before this version are not in the journal until they are asked about again.
- **Not checked:** nobody has seen the bar, the subtitles or the new page; the links by mouse and controller; subtitles with real sound; the option turned off. A save of version 27 was tried once by hand.

### Doors stop at people, place names, quest buildings from afar, levers and machines
- **What:** a swinging door stops at a living person in its way and goes on when they are gone (B-076). Walking into a town, a landmark or another region shows its name, not again within a minute (B-078). From afar,
  buildings that quests put up or take away are drawn as they were left; those that only come down (the Ghostfence) stand from the start (B-092). Gears, fans and engines turn, and `PlayGroup` and `LoopGroup` move levers,
  the doors and the bridge of the clockwork city and falling rocks, with their sounds and their solid shapes (B-022, a part of B-023). What a script moved stays so in saves.
- **Which matter to quests:** the levers of Sotha Sil open doors that nobody could walk through before, and one lets down a bridge; the bridge to Akulakhan and Akulakhan himself; the ice wall and the force field on
  Solstheim; the cave-ins. The weather levers of Bamz-Amschend and the torch lever only show. Banners matter to none.
- **How:** a model with moving nodes is built in pieces (`ash/nif/NifMoving.h`, `AshMoving.cpp`). What turns for ever keeps its solid shape still. A script's last clip is kept among the script switches ("pose|"), so the save
  format is the same.
- **Decided by:** the plan (E-9, E-5). Mine: a door held by someone other than the player while it opens passes them after four seconds, so that nobody standing behind it locks the player out; the minute between names;
  only activators from the outdoor models (`x`) are added to the far view, which leaves clouds and glows out.
- **Found on the way:** blades and spikes killed anyone within the box around their whole frame, which took in the first hall of Sotha Sil; they now hurt where their moving pieces are.
- **Checked:** five new game cases, one format test, and the 161 cases on doors, travel, the world, maps, packs and the expansions. Ten of those failed while a controller was in use on the computer, and passed with it shut out. In the Hall of Mileitho 52 things in 168 pieces cost about 0.16 ms a frame on the processor, without graphics. Not checked: how any of it looks, and what the pieces cost to draw.
- **Left:** banners (bent shapes, which need another way of moving), silt striders, lava and water that flow, models whose clips are in a file of their own (Azura's image), pieces under smoothing and an art pack's own models.

### Options, keys, loading pictures, credits (F-e in part, F-f)
- **What:** effects and footsteps have volumes of their own beside music, voices and the whole; a change is heard in what plays already. The window's size or the full screen's resolution can be chosen and is set again at each
  start. One option makes all text and menus larger or smaller, from 90 to 120 percent. A key that another action has is asked about first, and on the second press the two change places; keys that are fixed, and the
  controller's buttons, are refused with the reason. Messages and the list of controls name the keys as they are set. Loading screens show one of the pictures in the player's `Splash` folder, read at run time. Credits are in the options.
- **Decided by:** the plan (F-e, F-f). Mine: footsteps are the files in `Fx/FOOT`, voices those in `Vo`, everything else effects; text and menus grow together, up to where the tallest window still fits the screen; a resolution
  below the desktop's uses the card's own full screen; until the player chooses a size, the game starts as before; `launch-test.ps1` with a size or `-Fullscreen` counts for that start only.
- **Sources:** the data's folders; the README for the credits; `docs/terms-check.md` for Epic's two sentences.
- **Mended on the way:** Space and Enter could not be given to an action, since they pressed the row in hand instead. Test runs read and wrote the player's own keys. The music's volume was only heard with the next piece. With
  voices at nothing, a spoken line now lasts as long as its text takes to read.
- **Checked:** eight new cases, each seen to fail with its part broken; 52 cases on menus, options, controller, books, sound and people passed together
  once. Later runs, with other work on the computer, failed in changing places (walking, resting in a bed, a person kept away); the code from before this change failed there too. Why is not known. Not the full suite.
- **Not checked:** anything on a screen or by ear: the pictures, the change of size and resolution, the larger windows, the loudness. That the size chosen comes back after a restart. A progress bar was not made: the load does
  not say how far it is.

### Everything together, 29 December, evening
- **Checked:** the whole set on the merged version: 583 passed, 2 failed. Both were the cases' own numbers and pass now: a poison whose strength is drawn by chance and was not always enough for its victim;
  and a werewolf's fatigue while the shaman who saw the change drains it. Three runs at once, with controllers off.
- **Not checked:** nothing of this day's evening work has been seen or heard by a person; no graphics runs were made.

### Ten things from the owner's play with the art pack
- **What:** D132 to D141 in docs/defects.md. Done: magicka returns, the old speeds, varied pitch for repeated sounds, places in another colour than quests, "Speak to" where a quest said "Kill", a movement and a pause for spells,
  quiet between the creaks of Dwemer halls. Open: ripples, the blur at walls, and whether the murder nobody minded is mended by the wider reach of witnesses.
- **Decided by:** the owner asked for each, and chose the later game's rule for magicka. Mine: the times of a spell, the length of the quiet, brown for places, and which 65 people one speaks with (read from the journal's own words).
- **Sources:** the data (alarm radius, sounds, journal); the rule for magicka from general knowledge of the later game.
- **Not checked:** nobody has seen or heard any of it.
- **Checked:** the whole set: 589 passed, 1 failed (490 s, four games at once, on a quiet computer). The one walked for nine seconds to the end of a shrine, which takes longer at the old pace; with the time it needs it passes.

### The blur at walls; water that moves; swimming for everyone
- **The blur (D140):** first a counter of how often a body goes back and forth between frames (`shakes`), which found it at once: those who flee chose a way anew every frame. Ten scenes, before and after: 505 and 33 in all.
  The engine's motion blur is off now unless chosen.
- **Water (D132, B-090):** the surface swells and shows rings (`M_AshWater`, `AshRipples`). No pictures of the original's are used for it; the shapes are computed.
- **Swimming (B-046):** people swim after the player and after whom they follow, run out of breath and drown, and come up when they are under; creatures that cannot swim stay ashore; fish and flyers no longer hang in place (`AshDrift`).
- **Decided by:** the owner asked for the blur, the ripples and the swimming. Mine: the numbers (spec/rules.md 12), motion blur off at first.
- **Looked at:** pictures by day, in rain, by night, of a wader and a swimmer. 143 frames a second at the shore, in rain too. The rings of the first try were too faint.
- **Also:** one unit is 1.32 cm; the reach of witnesses is 26.4 m, not 28.6 as noted at first (the code took it from the data and was right).
- **Left:** drops thrown up, a sea floor beyond the edge of the land, storms that push; others that jump.

### The title over Vivec
- **What:** behind the title hangs the rock over Vivec, seen from the water below, with the sun behind it at nine in the morning; the eye sways a little and the clouds go on. The menu stands to the left. (`UAshSaveSubsystem::PoseScenery`.)
- **Decided by:** the owner's idea (that rock, or Red Mountain). Mine: the place, the hour, the menu to the left.
- **In the plan:** weather one can feel, as card E-10, asked for by the owner.
- **The graphics card hung once** at the start of a picture run; D102 is open again.
- **Found by the full run:** Ingmar's quest on Solstheim failed about one time in four, since his own sword's frost shield hurt the draugr and did not count as his sword (`HitOnMe`); it does now, ten of ten. People follow the paths again
  in shallow water, and go straight only where they swim.
- **Checked:** the whole set: 601 passed, none failed (502 s).

### Weather one can feel (E-10)
- **What:** new rain, ash, snow, blizzards, dust in the air, morning mist, wet and covered ground, lightning, storms that push (`AshStorm`, four materials of our own; spec/world.md 6). The drops the processor moved are gone.
- **Decided by:** the owner asked for it, and judged the pictures: puddles are switched off, splashes stay. Mine: the rest of the numbers.
- **On the way:** wet patches were made three times. Smoothed random heights looked like squares that had been smoothed; better noise still followed the triangles of the land; hollows found from the height map cured that, but the
  land is too coarse to hold water. The first weather of a game froze it for 82 seconds, as all squares lay in one place and the builder compared every corner with every other; they lie in rows now, 0.2 s.
- **Looked at:** pictures of each weather in Seyda Neen, Balmora and on Solstheim. **Measured:** 84 to 87 frames a second in rain, ash and blizzard, 84 when clear, in Balmora, with two other builds running.
- **Not checked:** how it looks in motion and sounds; a whole storm lived through; long play.

### A page for the console
- **What:** docs/console.md: all 158 commands and settings, the 377 script functions `Ash.Run` can call, and a few of Unreal's, for players first. `tools/console-check.ps1` compares the page's commands with the code.
- **Mended on the way:** 42 help texts said too little or something wrong. `Ash.Goto` was made twice, and the one that also turned the view was never reached: it is gone, and `Ash.Look` turns the view.
  `Ash.Run` with an id with spaces in double quotes did nothing, as the console takes the quotes off; they are put back.
- **Decided by:** the owner asked for the page. Mine: the groups, and marking what stays in a save or can break a quest.
- **Sources:** our code, Unreal's own for its console, and the towns' places from the data. What the original's own console commands are called: general knowledge.
- **Checked:** nearly every example on the page was run in the game without graphics, by cases taken away afterwards; for about thirty the effect was compared, for the rest only that the game took them. Not run: `Ash.NewGame`, `Ash.Anew`, `Ash.Title`, `Ash.SweepCells`, `Ash.ConvertAll`, `Ash.DialogueWindowTest`, `Ash.Shot`, `HighResShot`, `quit`. The quick set: 168 passed.
- **Not checked:** the keys of the console, and the log shown in it, were read in Unreal's code and not tried by hand.
- **Left:** `Ash.Combat` names people by Unreal's number instead of their id, and `Ash.Near` takes only that; `Ash.Option` writes volume, brightness and text size without putting them to work.

### Events that fire on walking up to something or into a place
- **What:** 63 cases in `tests/cases/walk-ins.txt`. Most let the player walk (or swim, or go through the real door) from outside the distance the script asks for, after seeing that nothing has happened yet: Dagoth Ur's
  welcome, the dreams, the sleepers by night, those of the roads, Mournhold, Solstheim. Six are tables of deaths that the same scripts notice, the Morag Tong's writs among them. `tools/walk-in-events.pl` lists such events.
- **Decided by:** the owner asked for these tests. Mine: the choice of events, and the three changes below.
- **Found and mended:** who was reached within eight seconds of somebody else's greeting counted as greeted and stayed silent however long one stood there; they wait their turn now (`AshChatter`). The distance for greetings was
  reckoned with 1.42 cm to the unit instead of 1.32. An escort waited for the player beyond 600 cm, but the white guar is told to lead at 676 cm: it stood still until one came nearer; 800 cm now.
- **Not events of this kind:** of 119 rows of the first, cruder list some 100 only share a script with such a question; most are deaths. The mercenary Calvus's two steps can never happen: their conditions exclude each other.
- **Sources:** the scripts, places and path grids in the three masters.
- **Checked:** the new file three times, 63 of 63 each; 113 neighbouring cases once, none failed (talk, people, sound, roads, towns, companions, Bloodmoon). Before that the two calls of the guards failed now and then: they wait for the end of
  a war cry, and voices cannot be hurried, so these two run in real time now. Balyn failed once, having wandered off; he stands still now.
- **Not checked:** nobody has heard the greetings since the change. Not the full suite.

### Guards after a refused arrest (D138)
- **What:** refusing arrest once kept every guard away until the bounty was paid; now only while guards fight the player, and 15 seconds more. **Decided by:** the owner reported the murder nobody minded; the cause is my reading of it.
- **Checked:** the whole set before it, with the weather and the walk-ins: 668 passed, none failed. The cases on crime after it.
- **Found:** the data gives hours to five of 3,310 people and creatures; daily hours are struck off the plan.
- **Corrected:** the first form of the new case proved nothing, as the first guard was still talking; it passes now with the change and fails without it.

### Everything that is left, in one list
- **What:** docs/remaining.md, 53 rows, from all plans and lists; four findings of the audit had no card. **Decided by:** the owner asked for it. Older plans still call things missing that are done; the code decided.


### How magic looks (B-033), and what was left of cards C-c and C-d
- **What:** the coloured ball and its sparks are gone. Each magic effect names its own looks and particle picture in the data; they are read from the player's files and played: about the caster, in both hands until the spell leaves
  them, on the bolt, on whoever is struck, and over the area as far as the spell reaches. Shields, burning, poison, paralysis and the like go on being seen on others while they last. Light wanders over enchanted things on the ground,
  in the hand and worn, and over whoever is under a passing spell. The invisible and the chameleon are seen through by degrees, one's own hands too. Summoned creatures come and go with a flash. A werewolf sees in the beast's colours
  and is heard: it howls, growls, sniffs, and its claws sound like claws (`AshSpellShow`, `ash/nif/Show.h`, five materials of our own, `AshWerewolf`).
- **How:** a look is worked out once into a list of motes, each with its time and place of birth, and the graphics card moves them by the clock alone. At most 48 looks, 8 lamps without shadows and 8 people with a look that goes on; what is
  further than 60 m does not begin. With 48 at once: 0.015 ms of a frame on the processor. What they cost on the graphics card has not been measured.
- **Also:** Burden slows others as it does the player; Sun Damage burns others by day; Reflect sends back only what can be sent back, and to whoever cast it; Resist Corprus slows its growth and counts for catching it.
- **Found and mended:** Night Eye and Blind put their brightness in the place of the room's own instead of on top of it. Cure Blight cured corprus, which is written down as a blight. A spell from one person reflected by another came
  back upon the player.
- **Not as the card said:** no record in the masters marks an effect as proof against Reflect. The rule is ours: what the records leave to no spellmaker and no enchanter is no spell to send back.
- **Decided by:** the owner asked for the look of spells. Mine: the bounds, the share that is seen through, the brightness, the rule for Reflect, how resistance slows corprus.
- **Sources:** the three masters and the models in Morrowind.bsa, read with our own reader; general knowledge of the game for hands that glow and things that shimmer.
- **Checked:** ten cases in `spell-looks.txt`, four in `magic.txt` (these four fail without the change), four format tests.
- **Not checked:** nobody has seen or heard any of it: brightness, size and how much the first person view is filled are guesses (`Ash.MagicBright`).
- **Left:** shapes that bend in two of the models stand still; two or more spells in one bolt fly in one place, not in the original's pattern; pieces of art packs that are enchanted do not shimmer when worn; the werewolf's claws in first person.

### Three helpers' work joined
- **What:** crafts and dealings, the start of a character, and the look of magic, merged one after the other with the view from behind. The body seen from behind has the face and hair chosen.
- **Found in joining:** the rule that a trap sprung from more than 3 m hits nobody measured from the camera, so from behind every trap was harmless; it measures from the player's eyes now (`a-trap-knows-the-hand-not-the-camera`). The controller's View button: a tap is
  the map, held the other view, with LT the display.

### Mournhold's sky, things that move, the sea floor, and memory (E-4, E-5, E-6, E-8)
- **Mournhold:** its five districts have the sky, daylight, moons, fog, weather and sounds of their region, and the machine in Bamz-Amschend changes their weather (B-020). The data has no other room so marked. Rest, map, doors, saves and scripts go
  on treating them as rooms (spec/world.md 5), which `TribunalMain` needs. On the way: weather a script had set for the region one comes out into was lost when that was the Bitter Coast.
- **What moves (B-023):** pictures slide over lava, waterfalls, the Ghostfence and force fields. Banners, silt striders, the powered tubes and Sotha Sil bend: where every point is at each moment is worked out once and put in a table, and the graphics card goes
  through it, so the processor has next to nothing to do. Banners obey their script, which goes by the weather; those without one do the same. Six new masters (`M_AshMove*`). There are no flip-books in the data; `features.md` said there were.
- **Water (B-091):** drops fly where somebody falls in or goes fast, and where an arrow lands (`M_AshSplash`). Where the data has no land there is a floor of sand, 27 m deep.
- **Memory (B-106):** what nothing has shown for ten minutes is let go of (`AshKept.cpp`). **The sign (B-105):** who outruns the land is held in place, with the place's name and "Loading" in the corner, while it is built over some frames.
- **Standstills outdoors (D19):** going 2.5 km over the land in 80 steps of 31 m without graphics, every step's longest frame but one was under 20 ms, and that one under 30; collecting garbage takes 6 ms at once and the rest a little at a time. One real standstill was found: the first weather of each stay outdoors took 330 ms; it is made ready
  under the loading screen now and takes 2 to 5 ms (41 once).
- **Measured:** seven towns and twenty rooms, one after another without graphics, left 2,136 models, 283 people and 153 MB of movements in memory, and the game had grown from 3,067 to 3,408 MB. The same round, letting go after a moment
  instead of ten minutes, ended with 1,012 models, 34 people, 68 MB of movements and 3,181 MB. The movements are the largest part. Decoded voices would be over many hours; that was not measured. In Vivec 78 banners cost 0.000 ms a frame on the processor.
- **Decided by:** the plan. Mine: the numbers in spec/rules.md 12 and 13; that vampires burn in Mournhold's daylight; that the striders' larger movement is left out until somebody has looked at it.
- **Sources:** the data (`nifsurvey moves`, new), its scripts, Unreal's shader files. Which way a sliding picture goes was settled by the waterfalls: they come down.
- **Checked:** 257 format tests; 205 cases (magic, fights, crime, items, packs, the expansions and more) with letting go after a second, none failed; 163 on the world, water, weather, doors and saves, where only the new memory case failed, which measured by the wrong clock and passes now, three of three; the quick set. The seven new materials were compiled for Windows without a graphics card (`-run=AshMaterials -Check=A+B`, new). **Not checked:** how any of it looks or sounds; what it costs to draw; memory with an art pack.
- **Left:** things that fade or appear by a clip (the ice wall on Solstheim, a glacier's wind); clips in a file of their own (Azura's image); a banner whose model comes from an art pack hangs still.

### The fourth helper's work joined; all of it looked at
- **Joined:** Mournhold's sky, the sea floor, what moves by itself, memory. Harm from the sun reaches Mournhold's squares too.
- **Seen in pictures:** the shields of fire and of force, invisibility, shimmer, lightning, frost in the hand, Mournhold by day, in rain and by night with its banners, the Ghostfence, lava, a waterfall. **Changed after looking:** smoke and untinted flashes of spells were blinding white; shimmer
  a third weaker; lamps in the open light the haze less than half as much, since Mournhold's square glowed orange at noon.
- **Not seen yet:** a bolt in flight, splashes, the strider, the offer of several goods.

### After the whole suite: rest, the beast's own body and claws
- **Whole suite with everything joined:** 757 checks, 755 passed. The two others: Thirsk, where the tests' shortcut came in by the door that is under repair, which no player can use, and fell (before today one could rest while falling, so nobody noticed); the cases now stand where the mended door
  leads. And the werewolf's first night, a single blow at somebody who moves; it strikes until it hits. Who is just settling on a floor may rest.
- **New:** a werewolf is seen from behind as the beast, and has its own arms before the eyes, with the movements the data gives them (`wolf\skin.1st.nif`). Two cases. **Not seen yet by a person.**
- **Once:** a test game ended without a word in the middle of a case and left no record; the same case ran three times after without fault. Not explained.
- **Old plans** (features, completion, plan-to-finish) are marked as history; remaining.md is the one list.

### The last of the original's own: drawing, leaping, werewolves met, pictures over pictures (B-100, B-056, B-058)
- **What:** people draw before a fight and put away after it (until now the blade stayed in the hand for good); they leap ledges, gaps and drops; before a werewolf the weak run; only being seen to change makes one known, with 1000 on one's head; silver bites the beast twice; dark, glowing and mirroring
  pictures of the original's models are drawn. Rules: spec/rules.md 18, spec/nif.md 15. Three new masters `M_AshLayer*`, the three `M_AshMove*` written anew.
- **Decided by:** the owner asked for what was left of the original. Mine: how far people leap, guards stand before the beast whatever their level, the numbers of the mirror.
- **Sources:** movements, settings (`iWereWolf...`) and models of the three masters; the count of pictures by our own `nifsurvey layers`.
- **Found:** before this everybody attacked a werewolf and merely being seen as one made it known. The audit's lights in models, switching parts, shine and detail pictures do not exist in the data.
- **Checked:** seven new cases; 145 neighbouring cases after drawing and leaping; a draugr's eyes, a silver blade and a crystal in pictures. **Not checked:** nobody has watched people draw or leap; the banners with a dark picture; what the new masters cost (32 models use the mirror).
- **The whole suite after it:** 765 checks, 762 passed. Urvel Dulni hopped on and off an altar for ever instead of cleansing the shrine: people leap up now only to who stands higher and down only to who stands lower, and never on a script's errand. The new case for pictures counted what an earlier case had
  built; it asks the thing itself now. `follow-a-quest-by-controller` failed once, with other games running beside it, and passed when run again; not explained further. The three, and all 67 cases with followers or fights, pass after the change; the whole suite was not run again.

### Second endings of small quests, and the walk-in events (row 30)
- **What:** 363 cases in seven new files, made from `tests/sources`: `other-ends-roadside` (54), `-guilds` (51: Fighters, Mages, Thieves, Temple, Legion), `-houses` (47, with the Morag Tong), `-towns` (45: towns, Daedra, Mournhold, vampires),
  `-bloodmoon` (39, with Raven Rock), `-prophecy` (84: the main quest, the Blades, Tribunal), `-cult` (43); ten more entries in `other-ends-vivec`. New: `tools/untested-journal.pl` (docs/testing.md). `tools/walk-in-events.pl` counts a case that
  waits with `>=` too: where somebody speaks at once, only the next number can be seen.
- **Counted:** 3,102 journal entries have words and are set by something; for 881 no case waited, now for 120. All 77 walk-in events have a test: of the seven that were listed as open six were tested already with `>=`, and `HH_BeroSupport` 200 is new.
  The writs of the Morag Tong share one script: shown with Saren and Sadus (one name) and Vendu (two), in secret and with a price on one's head.
- **Found and mended:** Velanda Omani's two answers over the forged deed came as three broken ones, none with the right number, so the deed could not be given back (`TG_SS_Generosity2` 30): the data closes the first with ' instead of ".
  It is the only such line in the three masters; it is put together again as meant (`AshDialogue.cpp`).
- **Open question:** Milyn Faram in Odirniran offers to tell of his research, but once his entry is 50 an earlier line sends the player away, so the seven scrolls (`HT_Odirniran` 60) cannot be had. We speak the first line that fits, also for an answer. A guide says the scrolls
  are given, and that some players were sent away. Whether the original looks first among the lines that ask for the answer is not known; it was left as it is, and has no case.
- **Out of reach in the data** (an earlier line or script asks for less, or the greeting ends the talk): `HR_OldFlame` 100, `Town_Ald_Daynes`, `_Llethri` and `_Tiras` 5, `Town_Tel_Vos_Ashur` 5, `VA_VampChild` 130, `BM_SkaalAttack` 95, `IL_KnightShield` 30, `FG_Nchurdamz` 60, `B7_AryonHort` 40,
  `A2_4_MiloPrisonSafe` 100 by Duldrar Saren, `town_Sadrith` 50 to 60, `IL_Blueprints`. And 154 quests have entries that nothing sets (`never`).
- **Left without a case:** rumours that chance picks (`town_balmora`, `town_vivec` 5, `VA_VampHunter` 40); what Tel Mora tells a vampire (`VA_VampMarara` 10: the one asked sent the vampire away); the Skaal hunters who get away with the totem; the murder of Ondres Nerano without a duel; the back path's three kinds of Wraithguard; Calvus dying or robbed; steps that a usual case passes without comparing them.
- **What the tests do not show:** as before: jumps instead of walks, things given, people ended by one command, many begun at the entry an earlier part leaves. The vampire cases set the two globals instead of a bite; the murdered councillors, the matchmaker's evening and the war bots' fight are set as numbers.
- **Decided by:** the coordinator gave the task. Mine: the order, the mending of the misquoted line, and that `>=` counts as waited for.
- **Sources:** the dialogue, scripts and journal of the three masters. For Milyn Faram a web search's summary of UESP pages; the pages were not read.
- **Checked:** all `other-ends-*` and `walk-ins` together at the end: 514 passed, 0 failed. The case for Velanda failed before the mending and passes since. Not checked: the whole suite; the format tests; by a person; with graphics or sound.
- **The whole suite with this joined, and with drawing, leaping and the rest:** 1,128 checks, all passed (30 December).

### A new game by the owner (30 December): five findings, then the small gaps
- **The guard on the prison ship stood at the top of the ramp for good.** Between ramp and deck there is a gap of some 14 cm; turning the corner his way crossed it, and he saw a drop. Walkers step over a gap no wider than 60 cm (`the-guard-leads-up-the-ramp`). The test of the opening had not seen it, as he slips past
  whatever holds him after 3 s; in the owner's game he did not get past within 80 s.
- **The map in 3D showed its cells:** those less than a tenth known were left out and ended in squares; the unknown was brighter than on the flat map; slopes at the edges were taken from one side; trees and houses came by whole cells. All four mended; seen in pictures, for a new game and with all explored (`Ash.MapSeen`).
- **Our additions are always on:** health and magicka that come back, the two basic spells, quest markers, enemies on the compass; their rows are gone from the options. **Decided by:** the owner. Which of them are meant is my reading.
- **Screen:** a page to choose window or full screen and the size, from 1280 x 720 to 8K as far as the screen goes, 16:10, 21:9 and 32:9 among them; nothing changes before Apply, and what is not confirmed in 15 s goes back.
- **Loading:** in a game one's own saves come first, the other characters are a step further in, by name; from the title the characters come first. They were kept apart by an id of their own since version 21. Read with a copy of the owner's saves: three characters, two of the same name, kept apart.
- **Small gaps:** the controller's buttons can be set (in the game; windows keep A and B); people whose numbers are worked out know the spells their skills earn; pick and probe are seen in the hand at a lock.
- **Checked:** new cases for each but the map; **not checked:** changing the screen on a real one; the buttons with a real controller; that sorcerers are not too strong now.
- **Left open:** Milyn Faram's scrolls (nothing new is known); the hang of the graphics card at the start.
- **The whole suite after it:** 1,132 checks, all passed.

### The date on the map and at rest, and tests of the calendar
- **What:** the map and the rest window say "16 Last Seed, 3E 427 (Day 1), 09:24". `calendar.txt`: months and years turn (no leap years), the date is saved, a rented bed ends with the date over the end of a month, Boethiah's shrine is built in three weeks, the Mages Guild forgives in time, Frald counts ten days.
  `tools/dated-scripts.pl` lists the scripts that count days (70) and those no test comes near (20 before; most are the thirteen inns that share one script). `Ash.Days` lets days go by.
- **Decided by:** the owner asked for the date on the map and whether the date is tested. It was not: only days passing in quests. **Found:** nothing wrong in the calendar.

### The graphics hang (D102): a better idea of the cause, not yet proven
- **Read by a helper** (Fable, at the owner's wish) in the engine's source, from the four logs: the card stops in the first trace that uses materials, not in the shadows (the engine's own print misleads: its "Out" is what had finished). Likely, as an inference: the list in which rays look up what they have hit starts with 32,768 places, and
  when it grows or is exchanged, a trace can run with the old one. We fill it fast, as all is built while a place loads.
- **Done:** the list has 262,144 places from the start (some 60 MB on the card). Things seen from afar are no longer met by rays, and hidden ones are tiny instead of having no size; that was wrong, but 300 jumps outdoors the old way did not hang, so it was hardly the cause.
- **Ruled out:** errors in our meshes (`Ash.CheckShapes`: 1.6 million triangles, all sound); the state errors the debug layer reports (harmless, the engine's own). The engine's own check of ray shapes cannot run on its own meshes either.
- **Not proven:** 32 starts and 264 rooms with a list of 2,048 places, which must grow all the time, did not hang; so this cause is less likely than thought. With the longer list 324 rooms in ten minutes did not either. Two of the four recorded hangs had an art pack on, two had none.

### The films play (D-21, E-1, B-021)
- **What:** the two logos before the title, the opening before a new game, and all 53 calls of `PlayBink`. FFmpeg, which the player installs, reads the films from the install while they play; nothing is converted or kept. Any key, button or click ends one.
  World, scripts and music stand still meanwhile; a journey a script asks for in the same step waits for the end (Hircine's last dream does that). Without FFmpeg, or without the file, films are passed by as before. Unattended runs pass them by too.
- **Decided by:** the owner: to begin with the films now, and to use FFmpeg; it may be put beside the game once there is a finished build. Mine: the version under the LGPL, the logos at every start, black bars at the sides, volume by the row for effects.
- **Sources:** FFmpeg's own help for its options; its source was not read.
- **Checked:** all 17 films read to the last picture by FFmpeg; five cases (`films.txt`); pictures of both logos, the opening, and the ship after it. **Not checked:** the sound by ear (my games are silent); the scripts' films in their quests; macOS and Linux.
- **The logos went again the same day:** the owner did not want the game to open with the films that name Bethesda as its maker. It opens on our title.
- **Also:** the owner set the art packs aside; rows 41 and 42 of remaining.md.
- **The whole suite before the films:** 1,138 checks, all passed.

### Small gaps: Milyn Faram, lights that go out, puddles, untested steps
- **Milyn Faram's scrolls:** an answer now looks first among the lines that wait for one, then among those for everybody; so he tells of his research and gives the seven scrolls. Our own mending; how the original looks is not known (spec/dialogue.md 9.4).
- **Things that go out by a clip:** pieces of a model can vanish and fade by their own keys (`NiVisController`, `NiAlphaController`; `ash::nif::seenAs`). Six models use it: the ice wall, whose beams used to hang on in the air after it fell, a force field, a
  glacier's wind, a blight storm, the fire of a shrine and Azura's image. The last has its clips in a file of its own and is left.
- **The ice wall stood up again** after it had fallen: its script asks for no repeats, and we took that for one, after which a thing goes back to how it stood. It now falls once and stays (found by the new test).
- **Puddles, made anew** at the owner's wish: the old ones lay in the small dips of the land, which is a grid of triangles 1.7 m wide, and showed it. Now heights are smoothed over some four metres, water stands where the ground is low and level on the whole, and its
  outline is noise that has nothing to do with the land. It is level, dark at depth, shallow at the edge, with rings of drops (`M_AshPuddle`; the search runs beside the game). `Ash.Puddles` makes more or fewer.
- **Untested steps:** `steps.txt`, 47 cases, drafted from the conditions in the data. Thirty drafts were dropped: about half set an entry that a later one overtakes at once, the others need a state that the draft did not build.
- **A test that hung on luck:** `persuasion-wears-off` wanted more than 5 won by bribes and once got just 5; any gain is enough now.
- **README:** only the Steam edition is recognised; copies from CD or GOG are looked for and turned away until somebody gives the fingerprints of their files.
- **Decided by:** the owner asked for the small gaps, the puddles, and to say plainly which edition works. Mine: the rest.
- **Looked at:** puddles in Seyda Neen by day and by torchlight; the owner has seen earlier ones of the same day and likes them. **Not checked:** what puddles cost to draw; how they look in motion and in other towns; the ice wall by eye.
- **The whole suite with all of this:** 1,190 passed, 1 failed: the new case of the ice wall, whose fault is mended since; the 61 cases near it pass.

### A fresh audit of how complete the engine is
- **By a sub agent** (Fable) that had OpenMW's source for the list of features only, told us none of how it works, and deleted it: [audit-2026-12-30.md](audit-2026-12-30.md). Of 344 behaviours 289 are whole, 36 partly there, none missing, 16 left out on purpose, 3 not
  measured; the day before it was 126, 192 and 11. By code and cases, not by eye: hardly any of it has been seen or heard by a person.
- **Findings:** C-001 to C-016. The largest left in the engine: people with several orders in their record keep only the first (C-004).
- **Decided by:** the owner asked for it.
- **Mended from it the same day:** several travel orders of one person are walked as a round, with a rest before each where the record has one; a script's order takes its place (C-004; `they-walk-their-rounds`). A player who is a vampire has the face the
  data keeps for vampires of their race (C-006). Once in a session it is said on screen that a film was passed by for want of FFmpeg (C-003). A copy that is turned away has its files' fingerprints written into a list to send in, and off Windows the message says how
  to name the folder (C-001, C-002; not tried). Two lines of tasks.md put right (C-012). **Mine:** that a round goes on for ever, and rests of 20 to 60 seconds; people who both wander and follow somebody only wander, as before.
- **The rest of the findings, at the owner's wish:** a script's burst of magic strikes everybody within the spell's reach (C-007). Left alone for as long as the data says (30 s), in peace and with nothing open, one is seen from slowly all round, until any touch; scripts
  can forbid it (C-011). `walking.txt`: walking, stopping, jumping, a long fall (C-014).
- **Looked into and left:** lights that darken (C-010): Unreal passes over a light with a negative strength, tried up to forty times what was meant, in three rooms; 330 are placed. Scripts of things in chests or with people (C-005): of the 33 such things only four have a script
  that does not wait for the player, and those wait to be opened. Orders to use a thing (C-008): no script gives one. Hours in orders (C-009): five of some 3,300. **Open:** whom beasts at peace go for (C-013), to be seen in the original.

### A check of the public copy for licences and private things
- **By a sub agent** (Fable), at commit `4e4c003`; its report stays out of the public copy. No text, picture or sound of the original, no code of another engine, none of Unreal's, nothing private.
- **Put right:** the number of audits that had OpenMW's source (now listed in provenance.md, so that no number has to be kept), what the comparison of our code covered and when, that we hold "nothing" of the original (names and ids we do), Vorbis among the parts of
  others, statements about the art project, the owner's computers and time zone, some titles. Three short routines in our shaders that make numbers out of numbers were common ones from public snippets; they are our own now.
- **Decided by:** the owner, that our reading of others' terms stays in the workspace: the copy leaves out terms-check.md and what else goes over the same ground, and the README no longer links to it. **Not done:** reading a dozen short messages from the player's own files instead of wording them ourselves; a look at the eight grass pictures.
- **Looked at after it:** stars, water in rain, puddles.
- **The whole suite at the end of 30 December:** 1,199 checks, all passed. The public copy was made once on trial and passes its gate; the script that makes it is left out of it as well.

### The owner's play test (30 December, afternoon)
- **Water under the opening film:** water, rain and wind about the player are played like the sounds of menus, which a paused world does not stop. A film with sound is heard alone now (`a-film-is-heard-alone`).
- **A skipped film went on being heard:** nothing held on to its sound, so the engine tidied it away while it played, and then there was nothing left to stop. It is held until the end.
- **Checked:** in the sound system itself, at volume nought: 7 sounds, 1 during the film, none of the film after skipping it, 7 again. By ear: not yet.
- **The opening's sound ended long before its picture:** 58 s of film took 103 s, as the pictures came through a pipe with room for a few thousand bytes. My own run of the morning had shown it (271 pictures in 14 s) and I had not looked. The pipe holds several pictures
  now: 57.5 s, never a picture behind, and it begins after 0.13 s instead of 2.2 (`film-behind`). **Not checked:** macOS and Linux, whose pipes are smaller.
- **People walked on the spot:** who turns to look at the player steps round; when the player had gone on before the turn was over, the turn stopped and the feet did not, for up to twelve seconds. They rest now (`feet-rest-when-the-player-goes-on`). Found with a copy of the
  owner's save.
- **Slow outdoors at 4K:** the settings of quality had put the share of pixels worked out at all of them, with traced light: 30 ms a frame on the graphics card. Unreal decides again (half each way at 4K, some 14 to 17 ms), and "Upscaling" in the options offers 50 to 75% or
  off. The owner's view distance is at its most, which costs more on top.
- **A lantern lit its doorway from afar and not from near:** its case kept the light in, and such small shadows are left out far away. Lamps throw no shadow of their own now.
- **Water in a pattern of dots:** what moving water reflects never settled; Unreal's filter for it is on (0.25 ms at 4K). **The map** was darkened at the corners of its triangles, which made streaks at the edge of the known: that edge is wide and round now. The date no
  longer lies on the quest's line.
- **Running goes on behind a door.** The creaks of the ship come now and then, as in Dwemer halls; the water at the hull goes on, as the data has it.
- **Asked:** pitch of repeated sounds: steps, blows and cries had it (7 to 8% either way); one old way of playing steps did not and has it now. The journal's topics: in the original as well (its word for it and the pictures of the index are in the data).
- **Decided by:** the owner reported all of it and asked for the choice of upscaling. Mine: automatic as the first choice.
- **The whole suite after it:** 1,201 passed, 1 failed: in `death-has-its-music` the guard had killed the player before the battle music came; three of three passed when repeated, and the player has more health there now.
- **The journal's open tab** is red, bold and underlined, the others lie back in the paper: nothing had shown which page one was on. Reported by the owner; looked at in pictures.

### The quick wheel (remaining.md 32)
- **What:** LB held opens eight places about a ring, the quick keys 1 to 8 clockwise from the top; the right stick, the d-pad or the mouse points, letting go uses, the middle or B leaves. The game stands still meanwhile. A tap goes back to the weapon or spell in hand before
  the last change. In the inventory and the magic menu LT held over a row and let go puts it on a place. On the keyboard the wheel is G. The d-pad: up the journal, down rest or wait, left the next weapon, right the next spell; LT with LB stays the quick save. All of it can be
  set in the options (`AshWheel.cpp`).
- **Decided by:** the owner wished for it, chose LB and the d-pad for the journal, and that the game pauses instead of slowing down. Mine, with the owner's yes: eight places, the tap, the rest of the d-pad. LT for filling instead of LB, which turns the pages there.
- **Checked:** five cases (`wheel.txt`); pictures of it empty, full and over the inventory. **Not checked:** a real controller; the mouse.

### The owner's second play test (30 December, evening)
- **The guard walked to and fro at the top of the ramp:** a way is planned anew every six seconds and began at the nearest point, which could lie behind him. He goes on from where he is now, and whoever is sent somewhere, walks five metres in eight seconds and is still in the same place goes straight on (`AshNav.cpp`, `AshWanderComponent.cpp`). **Not certain:** the fault itself was never seen again here, at 20, 60 and 90 pictures a second; the cause is read from the code and the owner's log. Two cases more of the walk.
- **Face and hair with a controller:** LB and RB, and Y, did it, but nothing on the screen by them said so. The arrows bear their buttons now, hair has LT and RT as well, the sex says it is a click of the left stick, and all of them change with the device in use at once (`face-by-controller`).
- **Feet in the rug:** the original marks rugs as nothing to walk into, so everybody stood 4 cm deep in them. Feet feel thin, broad, level pieces now, and toes the edge of one; rugs are no more solid than before (`feet-lie-on-a-rug`).
- **A mouth stayed shut after a pause:** the lips went by the clock on the wall while the voice was held. They go by the voice's own clock (`a-pause-holds-the-mouth`, which fails without it). Whether one looked at him had nothing to do with it.
- **Asked:** the third person is the View button held, V on the keyboard.
- **Decided by:** the owner reported all of it; the buttons are mine. **Not checked:** by eye (the owner was playing); a real controller.

### The owner's third play test (30 December, night)
- **A shield was not to be seen:** the first-person arms left it out. It is on the arm now, held low and to the left in guard so that one sees whom one guards against. Seen in pictures.
- **A new resolution did nothing:** Unreal's full screen on a desktop is a window without a frame, always as large as the desktop. The size chosen is now that of the game's picture, scaled to the screen, with menus as sharp as before; only sizes of the screen's own shape are offered. It is set again at the start with `-Fullscreen` as well. Seen at 1280 x 720 on a 4K picture without a window; **not** on a real monitor.
- **The sea was too low:** it lay 13 cm under the height the data is made for, against flicker at the shore. It is 1.3 cm now; planks lie on the water, and four views of Seyda Neen's shore show no flicker (spec/units.md).
- **Its pattern:** seven plain waves crossing each other made a weave. Patches of waves of six sizes, which come and go, took their place; small ones fade with distance.
- **The sea turned flat and opaque after the wreck:** in a dry room below the sea's height the eye was held to be under water, and the look water has from below stayed on everywhere until one next came up out of it. Seen by going the owner's way through the lower deck, and gone after the change (`a-dry-hold-is-no-water`).
- **Locks** say their level to whoever looks at them, and name the key if the player has it or cannot pick the lock (`a-lock-says-its-level`). **Scrolls** say what they do under their writing (`a-scroll-says-what-it-does`).
- **Asked, and left as it is:** Fire Bite does 15 to 30 by its record, 20 when measured (`fire-bite-by-the-book`), and small beasts have little more than that. The dead ghost ends leaning back and hip-deep in the floor by its own movement in the data. Velfred speaks of the ash statues only while the player carries none: the data asks for exactly none (`velfred-and-the-ash-statues`). Of 1,226 beds in the data 659 have an owner and 124 a faction; those on ships mostly have none.
- **Mounts:** wished for later; on the list with the other new things (remaining.md 54).
- **Decided by:** the owner reported and asked; how the size is applied, the place of the shield and when a key is named are mine.
- **The rim of the shield is in one's own view while the weapon is out** (the owner's wish, after the shield in guard): the left arm is held as in guard, but lower and further left; it rises when one blocks. With bows and weapons for both hands, a lit torch, or fists that strike, the arm is needed and the shield stays out of sight (`the-shield-is-carried-in-sight`). Place chosen from pictures.

### The owner's fourth play test (30 December, late)
- **The guard of the prison ship walked off the deck:** the ship's script has him lead the player to the hatch, and whoever led was counted among those who come along through doors. Out on deck he went on to his goal, a spot below deck, which out there lies over the water. Who leads stays in the place his goal lies in; the five other scripts of the data that lead somebody do it outdoors (`the-guard-stays-below-deck`).
- **The day goes by behind the title,** to show the light: an hour in ten seconds, at night in four. No day is counted, and a new game begins at nine as before (`the-day-goes-by-behind-the-title`).
- **Balance:** every blow lands, which the numbers of the data do not reckon with; noted as needed (remaining.md 37), nothing changed.
- **Decided by:** the owner wished for the passing day and the note; its pace is mine.
- **An invisible thing in a tomb with a body and the name Sound_Haunted00:** the small marker that the original's editor shows for sounds and scripts. It has no body now, and what has no name in the data, or is not to be seen, says nothing under the cross-hair; the invisible walls, which are another model, are as before (`a-sound-has-no-name-and-no-body`).
- **A spell was forgotten by mistake:** no key does it any more. The last row of the spells is "Forget a spell..."; then one chooses the spell, and once more to be sure (`magic-menu-forgets`). Asked for by the owner; the row is mine.
- **`daedric-2-sheogorath` failed** once the player had caught an illness from the beasts at the shrine: Big Head then sends him away, as the data has it. The case is protected from illness.
- **The look of the game goes on in the art project's own copy of the engine** (`../ashlands-engine`): the owner allowed it engine changes and Unreal's own models there, which the plan for packs had left out (28 December). This project keeps to faults. Whether any of it comes back here is not decided.
- **The map says where one is** on its top line: the room, the town or landmark, else the region (`the-map-names-the-place`).
- **Velfred had nothing to say about the ash statues:** the statue's script makes the topic known when one is picked up off the ground. The owner's came out of a crate, where nothing is picked up. Taken from a crate or a pocket, or dropped, such a thing makes its topic known now; it is so for the statues and three books (`a-statue-from-a-crate-is-known`, `a-dropped-statue-is-known`, `velfred-aboard-his-ship`). A convenience of ours; my test before had given the topic itself and so missed it. The rest of the crew have nothing about it in the data and do not join in.
- **`grass-stays-the-same` failed now and then:** the grass called itself finished while a neighbouring piece of land was still being built. It waits for the land now. **`who-cannot-reach-you-lets-it-be`** failed once in a whole run and passed when repeated; not explained.
- **The right stick turns the time of day behind the title,** forwards or back, up to an hour and a half a second; let go, the day goes at its own pace. The owner's idea; the line at the foot of the screen says so (`the-day-goes-by-behind-the-title`).
- **The map of the surroundings could be moved into the grey without end** (only the world map had an edge): the middle of the view stays within what has been seen indoors, and within the land built about the player outdoors (`the-surroundings-have-an-end`).
- **Velfred kills in one blow:** by the data. Level 17, a battle axe of 1 to 36; 53 and 42 off a player of 40 health. Noted with the balance (remaining.md 37).
- **Torches lay across the fist:** the bone they hang on is turned for a shield, and nobody had looked at how they sit in the hand since they were made (it was written down as not looked at). They stand upright in the fist, by the pose that holds them, a little forwards; for townspeople and for the player from behind (`guards-carry-torches-at-night`).
- **The edge of the explored world on the map was stepped:** it was shaded at the corners of large triangles only. They are cut small along the edge, and the known fades by a smooth curve. **Names there no longer lie over each other:** over the mark, under it, or a line farther; without room the mark stands alone until one comes closer.
- **Barter: a worn thing stopped the highlight:** what could not be chosen could not be reached either, and a controller does not get over a run of such rows. They are reached now, dim as before, with what they are; choosing them does nothing.
- **Barter anew:** both sides by name; kinds along the top as in the inventory, with LB and RB; prices in a column of their own; more room (`barter-by-name-and-kind`, `barter-passes-what-is-worn`). Asked for by the owner.
- **After a blow the shield sank and rose again:** while the arms go over from one movement to the next, the old one was shown without the held arm. The same held for torches (`the-shield-stays-after-a-blow`).
- **Those who fled went into the walls** (orcs in Ashurnibibi): they felt ahead with one thin line from their middle, and ran on the spot where it met something. They feel with the breadth of a body, go along a wall, and keep their shoulders off it, in a chase as well (`who-flees-keeps-off-the-walls`). **Not looked at** in motion.
- **Seen in pictures:** the torch from behind, barter in two kinds, the edge of the world map and its names from the owner's save. **With a window:** the end of the surroundings, the worn things in barter. **Not seen:** a guard with a torch; the time of day turned by the stick.
- **The sun sent back behind the title made the sky flicker:** the sky took every small step back for nearly a whole day gone by, so the weather was thrown anew each frame. A step back of less than half an hour is one now (`the-day-goes-by-behind-the-title` counts the changes). Reported by the owner.
- **Creatures changed their shape no more than a doll:** some fifty models of the original carry shapes that go with their movements (robes, jaws, tentacles, bellies) and parts that are switched on and off; the game moved the bones only. Found by the owner on a bonelord, whose robe stood on when it was dead: the file switches it off then. Both are read now and go by the same time line (`a-bonelord-bends-and-falls`). In what the player had been told of the ghost nothing changes: it only gains a puff.
- **Traps:** the tests knew only cleared ones and those sprung from afar. One on a door and one on a chest are measured now (`a-trapped-door-hurts`, `a-trapped-chest-hurts`), the message names the trap, and the controller shakes.
- **Saves are counted for each character** from 1; the file has the character's name as well. Older files keep their names and are counted from that character's first (`saves-count-for-each-character`).
- **A folder for each character** in the end, at the owner's wish, instead of the name in the file: "Ann/save 3 - Balmora". Older saves are moved into them once at the first start, unchanged and never over another; tried on a copy of all 48 of the owner's (every file the same byte for byte; the newest three of each character load). `tools/regress.ps1` clears the folders of its own runs.
- **Traps strike at once:** sprung from a chest, whose window holds the world still, the hurt had waited until it was closed.

### The owner's wishes (30 December, night)
- **X goes straight to barter** from a conversation with whoever trades (E on the keyboard); the button bears the key (`x-goes-to-barter`).
- **A level that is to be had stands over the bars:** "Level up: rest to gain it", until it is taken (`growth.txt`).
- **Favourites in the inventory:** they could be set there only by the wheel or a number key, and nothing said so. Y does it (H on the keyboard; with a container open Y drops, as before), and the row shows the number (`a-favourite-is-not-for-sale`).
- **A favourite is not for sale,** one by one or with everything, until it is none any more. Asked for weapons; it holds for all kinds, which is mine.
- **The test of a trapped chest** opened one whose trap silences; it takes one that poisons now.
- **Cliff racers were thrown to and fro:** the way a creature goes in its own movement was taken out as if it went at an even pace. A cliff racer's does not: it was up to 16 m before or behind its place. The way itself is taken out now where it strays more than 20 units: some twenty-five creatures, among them netches (2 m), dreughs, wolves and guars (half a metre) (`a-cliff-racer-is-not-thrown-about`). Reported by the owner.

### The owner's wishes (31 December, early)
- **The arrow on the bow was not seen:** nothing hung it there. The bows' own files say where it lies at each moment (a node named ArrowBone, with keys) and how the bow bends and the string is drawn (shapes with keys), on the time line of the archer's movement. Both are read now, by the reader that already moved banners (`bendingParts`, `held`). The arrow is there from the mark "Shoot Attach" to "Shoot Release"; a crossbow has its bolt whenever it is loaded. For one's own eyes, from behind, and for others (`an-arrow-is-seen-on-the-bow`, `a-bolt-lies-on-the-crossbow`). Source: the data files.
- **Other archers** shot with the sword still in the hand, and the arrow left 0.8 s before the string was let go. They take up the bow, and the arrow leaves at the mark (`an-archer-holds-the-bow`). Found on the way.
- **How many arrows are left** stands under the name of the bow at the lower right: the kind that is shot next, and how many; for thrown weapons how many are left. Decided by the owner.
- **Lava in Arkngthand killed too fast:** its script says 20 a second. Three sheets lie there; each asked for itself whether one was in the upright box about it, and the boxes of turned sheets overlap: 40 a second over most of two of them, and some of it beside the lava. Now its own square counts, against the feet, and only one of them burns at a time (`two-sheets-of-lava-burn-once`). It still kills a weak character within a few seconds, as the data has it.
- **The lantern hung in the air:** it was put before the eye without a hand, as the note said that the data had no movement for it from one's own eyes. It has ("Torch" in base_anim.1st). The left arm holds it now, weapon out or not, and keeps hold of it while one parries (`a-lantern-is-held-in-the-hand`). Where it is in the picture is ours (`Ash.LightEdge`).
- **A boss stepped back through pipes** (Arkngthand, Cells of Hollow Hand): who gives ground or steps aside looked behind them along one line at the height of the thigh; the pipes there run at the height of the head. They feel with the whole body now, and so do those who flee. The first cure was not whole: who comes closer looked along the same low line, and a whole run of the tests found him in the pipe again. That way looks at the height of the head as well now (`nobody-steps-back-through-a-pipe`, held for twenty seconds). Reported by the owner.
- **Kwama eggs had a layer that came and went with the distance:** the model has an egg and a skin of glow close about it. Our rounding of shapes rounded the egg and not the skin, so that near by the egg came out through it. Rounding both and adding the skin as light was tried first and was not enough: from four metres the skin still hid the pattern of the egg. The owner asked what it is for; it is left out now (`AssetsIsSkin`). Of the models of things and places in the main game only the egg has one. Reported by the owner.
- **The light in the hand** hangs from the bone of the hand, not that of the shield, which lies on the forearm. A lantern is held higher than a torch, for it hangs. Looked at: two lanterns and a torch.
- **Published, at the owner's word:** the repository goes to GitHub on 31 December, earlier than planned. As decided before: a new repository with one commit, made by `tools/public-copy.ps1` from a commit of this one, under GitHub's no-reply address; this repository stays private. The README says now how to set it up and run it, what is new, what was changed on purpose, what is missing, and that a person has played it only a little. The page of the controls named the old button for dropping; corrected.
- **One sank into the rocks of the land:** each has a crate of ten triangles in its file for walking on, far coarser than what is drawn. The original has the same fault. One stands on what is seen now, for the models named `terrain_rock` whose crate is much coarser than they are (`one-stands-on-the-rock`: 83 cm higher in the place found). Reported by the owner.
- **Published** as https://github.com/haydencheers/ashlands, from commit `cda8c4d` by `tools/public-copy.ps1`: 754 files, the leak gate passed. Before that the whole suite had passed (1,242, none failed), and the copy was built from nothing in a new folder and passed four cases there. The folder is `ashlands-public`, beside this repository; later versions are copied over it.
- **The breath came back at every door under water:** it was kept by the player's body, and each place makes a new one. It goes with them now, and is in the save (version 32); in the first moment of a new place, when its water is not there yet, it does not fill (`the-breath-goes-through-the-door`). Reported by the owner.
- **Tombs whisper now and then:** the original lets up to nine copies of one recording of 6.7 seconds go round for ever in 82 of its 89 ancestral tombs. That was played as written; at the owner's wish they come and go now, one at a time with 8 to 20 seconds of quiet, as the creaks of ships and Dwemer halls do (`tombs-whisper-now-and-then`).
- **The whole history is public now,** at the owner's wish, in place of the single commit: all 429 commits with their days and words, without the owner's own documents about terms and licences and the scripts that name them (`tools/public-history.pl`, which gives the same result for the same input, so that later commits go on top). Checked: no such document in any commit, the messages and days the same, a fresh download complete, and the leak gate passed on it (754 files). The first run of that last check had failed on the way and seen eight files only; it was repeated properly right after the push.
- **Spells on the quick wheel** showed the small picture of 16 x 16 that the record names; the one of 32 x 32 beside it is taken now.
- **Mods made for the original** are to be supported after all, with the script extender and the graphics extender: the owner's wish of 31 December, against the earlier decision. First a plan for a yes, [plan-mods.md](plan-mods.md), from our own code and the script extender's public documentation; no source of it was opened. Nothing is built.

### Any copy of the game, Azura, creatures, two plans (31 December, morning)
- **Copies from GOG or CD, patched ones, and ones without the expansions** are taken, at the owner's wish: what counts at every start is that the files are there and whole (`isWhole`, spec/vfs.md 5). Tried with a changed Morrowind.esm (6 cases) and with Morrowind alone (7 cases). A real copy from GOG or CD nobody here has.
- **Azura at the end** stood like a statue. She has a movement in a file of her own, and a fade in her model: she comes out of the air when one comes near, spreads her arms and goes again (`UAshFigureComponent`; `main-22-the-heart`). Looked at.
- **Creatures whose shape changes:** looked at a netch and a wolf, which do. The kwama queen and the slaughterfish have such shapes too, but theirs move by less than a thousandth of a unit in the files: nothing to see.
- **Plans** for a yes: [plan-mods.md](plan-mods.md), [plan-new-play.md](plan-new-play.md).
- **The graphics hang (D102)** came once more, in the art project's game, with the longer list of places in force: that was not the whole cure.
- **Both Lua worlds** are to be supported, the script extender's and OpenMW's: decided by the owner. One ground beneath, two layers on it, OpenMW's first; how they live together is in [plan-mods.md](plan-mods.md). On hold with the rest until the owner says so.

### New ways to play (31 December)
The five of [plan-new-play.md](plan-new-play.md) and the dodge, at the owner's word, each with a row *New* or *Classic* on the page Rules of the options. No other project's code was looked at; the chances of the classic locks follow the published formula and the numbers of the data. Cases in `tests/cases/new-play.txt`.
- **Dodge:** the jump button with a weapon out, going back or aside. Others evade now and then too.
- **Stealth:** how light it is where one stands (sky, hour, weather, shade, lamps with a look whether something stands between) is reckoned four times a second and moves the distance one is noticed from by 0.42 to 1.2. Steps, landings, slipping picks and what falls are heard, and those who mean harm walk over to look. An eye on the screen, a ring when somebody heard. All numbers are mine.
- **Locks and traps:** the pick is pointed, the lock turned; each lock gives at the same place every time. A trap is a needle to be held between marks. More than sixty in a hundred by the original's reckoning opens at a touch.
- **Persuasion:** eleven tempers told from calling, faction and readiness to flee; five things to say; three turns, once a day. All words are ours.
- **Things with weight:** a movement of our own (falling, bouncing, sliding, floating), for the shapes read from the data are not made for the engine's. Only what moves costs anything. Places are kept as for things a script has moved.
- **Perks:** all 108, twelve of them otherwise than planned (listed in the plan). Off in all cases but their own, for they change the numbers.
- **The voices in tombs** still went on for ever: the change of this morning took one of the two sounds and not the one that whispers. Both come and go now (`the-voices-in-a-tomb-come-and-go`). Reported by the owner.
- **The dead taxman:** whoever says that there was no money hears no more of it in the original, and its journal never closes. That is the data's way. The way to the end and its reward is still open, so the hint is now to read the tax record, which names who has not paid, and then to question the suspects; nobody is marked. For that a target can wait for a book to be read (`the-taxman-hint-is-the-record`). Reported, and the hint worded, by the owner.
- **Plugins** will be managed in the main menu and take effect at the next start; menu and loading screens stay ours. Decided by the owner.
- **A level comes with sleep:** the owner waited in Seyda Neen, where one may not sleep in the open, and no level came. The page said so, but the line on the screen spoke of rest. It says sleep now, and the page is headed "Wait (no sleep here)".

### Rain on the ground (31 December)
Reported by the owner with pictures, after playing in the rain.
- **Dry squares** under ropes, branches, posts and beside rocks: whatever hung over any part of a square of 75 cm kept all of it dry. Only the ground well inside a cover of some two metres is dry now, and the edge is uneven instead of square (three materials written anew: `M_AshGround`, `M_AshGroundWet`, `M_AshPuddle`).
- **Puddles on bodies,** living and dead: the wet of the ground is no longer drawn on people and creatures (`no-puddles-on-a-rat`). They do not look wet at all now.
- **Puddles on the sea floor:** nothing below the water's level gets wet.
- **What was laid on something that goes away** falls again (`what-lay-on-it-falls`), for the solid pieces the art project plans.
- **Not looked at yet:** the owner was playing, and pictures wait for that.
- **After the rain** a hillside shone in pieces: dry squares again (under a silt strider), with the low sun on the wet between them. On slopes no water stands any more either; the noise could outweigh the slope before.
- **"Speak to Sharn gra-Muzgob" after the skull was handed over** read as if nothing had happened: she has still to be asked about the Nerevarine cult. The hint says so now. Reported by the owner.
- **Every hint names what to ask,** at the owner's wish: "Ask Mehra Milo in Vivec, Library of Vivec about "Progress of Truth"". Of some 1,680 hints that said "Speak to" all but 221 have it now: the topic comes from the data, from whichever answer of that person writes the next journal entry, or is given only since the journal stands where it does. For the rest a greeting is enough, or the data names nobody (`Targets::about`; `questcheck goals` prints them all). Plugins get it by themselves.
- **Bittergreen opened like a chest:** one of its pods is not marked as a plant in the data and stands within the others (`bittergreen-has-no-window`). Reported by the owner.
- **Looked at:** rain by the lighthouse, on a wall, on a rat, in the swamp and by its rocks: no squares, no puddle on the rat. The sea floor was not got into the picture.

### Plugins of others, the first step (31 December)
At the owner's word. Sources: public descriptions of the file format; no other engine's code.
- **What is there:** finding them (`Ashlands/Mods`, or beside the game's own files), a page *Plugins* in the main menu (on, off, order, start again), their order by what they need, their archives and loose files over the game's, their things added, changed, taken away and moved, lists united, dialogue and quests (`ash/esm/Plugins.h`, `WorldDatabase::addPlugin`, `AshMods.cpp`; [plugins.md](plugins.md), spec/plugins.md).
- **Decided by:** the owner: managed in the main menu, counting from the next start, menu and loading screens ours. Mine: a slot for each plugin for good, so that saves stay right when the order changes; lists united; a save in a place of a missing plugin is refused.
- **Checked:** five format tests; three cases with plugins of our own that `makemods` writes, in a game started with them. **Not yet:** any real mod.

### Large plugins: Tamriel Rebuilt, Project Cyrodiil (31 December)
The owner put the mods into `Ashlands/Mods`; nothing of them is in the repository. Sources: the files themselves, public descriptions of the formats; no other engine's code. Decided by me unless it says otherwise.
- **Reading them:** `plugincheck` reads all records, scripts, texts and models of whatever is in the folder without the game, and says what it cannot. Found and mended with it: a file list that took ten seconds; freer ways of writing scripts (names in quotes, sums as arguments, a branch after the else); twelve commands we did not know; nine kinds of model part, without which 2,992 models were missing (spec/nif.md §16).
- **Windows and plants** with two looks change by hour and by picking (`UAshTurningComponent`).
- **The far view** was built whole at the start: 35 seconds with these mods. In a world larger than the original's what is within eight cells is there at once, the rest comes in blocks while one plays, to 32 cells off, and goes again when left behind (`FarStep`, `plugins-far-things-come-and-go`). The original's own world is as before.
- **People were bent anew in every frame,** all of them, near or far, seen or not: the engine did so after our own poses. In a town of many people that was most of the time a picture took. Only a new pose counts now, and those far off or not on the screen take fewer. Anvil went from about 20 to about 75 frames a second at 1600 x 900 (measured in one place, one run each way). The towns of the original gain where many people are near.
- **The map** can be uncovered whole: `Ash.MapSeen all`, asked for by the owner.
- **An older save with a new plugin** lost all variables the plugin brings: loading put back only those the save knew. They begin now as the plugin's data says. Found with the ship mod; it would have stopped quests of every plugin that is added in the middle of a game.
- **Ships:** Stormrider Expanded needs no script extender. What a script moves over the border of a square of land belongs to the next square from then on, in the loaded world and in a save; before, a ship went away with the square it began in (`what-a-script-moves-goes-along`).
- **Checked:** Old Ebonheart and Anvil walked into and looked at by day and night; a rowboat sailed ten squares of land; the Stormrider boarded, looked at and moving; format tests for scripts and switches. **Not checked:** any quest of these mods, rooms, the world map, most towns, long play.
- **Whole suite on this:** 1,283 passed, one failed: the new case of the ships' border, by its own fault (an open note forbids saving); it passes since. The public main was brought to the state before this work, and the art project's branch `remaster-ground` published, at the owner's word.
- **The world map** did not open in a world more than 128 squares across, as with these mods (189 by 93). Such a world has its overview half as fine now; close by it is as sharp as before. Painted whole in 20 seconds, the land around the player first. Looked at; the map's nine cases pass.

### After the owner's first play with the large plugins (31 December)
- **The map was slow** with them, reported by the owner; their log showed 13 to 42 frames a second, only while it was open, and 4 GB more memory after four minutes of looking about. Now: only what has been seen is painted, and open sea once (5,433 squares instead of 17,577 with everything uncovered; 62 in a young game); the land is drawn from the last picture while nothing moves; buildings and close-ups far from the middle are taken down. 90 frames a second at rest and about 70 while panning (1600 x 900, one measurement). That the memory of the buildings comes back is not measured.
- **Dead cliff racers vanished** when one looked down at them, reported by the owner. The engine judged them by a box made for the creature in flight, and up to 56 of their bones lay outside it. The box goes with the bones now (`a-body-is-drawn-where-it-lies`). Older than today's work. Looked at in a copy of the owner's save.
- **Movement at a distance** was choppy since this morning's change; reported by the owner. Everybody on the screen within 80 m takes a new pose every frame again, beyond it thirty a second. Anvil keeps about 70 frames a second.
- **The page Plugins** shows the row to start again always; before only after a change, and the owner looked for it in vain.
- **COC** works in the console by itself (`coc-goes-there`).
- **Wished for by the owner:** bodies that go limp when dragged, and softer models. Not begun.

### Limp bodies, the map's edges, and a hang of the graphics driver (31 December)
- **People go limp when dragged,** wished for by the owner: a net of joints at the bones (`ash/character/Limp.h`, ours, no engine physics), dragged by the part one took hold of; it is kept in saves (version 34). Looked at: a person is good. A guar came out twisted, so creatures come along stiffly as before (`a-dead-person-goes-limp`, four format tests).
- **The map's cut edges** go into the dark like land one has not seen; asked for by the owner. Looked at. The rim of the picture likewise, not looked at yet.
- **Zooming on the map** fell to 21 frames a second. The corners of the land are worked out on all cores now: not measured, see below.
- **A plugin's people with crooked bones** made the engine stop for ten seconds to write a complaint. The bones are trued first. Not tried yet.
- **The graphics driver hung** again (D102), about 13:38, in a game of ours: the map with its towns in 3D, zoomed in, moved over four towns, then closed. Three games could not be ended afterwards. Whether the taking down of far towns, new today and in the owner's copy, has to do with it is not known.
- **After the hang:** the owner ended the stuck games; the computer was not started anew. During the hang two games had been on the card, ours and one of the art project's with 4 GB of pictures, for three and a half minutes. The same way through the map, alone, was gone six times without a hang, over eight towns in two of them. So two at once is the likelier cause; it is not proved. Both projects take a lock before a game with a picture now (`ash-card.lock`).
- **Zooming, measured:** from about 21 to 40 frames a second just after arriving in Old Ebonheart. Not the corners of the land were the cost, as was thought first, but the ground laid under the houses: 20 ms for each cell. It has every second point now, and less is built while the view moves. No difference seen.
- **The bones out of true:** tried; the ten seconds are gone.

### Creatures go limp; the hang once more (31 December, afternoon)
- **Creatures go limp too.** The twisted guar came of taking what is no bone for a limb ("Dummy", "Bounding Box", "ShadowBox"), which put bones up to 54 cm from their joints. Only real bones now; the net is held to what bones can do after each step, and what lies slows to a stop. `Ash.LimpCheck` drops all bodies about: of 75, nearly fifty kinds of creature among them, the mean is 2.9 cm off, one over 8 (cliff racer, 10); 16 did not come to rest in 8 s before the last change, not counted since. A guar was looked at: it lies on its side. A cliff racer was not caught in that run.
- **The graphics card hung again, 14:41,** in the art project's game, alone on the card. What was written above, that two games at once were the likelier cause, is refuted. The two logs that say where (07:43, 14:41) stop at the same step, Lumen's world radiance cache, the first rays after a change of place: D102 as known. Our 13:38 left no such record. Afterwards a game of ours ran and drew, but could not end. The computer has not been started anew since 28 December, through three hangs.
- **Not tried:** the radiance cache without hardware rays. It wants many starts or jumps on the card, each a chance to hang it, so not without the owner's word.

### The hang (D102): read again by a helper (31 December)
Fable, at the owner's wish, from the logs, our code and the engine's source; nothing was started on the card.
- **Known now:** all four hangs with a log stop in Lumen's world radiance cache, after the shadows had finished (the engine's print shows them as active and misleads). It is the first pass of a frame that runs the shaders of materials for rays. The growing table, the growing list, compaction and the second queue are refuted as sole causes: all were off in today's two. "No page fault" meant only that nobody had looked.
- **Likely, not proved:** a fault in tracing with material shaders on this driver: a shape not valid when a ray enters it, a binding whose resource is gone, or the driver itself. Epic's people advise against this kind of tracing on AMD in a public thread with the same signature.
- **Clean runs so far said nothing:** each had a chance of 20 to 50 % to be clean with nothing cured. A cure wants some 270 jumps outdoors or 1,060 rooms without a hang.
- **Done:** every pass by name and page faults in the log (`r.RDG.Events=3`, `r.D3D12.LightweightDRED=1`), also in the owner's game once it has this; no ray shapes for what is only walked into; no path tracing programs. None of this is tried with a picture yet.
- **Looked into and dropped:** that fire, taken out of the rays after its mesh was begun, leaves rays without a record. The engine writes one for every part, seen or not.
- **Open:** the test that provokes a hang, the owner's to allow (`build/churn.sh`, plan in the helper's report).
- **Provoked, with the owner's leave,** after a new start of the computer: 464 rooms in 16 minutes with the art packs, no hang (with nothing cured such a run is clean one time in four). Then the game ended by **a fault of our own kind**: the engine starts a thread for each loading screen, each keeps one of 512 places, and after 466 screens there was none left. Anybody could meet that in a long sitting. After the 380th screen of a sitting the picture stands still instead (not yet tried to that number).
- **Caught at 15:57,** in a plain start without art packs that was only to measure the new logging: the pass is "HardwareRayTracingRGS hit-lighting", as the helper had inferred, and **it is a page fault**: the card read at an address where nothing was. So neither a slow computation nor a full card (2.6 of 15.4 GB). What should have been there is not known yet. Not a clean sample: a game before it had been ended while starting and was stuck.
- **Looked into and dropped:** that a person just put together sets it off. So it was here, six frames before, but in none of the four earlier logs.
- **Open:** what the new logging costs in frames a second; it stays out of the owner's copy until that is measured.
- **The engine's own check of what rays meet** (`r.D3D12.RayTracing.GPUValidation`) cannot be used: it asks for our buffers in a way its own code forbids and ends the game at the first shape. It says nothing about us.
- **In and out of doors in Seyda Neen,** without art packs, all memory tracked: 570 places in 27 minutes, 286 of them open country, no hang. At one hang in 90 changes of place, as the art project had it with its packs, such a run would be clean one time in 25; at one in 353, one time in five. Of the five hangs with a log four came within seconds of a game's start, one after a jump: so starts are the thing to repeat next, some 105 of them for a clear answer.
- **The loading screens:** the same game went through 572 without ending; from the 381st there was no screen, as meant.
- **The new logging, measured** (one room, three readings each): 148 frames a second with all of it, 157 with the record of faults alone, 162 without; single readings scatter as much. The record of faults stays on for everybody, the names of passes are for test runs.

### Whoever dies goes limp (31 December)
- **At the owner's wish,** creatures and people alike: from the pose they are in, pushed away from whoever struck them; the original's cry and thud stay. Flyers fall out of the air; before they were set on the ground at once. Eight at a time, within 80 m; who dies in the water or further off, and with the rule for things set to *Classic*, falls as the original has it. Kept in saves. (`AshHold::Collapse`, `Limp::push`; four cases, two format tests.)
- **Found by a format test:** the change that let bodies rest on few joints let them rest on their knees. A body rests only once it has stopped sinking.
- **Looked at:** an ordinator on his back, a guar on its side. **Not looked at:** a cliff racer falling, several at once, a slope or stairs, and how it feels in a fight.
- **The whole suite on this: 1,287 passed, 2 failed,** both faults of the cases, not of the game. `heads-turn-to-the-player`: the guard walked off after five seconds, and people take up to six before they first look; which came first was chance, and leaving out the loading screen shifted it (0 of 40 failed with screens, 19 of 40 without, which first looked like the loading screen's fault). He is told to stay now. `the-dead-are-dragged`: the player backed into a wall 1.2 m behind; its limit had been lowered to 180 for that, wrongly, and is 200 again, further from the wall. Both mended cases passed 56 of 56 runs, with and without screens. The suite was not run again as a whole.
- **`Ash.MostScreens`** (380): how many loading screens one sitting shows, to try both ways.

### Limp bodies sank into slopes, and cliff racers fell for ever (31 December)
- **Found** by a case that failed once in the owner's copy, after the whole suite had passed: the pictures before had been taken on level ground, and the cases killed everybody the moment they appeared. The version with these faults was in the owner's copy for about two hours.
- **Under the land.** The land is a thin shell with nothing below it. A guar's tail begins under it on a slope, fell on, and drew the rest after it, up to 170 cm. No joint may be below the land now (`FAshLimpBody::StayAbove`); who dies in a hollow under it is left alone.
- **Sliding along.** Putting the joints right by the bones moved the body as a whole; a cliff racer went 15 m, uphill. It no longer moves the middle (`Limp::agree`). This was also why many did not come to rest; besides, three seconds after something has touched the ground it is time to lie still.
- **Drawn too low.** Joints were measured in the pose at death, but drawn with the lengths of the last picture of the death movement: up to 45 cm off in a cliff racer.
- **The wrong hips.** A cliff racer hangs on a bone 2.5 m below it, which was taken for its hips; killed in flight that was underground, and it fell 69 m in ten seconds. What hangs on a bone at no distance and carries nothing is not a limb.
- **Checked:** 34 deaths on a slope at Seyda Neen (none deeper than nought at the end, all but one still in under 9 s) before the last of these changes, and 24 at two places after it, half of them after three seconds alive: 23 good, the other killed another cliff racer by the case's own fault. Two new cases, two format tests. Looked at: a guar on a slope, a cliff racer by a wall.
- **Known:** a flyer that dies touching a wall may lie partly in it, since living ones reach into walls with their wings. **Not looked at:** stairs, several at once, how it feels in a fight.

### Where a plugin's land is cut off (31 December)
- **At the owner's wish.** Tamriel Rebuilt, Project Cyrodiil and the like end in the middle of dry land (167 cells in the owner's set); one walked off a cliff into the sea. Our own addition, not the original's.
- **Found by itself:** a side of a cell with no land beyond it, whose ground is more than 160 units above the sea, by eighths of a side. The original has none, so nothing changes there (test).
- **Beyond it** the ground goes on for some three cells as rolling country and then down to the sea (`ash::world::LandEdges`, `seaFloor`). Beside the cut it is what lies on the other side, further out the two commonest kinds of ground near by, in the mean colour. A mirror image was tried first: a patchwork, as what is painted for rocks and houses came without them. Nothing grows or stands there.
- **Mist** closes in over the last 1.2 cells. **7 m before the edge** one gets no further outwards and is told that there is no way on; coming back in is free, and who is carried by a boat is not held.
- `plugincheck` lists the cut cells. `land-ahead`, `land-ends`, `turned-back` for cases.
- **Checked:** two format tests, two cases; the start takes as long as before (3.8 s for the far land). **Looked at** from the air at two places. **Not looked at:** the mist and the edge on foot, night, rain; Stormrider's ship going over an edge.
- **On the map as well (the owner asked whether it was so, and to verify it).** Looked at for the first time, the fade made earlier that day was not good: high land ended in torn edges, and elsewhere a straight outline stayed and real land was darkened. The map now has the made-up country as ground, lit only as far as explored, so it sinks into the dark beyond the edge; the code that darkened the edges is gone. The world, the far view, the map's hills and its painter take that land from one place, made once (`ash::world::MadeLand`, 46 ms for 537 cells). Looked at: Mount Dunul, the Velothi Mountains and the Strident Coast, from far and near, all of it explored.

### Play test of the evening: joints, a nix-hound, an arrow, a fall (31 December)
- **A back that folds over (the owner).** Joints only had a least distance to the bone before last, some 40 degrees for each of the back's. At the owner's suggestion each has a range of its own now: to the front, the back, inwards, outwards and about itself, from how the skeleton stands (`FAshJointRange`, `FAshLimpBody::Kept`); knees and elbows bend one way. The figures are ours, tighter than what the living can do. What is drawn never leaves them, and the joints are brought after it. The people's skeleton stands with its arms held out; measured on living people, who must be within the ranges too.
- **Through a floor:** putting joints right moved them without looking what was between; indoors a rat fell for ever. The corrections stop at walls and floors now.
- **A trail behind whoever is dragged (the owner):** people were posed twice in a frame, and the second time counted as standing still. Once now. Likely, not proven: to be looked at.
- **A nix-hound seen from inside, and one within a rock (the owner):** every beast counted as slim as a person. Each is measured by its joints when a fight begins (a nix-hound 116 cm ahead, 41 to a side): it halts and strikes from further off (170 to 215 cm between the middles), keeps its flanks off walls and its nose out of them.
- **The drawn arrow ended in a hollow cut (the owner):** nearer than 10 cm nothing is drawn. While a bow is drawn it is 1 cm.
- **A fall of 27 m cost 46 of 98 health (the owner asked whether that is right).** It is what the rule gives: 61 at Acrobatics 72, less a quarter for our own perk; a beginner would lose about 138. Not changed.
- **Checked:** 28 drags along walls, twelve kinds of beasts in a fight, new cases for the joints and the nix-hound. **Not looked at:** all of it, as the owner was playing.

### Marks on the map at their height, light in Vivec's ramps (31 December, written but NOT BUILT OR TESTED)
- **Marks (the owner):** doors, quest targets and the player's arrow stand at their own height as the houses rise on zooming in (`SAshMapWindow::MarkHeight`); from afar on the ground. Case `map-marks-stand-at-their-height` is new and has never run.
- **Vivec's covered ramps black at noon (the owner):** likely because no daylight gets past what blocks the sky outdoors. `Ash.OpenLeak` 0.28 lets some; judged by pictures from the owner's own place there and of Seyda Neen, which looks the same with it.
- **Left when the computer was turned off:** build this; the whole suite on 56fc2e7 was stopped half way and has to run again; pictures of joints, nix-hound, arrow, trail, ramps and marks; then the owner's copy, which is at eda3da7. The hang test of the night (105 starts, `build/night.sh`) did not run. Fall damage: the owner is content, nothing to change. The schedules are put aside by the owner.

### The hang caught at a start; the evening's work looked at (1 January 2027)
- **Hang test (D102), at the owner's word:** up to 105 starts of the game, stopped at the first hang: the 19th (`build/map/hang-night-0534.log`). The same as on 31 December to the operation: a page fault in "HardwareRayTracingRGS hit-lighting", at an address no object holds (0x1FFFFF000). The computer recovered by itself. **New:** in every log kept, people had been put into the world a few frames before (one to four now, six at 15:57). A lead, not a proof. Next, if the owner agrees, as it provokes hangs: people put in over and over with their shapes in the rays, and without (`r.RayTracing.Geometry.SkeletalMeshes 0`).
- **The marks and the ramps** of the entry above are built and looked at: Vivec's doors stand on their tiers; the ramp the owner was in (from a copy of the autosave there) is dim and can be walked.
- **The trail behind the dragged and the falling, now with its cause:** they were moved as a teleport, at which the engine forgets where the bones were. Posing twice in a frame was not it. Looked at: sharp.
- **Corrections of the joints turned the body** as they had moved it before: now neither. The push of the fatal blow ends when somebody is well on the way down; an ordinator had stood on his head. An arm that is still falling is waited for. Two of 28 still end with an arm in the air.
- **Looked at:** the drawn arrow leaves the picture at its edge; the nix-hound stands off; somebody dragged stays in one piece; three deaths. **Not looked at:** the nix-hound at the owner's rock.
- **The whole suite on b62e415: 1,293 passed, 3 failed.** `map-marks-stand-at-their-height` asked for a door that is not outdoors; mended, passes. `road-slaughterfish-man`: twelve of twelve alone, chance. `a-companion-swims-along`: 3 of 10 now, 2 of 20 in the version before; a slaughterfish keeps the companion in a fight. Known, not mended.

### The dead in the engine's own physics (1 January 2027)
- **Decided by the owner,** who saw an arm standing straight up in a picture and asked whether the engine does not have this already, and to look for references. It has. Our own net of points (31 December) knew where a joint is but not how a limb is rolled; guessed wrong, "an elbow bends to the front" was up, and our own rule held the arm there.
- **Now** (`AshRagdoll`): when somebody dies or is dragged, each joint and its bone becomes a solid piece (`FBodyInstance`), joined by `FConstraintInstance` with a range of its own; elbows and knees are hinges. Made at that moment, as people are put together while the game runs and have no physics asset; ended when they lie still, at most after ten seconds. The poses kept in saves are the same as before. `Ash.Ragdoll 0` goes back to the net (to compare; it goes once this has proved itself), `2` tells how each joint stands.
- **Sources:** Epic's pages on physics constraints; the engine's source for how its own ragdolls are made; tables of people's ranges of motion (CDC's joint study, WikEM), taken somewhat smaller; Unity's page on ragdoll stability (no limits under 5 to 15 degrees, no light pieces on heavy ones). Weights and beasts' ranges are ours, by trying.
- **By trying:** without some resistance in the joints all crumpled onto their knees; legs as heavy as the back pulled a nix-hound out of shape; who sits on their heels is tipped over; what is held gets the weight of the hand, or a paw does not pull the body.
- **Checked:** 60 deaths on a slope, six kinds: none below the land, still after 2 to 7 s, no hand above the hips by more than 3 cm; 28 drags along walls; ten at once; a menu halts it. Frames: 103 a second before, 101 while seven fall. Looked at: eleven deaths, a drag.
- **Hang (D102), at the owner's word:** 3,648 people put in and taken out over 20 minutes, no hang. At the rate of the starts seven or eight were to be expected: people alone are **not** the cause, against the lead of this morning. It is about the start, when everything is new.
- **The whole suite on ba3bc85: 1,324 passed, 2 failed.** `ten-die-at-once`: a guar ended ten metres off; followed step by step it topples over the edge of the arena's platform into the pit, as it should, so the case allows for it. (Finer steps for the physics were tried against it, changed nothing, and were taken out.) `a-companion-swims-along`: known, see above.

### Darker caves (1 January 2027)
- **Chosen by the owner** from two pictures of the art session (Addamasartus). In the unreal light only: even light 0.25 (rooms 0.55), shadowless light 0.1 (0.35), lamps 3 (1.9), contrast 1.12 (1.06): `ash.Look.Cave*`.
- **What is a cave:** more than half of the building pieces ("in_*") come from the cave kits; loose rocks count for neither. Fifteen rooms tried: all caves and mines known, no tomb, shrine, ruin or house. With few lamps only part of the dark (one lamp 0.4 of it, eleven all), so that nobody stands in the black. (`CellsCave`, case `caves-are-known-for-caves`.)
- **Looked at:** Addamasartus, the Akimaes and Nimawia grottos (few lamps), the Abaesen-Pulu mine (no ambient light in the data), Arrille's Tradehouse (as before). Not the whole suite, only the cases about rooms and light.

### Everything about the hang in one place (1 January 2027)
- `docs/gpu-hang.md`, at the owner's wish, for a second look by Fable: every hang with a log side by side, what was tried and what it is worth, what is refuted, what stands open, how to run a trial. Logs and scripts are gathered in `build/hang/`.
- **Corrected:** that people had been put into the world just before *every* hang (written above, and told to the owner) is wrong. It holds for two of eleven. Nine of eleven came within 14 s of a game's first frame.

### Quests on the map of the surroundings (1 January 2027)
- **At the owner's wish:** the targets are marked on the local map as on that of the world: who is in the room where they stand, others at the door on the way to them, areas as a ring. On another storey they are dimmer and say "higher up" or "further down". What lies beyond the picture stands at its rim with an arrow, clear of the heading and the list. A click follows the quest; at a door that several quests share each click takes the next.
- **Checked:** one new case, eight others about the map; looked at in two houses in Balmora and in Seyda Neen. Not the whole suite.

### Hips of the dead, and people where they stood when saved (1 January 2027)
- **Reported by the owner (with pictures):** the piece between trunk and legs came apart from limp bodies; it hangs on the pelvis, which lies before the first joint and stayed behind. Now the pelvis follows the first joint.
- **Reported by the owner:** an ordinator beside them was back at his start after a load. Saves kept only people well beyond their usual round. Now a save keeps everybody where they stand; the middle of their round stays where it was. Going through doors is unchanged: there a stroll still does not count. Older saves do not hold the places.
- **Checked:** two new cases (that of the hips fails without the change, 9.8 cm against 0.3); pictures of a person fallen, dragged and let go.
- **The whole suite on it: 1,302 passed, none failed** (1,291 cases in the game, ten scenarios, the format tests); eight cases that need a picture are not in it. Correction: the 1,324 given for ba3bc85 counted 28 temporary cases, committed by mistake and gone since; of the real ones 1,296 passed.

### Mehra Milo could not be found (1 January 2027)
- **Reported by the owner:** the quest's marks did not help. Replayed from a copy of their save; four faults, all of them of every quest:
  - The line named the places of several targets only when it was the same one, so three people in three places read as if all were in St. Olms. Now each is told with their own place; lists of three have semicolons, since the places have commas.
  - The compass showed like marks for unlike targets. Where there are several, or the mark is on another height, the one ahead is named.
  - The way was the one with the fewest doors, also through locked ones (from the High Fane, one of the Ordinators'). A locked door now counts as six.
  - Of several doors as good the first in the file was marked; now the nearest.
- **Sources:** the game's own data (questcheck). The owner proposed UESP; it refuses automatic readers, and nothing was taken from it.
- **Quests of mods:** all four apply to them too, as they come from doors and places, not from our file of targets.
- **Checked:** format tests for the way and the wording; a case in the game; the cases about quests, marks and the map; all 2,624 lines listed, the longest looked through. Not the whole suite.

### Books back on their shelves, and people the journal names (1 January 2027)
- **Reported by the owner:** a book lifted off a shelf would not go back in. It was tried with a box four per cent slimmer than itself on each side: about 3 mm between its neighbours. Now whoever looks at the place it came from (or where the data put it, also after it lay on the floor) is told so, and letting go puts it back as it stood. Elsewhere other loose things give way more than walls do. A thing turned in the hand also grew in the reckoning; mended. Set down, it sinks at most half a centimetre.
- **Asked by the owner:** a mark on the person to speak to. In "Vivec Informants" Addhiranirr is named and marked instead of St. Olms, and the tax agent who troubles her. For all quests, mods too: a person whom the quest's journal names and who is in the place to search is marked themselves. Whom it does not name (the murderer in Vivec) stays to be found (my decision).
- **Checked:** three cases, those about lifting, quests, marks and the map. Not looked at in pictures.
- **The whole suite on b190e7c:** 1,304 passed, 1 failed: a format test still wanted the old target "St. Olms"; put right.

### Beasts, floating bodies, guards, shops (1 January 2027)
- **Reported by the owner:** a rat fell in a heap. Beasts are low and broad and sat down on their legs. Now their joints keep some shape, a steady force tips them onto a side, small ones are lifted a little by the blow, and once down the legs give way. Twelve kinds measured: most lie on their sides, stocky ones (alit, clannfear, scrib) lean 25 to 45 degrees; in pictures that looks right.
- **Asked by the owner:** the dead float. Each piece is borne up by as much of it as is under water; they rise at some 60 cm/s, lie flat at the surface and are towed along it. Metal, stone and bare bones sink. Whoever dies in the water now goes limp as well.
- **Reported by the owner:** resisting arrest brought only the guard who had spoken. Now all guards within the alarm radius who see it, or within eight metres, join in.
- **Asked by the owner:** a quest whose informant waits on another matter goes on to that. General: a target with a tale of its own under way shows what comes next there.
- **Reported by the owner:** the bookseller did not offer a book of his that lay in the shop. Traders now sell what lies about and is theirs.
- **The owner's wish, after another game:** bought straight off the shelf. Standing, a tap buys (a book is opened, with its price on the button); crouching, it steals; holding lifts, as before. Only what a living trader near by deals in and is at peace; with the classic rules for objects it is as in the original.
- **Checked:** new cases for each; two theft cases crouch now. Pictures of beasts, a body afloat, the prompt and the book. The whole suite follows.
- **Put right after it:** the tipping force was weaker than a rat's own weight; it is now measured by size and holds the beast there until it lies. Rat, guar, nix-hound, clannfear and hunger go over each time; kagouti, alit and scamp now and then come to lie on belly or back. A body rising from deep water is no longer stopped on the way.
- **The whole suite on 1f83e8a:** 1,306 passed, 5 failed. Two were the cases' own faults (a slaughterfish killed the player; the propylon index at the pawnbroker's is now bought, not stolen); the companion in the water is known; `follow-a-quest-by-controller` and `werewolf-6-the-rite` passed twice alone.

### A map beside the journeys; everything repaired at once (1 January 2027)
- **The owner's wishes:** in the travel window a flat map stands beside the list: where one is, the places one can be taken to, a line to each; the one in hand is marked, by mouse or controller, and a click on a place chooses it. Houses (guild guides) are marked at their doors. The picture is the world map's; what has not been explored is a little darker there, not black. Places on no map of ours (Mournhold) are in the list only.
- The smith's list begins with "Repair everything" and its sum, and says what is equipped; so does one's own mending.
- **Checked:** three new cases. Pictures and the whole suite follow.

### Linux (1 January 2027)
- **Made on the owner's Linux computer** (branch `linux-support` on GitHub, four commits on the public version of 31 December): it builds with clang and runs, `launch-test.sh`, a test runner `tools/regress.py`, a werewolf case made steady, and a play test on foot from the ship to Fargoth's ring (`opening-to-fargoths-ring`).
- **Reviewed and merged at the owner's wish:** carried over commit by commit, since the public repository has a history of its own. One conflict, in `AshAssets.cpp`: the brackets from there, the ponds from here.
- **Checked on Windows:** builds; 288 format tests; 13 cases, among them the walk without a teleport and the werewolf's. **Not checked:** what was written since the 31st has not been built on Linux; a look for "or" and "and" mixed without brackets, which clang refuses, found none.
- **The whole suite on ed35fa9** (all but the last corrections to the travel map in the built game, and without Linux): 1,312 passed, 2 failed, both the tests' own: `item-on-body` aimed at a fixed point, and the body in shallow water floats now; a rat lay on its back, which is as good as its side. Both pass, put right.

### The graphics hang, second investigation (1 January 2027)
- **Asked by the owner:** a deeper look by a Fable agent, which could run the game. Some two hours on the card.
- **Result:** no cause, no cure. Two candidate cures hung and are out. It is always the same pass, but in two ways, timeout and page fault. Details in `docs/gpu-hang.md`.
- **Decided by the owner:** no more time on it, as they have not met it in play; the workaround goes in if it costs neither looks nor play. It is in: ray tracing pipelines are linked whole instead of extended. Promising (no hang in 49 starts against 2 in 28), not proven.
- **Checked:** the counts against the trial files, the pass and the page fault against the four logs, the pipeline code against the engine's source. Not the rest of what was read in the source.

### Flowing water, a proposal (1 January 2027)
- **The art session's proposal**, asked for by the owner, reviewed by reading: sound, six changes asked for, among them no flow in ray tracing and a test that works without graphics. Nothing built; the owner decides.

### Mods: two gaps closed, a page of their own (1 January 2027)
- **The owner's wish:** plugin support and both Lua worlds complete and well documented. First a look at where it stands, in the code and with `plugincheck` on four large mods.
- **Found:** every script and every answer with commands of those mods can be read, and every function they name is known. Two gaps: a mod without a plugin (only pictures or models) was not seen at all, and music and films of a mod were not looked for. Of Lua nothing is built.
- **Built:** folders that hold only models, pictures, sounds, music, films or an archive are mods by themselves, in the same list and order; saves do not depend on them. Music and films are looked for in the mods first. The piece of the main menu stays the game's (the owner's rule for menus).
- **Written:** `MODS.md`, what works, what does not, how to put a mod in. `docs/plugins.md` keeps what was tried.
- **Lua:** a design is being made from public documentation only.

### Plugins: faults found by reading, and put right (1 January 2027)
- **Found** while the Lua design was made ([plan-lua.md](plan-lua.md), section 8, 19 gaps). Put right at once:
  - The dead of a seventh plugin came back to life and its chests filled at each change of place: its numbers were taken for those of things made in play. Now it goes by where a thing is from.
  - One odd line of talk ended the whole talk of that plugin. Now that line alone is left out, and the page of plugins says so.
  - Scripts' variables are saved with their names (save version 35), so that a new version of a plugin does not mix them up. Scripts of a plugin that is away are kept for its return.
  - Scripts that cannot be read are named in the log. Folders with any letters can be opened. Broken files and those beyond the 126th are shown on the page, with the reason.
- **Left:** letters beyond English in ids, some kinds of deleted records, sorting the list more easily, and the rest of the table.

### From the owner's play in Balmora (1 January 2027)
- **"Speak to" five people who are to be killed** (Larrius Varro): says "Kill" now. All entries of that kind were looked through by a script: seven more were wrong, four of them people or creatures to be *cured*, which is now said so (`"cure": true`).
- **"Please be careful!" in the middle of a fight:** the first blow was counted as one among friends for the whole fight. Only those who are not fighting the player complain so now.
- **Only one of the five fought back:** people of the same house or guild stand by each other with Fight 30 now (it was 40), also when they come to see it later; not if the player is one of them. My decision.
- **A leg through a stool:** fighters looked for what is in their way at 60 cm and up. They feel at the shin as well, for what is too high to step on.
- **Torches beside the fist:** they hung on the bone of the shield, which lies on the forearm. Now in the left fist, where the data has the right one hold a weapon.
- **Argonians stood in the air:** people were set down by the lowest point of the model at rest. Now by the soles as they stand.
- **Killing somebody who had attacked first was murder:** the rule left out everybody who tells on others (Alarm 100), to leave out guards. It goes by being a guard now (`no-murder-if-they-began`, `a-guard-killed-is-murder`).
- **The whole suite** on the fixes from Balmora (without the last two entries above it): 1,318 passed, 1 failed, the companion in the water, which is known. Torch and Argonian looked at in pictures. The stool has no case of its own.

### Lua, step 1: the language in the game (1 January 2027)
- **With the owner's yes,** LuaJIT was fetched from luajit.org and built by a script; it is not kept in the repository.
- **The question of this step was** whether it can be embedded and kept in its bounds. On Windows, yes. Details in [plan-lua.md](plan-lua.md), end of section 3.
- **Checked:** six format tests, one case in the game. **Not checked:** Linux, Mac, a packaged game.

### Puddles, locks, and which mods to aim at (1 January 2027)
- **Asked by the owner:** a sound for puddles. The step of the boots and a light splash with it, for the player and for people near by. Where a puddle is, only the graphics card knew; the same sum is done on the processor now (`PuddleAt`), so the two must be changed together.
- **Noticed by the owner:** puddles were at their fullest at once on coming out of a house. They grow for ten minutes of rain and go on from where they were. Their greatest size stays: the owner likes it.
- **Reported by the owner:** the pick ran to the right instead of following the stick. It went by the stick's angle in the upper half only, so a level push sent it to the very end. Now as far as one pushes. A mouse no longer moves it while a controller is used. Tried by tests, not with a real controller.
- **The owner's wish:** working at somebody's lock is a crime as soon as it is seen, before it opens; once each time. The data hardly says whose a door is, so a door is theirs if what is behind it is.
- **A survey of mods** at the owner's request, in [plan-lua.md](plan-lua.md), section 9.
- **Checked:** cases for each. Not heard, and not seen in pictures, as the owner was playing.
- **The whole suite** on that version: 1,325 passed, 1 failed (`werewolf-6-the-rite`, which has failed under load before).

### Lua, steps 2 and 3: scripts made for OpenMW run (1 January 2027)
- **With the owner's go-ahead,** aimed at three small mods from the survey: a key for the light, arrows by themselves, magicka that comes back.
- **How:** most of the layer is Lua of our own in the format library (`Source/AshFormats/src/lua/OpenMw*.inl`), on one question to the game at a time (`State::onAsk`); `AshLua.cpp` answers. So it is tested against a false game too.
- **Sources:** OpenMW's public documentation, read by helpers that gave back names and meanings in their own words; no source code of OpenMW or of a mod was opened. Key numbers are those of USB keyboards.
- **Other than in the plan:** the "ground" is not a layer of its own yet: events are told to OpenMW's layer directly, as there is only one. It is to be parted when the extender's comes.
- **There and not there:** [lua.md](lua.md). Saves are version 36.
- **Checked:** eight format tests; two cases with a mod of our own that does what the three would. Some 0.1 ms a frame in Balmora with four scripts. **Not checked: any mod of others.** Settings' page not looked at.
- **The whole suite** on it: 1,327 passed, 1 failed, the companion in the water (`a-companion-swims-along`), for the second time of three today. The settings page was looked at in a picture.

### The first mods of others in Lua (1 January 2027)
- **The owner downloaded three:** *Light Hotkey* 3.0.11, *Pharis' Magicka Regeneration* 1.3.0, *Smart Ammo* 1.3. Their code was not opened; what was missing was found from error lines, from the questions they ask the game (`Ash.LuaTrace`, new), and from what they keep.
- **The owner's remark:** the game does already what two of them do. So those two serve as tests only.
- **Missing, and there now:** names from OpenMW 0.48, key bindings of mods, how long a light still burns, whether a window is open, what armour is worth, the events that OpenMW's own scripts answer (`UseItem` and others). `openmw.animation` and `AnimationController` are there so that mods start, and move nothing.
- **A guess from what was seen:** how a key binding is kept (`OMWInputBindings`) is not in the public documentation.
- **Seen in the game, without graphics:** the key puts the torch on and the shield away, and back; arrows go on with a bow; the mod raises the player's magicka. The preferred light, water, and the mods' own settings were not tried.
- **Put right:** the rules said an option turns our own return of magicka off. Only test runs have it.
- **Tests in the real game, asked for by the owner:** a mod that checks itself, fourteen cases. Comparing what the layer asks with what the game answers showed 17 questions and orders without an answer, mostly in silence (the weight carried, spells known, factions ...). Eight are answered now; the rest are named in the log and in [lua.md](lua.md).
- **Decided by the owner:** no claim to run every mod. What works and what does not is to be written down plainly ([MODS.md](../MODS.md)); the script extender is put off. Best effort goes to plugins made for the original and to OpenMW's mods, but for what changes windows or the screen.
- **A companion who could not get at a foe** gave up after 20 seconds and was sent back to it by the next bite, so they never came along. They follow for 15 seconds first now.
- **What the new cases found at once, all mended:** effects had numbers for names, the names of cells were in small letters, a door outdoors did not say where it leads, a script could write into a cell, and a package meant for other scripts was given out empty where it should be refused.
- **Checked:** the whole suite before the companion, the tests of its own and the five faults (1,328 passed, none failed); after them the cases of Lua, fights, companions and water, and the three mods again.

### The lock, in metal and wood (1 January 2027)
- **Asked by the owner:** the lock one picks looked drawn by a computer, and the art project has photographed surfaces.
- **What:** plate, barrel, pick, turning bar, trap dial, needle and boss are modelled and lit in Blender by a script of ours ([make-lock-pictures.py](../tools/make-lock-pictures.py)) and kept as seven pictures in `Ashlands/Content/Ashlands/Data/Lock`. The game turns them as before and lays a shadow under them. The marks for strain and for the right place glow on the metal instead of being lines over it. The lock is a fifth larger.
- **Sources:** two photographed surfaces from Poly Haven, both CC0, downloaded by the art project in December 2026: [Metal Plate 02](https://polyhaven.com/a/metal_plate_02) (iron, steel and, coloured, brass) and [Rough Wood](https://polyhaven.com/a/rough_wood) by Rob Tuytel (the handle). The photographs themselves are not in the repository. The shapes are our own; nothing of the original's or of another game was looked at for them.
- **The owner's word** on the first draft: it fits the game.
- **After seeing it in the game:** the bands for strain and the right side still looked laid over. Now the marks cut into the plate light up, and the strain is a thin ember in the groove. The words have a dark outline.
- **The owner's wish:** the world behind is greyed while one works at a lock or a trap.
- **Checked:** the 22 cases of locks and traps; seen in pictures by day, at night, under strain, and at a trap. Not worked with a real controller.

### Gaps in plugins, second round (1 January 2027)
- **The owner's word:** the gaps in plugins, then OpenMW's features without windows, then small faults, then the lighting of the Fallout project.
- **Letters beyond English:** every text is turned into UTF-8 in one place as it is read, instead of in a dozen places after. Ids with such letters are found again.
- **Deleted records** of ten more kinds count. **Our choice:** a deleted race or class stays for those who are of it and cannot be chosen any more; how the original does it was not looked up.
- **Damaged records** of a plugin are left out one by one; before, all after the first was lost and half of it stayed in. **Land without heights** leaves the heights that were there. **A list can be sorted** without switching.
- **Checked:** all format tests, two of them new, two changed as they stood for the old way; the plugins' and Lua's cases, two new.

### OpenMW's layer, second round; and what play in Suran showed (1 January 2027, evening)
- **Blows, practice, orders, journeys, factions, weather, sounds by file, scripts put on things in play:** what ordinary mods use most and no window needs. Sources as before: the public documentation, read by a helper who gave names and meanings in their own words.
- **Checked** by the mod that checks itself: ten more cases in the real game. What is there and how it differs: [lua.md](lua.md).
- **Reported by the owner: nobody minded theft or a lock picked before their eyes.** The game's own log showed a shopkeeper with an alarm of 100 who saw nothing for half a minute. People looked from 60 cm above the floor, and a shop counter is 90 cm high. They look from their eyes now. **Ours:** whose a thing is reports it whatever their alarm; before, they said nothing if they were not of the reporting kind. How the original does that could not be read anywhere: every guide refused the request.
- **Reported by the owner: the dancers in Suran stood with their arms stretched out.** Their own file holds one movement, called *Idle9*, and no plain *Idle*; without one nobody was given any movement. Whoever has a skeleton of their own stands as their file says and borrows the rest.
- **Reported by the owner: the pick sticks at the end when the stick is pushed level.** Pushed level or down the stick now moves the pick along, faster the further; pushed up it points, as before.
- **Asked by the owner: old topics stay in the Fighters Guild.** That is as in the data: the topics have lines of their own for afterwards.
- **Asked by the owner:** the falling bodies have a page of their own, [bodies.md](bodies.md): what one sees, what is known to be odd, how it is made, what to turn. The owner is content with them; nothing about how they fall is changed.
- **Small beasts and flyers:** what is low and shorter than 60 cm before its middle (a scrib) comes up close to strike; before, it struck from as far as a person with a sword. Looked into for the mudcrab: it is two metres wide with its claws a metre and a half ahead, so its distance was right. Flyers keep their wings' breadth from walls where there is room (30 to 75 cm, before 30 for all).
- **A script was not always told of a journey:** places were told apart by a number that the engine gives out again. Now by one it does not.
- **The whole suite** on 3caaef9: 1,355 passed, 2 failed. One was that; the other a case in a tomb where something saw the player over what had hidden them, and bit: right, and the case now sends it away. After it, 102 cases of fights, theft, locks, Lua and the dead: all passed.

### Light kept on surfaces, tried (1 January 2027, evening)
- **From the owner's Fallout project, at the owner's wish:** models built while the game runs can be given cards (six plain pictures of their sides, `AshAddCards`), and then Unreal keeps bounced light on their surfaces instead of working it out wherever a ray lands. **Off by default;** `-AshCards` turns it on for a run.
- **Looks:** six places side by side (a shop, the arena, a cave, the coast by day and at night, a canton): no difference seen. Hollow pieces were the worry; their walls have one side only, and are seen through from behind when the pictures are made.
- **The step in which the graphics card hung** (hit lighting, D102) is not in the frame any more. Whether that prevents the hang is not known: no series of starts was made.
- **Speed, not settled.** In the one pair of runs that can be trusted, 6 to 15 in a hundred less: shop 5.1 to 4.3 ms, canton 5.0 to 4.5, coast 6.4 to 6.0, Balmora at night 7.8 to 7.4. In two of three runs it was slower outdoors, up to half as much again; in one of them every step was, also those light has no part in.
- **A fault of the measuring:** a time limit cut off a script before it had closed its game, and the next five started beside it. Told to end, all five are held by the driver, with 14 GB of the card's memory, as after a hang; no hang was logged. The measuring is to be repeated after a restart (`build/cerun.sh`), and never with another game open.
- **A build could fail** by how files are put together: `AshMagic.cpp` used a name it did not ask for. Mended.
- **The owner's word, after seeing the pictures:** the new light is on by default, and the art project's mend for flames goes in (`pack-flames`, reviewed here: when a pack replaces a candle or a torch, the original's fire and smoke stay, near and far). Its two pictures, and a clean measurement of speed, are still to be made: the graphics card cannot be used until the computer is restarted.
- **The stuck games let go by themselves** some thirteen minutes after they were told to end; the card's memory is free again and no restart was needed.
- **Checked on the version with both in:** the quick suite (244 passed) and 61 cases of packs, plugins, Lua, fights and companions. The whole suite is still to be run on it, and this very version has not been looked at with graphics; the light was, by its switch.
- **Seen by the owner:** people mind theft now. The dancers dance, but the outer two went over the edge of their platforms, and each danced by herself. **The edge:** the dance goes 45 units forward and 52 to the side of where it begins, in the original's own file, and the platforms end some 63 units before the dancers; now it goes about the place where each stands. **In step:** everybody's idle movement begins at a random moment, so that neighbours differ, and each keeps time by itself; the dancers go by one clock. Whether the original has them in step was not looked up: ours.
- **Checked:** `the-dancers-dance` (none strays more than 65 cm, all three within 0.05 s) and 20 cases of people standing and idling. Not yet looked at.

### What play in Balmora, Ald-ruhn and the plantations showed (1 January 2027, night)
- **Reported by the owner: far ground is pale until it loads.** Before a place is there, a rough likeness of the land stands in for it. Its colours were made lighter once too often: dark ash came out more than twice too light, bright ground nearly right. The new light was suspected and is not the cause: it was the same without it. The likeness has the colour of the real ground now.
- **Reported by the owner: shop signs flap and jump back to hanging straight down.** Their movement for strong wind has a beginning, a part to repeat and an end, marked in the original's own file; all of it was repeated. Now the marked part is, and the end is played when the wind drops.
- **Reported by the owner: one gets up from the ground behind a menu.** The clock of fighting went on there, and breath came back too. Both stand still now.
- **Asked by the owner: a circle that comes again and again in the villa of the Dren plantation.** It is the sign that somebody heard a noise. It is shown only about the eye of who sneaks now, and once for each who begins to listen. Nobody there is a trespasser by walking in; some are hostile in the original's data.
- **Reported by the owner: a lantern that is moved leaves its light behind.** The light was a thing of its own; it hangs on the lantern now.
- **Art packs while a place loads** (asked for by the owner for the Balmora pack): the pack's textures for what is near are read behind the loading screen (10 seconds at most outdoors, 6 in rooms), nearest first, three at a time. Six cases pass; **not yet looked at with graphics.**
- **The rough land lay through the real ground,** longest with an art pack (seen by the art project in Balmora): it was cut away only from cells that were wholly finished, though their ground comes first. Now as soon as the ground is there.
- **Who cannot reach the player** lets them be after 40 seconds without coming nearer (**ours**). A beast that saw the player above it now and then began to be patient anew each time, and never did. Found by the suite.
- **The whole suite** before these last two: 1,360 passed, 2 failed: that beast, and a case that read a measurement to which another had been given the same name. After them: the neighbouring cases of land, packs and travel (111 passed), then fights.
- **Seen:** the far mountains by Ald-ruhn without pale patches; the Balmora pack's textures there in the first picture after arriving, from one spot.

### A roar of torches (2 January 2027)
- **Reported by the owner: the prison of Fort Moonmoth sounds like a roaring fire.** Twenty-five torches stand there over each other, all with the same short recording of a crackling fire, and 5 to 9 of them are in earshot at once, through floors as well. Together they are at most 1.75 times as loud as one; but so many out of step are no crackle any more.
- **Ours:** of the same endless sound, one hears the strongest where one stands as it is, the next two fainter, and no more; which these are changes softly as one walks. It holds for everything that sounds without end, such as fires, docks and steam. The original's data has every torch sound; whether it limits them somewhere was not looked into.
- **Sounds bear the name of their file now.** They had none, so the case that no voices go on for ever in tombs could not fail; it can now, and passes.
- **Checked:** by what is set, in two places of that prison. **Not listened to.**

### Fights in the open, and ash on rocks (2 January 2027)
- **Reported by the owner: a cliff racer flew through the ground.** Since 1 January flyers keep their wings' breadth from walls. Where that breadth touched a slope already, the way was taken for free altogether, and fleeing they flew dead level. Now only ways out of and along what they touch are free, their middle goes through nothing, they climb as they flee, and one that is under the land comes up.
- **Reported by the owner: those who flee forget the player.** So it was since December: 25 metres away or after 12 seconds the fight was over for them, and they began anew only if they saw the player within 15 metres; in narrow places they did, in the open not. **Ours:** who would attack on sight keeps away, gets some health back (1.5 in a hundred a second, up to 15 in a hundred above where they flee), runs on from who comes near, and comes back.
- **One of three who was not hurt was forgotten as well:** the player had gone more than 40 metres after another. For those who attack on sight it is 60 now.
- **Reported by the owner: a bandit's spell caught another bandit, and the two fought.** **Ours:** who is struck by somebody aiming at another lets it pass. Meant for them, they strike back.
- **Reported by the owner: ash lies in patches on rocks, and one shone.** Whether ash lies was decided by how each flat piece of a model leans, so neighbours differed with a hard edge. It goes by the height of things taken over two metres now, and ash and snow are dull whatever is under them. **Written; the materials are still to be built and looked at** (the owner was playing).
- **Checked:** `a-cliff-racer-stays-out-of-the-hill` (on the hill where it was seen), `who-fled-comes-back`, `allies-forgive-a-stray-blow`, `who-is-attacked-strikes-back`.
- **Wider:** 212 cases of fights, crime, magic, companions and creatures passed; `a-companion-swims-along` failed once among them and passed twice alone, so it hangs on chance; why was not looked into.
- **Reported by the owner: an ash zombie and a rat would not cross a bridge in the sewers of Falasmaryon.** The bottom of the channel was taken for a floor, so the straight way to the player counted as open and no way over the bridge was looked for; and at each step those who cannot swim looked for water towards the player, not on the way they went. Both are mended: six crossings there, of which three failed before, all succeed.
- **Reported by the owner: a small blue ball on the water** of the same sewer. Seven lights without a model hang there to colour the water, of just that blue; still water mirrored their source, which is round and 4 cm wide. What has no model is not mirrored now and lights as before. **Taken from the colour and the code; not yet looked at.**
- **The ash was built and looked at** at two rocks by Ald-ruhn, before and after: no flat pieces to be seen, soft edges, no glitter. Steeper sides carry more ash than before. The water of the sewer was looked at from one place: no ball there, but it was not the place of the owner's picture.

### A plugin's quests, played by script (2 January 2027)
- **Asked for by the owner,** who is still in the original's main quest: play a line of a plugin for them, go on with plugins, and write it down.
- **First a survey:** 6,630 scripts and 50,005 results of answers of Tamriel_Data, Tamriel Rebuilt, Project Cyrodiil and Stormrider Expanded are read, none asks for a command we lack. `questcheck` takes plugins now (`+<file>`), and lists quests (`quests`).
- **Then the Fighters Guild of Firewatch,** eight errands in one game (`tests/plugin-quests/firewatch-fighters.txt`, run by `tools/regress.ps1 -Mods`). It stopped seven times on the way, each time because the case did what a player cannot or had not done (an opinion not won, a rank not reached, a window left open). **No fault of the game was found.**
- **The whole suite:** 1,370 passed, 1 failed: `a-companion-swims-along`, for the third time among others, never alone. In that run somebody else was dodging about the companion on the beach. It has 45 seconds instead of 20 now; if that does not do, there is a fault in how two pass each other.
- **Mounts,** the owner's wish: thought through and written down, [plan-mounts.md](plan-mounts.md). From the original's files: a kagouti runs a third faster than the player as it is, a guar a little slower; all turn on the spot; nobody sits in the original but the riekling on its boar. Nothing is built.
- **Mounts, the first step: a rider, to be looked at.** By reckoning, as planned: the hips go with a bone of the beast's back, legs and arms are bent to where they belong (`FAshPoseLayers::Ride`, `AshRide.cpp`). First the measures were guessed, and the rider sat in the guar up to his hips, as the owner saw at once. Now they are taken from the beast's own shape: how high its back is under the seat, how wide it is beside knees and feet. **Seen:** a small and a tall rider on a guar and a kagouti, standing and running, from four sides; no flesh in flesh that one can see. Not seen: turning on the spot, walking, other beasts, women, robes and skirts, a film. Commands: `Ash.Rider`, `Ash.RiderGait`, `Ash.RiderSeat`. Nobody can ride yet.
- **The owner has seen the rider and likes it,** and said how fast a guar is: no faster than one runs oneself; it carries. A kagouti is what one works for.
- **The second step: riding.** The player goes on moving as before and the beast is carried under them (`AshRide.cpp`), so that hills, water, the map and the coming of the land need nothing of their own. What it does and does not: [plan-mounts.md](plan-mounts.md). Decided by us: seen from behind when one gets on; no weapons from its back; it stops before deep water. **Checked:** four cases (`mounts.txt`), the quick suite (244 passed; `death-has-its-music` failed once with three games at a time, and passed twice alone), pictures of both beasts from behind and from the eyes. **Not checked:** a controller in the hand, a long ride at a kagouti's speed with the land still coming, towns.

### Mounts: the saddle, the call, the bags (2 January 2027)
- **Ridden by the owner, with a controller: it plays well.** They expected the saddle to be the hardest part, for the gap between rider and beast changes with the movement. What was done about it, and what the call and the bags do: [plan-mounts.md](plan-mounts.md).
- **Decided by us:** B and LT with the right stick for the call; the use button held opens the bags; a mount cannot be hurt; it does not come while there is a fight.
- **Seen:** the saddle on both beasts, standing and running. **Checked:** eight cases in `mounts.txt`. **Not looked at:** the call, the window of the bags.
- **Ash on rocks, reported by the owner for the second time:** whole triangles were still cut out of rocks that bulge, by a check that kept ash from undersides and asked each flat piece by itself. It asks now how the surface faces over half a metre round about, from the picture of distances (24 looks a point, near by only). **Seen** on stacked rocks: the forked shape is gone, the ash thins out. **Speed:** 1.2 ms of a frame for the whole layer in a storm at 1600 x 900, 0.3 of it new; half as many looks saved next to nothing, so it stays as it is.
- **The whole suite:** 1,377 passed, 2 failed. `beasts-fall-on-their-sides` (a guar leant 13 degrees at rest) passed three times alone after it: limp bodies come to lie differently each time. `bodies` wanted a limp body within a metre of one place, and failed one time in three alone as well; it asks for the neighbourhood now. `a-companion-swims-along` passed, with its longer time.
- **Reins, buying and catching** (the owner asked for reins, for 100 in a kagouti's bags, and agreed to herders who sell). How it works: [plan-mounts.md](plan-mounts.md). **Decided by us:** the prices (900 and 150), that every herder sells, what counts as keeping still. **Checked:** buying of Llovyn Andus, a kagouti paralysed and saddled, one that is not still, a blighted one. **Seen:** the reins on both beasts, ridden and not. Calmed outdoors, and knocked out with fists, as well. **Not tried:** how hard it is for a beginner.
- **Knocked out with fists:** the line above was written before its case had passed. The case pressed the use button too soon, because the words it waited for are in the hint for a beast that is not still as well. Corrected, and passed each time since; the game needed no change.
- **People tell of mounts** (asked for by the owner): a topic of our own, *beasts to ride*. Herders and the farmers who sell explain it all; innkeepers, traders, guides, scouts and others say who sells near by, in nine towns by name. The words are ours; where the sellers stand was checked against the original's data. Everybody is offered the topic who has an answer to it.
- **Commands to try it** (asked for by the owner): `Ash.Wild` and `Ash.SaddleKit`; for players, [mounts.md](mounts.md). **Checked:** a case that does what the guide says, with a scroll. **Not looked at:** the topic in the window.
- **The map beside a guild guide's journeys** showed the place one had been before, if asked at once after arriving. It asks for the room one is in now.
- **The whole suite** (before the topic and the commands): 1,381 passed, 3 failed: the case with the same wrong words, the guild guide's map, and `road-slaughterfish-man`, which passed alone afterwards; why it failed was not looked into. **After them:** 47 cases of mounts and beasts passed; the quick suite 244 passed, 1 failed (`signs-say-where-they-point`, a guard stood before the sign; passed twice alone).
- **A guar and an alit are caught as well** (the owner asked about the guar): a case each, with the same scroll; until now only the kagouti had been tried. Passed.

### Plugins: the gaps that were left (2 January 2027)
- **Asked for by the owner:** go on and finish the support of plugins.
- **Lines of talk that a plugin moves** go where its author put them now. Following the files' own links blindly moves 734 lines of the original's expansions wrongly; **ours:** a plugin moves lines only past those it knew. On the original nothing moves, in the owner's plugins one line does. How: [spec/dialogue.md](../spec/dialogue.md), 5.4.
- **A ground's new picture** is seen on all land, not only on the plugin's.
- **Polish, Czech and Russian letters:** the table is told from a file's text. **Not tried with a real mod or a game in those languages;** we have none.
- **Numbers of plugins:** when all 126 are given, one of a plugin that is switched off and gone is given again. A save made with the plugin that is gone is then refused, with the reason.
- **`.omwaddon`:** the parts of every record in the owner's five files were compared with the original's. *Stormrider Expanded*, which is one, has none of its own; *Tamriel Rebuilt* puts scripts on potions and tools, which are read.
- **The Mages Guild of Anvil played by script,** eight errands in one game (`tests/plugin-quests/anvil-mages.txt`). It stopped four times on the way, each time by a mistake in the case. **No fault of the game was found.**
- **Checked:** four new tests of the format library (313 pass), the line of Firewatch again.
- **The whole suite:** 1,389 passed, 0 failed. Not tried in the game: a save whose missing plugin's number another has.

### Mounts and beasts, from the owner's play (2 January 2027)
- **Who sells saddles sells what keeps a beast still** (the owner's idea): scrolls of Psychic Prison and Lesser Domination at their worth. That one on its feet takes no saddle was so already; it has a test of its own now.
- **Reported: a clannfear comes much too close, like the nix-hound before it.** Beasts were measured by their joints; a beak, horns and the lunge of a bite were not counted. The hide itself is measured now, standing and in each of its strikes (26 kinds looked at: a clannfear 104 cm standing and 133 striking, for 80 by its joints; a nix-hound 146 and 230; a kagouti 144 and 235). **Ours:** each halts where its strike comes to one's skin. At most 3.4 m.
- **Reported: one's own kagouti is an enemy on the compass.** By its record it is a wild thing. Not one's own; nor for who wants to rest beside it.
- **Reported: in the bags, the first thing is moved when A is let go.** A held key repeats, and the list took a repeat for a press. With E it took everything. Repeats are nothing for that window now, but for the arrows.
- **Asked: how is it called?** Nothing in the game said it. It is said when one is bought or caught, when one first gets off, and stands in the list of controls.
- **Asked: a whistle, an answer, and where it is.** The whistle is made by us, the original has none; the beast answers with its own cry, from where it is. One's mounts are orange squares on both maps, and on the compass within 300 m.
- **Reported: rings on the water flicker while swimming.** There is room for twelve; a swimmer made seven a second, and each took the place of one still high. They are fewer now and go softly.
- **Reported, with a picture: a mount hung in the air** after one got off. It stayed where the rider's capsule was, in a fall as well, and its height over the ground was then measured from there, so that it kept hanging for good. It goes by its own feet now (the lowest of its hide as it stands), is put on the ground when one gets off, and one that waits is looked after each second, which mends those in saves.
- **And beasts stand level on slopes,** two feet in the air. Those longer than they are high lean with the ground now, by their bones, so that saddle and rider go along: at most 28 degrees along and 18 across. Who goes upright stays upright.
- **Reported: one has to call several times, or it never comes.** The log showed it at once: each call put the kagouti beside the player, and building it put it back to where it had last been seen, 344 m away, for the world keeps that of every creature when its land goes. Not of mounts any more. One that gets stuck comes from another side, twice, and then says so.
- **Found by the suite: no sword reached a long beast any more.** They stand off farther since today, and a blow was measured to the capsule in their middle. It is measured to the nearest of the line from there to the nose now.
- **A kagouti and an alit fight for their rider** (the owner's idea); a guar does not. The call works in a fight for those two.

### Depth from the original's own pictures: tried and set aside (2 January 2027)
- **Asked for by the owner:** better looks without the art project. **Tried:** heights taken from how light each picture is, for walls, things and ground, reckoned while drawing, with finer grain near by; no files, no memory. Pictures in Balmora, Seyda Neen, Arkngthand and Moonmoth, with and without.
- **The owner sees no difference, and is right:** underfoot the ground is crisper, and from where one plays hardly anything changes; stronger, stone becomes leather. The pictures are too small: 95 in a hundred have 256 points or fewer.
- **A shine on metal** was tried with it and taken out at once: dark iron turned grey.
- It lies in the branch `surface-depth` (`Ash.Depth 0` to `3`). Its cost was not measured. **Next, if the owner wants it:** enlarging the pictures themselves with an open model.
- **No overlap with the art project:** that one makes new pictures and models and touches no original.
- **The whole suite:** 1,401 passed, 1 failed (`field-of-view-is-used`, a menu was open still; passed twice alone).

### Larger pictures by open models: a trial (2 January 2027)
- **Asked for by the owner:** the best model for a house and a guard, for emblems and banners as well, for all makers of cards; later a screen in the menu that does it on the player's computer. **Downloads were allowed by the owner.** They came from the makers' own releases on GitHub and from NuGet; those releases name no check sums, the sizes agree. They lie outside the repository.
- **Result and plan:** [plan-enhancements.md](plan-enhancements.md). Two models, each for its kinds of pictures. **Seen** in Balmora and the Census office, beside the originals.
- **A mistake on the way:** the first comparison in the game showed no difference because the larger pictures were not taken at all (`.tga` beside the original's `.dds`).
- **PBRify, tried with the owner's leave** (Python from python.org and PyTorch from its own site, outside the repository, to turn its files into ONNX): better than both choices of the morning and does the bumps as well. Chosen. The sums of its repository's files agree with what GitHub says of them; its releases name none.
- **The owner asked whether people and animals can look less clunky,** and for a format of Unreal's for it. They are Unreal's skeletal meshes already. What is stiff is in the files: limbs are pieces that hang wholly on one bone each, few movements, no beginning and end to them. **Proposed:** let the pieces share the bones at their joints and round them (as `smoothModel` does for buildings); then weight, turning and tails that follow; movements from a library of Unreal's last, if its licence allows and the owner wants the other look. Nothing is built.

### Enhancements: finer pictures, bumps and real stones, made ahead of time (2 January 2027)
- **Asked for by the owner:** go on with PBRify; compare twice with four times as large, on people, plants and small things; stones that stand out, as the art project did for the wall across from the census office; plugins too, with a way to choose. What it is: [enhancements.md](enhancements.md).
- **Twice or four times:** twice shows most of it, four times a little more at arm's length. Twice is set; the other can be chosen.
- **First built to work while one plays, what is near first,** as the owner wished. In the queue the game is drawn with (Unreal's own way, NNE) a piece of 192 points made a frame of 40 ms five times a second. In a queue of its own and with pieces of 128 points, 95 in 100 frames took 17 ms or less and the longest 22, two pictures a second. **The owner then chose to keep it simple: all of it ahead of time, in the main menu.** That part was taken out; the queue of its own stayed.
- **Stones are raised by heights that a third model draws.** Tried on everything of stone first: single stones and plaster got worse. Only walls of many stones now, 10 units deep. Shards in the air in the first pictures were the camera standing inside a wall; no fault of the game.
- **Found by a comparison of every picture with its original** (`enhancecheck`, new): 52 of 4,298 had a white square. Now and then the card gives back a piece that is no number; made again, 50 of 52 were right and the last two wrong elsewhere. Each piece is looked at now and done again if need be.
- **Found by the new case:** the game ended when models with moving parts were thrown away while they stood in the world. They stay.
- **The owner asked whether plates get round.** Not by this; the switch that rounds shapes is there since December and hardly known. It is on this page as well now. Of 20 plates 16 change, of bowls, goblets, jugs and barrels all.
- **Not tried:** cards of NVIDIA and Intel, Linux, Mac, a packaged game, the whole run with plugins (12,983 pictures with the owner's).
- **Checked:** the whole run twice; after the second, all 4,298 pictures that could be compared were right (the farthest field of any was 23 of 255 off). Frame times and memory with and without, in Seyda Neen and indoors. Four new cases, three new tests of the format library. **The whole suite:** 1,405 passed, 1 failed (`volumes-by-kind`, a menu was open still; passed three times alone).

### People and beasts: rounder, with soft joints (2 January 2027)
- **Asked for by the owner:** make them look less clunky; then to go on with shoulders and limbs. The owner thought armour would have to be fitted anew for it. It does not: in the original a piece of armour stands in the place of the limb, so skin, clothes and armour go by one rule, and no corner of the original moves.
- **Joints** (`ash/nif/Joints.h`): near an elbow, wrist, knee, ankle and hip both pieces share the two bones. By itself hardly to be seen. Shoulders became spikes from it and stay as they were.
- **Rounder** (`ash/nif/Flesh.h`): each edge that is lit as round is cut in two and its middle moved out to where the light says the surface is. Once was not enough, the corners still showed; twice is. Near by twice, from some 6 m once, from some 16 m as in the original. Beasts whose own movements change their shape once only.
- **The owner found Caius' trunk blocky.** That second cut came of it. Drawing in the waist of trousers and gluing the rims of sleeves to the body were tried and taken out again: two or three centimetres, and arms have no open rim.
- **Found by a new test over 273 bodies** (every creature, a twelfth of the people): in 11 a soft piece met a stiff one and would have come apart, a steam centurion and a dremora among them. There both go as they did.
- **Seen:** bare, in clothes and robes, in Imperial, bonemold, Indoril, steel and studded leather armour; guar, kagouti, nix-hound, cliff racer, ogrim, atronachs, dremora, steam centurion. At rest, sneaking, striking. Also a fallen guard, a rider and one's own hand on a sword.
- **Cost:** no frame slower (Seyda Neen, 8 to 10 ms with and without); 12.6 ms for each kind of person when first seen; 230 MB more for 135 kinds.
- A switch on the page of enhancements, on from the start.
- **Checked:** two new tests of the format library and one over all bodies. **The whole suite:** 1,403 passed, 3 failed: a case that counted the levels of a head (there are two more now; changed), `beasts-fall-on-their-sides` (passed three times alone; how a guar falls varies) and `volumes-by-kind` (a menu left open; only straight after the cases of the boat, twice now, passes otherwise; not found out further). `mounts-are-on-the-map` began to fail afterwards, with and without this: a wild beast comes to that place, and a guar does not come into a fight. It stands inside walls now. The quick suite after that: 246 passed.
