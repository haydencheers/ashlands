# Films (`.bik`)

What the films in the player's install are, what is known in public about reading them, and what is missing. No decoder of ours exists. Since 30 December the game shows the films with FFmpeg, which the player installs (section 5).

Provenance, tags as in [README.md](README.md):
- **O**: our own inspection of the 17 files of the Steam install (headers, frame tables and packet lengths of all 18,255 frames) and of the masters' scripts, 29 December 2026.
- **U**: public descriptions, facts only, in our words: MultimediaWiki's pages "Bink Container", "Bink Video" and "Bink Audio" (no licence is shown on the pages; facts only, no text or code taken) and the articles on Bink
  in "Kostya's Boring Codec World" (2009, 2010 and 2023). They come from taking the format's own player apart, done by others. No decoder's source was read.

## 1. The container (U, all of it confirmed: O)
Little endian. 44 bytes: `BIKi`; file size less 8; number of frames; largest frame; frames again; width; height; frame rate as two numbers (dividend, divisor); flags; number of sound tracks. Then for each track 4 bytes (the upper
two: channels), then 4 (rate in Hz, 16 bits of flags), then 4 (its number). Then frames + 1 offsets, bit 0 marking a key frame, the last being the end of the file.
A frame: for each track a length (0: no sound with this frame), and if there is one, the number of **bytes** the sound unpacks to and the packet, which the length counts together with that number; the rest is the picture. In revision `i` the
picture begins with the length of the brightness plane, so that plane and the two of colour can be found without decoding.

All 17 files: revision `i`, 640 x 480, about 30 frames a second (29.18 to 30.06), no flags, only the first frame a key frame. Every offset, length and plane length fits.

| Films | Sound |
|---|---|
| `bethesda logo`, `mw_intro`, `mw_cavern`, `mw_end` | 44,100 Hz stereo, flags `e000`: the Fourier kind |
| the ten `bm_*` | 44,100 Hz stereo, flags `7000`: the cosine kind |
| `mw_logo`, `mw_menu`, `mw_credits` | none |

Where there is sound it is exactly as long as the pictures. The first frame brings 0.78 s of it, so the sound runs ahead of the picture and can be the clock.

## 2. Picture and sound
**Described well enough to write from (U, not tried):** how values are bundled per row, the ten kinds of block, motion, the tree coding of coefficients and of residues, the inverse transform, the 16 quantiser steps;
for sound the bands, quantisers, run lengths and the overlap of blocks.

**Not in any description we found, and without them no picture can be decoded:**
1. the 15 prefix codes ("trees") a plane chooses from (the first of 16 is plain nibbles);
2. the 16 orders in which a block is filled with runs;
3. the order of the coefficients in a block;
4. the two base tables of quantisers, for blocks of their own and for blocks with motion.

Smaller gaps, such as how many bits hold each bundle's length, could be settled by trying them against the files.

## 3. What opens them (O)
- Unreal 5.9's own Bink library (`BinkMediaPlayerSDK`), called directly: refuses all 17 with "No Bink 1 support."
- Windows' Media Foundation: "unsupported byte stream type" (`0xC00D36C4`) for the three tried; a `.wav` in the same trial opened.

## 4. How the game uses them (O)
- `Morrowind.ini`, `[Movies]`: company logo `bethesda logo.bik`, Morrowind logo `mw_logo.bik`, new game `mw_intro.bik`, loading `mw_load.bik` (**not in the install**), options menu `mw_menu.bik`. `mw_credits.bik` is named by neither the ini nor a script.
- Scripts: 53 calls of `PlayBink`: 2 in Morrowind.esm, 1 in Tribunal.esm, 50 in Bloodmoon.esm; none in dialogue. The number after the name is always 1. Every film named is there.
- No script asks whether a film is over. What follows the call (a journal entry, enabling somebody, the next state) is meant for after the film, or cannot be told from it. So the script may run on in the same step, as long as
  the world, its timers and its sounds stand still until the film has ended.

## 5. How we show them (30 December)
- FFmpeg 9.0 reads all 17 to the last picture, some thirty times as fast as they play (O). It runs as a program of its own, once for the pictures and once for the sound, and writes both raw into a pipe. Nothing goes to disk.
- Its source was not read, and none of it is in ours. We use the build under the LGPL. It may be laid beside a finished game later: `Ashlands/FFmpeg` is looked at first, then the PATH.
- The clock is the sound's start; pictures the game is too slow for are left out. The world, the scripts and the music stand still; a journey asked for in the same step waits for the end.
