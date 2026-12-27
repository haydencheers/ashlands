# Mods and art packs (draft 1, 28 December 2026)

What the engine promises to people who make things for it. It builds on docs/architecture.md §2, §4 and §8. Nothing
here is built yet, except the layered file system it relies on (spec/vfs.md).

## Two different things

| | Classic mod | Art pack |
|---|---|---|
| Made for | The original game | Ashlands |
| Contains | `.esp`/`.esm`, NIF, DDS/TGA, sounds, BSA | Cooked Unreal assets and a manifest |
| Can change | Records, scripts, places and assets | How things look. Never records, scripts or quests |
| Loaded by | Our parsers, at run time | Unreal, by mounting its containers |
| Who ships it | Its author. We never bundle one | The separate art project, or anyone else |

## Classic mods
- One folder per mod, holding what would have gone into `Data Files`. A list file gives the order and what is switched on.
- Records load in order: the three masters, then each mod's plugins. A later one wins per record, as in the original.
- Assets: a later mod's file wins over an earlier one's and over the base game's.
- Saves record the list and warn when it has changed.
- Not supported: script extenders (MWSE), OpenMW-only formats, executable patches.
- Today the three masters are named in code, in the save and script subsystems. Reading a list instead is the first step.
- Our quest markers and completion rules know the base game only. Modded quests get the automatic ones.

## Art packs

### Why cooked Unreal assets
Nanite meshes, compressed and streamed textures and prepared collision can only be made in the editor ahead of time.
Loading glTF or PNG at run time would work, but it gives those up. The price: a cooked pack fits one engine version and
one platform. So the art project keeps the uncooked sources, and packs are rebuilt when the engine moves or a platform
is added.

### Shape
Shared as a zip, installed as a folder. The game does not read inside the zip, because containers must be mounted from disk.

```
Data Files/Ashlands/Packs/<pack id>/
    pack.json
    Windows/<pack id>.pak .utoc .ucas
    Linux/...  Mac/...
```

```json
{
  "format": 1,
  "id": "example-dwemer",
  "name": "Example Dwemer pack",
  "version": "0.1.0",
  "contentVersion": "5.9-1",
  "licence": "to be chosen",
  "replaces": [
    { "original": "textures/example_stone.dds", "kind": "texture",
      "baseColor": "/ExampleDwemer/T_Stone_BC", "normal": "/ExampleDwemer/T_Stone_N", "orm": "/ExampleDwemer/T_Stone_ORM" },
    { "original": "meshes/x/example_block.nif", "kind": "mesh",
      "asset": "/ExampleDwemer/SM_Block", "collision": "original" }
  ]
}
```
`contentVersion` is ours: it changes when the engine version or the material contract does. A pack that does not match
is refused with a message, not half loaded. Each entry also needs its provenance (PLAN.md §4), here or in a file beside it.

### Version 1 replaces two kinds
1. **Texture.** Replaces one original texture everywhere it is used, on original and new meshes: base colour, and
   optionally normal and occlusion/roughness/metallic. This is the cheapest way to change the most.
2. **Static mesh.** Replaces one original model. The rules keep the game itself unchanged:
   - Same origin, facing and overall size as the original as the game places it (1 original unit is 1.32 cm, and a
     placed model's root-node transform is ignored: spec/nif.md). A checker compares the bounds.
   - Collision comes from the original unless the entry says `own`, so walking, aiming and pathfinding do not change.
   - Lights, flames and other attachment points stay where the original has them.
   - Nanite is allowed. Doors, containers and items count as static meshes; anything skinned or animated does not.

Later versions: people, creatures and clothing (needs a skeleton contract), animated objects, icons, sounds, terrain.

### Materials
Packs use the engine's own master materials and only set their parameters. New materials bring their own shaders,
which is the hardest part to keep working from a separate project, so version 1 has none. The engine must therefore
offer a small stable set: opaque, masked, translucent, foliage, glow. Their parameter names are part of this contract.

### Order and switching
- Each pack can be switched on or off, and ordered. Anything without a replacement falls back to the original.
- **Priority, highest first (decided 28 December):** other people's art packs, our art packs, classic mods, the base game.
  The first two are one ordered list that the player can rearrange; ours simply start below.
- So a pack also covers a classic mod's version of the same file. Where a mod turned that file into a different object,
  the pack's art would be wrong: the player can switch off the pack, or that single replacement.
- Originals must still be installed and pass the ownership check, whatever a pack replaces.

### What may be in a pack
New work only. An upscaled or retouched original still holds the original's art, so it does not qualify; the original
may be looked at for reference. The leak gate (docs/architecture.md §5) checks every pack.

## The art project (separate repository)
- An Unreal project on the same engine version, with the shared master materials and one plugin per pack.
- A work list made on the artist's own machine from their own game: which textures and models are used most, their sizes
  and bounds. The list is not committed.
- A pack builder (cook, containers, manifest), a checker (paths exist, bounds, material parameters, provenance, leak
  gate), and an in-game switch between original and replacement for review.

## Order of work
1. **Proof, before any art.** Package the game itself, then mount a hand-made pack with one new texture and one new
   Nanite mesh. So far the game runs through the editor program, and cooked packs are meant for a packaged game, so this
   is the main technical risk.
2. Fix the material set and its parameter names.
3. Manifest loading, replacement lookup, and the on/off switch in the engine.
4. The art project's template, builder and checker. Art can start here.
5. The classic mod list and plugin loading. It is independent of 1 to 4.
