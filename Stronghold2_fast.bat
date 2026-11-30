@echo off
rem Starts Stronghold 2 with ALL sh2perf improvements:
rem   - more frames per second with many characters on screen (work spread over several CPU cores)
rem   - crash guard when building at the edge of the map
rem   - faster target search for ranged units            (changes game logic)
rem   - your own fire ballistae attack on their own       (changes game logic)
rem Only the running game is changed, in memory. Without this file the game starts as usual.
rem Multiplayer: use this starter only if ALL players use it.
rem Otherwise use Stronghold2_fast_performance_only.bat
cd /d "%~dp0"
python sh2_tools\sh2_perf.py start
if errorlevel 1 pause
