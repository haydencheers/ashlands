# Regression run (docs/testing.md): format tests, data sweeps, then each scenario in tests\scenarios in the game.
#   .\tools\regress.ps1              # format tests and scenarios
#   .\tools\regress.ps1 -Sweeps      # also the data sweeps and the all-interiors sweep (a few minutes more)
#   .\tools\regress.ps1 -Only ramp   # just the scenarios whose file name matches
# Build the game first; this does not. Test runs use their own save folder and never touch your saves.
param(
    [string]$Data = "D:\SteamLibrary\steamapps\common\Morrowind\Data Files",
    [string]$Only = "",
    [switch]$Sweeps
)
$Root = Split-Path $PSScriptRoot -Parent
$Out = Join-Path $Root "build\regress"
New-Item -ItemType Directory -Force $Out | Out-Null
$Failed = @()

if (-not $Only) {
    Write-Host "== format tests"
    cmake -S "$Root\Source\AshFormats" -B "$Root\build\formats" | Out-Null
    cmake --build "$Root\build\formats" --config Release | Out-File "$Out\build.log"
    if ($LASTEXITCODE -ne 0) { Write-Host "format build failed: $Out\build.log"; exit 1 }
    & "$Root\build\formats\Release\ash_formats_tests.exe" | Out-File "$Out\formats.log"
    if ($LASTEXITCODE -ne 0) { $Failed += "format tests ($Out\formats.log)" }
    if ($Sweeps) {
        Write-Host "== data sweeps"
        & "$Root\build\formats\Release\sweep.exe" quests $Data "$Root\Ashlands\Content\Ashlands\Data" | Out-File "$Out\quests.txt"
        Get-Content "$Out\quests.txt" -Tail 1
        & "$Root\build\formats\Release\sweep.exe" links $Data | Out-File "$Out\links.txt"
        Get-Content "$Out\links.txt" -Tail 1
    }
}

# A scenario: "cell: <safe interior name>", "until: <regex that ends the run>", "seconds: <limit>",
# "<delay>|<console command>", "expect: <regex>" and "forbid: <regex>" (both against the game log).
foreach ($File in Get-ChildItem "$Root\tests\scenarios\*.txt") {
    $Name = $File.BaseName
    if ($Only -and $Name -notmatch $Only) { continue }
    $Cell = ""; $Until = ""; $Seconds = 120; $Commands = @(); $Expect = @(); $Forbid = @()
    foreach ($Line in Get-Content $File.FullName) {
        if ($Line -match '^cell:\s*(.+)$') { $Cell = $Matches[1].Trim() }
        elseif ($Line -match '^until:\s*(.+)$') { $Until = $Matches[1].Trim() }
        elseif ($Line -match '^seconds:\s*(\d+)') { $Seconds = [int]$Matches[1] }
        elseif ($Line -match '^expect:\s*(.+)$') { $Expect += $Matches[1].Trim() }
        elseif ($Line -match '^forbid:\s*(.+)$') { $Forbid += $Matches[1].Trim() }
        elseif ($Line -match '^([\d.]+)\|(.+)$') { $Commands += "Ash.Delay $($Matches[1]) $($Matches[2])" }
    }
    if ($Name -like "sweep-*" -and -not $Sweeps) { continue }
    Write-Host "== $Name"
    $Log = "$Out\$Name.log"
    if (Test-Path $Log) { Remove-Item $Log -Force }
    & "$Root\launch-test.ps1" $Cell -Width 960 -Height 540 -ExecCmds ($Commands -join ", ") -Extra "-AshSaves=Test -abslog=`"$Log`""
    $Clock = [Diagnostics.Stopwatch]::StartNew()
    do {
        Start-Sleep -Seconds 2
        # Only the game this run started: its command line names this log.
        $Game = Get-CimInstance Win32_Process -Filter "Name='UnrealEditor.exe'" | Where-Object { $_.CommandLine -like "*$Log*" }
        $Seen = $Until -and (Test-Path $Log) -and (Select-String -Path $Log -Pattern $Until -Quiet)
    } while ($Game -and -not $Seen -and $Clock.Elapsed.TotalSeconds -lt $Seconds)
    if ($Game) { $Game | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -Confirm:$false } }
    $Text = @()
    if (Test-Path $Log) { $Text = Get-Content $Log | Where-Object { $_ -notmatch 'ExecCmds|Command Line|LogCsv' } }
    $Wrong = @()
    foreach ($E in $Expect) { if (-not ($Text -match $E)) { $Wrong += "missing: $E" } }
    foreach ($F in $Forbid) { if ($Text -match $F) { $Wrong += "present: $F" } }
    if ($Wrong) { $Failed += "$Name ($($Wrong -join '; '))" }
    if ($Name -like "sweep-*") { $Text -match 'Sweep done' | ForEach-Object { Write-Host ($_ -replace '^.*Sweep done: ', '') } }
}

if ($Failed) { Write-Host "`nFAILED:"; $Failed | ForEach-Object { Write-Host "  $_" }; exit 1 }
Write-Host "`nAll passed."
