@echo off
rem Starts Stronghold 2 with only those sh2perf improvements that do NOT change gameplay:
rem   - more frames per second with many characters on screen (work spread over several CPU cores)
rem   - crash guard when building at the edge of the map
rem Meant for multiplayer matches in which not every player uses sh2perf.
rem Only the running game is changed, in memory. Without this file the game starts as usual.
cd /d "%~dp0"
python sh2_tools\sh2_perf.py start performance
if errorlevel 1 pause
