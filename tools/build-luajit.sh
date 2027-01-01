#!/bin/bash
# Fetches LuaJIT (https://luajit.org, MIT licence) at the state named below and builds it as a library for mods in Lua (docs/plan-lua.md).
# Needed once in each checkout; without it the game builds as well, and runs no Lua. What it makes is not kept in the repository.
Commit=b82d612fe6d4d9901e63cb9fb9d7ddd201b03180   # v2.1, 28 November 2026
cd "$(dirname "$0")/.." || exit 1
To=$PWD/Ashlands/Plugins/AshImport/Source/ThirdParty/LuaJIT
Src=$PWD/build/luajit/src
if [ ! -d "$Src/.git" ]; then mkdir -p build/luajit && git clone -q https://luajit.org/git/luajit.git "$Src" || exit 1; fi
git -C "$Src" checkout -q $Commit 2>/dev/null || { git -C "$Src" fetch -q && git -C "$Src" checkout -q $Commit; } || exit 1
case "$(uname -s)" in
  Linux) Os=Linux; make -s -C "$Src" clean; make -s -C "$Src/src" -j4 libluajit.a BUILDMODE=static CFLAGS=-fPIC XCFLAGS=-DLUAJIT_ENABLE_LUA52COMPAT > build/luajit/log.txt 2>&1; Made=$Src/src/libluajit.a ;;
  Darwin) Os=Mac; make -s -C "$Src" clean; MACOSX_DEPLOYMENT_TARGET=14.0 make -s -C "$Src/src" -j4 libluajit.a BUILDMODE=static XCFLAGS=-DLUAJIT_ENABLE_LUA52COMPAT > build/luajit/log.txt 2>&1; Made=$Src/src/libluajit.a ;;
  *) Os=Win64; Made=$Src/src/lua51.lib; rm -f "$Made"
     Vs=$("/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe" -latest -prerelease -property installationPath | tr -d '\r')
     # "mixed": a library to be put into a DLL, as Unreal's modules are. Its own luajit.exe cannot be linked that way, and is not wanted.
     printf '@echo off\r\ncall "%s\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul\r\nset NoDefaultCurrentDirectoryInExePath=\r\ncd /d "%%~dp0src\\src"\r\ncall .\\msvcbuild.bat lua52compat amalg mixed\r\n' "$Vs" > build/luajit/build.bat
     cmd //c "$(cygpath -w build/luajit/build.bat)" > build/luajit/log.txt 2>&1 ;;
esac
[ -f "$Made" ] || { echo "error: LuaJIT was not built; see build/luajit/log.txt"; exit 1; }
mkdir -p "$To/include" "$To/$Os" && cp "$Src"/src/{lua.h,lauxlib.h,lualib.h,luaconf.h,luajit.h} "$To/include/" && cp "$Src/COPYRIGHT" "$To/" && cp "$Made" "$To/$Os/" && echo "LuaJIT is in $To"
