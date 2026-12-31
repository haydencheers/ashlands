# Plugins others have made

Ashlands loads plugins made for the original: new lands, people, quests, things and models. **This is new.** What was tried is in the table below; none of it has been played through.

## Putting one in
1. Make a folder for it in `Ashlands/Mods`, and put into it what the mod's download holds: the `.esm` or `.esp`, `Meshes`, `Textures`, `.bsa` and so on. Folders within it, as `00 Core`, are looked through.
   Plugins that lie beside the game's own files are found as well.
2. Start the game and choose **Plugins** in the main menu. What was found is listed, switched off.
3. Switch on what you want. *Load it earlier* and *later* move the one pressed last. What one needs is loaded before it in any case.
4. **Start the game again now.** The records are read once, at the start.

## Good to know
- A plugin whose master is missing says so on that page and is left out.
- A save remembers its plugins. Loaded without one, it says what is missing. A save made *in* a place of a missing plugin is not loaded.
- `Saved/Plugins.txt` keeps a number for each plugin; what it adds is known in saves by it. Do not change the numbers.
- **What does not work:** mods that need the script extender (MWSE) or OpenMW's Lua; and those that change rules which are ours (the chance to hit, the odds of a spell) change nothing.
- The main menu and the loading screens stay as they are, whatever a mod brings.

## What was tried
All of these at once, on 31 December 2026: 197,000 records, 2 million placed things, read in 3 seconds.

| Mod | What was looked at | Not looked at |
|---|---|---|
| Tamriel_Data | every model it names can be read; every script | |
| Tamriel Rebuilt | Old Ebonheart by day and night, walking there, people, doors | its quests, most of its towns |
| Project Cyrodiil | Anvil by day and night | its quests |
| Stormrider Expanded | see [Ships](#ships) | trade, crews |

### Ships
*Stormrider Expanded* works without the script extender: its scripts are in the game's own language. Tried: the rowboat over ten squares of land with the player in it, and the Stormrider itself, boarded and under way.
Not tried: buying one from the ship merchant (Ebonheart, the hall of the East Empire Company), the wind, crews, trade, sinking, and boarding again after loading a save.
It needs Tamriel Rebuilt and Project Cyrodiil switched on.

- Leave **TR_Firemoth_remover** off unless its own notes say you want it.
- Windows light up at night and plants look picked, where a mod's models have both looks.
- The first start with such large mods takes some seconds longer, and what stands far off comes while you play, the nearest first.

How it is laid over the game: [spec/plugins.md](../spec/plugins.md). Tests: `tests/cases/plugins.txt`.

## Where a plugin's land ends

Large land plugins are often cut off in the middle of dry country. There made-up hills go on for about three cells, mist closes in, and a few metres before the edge the player gets no further. This needs nothing from the plugin and does not happen where land ends in the sea. `plugincheck` lists such places.
