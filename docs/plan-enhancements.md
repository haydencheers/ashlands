# Enhancements: better pictures, made on the player's own computer

**Built since, on 2 January 2027: [enhancements.md](enhancements.md).** This is how it was planned and what was tried. The owner's idea: a screen in the game's menu, optional, run once after installing. It makes the original's pictures larger with an open model and gives them depth, and keeps the result beside the game.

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
| **PBRify RPLKSR V3** (Kim2091) | CC0 | **0.1 s** | **Chosen.** Near the best on armour, emblems, wood, stone and plaster, keeps the colours. Trained on game textures with just the originals' compression |
| PBRify V4 | CC0 | 1.3 s | A little sharper still, ten times slower |
| PBRify SPAN V4 | CC0 | 0.03 s | Good on stone and plaster, softer on emblems, clumsy on woven cloth. 1.7 MB |

- **PBRify does both steps:** two more models of its own (CC0, 1.7 MB each, 0.1 s) draw the bumps and the roughness from the larger picture. Joints of stones, cracks and raised ornament come out. **Seen in Balmora:** plaster is pitted and worn where the larger picture alone is flat.
- **Roughness is held at the dull end,** or walls shine; metal is to be looked at.
- **Texture DAT2 stays for woven cloth,** to be compared with RPLKSR there first: the two hangings tried were too large for the trial.
- The files are PyTorch's and were turned into ONNX once, by us; the larger two must be turned for a fixed size (tiles), or they give nonsense.
- **In the game:** plain to see on walls near by, sharper on armour, little on hangings from some metres.
- **Depth from the original picture alone** showed nothing (branch `surface-depth`). From a picture four times as large it may: to be tried together.

## On which cards
- **Windows:** ONNX files on Microsoft's runtime with DirectML, which goes by DirectX 12 and so is meant for cards of AMD, NVIDIA and Intel alike. Tried on AMD only.
- **Linux, Mac:** DirectML is not there. Real-ESRGAN has a version that goes by Vulkan for both. Not tried.
- Unreal has a way of its own to run such files (NNE). To be looked at first: it would save us a second program.

## The screen
*Enhancements* in the main menu: what it does, how long and how much room; two switches (larger pictures, depth); start, stop, go on later; remove all. It can be stopped and goes on where it was. In the game's own language of pages.

## To be settled by measuring
- **Room.** Reckoned from the sizes of all 4,851 pictures (165 million points): with picture, bumps and roughness in BC7, **10.6 GB at four times the size, 2.6 GB at twice;** the picture alone 3.5 and 0.9 GB. (2.4 GB, as stood here at first, was too low.) So: twice the size for most, four times where one comes close.
- **Memory of the card:** art packs may fill 4 GB today (`ash.PackTextureMB`), and load smaller beyond that.
- **Time:** 163 pictures took under a minute for all three, and some seconds for packing: **about half an hour for everything on an RX 7800 XT,** reckoned. Others are not known.
- **People and animals:** a pack's bumps do not reach bodies, clothes and armour today; only the larger picture does. To be added.
- Frame time and memory of the card with all of it on.
- Faces, hair, leaves with holes, pictures that repeat (seams), icons and books: not looked at.
- A folder of pictures as `.tga` does not replace the original's `.dds` of the same name today. Whether the original game does the same is not known.

## Steps
1. ~~PBRify beside the two above, with its bumps.~~ Done, 2 January 2027.
2. Faces, plants and ground; twice or four times as large.
3. The run itself, as a command first; room, time and frame time measured.
4. The screen, and the same for Linux and the Mac.
