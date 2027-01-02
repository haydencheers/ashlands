# The console

Type a command and the game does it: change the hour, get an item, go to another town, mend a stuck quest. This page lists every command of the game (they all begin with `Ash.`),
the lines of the original's script language that work, and a few useful commands of Unreal's.

**Commands skip the rules of the game, and there is no undo.** Save under a name of its own first:

```
Ash.Save before
```

If something goes wrong, `Ash.Load before` takes you back. The game also saves by itself (every few minutes, and on going through doors), so what a command changed can be saved before you notice.

- **Saved** in the tables: what it changes goes into your saves and stays.
- **Can break quests**: a quest may get stuck, or finish without its parts.
- Neither: it changes nothing you keep.

## Opening and closing it
It is Unreal's own console, the same in the game started with `launch-test.ps1`, in a game built with `tools/package.sh`, and when playing inside the Unreal editor.

| Key | Does |
|---|---|
| `` ` `` (left of 1, with `~`) | Opens a line at the bottom. Again: the large console, with what was said before. Once more: closes it. |
| Enter | Runs the command. The small line then closes; the large console stays. |
| Up, Tab | The command before; finish the name you began. |
| Escape | Clears what you typed; with nothing typed, closes. Inside the Unreal editor Escape can end the game, so close it with `` ` `` there. |

- **Nothing opens?** Close the game's windows first (inventory, talk, map). On some keyboards the key is another one. To choose your own, add these lines to `Ashlands/Config/DefaultInput.ini`:
  `[/Script/Engine.InputSettings]` and below it `+ConsoleKeys=F2`.
- **A game built as `Shipping` has no console.** `tools/package.sh` makes a `Development` one unless told otherwise, and that has it.
- The game goes on while you type. To stand still, stop the clock with `Ash.Time pause`, though enemies do not wait for that.

**Where the answer is.** Most commands write their answer in the log and not on the screen. To see it in the large console, type `con.MinLogVerbosity 4` (`0` turns it off again).
The log is `Ashlands/Saved/Logs/Ashlands.log`; a packaged game has its own `Ashlands/Saved/Logs` folder.

**Help for one command:** its name with a question mark, `Ash.Give?`.

## How to write a command
- Large and small letters are the same in names and ids. Words are parted by spaces.
- `<this>` must be given, `[this]` may be left out, `a|b` means one or the other.
- Things, people, spells and quests go by their **id** in the game's data, not by the name you see: `gold_001`, `iron dagger`, `fargoth`. Ids can have spaces. Write them as they are, or in quotes
  where another word follows. A wrong id mostly does nothing and says nothing.
- "Here" means in the room you are in, or in the squares of land around you.
- Distances and places of the `Ash.` commands are in centimetres of Unreal. Script lines use the original's units; one is 1.32 cm.

## While playing

### Time and weather
| Command | Arguments | What it does | Example |
|---|---|---|---|
| `Ash.Time` | `<hour> [speed]`, `pause`, `resume` | Sets the hour (0 to 24), without a new day. Speed is how much faster than ours time goes: 30 is normal, 0 stops it. Alone: says the time and day. **Saved.** | `Ash.Time 8` |
| `Ash.Later` | `<hours>` | Lets so many hours pass at once: shops refill, the day goes on. **Saved.** | `Ash.Later 24` |
| `Ash.Weather` | `[name] [now]` | Changes the weather outdoors: clear, cloudy, foggy, overcast, rain, thunder, ash, blight, snow, blizzard (or 0 to 9). It comes slowly, or at once with `now`; later it changes again by itself. Alone: says what it is. **Saved.** | `Ash.Weather rain now` |
| `Ash.Puddles` | `number` | How far puddles spread in rain: 0 as made, 0.1 clearly more, -1 none. |
| `Ash.IdleView` | `seconds` | How long nothing is touched until the view goes slowly round the character: -1 as the data has it (30), 0 never. |
| `Ash.Film` | `[file]` | Shows a film from the Video folder (needs FFmpeg), or ends the one that is playing. |
| `Ash.Films` | `0, 1 or 2` | 0 passes films by, 1 shows them, 2 also in unattended runs. |
| `Ash.ShieldEdge` | `<right> <forwards> <up>` | Where the shield is carried in your own view while the weapon is out, in cm from where it is held up. | `Ash.ShieldEdge -30 12 -20` |
| `Ash.Splash` | `[power]` | Water thrown up two metres ahead of you, from 200 (a step) to 750 (a leap off a bridge). | `Ash.Splash 700` |
| `Ash.Strike` | `[seconds]` | A stroke of lightning now, in a thunderstorm; with a number it stands that long, for a picture. | `Ash.Strike 3` |
| `Ash.View` | `behind|own [cm]` | Seen from behind, so many centimetres away (110 to 480), or from one's own eyes. In play: V, the wheel, or the View button held. | `Ash.View behind 300` |
| `Ash.Mount` | `[guar\|kagouti\|alit]` | A mount of your own stands before you, outdoors. Look at it and press *use* to ride, *use* again to get off. **Saved with the game.** | `Ash.Mount guar` |
| `Ash.Mine` | `<beast>` | The nearest beast of this kind is yours to ride. **Saved** as well. | `Ash.Mine guar` |
| `Ash.Wild` | `[kagouti\|alit\|guar]` | A wild one ten metres before you, to catch. A kagouti and an alit attack. | `Ash.Wild kagouti` |
| `Ash.SaddleKit` | | A saddle, scrolls that hold a beast or make it obey, and the spells that calm and paralyze. **Saved.** How to go on: [mounts.md](mounts.md). | `Ash.SaddleKit` |
| `Ash.Enhance` | `on`, `off`, `make`, `stop`, `2`, `4` | Finer pictures of the originals: show them or not, make what is missing, twice or four times as large. [enhancements.md](enhancements.md) | `Ash.Enhance off` |

### Going somewhere
| Command | Arguments | What it does | Example |
|---|---|---|---|
| `Ash.Where` | | Says where you stand, and how you are. | `Ash.Where` |
| `Ash.Goto` | `<x> <y> <z>` | Puts you at a point of the place you are in (centimetres, as `Ash.Where` says them). Outdoors that is the whole island. You fall if it is in the air. **Saved.** | `Ash.Goto -29200 17500 1000` |
| `Ash.Fly` | | Fly through everything; again: walk. F10 does the same. Walk again only where there is ground below. | `Ash.Fly` |
| `Ash.Free` | | Gets you out of a wall or rock you are stuck in. | `Ash.Free` |
| `Ash.Face` | `<id> [cm]` | Puts you in front of a person or thing here, looking at it. **Saved.** | `Ash.Face fargoth 150` |
| `Ash.Sea` | `[depth in cm]` | Outdoors: puts you over the nearest deep water within 300 m. **Saved.** | `Ash.Sea 400` |
| `Ash.Activate` | `[any [cm]]` | Uses the door in front of you, or with `any` the nearest one within reach. | `Ash.Activate any 500` |
| `Ash.Unlock` | | Unlocks the door in front of you (doors only, not chests). **Saved.** | `Ash.Unlock` |
| `Ash.Lock` | `[level]` | Locks it, with 50 if you give no level. **Saved.** | `Ash.Lock 30` |

To another town or room, with a script line (more under [Script lines](#script-lines)). The numbers are x, y, z and the way you look, in degrees:

| To | Write |
|---|---|
| Seyda Neen | `Ash.Run Player->Position -8681 -70136 920 0` |
| Balmora | `Ash.Run Player->Position -21319 -18232 1178 0` |
| Vivec | `Ash.Run Player->Position 32207 -72224 1006 0` |
| Suran | `Ash.Run Player->Position 53159 -48229 984 0` |
| Ald-ruhn | `Ash.Run Player->Position -17643 54699 2866 0` |
| Gnisis | `Ash.Run Player->Position -86786 89452 1131 0` |
| Sadrith Mora | `Ash.Run Player->Position 141878 38637 338 0` |
| A room | `Ash.Run Player->PositionCell 520 335 489 90 "Caldera, Guild of Mages"` |

### Items
| Command | Arguments | What it does | Example |
|---|---|---|---|
| `Ash.Give` | `<item id> [count]` | Puts items in your bag. A wrong id is not noticed and puts a useless thing there. **Saved.** | `Ash.Give gold_001 500` |
| `Ash.Equip` | `<item id>` | Uses an item you carry, as a click in the inventory does: puts it on or off, drinks, eats, reads, lights. **Saved.** | `Ash.Equip iron dagger` |
| `Ash.UseItem` | `<item id>` | The same as `Ash.Equip`. **Saved.** | `Ash.UseItem torch` |
| `Ash.Consume` | `<item id>` | Drinks a potion or eats an ingredient you carry. **Saved.** | `Ash.Consume p_restore_health_s` |
| `Ash.DropItem` | `<item id>` | Drops one of them at your feet. **Saved.** | `Ash.DropItem iron dagger` |
| `Ash.Roll` | `<0-99 or -1>` | Every throw of the dice in repairing, recharging and broken nights comes up so: 0 is lucky and brings visitors, 99 is neither; -1: chance again. | `Ash.Roll 0` |
| `Ash.StayOutside` | `<id>` | A companion who is here waits at the door of every house from now on, or comes in again. **Saved.** | `Ash.StayOutside calvus horatius` |
| `Ash.Wear` | `<amount> <item id>` | Damages a weapon or piece of armour by so many points, and says what is left. **Saved.** | `Ash.Wear 100 iron dagger` |
| `Ash.Read` | `<book id>` | Opens a book you need not own. An id with spaces needs quotes. | `Ash.Read bk_guide_to_vivec` |
| `Ash.Handy` | `<weapon\|spell> [-1]`, `display`, `picture` | The next or the last weapon or spell; hides or shows the display; keeps a picture in Documents\Ashlands. | `Ash.Handy weapon` |
| `Ash.Quick` | `<1-9> [what]` | Uses a quick key, or puts something on it: an item id, `spell:` and a spell id, or `item:` and the id of an enchanted item. **Saved.** | `Ash.Quick 2 spell:fireball` |

To take something away: `Ash.Run Player->RemoveItem "iron dagger" 1`.

### Yourself, spells and fighting
| Command | Arguments | What it does | Example |
|---|---|---|---|
| `Ash.Pc` | | Lists your attributes, skills and so on. | `Ash.Pc` |
| `Ash.Effects` | | Says your health, magicka and fatigue, and the magic at work on you. | `Ash.Effects` |
| `Ash.Learn` | `<spell id>` | You know this spell. A wrong id is not noticed. **Saved.** | `Ash.Learn fireball` |
| `Ash.Cast` | `[spell id]` | Casts a spell you know, or the one you have in hand. It costs magicka as always. | `Ash.Cast fireball` |
| `Ash.Skill` | `<0-26> <times>` | Practises a skill hard: about a point or more each time. Numbers in the order of the data: 0 Block, 5 Long Blade, 10 Destruction, 18 Security, 26 Hand-to-hand. **Saved.** | `Ash.Skill 5 3` |
| `Ash.Name` | `<name>` | Gives you another name. **Saved.** | `Ash.Name Nerevar` |
| `Ash.Bounty` | `<gold>` | Sets the price on your head; 0 clears it. **Saved.** | `Ash.Bounty 0` |
| `Ash.Combat` | | Says how you are, who is near and how eager to fight, and who is fighting, hurt or dead. People go by a number of Unreal's there (`Actor_73`). | `Ash.Combat` |
| `Ash.Hurt` | `<id> <amount>` | Strikes someone here, as if you had: it can be a crime. With `player`, strikes you. **Saved.** | `Ash.Hurt player 5` |
| `Ash.Slay` | `<id>` | Kills everyone here with this id, whatever protects them. `rat*`: all whose id begins so. **Saved. Can break quests.** | `Ash.Slay mudcrab` |

For health, attributes and skills to be what you want, use [script lines](#script-lines): `Ash.Run Player->SetLongBlade 75`.

### People, talk and quests
| Command | Arguments | What it does | Example |
|---|---|---|---|
| `Ash.Who` | `<id>` or `*` | Says where someone here is, or everyone. | `Ash.Who fargoth` |
| `Ash.Talk` | `<id>` | Begins to talk to someone here, from any distance. | `Ash.Talk fargoth` |
| `Ash.Ask` | `<topic>` | Asks them about something, also what you have not heard of. **Can break quests.** | `Ash.Ask little secret` |
| `Ash.Choose` | `<number>` | Gives an answer, by the number the script has for it, which need not be its place in the list. **Can break quests.** | `Ash.Choose 1` |
| `Ash.Goodbye` | | Ends the talk, also when it is stuck. | `Ash.Goodbye` |
| `Ash.Follow` | `<id>` | Someone here follows you from now on. To stop them: `Ash.Run @fargoth AIWander 0 0 0`. **Saved. Can break quests.** | `Ash.Follow fargoth` |
| `Ash.Journal` | | Lists your journal with the quests' ids and the numbers they have reached. | `Ash.Journal` |
| `Ash.Track` | `<quest id>` | Marks this quest on compass and map, as Follow in the journal does. **Saved.** | `Ash.Track A1_1_FindSpymaster` |
| `Ash.Use` | `<id>` | Uses something or someone here, from any distance, as E does. If it is hidden, it is shown first. **Saved. Can break quests.** | `Ash.Use fargoth` |
| `Ash.Enable` | `<id>` | Shows everything here with this id that was hidden. **Saved. Can break quests.** | `Ash.Enable fargoth` |
| `Ash.Disable` | `<id>` | Hides everything here with this id. **Saved. Can break quests.** | `Ash.Disable fargoth` |

To move a quest on: `Ash.Run Journal A1_1_FindSpymaster 5`. It only writes the entry; what should have happened on the way (someone paid, an item given, a door opened) does not happen.

### Saving and loading
| Command | Arguments | What it does | Example |
|---|---|---|---|
| `Ash.Save` | `[name]` | Saves under this name, over a save that has it. Without a name it is the quick save (F5). A name with spaces needs quotes. If it cannot save now, the log says why. | `Ash.Save before` |
| `Ash.Load` | `[name]` | Loads that save, or the newest. What you did since your last save is lost. | `Ash.Load before` |
| `Ash.Autosave` | | An autosave, now. | `Ash.Autosave` |
| `Ash.AutosaveMinutes` | `<minutes>` | Minutes between autosaves until you leave the game; 0: none by the clock and none at doors; -1: as in the options. | `Ash.AutosaveMinutes 10` |

### Options and windows
| Command | Arguments | What it does | Example |
|---|---|---|---|
| `Ash.Option` | `<name> <value>` | Writes an option; it is kept for all games. The names are below. | `Ash.Option ShowFps 1` |
| `Ash.Options` | | Opens the options. | `Ash.Options` |
| `Ash.Controls` | | Shows or hides the list of controls. | `Ash.Controls` |
| `Ash.Menu` | | Opens the game menu (Escape). | `Ash.Menu` |
| `Ash.SaveMenu` | | Opens the list to save in. | `Ash.SaveMenu` |
| `Ash.LoadMenu` | | Opens the list of saves. | `Ash.LoadMenu` |
| `Ash.Title` | | Shows the title screen. | `Ash.Title` |
| `Ash.Inventory` | | Opens or closes the inventory. | `Ash.Inventory` |
| `Ash.Sheet` | | Opens or closes the character sheet. | `Ash.Sheet` |
| `Ash.JournalWindow` | `[quests]`, `[topics [topic]]` | Opens or closes the journal, at its quests or topics. | `Ash.JournalWindow quests` |
| `Ash.Service` | `<name>` | Opens a service. By yourself: `rest`, `magic`, `alchemy`, `enchant`, `mend`. While talking, if they offer it: `persuade`, `barter`, `training`, `travel`, `spells`, `repair`, `spellmaking`, `enchanting`; `share` opens the bag of the one you talk to. | `Ash.Service rest` |
| `Ash.MusicVolume` | `<0 to 1>` | How loud music is before the option for it counts (0.4) until you leave the game. | `Ash.MusicVolume 0.2` |

`Ash.Option` does not check names. These work at once: `LookSensitivity`, `InvertY` (0, 1), `FieldOfView` (90), `Subtitles` (0, 1), `Difficulty` (0.5 to 2), `WalkingPace` (0.8 to 1.4), `SlowHealing`, `SlowMagicka`,
`StarterSpells`, `CompassEnemies`, `MotionBlur`, `ShowFps` (0, 1), `AutosaveMinutes`, `MoreEnemies` (0 to 2), `GrassAndClutter` (0 to 3). These work from the next start, so the options window is
better for them: `Volume`, `MusicVolume`, `VoiceVolume`, `EffectsVolume`, `FootstepsVolume` (0 to 1), `Brightness` (2.2), `TextSize` (0.8 to 1.2), `UnrealLight`, `SmoothModels`, `RealFire` (0, 1).

## Script lines
The original's quests and people run on small scripts, and `Ash.Run` runs one line of that language. It is the strongest command here.

| Command | Arguments | What it does | Example |
|---|---|---|---|
| `COC` | `<place>` | To a room, or a place on the land, by its whole name, as in the original's console. | `COC "Old Ebonheart"` |
| `Ash.Run` | `[@id] <script line>` | Runs a line, for you, or for someone or something here with `@id` first. **Saved. Can break quests.** | `Ash.Run Player->AddItem "gold_001" 100` |
| `Ash.Global` | `<name> [value]` | Says or sets a number all scripts share. **Saved. Can break quests.** | `Ash.Global GameHour` |
| `Ash.Local` | `<id> <variable> [value]` | Says or sets a number in the script of one thing or person here. **Saved. Can break quests.** | `Ash.Local fargoth state` |
| `Ash.StartScript` | `<script id>` | Starts a script that runs by itself, and says if there is one of that name. **Saved. Can break quests.** | `Ash.StartScript RaceCheck` |
| `Ash.Lua` | `<text>` | Runs a line of Lua, within the bounds a mod has. Without a text: its version. It knows nothing of the game yet. Needs `tools/build-luajit.sh` once. | `Ash.Lua print(1 + 1)` |
| `Ash.LuaMods` | | Logs the scripts of mods in Lua, which are off and why, what they cost, and their settings. | `Ash.LuaMods` |
| `Ash.LuaTrace` | `[number]` | Logs the next questions those scripts ask the game (200). | `Ash.LuaTrace 500` |
| `Ash.LuaEvent` | `<name> [text]` | Sends an event to those scripts, the world's and the player's. | `Ash.LuaEvent AshCheck bag` |
| `Ash.Scripts` | `[on\|off\|time]` | Says how many scripts run, and what they asked for that we do not have. `off` stops them all until `on`: quests stand still. `time` twice, a little apart: what they cost. | `Ash.Scripts` |

How to write a line:
- `Player->Function` acts on you, `fargoth->Function` or `@fargoth Function` on someone. After `@`, write `_` for a space in the id; before `->`, put an id with spaces in single quotes.
- Put ids with spaces in quotes: `"iron dagger"` or `'iron dagger'`.
- One line only: no `if` with its `endif`. `set <global> to <number>` works.
- A function that answers something (`GetHealth`) is run, but the answer is not shown. Use `Ash.Pc`, `Ash.Combat`, `Ash.Effects`, `Ash.Journal`, `Ash.Global` and `Ash.Local` to look things up.
- The log repeats the line it ran, with `(failed)` if it could not be read. An unknown function or a wrong id does nothing and says nothing.

Some lines worth knowing:

| Line | Does |
|---|---|
| `Ash.Run Player->SetHealth 500` | Health 500, and the most you can have if it was less |
| `Ash.Run Player->SetStrength 100` | An attribute; `SetSpeed`, `SetLuck` and so on |
| `Ash.Run Player->SetLevel 10` | Your level |
| `Ash.Run Player->AddSpell "hearth heal"` | A spell |
| `Ash.Run @fargoth Resurrect` | Someone dead here lives again |
| `Ash.Run fargoth->SetFight 0` | They no longer attack by themselves (100: at once) |
| `Ash.Run Player->PlaceAtPC mudcrab 1 200 0` | One mudcrab, 200 units ahead of you |
| `Ash.Run PCJoinFaction "fighters guild"` | You are in the guild; `PCRaiseRank` for the next rank |
| `Ash.Run AddTopic "little secret"` | A topic you can ask about |

**Commands of the original's own console** (`tgm`, `tcl`, `coc` and their like) are not script functions and do nothing here. Instead: `Ash.Run Player->SetHealth 10000`, `Ash.Fly`, and the towns above.

### The functions it knows
Those the game's own scripts use, and those that add-ons may. "Asks" means it only answers, so by itself in the console it shows nothing.

**Items.** `AddItem`, `RemoveItem` (id, count); `Drop` (id, count: at the feet); `Equip` (you only); `AddSoulGem` (creature, gem), `RemoveSoulGem`, `DropSoulGem`; `AddToLevItem`, `RemoveFromLevItem`, `AddToLevCreature`,
`RemoveFromLevCreature` (list, id, level: what random lists can give). Asks: `GetItemCount`, `HasItemEquipped`, `HasSoulGem`, `GetWeaponType`, `GetArmorType`.

**Journal, topics and talk.** `Journal` (quest, number: writes the entry), `SetJournalIndex` (the number only, also back); `AddTopic`; `ForceGreeting` (they speak to you); `ModDisposition`, `SetDisposition` (how much they like you);
`Choice`, `Goodbye` (only mean something during a talk); `MessageBox` (text, buttons); `ClearInfoActor` (does nothing). Asks: `GetJournalIndex`, `GetDisposition`, `GetButtonPressed`.

**Factions and crime.** `PCJoinFaction`, `PCRaiseRank`, `PCLowerRank`, `PCExpell`, `PCClearExpelled` (faction; without one, that of the person); `ModPCFacRep`, `SetPCFacRep` (number, faction); `ModReputation`, `SetReputation`;
`ModFactionReaction`, `SetFactionReaction` (faction, faction, number); `RaiseRank`, `LowerRank` (a person's own); `SetPCCrimeLevel`, `ModPCCrimeLevel`, `PayFine`, `PayFineThief`, `GotoJail`.
Asks: `GetPCRank`, `GetPCFacRep`, `GetReputation`, `GetFactionReaction`, `PCExpelled`, `SameFaction`, `GetPCCrimeLevel`, `GetPCInJail` (always no).

**Stats.** `Get`, `Set` and `Mod` (add to it), each with one of these, written together (`SetLongBlade`, `ModLuck`):
- `Health`, `Magicka`, `Fatigue`. Also `ModCurrentHealth`, `ModCurrentFatigue`: only what is left, not the most there can be.
- Attributes: `Strength`, `Intelligence`, `Willpower`, `Agility`, `Speed`, `Endurance`, `Personality`, `Luck`.
- Skills: `Block`, `Armorer`, `MediumArmor`, `HeavyArmor`, `BluntWeapon`, `LongBlade`, `Axe`, `Spear`, `Athletics`, `Enchant`, `Destruction`, `Alteration`, `Illusion`, `Conjuration`, `Mysticism`, `Restoration`, `Alchemy`, `Unarmored`,
  `Security`, `Sneak`, `Acrobatics`, `LightArmor`, `ShortBlade`, `Marksman`, `Mercantile`, `Speechcraft`, `HandToHand`.
- How people behave, 0 to 100 (nothing for you): `Fight` (attack), `Flee`, `Alarm` (report crimes), `Hello` (greet).

And `SetLevel`. Asks: `GetLevel`, `GetStat` (name), `GetRace`.

**Magic and illness.** `AddSpell`, `RemoveSpell`; `Cast` (spell, target id), `ExplodeSpell`; `RemoveSpellEffects` (spell), `RemoveEffects` (effect's number); `ModResistFire`, `ModResistFrost`, `ModResistMagicka`, `ModResistPoison`,
`ModResistParalysis`; `SetPCVisionBonus`, `ModPCVisionBonus` (see in the dark, 0 to 1); `BecomeWerewolf`, `UndoWerewolf`, `SetWerewolfAcrobatics` (does nothing: it comes with the shape). Asks: `GetSpell`, `GetSpellEffects`, `GetEffect`,
`GetParalysis`, `GetChameleon`, `GetCommonDisease`, `GetBlightDisease`, `GetPCVisionBonus`, `GetSpellReadied` (always no), `IsWerewolf`, `GetWerewolfKills`.

**Fighting.** `StartCombat` (target id), `StopCombat`, `Resurrect`; `HurtStandingActor`, `HurtCollidingActor` (a moment of lava). Asks: `GetAttacked`, `GetTarget`, `GetDeadCount` (id: how many have died), `GetWeaponDrawn`, `HitOnMe`,
`HitAttemptOnMe`, `RepairedOnMe` (always no), `OnDeath`, `OnMurder`, `OnKnockout`.

**What people do (AI).** `AIWander` (range, hours, hour), `AITravel` (x, y, z), `AIFollow`, `AIEscort` (whom, hours, x, y, z), `AIFollowCell`, `AIEscortCell` (whom, place, hours, x, y, z), `AIActivate` (id); `Face` (x, y);
`ForceRun`, `ClearForceRun`, `ForceSneak`, `ClearForceSneak`; `ForceJump`, `ClearForceJump`, `ForceMoveJump`, `ClearForceMoveJump` (remembered, but nobody jumps); `ResetActors` (all go home); `PlayGroup`, `LoopGroup` (an animation);
`SkipAnim` (does nothing); `Fall`. Asks: `GetAIPackageDone`, `GetCurrentAIPackage`, `GetForceRun`, `GetForceSneak`, `GetForceJump`, `GetForceMoveJump`, `GetDetected`, `GetLOS`, `GetLineOfSight`.

**Places and things.** `Position` (x, y, z, angle: outdoors), `PositionCell` (x, y, z, angle, room); `PlaceAtPC`, `PlaceAtMe` (id, count, distance, side: 0 ahead, 1 behind, 2 left, 3 right), `PlaceItem` (id, x, y, z, angle),
`PlaceItemCell` (id, place, x, y, z, angle); `Enable`, `Disable`, `SetDelete` (1: gone for good); `Activate`, `Lock` (level), `Unlock`; `SetPos`, `SetAngle` (x, y or z, number), `SetScale`, `ModScale`, `SetAtStart` (back to where it was);
`Move`, `MoveWorld`, `Rotate`, `RotateWorld` (made for every frame: once is too little to see); `SetWaterLevel`, `ModWaterLevel`; `ShowMap` (name: marks it on the map); `DontSaveObject`. Asks: `GetDisabled`, `GetLocked`, `GetPos`,
`GetAngle`, `GetStartingPos`, `GetStartingAngle`, `GetScale`, `GetDistance`, `GetPCCell`, `GetInterior`, `CellChanged`, `GetWaterLevel`, `OnActivate`, `GetStandingPC`, `GetStandingActor`, `GetCollidingPC`, `GetCollidingActor`.

**Weather, sky and time.** `ChangeWeather` (region, 0 to 9), `ModRegion` (region, the chance of each weather); `TurnMoonRed`, `TurnMoonWhite`. The hour is a global: `Ash.Global GameHour 8`.
Asks: `GetCurrentWeather`, `GetWindSpeed`, `GetMasserPhase`, `GetSecundaPhase`, `GetCurrentTime`, `GetSecondsPassed`.

**Sound and picture.** `PlaySound`, `PlaySoundVP` (sound id; volume, pitch), `PlaySound3D`, `PlaySound3DVP` (from the thing), `PlayLoopSound3D`, `PlayLoopSound3DVP` (without end), `StopSound`; `Say` (file, subtitle); `StreamMusic` (file); `FadeOut`,
`FadeIn` (seconds: the screen goes black, and back). Asks: `GetSoundPlaying`, `SayDone`. `PlayBink` shows a film from the Video folder; it needs FFmpeg, and any key ends it (`Ash.Film <file>` does the same, `Ash.Films 0` passes them all by).

**What you may do.** `EnablePlayerControls`, `DisablePlayerControls`, and the same with `PlayerJumping`, `PlayerFighting`, `PlayerMagic`, `PlayerLooking`, `PlayerViewSwitch`, `Teleporting`, `Levitation`, `VanityMode`; `EnableInventoryMenu`,
`EnableMagicMenu`, `EnableMapMenu`, `EnableStatsMenu`, `EnableRest` (after a stuck opening); `EnableNameMenu`, `EnableRaceMenu`, `EnableClassMenu`, `EnableBirthMenu`, `EnableStatReviewMenu` (make your character anew); `ShowRestMenu`, `WakeUpPC`.
Do nothing: `EnableLevelUpMenu`, `PCForce1stPerson`, `PCForce3rdPerson`. Asks: `GetPlayerControlsDisabled`, `GetPlayerJumpingDisabled`, `GetPlayerFightingDisabled`, `GetPlayerMagicDisabled`, `GetPlayerLookingDisabled`,
`GetPlayerViewSwitchDisabled`, `GetVanityModeDisabled`, `PCGet3rdPerson` (always no), `GetPCSleep`, `GetPCSneaking`, `GetPCRunning`, `GetPCJumping`, `GetPCTraveling` (always no), `MenuMode`.

**Scripts and sums.** `StartScript`, `StopScript` (script id). Asks: `ScriptRunning`, `Random`, `GetSquareRoot`.

## For looking
None of these are saved, but for the options that some of them stand in for. They last until you leave the game.

### Light, models and pictures
| Command | Arguments | What it does | Example |
|---|---|---|---|
| `Ash.Rider` | `<person>, <beast>` | Puts the nearest of one on the nearest of the other, to look at; neither has a will of its own from then on. | `Ash.Rider fargoth, guar` |
| `Ash.RiderGait` | `idle\|walk\|run\|left\|right [speed]` | What the beast under that rider does, on the spot. | `Ash.RiderGait run` |
| `Ash.RiderSeat` | `<measure> <number> ...` | How that rider sits: fore, up, footout, footfore, footdown, kneeout, kneefore, kneeclear, handout, handfore, handup, lean, tilt. | `Ash.RiderSeat up 60` |
| `Ash.Light` | `[classic\|unreal\|option]` | The full light, the simple one, or as set in the options. The full one needs a card that traces rays. | `Ash.Light classic` |
| `Ash.Packs` | `[on\|off]`, `add <folder>` | Art packs on or off, to compare with the original; alone: the other way. `add` takes in one more. The game stands still for a moment. | `Ash.Packs off` |
| `Ash.Smooth` | `[on\|off]` | Rounds the original's models; alone: the other way. | `Ash.Smooth on` |
| `Ash.Fire` | `[on\|off]` | Fire with depth (also when alone), or the original's flat pictures of it. | `Ash.Fire off` |
| `Ash.ShowLook` | `<VFX id> [picture] [loop]` | Plays one of the looks of spells two metres ahead; `loop`: until you leave. | `Ash.ShowLook VFX_FrostHit` |
| `Ash.MagicBright` | `<number>` | How bright the looks of spells are (1), for those not yet seen since the start. Set it first. | `Ash.MagicBright 1.5` |
| `Ash.SunShadow` | `<0\|1> [cascades] [map size]` | The sun's shadows: 0 drawn from maps, 1 traced. | `Ash.SunShadow 1` |
| `Ash.Shot` | `<seconds> <file.png> [quit\|ui]` | A picture after so many seconds; `ui`: with windows and compass; `quit`: ends the game after it. | `Ash.Shot 2 C:/temp/shot.png ui` |
| `Ash.BloodTime` | `<seconds>` | How long a splash of blood stays (0.45). | `Ash.BloodTime 1` |
| `ash.Portrait.Light` | `<number>` | How bright your figure in the inventory is (1). | `ash.Portrait.Light 1.5` |

### The camera and the map
| Command | Arguments | What it does | Example |
|---|---|---|---|
| `Ash.Look` | `<up or down> [round]` | Turns your view, in degrees; up is above 0. | `Ash.Look 10 90` |
| `Ash.Aim` | `<x> <y> <z>` | Turns your view to a point (centimetres). | `Ash.Aim -12500 93600 500` |
| `Ash.Map` | `[distance turn tilt]` | Opens or closes the map (N); with three numbers, sets how the open one is seen. | `Ash.Map` |
| `Ash.MapLocal` | | The open map: from the world to what is around you, and back. | `Ash.MapLocal` |
| `Ash.Sit` | `[id] [cm]` | Puts you before someone's face, in good light, and holds you there. Alone: ends it. | `Ash.Sit fargoth 60` |
| `Ash.HoldFace` | `[mouth eyes]` | Holds every face so, 0 closed to 1 open; alone: lets them go. | `Ash.HoldFace 1 0` |

### Settings of the light
A number each; what each starts with stands in brackets. They count only with the full light. "Times" means so many times the simple light's.

| Setting | Arguments | What it does | Example |
|---|---|---|---|
| `ash.Look.SunElevation` | `<degrees>` | How high the sun stands at noon (40) | `ash.Look.SunElevation 60` |
| `ash.Look.Sun` | `<times>` | Sunlight (1.25) | `ash.Look.Sun 1` |
| `ash.Look.SunWarmth` | `<0 to 1>` | White to very warm (0.45) | `ash.Look.SunWarmth 0.2` |
| `ash.Look.Sky` | `<times>` | Light from the sky (1) | `ash.Look.Sky 1.2` |
| `ash.Look.Fog` | `<times>` | Fog (1) | `ash.Look.Fog 0.5` |
| `ash.Look.Haze` | `<times>` | Haze far away, on Unreal's own (2.5) | `ash.Look.Haze 1` |
| `ash.Look.Mist` | `<number>` | How thick the low mist is (0.07) | `ash.Look.Mist 0` |
| `ash.Look.Exposure` | `<steps>` | Brighter or darker outdoors (0) | `ash.Look.Exposure 0.5` |
| `ash.Look.Contrast` | `<number>` | Contrast (1.06) | `ash.Look.Contrast 1` |
| `ash.Look.Saturation` | `<number>` | Strength of colours (1) | `ash.Look.Saturation 0.9` |
| `ash.Look.Lamp` | `<times>` | Lamps in rooms (1.9) | `ash.Look.Lamp 1.5` |
| `ash.Look.LampOutside` | `<times>` | Lamps outdoors (1.3) | `ash.Look.LampOutside 2` |
| `ash.Look.LampReach` | `<times>` | How far lamps outdoors shine, on the original's (1.3) | `ash.Look.LampReach 1` |
| `ash.Look.NightMoon` | `<times>` | Moonlight (2.2) | `ash.Look.NightMoon 3` |
| `ash.Look.NightSky` | `<times>` | Light of the night sky (1.8) | `ash.Look.NightSky 2.5` |
| `ash.Look.NightCloud` | `<0 to 1>` | How much of the night's light bad weather leaves (0.6) | `ash.Look.NightCloud 1` |
| `ash.Look.RoomEven` | `<times>` | Even light in rooms (0.55) | `ash.Look.RoomEven 0.8` |
| `ash.Look.RoomSun` | `<times>` | Light in rooms that comes from one side, without shadows (0.35) | `ash.Look.RoomSun 0.5` |
| `ash.Look.RoomLeak` | `<0 to 1>` | How much of the even light gets into closed rooms (0.8) | `ash.Look.RoomLeak 0.5` |
| `ash.Look.RoomExposure` | `<steps>` | Brighter or darker in rooms (0.5) | `ash.Look.RoomExposure 1` |
| `ash.Sky.Stars` | `<number>` | How bright the stars are (0.3), in any light | `ash.Sky.Stars 0.6` |
| `ash.Sky.Moon` | `<number>` | The moons at night (0.7), in any light | `ash.Sky.Moon 1` |
| `ash.Sky.MoonByDay` | `<number>` | The moons by day (3), in any light | `ash.Sky.MoonByDay 1` |
| `ash.Sky.MoonSize` | `<number>` | Size of the moons (0.114) | `ash.Sky.MoonSize 0.2` |
| `ash.Sky.Dome` | `<0\|1>` | 0: no stars and moons (1) | `ash.Sky.Dome 0` |
| `ash.Sky.Drift` | `<metres>` | How fast clouds go (32) | `ash.Sky.Drift 60` |

## For measuring
The answers are in the log. Nothing here is saved.

| Command | Arguments | What it does | Example |
|---|---|---|---|
| `Ash.Speed` | `<seconds> [name]` | Frames a second over that time, the longest frame, and what took the time. | `Ash.Speed 10 balmora` |
| `Ash.Slow` | `<frames>` | Below so many frames a second (45) for three seconds, the log says what the game was doing. | `Ash.Slow 60` |
| `Ash.Tally` | `[name]` | Counts what is in the world, and the memory in use. | `Ash.Tally` |
| `Ash.Kept` | `[name]` | Counts the models, pictures, sounds, people and movements in memory, and how large they are. | `Ash.Kept` |
| `Ash.LetGoNow` | | Lets go of what has not been shown for `ash.LetGo` minutes at once, instead of within the next one. | `Ash.LetGoNow` |
| `Ash.LimpCheck` | `[creature]` | Drops the bodies about limp on a floor below and logs how well their bones follow. More on falling bodies: [bodies.md](bodies.md). | `Ash.LimpCheck rat` |
| `Ash.Ragdoll`, `Ash.Stiff`, `Ash.BeastStiff`, `Ash.Felled` | `<number>` | How the dead fall: 1 by the engine's physics or 0 by our own net; how stiff their joints are; beasts' legs; how hard the last blow throws them. | `Ash.Felled 3` |
| `ash.LetGo` | `<minutes>` | How long what nothing shows stays in memory (10); 0: for ever. | `ash.LetGo 5` |
| `Ash.Cells` | | Lists the squares of land that are loaded. | `Ash.Cells` |
| `Ash.CellStats` | | What has been built since the start, and how long it took. | `Ash.CellStats` |
| `Ash.Moving` | | How many things move by themselves here, and what that costs. | `Ash.Moving` |
| `Ash.MagicLook` | | How many looks of spells play here, and what they cost. | `Ash.MagicLook` |
| `Ash.Scatter` | | How much grass and clutter there is. | `Ash.Scatter` |
| `Ash.Sounds` | `[cm]` | The sounds playing near you (within 2000 cm). | `Ash.Sounds 1000` |
| `Ash.SoundTrace` | `<0\|1>` | Writes down each sound as it starts (1). | `Ash.SoundTrace 0` |
| `ash.BuildTime` | `<ms>` | Time a frame may spend on building the land ahead (2.5); 0: a whole square at once. | `ash.BuildTime 5` |
| `ash.LivelyMost` | `<number>` | The most added enemies awake at once (24). | `ash.LivelyMost 10` |
| `ash.PackTextureMB` | `<MB>` | Graphics memory art packs may fill (4096); beyond it, their pictures load smaller. | `ash.PackTextureMB 2048` |
| `ash.PackGroundSize` | `<pixels>` | Largest ground pictures of an art pack (4096), from the next place loaded. | `ash.PackGroundSize 2048` |

## For tests only
Made for [the tests](testing.md), which press buttons and fill windows this way. A player has no use for them, and **some spoil a game**. Rows and buttons count from 0. "Open" means that window must be open, or nothing happens.

### Looking things up
| Command | Arguments | What it does | Example |
|---|---|---|---|
| `Ash.Refs` | `<id>` | Everything here with this id: its script, place, and whether it is hidden. | `Ash.Refs fargoth` |
| `Ash.Focus` | | The text under the middle of the screen. | `Ash.Focus` |
| `Ash.Probe` | | The object and model there. | `Ash.Probe` |
| `Ash.Near` | `<name>` | Stands you 3 m from someone here, holds them still, and lists what of them can be touched. The name is not the id but Unreal's, as `Ash.Combat` says it; by id, use `Ash.Face`. | `Ash.Near Actor_73` |
| `Ash.MatParams` | `<material>` | The settings of one of Unreal's materials. | `Ash.MatParams /Game/Ashlands/Materials/M_AshWater` |
| `Ash.Delay` | `<seconds> <command>` | Runs a command later. | `Ash.Delay 5 Ash.Where` |
| `Ash.Lively` | `[kill\|near\|from <folder>]` | Lists the enemies plugins have added here; kills the nearest; goes to it; or takes plugins only from this folder. | `Ash.Lively` |

### Moving and fighting as a player does
| Command | Arguments | What it does | Example |
|---|---|---|---|
| `Ash.Move` | `<ahead> <right> <seconds>` | Walks: 1 ahead, -1 back. | `Ash.Move 1 0 2` |
| `Ash.Sneak` | `[0\|1]` | Stops or starts sneaking. | `Ash.Sneak 1` |
| `Ash.Ready` | | Draws the weapon or puts it away (F). | `Ash.Ready` |
| `Ash.Attack` | `[seconds]` | Draws, winds up for so long (0.6) and swings. Which blow it is depends on how you move. | `Ash.Attack 0.3` |
| `Ash.Block` | `[0\|1]` | Lowers or raises the guard. | `Ash.Block 1` |
| `Ash.Tire` | `<fatigue>` | Your fatigue is this now. | `Ash.Tire 50` |
| `Ash.Arm` | `<id> <item id> <count>` | Gives someone a thing and has them attack you. `_` for spaces in the first id, `+` in the second. **Saved. Can break quests.** | `Ash.Arm fargoth iron+dagger 1` |
| `Ash.PutInto` | `<id>` | Puts you inside a thing, to try `Ash.Free`. | `Ash.PutInto fargoth` |
| `Ash.Pad` | `<key>` | Presses a key, by Unreal's name for it. | `Ash.Pad Gamepad_DPad_Down` |
| `Ash.PadAxis` | `<axis> <value>` | Holds a stick or trigger. | `Ash.PadAxis Gamepad_LeftY 0` |
| `Ash.PadHold` | `<key> [0\|again]` | Presses a key or button and keeps it down; with `0` lets it go, with `again` repeats as a held one does (tests). |
| `Ash.Lift` | `<cm>` | You, and what you ride, that much higher at once (tests). | `Ash.Lift 500` |
| `Ash.ToSlope` | `<degrees>` | To the nearest open ground about so steep (tests). | `Ash.ToSlope 18` |

### In windows
| Command | Arguments | What it does | Example |
|---|---|---|---|
| `Ash.Pick` | `<row or its first words>` | Chooses in the open list of a service. | `Ash.Pick 0` |
| `Ash.Done` | | Closes that list. | `Ash.Done` |
| `Ash.Count` | `<n\|all\|third\|none>` | Answers the open question "how many?"; `third` is its third button. | `Ash.Count 3` |
| `Ash.Open` | `<id>` | Opens a chest or body here, locked or not. | `Ash.Open fargoth` |
| `Ash.Take` | `<item id>` | Takes that kind of thing from the open chest. **Saved.** | `Ash.Take gold_001` |
| `Ash.TakeAll` | | Takes everything from it. **Saved.** | `Ash.TakeAll` |
| `Ash.Stow` | `<item id>` | Puts one thing into it. **Saved.** | `Ash.Stow iron dagger` |
| `Ash.TakeBook` | | Takes the book you are reading. **Saved.** | `Ash.TakeBook` |
| `Ash.Message` | `<text> [buttons]` | Shows a message, or a box with buttons; `_` for spaces in the text. | `Ash.Message Good_morning Yes No` |
| `Ash.Button` | `<number>` | Presses a button of the open box. | `Ash.Button 0` |
| `Ash.Write` | `<words>`, `third` | Types into the open box for writing, or presses its third button. | `Ash.Write my note` |
| `Ash.MapNote` | `<x> <y>` | As a double click on the open map of your surroundings, in the original's units. | `Ash.MapNote 0 0` |
| `Ash.Days` | `<n>` | That many days go by where you stand, one after another. Nobody rests or heals. **Saved.** | `Ash.Days 10` |
| `Ash.CheckShapes` | | Looks for shapes and places a card tracing rays could choke on; the log says what. | `Ash.CheckShapes` |
| `Ash.PoseAll` | `<0\|1>` | 1: everybody takes a new pose in every frame, however far away. To measure what it costs. | `Ash.PoseAll 1` |
| `Ash.MapSeen` | `<cells>\|all` | The land that many cells around you, or all there is, counts as explored on the map. **Saved.** | `Ash.MapSeen 10` |
| `Ash.MapZoom` | `<x> <y> <notches>` | Turns the wheel over that part (0 to 1) of the open map. | `Ash.MapZoom 0.5 0.5 2` |
| `Ash.OptionPick` | `<start of a row>` | Chooses in the open options. | `Ash.OptionPick Frames` |
| `Ash.TitlePick` | `<row or "new">` | Chooses on the title screen. **The lowest row ends the game.** | `Ash.TitlePick 0` |
| `Ash.DialogueWindowTest` | | Opens a talk window with made-up lines. | `Ash.DialogueWindowTest` |

### Starting over, and what spoils a game
| Command | Arguments | What it does | Example |
|---|---|---|---|
| `Ash.NewGame` | | Not a new game: locks menus, fighting and magic and starts the opening's scripts where you stand. For a new game use the title screen. **Saved. Spoils your game.** | `Ash.NewGame` |
| `Ash.Anew` | `[room]` | Leaves your game and starts a new one in this room, with the opening behind you. Without a room, on the ship. What you did not save is lost. | `Ash.Anew Seyda Neen, Arrille's Tradehouse` |
| `Ash.Chargen` | `<name\|race\|class\|birthsign\|review>` | Opens that window of making a character. A choice there changes your character. **Saved.** | `Ash.Chargen race` |
| `Ash.ChargenPick` | `<row>` | Chooses in it. | `Ash.ChargenPick 0` |
| `Ash.ChargenOk` | `[name]` | Presses its button, in the name window with this name. **Saved.** | `Ash.ChargenOk Nerevar` |
| `Ash.BuildPick` | `<number>` | One of the 13 choices of making a class of your own. **Saved.** | `Ash.BuildPick 0` |
| `Ash.Noted` | `<key>` | Puts a switch into the save, as old versions did. **Saved.** | `Ash.Noted test` |
| `Ash.SpoilSave` | `<name>` | Breaks a save on purpose. Only in a test run with saves of its own; yours are safe. | `Ash.SpoilSave zz_test` |
| `Ash.SweepCells` | | Builds every room of the game, one after another, and lists faults. Minutes; do not play on after it. | `Ash.SweepCells` |
| `Ash.ConvertAll` | | Builds every model and square of land, and says how long it took. Minutes, and much memory. | `Ash.ConvertAll` |

## Unreal's own
These come with Unreal and have nothing to do with Morrowind. There are thousands more; these are of use.

| Command | What it does |
|---|---|
| `stat fps` | Shows frames a second; again: hides them. `Ash.Option ShowFps 1` stays on. |
| `stat unit` | Shows what a frame spends on the game, on drawing and on the graphics card. |
| `r.ScreenPercentage 75` | Draws at three quarters of the size and enlarges it: faster, less sharp. 100 is whole. |
| `HighResShot 2` | A picture at twice the size of the screen, under `Ashlands/Saved/Screenshots`. |
| `con.MinLogVerbosity 4` | Shows the log in the console (0: no longer). |
| `quit` | Ends the game at once, without saving. |

## Commands from outside
- **At the start:** `.\launch-test.ps1 -ExecCmds "Ash.Time 21, Ash.Weather rain"`. Commands are parted by commas, so ids with a comma do not work there. For a later moment use `Ash.Delay`.
- **While it runs:** `tools/link.ps1 do "do Ash.Time 21"`; see "The live link" in [testing.md](testing.md).
- **In a test:** `do Ash.Time 21`, or `run Player->AddItem "gold_001" 100` for a script line.

## Keeping this page right
`tools/console-check.ps1` compares this page with the code and lists what is missing on either side. Run it after adding or renaming a command, and give the command a row here.
