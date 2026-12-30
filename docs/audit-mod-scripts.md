# What mods for Morrowind can do, and what we would need

31 December 2026. An audit for [plan-mods.md](plan-mods.md). **Sources: public documentation and what mod pages say of themselves,** read by a new agent and by search; no source code of the script extender, the graphics extender, OpenMW or a mod was opened.
Of the extender's 191 events, the names were read, and the page of three. Counts of functions are from its tables of contents. Whether a thing is easy is our judgement.

## In short
1. **There are two Lua worlds that do not understand each other:** the script extender's (MWSE), for the original's program, and OpenMW's own. A mod is made for one of them, seldom for both.
2. **Most of what they reach for we have already,** as rules and data of our own: fights, magic, prices, journal, weather, people's orders. What is missing is a way in, and a language.
3. **Menus are the hard part,** in both. After them, mods that change models while the game runs.
4. **Safety must be ours:** the language's own makers do not call it safe to run strangers' code in it, and the extender lets a mod start other programs.
5. **Tamriel Rebuilt needs none of it.** Plain plugins come first in any case.

## The four kinds of mod
| Kind | What it is made of | Needs |
|---|---|---|
| A. Plain | A plugin; pictures, models, sounds; perhaps scripts in the game's own language | Step 1. *Tamriel Rebuilt* (the extender only recommended, for its spells, weather, sounds) |
| B. Old extender | The same, with functions the extender adds to the game's language | Step 3 |
| C. MWSE Lua | Programs in Lua, in `Data Files/MWSE/mods/<name>/main.lua` | Step 4. *Ashfall* (camping and needs) |
| D. OpenMW Lua | Programs in Lua, listed in a `.omwscripts` file | Not in the plan so far. *Stormrider Expanded*, the boat the owner chose |

## B. The extender's additions to the old language
166 functions in twelve groups. **We already run that language,** compiled from its text, with about 200 functions of the original, so each of these is one more.

| Group | How many | For us |
|---|---|---|
| Things and people in the world (name, value, weight, lock, trap, owner, place) | 38 | Easy |
| People and the player (attributes, skills, gold, spells, equipment) | 31 + 10 | Easy |
| Sums and bits | 20 | Easy |
| Spells, potions, enchantments: read, make, change | 15 | Middling |
| Settings, keys, messages, text typed in, starting scripts | 14 | Easy, but for keys |
| Files (12), lists (5), words (6), logic (4) | 27 | Easy; files only in the mod's own folder |
| Going through what is in a bag or a place | 10 | Easy |
| Calling Lua | 1 | With step 4 |

The extender's own documentation calls this half outdated. So it opens the old mods, not the new. **Size: M.**

## C. MWSE Lua
**Something happens, and the mod is asked** (191 events). Many may be changed or stopped by the mod: a blow, a price, an activation.

| About | Events | What we have | Work |
|---|---|---|---|
| Magic | 37 | Our own rules, effect by effect | Middling: places to ask at each stage |
| Fights | 24 | The same. *"What is the chance to hit"* is asked in vain: here every blow lands | Middling |
| Things, bags, trade, locks | 23 | All of it | Easy |
| **Menus** | 23 | 30 windows of our own, built differently | **Hard** |
| Places, people coming and going | 13 | Yes | Easy |
| Talk and journal | 11 | Yes | Easy |
| Rest, saves, each moment | 11 | Yes | Easy |
| Walking, swimming, flying | 9 | Yes | Easy |
| Keys and mouse | 8 | Yes | Easy |
| Models, movements | 6 | Our own way of loading | **Hard** |
| Crime, choices of people in a fight | 5 | Yes | Middling |
| Sound 5, weather 4, skills 4 | 13 | Yes | Easy |
| Other | 8 | Partly | Mixed |

**The mod asks or orders:** 221 functions about the game, 57 about menus, 63 of the extender's own (26 of them to build a page of settings), 48 of the graphics extender's, timers, files.
- *Easy to middling:* some 170 of the 221.
- *Hard:* the 57 for menus, and pages of settings, which nearly every mod has. That page can be ours: one window that shows whatever settings a mod names. It would come first of all.
- *Hard to never:* some 140 kinds of thing that belong to the original's models and pictures. A few can be answered (hide this part, hang this on that hand); most not.

**Size: XL.** By mods wanted, never by the list.

## D. OpenMW Lua
Newer, smaller and tidier by its documentation: scripts belong to the world, to the player, to one person or thing, or to the main menu, and each may only do what fits its place. A script does not reach into the program, so **more of it can be done than of C.**
- **Why the boat is for OpenMW alone:** its page says so and does not say why. It has handling for sail and rudder, wind, ship's values, crew and merchants, and wants Tamriel Rebuilt and Project Cyrodiil beside it. Lua is likely, but **not confirmed**; I could not open the page itself.
  Other boats: *Stormrider* (6050), its forerunner, for the original's program, without crew or wind; it should be of kind A.
- The two languages are not to be had for the price of one, but **what lies beneath them is the same:** our events and our abilities, given two faces.

**Size: L to XL,** after the same beneath as C.

## The language itself
| | Lua (5.4) | LuaJIT |
|---|---|---|
| Licence | MIT | MIT |
| Which mods expect it | OpenMW's and the extender's are written for the older 5.1 way of speaking, which LuaJIT keeps | The extender uses this |
| Windows, Linux, Mac | All | Windows and Linux surely; Macs of today most likely (its table lists the chip and the system, not the pair) |

**LuaJIT** fits better. It would be fetched only with the owner's yes.

**Safety.** Its makers write that code from strangers is not safe in it unless very little is given to it. The extender gives a mod files, the clipboard, web pages and other programs. **Ours would give:** the mod's own folder to read and one folder to write, nothing else of the computer; no
other programs, no web; a limit of time for each call, so that a bad mod does not stop the game; a mod that fails is named and switched off. That breaks the few mods that need more, on purpose.

## The graphics extender
48 functions for mods. Zoom, view, the third-person camera, the scale of windows, weather, pictures: answered by ours. Its shaders, its distant land made ahead, its lighting: switched on in name only, for ours are always there.

## What to build, in which order
1. Plain plugins (plan, step 1), then *Tamriel Rebuilt*, then *Stormrider* (6050).
2. **The layer beneath:** a list of our own events and abilities, asked at the right places in our code, without any Lua. The dodge, the noise and the perks of [plan-new-play.md](plan-new-play.md) would use the same places, so it is not work for mods alone.
3. The old language's additions (B).
4. One Lua, on top of 2. **Which one first is for the owner:** the extender's opens many more mods, OpenMW's opens the boat and is less work.
   *Proposed (31 December): OpenMW's first,* for it is less work, keeps scripts to their place, and is what the boat is made for; the extender's second, for mods the owner names. Not decided.
5. The other.

## Not known
Which events a mod may stop, but for three; what the original's patch (Morrowind Code Patch) does that mods rely on, which the extender and Tamriel Rebuilt both want; the pages of the mods themselves.
