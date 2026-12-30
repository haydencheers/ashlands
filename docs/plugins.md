# Plugins others have made

Ashlands loads plugins made for the original: new lands, people, quests, things and models. **This is new.** So far it is tried with small ones of our own.

## Putting one in
1. Make a folder for it in `Ashlands/Mods`, and put into it what the mod's download holds: the `.esm` or `.esp`, `Meshes`, `Textures`, `.bsa` and so on. Folders within it, as `00 Core`, are looked through.
   Plugins that lie beside the game's own files are found as well.
2. Start the game and choose **Plugins** in the main menu. What was found is listed, switched off.
3. Switch on what you want. *Load it earlier* and *later* move the one pressed last. What one needs is loaded before it in any case.
4. **Start the game again now.** The records are read once, at the start.

## Good to know
- A plugin whose master is missing says so on that page and is left out.
- A save remembers its plugins. Loaded without one, it says what is missing. A save made *in* a place of a missing plugin is not loaded.
- `Saved/Plugins.txt` keeps a number for each plugin; what it adds is known in saves by it. Do not change the numbers.
- **What does not work:** mods that need the script extender (MWSE) or OpenMW's Lua; and those that change rules which are ours (the chance to hit, the odds of a spell) change nothing.
- The main menu and the loading screens stay as they are, whatever a mod brings.

How it is laid over the game: [spec/plugins.md](../spec/plugins.md). Tests: `tests/cases/plugins.txt`.
