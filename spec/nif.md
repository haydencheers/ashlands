# NIF 4.0.0.2 (meshes and .kf animation)

## Provenance

- **Our own data and tests:**
  - Hex inspection of files extracted with `nifsurvey extract`. Examples: `misc_com_bucket_01.nif`, `active_de_bed_06.nif`, `w_longspear_daedric.nif`, `base_anim_female.1st.nif`, `light_sotha_sparks.nif`.
  - Statistics and tests over **all 7,482** `.nif`/`.kf` files in the three master BSAs.
- **External reference:** the first-draft layout hypotheses came from general familiarity with the NifTools project's public format description (`nif.xml`; its licence is not clear to us, so facts only). Every layout below was then checked, and four were corrected, against our own data.
- **Not used** for this document: OpenMW, in any form. (Audits that did look at it are in docs/provenance.md §4.)

Confidence tags are defined in [README.md](README.md). **V** here means:
- every instance in all 7,482 files parses with exact framing (§1);
- and, where listed, the semantic checks in §9 pass.

All values are little-endian. Floats are IEEE binary32.

## 1. File structure (V)

| Part | Layout |
|---|---|
| Header line | ASCII `NetImmerse File Format, Version 4.0.0.2` followed by `\n`. All 7,482 files are identical here. |
| Version | `u32 0x04000002` |
| Block count | `u32 numBlocks`. Ranges from 1 to 1,156. |
| Blocks | `numBlocks` × { `string typeName`, block data }. **There is no per-block size**, so an unknown block type cannot be skipped. |
| Footer | `u32 numRoots`, then `numRoots` × `i32` root block indices. The file ends exactly here. |

- **Framing check:** every block must end exactly where the next block's type string begins, and the footer must end at EOF. This holds for all 235,367 blocks.
- **`string`:** a `u32` length, then that many bytes, with no terminator.
- **`ref`:** an `i32` block index, where −1 means null.
- **`bool`:** **4 bytes, true when any byte is non-zero.** The upper bytes often contain garbage. For example, `00 a4 bb 00` means true and normals follow; `70 6e 93 01` means true. An early hypothesis that only the low byte counts was **refuted** by `active_de_bed_06.nif`.

## 2. Shared layouts

| Name | Layout | Conf |
|---|---|---|
| ObjectNET | `string name`, `ref extraData`, `ref controller` | V |
| AVObject | ObjectNET, `u16 flags`, `vec3 translation`, `mat3 rotation` (9 floats), `f32 scale`, `vec3 velocity`, `u32 n` + `n × ref properties`, `bool hasBoundingVolume` [+ BoundingVolume] | V |
| BoundingVolume | `u32 kind`: 0 sphere (`vec3 center, f32 radius`); 1 box (`vec3 center, mat3 axes, vec3 extents`); 2 capsule (`vec3 center, vec3 origin, f32, f32`); 4 union (`u32 n` + n volumes); 5 half-space (`vec3 normal, f32 d`) | Kinds 0/1 V; others U (accepted if present) |
| Property | ObjectNET, `u16 flags` | V |
| TimeController | `ref next`, `u16 flags`, `f32 frequency, phase, startTime, stopTime`, `ref target` | V |
| ParticleModifier | `ref next`, `ref controller` | V |
| ExtraData | `ref next`, `u32 bytesRemaining` | V |
| KeyGroup\<T\> | `u32 numKeys`; if > 0: `u32 interpolation`, then the keys. Each key is `f32 time, T value`. Interpolation 2 adds `T forward, T backward`; interpolation 3 adds `f32 tension, bias, continuity`. | V |

**AV flags:** bit 0 = hidden (I). It is used by the extractor; check visually.

## 3. Block types (V: all 52)

(Nine more that only others' models have: §16.)

Exact counts from the parser:
- **Nodes:** NiNode 33,728; RootCollisionNode 3,399; NiBSParticleNode 676; NiBSAnimationNode 435; NiBillboardNode 184; AvoidNode 7.
- **Geometry:** NiTriShape 41,859; NiTriShapeData 41,707.
- **Skinning:** NiSkinInstance 3,069; NiSkinData 3,069.
- **Properties:** NiTexturingProperty 25,797; NiSourceTexture 22,021; NiMaterialProperty 19,416; NiAlphaProperty 4,601; NiZBufferProperty 1,376; NiVertexColorProperty 554; NiWireframeProperty 15; NiShadeProperty 10; NiSpecularProperty 8; NiDitherProperty 2.
- **Animation:** NiKeyframeController 10,480; NiKeyframeData 10,057; NiTextKeyExtraData 513.
- **Particles:** NiParticleSystemController 636; NiRotatingParticles(+Data) 489; NiAutoNormalParticles(+Data) 189.
- **Other:** NiStringExtraData 7,050.
- **Rare:** NiCamera 5, NiPixelData 2 and NiPlanarCollider 1. The rest are in `nifsurvey parse`.

## 4. Scene graph blocks

| Block | Layout after the shared parts |
|---|---|
| NiNode, RootCollisionNode, NiBSAnimationNode, NiBSParticleNode, NiBillboardNode, AvoidNode | AVObject, `u32 n` + n × `ref children`, `u32 n` + n × `ref effects` |
| NiTriShape, NiRotatingParticles, NiAutoNormalParticles | AVObject, `ref data`, `ref skinInstance` |
| NiCamera | AVObject, `f32 frustum[6]` (left, right, top, bottom, near, far), `f32 viewport[4]`, `f32 lodAdjust`, `ref scene`, **one** `u32` (unknown, 0). The draft had two `u32`s; corrected from `base_anim_female.1st.nif`, which has a frustum of ±0.767 / ±0.575, near 1 and far 5000. |
| NiTextureEffect | AVObject, **`u32 n` + n × `ref affectedNodes`** (missing from the draft; corrected from `w_longspear_daedric.nif`), `mat3 modelProjection`, `vec3 modelTranslation`, `u32 filter, clamp, effectType, coordGen`, `ref sourceTexture`, `u8 clippingPlane`, `vec4 plane`, `i16 ps2L, ps2K`, `u16 unknown` |

## 5. Geometry, skinning and properties

| Block | Layout |
|---|---|
| GeometryData (shared) | `u16 numVerts`, `bool hasVerts` [verts], `bool hasNormals` [normals], `vec3 center`, `f32 radius`, `bool hasColors` [numVerts × `vec4` RGBA], `u16 numUVSets`, `bool hasUV` [numUVSets × numVerts × `vec2`] |
| NiTriShapeData | GeometryData, `u16 numTriangles`, `u32 numTrianglePoints` (= 3 × numTriangles), numTriangles × `u16[3]`, `u16 numMatchGroups` × { `u16 n`, n × `u16` } |
| NiRotatingParticlesData / NiAutoNormalParticlesData | GeometryData, `u16 numParticles`, `f32 particleRadius`, `u16 numActive`, `bool hasSizes` [numVerts × f32], then for the rotating variant only `bool hasRotations` [numVerts × quat] |
| NiSkinInstance | `ref data`, `ref skeletonRoot`, `u32 n` + n × `ref bones` |
| NiSkinData | `mat3 rotation`, `vec3 translation`, `f32 scale`, `u32 numBones`, `ref partition`, then per bone: `mat3 rotation`, `vec3 translation`, `f32 scale`, `vec3 boundsCenter`, `f32 boundsRadius`, `u16 n` × { `u16 vertex`, `f32 weight` } |
| NiTexturingProperty | Property, `u32 applyMode`, `u32 textureCount`, then textureCount × TexDesc in slot order: base, dark, detail, gloss, glow, bump, decal… Slot 5 (bump), when present, is followed by `f32 lumaScale, lumaOffset` and a `f32[4]` matrix. |
| TexDesc | `bool present` [`ref source`, `u32 clamp`, `u32 filter`, `u32 uvSet`, `i16 ps2L`, `i16 ps2K`, `u16 unknown`]. The common PS2 K value is −75. |
| NiSourceTexture | ObjectNET, `u8 external`; if external: `string fileName`; else `u8 unknown`, `ref pixelData`. Then `u32 pixelLayout, useMipmaps, alphaFormat`, `u8 isStatic`. |
| NiPixelData | `u32 format`, `u32 masks[4]`, `u32 bitsPerPixel`, `u8[8]`, `ref palette`, `u32 numMips`, `u32 bytesPerPixel`, numMips × { `u32 w, h, offset` }, `u32 numBytes`, then the bytes (2 instances) |
| NiMaterialProperty | Property, `vec3 ambient, diffuse, specular, emissive`, `f32 glossiness`, `f32 alpha` |
| NiAlphaProperty | Property, `u8 threshold` |
| NiVertexColorProperty | Property, `u32 vertexMode`, `u32 lightingMode` |
| NiZBuffer, NiWireframe, NiShade, NiDither, NiSpecular properties | Property only |

## 6. Animation

| Block | Layout |
|---|---|
| NiKeyframeController, NiVisController, NiAlphaController, NiMaterialColorController | TimeController, `ref data` |
| NiUVController | TimeController, `u16 unknown`, `ref data` |
| NiGeomMorpherController | TimeController, `ref data`, `u8 unknown` |
| NiPathController | TimeController, `i32 bankDir`, `f32 maxBankAngle`, `f32 smoothing`, `i16 followAxis`, `ref pathData`, `ref percentData` |
| NiKeyframeData | `u32 numRotationKeys`; if > 0: `u32 type`. For types 1–3: keys of `f32 time` + **quaternion (w, x, y, z)** (V, §8), and type 3 adds TBC. Type 4 (XYZ) is three KeyGroup\<f32\>. Then KeyGroup\<vec3\> translations and KeyGroup\<f32\> scales. |
| NiFloatData / NiPosData / NiColorData | One KeyGroup of f32 / vec3 / vec4 |
| NiVisData | `u32 n` × { `f32 time`, `u8 visible` } |
| NiUVData | 4 × KeyGroup\<f32\> |
| NiMorphData | `u32 numMorphs`, `u32 numVerts`, `u8 relativeTargets`, then per morph: `u32 numKeys`, `u32 interpolation` (always present), keys, and numVerts × vec3 |
| NiSequenceStreamHelper | ObjectNET (the root of `.kf` files) |
| NiTextKeyExtraData | ExtraData, `u32 n` × { `f32 time`, `string text` }. These are animation event markers. |
| NiStringExtraData | ExtraData, `string` |
| NiVertWeightsExtraData | ExtraData, `u16 n` × f32 |

## 7. Particles

| Block | Layout |
|---|---|
| NiParticleSystemController, NiBSPArrayController | TimeController, then `f32 speed, speedRandom, verticalDir, verticalAngle, horizontalDir, horizontalAngle`, `vec3 normal`, `vec4 color`, `f32 size, emitStart, emitStop`, `u8`, `f32 emitRate, lifetime, lifetimeRandom`, `u16 emitFlags`, `vec3 startRandom`, `ref emitter`, `u16`, `f32`, `u32`, `u32`, `u16`, `u16 numParticles`, `u16 numValid`, numParticles × { `vec3 velocity`, `vec3 axis`, `f32 age, lifeSpan, lastUpdate`, `u16`, `u16` }, `ref`, `ref modifier`, `ref`, `u8` |
| NiParticleGrowFade | Modifier, `f32 grow`, `f32 fade` |
| NiGravity | Modifier, `f32 decay`, `f32 force`, `u32 type`, `vec3 position`, `vec3 direction` |
| NiParticleColorModifier | Modifier, `ref colorData` |
| NiParticleRotation | Modifier, `u8 randomAxis`, `vec3 axis`, `f32 speed` |
| NiPlanarCollider | Modifier, then **16** floats: bounce, width, height, `vec3 position`, `vec3 xAxis`, `vec3 yAxis`, `vec3 normal`, distance. The draft had 17; corrected from `light_sotha_sparks.nif`, where the 384 × 384 plane at z = 504.68 has distance −504.68. |

### 7.2 The looks of spells (`ash/nif/Show.h`)

What casts, flies, hits and spreads (MGEF, spec/esm.md §4.17) are models that play once or go round (O, 45 `magic_*` files and nine others): particles whose emitter follows keys, so that they leave a
trail; flat squares that swell from a grain to their size and back (scale keys up to 1.4 million on a shape of a millionth of a unit); and shells whose picture slides (NiUVController) and comes and goes
(NiAlphaController). Nothing here needs the past, so it is worked out once: a mote is born at a time and a place on its emitter's way and goes on from there; a swelling square is a mote too, one for each
time it swells (I). A controller's flags, bits 1 and 2, are 0 for one that goes round and 2 for one that stops (I). Not read: morphs (`magic_area_conjure`, `magic_cast_restore`), points that pull.

## 8. Conventions (V)

**Rotation matrices** are used **as stored**: the 9 floats are row-major, and the transform is applied as `M · v`. A node's local transform is `v' = M·(s·v) + t`, and parent ∘ child composes as usual.

**Quaternions** in keyframe data are stored as **(w, x, y, z)**.

Both were decided by two independent oracles over all files (`tests/test_nif.cpp`):

| Oracle | as-stored | transposed |
|---|---|---|
| Animated nodes whose stored matrix equals one of their quaternion keys (w,x,y,z) | **5,244 / 5,361** | 1,324 (symmetric rotations) |
| Parent→child bone offset in the rebuilt bind pose equals the stored local translation | **17,378 / 18,264** | 7,008 |

With the (x, y, z, w) quaternion order, the first oracle matches only 18 nodes.

**Triangle winding (V).** Front faces are **counter-clockwise** in the right-handed original space: the cross product (v1 − v0) × (v2 − v0) points the same way as the stored vertex normals for 4,367,673 triangles, against 8,578 (`nif_triangle_winding_matches_normals`). Mirrored node transforms do not occur in the samples checked. A converter that mirrors one axis (as the Unreal importer does) must therefore keep the stored order, because the mirror alone turns the faces clockwise, which is Unreal's front face. An earlier importer build that also reversed the order rendered every surface inside out.

**Skinning.**
- A skinned mesh's bone bind pose is `inverse(NiSkinData bone transform)`. The bone transform maps mesh space to bone space; this is verified by oracle 2.
- Skeletons are **not** stored in bind pose. Creature files hold an animated pose, so the bind pose must come from NiSkinData, not from the node transforms.
- An earlier test that assumed the scene was in bind pose matched 0 of 3,069 meshes, so that assumption was refuted.
- **Skins of placed objects (O).** 56 placed models (banners, flags, silt striders, the statue of Azura) have skins on bones in the same file. There the stored node transforms do give the pose: a banner stored lying flat hangs upright, and the silt strider fits its own collision shapes. `extractMeshes` applies them when `ignoreRootNodeTransform` is set.
- In the sample inspected, the overall NiSkinData transform is the identity. Its meaning is otherwise U.

## 9. Semantic checks and data anomalies

**Checks that pass (V):**
- All 4,484,616 normals are unit length.
- All 3,443,717 rotation keys are unit quaternions.
- Every reference points to a block of the expected kind (children are AV objects, properties are properties, geometry data matches its shape, skin data matches its instance, texture sources are NiSourceTexture).
- Triangle indices are within the vertex count.
- NiSkinData and NiSkinInstance agree on the bone count.

**Known anomalies in the original data.** Tests pin the exact counts, so any new anomaly fails:
- 9 texture references have non-image names. Eight are `.nif` names in `in_c_thatch_room_pcorner2.nif` and `box02.nif`; one is `test skull.psd` in `furn_skull_01.nif`.
- 2 shapes have non-finite UVs (`r\xgreatbonewalker.nif`, among others). Importers must sanitise these.

**Texture resolution.** Drop a leading `textures\` and the extension. Try `textures\<path>` first, keeping sub-folders such as `water\`, then `textures\<file name>`, each as `.dds`, `.tga` and `.bmp` (`ArchiveSet::resolveTexture`).
- 45 distinct texture names out of 22,021 references are missing from all three archives (for example `tx_ashlands_01.tga`).
- These are real gaps in the shipped data. The importer should use a placeholder and log them.

## 10. Extraction (`NifScene.h`)

`extractMeshes` walks the graph from the roots and returns every NiTriShape with:
- its root-relative transform;
- an inherited property set, where a child's properties override its parent's;
- a material (base texture, material colours, alpha, vertex colours);
- a `collision` flag for anything under RootCollisionNode;
- a `hidden` flag;
- skin bones and weights.

Positions are baked to root space except for skinned parts. Over all files this gives 40,810 parts: 7,353 collision, 2,837 skinned and 427 visible but untextured.

**Editor-only geometry (I, visually confirmed).** Shapes with a node named `EditorMarker*` on their path (`MeshPart::editorMarker`) are visible only in the editor. 9 files in the three archives use this (one part each), for example `editormarker_box_01.nif`, which builds the invisible walls around the character-creation ship (`CharGenCollision - extra`). In the game they are invisible but still collide. The Unreal importer imports them hidden in game, with collision.

### 10.1 Collision hints (`collisionHint`)

- **Collision shapes are hidden (O).** RootCollisionNode shapes nearly always carry the hidden AV flag, e.g. the 10-point hull of `meshes\f\flora_bush_01.nif`. Hidden here means "not drawn", not "not there": they are the collision.
- **Empty RootCollisionNode (meaning I).** A collision node replaces the visible geometry as the collision, so an empty one would mean no collision. None of the three archives has one (O, test `nif_collision_hints`).
- **"NC" string marker (O, meaning I from public modding knowledge).** A NiStringExtraData whose text starts with `NC` (`NCO`; 473 models, e.g. `flora_ash_grass_r_01.nif`, O) marks a model with no collision.
- `CollisionHint::hasCollisionRoot` and `noCollision` report both; the importer drops collision for either (docs/importer.md §5).

- **AvoidNode (O; its purpose I from the name).** Seven models have one: six of lava, one of hot oil. It holds a box above the surface, with a separate floor below (lava: 32 units under it), so it marks a volume for walkers to keep out of. `extractMeshes` leaves it out: neither drawn nor solid.

**Logic markers (I).** Door, travel, north, prison and other marker objects use `marker_*.nif` models at the top of `meshes\`. They carry data for gameplay (teleport targets and the like), not scenery.

**NiAlphaProperty flags (I, from NifTools nif.xml, public).** Bit 0 enables alpha blending. Bits 1–4 and 5–8 are source and destination blend factors. Bit 9 enables alpha testing, and bits 10–12 select the test function. The threshold is the `u8`. Example: the sail of `ex_de_ship.nif` has 0x00ED (blending, no test).

**Open (U), to check visually in UE:**
- The meaning of the AV flag bits beyond "hidden".
- Alpha property flag bits (blend modes, alpha test).
- Billboard node modes.
- Particle controller fields marked `u8`/`u16`/`u32` with no name.

## 11. Actor assembly (skeletons, body parts, reference pose)

Code: `ash/nif/NifSkeleton.h` (skeleton and model builder), `ash/esm/Actors.h` (which parts an NPC wears). Tests: `tests/test_actor.cpp`.

### 11.1 Skeletons and body part attachment

- **Creatures:** one file holds the skeleton (every NiNode) and skinned shapes bound to it by bone name. Some rigid shapes hang under bone nodes.
- **NPCs:** the skeleton is a shared file. Body parts are separate files, one per slot (spec/esm.md §4.3–§4.4).
  - `meshes\base_anim.nif` is used for humanoid races.
  - `meshes\base_animkna.nif` is used for beast races. It is the only one with a `Tail` node.
  - An NPC with its own MODL uses that file instead (I).
- **Stored pose (O):** both skeleton files store an animated pose, not a bind pose. The legs are asymmetric (`Bip01 R Calf` is 6 units further forward than the left), and upper arm and forearm parts do not meet at the elbow.
- **Attachment nodes (O):** `base_anim.nif` has a node per slot under the matching biped bone: `Head`, `Neck`, `Chest`, `Groin`, `Left Hand`, `Right Wrist`, `Left Forearm`, `Right Upper Arm`, `Left Clavicle`, `Shield`, `Weapon`, and so on. Each carries a low-poly placeholder shape, `Tri <node>`. The full mapping from slot to node is `ash::esm::slotAttachNode`. All of these nodes exist in both skeletons (`npc_slot_nodes_exist_in_skeletons`).
- **Placed objects (I, supported):** a NiNode root's own transform is not applied; the reference's placement replaces it. Evidence: ex_dwrv_block20 (root turned 90 about x) then reaches the height a player stands at in the original, and shared vertices between neighbouring modular pieces rise from 5.8% to 23.0%. A NiTriShape root keeps its transform (contain_crate_01 floats otherwise).
- **Rigid parts (I, supported):** the part's vertices are placed by the part file's whole node chain, **including its root transform**, below the attach node. Against the placeholder shapes, the mean vertex distance is 1.6–1.8 units this way, against 2.7–2.9 units without the root transform.
- **Sides (V, `body_parts_modelled_for_right_side`):** limb parts are modelled for the **right** side. On a left attach node, mirror x in the part frame (after the part's own chain, before the attach node's transform), and reverse the triangle order to keep the faces pointing out.
  - Oracle: forearm and wrist parts share seam vertices when assembled correctly.
  - Over 19 race/sex combinations, the right side unmirrored shares 190 seam vertices, against 0 mirrored.
  - The left side mirrored shares 190, against 0 unmirrored.
- **Shields (I):** shields have no right-side counterpart and are not mirrored.
- **Shields hang on `Shield Bone` (O):** the shield meshes lie with +x along the forearm (the grip shape, `Tx_A_shieldgrip`, runs x -17.5 to 5.5), +z out of the face, and +y up when the arm is raised (tower shields reach y -35 to +22). `Shield Bone`'s stored axes put x along the forearm and z outward from the body. Its child node `Shield` is at the same place but turned: a part hung there faces forward, across the body.
- **Multi-slot skinned files (O):** one file can serve several slots.
  - `B_N_<race>_<sex>_Skins.nif` holds the chest and both hands: `Tri Chest`, `Tri Left Hand 0..2` and `Tri Right Hand 0..2`.
  - For a slot, only shapes named `Tri <attach node>…` are used, if the file has any. Otherwise the whole file is used.
  - Single-part files name their one shape freely.

### 11.2 Reference pose

NiSkinData bone transforms map the shape's skin space to bone space (§8). The skin space is a rigid offset from the skeleton root that the file does not state. The NiSkinData overall transform is the identity in the files checked. So the bind pose is known only relative to the other bones of the same skin.

The reference pose is built by visiting bones parents first:
1. A bone used by a skin whose frame is already known: `refPose = frame · inverse(boneFromMesh)`, which is the bind pose.
2. The first bone of a skin whose frame is not yet known: `refPose = parentRef · storedLocal`, and the skin's frame becomes `refPose · boneFromMesh`. The skin joins its parent at the stored joint.
3. Any other bone: `refPose = parentRef · storedLocal`.

Skinned vertices are then evaluated at the reference pose (linear blend). Rigid parts use their attach node's reference pose.

**Consistency (V, `skinned_models_build_from_own_skeleton`):**
- All 510 skinned files (2,565 skinned shapes, excluding `meshes\b\`) build on their own skeleton with every skin bone found.
- Within every skin, `refPose[b] · boneFromMesh[b]` agrees for all bones (spread < 0.5 units, worst 0.00). So all skins of a file share one bind.

**Result:** NPCs stand in the T-pose of the skin bind (arms out). Creatures stand in their bind pose. Animation replaces this pose.

### 11.3 Dressing an NPC (`ash::esm::resolveNpc`)

1. **Skeleton:** as in §11.1. Race height and weight (RADT) become a scale (I): height along z, weight along x and y.
2. **Skin:** for each body part index, take this race's skin part (BYDT type 0, not vampire, not `.1st`) for the NPC's sex.
   - If that sex has none, fall back to the other sex (I).
   - Head and hair come from the NPC's BNAM and KNAM.
   - The skin fills the slots of its part (hand → slots 6 and 7, and so on). Skirt and shield are worn-only slots.
3. **Clothing and armour (I):** take the first inventory item of each clothing or armour type. Its parts replace the skin in their slots. Layering order:
   - clothing first (shirt, pants, shoes, gloves, skirt, belt, robe, amulet, ring);
   - then armour (greaves, boots, cuirass, pauldrons, bracers, gauntlets, helmet, shield).
   - Female NPCs use CNAM where present.
4. **Check (V, `npcs_resolve_and_assemble`):** all 3,041 NPCs resolve and assemble, giving 63,826 parts, with 0 missing files, 0 unknown bones and 0 empty models.

Not yet modelled: beast races' restrictions on footwear and helmets, weapons in hand, and equipment chosen by condition or value.

## 12. Keyframe animation

Code: `ash/nif/NifAnimation.h`. Tests: `tests/test_anim.cpp`. Block layouts are in §6.

### 12.1 Files, tracks and clips

**Pairing animation files with skeletons (V):** an animated model `<dir>\<name>.nif` has its animation in `<dir>\x<name>.kf`, next to `x<name>.nif`.
- Examples: `base_anim.nif` ↔ `xbase_anim.kf`, `r\cavemudcrab.nif` ↔ `r\xcavemudcrab.kf`.
- All 162 `.kf` files in the three archives have a matching skeleton file.

**.kf structure (V, `kf_tracks_pair_with_skeleton_nodes`):**
- The root is an NiSequenceStreamHelper.
- Its extra-data chain holds one NiTextKeyExtraData, then one NiStringExtraData per track.
- Its controller chain holds NiKeyframeControllers. The *i*-th string names the node driven by the *i*-th controller.
- Of 4,390 tracks, 4,373 name a node of the matching skeleton. The other 17 name collision nodes (`CollisionBox01`, `Root Collision Node`, …), which are not part of the skeleton.

**Animations embedded in ordinary NIFs:** these use the same blocks, attached directly to the nodes they drive: banners, the silt strider, doors.

**Timeline (O):** one file holds every clip on a single timeline. Times are in seconds, and the controller range covers the whole file (`xbase_anim.kf`: 0–355.67 s).

**Text keys (O):**
- Each key is a time and a text. The text may hold several lines, separated by CR LF, each of the form `Group: Event`.
- Events in `xbase_anim.kf`:
  - `Start`, `Stop`, `Loop Start`, `Loop Stop` (130 / 130 / 94 / 92);
  - footstep cues `Left` and `Right` (80 each);
  - `Equip Start` / `Attach` / `Stop`, `Unequip Start` / `Detach` / `Stop`, and `Land`.
- Melee attacks are compound: `Chop`, `Slash` or `Thrust`, followed by `Start`, `Min Attack`, `Max Attack`, `Min Hit`, `Hit`, or `Small` / `Medium` / `Large Follow Start` / `Stop`.
- `SoundGen: <kind> [volume [pitch]]` and `Sound: <id>` are sound cues.
  - Kinds are case-insensitive (`Left`, `LEFT`, `left`) and sometimes carry stray commas.
  - The numbers (`Moan 0.5 1.0`) are read as volume and pitch multipliers (I).
  - Every kind maps to an SNDG type (spec/esm.md §4.9; `sounds_resolve_and_soundgen_events_map`, parser `parseSoundGenEvent`).
  - The human walk loop has `Right` at +0.13 s and `Left` at +0.67 s.
- A clip is a group with both `Start` and `Stop` (2,335 clips). 150 of the 162 files have an `Idle` clip. The NPC set has groups such as Idle–Idle9, WalkForward, RunForward, SwimTurnLeft, attacks, spells and deaths.

**Anomaly (O):** 21 clips have `Loop Start` without `Loop Stop`, for example `SwimTurnLeft` in `xbase_anim.kf` and every idle of `r\xheart_akulakhan.kf`. The importer loops them to the clip's `Stop` (I).

### 12.2 Interpolation

Types used, from `nifsurvey kfstats` over all three archives:
- **Rotations:** type 1 (linear quaternion) and type 3 (TBC).
- **Positions and scales:** types 1, 2 and 3.
- **Type 4 (XYZ Euler rotation):** never used.

| Type | Positions and scales | Rotations |
|---|---|---|
| 1 linear | lerp | slerp |
| 2 quadratic | Hermite: key value, its forward tangent, the next key's value and its backward tangent, over the interval normalised to 0..1 (I: tangents per interval) | (not used) |
| 3 TBC | Hermite with Kochanek-Bartels tangents from the neighbouring keys (tension, bias, continuity; no adjustment for uneven key spacing, I) | slerp (I: an approximation; keys are dense) |

Before the first key the first value holds, and after the last key the last value holds. Channels without keys keep the node's stored local value. `anim_sampling_synthetic` checks lerp, Catmull-Rom (TBC 0/0/0), Hermite with zero tangents, slerp and channel fallback on known values.

### 12.3 Stored pose and keys (V)

`base_anim.nif`'s stored local rotations equal `xbase_anim.kf` sampled at t = 0 for all 34 tracks (`kf_skeleton_stored_pose_is_a_frame`). This confirms the string-to-controller pairing, the quaternion (w, x, y, z) convention (§8) and that keys hold full local transforms, not offsets from the stored pose.

### 12.4 Root motion (V)

Movement clips move the whole character by translating one bone. Measured with `nifsurvey clips`; checked over all files by `kf_walk_forward_moves_root_along_y`.
- **Which bone:** the shallowest skeleton bone whose track has translation keys: `Bip01` in humanoids and most creatures, `Root Bone` in, for example, the mudcrab and bonelord.
  - The pelvis does not drift relative to it.
- **Direction:** forward clips move it along +y, the facing direction of characters (§11).
  - Of 169 `WalkForward` / `RunForward` clips, 160 move +y with under 10 % sideways or vertical drift, and 6 are stationary.
  - The 3 exceptions are `RunForward` in the horker and swimmer files (sideways and downward drift).
- **Sideways and backward clips** move along −x / +x / −y as named: `WalkLeft` is −x, because a character's left side is −x (§11).
- **Speeds over the loop, at scale 1:**

| Clip (`xbase_anim.kf`) | Displacement | Loop | Speed |
|---|---|---|---|
| WalkForward | 154.1 | 1.00 s | 154 units/s |
| RunForward | 208.0 | 0.93 s | 224 units/s |
| SneakForward | 102.9 | 3.07 s | 34 units/s |
| WalkLeft | 112.8 | 0.93 s | 121 units/s |

- **Weapon-stance variants** (`hh`, `1h`, `2c`, `2w` suffixes) have the same speeds.
- **Creatures vary widely**, for example rat 29, durzog 155, bonelord 125 units/s.
- **Turns and idles** have no root displacement.

## 13. Faces

Observed 29 December 2026 in all 162 head files of the three archives (`nifsurvey morphs <bsa>...`); how the shapes are to be used is an inference from
their keys (I). Every head worn by a person of the three masters has a face.
- The head's NiTriShape has a **NiGeomMorpherController** with a **NiMorphData**: shape 0 is the head at rest, shapes 1 and 2 are changes to it (relative
  targets 1), one vector for each vertex. No other shapes.
- The file's **text keys** name two stretches of time: `Talk: Start` 0.0 to `Talk: Stop` 1.333, `Blink: Start` 1.4 to `Blink: Stop` 2.0.
- One shape goes from 0 to 1 once over "Talk": the mouth, from shut to wide open. As it is a single ramp and no movement of speech, the time in it can only be
  chosen by how loud the voice is (I). The other goes 0, 1 (at 1.667), 0 over "Blink": the eyelids.
- **Anomalies:** ten heads hold the blink before the talk, so shapes go by their keys, not their order. Two end their talk at 1.267 although the mouth is widest at
  1.333. Three lids close to 1.2. One 1st-person body file has a controller with an empty shape.
- 237 of the body part files stand turned or moved in themselves (a root transform), which counts when they hang on a bone (§11.1).

## 14. Pictures that slide, and shapes that bend

Observed 30 December 2026 in every placed model of the three masters (`nifsurvey moves <Data Files>`): 156 of them have a controller that is no particle system.

- **NiUVController** hangs on the NiTriShape itself (57 of 57). Group 0 is the way across, group 1 down; groups 2 and 3 (size) are never used. The keys run evenly from 0 to a whole number of repeats (lava: 1 or 2 in 48 s; waterfalls:
  -2 to -4 in 1 s; the pools of Vivec: -1 in 20 s), so it begins again without a jump. The Ghostfence and the force fields also sway across by 0.05 and back once in 8 s. The number is added to the texture coordinate (I): the waterfalls'
  coordinate grows downwards and their keys fall, so the water comes down.
- **NiFlipController** does not occur (looked for by name in all three archives).
- **Skins on moving nodes** (`NifBending.h`). Banners: one shape of 20 points on three bones, clips `Idle` (one moment), `Idle2` (2 s, up to 45 units) and `Idle3` (2 s, up to 141 units). Vivec's: three shapes, no clips, keys of 4 s that begin again.
  Silt strider: 5,350 points, `Idle` and `Idle2` of 26.6 s each. The powered tubes of Sotha Sil: 1.33 s.
- **NiGeomMorpherController** on placed things that are not weapons: Sotha Sil's body and one shrine's light.
- The still pose is the first moment of the time line (V for the five models tried, three banners, one of Vivec's and the silt strider: no point is then 0.01 units from it).
- **How they are drawn:** every point is worked out for each moment (15 a second, at most 320) and put in a table for the graphics card. A silt strider takes 14 MB there, a banner 20 KB.

## 15. More pictures than one

Counted 30 December 2026 in every model that a record of the three masters names (`nifsurvey layers <Data Files>`). Slots of NiTexturingProperty beyond the base:

| What | Models | How often placed | Where |
|---|---|---|---|
| dark (slot 1) | 13 | 401 | Sixth House statues, banners and symbols (a red jewel), the durzog, a Daedric key |
| glow (slot 4) | 13 | 65 | a draugr's eyes, ice trolls, the parts of the standing stones of Solstheim |
| NiTextureEffect, type 2 (sphere map), always the same picture | 32 | 249 | glass, silver, some staffs and blades, crystals, two Dwemer ruins |
| detail, gloss, bump, decal; lights; switching nodes | 0 | 0 | |

- **Coordinates:** a slot names the set it uses. The draugr and the statues use the second.
- **Drawing (I):** dark multiplies the base picture, glow is added and needs no light. In place of the round picture of surroundings the surface mirrors what is really around it: roughness 0.22, 60 % metal. The effect counts for everything under the node that holds it.
- Nodes that face the viewer: 19 models, all of them looks of magic but one that is placed once; magic draws its own (§14, `ash/nif/Show.h`).

## 16. What only others' models have

Looked for in the 54,000 files of Tamriel_Data and in two smaller mods, 31 December 2026 (`plugincheck` reads every model that a record names: 40,048, all of them). None of these blocks is in the three masters. Layouts: general familiarity with NifTools' public format description, then each checked against the bytes of a file; the framing holds in every one.

| Block | Layout after the shared parts | What we do with it |
|---|---|---|
| NiSwitchNode | as NiNode, `u32 index` | only the branch of that number is there (`NiSwitchNode::children`); see below |
| NiLODNode | as NiSwitchNode, `vec3 centre`, `u32 n` + n × (`f32 near`, `f32 far`) | the first branch, the finest, at every distance |
| NiCollisionSwitch | as NiNode | AV flag 0x20 unset: what is below it is seen and never solid (I); it is on the water of ponds |
| NiSortAdjustNode | as NiNode, `u32 mode`, `ref accumulator` | a node like any other |
| NiAlphaAccumulator | nothing | nothing |
| NiPointLight | AVObject, `u32 n` + n × `ref affectedNodes`, `f32 dimmer`, `vec3` ambient, diffuse, specular, `f32` constant, linear, quadratic | read, not lit |
| NiStencilProperty | property, `u16 flags`, `u8 enabled`, `u32` function, reference, mask, fail, depth fail, pass, `u32 draw` | draw 3: seen from both sides |
| NiFlipController | controller, `u32 slot`, `f32 start`, `f32 each`, `u32 n` + n × `ref sources` | read; the first picture stands still |

- **NiKeyframeData with three separate axes** (rotation type 4) has an `f32` before the three lists, always 0 here. In the masters no file has that type.
- **Two names of switches** (V by the names of the branches in the files): `NightDaySwitch` with OFF, ON and, in some, INT-DAY; `HerbalismSwitch` with the plant as it grows and the plant picked. The game turns them (`UAshTurningComponent`): outdoors OFF by day and ON from 19 to 6 o'clock; indoors INT-DAY by day and OFF at night; a plant is picked when somebody has taken all it held.
