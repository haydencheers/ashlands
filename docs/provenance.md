# Where the rules came from

> **Written afterwards**, on 28 December 2026, from the git history up to `6b1c4b8`, the project's documents and the
> main development session log ("log" below; private, local times). It records what the evidence shows and where it
> is thin. It is not legal advice and draws no legal conclusion.

See also [how-it-was-built.md](how-it-was-built.md), [decisions.md](decisions.md), the running
[work-log.md](work-log.md) and the specs in
[spec/](../spec/README.md).

## 1. Short version

- **Strongest:** file formats, coordinates, animation data, dialogue merging and the script language. These rest on
  measurements over all the player's files, repeated by tests.
- **Middling:** how the original behaves where the data does not say. Much of this is general public knowledge, held in
  the memory of the AI models, marked "inferred", and usually with **no page cited**.
- **Weakest:** a few formulas with unexplained constants (§3.1), and the list of little-used script functions, whose
  names came through an audit of OpenMW (§4.3).
- **Six agents were given OpenMW's source**, one after another, each only to compare or to list (§4.1 to §4.6). No code is recorded as coming back, but lists, descriptions and nine
  lines of "how" did (§4).

## 2. Kinds of source

| Kind | Meaning |
|---|---|
| **Data** | Read directly from the player's files |
| **Measured** | A rule chosen because it fits the files better than the alternatives, usually with a test |
| **Observed** | Seen in the original game while it was running |
| **Public** | General public knowledge of the game, its formats or its tools |
| **Own** | Our design |
| **Unknown** | No source recorded |

The specs use their own letters: O observed in data, I inferred, V verified by a test, U unverified.

## 3. By subsystem

Tests are in `Source/AshFormats/tests` unless stated. Commits are the main ones, not all of them.

| Subsystem | Source | Evidence | Key commits | Gaps |
|---|---|---|---|---|
| ESM container and records | Data, Measured; Public for many field names | spec/esm.md; `test_esm.cpp` (record counts, framing) | `afab810`, `9554ad1`, `7446451` | Field names and flags often say "public modding knowledge", with no page. Plugin behaviour is untested |
| BSA archives | Data, Measured | spec/bsa.md; `test_bsa.cpp` | `afab810` | Loose files overriding archives is inferred |
| NIF models | Public for the first draft, then Data and Measured | spec/nif.md §1–10; `test_nif.cpp` over 7,482 files | `afab810` | First draft came from general familiarity with NifTools' description. The licence is stated as BSD, but no check of the licence text is recorded |
| Placement and rotation | Measured; Observed once | spec/esm.md §5.3, spec/nif.md §8 and "Placed objects"; `ref_rotation_*`, `ref_yaw_*`; scenario `arkngthand-ramp` | `afab810`, `83d0a61`, `a0abadf` | Axis order is "best fit", not proven |
| Animation and body assembly | Measured, Data | spec/nif.md §11–12; `test_anim.cpp`, `test_actor.cpp` | `54d215c`, `fe14e1a`, `44b6b3c` | How the original picks idle clips is unknown. Ours is a guess |
| Textures and sound files | Public standards, Data | spec/textures.md; `test_image.cpp`, `test_audio.cpp` | `afab810`, `27880e6` | Sound ranges are guesses |
| File system, ownership check | Data, Own | spec/vfs.md; `test_vfs.cpp` | `53862ed` | One known release only |
| Terrain, streaming, distant land | Measured (heights, layout), Own (streaming) | spec/esm.md §6, docs/importer.md §7 and §10.3; `land_*` tests | `1e51313`, `0aaca89`, `c3778af` | None major |
| Light, sky, weather | Data (region chances, colours); Own, tuned by eye | docs/importer.md §10 | `cdf956d`, `189c37e`, `9cf9cdf` | The original's own weather timings are not read |
| Script language | Data, Measured; Public for names | spec/scripts.md; `test_script.cpp` parses all scripts | `a008d49` | Several questions need the original game (§8 there) |
| Script execution | Own design; Public for meanings | spec/script-runtime.md; `test_script_vm.cpp` | `56c8298`, `c72a2ea`, `0beb8b9` | That document says most of it is inferred |
| Script functions the masters use | Data (names, uses), Public (meanings) | spec/scripts.md §6 | `a008d49`, `7c567e2` | Meanings are rarely cited |
| Little-used script functions | Names from an OpenMW-derived list; meanings Public or Own | `AshMoreFunctions.cpp`; audit-openmw-2026-12-25.md | `216a7f1` | See §4.3 |
| Dialogue records and merging | Measured, Data | spec/dialogue.md §1–6; `test_dialogue.cpp` | `cef1d6a` | Names of unused condition codes are said to come from public documentation |
| Dialogue selection and session | Data, Public | spec/dialogue.md §7–9; `test_session.cpp` | `59c8357`, `88548c2` | The filters are all inferred. Topic order rests on "public docs/memory" |
| Characters and creation | Data, Public | spec/esm.md §4.5, §4.15–4.19; `test_character.cpp` | `7446451` | Starting-number rules are inferred |
| Combat, fatigue, armour | Own, with values from game settings; Public for some shapes | spec/rules.md §1–5 and §9; `test_combat.cpp` | `3ce21c4`, `6e7e021` | See §3.1. Reasons for our own constants are mostly not recorded |
| Crime, sneaking, theft | Data (amounts), Own | spec/rules.md §6 and §10 | `3ce21c4`, `a1f241c`, `465527c` | Witness rule inferred |
| Disposition, factions, services | Data (settings), Own, Public | spec/rules.md §7; `test_social.cpp` | `aca0232`, `3b3c348` | Prices and disposition redesigned 28 December: see §3.1 |
| Levelling | Owner's rule for skill weights; game settings for the attribute steps | spec/rules.md §7 | `aca0232`, `abb1379`, `fe16525` | See §3.1 |
| Magic, alchemy, enchanting | Data (effects, costs), Own | spec/rules.md §8; `test_magic.cpp`, `test_alchemy.cpp`, `test_making.cpp` | `9ebcdb1`, `ff54a18`, `fc096cb`, `40428eb` | **Automatic spell cost:** see §3.1. Alchemy and enchanting numbers are not in the spec |
| Werewolves and vampires | Data (scripts, records), Own | docs/audit-2026-12.md notes | `017edc8` | Beast figures are "our own estimate". No spec section |
| Path finding | Data (path grids), Own | spec/esm.md §4.17, spec/rules.md §9; `test_nav.cpp` | `cc84aec`, `d3dc714` | None major |
| Quest targets, markers and completion | Data, Own; Public (UESP) for six entries, §3.2 | docs/quest-targets.md; `test_quest.cpp`, `test_quest_file.cpp`, `questcheck`; cases in `quest-targets.txt` | `db34461`, `fbb7b9e`, `79ad39d`, `97bd7b9` | Few quests checked in the running game |
| Map, interface, controller | Own | docs/review-notes.md | `fc48fdb`, `e5cc18b` | Few tests |
| Saves | Own | `AshSave.cpp` | `2bc6b2d` | No spec section and no format test |

### 3.1 Formulas that need a closer look

These were found by reading the committed code for these notes. The remarks on resemblance are the writer's general
knowledge. They were not checked against any page or any other implementation.

- **Prices and disposition: replaced on 28 December 2026** (`b747fe6`, merged in `d7986d6`) by our own design,
  written from the needs in spec/rules.md §7.1 and §7.2. The next item describes the earlier rule, which stays in the history.
- **Prices, earlier rule** (`price` in `Social.cpp`, since `aca0232`). The spec says the formulas are "ours", written from the data
  and public knowledge. The function has fixed constants, including caps on luck and personality, that no document
  explains. Only the fatigue part is easy to trace: it equals the settings `fFatigueBase` (1.25) and `fFatigueMult`
  (0.5). The rest looks like the formula fans have published for the original game, not a fresh design. **Source not
  recorded.** The code comment is therefore too generous if read as "our own".
- **Automatic spell cost** (`baseCost` in `Magic.cpp`, since `9ebcdb1`). It uses the base cost from the data, plus fixed
  numbers (a divisor and an extra factor for ranged spells). It also looks like the commonly published formula.
  Where it came from was not recorded. Since 28 December it is confirmed by the data: it gives the stored cost of all 715
  calculated spells (`magic_calculated_costs_match_every_record`).
- **Armour coverage and rating** (spec/rules.md §3). Some values are settings and are named. The weights for each body
  part are only marked inferred.
- **Attribute steps on level-up.** The first version (`aca0232`) read the game settings `iLevelUp01Mult` to
  `iLevelUp10Mult`. The present version (`fe16525`) has the steps written into the code. They equal those settings in
  Morrowind.esm, checked on 28 December. Spec and code no longer name the settings.

By contrast, some rules clearly differ from what the settings suggest: the to-hit roll is gone altogether. Since
28 December (`6b70e42`) swing cost, fatigue recovery and fall damage follow the game's settings by name; how those settings
combine is inferred from their names and marked (I) in the spec where it is not certain.

### 3.2 Quest targets settled with a guide (28 December)

Six entries of `quest-targets.json` say more than the game's own data settles. For these UESP, a fan wiki, was used, for facts only
(which place or person is meant), read through search summaries. No page address was recorded. Each fact was then checked against the
data, and none of its text was taken.

| Journal entry | Fact taken |
|---|---|
| `FG_FindPudai` 10 | Roughly where the mine lies (an area is marked) |
| `A1_V_VivecInformants` 1 | That the book is sold in the city |
| `MG_VampireCure` 10 | That a city is where to ask |
| `MS_VampireCure` 10 | Where the name can be asked about |
| `DA_Malacath` 10 | Which shrine is meant |
| `IC29_Crusher` 15 | The place |

## 4. Exposure to OpenMW

The rule is PLAN.md §1.1: OpenMW's source, documentation, wiki and forums are forbidden. These are the recorded exceptions.

### 4.1 First audit: a feature list (24 December, about 15:08 to 15:16)

- **Asked for:** a plain-language list of what an engine must do. The brief banned code, formulas, constants, file and
  type names, and structure. It also told the agent not to open this repository.
- **Came back:** 832 one-line items in 19 areas.
- **Review:** the main development agent found **nine lines that described how something is calculated**: derived stats,
  level-up, disposition, damage, armour, spell magnitude, resistances, sleep and movement speed. It cut them back to the
  bare feature (log, 15:16).
- **Used for:** the backbone of docs/features.md (`adfc3cc`), merged with an inventory made from the game data alone.
- **Source deleted:** checked by the main agent (log, 15:16).

**Weak points**
- The reviewer was the same agent that went on to write the game. It read the nine lines before trimming them, and some
  of those subjects were programmed later: disposition and level-up in `aca0232`, resistances in `9ebcdb1`. The combat
  and armour rules (`3ce21c4`) are three hours **older** than this audit.
- The untrimmed lines are not in the repository, so a reader cannot judge how much they gave away.
- One phrase looks like a trace. features.md calls some values "Morrowind.ini [Fallback] values", but the player's
  `Morrowind.ini` does not contain that word (checked 28 December). It probably came with the list.

### 4.2 Second audit: gaps (25 December, 15:16 to 15:46)

- **Asked for:** a comparison of our engine with a complete one, as player-visible behaviour. If a number was needed, the
  agent was to name a public source and not give the number. It was then also allowed to **run** an official OpenMW release.
- **Came back:** docs/audit-2026-12.md (`b0daa7a`), 117 items. It says most findings come from reading *our* code and
  counting the data. Two short runs of OpenMW compared four behaviours: a ring's menu, health of people elsewhere,
  wearing two rings, and a diseased kwama queen.
- **The agent reported** reading no further than OpenMW's top-level folders, and deleting everything (log, 15:46). The
  first claim is its own word.
- **Used for:** about thirty commits of fixes. The four compared behaviours relate to `c47a14f`, `f1702ea` and `75c3532`.

### 4.3 Third audit: script functions (25 December, 18:10 to 18:18)

- **Asked for:** a check of every script function OpenMW supports against ours, and a feature comparison.
- **Came back:** docs/audit-openmw-2026-12-25.md (`0c224f4`). It gives the size of the other engine's function list and
  how that list divides, which goes a little beyond "what features exist".
- **Also came back:** a plain file of **function names**, left in the temporary folder. The main agent compared it with our
  table to see what was missing (log, 18:24). The report does not mention that file.
- **Used for:** `216a7f1`, about seventy new entries in the function table and their behaviour.
- **What this means:** the *names* belong to Morrowind's script language, but for functions the masters never use, our
  route to them was OpenMW's list. The argument patterns and behaviour were written by our agent. `AshMoreFunctions.cpp`
  says names and meanings are "the Construction Set's", but **no look-up in the Construction Set or its help is recorded**.

### 4.4 Fourth audit: originality (28 December) - done

An agent with access to OpenMW and 32 other public projects compared them with commit 45312d9. It reported only where
our lines look similar. Results and actions: [audit-originality-2026-12-28.md](audit-originality-2026-12-28.md).
The author of these notes did not read its files.

### 4.5 Fifth audit: how complete the engine is (29 December)

- **Asked for:** the owner asked how complete our engine is beside OpenMW, and that the agent pass on no code, only descriptions of features in plain words.
- **Came back:** [audit-2026-12-29.md](audit-2026-12-29.md): 107 gaps, described as what a player sees, with places in *our* code.
- **Review:** the document was searched for code before use; it holds only names of ours and of the game's script functions. The sources lay in a folder of their own and were
  deleted, which the main agent checked (work-log.md).
- **Used for:** the order of work in plan-to-finish.md. The main agent did not read the auditor's notes or its files.

### 4.6 Sixth audit: how complete the engine is, again (30 December)

- **Asked for:** the owner asked for the same question once more, after a day of closing gaps, under the same rule.
- **Came back:** [audit-2026-12-30.md](audit-2026-12-30.md): counts by area and 16 findings, with places in *our* code. From the sources it took one thing, by its own account: the list of the original's script function names, to confirm that ours answers to every
  one the game's files use. The list itself did not come back.
- **Review:** the report was searched for the other engine's name before use. The sources were deleted; the main agent saw that the folder is gone.
- **Beside it, the same day:** a check of the public copy for licences and private things compared our code with six public projects, OpenMW among them. It named only our own files and lines.

### 4.7 What the AI models may already know

The code was written by AI models. Commit messages name Claude Opus 5.5, Claude Sonnet 5.6 and Claude Opus 5.6. Their
training may have included public material about Morrowind and OpenMW, possibly including source code. Nobody can list
what they saw. Instructions not to use OpenMW limit what an agent looks up, not what it learned before. General knowledge
from training was allowed on purpose (decisions.md, D-06).

## 5. What the record does not show

- **Hardly any public page is cited as having been read**, §3.2 and two guides named in spec/world.md apart (without page or date). PLAN.md asks for each source and its licence to be recorded. The main
  session log up to 27 December has no web search or page fetch. spec/dialogue.md credits UESP and Construction Set
  documentation, but no page or date is given. Helper agents' own logs were not opened for these notes, so look-ups by
  them cannot be ruled out. "Public" in §3 should be read as "from memory" unless shown otherwise.
- **Little observation of the original game.** The plan relies on it. The clear recorded case is the owner's readings and
  screenshot for the Arkngthand ramp (`72e7ce4`, `a0abadf`). Many checks listed in the specs as "black-box" are open:
  spec/scripts.md §8, spec/dialogue.md §8 and §9.7, spec/script-runtime.md §10.
- **No real wall between spec writers and coders.** PLAN.md says implementers work only from the spec. In practice agents
  often wrote both, sometimes the code first.
- **Work before the first commit.** `afab810` arrived as one large commit of about 8,500 lines. The steps before it are
  only in the log.
- **Decompiling.** PLAN.md forbids it. A search of the repository and session logs on 27 December found none
  (docs/plan-playtest.md, `3e7bd7e`). A search cannot prove that nothing was missed.
- **Private evidence.** The session log supports several statements here, and an outsider cannot check it.

## 6. What these notes cannot prove

- That no line of code resembles OpenMW or another project. Only a comparison can address that (§4.4).
- That a model did not repeat something from its training without saying so.
- That the throwaway agents reported everything they read, or read only what they reported.
- That a rule marked "public" was in fact published, or under what licence.
- Anything about the legal effect of these facts.

What they do show is a dated series of commits in which formats were measured, rules were tested, and wrong ideas were
dropped for recorded reasons ([decisions.md](decisions.md) §5).

## 7. Closing the gaps

1. Find and cite a permitted public source for the price and spell-cost formulas, or replace them with our own design.
2. Name the level-up settings in the code and spec, or read them again from the data.
3. Check the meanings of the functions added in `216a7f1` against Construction Set help, and cite it.
4. Add spec sections for alchemy, enchanting, werewolves, quest targets and saves.
5. Run the open checks in the original game and record the results with dates.
6. Check the licence of NifTools' `nif.xml` and record it.
7. Keep the session logs somewhere safe. They are the only record of some reasons.
