# Virtual file system and ownership check

How Ashlands finds a file named by the data, and how it confirms the player owns the original game. Governing decisions: [docs/architecture.md](../docs/architecture.md) §2 and §3.3.

Provenance: our own inspection of the Steam install on the development machine (directory listings, `sha256sum`), plus the archive format in [bsa.md](bsa.md). Tags as in [README.md](README.md).

## 1. What is in `Data Files` (O)

The Steam release (GOTY, all patches) holds, at the top level, only the masters and their archives:

| File | Size (bytes) |
|---|---|
| Morrowind.esm | 79,837,557 |
| Tribunal.esm | 4,565,686 |
| Bloodmoon.esm | 9,631,798 |
| Morrowind.bsa | 310,459,500 |
| Tribunal.bsa | 64,986,032 |
| Bloodmoon.bsa | 118,425,318 |

and five folders of loose files:

| Folder | Files | Contents |
|---|---|---|
| `Sound` | 7,158 | Effects (`Sound/Fx/...`), creature sounds (`Sound/Cr/...`) and every voice line (`Sound/Vo/...`). Not in any archive. |
| `Music` | 18 | `Music/Explore`, `Music/Battle`, `Music/Special` MP3s |
| `Fonts` | 8 | Bitmap fonts (`.fnt`, `.tex`) |
| `Splash` | 11 | Loading screen images |
| `Video` | 17 | Bink movies |

Meshes, textures, icons and book art are only in the archives. In this install **no loose file has the same path as an archived file**, so the override order between loose files and archives (§3) is never exercised by the shipped data. It matters for mods and for other releases. (O for this install; the order itself is (U): the convention that loose files win comes from how mods are distributed, not from an observation here.)

## 2. Paths

A path as written in the data (`meshes\x\ex_common_house_01.nif`, `Fx\FOOT\walkl_br.wav`, `textures\tx_wood.tga`) is turned into a **virtual path** before any lookup:

1. ASCII letters become lower case. Other bytes are kept as they are. (O: the data names files in mixed case and the original runs on a case-insensitive file system; Mac and Linux file systems are case-sensitive, so this rule is required there.)
2. `\` becomes `/`.
3. Runs of `/` collapse to one; leading `/` and `./` are removed.

So `Meshes\\X\EX_Common_House_01.NIF` and `meshes/x/ex_common_house_01.nif` are the same file.

Folder prefixes are part of the path. Data that names a sound gives it relative to `Sound` (`Fx\FOOT\walkl_br.wav`); a mesh relative to `Meshes`; a texture either way (§4). Callers add the prefix; the file system does not guess it.

File names with bytes above 127 do not occur in this install (O). If one did, loose files would be matched by the UTF-8 bytes the operating system reports and archived files by their stored bytes; the two may differ (U).

## 3. Layers and priority

The file system is an ordered list of read-only **layers**. A lookup searches from the last-added layer to the first and returns the first hit.

| Order added | Layer | Kind | Status |
|---|---|---|---|
| 1 | Morrowind.bsa | original | done |
| 2 | Tribunal.bsa | original | done |
| 3 | Bloodmoon.bsa | original | done |
| 4 | Loose files below `Data Files` (sub-folders only) | original | done |
| 5+ | Each classic mod's BSAs, then its loose files, one mod after another in mod order | original | planned (C1) |
| next | Our remaster archives, in their own priority | remaster | planned (A7) |
| last | Remastered mod archives (made for Ashlands), in mod order | remaster | planned (C1) |

The order is architecture.md §2: remastered mod assets over our remastered assets over mod assets over the base game.

- Archives follow the masters' load order, so a later archive replaces an earlier one's file of the same path (bsa.md, I).
- The loose-files layer indexes every file **inside a sub-folder** of `Data Files`. Files at the top level (the masters, the archives, anything else) are not assets and are not indexed.
- A lookup can be restricted to **original** layers. The cache builder and the leak gate use that to reach the original even when a remaster replaces it.
- A hit reports its layer and, for an archive, the entry's offset and size. That pair identifies the original bytes for the cache (architecture.md §3.2).

## 4. Texture names

Textures are named loosely in the data. A texture reference resolves to a virtual path by these rules, unchanged from bsa.md / nif.md §9:

1. Normalise (§2). Drop a leading `textures/`.
2. Drop the extension, whatever it is (`.tga` names usually point at a `.dds` file).
3. Try `textures/<path>` and then `textures/<file name only>`, each with `.dds`, then `.tga`, then `.bmp`.

The first candidate that exists in any layer wins. Remaster layers take part: a remastered `textures/tx_wood.dds` replaces the original even if the data names `tx_wood.tga`.

## 5. Ownership check

The game runs only on a player's own copy of the original. At startup:

1. For each file (three masters, three archives) the check reads its size and SHA-256. This is asked at **every** start.
2. One that matches the list of **known releases** is taken. Only hashes and sizes ship; never any part of the files.
3. One that is not on the list is taken if it is **whole**: a game file or an archive that can be read from end to end, with a plausible number of records or files (`isWhole`). So copies from GOG or CD, and patched ones, are played (the owner, 31 December 2026; before that they were turned away).
4. Morrowind.esm and Morrowind.bsa must be there. An expansion is used when both its files are.
5. If a file is missing or damaged, the game names it and does not start.

Nothing processed is kept on the disk today but these hashes. If that changes, it is used only while the original it came from is still there (docs/architecture.md, 3.4).

Hashing about 590 MB takes a few seconds, so results are remembered: a small file in the per-user cache folder records, for each checked file, its size, modification time and SHA-256. If the size and modification time are unchanged, the remembered hash is used. Deleting the cache folder forces a full check (`-AshFreshCache` does this for every test run).

### Known releases

| Release | File | SHA-256 |
|---|---|---|
| Steam, Game of the Year (O) | Morrowind.esm | `5c3c8c2cbd20e25901b59b3ece33d36b7ef0e3d60ad8d11828bcc61a5ead1647` |
| | Tribunal.esm | `2ace511f23cc2a9ddd5f3aa59c7919789b9378cf4b17c8ae3375dd6b782f3f2b` |
| | Bloodmoon.esm | `bd27090d0e6ad4c1bf1abc83f1a2dac56fcc82cae7bfe8263c413fb301801357` |
| | Morrowind.bsa | `3dcd5e6bfa08245521a53374bf733ee5c920df49103898a15aa31144ad64cf48` |
| | Tribunal.bsa | `3901e7a146f7a64a4ae9534c80d5974f7ab15adf5c48c4561d9313c0f7831d69` |
| | Bloodmoon.bsa | `7c20956791400d958cb407f0b7c1c19ceaf46719df7eb724d0b450299360bd7c` |

Other releases (GOG, disc, unpatched expansions, localisations) have different files; whether each plays like Steam's is untested (U).

## 6. The per-user cache folder

| Platform | Folder |
|---|---|
| Windows | `%LOCALAPPDATA%\Ashlands\Cache` (not the parent folder: a packaged Unreal game keeps its saves and settings in `%LOCALAPPDATA%\Ashlands\Saved`) |
| macOS | `~/Library/Caches/Ashlands` |
| Linux | `$XDG_CACHE_HOME/ashlands`, else `~/.cache/ashlands` |

It holds the remembered hashes (`hashes.txt`) now and the asset cache later (architecture.md §3.2). Everything in it can be rebuilt from the original files.
