# Scripts: SCPT records and the script language front end

Provenance:
- SCPT and INFO records of `Morrowind.esm`, `Tribunal.esm` and `Bloodmoon.esm`, inspected with `esmdump records` and parsed in full by `esmdump scripts` / `esmdump scriptfuncs`.
- General knowledge of the public Morrowind scripting reference (keywords, function names and argument meanings). No other implementation was consulted.
- The compiled bytecode (SCDT) is deliberately **not** decoded: we compile from the source text ourselves.

Confidence tags are defined in [README.md](README.md). Code: `Source/AshFormats/include/ash/script/`, tests: `tests/test_script.cpp`.

## 1. SCPT record

| Sub | Layout | Conf |
|---|---|---|
| SCHD (52) | `char name[32]` (NUL-padded record ID), `u32 numShorts`, `u32 numLongs`, `u32 numFloats`, `u32 dataSize`, `u32 varTableSize` | O |
| | `numShorts + numLongs + numFloats` = number of SCVR names, in all 1,231 records | V |
| | `dataSize` = SCDT payload size; `varTableSize` = SCVR payload size (sum of name lengths + 1 each) | V |
| SCVR (var) | Local variable names, each NUL-terminated, back to back. Absent when the script has no locals. Order: all shorts, then longs, then floats; within each type, declaration order. A name declared twice is listed twice. | V |
| SCDT (var) | Original compiled bytecode. Not used. | O |
| SCTX (var) | Source text, Windows-1252, CRLF line ends. Starts with `Begin <name>` (possibly after comment lines). | O |

Script IDs compare case-insensitively (I). The SCHD name equals the `Begin` name in every record but one: Bloodmoon's `Begin Pub_RavenRock` followed by a bare `begin` line has SCHD name `begin` (V; meaning U, see §8). Objects refer to scripts by SCHD name (SCRI subrecord, I).

**Counts:** Morrowind 632, Tribunal 263, Bloodmoon 336 SCPT records (V). Dialogue: 17,144 INFO records carry a BNAM result fragment (Morrowind 12,799, Tribunal 2,492, Bloodmoon 1,853; O, test checks the total).

**Merge:** `WorldDatabase::scripts()` keys scripts by lower-cased SCHD name; a later file replaces an earlier script of the same name (I, same rule as base objects). 24 records redefine a script of an earlier file; the merged set has 1,207 scripts (255 from Tribunal, 336 from Bloodmoon), e.g. `lucan_ostorius` comes from Tribunal (V).

**Result fragments (INFO BNAM):** a statement list with no `Begin`/`End`, run when the response is chosen. Bare names in fragments usually refer to the speaker's script locals (e.g. `set state to 1`), so they can only be resolved against the speaker (I).

## 2. Lexical rules

| Item | Rule | Conf |
|---|---|---|
| Lines | The language is line-oriented: every statement is one line. CRLF, LF or a lone CR end a line. | O |
| Comments | `;` to end of line, except inside a string. | O |
| Case | Keywords, function names, variable names and IDs are case-insensitive. | O |
| Names | Start with a letter, `_`, a digit or a byte ≥ 0x80; continue with those characters. A digit run glued to letters is a name (`1st_floor`). A `-` between two name characters is part of the name (tolerance T4). | O |
| Numbers | Digits with an optional `.fraction`, or `.5`. Integer vs. float is remembered (`isInteger`). There are no signed literals: `-` is an operator, folded into a literal when it directly precedes a number. | O |
| Strings | `"..."` on one line, no escapes. The contents are kept verbatim (`%g`, `%.0f`, `^PCName` etc. are interpreted later). | O |
| Operators | `( ) , . : -> + - * / == != < <= > >= =` | O |
| Whitespace | Separates tokens; never significant except that it ends a line-continuing name. | O |

## 3. Tolerance rules

The shipped scripts were accepted by the original compiler (every record has bytecode), so the parser accepts them too. Each leniency is reported as a `Note{rule, line, detail}`; nothing is silently dropped. Counts are over all three masters (S = SCPT, R = INFO results), pinned by `script_data_parse_everything` (V).

| # | Rule (`Tolerance::`) | Example from the data | Behaviour | Count | Conf |
|---|---|---|---|---|---|
| T1 | `UnterminatedString` | `Choice "Give …' 1 "Keep …" 2` | A string runs to the end of the line. | R 1 | O; game result U |
| T2 | `BracketAsParen` | `if [ CellChanged == 0]` (Sound_Waterfall) | `[` `]` act as `(` `)`. | S 4 | O |
| T3 | `StrayCharacter` | ``short fir`stdream`` (MockChangeScript) | An unknown character is dropped and splits the word; the rest of the line is then junk (T8). SCVR lists `fir`, confirming it. | S 1 | V |
| T4 | `HyphenInName` | `ShowMap Ald-ruhn`, `Player->AddItem key_arvs-drelen_cell 1`, `begin changeWater_-550_400` | `a-b` with no blanks is one name. No expression in the data writes `x-1` without blanks. | S 2, R 12 | O |
| T5 | `SingleEquals` | `if ( questTest = 50 )` | `=` in a comparison means `==`. | S 79 | O |
| T6 | `ExtraEquals` | `if ( GetDistance Player <== 512 )` (plantScript) | A doubled `=` after `<=`, `>=`, `==`, `!=` is absorbed. | S 1 | O |
| T7 | `SpacedArrow` | `ref - > Func` | `-` and `>` separated only by blanks form `->`. Blanks around `->` (`ref -> Func`) are ordinary whitespace, not a tolerance. | 0 | U |
| T8 | `TrailingTokens` | `Begin Museum RobeLich`; ``short fir`stdream`` | Anything after a complete `Begin`, declaration, `set`, condition, `return` or `endif` line is ignored. | S 2 | V (SCVR, SCHD) |
| T9 | `ExtraCloseParen` | `if ( x == 1 ) )` | Surplus `)` at the end of a line are ignored. | 0 | O |
| T10 | `UnclosedParen` | `if ( x == 1` | Open parentheses close at the end of the line. | 0 | O |
| T11 | `CommaSeparator` | `Player->PositionCell, 2816.406, 7016.756, 4306.963, 180, "Ashmelech"`; `if ( GetDistance, Player < 800 )` | Commas between arguments, and between a function name and its first argument, are ignored. | S 1,287, R 1,020 | O |
| T12 | `ColonAfterName` | `Choice: "Sell …" 1 "Keep …" 2` | A colon right after a command name is ignored. | R 162 | O |
| T13 | `ExtraArgument` | `disable "reeh_jah"`; `if ( GetDisabled "Cimber Valerius" == 0 )`; `AddSpell Ulfgar_Ghost_sp ulfgar_ghost` | Arguments beyond the signature (§6) are dropped. In an expression, a word where an operator should follow is such an argument. | S 7, R 2 | I (meaning U) |
| T14 | `MissingArgument` | a result consisting of just `Choice` | Fewer arguments than required: kept as written. | R 1 | O |
| T15 | `UnquotedSpaces` | `ShowMap Dren Plantation` | Surplus bare words after a final string parameter are joined with single spaces into that string. | R 4 | I |
| T16 | `CallAsArgument` | `SetAngle, x, GetStartingAngle, x`; `Player->RemoveItem Gold_001 GetPCCrimeLevel` | A value function (not shadowed by a local) in command-argument position is a nested call with its own arguments. | S 3, R 2 | I |
| T17 | `UnknownFunction` | `set level to player->GetNothing Level` | A call to a name not in §6. In an expression a name followed (optionally after a comma) by a word, string or number is such a call, and it takes words greedily until an operator. None in the masters. | 0 | U |
| T18 | `ArrowAsMember` | `if ( Player->fakeiswere == 0 )` (MockChangeScript) | `ref->name`, where `name` is not a function and no argument follows, reads a variable like `ref.name`. Also accepted as a `set` target. | S 1 | I |
| T19 | `ArrowParen` | `if player->(GetItemCount "tenpaceboots") == 1`; `if "dwarven ghost_jeanne_U"->( OnDeath == 1 )` | `ref->( expr )`: the reference applies to every call inside the parentheses that has none. | S 33 | I |
| T20 | `MissingMemberName` | `if ("Torasa Aram". == 2)` (Museum) | `ref.` with no name is a Member node with empty `text`. | S 1 | U |
| T21 | `MissingTo` | `set x 5`, `set x = 5` | `to` may be missing (an `=`/`==` in its place is skipped). | 0 | U |
| T22 | `MissingEndif` | `if` still open at `End` | The block closes at `End` / end of text. | 0 | U |
| T23 | `ReopenedIf` | HentusTravel: `... set hentusmove to 8` / `endif` / *(blank)* / `elseif ( hentusmove == 8 )` | A surplus `endif` closed an if-chain early; a following `elseif`/`else` (whose block has no open if) rejoins the if statement immediately before it, if that has no `else` yet. Restores the evident intent in all four cases (HentusTravel, werewolf_connor, Werewolfwilderness, vedeleaFollow). | S 4 | I (U for the original) |
| T24 | `UnmatchedTerminator` | a second `endif` with no open block | An `endif`/`endwhile` (or an `elseif`/`else` that T23 cannot attach) with no open block is ignored. | S 30 | I |
| T25 | `ElseJunk` | `else set MatchMakeFons to 8` (MatchMakeFons); `else ( state == 100 )` (Sotha_Alma) | A `set` on the line of `else` runs as part of the branch; other text there is ignored. The matchmaking quest has an entry for a date that went badly, which only these `set`s lead to. | S 8 | I, see §8 |
| T26 | `JunkLine` | `( GetDisabled == 1 )` with no `if` (treeliveScript, treedeadScript) | A line that cannot start a statement is ignored; its later `endif` becomes T24. | S 2 | U |
| T27 | `DuplicateBegin` | `Begin Pub_RavenRock` then `begin` | A further `Begin` line before any statement is ignored. | S 1 | U (SCHD says `begin`) |
| T28 | `DuplicateLocal` | `short nolore` twice (SadriFight) | Each declaration gets a slot (SCVR lists `nolore` twice); lookups resolve to the first. | S 1 | V |
| T29 | `TextAfterEnd` | a second `End` (drarelAndusScript, FastEddieAmulet, varvurSarethiScript) | Lines after `End` are ignored. | S 3 | O |

Accepted without a note, because they are ordinary syntax: `if` / `elseif` / `while` without parentheses (`If MenuMode == 1`, about 50 lines), `End <name>`, `ref->Func` with blanks around the arrow, quoted references (`"j'dato"->StartCombat Player`), mixed case everywhere.

**Hard errors** (never in the data): no `Begin`; no `End`; `Begin` after the first statement; `while` without `endwhile`; `else` followed by `elseif`/`else`; a `set` without target or value; a token that cannot start an expression or argument; `End` inside a result fragment.

## 4. Grammar

Line-based EBNF. `NL` is a line end; `[x]` optional; `{x}` repeated; keywords are case-insensitive. Tolerances (§3) are left out.

```
script     = {NL} "begin" name {any} NL block "end" {any} NL {any-line} ;
fragment   = block ;
block      = { [statement] NL } ;
statement  = decl | set | if | while | "return" | call ;
decl       = ("short" | "long" | "float") name ;
set        = "set" target "to" expr ;
target     = name | object "." name ;
if         = "if" expr NL block { "elseif" expr NL block } [ "else" NL block ] "endif" ;
while      = "while" expr NL block "endwhile" ;
call       = [ object "->" ] function { [","] argument } ;
object     = name | string ;
argument   = ["-"] number | string | name | object "." name | "(" expr ")" | valuecall ;
expr       = sum [ ("==" | "!=" | "<" | "<=" | ">" | ">=") sum ] ;
sum        = term { ("+" | "-") term } ;
term       = unary { ("*" | "/") unary } ;
unary      = "-" unary | primary ;
primary    = number | string | "(" expr ")" | object "." name | valuecall | name ;
valuecall  = [ object "->" ] function { [","] argument }   (* at most the signature's count, §6 *)
```

- Comparisons do not chain; `a == b == c` is `(a == b)` followed by junk (T8).
- In an expression a name is a **call** if it is in the function table and not a declared local, otherwise a **variable** (local, then global). Locals shadow functions (`short random` / `set random to random + 1`).
- Inside an expression a call consumes at most the signature's argument count; an optional argument is taken only if a word, string or number follows; `-number` is taken only for a required argument. So `GetItemCount "gold_001" > 5` and `GetPos z - 10` parse as intended.
- Command arguments run to the end of the line (then T13 trims them).
- `-` directly before a number literal folds into it, so `-a * 2` is `(neg a) * 2` but `3 / -4` uses the literal `-4`.

## 5. AST (`ash/script/Ast.h`)

Plain tagged structs; every node has its 1-based source `line`.

| Node | Kind | Fields |
|---|---|---|
| `Expr` | `Number` | `number`, `isInteger` |
| | `String` | `text` (contents) |
| | `Name` | `text`: a local, a global, or (as an argument) an object/record ID. Resolved by the compiler, not the parser. |
| | `Member` | `object` (+`objectQuoted`), `text` = variable on that object's script |
| | `Call` | `text` = function as written, `object` = explicit reference (`""` = the running object), `children` = arguments |
| | `Negate` | `children[0]` |
| | `Binary` | `op` (`Add Sub Mul Div Eq Ne Lt Le Gt Ge`), `children[0..1]` |
| `Stmt` | `Declare` | `varType`, `name` |
| | `Set` | `object` (`""` = local/global), `name`, `value` |
| | `If` | `branches`: `{hasCondition, condition, body, line}`; only the last may lack a condition (`else`) |
| | `While` | `branches[0]` |
| | `Return` | — |
| | `Call` | `value` (a `Call` expression) |
| `ScriptAst` | | `name` (`""` for fragments), `beginLine`, `endLine`, `locals` (every declaration incl. duplicates, SCVR order when grouped by type), `body` |
| `ParseResult` | | `ok`, `error`, `errorLine`, `script`, `notes` |

`toSExpr()` prints a node as an S-expression (used by tests and `esmdump scriptast`); `forEachCall()` visits every call with a flag telling whether it is a whole statement.

## 6. Function table (`ash/script/Functions.h`)

Each entry: name, argument kinds, required/maximum count, whether it returns a value. Kinds: `i` object/record ID, `s` string (cell, topic, journal ID, file), `n` number or numeric variable, `a` axis X/Y/Z, `f` format string; `[...]` optional, `*` any number more. The table holds exactly the functions the masters use (258 entries); counts and kinds follow the public scripting reference where the data agrees with it.

Coverage (`esmdump scriptfuncs Morrowind.esm Tribunal.esm Bloodmoon.esm`): **259 distinct functions** (the 258 in the table plus the unknown `GetStat`), 21,694 statement calls and 5,450 calls inside expressions. "Arg counts seen" is after surplus arguments (T13) are dropped. "Uses" count call sites.

| Function | Args | Value | Arg counts seen | Statement | Expression | With `ref->` | Uses in scripts | Uses in results |
|---|---|---|---|---|---|---|---|---|
| Activate | – |  | 0 | 147 | 0 | 1 | 147 | 0 |
| AddItem | `in` |  | 2 | 1834 | 0 | 1505 | 157 | 1677 |
| AddSpell | `i` |  | 1 | 234 | 0 | 104 | 175 | 59 |
| AddTopic | `s` |  | 1 | 274 | 0 | 28 | 105 | 169 |
| AIEscort | `innnn [n*]` |  | 5–6 | 5 | 0 | 0 | 5 | 0 |
| AIFollow | `innnn [n*]` |  | 5–13 | 115 | 0 | 43 | 21 | 94 |
| AIFollowCell | `isnnnn [n]` |  | 7 | 20 | 0 | 8 | 0 | 20 |
| AITravel | `nnn [n]` |  | 3–4 | 96 | 0 | 49 | 89 | 7 |
| AIWander | `nnn [nnnnnnnnn]` |  | 4–12 | 255 | 0 | 83 | 130 | 125 |
| BecomeWerewolf | – |  | 0 | 22 | 0 | 4 | 22 | 0 |
| Cast | `ii` |  | 2 | 132 | 0 | 1 | 126 | 6 |
| CellChanged | – | yes | 0 | 0 | 218 | 0 | 218 | 0 |
| ChangeWeather | `in` |  | 2 | 14 | 0 | 0 | 14 | 0 |
| Choice | `sn [*]` |  | 0–18 | 1440 | 0 | 0 | 0 | 1440 |
| ClearForceSneak | – |  | 0 | 23 | 0 | 20 | 19 | 4 |
| ClearInfoActor | – |  | 0 | 56 | 0 | 0 | 0 | 56 |
| Disable | – |  | 0 | 919 | 0 | 472 | 845 | 74 |
| DisableLevitation | – |  | 0 | 3 | 0 | 0 | 3 | 0 |
| DisablePlayerControls | – |  | 0 | 21 | 0 | 0 | 21 | 0 |
| DisablePlayerFighting | – |  | 0 | 1 | 0 | 0 | 1 | 0 |
| DisablePlayerJumping | – |  | 0 | 1 | 0 | 0 | 1 | 0 |
| DisablePlayerMagic | – |  | 0 | 1 | 0 | 0 | 1 | 0 |
| DisablePlayerViewSwitch | – |  | 0 | 1 | 0 | 0 | 1 | 0 |
| DisableTeleporting | – |  | 0 | 3 | 0 | 0 | 3 | 0 |
| DisableVanityMode | – |  | 0 | 1 | 0 | 0 | 1 | 0 |
| DontSaveObject | – |  | 0 | 27 | 0 | 0 | 27 | 0 |
| Drop | `in` |  | 2 | 6 | 0 | 0 | 6 | 0 |
| Enable | – |  | 0 | 637 | 0 | 374 | 505 | 132 |
| EnableBirthMenu | – |  | 0 | 1 | 0 | 0 | 1 | 0 |
| EnableClassMenu | – |  | 0 | 1 | 0 | 0 | 1 | 0 |
| EnableInventoryMenu | – |  | 0 | 3 | 0 | 0 | 3 | 0 |
| EnableLevitation | – |  | 0 | 2 | 0 | 0 | 2 | 0 |
| EnableMagicMenu | – |  | 0 | 4 | 0 | 0 | 4 | 0 |
| EnableMapMenu | – |  | 0 | 3 | 0 | 0 | 3 | 0 |
| EnableNameMenu | – |  | 0 | 1 | 0 | 0 | 1 | 0 |
| EnablePlayerControls | – |  | 0 | 22 | 0 | 0 | 22 | 0 |
| EnablePlayerFighting | – |  | 0 | 5 | 0 | 0 | 5 | 0 |
| EnablePlayerJumping | – |  | 0 | 1 | 0 | 0 | 1 | 0 |
| EnablePlayerMagic | – |  | 0 | 5 | 0 | 0 | 5 | 0 |
| EnablePlayerViewSwitch | – |  | 0 | 1 | 0 | 0 | 1 | 0 |
| EnableRaceMenu | – |  | 0 | 1 | 0 | 0 | 1 | 0 |
| EnableRest | – |  | 0 | 1 | 0 | 0 | 1 | 0 |
| EnableStatReviewMenu | – |  | 0 | 1 | 0 | 0 | 1 | 0 |
| EnableStatsMenu | – |  | 0 | 3 | 0 | 0 | 3 | 0 |
| EnableTeleporting | – |  | 0 | 7 | 0 | 0 | 7 | 0 |
| EnableVanityMode | – |  | 0 | 1 | 0 | 0 | 1 | 0 |
| ExplodeSpell | `i` |  | 1 | 5 | 0 | 0 | 5 | 0 |
| Face | `nn [n]` |  | 3 | 6 | 0 | 6 | 6 | 0 |
| FadeIn | `n` |  | 1 | 10 | 0 | 0 | 10 | 0 |
| FadeOut | `n` |  | 1 | 10 | 0 | 0 | 10 | 0 |
| Fall | – |  | 0 | 3 | 0 | 3 | 3 | 0 |
| ForceGreeting | – |  | 0 | 161 | 0 | 12 | 134 | 27 |
| ForceRun | – |  | 0 | 2 | 0 | 2 | 2 | 0 |
| ForceSneak | – |  | 0 | 12 | 0 | 10 | 12 | 0 |
| GetAgility | – | yes | 0 | 0 | 1 | 1 | 1 | 0 |
| GetAIPackageDone | – | yes | 0 | 0 | 99 | 42 | 99 | 0 |
| GetAngle | `a` | yes | 1 | 0 | 17 | 1 | 17 | 0 |
| GetAttacked | – | yes | 0 | 0 | 5 | 1 | 5 | 0 |
| GetBlightDisease | – | yes | 0 | 0 | 67 | 54 | 67 | 0 |
| GetButtonPressed | – | yes | 0 | 0 | 76 | 0 | 76 | 0 |
| GetChameleon | – | yes | 0 | 0 | 1 | 0 | 1 | 0 |
| GetCollidingActor | – | yes | 0 | 0 | 1 | 0 | 1 | 0 |
| GetCollidingPC | – | yes | 0 | 0 | 2 | 0 | 2 | 0 |
| GetCommonDisease | – | yes | 0 | 0 | 37 | 16 | 37 | 0 |
| GetCurrentAIPackage | – | yes | 0 | 0 | 53 | 1 | 53 | 0 |
| GetCurrentWeather | – | yes | 0 | 0 | 6 | 0 | 6 | 0 |
| GetDeadCount | `i` | yes | 1 | 0 | 255 | 0 | 255 | 0 |
| GetDetected | `i` | yes | 1 | 0 | 13 | 2 | 13 | 0 |
| GetDisabled | – | yes | 0 | 0 | 441 | 26 | 441 | 0 |
| GetDisposition | – | yes | 0 | 0 | 1 | 1 | 1 | 0 |
| GetDistance | `i` | yes | 1 | 0 | 313 | 19 | 313 | 0 |
| GetEffect | `s` | yes | 1 | 0 | 32 | 16 | 32 | 0 |
| GetEndurance | – | yes | 0 | 0 | 1 | 1 | 1 | 0 |
| GetFatigue | – | yes | 0 | 0 | 8 | 3 | 8 | 0 |
| GetFlee | – | yes | 0 | 0 | 1 | 0 | 1 | 0 |
| GetHealth | – | yes | 0 | 0 | 94 | 26 | 94 | 0 |
| GetIntelligence | – | yes | 0 | 0 | 1 | 1 | 1 | 0 |
| GetInterior | – | yes | 0 | 0 | 2 | 0 | 2 | 0 |
| GetItemCount | `i` | yes | 1 | 0 | 295 | 277 | 295 | 0 |
| GetJournalIndex | `s` | yes | 1 | 0 | 1452 | 6 | 1452 | 0 |
| GetLevel | – | yes | 0 | 0 | 10 | 10 | 10 | 0 |
| GetLocked | – | yes | 0 | 0 | 4 | 0 | 4 | 0 |
| GetLOS | `i` | yes | 1 | 0 | 2 | 0 | 2 | 0 |
| GetLuck | – | yes | 0 | 0 | 1 | 1 | 1 | 0 |
| GetMagicka | – | yes | 0 | 0 | 2 | 0 | 2 | 0 |
| GetMarksman | – | yes | 0 | 0 | 2 | 0 | 2 | 0 |
| GetParalysis | – | yes | 0 | 0 | 1 | 1 | 1 | 0 |
| GetPCCell | `s` | yes | 1 | 0 | 144 | 0 | 144 | 0 |
| GetPCCrimeLevel | – | yes | 0 | 0 | 48 | 0 | 46 | 2 |
| GetPCInJail | – | yes | 0 | 0 | 2 | 0 | 2 | 0 |
| GetPCRank | `[i]` | yes | 1 | 0 | 43 | 32 | 43 | 0 |
| GetPCSleep | – | yes | 0 | 0 | 14 | 0 | 14 | 0 |
| GetPCSneaking | – | yes | 0 | 0 | 2 | 0 | 2 | 0 |
| GetPCTraveling | – | yes | 0 | 0 | 2 | 0 | 2 | 0 |
| GetPersonality | – | yes | 0 | 0 | 1 | 1 | 1 | 0 |
| GetPos | `a` | yes | 1 | 0 | 127 | 8 | 127 | 0 |
| GetRace | `i` | yes | 1 | 0 | 22 | 22 | 22 | 0 |
| GetSecondsPassed | – | yes | 0 | 0 | 248 | 0 | 248 | 0 |
| GetSecurity | – | yes | 0 | 0 | 2 | 2 | 2 | 0 |
| GetSneak | – | yes | 0 | 0 | 2 | 2 | 2 | 0 |
| GetSoundPlaying | `s` | yes | 1 | 0 | 62 | 0 | 62 | 0 |
| GetSpeed | – | yes | 0 | 0 | 1 | 1 | 1 | 0 |
| GetSpell | `i` | yes | 1 | 0 | 58 | 38 | 58 | 0 |
| GetSpellEffects | `i` | yes | 1 | 0 | 3 | 0 | 3 | 0 |
| GetSquareRoot | `n` | yes | 1 | 0 | 1 | 0 | 1 | 0 |
| GetStandingActor | – | yes | 0 | 0 | 1 | 0 | 1 | 0 |
| GetStandingPC | – | yes | 0 | 0 | 13 | 2 | 13 | 0 |
| GetStartingAngle | `a` | yes | 1 | 0 | 6 | 0 | 6 | 0 |
| GetStat | **unknown** | ? | 1 | 0 | 1 | 1 | 1 | 0 |
| GetStrength | – | yes | 0 | 0 | 2 | 2 | 2 | 0 |
| GetTarget | `i` | yes | 1 | 0 | 36 | 17 | 36 | 0 |
| GetWaterLevel | – | yes | 0 | 0 | 10 | 0 | 10 | 0 |
| GetWeaponDrawn | – | yes | 0 | 0 | 5 | 5 | 5 | 0 |
| GetWeaponType | – | yes | 0 | 0 | 1 | 1 | 1 | 0 |
| GetWerewolfKills | – | yes | 0 | 0 | 3 | 0 | 3 | 0 |
| GetWillpower | – | yes | 0 | 0 | 1 | 1 | 1 | 0 |
| Goodbye | – |  | 0 | 1889 | 0 | 0 | 0 | 1889 |
| GotoJail | – |  | 0 | 2 | 0 | 0 | 1 | 1 |
| HasItemEquipped | `i` | yes | 1 | 0 | 2 | 2 | 2 | 0 |
| HasSoulGem | `i` | yes | 1 | 0 | 85 | 85 | 85 | 0 |
| HitOnMe | `i` | yes | 1 | 0 | 7 | 0 | 7 | 0 |
| HurtCollidingActor | `n` |  | 1 | 3 | 0 | 0 | 3 | 0 |
| HurtStandingActor | `n` |  | 1 | 2 | 0 | 0 | 2 | 0 |
| IsWerewolf | – | yes | 0 | 0 | 23 | 23 | 23 | 0 |
| Journal | `sn` |  | 2 | 4472 | 0 | 57 | 621 | 3851 |
| Lock | `[n]` |  | 1 | 19 | 0 | 18 | 18 | 1 |
| LoopGroup | `in [n]` |  | 2–3 | 6 | 0 | 1 | 6 | 0 |
| MenuMode | – | yes | 0 | 0 | 308 | 0 | 308 | 0 |
| MessageBox | `f [*]` |  | 1–10 | 432 | 0 | 0 | 419 | 13 |
| ModAgility | `n` |  | 1 | 3 | 0 | 3 | 3 | 0 |
| ModArmorer | `n` |  | 1 | 1 | 0 | 1 | 1 | 0 |
| ModAthletics | `n` |  | 1 | 1 | 0 | 1 | 1 | 0 |
| ModAxe | `n` |  | 1 | 2 | 0 | 2 | 1 | 1 |
| ModBlock | `n` |  | 1 | 3 | 0 | 1 | 3 | 0 |
| ModBluntWeapon | `n` |  | 1 | 1 | 0 | 1 | 1 | 0 |
| ModCurrentFatigue | `n` |  | 1 | 2 | 0 | 1 | 2 | 0 |
| ModCurrentHealth | `n` |  | 1 | 12 | 0 | 12 | 12 | 0 |
| ModDisposition | `n` |  | 1 | 1819 | 0 | 57 | 10 | 1809 |
| ModEndurance | `n` |  | 1 | 3 | 0 | 3 | 3 | 0 |
| ModFactionReaction | `iin` |  | 3 | 19 | 0 | 0 | 2 | 17 |
| ModFatigue | `n` |  | 1 | 9 | 0 | 5 | 9 | 0 |
| ModFight | `n` |  | 1 | 135 | 0 | 4 | 1 | 134 |
| ModFlee | `n` |  | 1 | 3 | 0 | 0 | 0 | 3 |
| ModHealth | `n` |  | 1 | 27 | 0 | 5 | 27 | 0 |
| ModHeavyArmor | `n` |  | 1 | 1 | 0 | 1 | 1 | 0 |
| ModIntelligence | `n` |  | 1 | 2 | 0 | 2 | 2 | 0 |
| ModLongBlade | `n` |  | 1 | 1 | 0 | 1 | 1 | 0 |
| ModLuck | `n` |  | 1 | 2 | 0 | 2 | 2 | 0 |
| ModMagicka | `n` |  | 1 | 3 | 0 | 3 | 3 | 0 |
| ModMarksman | `n` |  | 1 | 1 | 0 | 1 | 1 | 0 |
| ModMediumArmor | `n` |  | 1 | 3 | 0 | 1 | 3 | 0 |
| ModMercantile | `n` |  | 1 | 10 | 0 | 7 | 1 | 9 |
| ModPCFacRep | `n [i]` |  | 2 | 576 | 0 | 0 | 3 | 573 |
| ModPersonality | `n` |  | 1 | 2 | 0 | 2 | 2 | 0 |
| ModRegion | `innnnnnnn [nn]` |  | 9 | 14 | 0 | 0 | 14 | 0 |
| ModReputation | `n` |  | 1 | 236 | 0 | 235 | 17 | 219 |
| ModResistFire | `n` |  | 1 | 6 | 0 | 0 | 6 | 0 |
| ModResistFrost | `n` |  | 1 | 6 | 0 | 0 | 6 | 0 |
| ModResistMagicka | `n` |  | 1 | 6 | 0 | 0 | 6 | 0 |
| ModResistParalysis | `n` |  | 1 | 12 | 0 | 0 | 12 | 0 |
| ModResistPoison | `n` |  | 1 | 12 | 0 | 0 | 12 | 0 |
| ModRestoration | `n` |  | 1 | 7 | 0 | 0 | 7 | 0 |
| ModShortBlade | `n` |  | 1 | 2 | 0 | 0 | 2 | 0 |
| ModSpear | `n` |  | 1 | 1 | 0 | 1 | 1 | 0 |
| ModSpeed | `n` |  | 1 | 7 | 0 | 5 | 7 | 0 |
| ModStrength | `n` |  | 1 | 9 | 0 | 7 | 7 | 2 |
| ModWaterLevel | `n` |  | 1 | 1 | 0 | 0 | 1 | 0 |
| ModWillpower | `n` |  | 1 | 5 | 0 | 5 | 5 | 0 |
| Move | `an` |  | 2 | 5 | 0 | 1 | 5 | 0 |
| MoveWorld | `an` |  | 2 | 7 | 0 | 5 | 7 | 0 |
| OnActivate | – | yes | 0 | 1 | 280 | 1 | 281 | 0 |
| OnDeath | – | yes | 0 | 0 | 251 | 8 | 251 | 0 |
| OnKnockout | – | yes | 0 | 0 | 5 | 0 | 5 | 0 |
| OnMurder | – | yes | 0 | 0 | 5 | 0 | 5 | 0 |
| PayFine | – |  | 0 | 4 | 0 | 0 | 1 | 3 |
| PayFineThief | – |  | 0 | 10 | 0 | 0 | 0 | 10 |
| PCClearExpelled | `[i]` |  | 0–1 | 28 | 0 | 0 | 1 | 27 |
| PCExpell | `[i]` |  | 0–1 | 11 | 0 | 0 | 0 | 11 |
| PCExpelled | `[i]` | yes | 1 | 0 | 1 | 0 | 1 | 0 |
| PCJoinFaction | `[i]` |  | 1 | 15 | 0 | 0 | 1 | 14 |
| PCRaiseRank | `[i]` |  | 0–1 | 115 | 0 | 0 | 12 | 103 |
| PlaceAtMe | `innn` |  | 4 | 6 | 0 | 6 | 6 | 0 |
| PlaceAtPC | `innn` |  | 4 | 38 | 0 | 0 | 31 | 7 |
| PlaceItem | `innnn` |  | 5 | 37 | 0 | 0 | 37 | 0 |
| PlaceItemCell | `isnnnn` |  | 6 | 1 | 0 | 0 | 1 | 0 |
| PlayBink | `sn` |  | 2 | 53 | 0 | 0 | 53 | 0 |
| PlayGroup | `i [n]` |  | 1–2 | 104 | 0 | 43 | 104 | 0 |
| PlayLoopSound3D | `s` |  | 1 | 13 | 0 | 0 | 13 | 0 |
| PlayLoopSound3DVP | `snn` |  | 3 | 41 | 0 | 0 | 41 | 0 |
| PlaySound | `s` |  | 1 | 111 | 0 | 2 | 108 | 3 |
| PlaySound3D | `s` |  | 1 | 19 | 0 | 7 | 19 | 0 |
| PlaySound3DVP | `snn` |  | 3 | 6 | 0 | 4 | 6 | 0 |
| PlaySoundVP | `snn` |  | 3 | 1 | 0 | 0 | 1 | 0 |
| Position | `nnnn` |  | 4 | 23 | 0 | 18 | 23 | 0 |
| PositionCell | `nnnns` |  | 5 | 117 | 0 | 107 | 98 | 19 |
| RaiseRank | – |  | 0 | 2 | 0 | 0 | 1 | 1 |
| Random | `n` | yes | 1 | 0 | 28 | 0 | 28 | 0 |
| RemoveItem | `in` |  | 2 | 1295 | 0 | 1116 | 255 | 1040 |
| RemoveSoulGem | `i [n]` |  | 1–2 | 42 | 0 | 42 | 42 | 0 |
| RemoveSpell | `i` |  | 1 | 91 | 0 | 31 | 82 | 9 |
| Resurrect | – |  | 0 | 16 | 0 | 2 | 16 | 0 |
| Rotate | `an` |  | 2 | 67 | 0 | 27 | 67 | 0 |
| RotateWorld | `an` |  | 2 | 1 | 0 | 0 | 1 | 0 |
| Say | `ss` |  | 2 | 199 | 0 | 58 | 199 | 0 |
| SayDone | – | yes | 0 | 0 | 79 | 46 | 79 | 0 |
| ScriptRunning | `i` | yes | 1 | 0 | 1 | 0 | 1 | 0 |
| SetAgility | `n` |  | 1 | 2 | 0 | 1 | 2 | 0 |
| SetAlarm | `n` |  | 1 | 9 | 0 | 0 | 7 | 2 |
| SetAlchemy | `n` |  | 1 | 1 | 0 | 1 | 1 | 0 |
| SetAlteration | `n` |  | 1 | 1 | 0 | 1 | 1 | 0 |
| SetAngle | `an` |  | 2 | 18 | 0 | 8 | 18 | 0 |
| SetArmorer | `n` |  | 1 | 1 | 0 | 0 | 1 | 0 |
| SetAthletics | `n` |  | 1 | 2 | 0 | 1 | 2 | 0 |
| SetAtStart | – |  | 0 | 6 | 0 | 2 | 6 | 0 |
| SetAxe | `n` |  | 1 | 1 | 0 | 0 | 1 | 0 |
| SetBlock | `n` |  | 1 | 2 | 0 | 1 | 2 | 0 |
| SetBluntWeapon | `n` |  | 1 | 1 | 0 | 0 | 1 | 0 |
| SetConjuration | `n` |  | 1 | 1 | 0 | 1 | 1 | 0 |
| SetDelete | `n` |  | 1 | 10 | 0 | 0 | 10 | 0 |
| SetDestruction | `n` |  | 1 | 1 | 0 | 1 | 1 | 0 |
| SetDisposition | `n` |  | 1 | 164 | 0 | 32 | 45 | 119 |
| SetEnchant | `n` |  | 1 | 1 | 0 | 1 | 1 | 0 |
| SetEndurance | `n` |  | 1 | 1 | 0 | 0 | 1 | 0 |
| SetFatigue | `n` |  | 1 | 7 | 0 | 3 | 6 | 1 |
| SetFight | `n` |  | 1 | 630 | 0 | 130 | 243 | 387 |
| SetFlee | `n` |  | 1 | 10 | 0 | 0 | 10 | 0 |
| SetHealth | `n` |  | 1 | 77 | 0 | 50 | 74 | 3 |
| SetHeavyArmor | `n` |  | 1 | 1 | 0 | 0 | 1 | 0 |
| SetHello | `n` |  | 1 | 81 | 0 | 8 | 75 | 6 |
| SetIllusion | `n` |  | 1 | 1 | 0 | 1 | 1 | 0 |
| SetLongBlade | `n` |  | 1 | 2 | 0 | 1 | 2 | 0 |
| SetMagicka | `n` |  | 1 | 4 | 0 | 1 | 4 | 0 |
| SetMarksman | `n` |  | 1 | 4 | 0 | 1 | 4 | 0 |
| SetMediumArmor | `n` |  | 1 | 1 | 0 | 0 | 1 | 0 |
| SetMercantile | `n` |  | 1 | 1 | 0 | 0 | 0 | 1 |
| SetMysticism | `n` |  | 1 | 1 | 0 | 1 | 1 | 0 |
| SetPCCrimeLevel | `n` |  | 1 | 53 | 0 | 0 | 4 | 49 |
| SetPos | `an` |  | 2 | 12 | 0 | 0 | 12 | 0 |
| SetRestoration | `n` |  | 1 | 2 | 0 | 1 | 2 | 0 |
| SetScale | `n` |  | 1 | 12 | 0 | 0 | 12 | 0 |
| SetSpear | `n` |  | 1 | 1 | 0 | 0 | 1 | 0 |
| SetSpeed | `n` |  | 1 | 2 | 0 | 1 | 2 | 0 |
| SetStrength | `n` |  | 1 | 2 | 0 | 1 | 2 | 0 |
| SetWaterLevel | `n` |  | 1 | 3 | 0 | 0 | 3 | 0 |
| SetWerewolfAcrobatics | – |  | 0 | 3 | 0 | 3 | 3 | 0 |
| SetWillpower | `n` |  | 1 | 2 | 0 | 1 | 2 | 0 |
| ShowMap | `s` |  | 1 | 543 | 0 | 0 | 7 | 536 |
| ShowRestMenu | – |  | 0 | 4 | 0 | 0 | 4 | 0 |
| StartCombat | `i` |  | 1 | 572 | 0 | 111 | 209 | 363 |
| StartScript | `i` |  | 1 | 251 | 0 | 0 | 54 | 197 |
| StopCombat | `[i]` |  | 0–1 | 141 | 0 | 91 | 126 | 15 |
| StopScript | `i` |  | 1 | 151 | 0 | 0 | 149 | 2 |
| StopSound | `s` |  | 1 | 17 | 0 | 0 | 17 | 0 |
| StreamMusic | `s` |  | 1 | 1 | 0 | 0 | 1 | 0 |
| TurnMoonRed | – |  | 0 | 2 | 0 | 0 | 2 | 0 |
| TurnMoonWhite | – |  | 0 | 1 | 0 | 0 | 1 | 0 |
| UndoWerewolf | – |  | 0 | 7 | 0 | 5 | 7 | 0 |
| Unlock | – |  | 0 | 17 | 0 | 17 | 17 | 0 |
| WakeUpPC | – |  | 0 | 24 | 0 | 0 | 24 | 0 |


Remarks:
- Only `OnActivate` is used both ways: once as a bare statement line in the test script `doortestwarp` (U what it does there).
- `AIFollow` / `AIEscort` are written with 6–13 numbers in the data (`AiFollow Player 0 0 0 0 0 0`); the table makes the tail variadic. What the extra numbers mean is U.
- `StopCombat Player` (19 uses) passes a target the reference does not document; accepted as optional (U).
- `Face` is always given three numbers (`Face 0 0 -116`); the third is U.

## 7. Name resolution survey (scripts only)

Every bare name read or assigned in a SCPT is a declared local, a GLOB global or a table function, except these data bugs (checked by `script_data_names_resolve`):

| Name | Scripts | Note |
|---|---|---|
| `Xbox` | 10 CharGen scripts | No GLOB on PC: presumably an Xbox-only global (U). |
| `BM_BearHunt1`, `BM_FrostGiant1` | WereChange2Script, wereDreamScript2/3 | Journal IDs used as variables (`if ( BM_BearHunt1 == 0 )`). |
| `counter`, `done`, `timer`, `firstdream` | avSlavehunter, AhniaNote, bardoor3Script, ColonyFalco, MockChangeScript | Not declared (`firstdream` because of T3). |

**Implemented** (`script-runtime.md` §4): an unresolved name reads 0 with a once-per-script warning and a write to one is dropped with a warning. The compiler reports exactly these names (plus `xbox`) as `UnresolvedName` notes (V, `script_vm_data_compile_everything`).

## 8. Open questions

| Question | How to settle |
|---|---|
| T25: does `else set X to 8` run the `set` in the original? (MatchMakeFons/MatchMakeGoval decide a Mournhold matchmaking outcome.) **Implemented (29 December):** it runs. Without it the quest stays at 118 with no way on whenever the draw goes against the player, and entry 150 could never be written. | Black-box: play the Tribunal matchmaking quest repeatedly. |
| T26: is `( GetDisabled == 1 )` without `if` ignored, or treated as `if`? **Implemented:** ignored (no code is emitted for the line). | Black-box: Mournhold trees during/after blight weather. |
| T23: is the rejoin what the original did for HentusTravel? If it instead ignored the stray `elseif`, `StopScript` would run every frame. | Black-box: Hentus Yansurnummu's walk in Gnisis. |
| T1: what text does the land-deed Choice show? | Black-box. |
| Bloodmoon SCHD name `begin` vs `Begin Pub_RavenRock`: which name do references use? | Check SCRI references and play Raven Rock. |
| `GetStat Level` (Plague_Gedna): undocumented; what does it return? **Implemented:** an unknown function, returns 0 with a warning. | Black-box, else treat as unknown. |
| Meaning of extra AI-package numbers, `StopCombat <target>`, third `Face` argument. | Black-box / public reference. |
