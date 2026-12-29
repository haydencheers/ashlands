# The world left to itself: the dead, sounds, lamps, the night sky

How sure each point is, as in the other specs: **V** verified in the data, **O** observed in the data, **I** inferred, or a choice of ours.
Sources: the three masters, `Morrowind.ini`, public guides (UESP, "Morrowind Scripting for Dummies"), and general knowledge of the game.

## 1. Who comes back, and whose body goes
The code is `ash/world/Bodies.h` (the rules) and `AshRefill` (in the world).

**What the data says**
- `fCorpseRespawnDelay` and `fCorpseClearDelay` are both 72: hours of the game (V, that they are there; I, what they count).
- A person's record has the mark 0x4 for "respawns", a creature's 0x2 (I).
- A record's header has the mark 0x400 for "the body stays". It is on what the data lays out dead ("dead rat", "dead_skeleton") and on
  creatures made for one quest (O).
- 7,478 places hold a list of creatures, 5,946 of them outdoors (O).

**The rules.** Hours count from the death. Nothing happens while the player could see it: it is looked at when a place is built, and by the
dead themselves while the player stays near, out of sight.

| Who | What | After |
|---|---|---|
| Came from a placed list | body, belongings and all that was remembered go; the list is rolled anew for the player's level now | `fCorpseRespawnDelay` |
| A placed list that came up empty | rolled anew | the same, from when it was read |
| Has the respawn mark | the same one is back where it was placed, with what its record says | `fCorpseRespawnDelay` |
| Summoned, by anybody | the body goes at once; no other comes while the spell lasts | about two seconds |
| The visitor of the night, and what a script made (also from a list) | the body goes; nobody comes, unless its own record has the respawn mark | `fCorpseClearDelay` |
| Everybody else, if **all** of the below holds | the body goes; still dead to whoever asks | `fCorpseClearDelay` |

A body of "everybody else" goes only if (I, on the safe side):
- its record has neither the mark 0x400 nor a script;
- no script and no result of a line names it, for whatever reason (625 people and creatures are named, O);
- it holds nothing a quest may want (`ash/quest/QuestItems.h`), nothing with a script, and no key.

**What holds for everybody, those who return too:**
- **What the player put in a body is never lost.** As long as it holds more of anything than its record could have given it, whatever the
  roll, it stays, and nobody takes its place. Take the thing out and the hours that have passed count.
- A body whose script waits to hear of the death (`OnDeath`, `OnMurder`) stays until it has.
- The dead whom a script killed from afar, or the data laid out, have no hour of death: they stay.
- How many have died (`GetDeadCount`) is counted by itself and does not go down.

**What does not count twice.** Those a plugin added (`AshLively`) have keys of their own (`lively:`) and return by their plugin's own rule
(`returnsAfterDays`); nothing here touches them. A returner is never cleared as well.

**In a save** nothing is new: the hour of death, what a list came up with, and "removed for good" were already there. Creatures from lists
that died in an older save are back when their place is next entered.

**Not done:** the living do not change. A list whose creature still lives keeps it, however strong the player has grown since; wounds stay.
Containers have their own rule (`AshInventory`).

## 2. What is heard, and from how far
- A sound's record has two bytes, `min` and `max`. It is at full strength up to `min` x `fAudioMinDistanceMult` (20) units and silent from
  `max` x `fAudioMaxDistanceMult` (50) (I; the names of the settings say as much). Both 0, as in most records: `fAudioDefaultMinDistance`
  5 and `fAudioDefaultMaxDistance` 40, so 1.3 m and 26 m. Voices: 10 and 60, so 2.6 m and 40 m.
- In between it falls by 36 dB evenly, as sound does (I). A file named by two records takes the wider, unless a script plays it by its record.
- **Water near by** (`Morrowind.ini`, `[Water]`): the loop `Water Layer`, as loud as the share of 8 points at 1000 units round the ear that
  are water, less the higher the ear is: nothing from 512 units above it in a room, 1024 outdoors (I, from the settings' names).
- **Under it** the same loop low and slow (volume 0.9; the file asks for a frequency of 0.3, the engine's least is 0.4), and the loop
  `Underwater`. Weather is heard muffled; the sounds of the region are not heard.
- **Wind.** Most of a region's sounds are wind. One is tried every 1 to 5 seconds (`Environmental Sounds`); it was 15 to 45. The storms have
  the loops the file names: `ashstorm`, `Blight`, `BM Blizzard`; snow has none.
- **Music.** `Music/Special` holds the pieces for the title, a new level and death. The title's goes on for as long as the title is shown,
  the others are played once. Files may be mp3, ogg or wav. One piece fades into the next in two seconds (I).

## 3. Where a lamp's light comes from
The node `AttachLight` of its model (96 of the 138 models of lamps have it, O); else the middle of its flames; else its own point.

## 4. The night sky
From `[Moons]` and `[Weather]` of `Morrowind.ini`. The names are the file's; how they are read is ours (I), and it fits: both moons are then
to be seen for 13 1/3 hours of each round.

| | Masser | Secunda |
|---|---|---|
| Size (Masser is drawn 13 degrees wide, I) | 94 | 40 |
| Speed, of 15 degrees an hour | 0.5 | 0.6 |
| Rises later each day by (hours) | 1 | 1.2 |
| Its path leans from overhead by (degrees, southwards) | 35 | 50 |
| Whole from, gone below (degrees along its path) | 50, 40 | 50, 30 |
| First rises at (I) | 14:00 | 12:00 |

- Seen from 15:00 (from 14:00 on, growing) to 7:00 (gone by 10:00).
- **Phases:** what rises at 6:00 is new, at 12:00 waxing half, at 18:00 full, at 0:00 waning half (I). That gives eight phases of a little
  over three days for Masser. The pictures are the data's (`tx_masser_full` and so on); the lit side of a waxing moon leads.
- **Stars:** come out from 19:00 to 21:00, go from 4:00 to 6:00. They are drawn by us, not the original's pictures, and go round a pole in
  the north once a day (I).
- Clear weather shows all of it, clouds hide it, and rain, fog and storms let nothing through.
- **The night's light** comes from the brighter moon that can be seen, up to a third stronger than without. When none is up it is as it was
  (D118): no night is darker than before.
- **Clouds** drift by the weather's `Cloud Speed` (1.25 clear to 9 blight) in true time (`Timescale Clouds` is 0): 40 m a second when clear (I).
- **The red moon** (`TurnMoonRed`, `TurnMoonWhite`): Secunda in the file's `Script Color`, 255, 20, 20. While she is red she is full and up
  from dusk to dawn (I). Kept in the save with what scripts have switched on.

## 5. Mournhold
Five cells of Tribunal.esm are rooms with the mark 0x80, "behaves like the outdoors": Godsreach, Great Bazaar, Plaza Brindisi Dorom, Royal Palace: Courtyard, Temple Courtyard (V). No other room of the three masters has it (V).
All are of `Mournhold Region`, have the marks for water (without a height, so there is none) and for no sleeping.
- They have the sky, daylight, moons, clouds, fog, weather and sounds of their region. Their ambient light is not used.
- To scripts they stay rooms: `GetInterior` is 1. The script `TribunalMain` relies on it: it asks that first, and then for the cell's name, to forbid levitation there (V).
- Weather set from afar (`ChangeWeather`, `ModRegion`: the machine in Bamz-Amschend) is there on arrival, and goes on while one is in a house.
- Ash blows from the north-west (I: Red Mountain lies there). The sun burns vampires there as outdoors (I). Lamps reach as far as outdoors, and guards carry torches at night.
- The arrow at the way in on the world map, the plan with the rooms seen, doors, saves, Mark and Recall and "one may not sleep here" go on treating them as rooms.

## 6. Weather one can feel (ours)

- **A map of heights** (96 m about the eye, 75 cm to a place) knows the highest thing at each place, looked at by rays from above, a few each frame. Nothing falls under a roof, and nothing is wet there.
- **Rain, ash and snow** are moved by the graphics card: up to 9,000 drops near and 5,000 far, 9,000 flakes of ash, 11,000 of snow. Drops splash where they land. Flakes become strokes in a gale.
- **Dust and mist** hang in the volumetric fog as clouds that drive past: ash, blight and blizzards; mist over the water of the Bitter Coast from 3 to 10:30, and in foggy weather.
- **The ground** is wet within 45 s of rain and dry in 4 minutes; ash lies after 2, snow after 3 to 4. It is there at once where the weather was there before the player.
- **Ash and blight** blow away from Red Mountain. A storm slows who walks against it and hurries who walks with it by up to 22 %, not under a roof.
- **Lightning** strikes 600 to 2,000 m away, two times in three where one looks; the clap follows by 700 m a second (twice as fast as sound, or it would seem to belong to nothing).
- In rain there is no sun to throw shadows.
