#!/bin/bash
# Runs a command when it is its turn: games started from several checkouts would slow each other down and spoil timings.
#   bash tools/turn.sh powershell -NoProfile -ExecutionPolicy Bypass -File tools/regress.ps1 -Quick
Lock="$(git rev-parse --path-format=absolute --git-common-dir)/ashlands-turn"
Tries=0
until mkdir "$Lock" 2>/dev/null; do
  # A turn older than 15 minutes was left behind by a run that died.
  [ -n "$(find "$Lock" -maxdepth 0 -mmin +15 2>/dev/null)" ] && rmdir "$Lock" 2>/dev/null
  Tries=$((Tries + 1)); [ $Tries -gt 900 ] && { echo "No turn in 45 minutes"; exit 1; }
  sleep 3
done
trap 'rmdir "$Lock" 2>/dev/null' EXIT INT TERM
"$@"
