#!/bin/bash
# Builds the game that runs without the editor (the first half of a release: docs/tasks.md, R-4). Usage: build-game.sh [Development|Shipping]
cd "$(dirname "$0")/.." || exit 1
Root=$(cygpath -m "$PWD"); Ue=${UE_ROOT:-"$USERPROFILE/Epic Games/UE_5.9"}
Out=$("$(cygpath -u "$Ue")/Engine/Build/BatchFiles/Build.bat" Ashlands Win64 "${1:-Development}" -Project="$Root/Ashlands/Ashlands.uproject" -NoMutex -MaxParallelActions=8 -NoHotReloadFromIDE 2>&1 < /dev/null)
echo "$Out" | grep -E "error|Result:" | sort -u | head -30
echo "$Out" | grep -q "Result: Succeeded"
