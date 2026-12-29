# Script runtime design

How Ashlands runs Morrowind scripts. The language, its grammar and the AST are in `scripts.md`; this file is the
execution model. Confidence tags as in `esm.md`: O observed in data, I inferred, V verified by test, U unknown. Most
of this is I: the behaviour the shipped scripts need, from the scripting language as publicly documented and from how
the data uses it.

Code: `Source/AshFormats/include/ash/script/{Compiler,Host,Vm,Format,FakeHost}.h`, `src/script/`; tests:
`tests/test_script_vm.cpp`.

## 1. Shape

| Layer | Where | Job |
|---|---|---|
| Parser | `ash/script` (AshFormats) | SCTX text → AST (`scripts.md`) |
| Compiler | `Compiler.h` (AshFormats) | AST → compact bytecode for our own VM (§6). Not the original SCDT, which we never read |
| VM | `Vm.h` (AshFormats) | Runs one script instance once: locals, control flow, expression evaluation, core functions, calls into the host |
| Host | interface `Host.h`, implemented in AshRuntime (Unreal); `FakeHost.h` for tests | Game state: references, actors, items, journal, globals, messages, time |

The VM never includes Unreal headers. Tests drive it with `FakeHost`.

## 2. Script instances

| Kind | Started by | Locals live on | Runs |
|---|---|---|---|
| Object script | the base record's SCRI (NPC, creature, container, door, activator, item…) | the reference (host-owned `Locals`) | every frame while its cell is active (loaded), also while disabled (V: 147 of the masters' scripts test `GetDisabled == 1` on themselves and then `Enable`); items in an inventory also run (I) |
| Global script | `StartScript` / `StopScript`; Tribunal/Bloodmoon SSCR start scripts | the VM's `GlobalInstance` (one per script id) | every frame until stopped, wherever the player is |
| Targeted global | `ref->StartScript X`, or `StartScript X` in the script or dialogue of `ref` (I: the data's TeleportTanusea needs it; UESP's page on StartScript says the same) | the VM's instance of X (X's own variables) | as global, but implicit reference = target (I) |
| Result fragment | dialogue INFO BNAM | the speaker's script locals, if any | once, when the response is chosen |

- **Locals:** declared `short`, `long` and `float`, stored per instance in typed arrays in SCVR order and saved with the
  reference (M8 persistence). A reference keeps its locals when its cell unloads.
- **Targeted globals (changed from the first draft):** the instance keeps the variables of the *started* script X, not
  the target's own script variables; the target only supplies the implicit reference. A script cannot use another
  script's slot layout, so this is the only workable reading (I).
- **Other objects' locals:** `ref.var` reads and writes another object's locals by name. The host creates zeroed
  locals on first access if the reference's base has a script (I). If no reference has that id, the VM tries a global
  script of that name (I).
- **Implicit reference:** functions without `->` act on the instance's own reference. A global script has none
  unless targeted (by name, or by who started it) (`RefHandle` 0); the host decides what a function that needs one does (planned: error plus 0).
- **Restart:** `StartScript` on a running script does nothing (a new target replaces the old one). Starting a stopped
  script reactivates its instance with the variables it had (I; U for the original).

## 3. One frame

1. **Order:** `Vm::beginFrame(dt)`, `Vm::runGlobalScripts()` (every active global in start order), then the host
   calls `Vm::runObject(ref, locals)` for every object instance in active cells, in a stable order. Scripts started
   during the global pass run from the next pass; a script stopped during the pass is skipped if it has not run yet. A
   script that stops itself finishes its current run.
2. **Statements:** each run goes from the top of the program to `End` or `Return`. No state is kept between
   runs except locals; scripts keep their own state in variables (e.g. `DoOnce`). Nothing suspends:
   `MessageBox` returns at once and the script polls `GetButtonPressed` (−1 until a button is chosen) on later frames.
3. **Events:** `OnActivate`, `OnDeath`, `OnKnockout`, `OnMurder`, `OnPCEquip`, `OnPCDrop`, `OnPCAdd`,
   `OnPCSoulGemUse`, `OnPCHitMe`, `OnRepair` and `MenuMode` are ordinary host functions (the draft's separate
   `event()` entry was dropped: one `call` covers everything). One-shot events (activate, equip…) are set by the host
   before the frame and cleared after it. `OnActivate` consumes the activation: an object whose script uses
   `OnActivate` (`Program::usesOnActivate`) is not activated by the engine itself; the script decides, usually with
   `Activate` (O: doors and containers in the data use this).
4. **Timing:** `GetSecondsPassed` is the `dt` given to `beginFrame`; `GameHour`, `Day`, `Month` and `Year` are globals
   the clock writes.
5. **Budget:** backward jumps of `while` loops are counted per run; past the cap (default 10,000, `setWhileCap`) the
   run is abandoned, an error diagnostic is sent and `RunStatus::CapHit` returned. The next frame runs the script
   again from the top.

## 4. Values

- **Types:** short (int16), long (int32), float. Globals keep their GLOB type letter (s/l/f) but are stored as float;
  the host applies the type on `setGlobal`.
- **Stores:** assigning to a short or long truncates toward zero and wraps to the type's range (`toShort`,
  `toLong`: 40000 → −25536, 2^31 → −2^31); NaN and infinities store 0. Floats round to float.
- **Expressions:** evaluated in double (the draft said float). Double holds every int32 exactly, so long arithmetic and
  comparisons are exact, and a float local read back is unchanged. Comparisons give 1 or 0; there is no integer
  division (`7 / 2` is 3.5; stored in a short it becomes 3). Division by zero gives 0 with a warning (I).
- **Strings:** only literals and bare-word ids, as call arguments. In arithmetic a string reads 0.
- **Unknown variables:** reading one gives 0 plus a once-per-script warning; writing one is dropped with a warning
  (once per script and name, separately for reads and writes). The data has typos (`scripts.md` §7).
- **Host values:** a NaN from the host (a global or a function result) reads 0. The Morrowind.esm GLOB `ratskilled`
  is stored with FLTV `0xFFFFFFFF`, a NaN (O); it is still a known global.

## 5. Host interface (`Host.h`)

```cpp
namespace ash::script {
struct RefHandle { uint64_t id = 0; };              // 0 = none
struct Value { bool isString; double number; std::string_view text; };
class Locals;                                         // typed arrays + the Program giving their layout
struct CallInfo { FunctionId fn; RefHandle self; bool explicitRef; std::string_view refId;
                  RefHandle caller; std::string_view script; int line; };
struct Diagnostic { Severity severity; std::string script; int line; std::string message; };
class Host {
public:
    virtual bool getGlobal(std::string_view name, double& out) = 0;   // false if no such global
    virtual bool setGlobal(std::string_view name, double value) = 0;  // applies the GLOB type
    virtual RefHandle findRef(std::string_view id) = 0;               // first match, active cells first; "player" too
    virtual Locals* localsOf(RefHandle ref) = 0;                      // creates zeroed locals if the base has a script
    virtual double call(const CallInfo& c, std::span<const Value> args) = 0;
    virtual void diagnostic(const Diagnostic& d) = 0;
};
}
```

- `localsOf` builds `Locals(*library.find(scriptId))`; the `ScriptLibrary` is shared by host and VM.
- `call` gets every table function except the core (§5.2). `self` is the explicit reference (`ref->`) or the running
  instance's own; an explicit id no reference has gives a once-per-script warning and `self` 0. Arguments: bare words
  in id/string/axis positions (kinds `i s a`) and all string literals arrive as strings; numeric positions arrive as
  numbers (a bare word there is a variable).
- `FunctionId` is the index into `functionTable()`; `functionId("AddItem")` / `functionName(id)` convert.

### 5.1 Host families

| Family | Examples | Owner |
|---|---|---|
| Journal and quests | `Journal`, `GetJournalIndex`, `SetJournalIndex` | M2 dialogue |
| Dialogue | `AddTopic`, `Choice`, `Goodbye`, `ForceGreeting`, `ModDisposition` | M2 |
| Items | `AddItem`, `RemoveItem`, `GetItemCount`, `Equip`, `Drop` | M3 inventory |
| Actors and stats | `GetHealth`, `ModStrength`, `SetFight`, `StartCombat`, `AiTravel`, `AiFollow`, `AiWander` | M4/M5 |
| World | `Enable`, `Disable`, `GetDisabled`, `PlaceAtPC`, `PositionCell`, `Position`, `SetPos`, `GetPos`, `PlaySound`, `Lock`, `Unlock` | M1 (this milestone) |
| UI | `MessageBox` with buttons, `GetButtonPressed`, `ShowMap`, `EnableMagicMenu`, `MenuMode` | M1/M6 |
| Events | `OnActivate`, `OnDeath`, `OnKnockout`, `OnMurder`, `CellChanged` | M1 |

M1 implements the World and UI families. Every other function is a stub that logs once and returns 0, so all
scripts run from day one and fail softly.

### 5.2 Core: implemented in the VM

| Function | Behaviour |
|---|---|
| `GetSecondsPassed` | the frame's `dt` |
| `Random n` | integer in [0, n) (0 if n ≤ 0); xorshift64*, seedable (`setRandomSeed`) for tests |
| `GetSquareRoot x` | √x, 0 for x ≤ 0 |
| `StartScript id` | starts (or reactivates) the global instance; `ref->StartScript` targets it (§2) |
| `StopScript id` | marks the instance inactive |
| `ScriptRunning id` | 1 if active |

`MessageBox` and `Say` go to the host but are formatted by the VM first (§7): `MessageBox` arrives as
`[text, button…]`, `Say` as `[file, text]`. `GetButtonPressed` stays with the host (it owns the UI). Unknown
functions (only `GetStat`, Plague_Gedna) never reach the host: they return 0 with a once-per-script warning.

### 5.3 FakeHost (tests and tools)

`FakeHost` keeps globals and references in maps, auto-creates a reference for any id it is asked for (with the
script `scriptForId(id)` gives, e.g. the base record's SCRI), answers every call with 0 unless `handler` returns a
value, and records calls (`calls`, `callCounts`) and diagnostics.

## 6. Bytecode

A `Program` is a vector of 8-byte instructions for a stack machine, a parallel line table (source line of each
instruction), a number pool, a string pool (ids, literals, names) and the local layout: `locals` in SCVR order
(shorts, longs, floats; declaration order within a type; duplicates kept, lookups use the first, T28) with
`numShorts/numLongs/numFloats`. `disassemble()` prints it.

```
struct Instr { Opcode op; uint8_t argc; uint16_t a; uint32_t b; };   // 8 bytes
```

| Opcode | Operands | Stack | Meaning |
|---|---|---|---|
| `PushNum` | b = number | → n | literal |
| `PushStr` | b = string | → s | literal or bare-word id |
| `LoadLocal` | a = slot, argc = type | → n | own (or the fragment owner's) local |
| `StoreLocal` | a = slot, argc = type | n → | store with type conversion (§4) |
| `LoadGlobal` / `StoreGlobal` | b = name | → n / n → | GLOB known at compile time |
| `LoadName` / `StoreName` | b = name | → n / n → | resolved at run time: own locals by name, then global, else 0 + warning |
| `LoadMember` / `StoreMember` | a = object, b = variable | → n / n → | `object.var` (also `object->var`, T18) |
| `Neg` | | n → n | |
| `Add Sub Mul Div` | | n n → n | double arithmetic; x/0 = 0 |
| `Eq Ne Lt Le Gt Ge` | | n n → 0/1 | |
| `Call` | a = FunctionId, argc, b = ref or none | args → n | value call |
| `CallVoid` | as Call | args → | command statement |
| `CallUnknown` | a = name, argc, b = ref | args → 0 | function not in the table |
| `Jump` | b = target | | |
| `JumpIfFalse` | b = target | n → | |
| `Loop` | b = target | | backward jump of a `while`, counted against the cap |
| `Pop` | | x → | |
| `Return` | | | end of run (also emitted at `End`) |

Compilation:
- `if/elseif/else`: each condition, `JumpIfFalse` to the next branch, body, `Jump` to the end. `while`: condition,
  `JumpIfFalse` past the loop, body, `Loop` back to the condition.
- Names: a declared local → slot; else a known global (`CompileOptions::isGlobal`; `ScriptLibrary` uses the GLOB
  set) → `LoadGlobal`; else `LoadName` plus a compile note `UnresolvedName` (except in fragments without an owner
  layout, where run-time lookup is the design).
- Call arguments by the signature's kind letters (`Functions.h`): in `i`, `s`, `a` (and the format string) positions a
  bare word is a string; in `n` positions it is a variable. `x*` repeats `x`; Choice's `sn|*` cycles text/number;
  values after a `MessageBox` format string are `n`.
- Result fragments compile against an optional owner `Program` (the speaker's script): its locals become slots. The
  VM only uses slots when the locals passed in were built for that same program; `ScriptLibrary::fragment` caches
  by (text, owner). Without an owner, every non-global name is `LoadName`.
- Diagnostics keep the source line of every instruction.

## 7. Format strings (`Format.h`)

`MessageBox fmt v1 … vn "Button" …`: `n = formatArgCount(fmt)` values follow the format string, the rest are button
labels (checked over all 432 MessageBoxes in the masters: V). `Say file text` formats `text` with no values.

| Sequence | Result |
|---|---|
| `%[flags][width][.prec]f`, `e`, `E`, `g`, `G` | the number, printf style (`%.0f` → `250`, `%.2f` → `3.14`) |
| `%d`, `%i` | the number truncated toward zero |
| `%s`, `%S` | a string argument as is (width/precision apply), a number as `%g` |
| `%c` | character code |
| `%%` | `%` |
| missing argument | 0 / "" |
| anything else | copied unchanged, `%` included |

A conversion letter directly followed by a letter is a word, not a conversion, unless flags, width or precision
were given (`%.0fgold` is a number). This keeps the dialogue variables of response and journal text (`%PCName`,
`%Name`, `%faction`, `%class`, `%rank`, `%contractCalvusDay`…) intact for the host, which substitutes them; no
INFO text in the masters contains a conversion under these rules (V, 3,479 texts with `%`). The only conversions the
scripts use are `%.0f` (19) and `%.2f` (5) (O).

## 8. VM API (`Vm.h`)

```cpp
ScriptLibrary lib;  lib.addDatabase(db);          // merged SCPT set + GLOB names; compiled lazily by id
Vm vm(host, lib);
vm.beginFrame(dt);
vm.runGlobalScripts();
RunStatus s = vm.runObject(ref, *host.localsOf(ref));   // per active object
vm.runFragment(info.result, speaker);              // dialogue result
vm.startScript("id", target); vm.stopScript("id"); vm.scriptRunning("id");
vm.globalScripts();                                 // instances + locals, for saving
```

`ScriptLibrary::find` names programs by record id (SCHD), so Bloodmoon's `begin` script is found as `begin`.
Compile failures are collected in `errors()` (none for the masters). `RunStatus` is `Ok`, `CapHit` or `Error`
(malformed program; never for compiled data).

## 9. Checks and results

| Test | Result (Morrowind + Tribunal + Bloodmoon) |
|---|---|
| `script_vm_data_compile_everything` | all 1,231 SCPT records compile (68,134 instructions); all 17,144 INFO BNAM fragments compile (61,052 instructions). Unresolved names: exactly the §7 data bugs of `scripts.md` (`bm_bearhunt1 bm_frostgiant1 counter done firstdream timer xbox`) |
| `script_vm_data_messagebox_formats` | every MessageBox passes exactly as many values as its format has conversions; no INFO text has a conversion |
| `script_vm_data_smoke_run` | every merged script (1,207) runs 3 frames as an object script, then every fragment runs once for its INFO's speaker (7,025 have a speaker with a script), against a FakeHost answering 0 with the GLOB values: no errors, **no while-cap hit**, 95 global scripts started (and run), ~51,000 host calls to 154 distinct functions; most called: `GetJournalIndex`, `GetLevel`, `Journal`, `CellChanged`, `GetSpell`, `Disable`, `Goodbye`, `GetPCCell`, `ModDisposition`, `GetPCSleep`, `AddItem`, `Choice`, `RemoveItem`, `GetDisabled`, `MenuMode`, `OnActivate` |
| Unit tests (no data) | slot layout and disassembly, name resolution, truncation/wrapping, if/elseif/else chains, while + `return`, the while cap, `ref.var` and globals, explicit/implicit references, core functions, StartScript/StopScript/ScriptRunning/targeted start, format strings, a DoOnce script, an `OnActivate` door, a MessageBox + `GetButtonPressed` menu over six frames, result fragments with and without a speaker script |

Smoke-run warnings (all data bugs): `Xbox` (CharGen scripts), `"Torasa Aram".` with no variable (Museum, T20),
the words of the unterminated land-deed Choice (T1), and five fragment variables (`prisonerFreed`,
`toldSlavehunter`, `slaveStatus`, `rent`, `gavebooze`) written by responses whose speaker in the smoke run has no
script declaring them (responses filtered by something other than a specific NPC; in game the real speaker supplies
them).

**In game (to do):** Seyda Neen opening — the Census Office scripts (`CharGen*`) run and their doors respond.

## 10. Open questions

- **Missing implicit reference:** what does the original do when a function needs a reference and the script has
  none? (U) Planned: host error plus 0.
- **Inventory scripts:** whether items in containers, not only the player's inventory, run their scripts. (U)
- **Running order:** whether object scripts run before or after global scripts within a frame. (U) One pair in
  the data depends on it: `Contract_Calvus` (global) ends the contract of a robbed Calvus, and `Mercenary_Calvus` (on him) speaks up only while
  the contract stands. We run the global first, so he says that he quits only when spoken to. To be tried in the original.
- **Restarted globals:** whether a stopped then restarted global script keeps its variables. (U) We keep them.
- **Division by zero, `Random` range:** 0 and [0, n) are our choices. (I)
- Decisions taken for `scripts.md` §8: T25 `ElseJunk` (but for a `set`, which runs) and T26 `JunkLine` are ignored (as parsed), unresolved names
  read 0 with a warning; all three are implemented and covered by the smoke run.
