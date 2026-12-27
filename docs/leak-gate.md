# The leak gate

Built 28 December 2026. It compares what we are about to share with the original game, on the machine of someone who owns
the game, and refuses copies and near copies. Code: `ash/pack/LeakGate.h`, `tools/leakgate.cpp`; tests: `test_pack.cpp`.

    leakgate <Data Files> <index file> <folder> [--release]

Exit code 0 means passed, 1 refused, 2 could not check. Only 0 may be shared. The first run reads every original (about
10 seconds) and keeps an index. **The index holds small pictures and shapes made from the originals: never commit or
share it.** It is made again when the installed game changes.

## What it compares
| Check | Refused | Listed for a person to look at |
|---|---|---|
| Whole file | The same as any original, in an archive or loose | |
| Pieces of files | 48-byte samples of originals found anywhere in a file | |
| Pictures (DDS, TGA) | 75% alike or more, also recoloured, turned, mirrored, moved along, trimmed a little, or hidden in one colour channel | 50 to 75%, or alike only in bands of light and dark |
| Models (GLB) | 90% of the triangles of one original, at any size and angle. For a model not marked as started from an original: 50%, or 60% of an original's points | Every model marked `"startedFrom": "original"`; others from 20 to 25%; simple shapes with an original's corners |
| Anything else | In a pack: any file that cannot be looked into, and pictures inside a GLB | With `--release`: such files are counted, not refused |

A model marked as enhanced is not searched for pieces of its original, since it keeps the texture layout.

## How well it does (measured on the real game, 28 December 2026)
- 120 original textures, changed: recoloured 117 refused; mirrored with noise 116; enlarged 113; moved along by a quarter
  118. Nearly all the others were listed. Trimmed by 6%: 57 refused, 50 listed, **12 missed**.
- 300 original models: none got through unseen, as they were or saved as GLB and marked as enhanced. The simplest (about
  one in ten) are listed, not refused. Turned and enlarged, 270 were refused; most of the rest are too simple to judge.
- New work: the first trial pack (9 textures, 3 models) passes, with 2 textures listed. Made-up barrels of 168 to 40,400
  triangles are not refused.

## What it cannot see
- A small part cut out of an original, or an original painted into a larger picture.
- Normal and surface maps worked out from an original texture.
- Sounds that were compressed again. (Packs cannot hold sounds; whoever adds them must add a check.)
- Whatever is inside compressed files, such as Unreal's `.pak`, in a `--release` check. Check the content before packing.
- Whether something is too alike in law. That stays a decision for people.
