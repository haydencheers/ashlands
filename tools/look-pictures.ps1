# Pictures of the same places in the classic and the unreal light, with the average frame of each (build the game first).
#   .\tools\look-pictures.ps1 [-Out build\look] [-Only dock,night] [-Set "ash.Look.Sun 1.4, ash.Look.Mist 0.1"] [-UnrealOnly] [-Packs folder]
#   .\tools\look-pictures.ps1 -Room seyda_neen__arrille_s_tradehouse [-View "-10 90"]    # indoors, from where the game puts you
param([string]$Out = "$PSScriptRoot\..\build\look", [string]$Only = "", [string]$Set = "", [string]$Room = "", [string]$View = "0 0",
    [switch]$UnrealOnly, [string]$Packs = "", [int]$Width = 1600, [int]$Height = 900, [string]$Extra = "")
# name, x, y, z (Unreal centimetres), pitch, yaw, time, weather
$Shots = @(@('ground', -17234, 95206, 330, -14, -60, '17 0', 'clear'), @('stone', -15120, 93786, 520, 4, -135, '9 0', 'clear'),
    @('houses', -15100, 96880, 1000, -6, -45, '7 30', 'clear'), @('shacks', -16700, 95900, 430, 2, -142, '12 0', 'cloudy'),
    @('night', -17234, 95206, 330, -4, -60, '22 0', 'clear'), @('rain', -15120, 93786, 520, 4, -135, '14 0', 'rain'))
if ($Only) { $Names = $Only -split ","; $Shots = @($Shots | Where-Object { $Names -contains $_[0] }) }
if ($Room) { $Shots = @(, @($Room, 0, 0, 0, ($View -split ' ')[0], ($View -split ' ')[1], '12 0', 'clear')) }
$Root = Split-Path $PSScriptRoot -Parent
$Built = (Get-ChildItem "$Root\Ashlands\Plugins\AshImport\Binaries\Win64\*.dll" | Sort-Object LastWriteTime | Select-Object -Last 1).LastWriteTime
$Source = Get-ChildItem "$Root\Ashlands\Plugins\AshImport\Source" -Recurse -Include *.cpp, *.h | Sort-Object LastWriteTime | Select-Object -Last 1
if ($Source.LastWriteTime -gt $Built) { Write-Host "The built game is older than $($Source.Name). Build it first."; exit 1 }
[void](New-Item -ItemType Directory -Force $Out)
$Out = (Resolve-Path $Out).ProviderPath.Replace('\', '/')
$C = @("Ash.Delay 7 Ash.Button 0", "r.VSync 0", "t.MaxFPS 0")
foreach ($S in ($Set -split "," | Where-Object { $_.Trim() })) { $C += $S.Trim() }
if (-not $Room) { $C += "Ash.Delay 8 Ash.Fly" }
$T = 9
foreach ($S in $Shots) {
    if (-not $Room) { $C += "Ash.Delay $T Ash.Time $($S[6])", "Ash.Delay $T.2 Ash.Time pause", "Ash.Delay $T.3 Ash.Weather $($S[7]) now", "Ash.Delay $T.4 Ash.Goto $($S[1]) $($S[2]) $($S[3])" }
    $C += "Ash.Delay $($T + 1) Ash.Look $($S[4]) $($S[5])"
    foreach ($L in $(if ($UnrealOnly) { @("unreal") } else { @("unreal", "classic") })) {
        $C += "Ash.Delay $($T + 1.5) Ash.Light $L", "Ash.Delay $($T + 6) Ash.Speed 2.5 $($S[0])-$L", "Ash.Delay $($T + 9) Ash.Shot 0.2 $Out/$($S[0])_$L.png"
        $T += 9
    }
    $T += 2
}
$C += "Ash.Delay $T quit"
$More = "-AshSaves=LookPictures -nosound -abslog=`"$Out/game.log`" $Extra"
if ($Packs) { $More += " -AshPacks=`"$((Resolve-Path $Packs).ProviderPath.Replace('\', '/'))`"" }
& "$PSScriptRoot\..\launch-test.ps1" $Room -Width $Width -Height $Height -Wait -KeepCache -ExecCmds ($C -join ", ") -Extra $More
Select-String -Path "$Out/game.log" -Pattern "LogAshLook: Display: (Speed|Light)|Ensure|Fatal|Ray tracing is" | ForEach-Object { $_.Line -replace '^\[.*?\]\[.*?\]', '' } | Select-Object -Unique
