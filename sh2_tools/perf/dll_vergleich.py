#!/usr/bin/env python3
r"""
Vergleicht zwei gebaute Bibliotheken Abschnitt fuer Abschnitt.

Zweck: nachpruefen, dass die beiliegende sh2perf_vN.dll aus dem beiliegenden
Quelltext entstanden ist. Dazu selbst bauen (mit demselben Ausgabenamen, siehe
sh2_tools\TECHNIK.md, Abschnitt "Nachbauen und Nachpruefen") und vergleichen:

    python dll_vergleich.py <eigener_bau> <beiliegende_dll>

Zwei Baue desselben Quelltexts unterscheiden sich nur im Zeitstempel und in der
Kennung des Baus (Abschnitt .buildid). Code (.text) und Daten muessen gleich sein.
"""
import struct
import sys


def load(path):
    """Liest eine PE-Datei: Inhalt, Zeitstempel, Liste der Abschnitte."""
    d = open(path, "rb").read()
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    if d[pe:pe + 4] != b"PE\0\0":
        raise SystemExit("Keine gueltige PE-Datei: " + path)
    nsec = struct.unpack_from("<H", d, pe + 6)[0]
    optsz = struct.unpack_from("<H", d, pe + 20)[0]
    stamp = struct.unpack_from("<I", d, pe + 8)[0]
    secs = []
    for i in range(nsec):
        name, vsize, va, rsize, roff = struct.unpack_from("<8sIIII", d, pe + 24 + optsz + i * 40)
        secs.append((name.rstrip(b"\0").decode(), va, vsize, roff, rsize))
    return d, stamp, secs


def diff_ranges(a, b):
    """Zusammenhaengende Bereiche, in denen sich a und b unterscheiden."""
    out, start, last = [], None, 0
    for i in range(min(len(a), len(b))):
        if a[i] != b[i]:
            if start is None:
                start = i
            last = i
        elif start is not None and i - last > 8:
            out.append((start, last))
            start = None
    if start is not None:
        out.append((start, last))
    return out


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    da, stamp_a, secs_a = load(sys.argv[1])
    db, stamp_b, secs_b = load(sys.argv[2])
    print("Groesse: %d / %d Bytes" % (len(da), len(db)))
    print("Zeitstempel im Kopf: %08X / %08X (darf verschieden sein)" % (stamp_a, stamp_b))
    same = len(secs_a) == len(secs_b)
    for (n1, va1, vs1, ro1, rs1), (n2, va2, vs2, ro2, rs2) in zip(secs_a, secs_b):
        if (n1, va1, vs1, rs1) != (n2, va2, vs2, rs2):
            print("  %-8s Aufbau verschieden - mit demselben Ausgabenamen gebaut?" % n1)
            same = False
            continue
        a, b = da[ro1:ro1 + rs1], db[ro2:ro2 + rs2]
        ranges = diff_ranges(a, b)
        if not ranges:
            print("  %-8s %7d Bytes  identisch" % (n1, rs1))
            continue
        total = sum(1 for x, y in zip(a, b) if x != y)
        print("  %-8s %7d Bytes  %d Bytes verschieden in %d Bereich(en)" % (n1, rs1, total, len(ranges)))
        if n1 != ".buildid":
            same = False
    print("ERGEBNIS: Code und Daten %s" % ("identisch" if same else "VERSCHIEDEN"))
    return 0 if same else 1


if __name__ == "__main__":
    sys.exit(main())
