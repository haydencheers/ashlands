# Plugins others have made

Ashlands loads plugins made for the original: new lands, people, quests, things and models. **This is new.** What was tried is in the table below; apart from two lines of quests none of it has been played through.

**How to put one in, what works and what does not: [MODS.md](../MODS.md).** This page keeps what was tried.

## How plugins meet each other
- **Order of talk.** People say the first line that fits, so its place matters. A plugin's line goes where its author put it, past what that author knew: the game and the plugins it builds on. Lines of other plugins do not count, for it only repeats its neighbours as they were. Measured: the original's two expansions move nothing this way; in the mods below one line is moved.
- **Ground.** Whoever gives a ground of the game another picture gives it to all land that has it.
- **Letters.** Which table a file uses (Western, Polish and Czech, Russian) is told from its text; one with too little text has that of the game it is played with. Tried with small files of our own. Capital and small letters beyond English are not taken for the same in names.
- **Settings.** Of the original's settings about seventy are used here. A plugin that changes another changes nothing ([our rules](../spec/rules.md)).

## What was tried
All of these at once, on 31 December 2026: 197,000 records, 2 million placed things, read in 3 seconds.

| Mod | What was looked at | Not looked at |
|---|---|---|
| Tamriel_Data | every model it names can be read; every script | |
| Tamriel Rebuilt | Old Ebonheart by day and night, walking there, people, doors | all quests but one line (see [Quests](#quests)), most of its towns |
| Project Cyrodiil | Anvil by day and night | all quests but one line |
| Stormrider Expanded | see [Ships](#ships) | trade, crews |

### Quests
**Every script and every result of an answer in these mods can be read** (6,630 and 50,005), and none asks for a command the game does not have. Twelve models are named that the mods do not hold; eleven are effects or leftovers, and where one is missing nothing is shown.

**Played from start to end, by script (2 January 2027):** the Fighters Guild of Firewatch in *Tamriel Rebuilt*, in one game: the eggs, the potion seller's past, Mashug gro-Dugal, the night's watch in Nivalis, the stalker, the bounty on Gamras Silni, the constructs of Manrizache, the contracts with the merchants. Nothing had to be mended for it. Opinions were set instead of won by talk, those to be killed died at once, and the player was carried from place to place.

**And the Mages Guild of Anvil** in *Project Cyrodiil*, all eight errands of Tisia: the scrolls for Fort Heath, two books from a haunted house, Aeril, Anaryan brought from his ship, the undead of Strand, a staff, a soul for a crystal ball, Edroth. Nothing had to be mended for it either. The same was made easy as above; the soul was given, not caught, and Anaryan was carried along, not walked through the town.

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
