# Mods made for the original: a plan

31 December 2026. For the owner's yes, and **begun on 31 December at the owner's word:** step 1 is built ([plugins.md](plugins.md)), but for what real mods will show. It replaces the earlier decision to leave plugins, the script extender and Lua out.

## Where we stand
**Half of it is there.** Our reader already lays one game file over another in order, records and dialogue both, since the two expansions work that way. But the three files are named in the code, in three places, and what only
plugins do is not handled:

| What | Today |
|---|---|
| A list of files to load, in order | Three names in the code (`AshScripts.cpp`, twice; `AshSave.cpp`) |
| Things a plugin **deletes** | Ignored, except in dialogue: they would stay |
| Things a plugin **moves** to another cell | Ignored |
| Whose thing it is | The number of a thing is compared without the part that says which file it belongs to. **Two plugins that add to one place would overwrite each other's things** |
| Levelled lists of several plugins | The last one wins, as in the original. Players merge them with a tool |
| A mod's own models, pictures, sounds, archives | The layers for it exist; nothing fills them |
| Saves | Name the three files; must name the mods, and say so when they have changed |

## Steps

| | What | Size | What it gives |
|---|---|---|---|
| **1** | **Plain plugins.** A folder for each mod, a list with order and switches, on a page of its own in the options. The table above mended. A missing master or a broken file is named, never a crash. Levelled lists merged by us. Test plugins of our own for each rule | L | New places, people, quests, things, replaced models |
| **2** | **Real mods.** A handful of well-known ones, played by tests as far as they go. Their quests get plain markers by themselves | M, then as faults come | Proof |
| **3** | **The script extender's older half:** its added functions for the game's own script language, twelve groups of them | M | Older mods with clever scripts |
| **4a** | **What both Lua worlds stand on:** our own list of events and abilities, asked at the right places in the engine, favouring neither. The language itself, kept in its place. No mod runs by this alone; the dodge, the noise and the perks ([plan-new-play.md](plan-new-play.md)) use it too | L | The ground for the rest |
| **4b** | **OpenMW's Lua,** as a layer on 4a | L | Its mods; the boat, if it is made with it (not confirmed) |
| **4c** | **The script extender's Lua,** as a second layer on 4a, a part at a time, in the order the wanted mods need it | XL, never whole | Most of what is made for the original's program |
| **5** | **The graphics extender:** what mods ask of it (camera, zoom, weather, scale of the windows) answered by ours | S | Mods that expect it start |

### Both Lua worlds (decided by the owner, 31 December)
There are two, which do not understand each other: the script extender's and OpenMW's. **Both are to be supported, and both kinds of mod in one game.**
- **One ground, two faces.** An event or an ability is made once, in our own words; each layer only translates. What one world cannot say in the other's words is no reason to bend the ground.
- **One language engine** for both, if it proves to fit both (LuaJIT, to be tried first).
- **When two mods want the same thing,** a price or whether one is seen, they are asked in the order of the list of mods, whichever world they are from, and the later has the last word. The page of mods shows which world a mod is from.
- **A mod made for both** is loaded once, as OpenMW's, for that layer can do more of what it is asked. The player can choose the other.
- **Safety** is the same for both: a mod's own folders, no other programs, no web, a limit of time for each call.
- **The cost:** two worlds that go on growing. Each layer names the version of the documentation it follows, and what it does not do is written down, not guessed.
- **Clean room:** from the public documentation of each. OpenMW's source stays closed to whoever writes this, as before.

### About the script extender
Its documentation lists **about 190 events, 23 groups of functions and some 550 kinds of thing** a mod may touch. It reaches into the original program, which we do not have, so each of these must be made anew on top of ours.
- **Can be done well:** events (somebody is hit, a door opens, a day passes), people, things, magic, timers, settings pages.
- **Hard:** mods that rebuild the original's windows. Ours are different windows.
- **Not to be had:** mods that change the inside of the original's program or of its models while they run.

So the measure is not "supports the script extender" but **which mods work**, and we should say so by name.
- **Clean room:** from its public documentation only. Its source is not opened, as with every other engine.
- **Safety:** such a mod is a program. It gets no way to the rest of the computer, only its own folder.
- The engine for the language is ready-made (LuaJIT, an open licence); that and any other part is asked of the owner before it is fetched.

### About the graphics extender
What players use it for, land seen from afar, better water, shadows, grass, a wider view, comes with this engine. **Its shaders cannot run here,** and need not.

## What will not fit
- **Our rules are not the original's.** A mod that mends the hit chance or the odds of a spell changes nothing here, and one that rebalances weapons was reckoned for blows that miss.
- Patches of the original's program.

## The owner, 31 December
- **Plugins are managed in the main menu, no launcher:** a page there lists what lies in the folder, switches each on or off and orders them. What is switched applies after the game is started anew, as the records are read once at the start.
- **The main menu and the loading screens stay ours.** What a mod brings for them is passed over. Should that ever be allowed, then only after a new start as well.

## For the owner to decide
1. **Which mods matter?** Three to five names decide the order of everything after step 1.
2. **A mod that contradicts our rules:** ours win (proposed), and the page of mods says that it may do less than it promises.
3. Step 1 alone first (proposed), then a look at it.

**More on scripts:** [audit-mod-scripts.md](audit-mod-scripts.md), what the script extender and OpenMW's Lua let a mod do, and what each would cost us.

## The first mods to try (the owner, 31 December)
1. **Tamriel Rebuilt,** for its size: a second landscape beside the first. By its own pages it needs Tamriel_Data and both expansions, and a patched original (or OpenMW). **The script extender is not required,** only recommended, for its own spells, weather and
   sounds. So it is the test for **step 1**, and shows how we load a very large list of things, not what we can do of the extender. The version of the day is 26.11.19.
   What it will ask of us besides plugins: whatever its quests expect of the patch for the original's program; and time and memory at the start, for all records are read then.
2. **A boat one steers:** *Stormrider Expanded* (Nexus 55408), which the owner chose on 31 December as good enough, though not the one of childhood. It is for OpenMW alone, so it waits for step 4b. Its forerunner *Stormrider* (6050), for the original's program, comes first:
   a script that moves a large thing every frame, with the player standing on it.
3. **For the extender** something else must be found that needs it, once step 3 is near.

Nothing has been downloaded. The pages of Nexus could be read only through a search.
