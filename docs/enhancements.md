# Enhancements: finer pictures, bumps and real stones

The original's pictures are small: 95 in a hundred have 256 points to a side or fewer. Your own computer can draw them again, finer, work out the lie of each surface from them, and raise the stones of walls. It is done once, ahead of time, in the main menu. While you play, the game only uses what is there.

## How to
1. Main menu, **Enhancements**, **Make them now**. Stay in the menu meanwhile. You can stop, and go on another time: what is there is not made again.
2. Play. **Show them** switches between the finer pictures and the game's own.

| Row | What it does |
|---|---|
| Size | *Twice* is most of what there is to see. *Four times* shows a little more with your nose to the wall, and takes four times the room. Each size is made by itself. |
| Rounder shapes | Plates, bowls, goblets, barrels, pillars and arches get more corners and look round. Works at once, nothing is made for it. |
| Rounder people and animals | Limbs, clothes and armour have round outlines, and elbows and knees bend softly. On from the start. Near by only; far off everybody is as in the original. Counts for whoever comes into sight from then on. |
| Remove what was made | Deletes the files of this size. |
| Whose | The game's own pictures, and each of your plugins. A plugin that brings land or things is on; a mod that only brings pictures is off, for they are usually better than the game's already. |

On an RX 7800 XT, with a Ryzen 7 5800XT, *twice* for the game and its two expansions: **4,347 pictures and the stones of 69 models in 15 minutes, 1.7 GB.** Nothing in speed while you play (8 ms a frame with and without, in Seyda Neen), and some 360 MB more on the graphics card. Large plugins add to it: with Tamriel Rebuilt and Project Cyrodiil it is about 13,000 pictures, reckoned at an hour and a half.

## What is made, and what is not
- **Made:** surfaces of the world, of things, of people and beasts, and the ground. Twice (or four times) as large, with a picture of the bumps.
- **Left as it is:** the sky, water, pages and menus, the light of spells, and pictures that have more than 512 points to a side.
- **Bumps** are shown on things and ground that have one plain picture. People, clothes and armour, what moves or glows, and glass get the larger picture without them.
- **Stones** are raised only where a wall is built of many. Doorsteps and single stones turn ragged from it, plaster lumpy. What you walk into stays as it was, and so does the wall seen from far off.
- **An art pack goes before all of this.**

## Rules it keeps
- The game's own files are read and never changed. What is made lies in `Saved/Enhanced` and is shown only where your own copy of the game has the picture.
- **Do not pass it on.** It is made from the original's pictures. Everybody makes theirs.

## How it works
Three small models draw, one after another: a picture four times as large (halved for *twice*), the bumps from that, and for walls the heights. They come from **[PBRify](https://github.com/Kim2091/PBRify_Remix) by Kim2091** (RPLKSR V3, NormalV3, Height; CC0), turned by us into files for ONNX Runtime, which comes with Unreal. They lie in `Content/Ashlands/Enhance` (33 MB).

- On Windows they run on the graphics card through DirectML, in a queue of their own, so that the menu stays smooth. It is meant for cards of AMD, NVIDIA and Intel alike. **Tried on AMD only.**
- On Linux and Mac the processor would do it, which is slow. **Not tried.**
- Each picture goes through in overlapping pieces of 128 points. Now and then a piece comes back from the card as no number at all (60 in the whole run); it is done again. `enhancecheck` compares every picture with its original. They are packed as BC7 and BC5 by our own small packer (`ash/image/Encode.h`).
- Stones: the surface is cut into small triangles, and each corner moved in by up to 14 cm where the picture has a joint (`ash/nif/Relief.h`). Edges to other surfaces stay where they are, so that nothing opens.

Which models were tried, and why these: [plan-enhancements.md](plan-enhancements.md). Commands: `Ash.Enhance [on|off|make|stop|2|4]`, `Ash.Enhancements`.
