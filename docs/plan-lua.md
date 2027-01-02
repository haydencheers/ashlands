# Lua mods and the rest of plugin support: a design

1 January 2027. A design, nothing of it is built. It carries out steps 3 to 5 of [plan-mods.md](plan-mods.md) and keeps what was decided there. What a player needs to know is in [MODS.md](../MODS.md).

**Sources:** OpenMW's Lua reference (openmw.readthedocs.io, "latest", API revision 172 on one page and 173 on another), the script extender's documentation (mwse.github.io/MWSE), LuaJIT's own pages and the Lua 5.1 manual; mod pages through a search. No source code of an engine, an extender or a mod was opened.
Our own code was read as it stood this day. Line numbers move: the function's name counts.

**Marks:** **there** = a function of ours answers, only the wrapping is missing. **small** = up to a day or so. **large** = something new must be made. **never** = not to be had.
*Read* = found in documentation or code. *Judged* = my opinion, not tried.

**Step 1 has been tried, on the same day, and the answer is yes:** see the end of section 3.

## 1. In short

| At the end of step | What works |
|---|---|
| 0 | Faults of plugins mended. The worst: **whoever is killed in the seventh plugin or a later one lives again after the next door** (section 8) |
| 1 | The language runs in the game, kept in its place. A small mod of our own greets the player. No mod of others yet |
| 2 | The ground: the events and abilities of section 2, tried by tests. The game's own parts may use them too |
| 3 | OpenMW's small mods: keys, messages, timers, storage, things near by, saves |
| 4 | OpenMW's settings pages, activation, use of items, skills, blows. The first step worth showing to others |
| 5 | OpenMW's own windows and bars on the screen |
| 6 | OpenMW's larger mods: new records, orders to people, movements, camera |
| 7 | The extender's functions for the old script language |
| 8 | The extender's first useful tenth: settings pages, some thirty events, some sixty functions |
| 9 | More of the extender, by mods wanted |

**Never, in either world:** mods that rebuild the original's or OpenMW's windows from within; shaders; models changed inside while the game runs; other programs, web pages, the clipboard; libraries in machine code (`.dll`), the language's `ffi`; patches of the original's program; main menu and loading screens.
**Runs, but does less than it promises:** whatever changes the chance to hit or the odds of a spell. We have neither.

## 2. The ground

### How it is made
Portable, in `Source/AshFormats/include/ash/mods/Ground.h`, no Lua and no Unreal in it. The game side is one new file, `AshGround.cpp`, as `AshScripts.cpp` is for the old language.

```
Value      nothing, yes/no, number, text, a thing (64-bit handle), a small list
Event      what it is, named values, which of them may be changed, "stopped"
ask(e)     before something happens: listeners may change or stop it. At once, on the game's thread
tell(e)    after it has happened: nothing to change
Abilities  an interface like ash::script::Host: the game implements it, tests have a false one
```

- **Nobody listening costs one look into a table.** The event is not even filled in (`if (Ground.hears(Ev::Blow))`). `DeliverHit` and `HandleActivation` are run often enough for that to matter.
- **A thing is a handle, never a pointer.** `HandleOf` and `RefOf` (`AshScripts.cpp:1074`, `:1083`) do this already for the old language, 1 is the player. `RefOf` also makes a stand-in for somebody who is not loaded: the ground needs a second way that says "not here" instead.
  Handles are dealt anew on loading (`AshSave.cpp:816-818`), so **in saves a thing is written by its key,** `UAshReferenceComponent::Key()` (`AshReference.h:43`).
- **Units:** the ground speaks the original's (1 unit = 1.32 cm, angles in radians), as both worlds do. `AshUnits.h` has it.
- **An event within an event:** a mod that hurts somebody while it is told of a blow raises the next one. At most eight deep, then the innermost is not asked.

### Who has the last word
Each world has an order of its own: *read:* OpenMW asks handlers from the last loaded to the first, and one that returns false keeps the rest from being asked; the extender asks by priority, high first, and a listener may claim the event. Those orders stay as they are **within** a world.
Between the worlds the ground asks **one world as a whole, then the other. Second comes the one that holds the latest mod, by the list, that listens to this event.** What the first one changed is what the second one is shown; "stopped" can be taken back. So the latest mod always has the last word, whichever world it is from.

### Events
"May" = what a listener may change; *stop* = it does not happen. All places are in `AshRuntime/Private` unless said otherwise.

| Event | When | May | Where to raise it | Mark |
|---|---|---|---|---|
| `start` | records read, before the menu | | `UAshScriptSubsystem::Initialize`, `AshScripts.cpp:1030` | there |
| `records` | plugins are laid over, nothing uses them yet | every record | the same, between `:1005` and `:1006` | small |
| `frame` | each frame, menus too | | `UAshScriptSubsystem::Tick`, `:1414` | there |
| `new-game` / `loaded` | the game stands | | the end of `UAshSaveSubsystem::ApplyPending`, `AshSave.cpp:995` | there |
| `save` / `saved` | | *stop* | `Save`, `AshSave.cpp:630`; values from mods are collected in `CaptureState`, `:447` | there |
| `thing-here` / `thing-gone` | a thing is built or unloaded | | `UAshReferenceSubsystem::Register`, `Unregister`, `AshReference.cpp:79`, `:86` | there |
| `cell-here` / `cell-gone` | a place is built, left | | `AshWorld.cpp:410` (when `bAll`), `:469`; rooms `AshCells.cpp:533` | small |
| `cell-entered` | the player is in another cell | | `AshScripts.cpp:1408` | there |
| `target` | another thing under the crosshair | | `UpdateFocus`, `AshInventory.cpp:643` | small |
| `activate` | the player uses a thing | *stop* | see below | small |
| `blow` | it lands, all is reckoned | damage, fatigue, knock-down, *stop* | `DeliverHit`, `AshCombat.cpp:391`: once before `:501`, once before `:540` | there |
| `hurt` | health is lost to magic, a fall, lack of air | damage | `HurtPlayer` `AshCombat.cpp:669`, `DeliverSpellDamage` `:677`; lasting effects come through these two as well (`UAshMagicSubsystem::Apply`, `AshMagic.cpp:480`). Not blows: those are `blow` | there |
| `death` | | | `OnActorDied` `AshCombat.cpp:978`; `PlayerDies` `:932` | there |
| `swing` | a blow or shot begins | *stop* | `AttackReleased` `:1056`; others: `BeginAttack` `AshCombatComponent.cpp:658` | there |
| `shot` | an arrow leaves | | `Shoot` `AshCombat.cpp:822` | there |
| `blocked` | | how much | `Blocked` `:719` | there |
| `fight-begins` / `fight-ends` | | *stop* the first | `StartCombat` `AshCombatComponent.cpp:414` (at `:424`), `StopCombat` `:503` | there |
| `noticed` | does this one notice the player | yes or no, distance | `Notices` `AshCombat.cpp:1241`, `NoticeReach` `:1262` | there |
| `crime` | somebody saw it | fine | `CommitCrime` `:1314`, before `:1365` | there |
| `cast` | a spell is about to leave the hand | cost, *stop* | `Cast` `AshMagic.cpp:1545`, before `:1587`; others `ActorCast` `:1382` | there |
| `magic-lands` | effects reach somebody | the list, *stop* | `Affect` `:808`, `AffectSelf` `:770`, `LandOnPlayer` `:1814` | there |
| `magic-ends` | | | in `Apply` `:480`: what `tick` has let go must be told back | small |
| `use` | an item is used from the bag | *stop* | `UseItem` `AshInventory.cpp:982` | there |
| `eaten` | potion, ingredient | | `Consume` `AshMagic.cpp:1599` | there |
| `put-on` / `taken-off` | | *stop* the first | `Equip` `AshInventory.cpp:1186` (beside `NotifyEquip`, `:1203`), `Unequip` `:1219` | there |
| `picked-up` / `dropped` | | | `PickUp` `:163`, `Drop` `:1292` | there |
| `bag-open` / `bag-closed` | container, body | *stop* the first | `OpenContainer` `:263`, `CloseWindow` `:368` | there |
| `book` | | text, *stop* | `ShowBook` `:825` | there |
| `price` | buying, selling | price | `UAshServicesSubsystem::Price` `AshServices.cpp:315` | there |
| `service-price` | training, travel, repair, spells | price | reckoned inside `ShowTraining` `:920`, `ShowTravel` `:1001`, `ShowRepair` `:1163`, `ShowSpells` `:963`: one function for all first | small |
| `offer` | does the trader take it | yes or no | `Accepts` `:333` | there |
| `traded` | | | `Buy` `:437`, `Sell` `:452`, `StrikeDeal` `:589`, `BuyHere` `:397` | there |
| `rest` / `woken` | | *stop*, hours | `Rest` `:1314`, `WakeToCreature` `:1346` | there |
| `hours` / `day` | time jumps; midnight | | `HoursPassed` `AshSky.h:42`; `Tick` `AshSky.cpp:89` | there |
| `weather` | begins to change, has changed | | `ForceWeather` `AshSky.cpp:234`, `UpdateWeather` `:246` | there |
| `talk` / `line` / `goodbye` | | | `Start` `AshDialogue.cpp:356`, `Show` `:452`, `End` `:422` | there |
| `line-chosen` | which reply of a topic | *stop* this one | `selectResponse`, `AshFormats/src/dialogue/Dialogue.cpp:446`: needs a question back to the caller | small |
| `opinion` | | number | `Disposition` `AshDialogue.cpp:256` | there |
| `journal` | | *stop* | `AshScripts.cpp:658`; the text in `AddJournalEntry` `AshDialogue.cpp:737` | there |
| `topic` | a topic is known | | `AshDialogue.cpp:469`, and `AddTopic` in `HandleCall` `:599` | there |
| `skill-used` | | which, how much, *stop* | `UseSkill` `AshCharacter.cpp:562` | there |
| `skill-rose` / `level` | | how much | `:573` and `RaiseSkill` `:584`; `LevelUp` `:614` | there |
| `lock` / `trap` | tried, opened, sprung | *stop* | `AshLocks::TryUnlock` `AshLocks.cpp:120`, `SpringTrap` `:214` | there |
| `jump` / `landed` / `dodge` / `water` | | *stop* the first | `AshPlayer.cpp:1070`, `:310`, `:1047`, `:355` and `:363` | there |
| `key` | key, button, wheel, stick | *stop* | a second `IInputProcessor` beside `FAshPadInput` `AshGamepad.cpp:211` | small |
| `menu` | a window of ours opens or closes | | no one place: `IsMenuMode` `AshScripts.cpp:1587` asks eight. Compare once a frame, name them | small |
| `sound` / `voice` / `music` | | which, *stop* | `PlayEffect` `AshVoice.cpp:84`, `Say` `:25`, `Request` `AshMusic.cpp:105` | there |
| `script-runs` | a script of the old language | *stop* | `Vm::runObject`, `Vm::runGlobalScripts`, `AshFormats/src/script/Vm.cpp:265`, `:466` | there |
| `list-rolled` | what a levelled list gave | which | `pickLeveled`, `AshFormats/src/items/Items.cpp:210` | small |
| `movement` | a clip begins, a mark in it is passed | | `UAshPoseComponent::Play`, `FireNotifies` `AshActors.cpp:226`, `:509` | small |
| `hit chance`, `cast chance` | | | **never raised**: no such rule here | never |
| `model read`, scene nodes | | | our models are built otherwise | never |

**`activate` is the one that needs care.** There are two ways in: `UAshTravelSubsystem::Activate` (`AshDoors.cpp:349`) calls `HandleActivation` for what is aimed at (`:358`) and again for the door it finds (`:379`); scripts come by `DefaultActivate` (`AshScripts.cpp:1374`).
A thing with an `OnActivate` script gets its turn a frame later (`PendingActivation`, `:1356`). *Proposal:* ask at the top of `HandleActivation` (`:1330`) and remember the answer for this press, so a door that is aimed at is not asked twice; and ask in `DefaultActivate` only when a script or a mod is the one who activates.

### Abilities

| Group | Answered by | Mark |
|---|---|---|
| Find a thing by id, go through those near by | `UAshReferenceSubsystem::Find` (`AshReference.cpp:92`), `TObjectIterator` as in `AshScripts.cpp:1423`. A list by kind and distance is missing | small |
| Place, turning, size; move, also to another place; show, hide, make, remove | `MoveTo`, `Make` in `AshWorldFunctions.cpp` (`:66`, `:137`): closed up inside one function, to be taken out | small |
| Records: every field of all kinds, read | `ash::esm::WorldDatabase` | there |
| Records made by mods in play | `made_` in `findBase` (`WorldDatabase.cpp:363`) shows the way. Workers read the records meanwhile (`AshScatter.cpp:260`, `AshTerrain.cpp:301`): a table of its own with a lock | large |
| Records changed before the start | in `records`, before anything reads them | small |
| Health, fatigue, magicka, attributes, skills, AI numbers | `StatFunction` (`AshScripts.cpp:140`), `GetStatValue`, `SetStatValue` (`AshCombatComponent.cpp:1445`). "Base", "changed by magic" and "damaged" are apart in ours too but not handed out apart | small |
| Bags: count, add, take, go through, wear, condition, charge, soul, owner | `InventoryOf`, `HolderByKey`, `Equip`, `AshWear`, `ChargeLeft`. People's dress is chosen by us (`AshOutfit`): to order them to wear a thing is new | small, the last large |
| Spells known, effects at work: read, add, end | `Learn`, `Forget`, `OnThem`, `AffectSelf`, `ScriptCast`; for others `SpellsAdded` | there |
| Orders: go, follow, escort, wander, fight, stop | `AiTravel` and its like (`AshWanderComponent.h:53-62`), `StartCombat` | there |
| Steer a body by hand (the player's or another's) | | large |
| Talk: start, topics, opinion, factions, journal | `AshDialogue` (`HandleCall`, `HandleFactionCall`) | there |
| Locks, traps, doors | `SetLock`, `UAshReferenceState::Locks`, `Toggle` | there |
| Time, its speed, weather, region | `UAshClockSubsystem`, `ForceWeather` | there |
| Stand the game still while a mod wants it | menus stop the clock, not fights: one counted "held by" list | small |
| Rays; sight; a way from here to there | engine rays, `CanSee`, `ash::nav` by the data's path grids. There is no walkable mesh | small; the mesh large |
| Sounds, voices, music | `UAshVoiceSubsystem`, `AshSoundAsset`, `UAshMusicSubsystem::Stream` | there |
| Movements: play a group, which one plays, speed | `PlayIdle` (groups 2 to 9), `UAshPoseComponent::Play`, `Seek`. By name, blended by parts of the body | large |
| Camera: where, which way, mode, width of view | `AshView`, `AshPlayer.cpp` | small |
| Light effects on a body or a spot | `UAshSpellShowSubsystem::Once` | small |
| Message, question with buttons, a line typed in | `UAshMessageSubsystem::Show`, `ShowWithCallback`; `AshWrite::Ask` | there |
| A list with two columns and tabs | `SAshListWindow::Set`, `SetTabs` | there |
| Free windows and bars | | large |
| The old language: variables, start, stop, run a line | `LocalsFor`, `Vm::startScript`, `runFragment` | there |
| Files: a mod's own folder, one to write | `AshMods::Within` keeps within a folder (`AshMods.cpp:140`) | small |

## 3. The language engine

### Recommendation
**LuaJIT, with its compiler to machine code switched off.** Then it is an interpreter like plain Lua, only a good deal faster (judged), and time limits work. The compiler can be tried later by a switch, never for a mod that has once run too long.

| | Plain Lua 5.1 | LuaJIT, compiler off | LuaJIT, compiler on |
|---|---|---|---|
| Building | Our own compiler, as the shims do now | Its own build, once for each system | The same |
| Time limit by a count hook | Works | Works (judged; to be proven first) | **Does not:** *read:* compiled code ignores hooks |
| `goto`, `\x` in texts, `math.log` with a base | **No** | Yes (*read:* always on) | Yes |
| `__pairs`, `table.unpack` | No | With its build switch `LUAJIT_ENABLE_LUA52COMPAT` (*read*) | The same |
| Pausing a coroutine inside a `pcall` | No | Yes (*read*) | Yes |
| Mac: right to run code made on the spot | Not needed | Not needed (judged) | Needed in a hardened app (*read,* Apple) |

Plain Lua 5.1 would be the safer **build,** but not the safer **choice:** OpenMW's documentation promises mods `goto` and several later additions, and a text with `goto` in it does not even load in 5.1. The C interface of both is the same, so our wrapping is written against 5.1's and **plain Lua stays the way back** if one system makes trouble.
LuaJIT is under the MIT licence. Fetching it needs the owner's yes, by the earlier decision.

### Building and linking
- *Read:* there are no ready files and no numbered releases: one takes its repository at a certain state. **Note that state (the commit) in our docs.** Supported: Windows x64 and ARM64, Linux, macOS; ARM64 as a chip. The pair macOS and ARM64 is not named as a pair.
- *Read:* it is to be built apart and linked, not compiled among our sources. `msvcbuild` on Windows, `make` elsewhere, on a Mac with `MACOSX_DEPLOYMENT_TARGET` set. A static library suits those who load no libraries of their own at run time: that is us.
- A new module `Ashlands/Plugins/AshImport/Source/ThirdParty/LuaJIT` of type `External`, with headers and one static library each for Win64, Linux and Mac; a script `tools/build-luajit` that makes them. The CMake build of `AshFormats` links the same files, so **the same engine is tested without Unreal.**
- New code: `Source/AshFormats/src/lua/` (state, sandbox, wrapping, both layers as far as they need no game), with shims in the `AshFormats` module like the rest. The game side only implements the ground.

### One state or several
**Two: one for each world.** Within a world mods hand each other functions and tables (OpenMW's interfaces, the extender's shared modules), which cannot cross states. Between the worlds nothing may leak: they have different globals. OpenMW's `LOAD` scripts get a third that is thrown away after the start.
Each OpenMW script has its own environment within the state. The extender's mods share one, as its own documentation has no walls between mods; only dangerous names are missing.
The cost: a mod cannot be cut out of a state. **Switched off** means that its handlers, timers and events are no longer called.

### Memory
- *Read:* LuaJIT wants its own way of making a state (`luaL_newstate`) used, so a limit by our own allocator is out. **Instead:** the amount in use is asked after each call and in the time hook: over 256 MB for a world, collect; still over, the mod that is running is switched off.
- One call can ask for a giant text at once (`string.rep`, `table.concat`): `string.rep` is wrapped with a limit of 16 MB; the rest is a risk that stays.
- Cleaning up runs in small steps each frame, not whenever it likes.

### Time limits
1. A count hook every 10,000 steps of the interpreter looks at the clock. Over the limit it throws an error. In play **250 ms for a call**; at the start and on loading 10 s. From 8 ms on, the log notes who was slow.
2. **A mod may catch that error** with its own `pcall` and go on. So the hook keeps throwing from then on, and our `pcall` and `xpcall` pass "stopped" errors on instead of giving them to the mod.
3. Hooks belong to a coroutine in plain Lua; in LuaJIT there is one for all (from a mailing list, not its documentation). `coroutine.create` is wrapped to set it again: right in both.
4. **Inside a C function no hook runs.** Ours are short. `string.find` with an evil pattern on a long text is not: no limit but the length of the text (1 MB).
5. A watchdog thread that stops compiled code from outside: not proposed; nothing in the documentation makes it safe.

**If the compiler is ever wanted:** only after a mod was measured to need it, for that mod alone (`jit.on` and `jit.off` work for single functions, *read*), and its time limit is then gone. The player would have to say yes.

### Errors across C++
- *Read, in Unreal's build tool:* exceptions are **on** when building for the editor and **off** in a packaged game (`UEBuildTarget.cs`, `bEnableExceptions`). So a fault here may show only in the package: **the Lua tests must also run in a packaged game.**
- *Read, LuaJIT:* how well a Lua error and C++ get along depends on the compiler and how it was built. In the worse case it jumps over C++ without running destructors.
- **Rule: no Lua error ever passes a C++ object that has something to clean up.** Each wrapped function is two: an outer one in plain C style that reads the arguments and calls the inner one; the inner one is C++, does not touch Lua and returns a value or a text of what was wrong. Only then, with nothing left open, the outer one raises the error.
- **Every way in goes through `lua_pcall`.** After it: was the mod stopped within? Then the outer call is stopped too.
- No C++ exception is thrown on purpose. The panic handler writes the log and ends the game properly: it means a fault of ours.

### When a mod fails
An error is logged with mod, file and line. **Five errors within a minute, or one stop for time or memory: the mod is switched off** until the next start, named once on the screen and with its reason on the page of plugins (`AshMods::Failed` and `Mods.Trouble` do that for plugins, `AshMods.cpp:120`). What it had stored in the save is kept.

### Threads
**Everything on the game's thread.** Events arrive there already; workers (ground, scatter, film, music) never raise any. OpenMW's `async` is a matter of timers, not of threads.
**Not in the middle of things:** leaving the place, loading a save, destroying the thing that is being asked about. Such orders are put in a queue that is worked off at the end of `UAshScriptSubsystem::Tick`.

### What mods may use
`string`, `table`, `math` (no `randomseed`), `coroutine`, `bit`, `os.date`, `os.time`, `os.clock`, `os.difftime`, `pcall` and the basics; `require` of our own. **Not:** `ffi`, `jit`, `debug` (only `debug.traceback`), `package`, `io`, `os.execute`, `loadfile`, `dofile`. `load` takes text only: **compiled Lua is refused,** as OpenMW does (*read*) and LuaJIT advises.
Reading goes over the same layers of files as models do; writing into `Saved/Mods/<mod>/` only, 16 MB for each mod.
*Read:* LuaJIT's makers do not call any of this safe against somebody who means harm, and recommend a process apart. **So the page of plugins says, once, that a mod is a program of a stranger's.**

### Step 1, tried (1 January 2027)
**Yes to LuaJIT, on Windows.** `tools/build-luajit.sh` fetches it at the state b82d612 (v2.1) and builds it; the format library and the game link it where it is there, and do without where it is not. `ash::lua::State` (`Source/AshFormats/src/lua/State.cpp`) is the language with its bounds; `Ash.Lua` runs a line in the game.
- **The time limit works with the compiler off.** Sixteen programs that never end, in protected calls, coroutines, sorting, replacing, comparing and printing, are each stopped within a second and cannot catch it; the next call goes on.
- **Two holes found and closed.** While the watch's own error goes up, no watch is kept, so a mod's error handler that never ends would have stopped the game: it is not asked then. And a mod stopped *within* `load` left LuaJIT believing that the watch was still at work, and it never looked again: nothing of a mod's runs in there now, and after each stop it is tried whether the watch still looks. If not, the state is given up.
- **Memory:** a table without end is stopped, and what it took is given back. Texts made at once are limited.
- **Speed:** 20 million rounds of a simple loop in 0.14 s, without machine code.
- **Not yet tried:** Linux, the Mac, a packaged game (there Unreal switches exceptions off). **Known to be left:** a search with an evil pattern runs inside C, where nobody looks at the clock.
- **How it deviates:** one `State`, not two yet; the count of errors that switches a mod off comes with the first mods.

## 4. OpenMW's layer

### Finding them
`.omwscripts` beside the plugins, in `findPlugins` (`AshFormats/src/esm/Plugins.cpp:68`, `isPlugin` `:29`): a new kind, `isScripts`, without a slot as mods of looks have none (`:153`). *Read:* one script a line, `FLAGS: path.lua`, `#` for remarks, flags parted by spaces or commas.
`GLOBAL`, `MENU`, `PLAYER`, `LOAD`, `CUSTOM` and the kinds (`NPC`, `CREATURE`, `DOOR`, `WEAPON` ...). Order within the file counts. Paths go through the layers of files, so a mod's Lua may lie in its `.bsa`.
A parser of sixty lines; a broken line is named, not fatal. A mod with a plugin **and** scripts is one row on the page, or people switch on half of it.

### Contexts

| Context | For us | Mark |
|---|---|---|
| `GLOBAL` | lives as long as a game | there, after step 1 |
| `PLAYER` | the same, bound to the player | there |
| Local, by kind or `CUSTOM` | begins with `thing-here`, sleeps with `thing-gone`. Only for kinds that some script names. Plain statics without a script have no reference here (`AddReference`, `AshCells.cpp:193`): such a thing cannot carry a script | small |
| `MENU` | lives from the main menu on, over loads. Our menu stays ours: it may read, count, listen to keys, but show nothing there | small |
| `LOAD` | once, in `records`. Needs the records as tables that can be changed | large |

**Things in bags are no objects here.** In OpenMW each is one (*read:* they count as inactive); ours are stacks (`ash::items::ItemStack`) until one has a history of its own (`Single`, `AshInventory.cpp:1052`). A handle for "this id, in this bag, with this state" is made for a mod, and says it is not valid once the stack has changed. Good for reading, moving, wearing. **Its `id` does not last over a save unless the thing is a single one.**

### Packages

| Package | What for | Mark | Notes |
|---|---|---|---|
| `util` | vectors, colours, turnings, boxes, numbers | small | Portable, needs no game. In C++ for the vectors, as they are used in every frame |
| `async` | timers, callbacks | small | Three clocks: play, game, real. Saved timers by name |
| `storage` | values kept, global and the player's | small | To disk in `Saved/Mods/OpenMW/`. Three lifetimes (*read*) |
| `interfaces` | what scripts offer each other | small | Pure Lua, with overriding in load order |
| `core` | time, settings of the game, sending events, things' own fields | mostly there | `getGMST` reads all records. `l10n` needs a reader for its message files: small. `land`, `weather`, `sound`: there, but for the sun's share and the moons: small |
| `types` | records and state, by kind | mostly there | Of some 90 functions for people, things, doors and locks. ESM4 kinds: never, answered as "none" |
| `self` | one's own thing | there | `controls` (walk, turn, attack by order): large |
| `nearby` | lists near by, rays, ways | small | `castRenderingRay` as the ordinary ray. Ways: by the path grids, and the mesh functions say "no mesh found", which is one of their own answers |
| `world` | all places, making things, pausing, the old language | small | `getCellByName` and its objects without building the place: from the records and `UAshReferenceState`. `createRecord`: large |
| `input` | keys, actions, triggers | small | Its key codes in a table to Unreal's. Mods' actions get a page of keys beside ours (`AshKeyPage`) |
| `ui` | messages, elements on the screen, settings pages | message there, **elements large** | See below |
| `camera` | where, which way, modes | small | `Static` and offsets yes. Mode changes through our own view switch |
| `ambient` | sounds and music without a place | there | |
| `animation` | movements by name, glows | large | The reading half first: which one plays, how far |
| `vfs` | reading files of the layers | small | Going through names by their beginning needs a list we do not hand out yet |
| `markup` | YAML to tables | small | A reader for the plain half of the format |
| `menu` | saves: list, load, save, new game | small | From `UAshSaveSubsystem`. **Deleting a save: refused** (judged) |
| `content` | records before the start | large | With `LOAD`, step 6 |
| `postprocessing` | shaders | **never** | `load` gives a shader that is never on, so mods go on |
| `debug` | | small | Only the questions |
| `openmw_aux.*` | calendar, time, util, ui | small | Written anew from their description |

**Interfaces of built-in scripts:** OpenMW has part of its game in Lua and lets mods change it. We answer with the ground's events:

| Interface | Ours | Mark |
|---|---|---|
| `Settings` | section below | small |
| `Activation`, `ItemUsage` | `activate`, `use` | there |
| `SkillProgression` | `skill-used`, `skill-rose`, `level` | there |
| `Combat` | `blow`. Handlers are asked **at once,** not a frame later. `successful` is always true; what a mod sets there is passed over, damage 0 is not. Ratings of armour: `ash::combat::armorRating` | small |
| `UI` | which mode is open, open one of ours; `registerWindow` refused with a line in the log | small, the last never |
| `MWUI` | templates: frames and letters in our look | with elements |
| `AI`, `Crimes`, `SpellCasting`, `Projectiles` | `AiTravel` and the like, `CommitCrime`, `ScriptCast`, `Shoot` | small |
| `Camera`, `Controls`, `GamepadControls`, `AnimationController`, `Drowning` | a few switches each | small |

### Handlers, events, and when changes take place
- **Engine handlers:** of 36 (*read*), most have an event in section 2. The layer itself answers the rest (console, size of the window, state of the menu, overridden interfaces); the three for touch never come. `onUpdate` is called **while paused too, with 0** (*read*). `onConsoleCommand`: `Ash.Lua player|global|menu <line>`.
- **Events between scripts:** data is written down and read again on the way, so nobody holds another's table. They arrive **in the next frame**. *Read:* handlers from the last script to the first; false ends it. Built-in ones (`AddItem`, `UseItem`, `Died`, `Unequip`, `AddVfx`, `Lock` ... some 28 on the page) are ours to answer.
- **Changes wait.** What alters the world is put in the queue and done after all scripts of this frame have run: moving, making, removing, wearing, pausing. A mod that reads back at once sees the old state. *Read* of events, pausing and new objects (which start hidden); *judged* for the rest. Numbers of oneself (health, skills) change at once.
- **Order in a frame:** built-in events, mods' events, timers, `onUpdate` (global, then local, then player), `onFrame`, the queue.
- **Reading only what is near:** a local script may change only its own thing (*read*). The wrapping keeps to that, as mods test for the error.

### Elements on the screen
The largest single piece. A mod describes a tree (`Widget`, `Text`, `Image`, `Flex`, `Container`, `TextEdit`, `Window`; place and size both relative and in points; layers; templates) and asks for `update`. **One translator to Slate, `SAshModCanvas`:** a canvas for each layer, each element built anew on `update`, pictures from `UAshAssetSubsystem`.
What the extender's windows need (section 5) is nearly the same tree, so the tree is **the ground's own,** and both layers describe it. With a controller: whatever can be clicked can be reached by the arrows, which no mod provides for; the order is from top to bottom.

### Settings pages
*Read:* a page has groups, a group settings: key, name, description, default, a renderer. Six renderers: line of text, yes or no, number, choice, colour, key. **One window for both worlds:** "Settings of mods", from the options and the pause menu: a list of mods, then `SAshListWindow` with a row for each setting: pressed, it goes to the next value; numbers and texts by `AshWrite::Ask`. Groups are tabs.
Renderers a mod draws itself: shown with their name and value, and not changed, until step 5. In the main menu only the player's own (permanent) ones can be changed, for the others belong to a save.

### Order of the work
`util`, `async`, `storage`, `interfaces` → `core`, `types` (reading), `nearby`, `input`, messages → saves → `Settings` → `Activation`, `ItemUsage`, `SkillProgression`, `Combat` → `types` (changing), `world` → elements → `camera`, `ambient`, AI → `createRecord`, `content`, `animation`, `controls`.

## 5. The extender's layer

### Finding them
*Read:* `Data Files/MWSE/mods/<folder>/main.lua`, folders within folders too by the key `lua-mod`; a file `<name>-metadata.toml` names version, needs and `load-priority`. Libraries in `MWSE/lib`.
**For us:** below each mod's folder, `MWSE/mods/**/main.lua`; each is a row of its own on the page, marked *script extender*. The order is the player's; `load-priority` only breaks ties at the first finding. What the metadata says it needs is checked and told.
`require` looks in `MWSE/lib`, then `MWSE/mods`, over all mods that are switched on, and never for `.dll`.
**A mod for both** has a `main.lua` and a `.omwscripts` under one folder: OpenMW's is used, and a row in its tip lets the player choose.

### Events
*Read:* `event.register(name, function, {filter, priority, doOnce, unregisterOnLoad})`; a listener gets one table, some of its fields may be changed; `block` stops the thing, `claim` keeps others from being asked; `event.trigger` lets mods raise their own. All of that is a hundred lines of Lua of our own.
**A trap:** the documentation says in one place that returning `true` blocks and claims, and on many pages that `false` does. *To be tried with the two meanings;* until known, either counts for events that can be blocked.

| Of 191 events | By | Mark |
|---|---|---|
| Some 75 | one of ours in section 2, another name | there |
| Some 45 | one of ours with more said, or asked at one more place (`spellResist`, `potionBrewed`, `enchantedItemCreated`, `calcMoveSpeed` ...) | small |
| Some 35 | windows, tips, filters of lists in them | large; about ten of them (`uiActivated` for a few well-known menus) can be raised without giving the window |
| Some 20 | models, body parts, drawing, movements | large to never |
| The rest | `calcHitChance`, `spellCast`'s chance, `calcHitDetectionCone` ... raised never; **registering is allowed and noted in the log,** so the mod still loads | never |

These are counts by reading the names (judged).

### Namespaces

| Group | How many (*read*) | What of it | Mark |
|---|---|---|---|
| `tes3`: find and read (`getObject`, `getReference`, `getCell`, `findGMST`, `iterateObjects` ...) | ~90 | nearly all | there |
| `tes3`: change (`addItem`, `setStatistic`, `positionCell`, `applyMagicSource`, `setAI...`, `updateJournal`, `lock` ...) | ~75 | most | small |
| `tes3`: screen, camera, fade, message, sound, music | ~35 | most | small |
| `tes3`: animation, models, menus opened by name | ~20 | a few | large |
| `tes3.player`, `mobilePlayer`, references, mobiles | hundreds of fields | **by use:** each field that is not there is named in the log with the mod's name, so the next ones to make are known | small each |
| `data`, `tempData` on things | | kept by key in the save; only texts, numbers, yes/no, tables (*read*) | small |
| `timer` | 4 | three clocks, saved ones by name | small |
| `mwse`: config, log, translations | ~15 | yes. Config as JSON in `Saved/Mods/<mod>/`, first read from the mod's own `MWSE/config` | small |
| `mwse`: overriding scripts of the old language | 2 | by `script-runs` | small |
| `mwse.mcm` | ~26 | yes, see below | small |
| `tes3ui` | 57, and an element with 56 fields and 61 functions | messages, questions, choosing an item: there. `createMenu` and elements: on the tree of section 4. Finding and altering **our** windows: no | large / never |
| `mge` | 48 | camera and zoom yes, shaders "off" | small |
| `ni*` | ~140 kinds | hide a node, hang a light: perhaps. Else none | never |
| `json`, `yaml`, `toml`, `lfs`, `string`, `table`, `math`, `logger` | | `lfs` only within the mod's folder | small |

### The first useful tenth
`event`, `timer`, `mwse.loadConfig`, `mwse.log`, `json`, **`mwse.mcm`**, `tes3.messageBox`, `tes3.player` and `mobilePlayer` (place, cell, numbers, bag, magic), `tes3.data` and its game settings.
Events: `initialized`, `loaded`, `save`, `saved`, `simulate`, `enterFrame`, `keyDown`, `keyUp`, `mouseButtonDown`, `activate`, `activationTargetChanged`, `cellChanged`, `damage`, `damaged`, `death`, `attack`, `combatStart`, `combatStarted`, `combatStopped`, `equip`, `equipped`, `unequipped`, `exerciseSkill`, `skillRaised`, `levelUp`, `spellCasted`, `calcBarterPrice`, `calcMoveSpeed`, `barterOffer`, `itemDropped`, `journal`, `menuEnter`, `menuExit`, `weatherTransitionStarted`, `detectSneak`.
**Fields that do not exist** give an error with a clear text, not silence: silence breaks a mod somewhere else.

### Its settings pages
Onto the same window as OpenMW's. Template → mod, page → tab, category → heading, setting → row. Yes/No, On/Off, slider, percentage, dropdown, cycle, text, colour and key each have a row; an info is a line that cannot be pressed, a button a row that runs. Exclusion pages (two lists) are our two columns. `createCustom` and anything drawn by hand: named and left out.

## 6. Saves
A new part at the end of `FAshSaveData::Serialize` (`AshSave.cpp:249`), version 35 (`kSaveVersion`, `:68`). One block for each mod, each with its length before it, so that a block nobody can read is carried along untouched.

| Part | Holds |
|---|---|
| Head | version of the block, world (1 OpenMW, 2 extender), the mod's name |
| OpenMW | for each script: path, whose (key, or "global", "player"), what `onSave` gave, its timers; the storage that belongs to this game; `CUSTOM` scripts hung on things |
| Extender | `data` by thing (key), and by item where there is one; its saved timers |
| Made by mods | records made in play, as fields by name, and which mod made them |

- **Values:** a small format of our own: nothing, yes/no, number, text, table, vector, colour, turning, thing (by key). Depth 32, 4 MB a mod. What cannot be stored is an error to the mod, as documented.
- **No Lua is called that could fail while a save is half written:** all mods are asked first, in `CaptureState`; who fails keeps what they gave last time.
- **The automatic save at a door** calls them as well (`Autosave`, `:1475`): the same time limit, or doors stutter.
- **A missing mod:** its blocks stay in the save and are written again, and come back with the mod. `Content` (`SaveContent`, `:344`) lists script mods too, but without a slot a missing one is only told of, never a reason not to load.
- **A mod new to a save:** `onInit` instead of `onLoad` (*read*). A thing whose key is gone is "not valid".
- **Loading** ends all scripts of the game before (`CloseEverything`, `:1020`) and begins with fresh environments.
- **The checkpoint after death** is a save like any other and needs nothing more.

## 7. Tests
Three layers, all with small scripts of our own, none copied:

| Layer | What | How |
|---|---|---|
| Without Unreal | language, sandbox, time and memory limits, order between worlds, `.omwscripts`, `util`, timers, events, storage, values in and out, mcm to rows | `tests/test_lua.cpp` in `ash_formats_tests`, against a false ground, as `FakeHost` is for the old language |
| In the game, no window | each event once as it comes and once changed or stopped; each ability | `tests/cases/lua.txt`, tag `plugins`: they have a game to themselves already (`tools/regress.ps1:138`, `-AshMods=`). `makemods` writes the script mods too |
| In a package | errors across C++ with exceptions off, on all three systems | one case, once before a release |

A new query `lua <name>` reads what a test script has put down (`FRunner::Query`, `AshTestCases.cpp:417`), and `Ash.Lua <context> <line>` runs one.
**The harsh ones first, for they decide on the engine:** an endless loop; one inside `pcall`; one in a coroutine; a table that grows for ever; an error thrown through three layers of calls in and out; `load` of compiled Lua; `..` in a path; a mod that hurts somebody in the event of a hurt.
**No drift from the docs:** each wrapped name is registered with its mark; `Ash.Lua list` prints the table for the readme, and a check like `tools/console-check.ps1` compares.
**The readme:** `docs/lua.md`, begun with step 3, for players (what runs, by name of mod) and for authors (what is there, what differs, by world). MODS.md links to it.

## 8. What plugins still lack
**Mended since, on the same day:** P1, P2, P3, P4, P6, P13; of P10 the silence. **In the evening:** P5 (for Western European letters; files in Polish, Russian and the like use other tables and show wrong letters still), P7, P8 (a damaged record is left out alone, and the page says so), P9, P11, P15, P19. **On 2 January 2027:** P12 and P14, letters of Polish and Russian files, P17 (*Stormrider Expanded* is such a file and holds nothing of its own), and numbers of plugins that are gone are given again. **Left:** P16, which is as we want it, and room for more than 126 at once. They stay in the table for the reasons.

Found by reading our code; **none was tried in the game.** Places in `Source/AshFormats/src` unless said otherwise. What the original does in a case could not be looked up (UESP's format pages refuse automated reading): marked *(?)*.

| # | What | Where | How bad | Size |
|---|---|---|---|---|
| P1 | **The seventh plugin's people come back to life, and its chests are full again.** A plugin's things are numbered slot × 0x1000000. `AshRefill` takes every number from 0x7000000 on for something a script made: that is slot 7. At each change of place `Sweep` forgets whoever it thinks made and gone: death, wounds, bag, script variables. Bodies that should only go are forgotten too, creature lists never roll again. Today's list has six, so the next one installed has it | `AshRefill.cpp:21`, `:98`, `:143`, `:169`, `:217`; called from `AshCells.cpp:536`; numbers from `AshReference.h:140` | **High** | S: ask the origin in the key (`made`, `shot`, `summon` ...), not the number. A test with slot 7 |
| P2 | **One odd line of talk ends the whole talk of that plugin.** An unknown part in an INFO, a condition we do not know, a DIAL without DATA: reading stops there, only the log says so. Quests break without a sign | `dialogue/Dialogue.cpp:203`, `:311-318`, `:332-335`; `AshScripts.cpp:1019` | **High** if met | S: leave out that line, count them, say it on the page |
| P3 | **A plugin made anew (a new version) loses its scripts' variables in a running game.** They are saved by place, not by name, and given back only if the number of them is the same. Another number: all begin at 0. The same number in another order: wrong values | `AshScripts.cpp:1169-1171`, `AshSave.cpp:839-841` | **High** for long games | M: names into the save |
| P4 | **Taken out and put in again, a plugin's running scripts are gone** after one save in between: an unknown one is skipped on loading and so not saved again. That it is missing is told only once, for the next save lists today's plugins | `AshSave.cpp:836`, `:344` | Middling | S: carry unknown ones along |
| P5 | **Letters beyond English.** Ids and names are kept as the files have them (Windows-1252) but turned into the game's text as if they were UTF-8. A name shows wrong letters; **an id with such a letter is not found again.** Talk, books and the sheets are right | `AshInventory.cpp:86`, `AshCells.cpp:86`, `AshScripts.cpp:72`; `toUtf8` is there, `esm/EsmFile.cpp:186` | Middling; high for plugins in French, German, Spanish. Polish and Russian use other tables | M: turn all texts once, on reading |
| P6 | **A mod's folder with such a letter** (or a user's name): found and listed, then "cannot open", on Windows | `esm/EsmFile.cpp:71`, `bsa/BsaArchive.cpp:57` (`fopen`); right in `vfs/FileSystem.cpp:106` | Middling | S |
| P7 | **Deleted records.** Taken away are things, scripts, spells, enchantments, sounds, start scripts, globals. **Not:** topics (stay, and may change their kind), places, land, paths, ground textures, factions, classes, races, birthsigns, regions, sound rules. Races, factions, classes, signs and regions are read **as if they were new and empty,** if the record holds no more than its name | `esm/WorldDatabase.cpp:94-105`, then `:131-149`, `:240`; `dialogue/Dialogue.cpp:308` | Middling, seldom | S |
| P8 | **A plugin that breaks off half way stays half in.** What came before the fault is laid over, the file is called "not loaded", and the next plugin gets its number in the list: land may then show the wrong textures. Its models and pictures stay as well | `esm/WorldDatabase.cpp:109-121`, `:248` | Low, damaged files only | S: read all first, then lay over |
| P9 | **Land is taken whole.** Who changes only the colours or textures of a square and leaves out the heights takes the heights away; then made-up ground is put there. Two plugins on one square: the last wins (as in the original) *(?)* | `esm/WorldDatabase.cpp:116-124`, `AshCells.cpp:309-310` | Low to middling | S: what is missing stays; textures need the number of their own file |
| P10 | **The 127th plugin is not in the list, without a word.** Numbers are never given back, so 126 *ever found* is the limit, switched on or not. Long lists of mods have more | `esm/Plugins.cpp:157-159` | Middling for those | S to tell it and to free numbers by hand; L for more (numbers of 32 bits are in all saves) |
| P11 | **Sorting the list.** To take one in hand one must press it, which **switches it**; then one step at a time. Also a plugin may be moved before an `.esm`, which does nothing | `AshMods.cpp:201`, `:216-231` | Middling, with a controller more | S: a row opens a choice: on/off, up, down, first, last, before ... |
| P12 | **Moved replies.** A plugin that changes a reply and its neighbour keeps the old place. What the original does is unknown; order decides which reply is heard | `dialogue/Dialogue.cpp:292-302`, default in `Dialogue.h:196` | Unknown *(?)* | S, once known |
| P13 | **A script that cannot be read is not told of,** not even in the log: the list of errors is never looked at. The thing just does nothing | `script/Vm.cpp:97`; no use of `errors()` in the game | Middling | S |
| P14 | **Ground textures by id:** a plugin that gives an old one a new picture changes only its own land | `esm/WorldDatabase.cpp:128` | Low *(?)* | S |
| P15 | **A global that changes its kind** from whole to broken numbers stays whole | `esm/WorldDatabase.cpp:180-183` | Low | S |
| P16 | **Game settings:** all are read, but our code asks for about seventy. The rest changes nothing, in silence. Right for our rules; the page of plugins could say how many of a plugin's have no use | `esm/WorldDatabase.cpp:162` | Low | S |
| P17 | **`.omwaddon`** is read as an ordinary plugin. Whether the editor of OpenMW writes parts of its own is not in its manual; see P2 for what would happen in talk. `.omwgame` is not taken | `esm/Plugins.cpp:31` | Unknown | S to look |
| P18 | **Fonts:** only the daedric one comes through the layers, the rest is ours. **Splash pictures:** only the game's own, as decided | `AshInventoryWindow.cpp:66`, `AshLoadingScreen.cpp:117` | None | - |
| P19 | **The same plugin in two folders:** the first is taken, nobody is told | `esm/Plugins.cpp:152`, `:168` | Low | S |

**Looked at and found right:** numbers of things by master, things moved to another cell and moved again or taken away by a later plugin, things deleted, ground texture numbers by file, path grids (a later one replaces the whole grid), levelled lists put together, globals and start scripts of a plugin that is new to a save, a save in a place that is gone.

## 9. Steps
**The owner's word of 1 January 2027:** best effort for plugins made for the original (section 8) and for OpenMW's mods (steps 4 and 6), **without anything that changes the windows or the screen: step 5 falls away.** The script extender (7 to 9) is put off. Steps 0 to 3 and parts of 4 are done.


| Step | What | Size | What the owner can try | Mods for proof |
|---|---|---|---|---|
| **0** | P1, P2, P13, P6, P4 at once; P3, P5, P11 next | M | Kill somebody in the seventh plugin, leave, come back | any seven plugins |
| **1** | LuaJIT built on three systems; state, sandbox, limits, the harsh tests; `Ash.Lua`. **Ends with a yes or no to this engine** | M | Type a line of Lua in the console; a mod of ours that greets | ours |
| **2** | The ground: events marked *there* first, abilities; both asked by a false world in tests | L | Nothing to see but the speed: no slower with no mod | ours |
| **3** | OpenMW a: finding, contexts, `util`, `async`, `storage`, `core`, `types` reading, `nearby`, `input`, messages, saves | L | A first real mod | *Simple Sprint for OpenMW*, *Smart Ammo for OpenMW-Lua* (OpenMW 0.48 or newer, by its page), *FastEquip* |
| **4** | OpenMW b: settings window, activation, use, skills, blows, changing types | L | Change a mod's settings with the controller | *NCGDMW Lua Edition* (settings page, by its page; own window needs step 5), *(OpenMW) Disarm em All*, *Attend Me* (its HUD needs step 5) |
| **5** | Elements on the screen | L | Bars and lists of a mod over the game | *Better Bars* (OpenMW 0.49, by its name), *Floating Healthbars* |
| **6** | OpenMW c: orders, records in play, `LOAD`, camera, movements | L, in parts | People who do something new | *(OpenMW) Lua NPC Schedule*, *Skill Framework (OpenMW)* |
| **7** | The extender's functions for the old language ([audit-mod-scripts.md](audit-mod-scripts.md), B). Hangs on nothing above | M | An older mod with clever scripts | to be found |
| **8** | The extender's first tenth, settings in the same window | L | Two worlds in one game | *MWSE LUA Sample Mod* (Nexus 52786), *Barter Experience* (51955), *Skillful Sneaking* (52410), *MWSE Magicka Regen* (48129) |
| **9** | More of the extender, by name | XL, in parts | As wanted | *Security Enhanced* (47038), *Buying Game* (50574), *Stealth Improved* (49614), later *Ashfall* (49057) |

- **What their pages say:** the four of step 8 and *Buying Game* and *Stealth Improved* need MWSE, some MGE XE too. For those of steps 3 to 6 the list they stand in asks for OpenMW 0.48 or newer. **Which functions each of them uses is not confirmed for any:** that is known only once one is installed and its first missing name is in the log.
- *Stormrider Expanded*, named in the plan for OpenMW's layer, turned out to need no Lua ([plugins.md](plugins.md)).
- **Not in any step:** *UI Expansion* (46071) and *QuickLoot* (46283, MWSE and MGE XE) live in the original's windows. What they offer would be made as our own, if wanted.
- After each step: the readme's table, a round of all tests, and the cost of a frame measured with and without mods.

**First:** step 0, whatever becomes of Lua. **Then** step 1, which is cheap and answers the one question everything hangs on.

### Which mods lead the way (a survey, 1 January 2027)
The owner has no favourites and left the choice to us. Looked at: the Lua mods listed by modding-openmw.com and which of them its two curated lists take in (*Just Good Morrowind*, *Expanded Vanilla*), and two lists made for the extender. Nexus refuses automated reading, so neither downloads nor endorsements are known, and **what each mod asks of the language is not confirmed.**

| For | Mod | What it does | Why |
|---|---|---|---|
| Step 3, 4 | *Light Hotkey* | A key for the torch; the shield comes back after it | In both lists; small |
| Step 3, 4 | *Smart Ammo for OpenMW-Lua* | Arrows are put on when a bow is drawn | In both lists; says OpenMW 0.48 |
| Step 3, 4 | *Pharis' Magicka Regeneration* | Magicka comes back slowly, for everybody | Small, and one feels it at once |
| Step 4, 6 | *Go Home!* | People go home at night, doors are locked | In both lists |
| Step 5 | *Attend Me* | Companions on the screen, and they keep up | Windows of its own |
| Step 5, 6 | *Sun's Dusk* | Hunger, thirst, sleep, weather | The large test for OpenMW's layer |
| Step 8, 9 | *Ashfall* | Camping, cold, cooking | In both lists for the extender; the large test there |

**Left out,** as the game has them itself: autosaves, a compass, bars on the screen, blocking and dodging, placing things by hand. *Signpost Fast Travel*, as the owner wants none.
**Plugins without Lua to try now:** *Patch for Purists* (mends faults of the original), *AFFresh* (some thirty small quests), *Of Musk and Mer* (Sadrith Mora), *OAAB Grazelands* (needs *OAAB_Data*, by our recollection). None has been tried here.

## 10. Not known, and for the owner

### Not known
1. Whether LuaJIT builds and runs under Unreal 5.9 on the Mac with an ARM chip and on our Linux machine. Step 1 says.
2. Whether its count hook is reliable with the compiler off, and how much slower that is for real mods.
3. Which version of OpenMW's documentation mods are written for: "latest" is ahead of what is released. The layer must name one number as `API_REVISION`, and mods compare it. *Proposed:* the number of the page each package was made from, the lowest of them.
4. What returning `true` or `false` means in each of the extender's events (section 5).
5. The long pages (`core`, `types`, `tes3`, `mwse`) were read by their lists of names; fine print of single functions must be read when each is made.
6. How deep mods go into `mobilePlayer` and its like. Only the log will tell.
7. The mod pages on Nexus refuse automated reading; what is said of them comes from a search.
8. The cost of a frame with twenty mods.

### For the owner
1. **May LuaJIT be fetched** and its built libraries be kept in the repository (a few MB for three systems), or be built by each who builds the game? *Proposed:* built by a script, not kept.
2. **May a mod stop a blow or make it harmless** (a mod for dodging or parrying)? Our rule that every blow lands stays either way. *Proposed:* yes, for it is the mod's deed and not chance.
3. **More than 126 plugins:** wanted at all? It would change the numbers in every save. *Proposed:* no, but tell it, and free numbers by hand.
4. **Three to five mods** whose names lead the order from step 4 on. The table above is only what could be found by search.
