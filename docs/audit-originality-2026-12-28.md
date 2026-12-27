# Originality, plagiarism and licensing audit

28 December 2026. Snapshot: main at 45312d93484d9dcd1cb4cc54cb7a045470f03cfb, 207 commits. About 29 files with uncommitted changes in the working tree are not covered.

This is an engineering review, not legal advice. By design this report says nothing about how other projects work. Matches are given by our file and line only.

## 1. Summary

- **No copied code was found by the comparison, with one piece that needs attention.** Every long match I read is explained by game data, file format, standard maths, a published algorithm or engine boilerplate.
- **`Source/AshFormats/src/social/Social.cpp:99-111` needs independent rewriting or a documented allowed source.** It has the same unusual structure and constants as code in the compared set. `spec/rules.md` calls it our own formula and names no source. `Social.cpp:72-97` is a weaker case of the same kind.
- **The clean-room record is not accurate yet.** Three documents say there was one narrow exposure to OpenMW; the repository shows two, plus two runs of an official release. Some lines in the second audit's report look like they came from source and not from the game.
- **The claim that `nif.xml` is BSD-licensed is not supported** by its repository.
- **No original assets were found** in the repository or its history. A few short lines of quoted dialogue should be trimmed.
- **There is no licence, notice or copyright line at all.** PolyForm Noncommercial 1.0.0 fits the owner's aim and conflicts with nothing found, provided the first item is settled.
- **Before publishing:** a personal email address is on all 207 commits.
- **No sign of disassembly or decompilation** of any Morrowind program was found in the repository.

## 2. Method

Ours: 254 source files, 435,271 tokens. Theirs: 29,919 unique files from 34 checkouts (section 5).

| Pass | What it compares | Threshold | Matches |
|---|---|---|---|
| Exact tokens | Code with comments removed, names case-folded, numbers and strings kept | 14 tokens in a row, at least 6 different | 11,690 rows; 212 of 30+ tokens; 45 of 50+; 13 of 100+ |
| Structure only | As above with all names and strings blanked | 40 tokens, at least 7 different | 2,050 rows; 97 of 100+ |
| Comments and prose | Runs of words, including our documents | 6 words | 401 |
| String literals | Whole string | 6 characters | 1,426 |
| Numbers | Whole constant | 4 characters | 334 |
| Unreal Engine 5.9 source (Runtime, Developer, Editor) | Exact tokens | 20 tokens | 1,243 rows; 13 of 30+; longest 41 |
| Game text | Our whole history against text of the three masters | 6 words | 65 |

- The index of our code was complete, not sampled. A run of tokens occurring more than 12 times in our own code was skipped. One row is one matching run in one of their files, so a common idiom gives many rows.
- Exact runs of 30 or more tokens touch 218 distinct lines of ours, out of about 46,000.
- I ranked the results, opened the strongest ones, and judged the rest from file, line and length. I did not open all of them.
- Automated matching misses rewritten or translated code. So I also read our rule code directly: social, combat, crime, magic, making, alchemy, leveled lists, path grids, AI wandering, greetings, locks, wear, and the dialogue filter. I read the lexer and most of the parser, and only the start of the magic runtime. I compared barter, disposition, spell cost and leveled lists side by side with another implementation. For the others I judged style, sources and the automated results.

### False positives, with the reason

| Our lines | Size | Explanation |
|---|---|---|
| `src/magic/Magic.cpp:11-33`, `include/ash/magic/Magic.h:23-36` | up to 229 tokens | Magic effect names and fixed indices. Names match the game's own settings. |
| `src/vfs/Sha256.cpp:11-47`, `tests/test_vfs.cpp:44-47` | up to 134 | Published SHA-256 constants, steps and test vectors |
| `src/nif/NifAnimation.cpp:249-251`, `tests/test_nif.cpp:223-225` | 116 | Standard quaternion-to-matrix formula |
| `tests/test_nif.cpp:391-393`, `tools/nifsurvey.cpp:172-174` | 70 | Standard matrix maths |
| `src/character/Character.cpp:12-21`, `tests/test_character.cpp:199-206` | 61 | Skill and attribute names in game order |
| `src/dialogue/Dialogue.cpp:31-41`, `include/ash/dialogue/Dialogue.h:25-97` | 51 exact, 153 structure | Dialogue function list from the file format and the Construction Set |
| `src/vfs/FileSystem.cpp:19-24` | 41 | Generic path lower-casing |
| `src/items/Items.cpp:16-18` | 29 | Published SplitMix64 random number constants |
| `src/script/Lexer.cpp:7-31`, `src/esm/WorldRecords.cpp:9-34`, `tools/esmdump_inventory.cpp:647-660` | 179-281, structure only | Plain switch or table layout, unrelated content |
| Console commands and window headers in AshRuntime | 40-56, structure only | Unreal Engine's required patterns |

(Paths starting `src`, `include`, `tests` or `tools` are under `Source/AshFormats/`.)

- **Format parsers:** no exact run over 35 tokens other than maths. No sign of copying.
- **Script lexer and parser:** longest exact run 31 tokens, a generic helper. The design follows defects catalogued in our own data. No sign of copying. The compiler and VM were judged from the automated results only; none stood out.
- **Dialogue filter, combat, magic runtime, AI:** no significant code match beyond the tables above. `Items.cpp:136-158` (leveled lists) is similar in outline, which the rule itself largely dictates; `spec/esm.md` names a public source.
- **Comments and prose:** longest shared run 15 words, all lists of game terms or short factual phrases. No copied passage.
- **Unreal Engine source:** only boilerplate and Slate layout idioms. Nothing suggests engine code was pasted in.

## 3. Findings by severity

### High

**H1. Barter price rule: rewrite, or document an allowed source.**
- Where: `Source/AshFormats/src/social/Social.cpp:99-111`, `price()`. Added in commit aca0232 (25 December).
- Kind: same unusual structure and same unusual constants. No identical text beyond short fragments.
- How much: most of the function's arithmetic.
- Confidence: high that the similarity is real. Low on how it got there.
- Common source: possible. I believe this rule of the original game has been widely published, but I could not confirm a page: UESP refused automated access (403). The model that wrote it may have known it from training.
- Problem either way: `spec/rules.md` §7 says such formulas are ours unless marked, and the barter entry names no source.
- Action: have someone who has not seen this audit's working material write a new rule from our own spec, or measurements of the original. Alternatively record an allowed source, first checking that it was not itself derived from OpenMW, as PLAN.md §1.1 requires.

### Medium

**M1. Disposition rule, `disposition()`: same treatment.** `Social.cpp:72-97`. Same overall structure, moderate confidence. Much of it is explained by the game's own setting names. The faction part, lines 76-92, is the part to rewrite from our spec or to source.

**M2. The clean-room record contradicts itself.**
- PLAN.md:20, docs/architecture.md §7 and spec/README.md describe one controlled exception. `docs/audit-openmw-2026-12-25.md` is a second source-reading audit. docs/plan-playtest.md:36-37 also mentions only the first.
- spec/README.md:21 and spec/nif.md:9 say OpenMW was not used in any form. `docs/audit-2026-12.md:6-9`, 72 and 556-563 record two runs of an official release for comparison. That is observation, not source reading, but the rule as written does not allow it.
- This audit is a third source-reading exposure and must be recorded.
- Action: correct the rule and the record. State each exposure, its date, who read what, and what came back.

**M3. Lines that should not be on our side.**
- `docs/audit-openmw-2026-12-25.md`: remove 44 and 57 (counts and make-up of another project's list). Remove, or re-derive from the game or its documentation, 130, 137, 155, 163, 178 and 184.
- `docs/features.md`: 103, 111, 129 and 162 state specific behaviour with no source. Confirm each from data or play, or reword as a plain feature name.
- I saw no code, formulas or constants from another project in these documents.
- Action: if any of our code was written from those lines, note it, and re-derive it from an allowed source. Removing them from the current files leaves them in history.

**M4. `nif.xml` is described as BSD-licensed.**
- Where: PLAN.md:17 and :348, spec/nif.md:8.
- The only licence file in the [nifxml repository](https://github.com/niftools/nifxml) is GPL-3.0, added in 2018. The XML file has no licence header. NifSkope and niflib, separate projects, are BSD.
- Risk is limited: we took layout facts, checked them against our data and corrected four. No copied description was found.
- Action: correct the statement and describe it as "licence unclear, facts only, verified against our data". PLAN.md:21 forbids code from other GPL tools, so also decide whether this source stays allowed.

**M5. Personal information.** See section 4.5.

**M6. No licence, notices or copyright lines.** Without a licence, publishing gives nobody clear permission to use the code, and does not state the noncommercial terms the owner wants.

### Low

**L1. Spell cost has no source.** `src/magic/Magic.cpp:80-91`, `baseCost()`. I recognise this as the original's published rule from general knowledge; spec/rules.md §8 calls such rules ours. Document an allowed source or re-derive.

**L2. Wrong or missing "ours" labels.** Section 7 and 8 of spec/rules.md use a blanket label. Mark each rule as game setting, public source, measurement or our own design. The armour rule, `src/combat/Combat.cpp:86-87` and 247-274, rests on game settings, but its slot weights have no named source.

**L3. Quoted game dialogue.**
- Longest runs: spec/dialogue.md:339 (19 words) and :327 (17).
- Also `Source/AshFormats/tests/test_session.cpp:391`, 517, 518; `tests/test_dialogue.cpp:375`; spec/scripts.md:48-66 (script fragments); docs/importer.md:578-789.
- docs/architecture.md §9 allows only the few words needed to identify a record. Trim these, or test by record ID or a hash.

**L4. Interface text identical to the game's.** Examples: `AshCharacter.cpp:425`, `AshInventory.cpp:550`, `AshCombat.cpp:351`, `AshDialogue.cpp:639`. Short phrases, low risk. Best fix: read them from the player's game settings at runtime.

**L5. "UESP is licensed for reuse"** (PLAN.md:17). UESP text is [CC BY-SA 2.5](https://en.uesp.net/wiki/UESPWiki:Copyright_and_Ownership). Facts may be used. Copied wording would bring attribution and share-alike terms. None was detected against the compared projects; I did not compare with UESP itself.

## 4. Other checks

### 4.1 Disassembly
Nothing in the files or history suggests any Morrowind .exe or .dll was decompiled or disassembled. The word appears only for our own bytecode printer and in the rules forbidding it. docs/plan-playtest.md records a separate search of session logs, which I did not repeat.


### 4.2 Game content
- All 1,494 stored file versions and all 310 paths ever used were checked. No ESM, BSA, NIF, texture, sound, book or whole script was found, original or converted.
- `Content/Ashlands/Data/quest-completions.txt` and `quest-markers.txt` hold identifiers and numbers only (committed versions; both have uncommitted changes that need a look).
- `docs/inventory.md`, `docs/features.md` and `spec/scripts.md` hold long lists of names and counts. These are factual and look reasonable.

### 4.3 Third-party material
- No vendored libraries, fonts or images. So no third-party notice is missing for the repository today. A packaged build is different: it needs the notices for Unreal Engine and its bundled components.
- MP3 decoding uses the dr_libs copy shipped with Unreal (`AshRuntime.Build.cs:11`, `AshSound.cpp:11`), public domain per its readme. It is not in our repository.
- Nine `.uasset` files are ours, made by `AshMaterials.cpp`. Four refer to an engine texture by path; no engine content is included.

### 4.5 Personal information
- A personal email address and username: author field of all 207 commits.
- Home-folder paths containing the username: in history, removed from current files at a063bb3.
- Install drive path: `AshData.cpp:32`, `tests/test_main.cpp:17`, `tools/regress.ps1:7`, PLAN.md:48, docs/inventory.md:28.
- List of the owner's computers: PLAN.md, lines 330-337.
- Seven local `worktree-agent-*` branches should not be pushed.
- No passwords, tokens or keys were found by pattern search.

(4.4, 4.6, 4.7, 7 and 8 are left out: licence, names, housekeeping.)

## 5. What was compared

GitHub addresses are https://github.com/ followed by the name.

| Project | Commit | Licence |
|---|---|---|
| https://gitlab.com/OpenMW/openmw | 6c98afd0a84f | GPL-3.0 |
| same, tag openmw-0.45.0 | e29e3248fcf5 | GPL-3.0 |
| TES3MP/TES3MP | 49be5b6405d6 | GPL-3.0 |
| dbykadorov/morrowind-ue5 | dae8dd901fec | MIT |
| KaldarAralay/UEMW | ac5b26f6a02f | MIT |
| maxwell1500/UnrealMorrowind | 2826b21bbe90 | none stated |
| Valounek/unrealMW | 53a294913fd4 | none stated |
| Hobbergib/Guar-Morrowind-Wii | dd6ff54ee72e | GPL-3.0 |
| FlyingFathead/amiwind | beea09d20f8f | GPL-3.0 |
| TheLostPantheon/vita-wind | d44863a1eb3e | GPL-3.0 |
| TopherLee513/kagrenac | 1d744a38f38a | MIT |
| arycama/MorrowindUnity | 4ec28efcf0c6 | Unlicense |
| ColeDeanShepherd/TESUnity | f4d5e19f68da | MIT-style |
| exyorha/tesparse | 8ac93df38642 | MIT |
| demonixis/ESMSharp | 2e980386984e | MIT |
| Toma400/Espirit | b845fa359e9c | "MIT NON-AI" |
| DagothGares/kTools | 5063100066b0 | MIT |
| AdrienPiechocki/Morrowind-to-Godot | a2a1571e223c | MIT |
| christopherverch/rust_esm | fac6502068cd | none stated |
| FaultyRAM/bsa3-hash | 9cb172694e62 | Apache or MIT |
| Ortham/esplugin | 407b3e3a1986 | GPL-3.0 |
| SquireWyrm/nifly-rs | 395ca331707c | GPL-3.0 |
| ousnius/nifly | c90c8e9c8371 | GPL-3.0 |
| niftools/niflib | e29166183e23 | BSD |
| niftools/nifskope | 3a85ac55e65c | BSD |
| niftools/nifxml | 970a6238218a | GPL-3.0 licence file |
| bryantmh/tes4skyrim | 2f202a41fad0 | none stated |
| stjiub/tes3x | afa491f30f93 | GPL-3.0 |
| Greatness7/tes3conv | 0d6687321960 | MIT |
| MWSE/MWSE | 2747f43a280b | GPL-2.0 |
| uesp/mwnifplugin | 92b321bb7470 | MIT |
| KinzhaldeDagas/Taunt-in-Engine | d1ddaad0117e | none stated |
| Virtastic/OpenTES3 | 4f05115bf69e | GPL-3.0 |
| rfuzzo/tes3edit | 4dfb31724007 | none stated |

Unreal Engine 5.9 source came from the local install. One Unreal demo, "Morrowind Rebuilt", has no public source and was not compared.

## 6. Limits
- Token matching cannot prove originality. Logic learned from elsewhere and rewritten can escape it, and only part of the code was read closely.
- Only one state of each project was compared, except OpenMW (two).
- UESP, forums and closed-source projects were not compared.
- I cannot tell how a rule was learned. That includes what the AI models used here saw in training.
- The Unreal EULA text used may be out of date.
- Uncommitted work was not audited.
