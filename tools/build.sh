#!/bin/bash
# Builds the game of the checkout this file is in, and says how it went. Builds from two
# checkouts may run at once (tools/turn.sh), each on half of the processor. A stuck game that holds the libraries: they are set aside once.
cd "$(dirname "$0")/.." || exit 1
Linux=; [ "$(uname -s)" = Linux ] && Linux=1
if [ $Linux ]; then Root=$PWD; Ue=${UE_ROOT:-"$HOME/UE_5.9"}
else Root=$(cygpath -m "$PWD"); Ue=${UE_ROOT:-"$USERPROFILE/Epic Games/UE_5.9"}; fi
if [ $Linux ] && [ ! -x "$Ue/Engine/Build/BatchFiles/Linux/Build.sh" ]; then echo "error: no Unreal Engine in $Ue; set UE_ROOT to its folder"; exit 1; fi
# Unreal's own lock lets one build run at a time; ours lets two, never in the same checkout.
if [ -z "$ASH_TURN" ]; then ASH_TURN=1 exec bash tools/turn.sh build bash "tools/build.sh"; fi
run() {
  # -NoUBA: under Unreal's build accelerator the link scripts cannot start rm where it is a link to another name (Ubuntu 26.04).
  if [ $Linux ]; then "$Ue/Engine/Build/BatchFiles/Linux/Build.sh" AshlandsEditor Linux Development -Project="$Root/Ashlands/Ashlands.uproject" -NoMutex -NoUBA -NoHotReloadFromIDE -DisableAdaptiveUnity 2>&1; return; fi
  "$(cygpath -u "$Ue")/Engine/Build/BatchFiles/Build.bat" AshlandsEditor Win64 Development -Project="$Root/Ashlands/Ashlands.uproject" -NoMutex -MaxParallelActions=8 -NoHotReloadFromIDE -DisableAdaptiveUnity 2>&1
}
Out=$(run)
if echo "$Out" | grep -q LNK1104; then
  for F in Ashlands/Plugins/AshImport/Binaries/Win64/UnrealEditor-Ash*.{dll,pdb}; do mv "$F" "$F.$RANDOM.stuck" 2>/dev/null; done
  Out=$(run)
fi
echo "$Out" | grep -E "error|Result:" | head -20
echo "$Out" | grep -q "Result: Succeeded"
