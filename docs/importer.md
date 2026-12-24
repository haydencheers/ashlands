# Unreal importer (AshImport plugin)

This guide covers how original game data becomes Unreal assets and levels. The formats themselves are in `spec/`. This document covers the decisions the importer makes on top of them. Every place it guesses is marked **(guess)**: check those first when something looks wrong.

## 1. Layout

| Path | What |
|---|---|
| `Source/AshFormats/` | Engine-independent C++20 library: ESM, BSA, NIF, DDS/TGA. CMake build with tests (`ash_formats_tests`). |
| `Ashlands/Plugins/AshImport/Source/AshFormats/` | Unreal module compiling **the same sources** through one-line wrappers in `Private/`. `ash/Export.h` adds dllexport for editor builds. |
| `Ashlands/Plugins/AshImport/Source/AshImportEditor/` | The importer (editor only): `AshImporter.*`, master materials (`AshMaterials.*`), axis conversion (`AshConvert.h`), the commandlet, and the console commands. |
| `Ashlands/Source/Ashlands/AshDevCommands.cpp` | Development console commands: `Ash.Shot`, `Ash.Goto`, `Ash.Probe`, `Ash.Delay`. |
| `Ashlands/Content/Morrowind/` | **Generated output.** Derived from copyrighted data: git-ignored, never distribute. |

## 2. Running it

**Before anything reads the data** the importer and the game run the ownership check (spec/vfs.md §5): the three masters and three archives must match a known release (today: Steam GOTY). The importer stops with the reason; the game names the files and quits. Every file then comes through one virtual file system (spec/vfs.md): archives in load order, then loose files. `launch-test.ps1` starts each run with an empty per-user cache (`-AshFreshCache`; `-KeepCache` keeps it) and passes extra arguments with `-Extra`.

Headless (recommended). From PowerShell, because Git Bash rewrites `/Game/...` arguments into Windows paths:

```powershell
& "C:\Users\macis\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "C:\Users\macis\morrowind-remastered\Ashlands\Ashlands.uproject" -run=AshImport -Exterior=-3,-10,-1,-8 -unattended -nosplash
```

| Argument | Effect |
|---|---|
| `-Exterior=minX,minY,maxX,maxY` | Level `/Game/Morrowind/Maps/Exterior_<x0>_<y0>_<x1>_<y1>` (`m` = minus), with terrain, objects, lights, sea, sky and a start point |
| `-Interior="<cell name>"` | Level `/Game/Morrowind/Maps/Interiors/<name>`. The start point is where a load door into the cell puts the player. |
| `-World=minX,minY,maxX,maxY` | The streamed world (§10.3): a level per cell under `Maps/World/Cells`, and the persistent `Maps/World/World` with sky, sea and streamer |
| `-NoCells` | With `-World=`: rewrite only the persistent level (sky, sea, distant land, streamer), about 30 s |
| `-Voices` | Every voice file named by dialogue and scripts (§10.8); skips files already imported |
| `-WithInteriors[=depth]` | With `-Exterior=` or `-World=`: also imports every interior its load doors lead to, following doors between interiors up to `depth` steps (default 3). Seyda Neen (-3,-10 to -1,-8): 17 interiors in about 36 s, including the prison ship, Nimawia Grotto, Andrano Ancestral Tomb and Addamasartus. |
| `-Mesh="x\ex_common_house_tall_01.nif"` | One static mesh |
| `-Data=` | The `Data Files` folder. Default order: `ASH_MW_DATA`, then the Steam path on this PC. |
| `-Scale=` | cm per original unit. Default 1.32 (spec/units.md). |
| `-Root=` | Content root. Default `/Game/Morrowind`. |

In the editor, the console commands `Ash.ImportExterior x0 y0 x1 y1`, `Ash.ImportInterior <name>` and `Ash.ImportMesh <path>` do the same.

Re-importing overwrites assets. Seyda Neen (3×3 cells) takes about 18 s and gives:
- 1,718 objects, 69 lights, 188 static meshes, 361 textures and 383 materials;
- 15 NPCs and 58 creatures from 19 skeletal meshes, playing 7 idle animations, 41 of them wandering;
- 1 reference skipped (a logic marker).

**Automated visual check.** Run the game on a level, script the camera, and save a screenshot:

```powershell
& "C:\Users\macis\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe" "C:\Users\macis\morrowind-remastered\Ashlands\Ashlands.uproject" /Game/Morrowind/Maps/Exterior_m3_m10_m1_m8 -game -windowed -ResX=1280 -ResY=720 -ExecCmds="Ash.Delay 15 Ash.Goto -12900 97297 450 -5 0, Ash.Delay 40 Ash.Probe, Ash.Shot 45 C:/temp/shot.png quit"
```

`Ash.Probe` logs the actor, mesh asset and materials under the screen centre (in `Saved/Logs/Ashlands.log`). It is how the cyan boxes were traced to `editormarker_box_01` (§6).

## 3. Assets produced

| Source | Unreal asset | Notes |
|---|---|---|
| Texture (`textures\...`, via `resolveTexture`) | `Textures/<path>` UTexture2D, BGRA8 source, sRGB, Unreal-generated mips | Missing textures are logged and left empty |
| NIF material | `Materials/MI_<texture>_<o\|m\|t>_<hash>` instance of a master (§4) | Key: texture, blend mode, vertex colours, diffuse, emissive, alpha, threshold |
| NIF file | `Meshes/<path>` UStaticMesh, all visible non-skinned shapes baked to root space, one slot per material | Collision: §5 |
| NPC / creature | `Actors/NPC/<id>` or `Actors/Creatures/<path>` USkeletalMesh, plus `Actors/Skeletons/SK_<name>` USkeleton | §8 |
| LAND | `Terrain/Cells/SM_Land_<x>_<y>` + `Terrain/Materials/MI_Land_<x>_<y>` + `Terrain/Index/T_LandIndex_<x>_<y>` | §7 |
| All LTEX | `Terrain/T_LandTextures` Texture2DArray, 256×256, slot 0 = `_land_default`, then load order | 2 textures are missing from the data and show grey: `Tx_MA_sandstone02`, `tx_lavacrust00` |
| Cell | Level with AStaticMeshActors (label = base ID, folder `Cell_x_y/<type>`), APointLights, and environment actors | |

## 4. Materials

The master materials are generated in code (`AshMaterials.cpp`). Their parameters are documented in `AshMaterials.h`.

**Blend mode** comes from `NiAlphaProperty` flags (spec/nif.md §10):
- Test bit (0x200) → Masked, clip value = threshold / 255.
- Otherwise blend bit (0x1) on a **hard-edged texture** → Masked, clip 0.5 (remaster rule, I). Hard-edged: under 10% of the texture's pixels have alpha between 25 and 230. Tree leaves, ferns, bushes and grass are blended in the files (flags 0x00ED, no test bit; O: flora_bc_tree_01, flora_bush_01, flora_emp_parasol_01). As translucent surfaces they wrote no depth, looked see-through and vanished in front of water.
- Otherwise blend bit (0x1) → Translucent, with surface per-pixel lighting. The default volumetric lighting turned the ship's sail flat blue.
- Otherwise → Opaque.

Masked and translucent materials are two-sided **(guess)**.

**Colour:**
- BaseColor = texture × (vertex colour if the shape has vertex colours, else diffuse colour).
- Emissive = texture × emissive colour.
- Roughness 0.85 and specular 0.25 are placeholders until the PBR remaster pass.

**Not reproduced yet:**
- Texture animation (`NiUVController`, flipbooks such as the animated water texture).
- Glow and dark maps, environment maps (`NiTextureEffect`), specular.

## 5. Meshes and collision

**Shapes included:** visible, non-skinned `NiTriShape`s.
- Skinned shapes are skipped here. Actors are skeletal meshes (§8).
- Hidden shapes (AV flag bit 0) are skipped.
- Particles are skipped.

**Coordinates and winding:** spec/units.md §2. Triangle order is kept. Non-finite UVs (2 known shapes) become 0.

**Collision:**
- With a `RootCollisionNode`: its shapes, **hidden or not**, become a separate `<mesh>_collision` static mesh, set as the visual mesh's complex collision mesh.
- Without one: the visual mesh is used, complex-as-simple **(guess: what the original does without a collision node)**.
- **No collision** (the visible sections stop colliding, and resting actors do not stand on the mesh):
  - a `NiStringExtraData` starting "NC" (`NCO`: 473 models, grass and small plants among them, O; meaning I);
  - an empty `RootCollisionNode` (none in the three archives, O; kept for mods);
  - floating swamp scum (`terrain_*_scum_*`): a quad 1 unit above the water with its own collision quad (O). Remaster rule (I): you wade or swim through it, as in the Seyda Neen pond.

**Animated rigid objects** (the silt strider, banners): imported in the pose stored in the file.

## 6. Markers

| Kind | Rule | Import |
|---|---|---|
| Editor-only geometry | A node named `EditorMarker*` on the shape's path (spec/nif.md §10) | Imported, actor hidden in game, keeps collision. These are invisible walls, for example around the character-creation ship. |
| Logic markers | Base model `marker_*.nif` (DoorMarker, TravelMarker, NorthMarker, PrisonMarker...) | Not placed. Gameplay reads them from the ESM. |

## 7. Terrain

**Mesh:** one static mesh per cell. 65×65 vertices, 128 units apart. Heights = VHGT × 8. Normals from VNML (recomputed if absent). Vertex colours from VCLR. Collision complex-as-simple. Quads split along the (0,0)–(1,1) diagonal **(guess)**.

**Texturing:**
- UV0 is in tile units, 0 to 16 across a cell. Each tile shows one full repeat of its texture **(guess: matches the original's apparent density)**.
- The 18×18 index texture holds the array slot per tile in its red channel. It includes a one-tile border copied from the neighbouring cells, so blending matches across cell edges. It is uncompressed, linear, nearest-filtered and has no mips: slot values must be exact.
- The material samples four neighbouring tiles. It blends them over `BlendWidth` (0.35 of a tile) around tile edges, then multiplies by the vertex colour.
- This is a remaster approximation, not the original algorithm.

**Water:**
- A translucent plane at height −10 units (spec/units.md §3), covering the imported area plus one cell around it.
- Textured with the first frame of `water\water00`.

## 8. Actors (NPCs and creatures)

**Which actors:**
- NPC and creature references become `ASkeletalMeshActor`s, in the `Cell_x_y/Actors` folder.
- **Leveled creature lists** resolve to the lowest-level entry **(guess)**. This shows what the list can hold. Real spawning by player level comes with gameplay.

**Meshes and skeletons:**
- **Creatures:** one skeletal mesh per model (`Actors/Creatures/<path>`). The model file is its own skeleton.
- **NPCs:** one skeletal mesh per NPC (`Actors/NPC/<id>`). It is assembled from the shared skeleton, race body parts, head, hair, clothing and armour (spec/nif.md §11.3).
- One `USkeleton` per skeleton source (`Actors/Skeletons/SK_<name>`). All humanoid NPCs share `SK_base_anim`, so animations can be shared later.
- **Bones:**
  - A synthetic root bone `AshRoot` sits at the actor origin, because Unreal needs a single root.
  - Every other NiNode is a bone, under its stored name.
  - Duplicate names get a `#n` suffix. The only case so far is one in `r\guar.nif`.

**Pose:**
- The reference pose is spec/nif.md §11.2: the skin's bind pose (NPCs in a T-pose), joined to the stored pose at the skin's first bone.
- There's no animation yet, so actors stand in this pose.

**Rigid and mirrored parts:**
- Rigid shapes (limbs, heads, hair, most armour) are skinned 100% to their attach node.
- Left-side rigid parts are mirrored, and their triangles re-wound (spec/nif.md §11.1).

**Scale:** reference scale × creature XSCL, or × race height (z) and weight (x and y) for NPCs **(guess)**.

**Resting on the ground (remaster rule):**
- The original drops actors onto the ground when a cell loads. Stored heights sit a median of 78 units above the terrain (`actor_heights_vs_terrain`).
- The importer casts a ray down, from 100 units above the stored position to 1,000 units below it. The ray tests the terrain and the triangles of every static placed in the level (`ash::esm::GroundQuery`), using the collision mesh where one exists.
- The mesh's lowest reference-pose point is put on the highest hit.
- This is done geometrically because scene queries return nothing in a commandlet-created world.
- Swimming and flying creatures (CREA flags 0x10 and 0x20) keep their stored height.

**Materials:** the mesh master materials are flagged as used with skeletal meshes.

**Actor collision:** each placed NPC and creature gets a `Collision` capsule sized from its mesh bounds (radius 0.8 × the smaller horizontal half-extent, clamped to 28–250 cm; half-height the vertical half-extent), centred on the bounds, so the actor's scale applies. It is query-only, object type Pawn, and blocks everything except the Visibility and Camera channels, so ground, wall and door traces look past actors. The skeletal mesh itself has no collision. Checked: walking straight at Fargoth stops 56 cm from his centre. A 19 cm radius (no lower clamp) let the player slide round him.

**Not yet:**
- physics assets (ragdolls, per-bone hit shapes);
- weapons in hand;
- face and hair colour;
- first-person meshes;
- beast-race footwear and helmet rules;
- vampire heads.

## 9. Animation

**Idle clips:**
- Each skeleton gets its `Idle` clip as a `UAnimSequence`: `Actors/Animations/SK_<skeleton>/Idle`.
- It is sampled from `x<skeleton>.kf` at 30 fps over the clip's range. With loop markers, only the loop part is kept, so it repeats seamlessly (I).
- Every bone of the Unreal skeleton gets a track:
  - animated bones use the sampled local transform (spec/nif.md §12);
  - other bones use their stored local transform from the skeleton file;
  - `AshRoot` stays at the identity.
- Conversion to Unreal is the same as for the reference skeleton.

**On placed actors:** the clip plays in single-node mode, looping, from a random start so neighbours don't move in step.

**Seyda Neen:** 7 idles (base_anim plus 6 creature skeletons).

**Not yet:**
- other clips (running, sneaking, combat) and the text-key events (sounds, footsteps, hits);
- female and beast overrides (`xbase_anim_female.kf`, `xbase_animkna.kf` for beast NPCs: beast skeletons get their own file through the same rule, but female NPCs use the male idle);
- blending between clips;
- choosing among Idle2–Idle9.

### 9.1 Walking

**Clips:** besides `Idle`, each skeleton gets `WalkForward` at `Actors/Animations/SK_<skeleton>/WalkForward`.

**Root motion (spec/nif.md §12.4):**
- The root bone's displacement across the loop is subtracted linearly over time. The sequence plays in place: sway and bob stay, the forward drift goes, and the loop stays seamless.
- The removed displacement gives the clip's speed (cm/s at actor scale 1), which the wander component moves the actor at, so the feet don't slide (I).

**Wandering** (`UAshWanderComponent`, runtime module `AshRuntime`):
- Added to every placed NPC and creature that has an idle, except flyers and swimmers.
- Uses the AI_W distance (spec/esm.md §4.7). A distance of 0 means it stays in place (idle variants still play, §9.2).
- **Cycle:** idle for 4–12 s, then pick a random point a quarter to a full distance from the start point, turn towards it (§9.2), and walk there at the clip speed × the actor's height scale.
- **Ground following:** a line trace on the visibility channel.
  - Blocked by a wall ahead (60 cm trace at 60 cm height), a step over 45 cm, no ground, or water deeper than 50 cm (sea at height 0 in exteriors; interiors with the water flag use their stored height).
  - After 0.5 s blocked, the actor goes back to idling and picks a new point next time.
- This is remastered behaviour, not the original AI (I): there are no schedules, pathfinding, avoidance between actors, or idle variety yet.

**Seyda Neen:** 14 clips (7 idle and 7 walk), with 41 of the 73 actors wandering.

### 9.2 Idles and turning

**Clips per skeleton:**
- `TurnLeft` and `TurnRight`, using their loop ranges.
- `Idle2`–`Idle9` where the skeleton has them, as whole clips (Start to Stop), because they play once.
- Seyda Neen: 53 clips for 7 skeletons.

**Idle variants** (`UAshWanderComponent`):
- When an idle period ends, an actor that may wander walks half the time. Otherwise it stays idle, and may play a variant once before returning to the looping `Idle`.
- **Choosing a variant:** weighted by the AI_W idle chances (spec/esm.md §4.7), against a fixed weight of 100 for a plain idle (I). How the original combines the chances is not known.
- Actors with an AI_W distance of 0 still play variants.

**Turning:**
- Before walking, the actor turns in place towards its target at up to 120°/s, playing `TurnRight` for clockwise turns seen from above (positive Unreal yaw) and `TurnLeft` otherwise. It walks once within 20° of the target.
- If the target drifts more than 60° off course while walking, it turns in place again.

**Debugging:** `-LogCmds="LogAshWander Verbose"` logs every walk, turn and variant. In 90 s of Seyda Neen play the log had 349 events, spread across walks, turns both ways, and Idle2 / Idle3 / Idle4.

### 9.3 Sounds and footsteps

**Sound assets:**
- Each SOUN an actor uses is imported with Unreal's WAV importer to `Sound/<original folders>/<name>_wav`.
- Volume is SOUN volume / 255.
- All actor sounds share one attenuation, `Sound/SA_Actor`: full volume within 2 m, silent beyond 25 m (I; SOUN range units are unknown).

**Notifies:**
- Every imported clip gets an `UAshSoundGenNotify` for each `SoundGen` key inside its sampled range, carrying the kind, volume and pitch.
- A key exactly at the loop end goes at time 0 (I).
- `Sound: <id>` keys are not used yet.

**Per actor:** an `UAshSoundGenComponent` lists the sound for each kind.
- **NPCs:** footsteps by boots weight class (spec/esm.md §4.11), plus `FootWaterLeft` / `FootWaterRight` for swimming.
- **Creatures:** SNDG lookup (spec/esm.md §4.9). Flyers get no footsteps; their clips carry Left/Right keys, but they are in the air (I).

**Debugging:** `-LogCmds="LogAshSound Verbose"` logs each sound played.

**Seyda Neen:**
- 64 notifies and 33 sounds.
- In 60 s of play: guards step heavy (`walkl_hv`), villagers bare (`walkl_br`), and mudcrabs scuttle (`scribLEFT` / `RIGHT`) and moan. Kwama foragers slither.

**Not yet:** surfaces (all footsteps sound the same on wood and stone), voices, music and ambient region sounds.

### 9.4 Doors

**Placed doors:** every reference with DODT (spec/esm.md §5.3) gets an `UAshDoorComponent` on its static mesh actor (`AddDoor`). It records:
- **Interior destination:** the level `Maps/Interiors/<SafePath(cell)>`.
- **Exterior destination:** the original cell grid of the arrival point. At run time the exterior level whose `Exterior_<x0>_<y0>_<x1>_<y1>` range covers it is chosen.
- **Arrival:** location (100 cm above the stored point, then stood on the floor at run time; see "Arrival on the floor" below) and yaw (stored z rotation − 90°), the same rule as the interior player start (`DoorArrival`).

**Using a door** (`UAshTravelSubsystem`, a game-instance subsystem, so it survives the level change):
- Press **E**, or run `Ash.Activate`, to use the door in front of the player: within 3 m of the view, closest point of its bounds, within about 60° of the view direction.
- The destination level opens with `OpenLevel`. On the next tick after it loads, the pawn is moved to the arrival point and turned to the arrival yaw.
- A door whose level has not been imported logs a warning and does nothing. Import with `-WithInteriors` so every door of an area leads somewhere.
- **Test form:** `Ash.Activate any [reachCm]` takes the nearest door that leads somewhere, in any direction.

**Checked:** Census and Excise Office → dock (arrival facing the ship), and dock → "chargen customs door" → the Census Office (arrival facing Socucius's desk). The E-key binding has not been pressed by a person yet; the checks used the console command.

**Sound and fade:** the door's open sound (DOOR SNAM, spec/esm.md §4.13) plays non-spatially and keeps playing through the level change. The view fades to black over `FadeSeconds` (0.25 s) before the level opens, and back in over 0.375 s on arrival. A second E during the fade is ignored. Checked: Indrele Rathryon's Shack and back, with "Door Creaky Open" both ways. The fade has not been seen yet: the screenshot command cannot time a frame that finely.

**Swinging doors:** a door reference without DODT (1,026 in Morrowind.esm, against 3,133 load doors) also gets a `UAshDoorComponent`, with `bSwing` set. Its mesh is made Movable.
- **Activating:** turns the door 90° about its origin (the hinge in the original meshes) over 1 s (`SwingDegrees`, `SwingSeconds`). It plays the open sound (DOOR SNAM) at the door.
- **Direction:** away from the player, which is a remaster choice (I). The rule: rotating by +a about z moves the leaf's bounds centre along z × (centre − origin); the sign whose motion points away from the player is used.
- **Closing:** activating again swings it back and plays the close sound (DOOR ANAM).
- **Collision:** turns with the door.

**Locks and traps** (REFR FLTV / KNAM / TNAM, spec/esm.md §5.2).

Survey of Morrowind.esm (test `locks_keys_and_traps`):

| References | Count |
|---|---|
| Locked doors | 414 |
| Locked containers | 1,041 |
| Keyed | 420 (every key resolves to an item) |
| Trapped | 457 |
| FLTV 0 | 226 |

- **Lock levels:** 1–100, fairly evenly spread up to 50, with a bump at 80. FLTV 0 is treated as unlocked.
- **Locked door:** activating it plays "LockedDoor" and shows "Locked" (an on-screen debug message until there is a HUD). It neither opens nor travels.
- **Not yet:** lockpicks, keys in the inventory, and Open spells (PLAN.md M3, M6). The development commands `Ash.Unlock` and `Ash.Lock <level>` change the lock of the door in front of the player; unlocking plays "Open Lock".
- **Traps:** the trap spell is kept and logged when the door is opened. It is not cast yet (no magic).
- **Containers:** their locks are decoded but not imported yet, since containers can't be used yet.

**Checked**, in the Census and Excise Office's "chargen door hall" (lock 100, which a chargen script opens in the original):
- E reports it locked;
- `Ash.Unlock` unlocks it;
- it swings away from the player in the hall and closes again.

**Arrival on the floor:** on arrival the pawn is swept down from 50 cm above the arrival point, up to 4 m, and stood on the first floor it finds. Before this it was placed 100 cm above the stored point, and stored points sit at varying heights. Outside the Seyda Neen lighthouse the stored point is 2.1 m above the ground, so the player used to drop about 2 m on arrival (reported in play).

**Interior start:** the player start of an interior level comes from a door that leads into it. Markers with DODT are skipped: the Census Office's PrisonMarker points outside its rooms, so a start there fell through the world.

**Not yet:**
- picking locks, keys and spells (above); casting traps;
- the close sound of load doors;
- a loading screen for slow loads;
- travel within one level (some doors lead to the same cell);
- interiors that behave like exteriors.

### 9.5 Player

`AAshPlayerCharacter` (runtime module `AshRuntime`) is the default pawn through `AAshGameMode`, which `Config/DefaultEngine.ini` sets as the global default game mode.

**Character:**
- Capsule 34 × 90 cm (about 1.8 m tall), eyes 75 cm above its centre.
- Walk 220 cm/s (close to NPC walking), run 520 cm/s.
- Jump 450 cm/s, step height 45 cm, walkable slopes up to 50°.
- These are remaster values, not the original's speed formulas (I).

**Controls** (keys bound directly, no project input mappings yet):

| Key | Action |
|---|---|
| Mouse | Look |
| W A S D | Move |
| Shift | Run (hold) |
| Space | Jump |
| E | Use what is in front: door, person, item, container (§9.4, §10.7); rise while flying or swimming |
| Q | Descend while flying |
| F10 | Toggle flying with no collision (development) |
| I or Tab | Inventory (§10.7); not before the opening gives it in a new game |
| J | Journal |

**Swimming** (remaster rules, I):
- The water level is the top of the level's water plane, which the importer tags `AshWater`:
  - exteriors: the sea, at −10 units;
  - interiors with the water flag (DATA 0x2): the stored height, on a plane covering the references' area plus 15 m.
- Swimming starts when the capsule centre is 45 cm below the surface (water about chest high) and ends above 25 cm.
- Swim speed is 200 cm/s, 300 with Shift. W swims where the camera looks, so looking down dives. Space or E rises.
- Without input the player floats up, and holds at the surface in open water. They can rise out only with ground underfoot, so they wade out up a slope.
- Underwater the camera gets a teal colour gain (0.4, 0.68, 0.78) and 0.7 saturation.
- **Water collision fix:** the water plane uses the NoCollision profile. `SetCollisionEnabled` alone left the mesh's body setup blocking traces, so the player stood on the sea, and wander depth checks saw 0 depth. The player also turns the plane's collision off at runtime, for older levels.
- **Checked:**
  - Seyda Neen, by the dock: 3 m deep water; floats to the surface, swims ashore, wades out and is stopped by a dock piling; the underwater tint shows.
  - Nimawia Grotto (flags 0x3, water at 0): arrives 2.5 m underwater at the entrance.
- `Ash.Sea [minDepthCm]` moves the player above the nearest water at least that deep (default 400 cm; 10 m grid out to 300 m).

**Player sounds** (remaster rules, I): the importer writes `/Game/Morrowind/Sound/PlayerSounds` (`UAshSoundSet`) with every exterior or interior import, and the player loads it at start.

| Event | SOUN | When |
|---|---|---|
| Step | `FootBareLeft` / `FootBareRight` | Every 75 cm walking, 120 cm running; bare until the player has equipment |
| Wading step | `FootWaterLeft` / `FootWaterRight` | As a step, with the feet below the water surface |
| Swim stroke | `Swim Left` / `Swim Right` | Every 0.9 s while swimming and moving |
| Landing | `DefaultLand` | After falling faster than 300 cm/s |
| Splash | `DefaultLandWater` | Entering the water faster than 300 cm/s |

They play non-spatially (in the listener's head), at volume 0.45–0.7 and pitch 0.95–1.05. Checked with `-LogCmds="LogAshPlayer Verbose"`: walking 3 s gives 8 alternating steps; dropping into the sea gives the splash, then strokes.

**Test commands:**
- `Ash.Move <forward> <right> <seconds>` drives the character.
- `Ash.Where` logs its position and state.
- `Ash.Fly` toggles flying.
- `Ash.Near <label>` stands 3 m in front of the first actor whose label contains `label`, facing it, and stops its wandering; `Ash.Where` then also logs the distance to it.

**Checked in Seyda Neen:**
- Dropped from z = 900, it lands on the ground (z ≈ 297).
- `Ash.Move 1 0 4` covers 874 cm (218 cm/s).
- Walking sideways stops against a stone wall.

**Not yet:**
- a body in first person, and a third-person view;
- head bob; footsteps that change with the surface (wood, stone);
- swimming sounds, breath and drowning; swimming NPCs and creatures (slaughterfish are placed but do not move);
- underwater interiors such as Nimawia Grotto are near black: the cave ambient floor (§10) does not lift them enough under the tint.
- gamepad.

## 10. Lights and environment

**Point lights:**
- One per LIGH reference with LHDT, skipping negative lights. Off-by-default lights are hidden.
- Colour comes from LHDT. Attenuation radius = radius × scale.
- **Falloff:** gentle, non-inverse-square, across the whole radius (exponent `LightFalloffExponent` = 2), with unitless intensity `LightBrightness` = 1.5 (I, tuned visually). Inverse-square falloff left hot spots on walls next to candles.
- Stationary, no shadows.

**Exteriors:** sun and moon directional lights, sky atmosphere, real-time sky light, height fog and auto-exposure, driven by the game clock (§10.1). Weather (REGN/WTHR) is not implemented yet.

**Interiors** (`BuildInteriorEnvironment`, from the cell's AMBI, spec/esm.md §3):
- **Byte order:** AMBI colours are read as R, G, B, unused (I). The Census Office gives a dark red-brown ambient (55, 45, 45), warm sunlight (87, 58, 13) and blue-grey fog (39, 47, 56), which fits the room.
- **Ambient:** a sky light lit from a uniform 16 × 16 cubemap of the ambient colour (`Maps/Interiors/Ambient/<cell>_ambient`), intensity `InteriorAmbientScale` = 2. This plays the role of the original's flat ambient term.
- **Sunlight:** an unshadowed directional light in the AMBI sunlight colour, at `InteriorSunlightLux` = 0.5. The original lights interiors with an unshadowed directional light (I). Kept weak, so it tints rather than floods.
- **Fog:** height fog in the AMBI fog colour, density 0.002 × the stored density (guess; mapping not checked).
- **Exposure:** fixed (manual, exposure compensation `InteriorExposureBias` = 0.5 EV). Auto-exposure was the cause of the washed-out interiors: it brightened dark rooms until the lamp light saturated.
- **Readability floor (remaster rule):** ambient luminance after scaling is lifted to at least `InteriorMinAmbient` = 0.06, keeping the colour cast. Caves and tombs store ambients of 10–20 of 255 (Addamasartus (20, 20, 20), Andrano Ancestral Tomb (10, 10, 10)), which are near black once converted; the Census Office (55, 45, 45) is just below the floor and barely changes.
- **Defaults** without AMBI: ambient 0.05 grey, no sunlight, no fog.
- **Checked visually:** Census and Excise Office, Arrille's Tradehouse and the Imperial Prison Ship (dim, lamp-lit, readable); Addamasartus and Andrano Ancestral Tomb (dark but readable with the floor).
- **Not yet:**
  - "illumination" from magic effects;
  - cells that behave like exteriors (the 0x80 flag);
  - the 0x2 water flag's sea surface inside interiors.

**Loop sounds:** a light with a sound (LIGH SNAM, spec/esm.md §4.13) that starts on gets a looping `LoopSound` audio component, at the SOUN volume. Range guess (I): full volume within minRange × 50 cm, silent at maxRange × 100 cm (clamped to 5–50 m); "Fire" (2, 15) is heard to 15 m. Light sounds are only used as loops, so their waves are set to loop. Seyda Neen with its interiors has 45; `Ash.Sounds [radius]` lists the ones playing near the player (Addamasartus: 8 fires within 30 m).

### 10.1 Time of day (exteriors)

**Clock:** `UAshClockSubsystem` (game-instance subsystem, so it keeps running through doors).
- Starts at 9:00, ×30 (one real second is 30 game seconds). These are Morrowind.esm's `GameHour` and `TimeScale` globals (spec/esm.md §4.12); the exterior importer stores them on the level's `AshSky` actor, which sets the clock if no game time has passed yet.
- `Ash.Time <hour> [timescale]` sets it, `Ash.Time pause` / `resume` stops it, `Ash.Time` logs it.
- Checked: 12 s of play moves it 0.1 h; it keeps running from Seyda Neen into Indrele Rathryon's Shack.

**`AAshSky`** (one per exterior level, with the actors it drives: `Sun`, `Moon`, the sky light and `ExteriorPostProcess`). All values are remaster choices tuned by eye (I), editable on the actor:

| Setting | Value | Effect |
|---|---|---|
| Sunrise, sunset | 6:00, 18:00 | The sun's arc runs east (+X) → south (+Y) → west between them |
| Max sun elevation | 65° | At noon |
| Sun | 8 lux × daylight weight | Daylight weight = smoothstep of the sun's height, −0.12 to 0.15 |
| Moon | 0.25 lux, colour (0.62, 0.72, 1.0) | Opposite arc, 50° max, rising at sunset; atmosphere light index 1 |
| Sky light | 0.35 at night → 1.0 by day | Follows a wider twilight band (sun height −0.35 to 0.1), boosted up to ×2.5 just after sunset; recaptured every 0.1 h |
| Exposure bias | −2 EV at night → 0 | Same twilight band; without it, auto-exposure lifts night back to day brightness |

**Looked at** in Seyda Neen at 6, 6.5, 9, 12, 17.5, 18.3, 18.8, 21 and 1 h: pink dawn, long morning and evening shadows, warm late afternoon, a dim blue hour after sunset, moonlit night with lamps standing out.

**Not yet:**
- stars, and visible moons (weather, clouds and precipitation are in §10.2);
- stars, and the two moons Masser and Secunda as visible bodies with phases;
- NPC schedules by hour;
- exterior lamps that switch on at night (they are always on);
- the dusk blue hour is darker than full night and may want more light.

### 10.2 Weather (exteriors)

**Region:** the importer takes the region of the area's centre cell (CELL RGNN → REGN, spec/esm.md §8) and stores on `AshSky`:
- its weather chances;
- its ambient sounds with their chances;
- the weather loop sounds and the four thunder claps.

Seyda Neen is in the Bitter Coast Region: clear 10, cloudy 60, foggy 10, rain 10, thunder 10.

**Changes** (remaster rules, I):
- On loading, a weather is rolled from the chances.
- A new one is rolled every 20 game hours (`WeatherChangeHours`) and blended in over 1 game hour (`WeatherBlendHours`).
- `Ash.Weather [name|index] [now]` shows or sets it.

**Looks** (tuned by eye on Seyda Neen at noon, I): each weather scales the sun and moon (`Sun`) and the sky light (`Sky`), adds an exposure offset, and sets the height fog's density and inscattering colour. The fog colour dims at night with the twilight band.

| Weather | Sun | Sky | Fog | Fog colour | Exposure | Loop |
|---|---|---|---|---|---|---|
| Clear | 1 | 1 | 0.02 | blue-grey | 0 | — |
| Cloudy | 0.6 | 0.9 | 0.03 | grey | 0 | — |
| Foggy | 0.35 | 0.85 | 0.25 | light grey | 0 | — |
| Overcast | 0.25 | 0.75 | 0.06 | grey | −0.3 | — |
| Rain | 0.15 | 0.6 | 0.09 | dark grey-blue | −0.5 | `Rain` |
| Thunder | 0.08 | 0.5 | 0.11 | darker | −0.7 | `rain heavy`, claps (`Thunder0`–`3`) every 8–25 s with a lightning flash |
| Ash | 0.3 | 0.6 | 0.3 | brown | −0.3 | `Ashstorm` |
| Blight | 0.3 | 0.6 | 0.3 | red-brown | −0.3 | `Ashstorm` (no blight sound exists) |
| Snow | 0.35 | 0.9 | 0.12 | white | 0 | — |
| Blizzard | 0.15 | 0.8 | 0.4 | white | 0 | `Ashstorm` |

**Clouds:** each exterior has a volumetric cloud layer with the engine's default material (`m_SimpleVolumetricCloud_Inst`). `AAshSky` gives it a dynamic instance and sets `Cloud_GlobalCoverage` and `StormClouds` from the blend.

| | Clear | Cloudy | Foggy | Overcast | Rain | Thunder | Ash, Blight | Snow | Blizzard |
|---|---|---|---|---|---|---|---|---|---|
| Coverage | −0.4 | 0.05 | 0.1 | 0.45 | 0.5 | 0.6 | 0.3 | 0.45 | 0.6 |
| Storm | 0 | 0 | 0 | 0 | 0.4 | 1 | 0 | 0 | 0.5 |

`Ash.MatParams <material path>` lists a material's parameters; it is how these names were found.

**Precipitation** (remaster presentation, I): instanced meshes in a 10 m cylinder around the camera (`PrecipitationRadius`), moved on the CPU every frame, using the unlit translucent master `M_AshPrecipitation` (Color, Brightness, Opacity).
- **Landing:** each drop traces straight down when it respawns, and is respawned at the top when it reaches that surface. So rain stops at roofs and under porches, and does not sink into the ground.
- **Wind:** drops blown out of the cylinder respawn anywhere in it at any height, so slow windblown ash still fills the view.
- **Night:** brightness follows the twilight band.

| Kind | Weathers | Count | Mesh, size | Fall, drift (cm/s) | Colour, opacity |
|---|---|---|---|---|---|
| Rain | Rain, Thunder | 2,500, 4,500 | cube 0.4 × 0.4 × 45 cm | 950, (80, 30) | grey-blue, 0.12 |
| Ash | Ash, Blight | 4,000 | sphere 3 cm | 110, (420, 180) | dark brown (blight red-brown), 0.65 |
| Snow | Snow, Blizzard | 3,500, 5,000 | sphere 4 cm, swaying | 90, (60, 25) / (500, 200) | white, 0.9 |

**Checked** in Seyda Neen at noon for every weather; the screenshots are tuned from those.
- Fixed on the way: ash first spawned only above the view, because blown-out flakes respawned at the top. The landing trace followed the wind diagonally and hit hillsides above the flake.
- Frame cost has not been measured yet.

**Weather sounds:**
- Loops are non-spatial, at 0.8 × the weather's share of the blend. They are created 2 s after the level starts, once the audio device exists. Checked: thunder → clear takes heavy rain from 0.8 to 0.4 halfway, then to 0.
- Region sounds: every 15–45 s, each region sound's chance is rolled in a random order and the first hit plays at volume 0.5 (Bitter Coast: calm wind, wind in the trees).

**Not yet:**
- splashes and ripples where rain lands, and rain on the camera;
- cloud shadows, and moving the clouds with the wind;
- measuring the frame cost of the precipitation (CPU) and the clouds (GPU);
- wet surfaces;
- the original's weather transition and timing values (Morrowind.ini, not read);
- weather in block levels that span several regions (only the centre cell's region is used; the streamed world, §10.3, follows the player's cell);
- dimming the weather loops indoors (interiors have no `AshSky`, so no weather sound plays there; that matches the original for most interiors).

### 10.3 Streamed world

`-World=minX,minY,maxX,maxY` writes the exterior as one level per cell, streamed in and out around the player, instead of one block level.

**Levels:**
- **Cells:** `Maps/World/Cells/Cell_<x>_<y>` (`m` for minus), one per cell that has land or references. Each holds the cell's terrain and references; actors rest on the ground using that cell and its eight neighbours. Cells outside the range keep whatever an earlier import wrote, so the world can be imported in pieces. Levels are saved every 16 cells to bound memory.
- **Persistent:** `Maps/World/World` holds the sky (§10.1–10.2), the sea, a start point in the middle of the range, and `AAshWorldStreamer`.

**Streaming** (`AAshWorldStreamer`, runtime):
- **Radius:** cells within `LoadRadius` (2, so 5 × 5 cells, about 540 m across) of the player's cell are loaded with `ULevelStreamingDynamic`. Cells beyond `UnloadRadius` (3) are unloaded. The gap stops a cell flickering at a border.
- **Blocking:** at start, and on arrival through a door, the player's cell and its neighbours load blocking before the player is placed, so there is ground underfoot. A teleport or outrunning the stream into a cell that is not visible also blocks.
- **Sea:** one movable plane, 200 × 200 cells, follows the player. It is snapped to its 1024-unit texture repeat so it doesn't appear to slide.
- **Regions:** every REGN is stored on `AAshSky::Regions`, and the region of every exterior cell on the streamer. Entering a cell of another region calls `AAshSky::SetRegion`, which rolls that region's weather and blends to it over the usual hour. This replaces "centre cell's region only".
- **Doors:** a door to an exterior opens `Maps/World/World` when its destination cell has been imported there, and otherwise falls back to the `Exterior_*` block levels.
- **Weather through interiors:** on leaving an exterior the sky stores its weather in `UAshClockSubsystem`. The next exterior in the same region carries it on, advanced by the game hours spent away, so the weather does not re-roll at every door (as in the original).
- **During a door arrival** the streamer does nothing until the player has been moved, so it never loads around the persistent level's start point.
- **Commands:** `Ash.Cells` lists the loaded cells.

**Whole map:** `-World=-29,-19,23,28 -WithInteriors` imports every exterior cell of the three masters, with every interior reachable through doors.
- **Size:** 1,559 cells in 290 s and 1,212 interiors; 9 min 56 s in all, 3.1 GB, no failed meshes.
- **Warnings:** the golden saint animation `r\xgolden saint.kf` is not in the archives, two land textures are missing, and some creature meshes have duplicate node names.
- **Not reached through doors:** Mournhold and other cells reached only by script or teleport. They need `-Interior=`.
- **Checked in game:** Vivec, Red Mountain, Sadrith Mora and Solstheim load in 0.8–2 s with the right region (Ascadian Isles, Red Mountain, Azura's Coast, Isinfier Plains). The first visit to Solstheim took 9.4 s while its meshes compiled.

**Distant land** (remaster presentation, I; `BuildDistantLand`). The persistent level holds a low-detail copy of every land cell of the three masters, whatever the import range (34 chunks).
- **Mesh:** every 4th height vertex (17 × 17 per cell), in chunks of 8 × 8 cells (`Terrain/Distant/SM_Distant_<x>_<y>`), no collision and no shadows.
- **Colour:** per vertex, the average colour of the four land texture tiles meeting there (`LandAverage`, from the texture array) times VCLR.
- **Borders:** normals come from central differences, and tiles are looked up across cell borders. Per-cell normals and clamped tiles drew a faint grid of cell borders.
- **Tint:** 0.7, so it sits closer to the textured terrain. Most of the paleness at 5–20 km is the sky atmosphere's haze.
- **Material:** `M_AshDistantLand` is masked. `AAshWorldStreamer::UpdateDistantClip` cuts it away over the largest square of visible cells around the player (`ClipCenter`, `ClipHalf`), so real and distant terrain never overlap, and a cell still loading shows distant land rather than a hole.

`land_edges_match` (AshFormats test) checks that neighbouring LAND records agree along every shared edge (1,247 pairs, 0 mismatched) and that sea cells have no edge ridges.

**Distant statics** (remaster presentation, I; `BuildDistantStatics`).
- **What:** every exterior static whose mesh bounds radius × reference scale is at least 4 m (`DistantStaticRadius`): 58,919 of 119,122 static references, 690 meshes.
- **How:** one hierarchical instanced component per mesh in the persistent level, full-detail meshes, no collision and no shadows. The streamer keeps a cell → instances table (`DistantCells`). When a cell's real level becomes visible its instances are scaled to zero, and restored when it unloads.
- **Cost:** about 13 s of import; the frame rate stays about 150 fps at 960 × 540 looking over the whole island.
- **Not yet:** lower-detail meshes (the original NIFs have no LODs), and trees and flora are not marked out from buildings.

**Water** (`M_AshWater`, `MI_Water`; remaster presentation, I).
- **Depth:** the depth of water under each pixel (scene depth − pixel depth) blends from a shallow green-blue (opacity 0.35) to a deep blue (opacity 0.95) over `DeepDepth` 900 cm and `OpaqueDepth` 500 cm. Shallows show the bottom; deep sea, and sea with no LAND record under it (large parts of the open sea), reads as deep water.
- **Detail:** the original `water00` texture adds a little detail.
- **Lighting:** translucent, lit per pixel, two-sided for swimming.
- **Fog per pixel:** required. Translucency is fogged per vertex by default, and the sea is one quad with corners 10 km away, so the whole sea came out white.
- **Sea plane:** 200 cells across, following the player, so it meets the horizon.

**Not yet:**
- keeping changes to a cell (opened doors, moved actors) when it unloads (PLAN.md M8);
- actors that walk out of a loaded cell.

**Checked:** 25 cells round Seyda Neen import in 16 s (7 MB). In game:
- the 25 cells load blocking in 1.5 s and the player stands on the ground;
- flying two cells north unloads the far row and loads nothing beyond the imported range;
- the region is Bitter Coast.

Seyda Neen to Balmora (-5,-11 to 1,-1): 77 cells in 34 s, plus 123 interiors through doors (`-WithInteriors=1`), 1 min 45 s in all. Checked in game:
- the sea at the Seyda Neen dock and the river in Balmora;
- teleporting to Balmora switches the region to West Gash;
- the Guild of Mages door goes in and back out to the streamed world, standing on the floor both ways;
- a thunderstorm forced before going in is still there on coming out.

### 10.4 References for scripts

**Reference component.** Scripts address objects by id (`fargoth->Disable`), so placed references carry a `UAshReferenceComponent`.
- **Which references:** every NPC, creature, door, container, activator, item and light, and every static with a script or the persistent flag. Seyda Neen's 12 cells and their interiors have 1,957 of these, 146 with a script.
- **Fields:** base id (lower case), script, cell (interior name or `x,y`), FRMR ref number and the persistent flag.
- **Several actors per reference:** a light's mesh and its point light share one id.

**Registries.**
- `UAshReferenceSubsystem` (per world) finds every loaded reference with a base id.
- `UAshReferenceState` (per game) remembers the disabled flag by `cell#refnum#id` and reapplies it when a cell loads again. M8 adds the other saved state.

**Disable.** Hides the actor, turns off its collision and stops its behaviour components from ticking: wandering, door swing and sounds.

**BeginPlay of early cells.** The cells loaded while the world was beginning play (the blocking first load) had their actors initialised but never begun. Nothing noticed, because wander and door components only tick. The streamer now starts any actor of a visible cell that has not begun play.

**Test commands.**
- `Ash.Refs <id>`, `Ash.Enable <id>`, `Ash.Disable <id>`.
- `Ash.Message <text_with_underscores> [buttons…]` and `Ash.Button <n>` drive the message boxes (`UAshMessageSubsystem`).
- `Ash.Shot <s> <file> ui` keeps the interface in the screenshot.

**Checked in game:**
- Fargoth is found with his script `localstate`.
- Disable removes him and Enable brings him back.
- A three-button box queues, shows the cursor and reports button 2 through GetButtonPressed.

### 10.5 Scripts in game

`UAshScriptSubsystem` (AshRuntime, one per game) runs the original scripts through the portable VM (`spec/script-runtime.md`).
- **Start-up:** reads the three masters for script sources and globals, in 0.2 s: 1,207 scripts, 143 globals, 261 scripts that mention OnActivate.
- **Every frame:** runs the global scripts, then the script of every enabled reference in the loaded levels.
- **Kept across levels:** reference locals (by reference key), globals, the journal and global script instances. GameHour, DaysPassed and TimeScale are the clock's.
- **Activation:** a reference in reach whose script mentions OnActivate takes the activation. Its script sees OnActivate = 1 on the next frame and decides, usually with `Activate`, which runs the door's default activation (locked message, swing or travel).

**Implemented functions:**

| Group | Functions |
|---|---|
| UI | MessageBox (with buttons), GetButtonPressed, MenuMode |
| References | Enable, Disable, GetDisabled |
| Activation | OnActivate, Activate |
| Locks | Lock, Unlock, GetLocked (doors) |
| Journal | Journal, SetJournalIndex, GetJournalIndex |
| Cells | GetPCCell (name prefix), CellChanged |
| Position | GetDistance, GetPos, SetPos |

Every other function returns 0 and is logged once; `Ash.Scripts` lists counts. Stub results can drive scripts wrong. For example, `hisin_deep_raed` writes a journal entry because GetSpell returns 0. The other families come with their milestones (spec §5).

**Checked in game:**
- **Seyda Neen:** 88,201 object runs in 8 s, about 200 fps, no while caps.
- **Census and Excise Office:** its scripts run every frame. Leaving through the exit door, the character-creation script's own message box appears in Seyda Neen ("You now have a map menu…").

**Commands:** `Ash.Scripts [on|off]`, `Ash.StartScript <id>`, `Ash.Global <name> [value]`.

**Fix:** the interior start skipped marker models only by base type. PrisonMarker is a DOOR with a marker model, and it put the Census Office start outside the rooms, so the player fell. Doors with `marker_` models are now skipped.

### 10.6 Dialogue in game

`UAshDialogueSubsystem` runs conversations with `ash::dialogue::Session` (spec/dialogue.md §9). The window is `SAshDialogueWindow`.
- **Opening:** activating an NPC whose script doesn't handle OnActivate opens a conversation. So do a script's `Activate` on an NPC and `ForceGreeting`.
- **Greeting and topics:** the greeting comes from Greeting 0–9, first match. Links in the lines add topics; the topic list is the known topics the speaker can answer.
- **Result scripts:** they run through the VM against the speaker's locals.
  - Choice shows buttons and asks the same topic again with Choice = n.
  - Goodbye leaves only the Goodbye button.
  - AddTopic, ModDisposition, SetDisposition and GetDisposition are handled.
- **Journal:** the `Journal` function adds the entry's text (`Ash.Journal` lists them) and shows "Your journal has been updated."
- **Speaker:** the NPC record's race, class, faction, rank (NPDT), disposition and level; spells (NPCS) answer GetSpell, AddSpell and RemoveSpell.
- **Player:** a default sheet (`FAshPlayerSheet`) until character creation. Factions, inventory and deaths read as none.

**Checked in game:**
- Fargoth greets from Greeting 5 with a `ring` link.
- Asking about the ring gives his line and writes the MS_FargothRing journal entry through his result script.
- The two answer choices appear.
- Activating Fargoth with the activate key opens the conversation; answering choice 1 gives his "Darn. Well if you see it" line.

**Journal window (J):** two pages. Journal lists every entry under its in-game date, counted from 16 Last Seed (Day 1). Quests groups entries by quest name (from the quest-name entries in the data), active quests first, then finished ones. J, Escape or Close shuts it; Tab switches pages.

**Activation by script:** a script takes over activation only if it uses the OnActivate function as a whole word; message text such as `^ActionActivate` does not count (this had handed the Census Office captain to his message script, so he could not be talked to). Message boxes replace `^ActionActivate`, `^ActionJournal` and similar with the bound key (E, J).

**Opening sequence status:** Sellus Gravius greets with "Who are you? Where are your papers?". The rest of the Census Office needs voice lines (`Say`, `SayDone`), item counts (M3: the papers, Fargoth's ring in the barrel) and the character-creation menus (M4).

**Starting topics:** a new player knows only topics learned from links. The general topics ("latest rumors", "little advice", "my trade" and so on) are added by the Census Office captain's result script at the end of character creation (O, Morrowind.esm), so nothing seeds them here.

**Commands:** `Ash.Talk <id>`, `Ash.Ask <topic>`, `Ash.Choose <n>`, `Ash.Goodbye`, `Ash.Journal` (log), `Ash.JournalWindow [quests]`, `Ash.Face <id> [cm]` (stand in front of a reference).

**Not yet:**
- Persuasion and services. Spoken greetings and idle chatter (the Voice topics: Hello, Idle) when the player comes near.

### 10.7 Items

**Library (`Source/AshFormats`).**

- **Decoding (spec/esm.md §4.16–4.17):** every item record now carries `BaseObject::item` (weight, value, enchantment ID, enchantment capacity, maximum condition, uses, quality) plus type data: `weapon` (WPDT), `wearable` (now with `armorRating`), `book` (scroll flag, skill, TEXT), `potion` (effects), `ingredient`, `apparatusType`, `misc` (key flag), `container` (capacity, organic/respawn flags, NPCO contents). ENCH and SPEL are merged into `WorldDatabase::enchantments()` / `spells()`. Lookups: `findItem`, `findEnchantment`, `findSpell`. Existing fields (`wearable` type, weight and parts, `light`, `actor`, `leveled`) are unchanged.
- **Runtime (`ash/items/Items.h`):** `Inventory` (stacks by lower-cased ID with optional condition, charge, owner and soul; gold piles fold into `Gold_001` coins; total weight and value), `Rng` (seeded splitmix64, identical on every platform), `pickLeveled` / `resolveEntry` (leveled lists with chance none, "all levels", "each item" and nesting; spec §4.6) and `buildInventory` (initial contents of a CONT, NPC_ or CREA from NPCO, leveled entries resolved, negative counts marked `restocks`).
- **Inspect:** `esmdump items <esm> WEAP [filter]` (also ARMO CLOT MISC BOOK ALCH INGR APPA LOCK PROB REPA LIGH CONT LEVI LEVC ENCH SPEL); `esmdump layout <esm> WEAP,ARMO` for subrecord sizes.
- **Tests:** `items_*` in `tests/test_items.cpp` (synthetic plugin plus the three masters).

**In game (`AshInventory.h/.cpp`, `AshInventoryWindow.h/.cpp`).** `UAshInventorySubsystem` (game instance) holds the player's inventory and every holder's contents, keyed by reference key, so they outlive cell levels.

- **Holders' contents** are built on first use from the record (`buildInventory`). The leveled rolls use a seed from the CRC of the reference key, so a container rolls the same way each run until saves exist (M8). `PlayerLevel` is 1 until M4/M5 track it.
- **Activation (spec/script-runtime.md §3):** E on a carriable item picks it up. Carriable means the item types of `isItemType`; a light only with LHDT flag 0x2, "can carry" (I). E on a container opens the container window.
  - When the reference has a script that handles OnActivate, the script is run first. Its `Activate` call then does the same thing. This is how `CharGenDagger` and `CharGenStatsSheet` work.
  - `FindActivationTarget` now also returns items and containers without scripts.
- **Picked-up references are disabled for good.** A scripted one is marked carried:
  - its script keeps running while its reference is loaded;
  - the engine sets the script's `OnPCAdd` local to 1 on pick-up (I: public scripting knowledge);
  - script `Enable` leaves it out of the world.
  - Not yet: carried scripts stop when their cell unloads (needs per-reference state, M8).
- **Books and scrolls:**
  - E opens them for reading: the BOOK TEXT on a paper-coloured panel, with Take (only for one in the world) and Close. Take or E picks it up.
  - The markup becomes plain text. `<BR>` breaks a line and `<P>` or `<DIV>` starts a paragraph. A line break in the source shows too, except right after such a tag (O: the release papers rely on it). Other tags are dropped.
  - `%PCName`, `%PCRace` and `%PCClass` are filled in.
  - Not yet: images, fonts, alignment, skill books raising skills, and reading from the inventory.
- **Script functions:** `AddItem`, `RemoveItem` and `GetItemCount`, on the player or on any loaded reference (`"crate"->AddItem ...`). Dialogue item conditions (INFO SCVR type `I`) read the player's inventory.
- **Window (I, remaster presentation):**
  - I or Tab opens the inventory: rows of name, quantity, weight and value, sorted by name, with gold and total weight in the footer.
  - With a container, its pane is on the left. Clicking a row moves the whole stack (state kept). Take All (or E) takes everything and closes.
  - I, Tab or Escape closes it.
- **Crosshair label:** the name of what the player looks at, refreshed ten times a second:
  - items show weight and value, gold piles show "N Gold";
  - doors show "Door to <cell>".
- **Dev commands:**

  | Command | What it does |
  |---|---|
  | `Ash.Inventory` | Opens the inventory. |
  | `Ash.Give <id> [n]` | Adds items to the player. |
  | `Ash.Open <id>` | Opens a loaded container. |
  | `Ash.TakeAll` | Takes everything from the open container. |
  | `Ash.Use <id>` | Activates a loaded reference by id, as E would. If every copy is disabled, it enables one first, for tests. |
  | `Ash.Local <id> <var> [value]` | Reads or sets a script local. |

  `Ash.Refs`, `Ash.Enable` and `Ash.Disable` now take ids with spaces.
- **Checked in game:**
  - The ring barrel in the Census Office yard (`chargen barrel fatigue`) holds the Engraved Ring of Healing plus one roll of `random_pos`. Take All moves both to the player.
  - The `chargen dagger` is taken through its script.
  - Release Identification (`chargen statssheet`): the clerk's script `CharGenClassNPC` hides it every frame until character creation sets its state, so the test sets it with `Ash.Local chargen class state -1` (M4 does that for real). Picking it up then plays its two tutorial messages through `OnPCAdd`. The captain greets with "First, let me take your identification papers" and his result script removes them (`RemoveItem`).

**Not yet:**

- dropping items;
- equipping from the inventory (the importer still dresses NPCs from NPCO directly, §8);
- value scaling by condition;
- barter and merchants' restocking;
- ownership and stealing;
- encumbrance limits;
- saving inventories (M8).

### 10.8 Voices and the loading screen

**Voice import (`-Voices`).** The commandlet imports every voice file that something names:
- the SNAM of every dialogue line (the three masters merged), and
- the first argument of every `Say` in the scripts.

Scripts name `.wav` where the install has `.mp3` (O: every Say in the masters), so a missing `.wav` falls back to the `.mp3`. Unreal's own importer reads MP3. Each file goes to `/Game/Morrowind/Sound/<path without extension, lower case, other characters as _>`, e.g. `vo\Misc\CharGen Class1.wav` → `/Game/Morrowind/Sound/vo/misc/chargen_class1`. `AshVoiceRelative` (AshVoice.h) holds that rule for both sides. Files already imported are skipped, so the pass can be re-run.

**Playing (`UAshVoiceSubsystem`).**
- `Say <file>, <text>` plays the file at the speaker (attached, 3D) and shows the text as a message line.
- `SayDone` is true once the speaker's last line has finished.
- A dialogue line with a voice file plays it when shown (no subtitle: the window shows the text).
- A line whose file was not imported is silent but still takes about 15 characters a second (at least 1.5 s), so scripts that wait on `SayDone` (the Census Office) keep moving.

**Health, magicka, fatigue (until M5).** `GetHealth`, `GetMagicka` and `GetFatigue` return the record's stored values (52-byte NPDT), else 50 + 5 × level; never 0, because scripts read 0 health as dead (the Census Office class officer's script returned early, O). Checked in game: standing next to him plays his recorded line, and his script continues on SayDone to the birthsign line.

**Loading screen (`SAshLoadingScreen`).** Door travel names the destination cell; on the next map load the engine's movie player shows it on its own thread: the cell name and a spinner on a dark background, for at least 0.4 s. An exterior destination shows "Vvardenfell". The engine turns the movie player off inside the editor, so it shows only in `-game` runs (launch-test). The fade in after arrival covers the streaming of the cells around the player.

### 10.9 Character (portable library)

**Library (`Source/AshFormats`, `ash/character/Character.h`).** The data for character creation (M4).

- **Decoding (spec/esm.md §4.5, §4.15, §4.18, §4.19):** `RaceData` gains `description`, `skillBonuses`, `attributes[8][2]` (male, female) and `spells`; `ClassData` gains `majorSkills()` / `minorSkills()`; new `BirthsignData` (`WorldDatabase::birthsigns()`, `findBirthsign`) and `SkillData` (`WorldDatabase::skills()`, 27 by index).
- **Names:** `attributeName`, `skillName`, `specializationName` (English; skill and attribute names equal the GMST `sSkill*` / `sAttribute*` strings, V).
- **Menus:** `playableRaces` (10), `playableClasses` (21), `birthsigns` (13), sorted by display name.
- **`makeCharacter(db, name, race, female, class, birthsign)`**, with the original's starting numbers since quests and dialogue test them:
  - attributes: the race's base for the sex, +10 for each of the class's two favoured attributes;
  - skills: 5, minor 15, major 30, +5 if the skill is of the class specialization, + race bonus (I);
  - spells: race and birthsign NPCS, lower-cased, no duplicates (start spells with SPDT flag 0x2 are not added yet);
  - health (Strength + Endurance) / 2, fatigue Strength + Willpower + Agility + Endurance, magicka Intelligence × (`fPCbaseMagickaMult` (1.0) + Fortify Maximum Magicka (effect 84) ability magnitudes / 10) (I). High Elf + Atronach gives 4.5 × Intelligence.
  - Attributes are base values: ability effects such as The Lady's Fortify Personality/Endurance are not folded in (the runtime applies them as active effects).
  - Unknown IDs leave that part empty; never crashes.
- **`recompute`:** derived maxima from the current attributes and spells; above level 1, health adds `fLevelUpHealthEndMult` × Endurance per level (I; exact only if Endurance has not changed since the level-ups).
- **Inspect:** `esmdump character <esm>...` (races, classes, birthsigns, skills, a sample Dark Elf Warrior under The Lady).
- **Tests:** `character_*` in `tests/test_character.cpp` (names, unknown IDs, the three masters, three hand-checked characters).

### 10.10 Character creation in game

The pieces are `AshCharacter.h/.cpp` and `AshChargenWindow.h/.cpp`.

**The character subsystem.** `UAshCharacterSubsystem` (game instance) keeps the choices and the `ash::character::Character` built from them (§10.9). The defaults are Outlander, a male Dark Elf Warrior with no birthsign. Each change rebuilds the character and the dialogue's player sheet: name, race and class names, sex, attributes, skills, health, magicka and fatigue. So `%PCName` and the Pc* conditions follow the menus.

**The menus** (remaster presentation, I):

- **Name:** a text box.
- **Race:** a list, Male/Female, and details: description, attributes for the chosen sex, skill bonuses, specials.
- **Class:** the 21 playable classes. Details: specialization, favoured attributes, major and minor skills.
- **Birthsign:** a list with the description and specials.
- **Review:** the whole sheet. Buttons reopen Name, Race, Class or Birthsign and come back to the review.

Enter accepts, and Up/Down moves through the list. Not yet: the class questionnaire, custom classes, and head and hair choice.

**Scripts:**

- `EnableNameMenu`, `EnableRaceMenu`, `EnableClassMenu`, `EnableBirthMenu` and `EnableStatReviewMenu` open the menus.
- `MenuMode` is true while any menu is open: a message box, dialogue, the journal, the inventory or a character-creation menu. The opening scripts wait on it.
- The player switches, held in `FControls`:
  - `Enable/DisablePlayerControls`: walking and E.
  - `...Jumping`, `...Fighting`, `...Magic`, `...ViewSwitch`.
  - `EnableInventoryMenu`, `EnableMagicMenu`, `EnableMapMenu`, `EnableStatsMenu` and `EnableRest`.
- `GetRace` checks the player's chosen race or an NPC's RNAM.

**New game:**

- Loading `imperial_prison_ship` calls `BeginNewGame` (`.\launch-test imperial_prison_ship`). The menus, jumping, fighting and magic start off, and the opening scripts unlock them (I).
- The importer puts that cell's player start about a metre in front of Jiub (`chargen name`), facing him (I).

**AI packages** (`UAshWanderComponent`, for scripts):

- `AIWander range`: 0 stands still.
- `AITravel x y z`.
- `AIEscort target hours x y z`: waits while the escorted is more than 6 m away.
- `AIFollow target hours`: 1 game hour = 120 s (I).
- `GetAIPackageDone` and `GetCurrentAIPackage` (0 wander, 1 travel, 2 escort, 3 follow, I).
- Walking is in a straight line; there is no pathfinding yet. Each package switches the component's tick back on.
- An actor blocked for 3 s slips through the obstacle.
- An actor arriving more than 1 m above or below its destination (another deck) settles on the destination's floor.

**Movement and sound from scripts:**

- `Rotate`, `Move` and `MoveWorld` act each frame, and `SetAtStart` returns to the first transform. The prison ship and boats bob this way.
- Sound effects by SOUN id: `PlaySound[VP]`, `PlaySound3D[VP]`, `PlayLoopSound3D[VP]`, `StopSound` and `GetSoundPlaying`.
  - The `-Voices` pass imports the files that scripts name, under the voice asset scheme (§10.8). That is 75 files in the masters.

**Key names** in message boxes now cover every `^Action` name the masters use. ReadyItem is F, ReadyMagic R and RestMenu T. Flying moved to F10.

**Dev commands:**

| Command | What it does |
|---|---|
| `Ash.Chargen <name\|race\|class\|birthsign\|review>` | Opens a menu. |
| `Ash.ChargenPick <row>` | Picks a row. |
| `Ash.ChargenOk [name]` | Presses OK. |
| `Ash.Pc` | Logs the sheet. |
| `Ash.NewGame` | Starts the new-game state. |
| `Ash.Use <id>` | Now opens doors too. |

**The opening, checked end to end in game** (the test drives it with Ash.Goto, Ash.Use, Ash.ChargenOk and Ash.Button; a player walks it):

- Jiub wakes the player ("…What's your name?"), the name menu opens, and he carries on.
- The guard comes down to the player ("This is where you get off…") and the movement tutorial plays with the real keys. He escorts the player to the ladder, and the hatch tutorial and "Get yourself up on deck" follow.
- The hatch leads onto the boat in the rain.
- At the dock the guard stops the player, the race menu opens, and he leads off to the office.
- In the office the clerk ("Ahh yes, we've been expecting you…") opens the class menu, then the birthsign menu, then the review, and the game gives the Stats Menu.
- The player reads and takes the release papers. The Inventory Menu, fighting and magic arrive (OnPCAdd), and the door guard unlocks the hall.
- The captain takes the papers. Asked about "duties", he gives the package and directions for Caius Cosades and 87 gold, and starts the journal entry `A1_1_FindSpymaster`.
- The exit door (`CharGenDoorExitCaptain`) unlocks the remaining menus and leads out to "Press J to use your journal… Good luck."
- Also added along the way: `GetStandingPC` (a trace below the player). `SetHello`, `ModHello`, `EnableVanityMode`, `DontSaveObject` and `OnDeath` are placeholders until AI greetings, saves and combat.

### 10.11 Combat and crime rules (portable library)

**Library (`Source/AshFormats`, `ash/combat/Combat.h`, `ash/combat/Crime.h`).** The rules for M5; formulas in spec/rules.md.

- **Decoding (spec/esm.md §4.1.2, §4.2.1):** `ActorData::ai` (`AiSettings`: hello, fight, flee, alarm, services from AIDT) for NPC_ and CREA; `ActorData::creature` (`CreatureStats`, the 96-byte CREA NPDT: type, level, attributes, health/magicka/fatigue, soul, combat/magic/stealth, three attacks, gold). `NpcStats` already decodes both NPC_ NPDT forms.
- **`statsFor(db, actor)` / `statsFor(db, pc)`:** one `Stats` for NPCs (stored or autocalculated from race, class and level), creatures (skills from combat/magic/stealth) and the player.
- **Hits:** `meleeHit` (always connects; weapon range × Strength × skill × fatigue; hand-to-hand hits fatigue first; creatures use their attacks), `rangedHit` (launcher + ammunition), `applyHit` (armour, fatigue, knockdown).
- **Armour:** `armorSkill` (light/medium/heavy from the GMST weight classes), `armorRating` (coverage-weighted pieces scaled by skill, Unarmored for empty slots), `applyArmor` (`d × max(d / (d + r), 0.25)`).
- **Fatigue:** `swingFatigueCost`, `runFatiguePerSecond`, `jumpFatigueCost`, `fatigueRegenPerSecond`.
- **Weapons:** `weaponSkill`, `isTwoHanded` (bows and crossbows too), `isRanged`.
- **Skill use:** `useSkill` with `skillUseValue` / `skillProgressNeeded`; `Character` gains `skillProgress[27]` and `levelProgress`. Level-ups are not done yet.
- **Crime:** `bounty` (GMST `iCrimeTresspass` 5, `iCrimePickPocket` 25, `iCrimeAttack` 40, `iCrimeKilling` 1000, theft = value), `fine` (= bounty), `jailDays` (⌈bounty / 100⌉), `witnessReports` (NPC alarm ≥ 50).
- **Balance (tests):** a starting Dark Elf Warrior kills a mudcrab with an iron dagger in 5–6 hits; an Imperial Guard with a silver longsword kills that player in 2–3.
- **Inspect:** `esmdump combat <esm>... [actor id]` (GMSTs, then Stats and sample hits; default the mudcrab, `imperial guard` and Fargoth).
- **Tests:** `combat_*` in `tests/test_combat.cpp` (synthetic rules, decoding survey, stats, balance, armour classes, skill use, crime).

### 10.12 Combat and crime in game

The pieces are `AshCombat.h/.cpp` (the player, hits, the HUD, crime) and `AshCombatComponent.h/.cpp` (NPCs and creatures). The numbers come from `ash::combat` (§10.11, spec/rules.md).

**Import:**
- Each skeleton gets more clips: `RunForward`, `Hit1`, `Death1`, `Knockdown`, the combat idles (`Idle1h`, `Idlehh`, `Idle2c`) and the attacks.
  - Creatures: `Attack1`–`Attack3`.
  - Humanoids: attacks are sub-ranges of the weapon groups, from `"<Group>: <Attack> Start"` to `"<Attack> Small Follow Stop"`. They are saved as `WeaponOneHand_Chop`, `HandToHand_Slash`, `WeaponTwoHand_Thrust` and so on.
  - The `Hit` text key gives the moment the blow lands.
- Every placed actor with clips gets a `UAshCombatComponent` holding them.
- `-Items` imports every weapon model as a static mesh under `Meshes/` (about 500), for weapons in hand.
- `-Voices` now also imports every SOUN file, so combat, creature and magic sounds play by record.

**Equipment:**
- Clicking a row in the inventory (alone, not a container) uses it:
  - weapons, armour and clothing are equipped, or taken off again;
  - books are read.
- An equipped row says "(equipped)". One item per slot: `weapon`, `armor<type>`, `cloth<type>` (spec/esm.md §4.4).
- NPCs wear the armour they carry (the best piece per slot) and fight with their best melee weapon. The weapon shows on their `Weapon Bone` once they fight.

**The player:**
- F readies the equipped weapon (or fists). It shows low on the right of the view.
- Hold the left mouse button to wind up, release to swing. A full wind-up takes 0.6 s at weapon speed 1; a tap swings at a quarter (I).
- The attack follows the movement, as in the original: forward thrust, sideways slash, standing chop.
- The blow lands 0.14 s into the swing on the actor in front within the weapon's reach (1.7 m × reach, + 0.4 m), within about 40° of the view (I).
- Swinging costs fatigue; fatigue comes back over time. Hits on actors practise the weapon skill; being hit practises the armour skill of the heaviest piece worn. A rise shows "Your Long Blade skill increased to 31."
- **HUD:** health, magicka and fatigue bars bottom left, the bounty under them, and the last enemy's name and health at the top for 4 s after a hit. A red flash shows damage taken.
- **Death:** the view fades to red and "You have died." offers Try again, which reloads the current map at full health. Saves come with M8.

**NPCs and creatures** (`UAshCombatComponent`):
- At peace the wander component drives them. A hostile one (AIDT Fight, less 1 per 10 m, at least 80; I) that sees the player within 15 m attacks.
- Hit by anyone, an actor fights back.
- **In a fight:** it runs straight at its target (no pathfinding yet), attacks within reach, and pauses 0.6–1.2 s between attacks (I).
  - A hit of 20% of its health or more, a knockdown, or running out of fatigue staggers it (`Hit1` or `Knockdown`).
  - It gives up beyond 40 m, or when the target dies.
- **Death:**
  - The actor plays `Death1` and stays in its last pose, without collision.
  - E opens its inventory as a container.
  - It stays dead when the cell loads again; wounds stay too (`UAshReferenceState`).

**Hits:** armour rating from the worn pieces and the wearer's armour skills reduces the damage (spec/rules.md). The sound is the heaviest worn armour's hit sound, flesh (`Health Damage`), or `Hand To Hand Hit`.

**Crime:**
- Hitting someone who was not fighting is assault; killing them is murder. Creatures don't count.
- **Witnesses:** NPCs within 20 m who can see the player and whose Alarm makes them report (the victim always sees). An unseen crime adds nothing.
- The bounty grows by the GMST amount (§10.11).
- **Crime globals** the greetings read, kept up to date each frame: `PCHasCrimeGold` (gold ≥ bounty), `CrimeGoldTurnIn` (bounty × fCrimeGoldTurnInMult), `PCHasTurnIn` and `CrimeGoldDiscount` (× fCrimeGoldDiscountMult). The guard who came is `Alarmed` (the condition the arrest lines need).
- Starting anywhere but the prison ship sets `CharGenState` to -1, as the opening leaves it; otherwise guards answer with their character-creation lines.
- **Arrest:** while the bounty is above 0, a guard (Alarm 100) within 30 m walks over and talks. The guards' own greetings do the rest through `PcCrimeLevel`: "Pay Gold", "Go to Jail" and "Resist Arrest", with result scripts calling `PayFine`, `PayFineThief`, `GoToJail` and `StartCombat`.
  - **Pay:** the guard's result script takes the gold (O) and `PayFine` clears the bounty.
  - **Jail:** the clock moves on bounty / 100 days (at least 1) and the bounty is cleared.
  - Taking back stolen goods waits for item ownership on the player's items.

**Scripts:**
- Stats: `Get`, `Set`, `Mod` and `ModCurrent` for Health, Magicka, Fatigue, every attribute and every skill, plus `GetHealthGetRatio`. They act on the player or the actor.
  - Mod changes the base and the current value; ModCurrent only the current value (I).
  - The player's attributes don't change yet (levels are later).
- Combat: `StartCombat`, `StopCombat`, `GetAttacked`, `GetTarget`, `Resurrect`, `OnDeath` and `OnMurder` (true the frame after the death), `GetDeadCount`, `GetWeaponDrawn`, `HasItemEquipped` and `Equip`.
- Crime: `GetPCCrimeLevel`, `SetPCCrimeLevel`, `ModPCCrimeLevel`, `PayFine`, `PayFineThief` and `GoToJail`.
- Dialogue: `PcCrimeLevel`, `PcHealth`, `PcHealthPercent` and `HealthPercent` read the real values, and `%PCCrimeLevel` gives the bounty.

**Dev commands:**

| Command | What it does |
|---|---|
| `Ash.Equip <id>` | Equips (or takes off) an item the player carries. |
| `Ash.Ready` | Readies or sheathes the weapon. |
| `Ash.Attack [hold] ` | Swings after holding for that many seconds. |
| `Ash.Combat` | Logs the player's state and every actor fighting, hurt or dead. |
| `Ash.Hurt <id\|player> <amount>` | Damages an actor or the player. |
| `Ash.Bounty <gold>` | Sets the bounty. |

**Not yet:** pathfinding, blocking, ranged weapons and spells in combat, fleeing, the player's body in first person, item condition, knockouts, levelling up, and crimes against items (theft, trespass).

## 11. Known gaps and next steps

1. **More animation and AI:** running, pathfinding and schedules, greeting the player, `Sound:` text keys, voices, female and beast overrides.
2. **Doors:** load doors, swinging doors and locks work (§9.4), and `-WithInteriors` imports what they lead to; lockpicks, keys and traps wait for items and magic.
3. **Lighting:** weather is done (time of day §10.1, weather, clouds and precipitation §10.2); interior values are checked on five Seyda Neen-area cells, so check Daedric ruins, Dwemer ruins and strongholds next.
4. **World scale:** the streamed world (§10.3) carries the whole map; distant land and per-cell persistence are next.
5. **Water:** depth-faded material done (§10.3); still to do: waves or an animated normal map, reflections, and interior water levels (CELL WHGT).
6. **The leak gate (PLAN.md §1):** a check that no generated asset under `Content/Morrowind` ever ships.

## 12. Review checklist (for a fresh pair of eyes)

- [ ] `AshConvert::Rotation`: conjugation and transposition (spec/units.md §2) against `refRotationMatrix` (spec/esm.md §5.3).
- [ ] Winding (spec/nif.md §8) in both `BuildStaticMesh` and `BuildTerrainCell`.
- [ ] `MakeLandIndexTexture`: border and neighbour lookup, and row/column orientation against `landTextureAt` (x east, y north).
- [ ] Terrain material tap offsets: index UV = (floor(uv − 0.5) + offset + 1.5) / 18.
- [ ] Material key collisions in `GetMeshMaterial` (the hash is in the asset name).
- [ ] `BuildSkeletalMesh`: bone local transforms (`inverse(parentRef) · ref`) and the conversion of rotation and scale to Unreal.
- [ ] `SkinnedModelBuilder::build`: frame establishment order (spec/nif.md §11.2) and mirroring of left-side parts.
- [ ] `ImportClip`: bone-to-track matching by name, rest values for untracked bones, the 30 fps sampling range, conversion to Unreal space, and linear root-motion removal (the loop must stay seamless).
- [ ] `UAshWanderComponent`: forward axis (imported characters face −Y, so yaw = travel direction + 90°), ground and wall traces, and the water depth rule.
- [ ] `BuildInteriorEnvironment`: AMBI byte order (R, G, B), the uniform-cubemap sky light, and whether the unshadowed sunlight should stay.
- [ ] `AddSoundGen` and the notify times in `ImportClip`: SNDG lookup order, the loop-end wrap, and the flyer rule.
- [ ] `UAshTravelSubsystem`: arrival timing after `OpenLevel` (next tick after `PostLoadMapWithWorld`), the exterior level lookup by file name, and the E-key binding on a fresh `InputComponent`.
- [ ] `AAshPlayerCharacter`: keys polled in Tick vs bound (E is shared by doors and flying up), and the capsule and eye height against NPC scale.
- [ ] `resolveNpc`: layering order of clothing and armour, and the fallback to the other sex.
- [ ] Every **(guess)** above.
