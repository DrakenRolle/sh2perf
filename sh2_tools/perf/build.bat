@echo off
rem Baut die Bibliothek aus sh2perf.c.
rem
rem   Aufruf:   build.bat 17          erzeugt sh2perf_v17.dll in diesem Ordner
rem
rem Die Starter laden immer die Datei mit der hoechsten Nummer. Das Spiel muss fuer
rem eine neue Fassung neu gestartet werden.
rem
rem Braucht Zig (https://ziglang.org/download/, gebaut wurde mit 0.17.1): entweder
rem zig.exe im PATH oder den vollen Pfad in der Umgebungsvariable ZIG.
setlocal
if "%~1"=="" (
    echo Aufruf: build.bat ^<Nummer der Fassung^>     Beispiel: build.bat 17
    exit /b 1
)
if "%ZIG%"=="" set "ZIG=zig"
cd /d "%~dp0"
"%ZIG%" cc -target x86-windows-gnu -O2 -msse2 -mstackrealign -Wall -Wextra -shared -o sh2perf_v%~1.dll sh2perf.c
if errorlevel 1 (
    echo Bau fehlgeschlagen.
    exit /b 1
)
echo Fertig: %~dp0sh2perf_v%~1.dll
