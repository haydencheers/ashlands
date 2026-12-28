# Pictures of the same places with art packs off and on, in one run of the game (build it first).
#   .\tools\pack-pictures.ps1 -Packs C:\path\to\folder-of-packs [-Out build\pack-pictures] [-Only mud,houses] [-When "12 0"] [-Weather clear]
# Without -Packs, the packs installed in Data Files\Ashlands\Packs are used.
param([string]$Packs = "", [string]$Out = "$PSScriptRoot\..\build\pack-pictures", [string]$When = "12 0", [string]$Weather = "clear",
    [string[]]$Only = @(), [int]$Width = 1600, [int]$Height = 900, [string]$Extra = "")
# name, x, y, z (Unreal centimetres), pitch, yaw. The places in Seyda Neen were chosen by the art project.
$Shots = @(@('plaster_near', -14210, 95987, 950, -3, -45), @('plaster_far', -14210, 94431, 950, -3, 45), @('houses', -15100, 96880, 1000, -6, -45),
    @('stone', -15120, 93786, 520, 4, -135), @('shacks', -16700, 95900, 430, 2, -142),
    @('mud', -17234, 95206, 353, -45, -90), @('ground', -17234, 95206, 330, -14, -60))
$Only = @($Only -split "," | Where-Object { $_ })  # "a,b" arrives as one word through powershell -File
if ($Only) { $Shots = @($Shots | Where-Object { $Only -contains $_[0] }) }
[void](New-Item -ItemType Directory -Force $Out)
$Out = (Resolve-Path $Out).ProviderPath.Replace('\', '/')
$C = @("Ash.Delay 7 Ash.Button 0", "Ash.Delay 8 Ash.Time $When", "Ash.Delay 8.5 Ash.Time pause", "Ash.Delay 9 Ash.Weather $Weather now", "Ash.Delay 10 Ash.Fly")
$T = 12
foreach ($S in $Shots) {
    $C += "Ash.Delay $T Ash.Goto $($S[1]) $($S[2]) $($S[3])", "Ash.Delay $($T + 1) Ash.Look $($S[4]) $($S[5])"
    $C += "Ash.Delay $($T + 8) Ash.Shot 0.2 $Out/$($S[0])_after.png", "Ash.Delay $($T + 9.5) Ash.Packs off", "Ash.Delay $($T + 13) Ash.Shot 0.2 $Out/$($S[0])_before.png"
    $C += "Ash.Delay $($T + 14.5) Ash.Packs on"
    $T += 16
}
$C += "Ash.Delay $T quit"
$More = "-AshSaves=PackPictures -nosound -abslog=`"$Out/game.log`" $Extra"
if ($Packs) { $More += " -AshPacks=`"$((Resolve-Path $Packs).ProviderPath.Replace('\', '/'))`"" }
& "$PSScriptRoot\..\launch-test.ps1" -Width $Width -Height $Height -Wait -KeepCache -ExecCmds ($C -join ", ") -Extra $More
Select-String -Path "$Out/game.log" -Pattern "LogAshPacks" | ForEach-Object { $_.Line -replace '^\[.*?\]\[.*?\]', '' }
