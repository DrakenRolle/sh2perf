@echo off
rem Builds the library from sh2perf.c.
rem
rem   Usage:   build.bat 17          creates sh2perf_v17.dll in this folder
rem
rem The starters always load the file with the highest number. The game has to be
rem restarted to pick up a new build.
rem
rem Needs Zig (https://ziglang.org/download/, built with 0.17.1): either zig.exe on
rem the PATH or its full path in the environment variable ZIG.
setlocal
if "%~1"=="" (
    echo Usage: build.bat ^<build number^>     Example: build.bat 17
    exit /b 1
)
if "%ZIG%"=="" set "ZIG=zig"
cd /d "%~dp0"
"%ZIG%" cc -target x86-windows-gnu -O2 -msse2 -mstackrealign -Wall -Wextra -shared -o sh2perf_v%~1.dll sh2perf.c
if errorlevel 1 (
    echo Build failed.
    exit /b 1
)
echo Done: %~dp0sh2perf_v%~1.dll
