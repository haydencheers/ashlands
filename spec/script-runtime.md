# Script runtime design

How Ashlands runs Morrowind scripts. The language, its grammar and the AST are in `scripts.md`; this file is the
execution model. Confidence tags as in `esm.md`: O observed in data, I inferred, V verified by test, U unknown. Most
of this is I: the behaviour the shipped scripts need, from the scripting language as publicly documented and from how
the data uses it.

## 1. Shape

| Layer | Where | Job |
|---|---|---|
| Parser | `ash/script` (AshFormats) | SCTX text → AST (`scripts.md`) |
| Compiler | `ash/script` (AshFormats) | AST → compact bytecode for our own VM. Not the original SCDT, which we never read |
| VM | `ash/script` (AshFormats) | Runs one script instance a frame: locals, control flow, expression evaluation, calls into the host |
| Host | interface in `ash/script`, implemented in AshRuntime (Unreal) | Game state: references, actors, items, journal, globals, messages, time |

The VM never includes Unreal headers. Tests drive it with a fake host.

## 2. Script instances

| Kind | Started by | Locals live on | Runs |
|---|---|---|---|
| Object script | the base record's SCRI (NPC, creature, container, door, activator, item…) | the reference | every frame while its cell is active (loaded); items in an inventory also run (I) |
| Global script | `StartScript` / `StopScript`; Tribunal/Bloodmoon SSCR start scripts | the script itself (one instance) | every frame until stopped, wherever the player is |
| Targeted global | `ref->StartScript X` | the target reference's locals | as global, but implicit reference = target (I) |
| Result fragment | dialogue INFO BNAM | the speaker's script locals, if any | once, when the response is chosen |

- **Locals:** declared `short`, `long` and `float`, stored per instance and saved with the reference (M8 persistence). A reference
  keeps its locals when its cell unloads.
- **Other objects' locals:** `ref.var` reads and writes another object's locals by name. If the target has no
  instance yet, one is created with zeroed locals (I).
- **Implicit reference:** functions without `->` act on the instance's own reference. A global script has none
  unless targeted. Functions that need one then report an error and return 0.

## 3. One frame

1. **Order:** run every active global instance, then every object instance in active cells. Within a group, the
   order is stable (start order, then reference order).
2. **Statements:** each instance runs from the top of its body to `End` or `Return`. No state is kept between
   frames except locals; scripts keep their own state in variables (e.g. `DoOnce`).
3. **Per-frame events:** `OnActivate`, `OnDeath`, `OnKnockout`, `OnMurder`, `OnPCEquip`, `OnPCDrop`,
   `OnPCAdd`, `OnPCSoulGemUse`, `OnPCHitMe`, `OnRepair` and `MenuMode` are host queries. One-shot events (activate,
   equip…) are set by the host before the frame and cleared after it. `OnActivate` consumes the activation: an
   object with a script mentioning `OnActivate` is not activated by the engine itself; the script decides, usually
   with `Activate` (O: doors and containers in the data use this).
4. **Timing:** `GetSecondsPassed` is the frame time; `GameHour`, `Day`, `Month` and `Year` are globals the clock writes.
5. **Budget:** a `while` loop is capped (e.g. 10,000 iterations per instance per frame) and reported, so a bad loop cannot hang the
   game.

## 4. Values

- **Types:** short (int16), long (int32), float. Globals keep their GLOB type letter (s/l/f) but are stored as float.
  Assigning to a short or long truncates toward zero (I) and wraps to the type's range.
- **Expressions:** evaluated in float, except that integer-only comparisons stay exact up to 2^24.
- **Strings:** only as call arguments (ids, messages). Ids are case-insensitive.
- **Unknown variables:** reading one gives 0 plus a once-per-script warning; writing one is dropped with a warning.
  The data has typos (`scripts.md` lists them).

## 5. Host interface (outline)

```cpp
namespace ash::script {
struct RefHandle { uint64_t id = 0; };          // 0 = none
class Host {
public:
    virtual ~Host() = default;
    // Variables
    virtual bool  getGlobal(std::string_view name, float& out) = 0;
    virtual bool  setGlobal(std::string_view name, float value) = 0;
    virtual RefHandle findRef(std::string_view id) = 0;           // by reference id (first match, active cells first)
    virtual Locals* localsOf(RefHandle ref) = 0;                  // creates zeroed locals if the ref has a script
    // Functions and commands: one entry for everything in the function table (scripts.md)
    virtual CallResult call(FunctionId fn, RefHandle self, std::span<const Value> args) = 0;
    // Events for the current frame
    virtual bool event(EventId e, RefHandle self) = 0;
    // Diagnostics
    virtual void warn(const Diagnostic& d) = 0;
};
}
```

The host covers families of functions, each a milestone of its own in the game:

| Family | Examples | Owner |
|---|---|---|
| Journal and quests | `Journal`, `GetJournalIndex`, `SetJournalIndex` | M2 dialogue |
| Dialogue | `AddTopic`, `Choice`, `Goodbye`, `ForceGreeting`, `ModDisposition` | M2 |
| Items | `AddItem`, `RemoveItem`, `GetItemCount`, `Equip`, `Drop` | M3 inventory |
| Actors and stats | `GetHealth`, `ModStrength`, `SetFight`, `StartCombat`, `AiTravel`, `AiFollow`, `AiWander` | M4/M5 |
| World | `Enable`, `Disable`, `GetDisabled`, `PlaceAtPC`, `PositionCell`, `Position`, `SetPos`, `GetPos`, `PlaySound`, `Lock`, `Unlock` | M1 (this milestone) |
| UI | `MessageBox` with buttons, `GetButtonPressed`, `ShowMap`, `EnableMagicMenu` | M1/M6 |

M1 implements the VM and the World and UI families. Every other function is a stub that logs once and returns 0,
so all 632 Morrowind scripts run from day one and fail softly.

## 6. Checks

- **Compile:** every script in the three masters compiles (VM test, with data).
- **Fake-host tests:** control flow, `ref.var`, `while` caps, short/long truncation, `MessageBox` button round trip.
- **Run:** a smoke test runs every object script once with a fake host whose functions all return 0, with no crash
  and no runaway loop.
- **In game:** Seyda Neen opening — the Census Office scripts (`CharGen*`) run and their doors respond.

## 7. Open questions

- **Missing implicit reference:** what does the original do when a function needs a reference and the script has
  none? (U) Planned: error plus 0.
- **Inventory scripts:** whether items in containers, not only the player's inventory, run their scripts. (U)
- **Running order:** whether object scripts run before or after global scripts within a frame. (U) No script
  in the data is known to depend on it.
