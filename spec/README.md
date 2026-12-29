# Clean-room specifications

Implementers work **only** from the documents in this folder. Each fact in a spec carries a confidence tag and a provenance note.

## Confidence tags

| Tag | Meaning |
|---|---|
| **O** | Observed: structure seen directly in the data files, such as sizes, counts and byte layout. |
| **I** | Inferred: a meaning deduced from values (for example, a field reading 0.75 in every interior next to colour-like values → fog density). Plausible, not proven. |
| **V** | Verified: an automated test in `Source/AshFormats/tests` checks it across every record in the masters. |
| **U** | Unverified or external: not yet observed in our data (for example ESP-only features), or taken from a permitted external source. Needs a test case. |

## Provenance rules

- **Allowed:**
  - Hex inspection and the survey tools in `tools/survey`.
  - Black-box play of the original game.
  - Bethesda's own docs and the `Morrowind.ini` comments.
  - Permissively licensed third-party format notes, after checking their license. Cite them inline.
- **Forbidden** as a source for these specs (audits by separate agents are recorded in docs/provenance.md §4): OpenMW in any form (code, docs, wiki, issues), other GPL implementations, and disassembly of the game executable.
- **One exception:** a disposable auditor's plain-language list of *what* features exist (docs/features.md). It never says *how*; specs never cite it. See docs/architecture.md §7.
- When a spec is wrong, fix the spec first, then the code.

## Index

| Spec | Covers |
|---|---|
| [dialogue.md](dialogue.md) | DIAL/INFO dialogue and journal records, SCVR conditions, load-order merge of responses, response selection, dialogue session (greetings, topic list, links, Choice, text substitution) |
| [esm.md](esm.md) | ESM/ESP container, file header, world records (CELL, references, LAND, LTEX, REGN), placeable base objects, item stat blocks, leveled lists, ENCH and SPEL |
| [bsa.md](bsa.md) | BSA archive layout and lookup |
| [nif.md](nif.md) | NIF 4.0.0.2 meshes and animation: every block layout, the matrix and quaternion conventions, skinning, data anomalies |
| [textures.md](textures.md) | DDS (DXT1/3/5, uncompressed) and TGA as found in the data; decoding rules |
| [units.md](units.md) | World axes, unit length, terrain scale, sea level, and the conversion to Unreal space |
| [scripts.md](scripts.md) | SCPT records and the script language front end: lexer, grammar, AST, every tolerance rule the shipped scripts need, the function table |
| [script-runtime.md](script-runtime.md) | Script execution: instances and frames, value rules, the bytecode, the VM and its host interface, format strings |
| [rules.md](rules.md) | Our Remastered rules (not the original's): actor stats incl. NPC autocalc, melee and ranged hits, armour, fatigue, skill use, crime |
| [world.md](world.md) | The world left to itself: who comes back and whose body goes, how far sounds carry, water, music, where lamps shine from, moons, stars and clouds |
| [bink.md](bink.md) | The films: container, what is publicly described of picture and sound, what is missing, how scripts use them |
| [observations/subrecord-stats.md](observations/subrecord-stats.md) | Generated survey: each subrecord's tag, count and size range for every record type |
| [observations/nif-block-types.md](observations/nif-block-types.md) | Generated survey of NIF block type names |
