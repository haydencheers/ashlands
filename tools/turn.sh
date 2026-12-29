#!/bin/bash
# Runs a command when there is room for it, so that work in several checkouts does not overload the computer.
#   bash tools/turn.sh [test|build|alone] <command...>
# At most two builds and two test runs, and three of them together. "alone" waits until nothing else runs: for frame rates.
# (tools/build.sh takes its own place.)
Kind=test
case "$1" in test|build|alone) Kind=$1; shift ;; esac
Common=$(git rev-parse --path-format=absolute --git-common-dir 2>/dev/null)
# Without Git (a ZIP from the web) there is only this checkout to think of.
[ -n "$Common" ] || Common="$(cd "$(dirname "$0")/.." && pwd)/build"
Dir="$Common/ashlands-turns"
mkdir -p "$Dir"
Mine=()
leave() { local P; for P in "${Mine[@]}"; do rm -rf "$P"; done; Mine=(); }
trap leave EXIT
trap 'exit 130' INT TERM
# Takes one of the places named, waiting up to an hour. A place whose owner died is free again.
take() {
  local Tries=0 P Owner
  while :; do
    for P in "$@"; do
      if mkdir "$Dir/$P" 2>/dev/null; then echo $$ > "$Dir/$P/pid"; Mine+=("$Dir/$P"); return; fi
      Owner=$(cat "$Dir/$P/pid" 2>/dev/null)
      if [ -n "$Owner" ] && ! kill -0 "$Owner" 2>/dev/null; then rm -rf "$Dir/$P"; fi
    done
    Tries=$((Tries + 1)); [ $Tries -gt 1800 ] && { echo "No room within an hour"; exit 1; }
    sleep 2
  done
}
# Always the kind first and the shared place last, so nobody waits in a circle.
case $Kind in
  alone) take test1; take test2; take build1; take build2 ;;
  *) take ${Kind}1 ${Kind}2; take any1 any2 any3 ;;
esac
"$@"
