# Regression run (docs/testing.md). Exit code 0 only when everything that ran passed; a known failure is listed apart.
#   .\tools\regress.ps1 -Quick       # format tests and the quick game cases: run on every change
#   .\tools\regress.ps1              # format tests, every game case, every scenario
#   .\tools\regress.ps1 -Sweeps      # also the data sweeps and the all-interiors sweep (a few minutes more)
#   .\tools\regress.ps1 -Mods <folder>   # quests of large plugins (tests\plugin-quests), with the plugins in that folder; nothing else
#   .\tools\regress.ps1 -Only trade  # just the cases and scenarios whose name or file name matches; no format tests
#   .\tools\regress.ps1 -Watch       # the play test, to look at: one game in a larger window, with a picture of every stage in build\regress\shots
#   .\tools\regress.ps1 -Window      # with a window and sound of its own, in real time, to compare with the usual run
# Build the game first; this does not, and refuses a game older than its sources (-Stale runs it anyway).
# Test runs use their own save folders (Regress...) and never touch your saves.
param(
    [string]$Data = $(if ($env:ASH_MW_DATA) { $env:ASH_MW_DATA } else {
        # As Steam knows it; the game itself looks the same way.
        Select-String -Path "${env:ProgramFiles(x86)}\Steam\steamapps\libraryfolders.vdf" -Pattern '"path"\s+"(.+)"' -ErrorAction SilentlyContinue |
            ForEach-Object { Join-Path ($_.Matches[0].Groups[1].Value -replace '\\\\', '\') "steamapps\common\Morrowind\Data Files" } | Where-Object { Test-Path "$_\Morrowind.esm" } | Select-Object -First 1 }),
    [string]$Only = "",
    [string]$Mods = "",
    [switch]$Quick,
    [switch]$Sweeps,
    [switch]$Window,
    [switch]$Watch,
    [switch]$Stale,
    [string]$Extra = "",                       # more arguments for the game, e.g. "-AshLively=2": every case with many added enemies
    [ValidateRange(1, 4)][int]$Games = 2      # how many at once; 4 where nothing else is running (16 threads, 32 GB)
)
$ErrorActionPreference = "Stop"
if ($Mods -and -not $Only) { $Only = "." }
$Root = Split-Path $PSScriptRoot -Parent
$Out = Join-Path $Root "build\regress"
New-Item -ItemType Directory -Force $Out | Out-Null
$Failed = @()        # name, then lines about it
$Known = @()
$Mended = @()
$Put = @()           # where a walker had to be put down at its goal
$Passed = 0
$Total = [Diagnostics.Stopwatch]::StartNew()
$Times = @()
# Without a window, sound or graphics; every frame is a thirtieth of a second of game time however long it takes.
# -Multiprocess: the game does not wait for the build tool, which another build may be holding.
# No controller: one in use for a game being played on this computer would steer the tests as well.
$Headless = @("-nullrhi", "-DisablePlugins=XInputDevice", "-Multiprocess", "-nosound", "-UseFixedTimeStep", "-FPS=30", "-unattended", "-nosplash")
if ($Window) { $Headless = @("-windowed", "-ResX=960", "-ResY=540", "-unattended", "-nosplash") }
if ($Watch) {
    $Window = $true; $Games = 1
    if (-not $Only) { $Only = "^play-through$" }
    if (Test-Path "$Out\shots") { Remove-Item "$Out\shots" -Recurse -Force }
    $Headless = @("-windowed", "-ResX=1600", "-ResY=900", "-unattended", "-nosplash", "-AshShots=`"$Out\shots`"")
}
if ($Extra) { $Headless += $Extra -split " " }

function Add-Failure([string]$Name, [string[]]$Lines) { $script:Failed += , @($Name, $Lines) }

# ---- Is the built game the one in the sources? ----
$Dlls = Get-ChildItem "$Root\Ashlands\Binaries\Win64\*.dll", "$Root\Ashlands\Plugins\AshImport\Binaries\Win64\*.dll" -ErrorAction SilentlyContinue
if (-not $Dlls) { Write-Host "The game is not built."; exit 1 }
$Newest = Get-ChildItem "$Root\Ashlands\Source", "$Root\Ashlands\Plugins\AshImport\Source", "$Root\Source\AshFormats\src", "$Root\Source\AshFormats\include" -Recurse -Include *.cpp, *.h, *.cs |
    Sort-Object LastWriteTime | Select-Object -Last 1
$Built = ($Dlls | Sort-Object LastWriteTime | Select-Object -Last 1).LastWriteTime
if ($Newest.LastWriteTime -gt $Built -and -not $Stale) {
    Write-Host "The built game ($Built) is older than $($Newest.Name) ($($Newest.LastWriteTime)). Build it, or use -Stale."
    exit 1
}

# ---- Format tests ----
if (-not $Only) {
    $Clock = [Diagnostics.Stopwatch]::StartNew()
    Write-Host "== format tests"
    $ErrorActionPreference = "Continue"
    cmake -S "$Root\Source\AshFormats" -B "$Root\build\formats" | Out-Null
    cmake --build "$Root\build\formats" --config Release | Out-File "$Out\build.log"
    if ($LASTEXITCODE -ne 0) { Write-Host "format build failed: $Out\build.log"; exit 1 }
    & "$Root\build\formats\Release\ash_formats_tests.exe" | Out-File "$Out\formats.log"
    if ($LASTEXITCODE -ne 0) { Add-Failure "format tests" @("see $Out\formats.log") } else { $Passed++ }
    if ($Sweeps) {
        Write-Host "== data sweeps"
        & "$Root\build\formats\Release\sweep.exe" quests $Data "$Root\Ashlands\Content\Ashlands\Data" | Out-File "$Out\quests.txt"
        Get-Content "$Out\quests.txt" -Tail 1
        & "$Root\build\formats\Release\sweep.exe" links $Data | Out-File "$Out\links.txt"
        Get-Content "$Out\links.txt" -Tail 1
    }
    $ErrorActionPreference = "Stop"
    $Times += "format tests $([int]$Clock.Elapsed.TotalSeconds) s"
}

# ---- Starting and stopping games ----
$UeRoot = if ($env:UE_ROOT) { $env:UE_ROOT } else { "$env:USERPROFILE\Epic Games\UE_5.9" }
$Engine = "$UeRoot\Engine\Binaries\Win64\UnrealEditor.exe"
function Start-Game([string]$Map, [string[]]$More, [string]$Log, [string]$Saves) {
    if (Test-Path $Log) { Remove-Item $Log -Force }
    # Saves of an earlier run would be taken for more characters. Only the folder of this test run.
    if ($Saves -match '^Regress\d+$') { Remove-Item "$Root\Ashlands\Saved\SaveGames\$Saves\*.ashsave" -ErrorAction SilentlyContinue }
    if ($Saves -match '^Regress\d+$' -and (Test-Path "$Root\Ashlands\Saved\SaveGames\$Saves")) { Get-ChildItem "$Root\Ashlands\Saved\SaveGames\$Saves" -Directory | Remove-Item -Recurse -Force -ErrorAction SilentlyContinue }
    $GameArgs = @("`"$Root\Ashlands\Ashlands.uproject`"", $Map, "-game") + $script:Headless + $More + @("-AshSaves=$Saves", "-abslog=`"$Log`"")
    $P = Start-Process -FilePath $script:Engine -ArgumentList $GameArgs -PassThru
    $null = $P.Handle  # so the exit code can be read later
    return $P
}
function Stop-Game($P) { if (-not $P.HasExited) { try { $P.Kill(); $null = $P.WaitForExit(10000) } catch {} } }
function Read-Shared([string]$Path) {
    if (-not (Test-Path $Path)) { return @() }
    $S = New-Object IO.FileStream($Path, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]"ReadWrite,Delete")
    try { $R = New-Object IO.StreamReader($S); return @($R.ReadToEnd() -split "`r?`n" | Where-Object { $_ }) } finally { $S.Dispose() }
}
# What a dying game said last.
function Get-Last([string]$Log) {
    $L = Read-Shared $Log
    $Bad = @($L | Where-Object { $_ -match 'Fatal error|Assertion failed|Unhandled Exception|LogWindows: Error' } | Select-Object -First 4)
    if ($Bad) { return $Bad | ForEach-Object { $_ -replace '^\[.*?\]\[.*?\]', '' } }
    return @($L | Select-Object -Last 2 | ForEach-Object { $_ -replace '^\[.*?\]\[.*?\]', '' })
}

# ---- What is to be run ----
$Queue = New-Object Collections.ArrayList   # shares of cases, and scenarios
$Cases = @{}                                 # name -> tags, known, at, file
$Order = @()
foreach ($File in Get-ChildItem "$Root\tests\$(if ($Mods) { 'plugin-quests' } else { 'cases' })\*.txt" | Sort-Object Name) {
    $Name = ""
    foreach ($Line in Get-Content $File.FullName) {
        if ($Line -match '^case:\s*(.+?)\s*$') {
            $Name = $Matches[1]
            if ($Cases.ContainsKey($Name)) { Write-Host "Two cases are called $Name."; exit 1 }
            $Cases[$Name] = @{ Tags = ""; Known = ""; At = ""; File = $File; Seconds = 5 }
            $Order += $Name
        }
        elseif ($Line -match '^tags:\s*(.+)$') { $Cases[$Name].Tags = $Matches[1] }
        elseif ($Line -match '^known:\s*(.+)$') { $Cases[$Name].Known = $Matches[1].Trim() }
        elseif ($Line -match '^known-at:\s*(.+)$') { $Cases[$Name].At = $Matches[1].Trim() }
    }
}
foreach ($N in $Order) {
    if ($Cases[$N].Known -and -not $Cases[$N].At) { Write-Host "$N is a known failure but has no known-at: (where it must fail)."; exit 1 }
}
$Wanted = @($Order | Where-Object {
    (-not $Only -or $_ -match $Only -or $Cases[$_].File.BaseName -match $Only) -and (-not $Quick -or $Cases[$_].Tags -match '\bquick\b') -and
    ($Window -or $Cases[$_].Tags -notmatch '\bwindow\b') })

# Shares: the longest first by the last run's times, each to the share with least so far.
$TimesFile = "$Out\case-times.txt"
foreach ($L in Read-Shared $TimesFile) { $F = $L -split '\|'; if ($Cases.ContainsKey($F[0])) { $Cases[$F[0]].Seconds = [double]$F[1] } }
$Shares = @(1..$Games | ForEach-Object { @{ Names = @(); Seconds = 0.0 } })
# Those with plugins of others get a game of their own, started with them.
$Modded = @($Wanted | Where-Object { $Cases[$_].Tags -match '\bplugins\b' })
if ($Modded) {
    $Maker = "$Root\build\formats\Release\makemods.exe"
    if (-not (Test-Path $Maker)) { $Maker = "$Root/build/formats/makemods" }
    if (Test-Path "$Root\build\test-mods") { Remove-Item "$Root\build\test-mods" -Recurse -Force }
    & $Maker "$Root\build\test-mods" | Out-Null
    [void]$Queue.Add(@{ Kind = "cases"; Names = $Modded })
}
foreach ($N in $Wanted | Where-Object { $Modded -notcontains $_ } | Sort-Object { -$Cases[$_].Seconds }) {
    $S = $Shares | Sort-Object { $_.Seconds } | Select-Object -First 1
    $S.Names += $N; $S.Seconds += $Cases[$N].Seconds
}
foreach ($S in $Shares) { if ($S.Names) { [void]$Queue.Add(@{ Kind = "cases"; Names = @($Wanted | Where-Object { $S.Names -contains $_ }) }) } }

# A scenario (the older form, a game each): "cell: <safe interior name>", "until: <regex that ends the run>",
# "seconds: <limit>", "<delay>|<console command>", "expect: <regex>" and "forbid: <regex>" (both against the game log).
if (-not $Quick) {
    foreach ($File in $(if (-not $Mods) { Get-ChildItem "$Root\tests\scenarios\*.txt" })) {
        $Name = $File.BaseName
        if ($Only -and $Name -notmatch $Only) { continue }
        if ($Name -like "sweep-*" -and -not $Sweeps) { continue }
        $S = @{ Kind = "scenario"; Name = $Name; Cell = ""; Until = ""; Seconds = 120; Commands = @(); Expect = @(); Forbid = @() }
        foreach ($Line in Get-Content $File.FullName) {
            if ($Line -match '^cell:\s*(.+)$') { $S.Cell = $Matches[1].Trim() }
            elseif ($Line -match '^until:\s*(.+)$') { $S.Until = $Matches[1].Trim() }
            elseif ($Line -match '^seconds:\s*(\d+)') { $S.Seconds = [int]$Matches[1] }
            elseif ($Line -match '^expect:\s*(.+)$') { $S.Expect += $Matches[1].Trim() }
            elseif ($Line -match '^forbid:\s*(.+)$') { $S.Forbid += $Matches[1].Trim() }
            elseif ($Line -match '^([\d.]+)\|(.+)$') { $S.Commands += "Ash.Delay $($Matches[1]) $($Matches[2])" }
        }
        [void]$Queue.Add($S)
    }
}
if ($Queue.Count -eq 0) { Write-Host "Nothing matches."; exit 1 }

# ---- Running it ----
$Seen = @{}       # case -> its result
$CaseTimes = @{}
$Runs = 0
$Restarts = 0

function Start-Job2($J) {
    $script:Runs++
    # A game that hangs in its own ending keeps its log: leave that one to it.
    while ((Test-Path "$Out\cases-$($script:Runs).log") -and $(try { [IO.File]::Open("$Out\cases-$($script:Runs).log", "Open", "ReadWrite", "None").Close(); $false } catch { $true })) { $script:Runs++ }
    if ($J.Kind -eq "cases") {
        $Base = "$Out\cases-$($script:Runs)"
        $J.Log = "$Base.log"; $J.Results = "$Base.results"
        $Files = @($J.Names | ForEach-Object { $Cases[$_].File.FullName } | Select-Object -Unique)
        [IO.File]::WriteAllLines("$Base.plan", @($Files + @($J.Names | ForEach-Object { "only $_" })))
        if (Test-Path $J.Results) { Remove-Item $J.Results -Force }
        $More = if ($Mods) { @("-AshMods=`"$Mods`"", "-AshModsBut=TR_Firemoth_remover.esp") } elseif ($Cases[$J.Names[0]].Tags -match '\bplugins\b') { @("-AshMods=`"$Root\build\test-mods`"", "-AshFarMoves") } else { @() }
        $J.Game = Start-Game "/Engine/Maps/Entry?AshCell=imperial_prison_ship" (@("-AshCases=`"$Base.plan`"", "-AshResults=`"$($J.Results)`"") + $More) $J.Log "Regress$($script:Runs)"
        $J.Lines = 0
    }
    else {
        $J.Log = "$Out\$($J.Name).log"
        $Map = if ($J.Cell) { "/Engine/Maps/Entry?AshCell=$($J.Cell)" } else { "/Engine/Maps/Entry?AshWorld" }
        $J.Game = Start-Game $Map @("-ExecCmds=`"$($J.Commands -join ', ')`"") $J.Log "Regress$($script:Runs)"
    }
    $J.Clock = [Diagnostics.Stopwatch]::StartNew()
    $J.Quiet = [Diagnostics.Stopwatch]::StartNew()
}

function Set-Result([string]$Name, [bool]$Ok, [string]$At, [string]$Expected, [string]$Actual, [string[]]$More) {
    if ($script:Seen.ContainsKey($Name)) { Add-Failure $Name @("reported twice"); return }
    $script:Seen[$Name] = $Ok
    $C = $Cases[$Name]
    if ($Ok) {
        if ($C.Known) { $script:Mended += "$Name (was: $($C.Known))" }
        $script:Passed++
        return
    }
    if ($C.Known -and "$Expected | $Actual" -match $C.At) { $script:Known += , @($Name, @($C.Known, "expected: $Expected", "found:    $Actual")); return }
    $Lines = @("at $At", "expected: $Expected", "found:    $Actual") + $More
    if ($C.Known) { $Lines += "a known failure, but not in the known way ($($C.At))" }
    Add-Failure $Name $Lines
}

# True when the job is over.
function Step-Cases($J) {
    $Lines = @(Read-Shared $J.Results)
    if ($Lines.Count -gt $J.Lines) { $J.Quiet.Restart(); $J.Lines = $Lines.Count }
    $Exited = $J.Game.HasExited
    if ($Exited) { $Lines = @(Read-Shared $J.Results) }
    $Done = $Lines -match '^DONE\|'
    $Hung = $J.Quiet.Elapsed.TotalSeconds -gt 300
    if (-not $Done -and -not $Exited -and -not $Hung) { return $false }
    Stop-Game $J.Game

    $Now = ""
    $Got = @{}
    $Bad = $Lines | Where-Object { $_ -match '^BAD\|' } | Select-Object -First 1
    foreach ($L in $Lines) {
        $F = $L -split '\|'
        switch ($F[0]) {
            "START" { $Now = $F[1] }
            "PASS" { $Got[$F[1]] = @{ Ok = $true; Game = $F[2]; Real = $F[3] }; $Now = "" }
            "FAIL" { $Got[$F[1]] = @{ Ok = $false; Game = $F[2]; Real = $F[3]; At = $F[4]; Expected = $F[5]; Actual = $F[6]; More = @() }; $Now = "" }
            "TELEPORT" { $script:Put += "$($F[1]): $($F[2])" }
            "STATE" { $Got[$F[1]].More += "player:   $($F[2])" }
            "RECENT" { $Got[$F[1]].More += "log:      $($F[2])" }
        }
    }
    foreach ($N in $J.Names) {
        if (-not $Got.ContainsKey($N)) { continue }
        $R = $Got[$N]
        $script:CaseTimes[$N] = $R.Real
        Set-Result $N $R.Ok $R.At $R.Expected $R.Actual $R.More
    }
    $Left = @($J.Names | Where-Object { -not $Got.ContainsKey($_) })
    if ($Bad) { Add-Failure "cases" @($Bad -replace '^BAD\|', ''); return $true }
    if ($Left -and -not $Done) {
        $How = if ($Hung -and -not $Exited) { "the game stopped answering" } else { "the game ended early (exit code $($J.Game.ExitCode))" }
        $script:Restarts++
        if ($Now) {
            # The case it was in has failed; the others get another game.
            $script:Seen[$Now] = $false
            Add-Failure $Now (@($How) + (Get-Last $J.Log))
            $Left = @($Left | Where-Object { $_ -ne $Now })
        }
        elseif ($J.Again) { Add-Failure "game" (@("$How twice between cases") + (Get-Last $J.Log)); return $true }
        if ($Left) { [void]$Queue.Insert(0, @{ Kind = "cases"; Names = $Left; Again = (-not $Now) }) }
    }
    return $true
}

function Step-Scenario($J) {
    $Exited = $J.Game.HasExited
    $Text = Read-Shared $J.Log
    $Ended = $J.Until -and ($Text -match $J.Until)
    $Closed = [bool]($Text -match 'Log file closed')
    $Late = $J.Clock.Elapsed.TotalSeconds -gt $J.Seconds
    if (-not $Exited -and -not $Ended -and -not $Closed -and -not $Late) { return $false }
    Stop-Game $J.Game
    $Text = @(Read-Shared $J.Log | Where-Object { $_ -notmatch 'ExecCmds|Command Line|LogCsv' })
    $Wrong = @()
    foreach ($E in $J.Expect) { if (-not ($Text -match $E)) { $Wrong += "missing: $E" } }
    foreach ($F in $J.Forbid) { if ($Text -match $F) { $Wrong += "present: $($Text -match $F | Select-Object -First 1)" } }
    if (-not $J.Expect -and -not $J.Forbid) { $Wrong += "the scenario checks nothing" }
    if ($Exited -and -not $Closed) { $Wrong += "the game ended early (exit code $($J.Game.ExitCode))"; $Wrong += Get-Last $J.Log }
    if ($Late -and -not $Ended -and -not $Closed) { $Wrong += "not over after $($J.Seconds) s" }
    if ($Wrong) { Add-Failure $J.Name $Wrong } else { $script:Passed++ }
    if ($J.Name -like "sweep-*") { $Text -match 'Sweep done' | ForEach-Object { Write-Host ($_ -replace '^.*Sweep done: ', '') } }
    return $true
}

$Clock = [Diagnostics.Stopwatch]::StartNew()
Write-Host "== $($Wanted.Count) game cases, $(@($Queue | Where-Object { $_.Kind -eq 'scenario' }).Count) scenarios"
$Active = @()
try {
    while ($Queue.Count -or $Active) {
        while ($Queue.Count -and $Active.Count -lt $Games) { $J = $Queue[0]; $Queue.RemoveAt(0); Start-Job2 $J; $Active += $J }
        Start-Sleep -Milliseconds 500
        $Still = @()
        foreach ($J in $Active) {
            $Over = if ($J.Kind -eq "cases") { Step-Cases $J } else { Step-Scenario $J }
            if (-not $Over) { $Still += $J }
        }
        $Active = $Still
    }
}
finally { foreach ($J in $Active) { Stop-Game $J.Game } }
$Times += "game $([int]$Clock.Elapsed.TotalSeconds) s"

# Every case asked for must have said how it went.
foreach ($N in $Wanted) { if (-not $Seen.ContainsKey($N)) { Add-Failure $N @("no result") } }
if ($CaseTimes.Count) {
    foreach ($N in $Order) { if (-not $CaseTimes.ContainsKey($N)) { $CaseTimes[$N] = $Cases[$N].Seconds } }
    [IO.File]::WriteAllLines($TimesFile, @($CaseTimes.Keys | ForEach-Object { "$_|$($CaseTimes[$_])" }))
}

# ---- The summary ----
if ($Known) { Write-Host "`nKnown failures (not counted):"; foreach ($K in $Known) { Write-Host "  $($K[0]): $($K[1][0])" } }
if ($Mended) { Write-Host "`nNow passing, take the known: line away:"; $Mended | ForEach-Object { Write-Host "  $_" } }
if ($Put) { Write-Host "`nPut there, for want of a way on foot (not counted):"; $Put | ForEach-Object { Write-Host "  $_" } }
if ($Failed) {
    Write-Host "`nFAILED:"
    foreach ($F in $Failed) { Write-Host "  $($F[0])"; foreach ($L in $F[1]) { Write-Host "      $L" } }
}
Write-Host "`n$Passed passed, $($Failed.Count) failed, $($Known.Count) known failures, $($Put.Count) teleports, in $([int]$Total.Elapsed.TotalSeconds) s ($($Times -join ', ')). Logs: $Out"
if ($Failed -or $Passed -eq 0) { exit 1 }
exit 0
