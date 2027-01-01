# D102: the graphics card stops answering

Everything known by 1 January 2027, 13:00. No cause proven, no cure; **set aside by the owner on 1 January**, who has not met it in play. A precaution is in the game. What the second investigation found goes before older statements below. Logs, scripts and the first report lie in `build/hang/` (not in the repository).

## In short

- In the unreal light the graphics driver now and then stops, nearly always **within seconds of a game's start**. The game ends with `DXGI_ERROR_DEVICE_HUNG`. Mostly the card recovers by itself; on 31 December games were left that could not be ended, and the computer was started anew.
- **Where:** in every log that says so, Lumen's world radiance cache; in the two with passes by name, `HardwareRayTracingRGS hit-lighting`: rays that run the shaders of materials where they land.
- **What:** in both logs that record it, a **page fault**: the card reads at an address that belongs to no buffer or heap Windows knows, living or lately freed (`0x10BFBE000`, `0x1FFFFF000`). So neither a slow computation nor a full card, and rather a wrong address or index than a thing freed too early.
- **How often:** 1 in 41 starts (29 December), 0 in 32 (30 December), 1 in 19 (1 January): 2 in 92, about one in 45, and anything from one in 13 to one in 370 fits that.
- `Ash.Light classic`, or "Light and air: classic" in the options, does not run this step.

## The second investigation (1 January, 10:00 to 12:25)

Report: `build/hang/report-2-fable-1jan.md`. Counts and the four logs were checked against it afterwards.

- **Still no cause and no cure.** Four new hangs, all at starts with the art pack, all in `HardwareRayTracingRGS hit-lighting` of the radiance cache. The card recovered each time.
- **Two kinds of failure:** three were timeouts without a page fault, some five seconds after the first frame; one was a page fault (`0x16D541000`). So "neither a slow computation", above, no longer holds for all.
- **No cure:** `r.RHICmd.ParallelTranslate.Enable=0` (1 hang in 5 starts) and `D3D12.ResidencyManagement=0` (1 in 9, the page fault). Nor is the table that is not persistent: all four ran with it.
- **How often with the pack:** 4 in 109 starts over all arms, 4 in 42 without a candidate cure; 4 in the first 55, none in the last 54. That the pack makes it likelier is *not* shown.
- **Within one running game, no hang:** 378 places built anew, 110 of them outdoors; the ray tracing pipeline made anew 768 times with the same shaders.
- **Too few to say:** materials off in the rays 0 in 9; 1,024 MB for the pack's pictures 0 in 9 (not confirmed that it took hold).
- **Likely trigger, a judgement (60 %):** new things coming into a world that is being shown.
- The debug layer (`-d3ddebug`) works and says nothing about ray tracing.

**The precaution in the game:** `AshRuntimeModule.cpp` sets `GRHIGlobals.RayTracing.SupportsPSOAdditions = false`. A new material then no longer extends the pipeline in use (`AddToStateObject`); a whole one is linked, 0.1 to 0.2 s once for each new material program where an extension took 0.1 s. Nothing looks different. No hang in 49 starts with it against 2 in 28 without, which chance alone gives about one time in seven (p = 0.14); in the last round, side by side, neither hung. So it is not a proven cure. `-AshRayAdditions` gives the engine's own way back.

**The step it happened in is no longer used** (since 1 January 2027, evening): bounced light is kept on surfaces now ([lighting.md](lighting.md)), and no frame looked at holds `hit-lighting` any more. Whether the hang is gone with it is not known. A hang with it on is worth a line in the table; `-AshCards=0` brings the old way back, to compare.

**It came up again with the precaution on** (1 January, 18:03, the art session): the precaution is refuted as a cure. It stays, as it costs nothing.

**If it comes up again:** keep the log; see whether the precaution was on (a hang with it refutes it). Then a night of starts, one to one (`build/d102-starts.sh`, 43 s each), `r.RayTracing.EnableMaterials=0` to 60 starts, all materials brought in before the world is shown. What a hang costs is mostly a failed start; the game also saves at doors, if a minute has gone by since the last save.

## The computer

Radeon RX 7800 XT 16 GB, driver 32.0.32031.5009 (Adrenalin 26.12.1, dated 13 December 2026, put in on 25 December), Windows 11 build 26300, Ryzen 7 5800XT, 64 GB. Unreal 5.9, launcher build. Hardware ray tracing with hit lighting came into the game on 28 December 12:47 (commit 9067586); the first of these hangs was that day at 16:13. There is no time in which this path ran clean, and no other card has been tried.

## Every hang with a log

Made by `perl build/hang/hangfacts.pl <logs>`; local time. "Since the start": from the first frame drawn.

| When | Log in `build/hang/logs` | Since the start | Frame | Place | Step it stopped in | Art pack | People made in the ten frames before |
|---|---|---|---|---|---|---|---|
| 28 Dec 16:13 | gpu-hang-1613 | 13.7 s | 124 | open country, Seyda Neen | radiance cache | no | none |
| 28 Dec 17:51 | gpu-hang-1751 (art) | 1.7 s | 70 | the same | radiance cache | yes | none |
| 29 Dec 09:41 | gpu-hang-2026-12-29 (art) | 0.5 s | 27 | prison ship | front layer translucency is the last scope shown; read by the first report as radiance cache | yes | none |
| 29 Dec 13:16 | gpu-hang-2026-12-29-lighthouse (art) | 0.6 s | 30 | prison ship | radiance cache | yes | none |
| 29 Dec 13:37 | start3 | 0.6 s | 21 | prison ship | skin cache is the last scope shown (not read further) | yes | none |
| 29 Dec 14:02 | churn_old | 211 s | 311 | South Wall Cornerclub, going from room to room | skin cache is the last scope shown (not read further) | yes | none |
| 29 Dec 19:42 | hang-29dec-evening | 0.5 s | 11 | open country | radiance cache | no | none |
| 31 Dec 07:43 | gpu-hang-2026-12-31-corner (art) | 5.4 s | 111 | open country | radiance cache | yes | none (the last at frame 22) |
| 31 Dec 14:41 | gpu-hang-2026-12-31-1441-art | 103 s | 374 | open country, after a jump | radiance cache | yes | none |
| 31 Dec 15:57 | hang-1557 | 3.1 s | 157 | open country | **hit-lighting, page fault** | no | one, 6 frames before |
| 1 Jan 05:34 | hang-night-0534 | 3.3 s | 260 | open country | **hit-lighting, page fault** | no | eight, 4 to 9 frames before |
| 1 Jan 15:55 | the art session's `local/hang-2027-01-01/balgame6` (art) | 118 s | 7137 | Balmora, a second after a jump within the town | **hit-lighting, page fault**; without the precaution of 0b7aaac. Whether the third project's game was drawing is not known | yes | not looked at |
| 1 Jan 18:03 | the art session's `local/gpu-hang-2027-01-01-1803-art.log` (art) | while loading | 72 | Moonmoth | **hit-lighting, page fault. With the precaution of 0b7aaac: it does not cure this.** By that session's count one in seven starts since it had it | yes | not looked at |

31 Dec 13:38: a hang in the map of the game (towns in 3D), two games on the card; the log says nothing of the place (`...1338-art`). Windows has no driver timeout for it. It may be another fault.

**Windows' own list** (Application log, Windows Error Reporting, LiveKernelEvent 141) has more than these. Without a log of ours: 28 Dec 16:18 to 16:42 (17 entries, some may be one hang reported again), 29 Dec 15:13, 30 Dec 05:54, 31 Dec 19:33:48. These are the times at which the *report was filed* (event 1001), which can be later than the hang, so this list counts reports, not hangs. For 31 Dec 19:33:48 nobody knows of anything on the card: our suite ran without it, the art session had no game between 19:00 and 20:07 and Blender only on the processor (its own record; asked on 1 January). It may be a late report of an earlier hang. The report's own file would tell; reading that folder was refused to the art session, and it left it at that.

**A correction:** on the morning of 1 January it was written, and told to the owner, that people had been put into the world just before every hang. That came from looking at the last logs only. It holds for two of eleven.

## What was tried

| Trial | Size | Hangs | What it says |
|---|---|---|---|
| Starts, several settings (29 Dec) | 41 | 1 | with the second queue and compaction as they are now off |
| Starts, with a short list of 2,048 places that must grow (30 Dec) | 32, and 264 rooms | 0 | the growing list is not likely the cause |
| Rooms, old settings | 353 | 1 | |
| Rooms, without compaction / without the second queue / with the last two measures | 240 / 234 / 240 | 0 | nothing: each had an even chance to be clean anyway |
| Rooms, long list | 324 | 0 | nothing |
| Rooms, art pack, as now (31 Dec, `churn.sh`) | 464 | 0 | little: clean one time in four with nothing cured |
| In and out of doors, no pack, all memory tracked (`inout.sh`) | 570, 286 of them outdoors | 0 | changes of place are at least not as bad as starts |
| **Starts, as now** (1 Jan, `night.sh`) | 19 | 1 | the best way to provoke it |
| **People appearing and vanishing in one place** (`people.sh`, 1 Jan) | 3,648 in 1,235 s | 0 | a new shape of a person is not enough; and over 1,200 s of frames in one place without a hang (some 100,000 at a guess, not counted) speak against a chance the same in every frame |
| Engine's check of ray shapes (`r.D3D12.RayTracing.GPUValidation`) | | | cannot be used: ends the game at the first shape, by a fault of its own |
| `Ash.CheckShapes` | 1.6 million triangles | | all sound |

## Refuted, as the only cause

Growth of the persistent binding table; growth of the bindless list; compaction of shapes; the second queue; stand-in pipelines (all were off or out of the way in later hangs). Art packs (four of eleven hangs were without). Memory (2 to 9 of 15.4 GB). A timeout (page faults). Two games at once (14:41, and later ones, were alone). People appearing.

## What stands open

1. **What is special about a start?** Later everything has been seen once. New in the first seconds: every material, so the ray tracing pipeline is made again and again as new hit shaders come; every texture; every shape; the persistent binding table filled for the first time; the first captures of the sky. *Our own idea, not tried or read up:* records in the binding table that still belong to the pipeline before. The people's test had no new material after the first round, which would fit; so would rooms gone through again and again (six rooms in `churn.sh`).
2. A shape not valid when a ray enters it; a hit shader reading through a bad record; or the driver. The first report gives 30, 35 and 25 %.
3. Whether it happens on another card. There are a Mac mini M4 Pro (other path) and a Linux computer with an RX 5700 XT (no ray tracing), so neither can say.

## Ideas for the next trials

One trial of starts needs about 28 s each. To say with 95 % that a change cures it: some 57 clean starts if the rate is 1 in 19, some 135 if it is 1 in 45. That is 27 to 63 minutes for each arm, so choose with care, or first find a way to make it happen more often.
- **Raise the rate:** make what is new at a start happen again and again within one game: go to places never seen before with new materials each time (there are 1,328 interiors: visit each once), or throw all materials or the pipeline away between jumps.
- **Arms**, each by `-ini:Engine:[SystemSettings]:` or `-dpcvars=`: `r.RayTracing.PersistentSBT=0` (cured it for one poster with a Radeon), `r.RayTracing.EnableMaterials=0`, `r.RayTracing.UseReferenceBasedResidency=0`, `D3D12.ResidencyManagement=0`, `r.RayTracing.Geometry.SkeletalMeshes=0`, `r.Lumen.HardwareRayTracing.LightingMode=2`, `r.Lumen.HardwareRayTracing.HitLighting.ForceOpaque=1`. `AshLook::Refresh` sets the lighting mode again.
- **Name the address:** AMD's Radeon GPU Detective would name the shader and the object. It has to be downloaded and installed: the owner's to decide.
- `D3D12.TrackAllAllocations=1` lists what lies within 16 MB of the address.
- **A way out without knowing the cause:** keep the step out of the first seconds (start in the classic light and change over once all is loaded), if a trial shows that this does away with it. Hangs later in a sitting (211 s, 103 s) would remain.

## Settings in force

`Ashlands/Config/Windows/WindowsEngine.ini`: `r.RDG.AsyncCompute=0`, `r.VRS.ContrastAdaptiveShading=0`, `r.RayTracing.NonBlockingPipelineCreation=0`, `r.D3D12.RayTracing.AllowCompaction=0`, `r.D3D12.AllowAsyncCompute=0`, `D3D12.Bindless.ResourceDescriptorHeapSize=262144`, `r.D3D12.LightweightDRED=1`, `r.PathTracing=0`. `AshLook::Refresh`: Lumen on one queue, `LightingMode=1`, MegaLights on, virtual shadow maps off, 2,048 MB for shapes. With an art pack `r.RayTracing.PersistentSBT` is not used (`AshPacks.cpp`). Meshes for collision only have no ray shapes since 31 December.

## How to run a trial

- From the worktree's root, in bash. Only when the owner does not play (`bash build/owner-plays.sh` gives 0) and no other `UnrealEditor.exe` runs. Take the card's lock (`build/card.sh`); the scripts below do it themselves unless said otherwise.
- `bash build/night.sh 0 0 <starts>`: starts, stops at the first hang, keeps the log as `build/map/hang-night-<time>.log`, writes `build/night.txt`. (First number: from which hour; second: minutes the computer must be untouched.) An arm's switches have to be added to its launch line.
- `bash build/people.sh <name> <seconds> "<arguments>" "<console line>"`; `bash build/inout.sh <name> <seconds> "<arguments>"`; `bash build/churn.sh <name> <seconds> "<arguments>" "<console line>"` (takes no lock by itself, uses the art pack).
- Always `-rdgevents=3`, or the log does not name the pass.
- After a hang: does the game end, and does the next one draw? If a game is stuck, killing it from here does nothing: the owner ends it in the Task Manager, or the computer is started anew. The screen may freeze or go black for some seconds, so tell the owner before.
- Shut down only games you started, by their process number.

## Reading

- `build/hang/report-1-fable-31dec.md`: the first report (engine source with lines, public reports with links, faults found in our own code, arithmetic).
- `docs/work-log.md`: search for D102.
- Engine source: `C:/Users/macis/Epic Games/UE_5.9/Engine/Source/Runtime` (Renderer/Private/Lumen, D3D12RHI/Private/D3D12RayTracing.cpp, Engine/Private/Rendering/RayTracingGeometryManager.cpp).
