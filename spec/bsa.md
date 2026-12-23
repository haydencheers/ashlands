# BSA archives (version 0x100)

Provenance:
- Hex inspection of `Morrowind.bsa`, `Tribunal.bsa` and `Bloodmoon.bsa` (Steam GOTY).
- The survey script used for PLAN.md §2.
- Checked by the tests in `Source/AshFormats/tests/test_bsa.cpp`.

All integers are little-endian `u32` unless stated otherwise.

## Layout

| Part | Layout | Conf |
|---|---|---|
| Header (12 bytes) | `u32 version` (0x100 in all three), `u32 hashTableOffset`, `u32 fileCount` | O |
| File table | `fileCount` × `{u32 size, u32 offset}`, starting at byte 12 | O |
| Name offsets | `fileCount` × `u32`. Offset of each file's name within the name blob. | O |
| Name blob | NUL-terminated paths, such as `meshes\x\ex_common_house_01.nif`. Backslash separators, lower-case in practice. It runs up to `12 + hashTableOffset`, so its size is `hashTableOffset − 12·fileCount`. | O |
| Hash table | `fileCount` × 8 bytes, at `12 + hashTableOffset`. The hash algorithm is unknown (U). We don't need it: we look files up by name. | O |
| File data | Starts at `dataStart = 12 + hashTableOffset + 8·fileCount`. Each file's bytes are at `dataStart + offset`, length `size`. Stored uncompressed (I→V). | O→V |

Example: Morrowind.bsa has `hashTableOffset` = 490,680 and 11,090 files, so the hash table sits at byte 490,692 and the data starts at byte 579,412.

## Verification oracles

- **File counts:** 11,090, 1,174 and 1,545.
- **File bounds:** every file lies within the archive.
- **File signatures:** every `.nif` starts with `NetImmerse File Format`, every `.dds` with `DDS `, and every `.kf` with `NetImmerse` too.
- **Name sorting:** whether files are sorted by name or by hash is U and not relied on.

## Lookup semantics

Paths are matched case-insensitively, with `/` and `\` treated as equal (I). Later archives in the load order override earlier ones for the same path (I). Loose files in `Data Files` override archives (I, to be confirmed by black-box test).
