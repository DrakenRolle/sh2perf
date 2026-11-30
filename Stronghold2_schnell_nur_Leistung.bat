@echo off
rem Startet Stronghold 2 nur mit den Verbesserungen, die das Spielgeschehen NICHT veraendern:
rem   - mehr Bilder pro Sekunde bei vielen Figuren (Berechnung auf mehreren Prozessorkernen)
rem   - Absturzschutz beim Bauen am Kartenrand
rem Gedacht fuer Mehrspieler-Partien, in denen nicht alle Mitspieler die Verbesserungen nutzen.
rem Geaendert wird nur das laufende Spiel im Arbeitsspeicher; ohne diese Datei startet es wie immer.
cd /d "%~dp0"
python sh2_tools\sh2_perf.py start leistung
if errorlevel 1 pause
