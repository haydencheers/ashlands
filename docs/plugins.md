# Plugins others have made

Ashlands loads plugins made for the original: new lands, people, quests, things and models. **This is new.** What was tried is in the table below; apart from one line of quests none of it has been played through.

**How to put one in, what works and what does not: [MODS.md](../MODS.md).** This page keeps what was tried.

## What was tried
All of these at once, on 31 December 2026: 197,000 records, 2 million placed things, read in 3 seconds.

| Mod | What was looked at | Not looked at |
|---|---|---|
| Tamriel_Data | every model it names can be read; every script | |
| Tamriel Rebuilt | Old Ebonheart by day and night, walking there, people, doors | all quests but one line (see [Quests](#quests)), most of its towns |
| Project Cyrodiil | Anvil by day and night | its quests |
| Stormrider Expanded | see [Ships](#ships) | trade, crews |

### Quests
**Every script and every result of an answer in these mods can be read** (6,630 and 50,005), and none asks for a command the game does not have. Twelve models are named that the mods do not hold; eleven are effects or leftovers, and where one is missing nothing is shown.

**Played from start to end, by script (2 January 2027):** the Fighters Guild of Firewatch in *Tamriel Rebuilt*, in one game: the eggs, the potion seller's past, Mashug gro-Dugal, the night's watch in Nivalis, the stalker, the bounty on Gamras Silni, the constructs of Manrizache, the contracts with the merchants. Nothing had to be mended for it. Opinions were set instead of won by talk, those to be killed died at once, and the player was carried from place to place.

**Worth knowing:** some people help only who they like well enough, and say so in other words. Galan Brandt has orders for Protectors and higher.

**Not played:** other ends of these errands (freeing Mashug by the stalker, killing instead of talking), every other line: there are some 1,450 journals in *Tamriel Rebuilt* and 250 in *Project Cyrodiil*. There are no quest targets for them, so the map points at whoever writes the next entry, which is not always where one has to go.

To play them again: `tools/regress.ps1 -Mods <folder of plugins>` (the cases are in `tests/plugin-quests`).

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
