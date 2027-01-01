# Feature map: what the engine must do to run Morrowind, Tribunal and Bloodmoon

> **Of its time.** The list of what the engine must do still holds, but its column of what is there was written on 25 December 2026 and was corrected only here and there since: much that it calls missing or partial is done. What is really left stands in [remaining.md](remaining.md); what was done and how it was checked, in [work-log.md](work-log.md).

This is the full list of features Ashlands needs to run the three masters, with our status for each one. It tells us **what** to build. **How** each feature behaves still comes only from the allowed sources (the data, black-box play, Bethesda's documentation, permitted write-ups), recorded in `spec/` with provenance (docs/architecture.md §7). Where the original's rule and our Remastered ruleset differ (PLAN.md §5), the row says so.

**Sources**
- **The auditor's checklist:** a functional checklist from a disposable auditor, reviewed; see docs/architecture.md §7. It lists features in plain language only. Every one of its items is covered below (duplicates merged).
- **The data inventory:** `docs/inventory.md`, counts of what the three masters actually use, from our own tools. "Data use" counts come from it. Where it disagrees with the checklist, the data wins and the row notes the correction (summary in "Corrections to the checklist" at the end).
- **Our code at commit `a1f241c`** (plus the uncommitted inventory tools): `docs/importer.md` §9–§12, `Ashlands/Plugins/AshImport/Source/AshRuntime/`, `Source/AshFormats/`, `spec/`, PLAN.md §5–§6.

**Status legend**

| Status | Meaning |
|---|---|
| **done** | works in game today |
| **partial** | some of it works; the note says what's missing |
| **parsed** | the data is read by the library but nothing uses it in game |
| **missing** | not there (a script function "missing" returns 0 and is logged) |
| **n/a** | deliberately not doing it; the note says why |

- "(→ runtime)" in Notes: today this goes through the importer's converted assets under `Content/Morrowind/`. It must move to runtime building from the original files (docs/architecture.md §6).
- "×0" in Data use: the masters never use it. It still matters for plugins (mod support, PLAN.md §5), so it is listed, but it does not block running the three masters.
- File names in Notes are in `Ashlands/Plugins/AshImport/Source/AshRuntime/Private/` unless they are under `ash/` (the portable library, `Source/AshFormats/`) or named as the importer (`AshImporter.cpp`).

## Summary

*Re-audited 2026-12-25 at commit `b50616d`, by searching the code; only streaming and the features noted in `docs/review-notes.md` were run in game. 140 rows changed status.*

| Subsystem | done | partial | parsed | missing | n/a | Verdict |
|---|---|---|---|---|---|---|
| 1. Data and VFS | 13 | 9 | 4 | 8 | 1 | Masters load and merge; ESP edit/delete rules, Morrowind.ini, bitmap fonts, video and splashes missing |
| 2. World | 21 | 12 | 1 | 6 | 0 | Whole exterior streams, doors, time, weather, respawn, moons; no interior-as-exterior cells or cell reset |
| 3. Rendering | 30 | 16 | 15 | 25 | 6 | Static world right; nothing animated inside models, no particles or sky bodies |
| 4. Animation | 15 | 18 | 0 | 29 | 0 | The weakest area: no layering, sneak, swim, jump, directional or casting animations |
| 5. Physics and movement | 17 | 12 | 0 | 6 | 0 | Magic movement, falling, drowning work; stat-based speeds are partial |
| 6. Player | 16 | 18 | 0 | 5 | 1 | No third person, rebinding or force-movement functions |
| 7. Character and stats | 14 | 10 | 0 | 8 | 1 | No diseases, vampirism, werewolves or custom class |
| 8. Combat | 11 | 15 | 0 | 9 | 2 | No knockout, sneak attacks, difficulty or enchanted ammunition |
| 9. Magic | 49 | 24 | 0 | 29 | 0 | Spellmaking and enchanting done; detect, reflect, absorb, disintegrate, demoralize and command missing |
| 10. AI | 5 | 22 | 0 | 12 | 1 | No greetings or idle chatter; straight-line wander and escort |
| 11. Crime | 9 | 7 | 0 | 8 | 0 | No trespass, faction murder penalties, jail skill loss or crime voice lines |
| 12. Dialogue and journal | 38 | 13 | 0 | 7 | 1 | Factions done; disease and vampire conditions read 0 |
| 13. Scripting | 53 | 18 | 0 | 24 | 4 | Werewolf, video and resist functions among the missing |
| 14. Items and economy | 22 | 8 | 1 | 6 | 0 | Barter and services work; wear is per item type |
| 15. UI | 10 | 18 | 0 | 12 | 1 | No title screen, options, local map or tooltips |
| 16. Audio | 9 | 8 | 0 | 5 | 0 | No UI or pickup sounds, underwater filter or volume controls |
| 17. Saves | 4 | 10 | 0 | 4 | 0 | Named slots and autosaves; moved references and AI state partly kept |
| 18. Expansions | 3 | 7 | 1 | 6 | 0 | Start scripts run; werewolves and Mournhold sky missing |
| **Total** | **339** | **245** | **22** | **209** | **18** | |

Counts are rows in the tables below; a row can merge several checklist items or several script functions.

---

## 1. Data and VFS

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Load order: masters then plugins; later records with the same ID win | partial | 3 masters | `ash/esm/WorldDatabase` merges in order; plugin behaviour (ESP) unverified (spec/esm.md §1 U) |
| Master list check (TES3 MAST): present and loaded earlier | parsed | | Header read; not enforced |
| Header metadata (author, description, version, record count, master sizes) | parsed | | Record count verified against masters (V) |
| Remap plugin references to load-order master indices | missing | | FRMR high byte meaning U; needs sample ESPs |
| Deleted records in plugins remove earlier records, references, INFOs | missing | ×0 in masters | Needs sample ESPs |
| Merging cell contents across files (add, edit, move, delete references) | partial | 2,935 CELL | Adds per file (`MergedCell`); edit/delete rule is a hypothesis (spec/esm.md §5.2) |
| Moved references (MVRF) end up only in the destination cell | missing | ×0 in masters | |
| Stable reference identity (file index + ref number) | partial | 357,692 refs | Key is `cell#refnum#id` (`AshReference.cpp`); no file index yet, needed for saves and plugins |
| Persistent / blocked / references-persist flags | partial | 9,464 persistent | Persistent flag kept on the reference; unloaded persistent refs not reachable (see §13) |
| BSA archives, registration order, later archive wins | done | 3 BSAs | `ash/bsa/BsaArchive`; read by the importer and runtime (→ runtime) |
| Layered VFS (remaster packs > loose > BSA) with one lookup | partial | 3 BSAs, 7,212 loose files | `ash/vfs/FileSystem`, `UAshDataSubsystem` (spec/vfs.md). Original layers done; remaster pack layer waits for A7 |
| Loose files in Data Files override BSAs | done | 0 overlaps in this install | Loose layer above the archives (spec/vfs.md §3); importer and game both read through it |
| Ownership check: masters and BSAs present and matching hashes at startup | done | 6 files | `ash/vfs/Ownership`; game quits with the reason, importer refuses; hashes remembered per user (spec/vfs.md §5). Steam GOTY only so far |
| Case-insensitive paths and IDs, both slash kinds | done | | `BsaArchive::normalize`, lower-cased IDs throughout |
| Text code page (Windows-1252) converted for display | done | | `ash::esm::toUtf8`; other localisations' code pages (1250/1251) missing |
| Texture extension fallback (.tga/.bmp named, .dds shipped) | done | | `resolveTexture` tries .dds first |
| Texture/icon/bookart prefix rules (with or without `textures\`, `icons\`, `bookart\`, size suffix) | partial | | `textures\` prefix done; icons and book art not used yet |
| Mesh paths under `meshes\`; .kf next to the `x`-prefixed mesh | done | | Importer (`AshImporter.cpp`) (→ runtime) |
| Morrowind.ini [Fallback] values as game data | missing | | Weather, moons, water, font colours, level-up texts, blood, werewolf, chargen questions; our sky uses tuned values instead |
| Localisation files (.cel, .top, .mrk) | missing | | Only for non-English installs |
| Bitmap fonts (.fnt + .tex) incl. the Daedric font | missing | | UI uses engine fonts (remaster presentation) |
| Video (.bik): intro of a new game, PlayBink (the logos are left out on purpose) | done | PlayBink ×53 (50 BM) | AshFilm.cpp; with FFmpeg on the computer, passed by without (D-21) |
| Splash screens on loading | missing | | Our loading screen is text and a spinner (`AshLoadingScreen.cpp`) |
| Dangling references (e.g. leveled list naming a missing item) skipped, no crash | done | | `ash/items` skips unknown IDs; never crashes |
| Tolerate data defects (unknown subrecords, trailing bytes, odd order, CR-terminated strings) | done | | Unknown subrecords kept raw (spec/esm.md §5.2) |
| GMST game settings | partial | 1,652 GMST | All parsed; 27 read by our code; UI strings not yet (#{GMST} substitution) |
| GLOB globals | done | 145 GLOB | Kept as float; whole ones (short, long) are kept whole |
| Record types decoded: TES3, GMST, GLOB, CLAS, FACT, RACE, SOUN, SKIL, REGN, BSGN, LTEX, STAT, DOOR, MISC, WEAP, CONT, SPEL, CREA, BODY, LIGH, ENCH, NPC_, ARMO, CLOT, REPA, ACTI, APPA, LOCK, PROB, INGR, BOOK, ALCH, LEVI, LEVC, CELL, LAND, SNDG, DIAL, INFO, SCPT | done | 39 types | `ash/esm/WorldRecords`; gaps below |
| MGEF magic effects | partial | 142 MGEF | Decoded; school, cost, colour, speed used; particles and icons unused |
| PGRD path grids | done | 1,386 grids, 53,771 points | `ash/nav`, spec/esm.md |
| SSCR start scripts | done | 4 (TR 3, BM 1) | |
| NPC_/CREA AI packages other than AI_W (AI_T, AI_F, AI_E, AI_A, CNDT) | parsed | 149+100+1 | Read as raw; not decoded into packages |
| NPC_ travel destinations (DODT) | done | 117 destinations, 38 NPCs | |
| CREA flags (biped, walks, swims, flies, respawn, weapon and shield) | parsed | 432 CREA | Flying/swimming used by the importer only; rest unestablished (inventory §7) |
| Leaving original files untouched; no converted originals shipped | n/a | | Architecture rule, not a game feature: architecture.md §1, §5 (leak gate) |

## 2. World

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Interior cells (named) and exterior grid cells | done | 1,340 interior, 1,595 exterior | Pre-built levels (→ runtime: cell builder, move step 4) |
| Active cell grid around the player, streaming neighbours | done | | `AshWorld.cpp` (`AAshWorldStreamer`, 5×5) (→ runtime) |
| Loading screen on cell transitions | partial | | `AshLoadingScreen.cpp`; no progress, no splash |
| Load doors with destination cell, position and rotation | done | 3,619 load doors | `AshDoors.cpp`; arrival settled onto the floor |
| Swinging (non-teleport) doors, lockable | done | 1,026 | `AshDoors.cpp`; direction is a remaster choice |
| Door activation while moving is ignored | partial | | Second activation during the travel fade ignored; swing re-activation not checked |
| Door destinations in mid-air or inside geometry settle onto the ground | done | | Arrival swept down up to 4 m (importer.md §9.4) |
| Game clock by TimeScale; GameHour | done | | `AshSky.cpp` (`UAshClockSubsystem`) |
| Calendar: day, month, year, month names and lengths; Day/Month/Year globals | done | Day ×66 scripts, Month ×24 | |
| DaysPassed counter (expansions expect 1 at start) | partial | DaysPassed (TR) | Mapped to the clock; start value not checked |
| Day/night: sunrise and sunset times | partial | | Fixed 6:00/18:00 (remaster); fallback values not read |
| Regions per exterior cell: weather chances, ambient sounds, map colour | partial | 16 REGN | Weather and sounds done; map colour unused |
| Weather changes from region chances at intervals | done | | Every 20 game hours (remaster timing, I) |
| Weather transitions with timing; queued changes (only the last applies) | partial | | Our own blend; no queue; fallback timings not read |
| Weather applied instantly when time is skipped (rest, wait, jail, travel, training) | partial | | Weather follows the clock; jumps on rest and travel not checked |
| Weather continues while in interiors | done | | Carried in `UAshClockSubsystem` and advanced on return |
| Blight storms infect the player; ashstorms in Red Mountain | partial | | Ash and blight weather shown; no infection (needs diseases) |
| Snow and blizzard in Solstheim regions | done | 3 BM regions | Remaster precipitation |
| Interior cells that behave like exteriors (sky, weather) | missing | 5 (TR, Mournhold) | |
| Interior water level and fog per cell | partial | 1,335 with water height | Water plane and fog done; SetWaterLevel missing |
| Exterior cell names from region or explicit name | partial | 132 named | Used for loading screen; region-name fallback missing |
| Cell map colour | parsed | | |
| North marker defines interior map orientation | missing | | The local map and the compass take north as the data's own |
| Special markers not rendered (prison, divine, temple, door, travel markers) | done | | Importer skips `marker_*` models |
| Map markers: door markers, named locations revealed on discovery or ShowMap | partial | ShowMap ×543 | World map and compass show places visited or named by ShowMap; no local map |
| Mark/Recall location stored | done | | |
| Divine/Almsivi intervention find the nearest marker | done | | |
| Respawning creatures/NPCs (flag) on cell reload after a delay | done | | |
| Respawning containers restock; organic containers regrow | done | 108 respawn, 143 organic | |
| Corpse cleanup after a delay; disposal and respawn times | done (spec/world.md §1; no "dispose of corpse" button) | | |
| Cell reset after a while (respawn data only) | missing | | |
| Moon phases tied to the calendar, fixed start phase and period | done (spec/world.md §4) | | |
| Script-placed objects persist (PlaceAtMe, PlaceItem) | done | PlaceItem ×37, PlaceAtPC ×38 | Saved with the game |
| Disabled objects stay disabled | done | Disable ×919 | `UAshReferenceState`, across cell reloads (not saves) |
| Changes to a cell survive unload (moved, opened, taken) | partial | | Disabled, dead, wounded, taken and dropped kept; script-moved positions and doors not all checked |
| Coordinates: cell size, unit conversion for scripts | done | | spec/units.md; GetPos/SetPos in original units |
| Teleport into the middle of an exterior cell (COE, PositionCell) | done | PositionCell ×117 | |
| PositionCell to a missing cell goes to the exterior at that position | done | | |
| Actors walking out of a loaded cell | missing | | importer.md §10.3 "not yet" |
| Interior cells have no sky; separate fog/ambient per interior | done | | `BuildInteriorEnvironment` (importer) (→ runtime) |

## 3. Rendering

### 3.1 Meshes (NIF)

| Feature | Status | Data use | Notes |
|---|---|---|---|
| NIF scene graph: nodes, tri-shapes, transforms, flags | done | 7,482 files parse | `ash/nif`; static meshes baked by the importer (→ runtime, move step 3) |
| Tri-strips | parsed | | Not in the three archives' block list; library reads |
| Hidden-node flag (not drawn, may collide) | done | | Importer |
| Editor markers not drawn (EditorMarker, Tri EditorMarker with MRK) | done | | Kept as invisible collision |
| NCO/NC no collision; NCC camera-only collision | partial | 473 NCO models | NC done; NCC (camera only) missing |
| RootCollisionNode: children collide, not drawn | done | 3,399 | (→ runtime) |
| AvoidNode (AI hint, not drawn) | done | 7 | Left out: neither drawn nor solid |
| Billboard nodes face the camera | parsed | 184 | Treated as plain nodes |
| Switch nodes (one child shown; collision switch) | missing | | Not seen in the block survey; check per file |
| LOD nodes (child by distance) | missing | | Not seen in the block survey |
| NiBSAnimationNode / NiBSParticleNode flags (always vs on activation, loop) | parsed | 435 / 676 | Treated as nodes |
| Keyframe animation for skeletons (.kf, NiSequenceStreamHelper, text keys) | done | 162 .kf | Importer clips (→ runtime keyframe sampler, step 5) |
| Skinned meshes (NiSkinInstance/NiSkinData) | done | 3,069 | Importer skeletal meshes (→ runtime, risk in architecture.md §3.1) |
| Morph geometry (NiGeomMorpherController): blinks, lips, objects | partial | 324 | Faces speak and blink (spec/nif.md §13); objects, bows and creatures not played |
| Object keyframe controllers (banners, silt strider) | parsed | 10,480 controllers | Only actor .kf clips used; objects, skins too, stand in stored pose |
| Visibility, UV scroll, alpha, material colour, flip-book, path, roll, look-at, light colour controllers | parsed | 309 vis, 116 UV, 188 alpha, 10 colour, 42 flip, 56 path | None played |
| Controller timing: start/stop, frequency, phase, cycle (loop, ping-pong, clamp) | parsed | | |
| Keyframe controllers ignore the "active" flag | missing | | With object controllers |
| Particles: emitters, lifetime, speed, size, colour, grow/fade, gravity, bombs, colliders, rotation, world/local space | parsed | 636 systems | Not rendered (Niagara per PLAN.md §3.3) |
| Texturing property: base map | done | 25,797 | (→ runtime, step 3) |
| Texturing property: dark, detail, glow, gloss, bump, decal maps | parsed | | |
| Alpha blend and alpha test | done | 4,601 | Hard-edged blended textures become masked (remaster rule) |
| Material colours (ambient, diffuse, specular, emissive, alpha) | done | 19,416 | Diffuse and emissive; ambient term partial |
| Vertex colour mode | partial | 554 | Vertex colours always multiply when present |
| Z-buffer test/write property | parsed | 1,376 | Ignored |
| Stencil (double-sided) | partial | | Masked and translucent are two-sided (guess) |
| Wireframe, dither, shade, fog properties | parsed | 15 / 2 / 10 | Ignored |
| Specular property (mostly off in the original) | n/a | 8 | Our materials use PBR placeholders; specular disabled in the original anyway |
| NiTextureEffect environment (sphere) maps | parsed | 106 | Not rendered |
| Text key extra data drives events | partial | 513 | See §4 |
| Lights inside NIFs (point, spot, directional, ambient) | missing | | |
| Attachment bones (Bip01 Head, Weapon Bone, Shield Bone, AttachShield, ArrowBone, Sheath, hands, per-part bones) | partial | | Body parts and Weapon Bone; shield, arrow, sheath missing |
| Statics with uniform scale and rotation | done | 112,188 scaled refs | |
| Ground placement for dropped items and spawned actors | partial | | Actors rested on ground at import (→ runtime); dropping missing |
| Depth test compatible with co-planar decals | missing | | Not checked |
| Transparent sorting, alpha-tested foliage | n/a | | Foliage rendered masked (remaster rule, importer.md §4) |
| Embedded textures (NiPixelData) | parsed | 2 | |

### 3.2 Textures

| Feature | Status | Data use | Notes |
|---|---|---|---|
| DDS DXT1/3/5 and uncompressed | done | | `ash/image` (→ runtime: upload DXT blocks as-is, step 2) |
| TGA (incl. 16-bit, alpha ignored) | partial | | Types 2/3/10/11; 16-bit rule not specified |
| BMP | missing | | |
| Missing texture shows a placeholder, no crash | done | | Logged and left empty; 2 land textures missing in data |
| Animated textures (flip-book, UV scroll: water, lava, fire, signs) | done | 116 UV, no flip-books | Pictures slide (`M_AshMove*`). The three archives hold no NiFlipController (looked for by name, 30 December); the 42 counted here before were wrong |
| Mipmaps and filtering | done | | Engine-generated mips (→ runtime: DDS mips as stored) |

### 3.3 Lighting

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Interior ambient, sunlight, fog colour and density | done | | `BuildInteriorEnvironment` with a readability floor (remaster) |
| Exterior lighting by time of day and weather | done | | `AshSky.cpp`, tuned values (remaster) |
| LIGH point lights with radius and colour | done | 692 LIGH | Importer (→ runtime, cell builder) |
| Light at the mesh's attachment node | missing | | Placed at the reference origin |
| Flicker, flicker slow, pulse, pulse slow; low fixed update rate | missing | | |
| Negative lights darken | missing | | Skipped |
| Carried lights light the holder and burn down | missing | 165 carriable | |
| Off-by-default lights | done | | Hidden |
| Per-object light limit and selection | n/a | | Deferred lighting has no fixed-function limit |
| Light attenuation model from Morrowind.ini | n/a | | Our own falloff (importer.md §10), remaster presentation |
| Minimum light radius enforced | missing | | |
| Magic light: effect light colour; Light effect on target | missing | Light ×12 | Needs magic |
| Night Eye brightens the scene | missing | Night Eye ×27 | Needs magic |
| Exterior lamps on only at night | missing | | importer.md §10.1 "not yet" |

### 3.4 Sky, weather and celestial bodies

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Sky with day/night gradients per weather | done | | Engine sky atmosphere (remaster presentation) |
| Cloud layers per weather, scrolling with wind, cross-fade | partial | | Volumetric clouds with coverage per weather; no wind motion; original cloud textures not used |
| Sun moving with time; glare; sunset colour | partial | | Directional sun; no disc glare |
| Masser and Secunda: phases, rise/set, fade, dark side | missing | | |
| TurnMoonRed / TurnMoonWhite | done | ×2 / ×1 (BM) | |
| Star field fading in at night, slow rotation | missing | | |
| Ten weather types (clear … blizzard) | done | | All ten have looks and sounds |
| Rain and thunderstorm precipitation | done | | Remaster instanced drops; stops at roofs |
| Ash, blight and blizzard storms with wind direction | done | | Particles only |
| Actors play storm idle/shielding in storms | missing | idlestorm in 6 files | |
| Lightning flashes and thunder | done | | |
| Fog distance and colour blending at transitions | done | | Height fog per weather |
| Cloud meshes rotate independently | n/a | | Volumetric clouds replace the cloud meshes (remaster) |

### 3.5 Water

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Water plane at sea level and at interior water height | done | | Sea follows the player; interiors at stored height |
| Animated water texture, reflections | partial | | Depth-faded material; no animation or reflections |
| Underwater fog and colour | done | | Teal grade; dark interiors too dark underwater |
| Ripples and splashes | partial | | Splash sound only; no ripples |
| Water height changed by script (Set/ModWaterLevel) | partial | ×3 / ×1 (TR) | Set/ModWaterLevel move the loaded water; not saved |

### 3.6 Terrain and distant land

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Terrain from LAND heights, normals, vertex colours | done | 1,540 LAND | Importer meshes (→ runtime terrain tiles, step 4) |
| Texture splatting from LTEX with the blocky blend | partial | 159 LTEX | Our own 4-tap blend (remaster approximation) |
| Seamless cell borders | done | | Test `land_edges_match` |
| Distant land and statics beyond the active grid | done | | Remaster presentation (→ runtime) |
| Exterior fog tied to view distance | n/a | | Far view distance is a remaster goal (PLAN.md §5) |
| Low-detail world-map heights (WNAM) | parsed | | For the world map |

### 3.7 Effects

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Spell visuals: cast, bolt, hit, area, with VFX_Default* fallbacks | partial | | Sparks and light in the effect colour as stand-ins; no particle models |
| Continuous effect visuals on the target | missing | | |
| Effect particle texture re-textures generic particle meshes | missing | | |
| Enchanted item glow | missing | 880 enchanted items | |
| Spell-casting hand glow | partial | | Sparks at the hand; no glow |
| Blood splatter by blood type | missing | | Fallback values not read |
| Chameleon/invisibility translucency; fade-out on disposal | missing | | |
| Blind darkening | missing | | |
| Screen fades (FadeIn, FadeOut, FadeTo) | done | ×10 / ×10 / ×0 | FadeTo unused |
| Damage flash; drowning feedback | partial | | Red flash done; drowning missing |
| Crosshair and object name | done | | `AshInventory.cpp` label (see §15) |

## 4. Animation

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Shared humanoid skeleton and animation (base_anim) | done | | Importer clips (→ runtime sampler, step 5) |
| Female and beast variants (base_anim_female, base_animkna) | partial | | Beast via the same rule; female uses male clips |
| First-person animation files (.1st) | done | | `AshFirstPerson.cpp`: idle, walk, run, equip and the three attacks |
| Per-NPC/creature extra animation file; creatures own skeleton and .kf | partial | | Creatures done; NPC extra file missing |
| Werewolf skeleton and animations | missing | | |
| Groups bounded by text keys; loop start/stop | done | 2,077 loop keys | Clip ranges |
| Idle, idle2–idle9 random idles | done | | Weighted by AI_W idle chances (I) |
| idlesneak, idleswim, idlestorm, idlespell, idle2w, idlecrossbow | missing | | |
| Weapon idles idle1h, idlehh, idle2c | done | | Combat idles |
| walkforward, runforward, turnleft, turnright | done | | |
| Walk/run/sneak back and sideways, sneakforward | missing | 30 groups | |
| Weapon variants of locomotion (1h, 2c, 2w, hh) | missing | 60 groups | |
| Swimming groups (swimwalk/run/turn, swim attack/hit/knockdown/knockout/death) | missing | 23 groups | Slaughterfish placed but still |
| jump and weapon jump variants | missing | 5 groups | |
| spellcast (self/touch/target), spellturnleft/right | missing | | |
| handtohand, weapononehand, weapontwohand: chop/slash/thrust | done | | Sub-range clips |
| weapontwowide, bluntonehand, blunttwohand | missing | weapontwowide in 6 files | Blunt groups do not exist in the data (correction) |
| bowandarrow, crossbow, throwweapon (shoot) | partial | | First person; NPCs swing instead |
| Creature attack1–3 | done | | |
| Equip/unequip sections; torch | missing | 96 equip keys, torch in 6 files | |
| Hit reactions hit1 | done | | |
| hit2–hit5 | missing | | |
| knockdown | done | | |
| knockout | missing | | |
| death1 | done | | |
| death2–death5, deathknockdown, deathknockout | missing | | |
| Inventory doll poses | missing | 4 groups | |
| shield (block), pickprobe | partial | 12 block keys | First person |
| containeropen/containerclose; activator idle/death | missing | | |
| Creature-specific groups present in their .kf | partial | | Only the common groups are imported |
| Text keys: group start/stop | done | | |
| Text keys: attack phases (start, min/max attack, hit, min hit, release, follow small/medium/large) | partial | | start, hit, small follow stop used |
| Text keys: shoot phases | missing | 20 each | |
| Text keys: equip/unequip phases | missing | | |
| Text keys: spellcast phases (self/touch/target start/release/stop) | missing | | |
| Text keys: block start/hit/stop | missing | 12 | In data, not in the checklist (added) |
| Text keys: "sound: id" | missing | 494 | |
| Text keys: "soundgen: type" (with volume/pitch) | done | 7,290 | `AshSoundGen.cpp` notifies |
| blink and talk keys (facial animation) | done | 334 / 334 | `UAshPoseComponent::Face`; the mouth follows the loudness of the voice |
| Hit/knockdown/death completion keys | partial | | Hit and death clips run to their stop key |
| Groups that always loop (movement, turning, idles, torch, jump, inventory) | partial | | Idle, walk, run, turn loop |
| Body regions animate independently (legs, torso, left arm, head) | missing | | Single-node playback |
| Priorities: upper-body attacks over walking legs | missing | | |
| Movement speed from root motion, scaled with a cap | partial | | Walk speed from root motion (`AshWanderComponent.cpp`); no scaling cap |
| PlayGroup / LoopGroup with start modes | partial | ×104 / ×6 | Idle groups of people only |
| SkipAnim | missing | ×0 | |
| Animation timing continues off-screen | partial | | Components tick when the cell is loaded |
| First-person arms and held items with 1st-person animation | partial | | Original arms and weapon (`AshFirstPerson.cpp`); no torch, lockpick, bow or spell poses yet |
| Switching 1st/3rd person keeps animation state | missing | | No third person |
| NPC body assembly from BODY parts (head … feet, tail, 1st-person parts) | partial | 1,387 BODY | Done for 3rd person at import (→ runtime, step 5); no 1st-person parts |
| Race and sex choose skin parts; female falls back to male | done | | `resolveNpc` |
| Armour and clothing replace parts per slot; armour over clothing; robes and skirts | partial | | NPCs dressed at import from NPCO; player not shown |
| Helmets and hoods hide hair/head | missing | | |
| Beast races: no boots, tails, helmet limits | partial | | Tails done; equipment limits missing |
| Vampire head parts | missing | | |
| Werewolf body (WerewolfHead, WerewolfHair, skin item) | missing | | |
| Weapon on Weapon Bone; shield, quiver, arrow bones | partial | | Weapon only, when fighting |
| Held light in the left hand | missing | | |
| NPC height/weight scale from race | done | | (guess on axes) |
| Biped creatures equip weapons/shields/armour if flagged | missing | | CREA flags not decoded |
| Creatures missing some groups cope | partial | | Missing clips skipped; not checked widely |
| Flying and swimming creatures animate without walking | partial | | Idle only; they do not move |

## 5. Physics and movement

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Collision with static world from collision data or render geometry | done | | Complex-as-simple (→ runtime collision, step 3) |
| Meshes with no collision node fall back to render geometry | done | | |
| Actor collision as upright capsules from model bounds; no overlap | done | | Query-only capsules (importer.md §8) |
| Actors stand on top of other actors without sliding off | missing | | |
| Gravity with a maximum fall speed | done | | Engine character movement |
| Step up ledges and poor stairs | done | | 45 cm step |
| Slide along walls; too-steep slopes not walkable | done | | 50° |
| Jump height from Acrobatics, Jump effect, encumbrance, fatigue; costs fatigue, trains Acrobatics | partial | | Jump height from Acrobatics and the Jump effect; not from load or fatigue |
| Air control | done | | Engine default |
| Falling damage reduced by Acrobatics; trains Acrobatics | done | | |
| Slow Fall | partial | ×7 | Falls slowly; interaction with fall damage not checked |
| Levitation; DisableLevitation/EnableLevitation | done | ×26 effects; ×3 / ×2 | |
| Swimming: float past a depth, Athletics and Swift Swim speed, no jumping | partial | | Remaster swimming (`AshPlayer.cpp`); no stat-based speed |
| Swim controls (look to dive, rise) | done | | |
| Drowning: breath meter, damage, Water Breathing | partial | | Twenty seconds of air with a warning, then damage; no meter |
| Water Walking (and the underwater casting rule) | done | ×11 | |
| Movement speeds from stats and load for walk/run/sneak/swim/fly; creature speeds | partial | | Player speed from Speed and Athletics; swim speed and actors not from stats |
| Encumbrance slows; over-encumbered cannot move | partial | | Feather and Burden count; over the limit you cannot move; no slowing below it |
| Animated doors collide while turning | done | | |
| Toggle player collision (TCL); player still blocks others | partial | | Dev fly toggles both (F10) |
| Projectiles fly and collide; gravity for physical ones | done | | Arrows, bolts, thrown, spell bolts |
| Projectiles stick or drop for recovery | partial | | Half can be recovered from the body |
| Ray casts for line of sight, activation, crosshair | done | | Activation and crosshair traces |
| Activation distance limit (iMaxActivateDist); Telekinesis extends it | partial | | Fixed 3 m (remaster); no Telekinesis |
| Actors below the world are placed safely | missing | | |
| Teleport/spawn safety onto ground | done | | Door arrival sweep |
| Moving platforms carry the player (Move/Rotate objects) | missing | | Boats bob via Move/Rotate; carrying not checked |
| Actors far from the player keep updating plausibly | missing | | |
| GetStandingPC | done | ×13 | Trace below the player |
| GetStandingActor, GetCollidingPC, GetCollidingActor | partial | ×1 / ×2 / ×1 (TR) | By bounding box |
| HurtStandingActor, HurtCollidingActor | done | ×2 / ×3 | |
| Collision box/grid/world toggles (debug) | missing | ×0 | Debug only |
| Hit and proximity distance from bounds, not straight distance | partial | | Reach from closest bounds point (remaster) |
| Simple original line-of-sight test that content depends on | partial | GetLOS ×2 | GetLOS by a single trace |
| Fall (make actor fall) | missing | ×3 | |

## 6. Player

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Move, strafe, mouse look, jump, run (hold) | done | | `AshPlayer.cpp`; no project input mappings |
| Sneak (toggle or hold), crouched stance, slower | partial | | Hold Left Ctrl; no sneak animations in view |
| Run/walk toggle, auto-run | done | | |
| Activate (E) | done | | Doors, people, items, containers |
| Ready weapon (F), attack | done | | `AshCombat.cpp` |
| Ready magic, cast | partial | | Cast key and magic menu; no ready-magic stance |
| Change view (1st/3rd) | missing | | |
| Journal (J), inventory (I/Tab) | done | | |
| Quick save/load | done | | F5 / F9 |
| Quick keys 1–10; assigning; previous/next weapon and spell | done | | |
| Rest key and menu | done | | T, and beds (ShowRestMenu) |
| Screenshot | partial | | Dev command `Ash.Shot` only |
| Controller support and key rebinding | partial | | Gamepad supported with on-screen prompts, untested on hardware; no rebinding |
| Camera modes: 1st person, 3rd person, vanity, preview | partial | | First person only |
| Script forces 1st/3rd person (PCForce1stPerson etc.) | partial | ×0 | No third person |
| Camera collides with world (NCC blocks only the camera) | missing | | |
| Sneak detection; sneak icon when undetected | partial | | Distance, facing, skill and movement; no icon |
| Running costs fatigue; walking does not | partial | | Rule in `ash::combat`; not checked in play |
| Encumbrance limit from Strength; Feather/Burden | partial | | Carrying capacity with Feather and Burden |
| Inventory: weight, value, condition, charge; categories | partial | | Weight and value; no condition, charge or categories |
| Equipping: one per slot, immediate | done | | `AshInventory.cpp` |
| Equip limits: two-handed blocks shield, beasts and footwear/helmets, broken items | missing | | |
| Equip sounds | missing | | |
| Using items: potions, ingredients, books, scrolls, tools, soul gems | partial | | Books, potions, ingredients, scrolls, tools, apparatus, soul gems; some special items unchecked |
| Resting and waiting, where allowed (not illegal cells, enemies, air, water) | partial | 717 no-sleep cells | Refused only with enemies fighting you |
| Rest interruption by region sleep creature | partial | 13 regions | Region sleep creature can wake you; frequency is our own |
| Sleeping restores health, magicka, fatigue | done | | |
| Level-up on rest after enough skill increases | done | | Taken on waking; T rests |
| Travel services (strider, boat, guild guide, expansion transports); time and followers | partial | 38 NPCs, 117 destinations | Fare and hours; followers not brought |
| GetPCInJail, GetPCTraveling, GetPCSleep | partial | ×2 (BM) / ×2 (BM) / ×14 | GetPCSleep done; GetPCInJail and GetPCTraveling read 0 |
| Disable/enable player controls, fighting, jumping, looking, magic, view switch | done | ×22 / ×21 … | `FControls` (AshCharacter) |
| Force run/sneak/jump/move-jump and their Clear/Get | missing | ForceRun ×2, ForceSneak ×12, ClearForceSneak ×23 | Others ×0 |
| Disable menus in cutscenes | partial | | Menu enables done; ToggleMenus ×0 |
| Hand-to-hand when nothing is equipped | done | | Fists |
| Crosshair name; owned items in red | partial | | Name, weight, value; no ownership |
| Pick up items | done | | |
| Drop items into the world; place items | done | Drop ×6 | |
| Dragging an item puts it in the inventory at once (scripts check then) | n/a | | Click-to-move UI; pick-up already adds at once |
| GetPCRunning, GetPCSneaking, GetPCJumping | partial | ×0 / ×2 (TR) / ×0 | GetPCSneaking |
| WakeUpPC | done | ×24 | |

## 7. Character and stats

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Eight attributes | done | | `ash/character` |
| 27 skills, three specialisations, governing attributes | done | 27 SKIL | |
| Derived health, magicka, fatigue | done | | `makeCharacter`, `recompute` |
| Carrying capacity | missing | | |
| Health gain per level from Endurance at that time | partial | | `recompute` approximates (exact only if Endurance unchanged) |
| Fatigue affects chances; regenerates; zero fatigue knocks out | partial | | Regeneration and damage scaling; no knockout |
| Skill progress by use with use types, specialisation and major/minor | done | | `useSkill`; weapon and armour uses wired |
| Other skill uses (magic schools, Security, Sneak, Athletics, Acrobatics…) | partial | | Weapons, armour, magic schools, Athletics, Acrobatics, Enchant, Alchemy and more; Sneak and Security not checked |
| Skill increase message; level progress counter | done | | "Your Long Blade skill increased to …" |
| Level-up with attribute choice and multipliers | n/a | | Remastered: attribute gains from skill use, no multipliers (PLAN.md §5) |
| Remastered level-up (attribute gains from skill use, perks) | done | | All skills count (1.5/1.25/1); three attributes chosen at level-up; no perks yet |
| Skill training by NPCs | done | 308 trainers | Top three skills; capped by the trainer and the governing attribute |
| Skill books raise a skill on first read | done | 144 | |
| Races: base attributes, skill bonuses, height/weight | done | 10 RACE | |
| Racial and birthsign spells, abilities, powers take effect | partial | | Abilities and powers work; effects the engine lacks do nothing |
| Classes: preset | done | 21 playable | |
| Custom class; class by questions | missing | | Questions need fallback texts |
| Birthsigns (13) | partial | 13 | Spells and abilities granted |
| Reputation: rises with promotions and quests; capped; affects disposition | partial | ModReputation x236, condition x47 | Kept and tested by dialogue; not yet capped or applied to disposition |
| Faction membership, rank, faction reputation, promotion thresholds | done | ModPCFacRep x576, PCRaiseRank x115 | |
| Disposition from race, faction, reputation, personality, crime, clothing, persuasion | partial | 9,419 INFO filter | Race, faction, personality, bounty, drawn weapon, persuasion; no reputation or clothing |
| Expulsion and PCClearExpelled | done | PcExpelled x419, PCClearExpelled x28 | Script functions; crimes against your own faction do not expel yet |
| Vampirism: disease to vampire, clans, sun damage, hostility, PcVampire | missing | PcVampire ×205, VampClan in 75 conditions | PCVampire global is set by content scripts |
| Werewolf (BM) | missing | | See §18 |
| Corprus progression, immunity | missing | PcCorprus ×16 | |
| Common and blight diseases with resistances | missing | 24 + 5 SPEL; conditions ×83 / ×24 | |
| NPC autocalc stats from race, class, level | done | 1,943 autocalc | `statsFor` |
| NPC autocalc spells by school skill and cost (record order) | missing | | |
| Creature stats from the record (incl. soul) | done | 432 CREA | |
| Base vs modified layers (Fortify/Drain/Damage/Restore) | missing | | Needs magic |
| Attribute and skill caps; values above 100 | partial | | No caps enforced either way |
| Stats window values | partial | | HUD bars and chargen review; see §15 |
| Player attribute changes by script take effect | partial | ModStrength ×9 … | Logged, not applied (inventory §2) |

## 8. Combat

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Melee chop/slash/thrust; hold to charge power | done | | `AshCombat.cpp`; attack type follows movement |
| "Always use best attack" option | missing | | |
| Reach: hits only within reach and in front | done | | 1.7 m × reach + 0.4 m, 40° (remaster) |
| Hit chance (skill, Agility, Luck, fatigue, Fortify Attack, Blind, Sanctuary) | n/a | | Remastered: hits always connect (PLAN.md §5); Blind/Sanctuary/Fortify Attack must become damage or stagger terms |
| Damage from weapon, attack type, stats, condition, sneak attack, difficulty | partial | | Weapon, type, stats and wear; no sneak attack or difficulty |
| Armour reduces damage; armour and Unarmored skills; armour wears | partial | | Armour reduces damage and wears; skills count |
| Shield effect adds armour rating | partial | ×35 | Shield effects handled by the magic system; not checked in play |
| Weapon and armour condition drop on hits; broken items unusable | partial | | Wear lowers damage and protection; tracked per item type; nothing becomes unusable |
| Blocking with a shield (animation, Block skill, shield damage) | partial | | Active block; no shield wear or NPC animation |
| Knockdown from strong hits | done | | `applyHit` |
| Knockout at zero fatigue; hits on knocked-out actors | missing | OnKnockout ×5 | |
| Paralysis freezes; attacks on paralysed actors | missing | | Needs magic |
| Hand-to-hand damages fatigue unless knocked out or werewolf (WerewolfClawMult) | partial | | Fatigue first; no werewolf |
| Sneak attacks and criticals with message | done | | Four times damage when unnoticed |
| Ranged: bows and crossbows need ammo; thrown weapons | done | 17 bows, 3 crossbows, 40 thrown, 86 ammo |  |
| Projectile damage = launcher + ammo; enchanted ammo | partial | | Ammunition enchantments do nothing |
| Ammo recovery into the target's inventory | missing | | |
| On-strike enchantments consume charge | done | 171 strike ENCH | |
| Silver and enchanted weapons vs normal-weapon resistance | missing | 74 silver (BM), 519 ignore-resist | |
| Creature attacks with their own damage ranges | done | | |
| Creatures casting spells or using weapons | missing | | |
| Combat AI choosing melee, ranged, spells, potions, items | partial | | Melee, ranged and spells; no potions or items |
| Flee at low health / Demoralize | partial | | Flee; no Demoralize |
| Talking to a hostile or yielding actor to end the fight | partial | | Arrest talk works; general yield not checked |
| Summoned creatures fight for the summoner, vanish with an effect | partial | | Summons fight and are sent back; visuals not verified |
| Bound weapons and armour | partial | | Bound items appear and are removed; armour not tested in play |
| Allies and followers join fights | partial | | Followers exist; joining fights not verified |
| Friendly fire tolerance (friendly hits), not saved | missing | FriendHit ×80 | |
| Attacking a peaceful NPC is assault and starts combat | done | | |
| Death: animation, lootable corpse | done | | Death1 only |
| Corpse disposal from the container window | missing | | |
| Difficulty slider | missing | | |
| Combat music | done | | Battle tracks while someone is fighting you (`AshMusic.cpp`) |
| Weapon swish, armour hit sounds, Health Damage | partial | | Hit sounds done; swish missing |
| Combat ends: dead, fled, out of range, StopCombat | done | | Gives up beyond 40 m |
| Player death screen to load menu | partial | | Loads the newest save; no menu |
| AI projectiles lead targets horizontally only | n/a | | Original limitation; our aim is a design choice |

## 9. Magic

The runtime is `AshMagic` over `ash/magic` (spec/rules.md §8). Spells whose effects do nothing yet are marked so in the game and cannot be bought.

### 9.1 Core

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Spells of up to 8 effects: range, area, duration, magnitude, skill/attribute | done | 1,068 SPEL | `SpellData`, `ash::magic` |
| Magic effect records (school, cost, flags, visuals, sounds) | partial | 142 MGEF | Decoded; visuals and sounds unused |
| Casting chance (school skill, Willpower, Luck, fatigue, Sound, cost); failure | done | | Replaced: no failure (PLAN.md §5) |
| Magicka cost; always-succeeds flag; powers once a day | done | 20 powers |  |
| Abilities, diseases, curses as constant effects | done | 93 abilities, 29 diseases; curses ×0 | Player and actors |
| Touch spells hit the target in reach; target spells as bolts; area effects | done | | Bolts are plain glowing balls |
| Effects on objects (Lock, Open, Telekinesis) | partial | | Lock and Open; no Telekinesis |
| Stacking per source; recast replaces | done | |  |
| Magnitude rolled per cast | done | |  |
| Resistances and weaknesses | partial | | Elements, magicka and paralysis |
| Spell absorption | missing | ×32 | |
| Reflect | missing | ×51 | |
| Unreflectable/unabsorbable effect flags | missing | | From MGEF |
| Dispel by chance | partial | | Removes all timed effects |
| Caster-linked effects end on caster death | missing | | |
| Magicka regenerates only by rest or effects; Atronach blocks | partial | | Rest and effects; Atronach not blocked |
| Ready a spell or enchanted item; casting animation times the effect | partial | | Picked in the magic menu; no casting animation |
| Active effects on HUD and in the magic menu | partial | | Magic menu only |
| Effect sounds and visuals per school | partial | | School cast and hit sounds, sparks and light; no looping bolt sound |
| NPCs cast in combat and to heal | done | | No casting visuals |
| Cast and ExplodeSpell from scripts | partial | ×132 / ×5 | Cast only |
| Area spells never affect their caster | done | |  |
| Spell crimes attributed to the player | done | | Assault and murder |
| No effects applied while menus are open | done | |  |
| Touch explosions placed at a fraction of actor height | missing | | |
| Effects recorded per actor for GetEffect / GetSpellEffects | done | ×32 / ×3 |  |
| AddSpell / RemoveSpell / GetSpell bookkeeping | done | ×234 / ×91 / ×58 | |
| Instances of one base actor share its spell list | missing | | Our lists are per reference |
| Bought spells from merchants | done | 97 sellers | Unimplemented effects cannot be bought |

### 9.2 Spellmaking, enchanting, alchemy

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Spellmaking at a spellmaker | done | 44 NPCs | |
| Enchanting: item + filled soul gem + known effects; four types; capacity; chance; service fee | partial | 24 enchanters | Enchanting by self or enchanter; no failure chance (Remastered); not tested with every item type |
| Constant effect needs a strong soul | done | | |
| Enchanted item charge; when-used cost reduced by skill; slow recharge | partial | 184 refs with charge | Charge is per item type, not per item |
| Recharging with soul gems | missing | | |
| Scrolls cast once and consumed | done | 318 scrolls |  |
| Soul trap into the smallest fitting gem; Azura's Star reusable; no NPC souls | partial | 7 soul gems, 30 placed with souls | Smallest fitting gem; Azura's Star not reusable |
| Alchemy with apparatus; visible effects by skill; strength by skill, Int, Luck, quality | partial | 27 APPA | Alchemy window with apparatus and Int/Luck/skill; balance pass pending |
| Eating ingredients applies their first effect | done | 133 INGR |  |
| Potions apply at once | done | 266 ALCH |  |
| Enchantment records | done | 796 ENCH | `EnchantmentData` |
| Potion and ingredient effect lists | done | |  |

### 9.3 Magic effects

Effect numbers and counts are from inventory §5 (uses across SPEL, ENCH, ALCH, INGR). All missing.

| Feature | Status | Data use | Notes |
|---|---|---|---|
| 0 Water Breathing | partial | 14 | Stops drowning; not checked in play |
| 1 Swift Swim | done | 14 |  |
| 2 Water Walking | done | 11 |  |
| 3 Shield | done | 35 |  |
| 4–6 Fire, Lightning, Frost Shield | done | 27 / 28 / 24 |  |
| 7 Burden, 8 Feather | partial | 34 / 21 | Change carrying load; not checked in play |
| 9 Jump | done | 9 |  |
| 10 Levitate | done | 26 |  |
| 11 Slow Fall | partial | 7 | Falls slowly; there is no fall damage yet |
| 12 Lock, 13 Open | done | 5 / 10 |  |
| 14–16 Fire, Shock, Frost Damage | done | 71 / 60 / 69 |  |
| 17–21 Drain Attribute, Health, Magicka, Fatigue, Skill | done | 239 / 43 / 43 / 49 / 70 |  |
| 22–26 Damage Attribute, Health, Magicka, Fatigue, Skill | done | 104 / 70 / 12 / 39 / 1 |  |
| 27 Poison | done | 69 |  |
| 28–36 Weakness to Fire, Frost, Shock, Magicka, Common, Blight, Corprus, Poison, Normal Weapons | partial | 17 / 10 / 10 / 7 / 3 / 1 / 2 / 9 / 1 | Elements, magicka and poison |
| 37–38 Disintegrate Weapon, Armor | missing | 9 / 15 | Needs condition |
| 39 Invisibility (broken by acting) | partial | 26 | Seen less well by actors; breaking on every action not checked |
| 40 Chameleon | partial | 36 | Lowers detection; no translucency |
| 41 Light | done | 12 |  |
| 42 Sanctuary | done | 16 | Less damage taken (spec/rules.md §8) |
| 43 Night Eye | done | 27 |  |
| 44 Charm | done | 7 |  |
| 45 Paralyze | done | 59 |  |
| 46 Silence | done | 15 |  |
| 47 Blind | missing | 27 | Remastered: no hit roll, needs a new meaning |
| 48 Sound | missing | 9 | |
| 49–50 Calm Humanoid, Creature | done | 4 / 4 |  |
| 51–52 Frenzy Humanoid, Creature | done | 6 / 4 |  |
| 53–54 Demoralize Humanoid, Creature | missing | 11 / 8 | |
| 55–56 Rally Humanoid, Creature | missing | 6 / 4 | |
| 57 Dispel | partial | 25 | Removes all timed effects |
| 58 Soultrap | done | 7 | |
| 59 Telekinesis | missing | 10 | |
| 60 Mark, 61 Recall | done | 5 / 6 |  |
| 62 Divine, 63 Almsivi Intervention | done | 3 / 4 |  |
| 64–66 Detect Animal, Enchantment, Key | missing | 14 / 11 / 12 | Need the map; MGEF 64 changed by BM |
| 67 Spell Absorption | missing | 32 | |
| 68 Reflect | missing | 51 | |
| 69–73 Cure Common, Blight, Corprus, Poison, Paralyzation | partial | 29 / 18 / 2 / 22 / 8 | All but corprus |
| 74–78 Restore Attribute, Health, Magicka, Fatigue, Skill | done | 139 / 81 / 22 / 49 / 54 |  |
| 79–82 Fortify Attribute, Health, Magicka, Fatigue | done | 300 / 32 / 28 / 22 |  |
| 83 Fortify Skill | done | 414 |  |
| 84 Fortify Maximum Magicka | done | 9 |  |
| 85–89 Absorb Attribute, Health, Magicka, Fatigue, Skill | done | 47 / 12 / 4 / 9 / 1 |  |
| 90–99 Resist Fire, Frost, Shock, Magicka, Common, Blight, Corprus, Poison, Normal Weapons, Paralysis | partial | 35 / 41 / 29 / 38 / 28 / 8 / 11 / 27 / 10 / 24 | Elements, magicka, paralysis |
| 100 Remove Curse | missing | ×0 | Unused by the masters |
| 101 Turn Undead | missing | 9 | |
| 102–116 Summon Scamp, Clannfear, Daedroth, Dremora, Ancestral Ghost, Skeletal Minion, Bonewalker, Greater Bonewalker, Bonelord, Winged Twilight, Hunger, Golden Saint, Flame/Frost/Storm Atronach | partial | 2–7 each | Summons appear and fight; visuals not verified |
| 117 Fortify Attack | missing | 31 | Remastered: no hit roll, needs a new meaning |
| 118–119 Command Creature, Humanoid | missing | 9 / 8 | |
| 120–125 Bound Dagger, Longsword, Mace, Battle Axe, Spear, Longbow | done | 2–5 each | |
| 127–131 Bound Cuirass, Helm, Boots, Shield, Gloves | partial | 3–6 each | Equip and unequip; not tested in play |
| 126 Extra Spell (must not break) | missing | ×0 | |
| 132 Corprus | missing | 4 | |
| 133 Vampirism | missing | 2 | |
| 134 Summon Centurion Sphere | missing | 1 (MW) | Morrowind.esm, not Tribunal (correction) |
| 135 Sun Damage | missing | 2 | |
| 136 Stunted Magicka | missing | 1 | |
| 137 Summon Fabricant (TR) | missing | 1 | |
| 138–140 Call Wolf, Call Bear, Summon Bonewolf (BM) | missing | 1 each | |
| 141–142 Summon Creature 04/05 slots | missing | ×0 | Unused by the masters |

## 10. AI

| Feature | Status | Data use | Notes |
|---|---|---|---|
| AI settings Hello, Fight, Flee, Alarm per actor | partial | AIDT on every actor | Fight, Flee and Alarm used; Hello unused |
| Set/Mod/Get Fight | partial | SetFight ×630, ModFight ×135 | Actors that are loaded; not saved |
| Set/Mod/Get Hello | partial | SetHello ×81 | Accepted as a no-op |
| Set/Mod/Get Flee, Alarm | missing | SetFlee ×10, ModFlee ×3, GetFlee ×1, SetAlarm ×9 | |
| Hostility decision from Fight, disposition, distance, crimes | partial | | Fight and distance (`AshCombat.cpp`, remaster) |
| Package stack; first unfinished runs | partial | | One package at a time (`AshWanderComponent.cpp`) |
| Wander near the start with idle chances, path points, repeat, duration | partial | AI_W 2,941 NPC + 369 CREA | Straight lines; no duration, repeat or time of day |
| AIWander from scripts with idle chances | partial | ×255 | Range only |
| Travel to a position | partial | AI_T 149 NPC + 26 CREA; AITravel ×96 | Script only; record AI_T not decoded |
| Escort the player, waiting; to a cell | partial | AI_E 1; AIEscort ×5 | Straight line; AIEscortCell ×0 |
| Follow a target for a duration; to a cell; spacing; first follower closest | partial | AI_F 83 + 17; AIFollow ×115, AIFollowCell ×20 | Followers cross doors and travel with the player; no spacing |
| Activate package (walk to and activate) | missing | AIActivate ×0 | AI_A in records |
| GetAIPackageDone, GetCurrentAIPackage | done | ×99 / ×53 | |
| Greeting: turn to the player within Hello distance, hello voice, idle2 | missing | | No greeting or hello voice |
| Idle chatter voice lines | missing | Voice DIAL 17 | |
| Pathfinding on path grids; doors; around actors | partial | 1,386 PGRD | Grids; doors not opened, no crowd avoidance |
| Actors open doors; followers follow through doors | partial | | Unlocked swinging doors opened when walked into (untested); followers follow through load doors |
| Detection of a sneaking player (Sneak, Agility, Luck, distance, facing, sight, Chameleon, Invisibility) | partial | GetDetected ×13, Detected ×4 | No Chameleon or Invisibility yet; GetDetected missing |
| Line of sight and eye level (GetLOS, GetLineOfSight) | missing | ×2 | |
| Combat AI: target, approach, attack, spells, potions, strafing, flee, pursue | partial | | No potions or strafing |
| Unreachable targets do not stick the AI | partial | | Gives up beyond 40 m; blocked 3 s slips through |
| Surfacing to breathe | missing | | |
| Fleeing from strong enemies | missing | | |
| Guards pursue criminals | partial | | Arresting guard walks over |
| Companions share inventory (Companion local) | partial | | Followers exist; no shared inventory |
| Stop AI far from the player; scripts still run | partial | | Cells unload; per-actor range not used |
| ToggleAI | missing | ×0 | Debug |
| Turn to face the player in dialogue; Face | partial | Face ×6 (TR) | Script Face works |
| No vanilla schedules beyond scripts | done | | Scripts drive routines; PLAN.md wants schedules later |
| Summons follow and fight for the summoner | partial | | Summons follow and fight |
| Vampire and werewolf hostility on sight | missing | | |
| Lava avoidance (not needed beyond collision) | n/a | | Not in the original beyond collision |
| Refuse dialogue at low disposition | missing | | |
| Alarm: witnesses report, guards respond | done | | `witnessReports` |
| Reaction to being hit; friendly fire then combat | partial | | Fights back at once; no tolerance |
| Calm, Frenzy, Demoralize, Rally, Command override AI | missing | | Needs magic |
| AI travel gives up when stuck near the destination | partial | | Settles if off-floor; 3 s slip-through |
| Wander origin kept when changing cells | missing | | |
| GetTarget | done | ×36 | |
| StartCombat / StopCombat | done | ×572 / ×141 | |

## 11. Crime

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Assault and murder | done | | `AshCombat.cpp` |
| Theft of owned items | done | 42,338 NPC-owned, 2,745 faction-owned, 35 global-owned refs | |
| Pickpocketing (chance by Sneak, value, weight) | done | | From behind only; skill against value and weight, no dice |
| Trespass: picking locks on owned doors/containers | missing | | |
| Werewolf transformation in view | missing | | |
| Attacking with spells; spell crimes on the player | missing | | |
| Witnesses must detect the player | partial | | Within 20 m with line of sight; no sneak detection |
| Bounty amounts from GMSTs | done | | `ash/combat/Crime` |
| Bounty above threshold: guards attack; below: arrest | partial | | Arrest at any bounty; threshold attack missing |
| Guards: pay, jail, resist; Thieves Guild discount and turn-in | done | | Via the guards' own dialogue |
| PayFine removes stolen items; PayFineThief keeps them | done | ×4 / ×10 | Stolen items are destroyed, not returned |
| Jail: time passes, skills change, teleport to nearest prison marker, goods confiscated | partial | GoToJail ×2 | Days pass; released outside; no skill changes or marker |
| Ownership by NPC or faction (min rank) for items, containers, doors | partial | | Items and containers; doors and beds free to use |
| Stolen flag; owner's merchants refuse; stolen_goods chest | partial | | Merchants refuse their own stolen goods; no stolen_goods chest |
| Murdering a faction member: expulsion; persistent blood bounty | missing | | |
| Expulsion with dialogue reflecting it | partial | | PCExpell and the dialogue condition; no crime-driven expulsion |
| Crime globals: CrimeGoldDiscount, CrimeGoldTurnIn, PCHasCrimeGold, PCHasGoldDiscount, PCHasTurnIn | partial | | All but PCHasGoldDiscount kept up to date |
| Crime voice lines (thief, intruder, attack) | missing | | |
| Crimes against hostile actors are not crimes | done | | Only actors not fighting |
| SetPCCrimeLevel, GetPCCrimeLevel, ModPCCrimeLevel | done | ×53 / ×48 / ×0 | |
| Witnesses lose disposition | missing | | |
| Fines removing a reputation for Thieves Guild members | done | | Via guild dialogue (content) |
| GetPCInJail | missing | ×2 (BM) | |
| ClearForceSneak / ForceSneak | missing | ×23 / ×12 | |

## 12. Dialogue and journal

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Dialogue opens on activating an NPC or talking creature | done | | `AshDialogue.cpp` |
| Greeting from Greeting 0–9 by filters | done | 20 greeting DIALs | |
| Known topics; best matching response | done | 2,182 topics | |
| Hyperlinks: known topic names in text, longest first; AddTopic | done | AddTopic ×274 | `ash/dialogue/Session` |
| Response order: INFO linked list and plugin merge | done | 36,954 INFO | Masters; plugin merge with ESPs unverified |
| Filters: speaker ID, race, class, faction, rank, cell, sex, disposition | done | | |
| Filters: player faction and rank | done | 2,241 / 944 INFOs | |
| Conditions: Health Percent, PC Level, PC Health Percent, PC Health, PC attributes, PC skills, PC Sex, PC Clothing Modifier, PC Crime Level, Same Sex, Same Race, Level, Talked To PC, Choice | done | 5,171 conditions | |
| Conditions: PC Magicka, PC Fatigue | done | ×0 | |
| Conditions: Reaction Low/High, Rank Requirement, Reputation, PC Reputation, PC Expelled, Same Faction, Faction Rank Difference | partial | 4+2+131+47+37+419+551+139 | Reaction, rank, reputation, expelled, faction conditions evaluated |
| Conditions: PC Common Disease, PC Blight Disease, PC Corprus, PC Vampire | missing | 83+24+16+205 | Read 0: diseases cannot be caught and there is no vampirism |
| Conditions: Attacked, Creature Target, Friend Hit, Should Attack | partial | 9+116+80+4 | Attacked done; Creature Target, Friend Hit, Should Attack read 0 |
| Condition: Werewolf (BM), PC Werewolf Kills | missing | 7 / ×0 | |
| Condition: Detected | done | 4 | |
| Condition: Alarmed | partial | 21 | True only for the arresting guard |
| Condition: Weather | done | 91 | |
| Conditions: Fight, Hello, Alarm, Flee | done | ×0 | |
| Variable conditions: Global, Local, NotLocal, Journal, Item, NotId, NotFaction, NotClass, NotRace, NotCell | done | 29,495 − Dead | |
| Variable condition: Dead count | done | 1,956 | |
| Comparison operators | done | | |
| Text variables: %PCName, %PCRace, %PCClass, %Name, %Race, %Class, %Faction, %Rank, %Cell, %PCCrimeLevel, ^global | done | | |
| Text variables: %PCRank, %PCNextRank, %NextPCRank | done | 456 / 4 / 94 | |
| Globals in text show live values | partial | | Crime globals live; others their starting value |
| printf formats (%.2f, %.0f) in message boxes | done | 23 | VM formatter |
| Result scripts run in the speaker's context | done | 17,144 | |
| Choice | done | ×1,440; condition ×2,812 | |
| Goodbye | done | ×1,889 | |
| ForceGreeting | done | ×161 | |
| ClearInfoActor | done | ×56 | |
| Persuasion: Admire, Intimidate, Taunt, Bribe | done | 11 persuasion DIALs | |
| Persuasion near-success raises no disposition (original bug) | n/a | | We won't copy the bug |
| Service Refusal and Info Refusal | partial | | Service Refusal asked before services; Info Refusal not checked |
| Services by class/record flags: barter, spells, training, spellmaking, enchanting, repair, travel, companion, persuasion | partial | 650 NPCs, 130 creatures | Barter, spells, training, spellmaking, enchanting, repair, travel, persuasion; no companion share |
| Disposition changes; disposition bar | partial | ModDisposition ×1,819, SetDisposition ×164 | Bar and number while talking, with what changed; persuasion does not wear off |
| Voiced responses play their file | done | 6,264 voiced INFOs | `AshVoice.cpp` (→ runtime, step 6) |
| Lip/talk animation | missing | | |
| Voice DIAL lines (Hello, Idle, Attack, Flee, Hit, Thief, Intruder) | partial | 17 voice DIALs | `AshChatter.cpp`, with subtitles; Intruder is never said |
| Creature dialogue | partial | | Same path; not checked |
| Window: name, history with links | done | | `AshDialogueWindow.cpp` (remaster) |
| No dialogue with hostile actors except yield cases | partial | | Not enforced in general |
| MessageBox with buttons; GetButtonPressed | done | ×432 / ×76 | `AshMessages.cpp` |
| Say / SayDone with subtitle | done | ×199 / ×79 | |
| Journal entries; Journal instruction | done | ×4,472 | |
| SetJournalIndex | done | ×0 | |
| GetJournalIndex | done | ×1,452 | |
| Quest name and finished flags | done | QSTN 1,238, QSTF 1,644 | Expansion files carry them, also for original quests |
| Quest restart flag | missing | 7 | |
| Journal UI by date; quest view | done | | Three pages; topics heard are links on the pages by date and by topic |
| Topic index (known topics with their responses) | done | | What was said, by whom, on which day; in the save (version 28) |
| FillJournal | missing | ×0 | Debug |
| "Your journal has been updated" | done | | |
| ModReputation / SetReputation / GetReputation | partial | ×236 / ×0 / ×0 | ModReputation works; no cap |
| ModPCFacRep / Get/SetPCFacRep | done | ×576 / ×0 | |
| PCRaiseRank, PCLowerRank, PCJoinFaction, RaiseRank, LowerRank, GetPCRank | done | ×115 / ×0 / ×15 / ×2 / ×0 / ×43 | |
| PCExpell, PCExpelled, PCClearExpelled | done | ×11 / ×1 / ×28 | |
| ModFactionReaction / Set / Get | partial | ×19 / ×0 / ×0 | ModFactionReaction; affects dialogue conditions, not disposition |
| SameFaction function | done | ×0 | |
| ShowMap | partial | ×543 | Marks the world map and compass |
| Dialogue variable `Companion`, `NoLore` via Local/NotLocal | done | NotLocal ×3,086 | NoLore is a content convention |

## 13. Scripting

### 13.1 Language and runtime

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Compile from source text (SCTX); original bytecode ignored | done | 1,231 scripts, 17,144 fragments, 0 failures | `ash/script` Compiler; SCDT deliberately ignored |
| Begin/End; short, long, float locals | done | | |
| set, if/elseif/else/endif, while/endwhile, return | done | | |
| Expressions, calls without parentheses, negative numbers | done | | |
| Explicit references `ID->Function`; `ID.variable` | done | | |
| Global scripts each frame; StartScript / StopScript / ScriptRunning | done | ×251 / ×151 / ×1 | |
| Targeted StartScript on a reference | partial | | Not checked |
| Start scripts (SSCR) from game start; restarted on load | done | 4 | |
| Local scripts on enabled objects in active cells | done | | `AshScripts.cpp` |
| Result scripts run once in the speaker's context | done | | |
| Global variables (GLOB) | done | 143 | Type letter not applied |
| Engine-driven globals: GameHour, TimeScale, DaysPassed | done | | Mapped to the clock |
| Engine-driven globals: Day, Month, Year | done | Day ×66, Month ×24 scripts | |
| Engine-driven crime globals | partial | | See §11 |
| Engine-driven PCKnownWerewolf | missing | 3 scripts, 4 conditions | Content only resets it to 0; the engine must set it |
| Globals set by content, read by the engine: CharGenState, WerewolfClawMult, PCVampire, PCWerewolf, PCRace, Random100 | partial | PCRace 1,019 conditions, Random100 5,295 | Content scripts set them (data); we read CharGenState; WerewolfClawMult unused |
| NPCVoiceDistance (constant, read by 28 scripts) | done | | Its stored value |
| Special locals: OnPCAdd | done | | `AshInventory.cpp` |
| Special locals: OnPCEquip, PCSkipEquip, OnPCHitMe, OnPCDrop, OnPCRepair, OnPCSoulGemUse, Companion, MinimumProfit, StayOutside, AllowWerewolfForceGreeting, ForceSneak | partial | | OnPCEquip, PCSkipEquip, OnPCHitMe; OnPCDrop, OnPCRepair, OnPCSoulGemUse, MinimumProfit, StayOutside absent |
| OnActivate (then Activate for the default) | done | ×281 / ×147 | Activate partial: other activators do nothing |
| OnDeath, OnMurder, OnKnockout | partial | ×251 / ×5 / ×5 | OnMurder = OnDeath; OnKnockout always 0 |
| MenuMode, CellChanged, GetSecondsPassed | done | ×308 / ×218 / ×248 | |
| Lenient parsing (commas, stray tokens, keyword names, odd syntax, syntax errors run as the original did) | done | 0 parse failures | spec/scripts.md tolerance rules |
| Defined execution order; disabled objects' scripts do not run | partial | | Globals then references; carried items keep running |
| Scripts on persistent objects in unloaded cells via explicit references | partial | 9,464 persistent refs | Stand-ins for unloaded references cover common calls |
| Objects deleted by count 0 still exist for scripts | missing | | |
| Console (testing only) | n/a | | Dev `Ash.*` commands instead |

### 13.2 Script functions

Uses are calls across scripts and result fragments (inventory §2). Functions grouped by the checklist's categories; magic, crime, dialogue/journal and AI functions are in their subsystem sections above and §13 only lists the rest.

| Feature | Status | Data use | Notes |
|---|---|---|---|
| PlayGroup, LoopGroup | partial | ×104 / ×6 | Idle groups only |
| SkipAnim | missing | ×0 | |
| COC / CenterOnCell, COE / CenterOnExterior | partial | ×0 | Dev `Ash.Goto`/levels only |
| TestCells, TestInteriorCells | n/a | ×0 | Debug |
| GetInterior | done | ×2 | |
| GetPCCell (name prefix) | done | ×144 | |
| GetWaterLevel, SetWaterLevel, ModWaterLevel | done | ×10 / ×3 / ×1 (TR) | |
| AddItem, RemoveItem, GetItemCount | done | ×1,834 / ×1,295 / ×295 | |
| Equip | done | ×0 | |
| HasItemEquipped | partial | ×2 (BM) | Player only |
| GetArmorType | missing | ×0 | |
| GetWeaponType | done | ×1 (BM) | |
| HasSoulGem, RemoveSoulGem | done | ×85 / ×42 | No soul trap yet, so only gems already filled |
| AddSoulGem, DropSoulGem | missing | ×0 | |
| Drop | done | ×6 | |
| AddToLevCreature, RemoveFromLevCreature, AddToLevItem, RemoveFromLevItem | done | ×0 | Built for plugins on 30 December. Not used by any master (correction) |
| GetHealth/Magicka/Fatigue, Set, Mod, ModCurrent | done | | Generic stat family |
| GetHealthGetRatio (and magicka/fatigue) | done | ×0 | |
| Get/Set/Mod each attribute | done | | |
| Get/Set/Mod each skill | done | | |
| Get/Set/Mod Resist*, WaterBreathing, Chameleon, WaterWalking, SwimSpeed, SuperJump, Flying, ArmorBonus, CastPenalty, Silence, Blindness, Paralysis, Invisible, AttackBonus, DefendBonus | missing | ModResistParalysis ×12, ModResistPoison ×12, ModResistFire/Frost/Magicka ×6 each (BM); GetChameleon ×1, GetParalysis ×1 (TR) | ModResist* and most Get/Set of effect stats read 0 |
| GetCommonDisease, GetBlightDisease | done | ×37 / ×67 | Player only |
| GetEffect, GetSpellEffects, RemoveSpellEffects, RemoveEffects | partial | ×32 / ×3 / ×0 / ×0 | GetSpellEffects and GetEffect; RemoveSpellEffects not checked |
| Resurrect | done | ×16 | |
| ModDisposition, SetDisposition, GetDisposition | done | ×1,819 / ×164 / ×1 | |
| GetLevel | done | ×10 (TR+BM) | |
| SetLevel | partial | ×0 | Actors only |
| GetStat (typo, not a real function) | n/a | ×1 (TR) | Must parse; returns 0 |
| GetDeadCount | done | ×255 | |
| GetRace | done | ×22 | |
| GetWerewolfKills, IsWerewolf, BecomeWerewolf, UndoWerewolf, SetWerewolfAcrobatics | missing | ×3 / ×23 / ×22 / ×7 / ×3 (BM) | |
| GetPCVisionBonus, SetPCVisionBonus, ModPCVisionBonus | missing | ×0 | |
| GetDistance | done | ×313 | Large value across worldspaces not checked |
| SetScale, GetScale, ModScale | partial | ×12 (BM) / ×0 / ×0 | SetScale |
| SetAngle, GetAngle, GetStartingAngle | partial | ×18 / ×17 / ×6 | z axis only |
| SetPos, GetPos | done | ×12 / ×127 | SetPos doesn't skip weather transitions (quirk) |
| GetStartingPos | missing | ×0 | |
| Position, PositionCell | done | ×23 / ×117 | |
| PlaceItem, PlaceItemCell, PlaceAtPC, PlaceAtMe | done | ×37 / ×1 / ×38 / ×6 | |
| Rotate, Move, MoveWorld, SetAtStart | done | ×67 / ×5 / ×7 / ×6 | |
| RotateWorld | missing | ×1 | |
| ResetActors / FixMe | missing | ×0 | Debug |
| Enable, Disable, GetDisabled | done | ×637 / ×919 / ×441 | |
| Lock, Unlock, GetLocked | partial | ×19 / ×17 / ×4 | Doors only |
| SetDelete | done | ×10 (TR+BM) | |
| DontSaveObject | done | ×27 | No-op is acceptable |
| Random, GetSquareRoot | done | ×28 / ×1 | |
| XBox (always false) | missing | ×0 | |
| GetAttacked | partial | ×5 | True while fighting |
| GetWeaponDrawn | partial | ×5 | NPCs: true while fighting |
| GetSpellReadied | missing | ×0 | |
| GetCurrentTime | missing | ×0 | |
| HitOnMe, HitAttemptOnMe | partial | ×7 / ×0 | HitOnMe |
| RepairedOnMe | missing | ×0 | No-op acceptable |
| GetWindSpeed | missing | ×0 | |
| DisableTeleporting, EnableTeleporting | done | ×3 / ×7 | Also levitation |
| PayFine, PayFineThief, GoToJail | done | ×4 / ×10 / ×2 | |
| PlayBink | done | ×53 (50 BM) | needs FFmpeg |
| ChangeWeather, ModRegion (permanent), GetCurrentWeather | done | ×14 / ×14 / ×6 | |
| GetMasserPhase, GetSecundaPhase | done (as drawn, 0 new to 7) | ×0 | |
| ToggleSky and other toggles (ShowVars, BetaComment, OutputRefInfo, ShowSceneGraph, ToggleGodMode, ToggleScripts, ToggleWireframe, ToggleWater, ToggleWorld, TogglePathgrid, ToggleBorders, Help, ToggleFogOfWar, ToggleFullHelp, ToggleMenus, FillMap, MenuTest) | n/a | ×0 | Debug only; must parse |
| EnableBirth/Class/Name/Race/StatReview Menu | done | ×1 each | |
| EnableInventory/Magic/Map/Stats Menu | done | ×3 / ×4 / ×3 / ×3 | Flags only; magic, map, stats windows missing |
| EnableRest | done | ×1 | Flag only |
| ShowRestMenu | done | ×4 | |
| EnableLevelupMenu | missing | ×0 | |
| EnableVanityMode, DisableVanityMode, ToggleVanityMode | missing | ×1 / ×1 / ×0 | Accepted as no-ops |
| PCForce1stPerson, PCForce3rdPerson, PCGet3rdPerson | missing | ×0 | |
| ToggleCollision (TCL) | missing | ×0 | Dev fly instead |
| StopSound, PlaySound, PlaySoundVP, PlaySound3D, PlaySound3DVP, PlayLoopSound3D, PlayLoopSound3DVP, GetSoundPlaying | done | ×17 / ×111 / ×1 / ×19 / ×6 / ×13 / ×41 / ×62 | |
| StreamMusic | done | ×1 | |
| FadeIn, FadeOut, FadeTo | missing | ×10 / ×10 / ×0 | |

## 14. Items and economy

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Item types: weapons, armour, clothing, books, potions, ingredients, apparatus, lockpicks, probes, repair, lights, misc | done | | Decoded; carried and listed |
| Gold piles fold into the gold count; gold weighs nothing | done | 7 gold IDs | `ash/items` |
| Gold in leveled lists resolves to gold_001 with a count | done | | |
| Weight, value; stacking by ID and state | done | | |
| Item condition, tool uses, enchantment charge | partial | INTV on 45,111 refs, XCHG 184 | Charge and soul per stack; weapon and armour wear still per item type |
| Containers: capacity | parsed | 1,127 CONT | |
| Locked containers | missing | 1,041 | Decoded, not imported |
| Trapped doors/containers; probes disarm | done | 468 trapped | Sprung traps cast their spell |
| Organic and respawning containers | partial | 143 / 108 | Plants and respawning containers refill after about four months; not tested |
| Corpses as containers | done | | |
| Leveled lists by level, flags, chance none, nesting | done | 288 LEVI, 174 LEVC | `pickLeveled`; player level fixed at 1 |
| Leveled creatures in cells, re-rolled on respawn | partial | | Lowest entry at import (guess) (→ runtime) |
| Leveled list resolved on first cell load (containers) or at spawn | done | | Seeded per reference |
| Leveled lists naming missing items are skipped | done | | |
| Merchants buy item types by class/services; limited gold restocking daily | partial | | Merchants have limited gold; buying by category and daily refill not checked |
| Barter prices; haggling | done | | |
| Merchants sell from owned containers in the cell (not zero-capacity) | done | | |
| Restocking (negative counts) | missing | 124 CONT, 225 NPC | Marked `restocks`, unused |
| Stolen goods refused by the owner's faction merchants | missing | | |
| Value scaled by condition | partial | | Value not scaled by wear |
| Repair with hammers/tongs (Armorer); NPC repair | done | 10 REPA, 82 repairers | |
| Keys open specific locks | partial | 305 keys, 437 keyed refs | Flag decoded; inventory keys not used on locks |
| Lockpicking chance; lockpick wear | done | 6 LOCK, 1,729 locked refs | Remastered: skill and pick either reach the lock or not; keys open their locks |
| Books open a reader | done | 667 BOOK | Pages, pictures, Daedric letters, as marked (`AshInventoryWindow.cpp`) |
| Skill books raise a skill on first read | done | 144 | |
| Scrolls cast when used | done | 318 | |
| Carried lights burn down; equip in left hand | missing | 165 | |
| Soul gems empty and filled; value by soul | partial | 7 gems, 30 placed souls | Soul gems filled and used; value does not follow the soul |
| Ownership tooltip | done | | "(owned)" under the name |
| Pickup/drop sounds per type | missing | | |
| Dropping items in front of the player | done | | |
| Unique and quest items (scripts only) | done | | No engine behaviour needed |
| Equipment slots: helmet, cuirass, pauldrons, greaves, boots, gauntlets/bracers, shield, weapon, ammo, shirt, pants, skirt, robe, shoes, gloves, belt, amulet, two rings, light | partial | | One per `armor<type>`/`cloth<type>`; two rings and ammo not checked |
| Training cost by skill level | done | | |
| Spell price from cost and Mercantile | done | | |
| Travel price from distance and disposition | done | | |
| Stack counts other than 1 on placed references | missing | 127 | |

## 15. UI

All our windows are remaster presentation (Slate, I); layout is ours, content follows the original.

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Main menu: new, load, save, options, credits, exit, return | partial | | Escape menu with save and load slots; no title screen or options |
| Main menu background and logo | missing | | |
| Chargen: name | done | | `AshChargenWindow.cpp` |
| Chargen: race with sex toggle | partial | | No 3D head preview, face or hair choice |
| Chargen: class pick list | done | | |
| Chargen: custom class, questions | missing | | |
| Chargen: birthsign | done | | |
| Chargen: review with edit buttons | done | | |
| HUD: health, magicka, fatigue bars; enemy health | done | | `AshCombat.cpp` |
| HUD: weapon and spell icons with condition/charge, sneak icon, active effects, minimap, crosshair | partial | | Health, magicka, fatigue, compass, crosshair label; no spell or weapon icons |
| Inventory: list, categories, 3D doll, armour rating, encumbrance, drag-and-drop | partial | | List with weight/value and equip; no doll, categories, rating or encumbrance |
| Map window: local map, fog of war, door markers, world map, notes | done | | Rooms seen are kept, storey by storey (`AshMapLocal.cpp`) |
| Magic window | partial | | Magic menu (M) with active effects |
| Stats window | partial | | Character sheet |
| Dialogue window: history, topics, services, disposition bar, goodbye | partial | | No services or disposition bar |
| Barter window | partial | | Barter window |
| Container window: take all; dispose of corpse; trap/lock handling | partial | | Take all; no disposal |
| Companion share window | missing | | |
| Spell buying, training, travel, repair service, spellmaking, enchanting, alchemy, self-repair, recharge windows | partial | | All service windows except recharge and self-repair screens |
| Rest/wait dialog | done | | |
| Level-up dialog | done | | |
| Journal: pages, topic index, quest view, links | partial | | Journal and quests pages (`AshJournalWindow.cpp`) |
| Book and scroll window with markup (BR, P, IMG, FONT, DIV align) | partial | | BR/P/DIV as plain text; no images, fonts or alignment |
| Text after the last line break in books is hidden | missing | | |
| Message boxes: corner notifications and button boxes | done | | `AshMessages.cpp` |
| Count dialog for splitting stacks | missing | | Clicking moves whole stacks |
| Soul gem dialog | missing | | |
| Jail screen with skill report | missing | | |
| Loading screen with progress and splash | partial | | Name and spinner |
| Save/load dialog | done | | |
| Options (controls, audio, video, gameplay) | missing | | |
| Tooltips for items, spells, skills, attributes, factions; world objects | partial | | Crosshair label only |
| Notifications: skill increase, level-up, journal, crime, rest, items added | partial | | Skills, level, journal, messages; not every item notice |
| Death screen | partial | | Fade and "Try again" |
| Quick keys window | missing | | |
| Pickpocket window | partial | | The container window |
| Video playback screen | missing | | |
| #{GMST} substitution for UI strings | missing | 957 UI GMSTs | |
| ^Action key names in messages | done | 15 | |
| Font colours from fallback values | missing | | |
| Console (testing only) | n/a | | Dev commands instead |

## 16. Audio

| Feature | Status | Data use | Notes |
|---|---|---|---|
| SOUN with volume and min/max range | partial | 607 SOUN | Volume used; range mapped by guess (→ runtime, step 6) |
| Creature sound generators (SNDG) | done | 298 SNDG | `AshSoundGen.cpp` |
| NPC footsteps by armour weight; water steps; swim sounds | partial | | By boots for everyone, no two quite alike; wading steps in mud pools; swim strokes done |
| Region ambient sounds by chance | done | 172 entries | |
| Light and activator loop sounds | partial | 103 lights with sound | Lights done; activators not |
| Door open/close sounds | partial | | Close sound of load doors missing |
| Music: explore, battle, title, death, level-up; StreamMusic | done | StreamMusic ×1 | |
| Voice lines with subtitles | done | | Imported (→ runtime, step 6) |
| 3D positional sound, attenuation | done | | |
| Underwater muffling | missing | | |
| Weather loops (rain, thunder, ash, blight, blizzard) | done | | |
| UI sounds (Menu Click, page turns, item up/down) | missing | | |
| Magic school sounds | done | | |
| Combat sounds: swish, hits by armour, hand-to-hand, critical, Health Damage | partial | | Hits, swishes and Health Damage; not by armour type in every case |
| Special sounds: Drink, Swallow, lock, trap, repair, enchant, potion, drown, torch out, LockedDoor, LockedChest, underwater | partial | | Lock, trap and locked sounds; drink, repair, enchant sounds not checked |
| Volume controls | missing | | |
| WAV and MP3 | done | | Unreal importers (→ runtime decode, step 6) |
| Say with talk animation | partial | | Sound and text; no talk animation |
| PlaySound3D variants and GetSoundPlaying | done | | See §13 |
| Landing, splash, player footsteps | done | | `AshPlayer.cpp` |
| Sound text keys (sound: id) | missing | 494 | |
| Footsteps by surface | missing | | Not in the original either; remaster wish |

## 17. Saves

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Save and load files | partial | | Named slots, quick save and autosaves |
| Player: stats, inventory, equipment, spells, effects, position and cell | partial | | All that the game has so far; no effects yet |
| Map knowledge, notes, quick keys | partial | | Quick keys and map marks kept; no notes |
| Time, calendar, weather per region, moons | partial | | Time and the current region's weather |
| Globals and running global scripts with locals | done | | |
| Changed state of every reference (position, enabled, deleted, locks, traps, owner, contents, locals, health, AI packages) | partial | | Enabled, locks, locals, health, dead, contents are saved; not position, AI or traps |
| Script-created objects | missing | | |
| Known topics, journal with dates, quest states, factions, reactions | partial | | Topics, journal, factions, reactions kept |
| Crime: bounty, stolen items, expulsions | partial | | Bounty; no theft or expulsion yet |
| Container and merchant inventories, restock state | partial | | Contents kept; restock state partly |
| Dead counts and corpse states | partial | | Counts and who is dead; corpses' poses are not kept |
| Projectiles in flight (optional) | missing | | |
| Leveled list changes by script | missing | ×0 | |
| Content file list, validated on load | partial | | Master names and sizes; a mismatch is logged |
| Screenshot and summary for the load menu | missing | | |
| Start scripts restart on load | done | | With a new game and after loading |
| Autosave on a timer (Remastered addition, asked for 2026-12-24) | done | | Every 5 minutes of play (`Ash.AutosaveMinutes`), not in combat, a menu or a conversation; three rotating slots |
| Autosave on entering a new place through a door (Remastered addition, asked for 2026-12-24) | done | | A second after arriving; skipped within 60 s of the last save, or in combat |

## 18. Expansions

| Feature | Status | Data use | Notes |
|---|---|---|---|
| Mournhold: interiors behaving like exteriors, own sky and weather | missing | 5 cells; MournWeather in 21 conditions | |
| Mournhold reached only by script/teleport | partial | | Loads on demand like any interior |
| Tribunal journal quest view | done | | `AshJournalWindow.cpp` |
| Tribunal and Bloodmoon start scripts (SSCR) | done | 4 | |
| Teleport amulet to Mournhold (scripted) | partial | | PositionCell works; not played |
| New creatures: Centurion Sphere, Fabricant, goblins | partial | | Placed and fight; summons missing |
| Dark Brotherhood attacks while sleeping (scripted) | partial | DBAttack | The script has what it needs (rest, GetPCSleep); not played |
| Barilzar's Mazed Band random teleport (scripted) | partial | | PositionCell works; not played |
| Paid companions (Companion share, MinimumProfit) | missing | | |
| Expansion script functions | partial | 42 functions | 3 done, 2 partial (inventory §12) |
| Solstheim exterior with snow and blizzard | done | 150 LAND, 173 cells | |
| Werewolf: night transformation, body, stats, no items, hostility, kills, scripts | missing | IsWerewolf ×23, BecomeWerewolf ×22 | |
| Werewolf GMSTs | parsed | 45 per expansion | |
| Bloodmoon summons: Call Wolf, Call Bear, Summon Bonewolf | missing | 1 each | |
| Silver weapons for werewolves | missing | 74 | |
| Raven Rock colony scripts | partial | ColonyState 38 scripts | Run like any script; untested |
| Bloodmoon videos (PlayBink) | done | ×50 | needs FFmpeg |

---

## Corrections to the checklist (the data wins)

| Checklist said | Data says | Effect |
|---|---|---|
| "Tribunal adds Centurion Sphere and Fabricant" (summons) | Summon Centurion Sphere is effect 134, in Morrowind.esm (1 use); only Summon Fabricant (137) is Tribunal | §9.3 row 134 |
| "Bloodmoon adds Wolf, Bear, Bonewolf" | Effects 138–140 are named Call Wolf, Call Bear, Summon Bonewolf; MGEF 64 (Detect Animal) is also changed by Bloodmoon | §9.3 |
| Summon Creature 01–05 slots | Only 04 and 05 (141, 142) are unnamed slots and they are unused; Remove Curse and Extra Spell are unused too | ×0 rows |
| Curses as a spell type | SPEL type 4 (curse) is never used | §9.1 |
| AddToLevCreature/AddToLevItem etc. "from Tribunal" | None of the four is called by any master | §13.2, ×0 |
| "GetPCJumping, GetPCInJail, GetPCTraveling, GetCollidingPC, GetStandingActor introduced by expansions" | GetPCJumping is never used; GetPCInJail and GetPCTraveling are Bloodmoon-only, GetCollidingPC and GetStandingActor Tribunal-only. The full expansion-only list is 42 functions (inventory §12) | §13.2 |
| "Tribunal journal functions (quest names, quest finished)" | These are INFO flags (QSTN, QSTF, QSTR), not functions; the expansions also re-store Morrowind.esm journal entries with quest names | §12 |
| Engine maintains PCRace | Content scripts set it (`set PCRace to 1…10` in character creation); the engine only needs the race to be chosen | §13.1 |
| Engine maintains WerewolfClawMult | Content sets it (35); the engine reads it | §13.1 |
| Engine maintains PCKnownWerewolf | Content only resets it to 0; the engine must set it when the player is seen transforming | §13.1 |
| Engine maintains CharGenState | Content sets it; the engine reads it (and we set -1 when skipping the opening) | §13.1 |
| Random100 maintained by content | Confirmed: one content script sets it; it is read by 5,295 dialogue conditions | §13.1 |
| Day, Month, Year (not listed as engine globals in some sources) | No content script sets them; 66 scripts read Day, 24 read Month: the engine must drive them | §2, §13.1 |
| NPCVoiceDistance not mentioned | Read by 28 scripts, never set: a data constant | §13.1 |
| Animation groups bluntonehand, blunttwohand | Not in the data; blunt weapons use the other groups. The data has `shield` (block keys), `pickprobe`, `idlespell`, `idlecrossbow`, `idle2w`, `knockout` and weapon-variant locomotion the checklist does not list | §4 (added) |
| Text keys | Data also has `block start/hit/stop`, `start loop`/`stop loop`, small/medium/large follow variants | §4 (added) |
| Interior "behave like exterior" cells | Only 5, all Tribunal (Mournhold); 0 in Morrowind or Bloodmoon | §2, §18 |
| Silver weapons as a general feature | All 74 silver weapons are in Bloodmoon | §8, §18 |

## Unsure how to classify

- **Fight / Hello / Alarm / Flee dialogue conditions** read a fixed 30; unused by the masters, so marked partial.
- **Switch and LOD nodes, tri-strips:** listed by the checklist but not in our block survey of the three archives (inventory §9), so they may not exist in the data. Marked missing/parsed; check before building.
- **16-bit TGA and BMP:** our decoder handles TGA types 2/3/10/11; whether any 16-bit TGA or BMP is referenced is not surveyed.
- **Stub script functions** (SetHello, Enable/DisableVanityMode, OnKnockout): SetHello is partial (harmless no-op, greetings missing); vanity and OnKnockout are missing.
- **Remastered replacements:** rows where PLAN.md §5 replaces the original rule (hit chance, level-up multipliers, lighting model) are n/a, but Blind, Sanctuary and Fortify Attack still exist in the data and need a Remastered meaning; those effect rows stay missing.

---

## Dependency order (proposal)

**This is a proposal for the user to approve.** It groups the missing and partial rows into milestones in dependency order. The asset move (architecture.md §6) runs first because every later system builds on runtime assets and should not be built twice. Saves come early (M4) so every state system after it is designed to be saved.

| # | Milestone | Scope | Touches |
|---|---|---|---|
| A1 | **VFS and ownership check** | Layered VFS (remaster > loose > BSA), path normalisation, ownership hashes at startup, fresh-cache and cache-only test switches. Decode the missing records (MGEF, PGRD, SSCR, AI packages, DODT, CREA flags) while in the library. Read Morrowind.ini [Fallback]. | Data/VFS |
| A2 | **Runtime textures, meshes and materials** | DDS/TGA to transient textures (DXT as-is), NIF static meshes with collision and NC/NCC flags, materials as instances of our masters, glow/dark/detail maps, billboards. | Rendering, physics |
| A3 | **Cell builder and terrain** | Cells spawned from records as they stream in, references with stable identity (file index + ref number), terrain tiles, distant land, lights, special markers; retires the pre-built levels. Interiors behaving like exteriors. | World, rendering |
| A4 | **Saves and the state model** | One state model for every changed reference, globals, script instances, journal, topics, inventories, crime, time and weather, written to our save format; autosaves on a timer and on going through a door to a new place (rotating slots, never mid-combat or in a menu); content file list check; main menu with new/load/save/quick save; start scripts (SSCR) started on new game and on load. Every later milestone adds its state here. | Saves, scripting, UI |
| A5 | **Actors at runtime and animation** | Skinned meshes and body assembly at runtime, our keyframe sampler (after the two prototypes in architecture.md §3.1), layered body regions and priorities, all animation groups and text keys, PlayGroup/LoopGroup, first-person arms, third-person camera, female/beast/vampire/werewolf parts, helmets, held lights, object controllers (UV, flip-book, visibility, keyframes), particles. | Animation, rendering, player |
| A6 | **Sound at runtime, music, video** | WAV/MP3 decoded at runtime, SOUN ranges, sound text keys, music playlists and StreamMusic, underwater filter, UI and item sounds, volume settings, Bink handling decision. Then the local cache (architecture.md §3.2–3.4) and retiring the converter. | Audio, data/VFS |
| B1 | **Movement and world functions** | Encumbrance, sneak, falling damage, drowning, levitation hooks, Position/PositionCell, Place* functions, SetAngle/SetScale family, Set/GetWaterLevel, contact functions (Standing/Colliding, Hurt*), calendar globals (Day, Month, Year), moons and stars, ChangeWeather/ModRegion, Weather condition, fades. | Physics, player, world, scripting |
| B2 | **Factions and reputation** | Player membership, ranks, faction reputation, promotion, expulsion, reactions; reputation; the faction dialogue filters and conditions (00–03, 05, 39, 46, 47), %PCRank texts, disposition modifiers. Unblocks the largest missing dialogue and script counts (ModPCFacRep ×576, PCRaiseRank ×115, PC Expelled ×419, Same Faction ×551). | Character, dialogue, scripting |
| B3 | **Magic core** | MGEF-driven effect engine with base/modified stat layers, active effects, abilities, powers, diseases, resistances, casting (Remastered), bolts and areas, reflect/absorb/dispel, Cast/ExplodeSpell, GetEffect, AddSpell taking effect, racial and birthsign spells, HUD effect icons, magic window. Effects in order of use: Fortify, Restore, Drain, Damage, elemental, then the rest. | Magic, character, combat, UI |
| B4 | **Magic items and crafting** | Potions, ingredients, scrolls, enchanted items with charge, on-strike enchantments, soul gems and soul trap (HasSoulGem ×85), alchemy, enchanting, spellmaking, recharging, summons and bound items, Mark/Recall/Interventions, detect effects. | Magic, items, combat |
| B5 | **AI navigation and behaviour** | Path grids (or navmesh with PGRD hints), packages from records (AI_T/AI_F/AI_E/AI_A), package stack, follow/escort to cells, doors, greetings and Voice lines, Set/Mod Fight/Flee/Alarm (SetFight ×630), detection and sneak, fleeing, allies joining, magic-driven AI overrides, swimming and flying actors. | AI, combat, crime |
| B6 | **Items, ownership and crime** | Ownership and theft, stolen flag, trespass, pickpocket, item condition and wear, container locks and traps, lockpicks and probes, keys, repair, dropping items, encumbrance UI, crime voice lines, jail details. | Items, crime, UI |
| B7 | **Services and economy** | Barter with prices and restocking, training, spell sales, travel services (silt strider, boats, guild guides), companion share, persuasion (Remastered), service refusal, ClearInfoActor. | Dialogue, items, UI |
| B8 | **Rest, level-up and the remaining UI** | Rest/wait with interruptions and healing, WakeUpPC, Remastered level-up, map window with markers and ShowMap (×543), stats window, quick keys, options, tooltips, count dialog, book markup, death screen to load. | Player, UI, character |
| B9 | **Expansion mechanics** | Werewolf (transformation, body, stats, hostility, functions, PCKnownWerewolf), vampirism, Corprus, Mournhold sky, Bloodmoon videos and summons, remaining expansion functions; then the automated quest-completion checks for all three masters. | Expansions, character, scripting |
| A7 | **Remaster archives and the leak gate** | Pack mounting, manifest, VFS override, leak gate on every pack (architecture.md §4–§5). Can run in parallel with B-milestones once A6 is done. | Data/VFS |
| C1 | **Mods (plugins)** | After the B milestones. Classic mods from their own folders: plugins after the masters in mod order (FRMR remapping, deleted records, moved references), their BSAs and loose files as a layer below our remaster archives; remastered mods (our archive format) above them. Precedence: remastered mod assets > our remastered assets > mod assets > base game (architecture.md §2, decided 2026-12-24). Saves list the mods. Open question first: keep plugin support only if the engine has not diverged too far, and settle how remaster archives are versioned and distributed (architecture.md §8). | Data/VFS, saves |
