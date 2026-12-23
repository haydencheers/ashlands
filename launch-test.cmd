@echo off
rem Double-click to play: starts the game windowed in the world. Pass an interior map name to start there.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0launch-test.ps1" %*
