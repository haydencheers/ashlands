# Plugins (.esm, .esp)

How a file that others made is laid over the game's own. Sources: public descriptions of the format, and our own reading of files; no other engine's code.

- **A number belongs to a file.** The high byte of FRMR says whose thing it is: 0 this file's own, n the nth of its masters (MAST, in order). The low three bytes are the number in that file.
- **What we call it.** The game's three files keep their numbers, which are unique within a cell (esm.md). Every plugin has a **slot,** 1 to 126, given when it is first found and kept for good (`Saved/Plugins.txt`): its things are `slot << 24 | number`, whatever the order they are loaded in. A change to a master's thing keeps the name of the thing. Saves name things so.
- **Taken away:** DELE within a reference, or in a record of its own (things, scripts, spells, enchantments, sounds, creature sounds, factions, birthsigns, regions, land, path grids, indoor places, topics). A race or class stays for those who are of it and cannot be chosen (ours).
- **Letters:** the files hold Windows-1252; every text, ids too, is UTF-8 from the reading on (`gameText`).
- **In part:** land without heights leaves those that were there (ours). A damaged cell or land record is left out alone.
- **Moved to another cell:** MVRF, then CNAM (a room) or CNDT (two i32, a land cell), then the reference as usual. It stands in the record of the cell it is taken from.
- **Cells:** what a plugin's record leaves out (name, region, colour on the map, water, light) stays as it was.
- **Levelled lists:** the first plugin that changes one replaces it. A later one adds what it has; an entry is kept as often as the one that has it most often. (I, ours: the original lets the last one win, and players merge them by a tool.)
- **Order:** the player's, but `.esm` before the rest, and what a plugin needs before it. One whose master is missing is left out and named.
