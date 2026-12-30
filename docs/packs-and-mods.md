# Mods and art packs (draft 3, 28 December 2026)

What the engine promises to people who make things for it. It builds on docs/architecture.md §2, §4 and §8. Built so
far: the layered file system (spec/vfs.md), and textures, ground and static meshes from art packs ("What works today").

## Two different things

| | Classic mod | Art pack |
|---|---|---|
| Made for | The original game | Ashlands |
| Contains | `.esp`/`.esm`, NIF, DDS/TGA, sounds, BSA | DDS textures, glTF meshes and a manifest |
| Can change | Records, scripts, places and assets | How things look. Never records, scripts or quests |
| Loaded by | Our parsers, at run time | Our loaders, at run time |
| Who ships it | Its author. We never bundle one | The separate art project, or anyone else |

## Classic mods
- One folder per mod, holding what would have gone into `Data Files`. A list file gives the order and what is switched on.
- Records load in order: the three masters, then each mod's plugins. A later one wins per record, as in the original.
- Assets: a later mod's file wins over an earlier one's and over the base game's.
- Saves record the list and warn when it has changed.
- Not supported: script extenders (MWSE), OpenMW-only formats, executable patches.
- Today the three masters are named in code, in the save and script subsystems. Reading a list instead is the first step.
- Our quest targets know the base game only. A mod can bring its own ([quest-targets.md](quest-targets.md)); without them its quests get
  the automatic ones.

## Art packs

### Why portable files
**Decided 28 December 2026:** packs hold DDS and glTF files that the game reads directly, as it reads the originals. One
download then works on every platform and survives engine upgrades, and a pack can be made without Unreal. (Draft 1 used
cooked Unreal assets, which fit one engine version and one platform.)

What this costs, and the answer to each:
- **No Nanite.** Unreal's Nanite builder is an editor tool. Meshes carry simpler versions for distance instead.
- **Longer mesh loading.** Building happens at run time, so it must be measured and kept off the game thread.
- **No automatic texture streaming.** The game needs its own rule for how much detail to load, and a memory limit.

Later, an entry may also name an Unreal-native version for film-quality meshes. It would always be an extra: the portable
file stays required, and is used wherever the native one does not fit.

### Shape
A folder with a manifest. It is shared as a zip and unpacked to install; the game does not read inside the zip.

```
Data Files/Ashlands/Packs/<pack id>/
    pack.json
    textures/...  meshes/...
```

```json
{
  "format": 1,
  "id": "example-dwemer",
  "name": "Example Dwemer pack",
  "version": "0.1.0",
  "licence": "to be chosen",
  "materials": {
    "stone": { "type": "opaque", "baseColor": "textures/stone_bc.dds", "normal": "textures/stone_n.dds",
               "orm": "textures/stone_orm.dds" }
  },
  "replaces": [
    { "original": "textures/example_stone.dds", "kind": "texture", "material": "stone" },
    { "original": "meshes/x/example_block.nif", "kind": "mesh",
      "lods": ["meshes/block_0.glb", "meshes/block_1.glb", "meshes/block_2.glb"], "collision": "original" }
  ]
}
```
- `format` is the version of this contract. A pack with a newer one is refused with a message, not half loaded.
- Paths are relative and must stay inside the pack's folder.
- A file that is missing or damaged is logged, and the original is used for that entry.
- Each entry also needs its provenance (PLAN.md §4), here or in a file beside it.

### Version 1 replaces two kinds
1. **Texture.** Replaces one original texture everywhere the originals use it: base colour, and optionally normal and
   occlusion/roughness/metallic. This is the cheapest way to change the most.
2. **Static mesh.** Replaces one original model. The rules keep the game itself unchanged:
   - Same origin, facing and overall size as the original as the game places it (a placed model's root-node transform is
     ignored: spec/nif.md). A checker compares the bounds.
   - Collision comes from the original unless the entry brings its own ("Solid shapes"), so walking, aiming and pathfinding do not change.
   - Lights, flames and other attachment points stay where the original has them.
   - Doors, containers and items count as static meshes; anything skinned or animated does not.

Everything else a pack should be able to replace, and when, is under "The full list" below.

### Files
- **Textures: DDS**, BC7, with a full mip chain. Normal maps may be BC5. Width and height are powers of two, at most 4096.
  Base colour is sRGB; the others are linear. Normal maps follow glTF (green points up). ORM is occlusion in red,
  roughness in green, metallic in blue, also as in glTF. Older Macs without BC7 support are not a target.
- **Meshes: glTF 2.0 binary (`.glb`)**, in metres and with glTF's axes. One original unit is 0.0132 m, and the original's
  (x, y, z) becomes glTF's (x, z, -y), which is what Blender writes when the model is made in the original's axes.
- A `.glb` holds geometry only: positions, normals, tangents, one or two UV sets and optional vertex colour. Each of its
  materials is matched by name to `materials` in the manifest. Images and materials inside the file are ignored.
- `lods` runs from nearest to farthest. Meshes over 5,000 triangles need at least two more levels; the pack builder makes
  them. Starting budget: 50,000 triangles for an ordinary object, to be set by the proof below.

### Materials
Packs choose from the engine's own materials and only set their parameters, so they contain no shaders. The set to
offer: `opaque`, `masked`, `translucent`, `foliage`, `glow`. These names and their parameters are part of this contract.

### What works today
- **Where:** `Data Files/Ashlands/Packs/<folder>`, and first any folder named with `-AshPacks=<folder of packs>` (for making packs).
  `order.txt` beside the packs sets the order: one pack id a line, highest first, `-id` for off. Packs it does not name follow by
  name; those whose id begins with `ashlands-` come last.
- **Textures:** `opaque`, `masked` and `translucent` with normal and ORM maps. `foliage` draws both sides, cuts
  at 0.5 and lets light through. `glow` lights up with its base colour until it gets a material of its own. A small version shows at once and the full one follows in the background.
- **Ground:** as textures, but square and with BC7 base colour and ORM. All normal maps of ground must be of one format, BC5 or BC7: those
  that differ from the first are left flat. Smaller ones are repeated to fill the size of the largest.
- **Shine** follows the roughness in the ORM map: full (0.4) at 0.25 or smoother, falling to none at 0.6 or rougher. A pack sets nothing.
- **Meshes:** with their simpler versions for distance, and the original's collision unless the entry brings a shape of its own ("Solid shapes").
- **Limit:** packs may fill 4 GB of graphics memory (`ash.PackTextureMB`), the ground at most half of it. Past that, new textures load smaller.
- **Compare:** `Ash.Packs` in the console switches between packs and originals; `-AshNoPacks` starts with the originals.
  `tools/pack-pictures.ps1` takes both pictures of the same places.
- **People (29 December):** rigid body parts, such as heads and hair; see "People" below.
- **Not yet:** creatures, replaced textures on the originals' bodies and clothes, pictures in menus, water, and anything in "The full list" past stage 1. A model held in a hand takes
  replaced textures but not a replaced mesh. No place in the options menu yet.


### Scatter: grass and small clutter
Agreed with the art project on 28 December 2026 (its `docs/scatter-proposal.md`); built on 29 December. A list `scatter` beside `replaces`:

```json
{ "id": "swampgrass", "on": ["textures/tx_bc_moss.dds"], "regions": ["bitter coast region"],
  "models": [ { "lods": ["meshes/tuft_0.glb", "meshes/tuft_1.glb"], "share": 3 } ],
  "perSquareMetre": 5.5, "patches": { "size": 4, "cover": 0.6 }, "scale": [0.7, 1.2], "sink": 0.0,
  "followSlope": 0.5, "maxSlope": 35, "aboveWater": [0.1, 50],
  "clear": { "doors": 2.0, "paths": 1.0, "objects": 0.2, "harvest": 0.6 }, "fade": [35, 50], "tint": 0.6, "wind": 0.4 }
```
Metres and degrees throughout.

| Field | Meaning; if it is left out |
|---|---|
| `on` | Ground pictures it grows on. Where pictures blend it thins out, and stops where another has the upper hand. Roads are kept clear by not naming them |
| `regions` | Ids as in the game's data; everywhere |
| `models`, `share` | One to four levels each, nearest first (the second from 11 m, then 24 and 36), and how often each model comes; 1 |
| `perSquareMetre`, `patches` | How dense inside a patch, at most 30; how wide patches are and what share of the ground they cover; 4 and all of it |
| `scale`, `sink` | Range of sizes; how far into the ground; 1 and 0 |
| `followSlope`, `maxSlope` | 0 upright to 1 along the ground; none on steeper ground; 0.5 and 35 |
| `aboveWater` | Lowest and highest place above the sea; 0.1 and 1000 |
| `clear` | Distance kept from doors (2), path points and the lines between them (1), what can be seen of placed objects (0.2) and plants one can harvest (0.6) |
| `fade` | From where it thins out, and where it is gone, on "high"; 35 and 50. Low reaches 70% as far and has 35% of the pieces, medium 90% and 70% |
| `tint`, `wind` | How much of the ground's average colour the foot takes; how much the tip moves; 0.6 and 0.4 |

- **Models:** 60 to 120 triangles near by, one material, **vertex colour (`COLOR_0`) 0 at the foot and 1 at the tip**. Without it nothing moves and all of it is tinted. A `foliage` or `masked` picture
  is cut at 0.5 only if it has holes at all: blades that are real shapes are cheaper.
- An unknown field is passed over and an entry that cannot be used is left out, each with a line in the log. `near` is for later.
- **In and on the water** (31 December 2026, for the art project):

| Field | Meaning |
|---|---|
| `depth` | `[0.1, 1.2]`: only where the water is this deep, in metres. Instead of `aboveWater`, which may also be negative: reeds from the bed to just above the shore |
| `float` | `true`: lies on the water, level, and rises and falls a centimetre. Needs `depth`. `on` still names the ground below. Only what reaches the surface is in its way |
| `shadow` | `true`: throws a shadow. Costs time: for tall things that look pasted on without one |
| `beside` | `true`: grows along with whatever other packs have on the same ground pictures. Without it the highest pack alone decides |

- The same place always looks the same. Nothing of it is solid, saved, aimed at or indoors, and it throws no shadow.
- **Several packs:** the highest that names a ground picture, in that region, decides alone what grows on it. Below all packs come the small packs of plugins of ours:
  `<Data Files>/Ashlands/Plugins/<id>/pack.json`, then `Ashlands/Content/Ashlands/Plugins`; of these only `scatter` is read. `ashlands-clutter` comes with the game.
- **Off** with the option "Grass and clutter" or with `Ash.Packs off`. `-AshScatter=0` to `3` sets where a run begins; runs without graphics begin with 0. `Ash.Scatter` says how much is there.
- **Check** a pack without the game: `scattercheck <Data Files> <pack folder>` says what is wrong and how much would grow in each region; without a pack, which ground pictures each region has.
- **Code:** rules in `ash/scatter`, the game's side in `AshScatter.cpp`, the look in `M_AshGrass` and `M_AshGrassCut`.

### Places
Built on 31 December 2026 (part 3 of the art project's proposal). A list `places` beside `replaces`: models of our own that stand at fixed places outdoors.

```json
{ "id": "deadtrunk", "lods": ["meshes/deadtrunk_0.glb", "meshes/deadtrunk_1.glb"], "shadow": true,
  "at": [ { "pos": [-12151.5, -71189.4, 87.1], "turn": [0, 0, 32], "scale": 0.55 } ] }
```
- `pos` in original units, `turn` in degrees as the game's data has it (in radians there), one to four levels. Materials as everywhere.
- Not aimed at, saved or on the map. They come and go with their cell and with the packs, whatever "Grass and clutter" says.
- **One walks through them,** unless an entry brings `"shape": "meshes/deadtrunk_solid.glb"`: a closed shape as under "Solid shapes", at most 2,000 triangles. It stops who walks, arrows, spells and what is thrown. A shape that cannot
  be used is noted, and the piece stays without. An entry with `solid` is left out. The owner of the game approves each piece that becomes solid.
- Who stands where such a shape appears is moved to free ground (`AshFree`): a player whose game was saved without the pack, and people.
- Nothing before a door, on a way people take, or where one can pick something up: `scattercheck` says where that is so, measured from the piece's middle. Something **solid** within a metre of a way, or a metre and a half of a door
  or of where one leads, is an error there (exit code 3), measured by its shape.
- The highest pack that has a piece of some `id` decides about it. **Code:** `ash/scatter` reads it, `AshPlaces.cpp` puts it up. Tests: `grass-floats-and-pieces-stand`, `placed-pieces-stop-walkers-and-arrows`, `placed-pieces-hold-nobody`.

### Ground
Built on 31 December 2026 (part 5 of the art project's proposal). For ground that a pack replaces; an object `ground` beside `replaces`, and a height picture in its materials:

```json
"ground": { "wetEdge": 0.35, "damp": 0.5, "relief": 0.03 },
"materials": { "mud": { "type": "opaque", "baseColor": "...", "normal": "...", "orm": "...", "height": "textures/mud_h.dds" } }
```

| Field | Meaning; left out it is 0, and the ground looks as before |
|---|---|
| `wetEdge` | Up to so many metres above still water (0 to 1) the ground is wet: dark and smooth, with water in its hollows. The line is ragged |
| `damp` | 0 to 1: such places also further up, on level ground up to about four metres above the sea |
| `relief` | Metres (0 to 0.04) between the lowest and the highest point of a height picture. Within nine metres one looks into the hollows; where two grounds meet, the higher parts win |
| `height` | Red: 0 lowest, 1 highest. Square, BC5 or BC7, the same format for all; used at 1024. One repeat is one repeat of the ground |

The highest pack with a `ground` decides for all of it. It is read with the ground, when the land is first made: packs added later (`Ash.Packs add`) change neither. Code: `BuildPackTerrain` in `AshMaterials.cpp`, `AshPacks.cpp`. Test: `tests/scenarios/pack-ground.txt`.

### Air
Built on 31 December 2026 (part 6). A list `air` beside `replaces`, by region as `water`:

```json
{ "regions": ["bitter coast region"], "haze": 1.1, "mist": 1.2, "mistHeight": 1.2, "warmth": 0.95, "sky": 0.9, "lasting": 0.35 }
```
- `haze`, `mist`, `mistHeight` (of the low layer over water), `warmth` (of the haze) and `sky` (its light) are factors on the game's own, 0.75 to 1.25. The sun's strength and the exposure are not a pack's to change.
- `lasting`, 0 to 0.5: how much of the thickest mist over the water stays all day. Without it the mist of the early hours goes by half past ten. Rain and storms sweep it away.
- From one region to the next it goes over slowly, as the weather does. Code: `AshSky.cpp`, `UpdatePackAir`. Test: `pack-air-by-region`.

### Water
Built on 30 December 2026 for the art project (its `docs/engine-proposal-remaster.md`, part 1). A list `water` beside `replaces`:

```json
{ "regions": ["bitter coast region"], "absorption": [0.010, 0.012, 0.022], "scattering": [0.0012, 0.0011, 0.0004],
  "roughness": 0.12, "swell": 0.25 }
```

| Field | Meaning; if it is left out |
|---|---|
| `regions` | Ids as in the game's data; needed |
| `absorption`, `scattering` | Red, green, blue: how much is lost, and thrown back, on the way through one centimetre; 0 to 0.2; needed. The game's own: 0.0045, 0.0020, 0.0016 and 0.00006, 0.00016, 0.00019 |
| `roughness`, `swell` | How dull the surface is (0 to 0.5) and how high the waves, on the game's own (0 to 3); 0.08 and 1 |

- **Where:** a small picture of the world, one point for each land cell, tells the material which kind lies where, so one changes into the other over the width of a cell (108 m). Cells
  without a region, and all beyond the land, keep the game's own. So do rooms and caves.
- **Four kinds at once** at most. The highest pack that names a region decides; an entry that cannot be used is left out, with a line in the log.
- **Under water** the murk takes its colour from the same numbers, and is as much thicker or thinner as they say.
- With packs off, or without a `water` list, the material works out exactly what it did before.
- **Code:** `ash/pack` reads it, `AshWater.cpp` makes the picture, `BuildWater` in `AshMaterials.cpp` uses it. Test: `pack-water-by-region`.

### Solid shapes
Decided by the owner, 28 December 2026. People walk into the original's shape unless a mesh entry brings its own:

```json
{ "original": "meshes/f/some_rock.nif", "kind": "mesh", "lods": ["meshes/rock_0.glb"], "collision": "own", "shape": "meshes/rock_solid.glb" }
```
- **The shape** is one `.glb` with the metres, axes and origin of the lods; only its triangles count. At most 2,000, better under 300.
  It must be closed (several closed pieces are fine), or it is not used. The mesh that is seen is never walked into.
- **When:** only where the original's shape clearly looks wrong, and the owner approves each model.
- **Check:** `packcheck <Data Files> <folder of packs>` tries every placement against path points, the lines between them, and the places doors lead
  to, and fails if the new shape blocks what the original leaves clear. It takes seconds and needs no game. People whose place is inside are only noted.
- **Mods:** if a mod has replaced the model, its shape is used, not the pack's.
- **Nobody stays inside:** people who would stand in such a shape, and a player whose saved place is now in anything solid, are moved to the nearest free
  ground (`AshFree`).
- `Ash.Packs add <folder>` brings in more packs while the game runs.

### The full list
In the end a pack should be able to replace everything the player sees and hears, one item at a time. A game that meets a
`kind` it does not know skips that entry and says so.

| Stage | What | Needs first |
|---|---|---|
| 1 | Textures, land textures, static models (buildings, rocks, plants, furniture, items, held weapons) | The loading proof |
| 2 | **Animation** for people, then creatures | Blending in the engine; the animation contract below |
| 3 | People: bodies, heads, hair, clothing, armour | The skeleton contract below |
| 3 | Creatures | The same |
| 4 | Moving objects (banners, machinery), flames, smoke and spell effects | The engine playing or drawing the originals at all |
| 4 | Icons, book pictures, menu art, cursor, fonts, loading pictures | Little: mostly textures |
| 4 | Sounds, music | Little. No imitation of the original voice actors |
| 4 | Sky, sun, moons, clouds, water surface | Settling how much is the engine's own already |

Never replaceable by a pack: records, scripts, quests, written text, where things stand, and timing that affects fights.

### Animation (stage 2, proposal)
The engine comes first, and helps the originals too: fade between clips instead of switching at once, let the upper body
act while the legs walk, plant feet on slopes and stairs, turn heads towards whoever is speaking.

Then a pack may replace single clips:
```json
{ "original": "meshes/base_anim.nif", "kind": "animation", "group": "WalkForward",
  "file": "animations/walk_forward.glb", "strideSpeed": 1.4,
  "events": [ { "time": 0.10, "event": "footLeft" }, { "time": 0.62, "event": "footRight" } ] }
```
- One entry replaces one named group of one skeleton. Groups without an entry keep the original, so a set can grow slowly.
- Any key rate. The clip plays in place; the game moves the character. `strideSpeed` (metres per second) lets the game
  match the feet to the actual speed.
- Looping clips must end where they begin.
- **Fights keep their timing.** A swing is fitted so that its hit lands at the original's moment and it ends at the
  original's time. Looks change, balance does not.
- Several variants per group are allowed (idles, swings), picked at random.

### People (rigid parts work; the rest is stage 3)
- One `mesh` entry for each original part file, such as `meshes/b/b_n_wood elf_m_head_01.nif`, in **that file's own space**: `tools/refexport` writes it out so, with
  its root's turn and place kept (since 29 December; before, it left them out). The game hangs it on the bone where the original hung. `"collision": "original"`.
- For things worn on both sides make only the original's (right) one; the game mirrors it.
- **A face:** two glTF shape keys named `talk` (the mouth wide open) and `blink` (the eyes shut), as changes of position and, better, of normals too. Any other name is an error.
  Sparse data, as Blender writes it, is read. Without them the head stays still. The game opens the mouth as the voice is loud, to 0.8 at most, and blinks in a third of a second.
- **Levels** as for objects: the nearest until the person fills a third of the screen's height, the next until an eighth, then 0.05. Whoever wears a part with several levels has them all;
  their original parts stay the same in each. At most 65,535 vertices for each material.
- Materials as everywhere: `opaque`, `masked` and `foliage` (both sides, cut at 0.5; for hair). There is no kind for skin yet.
- **Parts that bend** (trunk, hands, robes, many shirts and skirts, some cuirasses). The `.glb` has a glTF skin with the original's bone names (`Bip01 Spine1`), at most four bones for a vertex, weights that sum to 1.
  `refexport` writes an original with its bones, weights and the names of its shapes, to measure by; `parents` in its `.json` names the bone each one hangs from. How the bones are turned in your file does not matter: the game takes that from the original, by name. Stand in the
  original's rest pose and space.
- **One object for each slot, named as the original's shape.** A file can hold several: `b_n_wood elf_m_skins.nif` has both hands and the chest. An object named `Tri Left Hand` stands for `Tri Left Hand 0` to `2` (the
  original splits them by texture; you need not). A slot you leave out stays the original's. **Such files hold both sides, so nothing is mirrored: make both.**
- **Where the original is rigid** (forearms, upper arms, many sleeves and trouser legs, most armour) your part may be rigid as before, or bend: with a skin it stands in the original's space and goes with the bones you
  name. The game uses the same file for the left side, mirrored, with left and right bones changed over: **make the right side only.**
- Where the original bends, yours must too. No bones of your own yet. What cannot be used is named in the log and by `packcheck`, and the original is worn.
- `Ash.Packs` switches people too. `Ash.Sit <person> [cm]` stands the player before someone in plain light; `Ash.HoldFace <mouth> <eyes>` holds every face, 0 to 1 each.

### Skeletons (stages 2 and 3, proposal)
New characters need more bones than the originals have, for fingers, faces and cloth. To let old and new mix:
- The original's bones stay, with the same names, parents and joint positions. A pack may only **add** bones below them.
- An original clip on a new body: added bones rest, following their parent.
- A new clip on an original body or armour: movement of added bones is ignored.
- So clothing, armour, bodies and clips can be replaced in any order, including by different packs.
- Clothing and armour must fit the body they are worn on. A pack that changes body shape has to bring all it covers, or
  keep the original's outline. This is the largest open question, and to be tested before stage 3 is fixed.

### Order and switching
- Each pack can be switched on or off, and ordered. Anything without a replacement falls back to the original.
- **Priority, highest first (decided 28 December):** other people's art packs, our art packs, classic mods, the base game.
  The first two are one ordered list that the player can rearrange; ours simply start below.
- So a pack also covers a classic mod's version of the same file. Where a mod turned that file into a different object,
  the pack's art would be wrong: the player can switch off the pack, or that single replacement.
- Originals must still be installed and pass the ownership check, whatever a pack replaces.

### What may be in a pack
Decided by the owner on 28 December 2026:
- **Textures are new.** Never an original one, never made by altering one, and originals are not given to an image
  generator as input.
- **Meshes are new or enhanced.** A mesh may start from the original mesh and be smoothed, reshaped and detailed.
- `provenance.json` says which, for every `.glb`: `startedFrom` is `new` or `original`. For `original`, `basedOn` names it.
- An enhanced mesh is still based on the original's. Such mods have long been tolerated, which is not a permission. The
  mark keeps them easy to find, to review before anything is published and to replace or leave out if need be.
- The leak gate ([leak-gate.md](leak-gate.md)) refuses original textures and unchanged original meshes, and lists enhanced ones
  and anything else that resembles an original. The list is a warning and does not stop a pack.

## The art project (separate repository)
Set up on 28 December 2026 as `ashlands-art`, local only, beside this repository. It has the rules, a pack template, a
checker and a zip builder for format 1, which runs the leak gate. The engine's `refexport` gives the artist an original to
look at and measure, in a folder that is never committed. The size comparison and the work list are still to come. What it should hold in the end:
- Source art (Blender files, full-size images), one folder per pack. No Unreal project is needed.
- A work list made on the artist's own machine from their own game: which textures and models are used most, their sizes
  and bounds. The list is not committed.
- A pack builder (DDS compression, distance versions, manifest, zip) and a checker (paths, formats, bounds, material names,
  provenance, leak gate). Review happens in the game, with a switch between original and replacement.

## Order of work
1. **Proof, before any art.** Load one 4096 BC7 texture and one mesh of about 50,000 triangles from a hand-made pack, and
   measure loading time, hitching and memory. The limits above are set from the result.
2. Fix the material set and its parameter names.
3. Manifest loading, replacement lookup, and the on/off switch in the engine.
4. The art project's template, builder and checker. Art can start here.
5. The classic mod list and plugin loading. It is independent of 1 to 4.
