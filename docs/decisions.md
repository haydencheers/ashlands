# Decision record

> **Written afterwards**, on 28 December 2026, from the git history up to `6b1c4b8`, the project's documents and the
> main development session log. Nobody kept this list at the time. "Log" means a dated entry in that private session
> log; the log is not in the repository. Times are local (UTC+11). Where no reason was found, the entry says
> **reason not recorded**.

Status: **in force**, **superseded**, **reversed** or **closed**.

Overview: [how-it-was-built.md](how-it-was-built.md). Evidence for rules: [provenance.md](provenance.md).

## 1. Ground rules

### D-01 Clean room (23 December) - in force
- **Decided:** work from the player's data, observation of the original game, Bethesda's documentation and permitted
  public write-ups. OpenMW in any form, other GPL engines and disassembly are forbidden.
- **Why:** the owner asked for a clean-room implementation (log, 23 Dec 14:41). The plan adds that OpenMW's licence is
  incompatible and that disassembly would break the game's licence and contaminate the work.
- **Changed:** PLAN.md §1.1, spec/README.md. In the first commit, `afab810`. Exceptions: D-13, D-14.

### D-02 Private build, publishable later (23 and 24 December) - in force
- **Decided:** a private build. No original assets are ever distributed, so a later release stays possible.
- **Why:** the owner's choice (log, 23 Dec 14:48).
- **Changed:** PLAN.md §1.2; imported assets were ignored by git from `afab810`. `a063bb3` removed personal paths.

### D-03 One Remastered ruleset, no classic mode (23 December) - in force, later qualified
- **Decided:** hits always connect; combat and progression are our own design. Match the original only where quests,
  scripts and dialogue depend on it.
- **Why:** players who want the original rules can play the original game (PLAN.md §5; log, 23 Dec 14:48).
- **Changed:** `afab810`, then the rules in `3ce21c4`, `9ebcdb1` and others.
- **Later:** see D-28. The current aim is closer to the original's look and content than the first plan suggested.

### D-04 Portable library, separate from Unreal (23 December) - in force
- **Decided:** all format and rule code is C++20 with no Unreal or operating-system dependency.
- **Why:** headless tests, and Windows, macOS and Linux as targets (PLAN.md §3.2, §8).
- **Changed:** `Source/AshFormats`, `afab810`.

### D-05 Every fact has a source and a confidence letter (23 December) - in force, unevenly followed
- **Decided:** facts go in `spec/` with O, I, V or U (observed, inferred, verified, unverified).
- **Why:** so that implementers work from the specs, and tests rather than memory settle questions (PLAN.md §1.1).
- **In practice:** the same agents often wrote both spec and code, and some specs came after the code. The log for
  23 Dec 15:41 says the NIF spec was written last. See provenance.md §5.

### D-06 General public knowledge may be used (23 December) - in force
- **Decided:** what a model knows from public information is acceptable, and can be checked against public sources.
- **Why:** the agent reported that its first NIF layouts came from general familiarity with NifTools' public format
  description. The owner accepted that (log, 23 Dec 15:43 and 15:50).
- **Alternative recorded:** a fresh session could rewrite the reader from the spec alone. Not done.
- **Changed:** the provenance section of spec/nif.md, in `afab810`.

### D-07 Compile the scripts from their source text (24 December) - in force
- **Decided:** parse the script text in the data, compile it to our own bytecode, and never decode the original's.
- **Why:** the records carry the source, so there is no need to reverse-engineer bytecode (PLAN.md §2).
- **Changed:** design `56c8298`, parser `a008d49`, compiler and virtual machine `c72a2ea`.

## 2. How the game's assets are used

### D-08 Convert art once in the editor (23 December) - superseded by D-09
- **Decided:** records load at run time; models, textures and levels are imported into Unreal assets.
- **Why:** imported assets can use Unreal's Nanite, Lumen and streaming (PLAN.md §3.1).
- **Changed:** the importer, from `afab810` to its last version in `61d7b46`.

### D-09 Parse, never convert (24 December) - in force
- **Decided:** original assets are read from the player's install at run time and never become project assets.
- **Why:** the owner's rule (log, 24 Dec 15:00). A build then contains no original files, which makes distribution
  easier to check.
- **Cost accepted:** a large rewrite, and no Nanite for original models.
- **Changed:** `adfc3cc` (docs/architecture.md), then `53862ed`, `bf83c7b`, `c3778af`, `5d8b5cb`, `f9656f3`, `1326519`
  and `27880e6`. Default at `49951f4`. The converter was deleted at `31f20ec`, removing about 2,900 lines.

### D-10 Ownership check (planned 23 December, built 24 December) - in force
- **Decided:** the game starts only when the masters and archives match known hashes.
- **Why:** it must not run without the player's own copy (PLAN.md §1.2).
- **Changed:** `53862ed`. Only the Steam Game of the Year edition is known so far.

### D-11 A local cache is allowed, then put off (24 December) - deferred
- **Decided first:** processed data may be cached on the player's machine, tied to the original files (`adfc3cc`).
  Converting everything at boot was then preferred, after a measurement (`a05be77`).
- **Then:** profiling showed about a third of model build time went on tangents that nothing used. Removing them helped
  more than a cache would for now.
- **Changed:** `1493e16`. No cache has been built.

### D-12 Asset order and separate packs (24 December) - in force, mostly not built
- **Decided:** remastered mod assets win over our remastered assets, then classic mods, then the base game. Packs sit
  beside the originals and never modify them.
- **Why:** the owner's order (log, 24 Dec 16:35). Whether classic plugins can be kept at all was left open, because our
  rules may move too far from the original's.
- **Changed:** `85035e2`. A draft contract followed in `6b1c4b8`. Only the base-game layers exist.

## 3. The OpenMW exceptions

### D-13 A throwaway agent may list features (24 December) - used, then widened
- **Decided:** a disposable agent may read OpenMW's source to list *what* an engine must do, in plain words. No code,
  formulas, constants or structure.
- **Why:** the owner wanted the full scope before continuing (log, 24 Dec 15:00). A second list was made from the game
  data alone, for the same purpose.
- **Changed:** docs/features.md, docs/inventory.md and architecture.md §7, in `adfc3cc`.

### D-14 Two more audits (25 December) - done
- **Decided:** a gap audit, whose agent could also run OpenMW and our build side by side, and then a function audit.
- **Why:** the owner asked for full checks of missing features and functions (log, 25 Dec 15:16, 15:17 and 18:10).
- **Changed:** `b0daa7a` and `0c224f4`. Fixes followed in `c47a14f` and later commits, and in `216a7f1`.
- **Note:** architecture.md §7 was not updated for these. What crossed over is in provenance.md §4.

### D-15 Comparing behaviour means running, never reading (26 to 27 December) - in force
- **Decided:** a comparison with another engine may only run it. Any tool for the other side is a separate project by an
  agent that never works on this engine.
- **Why:** a proposal in the log treated OpenMW as the main reference. The reply was that reading its source for specs
  would break the clean room (log, 26 Dec 18:02).
- **Changed:** docs/testing.md (`dc6fa80`), docs/plan-playtest.md (`719cf9c`). Not built.

## 4. Our own rules and additions

### D-16 Our own combat, magic and social rules (24 to 25 December) - in force
- **Decided:** no to-hit roll, active block, spells that never fail, no dice for locks. Settings from the data are used
  where they exist.
- **Why:** D-03. Reasons for individual constants are mostly **not recorded**. A balance test records the intended
  outcome for a few fights (spec/rules.md §2).
- **Changed:** `3ce21c4`, `aca0232`, `9ebcdb1`, `6e7e021`, `465527c`, `7995098`, `fc096cb`.

### D-17 Quest markers, as areas where the original has you ask around (25 December) - in force
- **Decided:** markers on by default. A search area replaces the exact spot where the original expects questions.
- **Why:** quest markers were in the first plan as a modern convenience. The reason for the search area is not stated
  beyond that wording.
- **Changed:** `1c119fb`, `db34461`.

### D-18 Quest additions stay apart from game data (26 December) - in force
- **Decided:** an overlay file of IDs says when a quest without an ending counts as complete. Game scripts never see it.
- **Why:** the owner asked for an addition that loads on top and does not edit the original data (log, 26 Dec 11:44).
- **Alternative recorded:** list such entries separately as notes. The plan held this until `01185b4` replaced it.
- **Changed:** `fbb7b9e`. The marker corrections file from `db34461` works in the same way. On 28 December both were
  replaced by `quest-targets.json` (quest-targets.md), which the game reads the same way and mods can add to.

### D-19 Art pack is a separate project of new work (26 December) - in force
- **Decided:** the engine looks like the base game. Reimagined art is an optional pack, made only of new work. Community
  mods are installed by players and never bundled.
- **Why:** a scope decision by the owner. Community packs are their authors' work.
- **Changed:** `83d0a61`, `0b20ed4`. It narrows PLAN.md §4, where all shipped art was to be remastered.

### D-20 Fast travel (26 to 27 December) - closed
- **Decided:** not to do it. It had been added as a request in `83d0a61`.
- **Why:** the owner: Morrowind is meant to be played without it.
- **Changed:** `f3452aa`, defects.md row 34.

### D-21 Bink films (25 to 30 December) - closed
- **Decided:** films are played, by FFmpeg, which each player installs; without it they are passed by. It may be put beside the game itself once there is a finished build to hand out.
- **Why:** neither Unreal nor Windows reads this format ([spec/bink.md](../spec/bink.md)), and a decoder of our own would need constants out of somebody else's. The owner chose this on 30 December, after deciding on the 29th that films are to be played at all.
- **Not shown:** `bethesda logo.bik` and `mw_logo.bik` ("Bethesda Softworks Presents") at the start. The owner, 30 December: this is not a game of theirs, so it should not open as one.
- **Before:** scripts that play a film carried on without it; recorded in `216a7f1`.

## 5. Reversals and corrected mistakes

These show rules being tested against data and play, and changed when they failed.

### D-22 NIF layouts corrected from the data (23 December)
- **Was:** first layouts from general knowledge. Booleans were read from their low byte only.
- **Found:** that broke 2,320 files. Four layouts were wrong in all (log, 23 Dec 15:43).
- **Now:** all 7,482 files parse with exact framing (spec/nif.md). In `afab810`; the wrong versions were never committed.
- **Also:** an early importer reversed the triangle order and drew every surface inside out. 4.37 million triangles
  against 8,578 settled the right order (spec/nif.md §8).

### D-23 Levelled list flags (24 December)
- **Was:** the meaning of the item list flags had been read wrongly.
- **Now:** corrected by a survey of the data in `9554ad1` (spec/esm.md §4.6).

### D-24 Collision (24 December)
- **First:** hidden collision shapes in models were almost all ignored. Only 1 of 4,126 meshes had used its own
  (`69246fd`).
- **Then:** every run-time mesh shared one cached collision shape, because each lacked its own cache key. Fixed in
  `c3778af`. architecture.md §6 records it as a trap to remember.

### D-25 Levelling, changed twice (25 December)
- `aca0232` and `3b3c348` built a choice of attributes, as in the original.
- `abb1379` removed it the same morning, because PLAN.md §5 said no multipliers. The log (06:41) calls the first
  version a mistake.
- `fe16525` brought it back in the afternoon at the owner's request. Now every skill counts: major 1.5, minor 1.25, any
  other 1. PLAN.md was changed to match.

### D-26 Smaller corrections
| What | Was | Now | Commit |
|---|---|---|---|
| Script activation (24 Dec) | The word was found inside message text, so a captain could not be talked to | Whole word only | `249c5c4` |
| Dock creaking (24 Dec) | Out-of-range loops restarted every frame | Loops are kept, and played by distance | `a8c9b4f` |
| Service refusal (25 Dec) | People refused at normal disposition | The value on such a line is a ceiling (log, 06:30) | `3b3c348` |
| Actors not loaded (25 Dec) | Counted as dead by scripts | Answer from their record and remembered state | `c47a14f` |
| Prison ship (25 Dec) | Kept at the dock by our choice, in `ea1e160` | Leaves, as the original's script says | `289baf8` |
| `GetStat` (25 Dec) | Treated as a typing mistake in the data | A known function | `216a7f1` |
| Being over-encumbered (26 Dec) | Stopped all movement | Only stops running; the code calls it a remaster rule, reason otherwise **not recorded** | `7936a65` |
| Script `Rotate` (26 Dec) | Turned the wrong way on two axes, so the Arkngthand doors did not open properly | Same direction as placements | `83d0a61` |

### D-27 The Arkngthand ramp (26 December)
The best recorded example of a wrong theory being tested and dropped.

1. **Report:** a ramp seemed to be missing. All objects loaded, so a wrongly turned block was suspected (`9b8da93`).
2. **Theory:** reversing the tilt on one axis made the ramp meet the floor. But tilted rocks across the game then fitted
   the ground far worse: about 2% close fits against 16%. The change was not kept (`6ed2f11`; log, 13:25).
3. **Measurement:** the owner stood on the ramp in the original game and read positions from its console. The original
   had the same placement data as ours (`72e7ce4`).
4. **Doubt recorded:** the log first says the bottom reading rules out the tilt theory (13:37), then takes that back
   (13:41). The conflict with the rocks was written down as unexplained.
5. **Cause:** the model file has its own quarter turn at its root. The original ignores it for placed objects; we
   applied it. A helper agent found this from the data, under orders not to read any other implementation (log, 13:42
   and 13:45).
6. **Check:** vertices shared between neighbouring building pieces rose from 5.8% to 23.0%. A box that has no such root
   node must keep its transform, or it floats (spec/nif.md).
7. **Fixed in `a0abadf`.** It affects about 75 models. A scenario now guards it (`dc6fa80`).

### D-28 What kind of remaster this is (23 to 26 December)
- **23 December:** a full remaster, with AI-made, human-reviewed art replacing everything (PLAN.md §4).
- **26 December:** an engine that plays and looks like the base game, with modern conveniences. New art is optional and
  separate (`83d0a61`, `0b20ed4`; see D-19).
- **Not settled in writing:** PLAN.md §4 and §5 still carry the earlier wording.

### D-29 One list for defects (26 December)
- **Was:** numbered items in batches in the play-test plan (`791dfc4`).
- **Now:** a register with fixed IDs, scenarios and sweeps (`dc6fa80`), and a standing rule to test core gameplay
  (`9f9c57f`).

## 6. Still open

- A licence for the project. PolyForm Noncommercial was suggested (log, 26 Dec); no licence file exists.
- Whether classic plugins will be supported if our rules move further away (architecture.md §8).
- The questions the specs mark for checking in the original game (provenance.md §5).
