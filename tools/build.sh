#!/bin/bash
# Builds the game of the checkout this file is in, and says how it went. Unreal lets one build run at a time, so builds from several
# checkouts wait for each other. A stuck game that holds the libraries: they are set aside once.
cd "$(dirname "$0")/.." || exit 1
Root=$(cygpath -m "$PWD"); Ue=${UE_ROOT:-"$USERPROFILE/Epic Games/UE_5.9"}
export CL=${CL:--MP6}
run() { "$(cygpath -u "$Ue")/Engine/Build/BatchFiles/Build.bat" AshlandsEditor Win64 Development -Project="$Root/Ashlands/Ashlands.uproject" -WaitMutex -NoHotReloadFromIDE -DisableAdaptiveUnity 2>&1; }
Out=$(run)
if echo "$Out" | grep -q LNK1104; then
  for F in Ashlands/Plugins/AshImport/Binaries/Win64/UnrealEditor-Ash*.{dll,pdb}; do mv "$F" "$F.$RANDOM.stuck" 2>/dev/null; done
  Out=$(run)
fi
echo "$Out" | grep -E "error|Result:" | head -20
echo "$Out" | grep -q "Result: Succeeded"
