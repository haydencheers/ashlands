#!/bin/bash
# Makes a game that runs without Unreal: build/package/Windows (docs/tasks.md, R-4). For trying it; none is handed out (README, "Licence").
# Usage: package.sh [Development|Shipping]. Needs the editor version built (tools/build.sh); it does the packing.
cd "$(dirname "$0")/.." || exit 1
Root=$(cygpath -m "$PWD"); Ue=${UE_ROOT:-"$USERPROFILE/Epic Games/UE_5.9"}; Kind=${1:-Development}
bash tools/build-game.sh "$Kind" || exit 1
"$(cygpath -u "$Ue")/Engine/Build/BatchFiles/RunUAT.bat" BuildCookRun -project="$Root/Ashlands/Ashlands.uproject" -platform=Win64 -clientconfig="$Kind" \
  -skipbuild -nocompileeditor -cook -stage -pak -iostore -compressed -prereqs -archive -archivedirectory="$Root/build/package" -unattended -utf8output < /dev/null > build/package.log 2>&1
grep -E "ERROR|Error:|BUILD |AutomationTool exiting" build/package.log | sort -u | head -20 | cut -c1-240
du -sh build/package/Windows 2>/dev/null
grep -q "BUILD SUCCESSFUL" build/package.log
