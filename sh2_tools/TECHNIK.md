# sh2perf – technische Beschreibung

Diese Datei erklärt, **warum** Stronghold 2 bei vielen Figuren langsam wird, **was** sh2perf dagegen tut und **woran** man erkennt, dass das Ergebnis dem Original entspricht. Sie ist als Begleittext zum Quelltext [`perf/sh2perf.c`](perf/sh2perf.c) gedacht; die Abschnitte dort heißen genauso wie hier.

Alle Adressen gelten für die unveränderte `Stronghold2.exe` der Steam Edition 1.5.0.0 mit der Basisadresse `0x400000`
(SHA-256 `f3ccdf9bb41158202dffc000e5f2036a82f4c1ce8c5c89462f6140000f32d34b`).

## Inhalt

1. [Wo die Zeit bleibt](#1-wo-die-zeit-bleibt)
2. [Wie sh2perf eingreift](#2-wie-sh2perf-eingreift)
3. [Die Gruppen im Einzelnen](#3-die-gruppen-im-einzelnen)
4. [Alle geänderten Stellen](#4-alle-geänderten-stellen)
5. [Prüfmodi: Woher man weiß, dass das Ergebnis stimmt](#5-prüfmodi-woher-man-weiß-dass-das-ergebnis-stimmt)
6. [Messwerte](#6-messwerte)
7. [Was nicht funktioniert hat](#7-was-nicht-funktioniert-hat)
8. [Dauerhafte Änderungen an Dateien](#8-dauerhafte-änderungen-an-dateien)
9. [Werkzeuge](#9-werkzeuge)
10. [Nachbauen und Nachprüfen](#nachbauen-und-nachprüfen)
11. [Offene Punkte](#11-offene-punkte)

---

## 1. Wo die Zeit bleibt

Das Spiel hat einen Haupt-Thread, der abwechselnd die Simulation rechnet und das Bild zeichnet. Gemessen mit `sh2_profile.py` in einer Szene mit 4.339 Truppen im Bild (8 Bilder pro Sekunde, Haupt-Thread zu 92 % ausgelastet):

| Anteil am Haupt-Thread | Was |
|---|---|
| 54 % | Animationsbibliothek `granny2.dll`: vor allem Verformung der Modelle (rund 35 %) und Posen-Berechnung (rund 15 %) |
| 12,6 % | Grafik-Schnittstelle (Direct3D 9, D3DX) |
| 12,5 % | Simulation, davon etwa die Hälfte die Zielsuche der Fernkämpfer |
| ~12 % | Einsortieren der sichtbaren Figuren nach Entfernung |

Die Wegfindung spielte in dieser Szene keine Rolle.

### Ablauf eines Bildes

```
Bild-Funktion 0x5FF3C0
 ├─ Schatten-Durchgang (nur mit Option „Echtzeitschatten")  ─┐
 └─ normaler Durchgang                                       ─┴─► 0x40E300 → Figuren-Schleife 0x40DE40
                                                                   pro sichtbarer Figur: Render-Funktion 0x7965E0
                                                                     1. Pose berechnen            0x78E4D0
                                                                     2. Meshes einreihen          0x76C220
                                                                   Warteschlange voll oder Schleife zu Ende:
                                                                     3. verformte Meshes zeichnen 0x76B210
                                                                     4. starre Meshes zeichnen    0x76B8D0
```

- **Pose** (Schritt 1): Die Animation wird abgetastet. Ergebnis ist die Stellung aller Knochen. Eine Truppe besteht meist aus einem Hauptmodell (36 Knochen) und zwei angehängten starren Teilen (Waffe, Schild).
- **Verformung** (in Schritt 3): Aus Pose und Grundmodell werden auf dem Prozessor die Eckpunkte berechnet und in einen Grafikpuffer geschrieben. Das Spiel sperrt diesen Puffer für jede Figur einzeln, rechnet und gibt ihn wieder frei.
- Mit Echtzeitschatten läuft die Figuren-Schleife **zweimal pro Bild** – jede Figur wird doppelt berechnet.

## 2. Wie sh2perf eingreift

**Laden.** `sh2_perf.py start` startet das Spiel und lädt `sh2perf_vN.dll` in den Spielprozess (ein Thread im Spiel ruft `LoadLibraryW` auf). Die Dateien des Spiels bleiben unverändert; alles geschieht im Arbeitsspeicher.

**Steuerblock.** Bibliothek und Skript teilen sich einen benannten Speicherbereich (`Local\SH2PerfCtl`). Das Skript schreibt nur, welche Gruppen gewünscht sind. Die Bibliothek schreibt zurück, was aktiv ist, dazu Zähler und Fehlercodes (`sh2_perf.py status`).

**Eingriffe.** Jede geänderte Stelle ist ein Eintrag in einer Tabelle: Adresse, erwartete Originalbytes, Ersatzbytes. Der Ersatz ist fast immer ein `call` oder `jmp` auf eine Funktion der Bibliothek.

**Sicherungen.**

- Vor dem Einschalten einer Gruppe wird geprüft, ob an allen ihren Stellen genau die erwarteten Originalbytes stehen. Wenn nicht (andere Spielversion), bleibt die Gruppe aus.
- Umgeschaltet wird nur vom Haupt-Thread des Spiels, einmal pro Bild an einer festen Stelle (`frame_hook`, zwischen Figuren-Schleife und Leeren der Warteschlange). Dort läuft keiner der geänderten Codeabschnitte.
- Ausschalten schreibt die Originalbytes zurück.
- Die EXE wird von Windows oft an eine andere Adresse geladen als `0x400000`. Alle Adressen werden deshalb umgerechnet (Makro `P()`), auch die, die in den erwarteten Originalbytes stecken.

**Threads.** Der Haupt-Thread legt Aufträge an und spricht mit Direct3D. Bis zu 8 Arbeiter-Threads rechnen nur Aufträge. Voreinstellung: logische Prozessoren ÷ 2 − 1, höchstens 8; die Umgebungsvariable `SH2PERF_WORKERS` überschreibt das.

## 3. Die Gruppen im Einzelnen

### SORT – Sortierung der sichtbaren Figuren

*Original:* Für jede sichtbare Figur sucht `0x4F4420` in einer sortierten Liste die passende Stelle und schiebt den Rest der Liste eins weiter. Bei tausenden Figuren ist das der teuerste Weg zu sortieren.

*Eingriff:* Ein bedingter Sprung wird zu einem unbedingten, sodass jede Figur nur angehängt wird. Einmal pro Bild sortiert `sort_visible_actors` die Liste.

*Warum gleich:* Das Original erzeugt eine absteigend sortierte Liste, gleiche Entfernungen in Einfüge-Reihenfolge. Genau das liefert eine stabile absteigende Sortierung.

### DEFORM – Verformung auf mehreren Kernen

*Eingriff:* Beim ersten Sperren eines Stapels wird der ganze Rest des Vertex-Puffers gesperrt und gehalten. Jede Verformung wird nur als Auftrag notiert; die Arbeiter schreiben direkt in den gehaltenen Puffer. Unmittelbar vor dem Zeichenaufruf wird auf alle Aufträge gewartet und der Puffer freigegeben.

*Die eigentliche Schwierigkeit: `granny2.dll` ist nicht für mehrere Threads gebaut.*

1. Die Verformungs- und Kurvenroutinen legen Zwischenwerte in festen globalen Variablen ab. Lösung: Jeder Arbeiter lädt eine **eigene Kopie** der Bibliothek (`perf\granny_wN.dll`, automatisch aus der `granny2.dll` des Spiels kopiert). Gleicher Code, eigene globale Variablen.
2. Das reicht für die Posen nicht. In den Animationsdaten stehen Funktionszeiger, die das Original angelegt hat – sie zeigen also in das **Original**, nicht in die Kopie. Ein Arbeiter landet über sie doch wieder im gemeinsamen Code. Folge im ersten Versuch: 0,12 % falsche Knochenstellungen, aber nur, wenn mindestens zwei Threads gleichzeitig rechneten. Lösung: In jeder Kopie werden vier Sprungstellen so geändert, dass ein Zeiger ins Original vor dem Sprung um den Abstand *Kopie − Original* verschoben wird (`patch_granny_copy`).

*Warum gleich:* Jeder Auftrag ruft denselben Code mit denselben Eingaben auf wie das Original. Die Rechen-Einstellungen des Prozessors (x87-Steuerwort, MXCSR) werden vom Haupt-Thread übernommen, damit auch die letzte Nachkommastelle gleich ist.

*Rückfall:* Passt etwas nicht (Ziel außerhalb des gehaltenen Puffers, Ring voll, unbekannte Verformungsroutine), rechnet das Original sofort wie immer.

### POSE – Posen im Hintergrund

*Beobachtung:* Die Pose wird sofort berechnet, ihr Ergebnis aber erst später gebraucht – für verformte Meshes beim Leeren der Warteschlange, für starre Anhänge beim Einreihen.

*Eingriff:* Bis zur Stelle `0x78E61F` läuft der Originalcode (Position, Wahl der Detailstufe). Dort wird ein Auftrag angelegt, der das Modell und alle Anhänge enthält, und die Funktion kehrt zurück. Die Arbeiter rechnen die Animation ab, während der Haupt-Thread schon die nächste Figur einreiht.

*Starre Anhänge:* Ihre Matrix wird beim Einreihen sofort kopiert, ist dann aber noch nicht berechnet. Stattdessen wird eine **Marke** eingereiht (ein Bitmuster, das in echten Matrizen nicht vorkommt, plus laufende Nummer). Vor dem Zeichnen der starren Meshes werden alle Marken durch die echten Matrizen ersetzt (`resolve_tags`).

*Abschlusspunkte:* Vor jedem Leeren einer Warteschlange und am Ende der Figuren-Schleife sind alle Aufträge abgeschlossen. Fasst das Spiel ein Modell an, dessen Auftrag noch offen ist, wird vorher alles abgeschlossen.

### IBLOCK – Index-Puffer einmal sperren

Wie beim Vertex-Puffer: einmal pro Stapel sperren statt zweimal pro Figur die Grafik-Schnittstelle aufzurufen. Das Kopieren der Indizes macht weiter das Spiel selbst.

### FX – Shader-Matrizen direkt setzen

*Original:* Starre Meshes werden einzeln gezeichnet. Pro Stück setzt `0x76AFD0` fünf Matrizen über den Haupt-Effekt, während der Effekt des Materials aktiv ist. Die Matrizen sind gemeinsame Parameter aller Effekte. D3DX durchsucht bei jedem solchen Aufruf die Liste aller Effekte nach dem aktiven – das war eine einzelne Schleife mit rund 9 % der Rechenzeit.

*Eingriff:* Derselbe gemeinsame Parameter wird direkt am aktiven Effekt gesetzt. Dann entfällt die Suche.

*Warum gleich:* Gespeichert wird im selben gemeinsamen Speicher. Ob zwei Parameter wirklich denselben Speicher teilen, wird beim ersten Mal mit einem Probewert geprüft (über den einen Effekt setzen, über den anderen lesen). Schlägt das fehl, bleibt es für diesen Parameter beim Originalweg. Wird ein Effekt zerstört, verfallen alle gemerkten Zuordnungen.

### EDGE – Absturzschutz am Kartenrand

*Fehler im Spiel:* Das Spiel fasst Zeile und Spalte eines Kartenfeldes zu einer Nummer zusammen (Zeile × 256 + Spalte) und schlägt damit in Tabellen mit 65.536 Einträgen nach – ohne die Nummer zu prüfen. Beim Platzieren eines Turms am oberen Kartenrand entsteht die Zeile −1; gelesen wird dann rund 16 MB hinter der Tabelle, das Spiel stürzt ab. Gefunden wurde das in Absturzabbildern an zwei Stellen.

*Eingriff:* Für Nummern ab 65.536 liefern beide Stellen den Wert 0. Dieser Wert bedeutet im Original bereits „ungültig" – die Funktion meldet dann „hier kann nicht gebaut werden". Gültige Felder verhalten sich unverändert.

### SCAN – schnellere Zielsuche (Eingriff in die Spiellogik)

*Original:* Die Zielsuche der Fernkämpfer (`0x513750`) geht 25 Felder eines groben Rasters durch und prüft jede Einheit darin. Die erste Prüfung lautet „Ist der Besitzer ein Feind?". Stehen tausende eigene Einheiten in den Feldern, besteht die Suche fast nur aus dem Verwerfen eigener Einheiten.

*Eingriff:* Pro Rasterfeld wird gemerkt, welche Besitzer darin vorkommen (eine Bitmaske). Ist keiner davon ein Feind des Suchenden, wird das Feld übersprungen. Die gemerkte Maske verfällt, sobald die Liste des Feldes verändert wird, und zu Beginn jedes Simulationsschritts.

*Restrisiko:* Wechselt eine Einheit **innerhalb** eines Simulationsschritts den Besitzer, ohne dass ihr Rasterfeld angefasst wird, könnte eine Suche im selben Schritt sie übersehen. Beobachtet wurde das nie (siehe Prüfmodi). Trotzdem zählt die Gruppe als Eingriff in die Spiellogik.

### FBAUTO – Feuerballisten greifen von selbst an (Eingriff in die Spiellogik)

*Original:* In der Aktualisierung der Feuerballiste (`0x580C30`) gibt es den Abschnitt „steht still und hat keinen Befehl → alle 60 Schritte ein Ziel suchen und angreifen". Er läuft nur, wenn der Besitzer ein Computerspieler ist.

*Eingriff:* Die Abfrage „Ist das ein Computerspieler?" wird ersetzt. Für Computerspieler ändert sich nichts. Für menschliche Spieler wird derselbe Such- und Angriffsschritt ausgeführt, mit zwei Unterschieden: Gebäude werden nicht von selbst angegriffen, und gesucht wird nur, solange die Ballista kein Ziel hat. Ein vom Spieler befohlenes Ziel wird also nie überschrieben.

## 4. Alle geänderten Stellen

Immer gesetzt, solange die Bibliothek geladen ist:

| Adresse | Original | Ersatz | Zweck |
|---|---|---|---|
| `0x40DEC3` | `call 0x76BD90` | `call frame_hook` | einmal pro Bild: sortieren, Zähler, Gruppen schalten; ruft danach das Original |

Je Gruppe:

| Gruppe | Adresse | Original | Ersatz |
|---|---|---|---|
| SORT | `0x4F4484` | `je +17h` | `jmp +17h` |
| DEFORM | `0x76B704` | `mov edx,[eax]` / `mov edx,[edx+2Ch]` (Vertex-Puffer sperren) | `mov edx, my_vb_lock` |
| DEFORM | `0x76B763` | `mov ecx,[eax]` / `mov edx,[ecx+30h]` (freigeben) | `mov edx, my_vb_unlock` |
| DEFORM | `0x76B73E` | `call [GrannyGetWorldPoseComposite4x4Array]` | `call my_composite` |
| DEFORM | `0x76B75A` | `call [GrannyDeformVertices]` | `call my_deform` |
| DEFORM | `0x76B6BB` | `mov eax,[ecx+148h]` (DrawIndexedPrimitive) | `mov eax, my_draw` |
| DEFORM | `0x76B81D` | `mov edx,[eax+148h]` (DrawIndexedPrimitive) | `mov edx, my_draw` |
| DEFORM | `0x76BE18`, `0x76C188`, `0x76C451` | `call 0x76B210` | `call skinned_pass_hook` |
| POSE | `0x40E453` | `call 0x40DE40` (Figuren-Schleife) | `call actor_loop_hook` |
| POSE | `0x796764` | `call 0x78E4D0` (Pose) | `call pose_site_hook` |
| POSE | `0x78E61F` | `mov eax,[ebx+4Ch]` / `mov ecx,[eax+0Ch]` | `jmp pose_detour` |
| POSE | `0x76C375` | `call [GrannyGetWorldPoseComposite4x4]` | `call my_composite1` |
| POSE | `0x76BE1F`, `0x76C1A4`, `0x76C486` | `call 0x76B8D0` | `call rigid_pass_hook` |
| POSE | `0x4E6061`, `0x5242FC`, `0x529B03` | `call 0x7965E0` | `call render_wrapper` |
| IBLOCK | `0x76B787` | `mov eax,[ecx+2Ch]` / `call eax` (Index-Puffer sperren) | `call my_ib_lock` |
| IBLOCK | `0x76B7C5` | `mov eax,[edx+30h]` / `call eax` (freigeben) | `call my_ib_unlock` |
| FX | `0x76BC96` | `call 0x76AFD0` | `call fx_stub` |
| IDX | `0x76B7B7` | `call 0x76B0A0` | `call my_index_copy` |
| SCAN | `0x5138EF`, `0x513AA1` | `mov eax,[ebx*4+0xBA8EEC]` | `call scan_stub` |
| SCAN | `0x788BFA`, `0x788E89`, `0x789029`, `0x78919C`, `0x789EC5` | `lea edi,[ecx*4+0xBA8EEC]` | `call grid_stub` |
| SCAN | `0x42C79D` | `call 0x77EF30` | `call tick_stub` |
| FBAUTO | `0x580C6A` | `call 0x415F20` | `call fb_stub` |
| EDGE | `0x46D3BE` | `mov al,[eax+0x1D712C4]` | `call edge_stub1` |
| EDGE | `0x77DD6B` | `test byte [ecx+0x1D6124C],3Fh` | `call edge_stub2` |

BATCH ändert keinen Code, sondern tauscht zwei Grafikpuffer (siehe [Abschnitt 7](#7-was-nicht-funktioniert-hat)).

In jeder Arbeitskopie von `granny2.dll` (Adressen relativ zum Anfang der Bibliothek):

| Stelle | Original | Ersatz |
|---|---|---|
| `0x244E`, `0x246E`, `0x248E` | … `jmp eax` (Sprung über einen Zeiger aus den Animationsdaten) | Sprung über ein Zwischenstück, das Zeiger ins Original in die Kopie verschiebt |
| `0x1C9BC` | `lea edx,[esp+40h]` / `push edx` / `call [edi+8]` | dasselbe mit verschobenem Zeiger |

## 5. Prüfmodi: Woher man weiß, dass das Ergebnis stimmt

Für jede Gruppe, die anders rechnet als das Original, gibt es einen Prüfmodus. Er rechnet das Ergebnis zusätzlich auf dem Originalweg nach und vergleicht **Bit für Bit**. Bei einer Abweichung wird das Bild repariert, die Gruppe schaltet sich bis zum Neustart ab, und im Steuerblock steht ein Fehlercode.

| Prüfmodus | prüft | Ergebnis im Test |
|---|---|---|
| `vpose` | jede im Hintergrund berechnete Pose gegen die Originalfunktion | 708.408 Posen, 0 Abweichungen |
| `verify` | Verformungen und Index-Kopien (Stichprobe) | 1.404 Aufträge, 0 Abweichungen |
| `vfx` | jede direkt gesetzte Matrix, zurückgelesen über den Haupt-Effekt | 0 Abweichungen |
| `vscan` | jedes übersprungene Rasterfeld: Es darf kein Feind darin stehen | 1.298.863 Felder, 0 Abweichungen |

Einschalten zum Beispiel mit `python sh2_tools\sh2_perf.py on sort deform pose iblock fx vpose`. Die Prüfmodi sind langsam, `verify` sogar sehr langsam: Das Zurücklesen aus einem Grafikpuffer dauert pro Bild Sekunden, deshalb prüft es nur eine Stichprobe.

Ein Prüfmodus war es auch, der den Fehler mit den Funktionszeigern in `granny2.dll` gefunden hat: Eine statische Suche im Code hatte die indirekten Sprünge übersehen.

## 6. Messwerte

Testszene: stehende Armee, etwa 3.850 Figuren im Bild, Echtzeitschatten an, 3840×2160. System: Ryzen 9 7900X (12 Kerne), RTX 4090, Windows 11, DXVK 3.2. Gemessen wird die vom Spiel selbst ermittelte Bilddauer, gemittelt über mehrere Sekunden.

| Fassung | Neu darin | Zeit pro Bild | Bilder pro Sekunde |
|---|---|---|---|
| Original | – | 156–162 ms | 6,2–6,4 |
| v2 | SORT, DEFORM, IBLOCK | 84–89 ms | 11,2–11,9 |
| v7 | POSE (erste fehlerfreie Fassung) | 71 ms | 14,0 |
| v8 | gemeinsame Zähler auf eigenen Cache-Zeilen | 58–61 ms | 16,4–17,2 |
| v9 | FX | 51,7 ms | 19,3 |
| v12 | Aufträge je eine Cache-Zeile, 8 Arbeiter | 50,3 ms | 19,9 |
| v13 | SCAN | 47,1 ms | 21,2 |
| v15 / v16 | FBAUTO / EDGE (keine Leistungsänderung) | – | – |

Der Schritt von v7 auf v8 war reine Speicher-Konkurrenz: Der Haupt-Thread erhöhte für jeden von rund 16.000 Aufträgen pro Bild einen Zähler, den acht wartende Arbeiter ständig lasen. Seit v8 liegt jeder gemeinsam benutzte Zähler auf einer eigenen Cache-Zeile, und neue Aufträge werden paketweise bekanntgegeben.

Anzahl der Arbeiter (Zeit pro Bild): 5 Arbeiter 53,3 ms · 8 Arbeiter 50,3 ms · 11 Arbeiter 53,2 ms · 16 Arbeiter 56,0 ms. Mehr Arbeiter bremsen den Haupt-Thread aus.

## 7. Was nicht funktioniert hat

Diese Gruppen sind im Quelltext geblieben, aber nicht voreingestellt:

- **IDX** (Dreiecks-Indizes auf den Arbeitern kopieren): durchgehend etwa 1 ms langsamer. Vermutlich ist die Kopie zu klein, um den Aufwand für einen Auftrag zu lohnen.
- **BATCH** (größere Grafikpuffer, also weniger und größere Zeichenstapel): Die Stapelzahl pro Durchlauf sank von 79 auf 48, das Bild wurde trotzdem langsamer – vermutlich, weil nun pro Stapel ein viel größerer gesperrter Bereich übertragen wird. Ein einziger Stapel pro Durchlauf ist ohnehin nicht möglich: Die Indizes sind 16 Bit breit (höchstens 65.535 Eckpunkte pro Stapel), und jeder Materialwechsel beendet einen Stapel.
- **Posen überspringen, wenn sich nichts geändert hat:** Der Testschalter `pstat` zählt, wie oft eine Pose bitgleich zur vorigen ist. Bei stehenden Truppen: 0 von 495.580. Die Ruhe-Animation ändert die Pose in jedem Bild.

## 8. Dauerhafte Änderungen an Dateien

`sh2_patch.py` ändert Dateien auf der Platte (mit Sicherungskopie `*.original`) und ist unabhängig von der Bibliothek.

**`limits`** – sechs bedingte Sprünge in `Stronghold2.exe` werden unbedingt. Das Truppenlimit im Mehrspieler und im Königsmacher-Modus beträgt im Original 300 + 500 ÷ Spielerzahl, das Hüttenlimit 10 + 12 ÷ Spielerzahl.

| Adresse | Datei-Offset | Änderung | Zweck |
|---|---|---|---|
| `0x41680C` | `0x015C0C` | `72 2D` → `EB 2D` | Truppenlimit: höchste rekrutierbare Anzahl |
| `0x41874D` | `0x017B4D` | `72 5E` → `EB 5E` | Truppenlimit: Rekrutierung erlaubt? |
| `0x4189E0` | `0x017DE0` | `72 64` → `EB 64` | Truppenlimit: Rekrutierung erlaubt? (zweite Stelle) |
| `0x6207E2` | `0x21FBE2` | `72 30` → `EB 30` | Warnmeldung in der Kaserne |
| `0x6255D7` | `0x2249D7` | `72 30` → `EB 30` | Warnmeldung im Truppen-Fenster |
| `0x46E0E4` | `0x06D4E4` | `72 32` → `EB 32` | Hütten- und Einwohnerlimit beim Bauen |

**`borderless`** – vier Stellen in `dxrenderer.dll`: Der Fensterstil wird immer `WS_POPUP | WS_VISIBLE`, das Fenster hat also keinen Rahmen und keine Titelleiste.

**`laa`** – setzt in der EXE das Kennzeichen „darf mehr als 2 GB Adressraum nutzen".

## 9. Werkzeuge

- **`sh2_profile.py`** – Messwerkzeug. Hält die Threads des Spiels etwa 200-mal pro Sekunde für Mikrosekunden an und notiert, wo sie gerade rechnen. Ändert nichts am Spiel. `sh2_funcs.txt` liefert dazu die Anfangsadressen der Funktionen.
- **Starter** – `Stronghold2_fast.bat` ruft `sh2_perf.py start` auf (alle Gruppen), `Stronghold2_fast_performance_only.bat` ruft `sh2_perf.py start performance` auf (ohne SCAN und FBAUTO).
- **`sh2_bench.py`** – automatischer Testlauf: startet das Spiel, klickt sich in eine Testkarte, stellt die Kamera auf die Armee, misst mehrere Gruppen-Kombinationen und beendet das Spiel. Die Klickpositionen und die Erkennung der Karte sind auf die Testkarte und die Auflösung des Autors zugeschnitten; als Vorlage brauchbar, aber nicht ohne Anpassung.
- **Absturz-Aufzeichnung** – Die Bibliothek notiert die letzten vier schweren Ausnahmen (Adresse, Register, Stapel) im Steuerblock, bevor das Spiel daran endet.

## Nachbauen und Nachprüfen

Gebaut wird mit [Zig](https://ziglang.org/download/) 0.17.1 als C-Compiler. Im Ordner `sh2_tools\perf`:

```
build.bat 17
```

erzeugt `sh2perf_v17.dll`. Die Starter nehmen immer die Datei mit der höchsten Nummer. Wer den Aufbau des Steuerblocks ändert, zählt auch `ctl->version` in `control_main` hoch.

**Entspricht die beiliegende Bibliothek dem Quelltext?** Das lässt sich nachprüfen. `sh2perf_v16.dll` wurde unter dem Arbeitsnamen `sh2perf_ungetestet_v16.bin` gebaut und nach dem Test umbenannt; der Ausgabename steht in der Datei und beeinflusst die Anordnung, deshalb für den Vergleich denselben Namen verwenden:

```
zig cc -target x86-windows-gnu -O2 -msse2 -mstackrealign -Wall -Wextra -shared -o sh2perf_ungetestet_v16.bin sh2perf.c
python dll_vergleich.py sh2perf_ungetestet_v16.bin sh2perf_v16.dll
```

Erwartete Ausgabe: alle Abschnitte „identisch" bis auf `.buildid` (Zeitstempel und Kennung des Baus), am Ende „Code und Daten identisch".

## 11. Offene Punkte

- **Feuerballisten:** In einem Test griff eine bereits vorhandene Feuerballiste nicht von selbst an, eine danach ausgebildete schon. Ursache ungeklärt.
- **FX:** Eine der fünf Matrizen läuft bei einem Teil der Meshes weiter über den Originalweg (rund 8.000 von 40.000 pro Durchlauf). Nicht untersucht.
- **Zweiter Durchgang für Schatten:** Jede Figur wird für den Schatten ein zweites Mal berechnet. Ob sich das Ergebnis des ersten Durchgangs wiederverwenden lässt, ist offen.
- **Dauerhafter Lader:** Die Bibliothek wird bei jedem Start neu geladen; es gibt keinen Weg ohne Starter.
- Erprobung in langen Partien, bei Belagerungen und auf anderer Hardware.
