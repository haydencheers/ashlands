# Mods in Lua

State: 1 January 2027. **Scripts made for OpenMW run, in part.** Those for the script extender (MWSE) do not yet. Tried with small mods of our own, and with those below.

How to put a mod in: [MODS.md](../MODS.md). How it is built, and what comes next: [plan-lua.md](plan-lua.md).

## For players
- A mod in Lua goes into `Ashlands/Mods` like any other and is switched on in the page of plugins. One with a plugin and scripts is one row.
- **The game must have been built with Lua:** `bash tools/build-luajit.sh` once, then build the game.
- **Settings:** Options, *Settings of mods*. Pressed, a yes or no and a choice go to the next value; a number, a text or a key is typed.
- **A script that goes wrong** five times within a minute, or takes more than a quarter of a second at once, is switched off until the next start. The rest of the mod goes on. The page of plugins says why, and `Ash.LuaMods` in the console what each script costs.
- **What a script may do:** read its mod's files and keep its own values (`Saved/Mods/OpenMW`, and in the save). No other files, no other programs, no web. Still, it is a program somebody wrote: take it from people you trust.
- A save remembers what the scripts keep. Without the mod it stays in the save for its return.

## Mods that were tried
| Mod | Version | What happened |
|---|---|---|
| *Light Hotkey* | 3.0.11 | **Works:** the key puts on a light and takes off the shield, and the other way round. Its key is V, which changes the view here: give one of the two another key. Not tried: the preferred light, in and out of water. The list of lights it shall pass over cannot be changed yet |
| *Pharis' Magicka Regeneration* | 1.3.0 | **Works, and is better left out:** the game gives magicka back by itself and that cannot be switched off, so with the mod it comes back by both, more than twice as fast |
| *Smart Ammo for OpenMW-Lua* | of January 2027 | **Works:** arrows are put on with a bow. Not needed: the game takes the best there is by itself |

## For those who make them
Made from OpenMW's public documentation. What is asked for and is not there is **nothing** (`nil`) and is named once in the log, so a mod can ask whether it is there.

| Package | There | Not yet |
|---|---|---|
| `.omwscripts` | `GLOBAL`, `PLAYER`, `MENU` (begins with the game, not with the main menu), all kinds of things, `CUSTOM` (`addScript`, `hasScript`, `removeScript`) | `LOAD` |
| Handlers | `onInit`, `onLoad`, `onSave`, `onUpdate`, `onFrame`, `onActive`, `onInactive`, `onNewGame`, `onPlayerAdded`, `onObjectActive`, `onActorActive`, `onItemActive`, `onActivate`, `onActivated`, keys, controller and mouse buttons, `onInputAction`, `onInterfaceOverride`, mouse wheel; of the player: `onConsume`, `onTeleported`, `onQuestUpdate` | `onDropped`, `onPlaced`, `onNewExterior`, console, touch |
| `openmw.util` | all of it | |
| `openmw.async` | all timers, callbacks | |
| `openmw.storage` | both kinds, lifetimes, `subscribe` | |
| `openmw.core` | events, times, `getGMST`, `l10n` (plain lines of `en.yaml`), files, spells and enchantments to read, `sound.playSound3d` (without a place), records of factions, skills, attributes and regions, the weather now and changing it | land, the rest of weather |
| `openmw.types` | records of items, lights, people, doors, containers, to read; bags; what the player wears, read and changed; what others wear, read; health, magicka, fatigue, attributes, skills, level; effects by name; locks; stance (weapon or nothing); the player's factions, read and changed; records of classes and races; `addTopic`; the condition of the player's things, changed | dressing others; the spell stance; factions of others changed; making records |
| `openmw.self`, `nearby` | one's own thing, lists of what is near, rays | `controls`, ways |
| `openmw.world` | players, people near, `createObject` with `moveInto`, global variables of the old language, `teleport` (people, things, the player), time | pausing, scripts of the old language |
| `openmw.input` | keys, buttons, actions and triggers, the game's own among them | |
| `openmw.ui` | `showMessage` | windows and bars: asked for, they are not drawn |
| `openmw.ambient`, `camera`, `vfs` | sounds by name; where the eye is; reading files; sound files, music, `say` | moving the eye |
| Interfaces | `Settings`, `Activation`, `ItemUsage`, `UI` in what it tells, `Combat` (`addOnHitHandler`, `onHit`, what armour is worth), `SkillProgression`, `AI`; those of other mods | `Controls`, movements (`AnimationController` is there and does nothing) |
| Built-in events | `UseItem`, `AddItem`, `ConsumeItem`, `Lock`, `Unlock`, `SetGameTimeScale`, `PlaySound3d`, `ModifyStat`, `Unequip`, `ShowMessage`, `Hit`, `StartAIPackage`, `RemoveAIPackages` | the rest; one that nobody answers is named in the log |

**What differs:**
- **A blow** is told to the one who is hit before armour and all else, with health and fatigue. A handler may change them; false, or `successful = false`, and nothing is lost. Which kind of blow it was (chop, slash, thrust) is not told. Harm by magic is not told.
- **A skill that rises:** handlers hear of it after it has happened; false does not take it back. Practice can be changed or refused before.
- **Orders** (`AI`): one at a time; the active one is told with its kind and, if it is a fight or the player, whom it is about. `Pursue` is a fight.
- **Letters beyond English** are told from a file's text: Western, Polish and Czech, Russian. The last two were tried with small files of our own only.
- Attributes and skills do not tell apart what is one's own and what magic adds: `base` and `modified` are the same, `modifier` and `damage` are 0.
- Our rules stay ours: every blow lands, every spell succeeds.
- What changes the world (moving, making, wearing) is done after all scripts of the frame.
- `core.API_REVISION` is 76, lower than the documentation read (173), because not all of that is here.

**Only in part:** `activateBy` works for the player alone; `contentFile` is known for the things of plugins, not for the game's own; whether controls are switched off is known if a mod did it.

**To see what a mod wants:** `Ash.LuaMods` lists scripts and settings, `Ash.LuaEvent <name> [text]` sends an event to the world's and the player's scripts, `Ash.LuaTrace 200` writes the next 200 questions to the game into the log.

Tests: `omw_*` in `tests/test_openmw.cpp` against a false game, `tests/cases/lua.txt` in the game with the mod that `makemods` writes. Of that mod, `checks_player.lua` and `checks_world.lua` ask the real game and say what they wanted and what they found: a new thing in the layer gets a line there.
