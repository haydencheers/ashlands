# Review notes

## Saved games (2026-12-25)

F5 saves, F9 loads, and dying loads your newest save. The game also saves by itself every 5 minutes of play and a
second after you go through a door (three rotating slots). Saves are in `Ashlands/Saved/SaveGames`.

To try: pick something up, F5, drop some health or walk elsewhere, F9. Then go through a door after a minute of play
and check that a file called `autosave1.ashsave` appears.

Tested with console commands, not the keys: indoors and outdoors in both directions, health, gold, time, position,
loading after death, and both autosaves. **F5 and F9 themselves are untested** (the engine uses them for debug views
by default; `Config/DefaultInput.ini` removes that).

Not saved yet:

- Where people and moved objects are: they go back to their starting places.
- Fights in progress and hostility: after loading, nobody is still attacking you.
- Stat changes that scripts made to people other than you.

**Escape** opens a small menu: continue, save, load the last save, new game, quit. (Also untested as a key; `Ash.Menu`
opens it.) There is no list of saves yet; the console command `Ash.Load autosave2` loads a particular one.

**Music** now plays from your `Music` folder: explore tracks, and battle tracks while someone is fighting you. The
volume is `Ash.MusicVolume` (0.4; 0 turns it off). I checked the track changes in the log, not by ear.

The scripts the data files mark to run from the start of a game now run, and a save remembers which game files it was
made with (a mismatch is logged).

## 2026-12-24, overnight

The game now builds everything it shows and plays from your own Morrowind files: places, people, sky, sea, distant
land, sounds and voices. It ran with `Ashlands/Content/Morrowind` moved away entirely.

### To try

Outdoors, starting in Seyda Neen:

```powershell
.\launch-test.ps1
```

A new game from the prison ship:

```powershell
.\launch-test.ps1 imperial_prison_ship
```

Fixed since your last test: the first left click draws the weapon (the next one swings), and the constant creaking
is gone.

### What to look for

- **Interiors** are lit a little differently: less orange than the converted ones, about the same brightness.
- **Hitches while walking** across cell borders, now that cells are built as you go (about 17 ms of terrain per cell,
  plus its objects, one cell a frame).
- **Sounds**: footsteps, doors, weather, voices and region ambience should all be there. I checked them by logs and
  signal levels, not by ear.
- A tutorial or message box pauses fights while it is open, as in the original.

### Known gaps

- Leaving a building for the first time takes about 3 s; later exits are instant.
- Weapons attach to people who fight in this mode (checked in the log; have a look that they sit right in the hand).
- A packaged build (not needed yet) would lack some special collision shapes and two engine assets.

### Decisions I made that you might want to change

- **No disk cache yet** (plan step 7). Profiling showed a third of the build time was spent on something nothing used;
  removing that bought more than a cache would for now. See architecture.md §6.
- **The converter is gone** (2026-12-25, as you asked), with the code that loaded its output and about 4 GB of
  converted files. The game reads only your original files.
- **First-person arms** are now the original ones: your race and sex, worn gloves and sleeves, and the original
  animations for drawing, walking and attacking. Please check how the dagger sits and how each attack reads.
