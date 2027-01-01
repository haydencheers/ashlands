# Plugins others have made

Ashlands loads plugins made for the original: new lands, people, quests, things and models. **This is new.** What was tried is in the table below; none of it has been played through.

**How to put one in, what works and what does not: [MODS.md](../MODS.md).** This page keeps what was tried.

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
