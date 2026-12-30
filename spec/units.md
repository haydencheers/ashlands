# World units, axes and conversion to Unreal

## 1. Original space

- **Axes (V):** right-handed, x east, y north, z up.
  - East and north are established by LAND seams (spec/esm.md §6) and by exterior references lying inside their own grid square (99.969%).
  - Up is established by terrain, gravity-consistent placement and NIF normals.
- **Cells:** 8192 units square (V). Terrain vertices are 128 units apart, with 65×65 vertices per cell (V).
- **Terrain heights:** (VHGT base + accumulated deltas) × 8 (V, spec/esm.md §6).
- **Rotations:** spec/esm.md §5.3 for references, spec/nif.md §8 for meshes.

**Unit length (I, a remaster decision).** The data has no metric unit. We measured:

| Object | Size in units |
|---|---|
| Adult skeleton `base_anim.nif` | pelvis 76, neck 114, head joint 119. A head mesh is ~16 tall, so the top of the head is ≈ 133. |
| Door `ex_common_door_01` | 195 tall, 136 wide |
| Chair `furn_com_chair_01` | 90 tall (high back) |
| Table `furn_com_table_04` | 58 tall |

Taking an adult of 175 cm gives **1 unit ≈ 1.32 cm**. That is the importer default (`-Scale=`). Doors and furniture come out large by real-world standards (a 2.6 m door, a 77 cm table), so the original world is scaled generously around its characters. The value can be changed per import. Revisit when a playable character exists.

## 2. Unreal space

Unreal is left-handed, z up, in centimetres. The importer (`AshConvert.h`) maps:

| Quantity | Conversion |
|---|---|
| Position | (x, y, z) → (x·S, −y·S, z·S), with S = cm per unit |
| Direction / normal | (x, y, z) → (x, −y, z) |
| Rotation | A_ue = F·A·F with F = diag(1, −1, 1), then transposed into Unreal's row-vector FMatrix |
| Triangle order | Kept as stored. The original's counter-clockwise front faces become clockwise after the mirror, which is Unreal's front face (spec/nif.md §8). |
| Yaw of a facing | Unreal yaw (degrees) = degrees(z) − 90 for an original facing (sin z, cos z) |
| UV | Unchanged. The original uses a top-left origin, as Unreal does. Checked visually on planks, thatch and signs. |

## 3. Sea level

The original draws water itself at height 0 (I); there is no water mesh in the data.
- Many shore terrain vertices are exactly 0.
- The sea plane was 10 units **below** 0 until 30 December 2026 and is 1 below since, as what floats (planks, barrels) was placed for a sea at 0 and hung over the water. It is below at all so the sea and the terrain don't z-fight (flicker) where they coincide. This is a remaster choice (reported in review: "clippy" water on the Seyda Neen path).
