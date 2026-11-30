# sh2perf – Stronghold 2 flüssiger spielen

Inoffizielle Verbesserungen für **Stronghold 2 (Steam Edition, Version 1.5.0.0)**:
deutlich mehr Bilder pro Sekunde bei großen Armeen, ein behobener Absturz und zwei Komfort-Änderungen.

> **Kurz gesagt:** Dateien in den Spielordner kopieren, `Stronghold2_schnell.bat` doppelklicken, spielen.
> Die Spieldateien werden dabei nicht verändert. Startest du das Spiel wie gewohnt über Steam, ist alles wie vorher.

---

## Was bringt es?

Stronghold 2 rechnet fast alles auf einem einzigen Prozessorkern. Stehen ein paar tausend Figuren im Bild, bricht die Bildrate ein – egal, wie stark der PC ist. sh2perf verteilt die teuersten Rechenschritte auf mehrere Kerne und beseitigt einige unnötig langsame Stellen.

Gemessen in einer Testszene (stehende Armee, rund 3.850 Figuren im Bild, Echtzeitschatten an):

| Stand | Bilder pro Sekunde | Zeit pro Bild |
|---|---|---|
| Originalspiel | etwa 6 | etwa 160 ms |
| mit sh2perf, nur Leistung | etwa 20 | etwa 51 ms |
| mit sh2perf, alles | etwa 21 | etwa 47 ms |

Testsystem: Ryzen 9 7900X, RTX 4090, 3840×2160, Windows 11, mit [DXVK](https://github.com/doitsujin/dxvk) 3.2.

Wichtig dabei:

- **Das Bild bleibt dasselbe.** Es werden keine Details reduziert und keine Animationen ausgelassen. Eingebaute Prüfmodi haben die Ergebnisse Bit für Bit mit dem Originalweg verglichen (über 700.000 Figuren-Posen, keine Abweichung).
- Wie viel es bei dir bringt, hängt von Prozessor und Spielsituation ab. In kleinen Partien, die ohnehin flüssig laufen, merkst du keinen Unterschied.

## Was ist enthalten?

| Verbesserung | Was sie tut | Ändert das Spielgeschehen? |
|---|---|---|
| Figuren auf mehreren Kernen | Animation und Verformung der Figuren laufen auf bis zu 8 Prozessorkernen statt auf einem | nein |
| Schnellere Sortierung | Sichtbare Figuren werden einmal pro Bild sortiert statt bei jeder Figur neu | nein |
| Schnelleres Zeichnen | Waffen, Schilde und Gebäudeteile werden mit weniger Verwaltungsaufwand gezeichnet | nein |
| Absturzschutz am Kartenrand | Das Platzieren eines Turms am oberen Kartenrand ließ das Spiel abstürzen. Das wird abgefangen | nein |
| Schnellere Zielsuche | Fernkämpfer durchsuchen keine Kartenfelder mehr, in denen gar kein Feind steht | ja, siehe [Mehrspieler](#mehrspieler) |
| Selbst zielende Feuerballisten | Eigene Feuerballisten aus dem Belagerungslager greifen von selbst an, sobald ein Feind in Reichweite ist – so wie Turmballisten | ja |

Zusätzlich gibt es ein kleines Werkzeug für [dauerhafte Änderungen](#dauerhafte-änderungen-optional): Truppen- und Hüttenlimit entfernen, rahmenloser Fenstermodus.

## Voraussetzungen

- Stronghold 2 **Steam Edition 1.5.0.0** (bei einer anderen Version schaltet sich sh2perf von selbst nicht ein)
- Windows 10 oder 11 (entwickelt und getestet unter Windows 11)
- [Python 3](https://www.python.org/downloads/) – bei der Installation **„Add python.exe to PATH"** ankreuzen. Weitere Pakete sind nicht nötig.
- Ein Prozessor mit mehreren Kernen. Je mehr Kerne, desto größer der Gewinn (genutzt werden bis zu 8 zusätzliche Threads).

## Installation

1. Auf dieser Seite oben **Code → Download ZIP** wählen und die ZIP-Datei entpacken.
2. Den Spielordner öffnen: in Steam Rechtsklick auf *Stronghold 2* → *Verwalten* → *Lokale Dateien durchsuchen*.
3. Den **Inhalt** des entpackten Ordners in den Spielordner kopieren.
   Danach liegt `Stronghold2_schnell.bat` direkt neben `Stronghold2.exe`, und es gibt dort einen Ordner `sh2_tools`.

Das war es. Es wird nichts installiert und nichts am Spiel überschrieben.

## Spielen

Per Doppelklick auf einen der beiden Starter:

| Starter | Schaltet ein | Gedacht für |
|---|---|---|
| `Stronghold2_schnell.bat` | alles aus der Tabelle oben | Einzelspieler, und Mehrspieler, wenn **alle** so starten |
| `Stronghold2_schnell_nur_Leistung.bat` | nur, was das Spielgeschehen nicht ändert | Mehrspieler mit Leuten ohne sh2perf |

Es öffnet sich kurz ein schwarzes Fenster, das anzeigt, was eingeschaltet wurde. Danach startet das Spiel wie gewohnt. Wirksam werden die Verbesserungen mit dem ersten Bild einer Partie.

### Mehrspieler

Stronghold 2 berechnet eine Partie auf jedem PC selbst und gleicht nur die Eingaben ab. Rechnen zwei PCs unterschiedlich, läuft die Partie auseinander.

- Alles, was nur das **Zeichnen** betrifft (Leistung, Absturzschutz), ist davon nicht betroffen.
- Die **Zielsuche** und die **Feuerballisten** greifen in die Spielberechnung ein. Benutze den Starter mit allem im Mehrspieler nur, wenn alle Mitspieler ihn ebenfalls benutzen. Sonst nimm `Stronghold2_schnell_nur_Leistung.bat`.

### Läuft es wirklich?

Während einer Partie im Spielordner eine Eingabeaufforderung öffnen und eingeben:

```
python sh2_tools\sh2_perf.py status
```

In der ersten Zeile steht hinter „aktiv", was gerade eingeschaltet ist. Die übrigen Zeilen sind Zähler, zum Beispiel wie viele Figuren im letzten Bild auf mehreren Kernen berechnet wurden.

### Wieder loswerden

- **Einmal ohne spielen:** Spiel normal über Steam starten.
- **Ganz entfernen:** die beiden `.bat`-Dateien und den Ordner `sh2_tools` löschen.

## Dauerhafte Änderungen (optional)

Diese Änderungen sind **nicht** Teil der Starter. Sie verändern Dateien des Spiels auf der Festplatte; vorher wird automatisch eine Sicherungskopie angelegt (`Stronghold2.exe.original`). Das Spiel muss dafür beendet sein.

| Befehl | Wirkung |
|---|---|
| `python sh2_tools\sh2_patch.py status` | zeigt, was gerade geändert ist |
| `python sh2_tools\sh2_patch.py apply limits` | entfernt das Truppen- und Hüttenlimit im Mehrspieler und im Königsmacher-Modus |
| `python sh2_tools\sh2_patch.py apply borderless` | rahmenloser Fenstermodus (im Spiel „Fenstermodus" einschalten) |
| `python sh2_tools\sh2_patch.py apply laa` | das Spiel darf bis zu 4 GB Arbeitsspeicher nutzen |
| `python sh2_tools\sh2_patch.py restore` | stellt alle Originaldateien wieder her |

**Achtung bei `limits`:** Das ist eine Änderung an der Spielberechnung. Im Mehrspieler brauchen alle Mitspieler dieselbe Änderung, sonst läuft die Partie auseinander.

Die Steam-Funktion „Dateien auf Fehler überprüfen" und Spiel-Updates stellen die Originaldateien wieder her. Danach einfach erneut `apply` ausführen.

## Bekannte Einschränkungen

- **Früher Stand.** Entwickelt und gemessen auf einem einzigen PC, vor allem in einer Testszene und in einzelnen Partien. Lange Partien, Belagerungen und andere Hardware sind wenig erprobt.
- **Feuerballisten:** In einem Test griff eine bereits vorhandene Feuerballiste nicht von selbst an, eine danach neu ausgebildete schon. Die Ursache ist noch nicht geklärt.
- **Schnellere Zielsuche:** Es gibt einen theoretischen Fall, in dem das Ergebnis vom Original abweichen könnte (eine Einheit wechselt mitten in einem Rechenschritt den Besitzer). Im Prüfmodus trat er nie auf. Einzelheiten stehen in der [technischen Beschreibung](sh2_tools/TECHNIK.md).
- **Echtzeitschatten** verdoppeln im Spiel die Arbeit pro Figur, weil jede Figur für den Schatten ein zweites Mal berechnet wird. sh2perf lässt das so; wer mehr Bilder pro Sekunde will, kann die Option im Spiel abschalten.
- Nur für die Steam Edition 1.5.0.0. Andere Versionen werden erkannt und bleiben unverändert.

## Häufige Fragen

**Mein Virenscanner schlägt an.**
sh2perf lädt eine eigene Programmbibliothek in das laufende Spiel. Diese Technik benutzen auch Schadprogramme, deshalb reagieren manche Virenscanner darauf. Der gesamte Quelltext liegt in diesem Projekt offen, und du kannst die Bibliothek [selbst bauen und vergleichen](sh2_tools/TECHNIK.md#nachbauen-und-nachprüfen).

**„python" wird nicht gefunden.**
Python ist nicht installiert oder wurde ohne „Add python.exe to PATH" installiert. Python neu installieren und das Häkchen setzen.

**Werden meine Spielstände verändert?**
Nein. Spielstände, Karten und Einstellungen bleiben unberührt.

**Im Ordner `sh2_tools\perf` tauchen Dateien `granny_w0.dll` … auf.**
Das sind Arbeitskopien einer Bibliothek des Spiels, die sh2perf beim ersten Start anlegt (eine pro Rechen-Thread). Sie dürfen gelöscht werden und entstehen dann neu.

## Für Neugierige und Entwickler

Wie das Ganze funktioniert, welche Stellen des Spiels geändert werden und wie die Ergebnisse überprüft wurden, steht in der **[technischen Beschreibung](sh2_tools/TECHNIK.md)**.

| Datei | Zweck |
|---|---|
| `Stronghold2_schnell.bat` | Starter: alles |
| `Stronghold2_schnell_nur_Leistung.bat` | Starter: ohne Eingriffe in das Spielgeschehen |
| `sh2_tools\sh2_perf.py` | lädt und steuert sh2perf im laufenden Spiel |
| `sh2_tools\sh2_patch.py` | dauerhafte Änderungen (Limits, rahmenloses Fenster) |
| `sh2_tools\sh2_profile.py` | Messwerkzeug: Wo verbringt das Spiel seine Rechenzeit? |
| `sh2_tools\sh2_bench.py` | automatischer Testlauf (auf die Testkarte und Auflösung des Autors zugeschnitten) |
| `sh2_tools\sh2_funcs.txt` | Liste der Funktionsanfänge der Spiel-EXE, für das Messwerkzeug |
| `sh2_tools\perf\sh2perf.c` | Quelltext der Bibliothek |
| `sh2_tools\perf\sh2perf_v16.dll` | fertig gebaute Bibliothek |
| `sh2_tools\perf\build.bat` | Bibliothek selbst bauen |
| `sh2_tools\perf\dll_vergleich.py` | prüft, ob ein eigener Bau der beiliegenden Bibliothek entspricht |
| `sh2_tools\TECHNIK.md` | technische Beschreibung |

## Lizenz und Rechtliches

Der Quelltext und die Texte dieses Projekts stehen unter der **[MIT-Lizenz](LICENSE)**: Du darfst sie frei benutzen, verändern und weitergeben, solange der Lizenztext erhalten bleibt. Die Lizenz gilt nur für die Dateien dieses Projekts, nicht für das Spiel.

Dies ist ein inoffizielles Fan-Projekt. Es steht in keiner Verbindung zu Firefly Studios oder Valve. *Stronghold 2* ist eine Marke der jeweiligen Rechteinhaber.

Das Projekt enthält **keine Dateien des Spiels**. Du brauchst eine eigene, gekaufte Kopie von Stronghold 2.

Benutzung auf eigene Gefahr, ohne jede Gewährleistung.

---

## English summary

Unofficial improvements for **Stronghold 2 (Steam Edition 1.5.0.0)**. A small library is loaded into the running game and redirects a few hot spots in memory; no game files are modified.

- Multi-core character animation and skinning, a faster sort of visible actors and cheaper shader-matrix updates: about 6 → 20 frames per second in a test scene with roughly 3,850 characters on screen, with bit-identical output.
- Fix for a crash when placing a tower at the top edge of the map.
- Optional gameplay changes: faster archer target search, siege-camp fire ballistae that attack on their own.
- Optional on-disk patches: remove the multiplayer troop and hovel limits, borderless window.

Copy the files into the game folder and run `Stronghold2_schnell.bat` (requires Python 3). In multiplayer, use `Stronghold2_schnell_nur_Leistung.bat` unless every player uses the same starter. Documentation and code comments are in German; see [`sh2_tools/TECHNIK.md`](sh2_tools/TECHNIK.md) for the technical details. Licensed under the [MIT License](LICENSE); the project contains no game files.
