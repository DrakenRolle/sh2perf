#!/usr/bin/env python3
r"""
Stronghold 2 (Steam Edition 1.5) - Patcher

Patch-Gruppen:

  limits      Entfernt die fest einprogrammierten Mehrspieler-/Kingmaker-Limits
              (Stronghold2.exe):
                * Truppenlimit  300 + 500 / Spielerzahl  (2 Sp. = 550, 4 = 425, 8 = 362)
                * Huettenlimit   10 + 12 / Spielerzahl   (2 Sp. = 16, 4 = 13, 8 = 11)
              ACHTUNG Mehrspieler: Das Spiel rechnet auf jedem PC die komplette
              Simulation selbst. ALLE Mitspieler brauchen dieselbe gepatchte EXE,
              sonst laeuft das Spiel auseinander (Desync).

  borderless  Rahmenloser Fenstermodus (dxrenderer.dll): Im Fenstermodus wird das
              Fenster ohne Titelleiste/Rahmen erzeugt. Bei Spielaufloesung =
              Desktopaufloesung fuellt es den Bildschirm exakt aus (1:1 Pixel,
              Taskleiste verdeckt, Alt+Tab ohne Moduswechsel).
              Voraussetzung: im Spiel "Fenstermodus" aktiv. Rein lokal, keine
              Auswirkung auf den Mehrspieler.

  laa         4-GB-Adressraum-Flag (Stronghold2.exe). Mehr Speicher, kein Tempo.

Aufruf (im Spielordner, Spiel muss beendet sein):
    python sh2_tools\sh2_patch.py status
    python sh2_tools\sh2_patch.py apply  [limits] [borderless] [laa]   (ohne Angabe: limits)
    python sh2_tools\sh2_patch.py remove [limits] [borderless] [laa]   (einzelne Gruppe zuruecknehmen)
    python sh2_tools\sh2_patch.py restore                              (alle Originaldateien zurueck)

"Dateien auf Fehler ueberpruefen" in Steam oder ein Spiel-Update stellt die
Originaldateien wieder her - danach einfach erneut "apply" ausfuehren.
"""
import hashlib
import os
import shutil
import struct
import sys

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))  # Spielordner
EXE = "Stronghold2.exe"
DXR = "dxrenderer.dll"

# SHA-256 der unveraenderten Steam-Dateien (Version 1.5.0.0, Build April 2020)
ORIG_SHA256 = {
    EXE: "f3ccdf9bb41158202dffc000e5f2036a82f4c1ce8c5c89462f6140000f32d34b",
    DXR: "b82031e58f12335a949f32c3a5812c5bd9d49804a24a0247c9809fbaa11cf778",
}

# Gruppe -> Liste (Datei, Dateioffset, Originalbytes, Patchbytes, Beschreibung)
PATCHES = {
    # Jede Stelle ist ein bedingter Sprung "jb" (0x72), der nur genommen wird,
    # solange das Limit NICHT erreicht ist. Als "jmp" (0xEB) wird die
    # Limit-Pruefung immer uebersprungen.
    "limits": [
        (EXE, 0x015C0C, b"\x72\x2D", b"\xEB\x2D",
         "Truppenlimit: max. rekrutierbare Anzahl (0x41680C)"),
        (EXE, 0x017B4D, b"\x72\x5E", b"\xEB\x5E",
         "Truppenlimit: Rekrutierung erlaubt? (0x41874D)"),
        (EXE, 0x017DE0, b"\x72\x64", b"\xEB\x64",
         "Truppenlimit: Rekrutierung erlaubt? Variante 2 (0x4189E0)"),
        (EXE, 0x21FBE2, b"\x72\x30", b"\xEB\x30",
         "Truppenlimit: Warnmeldung in der Kaserne (0x6207E2)"),
        (EXE, 0x2249D7, b"\x72\x30", b"\xEB\x30",
         "Truppenlimit: Warnmeldung im Truppen-Panel (0x6255D7)"),
        (EXE, 0x06D4E4, b"\x72\x32", b"\xEB\x32",
         "Huettenlimit / Einwohnerlimit beim Bauen (0x46E0E4)"),
    ],
    # Original:  style = vollbild ? WS_POPUP|WS_VISIBLE (0x90000000)
    #                             : WS_VISIBLE|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX (0x10CA0000)
    #            berechnet als (vollbild ? 0x7F360000 : 0) + 0x10CA0000
    # Patch:     Maske 0 und Summand 0x90000000 -> immer WS_POPUP|WS_VISIBLE
    "borderless": [
        (DXR, 0x48B4, b"\x81\xE3\x00\x00\x36\x7F", b"\x81\xE3\x00\x00\x00\x00",
         "Fensterstil beim Moduswechsel: Maske (0x100054B4)"),
        (DXR, 0x48BA, b"\x81\xC3\x00\x00\xCA\x10", b"\x81\xC3\x00\x00\x00\x90",
         "Fensterstil beim Moduswechsel: WS_POPUP (0x100054BA)"),
        (DXR, 0x9694, b"\x81\xE6\x00\x00\x36\x7F", b"\x81\xE6\x00\x00\x00\x00",
         "Fensterstil beim Erzeugen: Maske (0x1000A294)"),
        (DXR, 0x969C, b"\x81\xC6\x00\x00\xCA\x10", b"\x81\xC6\x00\x00\x00\x90",
         "Fensterstil beim Erzeugen: WS_POPUP (0x1000A29C)"),
    ],
}
GROUPS = ["limits", "borderless", "laa"]
LAA_FLAG = 0x0020  # IMAGE_FILE_LARGE_ADDRESS_AWARE


def path(name):
    return os.path.join(HERE, name)


def backup_path(name):
    return path(name + ".original")


def sha256(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def characteristics_offset(buf):
    pe = struct.unpack_from("<I", buf, 0x3C)[0]
    if buf[pe:pe + 4] != b"PE\0\0":
        raise SystemExit("Keine gueltige PE-Datei.")
    return pe + 22


def load(files):
    bufs = {}
    for name in files:
        if not os.path.isfile(path(name)):
            raise SystemExit("%s nicht gefunden - Ordner sh2_tools muss im Spielordner liegen." % name)
        with open(path(name), "rb") as f:
            bufs[name] = bytearray(f.read())
    return bufs


def state_of(buf, off, orig, new):
    cur = bytes(buf[off:off + len(orig)])
    return "original" if cur == orig else "GEPATCHT" if cur == new else "UNBEKANNT"


def show_status(bufs):
    for group in ("limits", "borderless"):
        print("%s:" % group)
        for name, off, orig, new, desc in PATCHES[group]:
            print("  [%-9s] %s" % (state_of(bufs[name], off, orig, new), desc))
    ch = struct.unpack_from("<H", bufs[EXE], characteristics_offset(bufs[EXE]))[0]
    print("laa:")
    print("  [%-9s] 4-GB-Adressraum (Large Address Aware)" %
          ("GESETZT" if ch & LAA_FLAG else "aus"))


def write(name, buf):
    if not os.path.isfile(backup_path(name)):
        if sha256(path(name)) != ORIG_SHA256[name]:
            print("Hinweis: %s entspricht nicht der bekannten Original-Pruefsumme,"
                  " Backup wird trotzdem angelegt." % name)
        shutil.copy2(path(name), backup_path(name))
        print("Backup angelegt:", backup_path(name))
    tmp = path(name) + ".tmp"
    with open(tmp, "wb") as f:
        f.write(buf)
    try:
        os.replace(tmp, path(name))
    except PermissionError:
        os.remove(tmp)
        raise SystemExit("%s ist gesperrt - laeuft das Spiel noch? Erst beenden." % name)


def main():
    args = [a.lower().lstrip("-") for a in sys.argv[1:]]
    cmd = args[0] if args else "status"
    groups = [g for g in args[1:] if g in GROUPS]
    unknown = [g for g in args[1:] if g not in GROUPS]
    if unknown:
        raise SystemExit("Unbekannte Gruppe: %s (moeglich: %s)" % (", ".join(unknown), ", ".join(GROUPS)))

    if cmd == "restore":
        done = False
        for name in (EXE, DXR):
            if os.path.isfile(backup_path(name)):
                try:
                    shutil.copy2(backup_path(name), path(name))
                except PermissionError:
                    raise SystemExit("%s ist gesperrt - laeuft das Spiel noch?" % name)
                print("Original wiederhergestellt:", name)
                done = True
        if not done:
            print("Kein Backup vorhanden - nichts zu tun.")
        return

    bufs = load([EXE, DXR])

    if cmd == "status":
        show_status(bufs)
        return

    if cmd not in ("apply", "remove"):
        raise SystemExit(__doc__)
    if not groups:
        if cmd == "remove":
            raise SystemExit("Bitte Gruppe angeben: remove [limits] [borderless] [laa]")
        groups = ["limits"]

    enable = cmd == "apply"
    dirty = set()
    for group in groups:
        if group == "laa":
            co = characteristics_offset(bufs[EXE])
            ch = struct.unpack_from("<H", bufs[EXE], co)[0]
            new = (ch | LAA_FLAG) if enable else (ch & ~LAA_FLAG)
            if new != ch:
                struct.pack_into("<H", bufs[EXE], co, new)
                dirty.add(EXE)
            continue
        for name, off, orig, new, desc in PATCHES[group]:
            if state_of(bufs[name], off, orig, new) == "UNBEKANNT":
                raise SystemExit(
                    "Abbruch: unerwartete Bytes in %s an 0x%X - andere Spielversion?\n"
                    "Es wurde nichts veraendert." % (name, off))
        for name, off, orig, new, desc in PATCHES[group]:
            want = new if enable else orig
            if bytes(bufs[name][off:off + len(want)]) != want:
                bufs[name][off:off + len(want)] = want
                dirty.add(name)

    for name in sorted(dirty):
        write(name, bufs[name])
    print("Geaendert: %s" % (", ".join(sorted(dirty)) if dirty else "nichts (war bereits so)"))
    show_status(bufs)


if __name__ == "__main__":
    main()
