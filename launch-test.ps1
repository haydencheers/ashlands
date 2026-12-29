# Starts the game windowed so you can walk around.
#   .\launch-test.ps1                              # the exterior world (Seyda Neen)
#   .\launch-test.ps1 seyda_neen__census_and_excise_office   # an interior, by cell name in lower case with _ for other characters
#   .\launch-test.ps1 -Width 1920 -Height 1080 -Fullscreen
#   .\launch-test.ps1 -ExecCmds "Ash.Time 21 0, Ash.Weather rain"
# Keys: WASD move, mouse look, Shift run, Space jump, E activate (doors, people, items, containers), I or Tab inventory,
# left click attack (hold to wind up; the first click draws the weapon), F draw or sheathe,
# J journal, F10 fly (development), ` console. Start on the prison ship for a new game: .\launch-test imperial_prison_ship
# Console commands start with Ash. (Ash.Where, Ash.Goto, Ash.Time, Ash.Weather, Ash.Talk ...); see docs/importer.md.
param(
    [string]$Interior = "",
    [int]$Width = 1600,
    [int]$Height = 900,
    [switch]$Fullscreen,
    [string]$ExecCmds = "",   # console commands to run, e.g. "Ash.Time 12 0, Ash.Weather clear"
    [switch]$Wait,            # wait for the game to close
    [switch]$KeepCache,       # keep the per-user cache (by default every run starts from an empty one, docs/architecture.md §3.4)
    [string]$Extra = ""       # more command-line arguments, e.g. "-Data=D:/Other/Data Files"
)

$UeRoot = if ($env:UE_ROOT) { $env:UE_ROOT } else { "$env:USERPROFILE\Epic Games\UE_5.9" }
$Engine = "$UeRoot\Engine\Binaries\Win64\UnrealEditor.exe"
$Project = Join-Path $PSScriptRoot "Ashlands\Ashlands.uproject"
# The game builds places itself from the data files.
$Map = if ($Interior) { "/Engine/Maps/Entry?AshCell=$Interior" } else { "/Engine/Maps/Entry?AshWorld" }
$Mode = if ($Fullscreen) { "-fullscreen" } else { "-windowed" }
$GameArgs = @("`"$Project`"", $Map, "-game", $Mode, "-ResX=$Width", "-ResY=$Height")
# Without a size asked for here, the one chosen in the options is set once the game is up.
if ($PSBoundParameters.ContainsKey("Width") -or $PSBoundParameters.ContainsKey("Height") -or $Fullscreen) { $GameArgs += "-AshScreen" }
if ($ExecCmds) { $GameArgs += "-ExecCmds=`"$ExecCmds`"" }
if (-not $KeepCache) { $GameArgs += "-AshFreshCache" }
if ($Extra) { $GameArgs += $Extra }
$P = Start-Process -FilePath $Engine -ArgumentList $GameArgs -PassThru
if ($Wait) { $P.WaitForExit() }
