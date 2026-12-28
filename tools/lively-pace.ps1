# What the enemies added by plugins cost: the average frame without them, with "many", and without them again, in each place,
# and a picture of some of them. Build the game first, and let nothing else draw meanwhile:
#   bash tools/turn.sh alone powershell -NoProfile -ExecutionPolicy Bypass -File tools/lively-pace.ps1 [-Only "town|road|wilds"]
param([string]$Out = "$PSScriptRoot\..\build\lively", [int]$Width = 1600, [int]$Height = 900, [string]$Set = "", [string]$Only = "town|road")
# name, x, y, z (Unreal centimetres), pitch, yaw: the town, the way to Balmora, and the wilds with most room (-Only wilds)
$Places = @(@('town', -17234, 95206, 330, -4, -60), @('wilds', -43028, 69611, 1500, -8, 0), @('road', -11489, 79975, 3800, -8, -90))
[void](New-Item -ItemType Directory -Force $Out)
$Out = (Resolve-Path $Out).ProviderPath.Replace('\', '/')
$C = @("r.Shadow.Virtual.Enable 0", "Ash.Option MoreEnemies 0", "Ash.Delay 7 Ash.Button 0", "r.VSync 0", "t.MaxFPS 0", "Ash.Delay 8 Ash.Fly", "Ash.Delay 8 Ash.Time 12 0", "Ash.Delay 8 Ash.Weather clear now")
foreach ($S in ($Set -split "," | Where-Object { $_.Trim() })) { $C += $S.Trim() }
$T = 9
foreach ($P in @($Places | Where-Object { $_[0] -match $Only })) {
    $C += "Ash.Delay $T Ash.Goto $($P[1]) $($P[2]) $($P[3])", "Ash.Delay $($T + 1) Ash.Look $($P[4]) $($P[5])"
    $C += "Ash.Delay $($T + 6) Ash.Speed 4 $($P[0])-without"
    $C += "Ash.Delay $($T + 10.5) Ash.Option MoreEnemies 2", "Ash.Delay $($T + 15.5) Ash.Lively", "Ash.Delay $($T + 16) Ash.Speed 4 $($P[0])-many"
    $C += "Ash.Delay $($T + 20.5) Ash.Option MoreEnemies 0", "Ash.Delay $($T + 22) Ash.Speed 4 $($P[0])-without-again"
    $T += 26.5
}
$C += "Ash.Delay $T Ash.Goto -43028 69611 1500", "Ash.Delay $($T + 1) Ash.Option MoreEnemies 2", "Ash.Delay $($T + 8) Ash.Lively near",
    "Ash.Delay $($T + 8.3) Ash.Shot 0.1 $Out/near.png", "Ash.Delay $($T + 13) quit"
& "$PSScriptRoot\..\launch-test.ps1" -Width $Width -Height $Height -Wait -KeepCache -ExecCmds ($C -join ", ") -Extra "-AshSaves=LivelyPace -nosound -abslog=`"$Out/game.log`""
Select-String -Path "$Out/game.log" -Pattern "LogAshLook: Display: Speed|LogAshLively: Display: (More|.*beings)|Fatal" | ForEach-Object { $_.Line -replace '^\[.*?\]\[.*?\]', '' }
