# Mods in Ashlands

What works, what does not, and how to put a mod in. State: 2 January 2027.

**In short:** plugins made for the original load, and so do mods that only bring models, pictures or sounds. **Mods in Lua for OpenMW work in part; those for the script extender (MWSE) do not work yet.** No large mod has been played through by a person.

| Kind of mod | Works? |
|---|---|
| Plugins: `.esm`, `.esp` (new lands, people, quests, things) | **Yes.** New, and little played |
| Scripts in such plugins, in the game's own language | **Yes** |
| `.omwaddon` | **Yes, as a plugin.** The one tried holds nothing an `.esp` could not; anything else in one is passed over |
| Only models, pictures, sounds, music or films, without a plugin | **Yes,** since 1 January |
| Archives (`.bsa`) of a mod | **Yes** |
| Functions the script extender adds to the game's own language | **No** |
| Lua for OpenMW (`.omwscripts`) | **In part,** since 1 January: [docs/lua.md](docs/lua.md). No windows or bars of mods |
| Lua for the script extender (`MWSE/mods/.../main.lua`) | **No.** Put off |
| Patches of the original's program, shaders of the graphics extender | **Never.** There is nothing here they could be applied to |
| Art packs made for Ashlands | **Yes,** another matter: [docs/packs-and-mods.md](docs/packs-and-mods.md) |

## What to expect, and what is a fault
**A mod that uses only what these pages call supported shall work; where it does not, that is a fault of ours: please report it.** What is not listed as supported is not promised.

| Kind | Expect | If one does not work |
|---|---|---|
| Plugins, models, pictures, sounds | Practically all | A fault, but for the gaps below |
| Lua for OpenMW, but for what changes windows and the screen | As much as we can manage; today small mods that use what [docs/lua.md](docs/lua.md) lists | A fault if all it asks for is listed there; else something not made yet. The log names what was asked for |
| Lua for the script extender | None | Not planned for now |

**Will never work:**
- Mods with program code of their own (`.dll`), and those that change the original's program in memory. The patches of the original's program are among them.
- Mods that change the windows, menus or what is shown on the screen, for OpenMW too: ours are made differently and stay ours. Nor those that reach into the original's 3D scene.
- Shaders made for OpenMW or for the graphics extender.

**Load, and do not do all they mean to:** mods that change a rule that is ours, and those for the main menu or the loading screens (both below).

**Gaps in plugins that are known and not mended:** more than 126 plugins at once; outdoor squares that a plugin deletes whole stay, without what it deletes in them one by one. **Mended on 2 January and not tried with a real mod:** letters of Polish and Russian files. The whole list: [docs/plan-lua.md, section 8](docs/plan-lua.md#8-what-plugins-still-lack).

**The aim** (1 January 2027): our best for plugins made for the original and for mods made for OpenMW, as long as they leave the windows alone. The script extender's are put off.

## Putting one in
1. **Make a folder for it** in `Ashlands/Mods` and put into it what the mod's download holds: the `.esm` or `.esp`, `Meshes`, `Textures`, `Music`, `.bsa` and so on. "Open the folder for plugins" in the game goes there.
2. **Start the game** and choose **Plugins** in the main menu. What was found is listed, switched off.
3. **Switch on** what you want.
4. **Start the game again now.** Everything is read once, at the start.

```
Ashlands/Mods/
    Some Land/
        Some Land.esm
        Meshes/...  Textures/...
    Better Trees/               a mod without a plugin
        Textures/...
    Large Mod/
        00 Core/                folders within a mod are looked through
        01 Larger Pictures/     and each is switched by itself
```
- **Keys of mods in Lua** are changed in Options, *Settings of mods*: type the name of a key (`L`, `F5`), of a button of the controller (`Pad LeftStick`) or of the mouse (`Mouse 4`).
- Plugins that lie beside the game's own files, in `Data Files`, are found too. Models and pictures there are always used.
- A folder that holds a plugin brings its own models and pictures with it. What lies in folders *within* that one is not looked through: move an optional part out beside it.

## Order
- **The later one has the last word** where two change the same thing. *Load it earlier* and *later* move the one pressed last. **Sort the list** lets you press plugins without switching them, and adds *first* and *last*.
- Whatever a plugin needs is loaded before it in any case, and `.esm` before the rest.
- **Lists of random things** (what a chest or a shop may hold) are put together from all plugins. No extra tool is needed for that.
- Mods without a plugin stand in the same list and follow the same order.

## Saves
- A save remembers its plugins. Loaded without one of them, the game says which is missing. A save made *in* a place of a missing plugin is not loaded.
- **Taking a plugin out of a game under way is never safe,** here as in the original. Keep a save from before.
- Mods without a plugin can come and go; saves do not depend on them.
- Do not change the numbers in `Saved/Plugins.txt`: saves know a plugin's things by them. There is room for 126 plugins; what has no plugin does not count. When it is full, a new one gets the number of one that is switched off and no longer in the folder. Saves made with that one then say so and are not loaded.

## When it does not work
| What you see | Why |
|---|---|
| *Not loaded: it needs X, which is not there* | Another mod is missing. Its page says which |
| *Not loaded: it needs X, which is switched off* | Switch that on too |
| *Cannot be used* | The file is broken, made for another game, or beyond the 126th; the row says which |
| It is not in the list | It lies too deep: two folders below its own at most. Or it is one for the script extender |
| Switched on, and nothing changes | The game was not started again; a later mod changes the same; or the mod changes a rule that is ours |

**Rules that are ours.** Here every blow lands and every spell you can pay for works ([spec/rules.md](spec/rules.md)). A mod that mends the chance to hit, or the odds of a spell, changes nothing. One that gives weapons new numbers works, but was reckoned for blows that miss.

**Left as they are:** the main menu, its music and the loading screens, whatever a mod brings for them.

## What was tried
Machines have looked at four large mods, people hardly at all: *Tamriel_Data*, *Tamriel Rebuilt*, *Project Cyrodiil* and *Stormrider Expanded*, all at once.
- On 1 January every one of their 6,630 scripts and 50,005 answers with commands could be read, and every function they name is known here. Of 40,048 models none was unreadable, and every placed thing has its model.
- That says they can be read, not that their quests can be finished. **Two lines were played to the end by script:** the Fighters Guild of Firewatch and the Mages Guild of Anvil.
- What was looked at in the game, and what was not: [docs/plugins.md](docs/plugins.md).

To check a mod yourself, before playing it (the tool is built with the [format library](README.md#building-the-format-library)):
```
build\formats\Release\plugincheck.exe "<Data Files>" Ashlands\Mods
```
It names things without a record, scripts that cannot be read, functions we do not have and missing models. Large mods take a minute or two.

## Lua: where it stands
**Scripts made for OpenMW run since 1 January, in part:** keys, timers, settings, what one carries and wears, health and magicka, doors, what is kept with a save. Windows and bars of their own are not drawn, and are not planned. What is there and what is not: [docs/lua.md](docs/lua.md). Of the script extender nothing runs, and no message says so.

There are two kinds, which do not understand each other. In this order:
1. **The ground,** begun: our own list of things that happen and things that can be done, and the language itself, kept in its place: a mod sees its own folder, no other programs, no web.
2. **OpenMW's Lua,** begun: the smaller and tidier of the two.
3. **The script extender's Lua,** put off. It would never be whole: part of it reaches into the original's program, which is not here.

The plan: [docs/plan-mods.md](docs/plan-mods.md). The design: [docs/plan-lua.md](docs/plan-lua.md). What the two ask for: [docs/audit-mod-scripts.md](docs/audit-mod-scripts.md).

## For those who make mods
- The functions of the game's own language that can be used, and how to try them: [docs/console.md](docs/console.md).
- How plugins are laid over the game, exactly: [spec/plugins.md](spec/plugins.md).
- Quests of a mod get marks on the compass and map by themselves, as far as doors and places tell. A mod can bring better ones: [docs/quest-targets.md](docs/quest-targets.md).

Reports are welcome: which mod and version, where you were, what you did, what you expected.
