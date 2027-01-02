# Enhancements: better pictures, made on the player's own computer

**Plan, 2 January 2027. Nothing of it is built.** The owner's idea: a screen in the game's menu, optional, run once after installing. It makes the original's pictures larger with an open model and gives them depth, and keeps the result beside the game.

## Rules it keeps
- **The originals are read and never changed.** What is made lies in a folder of its own and can be thrown away at any time. It is never handed on: everybody makes theirs from their own copy.
- It counts only while the original's files are there, as everywhere else.
- An art pack goes before it, a mod's own picture as well. **No overlap with the art project:** that makes new pictures, this works on the old.

## Which model: tried
163 pictures: the houses of Balmora, bonemold, Imperial armour, banners, hangings. All four times as large, on an RX 7800 XT.

| Model | Licence | A picture takes | What we saw |
|---|---|---|---|
| **Real-ESRGAN x4plus** | BSD | 0.4 s | **Best for armour, emblems, painted banners, doors.** Smears plaster, makes bricks of woven cloth |
| **Texture DAT2** (Phhofm) | CC-BY 4.0 | 0.9 s | **Best for walls, stone, cloth and hangings.** Good everywhere |
| Real-ESRGAN for drawings | BSD | 0.1 to 0.2 s (guessed, not timed by itself) | Sharpest on a plain emblem, too smooth elsewhere |
| NomosWebPhoto and Nomos2 (ESRGAN), RealPLKSR, Textures GTAV | CC-BY 4.0 | 0.2 to 1 s | Turn the blocks of the originals' compression into scales. Out |
| **PBRify** (Kim2091) | CC0 | not tried | Trained on game textures with just that compression, **and has models for bumps and roughness.** Only as PyTorch files: to be turned into ONNX first |

- **One model for each kind of picture,** as the owner thought: chosen by the picture's name.
- **In the game:** plain to see on walls near by, sharper on armour, little on hangings from some metres.
- **Depth from the original picture alone** showed nothing (branch `surface-depth`). From a picture four times as large it may: to be tried together.

## On which cards
- **Windows:** ONNX files on Microsoft's runtime with DirectML, which goes by DirectX 12 and so is meant for cards of AMD, NVIDIA and Intel alike. Tried on AMD only.
- **Linux, Mac:** DirectML is not there. Real-ESRGAN has a version that goes by Vulkan for both. Not tried.
- Unreal has a way of its own to run such files (NNE). To be looked at first: it would save us a second program.

## The screen
*Enhancements* in the main menu: what it does, how long and how much room; two switches (larger pictures, depth); start, stop, go on later; remove all. It can be stopped and goes on where it was. In the game's own language of pages.

## To be settled by measuring
- **Room and memory.** All 4,851 pictures are 150 MB now. Four times as large each way is sixteen times as much: some 2.4 GB packed the same way. Twice as large may be enough for most, at a quarter of that.
- **Time:** reckoned from the above, half an hour to 70 minutes for all on the owner's card. Others are not known.
- Frame time and memory of the card with all of it on.
- Faces, hair, leaves with holes, pictures that repeat (seams), icons and books: not looked at.
- A folder of pictures as `.tga` does not replace the original's `.dds` of the same name today. Whether the original game does the same is not known.

## Steps
1. PBRify beside the two above, with its bumps.
2. Faces, plants and ground; twice or four times as large.
3. The run itself, as a command first; room, time and frame time measured.
4. The screen, and the same for Linux and the Mac.
