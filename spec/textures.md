# Textures: DDS and TGA

## Provenance

- **Our own data and tests:** a header survey of all 6,319 `.dds` files in the three master BSAs (`nifsurvey dds`), plus the 11 TGA splash screens in `Data Files\Splash`.
- **External reference:** DDS, DXT1/3/5 (S3TC) and TGA are public, documented formats (Microsoft DirectDraw Surface documentation, the S3TC block compression description, the Truevision TGA specification). The decoder was written from that public knowledge.
- **Tests:** `tests/test_image.cpp`.
- **Code:** `ash/image/Image.h`. Output is always 8-bit RGBA, top row first.

## 1. DDS in the archives (O, V)

Every file is a 128-byte header (`"DDS "`, `u32 size = 124`, …) followed by the mip chain, largest level first.

| Field (byte offset) | Use |
|---|---|
| 12 / 16 | height / width |
| 28 | mip count. **0 in 396 files.** Treat 0 as 1 (no mips stored). |
| 80 | pixel format flags: `0x4` FourCC, `0x40` RGB, `0x1` alpha present |
| 84 | FourCC |
| 88, 92–104 | RGB bit count and channel masks |

**Formats found:**

| Format | Files | Notes |
|---|---|---|
| DXT1 | 4,215 | |
| DXT3 | 2,011 | |
| Uncompressed 32-bit | 93 | Masks R `00ff0000`, G `0000ff00`, B `000000ff`, A `ff000000`. Stored B, G, R, A in memory. |

No DXT5 is present, but it is supported. All dimensions are powers of two except one file. Sizes range from 16×16 to 512×512. The most common are 32×32 (1,410), 256×256 (1,086) and 128×128 (1,021).

**Verified (V):** all 6,319 files decode at every stored mip level (29,189 levels), and each mip chain fits inside its file. 1,924 textures have at least one pixel with alpha < 255.

## 2. Block compression (V by synthetic tests)

Each 4×4 pixel block is 8 bytes (DXT1) or 16 bytes (DXT3/5). Blocks are in row order. Edge blocks of non-multiple-of-4 images are cropped.

**Colour block (8 bytes).**
- Layout: `u16 c0`, `u16 c1` (RGB565), then `u32` 2-bit indices, pixel 0 in the lowest bits, row-major.
- RGB565 expands to 8 bits by bit replication.
- If `c0 > c1`: the palette is c0, c1, (2c0 + c1)/3 and (c0 + 2c1)/3.
- Otherwise, in DXT1 only: c0, c1, (c0 + c1)/2, and transparent black.
- DXT3/5 always use the four-colour mode.

**DXT3 alpha.** 8 bytes before the colour block hold 16 × 4-bit alphas, row-major, low nibble first. A 4-bit value v becomes v × 17.

**DXT5 alpha.** `u8 a0`, `u8 a1`, then 48 bits of 3-bit indices.
- If `a0 > a1`: 8 interpolated values.
- Otherwise: 6 interpolated values plus 0 and 255.

## 3. TGA (V)

Supported:
- Image types 2 (true colour), 3 (greyscale), 10 and 11 (their RLE forms).
- 8, 24 and 32 bits per pixel. No colour map.
- Descriptor bit 5 = top-left origin; otherwise rows are stored bottom-up.

The 11 splash screens in `Data Files\Splash` all decode. Textures referenced as `.tga` by meshes and LTEX are stored as `.dds` in the archives (spec/nif.md §9).

## 4. Visual checks

`nifsurvey texbmp <Data Files> <name> <out.bmp>` writes a decoded texture. `tx_wood_grey_planks_01` and `tx_ai_grass_01` were checked by eye: colours and orientation are correct.
