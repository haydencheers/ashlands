# Dialogue: DIAL and INFO

Provenance:
- Whole-file surveys of the three masters with `Source/AshFormats/tools/dialsurvey.cpp` (`subs`, `data`, `scvr`, `scvr2`, `cond`, `links`, `order`, `topic`, `chain`, `merge`, `tokens`; `npdt` and `fact` for spec/esm.md).
- Result-script comments in the data (BNAM text starting with `;`), which often name the condition the designer set. These comments back up the function-code names in §4.4.
- Function names not observed in the data come from public Construction Set documentation (UESP), tagged **U**.

Tests: `Source/AshFormats/tests/test_dialogue.cpp`, `test_session.cpp`. Code: `include/ash/dialogue/Dialogue.h`, `Session.h`.

Confidence tags are defined in [README.md](README.md).

## 1. Layout in the file

Each `DIAL` record is followed directly by its `INFO` records. An INFO belongs to the DIAL just before it. Neither record type had any record flags set, and neither contained a `DELE` subrecord. (O, V)

| | Morrowind.esm | Tribunal.esm | Bloodmoon.esm |
|---|---|---|---|
| DIAL | 2,358 | 893 (617 reopen Morrowind topics) | 860 (610 reopen earlier topics) |
| INFO | 23,693 | 6,757 (2,510 replace earlier INFOs) | 6,504 (2,622 replace earlier INFOs) |

Three Morrowind journal DIALs have no INFOs. (O)

## 2. DIAL

| Sub | Size | Layout | Conf |
|---|---|---|---|
| NAME | 4–37 | Topic ID. Case-insensitive. It is also the text shown for Topic-type entries. | O |
| DATA | 1 | `u8 type`, see the table below | O, V |

| type | Name | MW | TR | BM | Notes |
|---|---|---|---|---|---|
| 0 | Topic | 1,698 | 264 | 220 | Clickable topics |
| 1 | Voice | 8 | 4 | 5 | `Alarm Attack Flee Hello Hit Idle Intruder Thief` |
| 2 | Greeting | 10 | 5 | 5 | `Greeting 0` … `Greeting 9` |
| 3 | Persuasion | 10 | 0 | 1 | `Admire/Bribe/Intimidate/Taunt Success/Fail`, `Info Refusal`, `Service Refusal` |
| 4 | Journal | 632 | 620 | 629 | Quest IDs |

- **O, V:** the counts and names. The names come from the data.
- **I:** the type names.
- When a later file reopens a topic, the type never changes (V). If it ever did, the implementation would take the later type (U).

## 3. INFO

### 3.1 Subrecords

Order: `INAM PNAM NNAM DATA [ONAM RNAM CNAM FNAM ANAM DNAM] [SNAM] [NAME] {SCVR (INTV|FLTV)}* [BNAM] [QSTN|QSTF|QSTR]`. (O)

| Sub | Size | Count (MW/TR/BM) | Meaning | Conf |
|---|---|---|---|---|
| INAM | 13–21 | every INFO | Response ID: a decimal digit string. Unique within a topic only; 219 IDs also appear in another topic. | O, V |
| PNAM | 1–21 | every INFO | ID of the previous response in the topic; `""` if first | O, V |
| NNAM | 1–21 | every INFO | ID of the next response; `""` if last | O, V |
| DATA | 12 | every INFO | See §3.2 | O |
| ONAM | 4–24 | 11,594 / 3,060 / 2,771 | Speaker ID (NPC_ or CREA; 538 merged responses name a creature) | O, V |
| RNAM | 4–9 | 4,756 / 744 / 1,016 | Speaker race | O, V |
| CNAM | 5–20 | 2,223 / 258 / 151 | Speaker class | O, V |
| FNAM | 5–20 | 2,287 / 234 / 159 | Speaker faction. `FFFF` (42 merged responses) is not a faction ID: read as "speaker in no faction". | O, V (resolves) / I (`FFFF`) |
| ANAM | 4–49 | 2,436 / 1,189 / 1,055 | Speaker's cell, §3.3 | O, V |
| DNAM | 7–20 | 1,764 / 286 / 191 | Player faction: the player must be a member | O, V (resolves) / I |
| SNAM | 15–26 | 4,513 / 678 / 1,073 | Sound file below `Sound\`, e.g. `vo\b\f\Hlo_BF026.mp3`. Only Voice topics have it. | O, V |
| NAME | 3–512 | 23,592 / 6,752 / 6,481 | Response text, Windows-1252. 106 merged responses have none: 105 Voice, 1 other. | O |
| SCVR | 5–43 | 24,835 / 6,212 / 5,609 | Condition, §4. Never NUL-terminated. | O, V |
| INTV | 4 | — | `i32` value of the SCVR just before it | O, V |
| FLTV | 4 | 16 / 18 / 6 | `f32` value. Occurs only after float globals and locals (`fX`). | O, V |
| BNAM | 1–595 | 12,799 / 2,492 / 1,853 | Result script source, CR-LF lines. Kept as text. | O |
| QSTN | 1 | 0 / 615 / 623 | `01`: quest-name entry | O / I |
| QSTF | 1 | 0 / 813 / 831 | `01`: quest finished | O / I |
| QSTR | 1 | 0 / 4 / 3 | `01`: quest restart | O / U (meaning) |

- **I:** an SCVR is always followed by exactly one INTV or FLTV (O, V). Six condition slots at most.
- **V:** every unknown subrecord is a decode error. None occur in the masters.

### 3.2 DATA (12 bytes)

| Offset | Type | Meaning | Conf |
|---|---|---|---|
| 0 | u32 | Topic type. Always equals the parent DIAL type. | O, V |
| 4 | i32 | Non-journal topics: minimum disposition (0–95, steps of 5 or 10). Journal topics: journal index. | O / I |
| 8 | i8 | Minimum NPC rank in its faction; -1 = any | O / I |
| 9 | i8 | Speaker gender: 0 male, 1 female, -1 any | O / V (below) |
| 10 | i8 | Minimum player rank; -1 = any | O / I |
| 11 | u8 | Always 0 | O, V |

- **Gender (V):** 5,825 SNAM paths have the form `vo\<race>\<f|m>\`. Of these, 5,775 agree with byte 9 and 49 have gender -1. One is a data error: a female `Hit` line plays `Vo\a\m\Hit_AM013.mp3`.
- **NPC rank (I):** this rank occurs with FNAM, e.g. 200 `Service Refusal` lines with rank 5 and the text "privileges of rank for the %Faction members". 11 responses carry a rank without FNAM. The implementation then tests the speaker's own faction (U).
- **PC rank (I):** this rank occurs with DNAM in 881 of 887 cases and never with FNAM alone, so it applies to the DNAM faction. In the 6 cases with neither, the speaker's faction is tested (U).

### 3.3 Cell names (ANAM, "Not Cell")

Every ANAM value matches one of these exactly (V):
- a CELL NAME;
- a region display name (REGN FNAM, e.g. `Bitter Coast Region`);
- the GMST `sDefaultCellname` (`Wilderness`).

So the runtime must give a speaker's cell as its display name. An unnamed exterior cell uses its region's name, or `sDefaultCellname` if it has no region. (I)

Of 275 distinct ANAM values, 43 (for example `Balmora`) are also the start of other cell names (`Balmora, Council Club`). The implementation matches ANAM, and Not Cell, against the **start** of the speaker's cell name, so a town filter covers its interiors. This is **I** and needs black-box checking: in Balmora, does an NPC inside the Council Club use the `Balmora` responses?

## 4. SCVR conditions

### 4.1 Encoding

`SCVR` = 5 ASCII characters, then the name with no terminator.

| Byte | Meaning |
|---|---|
| 0 | Slot `'0'`–`'5'`: the row in the editor. Slots strictly ascend within a response but may skip, e.g. `"3"` alone in 1,920 responses. (O, V) |
| 1 | Condition type, §4.2 |
| 2–3 | Function code (two decimal digits) for type `1`. Otherwise two letters, §4.2. |
| 4 | Comparison `'0'`–`'5'`, §4.3 |
| 5… | Name. Empty for type `1`; required otherwise. |

36,656 SCVRs in the three masters all decode (V). The value is the following INTV (`i32`) or FLTV (`f32`).

### 4.2 Types

| Byte 1 | Bytes 2–3 | Type | Count | Name refers to | Evaluates (implementation) | Conf |
|---|---|---|---|---|---|---|
| `1` | `00`–`73` | Function | 7,161 | — | value from the game (§4.4) `op` value | O / I |
| `2` | `sX` `lX` `fX` | Global | 7,296 / 17 / 10 | GLOB (all resolve) | global `op` value; missing global fails | O, V / I |
| `3` | `sX` `fX` | Local | 1,080 / 30 | speaker script variable | local `op` value; a speaker without it fails | O / I |
| `4` | `JX` | Journal | 12,610 | Journal DIAL (all resolve) | quest index `op` value | O, V / I |
| `5` | `IX` | Item | 1,784 | item record (all resolve) | player's count `op` value | O, V / I |
| `6` | `DX` | Dead | 1,956 | NPC_/CREA (all resolve) | death count `op` value | O, V / I |
| `7` | `XX` | Not ID | 698 | NPC_/CREA (all resolve) | speaker ID ≠ name | O, V / I |
| `8` | `FX` | Not Faction | 164 | FACT (all resolve) | speaker faction ≠ name | O, V / I |
| `9` | `CX` | Not Class | 358 | CLAS (all resolve) | speaker class ≠ name | O, V / I |
| `A` | `RX` | Not Race | 201 | RACE (all resolve) | speaker race ≠ name | O, V / I |
| `B` | `LX` | Not Cell | 205 | cell name (all resolve, §3.3) | speaker cell doesn't start with name | O, V / I |
| `C` | `sX` | Not Local | 3,086 | speaker script variable | speaker lacks the variable | O / I |

The letter in byte 2 for types 2, 3 and C is the variable type: `s` short, `l` long, `f` float. Only `fX` takes FLTV. (O, V)

**Negated types (7–C) ignore the comparison and value (I).** The masters use `= 0` and `= 1` for the same intent:
- `price on your head` (Thieves Guild) has four `Not ID … = 0` on different NPCs. These can only mean "none of these".
- `Services` at Fort Pelagiad has `Not Class Guard = 1`, `Not ID shadbak gra-burbug = 1` and `Not ID ygfa = 1`. These can only mean "none of these" too.
- `Not Local NoLore = 0` (3,084 of 3,086 uses) on generic lore keeps out NPCs whose script declares `NoLore`.

Op histograms: Not ID `=0` 107, `=1` 587, `>0` 4; Not Cell `=0` 34, `=1` 169, `>=1` 2.

### 4.3 Comparison

| Byte 4 | Op | Count | Evidence |
|---|---|---|---|
| `0` | `=` | 16,073 | Choice (`=1`…`=23`) |
| `1` | `!=` | 145 | I |
| `2` | `>` | 1,204 | Item `> 0` = "has one" |
| `3` | `>=` | 12,297 | BNAM ";PCClothingMod >= 12000" next to `01423 12000` |
| `4` | `<` | 4,840 | BNAM ";PCClothingMod < 2000" next to `01424 2000` |
| `5` | `<=` | 2,097 | BNAM ";PCHealthPercent<=10" next to `01045 10` |

All **O** for the counts. The meanings are **I**, from the BNAM comments shown.

### 4.4 Function codes (type `1`)

Evidence: **B** = a BNAM comment in the data names the function next to the condition; **C** = values and context fit; **–** = not used in the masters (name from public CS docs, **U**).

| Code | Name | Uses | Ev. | Code | Name | Uses | Ev. |
|---|---|---|---|---|---|---|---|
| 00 | Reaction Low | 4 | B | 37 | PC Hand To Hand | 2 | C |
| 01 | Reaction High | 2 | B | 38 | PC Sex | 91 | C (0/1) |
| 02 | Rank Requirement | 131 | C (=0..3) | 39 | PC Expelled | 419 | B |
| 03 | Reputation | 47 | B | 40 | PC Common Disease | 83 | B |
| 04 | Health Percent | 277 | B (Hit voice) | 41 | PC Blight Disease | 24 | B |
| 05 | PC Reputation | 37 | B | 42 | PC Clothing Modifier | 206 | B |
| 06 | PC Level | 96 | B | 43 | PC Crime Level | 204 | B |
| 07 | PC Health Percent | 295 | C (Hello lines on PC wounds) | 44 | Same Sex | 157 | B |
| 08 | PC Magicka | – | – | 45 | Same Race | 115 | B |
| 09 | PC Fatigue | – | – | 46 | Same Faction | 551 | B |
| 10 | PC Strength | 1 | C | 47 | Faction Rank Difference | 139 | B |
| 11–37 | PC skill (code − 11 = skill index, Block … Hand To Hand) | see rows | | 48 | Detected | 4 | C ("Who's there?" `=0`) |
| 15 | PC Blunt Weapon | 2 | C (warhammer reward) | 49 | Alarmed | 21 | C |
| 30 | PC Sneak | 2 | B | 50 | Choice | 2,812 | B |
| 35 | PC Mercantile | 3 | B | 51 | PC Intelligence | 11 | B |
| 36 | PC Speechcraft | 14 | B | 52 | PC Willpower | – | – |
| 53 | PC Agility | 4 | B | 63 | Talked To PC | 850 | C (greetings, 0/1) |
| 54 | PC Speed | – | – | 64 | PC Health | 20 | B |
| 55 | PC Endurance | – | – | 65 | Creature Target | 116 | C (Attack voice) |
| 56 | PC Personality | 1 | C | 66 | Friend Hit | 80 | C (Hit voice, =1..4) |
| 57 | PC Luck | 2 | C | 67–70 | Fight, Hello, Alarm, Flee | – | – |
| 58 | PC Corprus | 16 | B | 71 | Should Attack | 4 | C ("That does it." + Goodbye) |
| 59 | Weather | 91 | B (=0..7) | 72 | Werewolf | 7 | B ("keeps werewolf from talking") |
| 60 | PC Vampire | 205 | B | 73 | PC Werewolf Kills | – | – |
| 61 | Level | 6 | B | | | | |
| 62 | Attacked | 9 | B | | | | |

- 42 distinct codes occur (V). Codes 74–99 never occur; the decoder rejects them.
- Four `Hello` responses test 04 (the NPC's health) while their comments talk about the player's health. These look like authoring slips.

## 5. Merging across the load order

### 5.1 Observations

- **Links resolve.** Every PNAM and NNAM in each file names either an INFO in the same file or one from an earlier master. Nothing is left unresolved. (O)
- **INAM is the response's identity.** A later INFO with the same INAM, under the same topic, replaces the earlier one. In the masters, a replacing INFO never moves to a different topic. (O)
- **Expansions resend changed neighbours.** To insert a response, an expansion stores the new INFO and also resends its neighbours with updated PNAM/NNAM. Example: Tribunal adds the quest name to `A1_1_FindSpymaster` and resends Morrowind's first entry with PNAM changed. (O)
- **Bloodmoon is authored against Morrowind only.** Its only master is Morrowind.esm. It repeats 567 of Tribunal's INFOs, such as the quest names, so it works without Tribunal. (O)
- **Nothing is deleted.** No DELE subrecord occurs and no record flag is set. (O)

### 5.2 Rules as implemented (`DialogueDatabase`)

For each DIAL: find the topic by lower-cased ID or create it. The INFOs that follow are placed one by one, in file order.

1. **Existing INAM:**
   - If the INFO is deleted (DELE), remove the response (U, untested).
   - Otherwise replace the response's content; its place is settled at the end of the topic (§5.4).
2. **New INAM:** insert it at the first rule that applies.
   - Empty PNAM: at the front.
   - PNAM found in the topic: directly after it.
   - NNAM found: directly before it.
   - Otherwise: at the end.

A file's INFOs follow chain order, so each PNAM is already placed when it is needed. In the masters every insertion used the front or the PNAM rule (V).

### 5.3 Verification (V)

| Load order | Responses | Topics | Stored links that differ from the merged order |
|---|---|---|---|
| MW | 23,693 | 2,358 | 0 |
| MW + TR | 27,940 | 2,634 | 0 |
| MW + BM | 28,142 | 2,610 | 0 |
| MW + TR + BM | 31,822 | 2,884 | 39 adjacent pairs in 20 topics |

In all four orders there are no dangling links and no duplicates, and every INFO is placed. In the full order, every mismatched pair has one response last written by Tribunal and the other by Bloodmoon: both expansions inserted at the same point without knowing about each other. Bloodmoon's insertions land before Tribunal's at the same anchor:
- after the same PNAM, the later insert comes first;
- at the front, the later file's block comes first.

### 5.4 Override placement

`OverridePlacement::FollowPrevious` moves a replaced INFO behind its new PNAM. In MW+TR and MW+BM it makes no moves, so the two policies agree. With all three masters it moves 734 responses and leaves 33/37 prev/next mismatches, against 35/22 for KeepPosition. Moving pulls Morrowind responses back in front of Tribunal's insertions. 

**`Merge` is the default (I, 2 January 2027).** When a file's lines of a topic are all read, each of them, beginning with the one the others follow, is put behind its PNAM *if* a line its file knew (its own or one of its masters', by the file that had it first) stands between the two, or if it stands before it. Lines of files it did not know are no reason to move. MW+TR+BM: 0 moves, the same mismatches as KeepPosition. With Tamriel_Data, Project Cyrodiil, Tamriel Rebuilt and Stormrider Expanded (124,992 responses): 1 move. How the original engine does it is **U**.

## 6. Journals

Journal INFOs have:
- no speaker filters and no conditions;
- DATA bytes 8–10 = -1;
- the i32 at offset 4 as the index. (V)

**Morrowind.esm has no QSTN, QSTF or QSTR at all** (V). Tribunal and Bloodmoon add them:
- They add a new first entry with index 0, QSTN and the quest title as text, e.g. `Report to Caius Cosades`.
- They resend the final entries with QSTF.

| Merged MW+TR+BM | Count |
|---|---|
| Journal topics | 758 (3 empty) |
| With a quest-name entry | 676. It is always the first response (V). |
| With at least one QSTF entry | 530 |
| QSTR entries | 4 |
| Entries in ascending / descending / mixed index order | 691 / 59 / 8 topics |
| Repeated index within a topic (excluding the name entry) | 0 |

- **Order:** entry order carries no meaning. Entries are found by index. (I)
- **Anomalies (O):**
  - `HR_Shurinbaal` and `CO_12a` set QSTN on an ordinary entry as well.
  - `MS_Warlords` has two index-0 name entries ("The Warlords" first, "Warlords" last).
  - `BM_Airship_a`'s name entry has index 5 and no other entry has index 5.
- **Lookups (I):**
  - `questNameEntry()` = the first QSTN response.
  - `journalEntry(i)` = the first other response with index i. If only the name entry has that index, it is used.

## 7. Response selection (runtime)

`selectResponse(topic, ctx)` returns the first response in merged order that passes every filter. Journal topics return nothing. `DialogueContext` supplies game state, and IDs compare case-insensitively. The filters are checked in this order:

| # | Filter | Passes when | Conf |
|---|---|---|---|
| 1 | ONAM | speaker ID = ONAM | I |
| 2 | RNAM | speaker race = RNAM | I |
| 3 | CNAM | speaker class = CNAM | I |
| 4 | FNAM | speaker faction = FNAM; `FFFF`: speaker has no faction | I |
| 5 | DATA rank | speaker's rank in its faction ≥ rank | I |
| 6 | ANAM | speaker cell name starts with ANAM (§3.3) | I |
| 7 | DNAM | player is a member of DNAM | I |
| 8 | DATA PC rank | player's rank in DNAM (else speaker faction) ≥ rank | I |
| 9 | DATA gender | speaker gender matches | I |
| 10 | DATA disposition | speaker disposition ≥ value | I |
| 11 | SCVR 0..n | all pass (§4.2); a function the game doesn't supply fails | I |

The order only affects which `Reject` reason is reported, not the result. Random variation comes from conditions on the `Random100` global, which the game re-rolls (I).

## 8. Open questions

1. **Cell matching:** does ANAM / Not Cell match the start of the cell name or the whole name? (§3.3) Black-box test in Balmora interiors.
2. **Override placement:** does a replaced INFO move to follow its new PNAM? (§5.4) Plugins only.
3. **DELE on INFO and DIAL** in plugins: no samples.
4. **Rank fields without FNAM/DNAM** (11 NPC rank, 6 PC rank): ignored by the game, or tested against the speaker's faction?
5. **Negated conditions:** is the value really ignored, or does Not Local compare a value when the variable exists?
6. **QSTR** meaning: restart quest? The game's handling of QSTN on non-first entries is also unknown.
7. **Unobserved function codes** (08, 09, 11–14, 16–29, 31–34, 52, 54, 55, 67–70, 73): names from public docs only.
8. **Result-script execution** belongs to the game host and the script VM (spec/script-runtime.md). Text substitution is §9.5.
9. **Session details** still to check in the original: see §9.7.

## 9. Session (what the dialogue window shows)

Code: `ash::dialogue::Session` (`include/ash/dialogue/Session.h`). Tests: `test_session.cpp`. The session holds no game state: the game passes a `DialogueContext` for the filters (§7) and a `TextVariables` for substitutions, runs the result scripts, and keeps the player's known topics. Every `Line` carries the response, its topic ID, the UTF-8 text after substitution, the links in that text, and the BNAM result script unchanged.

### 9.1 Greeting

`greeting(ctx)` tries `Greeting 0`, `Greeting 1`, … `Greeting 9` in that order and returns the first response that passes the filters (§7). (V for the order, I for "first match in the first topic that has one")

Evidence (V, `session_greeting_order`):
- Only `Greeting 9` has a response with no filters at all. It is its last response, and its BNAM is the comment `;last greeting 9, below this unreachable code`. A catch-all in one topic only makes sense if that topic is tried last.
- What the topics hold (O, sampled): `Greeting 0` crime, trespass and guard arrest lines; `Greeting 2` the clothing check ("Cover yourself!" with PC Clothing Modifier = 0); `Greeting 3` one Morag Tong expulsion line; `Greeting 5` NPC- and place-specific greetings (Fargoth, Elone, Arrille, …); `Greeting 9` generic lines by disposition and `Random100`.

Spot checks (V, `session_greeting_seyda_neen`, fresh dressed player): Fargoth in Seyda Neen says `Greeting 5` "Are you the one …", with one link, `ring`. A naked player gets `Greeting 2` instead.

### 9.2 Topic list

`availableTopics(known, ctx)` = the known topics of type Topic for which `selectResponse` finds a response, each once, sorted case-insensitively by ID. Unknown IDs and other topic types are dropped. (I: the original lists only topics the speaker can answer, in alphabetical order; public docs and the UI.)

Known topics (I, public docs): the player starts knowing none. Topics become known when
- they appear as a link in text the game shows (the greeting, a response, a journal or book? — see §9.7), so the game adds every `Line::links` topic after showing a line;
- a script calls `AddTopic` (277 textual uses in BNAM and script source across the three masters, O).

Example (V, `session_available_topics`): Arrille, knowing every topic, lists `Cyrodiilic brandy`, `latest rumors`, `little advice`, `popular potions`, `popular scrolls`, `practice your skills`, `skooma`, `Solstheim`, `Telvanni bug musk`.

### 9.3 Links

`findLinks(text)` marks every Topic-type topic name in the text:
- case-insensitive (ASCII);
- whole words: no letter or digit directly before or after the match (non-ASCII bytes count as letters), except that a topic of several words also matches its plural with `s` (`cave rats` links `cave rat`, which the Fighters Guild's first contract depends on);
- scanning left to right, the longest topic starting at a position wins, and the scan continues after it;
- spans are byte offsets into the substituted UTF-8 text.

Conf: I. The topic set is every Topic-type DIAL (2,098 merged, V `session_link_topic_count`), including the speaker's unanswerable ones: a link only tells the game to add the topic.

Examples (V, `session_links`): Elone's `Seyda Neen` answer "The Coastguard cutters …" links `Smuggling` and `Inner Sea`. Elone's greeting links her name, `Pelagiad`, `Balmora`, `Caldera`, `Ebonheart`, `Vivec`, and also `need` (a Morrowind.esm topic answered only by Sul-Matuul). "Balmora's" links `Balmora`; "Balmoral" and "Vivecs" link nothing.

### 9.4 Choice

A result script offers answers with `Choice "text" n "text" n …`. When the player picks one, the game asks **the same topic again** with the **Choice** function (**code 50**, SCVR `<slot>150<op>`, e.g. `01500` + INTV n) answering n. 2,812 conditions use it, all `= n` with n from 1 to 23: 2,674 in Topic topics and 138 in Greeting topics. (V for the code, B evidence in §4.4; I for "same topic")

- The game's `DialogueContext::function(50)` must return the last choice while it is pending and 0 otherwise.
- `Session::choose(topic, n, ctx)` does this through `ChoiceContext`, which answers code 50 with n and forwards everything else.
- The lines that have a condition on the choice are tried first, then all of them in order. In the masters the two differ only where a line for everybody stands before the answers, as with Milyn Faram, whose scrolls nobody could get. That is our own mending; how the original looks is not known.
- `parseChoices(result)` reads the options from BNAM text (for tools and tests; the VM gives the game the same arguments).
- A choice offered by a greeting is answered by running the greeting again (`greeting(ChoiceContext(ctx, n))`) (I).

Verified flow (`session_choice_flow`), `murder of Processus Vitellius` with Sellus Gravius (ID `chargen class`), journal `MV_DeadTaxman` at 10, the tax record in hand:
1. With 250 gold: "Murdered? What a waste. …", result `Journal "MV_DeadTaxman" 20` and a `Choice` of two answers, "Yes, …" 1 and "No, …" 2. With no gold the options are 3 and 2.
2. With the journal at 20: choice 1 gives "You did? How odd …", 2 "No? It figures, …", 3 "You've already spent it? …". With no choice pending none of these is picked.

The answers come **before** the question in the topic's order, so a pending choice must be cleared (0) once answered, or the answer would repeat.

### 9.5 Text substitution

`substitute(text, vars)`: `%` or `^`, then the longest run of ASCII letters, digits and `_`, is a token. Its lower-cased name is looked up through `TextVariables::value`. If that fails, shorter prefixes are tried, longest first, and the rest of the word is kept: `%PCRaces` = `%PCRace` + `s`. Unknown tokens, and `%` not followed by a letter or digit (`100% sure`), stay as written. The game returns UTF-8 values.

Survey (`dialsurvey tokens`, all three files, unmerged; "merged" = INFO texts after the load-order merge):

| Token | Value (TextVariables name) | Greeting | Topic | Persuasion | Journal | Book | Merged INFO |
|---|---|---|---|---|---|---|---|
| `%PCName` | player name (`pcname`) | 1,038 | 1,410 | 114 | | 40 | 2,407 |
| `%PCRank` | player's rank name in the speaker's faction (`pcrank`) | 150 | 285 | 21 | | | 425 |
| `%Name` | speaker's display name (`name`) | 146 | 136 | 36 | 5 | | 312 |
| `%PCRace` | player race name (`pcrace`) | 119 | 131 | 34 | | 12 | 263 |
| `%Faction` | speaker's faction name (`faction`) | 10 | 43 | 71 | | | 118 |
| `%NextPCRank` | player's next rank in the speaker's faction (`nextpcrank`) | 1 | 93 | | | | 89 |
| `%PCClass` | player class name (`pcclass`) | 18 | 18 | 3 | | 4 | 39 |
| `%Rank` | speaker's rank name (`rank`) | 10 | 24 | | | | 24 |
| `%Class` | speaker's class name (`class`) | 10 | 12 | | | | 21 |
| `%PCCrimeLevel` | player's bounty (`pccrimelevel`) | 11 | 4 | | | | 11 |
| `%PCNextRank` | same as `%NextPCRank` (`pcnextrank`) | | 4 | | | | 4 |
| `%Race` | speaker's race name (`race`) | 1 | 3 | | | | 4 |
| `%PCRaces`, `%PCRanks` | prefix rule: `%PCRace`/`%PCRank` + "s" | | 2, 1 | | | | 2, 1 |
| `%CrimeGoldTurnIn` | global | 10 | | | | | 6 |
| `%CrimeGoldDiscount` | global | | 4 | | | | 4 |
| `%contractCalvusMonth`, `%contractCalvusDay`, `%Contract_Calvus_Days_Left` | globals | | 1 each | | | | 1 each |

- 19 distinct token words in merged INFO text; with the names above plus GLOB names, none is left unreplaced (V, `session_substitute_covers_data`).
- **Globals:** any GLOB name works as a token (I). `MapTextVariables` writes whole numbers without a fraction and others with `%g` (U: the original's float format is unknown; only short globals are used).
- **Supported, unused in the masters:** `%Cell` (`cell`, the speaker's cell display name, §3.3), `%NextRank` (`nextrank`). (U)
- **`^` tokens** never occur in INFO, BOOK or GMST text. They occur only in script `MessageBox` text as key names: `^ActionActivate` ×5, `^ActionReadyMagic` ×2, `^ActionBack`, `^ActionForward`, `^ActionJournal`, `^ActionReadyItem`, `^ActionRestMenu`, `^ActionSlideLeft`, `^ActionSlideRight` ×1 each. `substitute` passes them to `TextVariables` by the same rule (`actionactivate`, …).
- **Not dialogue tokens:** `%s`, `%d`, `%i` in GMST strings (engine messages); `%.0f` / `%.2f` in script `MessageBox` (script-runtime formatting); a bare `%` in 14 book and 5 topic texts.
- **Rank names:** FACT RNAM (spec/esm.md §4.14); `Session::rankName(faction, rank)`.

Text is Windows-1252 in the files and converted to UTF-8 before substitution (`toUtf8`). 43 merged responses have non-ASCII bytes (V, `session_text_is_utf8`).

### 9.6 Journal

- `journalText(quest, index[, vars])` = the entry for that index (§6), converted and substituted. `%Name` occurs in 5 journal texts (the speaker the entry was written for; I).
- `questName(quest)` = the QSTN entry's text, "" without one (always so with Morrowind.esm alone).
- `questFinished(quest, index)` = the entry for that index has QSTF.

`A1_1_FindSpymaster` (V, `session_journal`): name "Report to Caius Cosades"; indices 1, 2, 5, 10, 11, 12, 14, 18, 20, 22; QSTF on 18, 20, 22.

### 9.7 Open questions (session)

1. Topic list order: alphabetical (case-insensitive) is from public docs/memory of the UI, not checked against the original.
2. Do links in journal and book text add topics? Does the original link a topic that no one can answer for this speaker (e.g. `need`)? Whole-word matching and the treatment of plurals ("guilds" vs topic "guild") are I.
3. What the original shows for an unknown `%Token`, and how it formats float globals.
4. Is the pending choice cleared after the answer or only when another topic is picked?
5. Which faction `%PCRank` and `%NextPCRank` refer to when the speaker has none.
