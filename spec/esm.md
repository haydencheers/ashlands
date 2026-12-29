# ESM / ESP data files

Provenance:
- Hex inspection of `Morrowind.esm`, `Tribunal.esm` and `Bloodmoon.esm` (Steam GOTY) using `tools/survey/esm-peek.ps1`.
- Whole-file statistics from `tools/survey/subrecord-stats.ps1` (see [observations/subrecord-stats.md](observations/subrecord-stats.md)).

Confidence tags are defined in [README.md](README.md).

All integers are little-endian. Floats are IEEE-754 binary32.

## 1. Container

| Item | Layout | Conf |
|---|---|---|
| **File** | A sequence of records, back to back, starting at byte 0. The survey walked all three masters and ended exactly at end-of-file. | O→V |
| **Record header** (16 bytes) | `char tag[4]`, `u32 dataSize`, `u32 unknown` (always 0 in the masters), `u32 flags` | O |
| **Record data** | `dataSize` bytes containing a sequence of subrecords. These always ended exactly at `dataSize` in the masters. | O→V |
| **Subrecord header** (8 bytes) | `char tag[4]`, `u32 size`, then `size` bytes of payload | O |
| **Repeated subrecords** | Order matters, and tags repeat. In CELL, groups of subrecords describe successive references. | O |
| **Strings** | Usually NUL-terminated. The NUL is counted in `size`. Some fixed-width fields are NUL-padded. Treat the payload as Windows-1252 and trim at the first NUL. | O / I (encoding) |

### Record flags

Values seen in the masters: `0x0`, `0x400`, `0x2000` and `0x2400`. The meaning of each bit is **U**. Candidate readings, to be confirmed by black-box testing in the original game:
- `0x400` may mark a persistent reference.
- `0x2000` may mark "blocked".

Preserve flags verbatim.

The first record of every file is `TES3`.

## 2. TES3 file header

| Sub | Layout | Conf |
|---|---|---|
| HEDR (300) | `f32 version` (1.20 for Morrowind, 1.30 for the expansions), `u32 fileType` (1 for all three masters; ESP value U), `char author[32]`, `char description[256]`, `u32 recordCount`. In all three masters the count equals the number of records after TES3. | O / V |
| MAST (var) | Master file name. Zero or more, in order. | O |
| DATA (8) | `u64` following each MAST. Believed to be the master's file size (U). | O |

Observed: Tribunal and Bloodmoon each list `Morrowind.esm` as their only master.

## 3. Record counts (test oracle)

| File | Records after TES3 |
|---|---|
| Morrowind.esm | 48,295 |
| Tribunal.esm | 9,999 |
| Bloodmoon.esm | 10,775 |

See `subrecord-stats.md` for the counts per type.

## 4. Base objects (placeable)

All placeable types carry `NAME` (the ID string, max observed 32 bytes including the NUL; IDs compare case-insensitively, **I**). Most also carry `MODL`, the model path relative to `meshes\`, max 32 bytes.

| Type | Common subrecords seen | Notes |
|---|---|---|
| STAT | NAME, MODL | Static scenery |
| ACTI | NAME, MODL, FNAM (display name), SCRI (script ID) | |
| DOOR | NAME, MODL, FNAM, SCRI, SNAM, ANAM | SNAM/ANAM are sound IDs (I: open and close sounds) |
| LIGH | NAME, MODL (may be 1 byte, i.e. empty: a light with no mesh), FNAM, ITEX, SCRI, SNAM, LHDT | See below |
| CONT | NAME, MODL, FNAM, CNDT, FLAG, NPCO*, SCRI | NPCO is 36 bytes: `i32 count`, `char id[32]` (O). CNDT, FLAG and NPCO: §4.16 |
| MISC, WEAP, ARMO, CLOT, BOOK, ALCH, INGR, APPA, LOCK, PROB, REPA | NAME, MODL, FNAM, ITEX (icon), a type-specific data subrecord, SCRI | Item stats: §4.16 |
| NPC_, CREA | NAME, FNAM, MODL (CREA always; NPC_ only 277 of 3,049), NPDT, FLAG, NPCO*, AI* | Detailed spec later |
| LEVC, LEVI | NAME, DATA, NNAM, INDX, then CNAM or INAM + INTV pairs | Leveled lists, placed like objects |
| BODY | NAME, MODL, FNAM, BYDT | Body parts. Not placed directly. |

### LHDT (24 bytes)

Layout: `f32 weight`, `i32 value`, `i32 time`, `i32 radius`, `u8 r, g, b, a`, `u32 flags`.

- **O:** the sizes.
- **I:** the meanings. `time = -1` appears on non-carryable lights, which suggests infinite duration. `radius` takes values like 200 and 500. The colour byte order is RGBA: "big blue light" is `00 00 ff 00`.
- **Flags (I, from public modding knowledge, to be checked visually):** 0x001 dynamic, 0x002 can carry, 0x004 negative, 0x008 flicker, 0x010 fire, 0x020 off by default, 0x040 flicker slow, 0x080 pulse, 0x100 pulse slow. The importer skips negative lights and hides off-by-default lights.

### 4.1 NPC_ (non-player characters)

| Sub | Layout | Conf |
|---|---|---|
| NAME, FNAM | ID, display name | O |
| RNAM | Race ID (RACE record) | O |
| CNAM | Class ID | O |
| ANAM | Faction ID; empty = none (§4.1.1) | O / V |
| BNAM, KNAM | Head and hair body part IDs (BODY records) | O / V (test) |
| MODL | Optional (277 of 3,049). Replaces the shared skeleton (I) | O |
| FLAG (4) | `u32` flags. **0x1 female (V)**. **0x10 auto-calculated stats (V: it decides the NPDT form, §4.1.1)**. Others from public modding knowledge (I): 0x2 essential, 0x4 respawn, 0x400 / 0x800 skeleton / metal blood | O |
| NPDT | 12 bytes (auto-calculated stats) or 52 bytes (full stats), §4.1.1 | O, V |
| NPCO (36) | `i32 count`, then a 32-byte NUL-padded item ID. One per inventory entry | O |
| NPCS (32) | Spell ID, 32 bytes NUL-padded | O |
| AIDT (12) | AI settings: hello, fight, flee, alarm, services (§4.1.2) | O, V |
| AI_T, AI_F, AI_E, CNDT, DODT, DNAM | AI packages and travel destinations; not used yet (AI_W: §4.7) | O |

**Female flag (V, `npc_female_flag_matches_head_part`):** FLAG bit 0 matches the female bit of the NPC's head body part for all 3,041 NPCs in the masters, with 0 disagreements.

### 4.1.1 NPDT and ANAM (dialogue fields)

Survey: `dialsurvey npdt`. Code: `ActorData::faction`, `ActorData::stats` (`NpcStats`). Tests: `session_npdt_forms`, `session_npc_factions_resolve`.

**Two forms (O, V).** NPDT is 12 bytes exactly when FLAG has 0x10 (auto-calculated stats) and 52 bytes otherwise. No NPC_ in the masters breaks this.

| File | NPC_ | 12-byte (0x10 set) | 52-byte |
|---|---|---|---|
| Morrowind.esm | 2,675 | 1,767 | 908 |
| Tribunal.esm | 159 | 88 | 71 |
| Bloodmoon.esm | 215 | 88 | 127 |

12-byte form:

| Offset | Type | Field | Conf |
|---|---|---|---|
| 0 | i16 | Level | O / I (Fargoth 2) |
| 2 | u8 | Disposition (base) | O / I (values 0–100, mostly 50) |
| 3 | u8 | Reputation | O / I (0–25, even steps) |
| 4 | u8 | Rank in the ANAM faction | O / V (always a valid rank, below) |
| 5 | 3 bytes | Unused. Non-zero in 850 of 1,943 records, in a few repeating patterns: leftover memory (I) | O |
| 8 | i32 | Gold | O / I |

52-byte form:

| Offset | Type | Field | Conf |
|---|---|---|---|
| 0 | i16 | Level | O / I (Caius Cosades 25) |
| 2 | 8 × u8 | Attributes: Strength, Intelligence, Willpower, Agility, Speed, Endurance, Personality, Luck | O / U (order from public docs) |
| 10 | 27 × u8 | Skills, in skill index order (Block … Hand To Hand) | O / U |
| 37 | u8 | Always 0 | O |
| 38 | u16 | Health | O / I (Caius 201) |
| 40 | u16 | Magicka | O / I |
| 42 | u16 | Fatigue | O / I |
| 44 | u8 | Disposition | O / I |
| 45 | u8 | Reputation | O / I |
| 46 | u8 | Rank in the ANAM faction | O / V |
| 47 | u8 | Always 0 | O |
| 48 | i32 | Gold | O / I (Ajira 800) |

- **Value ranges (O, all three files):** disposition 0–100 (2,941 of 3,049 at 50); reputation 0–25; rank 0–9.
- **ANAM (O, V):** every NPC_ has one; it is empty for "no faction" (1,671 / 108 / 151). In the merged masters 1,115 NPCs have a faction, every one resolves to a FACT, and every rank is below the faction's rank count. 63 of them belong to a faction with no ranks at all (Sixth House, Skaal, …) and store rank 0.
- **Spot checks (V):** Fargoth 12-byte, level 2, disposition 50, no faction. Caius Cosades 52-byte, level 25, Blades rank 9 ("Grand Spymaster"), reputation 20. Ajira Mages Guild rank 0, 800 gold. Eydis Fire-Eye Fighters Guild rank 7 ("Guardian").
- CREA's NPDT (96 bytes) is a different layout: §4.2.1.
- **Which NPCs autocalculate (O):** the FLAG 0x10 / 12-byte form covers 1,943 of 3,049 NPC_ records (table above). Examples: autocalc Fargoth (level 2), `imperial guard captain` (level 24), `Imperial Guard_prisoner`; full stats Caius Cosades and the stock `Imperial Guard` (level 20, attributes 100 55 45 66 70 98 61 40, Long Blade 75, health 285, magicka 110, fatigue 309; V `combat_masters_decoding`, which reads as a sensible guard and so supports the attribute and skill order). `combat::statsFor` computes the autocalc numbers (spec/rules.md §1). `NpcStats` decodes every field of both forms.

### 4.1.2 AIDT: AI settings (NPC_, CREA)

12 bytes; one per record (every CREA; 2,674 of 2,675 NPC_ in Morrowind.esm, O). Code: `ActorData::ai` (`AiSettings`). Survey: `esmdump records <esm> NPC_ <id>`, `esmdump combat`.

| Offset | Type | Field | Conf |
|---|---|---|---|
| 0 | u8 | Hello: greeting distance (30 on most NPCs, 0 on creatures) | O / I |
| 1 | u8 | Always 0 in the samples | O |
| 2 | u8 | Fight, 0–100 (mudcrab 83, daedra 90, guards 30) | O / I |
| 3 | u8 | Flee, 0–100 (mudcrab 30) | O / I |
| 4 | u8 | Alarm, 0–100 (guards 100, Fargoth 0) | O / V |
| 5 | 3 bytes | Leftover memory (`73 f7 bf`, `58 6d 00`, ... repeat across records) | O |
| 8 | u32 | Services flags. Arrille (trader of everything) 0x3FFF; guards 0. On creatures 0xA00000 appears (mudcrab, scamp, ghost), meaning unknown | O / I |

- **Alarm (V, `combat_masters_decoding`):** of the 82 merged NPC_ with class `Guard`, 67 have alarm 100; the other 15 are scripted or story NPCs that happen to use the class (`chargen boat guard 2`, `redoran guard sarethi1`, `Guard_Helseth_attack` 90, ...). 1,027 of 3,041 NPCs have alarm ≥ 50.
- Service bit meanings from public modding knowledge (I): 0x1 weapons, 0x2 armour, 0x4 clothing, 0x8 books, 0x10 ingredients, 0x20 picks, 0x40 probes, 0x80 lights, 0x100 apparatus, 0x200 repair items, 0x400 misc, 0x800 spells, 0x1000 magic items, 0x2000 potions, 0x4000 training, 0x8000 spellmaking, 0x10000 enchanting, 0x20000 repair. Not used yet.

### 4.2 CREA (creatures)

Same layout family as NPC_: NAME, MODL (the creature's own skinned model, which is also its skeleton), FNAM, NPDT (96 bytes of stats), FLAG, NPCO, NPCS, AI*, SCRI, CNAM (a creature whose sounds this one uses, I), XSCL (`f32` scale, 42 records).

**FLAG (O, consistent across samples; meanings I):** 0x10 swims (slaughterfish), 0x20 flies (cliff racer, netch), 0x40 walks (mudcrab, rat, guar), 0x1 biped and 0x4 uses weapon and shield (dremora: 0x0D). 0x8 is set on every sample checked. The importer rests walkers on the ground and leaves fliers, and what only swims, at their stored height. Goblins and the pack rat have 0x50, swims and walks: they are walkers.

### 4.2.1 CREA NPDT (96 bytes)

24 × `i32` (O: every CREA in the masters has exactly one, 96 bytes). Code: `ActorData::creature` (`CreatureStats`). Dump: `esmdump combat <esm>... <creature id>`. Field names from public modding knowledge (U); the values below read correctly (I/V).

| Offset | Field | Conf |
|---|---|---|
| 0 | Type: 0 creature, 1 daedra, 2 undead, 3 humanoid | I (mudcrab 0, dremora and golden saint 1, ancestor ghost 2) |
| 4 | Level | I (mudcrab 1, scamp 5, dremora 9, golden saint 20) |
| 8 | 8 attributes, Strength … Luck | I (mudcrab Strength 15; cliff racer Speed 255) |
| 40, 44, 48 | Health, magicka, fatigue | V (mudcrab 15 / 5 / 400, golden saint 250 / 755 / 700) |
| 52 | Soul (soul gem value) | V (mudcrab 5, golden saint 400 = grand soul) |
| 56, 60, 64 | Combat, magic, stealth skill levels | I (mudcrab 30 / 90 / 20, dremora 80 / 90 / 20) |
| 68 | Attacks 1–3: min, max (6 × i32) | I (mudcrab 1–1 ×3, cliff racer 3–8, dremora 9–27, golden saint 20–60) |
| 92 | Gold | O |

- **Survey (V, `combat_masters_decoding`):** all 396 merged CREA decode with type 0–3, level 0–100, health ≥ 0 and every attack min ≤ max. The three attacks are equal in every sample checked.
- `combat::statsFor` copies a creature's combat value to every combat-specialization skill, magic to the magic skills and stealth to the stealth skills (by SKIL specialization, I).

### 4.3 BODY (body parts)

| Sub | Layout | Conf |
|---|---|---|
| NAME | ID, e.g. `b_n_dark elf_m_forearm` | O |
| MODL | Mesh, relative to `meshes\`. Chest and hands of a race share one skinned file (`B_N_<race>_<sex>_Skins.nif`) | O |
| FNAM | Race ID the part belongs to | O |
| BYDT (4) | `u8 part`, `u8 vampire`, `u8 flags` (0x1 female, 0x2 not playable, I), `u8 type` (0 skin, 1 clothing, 2 armour) | O |

**Part index (O from the Dark Elf male set; V for the slots used by clothing, §4.4):** 0 head, 1 hair, 2 neck, 3 chest, 4 groin, 5 hand, 6 wrist, 7 forearm, 8 upper arm, 9 foot, 10 ankle, 11 knee, 12 upper leg, 13 clavicle, 14 tail. IDs ending in `.1st` are first-person variants.

### 4.4 CLOT / ARMO equipment slots

After the data (CTDT 12 bytes / AODT 24 bytes, whose first `i32` is the item type), each covered slot is an `INDX` (`u8 slot`) followed by `BNAM` (male body part ID) and optionally `CNAM` (female). An empty ID hides that slot (I).

**Slot table (V, `wearable_slots_match_body_part_indices`: 1,491 of 1,491 references carry the expected body part index):**

| Slot | Part | Slot | Part | Slot | Part |
|---|---|---|---|---|---|
| 0 head | head | 9 left wrist | wrist | 18 left ankle | ankle |
| 1 hair | hair | 10 shield | **wrist (O)** | 19 right knee | knee |
| 2 neck | neck | 11 right forearm | forearm | 20 left knee | knee |
| 3 chest (cuirass) | chest | 12 left forearm | forearm | 21 right upper leg | upper leg |
| 4 groin | groin | 13 right upper arm | upper arm | 22 left upper leg | upper leg |
| 5 skirt | groin | 14 left upper arm | upper arm | 23 right pauldron | clavicle |
| 6 right hand | hand | 15 right foot | foot | 24 left pauldron | clavicle |
| 7 left hand | hand | 16 left foot | foot | 25 weapon | none |
| 8 right wrist | wrist | 17 right ankle | ankle | 26 tail | tail |

**Item types (I, public modding knowledge):** clothing 0 pants, 1 shoes, 2 shirt, 3 belt, 4 robe, 5 right glove, 6 left glove, 7 skirt, 8 ring, 9 amulet. Armour 0 helmet, 1 cuirass, 2 left pauldron, 3 right pauldron, 4 greaves, 5 boots, 6 left gauntlet, 7 right gauntlet, 8 shield, 9 left bracer, 10 right bracer.

### 4.5 RACE

RADT (140 bytes): 7 × (`i32 skill`, `i32 bonus`), 8 × (`i32 male`, `i32 female`) attributes, then `f32 height[2]`, `f32 weight[2]` (male, female) at +120, and `u32 flags` at +136. **Flags:** 0x1 playable (I), **0x2 beast (V: set on exactly Argonian and Khajiit, `race_beast_flag`)**. Also DESC (description) and NPCS (racial spells).

Code: `RaceData` (`skillBonuses`, `attributes[8][2]`, `description`, `spells`), `kRacePlayable`. Dump: `esmdump character <esm>...`.

| Offset | Layout | Conf |
|---|---|---|
| +0 | 7 × (`i32` skill index, `i32` bonus); unused slots have skill −1 (Orc uses 5 slots) | O, V |
| +56 | 8 × (`i32` male, `i32` female), attribute order Strength, Intelligence, Willpower, Agility, Speed, Endurance, Personality, Luck | O, V |
| +120 | `f32` height male, female; +128 `f32` weight male, female | O |
| +136 | `u32` flags | above |

Counts: 10 / 0 / 0; all 10 are playable. NPCS: 32 bytes, NUL-padded spell ID, 0..n (29 in Morrowind.esm). Verified (`character_masters_races`): Dark Elf reads Strength 40/40, Endurance 40/30, Personality 30/40, Speed 50/50 and bonuses Destruction +10, Short Blade +10, Long Blade, Athletics, Light Armor, Marksman, Mysticism +5; spells `ancestor guardian` (SPEL type 5, power) and `resist fire_75` (ability), as the game's character menu shows them (I). Every bonus is positive and every skill index in 0..26.

### 4.6 LEVC / LEVI (leveled lists)

Layout (O): DATA (`u32` flags), NNAM (`u8` chance none, percent), INDX (`u32` entry count, equal to the number of entries), then per entry CNAM (LEVC) or INAM (LEVI) with an ID, followed by INTV (`u16` level). Counts: LEVI 227 / 12 / 49, LEVC 116 / 5 / 53 (MW / TR / BM).

**Flags. The bits differ between the two types** (I, by survey with `esmdump items <esm> LEVI`; the earlier reading "0x1 all levels, 0x2 each item" was wrong for LEVI):

| Type | Bit | Meaning | Evidence |
|---|---|---|---|
| LEVC | 0x1 | Calculate from all levels ≤ player | The only bit LEVC uses (values 0 and 1 only). Meaning U (public modding knowledge). |
| LEVI | 0x1 | Calculate for each item (each unit of a count rolls separately) | Not "all levels": `l_n_smuggled_goods` (flags 0x1) lists `random_smuggler_1-5` at levels 1–5, `random_smuggler_6-10` at 6–10 and `random_smuggler_11+` at 11, a design that only works if a level-12 player gets the 11+ list alone. |
| LEVI | 0x2 | Calculate from all levels ≤ player | Set on 63 of the 68 LEVI lists whose entries have more than one level, but on only 31 of 220 single-level lists (where the bit makes no difference). |

Value histogram (O): LEVI 0 ×17, 0x1 ×177, 0x2 ×13, 0x3 ×81; LEVC 0 ×17, 0x1 ×157.

**Resolution (U: public descriptions of the Construction Set options; implemented in `ash::items::pickLeveled`):**
1. Roll 0–99; below chance none → nothing.
2. Candidates: entries whose level ≤ the player's level. None → nothing.
3. Without "all levels", keep only the candidates at the highest such level.
4. Choose one candidate uniformly. If it is itself a leveled list, resolve that list the same way (its own flags and chance none). A cycle (more than 16 levels of nesting) gives nothing.

An inventory entry (NPCO count N) naming a LEVI resolves once and gives N of the result, or, with "each item", resolves N times and gives one of each result (`ash::items::resolveEntry`). Leveled lists can return gold piles (`random_smuggler_1-5` lists Gold_005 and Gold_010). Tests: `items_leveled_selection_rules` (synthetic), `items_masters_leveled_resolution` (V for the code: every LEVI in the merged masters resolves to an item or nothing at levels 1–50; `random_silver_weapon` at level 9 only gives its two level-9 entries).

The Unreal importer still resolves leveled *creatures* deterministically to the lowest-level entry (`resolveLeveledCreature`); `pickLeveled` works for LEVC too.


## 5. CELL

### 5.1 Header subrecords

These come first, before any reference.

| Sub | Layout | Conf |
|---|---|---|
| NAME | Cell name. Interiors have a unique name. Exteriors may have a name such as "Seyda Neen", or an empty string (size 1). | O |
| DATA (12) | `u32 flags`, `i32 gridX`, `i32 gridY` | O |
| — flags bit 0 (0x1) | Interior. Every interior seen has it, and no exterior seen has it. | I→V (test) |
| — other bits | Exterior "Seyda Neen" has flags 0x46. Interiors seen have 0x5. Candidates: 0x2 has water, 0x4 illegal to sleep, 0x40 unknown. | U |
| — grid | Exterior: cell coordinates. A reference in cell (-2,-9) sits at world (-14711, -71600), which supports a **cell size of 8192 units**: `floor(x/8192) = gridX`. Interior: the two words hold unrelated values (fog colour and fog density are seen there), so ignore them. | O / V (test: exterior refs fall inside their grid square, with tolerance) |
| RGNN | Region ID (exteriors) | O |
| NAM5 (4) | Exterior map colour (I) | O |
| WHGT (4) | `f32` water height (interiors) | O / I |
| INTV (4) | `i32` water height (interiors; an older encoding, I). It sits in the same position as WHGT. | O / I |
| AMBI (16) | `u32 ambient`, `u32 sunlight`, `u32 fog` (bytes R, G, B, unused; I from the Census Office colours), `f32 fogDensity` (interiors) | O / I |
| NAM0 (4) | `u32`. Appears at most once per cell, between references or as the last subrecord. **Count hypothesis refuted:** NAM0 equals the number of references after it in only 862 of 2,654 cells. In the expansions it can be large when the record lists no references at all (Tribunal "Seyda Neen": 0 refs, NAM0 = 302). **Observed invariant:** NAM0 ≥ number of references after it, in every cell of all three masters. It behaves like a per-cell counter that includes the master's references. Exact meaning: U. References before NAM0 are treated as persistent (I, unproven). | O / V (invariant) / U (meaning) |

### 5.2 References

The reference list starts after the header subrecords. Each reference begins with FRMR.

| Sub | Layout | Conf |
|---|---|---|
| FRMR (4) | `u32` reference number. Unique within a cell in the masters (to be tested). All observed values are < 2²⁴. In plugins, the high byte may carry a master index (U). | O |
| NAME | Base object ID | O |
| UNAM (1) | Seen once in the masters: ref #57329, `active_de_p_bed_04`, in "Balmora, Caius Cosades' House". Meaning U. | O |
| XSCL (4) | `f32` scale (values like 1.2) | O / I |
| ANAM | Owner NPC ID | O / I |
| BNAM | Global variable ID, for ownership (I) | O / U |
| CNAM + INDX | Owner faction ID and required rank (`i32`) | O / I |
| XSOL | Soul gem contents: a creature ID (I) | O |
| XCHG (4) | `f32` enchantment charge (I) | O |
| INTV (4) | `i32` health or uses remaining (I) | O |
| NAM9 (4) | `i32`, usually 1. Stack count or gold value (I) | O |
| DODT (24) | Door destination: `f32 pos[3]`, `f32 rot[3]` | O |
| DNAM | Destination interior cell name. When absent with DODT present, the destination is an exterior, found from the DODT position. | O / I |
| FLTV (4) | `i32` lock level (values like 100) | O / I |
| KNAM | Key item ID | O |
| TNAM | Trap spell ID | O / I |
| DATA (24) | `f32 pos[3]` in world units, `f32 rot[3]` in radians. Every reference **ends** with DATA. | O / V (test) |

**Rotation (§5.3).** Values are multiples of π/4 and similar, so they are radians (O). See §5.3 for the convention.

**Coordinates.** Exterior positions are absolute world coordinates, not offsets within the cell (O: the Seyda Neen refs are at about −14k, −71k). Interior positions are local to the interior.

**Framing (V).** Every reference group ends with DATA, followed by the next FRMR, NAM0 or the end of the record. Every subrecord inside a reference group in the masters is one of those listed above.

**Cross-file references (O, `esmdump refnums`).**
- Tribunal and Bloodmoon contain CELL records for 25 and 23 cells that also exist in Morrowind.esm. In those records they only **add** references (4 and 6 respectively). None of their reference numbers match a Morrowind reference in the same cell.
- Some of those CELL records carry no references at all, only header data. Tribunal's "Seyda Neen" record has a header and NAM0 only.
- All FRMR values in all three masters have a zero high byte.
- How a plugin overrides or deletes a master's reference is still **U**. The merge rule "same cell + same ref number → replace" is a hypothesis that needs sample ESPs.

**ESP-only features.** Deleted records, deleted or moved references, and similar are **U** until we have sample plugins. The reader must tolerate unknown subrecords inside a reference group: keep them as raw bytes and do not fail.

### 5.3 Reference rotation convention

The rotation matrix for DATA `rot = (x, y, z)` is, in the as-stored convention of spec/nif.md §8 (v' = M·v, right-handed, x east, y north, z up):

`M = Rx(−x) · Ry(−y) · Rz(−z)`, where `Ra(θ)` is the standard counter-clockwise rotation about axis a. Implemented as `ash::esm::refRotationMatrix`.

| Part | Conf | Evidence (`tests/test_esm.cpp`) |
|---|---|---|
| Angles are negated: positive z turns an object **clockwise** seen from above | V | (1) Load-door arrivals: the direction from the exterior door to the arrival point matches facing `(sin z, cos z)` in 948 of 1,192 cases, against 244 for the opposite sign. (2) Per door model, the arrival point in the door's local frame is consistent (mean resultant length 0.894 over 38 models) with clockwise rotation, against 0.300 with counter-clockwise. |
| Same sign for x and y | V | Tilted rocks and flora on slopes: the object up-axis is closer to the terrain normal with negated angles under every axis order. |
| Order X·Y·Z (z applied first) | I | Terrain-slope oracle: X·Y·Z is best (22.6% within 10°) but Y·X·Z is close (21.4%). Visual check passed: the Seyda Neen gangplank `ex_ship_plank` (rot 0.35, 6.14, 5.05) meets both the dock and the ship deck in UE. |

Door destinations (DODT) use the same angles. For the player, `rot.z` is the yaw: facing `(sin z, cos z)`.

## 6. LAND (terrain, one per exterior cell)

| Sub | Size | Layout | Conf |
|---|---|---|---|
| INTV | 8 | `i32 gridX`, `i32 gridY` | O |
| DATA | 4 | `u32` flags saying which data is present (I). Value 7 seen. | O / U |
| VNML | 12,675 | 65×65 × 3 `i8` normals (x, y, z) | O / I |
| VHGT | 4,232 | `f32 baseOffset`, then 65×65 `i8` deltas, then 3 bytes padding (4 + 4225 + 3) | O |
| WNAM | 81 | 9×9 `i8` low-resolution heights (I: world map or distant land) | O |
| VCLR | 12,675 | 65×65 × 3 `u8` vertex colours (RGB) | O / I |
| VTEX | 512 | 16×16 `u16` texture indices | O |

The 65×65 grid spans 8192 units, so it has 64 quads of 128 units each, and the edge rows are shared with neighbouring cells (I).

### Height decoding

**H1 (V):** Heights accumulate from the deltas: along each row from the row-start value, and row starts accumulate down column 0, starting at `baseOffset`.
- Index `y*65 + x` puts x to the east and y to the north.
- Verified: shared edges match **exactly** for all 1,247 east-west and 1,249 north-south neighbouring LAND pairs in Morrowind.esm.

**Vertical scale (V): world height = (baseOffset + accumulated deltas) × 8.** The base offset is scaled with the deltas (`kLandHeightScale`).
- Oracle (`land_height_scale_from_flora`): 41,630 flora statics in Morrowind.esm, compared with the bilinear terrain height under them. Median \|z − terrain\| is 87 units for S = 8, against 156 for S = 6 and 208 for S = 10.
- `land_height_offset_variants`: scaling the base offset (8·(base+sum)) gives a median of 88. Leaving it unscaled (base + 8·sum) gives 745.
- Visual check: in UE, the coastline at Seyda Neen matches the water plane at height 0, and buildings sit on the ground.

Many shore vertices are exactly 0, at sea level.

**VNML (O/V):** 65×65 normals (x, y, z) as `i8`. Every vector has length ≈ 127 (100%), on the same grid as the heights.

**VCLR (V):** 65×65 RGB on the same grid. Colours match exactly across 99.7% of east seams.

The terrain vertex spacing is 128 units. Vertex (x, y) of cell (gx, gy) is at (gx·8192 + 128x, gy·8192 + 128y).

### VTEX

**H2 (I, supported):** the value is the LTEX index + 1, and 0 means the default texture.
- In Morrowind.esm the maximum VTEX value is 107, and the LTEX indices run 0–106. In Bloodmoon.esm the maximum is 39, with indices 0–38. Both are consistent with H2, and with H5: indices are per file.
- Tribunal.esm has no textured LAND.

**H3 storage order (V): 4×4 blocks of 4×4 tiles.**
- Stored index i maps to block b = i / 16 (bx = b % 4, by = b / 4) and in-block j = i % 16 (jx = j % 4, jy = j / 4). Tile x = 4bx + jx (east), y = 4by + jy (north). Implemented as `landTextureAt`.
- Oracle (`land_vtex_layout`): same texture across east cell seams 65.5% with the blocked layout, against 35.0% row-major. Neighbour agreement inside cells is 67.6% against 63.9%.
- Visual check: roads and sand follow the village and the shore in UE.

**Tile extent (I):** each of the 16×16 tiles covers 4×4 terrain quads (512 units). The importer blends tiles at their edges (docs/importer.md). How the original blends is not reproduced exactly (remaster).

## 7. LTEX

| Sub | Layout | Conf |
|---|---|---|
| NAME | ID | O |
| INTV (4) | `u32` index, referenced from VTEX | O / I |
| DATA | Texture file name (`.tga` extension in the data; the archives hold `.dds`, so substitute the extension, I) | O |

## 8. REGN

| Sub | Layout | Conf |
|---|---|---|
| NAME, FNAM | ID, display name | O |
| WEAT | 8 or 10 bytes. Weather chances, one `u8` per weather type. 10 bytes in the expansions (I: adds snow and blizzard). | O / I |
| BNAM | Sleep creature leveled list (I) | O |
| CNAM (4) | Map colour RGBA | O / I |
| SNAM (33) | `char sound[32]`, `u8 chance` | O |

**WEAT order** (I, from the record contents: Red Mountain is 100% in the blight slot, the Ashlands put 30% in the ash slot): clear, cloudy, foggy, overcast, rain, thunder, ash, blight, then snow and blizzard in the 10-byte expansion form (`ash::esm::Weather`). All 16 regions (Morrowind, Tribunal, Bloodmoon) sum to 100, and all 172 region sounds resolve (test `region_weather_and_sounds`).

### 4.7 AI_W: wander package (NPC_, CREA)

| Offset | Size | Field | Confidence |
|---|---|---|---|
| 0 | i16 | distance, in units from the start point | V (plausibility) |
| 2 | i16 | duration (hours) | I |
| 4 | u8 | time of day | I |
| 5 | u8 × 8 | idle chances, percent, for Idle2–Idle9 | I (all ≤ 100) |
| 13 | u8 | always non-zero in the data; meaning unknown | U |

**Data (`ai_wander_layout`):**
- 3,310 AI_W subrecords, all 14 bytes.
- Distances are 0–10,000; 890 are zero (stand in place). Most are under 1,024.

**Decoded as** `ActorData::wanders`, `wanderDistance`, `wanderDuration` and `idleChances`; only the first AI_W of a record is kept. Other AI packages (AI_T travel, AI_F follow, AI_E escort, AI_A activate) are not decoded yet.

### 4.8 SOUN: sound effect

| Subrecord | Layout | Confidence |
|---|---|---|
| NAME | ID | O |
| FNAM | file, relative to `Data Files\Sound` (e.g. `Fx\FOOT\walkl_br.wav`) | V (all but 2 exist) |
| DATA (3) | `u8 volume` (0–255), `u8 minRange`, `u8 maxRange` | I |

**Data:**
- 601 sounds.
- Range bytes are 0 / 0 in 357 of the Morrowind.esm records, which we read as "use the engine default" (I). Common non-zero pairs are (30, 100), (10, 50) and (5, 30). They are multiplied by `fAudioMinDistanceMult` and `fAudioMaxDistanceMult` (I; [world.md](world.md) §2).
- **Missing files (O):** two FNAM files are absent from the shipped data, `Sound Test` → `Fx\Jetsons Doorbell.wav` and `spriggan resurrect` → `Cr\sggn\sggn magic.wav`.
- **Sound files:** loose files under `Data Files\Sound` (`Fx`, `Cr`, `Vo`), 709 WAV and 6,447 MP3 (voice). They are not in the BSAs.

### 4.9 SNDG: sound generator

| Subrecord | Layout | Confidence |
|---|---|---|
| NAME | ID, by convention creature ID + 4-digit type (`mudcrab0000`) | O |
| DATA (4) | `i32 type`: 0 left foot, 1 right foot, 2 swim left, 3 swim right, 4 moan, 5 roar, 6 scream, 7 land | I (names match the SNAM sounds) |
| CNAM | creature ID; absent for the generic `DEFAULT000n` set | O |
| SNAM | SOUN ID | V (all resolve) |

**Data:** 292 generators, all with known creatures and sounds. Type counts: 26 / 24 / 1 / 1 / 76 / 77 / 75 / 18.

**Lookup** (`WorldDatabase::findCreatureSound`, I):
1. the creature's own ID;
2. then its CREA CNAM "sound-generator creature";
3. then the `DEFAULT000n` set: bare footsteps, `Swim Left` / `Swim Right`, `Default Moan` / `Roar` / `Scream`, and `Body Fall Medium`.

**Event names:** the animations' `SoundGen: <kind>` events use these type names case-insensitively (spec/nif.md §12.1).

### 4.10 GMST: game settings

Each record holds NAME, then one value: FLTV (f32), INTV (i32) or STRV (string). `WorldDatabase::gameFloat` / `gameInt` / `gameString` return them; strings are kept as stored (Windows-1252, convert with `toUtf8`).

| File | GMST | FLTV | INTV | STRV | NAME only |
|---|---|---|---|---|---|
| Morrowind.esm | 1,449 | 216 | 85 | 1,034 | 114 |
| Tribunal.esm | 101 | 45 | 4 | 52 | 0 |
| Bloodmoon.esm | 102 | 46 | 4 | 52 | 0 |

- A GMST with NAME only is read as an empty string when its name starts with `s` (the string prefix, I); otherwise it is absent and the caller's default applies.
- `STRV` is 1–232 bytes, no NUL needed. Some contain printf-style `%s`, `%d`, `%i` for the engine's own messages (`dialsurvey tokens`); dialogue substitution (`%PCName` …) never occurs in GMSTs.
- `sDefaultCellname` = `Wilderness` (V, `session_faction_class_gmst`): the cell name of an unnamed exterior without a region (spec/dialogue.md §3.3).

Values used so far:
- `iBootsWeight` = 20;
- `fLightMaxMod` = 0.6;
- `fMedMaxMod` = 0.9.
- Combat and crime (spec/rules.md; `esmdump combat` prints them; merged masters): `iHelmWeight` 5, `iCuirassWeight` 30, `iPauldronWeight` 10, `iGauntletWeight` 5, `iGreavesWeight` 15, `iShieldWeight` 15, `iBaseArmorSkill` 30, `fUnarmoredBase1` 0.1, `fUnarmoredBase2` 0.065, `fNPCbaseMagickaMult` 2, `fLevelUpHealthEndMult` 0.1, `fMajorSkillBonus` 0.75, `fMinorSkillBonus` 1, `fMiscSkillBonus` 1.25, `fSpecialSkillBonus` 0.8, `iCrimeTresspass` 5 (sic), `iCrimePickPocket` 25, `iCrimeAttack` 40, `iCrimeKilling` 1000, `fCrimeStealing` 1, `iDaysinPrisonMod` 100. Present but not read (our rules use their values as constants or replace them): `fDamageStrengthBase` 0.5, `fDamageStrengthMult` 0.1, `fCombatArmorMinMult` 0.25, `fFatigueAttackBase` 2, `fWeaponFatigueMult` 0.25, `fFatigueReturnBase` 2.5, `fFatigueReturnMult` 0.02, `fMinHandToHandMult` 0.1, `fMaxHandToHandMult` 0.5, `fHandtoHandHealthPer` 0.1, `iCrimeThreshold` 1000, `iCrimeThresholdMultiplier` 10, `fCrimeGoldDiscountMult` 0.5, `fCrimeGoldTurnInMult` 0.9.

### 4.12 GLOB: global variables

NAME (the variable), FNAM (one letter: `s` short, `l` long, `f` float), FLTV (f32). Every type stores its value as a float, shorts and longs included (O: `Day` has FNAM `s` and FLTV 16.0). Scripts read and write them; the starting values in Morrowind.esm used so far:

| Global | Value | Use |
|---|---|---|
| `GameHour` | 9.0 | Starting hour of day (0–24) |
| `TimeScale` | 30 | Game seconds per real second |
| `Day`, `Month`, `Year` | 16, 7, 427 | Starting date (Month is 0-based: 7 is the eighth month) **(I)** |

### 4.13 DOOR and LIGH sounds

- DOOR: `SNAM` is the open sound and `ANAM` the close sound, both SOUN ids (O: `Ex_De_Shack_Door` has "Door Creaky Open" / "Door Creaky Close").
- LIGH: `SNAM` is a looping sound (fire crackle and the like) **(I: looping not yet checked)**.
- `BaseObject::sound` / `closeSound` keep them, for those two types only. In Morrowind.esm: 140 doors with 263 sounds, and 77 of 574 lights with a sound; all resolve (test `door_and_light_sounds_resolve`).

### 4.11 NPC footsteps (I)

NPCs have no SNDG. Footsteps come from `FootBare` / `FootLight` / `FootMed` / `FootHeavy` + `Left` / `Right`.
- **Boots:** the first armour item of type 5 (boots) in the inventory gives the class from its AODT weight (+4, f32):
  - light if weight ≤ iBootsWeight × fLightMaxMod (12);
  - medium if ≤ × fMedMaxMod (18);
  - otherwise heavy.
- **Shoes** (clothing) and no boots count as bare.
- **Checks:** chitin boots weigh 6 (light). Across 3,041 NPCs: 1,964 bare, 598 light, 269 medium, 210 heavy (`npc_footstep_classes`).

### 4.14 FACT: factions

Survey: `dialsurvey fact`. Code: `FactionData`, `decodeFaction`, `WorldDatabase::findFaction`. Test: `session_faction_class_gmst`.

Counts: 22 / 3 / 2 records (MW / TR / BM), 27 distinct IDs merged.

| Sub | Size | Meaning | Conf |
|---|---|---|---|
| NAME | 7–20 | Faction ID (what NPC_ ANAM, INFO FNAM/DNAM and SCVR Not Faction name) | O, V |
| FNAM | 7–25 | Display name (`%Faction`) | O |
| RNAM × 0–10 | 32 | Rank names, NUL-padded, in rank order (`%Rank`, `%PCRank`, `%NextPCRank`). Some factions have none (Sixth House, Skaal, …). | O / I |
| FADT | 240 | See below | O |
| ANAM + INTV | name, 4 | Reaction to another faction: `i32` from −8 to 3. 261 / 12 / 14 pairs. Every name resolves to a FACT (V). The table includes the faction itself (Fighters Guild → itself 3). | O, V / I |

FADT (layout from public CS documentation, fits the data; **I**):

| Offset | Type | Meaning |
|---|---|---|
| 0 | 2 × i32 | Favoured attribute indices (Fighters Guild: 0 Strength, 5 Endurance) |
| 8 | 10 × {5 × i32} | Per rank: attribute 1 minimum, attribute 2 minimum, one favoured skill minimum, two favoured skills minimum, faction reputation minimum (Fighters Guild rank 1: 30, 30, 10, 0, 5) |
| 208 | 7 × i32 | Favoured skill indices, −1 unused (all in −1..26, V) |
| 236 | u32 | Flags: 0x1 hidden from the player. Set on Skaal, Nerevarine and Dark Brotherhood (O; meaning I) |

Extremes (O): Temple → Nerevarine −8 and Redoran → Nerevarine −4 are the only reactions outside −3..3.

### 4.15 CLAS: classes

Counts: 77 / 5 / 1 (MW / TR / BM), 83 merged. Code: `ClassData`, `decodeClass`, `WorldDatabase::findClass`.

| Sub | Size | Meaning | Conf |
|---|---|---|---|
| NAME | 5–20 | Class ID (NPC_ CNAM, INFO CNAM, SCVR Not Class) | O, V |
| FNAM | 1–15 | Display name (`%Class`) | O |
| DESC | 9–240 | Description; 69 of 77 in Morrowind.esm (e.g. Commoner: `NPC Commoner`) | O |
| CLDT | 60 | +0 `i32` favoured attributes ×2, +8 `i32` specialization (0 combat, 1 magic, 2 stealth), +12 5 × (`i32` minor, `i32` major) skills, +52 `u32` playable, +56 `u32` auto-calculated services flags | O, V (services I) |

**CLDT verified** (`character_masters_classes`, `esmdump character`): exactly 21 classes have playable = 1, the 21 of the character menu (Acrobat … Witchhunter); the `* Service` variants share the display name with playable 0 and a non-zero services word. Warrior reads attributes Strength, Endurance, combat, majors (odd slots) Long Blade, Medium Armor, Heavy Armor, Athletics, Block and minors (even slots) Armorer, Spear, Marksman, Axe, Blunt Weapon; Mage reads Intelligence, Willpower, magic, majors Mysticism, Destruction, Alteration, Illusion, Restoration: the game's class menu lists (I). In every playable class the ten skills are distinct. Code: `ClassData::majorSkills()` / `minorSkills()`.

### 4.16 Item stat blocks

Code: `ItemData` and the per-type structs in `WorldRecords.h`, decoded by `decodeBaseObject`; `WorldDatabase::findItem` returns a base object only when it is an item. Dump: `esmdump items <esm> <TYPE> [id filter] [max]`; survey of sizes: `esmdump layout <esm> <TYPE,...>`.

Every carriable type (MISC WEAP ARMO CLOT BOOK ALCH INGR APPA LOCK PROB REPA, plus LIGH) gets `BaseObject::item`: weight, value, enchantment (ENAM id), enchantment capacity, maximum condition, uses and quality, filled from the type's data subrecord below. A light is carriable in game only with LHDT flag 0x2.

**Sizes (O, `esmdump layout`; every record of the type in all three masters has exactly one data subrecord of this size):**

| Type | Records MW / TR / BM | Merged | Data | Other item subrecords |
|---|---|---|---|---|
| WEAP | 485 / 74 / 110 | 616 | WPDT 32 | ENAM (enchantment ID, 8–32 bytes) |
| ARMO | 280 / 96 / 79 | 408 | AODT 24 | ENAM; INDX/BNAM/CNAM parts (§4.4) |
| CLOT | 510 / 31 / 42 | 581 | CTDT 12 | ENAM; parts |
| MISC | 536 / 55 / 76 | 585 | MCDT 12 | |
| BOOK | 574 / 49 / 44 | 635 | BKDT 20 | TEXT (book body, up to ~12 KB), ENAM (scrolls) |
| ALCH | 258 / 6 / 2 | 264 | ALDT 12 | ENAM 24 (effects, one or more); TEXT = **icon** (ALCH has no ITEX; e.g. `m\Tx_potion_cheap_01.tga`) |
| INGR | 95 / 12 / 26 | 126 | IRDT 56 | |
| APPA | 22 / 0 / 5 | 22 | AADT 16 | |
| LOCK | 6 / 0 / 0 | 6 | LKDT 16 | |
| PROB | 6 / 0 / 0 | 6 | PBDT 16 | |
| REPA | 6 / 0 / 4 | 6 | RIDT 16 | |
| LIGH | 574 / 44 / 74 | 676 | LHDT 24 (above) | |
| CONT | 890 / 104 / 133 | — | CNDT 4, FLAG 4 | NPCO 36 (×0..n) |

Merged counts are asserted by `items_masters_every_item_decodes`.

**Layouts.** Offsets in bytes. Field order: O for every row (the values below are what `esmdump items` prints, and they read as sensible stats: weights, prices, damage ranges). Names of fields: U (public modding knowledge) unless marked.

| Sub | Layout |
|---|---|
| WPDT | +0 `f32` weight, +4 `i32` value, +8 `i16` type, +10 `u16` health, +12 `f32` speed, +16 `f32` reach, +20 `u16` enchantment capacity, +22 `u8` chop min, max, +24 slash min, max, +26 thrust min, max, +28 `u32` flags |
| AODT | +0 `i32` type (§4.4), +4 `f32` weight, +8 `i32` value, +12 `i32` health, +16 `i32` enchantment capacity, +20 `i32` armour rating |
| CTDT | +0 `i32` type (§4.4), +4 `f32` weight, +8 `u16` value, +10 `u16` enchantment capacity (max 3000 in the masters) |
| MCDT | +0 `f32` weight, +4 `i32` value, +8 `u32` flags |
| BKDT | +0 `f32` weight, +4 `i32` value, +8 `i32` scroll (0/1), +12 `i32` skill raised when read (−1 none; 523 of 667 records), +16 `i32` enchantment capacity |
| ALDT | +0 `f32` weight, +4 `i32` value, +8 `i32` auto-calculate value (1 in one record only) |
| IRDT | +0 `f32` weight, +4 `i32` value, +8 `i32` effect[4], +24 `i32` skill[4], +40 `i32` attribute[4] |
| AADT | +0 `i32` type, +4 `f32` quality, +8 `f32` weight, +12 `i32` value |
| LKDT, PBDT | +0 `f32` weight, +4 `i32` value, +8 `f32` quality, +12 `i32` uses |
| RIDT | +0 `f32` weight, +4 `i32` value, +8 `i32` uses, +12 `f32` quality — **uses and quality are swapped relative to LKDT/PBDT** (O: `hammer_repair` reads uses 20, quality 0.8; read the other way the quality would be a denormal float) |
| CNDT | `f32` capacity (weight); 0 on harvestable plants |
| FLAG (CONT) | `u32` flags |
| NPCO | `i32` count, `char id[32]` NUL-padded |

**Enumerations and flags:**
- **Weapon type** (`WeaponType`; U, spot-checked against names: iron dagger and shortsword 0, longswords 1, claymores 2, daedric club 3, battle axes 8, arrows 12, bolts 13): 0 short blade, 1 long blade one-hand, 2 long blade two-hand, 3 blunt one-hand, 4 blunt two-hand close (warhammers), 5 blunt two-hand wide (staves), 6 spear, 7 axe one-hand, 8 axe two-hand, 9 bow, 10 crossbow, 11 thrown, 12 arrow, 13 bolt.
- **Weapon damage:** projectiles (types 9–13) keep their damage in chop; slash and thrust are 0 for arrows (O).
- **Weapon flags** (I, by survey): **0x1 ignores normal-weapon resistance**: set on every silver, glass, ebony, dwarven and daedric weapon and on every enchanted weapon; clear on plain iron, steel, chitin. **0x2 silver**: set only by Bloodmoon, which re-defines the silver weapons with 0x3 (Morrowind.esm's `silver longsword` has 0x1; the merged record has 0x3, V `items_masters_known_stats`). The 74 records with 0x2 are all named Silver or Nordic Silver, plus a few Bloodmoon uniques (Bloodskal, Clanbringer, Winterwound Dagger, Haakon's Lucky Break, Mace of Aevar Stone-Singer). Histogram: 0 ×150, 0x1 ×445, 0x3 ×74.
- **VFX_\* weapons:** 16 WEAP records named `VFX_*Bolt` / `VFX_Multiple*` are type 12 (arrow) with every stat 0 and no name: spell-projectile visuals, not loot (O).
- **MISC flags:** 0x1 key (I). 305 records set it; 301 have "key" in the ID, the other 4 are Bloodmoon quest items (`BM_Seeds_UNIQUE`, `BM_bearheart_UNIQUE`, ...). 39 key-named records do not set it.
- **Gold:** `Gold_001`, `Gold_005`, `Gold_010`, `Gold_025`, `Gold_100` are MISC with weight 0 and value 1, 5, 10, 25, 100 (**V**, `items_masters_known_stats`). The runtime counts every pile as that many one-coin `Gold_001` (I: the game shows one gold count).
- **Apparatus type** (`ApparatusType`; U, spot-checked on the apprentice set: mortar 0, alembic 1, calcinator 2, retort 3).
- **IRDT:** an empty slot has effect −1. Skill and attribute are meaningful only for effects that take one; otherwise they are 0 or −1 (both occur, O).
- **CONT FLAG** (I, by survey): 0x8 always set; **0x1 organic** on exactly the harvestables (flora, kollops, kwama egg sacks, diamond and other ore rocks: 143 records); **0x2 respawns** on the plants (108 records with 0xb), not on the rocks or kollops (35 with 0x9). Histogram: 0x8 ×984, 0x9 ×35, 0xb ×108.
- **NPCO negative counts** (I): 1,245 CONT NPCO entries (of 4,640) have a negative count; the ones inspected are in merchants' chests and closets (e.g. `de_r_chest_01_cienne1`, the alchemist Cienne Sintieve's chest, holds −1 of several potions next to positive ones). Read as "restocks after sale"; the magnitude is the count. NPC_ NPCO counts can be negative too (hex survey of Morrowind.esm: 1,427 NPC_ NPCO entries have a negative count, O). The runtime keeps `ItemStack::restocks`.

### 4.17 Magic effects, ENCH and SPEL

**ENAM effect (24 bytes; ALCH, ENCH, SPEL)** (`MagicEffect`, `decodeMagicEffect`): +0 `i16` effect index (MGEF), +2 `i8` skill (−1 none), +3 `i8` attribute (−1 none), +4 `i32` range (0 self, 1 touch, 2 target), +8 `i32` area, +12 `i32` duration, +16 `i32` magnitude min, +20 `i32` magnitude max (layout O; names U). Checked across every ALCH, ENCH and SPEL in the merged masters (`items_masters_every_item_decodes`): effect in 0..142 and range in 0..2 everywhere; the only anomalies are `shadowstrike_en` (magnitude 200–100, min > max) and `orc strength enchantment` (no effects at all). `p_restore_health_c` reads effect 75 (Restore Health), self, 5 s, magnitude 2 (V).

**ENCH** (708 / 46 / 42; 795 merged): NAME, ENDT (16): +0 `i32` type (0 cast once, 1 cast on strike, 2 cast when used, 3 constant effect), +4 `i32` cost per use, +8 `i32` maximum charge, +12 `u32` flags (0x1 auto-calculate) (O / U), then ENAM effects. Every item ENAM names an ENCH that exists (V). Code: `EnchantmentData`, `WorldDatabase::findEnchantment`. Scroll enchantments are type 0 with cost = charge (`sc_hellfire_en` 47 / 47).

**SPEL** (990 / 45 / 33; 1,065 merged): NAME, FNAM (name), SPDT (12): +0 `i32` type (0 spell, 1 ability, 2 blight, 3 disease, 4 curse, 5 power), +4 `i32` magicka cost, +8 `u32` flags (0x1 auto-calculate, 0x2 player start spell, 0x4 always succeeds) (O / U), then ENAM effects. Code: `SpellData`, `WorldDatabase::findSpell`. Types are all in 0..5 (V).

**MGEF** (143 in the merged masters): INDX (`i32` effect index), MEDT (36): +0 `i32` school (0 alteration, 1 conjuration, 2 destruction, 3 illusion, 4 mysticism, 5 restoration), +4 `f32` base cost, +8 `i32` flags, +12/16/20 `i32` colour, +24 `f32` speed, +28 `f32` size, +32 `f32` size cap (U), then ITEX (icon), PTEX (the picture its particles show), sounds CSND, BSND, HSND, ASND, looks CVFX, BVFX, HVFX, AVFX (cast, bolt, hit, area: ids of STAT and WEAP records with a model), DESC. In the masters the flags hold only 0x200 (spellmaking) and 0x400 (enchanting), both or neither (O, all 141 records); nothing marks an effect as proof against Reflect. Neither is set for 76, 84, 100, 126 and 133 to 140. Code: `MagicEffectData`, `WorldDatabase::magicEffects()`.

**PGRD** (`ash/nav`): DATA (12): +0 `i32` grid x, +4 `i32` grid y, +8 `i16` granularity, +10 `u16` point count; NAME (cell); PGRP: 16 bytes a point: `i32` x, y, z, then a byte of flags, a byte with the number of links and two unused; PGRC: `u32` point indices, each point's links in turn. Points are cell-local outdoors and absolute indoors. Interiors have grid 0,0 and are told apart from the outdoor cell 0,0 by name. Links run both ways (checked on Seyda Neen).

### 4.18 BSGN: birthsigns

Counts: 13 / 0 / 0. Code: `BirthsignData`, `decodeBirthsign`, `WorldDatabase::birthsigns()` / `findBirthsign` (lower-cased ID; a later file replaces the earlier record). Survey: `esmdump layout <esm> BSGN`.

| Sub | Size | Meaning | Conf |
|---|---|---|---|
| NAME | var | Birthsign ID (e.g. `Wombburned`, `Lady's Favor`) | O |
| FNAM | var | Display name (`The Atronach`, `The Lady`) | O |
| TNAM | 29–32 | Constellation image, relative to `Data Files\Textures` (`Birthsigns\Tx_birth_atron.tga`) | O |
| DESC | var | Description | O |
| NPCS | 32 | Spell ID, NUL-padded, ×1..3 (19 in all): abilities, powers and spells granted | O, V |

Verified (`character_masters_birthsigns`): every NPCS names an existing SPEL; The Atronach (`Wombburned`) grants `wombburn` (ability: effects 67 spell absorption 50, 84 Fortify Maximum Magicka 20, 136 stunted magicka); The Lady grants `lady's favor` and `lady's grace`. The Fortify Maximum Magicka magnitudes are 5 (`fay ability`, The Mage), 15 (`elfborn ability`, The Apprentice) and 20 (The Atronach), matching the menu's 0.5×, 1.5× and 2.0× magicka bonuses, i.e. magnitude / 10 (I). Races use the same effect: `magicka mult bonus_5` (Breton), `magicka mult bonus_15` (High Elf).

### 4.19 SKIL: skills

Counts: 27 / 0 / 0, one per skill. There is **no NAME**: INDX identifies the record. Code: `SkillData`, `decodeSkill`, `WorldDatabase::skills()` (27 entries by index).

| Sub | Size | Meaning | Conf |
|---|---|---|---|
| INDX | 4 | `i32` skill index 0..26 | O, V |
| SKDT | 24 | +0 `i32` governing attribute (order as RADT), +4 `i32` specialization (0 combat, 1 magic, 2 stealth), +8 `f32` use values ×4 (experience per kind of use) | O (use values U) |
| DESC | var | Description | O |

**Skill order** (INDX; display names equal the GMST `sSkill*` strings, V `character_masters_skills`): 0 Block, 1 Armorer, 2 Medium Armor, 3 Heavy Armor, 4 Blunt Weapon, 5 Long Blade, 6 Axe, 7 Spear, 8 Athletics, 9 Enchant, 10 Destruction, 11 Alteration, 12 Illusion, 13 Conjuration, 14 Mysticism, 15 Restoration, 16 Alchemy, 17 Unarmored, 18 Security, 19 Sneak, 20 Acrobatics, 21 Light Armor, 22 Short Blade, 23 Marksman, 24 Mercantile, 25 Speechcraft, 26 Hand-to-hand. Attribute names equal `sAttribute*` (V).

Verified: indices 0..26 each once; 9 skills per specialization; Long Blade → Strength, Alchemy → Intelligence, Block → Agility, Illusion → Personality, Athletics → Speed; Unarmored is magic, Marksman stealth. GMST `fPCbaseMagickaMult` = 1.0 in the masters.
