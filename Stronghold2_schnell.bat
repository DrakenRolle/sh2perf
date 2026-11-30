@echo off
rem Startet Stronghold 2 mit ALLEN Verbesserungen (sh2perf):
rem   - mehr Bilder pro Sekunde bei vielen Figuren (Berechnung auf mehreren Prozessorkernen)
rem   - Absturzschutz beim Bauen am Kartenrand
rem   - schnellere Zielsuche der Fernkaempfer            (greift in die Spiellogik ein)
rem   - eigene Feuerballisten greifen von selbst an      (greift in die Spiellogik ein)
rem Geaendert wird nur das laufende Spiel im Arbeitsspeicher; ohne diese Datei startet es wie immer.
rem Mehrspieler: nur benutzen, wenn ALLE Mitspieler so starten. Sonst: Stronghold2_schnell_nur_Leistung.bat
cd /d "%~dp0"
python sh2_tools\sh2_perf.py start
if errorlevel 1 pause
