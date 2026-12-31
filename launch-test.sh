#!/bin/bash
# Starts the game on Linux, as launch-test.ps1 does on Windows.
#   ./launch-test.sh                                          # the exterior world (Seyda Neen), in a window
#   ./launch-test.sh seyda_neen__census_and_excise_office     # an interior, by cell name in lower case with _ for other characters
#   ./launch-test.sh --width 1920 --height 1080 --fullscreen
#   ./launch-test.sh --exec "Ash.Time 21 0, Ash.Weather rain"
#   ./launch-test.sh -- -Data="/other/Data Files"             # what follows -- goes to the game as it is
# --keep-cache keeps the per-user cache (docs/architecture.md section 3.4). The engine is looked for in UE_ROOT, else ~/UE_5.9.
Here=$(cd "$(dirname "$0")" && pwd)
Ue=${UE_ROOT:-"$HOME/UE_5.9"}
Editor="$Ue/Engine/Binaries/Linux/UnrealEditor"
Interior=; Width=1600; Height=900; Mode=-windowed; Sized=; Exec=; Fresh=-AshFreshCache
while [ $# -gt 0 ]; do
  case $1 in
    --width) Width=$2; Sized=1; shift 2 ;;
    --height) Height=$2; Sized=1; shift 2 ;;
    --fullscreen) Mode=-fullscreen; Sized=1; shift ;;
    --exec) Exec=$2; shift 2 ;;
    --keep-cache) Fresh=; shift ;;
    --) shift; break ;;
    -*) echo "Unknown option: $1"; exit 2 ;;
    *) Interior=$1; shift ;;
  esac
done
[ -x "$Editor" ] || { echo "No Unreal Engine in $Ue. Set UE_ROOT to the folder that holds Engine/."; exit 1; }
Map="/Engine/Maps/Entry?AshWorld"; [ -n "$Interior" ] && Map="/Engine/Maps/Entry?AshCell=$Interior"
Args=("$Here/Ashlands/Ashlands.uproject" "$Map" -game "$Mode" "-ResX=$Width" "-ResY=$Height")
[ -n "$Sized" ] && Args+=(-AshScreen)
[ -n "$Exec" ] && Args+=("-ExecCmds=$Exec")
[ -n "$Fresh" ] && Args+=("$Fresh")
exec "$Editor" "${Args[@]}" "$@"
