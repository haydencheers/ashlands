# Testing

**Standing rule:** try to test core gameplay as it is built or fixed: quests, dialogue, combat, magic, items, trade,
saving and loading. Use a format test for rules in `Source/AshFormats`, and a scenario for anything that needs the
running game. Not everything can be tested; where it cannot, say so.

Build the game first, then:

```powershell
.\tools\regress.ps1          # format tests and game scenarios
.\tools\regress.ps1 -Sweeps  # also the sweeps over all the data
```

Logs and reports go to `build\regress` (not committed: the reports name game records). Test runs use a separate save
folder. A game window opens for each scenario.

## Scenarios (`tests/scenarios/*.txt`)
One file per behaviour that must stay working: `cell:`, then `seconds after start|console command` lines, then
`expect:` and `forbid:` patterns matched against the log. `until:` ends the run early when its pattern appears, and
`seconds:` is the time limit. Start from a cell and console commands, never from a player's save. Add one when a defect
is fixed and put its name in the register.

## Sweeps
These look for faults nobody has reported yet. Their counts are leads to look into, not failures.

| Sweep | Finds | Caveat |
|---|---|---|
| `sweep quests` | Journal steps with no quest marker | The game can still fall back to a person named in the entry. |
| `questcheck check` | Quest target files ([quest-targets.md](quest-targets.md)): IDs, places, routes, ends, entries not covered | By hand for now: `questcheck check <Data Files> Ashlands/Content/Ashlands/Data/quest-targets.json only=<prefixes>`. |
| `sweep links` | Highlighted words in a speaker's line that the speaker has no reply for | Judges only fixed traits. The data is full of these, so the question is whether we highlight them when we should not (D39). |
| `sweep-cells` | Interiors with meshes that fail to load; people with no floor under them | Judged at recorded positions; creatures are left out. |

## Not covered
How things look, sound and feel needs a person. Comparing behaviour with another implementation is for later, and only
by running it: its source is never read (clean room).
